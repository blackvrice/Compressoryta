# 설치된 Compressoryta 패키지만 쓰는 외부 소비자 프로젝트 (저장소 소스를 참조하지 않는다).
cmake_minimum_required(VERSION 3.25)
project(CompressorytaConsumer LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Compressoryta 0.1 CONFIG REQUIRED)
message(STATUS "Compressoryta ${Compressoryta_VERSION} (${Compressoryta_PLATFORM_ID}, shared=${Compressoryta_SHARED})")

enable_testing()
add_executable(consumer_cpp main.cpp)
target_link_libraries(consumer_cpp PRIVATE Compressoryta::Compressoryta)
add_test(NAME consumer_cpp COMMAND consumer_cpp)

if(COMPRESSORYTA_ENABLE_C_API)
    add_executable(consumer_c main.c)
    set_target_properties(consumer_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    # 정적 라이브러리는 C++ 런타임이 필요하다 — C++ 링커로 링크
    set_target_properties(consumer_c PROPERTIES LINKER_LANGUAGE CXX)
    target_link_libraries(consumer_c PRIVATE Compressoryta::Compressoryta)
    add_test(NAME consumer_c COMMAND consumer_c)
endif()

if(WIN32 AND Compressoryta_SHARED)
    # 실행 파일 옆에 DLL 복사
    foreach(t consumer_cpp consumer_c)
        if(TARGET ${t})
            add_custom_command(TARGET ${t} POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                $<TARGET_RUNTIME_DLLS:${t}> $<TARGET_FILE_DIR:${t}> COMMAND_EXPAND_LISTS)
        endif()
    endforeach()
endif()
