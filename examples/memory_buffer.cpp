// 사용자 버퍼: compressBound 로 출력 버퍼를 준비하고, Context 를 재사용하며, 버퍼 부족을 처리한다.
#include <cstdio>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

int main() {
    std::vector<std::byte> input(256 * 1024);
    for (std::size_t i = 0; i < input.size(); ++i) {
        input[i] = static_cast<std::byte>((i * 31) % 251 < 200 ? 'a' + (i % 7) : i & 0xFF);
    }

    cmpr::CompressionContext ctx; // 여러 번 쓰면 codec 상태를 재사용한다 (스레드마다 하나)
    for (const auto& codec : cmpr::availableCodecs()) {
        cmpr::CompressionOptions opt;
        opt.format = codec.format;
        auto bound = cmpr::compressBound(codec.format, input.size(), opt);
        if (!bound) {
            return 1;
        }
        std::vector<std::byte> packed(static_cast<std::size_t>(*bound)); // 최악의 경우에도 충분
        auto r = ctx.compress(input, packed, opt);
        if (!r) {
            std::fprintf(stderr, "%s\n", r.error().describe().c_str());
            return 1;
        }
        packed.resize(static_cast<std::size_t>(r->outputSize));

        cmpr::DecompressionOptions dopt;
        dopt.format = codec.format;
        dopt.expectedSize = input.size(); // LZ4 Block 은 원본 크기가 필요하다 (다른 형식에서는 검증용)
        std::vector<std::byte> out(input.size());
        auto d = ctx.decompress(packed, out, dopt);
        if (!d || out != input) {
            std::fprintf(stderr, "%s: round trip failed\n", std::string(codec.name).c_str());
            return 1;
        }

        // 너무 작은 출력 버퍼 → BufferTooSmall (부분 결과를 성공으로 돌려주지 않는다)
        std::vector<std::byte> tiny(input.size() / 2);
        auto small = ctx.decompress(packed, tiny, dopt);
        std::printf("%-10s bound %7llu  compressed %7zu  small-buffer: %s\n", std::string(codec.name).c_str(),
                    static_cast<unsigned long long>(*bound), packed.size(),
                    small ? "unexpected success" : std::string(cmpr::errorCodeName(small.error().code)).c_str());
    }
    const auto& s = ctx.statistics();
    std::printf("context: %llu compress calls, peak codec memory %llu bytes, %llu allocations\n",
                static_cast<unsigned long long>(s.compressCalls), static_cast<unsigned long long>(s.peakMemoryUsage),
                static_cast<unsigned long long>(s.allocationCount));
    return 0;
}
