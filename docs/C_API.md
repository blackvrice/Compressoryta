# C API — Implemented (initial, C ABI version 1)

헤더: `<compressoryta/c_api/compressoryta.h>` (C11 / C++ 겸용). 링크 대상은 같은 `Compressoryta::Compressoryta`.
**C++ 예외는 밖으로 나오지 않는다**: 모든 경계 함수가 예외를 잡아 `CMPR_ERR_INTERNAL` / `CMPR_ERR_OUT_OF_MEMORY` 로 바꾼다.
STL 타입은 노출하지 않는다.

## 규약

| 항목 | 규칙 |
|---|---|
| 정수 | `<stdint.h>` 고정 폭 (`uint32_t`, `uint64_t`, `int32_t`) · 크기는 `size_t` |
| 호출 규약 | 플랫폼 기본 C 호출 규약 (`CMPR_CALL` — Windows x64 · SysV 모두 기본값) |
| 반환 | 대부분 `cmpr_status` (`CMPR_OK` = 0, 오류는 C++ `ErrorCode` 와 같은 값) |
| 오류 설명 | `cmpr_get_error_message(status)` (정적 문자열) · `cmpr_get_last_error_detail()` (이 스레드의 마지막 실패 상세, 다음 호출까지 유효) |
| 핸들 | 불투명 포인터: `cmpr_context*`, `cmpr_stream*`. `cmpr_destroy_*` 는 NULL 을 받아도 된다 |
| 구조체 버전 | 모든 입출력 구조체의 첫 필드가 `uint32_t struct_size`. `*_init()` 이 채운다. 라이브러리는 받은 크기까지만 읽고 쓴다 → 새 필드는 뒤에만 추가 |
| ABI 버전 | `CMPR_C_ABI_VERSION` (헤더) == `cmpr_get_abi_version()` (라이브러리) 인지 확인. 0.x 동안 하위 호환을 깨면 값이 오른다 |

## 함수

| 분류 | 함수 |
|---|---|
| 버전 | `cmpr_get_version`, `cmpr_get_version_string`, `cmpr_get_abi_version` |
| 오류 | `cmpr_get_error_message`, `cmpr_get_last_error_detail` |
| Codec | `cmpr_get_codec_count`, `cmpr_get_codec_info`, `cmpr_is_codec_supported`, `cmpr_detect_format` |
| 옵션 | `cmpr_limits_init`, `cmpr_compress_options_init`, `cmpr_decompress_options_init`, `cmpr_compress_options_from_profile` |
| Context | `cmpr_create_context`, `cmpr_destroy_context` (codec 상태 재사용 · 사용자 Allocator `cmpr_allocator`) |
| 메모리 | `cmpr_compress_bound`, `cmpr_compress`, `cmpr_decompress` (사용자 버퍼) · `cmpr_compress_alloc`, `cmpr_decompress_alloc` + `cmpr_free_buffer` (SDK 할당) · `cmpr_get_original_size` |
| 스트림 | `cmpr_create_stream`, `cmpr_create_decompress_stream`, `cmpr_begin_stream`, `cmpr_update_stream`, `cmpr_flush_stream`, `cmpr_finish_stream`, `cmpr_reset_stream`, `cmpr_destroy_stream` |
| 체크섬 | `cmpr_checksum` |

`context` 인자는 NULL 이면 호출마다 임시 상태를 쓴다.

## 메모리 소유권

- 사용자 버퍼 함수 (`cmpr_compress` / `cmpr_decompress`): 호출하는 쪽이 소유. 결과 크기는 `*out_size`. 버퍼가 작으면 `CMPR_ERR_BUFFER_TOO_SMALL`.
- `*_alloc` 함수: SDK 가 할당한 버퍼를 돌려준다 → **반드시 `cmpr_free_buffer`** 로 해제 (`free` 금지 — 다른 CRT 일 수 있다). 실패 시 `*out` 은 NULL.
- `cmpr_get_codec_info` 의 문자열 (`name` 등) 은 정적 — 해제하지 않는다.
- 핸들은 만든 쪽이 `cmpr_destroy_*` 로 해제. 스트림 · Context 는 동시에 여러 스레드에서 쓰지 않는다.

## 원본 크기를 모를 때

`cmpr_get_original_size(format, data, size, &out, &known)` — `known = 0` 이면 형식에 크기가 없다 (Unknown 은 오류가 아니다).

## 예

examples/c_api.c, tests/c_api/test_c_api.c (순수 C11 로 빌드), tests/consumer/main.c (설치 패키지로 빌드).

## 다른 언어

C#, Python (ctypes/cffi), Rust (bindgen), Nova 에서 그대로 쓸 수 있도록 설계했다 (불투명 핸들 · 고정 폭 정수 · struct_size).
**바인딩 자체는 0.1.0 에 없다 (Planned · 각 언어 연동은 Unverified).**
