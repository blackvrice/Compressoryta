// 메모리 압축 · 해제 왕복 (모든 형식 × 데이터 종류 × 수준)

#include <map>

#include "TestUtil.hpp"

using namespace cmpr_test;

namespace {

struct Dataset {
    const char* name;
    Bytes data;
};

std::vector<Dataset> datasets() {
    std::vector<Dataset> v;
    v.push_back({"empty", {}});
    v.push_back({"single byte", toBytes("x")});
    v.push_back({"small text", toBytes("hello, compressoryta! hello, compressoryta!")});
    v.push_back({"unicode", toBytes("압축 테스트 — Ünïcödé ✓ 日本語 🙂 압축 테스트 — Ünïcödé ✓")});
    v.push_back({"random 64K", randomBytes(65536, 3)});
    v.push_back({"repeated 1M", repeatedBytes(1 << 20)});
    v.push_back({"text 300K", textBytes(300000)});
    v.push_back({"json 100K", jsonBytes(100000)});
    Bytes binary(70000);
    for (usize i = 0; i < binary.size(); ++i) {
        binary[i] = static_cast<std::byte>((i * 2654435761u) >> 13);
    }
    v.push_back({"binary", std::move(binary)});
    return v;
}

void roundTrip(CompressionFormat f, const Bytes& data, std::optional<int> level, bool checksum) {
    CompressionContext ctx;
    CompressionOptions o;
    o.format = f;
    o.level = level;
    o.includeChecksum = checksum;
    CompressionResult info;
    auto packed = ctx.compress(span(data), o, &info);
    REQUIRE_MESSAGE(packed.has_value(), packed.error().describe());
    CHECK(info.inputSize == data.size());
    CHECK(info.outputSize == packed->size());

    // 자동 크기 해제
    auto plain = ctx.decompress(span(*packed), decompressOptionsFor(f, data.size()));
    REQUIRE_MESSAGE(plain.has_value(), plain.error().describe());
    CHECK(*plain == data);

    // 정확한 크기의 사용자 버퍼로 해제
    Bytes exact(data.size());
    auto r = ctx.decompress(span(*packed), exact, decompressOptionsFor(f, data.size()));
    REQUIRE_MESSAGE(r.has_value(), r.error().describe());
    CHECK(r->outputSize == data.size());
    CHECK(r->inputConsumed == packed->size());
    CHECK(exact == data);

    // 원본 크기 조회
    auto cs = getContentSize(f, span(*packed));
    if (f == CompressionFormat::Store) {
        REQUIRE(cs.has_value());
        CHECK(cs->known);
        CHECK(cs->size == data.size());
    } else if ((f == CompressionFormat::Zstd || f == CompressionFormat::Lz4Frame) && !data.empty()) {
        REQUIRE(cs.has_value());
        CHECK(cs->known);
        CHECK(cs->size == data.size());
    }
}

} // namespace

TEST_CASE("roundtrip: every format, every dataset, default level") {
    const auto sets = datasets();
    for (const auto f : formats()) {
        for (const auto& d : sets) {
            const std::string_view fname = formatName(f);
            const std::string_view dname = d.name;
            CAPTURE(fname);
            CAPTURE(dname);
            roundTrip(f, d.data, std::nullopt, false);
        }
    }
}

TEST_CASE("roundtrip: min, default and max levels") {
    const Bytes data = textBytes(120000, 99);
    for (const auto& c : availableCodecs()) {
        std::vector<int> levels = {c.minLevel, c.defaultLevel, c.maxLevel};
        if (c.format == CompressionFormat::Zstd) {
            levels = {-7, 1, 3, 9, 19, c.maxLevel}; // ZSTD_minCLevel 은 매우 느린 시험이 되지 않지만 수가 크다 — 대표값
            levels.push_back(c.minLevel);
        }
        if (c.algorithm == CompressionAlgorithm::Lz4) {
            levels = {c.minLevel, -1, 0, 1, 2, 9, 10, 12};
        }
        for (int level : levels) {
            CAPTURE(c.name);
            CAPTURE(level);
            roundTrip(c.format, data, level, false);
        }
    }
}

TEST_CASE("roundtrip: native checksum on zstd and LZ4 Frame") {
    const Bytes data = jsonBytes(50000);
    for (const auto f : {CompressionFormat::Zstd, CompressionFormat::Lz4Frame}) {
        if (!isFormatSupported(f)) {
            continue;
        }
        CAPTURE(formatName(f));
        roundTrip(f, data, std::nullopt, true);
        CompressionOptions a{.format = f};
        CompressionOptions b{.format = f, .includeChecksum = true};
        auto pa = compress(span(data), a);
        auto pb = compress(span(data), b);
        REQUIRE(pa.has_value());
        REQUIRE(pb.has_value());
        CHECK(pb->size() == pa->size() + 4); // zstd XXH64 하위 32 비트 · LZ4 content checksum 둘 다 4 바이트
    }
}

TEST_CASE("roundtrip: compression actually reduces redundant data") {
    const Bytes data = textBytes(200000);
    for (const auto f : formats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CompressionResult info;
        auto packed = compress(span(data), CompressionOptions{.format = f}, &info);
        REQUIRE(packed.has_value());
        CAPTURE(formatName(f));
        CHECK(info.compressionRatio() > 2.0);
        CHECK(info.spaceSavingPercent() > 50.0);
    }
}

TEST_CASE("roundtrip: output is deterministic for the same input and level") {
    const Bytes data = jsonBytes(80000);
    for (const auto f : formats()) {
        CompressionContext c1;
        CompressionContext c2;
        auto a = c1.compress(span(data), CompressionOptions{.format = f});
        auto b = c2.compress(span(data), CompressionOptions{.format = f});
        auto c = c1.compress(span(data), CompressionOptions{.format = f}); // 재사용 context
        REQUIRE(a.has_value());
        REQUIRE(b.has_value());
        REQUIRE(c.has_value());
        CAPTURE(formatName(f));
        CHECK(*a == *b);
        CHECK(*a == *c);
    }
}

TEST_CASE("roundtrip: context reuse across formats and sizes") {
    CompressionContext ctx;
    for (int round = 0; round < 3; ++round) {
        for (const auto f : formats()) {
            for (usize n : {usize{0}, usize{1}, usize{100}, usize{65537}, usize{300000}}) {
                const Bytes data = textBytes(n, static_cast<u32>(n + round));
                auto packed = ctx.compress(span(data), CompressionOptions{.format = f});
                REQUIRE(packed.has_value());
                auto plain = ctx.decompress(span(*packed), decompressOptionsFor(f, data.size()));
                REQUIRE(plain.has_value());
                CHECK(*plain == data);
            }
        }
    }
}

TEST_CASE("buffer: too-small compression output is BufferTooSmall") {
    const Bytes data = randomBytes(10000, 9);
    for (const auto f : formats()) {
        Bytes out(100);
        auto r = compress(span(data), out, CompressionOptions{.format = f});
        REQUIRE_FALSE(r.has_value());
        CAPTURE(formatName(f));
        CHECK(r.error().code == ErrorCode::BufferTooSmall);
    }
}

TEST_CASE("buffer: too-small decompression output is BufferTooSmall") {
    const Bytes data = textBytes(50000);
    for (const auto f : formats()) {
        if (f == CompressionFormat::Lz4Block) {
            continue; // LZ4 Block 은 아래에서 따로
        }
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        Bytes out(data.size() - 1);
        auto r = decompress(span(*packed), out, DecompressionOptions{.format = f});
        REQUIRE_FALSE(r.has_value());
        CAPTURE(formatName(f));
        CHECK(r.error().code == ErrorCode::BufferTooSmall);
        // 넉넉한 버퍼는 성공
        Bytes big(data.size() + 1000);
        auto ok = decompress(span(*packed), big, DecompressionOptions{.format = f});
        REQUIRE(ok.has_value());
        CHECK(ok->outputSize == data.size());
    }
}

TEST_CASE("lz4 block: needs the original size for vector decompression") {
    if (!isFormatSupported(CompressionFormat::Lz4Block)) {
        return;
    }
    const Bytes data = textBytes(10000);
    auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE(packed.has_value());
    auto r = decompress(span(*packed), DecompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::InvalidArgument);
    // 잘못된 원본 크기
    DecompressionOptions d{.format = CompressionFormat::Lz4Block};
    d.expectedSize = data.size() + 5;
    auto wrong = decompress(span(*packed), d);
    REQUIRE_FALSE(wrong.has_value());
    CHECK(wrong.error().code == ErrorCode::CorruptedData);
    // 충분한 버퍼 (크기 모름) 는 된다
    Bytes out(data.size() * 2);
    auto ok = decompress(span(*packed), out, DecompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE(ok.has_value());
    CHECK(ok->outputSize == data.size());
    // 작은 버퍼
    Bytes small(data.size() / 2);
    auto tooSmall = decompress(span(*packed), small, DecompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE_FALSE(tooSmall.has_value());
    CHECK(tooSmall.error().code == ErrorCode::CorruptedData);
}

TEST_CASE("roundtrip: already compressed data survives a second pass") {
    const Bytes data = textBytes(100000);
    for (const auto f : formats()) {
        auto once = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(once.has_value());
        auto twice = compress(span(*once), CompressionOptions{.format = f});
        REQUIRE(twice.has_value());
        auto back1 = decompress(span(*twice), decompressOptionsFor(f, once->size()));
        REQUIRE(back1.has_value());
        CHECK(*back1 == *once);
        auto back0 = decompress(span(*back1), decompressOptionsFor(f, data.size()));
        REQUIRE(back0.has_value());
        CHECK(*back0 == data);
    }
}

TEST_CASE("roundtrip: storeContentSize = false omits the size field") {
    const Bytes data = textBytes(5000);
    for (const auto f : {CompressionFormat::Zstd, CompressionFormat::Lz4Frame}) {
        if (!isFormatSupported(f)) {
            continue;
        }
        CompressionOptions o{.format = f, .storeContentSize = false};
        auto packed = compress(span(data), o);
        REQUIRE(packed.has_value());
        auto cs = getContentSize(f, span(*packed));
        REQUIRE(cs.has_value());
        CHECK_FALSE(cs->known);
        auto plain = decompress(span(*packed), DecompressionOptions{.format = f});
        REQUIRE(plain.has_value());
        CHECK(*plain == data);
    }
}

TEST_CASE("roundtrip: large 24 MiB buffer") {
    Bytes data = textBytes(24 << 20, 5);
    for (const auto f : formats()) {
        CAPTURE(formatName(f));
        CompressionOptions o{.format = f};
        o.level = codecInfo(f)->minLevel < 0 ? 1 : std::optional<int>{};
        if (f == CompressionFormat::Zstd) {
            o.level = 1;
        }
        auto packed = compress(span(data), o);
        REQUIRE(packed.has_value());
        auto plain = decompress(span(*packed), decompressOptionsFor(f, data.size()));
        REQUIRE(plain.has_value());
        CHECK(plain->size() == data.size());
        CHECK(*plain == data);
    }
}
