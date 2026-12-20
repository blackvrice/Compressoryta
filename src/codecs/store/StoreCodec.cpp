// Store — 압축하지 않고 그대로 복사한다 (헤더 없음). 압축 효과가 없는 데이터 · 비교 기준용.

#include <algorithm>
#include <cstring>
#include <format>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

namespace {

usize copyBytes(ConstByteSpan in, ByteSpan out) noexcept {
    const usize n = std::min(in.size(), out.size());
    if (n != 0) {
        std::memcpy(out.data(), in.data(), n);
    }
    return n;
}

class StoreEncoder final : public Encoder {
public:
    Status begin(const CompressionOptions&, int, std::optional<u64>) override { return {}; }

    Result<EncodeStep> process(ConstByteSpan input, ByteSpan output, EndOp op) override {
        EncodeStep s;
        s.consumed = s.produced = copyBytes(input, output);
        s.complete = op != EndOp::Continue && s.consumed == input.size();
        return s;
    }

    Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions&, int) override {
        if (output.size() < input.size()) {
            return makeError(ErrorCode::BufferTooSmall,
                             std::format("store needs {} output bytes, buffer has {}", input.size(), output.size()));
        }
        return copyBytes(input, output);
    }
};

class StoreDecoder final : public Decoder {
public:
    Status beginFrame(const DecompressionOptions&) override { return {}; }
    Result<DecodeStep> process(ConstByteSpan input, ByteSpan output) override {
        DecodeStep s;
        s.consumed = s.produced = copyBytes(input, output);
        return s;
    }
};

Result<u64> storeBound(u64 inputSize, const CompressionOptions&) { return inputSize; }
Result<ContentSize> storeContentSize(ConstByteSpan input) { return ContentSize{true, input.size()}; }
std::unique_ptr<Encoder> makeStoreEncoder(MemoryTracker&) { return std::make_unique<StoreEncoder>(); }
std::unique_ptr<Decoder> makeStoreDecoder(MemoryTracker&) { return std::make_unique<StoreDecoder>(); }

} // namespace

const CodecOps kStoreOps = {CompressionFormat::Store, storeBound,       storeContentSize, nullptr,
                            makeStoreEncoder,         makeStoreDecoder, nullptr};

} // namespace compressoryta::detail
