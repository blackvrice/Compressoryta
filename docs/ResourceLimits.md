# Resource Limits · Untrusted Input

외부에서 온 압축 데이터는 신뢰하지 않는다. `ResourceLimits` 는 `CompressionOptions::limits` · `DecompressionOptions::limits`
(C ABI `cmpr_limits`) 에 있다. **Implemented**

| 제한 | 기본값 | 적용 | 초과 시 |
|---|---|---|---|
| `maxInputSize` | 무제한 | 한 호출 · 스트림 전체 입력 | `LimitExceeded` |
| `maxOutputSize` | 1 GiB | 해제 결과 · 압축 결과 · 스트림 누적 (원본 크기를 몰라도) | `LimitExceeded` |
| `maxMemoryUsage` | 512 MiB | codec 작업 메모리 동시 합계 (Allocator 경유) | `LimitExceeded` (Allocator 실패는 `OutOfMemory`) |
| `maxWindowSize` | 128 MiB | zstd 해제 창 (`ZSTD_d_windowLogMax`, 2 의 거듭제곱으로 내림) | `LimitExceeded` |
| `maxFrameCount` | 무제한 | 이어 붙은 프레임 · member 수 | `LimitExceeded` |
| `maxCompressionRatio` | 0 (끔) | 출력 / 소비한 입력 (출력 1 MiB 이후 검사) | `LimitExceeded` |

- `ResourceLimits::defaults()` (위 값) · `forFiles()` (출력 무제한) · `unlimited()` (신뢰하는 데이터에만).
- LZ4 창은 형식상 64 KiB, DEFLATE 는 32 KiB 고정.
- 네트워크 메시지처럼 크기 상한을 아는 경우 `maxOutputSize` 를 그 값으로 낮추는 것을 권장한다 (examples/network_message.cpp).
- 예약 (0.2.0~0.3.0, Planned): `MaxChunkCount` · `MaxDictionarySize` · `MaxWorkerCount` — 해당 기능과 함께 추가한다.

## 검증하는 것 (tests/unit/test_safety.cpp · test_stream.cpp · fuzz)

| 위협 | 처리 |
|---|---|
| 잘못된 헤더 · 매직 · Algorithm(형식) ID | `CorruptedData` / `TruncatedInput` / `UnsupportedFormat` |
| 손상된 데이터 | codec 오류 → `CorruptedData`; 형식 체크섬 불일치 → `ChecksumMismatch` |
| 헤더의 비정상적 원본 크기 (예: 1 TiB) | 그 크기로 할당하지 않는다. 창 제한 또는 크기 불일치로 실패, 최대 메모리 < 64 MiB 확인 |
| 선언 크기와 실제 크기 불일치 | `CorruptedData` (zstd 의 dstSize_tooSmall 도 해제 중에는 손상으로 본다) |
| 정수 오버플로 · 버퍼 경계 | u64↔usize 변환 검사, zlib 의 32 비트 `avail_*` 는 조각으로 나눠 넘김, 모든 offset 은 span 범위 안 |
| 잘린 스트림 | `TruncatedInput` (정상 완료로 처리하지 않음) |
| 진행 없는 스트림 · 무한 반복 | 진행 없는 호출은 오류 (`CorruptedData` / `InvalidArgument`) |
| 메모리 할당 실패 | `OutOfMemory`, 상태 정리 |
| zip bomb | `maxOutputSize` · `maxCompressionRatio` |
| 사전 불일치 | `UnsupportedOperation` (사전은 0.2.0) |

fuzz: `compressoryta_fuzz` 가 정상 압축 데이터를 비트 반전 · 자르기 · 덮어쓰기 · 구간 복제 · 헤더 집중 변형으로 바꿔
모든 형식의 메모리 · 작은 버퍼 · 스트림 경로에 넣는다 (ctest 4000 회, ASan 빌드 포함). libFuzzer 빌드 (`-DCMPR_LIBFUZZER`) 진입점도 있다
(장시간 fuzzing 은 Unverified).
