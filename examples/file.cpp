// 파일 압축 · 해제: 진행률, 덮어쓰기 정책, 안전한 출력 (실패 시 불완전한 파일을 남기지 않는다).
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;
namespace fs = std::filesystem;

int main() {
    const fs::path dir = fs::temp_directory_path() / "compressoryta-example-file";
    fs::create_directories(dir);
    const fs::path input = dir / "save-game.dat";
    {
        std::ofstream out(input, std::ios::binary);
        for (int i = 0; i < 200000; ++i) {
            out << "entity " << i % 977 << " hp=" << (i * 7) % 100 << " pos=(" << i % 640 << "," << i % 480 << ")\n";
        }
    }
    const auto format = cmpr::isFormatSupported(cmpr::CompressionFormat::Gzip) ? cmpr::CompressionFormat::Gzip
                                                                               : cmpr::CompressionFormat::Store;
    const fs::path packed = dir / "save-game.dat.gz";
    const fs::path restored = dir / "save-game.restored";

    cmpr::FileOptions fo;
    fo.overwrite = true; // 기본은 false: 기존 파일이 있으면 FileExists
    int lastPercent = -1;
    fo.onProgress = [&](const cmpr::FileProgress& p) {
        const int pct = p.totalInput == 0 ? 100 : static_cast<int>(p.bytesRead * 100 / p.totalInput);
        if (pct / 25 != lastPercent / 25) {
            std::printf("  progress %3d%%\n", pct);
            lastPercent = pct;
        }
        return true; // false 를 돌려주면 취소 — 출력 파일은 만들어지지 않는다
    };

    cmpr::CompressionOptions co;
    co.format = format;
    auto c = cmpr::compressFile(input, packed, co, fo);
    if (!c) {
        std::fprintf(stderr, "%s\n", c.error().describe().c_str());
        return 1;
    }
    std::printf("compressed %llu -> %llu bytes in %.3f s\n", static_cast<unsigned long long>(c->inputSize),
                static_cast<unsigned long long>(c->outputSize), c->seconds);

    fo.onProgress = nullptr;
    cmpr::DecompressionOptions dopt;
    dopt.format = format;
    dopt.limits = cmpr::ResourceLimits::forFiles();
    auto d = cmpr::decompressFile(packed, restored, dopt, fo);
    if (!d) {
        std::fprintf(stderr, "%s\n", d.error().describe().c_str());
        return 1;
    }
    const bool same = fs::file_size(input) == fs::file_size(restored);
    std::printf("decompressed %llu bytes: %s\n", static_cast<unsigned long long>(d->outputSize),
                same ? "same size as original" : "SIZE MISMATCH");

    // 덮어쓰기 보호
    auto again = cmpr::compressFile(input, packed, co); // overwrite = false
    std::printf("second compress without overwrite: %s\n",
                again ? "unexpected success" : std::string(cmpr::errorCodeName(again.error().code)).c_str());
    fs::remove_all(dir);
    return same && !again ? 0 : 1;
}
