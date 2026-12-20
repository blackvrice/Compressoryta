# Thread Safety

| 대상 | 규칙 |
|---|---|
| 자유 함수 (`compress`, `decompress`, `compressBound`, `getContentSize`, `detectFormat`, Registry · Profile 조회, `computeChecksum`) | 어느 스레드에서 동시에 불러도 된다 (호출마다 임시 상태) |
| `CompressionContext` | 한 객체를 여러 스레드가 **동시에** 쓰지 않는다. 스레드마다 하나 (이동 가능) |
| `CompressionStream` / `DecompressionStream` / `Checksum` | 같음 — 객체 하나 = 스레드 하나 (동시 접근 금지, 스레드 간 이동은 가능) |
| `CancellationToken` | `cancel()` 은 어느 스레드에서나 (atomic) |
| 파일 API | 서로 다른 파일은 동시에 가능. 같은 출력 경로를 동시에 쓰지 않는다 |
| C ABI | 서로 다른 핸들은 동시에 가능. `cmpr_get_last_error_detail` 은 스레드별 (thread_local) |
| 사용자 Allocator | 여러 Context 가 공유하면 Allocator 가 스레드 안전해야 한다 |

검증: tests/unit/test_safety.cpp — 8 스레드가 각자 Context 로 형식을 섞어 압축 · 해제, 8 스레드가 자유 함수 동시 호출 (Debug · Release · ASan).
ThreadSanitizer 실행은 Unverified (MSVC 에 없음 — Linux CI 에서 추가 예정).

0.1.0 은 내부 스레드를 만들지 않는다 (zstd 는 `ZSTD_MULTITHREAD` 없이 빌드). 병렬 압축은 0.3.0 (Planned) — 그때 codec 내부 스레드와
SDK 병렬 처리가 겹치지 않도록 관리한다.
