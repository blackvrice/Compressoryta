#pragma once
// Compression Profile — 용도에 따라 형식 · 수준을 고른다. docs/CompressionProfiles.md
//
// 0.1.0 의 정책 (빌드에 그 codec 이 없으면 표의 대체 순서를 따른다, 결과 options.format 으로 알 수 있다):
//   None         Store
//   Fastest      LZ4 Frame -1 (가속 2)          → Zstd -5   → zlib 1
//   Fast         LZ4 Frame 0                    → Zstd 1    → zlib 1
//   Balanced     Zstd 3                         → zlib 6    → LZ4 Frame 9
//   High         Zstd 9                         → zlib 9    → LZ4 Frame 12
//   Maximum      Zstd 19 (+checksum)            → zlib 9    → LZ4 Frame 12
//   Realtime     LZ4 Frame 0                    → Zstd 1    → zlib 1
//   Network      Zstd 1                         → LZ4 Frame 0 → zlib 1
//   GameAsset    LZ4 Frame 9 (HC, 빠른 해제)     → Zstd 12   → zlib 9
//   Storage      Zstd 12 (+checksum)            → zlib 9    → LZ4 Frame 9
//   Distribution Zstd 19 (+checksum)            → zlib 9    → LZ4 Frame 12
//   Auto         0.1.0 에서는 UnsupportedOperation (데이터 분석 기반 자동 선택은 0.4.0 계획)
// 어떤 codec 도 없으면 (최소 빌드) UnsupportedFormat — Store 로 몰래 바꾸지 않는다.
// 정책 숫자는 benchmarks/ 실측 결과로 바꿀 수 있다 (바뀌면 CHANGELOG 에 적는다).

#include <optional>
#include <string_view>

#include <compressoryta/core/Options.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

enum class CompressionProfile : u32 {
    None = 0,
    Fastest = 1,
    Fast = 2,
    Balanced = 3,
    High = 4,
    Maximum = 5,
    Realtime = 6,
    Network = 7,
    GameAsset = 8,
    Storage = 9,
    Distribution = 10,
    Auto = 11,
};

[[nodiscard]] COMPRESSORYTA_API std::string_view profileName(CompressionProfile profile) noexcept;
[[nodiscard]] COMPRESSORYTA_API std::optional<CompressionProfile> profileFromName(std::string_view name) noexcept;

// Profile → 압축 옵션 (format · level · includeChecksum 이 채워진다, limits 는 기본값)
[[nodiscard]] COMPRESSORYTA_API Result<CompressionOptions> optionsForProfile(CompressionProfile profile);

} // namespace compressoryta
