# Compression Algorithms · Formats

Compressoryta 는 **알고리즘** 과 그것을 담는 **형식 (프레임 · 래퍼)** 을 구분한다. API 는 형식 (`CompressionFormat`) 을 받는다.
형식 ID 는 C ABI (`cmpr_format`) 와 같고 바뀌지 않는다.

| ID | 형식 (이름) | 알고리즘 | 구현 | 수준 (기본) | 확장자 | 스트리밍 | 매직 | 원본 크기 | 체크섬 | 이어 붙이기 | 상태 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | Store (`store`, `none`) | 없음 | 내장 | 0 | — | O | — | — | — | — | Implemented |
| 1 | LZ4 Block (`lz4-block`) | LZ4 / LZ4 HC | lz4 1.11.1 | −64..12 (0) | — | — | — | — (해제 시 크기 필요) | — | — | Implemented |
| 2 | LZ4 Frame (`lz4`) | LZ4 / LZ4 HC | lz4 1.11.1 | −64..12 (0) | .lz4 | O | 0x184D2204 | 선택 (기본 기록) | 선택 XXH32 | O | Implemented |
| 3 | Zstandard (`zstd`) | Zstandard | zstd 1.6.0 | −131072..22 (3) | .zst | O | 0xFD2FB528 | 선택 (기본 기록) | 선택 XXH64 하위 32비트 | O (skippable 프레임 포함) | Implemented |
| 4 | Raw DEFLATE (`deflate`) RFC 1951 | DEFLATE | zlib 1.4 | 0..9 (6) | .deflate | O | — | — | — | — | Implemented |
| 5 | zlib (`zlib`) RFC 1950 | DEFLATE | zlib 1.4 | 0..9 (6) | .zz | O | CMF/FLG 검사 (추정) | — | 항상 Adler-32 | — | Implemented |
| 6 | gzip (`gzip`, `gz`) RFC 1952 | DEFLATE | zlib 1.4 | 0..9 (6) | .gz | O | 1F 8B 08 | ISIZE (mod 2³²) | 항상 CRC32 | O (multi-member) | Implemented |

## 수준

알고리즘마다 범위가 다르다 — 숫자 범위를 하나로 맞추지 않는다 (`codecInfo(f)->minLevel/maxLevel/defaultLevel`).

- **LZ4**: 음수 = 가속 모드 (−N → acceleration N+1, 더 빠르고 압축률 낮음), 0..1 = 기본 빠른 압축,
  **2..12 = LZ4 HC** (고압축, 해제 속도 그대로, LZ4 와 완전 호환). 별도 "LZ4 HC" 형식은 없다 (같은 비트스트림).
- **Zstandard**: 음수 = 빠른 모드, 1..19 일반, 20..22 "ultra" (큰 창 — 해제 쪽 `maxWindowSize` 기본 128 MiB 안에서).
- **DEFLATE 계열**: 0 (저장 블록) .. 9.

범위를 벗어난 수준은 `InvalidArgument`. 형식 자체 체크섬이 없는 형식 (Store · LZ4 Block · Raw DEFLATE) 에
`includeChecksum = true` 도 `InvalidArgument`.

## 래퍼의 차이 (DEFLATE)

| | Raw DEFLATE | zlib | gzip |
|---|---|---|---|
| 헤더 | 없음 | 2 바이트 (CMF/FLG) | 10 바이트 이상 (FNAME · FEXTRA · FCOMMENT · FHCRC 선택) |
| 끝 | 마지막 블록 비트 | Adler-32 (BE) | CRC32 + ISIZE (LE) |
| 쓰는 곳 | ZIP 내부, 자체 프로토콜 | PNG, HTTP `deflate` | `.gz` 파일, HTTP `gzip` |
| Compressoryta 출력 | — | 기본 헤더 | 결정적 헤더: MTIME 0, XFL, OS 255 (unknown), 이름 없음 |

gzip 해제는 FNAME · FEXTRA · FCOMMENT · FHCRC 가 있는 헤더도 받는다 (tests/interop). 프리셋 사전이 필요한 zlib 스트림 (FDICT) 은
`UnsupportedOperation` (Dictionary 는 0.2.0).

## LZ4 Block 주의

LZ4 Block 은 크기 정보가 없는 원시 블록이다. 해제하려면 `DecompressionOptions::expectedSize` (자동 크기 벡터 API) 또는
충분한 출력 버퍼 (span API) 가 필요하다. 스트리밍 · 파일 API 는 지원하지 않는다 (`UnsupportedOperation`) — LZ4 Frame 을 쓴다.
`expectedSize` 없이 벡터 API 로 해제하면 `InvalidArgument`.

## 미지원 · 예정

Brotli · LZMA2 · XZ (0.2.0, Planned), Snappy · LZFSE · FastLZ · BZip2 · LZO (검토 — Unsupported).
해당 CMake 옵션은 예약되어 있고 켜면 configure 오류가 난다.
