# Memory Management

## 사용자 Allocator — Implemented

```cpp
struct Allocator { void* (*allocate)(void* user, usize size); void (*deallocate)(void* user, void* p); void* userData; };
```

- `ContextOptions::allocator` (Context) · `StreamOptions::allocator` (스트림) · `FileOptions::allocator` (파일) 로 넘긴다.
  C ABI: `cmpr_allocator`.
- **codec 작업 메모리** (zstd · LZ4 · zlib 의 내부 상태, LZ4 Frame 스트림 버퍼) 는 모두 이 Allocator 를 거친다
  (`ZSTD_customMem`, `LZ4F_*_advanced`, `zalloc/zfree`, LZ4 Block 은 `extState`).
- 둘 다 `nullptr` 이면 기본 (malloc/free). 하나만 설정하면 `InvalidArgument`.
- `allocate` 는 `max_align_t` 정렬 메모리를 돌려줘야 하며 실패 시 `nullptr` → `OutOfMemory` (충돌하지 않는다, tests/unit/test_safety.cpp).
- 내부적으로 할당마다 16 바이트 헤더에 크기를 적어 `maxMemoryUsage` 를 지키고 최대 사용량 · 할당 수를 잰다.

Allocator 를 거치지 **않는** 메모리: 결과 `std::vector` (자동 크기 API — 사용자 버퍼 API 를 쓰면 할당 없음), Context/스트림 객체 자체
(작은 pimpl), 파일 API 의 읽기/쓰기 버퍼, 오류 메시지 문자열. 0.2.0 에서 Buffer Pool · Scratch Buffer 와 함께 정리한다 (Planned).

## 할당을 줄이는 법

- `CompressionContext` 재사용: codec 상태를 형식별로 캐시한다. 같은 형식 · 같은 수준이면 재할당 없이 reset 만 한다.
  측정 (docs/Performance.md): 재사용 Context 의 호출당 할당 수는 0 (준비 호출 이후).
- 사용자 출력 버퍼 API (`compress(input, output, ...)` / `decompress(input, output, ...)`): 출력 할당 없음. `compressBound` 로 크기를 잡는다.
- `releaseCachedState()` 로 캐시한 codec 상태를 반납한다.

## 출력 버퍼 · 겹침 규칙

- 입력과 출력 span 이 **겹치면 `InvalidArgument`** (In-place 압축 · 해제는 0.1.0 에서 지원하지 않는다 — 어떤 codec 도 안전하게 보장하지 않는 경우가 있어 일괄 금지).
- 출력이 모자라면 `BufferTooSmall` — 부분 결과를 성공으로 돌려주지 않는다 (해제는 1 바이트 탐침으로 "정확히 맞음" 과 "모자람" 을 구분).
- 자동 크기 해제는 헤더의 원본 크기를 그대로 믿지 않는다: `min(선언 크기, 입력×256 + 64 KiB)` 에서 시작해 두 배씩 키우고,
  `maxOutputSize` 를 넘으면 `LimitExceeded`.
