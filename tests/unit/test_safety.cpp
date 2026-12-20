// 안정성: 손상 · 잘못된 헤더 · 체크섬 불일치 · 리소스 제한 · Allocator · 스레드

#include <thread>

#include "TestUtil.hpp"

using namespace cmpr_test;

TEST_CASE("safety: wrong format or garbage header is rejected") {
    const Bytes garbage = toBytes("this is definitely not a compressed frame of any kind....");
    for (const auto f : formats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        DecompressionOptions d = decompressOptionsFor(f, 1000);
        auto r = decompress(span(garbage), d);
        REQUIRE_FALSE(r.has_value());
        CHECK((r.error().code == ErrorCode::CorruptedData || r.error().code == ErrorCode::TruncatedInput ||
               r.error().code == ErrorCode::UnsupportedOperation));
    }
}

TEST_CASE("safety: random corruption never crashes and never returns wrong data silently with checksums") {
    const Bytes data = textBytes(20000);
    std::mt19937 rng(1234);
    for (const auto f : formats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        CompressionOptions co{.format = f};
        const bool checksummed = f == CompressionFormat::Zstd || f == CompressionFormat::Lz4Frame ||
                                 f == CompressionFormat::Zlib || f == CompressionFormat::Gzip;
        co.includeChecksum = f == CompressionFormat::Zstd || f == CompressionFormat::Lz4Frame;
        auto packed = compress(span(data), co);
        REQUIRE(packed.has_value());
        int failures = 0;
        for (int iter = 0; iter < 300; ++iter) {
            Bytes bad = *packed;
            const int flips = 1 + static_cast<int>(rng() % 4);
            for (int k = 0; k < flips; ++k) {
                const usize pos = rng() % bad.size();
                bad[pos] ^= static_cast<std::byte>(1u << (rng() % 8));
            }
            DecompressionOptions d = decompressOptionsFor(f, data.size());
            auto r = decompress(span(bad), d);
            if (!r.has_value()) {
                ++failures;
                const auto c = r.error().code;
                INFO(r.error().describe());
                CHECK((c == ErrorCode::CorruptedData || c == ErrorCode::TruncatedInput ||
                       c == ErrorCode::ChecksumMismatch || c == ErrorCode::LimitExceeded ||
                       c == ErrorCode::UnsupportedOperation || c == ErrorCode::UnsupportedFormat));
            } else if (checksummed) {
                // 체크섬이 있는 형식은 성공하면 원본과 같아야 한다 (헤더의 무시되는 비트만 바뀐 경우)
                CHECK(*r == data);
            }
            // 스트림 해제도 같은 입력에서 죽지 않는다
            if (f != CompressionFormat::Lz4Block) {
                auto ds = DecompressionStream::create(d);
                REQUIRE(ds.has_value());
                Bytes out(4096);
                usize pos = 0;
                for (int guard = 0; guard < 100000; ++guard) {
                    auto st = ds->update(ConstByteSpan(bad.data() + pos, bad.size() - pos), out);
                    if (!st) {
                        break;
                    }
                    pos += st->bytesConsumed;
                    if (st->status != StreamStatus::NeedOutput && (pos == bad.size() || st->bytesConsumed == 0)) {
                        (void)ds->finish();
                        break;
                    }
                }
            }
        }
        CHECK(failures > 0);
    }
}

TEST_CASE("safety: native checksum mismatch is reported as ChecksumMismatch") {
    const Bytes data = textBytes(30000);
    struct Case {
        CompressionFormat f;
        bool opt;
    };
    for (const Case c : {Case{CompressionFormat::Zstd, true}, Case{CompressionFormat::Lz4Frame, true},
                         Case{CompressionFormat::Zlib, false}, Case{CompressionFormat::Gzip, false}}) {
        if (!isFormatSupported(c.f)) {
            continue;
        }
        CAPTURE(formatName(c.f));
        auto packed = compress(span(data), CompressionOptions{.format = c.f, .includeChecksum = c.opt});
        REQUIRE(packed.has_value());
        Bytes bad = *packed;
        // 체크섬 필드 위치: zstd · lz4f 마지막 4 바이트, zlib 마지막 4 바이트 (Adler32), gzip 끝에서 8~5 (CRC32)
        const usize pos = c.f == CompressionFormat::Gzip ? bad.size() - 8 : bad.size() - 4;
        bad[pos] ^= std::byte{0x5A};
        auto r = decompress(span(bad), DecompressionOptions{.format = c.f});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::ChecksumMismatch);
    }
}

TEST_CASE("safety: gzip ISIZE mismatch is detected") {
    if (!isFormatSupported(CompressionFormat::Gzip)) {
        return;
    }
    const Bytes data = textBytes(3000);
    auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Gzip});
    REQUIRE(packed.has_value());
    Bytes bad = *packed;
    bad[bad.size() - 1] ^= std::byte{0x01};
    auto r = decompress(span(bad), DecompressionOptions{.format = CompressionFormat::Gzip});
    REQUIRE_FALSE(r.has_value());
    CHECK((r.error().code == ErrorCode::ChecksumMismatch || r.error().code == ErrorCode::CorruptedData));
}

TEST_CASE("safety: output limit stops decompression bombs") {
    const Bytes data = repeatedBytes(8 << 20);
    for (const auto f : formats()) {
        CAPTURE(formatName(f));
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        DecompressionOptions d = decompressOptionsFor(f, data.size());
        d.expectedSize.reset();
        if (f == CompressionFormat::Lz4Block) {
            d.expectedSize = data.size(); // LZ4 Block 은 크기가 필요하다 — 제한이 우선한다
        }
        d.limits.maxOutputSize = 1 << 20;
        auto r = decompress(span(*packed), d);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::LimitExceeded);
        // 바로 경계: 제한 == 원본 크기면 성공
        d.limits.maxOutputSize = data.size();
        auto ok = decompress(span(*packed), d);
        REQUIRE_MESSAGE(ok.has_value(), ok.error().describe());
        CHECK(ok->size() == data.size());
    }
}

TEST_CASE("safety: compression ratio limit") {
    const Bytes data = repeatedBytes(8 << 20);
    for (const auto f : {CompressionFormat::Zstd, CompressionFormat::Gzip, CompressionFormat::Lz4Frame}) {
        if (!isFormatSupported(f)) {
            continue;
        }
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        DecompressionOptions d{.format = f};
        d.limits.maxCompressionRatio = 10.0;
        auto r = decompress(span(*packed), d);
        REQUIRE_FALSE(r.has_value());
        CAPTURE(formatName(f));
        CHECK(r.error().code == ErrorCode::LimitExceeded);
    }
    // 텍스트는 비율 제한 50 에 걸리지 않는다
    if (!isFormatSupported(CompressionFormat::Zstd)) {
        return;
    }
    const Bytes text = textBytes(4 << 20);
    auto packed = compress(span(text), CompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(packed.has_value());
    DecompressionOptions d{.format = CompressionFormat::Zstd};
    d.limits.maxCompressionRatio = 50.0;
    CHECK(decompress(span(*packed), d).has_value());
}

TEST_CASE("safety: input size limit") {
    const Bytes data = textBytes(10000);
    CompressionOptions co{.format = CompressionFormat::Store};
    co.limits.maxInputSize = 9999;
    auto r = compress(span(data), co);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::LimitExceeded);
    auto packed = compress(span(data), CompressionOptions{.format = formats().back()});
    REQUIRE(packed.has_value());
    DecompressionOptions d = decompressOptionsFor(formats().back(), data.size());
    d.limits.maxInputSize = packed->size() - 1;
    auto r2 = decompress(span(*packed), d);
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().code == ErrorCode::LimitExceeded);
}

TEST_CASE("safety: memory limit fails cleanly with OutOfMemory or LimitExceeded") {
    const Bytes data = textBytes(1 << 20);
    for (const auto f : formats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        CompressionOptions co{.format = f};
        co.limits.maxMemoryUsage = 1024; // 어떤 codec 도 이 안에서는 일할 수 없다
        auto r = compress(span(data), co);
        REQUIRE_FALSE(r.has_value());
        CHECK((r.error().code == ErrorCode::LimitExceeded || r.error().code == ErrorCode::OutOfMemory));
        // 같은 데이터, 충분한 제한이면 성공
        co.limits.maxMemoryUsage = 512 * kMiB;
        CHECK(compress(span(data), co).has_value());
    }
}

TEST_CASE("safety: zstd window limit rejects frames needing a large window") {
    if (!isFormatSupported(CompressionFormat::Zstd)) {
        return;
    }
    // 수준 19 + 큰 입력은 8 MiB 창을 쓴다
    const Bytes data = randomBytes(1 << 20, 3);
    Bytes big;
    for (int i = 0; i < 12; ++i) {
        big.insert(big.end(), data.begin(), data.end());
    }
    auto packed = compress(span(big), CompressionOptions{.format = CompressionFormat::Zstd, .level = 19,
                                                         .storeContentSize = false});
    REQUIRE(packed.has_value());
    DecompressionOptions d{.format = CompressionFormat::Zstd};
    d.limits.maxWindowSize = 1 << 20;
    auto r = decompress(span(*packed), d);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::LimitExceeded);
    d.limits.maxWindowSize = 128 * kMiB;
    auto ok = decompress(span(*packed), d);
    REQUIRE(ok.has_value());
    CHECK(*ok == big);
}

TEST_CASE("safety: huge declared content size does not cause a huge allocation") {
    if (!isFormatSupported(CompressionFormat::Zstd)) {
        return;
    }
    // 원본 크기 필드를 1 TiB 로 속인 작은 zstd 프레임
    const Bytes data = textBytes(100);
    auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(packed.has_value());
    CountingAllocator counter;
    // 헤더를 직접 만들기보다 정상 프레임으로 확인: 할당 크기는 입력 비례
    auto cs = getContentSize(CompressionFormat::Zstd, span(*packed));
    REQUIRE(cs.has_value());
    CHECK(cs->known);
    CHECK(cs->size == 100);
    // 단일 세그먼트 zstd 프레임 헤더: magic + FHD(0xE0: FCS 8 바이트 · single segment) + 8 바이트 크기 + 빈 raw 마지막 블록
    Bytes forged = {std::byte{0x28}, std::byte{0xB5}, std::byte{0x2F}, std::byte{0xFD}, std::byte{0xE0}};
    const u64 claimed = u64{1} << 40;
    for (int i = 0; i < 8; ++i) {
        forged.push_back(static_cast<std::byte>((claimed >> (8 * i)) & 0xFF));
    }
    forged.insert(forged.end(), {std::byte{0x01}, std::byte{0x00}, std::byte{0x00}}); // last raw block, size 0
    auto cs2 = getContentSize(CompressionFormat::Zstd, span(forged));
    REQUIRE(cs2.has_value());
    CHECK(cs2->size == claimed);
    CompressionContext ctx(ContextOptions{.allocator = counter.get()});
    auto r = ctx.decompress(span(forged), DecompressionOptions{.format = CompressionFormat::Zstd,
                                                               .limits = ResourceLimits::unlimited()});
    REQUIRE_FALSE(r.has_value());
    // 단일 세그먼트 프레임의 창 크기 = 선언 크기 (1 TiB) → 창 제한 (LimitExceeded) 또는 크기 불일치 (CorruptedData).
    // 어느 쪽이든 선언 크기만큼 할당하지 않는다
    CHECK((r.error().code == ErrorCode::LimitExceeded || r.error().code == ErrorCode::CorruptedData));
    CHECK(ctx.statistics().peakMemoryUsage < 64 * kMiB);
}

TEST_CASE("safety: custom allocator sees every allocation and nothing leaks") {
    CountingAllocator counter;
    {
        CompressionContext ctx(ContextOptions{.allocator = counter.get()});
        const Bytes data = jsonBytes(300000);
        for (const auto f : formats()) {
            auto packed = ctx.compress(span(data), CompressionOptions{.format = f});
            REQUIRE(packed.has_value());
            auto plain = ctx.decompress(span(*packed), decompressOptionsFor(f, data.size()));
            REQUIRE(plain.has_value());
            CHECK(*plain == data);
        }
        for (const auto f : streamingFormats()) {
            auto s = CompressionStream::create(CompressionOptions{.format = f}, StreamOptions{counter.get()});
            REQUIRE(s.has_value());
            Bytes out(1 << 20);
            REQUIRE(s->update(span(data), out).has_value());
            REQUIRE(s->finish(out).has_value());
            auto ds = DecompressionStream::create(DecompressionOptions{.format = f}, StreamOptions{counter.get()});
            REQUIRE(ds.has_value());
        }
        if (isFormatSupported(CompressionFormat::Zstd) || isFormatSupported(CompressionFormat::Gzip)) {
            CHECK(counter.allocations.load() > 0);
        }
    }
    CHECK(counter.live.load() == 0);
    CHECK(counter.allocations.load() == counter.deallocations.load());
}

TEST_CASE("safety: failing allocator yields OutOfMemory, not a crash") {
    struct Failing {
        static void* allocate(void*, usize) { return nullptr; }
        static void deallocate(void*, void*) {}
    };
    CompressionContext ctx(ContextOptions{.allocator = Allocator{&Failing::allocate, &Failing::deallocate, nullptr}});
    const Bytes data = textBytes(100000);
    for (const auto f : formats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        auto r = ctx.compress(span(data), CompressionOptions{.format = f});
        if (f == CompressionFormat::Lz4Block) {
            // LZ4 Block 빠른 경로는 상태를 Allocator 로 받는다
            REQUIRE_FALSE(r.has_value());
        }
        if (!r.has_value()) {
            CHECK(r.error().code == ErrorCode::OutOfMemory);
        }
    }
}

TEST_CASE("safety: contexts in separate threads are independent") {
    const Bytes data = textBytes(400000);
    std::vector<std::thread> threads;
    std::atomic<int> failures{0};
    const auto fs = formats();
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&, t] {
            CompressionContext ctx;
            for (int i = 0; i < 6; ++i) {
                const auto f = fs[static_cast<usize>(t + i) % fs.size()];
                auto packed = ctx.compress(span(data), CompressionOptions{.format = f});
                if (!packed) {
                    failures.fetch_add(1);
                    continue;
                }
                auto plain = ctx.decompress(span(*packed), decompressOptionsFor(f, data.size()));
                if (!plain || *plain != data) {
                    failures.fetch_add(1);
                }
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }
    CHECK(failures.load() == 0);
}

TEST_CASE("safety: free functions are thread safe") {
    const Bytes data = jsonBytes(100000);
    std::vector<std::thread> threads;
    std::atomic<int> failures{0};
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < 10; ++i) {
                for (const auto f : formats()) {
                    auto packed = compress(span(data), CompressionOptions{.format = f});
                    auto plain = packed ? decompress(span(*packed), decompressOptionsFor(f, data.size()))
                                        : Result<Bytes>(std::unexpected(packed.error()));
                    if (!plain || *plain != data) {
                        failures.fetch_add(1);
                    }
                }
            }
        });
    }
    for (auto& th : threads) {
        th.join();
    }
    CHECK(failures.load() == 0);
}
