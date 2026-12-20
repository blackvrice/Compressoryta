# 설치 · CMake 패키지 내보내기. 설치 트리 (= 바이너리 패키지 배치):
#   include/compressoryta/...            공개 헤더 (+ 생성된 core/Version.hpp)
#   lib/                                 정적 라이브러리 · import 라이브러리 · (Unix) 공유 라이브러리
#   bin/                                 (Windows) DLL · compressoryta-cli
#   share/cmake/Compressoryta/           CompressorytaConfig.cmake · Targets · ConfigVersion
#   docs/                     문서
#   licenses/                            LICENSE · THIRD_PARTY_NOTICES.md · 서드파티 라이선스 원문

set(COMPRESSORYTA_INSTALL_CMAKEDIR "share/cmake/Compressoryta" CACHE STRING "CMake package config install dir")

install(TARGETS Compressoryta
    EXPORT CompressorytaTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT dev
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT runtime
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT runtime
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/compressoryta" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    COMPONENT dev FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(FILES "${COMPRESSORYTA_GENERATED_INCLUDE_DIR}/compressoryta/core/Version.hpp"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/compressoryta/core COMPONENT dev)

if(MSVC AND BUILD_SHARED_LIBS)
    install(FILES $<TARGET_PDB_FILE:Compressoryta> DESTINATION ${CMAKE_INSTALL_BINDIR} OPTIONAL COMPONENT runtime)
endif()

install(EXPORT CompressorytaTargets
    NAMESPACE Compressoryta::
    DESTINATION ${COMPRESSORYTA_INSTALL_CMAKEDIR}
    COMPONENT dev)

compressoryta_platform_id(COMPRESSORYTA_PLATFORM_ID)
configure_package_config_file(
    "${PROJECT_SOURCE_DIR}/cmake/CompressorytaConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/CompressorytaConfig.cmake"
    INSTALL_DESTINATION ${COMPRESSORYTA_INSTALL_CMAKEDIR})
# 0.x: 같은 minor 만 호환 (0.1.* ↔ 0.1.*). 1.0 이후 SameMajorVersion 으로 바꾼다 (docs/Versioning.md)
write_basic_package_version_file(
    "${PROJECT_BINARY_DIR}/CompressorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES
    "${PROJECT_BINARY_DIR}/CompressorytaConfig.cmake"
    "${PROJECT_BINARY_DIR}/CompressorytaConfigVersion.cmake"
    DESTINATION ${COMPRESSORYTA_INSTALL_CMAKEDIR}
    COMPONENT dev)

# 라이선스
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
    DESTINATION licenses COMPONENT runtime)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/lz4/LICENSE" DESTINATION licenses/lz4 COMPONENT runtime)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/zstd/LICENSE" DESTINATION licenses/zstd COMPONENT runtime)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/zlib/LICENSE" DESTINATION licenses/zlib COMPONENT runtime)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/xxhash/LICENSE" DESTINATION licenses/xxhash COMPONENT runtime)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/dependencies.json" DESTINATION licenses COMPONENT runtime)

# 문서 · 메타데이터
install(FILES "${PROJECT_SOURCE_DIR}/README.md" "${PROJECT_SOURCE_DIR}/CHANGELOG.md" "${PROJECT_SOURCE_DIR}/VERSION"
    DESTINATION . COMPONENT dev)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs/" DESTINATION docs COMPONENT dev)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/examples/" DESTINATION share/compressoryta/examples COMPONENT dev)

# tools/package.cmake 가 읽는 빌드 정보
set(_cmpr_codecs "store")
if(COMPRESSORYTA_ENABLE_LZ4)
    list(APPEND _cmpr_codecs lz4-block lz4)
endif()
if(COMPRESSORYTA_ENABLE_ZSTD)
    list(APPEND _cmpr_codecs zstd)
endif()
if(COMPRESSORYTA_ENABLE_DEFLATE)
    list(APPEND _cmpr_codecs deflate zlib gzip)
endif()
if(BUILD_SHARED_LIBS)
    set(_cmpr_libtype shared)
else()
    set(_cmpr_libtype static)
endif()
if(MSVC)
    set(_cmpr_msvc 1)
else()
    set(_cmpr_msvc 0)
endif()
file(WRITE "${PROJECT_BINARY_DIR}/CMakeFiles/compressoryta-package-info.txt"
"VERSION=${PROJECT_VERSION}
PLATFORM=${COMPRESSORYTA_PLATFORM_ID}
LIBRARY_TYPE=${_cmpr_libtype}
CODECS=${_cmpr_codecs}
C_API=${COMPRESSORYTA_ENABLE_C_API}
C_ABI_VERSION=${COMPRESSORYTA_C_ABI_VERSION}
CLI=${COMPRESSORYTA_BUILD_CLI}
GIT_COMMIT=${COMPRESSORYTA_GIT_COMMIT}
COMPILER_ID=${CMAKE_CXX_COMPILER_ID}
COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}
MSVC=${_cmpr_msvc}
LZ4_VERSION=${COMPRESSORYTA_TP_VERSION_LZ4}
ZSTD_VERSION=${COMPRESSORYTA_TP_VERSION_ZSTD}
ZLIB_VERSION=${COMPRESSORYTA_TP_VERSION_ZLIB}
XXHASH_VERSION=${COMPRESSORYTA_TP_VERSION_XXHASH}
")
