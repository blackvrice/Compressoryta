# 내장 서드파티 압축 라이브러리 (third_party/, 버전: third_party/dependencies.json).
#
# 각 라이브러리는 OBJECT 라이브러리로 컴파일되어 Compressoryta 안에 들어간다 ($<TARGET_OBJECTS:...>).
#  - 공개 헤더에 노출하지 않는다 (cmpr_tp_headers 는 BUILD_INTERFACE 전용).
#  - 공유 라이브러리에서는 서드파티 심볼을 내보내지 않는다 (가시성 hidden, *_VISIBILITY 매크로를 비운다).
#  - zlib 은 Z_PREFIX 로 심볼 이름을 z_ 로 바꿔 다른 zlib 과의 충돌을 줄인다.
#  - LZ4 내장 xxHash 는 XXH_NAMESPACE=CMPR_LZ4_ (zstd 내장 xxHash 는 upstream 기본 ZSTD_).
# 서드파티 소스는 고치지 않는다 — 경고는 끈다 (upstream 코드).

set(_cmpr_tp "${PROJECT_SOURCE_DIR}/third_party")

add_library(cmpr_tp_headers INTERFACE)
target_compile_definitions(cmpr_tp_headers INTERFACE
    Z_PREFIX
    LZ4LIB_VISIBILITY=
    LZ4FLIB_VISIBILITY=
    ZSTDLIB_VISIBLE=
    ZSTDLIB_HIDDEN=
    ZSTDERRORLIB_VISIBLE=
    ZSTDERRORLIB_HIDDEN=
    ZDICTLIB_VISIBLE=
    ZDICTLIB_HIDDEN=)
target_include_directories(cmpr_tp_headers SYSTEM INTERFACE
    "${_cmpr_tp}/lz4"
    "${_cmpr_tp}/zstd/lib"
    "${_cmpr_tp}/zlib"
    "${_cmpr_tp}")

function(_cmpr_tp_object_library name)
    add_library(${name} OBJECT ${ARGN})
    target_link_libraries(${name} PRIVATE cmpr_tp_headers)
    set_target_properties(${name} PROPERTIES
        C_VISIBILITY_PRESET hidden
        POSITION_INDEPENDENT_CODE ON
        FOLDER third_party)
    if(MSVC)
        target_compile_options(${name} PRIVATE /W0)
    else()
        target_compile_options(${name} PRIVATE -w)
    endif()
endfunction()

if(COMPRESSORYTA_ENABLE_LZ4)
    _cmpr_tp_object_library(cmpr_tp_lz4
        "${_cmpr_tp}/lz4/lz4.c"
        "${_cmpr_tp}/lz4/lz4hc.c"
        "${_cmpr_tp}/lz4/lz4frame.c"
        "${_cmpr_tp}/lz4/xxhash.c")
    # LZ4 의 xxHash 만 이름을 바꾼다 (zstd 내장 xxHash 는 upstream 기본 ZSTD_ 접두사). 전역으로 걸면 두 xxhash.c 가 같은 이름이 된다
    target_compile_definitions(cmpr_tp_lz4 PRIVATE XXH_NAMESPACE=CMPR_LZ4_)
endif()

if(COMPRESSORYTA_ENABLE_ZSTD)
    file(GLOB _cmpr_zstd_sources CONFIGURE_DEPENDS
        "${_cmpr_tp}/zstd/lib/common/*.c"
        "${_cmpr_tp}/zstd/lib/compress/*.c"
        "${_cmpr_tp}/zstd/lib/decompress/*.c")
    # zstdmt_compress.c 는 ZSTD_MULTITHREAD 없이 빈 번역 단위가 된다 (0.1.0 은 codec 내부 스레드를 쓰지 않는다)
    _cmpr_tp_object_library(cmpr_tp_zstd ${_cmpr_zstd_sources})
    # ASM 디코더 (huf_decompress_amd64.S) 는 쓰지 않는다 — 모든 컴파일러 · 플랫폼에서 같은 C 경로 (docs/Dependencies.md)
    target_compile_definitions(cmpr_tp_zstd PRIVATE ZSTD_DISABLE_ASM=1 ZSTD_LEGACY_SUPPORT=0 ZSTD_NO_TRACE=1)
endif()

if(COMPRESSORYTA_ENABLE_DEFLATE)
    _cmpr_tp_object_library(cmpr_tp_zlib
        "${_cmpr_tp}/zlib/adler32.c"
        "${_cmpr_tp}/zlib/compress.c"
        "${_cmpr_tp}/zlib/crc32.c"
        "${_cmpr_tp}/zlib/deflate.c"
        "${_cmpr_tp}/zlib/infback.c"
        "${_cmpr_tp}/zlib/inffast.c"
        "${_cmpr_tp}/zlib/inflate.c"
        "${_cmpr_tp}/zlib/inftrees.c"
        "${_cmpr_tp}/zlib/trees.c"
        "${_cmpr_tp}/zlib/uncompr.c"
        "${_cmpr_tp}/zlib/zutil.c")
    if(MSVC)
        target_compile_definitions(cmpr_tp_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
    else()
        include(CheckIncludeFile)
        check_include_file(unistd.h CMPR_HAVE_UNISTD_H)
        if(CMPR_HAVE_UNISTD_H)
            target_compile_definitions(cmpr_tp_zlib PRIVATE HAVE_UNISTD_H)
        endif()
    endif()
endif()

# 내장 버전 (CodecInfo · manifest 에 쓰인다) — third_party/dependencies.json 과 같아야 한다
file(READ "${_cmpr_tp}/dependencies.json" _cmpr_deps_json)
string(JSON _cmpr_dep_count LENGTH "${_cmpr_deps_json}" dependencies)
math(EXPR _cmpr_dep_last "${_cmpr_dep_count} - 1")
foreach(_i RANGE ${_cmpr_dep_last})
    string(JSON _n GET "${_cmpr_deps_json}" dependencies ${_i} name)
    string(JSON _v GET "${_cmpr_deps_json}" dependencies ${_i} version)
    string(TOUPPER "${_n}" _n)
    set(COMPRESSORYTA_TP_VERSION_${_n} "${_v}")
endforeach()
