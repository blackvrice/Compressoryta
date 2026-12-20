#pragma once
// 취소 토큰 — 다른 스레드에서 cancel() 을 부르면 진행 중인 파일 작업이 다음 버퍼 경계에서 멈추고
// ErrorCode::Cancelled 를 돌려준다. 이미 실행 중인 codec 호출 (한 버퍼 분량) 은 끝까지 실행된다.

#include <atomic>

#include <compressoryta/core/Types.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

class CancellationToken {
public:
    CancellationToken() noexcept = default;
    CancellationToken(const CancellationToken&) = delete;
    CancellationToken& operator=(const CancellationToken&) = delete;

    void cancel() noexcept { cancelled_.store(true, std::memory_order_release); }
    void reset() noexcept { cancelled_.store(false, std::memory_order_release); }
    [[nodiscard]] bool isCancelled() const noexcept { return cancelled_.load(std::memory_order_acquire); }

private:
    std::atomic<bool> cancelled_{false};
};

} // namespace compressoryta
