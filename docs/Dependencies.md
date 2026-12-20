# Dependencies

## 1. 서드파티 압축 라이브러리 (내장)

압축 알고리즘을 다시 구현하지 않는다. 검증된 공식 라이브러리를 **고정된 태그 · 커밋** 으로 `third_party/` 에 넣고
(`third_party/dependencies.json`), OBJECT 라이브러리로 컴파일해 Compressoryta 라이브러리 안에 넣는다.

| 라이브러리 | 버전 · 커밋 | 저장소 | 라이선스 | 빌드 옵션 | 런타임 의존성 | 지원 플랫폼 |
|---|---|---|---|---|---|---|
| LZ4 | 1.11.1 · aa4647f | github.com/lz4/lz4 | BSD-2-Clause | lz4.c · lz4hc.c · lz4frame.c · xxhash.c, `XXH_NAMESPACE=CMPR_LZ4_` | 없음 | 모든 C99 |
| Zstandard | 1.6.0 · 916e8e7 | github.com/facebook/zstd | BSD-3-Clause (또는 GPL-2.0 — **BSD 로 사용**) | common · compress · decompress, `ZSTD_DISABLE_ASM`, `ZSTD_LEGACY_SUPPORT=0`, `ZSTD_NO_TRACE`, 멀티스레드 끔 | 없음 | 모든 C99 |
| zlib | 1.4 · 99623ef | github.com/madler/zlib | Zlib | `Z_PREFIX` (심볼 `z_*`), gz* 파일 API 제외 | 없음 | 모든 C89 |
| xxHash | 0.8.4 · c87183a | github.com/Cyan4973/xxHash | BSD-2-Clause | `XXH_INLINE_ALL` (Checksum.cpp 안에서만) | 없음 | 모든 C99 |
| doctest (시험 전용) | 2.5.3 · 2d0a935 | github.com/doctest/doctest | MIT | 헤더 하나 | — | — |

### 링크 · 배포 조건

- **정적 링크**: 서드파티가 `Compressoryta.lib` / `libCompressoryta.a` 안에 있다 → 소비자는 추가 라이브러리 없이 링크된다
  (`find_package` 의 전이 의존성 없음 — tests/consumer 로 검증).
- **공유 라이브러리**: 서드파티 심볼을 내보내지 않는다 (hidden visibility). Linux 공유 패키지에서 `nm -D` 로 확인한 결과
  서드파티 심볼 0 개, `cmpr_*` 31 개, 필요한 런타임은 libstdc++ · libm · libgcc_s · libc 뿐.
- **재배포**: 네 라이선스 모두 상업적 사용 · 수정 · 정적 링크 · 바이너리 재배포를 허용한다. 바이너리 배포 시
  `licenses/` 의 고지문을 함께 배포한다 (BSD 조건). 자세한 내용: THIRD_PARTY_NOTICES.md.
- 외부 라이브러리 타입은 공개 API 에 나오지 않는다 (`ZSTD_CCtx`, `z_stream`, `LZ4F_*` 등은 src/ 안에만).

### 알려진 제약 — 정적 라이브러리의 심볼 충돌

정적 라이브러리는 `ZSTD_*` · `LZ4_*` · `LZ4F_*` · `z_*` 심볼을 그대로 담는다. 소비자가 **같은 실행 파일에 자기 zstd/lz4/zlib 를 정적으로**
링크하면 중복 심볼 링크 오류 (또는 링커에 따라 한쪽이 선택됨) 가 날 수 있다. 회피: Compressoryta 공유 라이브러리를 쓰거나,
`COMPRESSORYTA_ENABLE_*` 로 겹치는 codec 을 끈다. 0.2.0 에서 서드파티 심볼 접두사 변경 (전체 이름 바꾸기) 또는
시스템 라이브러리 사용 옵션을 검토한다. (zlib 은 `Z_PREFIX` 로 `z_` 가 붙어 있어 시스템 zlib 의 `deflate` 등과는 겹치지 않는다.)

### 업데이트 절차

`third_party/dependencies.json` 의 comment 참고: 디렉터리를 새 태그로 교체 → 파일 · THIRD_PARTY_NOTICES.md · 이 문서 갱신 →
모든 시험 (interop · fuzz 포함) 을 다시 실행.

### 검토했으나 0.1.0 에서 쓰지 않은 것

| 라이브러리 | 결정 |
|---|---|
| zlib-ng | 더 빠르지만 API 호환 모드 · 빌드 구성이 복잡. 0.8.0 최적화 때 선택 옵션으로 검토 (DEFLATE 압축 처리량이 이 환경에서 낮게 측정됨 — docs/Performance.md) |
| Brotli · liblzma · Snappy | 0.2.0 범위 (Planned) — CMake 옵션만 예약 |
| 시스템 패키지 (find_package(zstd) 등) | 0.1.0 은 재현 가능한 단일 바이너리를 우선. 0.2.0 에서 `COMPRESSORYTA_USE_SYSTEM_*` 검토 |

## 2. 기존 SDK 분석

`E:\source` 의 기존 SDK 저장소를 읽고 규칙을 맞췄다 (다른 저장소는 수정하지 않았다).

### 따른 공통 규칙 (Imagoryta · Axiontela · Thesoryta)

- C++23, CMake ≥ 3.28, Ninja Multi-Config presets (`windows-msvc`, `linux-gcc`, ...), `build.cmd` (vcvars 래퍼)
- `include/<sdk>/<module>/*.hpp`, `src/<module>`, inline ABI namespace (`abi_vX_Y`) + MSVC `detect_mismatch`
- `Result<T>` = `std::expected<T, Error>`, 예외 없는 공개 API, 한국어 주석
- `/W4 /WX` · `-Wall -Wextra -Werror`, MSVC 공개 대상에 `/utf-8` 전파 (Axiontela 와 같은 방식)
- `tools/package.cmake` · `tools/test_consumer.cmake` · `manifest.json` · `checksums.sha256` 패키지 구조 (Imagoryta 와 같은 형태)
- doctest, MIT 라이선스, `THIRD_PARTY_NOTICES.md`

### Axiontela (0.3.0) — 의존하지 않음

| 기능 | 확인 결과 | 결정 |
|---|---|---|
| 메모리 · Allocator | Axiontela 고유 Allocator 인터페이스 | Compressoryta 는 C ABI 에서도 쓸 수 있는 함수 포인터 Allocator 가 필요 → 자체 (작은) 구조체 |
| Buffer · Stream · 파일 IO | 파일 전체 읽기/쓰기 · 이름 바꾸기 재시도 위주 | 스트리밍 파일 압축에는 부분 읽기/쓰기와 임시 파일이 필요 — `std::filesystem` + C stdio 로 충분 |
| 스레드 풀 · 작업 스케줄링 | Task / JobSystem 존재 | 0.1.0 은 내부 스레드가 없다. **0.3.0 Parallel 에서 재사용 검토** (중복 스레드 풀 방지) |
| 로깅 · 오류 · 플랫폼 추상화 | 존재 | 압축 라이브러리에 로깅 불필요, 오류 타입은 C ABI 와 1:1 대응이 필요 |

이유: (1) Compressoryta 는 Serivexa · Nexoryta · Thesoryta · Imagoryta 아래에 놓이는 하위 계층이다. 이들도 Axiontela 를 쓰므로
Compressoryta 가 특정 Axiontela 버전을 요구하면 **다이아몬드 버전 충돌** 위험이 생긴다. (2) 0.1.0 에 필요한 기능이 표준 라이브러리로 충분하다.
(3) 의존성 원칙 "상위 SDK 에 대한 필수 의존성 금지 · 순환 금지" 를 가장 단순하게 지킨다.

### 상위 SDK 연동 (0.7.0 — 단방향: 상위 → Compressoryta, 선택적)

| SDK | 확인한 연동 지점 | 계획 |
|---|---|---|
| **Thesoryta 0.2.0** | `thesoryta/package/Compression.hpp` 의 `ICompressionCodec` (id 1 LZ4 block · 2 Zstd frame · 3 raw Deflate, 정확한 rawSize 로 해제, 동시 호출 가능해야 함) | Compressoryta 자유 함수 (스레드 안전) 로 어댑터 3 개를 만들 수 있다: `Lz4Block` + `expectedSize`, `Zstd`, `RawDeflate` — 형식 · 의미가 정확히 맞는다. 어댑터는 Thesoryta 쪽 (선택 CMake 옵션) 에 둔다 |
| Serivexa 0.2.0 | 압축 코드 없음 | 직렬화 결과 → `compress`, 역직렬화 전 `decompress` (Serivexa 의 선택 옵션) |
| Nexoryta 0.3.0 | 압축 코드 없음 | `Network` profile · 임계값 · `maxOutputSize` 로 메시지 크기 제한, 협상 정보는 `availableCodecs()` / `cmpr_get_codec_info` |
| Imagoryta 0.1.0 | 이미지 포맷 코덱 (PNG 등) 은 Imagoryta 담당 | RAW 이미지 버퍼의 무손실 압축만 Compressoryta (측정: raw-image16 에서 zstd 3 = 1.10×, DEFLATE 6 = 1.16× — 노이즈가 큰 합성 영상) |
| Computoryta 0.1.0 | 선택 가속 계층 | 0.5.0 에서 검토. **없어도 모든 기능이 동작** (현재 의존 없음, `COMPRESSORYTA_ENABLE_COMPUTORYTA` 예약) |

현재 Compressoryta 의 기존 SDK 의존성: **없음**.
