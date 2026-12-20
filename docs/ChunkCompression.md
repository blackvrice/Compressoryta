# Chunk Compression — Planned (0.3.0)

**상태: Planned.** 0.1.0 에는 Chunk API 가 없다.

계획: 고정 크기 Chunk (16 KB .. 16 MB) 로 나눠 독립적으로 압축하고, Chunk Index (오프셋 · 크기 · Chunk 체크섬) 를
Compressoryta Frame (docs/FrameFormat.md) 에 담아 선택적 해제 · Random Access · 병렬 압축/해제를 지원한다.
Chunk 크기별 압축률 · 처리량 · 메모리 · Random Access 지연을 측정해 기본값을 정한다 (0.1.0 벤치마크는 Chunk 없는 전체 압축만 측정).

0.1.0 에서 쓸 수 있는 대안: 호출하는 쪽에서 데이터를 나눠 각각 `compress` 하고 자체 인덱스를 둔다.
`CompressionContext` 는 스레드마다 하나씩 두면 병렬로 쓸 수 있다 (docs/ThreadSafety.md).
독립 Chunk 는 이전 Chunk 를 참조하지 못하므로 작은 Chunk 일수록 압축률이 떨어진다 (docs/Performance.md 의 크기별 표 참고).
