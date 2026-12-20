#pragma once
// 공개 심볼 내보내기 매크로.
//
// 정적 라이브러리: 비어 있다. 공유 라이브러리 (COMPRESSORYTA_SHARED, CMake 타깃이 자동으로 정의):
//   Windows — 라이브러리 빌드 중 dllexport, 소비자 dllimport
//   그 밖   — visibility("default") (라이브러리는 -fvisibility=hidden 으로 빌드된다)
// 내장 서드파티 (LZ4 · zstd · zlib) 심볼은 내보내지 않는다.

#include <compressoryta/core/Version.hpp>

#if defined(COMPRESSORYTA_SHARED)
#  if defined(_WIN32)
#    if defined(COMPRESSORYTA_BUILDING)
#      define COMPRESSORYTA_API __declspec(dllexport)
#    else
#      define COMPRESSORYTA_API __declspec(dllimport)
#    endif
#  else
#    define COMPRESSORYTA_API __attribute__((visibility("default")))
#  endif
#else
#  define COMPRESSORYTA_API
#endif
