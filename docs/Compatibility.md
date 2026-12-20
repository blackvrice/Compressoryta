# Compatibility · Verification Status

검증 날짜 2026-12-20. "검증" = 이 환경에서 실제로 빌드 **하고** 시험을 실행해 통과. 빌드만 된 것과 실행까지 된 것을 나눈다.

## 플랫폼 · 컴파일러

| 플랫폼 | 컴파일러 | 구성 | 빌드 | 실행 (ctest) | 패키지 + 외부 소비자 |
|---|---|---|---|---|---|
| Windows 11 x64 (i7-14700K) | MSVC 19.44 (VS 2022 17.14) | static Debug / Release | O | 12/12 · 12/12 | O (Debug+Release, C++ · C 소비자, 예제, CLI) |
| 〃 | 〃 | shared Debug / Release | O | 12/12 · 12/12 | O |
| 〃 | 〃 | minimal (Store 만) Debug | O | 9/9 | — |
| 〃 | 〃 | AddressSanitizer Debug | O | 12/12 | — |
| Ubuntu 26.04 x64 (Docker) | GCC 15.2 | static Debug / Release | O | 12/12 · 12/12 | O (Release) |
| 〃 | GCC 15.2 | shared Release | O | 12/12 | O (Release, RUNPATH `$ORIGIN/../lib`) |
| 〃 | Clang 21.1 | static Debug | O | 12/12 | — |
| 〃 | Clang 21.1 | ASan + UBSan Debug | O | 12/12 | — |
| Windows x64 | clang-cl | — | **UNVERIFIED** (이 환경에 clang-cl 없음) | | |
| macOS (x64 / arm64) | AppleClang | — | **UNVERIFIED** (macOS 기기 없음 — CI job 작성됨) | | |
| Linux / Windows ARM64 | — | — | **UNVERIFIED** (ARM64 기기 · 에뮬레이터 미사용) | | |
| Ubuntu 24.04 (GCC 14 / Clang 18) | — | — | **UNVERIFIED** (CI job 이 대상으로 함, 로컬은 26.04 로 검증) | | |
| GitHub Actions | — | — | **UNVERIFIED** — `.github/workflows/ci.yml` 작성, 저장소가 GitHub 에 없어 실행 안 됨 | | |
| ThreadSanitizer · MSan · 장시간 libFuzzer | — | — | **UNVERIFIED** | | |

ctest 12 항목 = unit (doctest) · interop_native · c_api · fuzz_smoke · cli_and_external_interop · 예제 7 개. minimal 빌드는 codec 의존 3 항목 제외.
ARM64: 서드파티는 이식성 있는 C (zstd 는 `ZSTD_DISABLE_ASM`), Compressoryta 코드에 아키텍처 의존 코드 없음 — 하지만 실행 검증 전까지 Unverified.
후속 검증 방법: GitHub Actions (windows-2022 · ubuntu-24.04 · macos-15 arm64) 실행, `ubuntu-24.04-arm` 러너 추가, clang-cl preset 은 VS 의 LLVM 구성요소 설치 후 실행.

## 외부 형식 상호운용 (양방향)

| 상대 | 버전 | Windows | Linux | 내용 |
|---|---|---|---|---|
| 공식 libzstd API (내장 사본) | 1.6.0 | O | O | 단일 · 스트리밍 · content size 없는 프레임 · skippable 프레임 · 이어 붙이기 |
| 공식 liblz4 / lz4frame API | 1.11.1 | O | O | Block (HC 포함) · Frame (체크섬 · 크기 · 이어 붙이기) |
| 공식 zlib API | 1.4 | O | O | raw · zlib · gzip (FNAME · FEXTRA · FHCRC 헤더) |
| Python `zlib` (zlib-ng) | 1.3.1 | O | O (zlib 1.3.1) | raw / zlib / gzip 양방향 |
| Python `gzip` | 3.14 | O | O | multi-member |
| Python `compression.zstd` (별도 libzstd) | 1.5.7 | O | O | 양방향 (체크섬 프레임) |
| GNU gzip CLI | 1.14 | O | O | 양방향 · `gzip -t` |
| zstd CLI | 1.5.7 | SKIPPED (도구 없음) | O | 양방향 |
| lz4 CLI | 1.10.0 | SKIPPED (도구 없음) | O | 양방향 |

Windows 결과: 11 passed, 0 failed, 2 skipped · Linux: 13 passed, 0 failed, 0 skipped.

## 바이너리 호환

- MSVC 패키지: `/MD` (Release) · `/MDd` (Debug) 런타임, VS 2022 17.x (v143 toolset) 소비자를 대상으로 한다.
- Linux 패키지: GCC 15 / glibc (Ubuntu 26.04) 에서 빌드 — **더 오래된 glibc / libstdc++ 배포판에서는 실행되지 않을 수 있다**. 넓은 호환이 필요하면
  오래된 배포판 (예: manylinux 계열) 에서 다시 빌드해야 한다 (0.9.0 검토 항목).
- C++ API 는 같은 0.1.x · 같은 컴파일러 계열에서만 호환. 다른 컴파일러 · 언어는 C ABI 를 쓴다.
