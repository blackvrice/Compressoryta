// Compression Profile → 형식 · 수준. 정책 표는 include/compressoryta/codec/Profile.hpp · docs/CompressionProfiles.md.

#include <array>
#include <cctype>
#include <format>

#include <compressoryta/codec/Profile.hpp>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

namespace {

struct Choice {
    CompressionFormat format;
    int level;
};

struct Policy {
    CompressionProfile profile;
    std::string_view name;
    bool checksum;
    std::array<Choice, 3> choices; // 앞에서부터 이 빌드에 있는 첫 codec
};

constexpr CompressionFormat L4 = CompressionFormat::Lz4Frame;
constexpr CompressionFormat ZS = CompressionFormat::Zstd;
constexpr CompressionFormat ZL = CompressionFormat::Zlib;

constexpr std::array<Policy, 10> kPolicies = {{
    {CompressionProfile::Fastest, "fastest", false, {{{L4, -1}, {ZS, -5}, {ZL, 1}}}},
    {CompressionProfile::Fast, "fast", false, {{{L4, 0}, {ZS, 1}, {ZL, 1}}}},
    {CompressionProfile::Balanced, "balanced", false, {{{ZS, 3}, {ZL, 6}, {L4, 9}}}},
    {CompressionProfile::High, "high", false, {{{ZS, 9}, {ZL, 9}, {L4, 12}}}},
    {CompressionProfile::Maximum, "maximum", true, {{{ZS, 19}, {ZL, 9}, {L4, 12}}}},
    {CompressionProfile::Realtime, "realtime", false, {{{L4, 0}, {ZS, 1}, {ZL, 1}}}},
    {CompressionProfile::Network, "network", false, {{{ZS, 1}, {L4, 0}, {ZL, 1}}}},
    {CompressionProfile::GameAsset, "game-asset", false, {{{L4, 9}, {ZS, 12}, {ZL, 9}}}},
    {CompressionProfile::Storage, "storage", true, {{{ZS, 12}, {ZL, 9}, {L4, 9}}}},
    {CompressionProfile::Distribution, "distribution", true, {{{ZS, 19}, {ZL, 9}, {L4, 12}}}},
}};

bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (usize i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string_view profileName(CompressionProfile profile) noexcept {
    if (profile == CompressionProfile::None) {
        return "none";
    }
    if (profile == CompressionProfile::Auto) {
        return "auto";
    }
    for (const Policy& p : kPolicies) {
        if (p.profile == profile) {
            return p.name;
        }
    }
    return "unknown";
}

std::optional<CompressionProfile> profileFromName(std::string_view name) noexcept {
    if (iequals(name, "none")) {
        return CompressionProfile::None;
    }
    if (iequals(name, "auto")) {
        return CompressionProfile::Auto;
    }
    if (iequals(name, "gameasset") || iequals(name, "game_asset")) {
        return CompressionProfile::GameAsset;
    }
    for (const Policy& p : kPolicies) {
        if (iequals(name, p.name)) {
            return p.profile;
        }
    }
    return std::nullopt;
}

Result<CompressionOptions> optionsForProfile(CompressionProfile profile) {
    CompressionOptions o;
    if (profile == CompressionProfile::None) {
        o.format = CompressionFormat::Store;
        o.level = 0;
        return o;
    }
    if (profile == CompressionProfile::Auto) {
        return makeError(ErrorCode::UnsupportedOperation,
                         "CompressionProfile::Auto (data-driven selection) is planned for Compressoryta 0.4.0");
    }
    for (const Policy& p : kPolicies) {
        if (p.profile != profile) {
            continue;
        }
        for (const Choice& c : p.choices) {
            if (detail::codecOps(c.format) != nullptr) {
                o.format = c.format;
                o.level = c.level;
                o.includeChecksum = p.checksum && c.format != CompressionFormat::Zlib; // zlib 은 항상 Adler-32
                return o;
            }
        }
        return makeError(ErrorCode::UnsupportedFormat,
                         std::format("profile '{}': no suitable codec is compiled into this build", p.name));
    }
    return makeError(ErrorCode::InvalidArgument, std::format("unknown profile id {}", static_cast<u32>(profile)));
}

} // namespace compressoryta
