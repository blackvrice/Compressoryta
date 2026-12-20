// 스트리밍: 데이터를 조각으로 넣고, 작은 출력 버퍼로 받아 내고, flush 와 finish 를 구분한다.
#include <cstdio>
#include <string>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

int main() {
    const auto format = cmpr::isFormatSupported(cmpr::CompressionFormat::Zstd) ? cmpr::CompressionFormat::Zstd
                                                                               : cmpr::CompressionFormat::Store;
    cmpr::CompressionOptions opt;
    opt.format = format;
    auto stream = cmpr::CompressionStream::create(opt);
    if (!stream) {
        std::fprintf(stderr, "%s\n", stream.error().describe().c_str());
        return 1;
    }

    std::vector<std::byte> compressed;
    std::vector<std::byte> buffer(4096); // 일부러 작은 출력 버퍼
    std::string original;
    auto drain = [&](const cmpr::StreamStep& step) {
        compressed.insert(compressed.end(), buffer.begin(), buffer.begin() + static_cast<long>(step.bytesProduced));
    };

    for (int record = 0; record < 500; ++record) {
        const std::string line = "log record " + std::to_string(record) + ": player moved to sector " +
                                 std::to_string(record % 17) + "\n";
        original += line;
        auto input = cmpr::asBytes(line);
        while (!input.empty()) {
            auto step = stream->update(input, buffer);
            if (!step) {
                std::fprintf(stderr, "%s\n", step.error().describe().c_str());
                return 1;
            }
            drain(*step);
            input = input.subspan(step->bytesConsumed); // NeedOutput 이면 남은 입력으로 다시 부른다
        }
        if (record % 100 == 99) {
            // flush: 지금까지의 데이터를 받는 쪽이 모두 복원할 수 있게 밀어낸다 (프레임은 열린 채)
            for (;;) {
                auto step = stream->flush(buffer);
                if (!step) {
                    return 1;
                }
                drain(*step);
                if (step->status != cmpr::StreamStatus::NeedOutput) {
                    break;
                }
            }
        }
    }
    // finish: 프레임을 닫는다 (Finished 가 될 때까지)
    for (;;) {
        auto step = stream->finish(buffer);
        if (!step) {
            return 1;
        }
        drain(*step);
        if (step->status == cmpr::StreamStatus::Finished) {
            break;
        }
    }
    std::printf("streamed %zu -> %zu bytes with %s\n", original.size(), compressed.size(),
                std::string(cmpr::formatName(format)).c_str());

    // 해제 스트림: 333 바이트씩 들어오는 네트워크 수신을 흉내낸다
    cmpr::DecompressionOptions dopt;
    dopt.format = format;
    auto ds = cmpr::DecompressionStream::create(dopt);
    if (!ds) {
        return 1;
    }
    std::vector<std::byte> restored;
    std::size_t pos = 0;
    while (pos < compressed.size()) {
        const std::size_t n = std::min<std::size_t>(333, compressed.size() - pos);
        cmpr::ConstByteSpan chunk(compressed.data() + pos, n);
        do {
            auto step = ds->update(chunk, buffer);
            if (!step) {
                std::fprintf(stderr, "%s\n", step.error().describe().c_str());
                return 1;
            }
            restored.insert(restored.end(), buffer.begin(), buffer.begin() + static_cast<long>(step->bytesProduced));
            chunk = chunk.subspan(step->bytesConsumed);
            pos += step->bytesConsumed;
            if (step->status != cmpr::StreamStatus::NeedOutput && chunk.empty()) {
                break;
            }
        } while (true);
    }
    auto done = ds->finish(); // 잘린 스트림이면 TruncatedInput
    if (!done) {
        std::fprintf(stderr, "%s\n", done.error().describe().c_str());
        return 1;
    }
    const bool same = restored.size() == original.size() &&
                      std::equal(restored.begin(), restored.end(), cmpr::asBytes(original).begin());
    std::printf("restored %zu bytes in %llu frame(s): %s\n", restored.size(),
                static_cast<unsigned long long>(done->frameCount), same ? "identical" : "MISMATCH");
    return same ? 0 : 1;
}
