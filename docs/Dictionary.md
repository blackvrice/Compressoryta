# Dictionary Compression — Planned (0.2.0)

**상태: Planned.** 0.1.0 은 사전을 지원하지 않는다.

- 사전이 필요한 zstd 프레임 (Dictionary ID ≠ 0 이고 사전 없이 풀 수 없는 경우) 은 `UnsupportedOperation` 을 돌려준다.
- 프리셋 사전이 필요한 zlib 스트림 (FDICT) 도 `UnsupportedOperation`.
- `COMPRESSORYTA_ENABLE_DICTIONARY` 옵션은 예약되어 있고 켜면 configure 오류.

0.2.0 계획: 사전 등록 · 로딩 · 저장 · ID · 버전 · 호환성 검증 · 캐시, 그리고 학습 API (`ZDICT_trainFromBuffer`) 를
일반 압축 API 와 분리. 사전이 없거나 버전이 맞지 않으면 명확한 오류를 돌려준다.
