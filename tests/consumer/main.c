/* 설치 패키지 소비자 (C11): C ABI 만 사용 */
#include <compressoryta/c_api/compressoryta.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    char text[4096];
    size_t i;
    uint32_t k;
    int failures = 0;
    for (i = 0; i < sizeof text; ++i) {
        text[i] = "abcabcabd consumer "[i % 19];
    }
    if (cmpr_get_abi_version() != CMPR_C_ABI_VERSION) {
        fprintf(stderr, "C ABI mismatch\n");
        return 1;
    }
    for (k = 0; k < cmpr_get_codec_count(); ++k) {
        cmpr_codec_info info;
        cmpr_compress_options co;
        cmpr_decompress_options dopt;
        void* packed = NULL;
        void* plain = NULL;
        size_t packed_size = 0;
        size_t plain_size = 0;
        memset(&info, 0, sizeof info);
        info.struct_size = (uint32_t)sizeof info;
        cmpr_get_codec_info(k, &info);
        cmpr_compress_options_init(&co, info.format);
        cmpr_decompress_options_init(&dopt, info.format);
        dopt.flags |= CMPR_DFLAG_EXPECTED_SIZE;
        dopt.expected_size = sizeof text;
        if (cmpr_compress_alloc(NULL, &co, text, sizeof text, &packed, &packed_size) != CMPR_OK ||
            cmpr_decompress_alloc(NULL, &dopt, packed, packed_size, &plain, &plain_size) != CMPR_OK ||
            plain_size != sizeof text || memcmp(plain, text, plain_size) != 0) {
            fprintf(stderr, "%s failed: %s\n", info.name, cmpr_get_last_error_detail());
            ++failures;
        } else {
            printf("%-10s %zu -> %zu\n", info.name, sizeof text, packed_size);
        }
        cmpr_free_buffer(packed);
        cmpr_free_buffer(plain);
    }
    printf("Compressoryta %s C consumer: %d failure(s)\n", cmpr_get_version_string(), failures);
    return failures == 0 ? 0 : 1;
}
