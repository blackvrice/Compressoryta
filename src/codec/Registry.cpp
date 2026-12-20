// Codec Registry — 이 빌드에 컴파일된 codec 의 정보 · 이름 · 형식 판별.

#include <array>
#include <cctype>
#include <format>
#include <vector>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

namespace {

constexpr std::array<std::string_view, kFormatIdCount> kFormatNames = {
    "store", "lz4-block", "lz4", "zstd", "deflate", "zlib", "gzip"};

std::vector<CodecInfo> buildCodecList() {
    std::vector<CodecInfo> list;
    {
        CodecInfo c;
        c.format = CompressionFormat::Store;
        c.algorithm = CompressionAlgorithm::Store;
        c.name = "store";
        c.displayName = "Store (no compression)";
        c.library = "builtin";
        c.libraryVersion = COMPRESSORYTA_VERSION_STRING;
        c.minLevel = c.maxLevel = c.defaultLevel = 0;
        c.capabilities.streaming = true;
        list.push_back(c);
    }
#if defined(COMPRESSORYTA_HAS_LZ4)
    {
        CodecInfo c;
        c.format = CompressionFormat::Lz4Block;
        c.algorithm = CompressionAlgorithm::Lz4;
        c.name = "lz4-block";
        c.displayName = "LZ4 Block";
        c.library = "lz4";
        c.libraryVersion = detail::lz4LibraryVersion();
        c.minLevel = -64;
        c.maxLevel = 12;
        c.defaultLevel = 0;
        c.capabilities.requiresKnownSize = true;
        list.push_back(c);
        c.format = CompressionFormat::Lz4Frame;
        c.name = "lz4";
        c.displayName = "LZ4 Frame";
        c.fileExtension = ".lz4";
        c.capabilities = {};
        c.capabilities.streaming = true;
        c.capabilities.selfDelimiting = true;
        c.capabilities.hasMagic = true;
        c.capabilities.contentSizeField = true;
        c.capabilities.nativeChecksum = true;
        c.capabilities.checksumOptional = true;
        c.capabilities.concatenation = true;
        list.push_back(c);
    }
#endif
#if defined(COMPRESSORYTA_HAS_ZSTD)
    {
        CodecInfo c;
        c.format = CompressionFormat::Zstd;
        c.algorithm = CompressionAlgorithm::Zstd;
        c.name = "zstd";
        c.displayName = "Zstandard";
        c.fileExtension = ".zst";
        c.library = "zstd";
        c.libraryVersion = detail::zstdLibraryVersion();
        c.minLevel = detail::zstdMinLevel();
        c.maxLevel = detail::zstdMaxLevel();
        c.defaultLevel = 3;
        c.capabilities.streaming = true;
        c.capabilities.selfDelimiting = true;
        c.capabilities.hasMagic = true;
        c.capabilities.contentSizeField = true;
        c.capabilities.nativeChecksum = true;
        c.capabilities.checksumOptional = true;
        c.capabilities.concatenation = true;
        list.push_back(c);
    }
#endif
#if defined(COMPRESSORYTA_HAS_DEFLATE)
    {
        CodecInfo c;
        c.algorithm = CompressionAlgorithm::Deflate;
        c.library = "zlib";
        c.libraryVersion = detail::zlibLibraryVersion();
        c.minLevel = 0;
        c.maxLevel = 9;
        c.defaultLevel = 6;
        c.capabilities.streaming = true;
        c.capabilities.selfDelimiting = true;

        c.format = CompressionFormat::DeflateRaw;
        c.name = "deflate";
        c.displayName = "Raw DEFLATE (RFC 1951)";
        c.fileExtension = ".deflate";
        list.push_back(c);

        c.format = CompressionFormat::Zlib;
        c.name = "zlib";
        c.displayName = "zlib (RFC 1950)";
        c.fileExtension = ".zz";
        c.capabilities.hasMagic = true;
        c.capabilities.nativeChecksum = true;
        list.push_back(c);

        c.format = CompressionFormat::Gzip;
        c.name = "gzip";
        c.displayName = "gzip (RFC 1952)";
        c.fileExtension = ".gz";
        c.capabilities.concatenation = true;
        list.push_back(c);
    }
#endif
    return list;
}

const std::vector<CodecInfo>& codecList() {
    static const std::vector<CodecInfo> list = buildCodecList();
    return list;
}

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

std::span<const CodecInfo> availableCodecs() noexcept {
    try {
        return codecList();
    } catch (...) {
        return {};
    }
}

bool isFormatSupported(CompressionFormat format) noexcept { return detail::codecOps(format) != nullptr; }

Result<CodecInfo> codecInfo(CompressionFormat format) {
    for (const CodecInfo& c : availableCodecs()) {
        if (c.format == format) {
            return c;
        }
    }
    if (static_cast<u32>(format) >= kFormatIdCount) {
        return makeError(ErrorCode::UnsupportedFormat, std::format("unknown format id {}", static_cast<u32>(format)));
    }
    return makeError(ErrorCode::UnsupportedFormat,
                     std::format("format '{}' is not compiled into this build of Compressoryta", formatName(format)));
}

std::string_view formatName(CompressionFormat format) noexcept {
    const auto id = static_cast<u32>(format);
    return id < kFormatIdCount ? kFormatNames[id] : std::string_view("unknown");
}

std::optional<CompressionFormat> formatFromName(std::string_view name) noexcept {
    for (u32 i = 0; i < kFormatIdCount; ++i) {
        if (iequals(name, kFormatNames[i])) {
            return static_cast<CompressionFormat>(i);
        }
    }
    struct Alias {
        std::string_view name;
        CompressionFormat format;
    };
    static constexpr Alias kAliases[] = {
        {"none", CompressionFormat::Store},         {"raw", CompressionFormat::Store},
        {"lz4frame", CompressionFormat::Lz4Frame},  {"lz4-frame", CompressionFormat::Lz4Frame},
        {"lz4block", CompressionFormat::Lz4Block},  {"zstandard", CompressionFormat::Zstd},
        {"zst", CompressionFormat::Zstd},           {"raw-deflate", CompressionFormat::DeflateRaw},
        {"deflate-raw", CompressionFormat::DeflateRaw}, {"gz", CompressionFormat::Gzip},
    };
    for (const Alias& a : kAliases) {
        if (iequals(name, a.name)) {
            return a.format;
        }
    }
    return std::nullopt;
}

std::string_view algorithmName(CompressionAlgorithm algorithm) noexcept {
    switch (algorithm) {
    case CompressionAlgorithm::Store: return "Store";
    case CompressionAlgorithm::Lz4: return "LZ4";
    case CompressionAlgorithm::Zstd: return "Zstandard";
    case CompressionAlgorithm::Deflate: return "DEFLATE";
    }
    return "unknown";
}

CompressionAlgorithm algorithmOf(CompressionFormat format) noexcept {
    switch (format) {
    case CompressionFormat::Store: return CompressionAlgorithm::Store;
    case CompressionFormat::Lz4Block:
    case CompressionFormat::Lz4Frame: return CompressionAlgorithm::Lz4;
    case CompressionFormat::Zstd: return CompressionAlgorithm::Zstd;
    case CompressionFormat::DeflateRaw:
    case CompressionFormat::Zlib:
    case CompressionFormat::Gzip: return CompressionAlgorithm::Deflate;
    }
    return CompressionAlgorithm::Store;
}

std::optional<CompressionFormat> formatFromId(u32 id) noexcept {
    if (id >= kFormatIdCount) {
        return std::nullopt;
    }
    return static_cast<CompressionFormat>(id);
}

std::optional<CompressionFormat> detectFormat(ConstByteSpan data) noexcept {
    const auto b = [&](usize i) { return static_cast<u8>(data[i]); };
    if (data.size() >= 4) {
        const u32 magic = static_cast<u32>(b(0)) | (static_cast<u32>(b(1)) << 8) | (static_cast<u32>(b(2)) << 16) |
                          (static_cast<u32>(b(3)) << 24);
        if (magic == 0xFD2FB528u) {
            return CompressionFormat::Zstd;
        }
        if (magic == 0x184D2204u) {
            return CompressionFormat::Lz4Frame;
        }
    }
    if (data.size() >= 3 && b(0) == 0x1F && b(1) == 0x8B && b(2) == 8) {
        return CompressionFormat::Gzip;
    }
    if (data.size() >= 2) {
        const u8 cmf = b(0);
        const u8 flg = b(1);
        // CM = 8 (deflate), CINFO <= 7, (CMF*256 + FLG) % 31 == 0, FDICT 없음 (0.1.0 은 사전 미지원)
        if ((cmf & 0x0F) == 8 && (cmf >> 4) <= 7 && ((cmf << 8) | flg) % 31 == 0 && (flg & 0x20) == 0) {
            return CompressionFormat::Zlib;
        }
    }
    return std::nullopt;
}

namespace detail {

const CodecOps* codecOps(CompressionFormat format) noexcept {
    switch (format) {
    case CompressionFormat::Store: return &kStoreOps;
#if defined(COMPRESSORYTA_HAS_LZ4)
    case CompressionFormat::Lz4Block: return &kLz4BlockOps;
    case CompressionFormat::Lz4Frame: return &kLz4FrameOps;
#endif
#if defined(COMPRESSORYTA_HAS_ZSTD)
    case CompressionFormat::Zstd: return &kZstdOps;
#endif
#if defined(COMPRESSORYTA_HAS_DEFLATE)
    case CompressionFormat::DeflateRaw: return &kDeflateRawOps;
    case CompressionFormat::Zlib: return &kZlibOps;
    case CompressionFormat::Gzip: return &kGzipOps;
#endif
    default: return nullptr;
    }
}

Result<const CodecOps*> requireCodec(CompressionFormat format) {
    const CodecOps* ops = codecOps(format);
    if (ops == nullptr) {
        auto info = codecInfo(format); // 오류 메시지를 만든다
        return std::unexpected(info.error());
    }
    return ops;
}

Result<int> resolveLevel(const CompressionOptions& options) {
    auto info = codecInfo(options.format);
    if (!info) {
        return std::unexpected(info.error());
    }
    const int level = options.level.value_or(info->defaultLevel);
    if (level < info->minLevel || level > info->maxLevel) {
        return makeError(ErrorCode::InvalidArgument,
                         std::format("level {} is out of range for {} ({}..{})", level, info->name, info->minLevel,
                                     info->maxLevel));
    }
    if (options.includeChecksum && !info->capabilities.checksumOptional && !info->capabilities.nativeChecksum) {
        return makeError(ErrorCode::InvalidArgument,
                         std::format("format '{}' has no native checksum (includeChecksum = true)", info->name));
    }
    return level;
}

} // namespace detail

} // namespace compressoryta
