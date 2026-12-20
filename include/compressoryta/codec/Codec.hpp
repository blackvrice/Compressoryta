#pragma once
// 압축 알고리즘 · 압축 형식 · Codec 정보 · Registry 조회.
//
// 알고리즘 (CompressionAlgorithm) 과 그 알고리즘을 담는 형식 (CompressionFormat) 을 구분한다:
//   DEFLATE 알고리즘 → Raw DEFLATE (RFC 1951) · zlib (RFC 1950) · gzip (RFC 1952) 세 형식
//   LZ4 알고리즘     → LZ4 Block (크기 정보 없음) · LZ4 Frame (표준 프레임, 매직 0x184D2204)
//   Zstandard       → Zstandard Frame (RFC 8878)
//   Store           → 원본 그대로 (헤더 없음)
// 압축 · 해제 API 는 형식을 받는다. 표준 형식 데이터는 자체 프레임 없이 그대로 읽고 쓴다.
//
// 형식 ID 값은 C ABI (cmpr_format) 와 같다 — 바꾸거나 재사용하지 않는다.

#include <optional>
#include <span>
#include <string_view>

#include <compressoryta/core/Error.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

enum class CompressionAlgorithm : u32 {
    Store = 0,
    Lz4 = 1,
    Zstd = 2,
    Deflate = 3,
};

enum class CompressionFormat : u32 {
    Store = 0,
    Lz4Block = 1,
    Lz4Frame = 2,
    Zstd = 3,
    DeflateRaw = 4,
    Zlib = 5,
    Gzip = 6,
};
inline constexpr u32 kFormatIdCount = 7; // 알려진 형식 ID 수 (이 빌드에 컴파일된 수가 아니다)

struct CompressionCapabilities {
    bool streaming = false;          // CompressionStream / DecompressionStream 지원
    bool selfDelimiting = false;     // 데이터 자체로 끝을 알 수 있다 (프레임 끝 표시)
    bool hasMagic = false;           // detectFormat 으로 알아볼 수 있다
    bool contentSizeField = false;   // 원본 크기를 헤더에 기록할 수 있다 (선택 항목일 수 있다)
    bool nativeChecksum = false;     // 형식 자체의 원본 체크섬 (zlib Adler-32 · gzip CRC32 · 선택: zstd/LZ4 XXH)
    bool checksumOptional = false;   // nativeChecksum 을 CompressionOptions::includeChecksum 으로 켜고 끈다
    bool concatenation = false;      // 이어 붙인 여러 프레임 (member) 을 하나의 데이터로 해제
    bool requiresKnownSize = false;  // 해제 시 원본 크기 (또는 충분한 출력 버퍼) 를 따로 알아야 한다 (LZ4 Block)
};

struct CodecInfo {
    CompressionFormat format = CompressionFormat::Store;
    CompressionAlgorithm algorithm = CompressionAlgorithm::Store;
    std::string_view name;           // 기계용 이름: "store" "lz4-block" "lz4" "zstd" "deflate" "zlib" "gzip"
    std::string_view displayName;    // "LZ4 Frame" ...
    std::string_view fileExtension;  // ".lz4" ".zst" ".gz" ... (없으면 빈 문자열)
    std::string_view library;        // 구현 라이브러리 ("lz4" "zstd" "zlib" "builtin")
    std::string_view libraryVersion; // 실행 중인 라이브러리 버전 문자열
    int minLevel = 0;
    int maxLevel = 0;
    int defaultLevel = 0;
    CompressionCapabilities capabilities;
};

// 이 빌드에 컴파일된 codec 목록 (형식 ID 순). 수명: 프로그램 전체.
[[nodiscard]] COMPRESSORYTA_API std::span<const CodecInfo> availableCodecs() noexcept;
[[nodiscard]] COMPRESSORYTA_API bool isFormatSupported(CompressionFormat format) noexcept;
// 지원하지 않으면 UnsupportedFormat
[[nodiscard]] COMPRESSORYTA_API Result<CodecInfo> codecInfo(CompressionFormat format);

// 이름 ↔ 형식 (빌드에 없는 형식도 이름은 안다). 별칭: "none" → Store, "lz4frame" → Lz4Frame, "zstandard" → Zstd,
// "raw-deflate" → DeflateRaw, "gz" → Gzip
[[nodiscard]] COMPRESSORYTA_API std::string_view formatName(CompressionFormat format) noexcept;
[[nodiscard]] COMPRESSORYTA_API std::optional<CompressionFormat> formatFromName(std::string_view name) noexcept;
[[nodiscard]] COMPRESSORYTA_API std::string_view algorithmName(CompressionAlgorithm algorithm) noexcept;
[[nodiscard]] COMPRESSORYTA_API CompressionAlgorithm algorithmOf(CompressionFormat format) noexcept;
// 32 비트 ID (C ABI · 직렬화) → 형식. 알 수 없는 값이면 nullopt
[[nodiscard]] COMPRESSORYTA_API std::optional<CompressionFormat> formatFromId(u32 id) noexcept;

// 데이터 앞부분으로 형식을 추측한다 (매직 넘버). 매직이 있는 형식만: Zstd · Lz4Frame · Gzip · Zlib.
// Zlib 은 2 바이트 헤더 검사 (CMF/FLG, % 31) 라 우연히 맞을 수 있다 — 확정이 아니라 추정이다.
// Store · Lz4Block · DeflateRaw 는 알아볼 수 없다 (nullopt).
[[nodiscard]] COMPRESSORYTA_API std::optional<CompressionFormat> detectFormat(ConstByteSpan data) noexcept;

} // namespace compressoryta
