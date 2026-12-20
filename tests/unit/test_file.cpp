// 파일 압축 · 해제

#include "TestUtil.hpp"

using namespace cmpr_test;
namespace fs = std::filesystem;

namespace {

bool hasTempFiles(const fs::path& dir) {
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().filename().string().find(".cmpr-tmp-") != std::string::npos) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("file: round trip for every streaming format") {
    TempDir dir("file-rt");
    const Bytes data = jsonBytes(3 << 20);
    writeFile(dir / "in.json", data);
    for (const auto f : streamingFormats()) {
        CAPTURE(formatName(f));
        const auto packedPath = dir / ("out." + std::string(formatName(f)));
        const auto plainPath = dir / ("back." + std::string(formatName(f)));
        FileOptions fo;
        fo.bufferSize = 64 * 1024;
        auto c = compressFile(dir / "in.json", packedPath, CompressionOptions{.format = f}, fo);
        REQUIRE_MESSAGE(c.has_value(), c.error().describe());
        CHECK(c->inputSize == data.size());
        CHECK(c->outputSize == fs::file_size(packedPath));
        auto d = decompressFile(packedPath, plainPath, DecompressionOptions{.format = f}, fo);
        REQUIRE_MESSAGE(d.has_value(), d.error().describe());
        CHECK(d->outputSize == data.size());
        CHECK(readFile(plainPath) == data);
        // 파일 결과는 메모리 API 로도 읽힌다
        auto mem = decompress(span(readFile(packedPath)), DecompressionOptions{.format = f});
        REQUIRE(mem.has_value());
        CHECK(*mem == data);
    }
    CHECK_FALSE(hasTempFiles(dir.path()));
}

TEST_CASE("file: empty file round trip") {
    TempDir dir("file-empty");
    writeFile(dir / "empty", {});
    for (const auto f : streamingFormats()) {
        CAPTURE(formatName(f));
        REQUIRE(compressFile(dir / "empty", dir / "e.c", CompressionOptions{.format = f},
                             FileOptions{.overwrite = true})
                    .has_value());
        REQUIRE(decompressFile(dir / "e.c", dir / "e.d", DecompressionOptions{.format = f},
                               FileOptions{.overwrite = true})
                    .has_value());
        CHECK(readFile(dir / "e.d").empty());
    }
}

TEST_CASE("file: existing output requires overwrite and the original is kept") {
    TempDir dir("file-ow");
    const Bytes data = textBytes(10000);
    writeFile(dir / "in", data);
    writeFile(dir / "out", toBytes("old"));
    const auto f = streamingFormats().back();
    auto r = compressFile(dir / "in", dir / "out", CompressionOptions{.format = f});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::FileExists);
    CHECK(readFile(dir / "out") == toBytes("old"));
    auto ok = compressFile(dir / "in", dir / "out", CompressionOptions{.format = f}, FileOptions{.overwrite = true});
    REQUIRE(ok.has_value());
    CHECK(readFile(dir / "in") == data); // 원본 유지
    CHECK(readFile(dir / "out") != toBytes("old"));
}

TEST_CASE("file: path errors") {
    TempDir dir("file-err");
    writeFile(dir / "in", textBytes(100));
    const auto f = streamingFormats().back();
    auto missing = compressFile(dir / "nope", dir / "out", CompressionOptions{.format = f});
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().code == ErrorCode::NotFound);
    auto same = compressFile(dir / "in", dir / "in", CompressionOptions{.format = f}, FileOptions{.overwrite = true});
    REQUIRE_FALSE(same.has_value());
    CHECK(same.error().code == ErrorCode::InvalidArgument);
    auto toDir = compressFile(dir / "in", dir.path(), CompressionOptions{.format = f}, FileOptions{.overwrite = true});
    REQUIRE_FALSE(toDir.has_value());
    auto fromDir = compressFile(dir.path(), dir / "out", CompressionOptions{.format = f});
    REQUIRE_FALSE(fromDir.has_value());
    auto noParent = compressFile(dir / "in", dir / "no" / "such" / "out", CompressionOptions{.format = f});
    REQUIRE_FALSE(noParent.has_value());
    CHECK(noParent.error().code == ErrorCode::IoError);
    CHECK_FALSE(hasTempFiles(dir.path()));
}

TEST_CASE("file: corrupted input leaves no output and no temp file") {
    TempDir dir("file-bad");
    const Bytes data = textBytes(200000);
    writeFile(dir / "in", data);
    for (const auto f : streamingFormats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        REQUIRE(compressFile(dir / "in", dir / "c", CompressionOptions{.format = f}, FileOptions{.overwrite = true})
                    .has_value());
        Bytes packed = readFile(dir / "c");
        Bytes truncated(packed.begin(), packed.begin() + static_cast<std::ptrdiff_t>(packed.size() / 2));
        writeFile(dir / "t", truncated);
        std::error_code ec;
        fs::remove(dir / "d", ec);
        auto r = decompressFile(dir / "t", dir / "d", DecompressionOptions{.format = f});
        REQUIRE_FALSE(r.has_value());
        CHECK((r.error().code == ErrorCode::TruncatedInput || r.error().code == ErrorCode::CorruptedData));
        CHECK_FALSE(fs::exists(dir / "d"));
        CHECK_FALSE(hasTempFiles(dir.path()));
    }
}

TEST_CASE("file: failed decompress does not replace an existing output") {
    TempDir dir("file-keep");
    writeFile(dir / "garbage", toBytes("not compressed at all, really not"));
    writeFile(dir / "out", toBytes("precious"));
    const auto f = streamingFormats().back();
    if (f == CompressionFormat::Store) {
        return;
    }
    auto r = decompressFile(dir / "garbage", dir / "out", DecompressionOptions{.format = f},
                            FileOptions{.overwrite = true});
    REQUIRE_FALSE(r.has_value());
    CHECK(readFile(dir / "out") == toBytes("precious"));
}

TEST_CASE("file: progress callback and cancellation") {
    TempDir dir("file-progress");
    const Bytes data = randomBytes(2 << 20);
    writeFile(dir / "in", data);
    const auto f = streamingFormats().back();
    std::vector<FileProgress> seen;
    FileOptions fo;
    fo.bufferSize = 64 * 1024;
    fo.onProgress = [&](const FileProgress& p) {
        seen.push_back(p);
        return true;
    };
    REQUIRE(compressFile(dir / "in", dir / "out", CompressionOptions{.format = f}, fo).has_value());
    REQUIRE(seen.size() >= 2);
    for (usize i = 1; i < seen.size(); ++i) {
        CHECK(seen[i].bytesRead >= seen[i - 1].bytesRead);
    }
    CHECK(seen.back().bytesRead == data.size());
    CHECK(seen.back().totalInput == data.size());

    // 콜백으로 취소
    int calls = 0;
    fo.onProgress = [&](const FileProgress&) { return ++calls < 3; };
    auto r = compressFile(dir / "in", dir / "cancelled", CompressionOptions{.format = f}, fo);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::Cancelled);
    CHECK_FALSE(fs::exists(dir / "cancelled"));
    // 토큰으로 취소 (미리 취소됨)
    CancellationToken token;
    token.cancel();
    FileOptions fo2;
    fo2.cancellation = &token;
    auto r2 = decompressFile(dir / "out", dir / "cancelled2", DecompressionOptions{.format = f}, fo2);
    REQUIRE_FALSE(r2.has_value());
    CHECK(r2.error().code == ErrorCode::Cancelled);
    CHECK_FALSE(fs::exists(dir / "cancelled2"));
    CHECK_FALSE(hasTempFiles(dir.path()));
}

TEST_CASE("file: large file is streamed without output limit") {
    TempDir dir("file-large");
    const Bytes chunk = textBytes(1 << 20);
    {
        std::FILE* fp = nullptr;
#if defined(_WIN32)
        REQUIRE(_wfopen_s(&fp, (dir / "big").c_str(), L"wb") == 0);
#else
        fp = std::fopen((dir / "big").c_str(), "wb");
#endif
        REQUIRE(fp != nullptr);
        for (int i = 0; i < 40; ++i) {
            REQUIRE(std::fwrite(chunk.data(), 1, chunk.size(), fp) == chunk.size());
        }
        std::fclose(fp);
    }
    const auto f = isFormatSupported(CompressionFormat::Zstd) ? CompressionFormat::Zstd : streamingFormats().back();
    auto c = compressFile(dir / "big", dir / "big.c", CompressionOptions{.format = f});
    REQUIRE(c.has_value());
    // 메모리 기본 출력 제한 (1 GiB) 보다 작지만 파일 API 는 원래 무제한 — 제한을 낮춰 동작 확인
    DecompressionOptions d{.format = f};
    d.limits.maxOutputSize = 10 << 20;
    auto limited = decompressFile(dir / "big.c", dir / "big.d", d);
    REQUIRE_FALSE(limited.has_value());
    CHECK(limited.error().code == ErrorCode::LimitExceeded);
    CHECK_FALSE(fs::exists(dir / "big.d"));
    auto ok = decompressFile(dir / "big.c", dir / "big.d", DecompressionOptions{.format = f,
                                                                               .limits = ResourceLimits::forFiles()});
    REQUIRE(ok.has_value());
    CHECK(ok->outputSize == 40ull << 20);
    CHECK(fs::file_size(dir / "big.d") == 40ull << 20);
}

TEST_CASE("file: LZ4 Block is not a file format") {
    if (!isFormatSupported(CompressionFormat::Lz4Block)) {
        return;
    }
    TempDir dir("file-lz4b");
    writeFile(dir / "in", textBytes(100));
    auto r = compressFile(dir / "in", dir / "out", CompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == ErrorCode::UnsupportedOperation);
}
