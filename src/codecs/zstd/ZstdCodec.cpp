// Zstandard (RFC 8878) — 내장 zstd 1.6.x. 압축 · 해제 · 스트리밍.
//
// - 모든 작업 메모리는 ZSTD_customMem 으로 MemoryTracker 를 거친다 (maxMemoryUsage).
// - 해제 창 크기는 ZSTD_d_windowLogMax 로 limits.maxWindowSize 에 묶는다.
// - codec 내부 멀티스레드 (ZSTD_MULTITHREAD) 는 쓰지 않는다 (병렬 처리는 0.3.0 계획 — SDK 가 관리한다).

#include <bit>
#include <format>

#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
#include <zstd_errors.h>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

namespace {

void* zstdAlloc(void* opaque, size_t size) { return static_cast<MemoryTracker*>(opaque)->allocate(size); }
void zstdFree(void* opaque, void* p) { static_cast<MemoryTracker*>(opaque)->deallocate(p); }

ZSTD_customMem customMem(MemoryTracker& t) { return ZSTD_customMem{zstdAlloc, zstdFree, &t}; }

Error zstdError(size_t code, std::string_view what, const MemoryTracker& tracker, bool decompressing) {
    const ZSTD_ErrorCode e = ZSTD_getErrorCode(code);
    const std::string msg = std::format("{}: {}", what, ZSTD_getErrorName(code));
    switch (e) {
    case ZSTD_error_memory_allocation: return memoryError(tracker, msg);
    // 해제는 DecodeDriver 가 출력 공간을 관리한다 — 그런데도 zstd 가 출력 부족을 말하면 프레임이 선언과 다르다 (손상)
    case ZSTD_error_dstSize_tooSmall:
        return decompressing ? Error{ErrorCode::CorruptedData, msg + " (frame content exceeds its declared size)"}
                             : Error{ErrorCode::BufferTooSmall, msg};
    case ZSTD_error_checksum_wrong: return Error{ErrorCode::ChecksumMismatch, msg};
    case ZSTD_error_frameParameter_windowTooLarge:
        return Error{ErrorCode::LimitExceeded, msg + " (frame window exceeds limits.maxWindowSize)"};
    case ZSTD_error_dictionary_wrong:
        return Error{ErrorCode::UnsupportedOperation,
                     msg + " (frame needs a dictionary; dictionary compression is planned for 0.2.0)"};
    case ZSTD_error_parameter_unsupported:
    case ZSTD_error_parameter_outOfBound:
    case ZSTD_error_parameter_combination_unsupported: return Error{ErrorCode::InvalidArgument, msg};
    case ZSTD_error_srcSize_wrong:
        return decompressing ? Error{ErrorCode::CorruptedData, msg}
                             : Error{ErrorCode::InvalidArgument, msg + " (pledged size does not match input)"};
    default: return Error{decompressing ? ErrorCode::CorruptedData : ErrorCode::InternalError, msg};
    }
}

int windowLogFor(u64 maxWindow) noexcept {
    if (maxWindow >= (u64{1} << ZSTD_WINDOWLOG_MAX)) {
        return ZSTD_WINDOWLOG_MAX;
    }
    if (maxWindow < (u64{1} << ZSTD_WINDOWLOG_MIN)) {
        return ZSTD_WINDOWLOG_MIN;
    }
    return static_cast<int>(std::bit_width(maxWindow)) - 1;
}

class ZstdEncoder final : public Encoder {
public:
    explicit ZstdEncoder(MemoryTracker& t) noexcept : tracker_(t) {}
    ~ZstdEncoder() override { ZSTD_freeCCtx(cctx_); }

    Status begin(const CompressionOptions& options, int level, std::optional<u64> pledged) override {
        if (auto s = configure(options, level); !s) {
            return s;
        }
        if (pledged) {
            const size_t r = ZSTD_CCtx_setPledgedSrcSize(cctx_, *pledged);
            if (ZSTD_isError(r)) {
                return std::unexpected(zstdError(r, "zstd pledged size", tracker_, false));
            }
        }
        return {};
    }

    Result<EncodeStep> process(ConstByteSpan input, ByteSpan output, EndOp op) override {
        ZSTD_inBuffer in{input.data(), input.size(), 0};
        ZSTD_outBuffer out{output.data(), output.size(), 0};
        const ZSTD_EndDirective d = op == EndOp::Continue ? ZSTD_e_continue
                                    : op == EndOp::Flush  ? ZSTD_e_flush
                                                          : ZSTD_e_end;
        const size_t r = ZSTD_compressStream2(cctx_, &out, &in, d);
        if (ZSTD_isError(r)) {
            return std::unexpected(zstdError(r, "zstd compression", tracker_, false));
        }
        EncodeStep s;
        s.consumed = in.pos;
        s.produced = out.pos;
        s.complete = op != EndOp::Continue && r == 0 && in.pos == in.size;
        return s;
    }

    Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions& options,
                                  int level) override {
        if (auto s = configure(options, level); !s) {
            return std::unexpected(s.error());
        }
        const size_t r = ZSTD_compress2(cctx_, output.data(), output.size(), input.data(), input.size());
        if (ZSTD_isError(r)) {
            return std::unexpected(zstdError(r, "zstd compression", tracker_, false));
        }
        return r;
    }

private:
    Status configure(const CompressionOptions& options, int level) {
        if (cctx_ == nullptr) {
            cctx_ = ZSTD_createCCtx_advanced(customMem(tracker_));
            if (cctx_ == nullptr) {
                return std::unexpected(memoryError(tracker_, "zstd compression context"));
            }
        }
        size_t r = ZSTD_CCtx_reset(cctx_, ZSTD_reset_session_and_parameters);
        if (!ZSTD_isError(r)) {
            r = ZSTD_CCtx_setParameter(cctx_, ZSTD_c_compressionLevel, level);
        }
        if (!ZSTD_isError(r)) {
            r = ZSTD_CCtx_setParameter(cctx_, ZSTD_c_checksumFlag, options.includeChecksum ? 1 : 0);
        }
        if (!ZSTD_isError(r)) {
            r = ZSTD_CCtx_setParameter(cctx_, ZSTD_c_contentSizeFlag, options.storeContentSize ? 1 : 0);
        }
        if (ZSTD_isError(r)) {
            return std::unexpected(zstdError(r, "zstd parameters", tracker_, false));
        }
        return {};
    }

    MemoryTracker& tracker_;
    ZSTD_CCtx* cctx_ = nullptr;
};

class ZstdDecoder final : public Decoder {
public:
    explicit ZstdDecoder(MemoryTracker& t) noexcept : tracker_(t) {}
    ~ZstdDecoder() override { ZSTD_freeDCtx(dctx_); }

    Status beginFrame(const DecompressionOptions& options) override {
        if (dctx_ == nullptr) {
            dctx_ = ZSTD_createDCtx_advanced(customMem(tracker_));
            if (dctx_ == nullptr) {
                return std::unexpected(memoryError(tracker_, "zstd decompression context"));
            }
        }
        size_t r = ZSTD_DCtx_reset(dctx_, ZSTD_reset_session_and_parameters);
        if (!ZSTD_isError(r)) {
            r = ZSTD_DCtx_setParameter(dctx_, ZSTD_d_windowLogMax, windowLogFor(options.limits.maxWindowSize));
        }
        if (ZSTD_isError(r)) {
            return std::unexpected(zstdError(r, "zstd parameters", tracker_, true));
        }
        return {};
    }

    Result<DecodeStep> process(ConstByteSpan input, ByteSpan output) override {
        ZSTD_inBuffer in{input.data(), input.size(), 0};
        ZSTD_outBuffer out{output.data(), output.size(), 0};
        const size_t r = ZSTD_decompressStream(dctx_, &out, &in);
        if (ZSTD_isError(r)) {
            return std::unexpected(zstdError(r, "zstd decompression", tracker_, true));
        }
        return DecodeStep{in.pos, out.pos, r == 0};
    }

private:
    MemoryTracker& tracker_;
    ZSTD_DCtx* dctx_ = nullptr;
};

Result<u64> zstdBound(u64 inputSize, const CompressionOptions&) {
    if (!fitsUsize(inputSize)) {
        return makeError(ErrorCode::LimitExceeded, "input too large for this platform");
    }
    const size_t b = ZSTD_compressBound(static_cast<size_t>(inputSize));
    if (ZSTD_isError(b)) {
        return makeError(ErrorCode::LimitExceeded, "input exceeds the zstd single-pass maximum input size");
    }
    return b;
}

Result<ContentSize> zstdContentSize(ConstByteSpan input) {
    ZSTD_FrameHeader h{};
    const size_t r = ZSTD_getFrameHeader(&h, input.data(), input.size());
    if (ZSTD_isError(r)) {
        return makeError(ErrorCode::CorruptedData, std::format("zstd frame header: {}", ZSTD_getErrorName(r)));
    }
    if (r > 0) {
        return makeError(ErrorCode::TruncatedInput,
                         std::format("zstd frame header needs {} bytes, input has {}", r, input.size()));
    }
    if (h.frameType == ZSTD_skippableFrame || h.frameContentSize == ZSTD_CONTENTSIZE_UNKNOWN) {
        return ContentSize{false, 0};
    }
    return ContentSize{true, h.frameContentSize};
}

FrameStart zstdFrameStart(ConstByteSpan input) {
    const u8 zstdMagic[4] = {0x28, 0xB5, 0x2F, 0xFD};
    const u8 skipMagic[3] = {0x2A, 0x4D, 0x18}; // 0x184D2A5? (리틀 엔디언: 5?, 2A, 4D, 18)
    const usize n = input.size() < 4 ? input.size() : 4;
    bool zstdPrefix = true;
    bool skipPrefix = true;
    for (usize i = 0; i < n; ++i) {
        const u8 b = static_cast<u8>(input[i]);
        if (b != zstdMagic[i]) {
            zstdPrefix = false;
        }
        if (i == 0 ? (b & 0xF0) != 0x50 : b != skipMagic[i - 1]) {
            skipPrefix = false;
        }
    }
    if (!zstdPrefix && !skipPrefix) {
        return FrameStart::No;
    }
    return n < 4 ? FrameStart::NeedMore : FrameStart::Yes;
}

std::unique_ptr<Encoder> makeZstdEncoder(MemoryTracker& t) { return std::make_unique<ZstdEncoder>(t); }
std::unique_ptr<Decoder> makeZstdDecoder(MemoryTracker& t) { return std::make_unique<ZstdDecoder>(t); }

} // namespace

const CodecOps kZstdOps = {CompressionFormat::Zstd, zstdBound,       zstdContentSize, zstdFrameStart,
                           makeZstdEncoder,         makeZstdDecoder, nullptr};

std::string_view zstdLibraryVersion() noexcept { return ZSTD_versionString(); }
int zstdMinLevel() noexcept { return ZSTD_minCLevel(); }
int zstdMaxLevel() noexcept { return ZSTD_maxCLevel(); }

} // namespace compressoryta::detail
