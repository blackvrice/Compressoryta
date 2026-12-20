# Versioning

- SemVer: `MAJOR.MINOR.PATCH`. 현재 **0.1.0**.
- **0.x**: MINOR 가 오르면 C++ API · ABI 가 바뀔 수 있다. 같은 0.MINOR 안의 PATCH 는 호환.
  - CMake: `find_package(Compressoryta 0.1)` 은 0.1.x 만 받는다 (SameMinorVersion).
  - C++ 심볼은 inline namespace `compressoryta::abi_v0_1` 안에 있다 — 다른 MINOR 의 헤더와 라이브러리를 섞으면 링크가 실패한다
    (조용한 ABI 불일치 대신). MSVC 는 `#pragma detect_mismatch("compressoryta_abi", ...)` 도 쓴다.
- **C ABI** 는 따로 `CMPR_C_ABI_VERSION` (현재 1). 구조체는 `struct_size` 로 확장한다. 1.0.0 부터 장기 호환 정책을 둔다.
- **데이터 형식**: 0.1.0 은 표준 형식만 만든다 (zstd · LZ4 · zlib · gzip · DEFLATE) — 그 형식들의 호환성은 각 표준을 따른다.
  자체 Compressoryta Frame (0.3.0) 은 Format Version 필드로 따로 관리한다 (docs/FrameFormat.md).
- 런타임 조회: `libraryVersion()` / `cmpr_get_version_string()`, 컴파일 시간: `COMPRESSORYTA_VERSION_*` (core/Version.hpp).
- 변경 내역: CHANGELOG.md · 계획: ROADMAP.md.
