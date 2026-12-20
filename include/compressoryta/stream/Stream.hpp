#pragma once
// 스트리밍 압축 · 해제 — 전체 데이터를 메모리에 올리지 않고 조각 단위로 처리한다. docs/Streaming.md
//
// 지원 형식: Store · LZ4 Frame · Zstd · Raw DEFLATE · zlib · gzip (LZ4 Block 은 UnsupportedOperation).
//
// 압축 (CompressionStream):
//   create → [begin(pledgedSize)] → update* → [flush*] → finish* (status == Finished 까지) → [reset → ...]
//   update  입력을 가능한 만큼 소비하고 출력을 만든다. 출력 버퍼가 차면 NeedOutput (같은 남은 입력으로 다시 부른다),
//           입력을 모두 소비했으면 NeedInput.
//   flush   지금까지 넣은 데이터를 모두 출력으로 밀어낸다 (해제 쪽이 지금까지의 데이터를 모두 복원할 수 있다).
//           프레임은 열린 채로 남는다. NeedOutput 이면 출력 버퍼를 비우고 다시 부른다. 끝나면 Processing.
//           LZ4 Frame · Zstd · DEFLATE 계열은 flush 할 때마다 압축률이 조금 떨어질 수 있다.
//   finish  프레임을 닫는다 (끝 표시 · 체크섬 · 크기). Finished 가 될 때까지 다시 부른다. 그 뒤 update 는 InvalidState.
//
// 해제 (DecompressionStream):
//   create → update* → finish()
//   update  입력을 소비해 원본을 만든다. NeedOutput 이면 출력 버퍼가 찼다 (남은 입력과 함께 다시 부른다 —
//           codec 안에 출력이 더 남아 있을 수 있다). NeedInput 이면 입력이 더 필요하다.
//           Finished 면 프레임 경계까지 모두 해제했다 (allowConcatenated 면 다음 프레임이 이어질 수 있다).
//   finish  더 넣을 입력이 없다는 선언. 프레임 경계가 아니면 (잘린 스트림) TruncatedInput — 불완전한 데이터를
//           정상 완료로 처리하지 않는다. expectedSize · expectedChecksum 검증도 여기서 한다.
//
// 오류가 나면 스트림은 Error 상태가 되고 reset() 전까지 모든 호출이 InvalidState 를 돌려준다.
// 진행이 없는 호출 (입력 · 출력 모두 0 바이트이고 상태 변화 없음) 은 무한 반복을 막기 위해 오류로 본다:
// 빈 출력 버퍼로 NeedOutput 상태에서 부르면 InvalidArgument.
// 스레드 안전: 스트림 하나를 여러 스레드가 동시에 쓰지 않는다. 이동 가능, 복사 불가.

#include <optional>

#include <compressoryta/core/Allocator.hpp>
#include <compressoryta/core/Options.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

enum class StreamStatus : u32 {
    Ready = 0,      // 만들어졌고 아직 데이터가 없다 (또는 reset 직후)
    Processing = 1, // 데이터 처리 중 (flush 완료 뒤 포함)
    NeedInput = 2,  // 입력을 모두 소비했다 — 다음 입력을 달라
    NeedOutput = 3, // 출력 버퍼가 찼다 — 출력을 비우고 다시 불러라
    Finished = 4,   // 압축: 프레임을 닫았다. 해제: 프레임 경계까지 모두 해제했다
    Error = 5,      // 실패 — reset() 필요
};

[[nodiscard]] COMPRESSORYTA_API std::string_view streamStatusName(StreamStatus status) noexcept;

struct StreamStep {
    usize bytesConsumed = 0; // 이번 호출에서 소비한 입력
    usize bytesProduced = 0; // 이번 호출에서 쓴 출력
    StreamStatus status = StreamStatus::Ready;
};

struct StreamOptions {
    Allocator allocator; // codec 작업 메모리 · 스트림 내부 버퍼
};

class COMPRESSORYTA_API CompressionStream {
public:
    [[nodiscard]] static Result<CompressionStream> create(const CompressionOptions& options,
                                                          const StreamOptions& streamOptions = {});

    CompressionStream(CompressionStream&& other) noexcept;
    CompressionStream& operator=(CompressionStream&& other) noexcept;
    CompressionStream(const CompressionStream&) = delete;
    CompressionStream& operator=(const CompressionStream&) = delete;
    ~CompressionStream();

    // 선택: 프레임 시작 전에 원본 전체 크기를 알린다 (Zstd · LZ4 Frame 헤더에 기록, storeContentSize 일 때).
    // 실제 크기가 다르면 finish 가 InvalidArgument. Ready 상태에서만 부를 수 있다. 부르지 않으면 첫 update 가 시작한다.
    [[nodiscard]] Status begin(std::optional<u64> pledgedSize = std::nullopt);
    [[nodiscard]] Result<StreamStep> update(ConstByteSpan input, ByteSpan output);
    [[nodiscard]] Result<StreamStep> flush(ByteSpan output);
    [[nodiscard]] Result<StreamStep> finish(ByteSpan output);
    // 같은 옵션으로 새 프레임을 준비한다 (Error 상태에서도 된다). codec 상태는 재사용한다.
    [[nodiscard]] Status reset();

    [[nodiscard]] StreamStatus status() const noexcept;
    [[nodiscard]] u64 totalInput() const noexcept;
    [[nodiscard]] u64 totalOutput() const noexcept;
    [[nodiscard]] const CompressionOptions& options() const noexcept;

    struct Impl;

private:
    explicit CompressionStream(Impl* impl) noexcept : impl_(impl) {}
    Impl* impl_ = nullptr;
};

class COMPRESSORYTA_API DecompressionStream {
public:
    [[nodiscard]] static Result<DecompressionStream> create(const DecompressionOptions& options,
                                                            const StreamOptions& streamOptions = {});

    DecompressionStream(DecompressionStream&& other) noexcept;
    DecompressionStream& operator=(DecompressionStream&& other) noexcept;
    DecompressionStream(const DecompressionStream&) = delete;
    DecompressionStream& operator=(const DecompressionStream&) = delete;
    ~DecompressionStream();

    [[nodiscard]] Result<StreamStep> update(ConstByteSpan input, ByteSpan output);
    // 입력이 끝났다. 프레임 경계면 결과, 아니면 TruncatedInput.
    [[nodiscard]] Result<DecompressionResult> finish();
    [[nodiscard]] Status reset();

    [[nodiscard]] StreamStatus status() const noexcept;
    [[nodiscard]] u64 totalInput() const noexcept;
    [[nodiscard]] u64 totalOutput() const noexcept;
    [[nodiscard]] u64 frameCount() const noexcept; // 완전히 해제한 프레임 수
    [[nodiscard]] const DecompressionOptions& options() const noexcept;

    struct Impl;

private:
    explicit DecompressionStream(Impl* impl) noexcept : impl_(impl) {}
    Impl* impl_ = nullptr;
};

} // namespace compressoryta
