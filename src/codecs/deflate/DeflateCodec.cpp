// DEFLATE 계열 — 내장 zlib 1.4 (Z_PREFIX). 세 형식을 구분한다:
//   Raw DEFLATE (RFC 1951)  windowBits -15   헤더 · 체크섬 없음
//   zlib        (RFC 1950)  windowBits  15   2 바이트 헤더 + Adler-32
//   gzip        (RFC 1952)  windowBits  31   10 바이트 헤더 + CRC32 + ISIZE. 이어 붙은 member 지원 (해제)
// gzip 헤더는 결정적으로 쓴다 (MTIME 0, 파일 이름 없음, OS 255) — 같은 입력 · 수준이면 같은 출력.
// 해제는 자동 감지 (windowBits 47) 를 쓰지 않는다: 요청한 형식만 받는다.
// zlib preset dictionary (FDICT) 스트림은 0.1.0 에서 UnsupportedOperation.

#include <algorithm>
#include <climits>
#include <cstring>
#include <format>

#include <zlib.h>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

namespace {

enum class Wrapper { Raw, Zlib, Gzip };

int windowBitsFor(Wrapper w) noexcept {
    switch (w) {
    case Wrapper::Raw: return -15;
    case Wrapper::Zlib: return 15;
    case Wrapper::Gzip: return 31;
    }
    return 15;
}

std::string_view wrapperName(Wrapper w) noexcept {
    switch (w) {
    case Wrapper::Raw: return "raw deflate";
    case Wrapper::Zlib: return "zlib";
    case Wrapper::Gzip: return "gzip";
    }
    return "deflate";
}

voidpf zAlloc(voidpf opaque, uInt items, uInt size) {
    const u64 total = static_cast<u64>(items) * size;
    if (!fitsUsize(total)) {
        return Z_NULL;
    }
    return static_cast<MemoryTracker*>(opaque)->allocate(static_cast<usize>(total));
}
void zFree(voidpf opaque, voidpf p) { static_cast<MemoryTracker*>(opaque)->deallocate(p); }

// zlib 의 avail_in/avail_out 은 uInt (32 비트) — 큰 span 은 나눠서 넘긴다
constexpr usize kMaxChunk = static_cast<usize>(UINT_MAX) & ~static_cast<usize>(0xFFFF);

uInt clampChunk(usize n) noexcept { return static_cast<uInt>(std::min(n, kMaxChunk)); }

class DeflateEncoder final : public Encoder {
public:
    DeflateEncoder(MemoryTracker& t, Wrapper w) noexcept : tracker_(t), wrapper_(w) {}
    ~DeflateEncoder() override {
        if (initialized_) {
            deflateEnd(&zs_);
        }
    }

    Status begin(const CompressionOptions&, int level, std::optional<u64>) override {
        if (auto s = prepare(level); !s) {
            return s;
        }
        lastWasFlush_ = false;
        ended_ = false;
        return {};
    }

    Result<EncodeStep> process(ConstByteSpan input, ByteSpan output, EndOp op) override {
        EncodeStep s;
        if (ended_) {
            s.complete = op == EndOp::End;
            return s;
        }
        // 직전 flush 가 끝났고 새 입력이 없으면 zlib 은 Z_BUF_ERROR (진행 없음) — 여기서 완료로 답한다
        if (op == EndOp::Flush && input.empty() && lastWasFlush_) {
            s.complete = true;
            return s;
        }
        for (;;) {
            const usize inLeft = input.size() - s.consumed;
            const usize outLeft = output.size() - s.produced;
            const bool lastChunk = inLeft <= kMaxChunk;
            int flush = Z_NO_FLUSH;
            if (lastChunk) {
                flush = op == EndOp::Flush ? Z_SYNC_FLUSH : op == EndOp::End ? Z_FINISH : Z_NO_FLUSH;
            }
            zs_.next_in = reinterpret_cast<z_const Bytef*>(const_cast<std::byte*>(input.data() + s.consumed));
            zs_.avail_in = clampChunk(inLeft);
            // zlib 은 next_out == NULL 을 Z_STREAM_ERROR 로 거부한다 (빈 span 의 data() 는 NULL 일 수 있다)
            zs_.next_out = output.data() == nullptr ? &dummyOut_ : reinterpret_cast<Bytef*>(output.data() + s.produced);
            zs_.avail_out = clampChunk(outLeft);
            const uInt availIn = zs_.avail_in;
            const uInt availOut = zs_.avail_out;
            const int r = deflate(&zs_, flush);
            const usize used = availIn - zs_.avail_in;
            const usize made = availOut - zs_.avail_out;
            s.consumed += used;
            s.produced += made;
            if (r == Z_STREAM_END) {
                ended_ = true;
                s.complete = true;
                return s;
            }
            if (r == Z_BUF_ERROR) {
                // 진행 불가 (출력 공간 없음 또는 할 일 없음) — 오류가 아니다
                if (flush == Z_SYNC_FLUSH && zs_.avail_out != 0) {
                    lastWasFlush_ = true;
                    s.complete = true;
                }
                return s;
            }
            if (r != Z_OK) {
                return std::unexpected(zError(r));
            }
            if (used != 0) {
                lastWasFlush_ = false;
            }
            if (zs_.avail_out == 0) {
                if (outLeft > kMaxChunk) {
                    continue; // 큰 출력 span 의 다음 조각
                }
                return s; // 출력 버퍼 참 — 다시 불러야 한다
            }
            if (lastChunk) {
                if (flush == Z_SYNC_FLUSH) {
                    lastWasFlush_ = true;
                    s.complete = true;
                }
                return s; // Continue: 입력을 다 소비했다
            }
        }
    }

    Result<usize> compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions& options,
                                  int level) override {
        if (auto s = begin(options, level, std::nullopt); !s) {
            return std::unexpected(s.error());
        }
        auto step = process(input, output, EndOp::End);
        if (!step) {
            return std::unexpected(step.error());
        }
        if (!step->complete) {
            return makeError(ErrorCode::BufferTooSmall,
                             std::format("{} output does not fit into {} bytes", wrapperName(wrapper_),
                                         output.size()));
        }
        return step->produced;
    }

private:
    Status prepare(int level) {
        if (initialized_ && level == level_) {
            if (deflateReset(&zs_) == Z_OK) {
                // zlib 1.3.1+ 의 deflateReset 은 gzhead 를 지운다 — 결정적 헤더 (OS 255) 를 다시 건다
                if (wrapper_ == Wrapper::Gzip) {
                    deflateSetHeader(&zs_, &gzHeader_);
                }
                return {};
            }
            deflateEnd(&zs_);
            initialized_ = false;
        }
        if (initialized_) {
            deflateEnd(&zs_);
            initialized_ = false;
        }
        std::memset(&zs_, 0, sizeof(zs_));
        zs_.zalloc = zAlloc;
        zs_.zfree = zFree;
        zs_.opaque = &tracker_;
        const int r = deflateInit2(&zs_, level, Z_DEFLATED, windowBitsFor(wrapper_), 8, Z_DEFAULT_STRATEGY);
        if (r == Z_MEM_ERROR) {
            return std::unexpected(memoryError(tracker_, std::format("{} compressor", wrapperName(wrapper_))));
        }
        if (r != Z_OK) {
            return makeError(ErrorCode::InvalidArgument, std::format("deflateInit2 failed ({})", r));
        }
        if (wrapper_ == Wrapper::Gzip) {
            std::memset(&gzHeader_, 0, sizeof(gzHeader_));
            gzHeader_.os = 255; // unknown — 결정적 출력
            deflateSetHeader(&zs_, &gzHeader_);
        }
        initialized_ = true;
        level_ = level;
        return {};
    }

    Error zError(int r) const {
        if (r == Z_MEM_ERROR) {
            return memoryError(tracker_, std::format("{} compression", wrapperName(wrapper_)));
        }
        return Error{ErrorCode::InternalError,
                     std::format("{} compression failed ({}: {})", wrapperName(wrapper_), r,
                                 zs_.msg != nullptr ? zs_.msg : "no message")};
    }

    MemoryTracker& tracker_;
    Wrapper wrapper_;
    z_stream zs_{};
    Bytef dummyOut_ = 0; // 빈 출력 span 용 (avail_out = 0 이라 쓰이지 않는다)
    gz_header gzHeader_{};
    bool initialized_ = false;
    int level_ = 0;
    bool lastWasFlush_ = false;
    bool ended_ = false;
};

class DeflateDecoder final : public Decoder {
public:
    DeflateDecoder(MemoryTracker& t, Wrapper w) noexcept : tracker_(t), wrapper_(w) {}
    ~DeflateDecoder() override {
        if (initialized_) {
            inflateEnd(&zs_);
        }
    }

    Status beginFrame(const DecompressionOptions&) override {
        if (initialized_) {
            if (inflateReset(&zs_) == Z_OK) {
                return {};
            }
            inflateEnd(&zs_);
            initialized_ = false;
        }
        std::memset(&zs_, 0, sizeof(zs_));
        zs_.zalloc = zAlloc;
        zs_.zfree = zFree;
        zs_.opaque = &tracker_;
        const int r = inflateInit2(&zs_, windowBitsFor(wrapper_));
        if (r == Z_MEM_ERROR) {
            return std::unexpected(memoryError(tracker_, std::format("{} decompressor", wrapperName(wrapper_))));
        }
        if (r != Z_OK) {
            return makeError(ErrorCode::InternalError, std::format("inflateInit2 failed ({})", r));
        }
        initialized_ = true;
        return {};
    }

    Result<DecodeStep> process(ConstByteSpan input, ByteSpan output) override {
        DecodeStep s;
        for (;;) {
            const usize inLeft = input.size() - s.consumed;
            const usize outLeft = output.size() - s.produced;
            zs_.next_in = reinterpret_cast<z_const Bytef*>(const_cast<std::byte*>(input.data() + s.consumed));
            zs_.avail_in = clampChunk(inLeft);
            // zlib 은 next_out == NULL 을 Z_STREAM_ERROR 로 거부한다 (빈 span 의 data() 는 NULL 일 수 있다)
            zs_.next_out = output.data() == nullptr ? &dummyOut_ : reinterpret_cast<Bytef*>(output.data() + s.produced);
            zs_.avail_out = clampChunk(outLeft);
            const uInt availIn = zs_.avail_in;
            const uInt availOut = zs_.avail_out;
            const int r = inflate(&zs_, Z_NO_FLUSH);
            s.consumed += availIn - zs_.avail_in;
            s.produced += availOut - zs_.avail_out;
            switch (r) {
            case Z_STREAM_END: s.frameEnded = true; return s;
            case Z_OK:
                // 큰 span (uInt 를 넘는) 은 다음 조각으로 계속한다
                if ((zs_.avail_in == 0 && inLeft > kMaxChunk) || (zs_.avail_out == 0 && outLeft > kMaxChunk)) {
                    continue;
                }
                if (zs_.avail_in == 0 || zs_.avail_out == 0) {
                    return s;
                }
                continue;
            case Z_BUF_ERROR: return s; // 진행 불가: 입력 또는 출력이 더 필요하다
            case Z_NEED_DICT:
                return makeError(ErrorCode::UnsupportedOperation,
                                 "zlib stream requires a preset dictionary (dictionary support is planned for 0.2.0)");
            case Z_MEM_ERROR:
                return std::unexpected(memoryError(tracker_, std::format("{} decompression", wrapperName(wrapper_))));
            case Z_DATA_ERROR: {
                const std::string_view m = zs_.msg != nullptr ? zs_.msg : "invalid data";
                // "incorrect data check" (Adler-32 / CRC32) · "incorrect length check" (gzip ISIZE) · "header crc mismatch" (FHCRC)
                // 만 체크섬 불일치. "incorrect header check" 는 헤더가 잘못된 것이다 (CorruptedData)
                const bool checksum = m == "incorrect data check" || m == "incorrect length check" || m == "header crc mismatch";
                return makeError(checksum ? ErrorCode::ChecksumMismatch : ErrorCode::CorruptedData,
                                 std::format("{} decompression: {}", wrapperName(wrapper_), m));
            }
            default:
                return makeError(ErrorCode::CorruptedData,
                                 std::format("{} decompression failed ({})", wrapperName(wrapper_), r));
            }
        }
    }

private:
    MemoryTracker& tracker_;
    Wrapper wrapper_;
    z_stream zs_{};
    Bytef dummyOut_ = 0; // 빈 출력 span 용 (avail_out = 0 이라 쓰이지 않는다)
    bool initialized_ = false;
};

// deflateBound 과 같은 계산 (zlib 의 일반 경우 공식, 상태 없이): 저장 블록 최악 + 래퍼
u64 deflateWorstCase(u64 n) noexcept {
    // zlib deflateBound (기본 windowBits/memLevel 의 보수 공식): n + (n>>12) + (n>>14) + (n>>25) + 13 - 6 + 7 (여유)
    return n + (n >> 12) + (n >> 14) + (n >> 25) + 7 + 16;
}

template <Wrapper W>
Result<u64> deflateBoundFor(u64 inputSize, const CompressionOptions&) {
    const u64 wrap = W == Wrapper::Raw ? 0 : W == Wrapper::Zlib ? 6 : 18;
    if (inputSize > kUnlimited / 2) {
        return makeError(ErrorCode::LimitExceeded, "input too large");
    }
    return deflateWorstCase(inputSize) + wrap;
}

Result<ContentSize> unknownSize(ConstByteSpan) { return ContentSize{false, 0}; }

FrameStart gzipFrameStart(ConstByteSpan input) {
    const u8 magic[2] = {0x1F, 0x8B};
    const usize n = std::min<usize>(input.size(), 2);
    for (usize i = 0; i < n; ++i) {
        if (static_cast<u8>(input[i]) != magic[i]) {
            return FrameStart::No;
        }
    }
    return n < 2 ? FrameStart::NeedMore : FrameStart::Yes;
}

template <Wrapper W>
std::unique_ptr<Encoder> makeEncoder(MemoryTracker& t) {
    return std::make_unique<DeflateEncoder>(t, W);
}
template <Wrapper W>
std::unique_ptr<Decoder> makeDecoder(MemoryTracker& t) {
    return std::make_unique<DeflateDecoder>(t, W);
}

} // namespace

const CodecOps kDeflateRawOps = {CompressionFormat::DeflateRaw, deflateBoundFor<Wrapper::Raw>, unknownSize, nullptr,
                                 makeEncoder<Wrapper::Raw>, makeDecoder<Wrapper::Raw>, nullptr};
const CodecOps kZlibOps = {CompressionFormat::Zlib,      deflateBoundFor<Wrapper::Zlib>, unknownSize, nullptr,
                           makeEncoder<Wrapper::Zlib>, makeDecoder<Wrapper::Zlib>,     nullptr};
const CodecOps kGzipOps = {CompressionFormat::Gzip,      deflateBoundFor<Wrapper::Gzip>, unknownSize, gzipFrameStart,
                           makeEncoder<Wrapper::Gzip>, makeDecoder<Wrapper::Gzip>,     nullptr};

std::string_view zlibLibraryVersion() noexcept { return zlibVersion(); }

} // namespace compressoryta::detail
