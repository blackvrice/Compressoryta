// Core · Registry · Profile · 옵션 검증

#include "TestUtil.hpp"

using namespace cmpr_test;

TEST_CASE("core: version matches the generated header") {
    const auto v = libraryVersion();
    CHECK(v.major == COMPRESSORYTA_VERSION_MAJOR);
    CHECK(v.minor == COMPRESSORYTA_VERSION_MINOR);
    CHECK(v.patch == COMPRESSORYTA_VERSION_PATCH);
    CHECK(v.string == COMPRESSORYTA_VERSION_STRING);
    CHECK(v.cAbiVersion == COMPRESSORYTA_C_ABI_VERSION);
}

TEST_CASE("core: error code names are stable") {
    CHECK(errorCodeName(ErrorCode::BufferTooSmall) == "BufferTooSmall");
    CHECK(errorCodeName(ErrorCode::LimitExceeded) == "LimitExceeded");
    CHECK(errorCodeName(static_cast<ErrorCode>(9999)) == "Unknown");
    Error e{ErrorCode::CorruptedData, "bad"};
    CHECK(e.describe() == "CorruptedData: bad");
}

TEST_CASE("registry: store is always available and names round trip") {
    CHECK(isFormatSupported(CompressionFormat::Store));
    for (u32 id = 0; id < kFormatIdCount; ++id) {
        const auto f = static_cast<CompressionFormat>(id);
        const auto back = formatFromName(formatName(f));
        REQUIRE(back.has_value());
        CHECK(*back == f);
        CHECK(formatFromId(id) == f);
    }
    CHECK_FALSE(formatFromId(kFormatIdCount).has_value());
    CHECK(formatFromName("ZSTANDARD") == CompressionFormat::Zstd);
    CHECK(formatFromName("gz") == CompressionFormat::Gzip);
    CHECK_FALSE(formatFromName("brotli").has_value());
    CHECK(algorithmOf(CompressionFormat::Gzip) == CompressionAlgorithm::Deflate);
    CHECK(algorithmOf(CompressionFormat::Lz4Block) == CompressionAlgorithm::Lz4);
}

TEST_CASE("registry: codec info is consistent with support") {
    for (const auto& c : availableCodecs()) {
        CHECK(isFormatSupported(c.format));
        CHECK(c.minLevel <= c.defaultLevel);
        CHECK(c.defaultLevel <= c.maxLevel);
        CHECK_FALSE(c.name.empty());
        CHECK_FALSE(c.libraryVersion.empty());
        auto info = codecInfo(c.format);
        REQUIRE(info.has_value());
        CHECK(info->name == c.name);
    }
    auto bad = codecInfo(static_cast<CompressionFormat>(200));
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == ErrorCode::UnsupportedFormat);
}

TEST_CASE("registry: detectFormat recognizes magic numbers") {
    const u8 zstd[] = {0x28, 0xB5, 0x2F, 0xFD, 0x00};
    const u8 lz4[] = {0x04, 0x22, 0x4D, 0x18, 0x00};
    const u8 gz[] = {0x1F, 0x8B, 0x08, 0x00};
    const u8 zl[] = {0x78, 0x9C};
    const u8 junk[] = {0x00, 0x01, 0x02, 0x03};
    CHECK(detectFormat(asBytes(zstd, sizeof(zstd))) == CompressionFormat::Zstd);
    CHECK(detectFormat(asBytes(lz4, sizeof(lz4))) == CompressionFormat::Lz4Frame);
    CHECK(detectFormat(asBytes(gz, sizeof(gz))) == CompressionFormat::Gzip);
    CHECK(detectFormat(asBytes(zl, sizeof(zl))) == CompressionFormat::Zlib);
    CHECK_FALSE(detectFormat(asBytes(junk, sizeof(junk))).has_value());
    CHECK_FALSE(detectFormat({}).has_value());
}

TEST_CASE("registry: detectFormat identifies real compressed output") {
    const Bytes data = textBytes(4096);
    for (const auto f : formats()) {
        auto info = codecInfo(f);
        REQUIRE(info.has_value());
        if (!info->capabilities.hasMagic) {
            continue;
        }
        CompressionOptions o;
        o.format = f;
        auto packed = compress(span(data), o);
        REQUIRE(packed.has_value());
        CAPTURE(formatName(f));
        CHECK(detectFormat(span(*packed)) == f);
    }
}

TEST_CASE("options: level outside the codec range is rejected") {
    for (const auto& c : availableCodecs()) {
        CompressionOptions o;
        o.format = c.format;
        o.level = c.maxLevel + 1;
        auto r = compress(span(textBytes(100)), o);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::InvalidArgument);
        o.level = c.minLevel - 1;
        r = compress(span(textBytes(100)), o);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::InvalidArgument);
    }
}

TEST_CASE("options: unknown format id is UnsupportedFormat") {
    CompressionOptions o;
    o.format = static_cast<CompressionFormat>(77);
    auto r = compress(span(textBytes(10)), o);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::UnsupportedFormat);
    DecompressionOptions d;
    d.format = static_cast<CompressionFormat>(77);
    auto r2 = decompress(span(textBytes(10)), d);
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().code == ErrorCode::UnsupportedFormat);
}

TEST_CASE("options: includeChecksum on a format without checksums is rejected") {
    CompressionOptions o;
    o.format = CompressionFormat::Store;
    o.includeChecksum = true;
    auto r = compress(span(textBytes(10)), o);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("options: overlapping input and output buffers are rejected") {
    Bytes buf = textBytes(4096);
    buf.resize(16384);
    CompressionOptions o;
    o.format = CompressionFormat::Store;
    auto r = compress(ConstByteSpan(buf.data(), 4096), ByteSpan(buf.data() + 100, 8000), o);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::InvalidArgument);
    DecompressionOptions d;
    d.format = CompressionFormat::Store;
    auto r2 = decompress(ConstByteSpan(buf.data(), 4096), ByteSpan(buf.data() + 4000, 8000), d);
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("options: half-set allocator is rejected") {
    ContextOptions co;
    co.allocator.allocate = [](void*, usize n) { return std::malloc(n); };
    CompressionContext ctx(co);
    auto r = ctx.compress(span(textBytes(10)), CompressionOptions{.format = CompressionFormat::Store});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::InvalidArgument);
}

TEST_CASE("bound: compressBound is enough for incompressible data") {
    const Bytes data = randomBytes(100000, 5);
    for (const auto f : formats()) {
        CAPTURE(formatName(f));
        auto b = compressBound(f, data.size());
        REQUIRE(b.has_value());
        CHECK(*b >= data.size());
        Bytes out(static_cast<usize>(*b));
        CompressionOptions o;
        o.format = f;
        o.includeChecksum = f == CompressionFormat::Zstd || f == CompressionFormat::Lz4Frame;
        auto r = compress(span(data), out, o);
        REQUIRE(r.has_value());
        CHECK(r->outputSize <= *b);
    }
}

TEST_CASE("profile: every fixed profile resolves to a usable codec") {
    for (u32 p = 0; p <= static_cast<u32>(CompressionProfile::Distribution); ++p) {
        const auto profile = static_cast<CompressionProfile>(p);
        CAPTURE(profileName(profile));
        auto o = optionsForProfile(profile);
        if (profile != CompressionProfile::None && formats().size() == 1) {
            // Store 만 있는 최소 빌드: 압축 profile 은 쓸 codec 이 없다
            REQUIRE_FALSE(o.has_value());
            CHECK(o.error().code == ErrorCode::UnsupportedFormat);
            continue;
        }
        REQUIRE(o.has_value());
        CHECK(isFormatSupported(o->format));
        CHECK(profileFromName(profileName(profile)) == profile);
        const Bytes data = jsonBytes(20000);
        auto packed = compress(span(data), *o);
        REQUIRE(packed.has_value());
        auto plain = decompress(span(*packed), decompressOptionsFor(o->format, data.size()));
        REQUIRE(plain.has_value());
        CHECK(*plain == data);
    }
    CHECK(optionsForProfile(CompressionProfile::None)->format == CompressionFormat::Store);
}

TEST_CASE("profile: Auto is not implemented in 0.1.0 and says so") {
    auto o = optionsForProfile(CompressionProfile::Auto);
    REQUIRE_FALSE(o.has_value());
    CHECK(o.error().code == ErrorCode::UnsupportedOperation);
    CHECK(profileFromName("auto") == CompressionProfile::Auto);
    CHECK(profileFromName("game-asset") == CompressionProfile::GameAsset);
}

TEST_CASE("result: ratio and space saving never divide by zero") {
    CompressionResult r;
    CHECK(r.compressionRatio() == 0.0);
    CHECK(r.spaceSavingPercent() == 0.0);
    r.inputSize = 1000;
    r.outputSize = 250;
    CHECK(r.compressionRatio() == doctest::Approx(4.0));
    CHECK(r.spaceSavingPercent() == doctest::Approx(75.0));
    r.outputSize = 1100;
    CHECK(r.spaceSavingPercent() == doctest::Approx(-10.0));
}

TEST_CASE("limits: defaults are safe and documented") {
    const ResourceLimits d = ResourceLimits::defaults();
    CHECK(d.maxOutputSize == 1 * kGiB);
    CHECK(d.maxMemoryUsage == 512 * kMiB);
    CHECK(d.maxWindowSize == 128 * kMiB);
    CHECK(d.maxCompressionRatio == 0.0);
    CHECK(ResourceLimits::forFiles().maxOutputSize == kUnlimited);
    CHECK(ResourceLimits::unlimited().maxMemoryUsage == kUnlimited);
}

TEST_CASE("context: statistics count calls and bytes") {
    CompressionContext ctx;
    const Bytes data = textBytes(50000);
    CompressionOptions o;
    o.format = isFormatSupported(CompressionFormat::Zstd) ? CompressionFormat::Zstd : CompressionFormat::Store;
    auto packed = ctx.compress(span(data), o);
    REQUIRE(packed.has_value());
    DecompressionOptions d;
    d.format = o.format;
    auto plain = ctx.decompress(span(*packed), d);
    REQUIRE(plain.has_value());
    if (o.format != CompressionFormat::Store) {
        auto bad = ctx.decompress(span(textBytes(7)), d); // 실패한 호출은 failedCalls 로만 센다
        CHECK_FALSE(bad.has_value());
    }
    const auto s = ctx.statistics();
    CHECK(s.compressCalls == 1);
    CHECK(s.decompressCalls == 1);
    CHECK(s.compressInputBytes == data.size());
    CHECK(s.decompressOutputBytes == data.size());
    CHECK(s.compressOutputBytes == packed->size());
    if (o.format != CompressionFormat::Store) {
        CHECK(s.failedCalls == 1);
        CHECK(s.peakMemoryUsage > 0);
        CHECK(s.allocationCount > 0);
    }
    ctx.resetStatistics();
    CHECK(ctx.statistics().compressCalls == 0);
}

TEST_CASE("context: moved-from context reports an error instead of crashing") {
    CompressionContext a;
    CompressionContext b(std::move(a));
    auto r = a.compress(span(textBytes(10)), CompressionOptions{}); // NOLINT(bugprone-use-after-move)
    REQUIRE_FALSE(r.has_value());
    auto ok = b.compress(span(textBytes(10)), CompressionOptions{.format = CompressionFormat::Store});
    CHECK(ok.has_value());
}
