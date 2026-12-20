// 메모리 압축 편의 함수 — 호출마다 임시 Context.

#include <compressoryta/core/Compress.hpp>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

Result<u64> compressBound(CompressionFormat format, u64 inputSize, const CompressionOptions& options) {
    return detail::guarded([&]() -> Result<u64> {
        auto ops = detail::requireCodec(format);
        if (!ops) {
            return std::unexpected(ops.error());
        }
        CompressionOptions o = options;
        o.format = format;
        return (*ops)->bound(inputSize, o);
    });
}

Result<CompressionResult> compress(ConstByteSpan input, ByteSpan output, const CompressionOptions& options) {
    CompressionContext ctx;
    return ctx.compress(input, output, options);
}

Result<std::vector<std::byte>> compress(ConstByteSpan input, const CompressionOptions& options,
                                        CompressionResult* info) {
    CompressionContext ctx;
    return ctx.compress(input, options, info);
}

Result<DecompressionResult> decompress(ConstByteSpan input, ByteSpan output, const DecompressionOptions& options) {
    CompressionContext ctx;
    return ctx.decompress(input, output, options);
}

Result<std::vector<std::byte>> decompress(ConstByteSpan input, const DecompressionOptions& options,
                                          DecompressionResult* info) {
    CompressionContext ctx;
    return ctx.decompress(input, options, info);
}

Result<ContentSize> getContentSize(CompressionFormat format, ConstByteSpan input) {
    return detail::guarded([&]() -> Result<ContentSize> {
        auto ops = detail::requireCodec(format);
        if (!ops) {
            return std::unexpected(ops.error());
        }
        return (*ops)->contentSize(input);
    });
}

} // namespace compressoryta
