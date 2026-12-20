cmake_minimum_required(VERSION 3.28)
project(Compressoryta VERSION 0.1.0 DESCRIPTION "Cross-platform lossless data compression SDK" LANGUAGES C CXX)

# Compressoryta — 독립 C++23 무손실 압축 SDK. docs/Architecture.md
#
# 타깃: Compressoryta::Compressoryta (정적 또는 공유 — 한 빌드 트리에 한 종류)
#   Core (오류 · 옵션 · 제한 · Context) · Codec (Store · LZ4 Block/Frame · Zstandard · Raw DEFLATE · zlib · gzip)
#   · Streaming · File · Checksum · Profile · C ABI
#
# 필수 외부 SDK 의존성: 없음 (docs/Dependencies.md — Axiontela 재사용 검토 결과 포함)
# 내장 서드파티: LZ4 · Zstandard · zlib · xxHash (third_party/, 버전 고정: third_party/dependencies.json)
#   라이브러리 안에 정적으로 컴파일하고 공개 헤더에 노출하지 않는다.

set(COMPRESSORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})

# --- 라이브러리 형태 -------------------------------------------------------------
option(COMPRESSORYTA_BUILD_SHARED "Build Compressoryta as a shared library" OFF)
if(COMPRESSORYTA_BUILD_SHARED)
    set(_cmpr_static_default OFF)
else()
    set(_cmpr_static_default ON)
endif()
option(COMPRESSORYTA_BUILD_STATIC "Build Compressoryta as a static library" ${_cmpr_static_default})
if(COMPRESSORYTA_BUILD_SHARED AND COMPRESSORYTA_BUILD_STATIC)
    message(FATAL_ERROR "Compressoryta: COMPRESSORYTA_BUILD_SHARED and COMPRESSORYTA_BUILD_STATIC are exclusive (one build tree = one library type)")
endif()
if(NOT COMPRESSORYTA_BUILD_SHARED AND NOT COMPRESSORYTA_BUILD_STATIC)
    message(FATAL_ERROR "Compressoryta: enable COMPRESSORYTA_BUILD_SHARED or COMPRESSORYTA_BUILD_STATIC")
endif()
set(BUILD_SHARED_LIBS ${COMPRESSORYTA_BUILD_SHARED})

option(COMPRESSORYTA_BUILD_TESTS "Build Compressoryta tests" ${COMPRESSORYTA_IS_TOP_LEVEL})
option(COMPRESSORYTA_BUILD_EXAMPLES "Build Compressoryta examples" ${COMPRESSORYTA_IS_TOP_LEVEL})
option(COMPRESSORYTA_BUILD_BENCHMARKS "Build Compressoryta benchmarks" ${COMPRESSORYTA_IS_TOP_LEVEL})
option(COMPRESSORYTA_BUILD_CLI "Build compressoryta-cli" ${COMPRESSORYTA_IS_TOP_LEVEL})
option(COMPRESSORYTA_INSTALL "Generate install rules" ON)
option(COMPRESSORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors (Compressoryta sources only)" OFF)
option(COMPRESSORYTA_ENABLE_SANITIZERS "ASan (+UBSan on GCC/Clang)" OFF)

# --- 0.1.0 에 구현된 선택 기능 --------------------------------------------------------
option(COMPRESSORYTA_ENABLE_LZ4 "LZ4 Block + LZ4 Frame (+ HC levels), bundled LZ4" ON)
option(COMPRESSORYTA_ENABLE_ZSTD "Zstandard, bundled zstd" ON)
option(COMPRESSORYTA_ENABLE_DEFLATE "Raw DEFLATE + zlib + gzip, bundled zlib" ON)
option(COMPRESSORYTA_ENABLE_C_API "C ABI (compressoryta/c_api/compressoryta.h)" ON)

# --- 예약된 선택 기능 (0.1.0 에는 구현이 없다 — 켜면 구성 단계에서 실패한다) ---------------------
foreach(_cmpr_reserved IN ITEMS BROTLI LZMA DICTIONARY PARALLEL COMPUTORYTA)
    option(COMPRESSORYTA_ENABLE_${_cmpr_reserved} "Reserved — not implemented in Compressoryta ${PROJECT_VERSION} (see ROADMAP.md)" OFF)
    if(COMPRESSORYTA_ENABLE_${_cmpr_reserved})
        message(FATAL_ERROR "Compressoryta ${PROJECT_VERSION}: COMPRESSORYTA_ENABLE_${_cmpr_reserved} is not implemented yet (see ROADMAP.md)")
    endif()
endforeach()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/CompressorytaCompilerSettings.cmake)
include(cmake/CompressorytaPlatform.cmake)
include(cmake/CompressorytaThirdParty.cmake)

# --- 버전 헤더 ---------------------------------------------------------------
set(COMPRESSORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED COMPRESSORYTA_GIT_COMMIT)
    find_package(Git QUIET)
    set(COMPRESSORYTA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE COMPRESSORYTA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT COMPRESSORYTA_GIT_COMMIT)
            set(COMPRESSORYTA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
set(COMPRESSORYTA_C_ABI_VERSION 1)
configure_file(cmake/Version.hpp.in "${COMPRESSORYTA_GENERATED_INCLUDE_DIR}/compressoryta/core/Version.hpp" @ONLY)

# --- 라이브러리 ---------------------------------------------------------------
add_library(Compressoryta
    src/core/Version.cpp
    src/core/Error.cpp
    src/core/Allocator.cpp
    src/core/Context.cpp
    src/core/Driver.cpp
    src/core/Compress.cpp
    src/codec/Registry.cpp
    src/codec/Profile.cpp
    src/codecs/store/StoreCodec.cpp
    src/stream/Stream.cpp
    src/file/FileCompression.cpp
    src/checksum/Checksum.cpp)
add_library(Compressoryta::Compressoryta ALIAS Compressoryta)
set_target_properties(Compressoryta PROPERTIES
    EXPORT_NAME Compressoryta
    OUTPUT_NAME Compressoryta
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)

set(_cmpr_codec_defs "")
if(COMPRESSORYTA_ENABLE_LZ4)
    target_sources(Compressoryta PRIVATE src/codecs/lz4/Lz4Codec.cpp $<TARGET_OBJECTS:cmpr_tp_lz4>)
    list(APPEND _cmpr_codec_defs COMPRESSORYTA_HAS_LZ4=1)
endif()
if(COMPRESSORYTA_ENABLE_ZSTD)
    target_sources(Compressoryta PRIVATE src/codecs/zstd/ZstdCodec.cpp $<TARGET_OBJECTS:cmpr_tp_zstd>)
    list(APPEND _cmpr_codec_defs COMPRESSORYTA_HAS_ZSTD=1)
endif()
if(COMPRESSORYTA_ENABLE_DEFLATE)
    target_sources(Compressoryta PRIVATE src/codecs/deflate/DeflateCodec.cpp $<TARGET_OBJECTS:cmpr_tp_zlib>)
    list(APPEND _cmpr_codec_defs COMPRESSORYTA_HAS_DEFLATE=1)
endif()
target_compile_definitions(Compressoryta PRIVATE ${_cmpr_codec_defs})

if(COMPRESSORYTA_ENABLE_C_API)
    target_sources(Compressoryta PRIVATE src/c_api/CApi.cpp)
endif()

if(BUILD_SHARED_LIBS)
    # 공개 C++ · C 심볼은 COMPRESSORYTA_API / CMPR_API 로 명시적으로 내보낸다. 서드파티 심볼은 내보내지 않는다.
    target_compile_definitions(Compressoryta PUBLIC COMPRESSORYTA_SHARED PRIVATE COMPRESSORYTA_BUILDING)
endif()

if(MSVC)
    set_target_properties(Compressoryta PROPERTIES
        COMPILE_PDB_NAME Compressoryta
        COMPILE_PDB_NAME_DEBUG Compressorytad
        COMPILE_PDB_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/pdb/$<CONFIG>")
endif()
target_include_directories(Compressoryta PUBLIC
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${COMPRESSORYTA_GENERATED_INCLUDE_DIR}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_include_directories(Compressoryta PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_features(Compressoryta PUBLIC cxx_std_23)
# 공개 헤더는 UTF-8 (주석 한국어). MSVC 가 시스템 코드 페이지 (예: CP949) 로 읽으면 줄 끝이 깨진다 — 소비자에게도 전파한다.
# (CMake 를 쓰지 않는 소비자를 위해 공개 헤더에는 UTF-8 BOM 도 있다)
target_compile_options(Compressoryta PUBLIC
    "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/utf-8>"
    "$<$<COMPILE_LANG_AND_ID:C,MSVC>:/utf-8>")
target_link_libraries(Compressoryta PRIVATE
    $<BUILD_INTERFACE:cmpr_tp_headers>
    $<BUILD_INTERFACE:compressoryta_warnings>)

if(COMPRESSORYTA_BUILD_CLI)
    add_subdirectory(src/cli)
endif()
if(COMPRESSORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(COMPRESSORYTA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(COMPRESSORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(COMPRESSORYTA_INSTALL)
    include(cmake/CompressorytaInstall.cmake)
endif()
