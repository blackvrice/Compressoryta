# Build

요구 사항: CMake 3.28+, Ninja, C++23 컴파일러 (MSVC 19.40+ / GCC 14+ / Clang 18+ / AppleClang 16+), Python 3 (선택: CLI · 외부 도구 상호운용 시험).

## Presets

| Configure preset | 내용 | 검증 상태 |
|---|---|---|
| `windows-msvc` | 정적, 모든 codec, `/W4 /WX` | 검증 (Debug · Release) |
| `windows-msvc-shared` | 공유 (DLL) | 검증 (Debug · Release) |
| `windows-msvc-minimal` | Store 만 (LZ4 · Zstd · DEFLATE · C API 끔) | 검증 (Debug) |
| `windows-msvc-asan` | MSVC AddressSanitizer | 검증 (Debug) |
| `windows-clang-cl` | clang-cl | Unverified (이 환경에 clang-cl 없음) |
| `linux-gcc` / `linux-gcc-shared` / `linux-clang` / `linux-clang-asan` | Linux | docs/Compatibility.md 참고 (Docker) |
| `macos-clang` | macOS | Unverified |

```powershell
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release
ctest --preset windows-msvc-release
```

Windows 에서 개발자 명령 프롬프트가 아니라면 저장소의 `build.cmd` 가 `vcvars64` 를 불러 준다: `.\build.cmd --preset windows-msvc`.

## CMake 옵션

| 옵션 | 기본 | 설명 |
|---|---|---|
| `COMPRESSORYTA_BUILD_STATIC` / `COMPRESSORYTA_BUILD_SHARED` | ON / OFF | 한 빌드 트리에 한 종류 (둘 다 켜면 오류) |
| `COMPRESSORYTA_BUILD_TESTS` · `_EXAMPLES` · `_BENCHMARKS` · `_CLI` | 최상위 프로젝트일 때 ON | |
| `COMPRESSORYTA_INSTALL` | ON | 설치 규칙 · CMake 패키지 |
| `COMPRESSORYTA_ENABLE_LZ4` · `_ZSTD` · `_DEFLATE` | ON | codec 선택 (끄면 그 형식은 `UnsupportedFormat`) |
| `COMPRESSORYTA_ENABLE_C_API` | ON | C ABI |
| `COMPRESSORYTA_WARNINGS_AS_ERRORS` | OFF (preset 은 ON) | Compressoryta 소스만 |
| `COMPRESSORYTA_ENABLE_SANITIZERS` | OFF | MSVC: ASan · GCC/Clang: ASan + UBSan |
| `COMPRESSORYTA_ENABLE_BROTLI` · `_LZMA` · `_DICTIONARY` · `_PARALLEL` · `_COMPUTORYTA` | OFF | 예약 — 켜면 configure 오류 (0.1.0 미구현) |

## 시험

`ctest` 라벨: `unit` (doctest 72 cases) · `interop` (공식 zstd/lz4/zlib API 양방향) · `c_api` (순수 C11) ·
`fuzz` (결정적 변형 입력 smoke) · `cli`/`external` (CLI 동작 + Python zlib/gzip/zstd, gzip/zstd/lz4 도구) · `examples`.
외부 도구가 없으면 그 항목은 SKIPPED 로 기록된다 (실패가 아니다).

## 패키지

```powershell
cmake --build --preset windows-msvc-debug
cmake --build --preset windows-msvc-release
cmake -DPRESET=windows-msvc -P tools/package.cmake
cmake "-DPACKAGE_DIR=out/packages/Compressoryta-0.1.0-windows-x64-msvc" -P tools/test_consumer.cmake
```

docs/Installation.md 참고.
