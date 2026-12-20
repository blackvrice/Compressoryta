# Checksum · Data Integrity — Implemented

| ID | 이름 | 폭 | 구현 | 쓰는 곳 |
|---|---|---|---|---|
| 0 | none | — | — | |
| 1 | crc32 | 32 | zlib `crc32` | gzip trailer, ZIP, PNG |
| 2 | crc32c | 32 | 내장 (slice-by-8 테이블, Castagnoli) | iSCSI, ext4, 저장 |
| 3 | adler32 | 32 | zlib `adler32` | zlib trailer |
| 4 | xxh32 | 32 | xxHash 0.8.4 | LZ4 Frame content checksum |
| 5 | xxh64 | 64 | xxHash 0.8.4 | zstd frame checksum (하위 32 비트) |
| 6 | xxh3 (64) | 64 | xxHash 0.8.4 | 빠른 일반 해시 |

- 한 번에: `computeChecksum(type, data)` · 스트리밍: `Checksum c(type); c.update(...); c.value();` — 결과는 같다 (시험됨).
- DEFLATE 를 끈 빌드에서는 CRC32 · Adler-32 를 쓸 수 없다 (`UnsupportedOperation`).
- **형식 자체 체크섬 우선**: `CompressionOptions::includeChecksum = true` 면 LZ4 Frame (XXH32) · zstd (XXH64) 가 프레임에 체크섬을 기록하고,
  zlib · gzip 은 항상 기록한다. 해제할 때 자동으로 검증하며 불일치는 `ChecksumMismatch`.
- 원본 전체 검증: `DecompressionOptions::expectedChecksum = {type, value}` — 해제 결과를 계산해 비교 (메모리 · 스트림 `finish` · 파일 모두).
- 압축 데이터 자체의 체크섬은 `computeChecksum` 을 압축 결과에 적용한다. Chunk 단위 체크섬은 Chunk 기능과 함께 0.3.0 (Planned).

## 한계 — 반드시 읽을 것

체크섬은 **우발적 손상** (저장 매체 · 전송 오류) 을 검출한다. **누가 보냈는지, 의도적으로 바꾸지 않았는지는 보장하지 않는다.**
공격자는 데이터를 바꾸고 체크섬도 다시 계산할 수 있다. 인증 · 변조 방지가 필요하면 HMAC / 전자서명 (별도 Cryptography SDK 영역) 을 쓴다.
