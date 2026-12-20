# 바이너리 SDK 패키지를 만든다 (Debug + Release 를 한 패키지에).
#
#   cmake -DPRESET=windows-msvc [-DOUTPUT_DIR=out/packages] -P tools/package.cmake
#
# 앞서 빌드되어 있어야 한다: cmake --build --preset <PRESET>-debug 와 -release (스크립트는 다시 빌드하지 않는다)
# 결과 (OUTPUT_DIR):
#   Compressoryta-<ver>-<platform>[-shared]/       include · lib · bin · share/cmake/Compressoryta · licenses · docs ·
#                                                  share/compressoryta/examples · README.md · CHANGELOG.md · VERSION ·
#                                                  manifest.json · checksums.sha256
#   Compressoryta-<ver>-<platform>[-shared].zip    (Windows) / .tar.gz (그 밖) + .sha256
# 서드파티 압축 라이브러리는 라이브러리 안에 들어 있다 (헤더는 배포하지 않는다, 라이선스는 licenses/).
cmake_minimum_required(VERSION 3.28)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT PRESET)
    message(FATAL_ERROR "usage: cmake -DPRESET=<configure preset> -P tools/package.cmake")
endif()
if(NOT OUTPUT_DIR)
    set(OUTPUT_DIR "${ROOT}/out/packages")
endif()
get_filename_component(OUTPUT_DIR "${OUTPUT_DIR}" ABSOLUTE BASE_DIR "${ROOT}")
if(NOT BUILD_DIR)
    set(BUILD_DIR "${ROOT}/build/${PRESET}")
endif()
if(NOT EXISTS "${BUILD_DIR}/CMakeFiles/compressoryta-package-info.txt")
    message(FATAL_ERROR "not configured with COMPRESSORYTA_INSTALL=ON: ${BUILD_DIR} (run cmake --preset ${PRESET})")
endif()
file(STRINGS "${BUILD_DIR}/CMakeFiles/compressoryta-package-info.txt" info_lines)
foreach(line IN LISTS info_lines)
    if(line MATCHES "^([A-Z0-9_]+)=(.*)$")
        set(INFO_${CMAKE_MATCH_1} "${CMAKE_MATCH_2}")
    endif()
endforeach()
if(NOT CONFIGS)
    set(CONFIGS Debug Release)
endif()

set(name "Compressoryta-${INFO_VERSION}-${INFO_PLATFORM}")
if(INFO_LIBRARY_TYPE STREQUAL "shared")
    string(APPEND name "-shared")
endif()
set(stage "${OUTPUT_DIR}/${name}")
file(REMOVE_RECURSE "${stage}")

# Debug 먼저, Release 나중 (bin/compressoryta-cli 는 Release 가 남는다)
foreach(config IN LISTS CONFIGS)
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config ${config} --prefix "${stage}"
        RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "install (${config}) failed - build it first: cmake --build --preset ${PRESET}-<config>")
    endif()
endforeach()

# 개발 환경의 절대 경로가 남지 않았는가
file(GLOB_RECURSE text_files "${stage}/*.cmake" "${stage}/*.hpp" "${stage}/*.h" "${stage}/*.md" "${stage}/*.txt"
    "${stage}/*.json")
# 경로 뒤에 구분자까지 붙여 찾는다 (컨테이너의 ROOT=/work 가 ".github/workflows" 같은 글자와 겹치지 않게)
foreach(root_dir IN ITEMS "${ROOT}" "${BUILD_DIR}")
    set(root_path "${root_dir}/")
    string(REPLACE "/" "\\" root_native "${root_path}")
    foreach(f IN LISTS text_files)
        file(READ "${f}" content)
        string(FIND "${content}" "${root_path}" p1)
        string(FIND "${content}" "${root_native}" p2)
        if(NOT p1 EQUAL -1 OR NOT p2 EQUAL -1)
            message(FATAL_ERROR "absolute development path '${root_path}' found in ${f}")
        endif()
    endforeach()
endforeach()

# 서드파티 헤더 · 구현 소스가 섞이지 않았는가
file(GLOB_RECURSE leaked RELATIVE "${stage}" "${stage}/*.c" "${stage}/*.cpp" "${stage}/zstd.h" "${stage}/lz4*.h"
    "${stage}/zlib.h" "${stage}/xxhash.h")
list(FILTER leaked EXCLUDE REGEX "^share/compressoryta/examples/")
if(leaked)
    message(FATAL_ERROR "package contains implementation sources or third-party headers: ${leaked}")
endif()

file(GLOB_RECURSE all_files RELATIVE "${stage}" "${stage}/*")
list(SORT all_files)
set(checksums "")
set(libs_json "")
foreach(f IN LISTS all_files)
    file(SHA256 "${stage}/${f}" h)
    string(APPEND checksums "${h}  ${f}\n")
    if(f MATCHES "^(lib|bin)/[^/]+\\.(lib|a|dll|so[.0-9]*|dylib|exe)$" OR f MATCHES "^bin/compressoryta-cli$")
        if(libs_json)
            string(APPEND libs_json ",\n    ")
        endif()
        string(APPEND libs_json "{\"file\": \"${f}\", \"sha256\": \"${h}\"}")
    endif()
endforeach()

set(codecs_json "")
foreach(c IN LISTS INFO_CODECS)
    if(codecs_json)
        string(APPEND codecs_json ", ")
    endif()
    string(APPEND codecs_json "\"${c}\"")
endforeach()
set(configs_json "")
foreach(c IN LISTS CONFIGS)
    if(configs_json)
        string(APPEND configs_json ", ")
    endif()
    string(APPEND configs_json "\"${c}\"")
endforeach()
if(INFO_C_API)
    set(c_api_json "{\"header\": \"include/compressoryta/c_api/compressoryta.h\", \"abiVersion\": ${INFO_C_ABI_VERSION}}")
else()
    set(c_api_json "null")
endif()
string(TIMESTAMP now "%Y-%m-%dT%H:%M:%SZ" UTC)
file(WRITE "${stage}/manifest.json" "{
  \"format\": 1,
  \"name\": \"Compressoryta\",
  \"version\": \"${INFO_VERSION}\",
  \"gitCommit\": \"${INFO_GIT_COMMIT}\",
  \"createdUtc\": \"${now}\",
  \"platform\": \"${INFO_PLATFORM}\",
  \"compiler\": {\"id\": \"${INFO_COMPILER_ID}\", \"version\": \"${INFO_COMPILER_VERSION}\"},
  \"cxxStandard\": 23,
  \"abi\": {\"namespace\": \"compressoryta::abi_v0_1\", \"compatibility\": \"same MAJOR.MINOR (0.x)\"},
  \"configurations\": [${configs_json}],
  \"debugPostfix\": \"d\",
  \"libraryType\": \"${INFO_LIBRARY_TYPE}\",
  \"target\": \"Compressoryta::Compressoryta\",
  \"codecs\": [${codecs_json}],
  \"cApi\": ${c_api_json},
  \"dependencies\": [],
  \"embeddedThirdParty\": [
    {\"name\": \"lz4\", \"version\": \"${INFO_LZ4_VERSION}\", \"license\": \"BSD-2-Clause\"},
    {\"name\": \"zstd\", \"version\": \"${INFO_ZSTD_VERSION}\", \"license\": \"BSD-3-Clause\"},
    {\"name\": \"zlib\", \"version\": \"${INFO_ZLIB_VERSION}\", \"license\": \"Zlib\"},
    {\"name\": \"xxHash\", \"version\": \"${INFO_XXHASH_VERSION}\", \"license\": \"BSD-2-Clause\"}
  ],
  \"files\": [
    ${libs_json}
  ],
  \"checksums\": \"checksums.sha256\"
}
")
file(SHA256 "${stage}/manifest.json" mh)
string(APPEND checksums "${mh}  manifest.json\n")
file(WRITE "${stage}/checksums.sha256" "${checksums}")

if(INFO_PLATFORM MATCHES "^windows")
    set(ext zip)
    set(tarflags cf)
    set(tarfmt --format=zip)
else()
    set(ext tar.gz)
    set(tarflags czf)
    set(tarfmt "")
endif()
set(archive "${OUTPUT_DIR}/${name}.${ext}")
file(REMOVE "${archive}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar ${tarflags} "${archive}" ${tarfmt} "${name}"
    WORKING_DIRECTORY "${OUTPUT_DIR}" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "archive failed: ${archive}")
endif()
file(SHA256 "${archive}" ah)
file(WRITE "${archive}.sha256" "${ah}  ${name}.${ext}\n")
file(SIZE "${archive}" asize)
list(LENGTH all_files nfiles)
message(STATUS "package: ${archive} (${asize} bytes, ${nfiles} files)")
