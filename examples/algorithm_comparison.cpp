// 알고리즘 · 압축 수준 비교 (이 컴퓨터에서 실제로 측정한 값만 출력한다).
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

int main() {
    std::string json = "[";
    for (int i = 0; i < 20000; ++i) {
        json += "{\"id\":" + std::to_string(i) + ",\"name\":\"item_" + std::to_string(i % 300) +
                "\",\"price\":" + std::to_string((i * 37) % 1000) + ",\"tags\":[\"a\",\"b\"]},";
    }
    json += "]";
    const auto input = cmpr::asBytes(json);
    std::printf("input: %zu bytes of JSON\n", input.size());
    std::printf("%-10s %6s %10s %8s %12s %12s\n", "codec", "level", "size", "ratio", "comp MiB/s", "decomp MiB/s");

    cmpr::CompressionContext ctx;
    for (const auto& codec : cmpr::availableCodecs()) {
        std::vector<int> levels{codec.defaultLevel};
        if (codec.maxLevel > codec.defaultLevel) {
            levels.insert(levels.begin(), std::max(codec.minLevel, 1));
            levels.push_back(codec.maxLevel);
        }
        for (const int level : levels) {
            cmpr::CompressionOptions opt;
            opt.format = codec.format;
            opt.level = level;
            const auto t0 = std::chrono::steady_clock::now();
            cmpr::CompressionResult info;
            auto packed = ctx.compress(input, opt, &info);
            const auto t1 = std::chrono::steady_clock::now();
            if (!packed) {
                std::fprintf(stderr, "%s\n", packed.error().describe().c_str());
                return 1;
            }
            cmpr::DecompressionOptions d;
            d.format = codec.format;
            d.expectedSize = input.size();
            auto plain = ctx.decompress(*packed, d);
            const auto t2 = std::chrono::steady_clock::now();
            if (!plain || plain->size() != input.size()) {
                return 1;
            }
            const double mib = static_cast<double>(input.size()) / (1024.0 * 1024.0);
            std::printf("%-10s %6d %10llu %8.2f %12.1f %12.1f\n", std::string(codec.name).c_str(), level,
                        static_cast<unsigned long long>(info.outputSize), info.compressionRatio(),
                        mib / std::chrono::duration<double>(t1 - t0).count(),
                        mib / std::chrono::duration<double>(t2 - t1).count());
        }
    }
    return 0;
}
