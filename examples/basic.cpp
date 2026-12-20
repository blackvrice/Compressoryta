// 가장 기본: 메모리 데이터 압축 → 해제 → 비교.
#include <cstdio>
#include <string>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

int main() {
    std::string text;
    for (int i = 0; i < 2000; ++i) {
        text += "Compressoryta compresses game assets, network packets and logs. ";
    }

    cmpr::CompressionOptions options;          // 기본: Zstandard, codec 기본 수준
    if (!cmpr::isFormatSupported(options.format)) {
        options.format = cmpr::availableCodecs().back().format; // 최소 빌드 (zstd 없음)
    }
    cmpr::CompressionResult info;
    auto packed = cmpr::compress(cmpr::asBytes(text), options, &info);
    if (!packed) {
        std::fprintf(stderr, "compress failed: %s\n", packed.error().describe().c_str());
        return 1;
    }
    std::printf("%s level %d: %llu -> %llu bytes (ratio %.2f, saving %.1f%%)\n",
                std::string(cmpr::formatName(info.format)).c_str(), info.level,
                static_cast<unsigned long long>(info.inputSize), static_cast<unsigned long long>(info.outputSize),
                info.compressionRatio(), info.spaceSavingPercent());

    cmpr::DecompressionOptions dopt;
    dopt.format = options.format;              // 해제할 때 형식을 알려 준다 (또는 cmpr::detectFormat)
    auto plain = cmpr::decompress(*packed, dopt);
    if (!plain) {
        std::fprintf(stderr, "decompress failed: %s\n", plain.error().describe().c_str());
        return 1;
    }
    const bool same = plain->size() == text.size() &&
                      std::equal(plain->begin(), plain->end(), cmpr::asBytes(text).begin());
    std::printf("round trip: %s\n", same ? "identical" : "MISMATCH");
    return same ? 0 : 1;
}
