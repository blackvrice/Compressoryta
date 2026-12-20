// DecodeDriver — Decoder 위에서 해제 규칙을 한곳에 모은다 (메모리 API · DecompressionStream 공용):
//   이어 붙은 프레임 · 뒤 데이터 · 프레임 수 · 출력 크기 · 압축률 · 입력 크기 제한 · 기대 크기 · 기대 체크섬 · 잘림.

#include <algorithm>
#include <format>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE::detail {

Result<usize> Encoder::compressOneShot(ConstByteSpan input, ByteSpan output, const CompressionOptions& options,
                                       int level) {
    if (auto s = begin(options, level, options.storeContentSize ? std::optional<u64>(input.size()) : std::nullopt);
        !s) {
        return std::unexpected(s.error());
    }
    auto step = process(input, output, EndOp::End);
    if (!step) {
        return std::unexpected(step.error());
    }
    if (!step->complete) {
        return makeError(ErrorCode::BufferTooSmall,
                         std::format("compressed output does not fit into {} bytes", output.size()));
    }
    return step->produced;
}

namespace {
constexpr u64 kRatioCheckThreshold = 1 * kMiB;
}

DecodeDriver::DecodeDriver(const CodecOps& ops, Decoder& decoder, const DecompressionOptions& options)
    : ops_(&ops), decoder_(&decoder), options_(&options) {
    const auto info = codecInfo(ops.format);
    if (info) {
        concatenation_ = info->capabilities.concatenation;
        selfDelimiting_ = info->capabilities.selfDelimiting;
    }
}

Error DecodeDriver::fail(Error error) {
    status_ = StreamStatus::Error;
    return error;
}

Status DecodeDriver::reset() {
    status_ = StreamStatus::Ready;
    frameActive_ = false;
    stopped_ = false;
    peekLen_ = 0;
    frames_ = 0;
    totalIn_ = 0;
    totalOut_ = 0;
    checksum_.reset();
    if (options_->expectedChecksum && options_->expectedChecksum->type != ChecksumType::None) {
        auto c = Checksum::create(options_->expectedChecksum->type);
        if (!c) {
            status_ = StreamStatus::Error;
            return std::unexpected(c.error());
        }
        checksum_.emplace(std::move(*c));
    }
    return {};
}

Status DecodeDriver::checkOutput(ConstByteSpan produced) {
    const ResourceLimits& l = options_->limits;
    if (totalOut_ > l.maxOutputSize) {
        return makeError(ErrorCode::LimitExceeded,
                         std::format("decompressed output exceeds limits.maxOutputSize ({})", formatSize(l.maxOutputSize)));
    }
    if (options_->expectedSize && totalOut_ > *options_->expectedSize) {
        return makeError(ErrorCode::CorruptedData,
                         std::format("decompressed output is larger than the expected {} bytes", *options_->expectedSize));
    }
    if (l.maxCompressionRatio > 0.0 && totalOut_ > kRatioCheckThreshold &&
        static_cast<double>(totalOut_) > l.maxCompressionRatio * static_cast<double>(std::max<u64>(totalIn_, 1))) {
        return makeError(ErrorCode::LimitExceeded,
                         std::format("decompression ratio exceeds limits.maxCompressionRatio ({:.1f}): {} bytes from {} bytes",
                                     l.maxCompressionRatio, totalOut_, totalIn_));
    }
    if (checksum_ && !produced.empty()) {
        checksum_->update(produced);
    }
    return {};
}

ByteSpan DecodeDriver::limitOutput(ByteSpan out) const noexcept {
    // 출력 제한: 허용량 + 1 바이트까지만 쓰게 해 초과를 바로 알아챈다
    const ResourceLimits& limits = options_->limits;
    u64 allowance = limits.maxOutputSize == kUnlimited ? kUnlimited : limits.maxOutputSize - totalOut_ + 1;
    if (options_->expectedSize) {
        allowance = std::min(allowance, *options_->expectedSize - std::min(*options_->expectedSize, totalOut_) + 1);
    }
    if (allowance < out.size()) {
        out = out.first(static_cast<usize>(allowance));
    }
    return out;
}

Result<StreamStep> DecodeDriver::update(ConstByteSpan input, ByteSpan output) {
    if (status_ == StreamStatus::Error) {
        return makeError(ErrorCode::InvalidState, "stream is in the Error state (call reset())");
    }
    if (output.empty() && status_ == StreamStatus::NeedOutput) {
        return std::unexpected(fail(Error{ErrorCode::InvalidArgument,
                                          "update() with an empty output buffer while the stream needs output"}));
    }
    StreamStep step;
    const ResourceLimits& limits = options_->limits;

    if (stopped_) {
        // 마지막 프레임 뒤 데이터에서 멈춘 상태 (allowTrailingData): 더 소비하지 않는다
        step.status = status_ = StreamStatus::Finished;
        return step;
    }
    if (input.size() > 0 && totalIn_ + input.size() > limits.maxInputSize) {
        return std::unexpected(fail(Error{ErrorCode::LimitExceeded,
                                          std::format("compressed input exceeds limits.maxInputSize ({})",
                                                      formatSize(limits.maxInputSize))}));
    }

    bool outputFull = false;
    for (;;) {
        const ConstByteSpan rest = input.subspan(step.bytesConsumed);
        if (!frameActive_) {
            if (rest.empty() && peekLen_ == 0) {
                break;
            }
            if (frames_ > 0 && selfDelimiting_) {
                // 프레임 하나가 끝났고 입력이 남았다: 다음 프레임인가, 뒤 데이터인가
                FrameStart fs = FrameStart::No;
                if (options_->allowConcatenated && concatenation_ && ops_->frameStart != nullptr) {
                    // 모아 둔 바이트 + 새 입력의 앞부분으로 판단한다
                    std::array<std::byte, kPeekCapacity> candidate{};
                    std::copy_n(peek_.begin(), peekLen_, candidate.begin());
                    const usize take = std::min(kPeekCapacity - peekLen_, rest.size());
                    std::copy_n(rest.begin(), take, candidate.begin() + static_cast<std::ptrdiff_t>(peekLen_));
                    fs = ops_->frameStart(ConstByteSpan(candidate.data(), peekLen_ + take));
                    if (fs == FrameStart::NeedMore && take < rest.size()) {
                        fs = FrameStart::No; // kPeekCapacity 바이트로도 판단할 수 없다 — 프레임이 아니다
                    }
                } else if (options_->allowConcatenated && concatenation_) {
                    fs = FrameStart::Yes;
                }
                if (fs == FrameStart::NeedMore) {
                    // 판단하려면 바이트가 더 필요하다: 남은 입력 (kPeekCapacity 이하) 을 모아 두고 소비한 것으로 보고한다
                    std::copy(rest.begin(), rest.end(), peek_.begin() + static_cast<std::ptrdiff_t>(peekLen_));
                    peekLen_ += rest.size();
                    step.bytesConsumed += rest.size();
                    totalIn_ += rest.size();
                    break;
                }
                if (fs == FrameStart::No) {
                    if (options_->allowTrailingData) {
                        stopped_ = true;
                        totalIn_ -= peekLen_; // 모아 둔 바이트도 뒤 데이터다 — inputConsumed 에서 뺀다
                        peekLen_ = 0;
                        break;
                    }
                    return std::unexpected(fail(Error{
                        ErrorCode::CorruptedData,
                        std::format("{} trailing bytes after the last {} frame (allowTrailingData = false)",
                                    rest.size() + peekLen_, formatName(ops_->format))}));
                }
            }
            if (frames_ >= limits.maxFrameCount) {
                return std::unexpected(fail(Error{ErrorCode::LimitExceeded,
                                                  std::format("frame count exceeds limits.maxFrameCount ({})",
                                                              limits.maxFrameCount)}));
            }
            if (auto s = decoder_->beginFrame(*options_); !s) {
                return std::unexpected(fail(s.error()));
            }
            frameActive_ = true;
        }
        if (peekLen_ > 0) {
            // 프레임으로 판명된 모아 둔 바이트를 먼저 decoder 에 넣는다 (이미 소비한 것으로 보고했다)
            const ByteSpan out = limitOutput(output.subspan(step.bytesProduced));
            auto r = decoder_->process(ConstByteSpan(peek_.data(), peekLen_), out);
            if (!r) {
                return std::unexpected(fail(r.error()));
            }
            std::copy(peek_.begin() + static_cast<std::ptrdiff_t>(r->consumed),
                      peek_.begin() + static_cast<std::ptrdiff_t>(peekLen_), peek_.begin());
            peekLen_ -= r->consumed;
            step.bytesProduced += r->produced;
            totalOut_ += r->produced;
            if (auto s = checkOutput(ConstByteSpan(out.data(), r->produced)); !s) {
                return std::unexpected(fail(s.error()));
            }
            if (r->frameEnded) {
                frameActive_ = false;
                ++frames_;
                continue;
            }
            if (peekLen_ > 0) {
                if (r->produced == out.size()) {
                    outputFull = true;
                    break;
                }
                if (r->consumed == 0) {
                    return std::unexpected(fail(Error{ErrorCode::CorruptedData,
                                                      std::format("{} decoder made no progress",
                                                                  formatName(ops_->format))}));
                }
            }
            continue;
        }
        if (rest.empty() && step.bytesProduced == output.size()) {
            break; // 넣을 입력도 쓸 공간도 없다
        }

        const ByteSpan out = limitOutput(output.subspan(step.bytesProduced));
        auto r = decoder_->process(rest, out);
        if (!r) {
            return std::unexpected(fail(r.error()));
        }
        step.bytesConsumed += r->consumed;
        step.bytesProduced += r->produced;
        totalIn_ += r->consumed;
        totalOut_ += r->produced;
        if (auto s = checkOutput(ConstByteSpan(out.data(), r->produced)); !s) {
            return std::unexpected(fail(s.error()));
        }
        if (r->frameEnded) {
            frameActive_ = false;
            ++frames_;
            continue;
        }
        const bool outExhausted = r->produced == out.size();
        const bool inExhausted = r->consumed == rest.size();
        if (outExhausted) {
            // 출력 공간이 없다: codec 안에 출력이 더 남았을 수 있다 (입력을 다 소비했어도)
            outputFull = true;
            break;
        }
        if (inExhausted) {
            break; // 출력 공간이 남았는데 입력을 다 썼다 — 입력이 더 필요하다
        }
        if (r->consumed == 0 && r->produced == 0) {
            // 입력 · 출력이 모두 있는데 진행이 없다 — 무한 반복 방지
            return std::unexpected(fail(Error{ErrorCode::CorruptedData,
                                              std::format("{} decoder made no progress", formatName(ops_->format))}));
        }
    }

    if (stopped_) {
        step.status = StreamStatus::Finished;
    } else if (outputFull) {
        step.status = StreamStatus::NeedOutput;
    } else if (!frameActive_ && frames_ > 0 && peekLen_ == 0 && step.bytesConsumed == input.size()) {
        step.status = StreamStatus::Finished;
    } else {
        step.status = StreamStatus::NeedInput;
    }
    status_ = step.status;
    return step;
}

Result<DecompressionResult> DecodeDriver::finish() {
    if (status_ == StreamStatus::Error) {
        return makeError(ErrorCode::InvalidState, "stream is in the Error state (call reset())");
    }
    if (status_ == StreamStatus::NeedOutput) {
        return std::unexpected(fail(Error{ErrorCode::InvalidState,
                                          "finish() while output is pending (call update() with more output space)"}));
    }
    if (peekLen_ > 0) {
        // 마지막 프레임 뒤에 프레임인지 판단할 수 없을 만큼 짧은 바이트가 남았다
        if (!options_->allowTrailingData) {
            return std::unexpected(fail(Error{ErrorCode::TruncatedInput,
                                              std::format("{} bytes after the last {} frame are neither a complete "
                                                          "frame header nor allowed trailing data",
                                                          peekLen_, formatName(ops_->format))}));
        }
        totalIn_ -= peekLen_;
        peekLen_ = 0;
        stopped_ = true;
    }
    if (selfDelimiting_) {
        if (frameActive_) {
            return std::unexpected(fail(Error{ErrorCode::TruncatedInput,
                                              std::format("{} data ends inside a frame", formatName(ops_->format))}));
        }
        if (frames_ == 0) {
            return std::unexpected(
                fail(Error{ErrorCode::TruncatedInput, std::format("no complete {} frame", formatName(ops_->format))}));
        }
    }
    if (options_->expectedSize && totalOut_ != *options_->expectedSize) {
        return std::unexpected(fail(Error{ErrorCode::CorruptedData,
                                          std::format("decompressed size {} differs from the expected {}", totalOut_,
                                                      *options_->expectedSize)}));
    }
    if (checksum_) {
        const u64 actual = checksum_->value();
        if (actual != options_->expectedChecksum->value) {
            return std::unexpected(fail(Error{ErrorCode::ChecksumMismatch,
                                              std::format("{} of decompressed data is {:#x}, expected {:#x}",
                                                          checksumName(checksum_->type()), actual,
                                                          options_->expectedChecksum->value)}));
        }
    }
    status_ = StreamStatus::Finished;
    DecompressionResult result;
    result.format = ops_->format;
    result.inputConsumed = totalIn_;
    result.outputSize = totalOut_;
    result.frameCount = selfDelimiting_ ? frames_ : (totalIn_ > 0 ? 1 : 0);
    return result;
}

} // namespace compressoryta::detail
