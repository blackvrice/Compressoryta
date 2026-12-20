// CompressionStream · DecompressionStream — Encoder · DecodeDriver 위의 공개 스트리밍 API.

#include <algorithm>
#include <format>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

using namespace detail;

std::string_view streamStatusName(StreamStatus status) noexcept {
    switch (status) {
    case StreamStatus::Ready: return "Ready";
    case StreamStatus::Processing: return "Processing";
    case StreamStatus::NeedInput: return "NeedInput";
    case StreamStatus::NeedOutput: return "NeedOutput";
    case StreamStatus::Finished: return "Finished";
    case StreamStatus::Error: return "Error";
    }
    return "Unknown";
}

// =================================================================================================
// CompressionStream
// =================================================================================================
struct CompressionStream::Impl {
    explicit Impl(const StreamOptions& so) : tracker(so.allocator) {}

    MemoryTracker tracker; // encoder 보다 먼저 선언 (늦게 파괴)
    std::unique_ptr<Encoder> encoder;
    CompressionOptions options;
    int level = 0;
    StreamStatus status = StreamStatus::Ready;
    bool begun = false;
    bool finishing = false;
    bool flushing = false; // flush() 가 NeedOutput 으로 끝났다 — flush() 를 다시 불러야 한다 (zlib 계약)
    std::optional<u64> pledged;
    u64 totalIn = 0;
    u64 totalOut = 0;

    Error fail(Error e) {
        status = StreamStatus::Error;
        return e;
    }

    Status checkUsable(bool allowFinishing) const {
        if (status == StreamStatus::Error) {
            return makeError(ErrorCode::InvalidState, "stream is in the Error state (call reset())");
        }
        if (status == StreamStatus::Finished) {
            return makeError(ErrorCode::InvalidState, "stream is finished (call reset() to start a new frame)");
        }
        if (finishing && !allowFinishing) {
            return makeError(ErrorCode::InvalidState, "finish() is in progress: call finish() until Finished");
        }
        return {};
    }

    Status checkNotFlushing() const {
        if (flushing) {
            return makeError(ErrorCode::InvalidState, "flush() is in progress: call flush() until it completes");
        }
        return {};
    }

    Status beginFrame(std::optional<u64> size) {
        tracker.setLimit(options.limits.maxMemoryUsage);
        tracker.clearLimitFlag();
        if (auto s = encoder->begin(options, level, size); !s) {
            return std::unexpected(fail(s.error()));
        }
        pledged = size;
        begun = true;
        status = StreamStatus::Processing;
        return {};
    }

    // 출력 제한: 허용량 + 1 까지만 쓰게 한다
    ByteSpan clampOutput(ByteSpan out) const {
        if (options.limits.maxOutputSize != kUnlimited) {
            const u64 allowance = options.limits.maxOutputSize - std::min(options.limits.maxOutputSize, totalOut) + 1;
            if (allowance < out.size()) {
                return out.first(static_cast<usize>(allowance));
            }
        }
        return out;
    }

    Result<StreamStep> run(ConstByteSpan input, ByteSpan output, EndOp op) {
        if (output.empty() && status == StreamStatus::NeedOutput) {
            return std::unexpected(fail(Error{ErrorCode::InvalidArgument,
                                              "empty output buffer while the stream needs output (no progress possible)"}));
        }
        if (overlaps(input, asConst(output))) {
            return std::unexpected(fail(Error{ErrorCode::InvalidArgument, "input and output buffers overlap"}));
        }
        if (!begun) {
            if (auto s = beginFrame(std::nullopt); !s) {
                return std::unexpected(s.error());
            }
        }
        tracker.setLimit(options.limits.maxMemoryUsage);
        tracker.clearLimitFlag();
        auto r = encoder->process(input, clampOutput(output), op);
        if (!r) {
            return std::unexpected(fail(r.error()));
        }
        totalIn += r->consumed;
        totalOut += r->produced;
        if (totalOut > options.limits.maxOutputSize) {
            return std::unexpected(fail(Error{ErrorCode::LimitExceeded,
                                              std::format("compressed output exceeds limits.maxOutputSize ({})",
                                                          formatSize(options.limits.maxOutputSize))}));
        }
        StreamStep step{r->consumed, r->produced, StreamStatus::Processing};
        switch (op) {
        case EndOp::Continue:
            step.status = r->consumed < input.size() ? StreamStatus::NeedOutput : StreamStatus::NeedInput;
            break;
        case EndOp::Flush:
            step.status = r->complete ? StreamStatus::Processing : StreamStatus::NeedOutput;
            flushing = !r->complete;
            break;
        case EndOp::End: step.status = r->complete ? StreamStatus::Finished : StreamStatus::NeedOutput; break;
        }
        status = step.status;
        return step;
    }
};

Result<CompressionStream> CompressionStream::create(const CompressionOptions& options,
                                                    const StreamOptions& streamOptions) {
    return guarded([&]() -> Result<CompressionStream> {
        if (!streamOptions.allocator.isValid()) {
            return makeError(ErrorCode::InvalidArgument, "allocator must set both allocate and deallocate");
        }
        auto level = resolveLevel(options);
        if (!level) {
            return std::unexpected(level.error());
        }
        auto ops = requireCodec(options.format);
        if (!ops) {
            return std::unexpected(ops.error());
        }
        auto info = codecInfo(options.format);
        if (!info->capabilities.streaming) {
            return makeError(ErrorCode::UnsupportedOperation,
                             std::format("{} has no streaming mode", info->displayName));
        }
        auto impl = std::make_unique<Impl>(streamOptions);
        impl->options = options;
        impl->level = *level;
        impl->encoder = (*ops)->makeEncoder(impl->tracker);
        return CompressionStream(impl.release());
    });
}

CompressionStream::CompressionStream(CompressionStream&& other) noexcept : impl_(other.impl_) { other.impl_ = nullptr; }
CompressionStream& CompressionStream::operator=(CompressionStream&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}
CompressionStream::~CompressionStream() { delete impl_; }

namespace {
Error movedFrom() { return Error{ErrorCode::InvalidState, "stream object was moved from"}; }
} // namespace

Status CompressionStream::begin(std::optional<u64> pledgedSize) {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&]() -> Status {
        if (impl_->status != StreamStatus::Ready || impl_->begun) {
            return makeError(ErrorCode::InvalidState, "begin() must be called before any data (status Ready)");
        }
        if (pledgedSize && *pledgedSize > impl_->options.limits.maxInputSize) {
            return makeError(ErrorCode::LimitExceeded, "pledged size exceeds limits.maxInputSize");
        }
        return impl_->beginFrame(pledgedSize);
    });
}

Result<StreamStep> CompressionStream::update(ConstByteSpan input, ByteSpan output) {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&]() -> Result<StreamStep> {
        if (auto s = impl_->checkUsable(false); !s) {
            return std::unexpected(s.error());
        }
        if (auto s = impl_->checkNotFlushing(); !s) {
            return std::unexpected(s.error());
        }
        if (impl_->totalIn + input.size() > impl_->options.limits.maxInputSize) {
            return std::unexpected(impl_->fail(Error{ErrorCode::LimitExceeded,
                                                     std::format("input exceeds limits.maxInputSize ({})",
                                                                 formatSize(impl_->options.limits.maxInputSize))}));
        }
        if (impl_->pledged && impl_->totalIn + input.size() > *impl_->pledged) {
            return std::unexpected(impl_->fail(
                Error{ErrorCode::InvalidArgument, std::format("input exceeds the pledged size {}", *impl_->pledged)}));
        }
        return impl_->run(input, output, EndOp::Continue);
    });
}

Result<StreamStep> CompressionStream::flush(ByteSpan output) {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&]() -> Result<StreamStep> {
        if (auto s = impl_->checkUsable(false); !s) {
            return std::unexpected(s.error());
        }
        return impl_->run({}, output, EndOp::Flush);
    });
}

Result<StreamStep> CompressionStream::finish(ByteSpan output) {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&]() -> Result<StreamStep> {
        if (impl_->status == StreamStatus::Finished) {
            return StreamStep{0, 0, StreamStatus::Finished};
        }
        if (auto s = impl_->checkUsable(true); !s) {
            return std::unexpected(s.error());
        }
        if (auto s = impl_->checkNotFlushing(); !s) {
            return std::unexpected(s.error());
        }
        if (!impl_->finishing && impl_->pledged && impl_->totalIn != *impl_->pledged) {
            return std::unexpected(impl_->fail(Error{
                ErrorCode::InvalidArgument,
                std::format("stream received {} bytes but {} were pledged", impl_->totalIn, *impl_->pledged)}));
        }
        impl_->finishing = true;
        return impl_->run({}, output, EndOp::End);
    });
}

Status CompressionStream::reset() {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    impl_->status = StreamStatus::Ready;
    impl_->begun = false;
    impl_->finishing = false;
    impl_->flushing = false;
    impl_->pledged.reset();
    impl_->totalIn = 0;
    impl_->totalOut = 0;
    return {};
}

StreamStatus CompressionStream::status() const noexcept {
    return impl_ != nullptr ? impl_->status : StreamStatus::Error;
}
u64 CompressionStream::totalInput() const noexcept { return impl_ != nullptr ? impl_->totalIn : 0; }
u64 CompressionStream::totalOutput() const noexcept { return impl_ != nullptr ? impl_->totalOut : 0; }
const CompressionOptions& CompressionStream::options() const noexcept {
    static const CompressionOptions kEmpty{};
    return impl_ != nullptr ? impl_->options : kEmpty;
}

// =================================================================================================
// DecompressionStream
// =================================================================================================
struct DecompressionStream::Impl {
    explicit Impl(const StreamOptions& so) : tracker(so.allocator) {}

    MemoryTracker tracker;
    std::unique_ptr<Decoder> decoder;
    DecompressionOptions options;
    std::optional<DecodeDriver> driver;
};

Result<DecompressionStream> DecompressionStream::create(const DecompressionOptions& options,
                                                        const StreamOptions& streamOptions) {
    return guarded([&]() -> Result<DecompressionStream> {
        if (!streamOptions.allocator.isValid()) {
            return makeError(ErrorCode::InvalidArgument, "allocator must set both allocate and deallocate");
        }
        auto ops = requireCodec(options.format);
        if (!ops) {
            return std::unexpected(ops.error());
        }
        if ((*ops)->makeDecoder == nullptr) {
            return makeError(ErrorCode::UnsupportedOperation,
                             std::format("{} has no streaming mode", formatName(options.format)));
        }
        auto impl = std::make_unique<Impl>(streamOptions);
        impl->options = options;
        impl->tracker.setLimit(options.limits.maxMemoryUsage);
        impl->decoder = (*ops)->makeDecoder(impl->tracker);
        impl->driver.emplace(**ops, *impl->decoder, impl->options);
        if (auto s = impl->driver->reset(); !s) {
            return std::unexpected(s.error());
        }
        return DecompressionStream(impl.release());
    });
}

DecompressionStream::DecompressionStream(DecompressionStream&& other) noexcept : impl_(other.impl_) {
    other.impl_ = nullptr;
}
DecompressionStream& DecompressionStream::operator=(DecompressionStream&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
    }
    return *this;
}
DecompressionStream::~DecompressionStream() { delete impl_; }

Result<StreamStep> DecompressionStream::update(ConstByteSpan input, ByteSpan output) {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&]() -> Result<StreamStep> {
        if (overlaps(input, asConst(output))) {
            return makeError(ErrorCode::InvalidArgument, "input and output buffers overlap");
        }
        impl_->tracker.setLimit(impl_->options.limits.maxMemoryUsage);
        impl_->tracker.clearLimitFlag();
        return impl_->driver->update(input, output);
    });
}

Result<DecompressionResult> DecompressionStream::finish() {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&] { return impl_->driver->finish(); });
}

Status DecompressionStream::reset() {
    if (impl_ == nullptr) {
        return std::unexpected(movedFrom());
    }
    return guarded([&] { return impl_->driver->reset(); });
}

StreamStatus DecompressionStream::status() const noexcept {
    return impl_ != nullptr ? impl_->driver->status() : StreamStatus::Error;
}
u64 DecompressionStream::totalInput() const noexcept { return impl_ != nullptr ? impl_->driver->totalInput() : 0; }
u64 DecompressionStream::totalOutput() const noexcept { return impl_ != nullptr ? impl_->driver->totalOutput() : 0; }
u64 DecompressionStream::frameCount() const noexcept { return impl_ != nullptr ? impl_->driver->frameCount() : 0; }
const DecompressionOptions& DecompressionStream::options() const noexcept {
    static const DecompressionOptions kEmpty{};
    return impl_ != nullptr ? impl_->options : kEmpty;
}

} // namespace compressoryta
