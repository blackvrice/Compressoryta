// MemoryTracker — 사용자 Allocator 를 감싸 codec 작업 메모리를 세고 maxMemoryUsage 를 강제한다.
//
// 블록 앞에 16 바이트 머리 (요청 크기) 를 두어 해제 시 크기를 안다. 사용자 allocator 가 max_align_t 정렬을
// 보장하면 (계약) 돌려주는 포인터도 16 바이트 정렬이 유지된다.

#include <cstdlib>
#include <cstring>
#include <format>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

namespace {
constexpr usize kHeader = 16;
static_assert(kHeader >= sizeof(u64) && kHeader % alignof(std::max_align_t) == 0,
              "header must keep max_align_t alignment");
} // namespace

MemoryTracker::MemoryTracker(const Allocator& allocator) noexcept {
    if (allocator.isValid() && !allocator.isDefault()) {
        allocator_ = allocator;
    }
}

void* MemoryTracker::allocate(usize size) noexcept {
    if (size > static_cast<usize>(-1) - kHeader) {
        return nullptr;
    }
    const u64 total = static_cast<u64>(size) + kHeader;
    if (limit_ != kUnlimited && (current_ + total > limit_ || current_ + total < current_)) {
        limitHit_ = true;
        return nullptr;
    }
    void* raw = allocator_.allocate ? allocator_.allocate(allocator_.userData, static_cast<usize>(total))
                                    : std::malloc(static_cast<usize>(total));
    if (raw == nullptr) {
        return nullptr;
    }
    const u64 recorded = total;
    std::memcpy(raw, &recorded, sizeof(recorded));
    current_ += total;
    if (current_ > peak_) {
        peak_ = current_;
    }
    ++count_;
    return static_cast<std::byte*>(raw) + kHeader;
}

void* MemoryTracker::allocateZeroed(usize size) noexcept {
    void* p = allocate(size);
    if (p != nullptr) {
        std::memset(p, 0, size);
    }
    return p;
}

void MemoryTracker::deallocate(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    std::byte* raw = static_cast<std::byte*>(pointer) - kHeader;
    u64 recorded = 0;
    std::memcpy(&recorded, raw, sizeof(recorded));
    current_ -= recorded;
    if (allocator_.deallocate) {
        allocator_.deallocate(allocator_.userData, raw);
    } else {
        std::free(raw);
    }
}

Error memoryError(const MemoryTracker& tracker, std::string_view what) {
    if (tracker.limitHit()) {
        return Error{ErrorCode::LimitExceeded,
                     std::format("{}: codec working memory would exceed limits.maxMemoryUsage ({})", what,
                                 formatSize(tracker.limit()))};
    }
    return Error{ErrorCode::OutOfMemory, std::format("{}: memory allocation failed", what)};
}

std::string formatSize(u64 bytes) {
    if (bytes == kUnlimited) {
        return "unlimited";
    }
    if (bytes >= kGiB && bytes % kGiB == 0) {
        return std::format("{} GiB", bytes / kGiB);
    }
    if (bytes >= kMiB && bytes % kMiB == 0) {
        return std::format("{} MiB", bytes / kMiB);
    }
    if (bytes >= kKiB && bytes % kKiB == 0) {
        return std::format("{} KiB", bytes / kKiB);
    }
    return std::format("{} bytes", bytes);
}

} // namespace compressoryta::detail
