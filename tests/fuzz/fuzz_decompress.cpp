// 해제 fuzz 대상. libFuzzer (-fsanitize=fuzzer, CMPR_LIBFUZZER) 로도, 단독 실행 파일로도 빌드된다.
// 단독 실행: 정상 압축 데이터를 무작위로 변형해 모든 형식 · 메모리 · 스트림 경로에 넣는다 (결정적 seed).
//   compressoryta_fuzz [iterations] [seed]
// 성공 조건: 충돌 · 무한 반복 · 메모리 오류 없이 오류 코드 또는 성공을 돌려준다 (sanitizer 빌드에서 의미가 크다).

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

namespace {

void runOne(cmpr::CompressionFormat f, const std::byte* data, size_t size) {
    cmpr::DecompressionOptions d;
    d.format = f;
    d.limits.maxOutputSize = 8 * cmpr::kMiB;
    d.limits.maxMemoryUsage = 64 * cmpr::kMiB;
    d.limits.maxWindowSize = 8 * cmpr::kMiB;
    if (f == cmpr::CompressionFormat::Lz4Block) {
        d.expectedSize = 1 << 16;
    }
    const cmpr::ConstByteSpan in(data, size);
    (void)cmpr::decompress(in, d);
    (void)cmpr::getContentSize(f, in);
    (void)cmpr::detectFormat(in);
    std::vector<std::byte> small(37);
    (void)cmpr::decompress(in, small, d);
    if (f == cmpr::CompressionFormat::Lz4Block) {
        return;
    }
    auto ds = cmpr::DecompressionStream::create(d);
    if (!ds) {
        return;
    }
    std::vector<std::byte> out(1000);
    size_t pos = 0;
    for (int guard = 0; guard < 1000000; ++guard) {
        const size_t chunk = std::min<size_t>(size - pos, 1 + (guard % 97));
        auto st = ds->update(cmpr::ConstByteSpan(data + pos, chunk), out);
        if (!st) {
            return;
        }
        pos += st->bytesConsumed;
        if (st->status != cmpr::StreamStatus::NeedOutput && pos == size) {
            break;
        }
        if (st->status != cmpr::StreamStatus::NeedOutput && st->bytesConsumed == 0 && st->bytesProduced == 0 &&
            chunk > 0) {
            break; // 뒤 데이터 앞에서 멈춤
        }
    }
    (void)ds->finish();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size == 0) {
        return 0;
    }
    // 첫 바이트로 형식 선택
    const auto codecs = cmpr::availableCodecs();
    const auto f = codecs[data[0] % codecs.size()].format;
    runOne(f, reinterpret_cast<const std::byte*>(data + 1), size - 1);
    return 0;
}

#if !defined(CMPR_LIBFUZZER)
int main(int argc, char** argv) {
    const long iterations = argc > 1 ? std::atol(argv[1]) : 3000;
    const unsigned seed = argc > 2 ? static_cast<unsigned>(std::atol(argv[2])) : 20261219u;
    std::mt19937 rng(seed);
    std::vector<std::byte> text(200000);
    for (size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<std::byte>("compressoryta fuzz corpus text 0123456789\n"[(i * 7 + i / 13) % 42]);
    }
    long runs = 0;
    for (const auto& c : cmpr::availableCodecs()) {
        for (int variant = 0; variant < 2; ++variant) {
            cmpr::CompressionOptions co;
            co.format = c.format;
            co.includeChecksum = variant == 1 && c.capabilities.checksumOptional;
            const size_t n = variant == 0 ? 70000 : 3000;
            auto packed = cmpr::compress(cmpr::ConstByteSpan(text.data(), n), co);
            if (!packed) {
                std::fprintf(stderr, "seed compress failed: %s\n", packed.error().describe().c_str());
                return 1;
            }
            for (long it = 0; it < iterations / 4; ++it) {
                std::vector<std::byte> m = *packed;
                switch (rng() % 5) {
                case 0: // 비트 뒤집기
                    for (unsigned k = 0, e = 1 + rng() % 8; k < e && !m.empty(); ++k) {
                        m[rng() % m.size()] ^= static_cast<std::byte>(1u << (rng() % 8));
                    }
                    break;
                case 1: // 자르기
                    m.resize(rng() % (m.size() + 1));
                    break;
                case 2: // 무작위 바이트로 덮기
                    for (unsigned k = 0, e = 1 + rng() % 32; k < e && !m.empty(); ++k) {
                        m[rng() % m.size()] = static_cast<std::byte>(rng());
                    }
                    break;
                case 3: { // 구간 복제 (이어 붙이기 · 반복)
                    if (!m.empty()) {
                        const size_t a = rng() % m.size();
                        const size_t len = std::min<size_t>(m.size() - a, rng() % 256);
                        std::vector<std::byte> piece(m.begin() + static_cast<std::ptrdiff_t>(a),
                                                     m.begin() + static_cast<std::ptrdiff_t>(a + len));
                        m.insert(m.begin() + static_cast<std::ptrdiff_t>(rng() % (m.size() + 1)), piece.begin(),
                                 piece.end());
                    }
                    break;
                }
                default: // 헤더 영역 집중
                    for (unsigned k = 0; k < 3 && !m.empty(); ++k) {
                        m[rng() % std::min<size_t>(m.size(), 24)] = static_cast<std::byte>(rng());
                    }
                    break;
                }
                runOne(c.format, m.data(), m.size());
                ++runs;
            }
        }
    }
    // 순수 무작위 입력
    for (long it = 0; it < iterations / 4; ++it) {
        std::vector<uint8_t> r(rng() % 4096);
        for (auto& b : r) {
            b = static_cast<uint8_t>(rng());
        }
        LLVMFuzzerTestOneInput(r.data(), r.size());
        ++runs;
    }
    std::printf("fuzz: %ld inputs, no crash\n", runs);
    return 0;
}
#endif
