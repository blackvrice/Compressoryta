// 단일 파일 압축 · 해제 — 스트리밍, 임시 파일 + rename 으로 안전하게 교체.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <random>
#include <system_error>
#include <thread>
#include <vector>

#include <compressoryta/file/FileCompression.hpp>
#include <compressoryta/stream/Stream.hpp>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

namespace fs = std::filesystem;
using namespace detail;

namespace {

std::string displayPath(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::FILE* openFile(const fs::path& p, bool write) noexcept {
#if defined(_WIN32)
    std::FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), write ? L"wb" : L"rb") != 0) {
        return nullptr;
    }
    return f;
#else
    return std::fopen(p.c_str(), write ? "wb" : "rb");
#endif
}

Error ioError(std::string_view what, const fs::path& p) {
    return Error{ErrorCode::IoError, std::format("{} '{}'", what, displayPath(p))};
}

class InputFile {
public:
    ~InputFile() {
        if (f_ != nullptr) {
            std::fclose(f_);
        }
    }
    Status open(const fs::path& p) {
        f_ = openFile(p, false);
        if (f_ == nullptr) {
            return std::unexpected(ioError("cannot open input file", p));
        }
        path_ = p;
        return {};
    }
    Result<usize> read(ByteSpan buf) {
        const usize n = std::fread(buf.data(), 1, buf.size(), f_);
        if (n < buf.size() && std::ferror(f_) != 0) {
            return std::unexpected(ioError("read failed", path_));
        }
        return n;
    }
    [[nodiscard]] bool eof() const noexcept { return std::feof(f_) != 0; }

private:
    std::FILE* f_ = nullptr;
    fs::path path_;
};

// 같은 폴더의 임시 파일. commit() 하지 않으면 소멸자가 지운다.
class TempOutput {
public:
    ~TempOutput() { discard(); }

    Status create(const fs::path& target) {
        static std::atomic<u64> counter{0};
        std::random_device rd;
        for (int attempt = 0; attempt < 16; ++attempt) {
            const u64 tag = (static_cast<u64>(rd()) << 32) ^ rd() ^ counter.fetch_add(1);
            fs::path candidate = target;
            candidate += std::format(".cmpr-tmp-{:016x}", tag);
            std::error_code ec;
            if (fs::exists(candidate, ec)) {
                continue;
            }
            f_ = openFile(candidate, true);
            if (f_ != nullptr) {
                path_ = candidate;
                return {};
            }
        }
        return std::unexpected(ioError("cannot create temporary output next to", target));
    }

    Status write(ConstByteSpan data) {
        if (!data.empty() && std::fwrite(data.data(), 1, data.size(), f_) != data.size()) {
            return std::unexpected(ioError("write failed", path_));
        }
        written_ += data.size();
        return {};
    }

    Status commit(const fs::path& target, bool overwrite) {
        const bool flushed = std::fflush(f_) == 0;
        const bool closed = std::fclose(f_) == 0;
        f_ = nullptr;
        if (!flushed || !closed) {
            return std::unexpected(ioError("write failed", path_));
        }
        std::error_code ec;
        if (!overwrite && fs::exists(target, ec)) {
            return makeError(ErrorCode::FileExists,
                             std::format("output '{}' appeared during the operation", displayPath(target)));
        }
        // Windows: 백신 · 색인기가 방금 쓴 파일을 잠깐 열면 접근 거부가 난다 — 짧게 기다리며 다시 (합 약 2 초)
        for (int attempt = 0;; ++attempt) {
            ec.clear();
            fs::rename(path_, target, ec);
            if (!ec) {
                path_.clear();
                return {};
            }
            if (attempt >= 20 || (ec != std::errc::permission_denied && ec != std::errc::device_or_resource_busy)) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return makeError(ErrorCode::IoError,
                         std::format("cannot move '{}' to '{}': {}", displayPath(path_), displayPath(target), ec.message()));
    }

    [[nodiscard]] u64 written() const noexcept { return written_; }

private:
    void discard() noexcept {
        if (f_ != nullptr) {
            std::fclose(f_);
            f_ = nullptr;
        }
        if (!path_.empty()) {
            std::error_code ec;
            fs::remove(path_, ec);
            path_.clear();
        }
    }

    std::FILE* f_ = nullptr;
    fs::path path_;
    u64 written_ = 0;
};

Result<u64> checkPaths(const fs::path& input, const fs::path& output, const FileOptions& fo) {
    if (input.empty() || output.empty()) {
        return makeError(ErrorCode::InvalidArgument, "input and output paths must not be empty");
    }
    std::error_code ec;
    const auto st = fs::status(input, ec);
    if (ec || !fs::exists(st)) {
        return makeError(ErrorCode::NotFound, std::format("input file '{}' does not exist", displayPath(input)));
    }
    if (!fs::is_regular_file(st)) {
        return makeError(ErrorCode::InvalidArgument, std::format("input '{}' is not a regular file", displayPath(input)));
    }
    const u64 size = fs::file_size(input, ec);
    if (ec) {
        return std::unexpected(ioError("cannot read the size of", input));
    }
    if (fs::exists(output, ec)) {
        if (fs::equivalent(input, output, ec) && !ec) {
            return makeError(ErrorCode::InvalidArgument, "input and output are the same file");
        }
        if (fs::is_directory(output, ec)) {
            return makeError(ErrorCode::InvalidArgument, std::format("output '{}' is a directory", displayPath(output)));
        }
        if (!fo.overwrite) {
            return makeError(ErrorCode::FileExists,
                             std::format("output '{}' already exists (set FileOptions::overwrite)", displayPath(output)));
        }
    }
    return size;
}

Status checkCancel(const FileOptions& fo, const FileProgress& p) {
    if (fo.cancellation != nullptr && fo.cancellation->isCancelled()) {
        return makeError(ErrorCode::Cancelled, "operation cancelled (CancellationToken)");
    }
    if (fo.onProgress && !fo.onProgress(p)) {
        return makeError(ErrorCode::Cancelled, "operation cancelled by the progress callback");
    }
    return {};
}

usize bufferSizeOf(const FileOptions& fo) noexcept { return std::max<usize>(fo.bufferSize, 4096); }

double secondsSince(std::chrono::steady_clock::time_point t) noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}

} // namespace

Result<FileResult> compressFile(const fs::path& input, const fs::path& output, const CompressionOptions& options,
                                const FileOptions& fileOptions) {
    return guarded([&]() -> Result<FileResult> {
        const auto start = std::chrono::steady_clock::now();
        auto size = checkPaths(input, output, fileOptions);
        if (!size) {
            return std::unexpected(size.error());
        }
        auto stream = CompressionStream::create(options, StreamOptions{fileOptions.allocator});
        if (!stream) {
            return std::unexpected(stream.error());
        }
        if (auto s = stream->begin(options.storeContentSize ? std::optional<u64>(*size) : std::nullopt); !s) {
            return std::unexpected(s.error());
        }
        InputFile in;
        if (auto s = in.open(input); !s) {
            return std::unexpected(s.error());
        }
        TempOutput out;
        if (auto s = out.create(output); !s) {
            return std::unexpected(s.error());
        }
        const usize bufSize = bufferSizeOf(fileOptions);
        std::vector<std::byte> inBuf(bufSize);
        std::vector<std::byte> outBuf(bufSize);
        FileProgress progress{0, *size, 0};
        for (;;) {
            auto n = in.read(inBuf);
            if (!n) {
                return std::unexpected(n.error());
            }
            usize pos = 0;
            while (pos < *n) {
                auto step = stream->update(ConstByteSpan(inBuf.data() + pos, *n - pos), outBuf);
                if (!step) {
                    return std::unexpected(step.error());
                }
                pos += step->bytesConsumed;
                if (auto s = out.write(ConstByteSpan(outBuf.data(), step->bytesProduced)); !s) {
                    return std::unexpected(s.error());
                }
            }
            progress.bytesRead += *n;
            progress.bytesWritten = out.written();
            if (auto s = checkCancel(fileOptions, progress); !s) {
                return std::unexpected(s.error());
            }
            if (*n < bufSize) {
                break;
            }
        }
        for (;;) {
            auto step = stream->finish(outBuf);
            if (!step) {
                return std::unexpected(step.error());
            }
            if (auto s = out.write(ConstByteSpan(outBuf.data(), step->bytesProduced)); !s) {
                return std::unexpected(s.error());
            }
            if (step->status == StreamStatus::Finished) {
                break;
            }
        }
        const u64 written = out.written();
        if (auto s = out.commit(output, fileOptions.overwrite); !s) {
            return std::unexpected(s.error());
        }
        FileResult r;
        r.format = options.format;
        r.inputSize = progress.bytesRead;
        r.outputSize = written;
        r.frameCount = 1;
        r.seconds = secondsSince(start);
        return r;
    });
}

Result<FileResult> decompressFile(const fs::path& input, const fs::path& output, const DecompressionOptions& options,
                                  const FileOptions& fileOptions) {
    return guarded([&]() -> Result<FileResult> {
        const auto start = std::chrono::steady_clock::now();
        auto size = checkPaths(input, output, fileOptions);
        if (!size) {
            return std::unexpected(size.error());
        }
        auto stream = DecompressionStream::create(options, StreamOptions{fileOptions.allocator});
        if (!stream) {
            return std::unexpected(stream.error());
        }
        InputFile in;
        if (auto s = in.open(input); !s) {
            return std::unexpected(s.error());
        }
        TempOutput out;
        if (auto s = out.create(output); !s) {
            return std::unexpected(s.error());
        }
        const usize bufSize = bufferSizeOf(fileOptions);
        std::vector<std::byte> inBuf(bufSize);
        std::vector<std::byte> outBuf(bufSize);
        FileProgress progress{0, *size, 0};
        usize pos = 0; // inBuf[pos, end) = 아직 소비하지 않은 입력
        usize end = 0;
        bool trailingStop = false;
        bool eof = false;
        while (!eof && !trailingStop) {
            // 남은 바이트 (프레임 경계 판단에 더 필요한 몇 바이트) 를 앞으로 옮기고 이어서 읽는다
            if (pos > 0) {
                std::memmove(inBuf.data(), inBuf.data() + pos, end - pos);
                end -= pos;
                pos = 0;
            }
            auto n = in.read(ByteSpan(inBuf.data() + end, bufSize - end));
            if (!n) {
                return std::unexpected(n.error());
            }
            eof = *n < bufSize - end;
            end += *n;
            progress.bytesRead += *n;
            for (;;) {
                auto step = stream->update(ConstByteSpan(inBuf.data() + pos, end - pos), outBuf);
                if (!step) {
                    return std::unexpected(step.error());
                }
                pos += step->bytesConsumed;
                if (auto s = out.write(ConstByteSpan(outBuf.data(), step->bytesProduced)); !s) {
                    return std::unexpected(s.error());
                }
                if (step->status == StreamStatus::NeedOutput) {
                    continue;
                }
                if (pos == end) {
                    break;
                }
                if (step->bytesConsumed == 0 && step->bytesProduced == 0) {
                    // 더 소비하지 않는다: 뒤 데이터에서 멈췄거나 (Finished) 판단할 바이트가 더 필요하다
                    trailingStop = step->status == StreamStatus::Finished;
                    break;
                }
            }
            progress.bytesWritten = out.written();
            if (auto s = checkCancel(fileOptions, progress); !s) {
                return std::unexpected(s.error());
            }
        }
        if (pos < end && !trailingStop && !options.allowTrailingData) {
            return makeError(ErrorCode::CorruptedData,
                             std::format("{} unrecognized trailing bytes at the end of '{}'", end - pos, displayPath(input)));
        }
        auto result = stream->finish();
        if (!result) {
            return std::unexpected(result.error());
        }
        const u64 written = out.written();
        if (auto s = out.commit(output, fileOptions.overwrite); !s) {
            return std::unexpected(s.error());
        }
        FileResult r;
        r.format = options.format;
        r.inputSize = progress.bytesRead;
        r.outputSize = written;
        r.frameCount = result->frameCount;
        r.seconds = secondsSince(start);
        return r;
    });
}

} // namespace compressoryta
