#pragma once
// CompressionContext — codec 상태 (zstd CCtx/DCtx · zlib 스트림 · LZ4 상태) 를 재사용하는 메모리 압축 진입점.
//
// 같은 Context 로 여러 번 압축 · 해제하면 codec 상태를 다시 할당하지 않는다 (작은 데이터 지연시간 · 할당 수 감소).
// 스레드 안전: Context 하나를 여러 스레드가 동시에 쓰지 않는다 (스레드마다 Context 를 하나씩).
// 이동 가능, 복사 불가.
//
//   compressoryta::CompressionContext ctx;
//   auto packed = ctx.compress(bytes, {.format = compressoryta::CompressionFormat::Lz4Frame});
//   auto plain  = ctx.decompress(*packed, {.format = compressoryta::CompressionFormat::Lz4Frame});
//
// 입력 · 출력 버퍼:
//   - span 출력 API 는 사용자 버퍼에만 쓴다 (할당 없음 — codec 작업 메모리 제외). 부족하면 BufferTooSmall.
//   - 입력과 출력 메모리가 겹치면 InvalidArgument (0.1.0 은 in-place 압축 · 해제를 지원하지 않는다).
//   - 실패한 호출 뒤 출력 버퍼 내용은 정의되지 않는다 (일부가 쓰였을 수 있다).

#include <vector>

#include <compressoryta/core/Allocator.hpp>
#include <compressoryta/core/Options.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

struct ContextOptions {
    Allocator allocator; // codec 작업 메모리. 기본 malloc/free
};

// Context 누적 통계 (resetStatistics 로 0)
struct CompressionStatistics {
    u64 compressCalls = 0;
    u64 decompressCalls = 0;
    u64 failedCalls = 0;
    u64 compressInputBytes = 0;
    u64 compressOutputBytes = 0;
    u64 decompressInputBytes = 0;
    u64 decompressOutputBytes = 0;
    u64 compressNanoseconds = 0;   // 성공한 압축 호출의 벽시계 시간 합
    u64 decompressNanoseconds = 0; // 성공한 해제 호출의 벽시계 시간 합
    u64 peakMemoryUsage = 0;       // codec 작업 메모리의 최대 동시 사용량 (Allocator 를 거친 것)
    u64 allocationCount = 0;       // codec 작업 메모리 할당 횟수

    // 처리량 (원본 바이트 / 초). 시간이 0 이면 0
    [[nodiscard]] double compressThroughput() const noexcept {
        return compressNanoseconds == 0 ? 0.0
                                        : static_cast<double>(compressInputBytes) * 1e9 /
                                              static_cast<double>(compressNanoseconds);
    }
    [[nodiscard]] double decompressThroughput() const noexcept {
        return decompressNanoseconds == 0 ? 0.0
                                          : static_cast<double>(decompressOutputBytes) * 1e9 /
                                                static_cast<double>(decompressNanoseconds);
    }
};

class COMPRESSORYTA_API CompressionContext {
public:
    CompressionContext() noexcept;
    // allocator 가 한쪽만 있으면 (isValid() == false) 기본 allocator 를 쓰고 첫 호출이 InvalidArgument 를 돌려준다
    explicit CompressionContext(const ContextOptions& options) noexcept;
    CompressionContext(CompressionContext&& other) noexcept;
    CompressionContext& operator=(CompressionContext&& other) noexcept;
    CompressionContext(const CompressionContext&) = delete;
    CompressionContext& operator=(const CompressionContext&) = delete;
    ~CompressionContext();

    // 사용자 버퍼로 압축. output.size() >= compressBound(...) 이면 항상 충분하다.
    [[nodiscard]] Result<CompressionResult> compress(ConstByteSpan input, ByteSpan output,
                                                     const CompressionOptions& options);
    // 결과 크기에 맞춘 새 버퍼로 압축
    [[nodiscard]] Result<std::vector<std::byte>> compress(ConstByteSpan input, const CompressionOptions& options,
                                                          CompressionResult* info = nullptr);

    // 사용자 버퍼로 해제. 출력이 버퍼보다 크면 BufferTooSmall.
    [[nodiscard]] Result<DecompressionResult> decompress(ConstByteSpan input, ByteSpan output,
                                                         const DecompressionOptions& options);
    // 실제 출력에 맞춰 키우는 버퍼로 해제 (limits.maxOutputSize 까지, 헤더의 원본 크기를 믿고 미리 할당하지 않는다)
    [[nodiscard]] Result<std::vector<std::byte>> decompress(ConstByteSpan input, const DecompressionOptions& options,
                                                            DecompressionResult* info = nullptr);

    [[nodiscard]] CompressionStatistics statistics() const noexcept;
    void resetStatistics() noexcept;
    // 캐시한 codec 상태를 모두 해제한다 (다음 호출에서 다시 만든다)
    void releaseCachedState() noexcept;

    struct Impl;

private:
    Impl* impl_ = nullptr;
};

} // namespace compressoryta
