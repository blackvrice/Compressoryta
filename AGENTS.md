# Compressoryta — 작업 메모 (사람 · 에이전트 공통)

- 빌드 (Windows): `.\build.cmd --preset windows-msvc` → `.\build.cmd --build --preset windows-msvc-debug` → `.\build.cmd ctest --preset windows-msvc-debug`
- 전체 검증: `scripts\windows_verify.cmd` (모든 preset + 패키지 + 소비자, 로그 `out\windows\`), Linux 는 `scripts/linux_verify.sh` (Docker)
- 서드파티는 `third_party/` 에 고정 (dependencies.json) — 직접 수정하지 않는다. 빈 span 의 `data()` 가 nullptr 일 수 있으니 codec 에 넘기기 전에 처리한다.
- 공개 헤더는 UTF-8 BOM. 새 헤더도 BOM 으로 저장한다 (MSVC CP949 환경).
- 측정하지 않은 성능 수치를 문서에 쓰지 않는다. 벤치마크는 다른 빌드 · 컨테이너가 돌지 않는 상태에서 실행한다.
- 해제 경로의 모든 검증은 `DecodeDriver` (src/core/Driver.cpp) 한 곳에 — 새 API 도 이를 거친다.
