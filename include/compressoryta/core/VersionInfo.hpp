#pragma once
// 실행 중인 라이브러리의 버전 (헤더의 COMPRESSORYTA_VERSION_* 는 컴파일 시점 값).

#include <string_view>

#include <compressoryta/core/Types.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

struct VersionInfo {
    u32 major = 0;
    u32 minor = 0;
    u32 patch = 0;
    std::string_view string;    // "0.1.0"
    std::string_view gitCommit; // 빌드한 커밋 ("unknown" 일 수 있다)
    u32 cAbiVersion = 0;
};

[[nodiscard]] COMPRESSORYTA_API VersionInfo libraryVersion() noexcept;

} // namespace compressoryta
