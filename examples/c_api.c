/* C ABI 예제: 버전 확인, codec 목록, 라이브러리가 할당한 버퍼로 압축 · 해제. */
#include <compressoryta/c_api/compressoryta.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const char message[] = "Hello from C! Hello from C! Hello from C! Hello from C! Hello from C!";
    cmpr_compress_options co;
    cmpr_decompress_options dopt;
    void* packed = NULL;
    size_t packed_size = 0;
    void* plain = NULL;
    size_t plain_size = 0;
    cmpr_status s;
    uint32_t i;
    cmpr_format format = cmpr_is_codec_supported(CMPR_FORMAT_ZSTD) ? CMPR_FORMAT_ZSTD : CMPR_FORMAT_STORE;

    if (cmpr_get_abi_version() != CMPR_C_ABI_VERSION) {
        fprintf(stderr, "ABI mismatch: header %u, library %u\n", CMPR_C_ABI_VERSION, cmpr_get_abi_version());
        return 1;
    }
    printf("Compressoryta %s, codecs:", cmpr_get_version_string());
    for (i = 0; i < cmpr_get_codec_count(); ++i) {
        cmpr_codec_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof info;
        if (cmpr_get_codec_info(i, &info) == CMPR_OK) {
            printf(" %s", info.name);
        }
    }
    printf("\n");

    cmpr_compress_options_init(&co, format);
    s = cmpr_compress_alloc(NULL, &co, message, sizeof message, &packed, &packed_size);
    if (s != CMPR_OK) {
        fprintf(stderr, "compress: %s (%s)\n", cmpr_get_error_message(s), cmpr_get_last_error_detail());
        return 1;
    }
    cmpr_decompress_options_init(&dopt, format);
    s = cmpr_decompress_alloc(NULL, &dopt, packed, packed_size, &plain, &plain_size);
    if (s != CMPR_OK) {
        fprintf(stderr, "decompress: %s (%s)\n", cmpr_get_error_message(s), cmpr_get_last_error_detail());
        cmpr_free_buffer(packed);
        return 1;
    }
    printf("%zu -> %zu -> %zu bytes: %s\n", sizeof message, packed_size, plain_size,
           (plain_size == sizeof message && memcmp(plain, message, plain_size) == 0) ? "identical" : "MISMATCH");
    cmpr_free_buffer(packed); /* 라이브러리가 할당한 버퍼는 cmpr_free_buffer 로 */
    cmpr_free_buffer(plain);
    return 0;
}
