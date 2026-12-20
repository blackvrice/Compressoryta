// LZ4 Block · LZ4 Frame — 내장 lz4 1.11.x.
//
// 수준 (Block · Frame 같은 규칙, lz4frame 과 같다):
//   음수      fast 모드, acceleration = 1 - level   (빠르고 압축률 낮음)
//   0, 1      fast 모드, acceleration 1
//   2 .. 12   LZ4 HC (2..9 HC, 10..12 optimal parser) — 같은 LZ4 형식이라 해제 속도는 같다
//
// LZ4 Block 은 크기 · 끝 표시가 없는 원시 블록이다: 해제 쪽이 압축 크기 (입력 전체) 와 원본 크기 (또는 충분한 버퍼) 를
// 알아야 한다. 스트리밍은 LZ4 Frame 을 쓴다.
// LZ4 Frame 기본 설정: 64 KiB 블록, linked blocks, 원본 크기 기록 (storeContentSize), content checksum 선택.

#include <algorithm>
#include <climits>
#include <cstring>
#include <format>

#include <lz4.h>
#include <lz4hc.h>
#define LZ4F_STATIC_LINKING_ONLY
#include <lz4frame.h>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

namespace {

int accelerationFor(int level) noexcept { return level < 0 ? 1 - level : 1; }

// ---------------------------------------------------------------------------------------------
// LZ4 Block
// ---------------------------------------------------------------------------------------------
class Lz4BlockEncoder final : public Encoder {
public:
    explicit Lz4BlockEncoder(MemoryTracker& t) noexcept : tracker_(t) {}
    ~Lz4BlockEncoder() override {
        tracker_.deallocate(fastState_);
        tracker_.deallocate(hcState_);
    }

    Status begin(const CompressionOptions&, int, std::optional<u64>) override {
        return makeError(ErrorCode::UnsupportedOperation, "LZ4 Block has no streaming mode (use LZ4 Frame)");
    }
    Result<EncodeStep> process(ConstByteSpan, ByteSpan, EndOp) override {
        return makeError(ErrorCode::UnsupportedOperation, "LZ4 Block has no streaming mode (use LZ4 Frame)");
    }

    Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions&,
                                  int level) override {
        if (input.size() > LZ4_MAX_INPUT_SIZE) {
            return makeError(ErrorCode::LimitExceeded,
                             std::format("LZ4 Block input is limited to {} bytes", LZ4_MAX_INPUT_SIZE));
        }
        const int srcSize = static_cast<int>(input.size());
        const int dstCap = static_cast<int>(std::min<usize>(output.size(), INT_MAX));
        // 빈 span 의 data() 는 nullptr 일 수 있다 — LZ4 의 포인터 산술 (UB) 을 피해 크기 0 의 유효한 주소를 넘긴다.
        static const char kEmptyIn = 0;
        char dummyOut = 0;
        const char* src = input.empty() ? &kEmptyIn : reinterpret_cast<const char*>(input.data());
        char* dst = output.empty() ? &dummyOut : reinterpret_cast<char*>(output.data());
        int r = 0;
        if (level >= LZ4HC_CLEVEL_MIN) {
            if (hcState_ == nullptr && (hcState_ = tracker_.allocate(static_cast<usize>(LZ4_sizeofStateHC()))) == nullptr) {
                return std::unexpected(memoryError(tracker_, "LZ4 HC state"));
            }
            r = LZ4_compress_HC_extStateHC(hcState_, src, dst, srcSize, dstCap, level);
        } else {
            if (fastState_ == nullptr && (fastState_ = tracker_.allocate(static_cast<usize>(LZ4_sizeofState()))) == nullptr) {
                return std::unexpected(memoryError(tracker_, "LZ4 state"));
            }
            r = LZ4_compress_fast_extState(fastState_, src, dst, srcSize, dstCap, accelerationFor(level));
        }
        if (r <= 0) {
            return makeError(ErrorCode::BufferTooSmall,
                             std::format("LZ4 Block output does not fit into {} bytes (bound {})", output.size(),
                                         LZ4_compressBound(srcSize)));
        }
        return static_cast<usize>(r);
    }

private:
    MemoryTracker& tracker_;
    void* fastState_ = nullptr;
    void* hcState_ = nullptr;
};

Result<u64> lz4BlockBound(u64 inputSize, const CompressionOptions&) {
    if (inputSize > LZ4_MAX_INPUT_SIZE) {
        return makeError(ErrorCode::LimitExceeded,
                         std::format("LZ4 Block input is limited to {} bytes", LZ4_MAX_INPUT_SIZE));
    }
    return static_cast<u64>(LZ4_compressBound(static_cast<int>(inputSize)));
}

Result<ContentSize> lz4BlockContentSize(ConstByteSpan) { return ContentSize{false, 0}; }

Result<usize> lz4DecodeBlock(ConstByteSpan input, ByteSpan output, MemoryTracker&) {
    if (input.size() > static_cast<usize>(INT_MAX)) {
        return makeError(ErrorCode::LimitExceeded, "LZ4 Block input larger than 2 GiB");
    }
    const int cap = static_cast<int>(std::min<usize>(output.size(), INT_MAX));
    // 빈 span 의 data() 는 nullptr 일 수 있다. LZ4 는 dst 로 포인터 산술을 하므로 (UB) 크기 0 의 유효한 주소를 넘긴다.
    char dummyIn = 0;
    char dummyOut = 0;
    const char* src = input.empty() ? &dummyIn : reinterpret_cast<const char*>(input.data());
    char* dst = output.empty() ? &dummyOut : reinterpret_cast<char*>(output.data());
    const int r = LZ4_decompress_safe(src, dst, static_cast<int>(input.size()), cap);
    if (r < 0) {
        return makeError(ErrorCode::CorruptedData,
                         std::format("LZ4 Block is malformed, truncated, or larger than the {}-byte output",
                                     output.size()));
    }
    return static_cast<usize>(r);
}

std::unique_ptr<Encoder> makeLz4BlockEncoder(MemoryTracker& t) { return std::make_unique<Lz4BlockEncoder>(t); }

// ---------------------------------------------------------------------------------------------
// LZ4 Frame
// ---------------------------------------------------------------------------------------------
void* lz4fAlloc(void* opaque, size_t size) { return static_cast<MemoryTracker*>(opaque)->allocate(size); }
void* lz4fCalloc(void* opaque, size_t size) { return static_cast<MemoryTracker*>(opaque)->allocateZeroed(size); }
void lz4fFree(void* opaque, void* p) { static_cast<MemoryTracker*>(opaque)->deallocate(p); }
LZ4F_CustomMem customMem(MemoryTracker& t) { return LZ4F_CustomMem{lz4fAlloc, lz4fCalloc, lz4fFree, &t}; }

Error lz4fError(size_t code, std::string_view what, const MemoryTracker& tracker, bool decompressing) {
    const LZ4F_errorCodes e = LZ4F_getErrorCode(code);
    const std::string msg = std::format("{}: {}", what, LZ4F_getErrorName(code));
    switch (e) {
    case LZ4F_ERROR_allocation_failed: return memoryError(tracker, msg);
    case LZ4F_ERROR_dstCapacity_tooSmall: return Error{ErrorCode::BufferTooSmall, msg};
    case LZ4F_ERROR_contentChecksum_invalid:
    case LZ4F_ERROR_blockChecksum_invalid:
    case LZ4F_ERROR_headerChecksum_invalid: return Error{ErrorCode::ChecksumMismatch, msg};
    case LZ4F_ERROR_parameter_invalid:
    case LZ4F_ERROR_compressionLevel_invalid:
    case LZ4F_ERROR_parameter_null: return Error{ErrorCode::InvalidArgument, msg};
    case LZ4F_ERROR_frameSize_wrong:
        return decompressing ? Error{ErrorCode::CorruptedData, msg}
                             : Error{ErrorCode::InvalidArgument, msg + " (pledged size does not match input)"};
    default: return Error{decompressing ? ErrorCode::CorruptedData : ErrorCode::InternalError, msg};
    }
}

LZ4F_preferences_t makePrefs(const CompressionOptions& options, int level, u64 contentSize) {
    LZ4F_preferences_t p;
    std::memset(&p, 0, sizeof(p));
    p.frameInfo.blockSizeID = LZ4F_max64KB;
    p.frameInfo.blockMode = LZ4F_blockLinked;
    p.frameInfo.contentChecksumFlag = options.includeChecksum ? LZ4F_contentChecksumEnabled : LZ4F_noContentChecksum;
    p.frameInfo.contentSize = options.storeContentSize ? contentSize : 0;
    p.compressionLevel = level;
    return p;
}

class Lz4FrameEncoder final : public Encoder {
public:
    explicit Lz4FrameEncoder(MemoryTracker& t) noexcept : tracker_(t) {}
    ~Lz4FrameEncoder() override {
        LZ4F_freeCompressionContext(cctx_);
        tracker_.deallocate(staging_);
    }

    Status begin(const CompressionOptions& options, int level, std::optional<u64> pledged) override {
        if (auto s = ensureContext(); !s) {
            return s;
        }
        prefs_ = makePrefs(options, level, pledged.value_or(0));
        const usize needed = LZ4F_compressBound(kChunk, &prefs_);
        if (needed > stagingCap_) {
            tracker_.deallocate(staging_);
            staging_ = nullptr;
            stagingCap_ = 0;
            staging_ = static_cast<std::byte*>(tracker_.allocate(needed));
            if (staging_ == nullptr) {
                return std::unexpected(memoryError(tracker_, "LZ4 Frame staging buffer"));
            }
            stagingCap_ = needed;
        }
        pendPos_ = pendLen_ = 0;
        headerDone_ = false;
        ended_ = false;
        return {};
    }

    Result<EncodeStep> process(ConstByteSpan input, ByteSpan output, EndOp op) override {
        EncodeStep s;
        const auto drain = [&]() {
            const usize n = std::min(pendLen_ - pendPos_, output.size() - s.produced);
            if (n != 0) {
                std::memcpy(output.data() + s.produced, staging_ + pendPos_, n);
            }
            pendPos_ += n;
            s.produced += n;
            return pendPos_ == pendLen_;
        };
        const auto stage = [&](size_t r, std::string_view what) -> Status {
            if (LZ4F_isError(r)) {
                return std::unexpected(lz4fError(r, what, tracker_, false));
            }
            pendPos_ = 0;
            pendLen_ = r;
            return {};
        };
        if (!drain()) {
            return s;
        }
        if (ended_) {
            s.complete = op == EndOp::End;
            return s;
        }
        if (!headerDone_) {
            if (auto st = stage(LZ4F_compressBegin(cctx_, staging_, stagingCap_, &prefs_), "LZ4 frame header"); !st) {
                return std::unexpected(st.error());
            }
            headerDone_ = true;
            if (!drain()) {
                return s;
            }
        }
        while (s.consumed < input.size()) {
            const usize chunk = std::min(kChunk, input.size() - s.consumed);
            if (auto st = stage(LZ4F_compressUpdate(cctx_, staging_, stagingCap_, input.data() + s.consumed, chunk,
                                                    nullptr),
                                "LZ4 frame compression");
                !st) {
                return std::unexpected(st.error());
            }
            s.consumed += chunk;
            if (!drain()) {
                return s;
            }
        }
        if (op == EndOp::Flush) {
            if (auto st = stage(LZ4F_flush(cctx_, staging_, stagingCap_, nullptr), "LZ4 frame flush"); !st) {
                return std::unexpected(st.error());
            }
            s.complete = drain();
        } else if (op == EndOp::End) {
            if (auto st = stage(LZ4F_compressEnd(cctx_, staging_, stagingCap_, nullptr), "LZ4 frame end"); !st) {
                return std::unexpected(st.error());
            }
            ended_ = true;
            s.complete = drain();
        }
        return s;
    }

    Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions& options,
                                  int level) override {
        if (auto s = ensureContext(); !s) {
            return std::unexpected(s.error());
        }
        const LZ4F_preferences_t prefs = makePrefs(options, level, input.size());
        const size_t r = LZ4F_compressFrame_usingCDict(cctx_, output.data(), output.size(), input.data(),
                                                       input.size(), nullptr, &prefs);
        if (LZ4F_isError(r)) {
            return std::unexpected(lz4fError(r, "LZ4 frame compression", tracker_, false));
        }
        return r;
    }

private:
    static constexpr usize kChunk = 64 * 1024;

    Status ensureContext() {
        if (cctx_ == nullptr) {
            cctx_ = LZ4F_createCompressionContext_advanced(customMem(tracker_), LZ4F_VERSION);
            if (cctx_ == nullptr) {
                return std::unexpected(memoryError(tracker_, "LZ4 frame compression context"));
            }
        }
        return {};
    }

    MemoryTracker& tracker_;
    LZ4F_cctx* cctx_ = nullptr;
    LZ4F_preferences_t prefs_{};
    std::byte* staging_ = nullptr;
    usize stagingCap_ = 0;
    usize pendPos_ = 0;
    usize pendLen_ = 0;
    bool headerDone_ = false;
    bool ended_ = false;
};

class Lz4FrameDecoder final : public Decoder {
public:
    explicit Lz4FrameDecoder(MemoryTracker& t) noexcept : tracker_(t) {}
    ~Lz4FrameDecoder() override { LZ4F_freeDecompressionContext(dctx_); }

    Status beginFrame(const DecompressionOptions&) override {
        if (dctx_ == nullptr) {
            dctx_ = LZ4F_createDecompressionContext_advanced(customMem(tracker_), LZ4F_VERSION);
            if (dctx_ == nullptr) {
                return std::unexpected(memoryError(tracker_, "LZ4 frame decompression context"));
            }
        } else {
            LZ4F_resetDecompressionContext(dctx_);
        }
        return {};
    }

    Result<DecodeStep> process(ConstByteSpan input, ByteSpan output) override {
        size_t srcSize = input.size();
        size_t dstSize = output.size();
        const size_t r = LZ4F_decompress(dctx_, output.empty() ? nullptr : output.data(), &dstSize,
                                         input.empty() ? nullptr : input.data(), &srcSize, nullptr);
        if (LZ4F_isError(r)) {
            return std::unexpected(lz4fError(r, "LZ4 frame decompression", tracker_, true));
        }
        return DecodeStep{srcSize, dstSize, r == 0};
    }

private:
    MemoryTracker& tracker_;
    LZ4F_dctx* dctx_ = nullptr;
};

Result<u64> lz4FrameBound(u64 inputSize, const CompressionOptions& options) {
    if (!fitsUsize(inputSize)) {
        return makeError(ErrorCode::LimitExceeded, "input too large for this platform");
    }
    CompressionOptions worst = options;
    worst.includeChecksum = true;
    const LZ4F_preferences_t prefs = makePrefs(worst, 0, inputSize);
    return static_cast<u64>(LZ4F_compressFrameBound(static_cast<size_t>(inputSize), &prefs));
}

// 프레임 헤더를 직접 읽는다 (할당 없음): magic(4) FLG BD [contentSize 8] [dictID 4] HC
Result<ContentSize> lz4FrameContentSize(ConstByteSpan input) {
    if (input.size() < 4) {
        return makeError(ErrorCode::TruncatedInput, "LZ4 frame header is truncated");
    }
    const auto b = [&](usize i) { return static_cast<u8>(input[i]); };
    const u32 magic = static_cast<u32>(b(0)) | (static_cast<u32>(b(1)) << 8) | (static_cast<u32>(b(2)) << 16) |
                      (static_cast<u32>(b(3)) << 24);
    if ((magic & 0xFFFFFFF0u) == 0x184D2A50u) {
        return ContentSize{false, 0}; // skippable frame
    }
    if (magic != 0x184D2204u) {
        return makeError(ErrorCode::CorruptedData, "not an LZ4 frame (bad magic number)");
    }
    if (input.size() < 7) {
        return makeError(ErrorCode::TruncatedInput, "LZ4 frame header is truncated");
    }
    const u8 flg = b(4);
    if ((flg >> 6) != 1) {
        return makeError(ErrorCode::CorruptedData, "unsupported LZ4 frame version");
    }
    if ((flg & 0x08) == 0) {
        return ContentSize{false, 0};
    }
    if (input.size() < 6 + 8) {
        return makeError(ErrorCode::TruncatedInput, "LZ4 frame header is truncated");
    }
    u64 size = 0;
    for (int i = 7; i >= 0; --i) {
        size = (size << 8) | b(6 + static_cast<usize>(i));
    }
    return ContentSize{true, size};
}

FrameStart lz4FrameStart(ConstByteSpan input) {
    const u8 frameMagic[4] = {0x04, 0x22, 0x4D, 0x18};
    const u8 skipMagic[3] = {0x2A, 0x4D, 0x18};
    const usize n = std::min<usize>(input.size(), 4);
    bool framePrefix = true;
    bool skipPrefix = true;
    for (usize i = 0; i < n; ++i) {
        const u8 v = static_cast<u8>(input[i]);
        if (v != frameMagic[i]) {
            framePrefix = false;
        }
        if (i == 0 ? (v & 0xF0) != 0x50 : v != skipMagic[i - 1]) {
            skipPrefix = false;
        }
    }
    if (!framePrefix && !skipPrefix) {
        return FrameStart::No;
    }
    return n < 4 ? FrameStart::NeedMore : FrameStart::Yes;
}

std::unique_ptr<Encoder> makeLz4FrameEncoder(MemoryTracker& t) { return std::make_unique<Lz4FrameEncoder>(t); }
std::unique_ptr<Decoder> makeLz4FrameDecoder(MemoryTracker& t) { return std::make_unique<Lz4FrameDecoder>(t); }

} // namespace

const CodecOps kLz4BlockOps = {CompressionFormat::Lz4Block, lz4BlockBound, lz4BlockContentSize, nullptr,
                               makeLz4BlockEncoder,         nullptr,       lz4DecodeBlock};
const CodecOps kLz4FrameOps = {CompressionFormat::Lz4Frame, lz4FrameBound,       lz4FrameContentSize, lz4FrameStart,
                               makeLz4FrameEncoder,         makeLz4FrameDecoder, nullptr};

std::string_view lz4LibraryVersion() noexcept { return LZ4_versionString(); }

} // namespace compressoryta::detail
