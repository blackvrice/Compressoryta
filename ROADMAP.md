# Roadmap

상태: **Implemented** · **Partially Implemented** · **Experimental** · **Planned** · **Unsupported** · **Unverified**

## 0.1.0 — Compression Foundation (현재)

| 항목 | 상태 |
|---|---|
| Compression Core · 공통 Codec 인터페이스 · Registry | Implemented |
| Store · LZ4 Block · LZ4 Frame (+ HC 수준) · Zstandard · Raw DEFLATE · zlib · gzip | Implemented |
| 메모리 압축 · 해제, 사용자 출력 버퍼, Context 재사용, 사용자 Allocator | Implemented |
| 기본 Compression Profile (Auto 제외) | Implemented |
| Streaming API (begin/update/flush/finish/reset) | Implemented |
| 단일 파일 압축 · 해제 (진행률 · 취소 · 원자적 교체) | Implemented |
| 출력 · 입력 · 메모리 · 창 · 프레임 수 · 압축률 제한 | Implemented |
| Checksum (CRC32 · CRC32C · Adler-32 · XXH32 · XXH64 · XXH3) | Implemented |
| C ABI (초기) | Implemented |
| CLI (compress · decompress · info · benchmark · checksum · list-codecs) | Implemented |
| 단위 · 상호운용 · fuzz smoke · CLI · 예제 시험 | Implemented |
| 기본 벤치마크 | Implemented |
| 바이너리 패키지 + 외부 Consumer 검증 | Implemented (Windows x64 MSVC · Linux x64 GCC) |
| GitHub Actions CI | Partially Implemented (작성됨, GitHub 에서 실행된 적 없음 → Unverified) |
| macOS · ARM64 · clang-cl | Unverified |

## 0.2.0 — Advanced Compression
LZ4 HC 전용 고급 옵션 · Brotli · LZMA2 · XZ · 고급 codec 파라미터 (zstd long-distance matching, 창 크기 등) ·
Dictionary Compression (학습 API 분리) · Buffer Pool · Scratch Buffer · C ABI 확장 ·
서드파티 심볼 접두사 (정적 링크 충돌 방지) · 시스템 라이브러리 사용 옵션 검토.

## 0.3.0 — Chunk & Parallel Processing
Compressoryta Frame (docs/FrameFormat.md) · Chunk Compression · Chunk Index · Random Access · 병렬 압축 / 해제
(Axiontela JobSystem 재사용 검토) · Batch · Async API (CompressAsync, Wait/WaitFor/Poll) · `MaxChunkCount` · `MaxWorkerCount`.

## 0.4.0 — Adaptive Compression
Auto Profile · 데이터 특성 분석 (엔트로피 · 표본 압축) · 이미 압축된 데이터 감지 · 최소 크기 / 절감 임계값 ·
프레임 오버헤드를 포함한 Store fallback · 네트워크 / 에셋 정책 · 측정 기반 profile 조정.

## 0.5.0 — Hardware Acceleration
Computoryta 선택 연동 · SIMD 검증 · GPU 압축 / 해제 가능성 검토 (전송 비용 포함 측정) · 플랫폼 가속 API 검토.

## 0.6.0 — Delta Compression
Binary diff · Delta 생성 / 적용 · Base 버전 확인 · 패치 결과 검증 · 스트리밍 Delta.

## 0.7.0 — SDK Integration
Thesoryta (`ICompressionCodec` 어댑터) · Serivexa · Nexoryta · Imagoryta · Nova 패키지 · Archive SDK 연동 검증.

## 0.8.0 — Optimization
작은 데이터 지연 · 멀티코어 · 대용량 파일 · 스트리밍 성능 · zlib-ng 선택 옵션 · 플랫폼별 측정.

## 0.9.0 — Release Candidate
공개 API 안정화 · C ABI 호환성 검증 · 모든 codec · 형식 호환성 · 크로스 플랫폼 실기 · 패키지 · 라이선스 검토.

## 1.0.0 — Production Release
안정 API · 장기 C ABI 정책 · 데이터 형식 버전 관리 · 정식 바이너리 배포 · 문서 완성.
