#pragma once
// 사용자 지정 Allocator — codec 내부 작업 메모리 (zstd · zlib · LZ4 상태, 스트림 내부 버퍼) 에 쓰인다.
//
// - allocate 는 alignof(std::max_align_t) 정렬을 보장해야 한다 (malloc 과 같은 계약). 실패하면 nullptr.
// - deallocate 는 allocate 가 돌려준 포인터만 받는다 (nullptr 은 오지 않는다).
// - 함수 포인터가 둘 다 nullptr 이면 기본 (std::malloc / std::free).
// - 호출은 그 Context · Stream 을 쓰는 스레드에서 일어난다 (Allocator 가 스레드 안전할 필요는 없다,
//   같은 Allocator 를 여러 Context 에 동시에 쓸 때만 필요하다).
//
// std::vector 를 돌려주는 편의 API 의 결과 버퍼는 std::allocator 를 쓴다 — 결과 메모리를 직접 관리하려면
// 사용자 출력 버퍼 (span) API 를 쓴다. docs/MemoryManagement.md

#include <compressoryta/core/Types.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

struct Allocator {
    void* (*allocate)(void* userData, usize size) = nullptr;
    void (*deallocate)(void* userData, void* pointer) = nullptr;
    void* userData = nullptr;

    [[nodiscard]] bool isDefault() const noexcept { return allocate == nullptr && deallocate == nullptr; }
    // 둘 다 있거나 둘 다 없어야 한다
    [[nodiscard]] bool isValid() const noexcept { return (allocate == nullptr) == (deallocate == nullptr); }
};

} // namespace compressoryta
