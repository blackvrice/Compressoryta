add_executable(compressoryta_bench bench_main.cpp)
target_link_libraries(compressoryta_bench PRIVATE Compressoryta::Compressoryta compressoryta_warnings)
target_compile_definitions(compressoryta_bench PRIVATE
    CMPR_BENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
