#pragma once
// 메모리 압축 · 해제 편의 함수 (호출마다 임시 CompressionContext 를 쓴다 — 반복 호출은 CompressionContext 권장).
// 스레드 안전: 모든 함수는 서로 다른 스레드에서 동시에 불러도 된다.

#include <vector>

#include <compressoryta/core/Context.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

// 최악의 경우 압축 결과 크기 (헤더 · 체크섬 포함). 이 크기의 출력 버퍼면 compress 가 BufferTooSmall 을 내지 않는다.
// 형식의 한계보다 큰 입력은 LimitExceeded (예: LZ4 Block 은 LZ4_MAX_INPUT_SIZE ≈ 2 GiB 까지).
[[nodiscard]] COMPRESSORYTA_API Result<u64> compressBound(CompressionFormat format, u64 inputSize,
                                                          const CompressionOptions& options = {});

[[nodiscard]] COMPRESSORYTA_API Result<CompressionResult> compress(ConstByteSpan input, ByteSpan output,
                                                                   const CompressionOptions& options);
[[nodiscard]] COMPRESSORYTA_API Result<std::vector<std::byte>> compress(ConstByteSpan input,
                                                                        const CompressionOptions& options,
                                                                        CompressionResult* info = nullptr);
[[nodiscard]] COMPRESSORYTA_API Result<DecompressionResult> decompress(ConstByteSpan input, ByteSpan output,
                                                                       const DecompressionOptions& options);
[[nodiscard]] COMPRESSORYTA_API Result<std::vector<std::byte>> decompress(ConstByteSpan input,
                                                                          const DecompressionOptions& options,
                                                                          DecompressionResult* info = nullptr);

// 압축 데이터 첫 프레임 헤더에 기록된 원본 크기. 기록이 없거나 형식이 크기를 담지 않으면 known == false.
//   Store: 입력 크기 (항상 known) · Zstd · LZ4 Frame: 헤더에 있을 때 · gzip · zlib · Raw DEFLATE · LZ4 Block: 모름
// 헤더가 손상되었거나 잘렸으면 CorruptedData / TruncatedInput.
// ★ 이 값은 데이터가 주장하는 크기일 뿐이다 — 할당 전에 ResourceLimits 로 검증할 것.
[[nodiscard]] COMPRESSORYTA_API Result<ContentSize> getContentSize(CompressionFormat format, ConstByteSpan input);

} // namespace compressoryta
