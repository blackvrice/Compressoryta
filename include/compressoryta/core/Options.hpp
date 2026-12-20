#pragma once
// 압축 · 해제 옵션과 결과.

#include <optional>

#include <compressoryta/checksum/Checksum.hpp>
#include <compressoryta/codec/Codec.hpp>
#include <compressoryta/core/Limits.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

// 알고리즘마다 수준 범위가 다르다 (CodecInfo::minLevel..maxLevel). 같은 숫자 범위를 강제하지 않는다.
//   Store 0 · LZ4 -64..12 (음수 = 가속, 0..1 = fast, 2..12 = HC) · Zstd ZSTD_minCLevel()..22 (0 = zstd 기본 3)
//   DEFLATE · zlib · gzip 0..9 (0 = 저장 블록)
using CompressionLevel = int;

struct CompressionOptions {
    CompressionFormat format = CompressionFormat::Zstd;
    std::optional<CompressionLevel> level; // 없으면 codec 기본 수준
    // 형식 자체 원본 체크섬: Zstd (XXH64 하위 32 비트) · LZ4 Frame (XXH32 content checksum) 에서 켜고 끈다.
    // zlib · gzip 은 항상 들어간다 (끌 수 없다 — false 여도 기록된다). Store · LZ4 Block · Raw DEFLATE 에서 true 면 InvalidArgument.
    bool includeChecksum = false;
    // 원본 크기를 프레임 헤더에 기록 (Zstd · LZ4 Frame). 메모리 API 는 입력 크기를, 스트림은 begin() 의 pledgedSize 를 쓴다.
    bool storeContentSize = true;
    ResourceLimits limits = ResourceLimits::defaults();
};

struct DecompressionOptions {
    CompressionFormat format = CompressionFormat::Zstd;
    // 이어 붙인 여러 프레임 (zstd 프레임 · LZ4 프레임 · gzip member) 을 차례로 해제한다 (표준 도구와 같은 동작).
    // false 면 첫 프레임 뒤에 남은 데이터는 allowTrailingData 규칙을 따른다.
    bool allowConcatenated = true;
    // 마지막 프레임 뒤의 프레임이 아닌 데이터를 허용 (소비하지 않고 남긴다, 결과의 inputConsumed 로 알 수 있다).
    // false 면 CorruptedData. Store · LZ4 Block 은 입력 전체가 데이터다.
    bool allowTrailingData = false;
    // 원본 크기를 안다면 지정: LZ4 Block 의 자동 크기 해제에 필요하다. 결과 크기가 다르면 CorruptedData.
    std::optional<u64> expectedSize;
    // 해제한 원본 전체의 기대 체크섬. 다르면 ChecksumMismatch.
    std::optional<ChecksumSpec> expectedChecksum;
    ResourceLimits limits = ResourceLimits::defaults();
};

struct CompressionResult {
    CompressionFormat format = CompressionFormat::Store;
    CompressionLevel level = 0; // 실제로 쓴 수준
    u64 inputSize = 0;
    u64 outputSize = 0;

    // 압축률 = 원본 / 압축. 빈 입력 또는 빈 출력이면 0 (0 으로 나누지 않는다)
    [[nodiscard]] double compressionRatio() const noexcept {
        return (inputSize == 0 || outputSize == 0) ? 0.0
                                                   : static_cast<double>(inputSize) / static_cast<double>(outputSize);
    }
    // 공간 절감률 (%) = (1 - 압축 / 원본) × 100. 빈 입력이면 0. 커지면 음수.
    [[nodiscard]] double spaceSavingPercent() const noexcept {
        return inputSize == 0 ? 0.0
                              : (1.0 - static_cast<double>(outputSize) / static_cast<double>(inputSize)) * 100.0;
    }
};

struct DecompressionResult {
    CompressionFormat format = CompressionFormat::Store;
    u64 inputConsumed = 0; // allowTrailingData 일 때 입력 크기보다 작을 수 있다
    u64 outputSize = 0;
    u64 frameCount = 0;    // 해제한 프레임 (member) 수. Store · LZ4 Block · Raw DEFLATE 는 1 (빈 Store 는 0)
};

// 원본 크기 조회 결과: 형식에 기록되어 있지 않으면 known == false (오류가 아니다)
struct ContentSize {
    bool known = false;
    u64 size = 0;
};

} // namespace compressoryta
