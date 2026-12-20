# Changelog

형식: [Keep a Changelog](https://keepachangelog.com/) · 버전: [SemVer](https://semver.org/) (docs/Versioning.md)

## [0.1.0] — 2026-12-20

첫 릴리스 — Compression Foundation.

### Added
- Compression Core: `CompressionContext`, `CompressionOptions` / `DecompressionOptions`, `Result<T>` 오류 처리, Codec Registry
  (`availableCodecs`, `codecInfo`, `codecFromName`, `detectFormat`), `compressBound`, `getContentSize` (Unknown 지원).
- 형식: Store, LZ4 Block, LZ4 Frame (LZ4 HC 수준 2..12), Zstandard (1.6.0), Raw DEFLATE, zlib, gzip (zlib 1.4).
- 메모리 API: 사용자 출력 버퍼 · 자동 크기 벡터, 겹침 검사, Context 별 codec 상태 캐시 · 통계.
- 사용자 Allocator (codec 작업 메모리 전부), 메모리 사용량 제한 · 측정.
- Compression Profiles: None, Fastest, Fast, Balanced, High, Maximum, Realtime, Network, GameAsset, Storage, Distribution (Auto 는 예약).
- Streaming: `CompressionStream` / `DecompressionStream` — begin(pledged size) · update · flush · finish · reset, 부분 입출력,
  이어 붙은 프레임 · skippable 프레임 · 뒤 데이터 처리, 잘린 스트림 검출.
- 파일 API: `compressFile` / `decompressFile` — 임시 파일 + 원자적 교체, 진행률, 취소, 덮어쓰기 정책.
- Resource limits: maxInputSize · maxOutputSize · maxMemoryUsage · maxWindowSize · maxFrameCount · maxCompressionRatio.
- Checksum: CRC32 · CRC32C · Adler-32 · XXH32 · XXH64 · XXH3, 한 번에 · 스트리밍, 해제 후 기대 체크섬 검증.
- C ABI (`cmpr_*`, ABI 버전 1): 불투명 핸들, `struct_size` 버전 구조체, 예외 차단, SDK 할당 버퍼 해제 함수.
- CLI `compressoryta-cli`: compress · decompress · info · benchmark · checksum · list-codecs · version.
- 시험: 단위 (doctest), 공식 라이브러리 양방향 상호운용, 외부 도구 (gzip · zstd · lz4 CLI, Python zlib/gzip/compression.zstd),
  순수 C ABI 시험, 결정적 fuzz smoke, 예제 실행.
- 벤치마크 `compressoryta_bench` (크기 · 데이터 유형 · 수준별, P50/P95/P99, 최대 codec 메모리, 할당 수, JSON/Markdown).
- 바이너리 패키지 (`tools/package.cmake`) · 외부 소비자 검증 (`tools/test_consumer.cmake`), CMake 패키지 `Compressoryta::Compressoryta`.
- GitHub Actions 워크플로 (Windows · Linux · macOS, Debug/Release, static/shared, minimal, sanitizers, package + consumer).
- 문서: README, ROADMAP, THIRD_PARTY_NOTICES, docs/*.

### Fixed (개발 중 시험으로 발견)
- LZ4 Block: 빈 입출력 span 에서 `nullptr` 포인터 산술 (UBSan 발견) — 크기 0 의 유효한 주소를 넘긴다.
- Raw DEFLATE: 빈 출력 버퍼에서 zlib `Z_STREAM_ERROR`.
- gzip: Context 재사용 시 헤더 설정이 reset 으로 지워지던 문제 (결정적 출력 보장).
- 스트림 해제: 프레임 경계에서 1 바이트씩 입력하면 진행하지 않던 문제 (16 바이트 peek 버퍼).
- 공유 빌드: lz4 · zstd 의 xxhash 심볼 중복.
