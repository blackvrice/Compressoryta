// 설치 패키지 소비자 (C++): 버전 · 헤더 ABI 일치 · 모든 codec 왕복 · 스트림 · 파일.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

int main() {
    const auto v = cmpr::libraryVersion();
    if (v.major != COMPRESSORYTA_VERSION_MAJOR || v.minor != COMPRESSORYTA_VERSION_MINOR ||
        v.patch != COMPRESSORYTA_VERSION_PATCH) {
        std::fprintf(stderr, "header/library version mismatch\n");
        return 1;
    }
    std::string text;
    for (int i = 0; i < 5000; ++i) {
        text += "consumer test line " + std::to_string(i % 37) + "\n";
    }
    int failures = 0;
    for (const auto& c : cmpr::availableCodecs()) {
        cmpr::CompressionOptions o;
        o.format = c.format;
        auto packed = cmpr::compress(cmpr::asBytes(text), o);
        cmpr::DecompressionOptions d;
        d.format = c.format;
        d.expectedSize = text.size();
        auto plain = packed ? cmpr::decompress(*packed, d) : cmpr::Result<std::vector<std::byte>>(std::unexpected(packed.error()));
        const bool ok = plain && plain->size() == text.size() &&
                        std::equal(plain->begin(), plain->end(), cmpr::asBytes(text).begin());
        std::printf("%-10s %s\n", std::string(c.name).c_str(), ok ? "ok" : "FAILED");
        failures += ok ? 0 : 1;
        if (c.capabilities.streaming) {
            auto s = cmpr::CompressionStream::create(o);
            std::vector<std::byte> out(text.size() + 4096);
            if (!s) {
                ++failures;
                continue;
            }
            auto u = s->update(cmpr::asBytes(text), out);
            auto f = u ? s->finish(std::span(out).subspan(u->bytesProduced)) : cmpr::Result<cmpr::StreamStep>(std::unexpected(u.error()));
            if (!f || f->status != cmpr::StreamStatus::Finished) {
                ++failures;
                continue;
            }
            out.resize(u->bytesProduced + f->bytesProduced);
            auto back = cmpr::decompress(out, d);
            failures += (back && back->size() == text.size()) ? 0 : 1;
        }
    }
    // 파일 API
    const auto dir = std::filesystem::temp_directory_path() / "compressoryta-consumer";
    std::filesystem::create_directories(dir);
    {
        FILE* fp = std::fopen((dir / "in.txt").string().c_str(), "wb");
        std::fwrite(text.data(), 1, text.size(), fp);
        std::fclose(fp);
    }
    const auto f = cmpr::availableCodecs().back().format;
    cmpr::FileOptions fo;
    fo.overwrite = true;
    auto c = cmpr::compressFile(dir / "in.txt", dir / "in.c", cmpr::CompressionOptions{.format = f}, fo);
    auto d = c ? cmpr::decompressFile(dir / "in.c", dir / "out.txt", cmpr::DecompressionOptions{.format = f}, fo)
               : cmpr::Result<cmpr::FileResult>(std::unexpected(c.error()));
    if (!d || d->outputSize != text.size()) {
        std::fprintf(stderr, "file round trip failed\n");
        ++failures;
    }
    std::filesystem::remove_all(dir);
    std::printf("Compressoryta %.*s consumer: %d failure(s)\n", static_cast<int>(v.string.size()), v.string.data(),
                failures);
    return failures == 0 ? 0 : 1;
}
