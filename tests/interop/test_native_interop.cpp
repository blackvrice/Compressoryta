// 상호운용성: 공식 라이브러리 API (zstd · lz4 · lz4frame · zlib) 와 양방향 교차 검증.
// Compressoryta 가 만든 표준 형식을 공식 라이브러리가 풀고, 공식 라이브러리가 만든 데이터를 Compressoryta 가 푼다.
// (같은 vendored 소스를 쓰지만 Compressoryta wrapper 의 프레이밍 · 옵션 · 스트림 처리를 독립적으로 검증한다.
//  외부 도구 · 다른 구현 (python zstd/zlib-ng, GNU gzip) 과의 교차 검증은 tests/interop/*.py · *.sh)

#include <cstring>

#include "TestUtil.hpp"

#if defined(CMPR_TEST_HAVE_ZSTD)
#    define ZSTD_STATIC_LINKING_ONLY // ZSTD_writeSkippableFrame
#    include <zstd.h>
#endif
#if defined(CMPR_TEST_HAVE_LZ4)
#    include <lz4.h>
#    include <lz4frame.h>
#    include <lz4hc.h>
#endif
#if defined(CMPR_TEST_HAVE_ZLIB)
#    include <zlib.h>
// Z_PREFIX 는 compress → z_compress 같은 매크로를 정의한다 — compressoryta::compress 와 충돌하므로 해제
#    undef compress
#    undef uncompress
#endif

using namespace cmpr_test;

namespace {

std::vector<Bytes> datasets() {
    return {Bytes{}, toBytes("x"), textBytes(1000), jsonBytes(300000), randomBytes(70000), repeatedBytes(1 << 20)};
}

} // namespace

#if defined(CMPR_TEST_HAVE_ZSTD)
TEST_CASE("interop: zstd <-> official libzstd") {
    for (const auto& data : datasets()) {
        CAPTURE(data.size());
        for (int level : {1, 3, 19, -5}) {
            // Compressoryta → ZSTD_decompress
            auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Zstd, .level = level,
                                                                  .includeChecksum = true});
            REQUIRE(packed.has_value());
            CHECK(ZSTD_getFrameContentSize(packed->data(), packed->size()) == data.size());
            Bytes out(data.size() + 1);
            const size_t r = ZSTD_decompress(out.data(), out.size(), packed->data(), packed->size());
            REQUIRE_FALSE(ZSTD_isError(r));
            CHECK(r == data.size());
            out.resize(r);
            CHECK(out == data);
        }
        // ZSTD_compress → Compressoryta
        Bytes official(ZSTD_compressBound(data.size()));
        const size_t n = ZSTD_compress(official.data(), official.size(), data.data(), data.size(), 6);
        REQUIRE_FALSE(ZSTD_isError(n));
        official.resize(n);
        auto plain = decompress(span(official), DecompressionOptions{.format = CompressionFormat::Zstd});
        REQUIRE(plain.has_value());
        CHECK(*plain == data);
    }
    // 공식 스트리밍 API (크기 미기록 · 체크섬) → Compressoryta
    const Bytes data = jsonBytes(500000);
    ZSTD_CCtx* cctx = ZSTD_createCCtx();
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
    Bytes out(ZSTD_compressBound(data.size()));
    ZSTD_inBuffer in{data.data(), data.size(), 0};
    ZSTD_outBuffer ob{out.data(), out.size(), 0};
    // e_continue 로 먼저 넣어야 크기가 기록되지 않는다 (처음부터 e_end 면 zstd 가 전체 크기를 안다)
    REQUIRE_FALSE(ZSTD_isError(ZSTD_compressStream2(cctx, &ob, &in, ZSTD_e_continue)));
    size_t rem = 0;
    do {
        rem = ZSTD_compressStream2(cctx, &ob, &in, ZSTD_e_end);
        REQUIRE_FALSE(ZSTD_isError(rem));
    } while (rem != 0);
    ZSTD_freeCCtx(cctx);
    out.resize(ob.pos);
    CHECK(ZSTD_getFrameContentSize(out.data(), out.size()) == ZSTD_CONTENTSIZE_UNKNOWN);
    auto cs = getContentSize(CompressionFormat::Zstd, span(out));
    REQUIRE(cs.has_value());
    CHECK_FALSE(cs->known);
    auto plain = decompress(span(out), DecompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(plain.has_value());
    CHECK(*plain == data);
}

TEST_CASE("interop: zstd skippable frame between frames is accepted") {
    const Bytes a = textBytes(5000, 1);
    auto pa = compress(span(a), CompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(pa.has_value());
    Bytes skippable(8 + 16);
    const size_t w = ZSTD_writeSkippableFrame(skippable.data(), skippable.size(), "metadata-16bytes", 16, 0);
    REQUIRE_FALSE(ZSTD_isError(w));
    skippable.resize(w);
    Bytes cat = skippable;
    cat.insert(cat.end(), pa->begin(), pa->end());
    cat.insert(cat.end(), skippable.begin(), skippable.end());
    auto plain = decompress(span(cat), DecompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE_MESSAGE(plain.has_value(), plain.error().describe());
    CHECK(*plain == a);
}
#endif

#if defined(CMPR_TEST_HAVE_LZ4)
TEST_CASE("interop: LZ4 Block <-> official liblz4") {
    for (const auto& data : datasets()) {
        CAPTURE(data.size());
        for (int level : {0, -10, 9}) {
            auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Lz4Block, .level = level});
            REQUIRE(packed.has_value());
            Bytes out(data.size() + 1); // +1: 빈 데이터에서도 nullptr 이 아닌 dst (liblz4 는 nullptr 산술을 한다)
            const int r = LZ4_decompress_safe(reinterpret_cast<const char*>(packed->data()),
                                              reinterpret_cast<char*>(out.data()), static_cast<int>(packed->size()),
                                              static_cast<int>(data.size()));
            CHECK(r == static_cast<int>(data.size()));
            out.resize(data.size());
            CHECK(out == data);
        }
        Bytes official(static_cast<usize>(LZ4_compressBound(static_cast<int>(data.size()))) + 1);
        const int n = LZ4_compress_HC(reinterpret_cast<const char*>(data.data()), reinterpret_cast<char*>(official.data()),
                                      static_cast<int>(data.size()), static_cast<int>(official.size()), 9);
        REQUIRE(n > 0);
        official.resize(static_cast<usize>(n));
        auto plain = decompress(span(official), DecompressionOptions{.format = CompressionFormat::Lz4Block,
                                                                     .expectedSize = data.size()});
        REQUIRE(plain.has_value());
        CHECK(*plain == data);
    }
}

TEST_CASE("interop: LZ4 Frame <-> official lz4frame") {
    for (const auto& data : datasets()) {
        CAPTURE(data.size());
        auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Lz4Frame,
                                                              .includeChecksum = true});
        REQUIRE(packed.has_value());
        LZ4F_dctx* dctx = nullptr;
        REQUIRE_FALSE(LZ4F_isError(LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION)));
        Bytes out(data.size() + 16);
        size_t srcPos = 0;
        size_t dstPos = 0;
        size_t hint = 1;
        while (srcPos < packed->size() && hint != 0) {
            size_t dstSize = out.size() - dstPos;
            size_t srcSize = packed->size() - srcPos;
            hint = LZ4F_decompress(dctx, out.data() + dstPos, &dstSize, packed->data() + srcPos, &srcSize, nullptr);
            REQUIRE_FALSE(LZ4F_isError(hint));
            srcPos += srcSize;
            dstPos += dstSize;
        }
        LZ4F_freeDecompressionContext(dctx);
        CHECK(hint == 0);
        CHECK(srcPos == packed->size());
        out.resize(dstPos);
        CHECK(out == data);

        // 공식 LZ4F_compressFrame (독립 블록 · 블록 체크섬 · 4 MiB 블록) → Compressoryta
        LZ4F_preferences_t prefs{};
        prefs.frameInfo.blockSizeID = LZ4F_max4MB;
        prefs.frameInfo.blockMode = LZ4F_blockIndependent;
        prefs.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
        prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
        Bytes official(LZ4F_compressFrameBound(data.size(), &prefs));
        const size_t n = LZ4F_compressFrame(official.data(), official.size(), data.data(), data.size(), &prefs);
        REQUIRE_FALSE(LZ4F_isError(n));
        official.resize(n);
        auto plain = decompress(span(official), DecompressionOptions{.format = CompressionFormat::Lz4Frame});
        REQUIRE_MESSAGE(plain.has_value(), plain.error().describe());
        CHECK(*plain == data);
    }
}
#endif

#if defined(CMPR_TEST_HAVE_ZLIB)
namespace {

Bytes zlibInflate(const Bytes& in, int windowBits, usize expected) {
    z_stream zs{};
    REQUIRE(inflateInit2(&zs, windowBits) == Z_OK);
    Bytes out(expected + 16);
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(in.data()));
    zs.avail_in = static_cast<uInt>(in.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    const int r = inflate(&zs, Z_FINISH);
    CHECK(r == Z_STREAM_END);
    CHECK(zs.avail_in == 0);
    out.resize(zs.total_out);
    inflateEnd(&zs);
    return out;
}

Bytes zlibDeflate(const Bytes& in, int windowBits, int level) {
    z_stream zs{};
    REQUIRE(deflateInit2(&zs, level, Z_DEFLATED, windowBits, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    Bytes out(deflateBound(&zs, static_cast<uLong>(in.size())) + 32);
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(in.data()));
    zs.avail_in = static_cast<uInt>(in.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&zs, Z_FINISH) == Z_STREAM_END);
    out.resize(zs.total_out);
    deflateEnd(&zs);
    return out;
}

} // namespace

TEST_CASE("interop: DEFLATE family <-> official zlib") {
    struct W {
        CompressionFormat f;
        int bits;
    };
    for (const W w : {W{CompressionFormat::DeflateRaw, -15}, W{CompressionFormat::Zlib, 15},
                      W{CompressionFormat::Gzip, 31}}) {
        for (const auto& data : datasets()) {
            CAPTURE(formatName(w.f));
            CAPTURE(data.size());
            auto packed = compress(span(data), CompressionOptions{.format = w.f, .level = 9});
            REQUIRE(packed.has_value());
            CHECK(zlibInflate(*packed, w.bits, data.size()) == data);
            const Bytes official = zlibDeflate(data, w.bits, 1);
            auto plain = decompress(span(official), DecompressionOptions{.format = w.f});
            REQUIRE(plain.has_value());
            CHECK(*plain == data);
        }
    }
    // gzip 헤더: 결정적 (MTIME 0, OS 255) — 같은 입력은 같은 출력
    const Bytes d = textBytes(1000);
    auto g = compress(span(d), CompressionOptions{.format = CompressionFormat::Gzip});
    REQUIRE(g.has_value());
    REQUIRE(g->size() > 18);
    CHECK((*g)[0] == std::byte{0x1F});
    CHECK((*g)[1] == std::byte{0x8B});
    CHECK((*g)[2] == std::byte{0x08});
    CHECK((*g)[4] == std::byte{0});
    CHECK((*g)[9] == std::byte{0xFF});
    // trailer: CRC32 (LE) 는 우리 Checksum 과 같다
    const u64 crc = *computeChecksum(ChecksumType::Crc32, span(d));
    u32 stored = 0;
    for (int i = 0; i < 4; ++i) {
        stored |= static_cast<u32>((*g)[g->size() - 8 + static_cast<usize>(i)]) << (8 * i);
    }
    CHECK(stored == crc);
}

TEST_CASE("interop: gzip with header fields (FNAME, FEXTRA, FHCRC) is accepted") {
    const Bytes data = textBytes(4000);
    z_stream zs{};
    REQUIRE(deflateInit2(&zs, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) == Z_OK);
    gz_header head{};
    char name[] = "file.txt";
    unsigned char extra[] = {'A', 'B', 2, 0, 'x', 'y'};
    head.name = reinterpret_cast<Bytef*>(name);
    head.extra = extra;
    head.extra_len = sizeof(extra);
    head.hcrc = 1;
    head.time = 1700000000;
    head.os = 3;
    REQUIRE(deflateSetHeader(&zs, &head) == Z_OK);
    Bytes out(deflateBound(&zs, static_cast<uLong>(data.size())) + 64);
    zs.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(data.data()));
    zs.avail_in = static_cast<uInt>(data.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    REQUIRE(deflate(&zs, Z_FINISH) == Z_STREAM_END);
    out.resize(zs.total_out);
    deflateEnd(&zs);
    auto plain = decompress(span(out), DecompressionOptions{.format = CompressionFormat::Gzip});
    REQUIRE(plain.has_value());
    CHECK(*plain == data);
    auto detected = detectFormat(span(out));
    REQUIRE(detected.has_value());
    CHECK(*detected == CompressionFormat::Gzip);
}
#endif
