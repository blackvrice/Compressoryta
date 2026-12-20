#pragma once
// 기본 정수 · 바이트 타입.

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#include <compressoryta/core/Export.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using usize = std::size_t;

using ByteSpan = std::span<std::byte>;
using ConstByteSpan = std::span<const std::byte>;

// "제한 없음" — ResourceLimits 의 각 항목에 쓴다
inline constexpr u64 kUnlimited = std::numeric_limits<u64>::max();

inline constexpr u64 kKiB = 1024;
inline constexpr u64 kMiB = 1024 * kKiB;
inline constexpr u64 kGiB = 1024 * kMiB;

// 임의 객체 · 문자열을 바이트 span 으로 (복사 없음)
[[nodiscard]] inline ConstByteSpan asBytes(const void* data, usize size) noexcept {
    return {static_cast<const std::byte*>(data), size};
}
// 문자열 내용 (std::string · 리터럴 · string_view). 끝의 NUL 은 포함하지 않는다
[[nodiscard]] inline ConstByteSpan asBytes(std::string_view text) noexcept {
    return {reinterpret_cast<const std::byte*>(text.data()), text.size()};
}
[[nodiscard]] inline ByteSpan asWritableBytes(void* data, usize size) noexcept {
    return {static_cast<std::byte*>(data), size};
}

} // namespace compressoryta
