// CompressionContext — codec 상태 캐시 + 메모리 압축 · 해제.

#include <algorithm>
#include <array>
#include <chrono>
#include <format>

#include <compressoryta/core/Compress.hpp>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

using namespace detail;

struct CompressionContext::Impl {
    explicit Impl(const ContextOptions& options) : tracker(options.allocator), allocatorInvalid(!options.allocator.isValid()) {}

    // tracker 가 먼저 선언되어 encoder/decoder 보다 늦게 파괴된다 (그들이 tracker 로 해제한다)
    MemoryTracker tracker;
    bool allocatorInvalid = false;
    std::array<std::unique_ptr<Encoder>, kFormatIdCount> encoders;
    std::array<std::unique_ptr<Decoder>, kFormatIdCount> decoders;
    CompressionStatistics stats;

    Result<Encoder*> encoder(const CodecOps& ops) {
        auto& slot = encoders[static_cast<u32>(ops.format)];
        if (!slot) {
            slot = ops.makeEncoder(tracker);
        }
        return slot.get();
    }
    Result<Decoder*> decoder(const CodecOps& ops) {
        if (ops.makeDecoder == nullptr) {
            return makeError(ErrorCode::UnsupportedOperation,
                             std::format("{} has no streaming decoder", formatName(ops.format)));
        }
        auto& slot = decoders[static_cast<u32>(ops.format)];
        if (!slot) {
            slot = ops.makeDecoder(tracker);
        }
        return slot.get();
    }

    Status prepare(const ResourceLimits& limits) {
        if (allocatorInvalid) {
            return makeError(ErrorCode::InvalidArgument, "allocator must set both allocate and deallocate");
        }
        tracker.setLimit(limits.maxMemoryUsage);
        tracker.clearLimitFlag();
        return {};
    }

    void recordMemory() noexcept {
        stats.peakMemoryUsage = std::max(stats.peakMemoryUsage, tracker.peak());
        stats.allocationCount += tracker.allocations();
        tracker.resetCounters();
    }

    Result<CompressionResult> compress(ConstByteSpan input, ByteSpan output, const CompressionOptions& options);
    Result<DecompressionResult> decompress(ConstByteSpan input, ByteSpan output, const DecompressionOptions& options);
    Result<std::vector<std::byte>> decompressVector(ConstByteSpan input, const DecompressionOptions& options,
                                                    DecompressionResult* info);
    Result<DecompressionResult> decodeBlock(const CodecOps& ops, ConstByteSpan input, ByteSpan output,
                                            const DecompressionOptions& options);
};

namespace {

using Clock = std::chrono::steady_clock;

u64 elapsedNs(Clock::time_point start) noexcept {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
}

Status validateDecompress(ConstByteSpan input, ConstByteSpan output, const DecompressionOptions& options) {
    if (input.size() > options.limits.maxInputSize) {
        return makeError(ErrorCode::LimitExceeded, std::format("compressed input ({} bytes) exceeds limits.maxInputSize ({})",
                                                               input.size(), formatSize(options.limits.maxInputSize)));
    }
    if (overlaps(input, output)) {
        return makeError(ErrorCode::InvalidArgument, "input and output buffers overlap (in-place decompression is not supported)");
    }
    if (options.expectedChecksum && options.expectedChecksum->type != ChecksumType::None) {
        if (static_cast<u32>(options.expectedChecksum->type) > static_cast<u32>(ChecksumType::Xxh3_64)) {
            return makeError(ErrorCode::InvalidArgument, "unknown expectedChecksum type");
        }
    }
    return {};
}

Status verifyBlockResult(ConstByteSpan produced, const DecompressionOptions& options) {
    if (options.expectedSize && produced.size() != *options.expectedSize) {
        return makeError(ErrorCode::CorruptedData, std::format("decompressed size {} differs from the expected {}",
                                                               produced.size(), *options.expectedSize));
    }
    if (produced.size() > options.limits.maxOutputSize) {
        return makeError(ErrorCode::LimitExceeded, std::format("decompressed output exceeds limits.maxOutputSize ({})",
                                                               formatSize(options.limits.maxOutputSize)));
    }
    if (options.expectedChecksum && options.expectedChecksum->type != ChecksumType::None) {
        auto v = computeChecksum(options.expectedChecksum->type, produced);
        if (!v) {
            return std::unexpected(v.error());
        }
        if (*v != options.expectedChecksum->value) {
            return makeError(ErrorCode::ChecksumMismatch,
                             std::format("{} of decompressed data is {:#x}, expected {:#x}",
                                         checksumName(options.expectedChecksum->type), *v, options.expectedChecksum->value));
        }
    }
    return {};
}

usize sizeCap(u64 maxOutput) noexcept {
    if (maxOutput == kUnlimited || !fitsUsize(maxOutput) || maxOutput + 1 == 0) {
        return static_cast<usize>(-1) / 2;
    }
    return static_cast<usize>(std::min<u64>(maxOutput + 1, static_cast<u64>(static_cast<usize>(-1) / 2)));
}

} // namespace

Result<CompressionResult> CompressionContext::Impl::compress(ConstByteSpan input, ByteSpan output,
                                                             const CompressionOptions& options) {
    if (auto s = prepare(options.limits); !s) {
        return std::unexpected(s.error());
    }
    auto level = resolveLevel(options);
    if (!level) {
        return std::unexpected(level.error());
    }
    auto ops = requireCodec(options.format);
    if (!ops) {
        return std::unexpected(ops.error());
    }
    if (input.size() > options.limits.maxInputSize) {
        return makeError(ErrorCode::LimitExceeded, std::format("input ({} bytes) exceeds limits.maxInputSize ({})",
                                                               input.size(), formatSize(options.limits.maxInputSize)));
    }
    if (overlaps(input, asConst(output))) {
        return makeError(ErrorCode::InvalidArgument, "input and output buffers overlap (in-place compression is not supported)");
    }
    ByteSpan out = output;
    const bool clamped = out.size() > options.limits.maxOutputSize;
    if (clamped) {
        out = out.first(static_cast<usize>(options.limits.maxOutputSize));
    }
    auto enc = encoder(**ops);
    if (!enc) {
        return std::unexpected(enc.error());
    }
    const auto start = Clock::now();
    auto n = (*enc)->compressOneShot(input, out, options, *level);
    const u64 ns = elapsedNs(start);
    recordMemory();
    if (!n) {
        if (clamped && n.error().code == ErrorCode::BufferTooSmall) {
            return makeError(ErrorCode::LimitExceeded, std::format("compressed output exceeds limits.maxOutputSize ({})",
                                                                   formatSize(options.limits.maxOutputSize)));
        }
        return std::unexpected(n.error());
    }
    CompressionResult r;
    r.format = options.format;
    r.level = *level;
    r.inputSize = input.size();
    r.outputSize = *n;
    ++stats.compressCalls;
    stats.compressInputBytes += r.inputSize;
    stats.compressOutputBytes += r.outputSize;
    stats.compressNanoseconds += ns;
    return r;
}

Result<DecompressionResult> CompressionContext::Impl::decodeBlock(const CodecOps& ops, ConstByteSpan input,
                                                                  ByteSpan output, const DecompressionOptions& options) {
    ByteSpan out = output;
    if (options.expectedSize) {
        if (*options.expectedSize > options.limits.maxOutputSize) {
            return makeError(ErrorCode::LimitExceeded, std::format("expectedSize exceeds limits.maxOutputSize ({})",
                                                                   formatSize(options.limits.maxOutputSize)));
        }
        if (*options.expectedSize > out.size()) {
            return makeError(ErrorCode::BufferTooSmall, std::format("expected {} bytes, output buffer has {}",
                                                                    *options.expectedSize, out.size()));
        }
        out = out.first(static_cast<usize>(*options.expectedSize));
    } else if (out.size() > options.limits.maxOutputSize) {
        out = out.first(static_cast<usize>(options.limits.maxOutputSize));
    }
    auto n = ops.decodeBlock(input, out, tracker);
    if (!n) {
        return std::unexpected(n.error());
    }
    if (auto s = verifyBlockResult(ConstByteSpan(out.data(), *n), options); !s) {
        return std::unexpected(s.error());
    }
    DecompressionResult r;
    r.format = ops.format;
    r.inputConsumed = input.size();
    r.outputSize = *n;
    r.frameCount = 1;
    return r;
}

Result<DecompressionResult> CompressionContext::Impl::decompress(ConstByteSpan input, ByteSpan output,
                                                                 const DecompressionOptions& options) {
    if (auto s = prepare(options.limits); !s) {
        return std::unexpected(s.error());
    }
    auto ops = requireCodec(options.format);
    if (!ops) {
        return std::unexpected(ops.error());
    }
    if (auto s = validateDecompress(input, asConst(output), options); !s) {
        return std::unexpected(s.error());
    }
    const auto start = Clock::now();
    Result<DecompressionResult> result = makeError(ErrorCode::InternalError);
    if ((*ops)->decodeBlock != nullptr) {
        result = decodeBlock(**ops, input, output, options);
    } else {
        auto dec = decoder(**ops);
        if (!dec) {
            return std::unexpected(dec.error());
        }
        DecodeDriver driver(**ops, **dec, options);
        if (auto s = driver.reset(); !s) {
            return std::unexpected(s.error());
        }
        usize consumed = 0;
        auto step = driver.update(input, output);
        if (!step) {
            recordMemory();
            return std::unexpected(step.error());
        }
        consumed += step->bytesConsumed;
        while (step->status == StreamStatus::NeedOutput) {
            // 출력 버퍼가 찼다: codec 에 출력이 더 남았는지 1 바이트로 확인한다
            std::byte probe[1];
            step = driver.update(input.subspan(consumed), ByteSpan(probe, 1));
            if (!step) {
                recordMemory();
                return std::unexpected(step.error());
            }
            consumed += step->bytesConsumed;
            if (step->bytesProduced != 0) {
                recordMemory();
                return makeError(ErrorCode::BufferTooSmall, std::format("decompressed data does not fit into the {}-byte output",
                                                                        output.size()));
            }
        }
        if (consumed < input.size() && !driver.stoppedAtTrailingData() && !options.allowTrailingData) {
            recordMemory();
            return makeError(ErrorCode::CorruptedData,
                             std::format("{} unrecognized trailing bytes after the last frame", input.size() - consumed));
        }
        result = driver.finish();
    }
    const u64 ns = elapsedNs(start);
    recordMemory();
    if (result) {
        ++stats.decompressCalls;
        stats.decompressInputBytes += result->inputConsumed;
        stats.decompressOutputBytes += result->outputSize;
        stats.decompressNanoseconds += ns;
    }
    return result;
}

Result<std::vector<std::byte>> CompressionContext::Impl::decompressVector(ConstByteSpan input,
                                                                          const DecompressionOptions& options,
                                                                          DecompressionResult* info) {
    if (auto s = prepare(options.limits); !s) {
        return std::unexpected(s.error());
    }
    auto ops = requireCodec(options.format);
    if (!ops) {
        return std::unexpected(ops.error());
    }
    if (auto s = validateDecompress(input, {}, options); !s) {
        return std::unexpected(s.error());
    }
    const u64 maxOut = options.limits.maxOutputSize;
    const usize cap = sizeCap(maxOut);
    std::vector<std::byte> out;
    const auto start = Clock::now();

    if ((*ops)->decodeBlock != nullptr) {
        if (!options.expectedSize) {
            return makeError(ErrorCode::InvalidArgument,
                             std::format("{} stores no size: set DecompressionOptions::expectedSize (or decompress into a buffer)",
                                         formatName(options.format)));
        }
        if (*options.expectedSize > maxOut || !fitsUsize(*options.expectedSize)) {
            return makeError(ErrorCode::LimitExceeded, std::format("expectedSize exceeds limits.maxOutputSize ({})",
                                                                   formatSize(maxOut)));
        }
        out.resize(static_cast<usize>(*options.expectedSize));
        auto r = decodeBlock(**ops, input, out, options);
        recordMemory();
        if (!r) {
            return std::unexpected(r.error());
        }
        if (info != nullptr) {
            *info = *r;
        }
        ++stats.decompressCalls;
        stats.decompressInputBytes += r->inputConsumed;
        stats.decompressOutputBytes += r->outputSize;
        stats.decompressNanoseconds += elapsedNs(start);
        return out;
    }

    // 초기 크기: 헤더의 원본 크기는 그대로 믿지 않는다 — 입력의 256 배 + 64 KiB 까지만 미리 잡고, 그 뒤는 실제 출력만큼 키운다
    u64 initial = std::min<u64>(static_cast<u64>(input.size()) * 4 + 64 * kKiB, 64 * kMiB);
    if (options.expectedSize) {
        initial = *options.expectedSize + 1; // 사용자가 준 크기는 신뢰한다 (+1: 끝 확인)
    } else if (auto cs = (*ops)->contentSize(input); cs && cs->known) {
        initial = std::min<u64>(cs->size, static_cast<u64>(input.size()) * 256 + 64 * kKiB) + 1;
    }
    initial = std::min<u64>(std::max<u64>(initial, 1), cap);
    out.resize(static_cast<usize>(initial));

    auto dec = decoder(**ops);
    if (!dec) {
        return std::unexpected(dec.error());
    }
    DecodeDriver driver(**ops, **dec, options);
    if (auto s = driver.reset(); !s) {
        return std::unexpected(s.error());
    }
    usize consumed = 0;
    usize length = 0;
    for (;;) {
        auto step = driver.update(input.subspan(consumed), ByteSpan(out).subspan(length));
        if (!step) {
            recordMemory();
            return std::unexpected(step.error());
        }
        consumed += step->bytesConsumed;
        length += step->bytesProduced;
        if (step->status != StreamStatus::NeedOutput) {
            break;
        }
        if (out.size() >= cap) {
            recordMemory();
            return makeError(ErrorCode::LimitExceeded, std::format("decompressed output exceeds limits.maxOutputSize ({})",
                                                                   formatSize(maxOut)));
        }
        const usize grown = out.size() > cap / 2 ? cap : std::max<usize>(out.size() * 2, length + 64 * 1024);
        out.resize(std::min(grown, cap));
    }
    if (consumed < input.size() && !driver.stoppedAtTrailingData() && !options.allowTrailingData) {
        recordMemory();
        return makeError(ErrorCode::CorruptedData,
                         std::format("{} unrecognized trailing bytes after the last frame", input.size() - consumed));
    }
    auto result = driver.finish();
    recordMemory();
    if (!result) {
        return std::unexpected(result.error());
    }
    out.resize(length);
    if (out.capacity() > 2 * out.size() + 64 * 1024) {
        out.shrink_to_fit();
    }
    if (info != nullptr) {
        *info = *result;
    }
    ++stats.decompressCalls;
    stats.decompressInputBytes += result->inputConsumed;
    stats.decompressOutputBytes += result->outputSize;
    stats.decompressNanoseconds += elapsedNs(start);
    return out;
}

// --- 공개 멤버 -----------------------------------------------------------------------------------

CompressionContext::CompressionContext() noexcept : CompressionContext(ContextOptions{}) {}

CompressionContext::CompressionContext(const ContextOptions& options) noexcept {
    try {
        impl_ = new Impl(options);
    } catch (...) {
        impl_ = nullptr; // 첫 호출이 OutOfMemory 를 돌려준다
    }
}

CompressionContext::CompressionContext(CompressionContext&& other) noexcept : impl_(other.impl_) {
    other.impl_ = nullptr;
}

CompressionContext& CompressionContext::operator=(CompressionContext&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}

CompressionContext::~CompressionContext() { delete impl_; }

namespace {
Error noContext() { return Error{ErrorCode::OutOfMemory, "context could not be created (or was moved from)"}; }
} // namespace

Result<CompressionResult> CompressionContext::compress(ConstByteSpan input, ByteSpan output,
                                                       const CompressionOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(noContext());
    }
    auto r = guarded([&] { return impl_->compress(input, output, options); });
    if (!r) {
        ++impl_->stats.failedCalls;
    }
    return r;
}

Result<std::vector<std::byte>> CompressionContext::compress(ConstByteSpan input, const CompressionOptions& options,
                                                            CompressionResult* info) {
    if (impl_ == nullptr) {
        return std::unexpected(noContext());
    }
    auto r = guarded([&]() -> Result<std::vector<std::byte>> {
        auto ops = requireCodec(options.format);
        if (!ops) {
            return std::unexpected(ops.error());
        }
        auto bound = (*ops)->bound(input.size(), options);
        if (!bound) {
            return std::unexpected(bound.error());
        }
        const u64 size = std::min(*bound, options.limits.maxOutputSize);
        if (!fitsUsize(size)) {
            return makeError(ErrorCode::LimitExceeded, "output too large for this platform");
        }
        std::vector<std::byte> out(static_cast<usize>(size));
        auto res = impl_->compress(input, out, options);
        if (!res) {
            return std::unexpected(res.error());
        }
        out.resize(static_cast<usize>(res->outputSize));
        if (out.capacity() > 2 * out.size() + 64 * 1024) {
            out.shrink_to_fit();
        }
        if (info != nullptr) {
            *info = *res;
        }
        return out;
    });
    if (!r) {
        ++impl_->stats.failedCalls;
    }
    return r;
}

Result<DecompressionResult> CompressionContext::decompress(ConstByteSpan input, ByteSpan output,
                                                           const DecompressionOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(noContext());
    }
    auto r = guarded([&] { return impl_->decompress(input, output, options); });
    if (!r) {
        ++impl_->stats.failedCalls;
    }
    return r;
}

Result<std::vector<std::byte>> CompressionContext::decompress(ConstByteSpan input, const DecompressionOptions& options,
                                                              DecompressionResult* info) {
    if (impl_ == nullptr) {
        return std::unexpected(noContext());
    }
    auto r = guarded([&] { return impl_->decompressVector(input, options, info); });
    if (!r) {
        ++impl_->stats.failedCalls;
    }
    return r;
}

CompressionStatistics CompressionContext::statistics() const noexcept {
    return impl_ != nullptr ? impl_->stats : CompressionStatistics{};
}

void CompressionContext::resetStatistics() noexcept {
    if (impl_ != nullptr) {
        impl_->stats = {};
        impl_->tracker.resetCounters();
    }
}

void CompressionContext::releaseCachedState() noexcept {
    if (impl_ != nullptr) {
        for (auto& e : impl_->encoders) {
            e.reset();
        }
        for (auto& d : impl_->decoders) {
            d.reset();
        }
    }
}

} // namespace compressoryta
