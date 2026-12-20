/* C ABI 시험 — 순수 C11 로 컴파일한다 (C++ 헤더 · 예외 · STL 없이 동작해야 한다). */

#include <compressoryta/c_api/compressoryta.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                                                   \
    do {                                                                                              \
        ++g_checks;                                                                                   \
        if (!(cond)) {                                                                                \
            ++g_failures;                                                                             \
            fprintf(stderr, "%s:%d: CHECK failed: %s (detail: %s)\n", __FILE__, __LINE__, #cond,     \
                    cmpr_get_last_error_detail());                                                    \
        }                                                                                             \
    } while (0)

static long g_live = 0;
static void* CMPR_CALL test_alloc(void* user, size_t size) {
    (void)user;
    ++g_live;
    return malloc(size);
}
static void CMPR_CALL test_free(void* user, void* p) {
    (void)user;
    if (p != NULL) {
        --g_live;
    }
    free(p);
}

static unsigned char* make_text(size_t n) {
    static const char* words[] = {"alpha ", "beta ", "gamma ", "delta ", "packet ", "frame ", "stream "};
    unsigned char* p = (unsigned char*)malloc(n);
    size_t i = 0;
    unsigned seed = 12345u;
    while (i < n) {
        const char* w;
        size_t len;
        size_t k;
        seed = seed * 1103515245u + 12345u;
        w = words[(seed >> 16) % 7u];
        len = strlen(w);
        for (k = 0; k < len && i < n; ++k) {
            p[i++] = (unsigned char)w[k];
        }
    }
    return p;
}

static void test_version_and_errors(void) {
    const uint32_t v = cmpr_get_version();
    CHECK(v == ((0u << 16) | (1u << 8) | 0u));
    CHECK(strcmp(cmpr_get_version_string(), "0.1.0") == 0);
    CHECK(cmpr_get_abi_version() == CMPR_C_ABI_VERSION);
    CHECK(cmpr_get_error_message(CMPR_OK) != NULL);
    CHECK(strlen(cmpr_get_error_message(CMPR_ERROR_CORRUPTED_DATA)) > 0);
    CHECK(cmpr_get_error_message(12345) != NULL);
}

static void test_codecs(void) {
    uint32_t n = cmpr_get_codec_count();
    uint32_t i;
    cmpr_codec_info info;
    CHECK(n >= 1);
    for (i = 0; i < n; ++i) {
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof info;
        CHECK(cmpr_get_codec_info(i, &info) == CMPR_OK);
        CHECK(info.name != NULL && strlen(info.name) > 0);
        CHECK(info.min_level <= info.default_level && info.default_level <= info.max_level);
        CHECK(cmpr_is_codec_supported(info.format) == 1);
    }
    info.struct_size = (uint32_t)sizeof info;
    CHECK(cmpr_get_codec_info(n, &info) == CMPR_ERROR_INVALID_ARGUMENT);
    CHECK(cmpr_get_codec_info(0, NULL) == CMPR_ERROR_INVALID_ARGUMENT);
    CHECK(cmpr_is_codec_supported(99u) == 0);
    CHECK(cmpr_is_codec_supported(CMPR_FORMAT_STORE) == 1);
}

static void roundtrip_format(cmpr_context* ctx, cmpr_format format) {
    const size_t n = 100000;
    unsigned char* src = make_text(n);
    cmpr_compress_options co;
    cmpr_decompress_options dopt;
    uint64_t bound = 0;
    unsigned char* packed;
    unsigned char* plain;
    size_t written = 0;
    size_t restored = 0;
    void* alloc_data = NULL;
    size_t alloc_size = 0;
    uint64_t original = 0;
    int known = -1;

    cmpr_compress_options_init(&co, format);
    CHECK(cmpr_compress_bound(format, n, &bound) == CMPR_OK);
    CHECK(bound >= n / 4);
    packed = (unsigned char*)malloc((size_t)bound);
    CHECK(cmpr_compress(ctx, &co, src, n, packed, (size_t)bound, &written) == CMPR_OK);
    CHECK(written > 0 && written <= bound);

    cmpr_decompress_options_init(&dopt, format);
    if (format == CMPR_FORMAT_LZ4_BLOCK) {
        dopt.flags |= CMPR_DFLAG_EXPECTED_SIZE;
        dopt.expected_size = n;
    }
    plain = (unsigned char*)malloc(n);
    CHECK(cmpr_decompress(ctx, &dopt, packed, written, plain, n, &restored) == CMPR_OK);
    CHECK(restored == n && memcmp(plain, src, n) == 0);

    /* 출력 버퍼 부족 */
    if (n > 10) {
        size_t w2 = 0;
        CHECK(cmpr_decompress(ctx, &dopt, packed, written, plain, n - 1, &w2) == CMPR_ERROR_BUFFER_TOO_SMALL);
        CHECK(cmpr_compress(ctx, &co, src, n, packed, 4, &w2) == CMPR_ERROR_BUFFER_TOO_SMALL);
    }

    /* _alloc 변형 (context 없이) */
    CHECK(cmpr_compress_alloc(NULL, &co, src, n, &alloc_data, &alloc_size) == CMPR_OK);
    CHECK(alloc_data != NULL && alloc_size > 0);
    {
        void* back = NULL;
        size_t back_size = 0;
        CHECK(cmpr_decompress_alloc(NULL, &dopt, alloc_data, alloc_size, &back, &back_size) == CMPR_OK);
        CHECK(back_size == n && back != NULL && memcmp(back, src, n) == 0);
        cmpr_free_buffer(back);
    }

    if (format == CMPR_FORMAT_ZSTD || format == CMPR_FORMAT_LZ4_FRAME) {
        CHECK(cmpr_get_original_size(format, alloc_data, alloc_size, &original, &known) == CMPR_OK);
        CHECK(known == 1 && original == n);
    } else if (format == CMPR_FORMAT_GZIP) {
        CHECK(cmpr_get_original_size(format, alloc_data, alloc_size, &original, &known) == CMPR_OK);
        CHECK(known == 0);
    }
    cmpr_free_buffer(alloc_data);

    /* 손상된 데이터 */
    if (format != CMPR_FORMAT_STORE && written > 8) {
        size_t w3 = 0;
        cmpr_status s;
        memset(packed + written / 2, 0xA5, 8);
        s = cmpr_decompress(ctx, &dopt, packed, written, plain, n, &w3);
        if (format == CMPR_FORMAT_ZLIB || format == CMPR_FORMAT_GZIP || format == CMPR_FORMAT_ZSTD) {
            CHECK(s != CMPR_OK);
        }
        if (s != CMPR_OK) {
            CHECK(strlen(cmpr_get_last_error_detail()) > 0);
        }
    }
    free(packed);
    free(plain);
    free(src);
}

static void test_memory_api(void) {
    cmpr_context* ctx = NULL;
    cmpr_context_options opts;
    uint32_t n = cmpr_get_codec_count();
    uint32_t i;
    memset(&opts, 0, sizeof opts);
    opts.struct_size = (uint32_t)sizeof opts;
    opts.allocator.allocate = test_alloc;
    opts.allocator.deallocate = test_free;
    CHECK(cmpr_create_context(&opts, &ctx) == CMPR_OK);
    CHECK(ctx != NULL);
    for (i = 0; i < n; ++i) {
        cmpr_codec_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof info;
        cmpr_get_codec_info(i, &info);
        roundtrip_format(ctx, info.format);
    }
    cmpr_destroy_context(ctx);
    cmpr_destroy_context(NULL);
    CHECK(g_live == 0);
}

static void test_invalid_arguments(void) {
    cmpr_compress_options co;
    size_t w = 0;
    unsigned char buf[64];
    cmpr_compress_options_init(&co, CMPR_FORMAT_STORE);
    CHECK(cmpr_compress(NULL, NULL, buf, 1, buf, sizeof buf, &w) == CMPR_ERROR_INVALID_ARGUMENT);
    CHECK(cmpr_compress(NULL, &co, NULL, 1, buf, sizeof buf, &w) == CMPR_ERROR_INVALID_ARGUMENT);
    CHECK(cmpr_compress(NULL, &co, buf, 1, buf + 32, 16, NULL) == CMPR_ERROR_INVALID_ARGUMENT);
    /* 빈 입력은 src NULL 허용 */
    CHECK(cmpr_compress(NULL, &co, NULL, 0, buf, sizeof buf, &w) == CMPR_OK);
    CHECK(w == 0);
    /* 겹치는 버퍼 */
    CHECK(cmpr_compress(NULL, &co, buf, 32, buf + 16, 32, &w) == CMPR_ERROR_INVALID_ARGUMENT);
    /* 지원하지 않는 형식 */
    co.format = 77u;
    CHECK(cmpr_compress(NULL, &co, buf, 1, buf + 32, 16, &w) == CMPR_ERROR_UNSUPPORTED_FORMAT);
    /* 잘못된 수준 */
    if (cmpr_is_codec_supported(CMPR_FORMAT_ZLIB)) {
        cmpr_compress_options_init(&co, CMPR_FORMAT_ZLIB);
        co.flags &= ~CMPR_FLAG_DEFAULT_LEVEL;
        co.level = 42;
        CHECK(cmpr_compress(NULL, &co, buf, 1, buf + 32, 32, &w) == CMPR_ERROR_INVALID_ARGUMENT);
    }
    /* 작은 struct_size (옛 버전 구조체) 는 뒤 필드를 기본값으로 */
    cmpr_compress_options_init(&co, CMPR_FORMAT_STORE);
    co.struct_size = 8; /* struct_size + format 만 */
    CHECK(cmpr_compress(NULL, &co, buf, 4, buf + 32, 16, &w) == CMPR_OK);
    co.struct_size = 2; /* 너무 작다 */
    CHECK(cmpr_compress(NULL, &co, buf, 4, buf + 32, 16, &w) == CMPR_ERROR_INVALID_ARGUMENT);
    CHECK(cmpr_create_context(NULL, NULL) == CMPR_ERROR_INVALID_ARGUMENT);
}

static void test_profiles(void) {
    cmpr_compress_options co;
    cmpr_profile p;
    for (p = CMPR_PROFILE_NONE; p <= CMPR_PROFILE_DISTRIBUTION; ++p) {
        cmpr_status s = cmpr_compress_options_from_profile(p, &co);
        CHECK(s == CMPR_OK || s == CMPR_ERROR_UNSUPPORTED_FORMAT);
        if (s == CMPR_OK) {
            CHECK(cmpr_is_codec_supported(co.format) == 1);
        }
    }
    CHECK(cmpr_compress_options_from_profile(CMPR_PROFILE_AUTO, &co) == CMPR_ERROR_UNSUPPORTED_OPERATION);
    CHECK(cmpr_compress_options_from_profile(200u, &co) == CMPR_ERROR_INVALID_ARGUMENT);
}

static void test_stream_api(cmpr_format format) {
    const size_t n = 300000;
    unsigned char* src = make_text(n);
    unsigned char* packed = (unsigned char*)malloc(n + 65536);
    unsigned char* plain = (unsigned char*)malloc(n + 1);
    size_t packed_size = 0;
    size_t pos = 0;
    cmpr_stream* cs = NULL;
    cmpr_stream* ds = NULL;
    cmpr_compress_options co;
    cmpr_decompress_options dopt;
    cmpr_allocator alloc;
    cmpr_stream_status st = CMPR_STREAM_READY;
    size_t restored = 0;
    int guard = 0;

    alloc.allocate = test_alloc;
    alloc.deallocate = test_free;
    alloc.user_data = NULL;
    cmpr_compress_options_init(&co, format);
    co.flags |= (format == CMPR_FORMAT_ZSTD || format == CMPR_FORMAT_LZ4_FRAME) ? CMPR_FLAG_CHECKSUM : 0u;
    CHECK(cmpr_create_stream(&co, &alloc, &cs) == CMPR_OK);
    CHECK(cmpr_begin_stream(cs, n) == CMPR_OK);
    while (pos < n) {
        size_t chunk = (n - pos) < 7000 ? (n - pos) : 7000;
        size_t consumed = 0;
        size_t produced = 0;
        CHECK(cmpr_update_stream(cs, src + pos, chunk, &consumed, packed + packed_size, 1000, &produced, &st) ==
              CMPR_OK);
        pos += consumed;
        packed_size += produced;
        if (++guard > 100000) {
            break;
        }
    }
    do {
        size_t produced = 0;
        CHECK(cmpr_finish_stream(cs, packed + packed_size, 1000, &produced, &st) == CMPR_OK);
        packed_size += produced;
    } while (st != CMPR_STREAM_FINISHED && ++guard < 200000);
    /* Finished 뒤 update 는 INVALID_STATE */
    {
        size_t c = 0;
        size_t p = 0;
        cmpr_stream_status s2;
        CHECK(cmpr_update_stream(cs, src, 1, &c, packed + packed_size, 10, &p, &s2) == CMPR_ERROR_INVALID_STATE);
    }
    /* 해제 스트림 쪽 함수 호출은 거부 */
    CHECK(cmpr_begin_stream(NULL, 0) == CMPR_ERROR_INVALID_ARGUMENT);
    cmpr_destroy_stream(cs);

    cmpr_decompress_options_init(&dopt, format);
    dopt.flags |= CMPR_DFLAG_EXPECTED_SIZE;
    dopt.expected_size = n;
    CHECK(cmpr_create_decompress_stream(&dopt, NULL, &ds) == CMPR_OK);
    CHECK(cmpr_begin_stream(ds, 1) == CMPR_ERROR_INVALID_ARGUMENT); /* 해제 스트림에는 begin 이 없다 */
    pos = 0;
    guard = 0;
    for (;;) {
        size_t consumed = 0;
        size_t produced = 0;
        size_t chunk = (packed_size - pos) < 333 ? (packed_size - pos) : 333;
        size_t room = (n + 1 - restored) < 4096 ? (n + 1 - restored) : 4096;
        cmpr_status s = cmpr_update_stream(ds, packed + pos, chunk, &consumed, plain + restored, room, &produced, &st);
        CHECK(s == CMPR_OK);
        if (s != CMPR_OK) {
            break;
        }
        pos += consumed;
        restored += produced;
        if (st != CMPR_STREAM_NEED_OUTPUT && pos == packed_size) {
            break;
        }
        if (++guard > 1000000) {
            CHECK(0);
            break;
        }
    }
    {
        size_t p = 0;
        CHECK(cmpr_finish_stream(ds, NULL, 0, &p, &st) == CMPR_OK);
        CHECK(st == CMPR_STREAM_FINISHED);
    }
    CHECK(restored == n && memcmp(plain, src, n) == 0);
    /* reset 후 잘린 스트림은 TRUNCATED */
    CHECK(cmpr_reset_stream(ds) == CMPR_OK);
    if (format != CMPR_FORMAT_STORE) {
        size_t consumed = 0;
        size_t produced = 0;
        size_t p = 0;
        dopt.flags = 0;
        CHECK(cmpr_update_stream(ds, packed, packed_size / 2, &consumed, plain, n + 1, &produced, &st) == CMPR_OK);
        /* expected_size 가 있으면 SIZE 불일치로 먼저 걸릴 수 있다 — 둘 다 정상 완료가 아니어야 한다 */
        CHECK(cmpr_finish_stream(ds, NULL, 0, &p, &st) != CMPR_OK);
    }
    cmpr_destroy_stream(ds);
    cmpr_destroy_stream(NULL);
    CHECK(g_live == 0);
    free(src);
    free(packed);
    free(plain);
}

static void test_checksum_and_detect(void) {
    uint64_t v = 0;
    cmpr_format f = 0;
    CHECK(cmpr_checksum(CMPR_CHECKSUM_CRC32, "123456789", 9, &v) == CMPR_OK);
    CHECK(v == 0xCBF43926u);
    CHECK(cmpr_checksum(CMPR_CHECKSUM_CRC32C, "123456789", 9, &v) == CMPR_OK);
    CHECK(v == 0xE3069283u);
    CHECK(cmpr_checksum(CMPR_CHECKSUM_XXH64, NULL, 0, &v) == CMPR_OK);
    CHECK(v == 0xEF46DB3751D8E999ull);
    CHECK(cmpr_checksum(99u, "x", 1, &v) == CMPR_ERROR_INVALID_ARGUMENT);
    {
        const unsigned char zstd_magic[] = {0x28, 0xB5, 0x2F, 0xFD, 0x00, 0x00};
        const unsigned char gzip_magic[] = {0x1F, 0x8B, 0x08, 0x00};
        if (cmpr_is_codec_supported(CMPR_FORMAT_ZSTD)) {
            CHECK(cmpr_detect_format(zstd_magic, sizeof zstd_magic, &f) == CMPR_OK);
            CHECK(f == CMPR_FORMAT_ZSTD);
        }
        if (cmpr_is_codec_supported(CMPR_FORMAT_GZIP)) {
            CHECK(cmpr_detect_format(gzip_magic, sizeof gzip_magic, &f) == CMPR_OK);
            CHECK(f == CMPR_FORMAT_GZIP);
        }
        CHECK(cmpr_detect_format("hello", 5, &f) == CMPR_ERROR_UNSUPPORTED_FORMAT);
    }
}

int main(void) {
    uint32_t i;
    uint32_t n;
    test_version_and_errors();
    test_codecs();
    test_memory_api();
    test_invalid_arguments();
    test_profiles();
    n = cmpr_get_codec_count();
    for (i = 0; i < n; ++i) {
        cmpr_codec_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof info;
        cmpr_get_codec_info(i, &info);
        if ((info.capabilities & CMPR_CAP_STREAMING) != 0u) {
            test_stream_api(info.format);
        }
    }
    test_checksum_and_detect();
    printf("C API: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
