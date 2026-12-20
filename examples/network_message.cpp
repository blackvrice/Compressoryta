// 네트워크 메시지: 작은 메시지는 압축하지 않고, 압축 효과가 없으면 원본을 보내는 단순 정책.
// (프로토콜 협상 · 전송은 Nexoryta 같은 상위 계층의 일 — 여기서는 1 바이트 플래그로 흉내만 낸다.)
#include <cstdio>
#include <string>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

namespace {

constexpr std::size_t kMinCompressSize = 128; // 이보다 작으면 압축하지 않는다
constexpr std::size_t kMinSavedBytes = 16;    // 이만큼 줄지 않으면 원본을 보낸다

struct Codec {
    cmpr::CompressionContext ctx;
    cmpr::CompressionOptions options;
};

std::vector<std::byte> encode(Codec& c, cmpr::ConstByteSpan message) {
    std::vector<std::byte> packet(1 + message.size());
    if (message.size() >= kMinCompressSize) {
        std::vector<std::byte> tmp(message.size() - kMinSavedBytes); // 그보다 커지면 BufferTooSmall → 원본
        auto r = c.ctx.compress(message, tmp, c.options);
        if (r) {
            packet.resize(1 + static_cast<std::size_t>(r->outputSize));
            packet[0] = std::byte{1};
            std::copy_n(tmp.begin(), r->outputSize, packet.begin() + 1);
            return packet;
        }
    }
    packet[0] = std::byte{0};
    std::copy(message.begin(), message.end(), packet.begin() + 1);
    return packet;
}

cmpr::Result<std::vector<std::byte>> decode(Codec& c, cmpr::ConstByteSpan packet) {
    if (packet.empty()) {
        return std::unexpected(cmpr::Error{cmpr::ErrorCode::CorruptedData, "empty packet"});
    }
    if (packet[0] == std::byte{0}) {
        return std::vector<std::byte>(packet.begin() + 1, packet.end());
    }
    cmpr::DecompressionOptions d;
    d.format = c.options.format;
    d.allowConcatenated = false;
    d.limits.maxOutputSize = 1 * cmpr::kMiB; // 받은 데이터는 신뢰하지 않는다: 메시지 크기 상한
    return c.ctx.decompress(packet.subspan(1), d);
}

} // namespace

int main() {
    auto profile = cmpr::optionsForProfile(cmpr::CompressionProfile::Network);
    if (!profile) {
        // 압축 codec 이 없는 최소 빌드: 모든 메시지를 원본으로 보낸다
        std::printf("Network profile unavailable (%s) - sending raw\n", profile.error().describe().c_str());
        profile = cmpr::CompressionOptions{.format = cmpr::CompressionFormat::Store};
    }
    Codec codec{{}, *profile};
    std::printf("Network profile -> %s\n", std::string(cmpr::formatName(codec.options.format)).c_str());

    const std::string messages[] = {
        "ping",
        R"({"type":"state","tick":1024,"players":[{"id":1,"x":10.5,"y":3.25},{"id":2,"x":11.0,"y":3.5},)"
        R"({"id":3,"x":12.5,"y":4.0},{"id":4,"x":13.0,"y":4.25},{"id":5,"x":14.5,"y":4.5}]})",
        std::string(2000, 'A'),
    };
    std::size_t raw = 0;
    std::size_t sent = 0;
    for (const auto& m : messages) {
        const auto packet = encode(codec, cmpr::asBytes(m));
        auto back = decode(codec, packet);
        if (!back || back->size() != m.size() || !std::equal(back->begin(), back->end(), cmpr::asBytes(m).begin())) {
            std::fprintf(stderr, "message round trip failed\n");
            return 1;
        }
        std::printf("  %5zu bytes -> %5zu bytes (%s)\n", m.size(), packet.size(),
                    packet[0] == std::byte{1} ? "compressed" : "raw");
        raw += m.size();
        sent += packet.size();
    }
    std::printf("total %zu -> %zu bytes\n", raw, sent);
    return 0;
}
