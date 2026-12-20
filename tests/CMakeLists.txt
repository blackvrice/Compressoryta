# 시험: doctest 단위 시험 · 공식 라이브러리 상호운용 · C ABI (순수 C) · fuzz smoke · CLI / 외부 도구 상호운용.
# 라벨: unit, interop, c_api, fuzz, cli, external (외부 도구가 없으면 SKIPPED — 종료 코드 77)

set(_cmpr_doctest_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

# ---- 단위 시험 ----
add_executable(compressoryta_tests
    main.cpp
    unit/test_core.cpp
    unit/test_roundtrip.cpp
    unit/test_stream.cpp
    unit/test_safety.cpp
    unit/test_file.cpp
    unit/test_checksum.cpp)
target_include_directories(compressoryta_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${_cmpr_doctest_dir}")
target_link_libraries(compressoryta_tests PRIVATE Compressoryta::Compressoryta compressoryta_warnings)
if(MSVC)
    target_compile_options(compressoryta_tests PRIVATE /bigobj)
endif()
add_test(NAME unit COMMAND compressoryta_tests --no-intro)
set_tests_properties(unit PROPERTIES LABELS "unit" TIMEOUT 900)

# ---- 공식 라이브러리 API 와의 상호운용 ----
# 정적 빌드: 서드파티 심볼이 Compressoryta 정적 라이브러리 안에 있다.
# 공유 빌드: 서드파티 심볼을 내보내지 않으므로 같은 OBJECT 라이브러리를 시험 실행 파일에 직접 링크한다.
if(COMPRESSORYTA_ENABLE_LZ4 OR COMPRESSORYTA_ENABLE_ZSTD OR COMPRESSORYTA_ENABLE_DEFLATE)
    add_executable(compressoryta_interop_tests main.cpp interop/test_native_interop.cpp)
    target_include_directories(compressoryta_interop_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${_cmpr_doctest_dir}")
    target_link_libraries(compressoryta_interop_tests PRIVATE Compressoryta::Compressoryta cmpr_tp_headers
        compressoryta_warnings)
    foreach(_lib IN ITEMS LZ4 ZSTD DEFLATE)
        if(COMPRESSORYTA_ENABLE_${_lib})
            string(REPLACE "DEFLATE" "ZLIB" _def "${_lib}")
            target_compile_definitions(compressoryta_interop_tests PRIVATE CMPR_TEST_HAVE_${_def})
        endif()
    endforeach()
    if(COMPRESSORYTA_BUILD_SHARED)
        foreach(_tp IN ITEMS cmpr_tp_lz4 cmpr_tp_zstd cmpr_tp_zlib)
            if(TARGET ${_tp})
                target_sources(compressoryta_interop_tests PRIVATE $<TARGET_OBJECTS:${_tp}>)
            endif()
        endforeach()
    endif()
    add_test(NAME interop_native COMMAND compressoryta_interop_tests --no-intro)
    set_tests_properties(interop_native PROPERTIES LABELS "interop")
endif()

# ---- C ABI (C11) ----
if(COMPRESSORYTA_ENABLE_C_API)
    add_executable(compressoryta_c_api_test c_api/test_c_api.c)
    set_target_properties(compressoryta_c_api_test PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON
        C_EXTENSIONS OFF LINKER_LANGUAGE CXX)
    target_link_libraries(compressoryta_c_api_test PRIVATE Compressoryta::Compressoryta compressoryta_warnings)
    add_test(NAME c_api COMMAND compressoryta_c_api_test)
    set_tests_properties(c_api PROPERTIES LABELS "c_api")
endif()

# ---- fuzz smoke (결정적 변형 입력) ----
add_executable(compressoryta_fuzz fuzz/fuzz_decompress.cpp)
target_link_libraries(compressoryta_fuzz PRIVATE Compressoryta::Compressoryta compressoryta_warnings)
add_test(NAME fuzz_smoke COMMAND compressoryta_fuzz 4000)
set_tests_properties(fuzz_smoke PROPERTIES LABELS "fuzz" TIMEOUT 900)

# ---- CLI · 외부 도구 상호운용 (python zstd/zlib, GNU gzip) ----
if(COMPRESSORYTA_BUILD_CLI)
    find_package(Python3 3.8 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        # 외부 압축 도구 (없으면 그 항목만 SKIPPED). Windows 는 Git for Windows 의 usr/bin 도 찾는다
        set(_cmpr_tool_hints "$ENV{ProgramFiles}/Git/usr/bin" "C:/Program Files/Git/usr/bin")
        set(_cmpr_tool_args "")
        foreach(_tool IN ITEMS gzip zstd lz4)
            find_program(COMPRESSORYTA_${_tool}_TOOL NAMES ${_tool} HINTS ${_cmpr_tool_hints})
            if(COMPRESSORYTA_${_tool}_TOOL)
                list(APPEND _cmpr_tool_args --${_tool} "${COMPRESSORYTA_${_tool}_TOOL}")
            endif()
        endforeach()
        add_test(NAME cli_and_external_interop
            COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/interop/cli_interop.py"
                    --cli $<TARGET_FILE:compressoryta_cli>
                    --work "${CMAKE_CURRENT_BINARY_DIR}/cli_interop_work"
                    ${_cmpr_tool_args})
        set_tests_properties(cli_and_external_interop PROPERTIES LABELS "cli;external" SKIP_RETURN_CODE 77
            TIMEOUT 600)
    else()
        message(STATUS "Compressoryta: Python3 not found - cli_and_external_interop test is not registered (UNVERIFIED)")
    endif()
endif()
