# Compressoryta Frame Format — Planned (0.3.0)

**상태: Planned.** 0.1.0 은 자체 프레임 형식을 만들지 않는다. 모든 출력은 표준 형식 (zstd frame · LZ4 frame ·
zlib · gzip · raw DEFLATE · LZ4 block) 그대로이며, 표준 도구 · 라이브러리와 자체 프레임 없이 호환된다.

0.3.0 에서 설계할 선택적 프레임의 요구 사항 (이 문서는 그때 정식 명세가 된다):

| 필드 | 크기 | 비고 |
|---|---|---|
| Magic | 4 B | 기존 형식의 매직과 겹치지 않는 값 · zstd skippable 범위와도 구분 |
| Format Version | 1 B | 모르는 major 는 `UnsupportedFormat`, minor 는 header size 로 건너뛸 수 있게 |
| Header Size | 2 B | 전방 호환: 아는 필드 뒤의 확장 필드를 건너뛴다 |
| Algorithm ID | 4 B | `CompressionFormat` ID 와 같은 공간 (C ABI 와 일치) |
| Flags | 4 B | 체크섬 유무 · Chunk 여부 · 사전 사용 |
| Original Size / Compressed Size | 8 B + 8 B | 알 수 없음 표기값 정의, 해제 시 할당 근거로 신뢰하지 않음 |
| Dictionary ID | 4 B | 0 = 없음 |
| Checksum Type / Value | 1 B + 8 B | docs/Checksum.md 의 ID |
| Chunk Information | 가변 | Chunk Index 위치 · 개수 (docs/ChunkCompression.md) |

원칙: 모든 정수는 **리틀 엔디언 고정 폭**, 구조체를 메모리 그대로 쓰지 않는다, 헤더 CRC32C 로 헤더 손상 검출,
모든 오프셋 · 크기는 입력 범위 · 정수 오버플로 · `MaxChunkCount` 제한으로 검증한다.
자체 프레임은 **단일 데이터 스트림** 의 정보만 관리한다 — 여러 파일을 담는 Archive 컨테이너와 역할을 나눈다.
