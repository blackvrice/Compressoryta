/*
 * Compressoryta C ABI (C_ABI_VERSION 1). docs/C_API.md
 *
 * 규칙
 *  - 모든 함수는 cmpr_status 를 돌려준다 (CMPR_OK = 0). C++ 예외는 밖으로 나오지 않는다.
 *  - 핸들은 불투명 포인터 (cmpr_context, cmpr_stream). 만든 쪽 destroy 함수로만 해제한다.
 *  - 옵션 구조체는 첫 필드 struct_size 로 버전을 판별한다: cmpr_*_init() 으로 초기화한 뒤 필드를 바꾼다.
 *    라이브러리는 struct_size 가 아는 크기보다 작으면 뒤 필드를 기본값으로, 크면 모르는 뒤 필드를 무시한다.
 *  - 정수는 고정 크기 (uint32_t · uint64_t · size_t). 열거 값은 uint32_t 상수 — 값은 바뀌지 않는다 (추가만).
 *  - 메모리 소유권: 사용자 버퍼에 쓰는 함수는 할당하지 않는다. *_alloc 함수가 돌려준 버퍼는 cmpr_free_buffer 로만 해제한다.
 *  - 문자열 (오류 메시지 · 이름) 은 라이브러리 소유: 정적 문자열이거나 (cmpr_get_last_error_detail) 같은 스레드의
 *    다음 Compressoryta 호출 전까지 유효하다.
 *  - 스레드 안전: 서로 다른 핸들은 동시에 써도 된다. 한 핸들을 여러 스레드가 동시에 쓰지 않는다.
 *  - 호출 규약: CMPR_CALL (Windows x86 에서 __cdecl, 그 밖은 플랫폼 기본).
 */
#ifndef COMPRESSORYTA_C_API_H
#define COMPRESSORYTA_C_API_H

#include <stddef.h>
#include <stdint.h>

#if defined(COMPRESSORYTA_SHARED)
#  if defined(_WIN32)
#    if defined(COMPRESSORYTA_BUILDING)
#      define CMPR_API __declspec(dllexport)
#    else
#      define CMPR_API __declspec(dllimport)
#    endif
#  else
#    define CMPR_API __attribute__((visibility("default")))
#  endif
#else
#  define CMPR_API
#endif

#if defined(_WIN32) && !defined(_WIN64)
#  define CMPR_CALL __cdecl
#else
#  define CMPR_CALL
#endif

#define CMPR_C_ABI_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 상태 코드 (C++ compressoryta::ErrorCode 와 같은 값) ---------------------------------------- */
typedef int32_t cmpr_status;
#define CMPR_OK 0
#define CMPR_ERROR_UNKNOWN 1
#define CMPR_ERROR_INVALID_ARGUMENT 2
#define CMPR_ERROR_UNSUPPORTED_FORMAT 3
#define CMPR_ERROR_UNSUPPORTED_OPERATION 4
#define CMPR_ERROR_BUFFER_TOO_SMALL 5
#define CMPR_ERROR_CORRUPTED_DATA 6
#define CMPR_ERROR_TRUNCATED_INPUT 7
#define CMPR_ERROR_CHECKSUM_MISMATCH 8
#define CMPR_ERROR_LIMIT_EXCEEDED 9
#define CMPR_ERROR_OUT_OF_MEMORY 10
#define CMPR_ERROR_IO 11
#define CMPR_ERROR_FILE_EXISTS 12
#define CMPR_ERROR_NOT_FOUND 13
#define CMPR_ERROR_CANCELLED 14
#define CMPR_ERROR_INVALID_STATE 15
#define CMPR_ERROR_INTERNAL 16

/* ---- 형식 · Profile · 체크섬 · 스트림 상태 ----------------------------------------------------- */
typedef uint32_t cmpr_format;
#define CMPR_FORMAT_STORE 0u
#define CMPR_FORMAT_LZ4_BLOCK 1u
#define CMPR_FORMAT_LZ4_FRAME 2u
#define CMPR_FORMAT_ZSTD 3u
#define CMPR_FORMAT_DEFLATE_RAW 4u
#define CMPR_FORMAT_ZLIB 5u
#define CMPR_FORMAT_GZIP 6u

typedef uint32_t cmpr_profile;
#define CMPR_PROFILE_NONE 0u
#define CMPR_PROFILE_FASTEST 1u
#define CMPR_PROFILE_FAST 2u
#define CMPR_PROFILE_BALANCED 3u
#define CMPR_PROFILE_HIGH 4u
#define CMPR_PROFILE_MAXIMUM 5u
#define CMPR_PROFILE_REALTIME 6u
#define CMPR_PROFILE_NETWORK 7u
#define CMPR_PROFILE_GAME_ASSET 8u
#define CMPR_PROFILE_STORAGE 9u
#define CMPR_PROFILE_DISTRIBUTION 10u
#define CMPR_PROFILE_AUTO 11u

typedef uint32_t cmpr_checksum_type;
#define CMPR_CHECKSUM_NONE 0u
#define CMPR_CHECKSUM_CRC32 1u
#define CMPR_CHECKSUM_CRC32C 2u
#define CMPR_CHECKSUM_ADLER32 3u
#define CMPR_CHECKSUM_XXH32 4u
#define CMPR_CHECKSUM_XXH64 5u
#define CMPR_CHECKSUM_XXH3_64 6u

typedef uint32_t cmpr_stream_status;
#define CMPR_STREAM_READY 0u
#define CMPR_STREAM_PROCESSING 1u
#define CMPR_STREAM_NEED_INPUT 2u
#define CMPR_STREAM_NEED_OUTPUT 3u
#define CMPR_STREAM_FINISHED 4u
#define CMPR_STREAM_ERROR 5u

#define CMPR_UNLIMITED UINT64_MAX

/* ---- 구조체 ---------------------------------------------------------------------------------- */
typedef struct cmpr_context cmpr_context;
typedef struct cmpr_stream cmpr_stream;

typedef struct cmpr_allocator {
    void* (CMPR_CALL *allocate)(void* user_data, size_t size); /* max_align_t 정렬, 실패 시 NULL */
    void (CMPR_CALL *deallocate)(void* user_data, void* pointer);
    void* user_data;
} cmpr_allocator;

typedef struct cmpr_limits {
    uint64_t max_input_size;        /* 기본 CMPR_UNLIMITED */
    uint64_t max_output_size;       /* 기본 1 GiB */
    uint64_t max_memory_usage;      /* 기본 512 MiB */
    uint64_t max_window_size;       /* 기본 128 MiB */
    uint64_t max_frame_count;       /* 기본 CMPR_UNLIMITED */
    double max_compression_ratio;   /* 기본 0 (끔) */
} cmpr_limits;

typedef struct cmpr_context_options {
    uint32_t struct_size;
    uint32_t reserved;
    cmpr_allocator allocator;       /* 둘 다 NULL 이면 malloc/free */
} cmpr_context_options;

/* cmpr_compress_options.flags */
#define CMPR_FLAG_DEFAULT_LEVEL 0x1u      /* level 을 무시하고 codec 기본 수준 */
#define CMPR_FLAG_CHECKSUM 0x2u           /* 형식 자체 체크섬 (zstd · LZ4 Frame) */
#define CMPR_FLAG_NO_CONTENT_SIZE 0x4u    /* 원본 크기를 헤더에 기록하지 않는다 */

typedef struct cmpr_compress_options {
    uint32_t struct_size;
    cmpr_format format;
    int32_t level;
    uint32_t flags;
    cmpr_limits limits;
} cmpr_compress_options;

/* cmpr_decompress_options.flags */
#define CMPR_DFLAG_SINGLE_FRAME 0x1u      /* 이어 붙은 프레임을 해제하지 않는다 */
#define CMPR_DFLAG_ALLOW_TRAILING 0x2u    /* 마지막 프레임 뒤의 데이터를 허용 */
#define CMPR_DFLAG_EXPECTED_SIZE 0x4u     /* expected_size 사용 */

typedef struct cmpr_decompress_options {
    uint32_t struct_size;
    cmpr_format format;
    uint32_t flags;
    cmpr_checksum_type checksum_type; /* NONE 이 아니면 해제 결과를 checksum_value 와 비교 */
    uint64_t expected_size;
    uint64_t checksum_value;
    cmpr_limits limits;
} cmpr_decompress_options;

typedef struct cmpr_codec_info {
    uint32_t struct_size;
    cmpr_format format;
    uint32_t algorithm;             /* 0 store · 1 lz4 · 2 zstd · 3 deflate */
    int32_t min_level;
    int32_t max_level;
    int32_t default_level;
    uint32_t capabilities;          /* CMPR_CAP_* 비트 */
    uint32_t reserved;
    const char* name;               /* 정적 문자열 */
    const char* display_name;
    const char* library;
    const char* library_version;
    const char* file_extension;
} cmpr_codec_info;

#define CMPR_CAP_STREAMING 0x1u
#define CMPR_CAP_SELF_DELIMITING 0x2u
#define CMPR_CAP_MAGIC 0x4u
#define CMPR_CAP_CONTENT_SIZE 0x8u
#define CMPR_CAP_NATIVE_CHECKSUM 0x10u
#define CMPR_CAP_CHECKSUM_OPTIONAL 0x20u
#define CMPR_CAP_CONCATENATION 0x40u
#define CMPR_CAP_REQUIRES_KNOWN_SIZE 0x80u

/* ---- 버전 · 오류 ----------------------------------------------------------------------------- */
/* (major << 16) | (minor << 8) | patch */
CMPR_API uint32_t CMPR_CALL cmpr_get_version(void);
CMPR_API const char* CMPR_CALL cmpr_get_version_string(void);
CMPR_API uint32_t CMPR_CALL cmpr_get_abi_version(void);
/* 상태 코드의 정적 설명 (모르는 값도 NULL 이 아니다) */
CMPR_API const char* CMPR_CALL cmpr_get_error_message(cmpr_status status);
/* 이 스레드에서 마지막으로 실패한 호출의 자세한 메시지 (없으면 ""). 같은 스레드의 다음 호출 전까지 유효 */
CMPR_API const char* CMPR_CALL cmpr_get_last_error_detail(void);

/* ---- Codec 조회 ------------------------------------------------------------------------------ */
CMPR_API uint32_t CMPR_CALL cmpr_get_codec_count(void);
/* index: 0 .. count-1. info->struct_size 를 설정해서 넘긴다 */
CMPR_API cmpr_status CMPR_CALL cmpr_get_codec_info(uint32_t index, cmpr_codec_info* info);
CMPR_API int CMPR_CALL cmpr_is_codec_supported(cmpr_format format);
/* 매직으로 형식 추측. 알 수 없으면 CMPR_ERROR_UNSUPPORTED_FORMAT */
CMPR_API cmpr_status CMPR_CALL cmpr_detect_format(const void* data, size_t size, cmpr_format* out_format);

/* ---- 옵션 초기화 ----------------------------------------------------------------------------- */
CMPR_API void CMPR_CALL cmpr_limits_init(cmpr_limits* limits);
CMPR_API void CMPR_CALL cmpr_compress_options_init(cmpr_compress_options* options, cmpr_format format);
CMPR_API void CMPR_CALL cmpr_decompress_options_init(cmpr_decompress_options* options, cmpr_format format);
CMPR_API cmpr_status CMPR_CALL cmpr_compress_options_from_profile(cmpr_profile profile, cmpr_compress_options* options);

/* ---- Context --------------------------------------------------------------------------------- */
/* options 는 NULL 가능 (기본 allocator) */
CMPR_API cmpr_status CMPR_CALL cmpr_create_context(const cmpr_context_options* options, cmpr_context** out_context);
CMPR_API void CMPR_CALL cmpr_destroy_context(cmpr_context* context); /* NULL 허용 */

/* ---- 메모리 압축 ----------------------------------------------------------------------------- */
CMPR_API cmpr_status CMPR_CALL cmpr_compress_bound(cmpr_format format, uint64_t input_size, uint64_t* out_bound);
/* context 는 NULL 가능 (임시 context). dst 가 부족하면 CMPR_ERROR_BUFFER_TOO_SMALL */
CMPR_API cmpr_status CMPR_CALL cmpr_compress(cmpr_context* context, const cmpr_compress_options* options,
                                             const void* src, size_t src_size, void* dst, size_t dst_capacity,
                                             size_t* out_written);
/* 결과 버퍼를 라이브러리가 할당한다 — cmpr_free_buffer 로 해제 */
CMPR_API cmpr_status CMPR_CALL cmpr_compress_alloc(cmpr_context* context, const cmpr_compress_options* options,
                                                   const void* src, size_t src_size, void** out_data,
                                                   size_t* out_size);
CMPR_API cmpr_status CMPR_CALL cmpr_decompress(cmpr_context* context, const cmpr_decompress_options* options,
                                               const void* src, size_t src_size, void* dst, size_t dst_capacity,
                                               size_t* out_written);
CMPR_API cmpr_status CMPR_CALL cmpr_decompress_alloc(cmpr_context* context, const cmpr_decompress_options* options,
                                                     const void* src, size_t src_size, void** out_data,
                                                     size_t* out_size);
CMPR_API void CMPR_CALL cmpr_free_buffer(void* data); /* NULL 허용 */
/* 헤더에 기록된 원본 크기. *out_known = 0 이면 기록 없음 (오류 아님) */
CMPR_API cmpr_status CMPR_CALL cmpr_get_original_size(cmpr_format format, const void* src, size_t src_size,
                                                      uint64_t* out_size, int* out_known);

/* ---- 스트림 ---------------------------------------------------------------------------------- */
/* 압축 스트림 (allocator 는 NULL 가능) */
CMPR_API cmpr_status CMPR_CALL cmpr_create_stream(const cmpr_compress_options* options, const cmpr_allocator* allocator,
                                                  cmpr_stream** out_stream);
/* 해제 스트림 */
CMPR_API cmpr_status CMPR_CALL cmpr_create_decompress_stream(const cmpr_decompress_options* options,
                                                             const cmpr_allocator* allocator, cmpr_stream** out_stream);
/* 압축 스트림만: 원본 전체 크기를 먼저 알린다 (데이터 전에) */
CMPR_API cmpr_status CMPR_CALL cmpr_begin_stream(cmpr_stream* stream, uint64_t pledged_size);
/* 두 방향 공통. 포인터 출력은 모두 필수 */
CMPR_API cmpr_status CMPR_CALL cmpr_update_stream(cmpr_stream* stream, const void* src, size_t src_size,
                                                  size_t* out_consumed, void* dst, size_t dst_capacity,
                                                  size_t* out_produced, cmpr_stream_status* out_status);
/* 압축 스트림만 */
CMPR_API cmpr_status CMPR_CALL cmpr_flush_stream(cmpr_stream* stream, void* dst, size_t dst_capacity,
                                                 size_t* out_produced, cmpr_stream_status* out_status);
/* 압축: 프레임을 닫는다 (CMPR_STREAM_FINISHED 까지 반복).
   해제: 입력 끝 선언 — 잘렸으면 CMPR_ERROR_TRUNCATED_INPUT. dst 는 쓰지 않는다 (NULL, 0 가능) */
CMPR_API cmpr_status CMPR_CALL cmpr_finish_stream(cmpr_stream* stream, void* dst, size_t dst_capacity,
                                                  size_t* out_produced, cmpr_stream_status* out_status);
CMPR_API cmpr_status CMPR_CALL cmpr_reset_stream(cmpr_stream* stream);
CMPR_API void CMPR_CALL cmpr_destroy_stream(cmpr_stream* stream); /* NULL 허용 */

/* ---- 체크섬 ---------------------------------------------------------------------------------- */
CMPR_API cmpr_status CMPR_CALL cmpr_checksum(cmpr_checksum_type type, const void* data, size_t size,
                                             uint64_t* out_value);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* COMPRESSORYTA_C_API_H */
