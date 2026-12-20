#pragma once
// 내부 구현 공용 선언 — 공개 헤더가 아니다 (설치되지 않는다).
//
// 구조 (docs/Architecture.md):
//   CodecOps   형식마다 하나: bound · contentSize · 프레임 시작 판별 · Encoder/Decoder 생성 (+ LZ4 Block 전용 해제)
//   Encoder    한 프레임을 만드는 스트리밍 압축기. process(in, out, Continue|Flush|End)
//   Decoder    한 프레임을 해제하는 스트리밍 해제기. 프레임 끝을 넘어 소비하지 않는다.
//   DecodeDriver  Decoder 위에서 이어 붙은 프레임 · 뒤 데이터 · ResourceLimits · 체크섬 · 크기 검증을 처리한다
//                 (메모리 API 와 DecompressionStream 이 같은 규칙을 쓴다).
//   MemoryTracker  사용자 Allocator 를 감싸 codec 작업 메모리를 세고 maxMemoryUsage 를 강제한다.

#include <array>
#include <exception>
#include <memory>
#include <new>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include <compressoryta/checksum/Checksum.hpp>
#include <compressoryta/codec/Codec.hpp>
#include <compressoryta/core/Allocator.hpp>
#include <compressoryta/core/Options.hpp>
#include <compressoryta/stream/Stream.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

// ---------------------------------------------------------------------------------------------
// 메모리
// ---------------------------------------------------------------------------------------------
class MemoryTracker {
public:
    explicit MemoryTracker(const Allocator& allocator = {}) noexcept;
    MemoryTracker(const MemoryTracker&) = delete;
    MemoryTracker& operator=(const MemoryTracker&) = delete;

    // 실패 (사용자 allocator nullptr 또는 제한 초과) 면 nullptr. 제한 초과면 limitHit() 이 true 가 된다.
    [[nodiscard]] void* allocate(usize size) noexcept;
    [[nodiscard]] void* allocateZeroed(usize size) noexcept;
    void deallocate(void* pointer) noexcept;

    void setLimit(u64 limit) noexcept { limit_ = limit; }
    [[nodiscard]] u64 limit() const noexcept { return limit_; }
    void clearLimitFlag() noexcept { limitHit_ = false; }
    [[nodiscard]] bool limitHit() const noexcept { return limitHit_; }
    [[nodiscard]] u64 current() const noexcept { return current_; }
    [[nodiscard]] u64 peak() const noexcept { return peak_; }
    [[nodiscard]] u64 allocations() const noexcept { return count_; }
    void resetCounters() noexcept {
        peak_ = current_;
        count_ = 0;
    }

private:
    Allocator allocator_;
    u64 limit_ = kUnlimited;
    u64 current_ = 0;
    u64 peak_ = 0;
    u64 count_ = 0;
    bool limitHit_ = false;
};

// codec 이 할당 실패를 보고했을 때: 제한 때문이면 LimitExceeded, 아니면 OutOfMemory
[[nodiscard]] Error memoryError(const MemoryTracker& tracker, std::string_view what);

// ---------------------------------------------------------------------------------------------
// Encoder / Decoder
// ---------------------------------------------------------------------------------------------
enum class EndOp { Continue, Flush, End };

struct EncodeStep {
    usize consumed = 0;
    usize produced = 0;
    bool complete = false; // Flush: 밀어낼 것이 남지 않았다 · End: 프레임을 다 썼다
};

class Encoder {
public:
    virtual ~Encoder() = default;
    // 새 프레임 준비. level 은 호출자가 범위를 검증했다. pledged: 원본 전체 크기 (알면)
    [[nodiscard]] virtual Status begin(const CompressionOptions& options, int level,
                                       std::optional<u64> pledged) = 0;
    // 입력을 가능한 만큼 소비. Flush/End 는 입력을 모두 소비한 뒤에 처리한다.
    [[nodiscard]] virtual Result<EncodeStep> process(ConstByteSpan input, ByteSpan output, EndOp op) = 0;
    // 한 번에 전체 압축. 기본 구현은 begin + process(End) 반복. 출력이 부족하면 BufferTooSmall.
    [[nodiscard]] virtual Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output,
                                                        const CompressionOptions& options, int level);
};

struct DecodeStep {
    usize consumed = 0;
    usize produced = 0;
    bool frameEnded = false; // 이번 호출에서 프레임 끝에 닿았고 그 출력을 모두 내보냈다
};

class Decoder {
public:
    virtual ~Decoder() = default;
    // 새 프레임 준비 (앞 프레임의 상태를 버린다)
    [[nodiscard]] virtual Status beginFrame(const DecompressionOptions& options) = 0;
    [[nodiscard]] virtual Result<DecodeStep> process(ConstByteSpan input, ByteSpan output) = 0;
};

enum class FrameStart { Yes, No, NeedMore };

struct CodecOps {
    CompressionFormat format;
    Result<u64> (*bound)(u64 inputSize, const CompressionOptions& options);
    Result<ContentSize> (*contentSize)(ConstByteSpan input);
    // 이어 붙은 다음 프레임의 시작인가 (매직 검사). 매직이 없는 형식은 nullptr
    FrameStart (*frameStart)(ConstByteSpan input);
    std::unique_ptr<Encoder> (*makeEncoder)(MemoryTracker& tracker);
    std::unique_ptr<Decoder> (*makeDecoder)(MemoryTracker& tracker); // 스트리밍 해제 불가 형식은 nullptr
    // LZ4 Block 전용 한 번 해제 (그 밖 nullptr). 성공 시 쓴 바이트 수
    Result<usize> (*decodeBlock)(ConstByteSpan input, ByteSpan output, MemoryTracker& tracker);
};

// 이 빌드에 없는 형식이면 nullptr
[[nodiscard]] const CodecOps* codecOps(CompressionFormat format) noexcept;
// 형식 지원 + 수준 범위 + 체크섬 옵션 검증 → 실제 수준
[[nodiscard]] Result<int> resolveLevel(const CompressionOptions& options);
[[nodiscard]] Result<const CodecOps*> requireCodec(CompressionFormat format);

#if defined(COMPRESSORYTA_HAS_LZ4)
extern const CodecOps kLz4BlockOps;
extern const CodecOps kLz4FrameOps;
[[nodiscard]] std::string_view lz4LibraryVersion() noexcept;
#endif
#if defined(COMPRESSORYTA_HAS_ZSTD)
extern const CodecOps kZstdOps;
[[nodiscard]] std::string_view zstdLibraryVersion() noexcept;
[[nodiscard]] int zstdMinLevel() noexcept;
[[nodiscard]] int zstdMaxLevel() noexcept;
#endif
#if defined(COMPRESSORYTA_HAS_DEFLATE)
extern const CodecOps kDeflateRawOps;
extern const CodecOps kZlibOps;
extern const CodecOps kGzipOps;
[[nodiscard]] std::string_view zlibLibraryVersion() noexcept;
#endif
extern const CodecOps kStoreOps;

// ---------------------------------------------------------------------------------------------
// DecodeDriver
// ---------------------------------------------------------------------------------------------
class DecodeDriver {
public:
    DecodeDriver(const CodecOps& ops, Decoder& decoder, const DecompressionOptions& options);

    [[nodiscard]] Result<StreamStep> update(ConstByteSpan input, ByteSpan output);
    [[nodiscard]] Result<DecompressionResult> finish();
    [[nodiscard]] Status reset();

    [[nodiscard]] StreamStatus status() const noexcept { return status_; }
    [[nodiscard]] u64 totalInput() const noexcept { return totalIn_; }
    [[nodiscard]] u64 totalOutput() const noexcept { return totalOut_; }
    [[nodiscard]] u64 frameCount() const noexcept { return frames_; }
    // 마지막 프레임 뒤의 데이터에 닿아 멈췄다 (allowTrailingData)
    [[nodiscard]] bool stoppedAtTrailingData() const noexcept { return stopped_; }

private:
    [[nodiscard]] Error fail(Error error);
    [[nodiscard]] Status checkOutput(ConstByteSpan produced);
    [[nodiscard]] ByteSpan limitOutput(ByteSpan out) const noexcept;

    // 다음 프레임의 시작인지 판단하려면 바이트가 더 필요할 때 (스트림이 1 바이트씩 들어오는 경우) 여기에 모아 둔다.
    // 이 바이트는 소비한 것으로 보고하고, 프레임으로 판명되면 decoder 에 먼저 넣는다.
    static constexpr usize kPeekCapacity = 16;
    std::array<std::byte, kPeekCapacity> peek_{};
    usize peekLen_ = 0;

    const CodecOps* ops_;
    Decoder* decoder_;
    const DecompressionOptions* options_;
    bool concatenation_ = false;
    bool selfDelimiting_ = true;
    std::optional<Checksum> checksum_;
    StreamStatus status_ = StreamStatus::Ready;
    bool frameActive_ = false;
    bool stopped_ = false;
    u64 frames_ = 0;
    u64 totalIn_ = 0;
    u64 totalOut_ = 0;
};

// ---------------------------------------------------------------------------------------------
// 공용 도구
// ---------------------------------------------------------------------------------------------
[[nodiscard]] inline bool overlaps(ConstByteSpan a, ConstByteSpan b) noexcept {
    if (a.empty() || b.empty()) {
        return false;
    }
    const auto a0 = reinterpret_cast<std::uintptr_t>(a.data());
    const auto b0 = reinterpret_cast<std::uintptr_t>(b.data());
    return a0 < b0 + b.size() && b0 < a0 + a.size();
}

[[nodiscard]] inline ConstByteSpan asConst(ByteSpan s) noexcept { return {s.data(), s.size()}; }

// u64 → usize 안전 변환 (32 비트 플랫폼)
[[nodiscard]] inline bool fitsUsize(u64 v) noexcept { return v <= static_cast<u64>(static_cast<usize>(-1)); }

// 예외를 Result 오류로 바꾼다 (공개 경계)
template <class F>
auto guarded(F&& f) noexcept -> decltype(f()) {
    try {
        return f();
    } catch (const std::bad_alloc&) {
        return makeError(ErrorCode::OutOfMemory, "memory allocation failed");
    } catch (const std::length_error&) {
        return makeError(ErrorCode::OutOfMemory, "requested buffer size is too large");
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InternalError, std::string("unexpected exception: ") + e.what());
    } catch (...) {
        return makeError(ErrorCode::InternalError, "unexpected non-standard exception");
    }
}

[[nodiscard]] std::string formatSize(u64 bytes);

} // namespace compressoryta::detail
