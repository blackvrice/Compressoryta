# Architecture

상태 표기: **Implemented** · **Partially Implemented** · **Experimental** · **Planned** · **Unsupported** · **Unverified**

## 계층

```
 C ABI (c_api/compressoryta.h, src/c_api/CApi.cpp)            ← 예외 · STL 을 밖으로 내보내지 않는 경계
 ─────────────────────────────────────────────────────────────
 C++ 공개 API  (namespace compressoryta::abi_v0_1, inline)
   core/Compress.hpp      자유 함수 (임시 Context)
   core/Context.hpp       CompressionContext — codec 상태 캐시 · 통계 · Allocator
   stream/Stream.hpp      CompressionStream / DecompressionStream
   file/FileCompression   compressFile / decompressFile (임시 파일 + 원자적 교체)
   codec/Codec.hpp        Registry: 형식 정보 · 이름 · 매직 감지
   codec/Profile.hpp      용도별 정책 → (형식, 수준)
   checksum/Checksum.hpp  CRC32 · CRC32C · Adler-32 · XXH32 · XXH64 · XXH3
 ─────────────────────────────────────────────────────────────
 내부 (src/core/Internal.hpp — 설치되지 않음)
   CodecOps 표 (형식마다 하나): bound · contentSize · frameStart · makeEncoder · makeDecoder · decodeBlock
   Encoder   process(in, out, Continue | Flush | End)
   Decoder   process(in, out) — 프레임 끝을 넘어 소비하지 않는다
   DecodeDriver  해제 규칙을 한곳에: 이어 붙은 프레임 · 뒤 데이터 · 제한 · 기대 크기/체크섬 · 잘림
   MemoryTracker 사용자 Allocator 를 감싸 maxMemoryUsage · 최대 사용량 · 할당 수를 잰다
 ─────────────────────────────────────────────────────────────
 codec 구현 (src/codecs/*)  Store · LZ4 (lz4, lz4hc, lz4frame) · Zstd · DEFLATE (zlib: raw / zlib / gzip)
 서드파티 (third_party/*, OBJECT 라이브러리로 라이브러리 안에 컴파일, 심볼 비공개)
```

## 핵심 설계 결정

| 결정 | 이유 |
|---|---|
| 알고리즘 (`CompressionAlgorithm`) 과 형식 (`CompressionFormat`) 을 분리 | DEFLATE 하나에 raw / zlib / gzip 세 래퍼, LZ4 에 Block / Frame. API 는 형식을 받는다 |
| 표준 형식을 자체 프레임 없이 그대로 읽고 쓴다 | `zstd`, `lz4`, `gzip` 도구 · 다른 라이브러리와 상호운용 (tests/interop) |
| 오류는 `std::expected` (`Result<T>`) — 예외 없음 | 명시적 오류 처리, C ABI 변환이 쉽다. 공개 경계에서 예외는 `guarded()` 가 `Error` 로 바꾼다 |
| 해제는 모두 `DecodeDriver` 를 거친다 | 메모리 API · 스트림 · 파일 · C ABI 가 같은 검증 (제한 · 잘림 · 체크섬) 을 쓴다 |
| `Decoder` 는 프레임 끝을 넘어 소비하지 않는다 | 이어 붙은 프레임과 뒤 데이터를 정확히 구분 (`inputConsumed`) |
| 헤더의 원본 크기를 믿고 할당하지 않는다 | 벡터 해제는 `min(선언 크기, 입력×256 + 64 KiB)` 로 시작해 기하급수로 키운다 · 출력 제한이 항상 우선 |
| 서드파티를 라이브러리 안에 정적으로 넣고 심볼을 숨긴다 | 소비자에게 전이 의존성이 없다 · 다른 zstd/lz4/zlib 와 동적 심볼 충돌 없음 (공유 빌드) |
| inline namespace `abi_v0_1` + MSVC `detect_mismatch` | 0.x 는 minor 마다 C++ ABI 가 바뀔 수 있다 — 헤더/라이브러리 버전이 섞이면 링크 오류 |
| Axiontela 에 의존하지 않는다 (0.1.0) | docs/Dependencies.md "기존 SDK 분석" 참고 |

## 상태 요약 (0.1.0)

| 기능 | 상태 |
|---|---|
| Compression Core, Codec Registry, Profiles | Implemented |
| Store · LZ4 Block · LZ4 Frame · Zstd · Raw DEFLATE · zlib · gzip | Implemented |
| LZ4 HC (LZ4 수준 2..12 로 노출) | Implemented (별도 형식 이름 없이 수준으로) |
| 메모리 API (사용자 버퍼 · 자동 크기 벡터 · Context 재사용) | Implemented |
| Streaming (begin/update/flush/finish/reset) | Implemented |
| 단일 파일 압축 · 해제 (진행률 · 취소 · 안전한 교체) | Implemented |
| 리소스 제한 (입력 · 출력 · 메모리 · 창 · 프레임 수 · 압축률) | Implemented |
| Checksum (CRC32 · CRC32C · Adler-32 · XXH32 · XXH64 · XXH3) | Implemented |
| C ABI | Implemented (초기 — docs/C_API.md) |
| CLI `compressoryta-cli` | Implemented |
| Compressoryta Frame · Chunk · Dictionary · Parallel · Async · Adaptive(Auto) · Delta · GPU | Planned (ROADMAP.md) |
| Brotli · LZMA/XZ · Snappy 등 | Planned / Unsupported |
| macOS · ARM64 | Unverified (빌드 설정만 있음) |
