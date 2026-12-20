// compressoryta-cli — 라이브러리 사용 예제이자 검증 도구.
//
//   compressoryta-cli compress   <input> <output> [--codec NAME] [--level N] [--profile NAME] [--checksum]
//                                                 [--no-content-size] [--force] [--progress] [--quiet]
//   compressoryta-cli decompress <input> <output> [--codec NAME] [--single-frame] [--allow-trailing]
//                                                 [--max-output SIZE] [--force] [--progress] [--quiet]
//   compressoryta-cli info       <input> [--codec NAME]
//   compressoryta-cli benchmark  <input> [--codec NAME[,NAME...]] [--level N] [--iterations N] [--json]
//   compressoryta-cli checksum   <input> [--type NAME]
//   compressoryta-cli list-codecs
//   compressoryta-cli version
//
// 종료 코드: 0 성공 · 1 처리 실패 (라이브러리 오류) · 2 사용법 오류.
// 기존 출력 파일은 --force 없이 덮어쓰지 않는다.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;
namespace fs = std::filesystem;
using cmpr::usize;

namespace {

struct Args {
    std::string command;
    std::vector<std::string> positional;
    std::optional<std::string> codec;
    std::optional<int> level;
    std::optional<std::string> profile;
    std::optional<std::string> checksumType;
    std::optional<cmpr::u64> maxOutput;
    int iterations = 0;
    bool checksum = false;
    bool noContentSize = false;
    bool force = false;
    bool progress = false;
    bool quiet = false;
    bool singleFrame = false;
    bool allowTrailing = false;
    bool json = false;
};

[[noreturn]] void usageError(std::string_view msg) {
    std::fprintf(stderr, "compressoryta-cli: %.*s\nRun 'compressoryta-cli help' for usage.\n",
                 static_cast<int>(msg.size()), msg.data());
    std::exit(2);
}

void printUsage() {
    std::puts(
        "compressoryta-cli - Compressoryta lossless compression tool\n"
        "\n"
        "Usage:\n"
        "  compressoryta-cli compress   <input> <output> [options]\n"
        "  compressoryta-cli decompress <input> <output> [options]\n"
        "  compressoryta-cli info       <input> [--codec NAME]\n"
        "  compressoryta-cli benchmark  <input> [--codec A,B,...] [--level N] [--iterations N] [--json]\n"
        "  compressoryta-cli checksum   <input> [--type crc32|crc32c|adler32|xxh32|xxh64|xxh3]\n"
        "  compressoryta-cli list-codecs\n"
        "  compressoryta-cli version\n"
        "\n"
        "Options:\n"
        "  --codec NAME        store, lz4, lz4-block, zstd, deflate, zlib, gzip\n"
        "                      (compress: default from output extension, else zstd;\n"
        "                       decompress: default detected from data, else from extension)\n"
        "  --level N           codec-specific level (see list-codecs)\n"
        "  --profile NAME      fastest, fast, balanced, high, maximum, realtime, network,\n"
        "                      game-asset, storage, distribution, none\n"
        "  --checksum          add the format's content checksum (zstd, lz4)\n"
        "  --no-content-size   do not record the original size in the frame header\n"
        "  --single-frame      decompress only the first frame\n"
        "  --allow-trailing    ignore non-frame data after the last frame\n"
        "  --max-output SIZE   decompressed size limit (e.g. 64M, 2G; default unlimited for files)\n"
        "  --force, -f         overwrite an existing output file\n"
        "  --progress          print progress to stderr\n"
        "  --quiet, -q         print nothing on success\n");
}

std::optional<cmpr::u64> parseSize(std::string_view s) {
    if (s.empty()) {
        return std::nullopt;
    }
    cmpr::u64 mul = 1;
    const char last = s.back();
    if (last == 'K' || last == 'k') {
        mul = cmpr::kKiB;
    } else if (last == 'M' || last == 'm') {
        mul = cmpr::kMiB;
    } else if (last == 'G' || last == 'g') {
        mul = cmpr::kGiB;
    }
    if (mul != 1) {
        s.remove_suffix(1);
    }
    cmpr::u64 v = 0;
    if (s.empty()) {
        return std::nullopt;
    }
    for (const char c : s) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        if (v > (UINT64_MAX - 9) / 10) {
            return std::nullopt;
        }
        v = v * 10 + static_cast<cmpr::u64>(c - '0');
    }
    if (v > UINT64_MAX / mul) {
        return std::nullopt;
    }
    return v * mul;
}

Args parseArgs(int argc, char** argv) {
    Args a;
    if (argc < 2) {
        printUsage();
        std::exit(2);
    }
    a.command = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto value = [&](std::string_view name) -> std::string {
            if (i + 1 >= argc) {
                usageError(std::format("{} needs a value", name));
            }
            return argv[++i];
        };
        if (arg == "--codec" || arg == "-c") {
            a.codec = value(arg);
        } else if (arg == "--level" || arg == "-l") {
            const std::string v = value(arg);
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            if (end == v.c_str() || *end != '\0' || n < -1000 || n > 1000) {
                usageError(std::format("invalid level '{}'", v));
            }
            a.level = static_cast<int>(n);
        } else if (arg == "--profile" || arg == "-p") {
            a.profile = value(arg);
        } else if (arg == "--type") {
            a.checksumType = value(arg);
        } else if (arg == "--max-output") {
            const std::string v = value(arg);
            a.maxOutput = parseSize(v);
            if (!a.maxOutput) {
                usageError(std::format("invalid size '{}'", v));
            }
        } else if (arg == "--iterations" || arg == "-n") {
            const std::string v = value(arg);
            a.iterations = std::atoi(v.c_str());
            if (a.iterations <= 0 || a.iterations > 100000) {
                usageError(std::format("invalid iteration count '{}'", v));
            }
        } else if (arg == "--checksum") {
            a.checksum = true;
        } else if (arg == "--no-content-size") {
            a.noContentSize = true;
        } else if (arg == "--force" || arg == "-f") {
            a.force = true;
        } else if (arg == "--progress") {
            a.progress = true;
        } else if (arg == "--quiet" || arg == "-q") {
            a.quiet = true;
        } else if (arg == "--single-frame") {
            a.singleFrame = true;
        } else if (arg == "--allow-trailing") {
            a.allowTrailing = true;
        } else if (arg == "--json") {
            a.json = true;
        } else if (arg.starts_with("-") && arg.size() > 1) {
            usageError(std::format("unknown option '{}'", arg));
        } else {
            a.positional.emplace_back(arg);
        }
    }
    return a;
}

void requirePositional(const Args& a, usize n) {
    if (a.positional.size() != n) {
        usageError(std::format("'{}' expects {} path argument(s), got {}", a.command, n, a.positional.size()));
    }
}

cmpr::CompressionFormat parseCodec(std::string_view name) {
    const auto f = cmpr::formatFromName(name);
    if (!f) {
        usageError(std::format("unknown codec '{}'", name));
    }
    if (!cmpr::isFormatSupported(*f)) {
        std::fprintf(stderr, "compressoryta-cli: codec '%.*s' is not compiled into this build\n",
                     static_cast<int>(name.size()), name.data());
        std::exit(1);
    }
    return *f;
}

std::optional<cmpr::CompressionFormat> formatFromExtension(const fs::path& p) {
    const std::string ext = p.extension().string();
    for (const auto& c : cmpr::availableCodecs()) {
        if (!c.fileExtension.empty() && ext == c.fileExtension && c.format != cmpr::CompressionFormat::Lz4Block) {
            return c.format;
        }
    }
    return std::nullopt;
}

int fail(const cmpr::Error& e) {
    std::fprintf(stderr, "compressoryta-cli: %s\n", e.describe().c_str());
    return 1;
}

std::string humanSize(cmpr::u64 n) {
    if (n >= cmpr::kGiB) {
        return std::format("{:.2f} GiB", static_cast<double>(n) / static_cast<double>(cmpr::kGiB));
    }
    if (n >= cmpr::kMiB) {
        return std::format("{:.2f} MiB", static_cast<double>(n) / static_cast<double>(cmpr::kMiB));
    }
    if (n >= cmpr::kKiB) {
        return std::format("{:.2f} KiB", static_cast<double>(n) / static_cast<double>(cmpr::kKiB));
    }
    return std::format("{} B", n);
}

cmpr::FileOptions fileOptions(const Args& a) {
    cmpr::FileOptions fo;
    fo.overwrite = a.force;
    if (a.progress) {
        fo.onProgress = [last = std::chrono::steady_clock::time_point{}](const cmpr::FileProgress& p) mutable {
            const auto now = std::chrono::steady_clock::now();
            const bool done = p.bytesRead == p.totalInput;
            if (done || now - last > std::chrono::milliseconds(200)) {
                last = now;
                const double pct = p.totalInput == 0 ? 100.0
                                                     : 100.0 * static_cast<double>(p.bytesRead) /
                                                           static_cast<double>(p.totalInput);
                std::fprintf(stderr, "\r%6.2f%%  %s -> %s   ", pct, humanSize(p.bytesRead).c_str(),
                             humanSize(p.bytesWritten).c_str());
                if (done) {
                    std::fputc('\n', stderr);
                }
            }
            return true;
        };
    }
    return fo;
}

int cmdCompress(const Args& a) {
    requirePositional(a, 2);
    const fs::path in = fs::path(a.positional[0]);
    const fs::path out = fs::path(a.positional[1]);
    cmpr::CompressionOptions opts;
    if (a.profile) {
        const auto p = cmpr::profileFromName(*a.profile);
        if (!p) {
            usageError(std::format("unknown profile '{}'", *a.profile));
        }
        auto po = cmpr::optionsForProfile(*p);
        if (!po) {
            return fail(po.error());
        }
        opts = *po;
    }
    if (a.codec) {
        opts.format = parseCodec(*a.codec);
        if (!a.profile) {
            opts.level.reset();
        }
    } else if (!a.profile) {
        opts.format = formatFromExtension(out).value_or(cmpr::isFormatSupported(cmpr::CompressionFormat::Zstd)
                                                            ? cmpr::CompressionFormat::Zstd
                                                            : cmpr::CompressionFormat::Store);
    }
    if (a.profile && a.codec) {
        opts.level.reset(); // profile 수준은 그 profile 의 codec 기준 — codec 을 바꿨으면 기본 수준
    }
    if (a.level) {
        opts.level = *a.level;
    }
    if (a.checksum) {
        opts.includeChecksum = true;
    }
    if (a.noContentSize) {
        opts.storeContentSize = false;
    }
    opts.limits = cmpr::ResourceLimits::forFiles();
    auto r = cmpr::compressFile(in, out, opts, fileOptions(a));
    if (!r) {
        return fail(r.error());
    }
    if (!a.quiet) {
        cmpr::CompressionResult cr{r->format, 0, r->inputSize, r->outputSize};
        std::printf("%s: %s -> %s (%s), ratio %.3f, saving %.2f%%, %.3f s, %.1f MiB/s\n",
                    std::string(cmpr::formatName(r->format)).c_str(), humanSize(r->inputSize).c_str(),
                    humanSize(r->outputSize).c_str(), out.filename().string().c_str(), cr.compressionRatio(),
                    cr.spaceSavingPercent(), r->seconds,
                    r->seconds > 0 ? static_cast<double>(r->inputSize) / r->seconds / static_cast<double>(cmpr::kMiB)
                                   : 0.0);
    }
    return 0;
}

std::optional<cmpr::CompressionFormat> sniffFile(const fs::path& in) {
    std::FILE* f = nullptr;
#if defined(_WIN32)
    if (_wfopen_s(&f, in.c_str(), L"rb") != 0) {
        f = nullptr;
    }
#else
    f = std::fopen(in.c_str(), "rb");
#endif
    if (f == nullptr) {
        return std::nullopt;
    }
    std::byte head[18]{};
    const usize n = std::fread(head, 1, sizeof(head), f);
    std::fclose(f);
    return cmpr::detectFormat(cmpr::ConstByteSpan(head, n));
}

int cmdDecompress(const Args& a) {
    requirePositional(a, 2);
    const fs::path in = fs::path(a.positional[0]);
    const fs::path out = fs::path(a.positional[1]);
    cmpr::DecompressionOptions opts;
    if (a.codec) {
        opts.format = parseCodec(*a.codec);
    } else if (auto sniffed = sniffFile(in)) {
        opts.format = *sniffed;
    } else if (auto ext = formatFromExtension(in)) {
        opts.format = *ext;
    } else {
        std::fprintf(stderr, "compressoryta-cli: cannot detect the format of '%s'; use --codec\n",
                     in.string().c_str());
        return 1;
    }
    opts.allowConcatenated = !a.singleFrame;
    opts.allowTrailingData = a.allowTrailing;
    opts.limits = cmpr::ResourceLimits::forFiles();
    if (a.maxOutput) {
        opts.limits.maxOutputSize = *a.maxOutput;
    }
    auto r = cmpr::decompressFile(in, out, opts, fileOptions(a));
    if (!r) {
        return fail(r.error());
    }
    if (!a.quiet) {
        std::printf("%s: %s -> %s (%s), %llu frame(s), %.3f s, %.1f MiB/s\n",
                    std::string(cmpr::formatName(r->format)).c_str(), humanSize(r->inputSize).c_str(),
                    humanSize(r->outputSize).c_str(), out.filename().string().c_str(),
                    static_cast<unsigned long long>(r->frameCount), r->seconds,
                    r->seconds > 0 ? static_cast<double>(r->outputSize) / r->seconds / static_cast<double>(cmpr::kMiB)
                                   : 0.0);
    }
    return 0;
}

std::optional<std::vector<std::byte>> readWhole(const fs::path& p) {
    std::FILE* f = nullptr;
#if defined(_WIN32)
    if (_wfopen_s(&f, p.c_str(), L"rb") != 0) {
        f = nullptr;
    }
#else
    f = std::fopen(p.c_str(), "rb");
#endif
    if (f == nullptr) {
        return std::nullopt;
    }
    std::vector<std::byte> data;
    std::byte buf[1 << 16];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        data.insert(data.end(), buf, buf + n);
    }
    const bool err = std::ferror(f) != 0;
    std::fclose(f);
    if (err) {
        return std::nullopt;
    }
    return data;
}

int cmdInfo(const Args& a) {
    requirePositional(a, 1);
    const fs::path in = fs::path(a.positional[0]);
    std::error_code ec;
    const auto size = fs::file_size(in, ec);
    if (ec) {
        std::fprintf(stderr, "compressoryta-cli: cannot open '%s'\n", in.string().c_str());
        return 1;
    }
    std::optional<cmpr::CompressionFormat> f;
    if (a.codec) {
        f = parseCodec(*a.codec);
    } else {
        f = sniffFile(in);
        if (!f) {
            f = formatFromExtension(in);
        }
    }
    std::printf("file:            %s\n", in.string().c_str());
    std::printf("size:            %llu bytes\n", static_cast<unsigned long long>(size));
    if (!f) {
        std::printf("format:          unknown (no magic number recognised)\n");
        return 0;
    }
    std::printf("format:          %s%s\n", std::string(cmpr::formatName(*f)).c_str(),
                a.codec ? " (from --codec)" : "");
    if (!cmpr::isFormatSupported(*f)) {
        std::printf("note:            this codec is not compiled into this build\n");
        return 0;
    }
    auto data = readWhole(in);
    if (!data) {
        std::fprintf(stderr, "compressoryta-cli: cannot read '%s'\n", in.string().c_str());
        return 1;
    }
    auto cs = cmpr::getContentSize(*f, cmpr::ConstByteSpan(data->data(), data->size()));
    if (cs && cs->known) {
        std::printf("content size:    %llu bytes (from header)\n", static_cast<unsigned long long>(cs->size));
    } else if (cs) {
        std::printf("content size:    not recorded in header\n");
    }
    // 실제 해제해서 검증 (출력은 버린다)
    cmpr::DecompressionOptions d;
    d.format = *f;
    d.limits = cmpr::ResourceLimits::forFiles();
    auto ds = cmpr::DecompressionStream::create(d);
    if (!ds) {
        std::printf("verify:          not available (%s)\n", ds.error().describe().c_str());
        return 0;
    }
    std::vector<std::byte> sink(1 << 20);
    usize pos = 0;
    for (;;) {
        auto st = ds->update(cmpr::ConstByteSpan(data->data() + pos, data->size() - pos), sink);
        if (!st) {
            std::printf("verify:          FAILED - %s\n", st.error().describe().c_str());
            return 1;
        }
        pos += st->bytesConsumed;
        if (st->status != cmpr::StreamStatus::NeedOutput && (pos == data->size() || st->bytesConsumed == 0)) {
            break;
        }
    }
    auto fin = ds->finish();
    if (!fin) {
        std::printf("verify:          FAILED - %s\n", fin.error().describe().c_str());
        return 1;
    }
    cmpr::CompressionResult cr{*f, 0, fin->outputSize, fin->inputConsumed};
    std::printf("frames:          %llu\n", static_cast<unsigned long long>(fin->frameCount));
    std::printf("decoded size:    %llu bytes\n", static_cast<unsigned long long>(fin->outputSize));
    std::printf("ratio:           %.3f (space saving %.2f%%)\n", cr.compressionRatio(), cr.spaceSavingPercent());
    std::printf("verify:          OK\n");
    return 0;
}

int cmdChecksum(const Args& a) {
    requirePositional(a, 1);
    auto type = cmpr::ChecksumType::Crc32;
    if (a.checksumType) {
        const auto t = cmpr::checksumFromName(*a.checksumType);
        if (!t || *t == cmpr::ChecksumType::None) {
            usageError(std::format("unknown checksum type '{}'", *a.checksumType));
        }
        type = *t;
    }
    auto data = readWhole(fs::path(a.positional[0]));
    if (!data) {
        std::fprintf(stderr, "compressoryta-cli: cannot read '%s'\n", a.positional[0].c_str());
        return 1;
    }
    auto v = cmpr::computeChecksum(type, cmpr::ConstByteSpan(data->data(), data->size()));
    if (!v) {
        return fail(v.error());
    }
    const bool wide = type == cmpr::ChecksumType::Xxh64 || type == cmpr::ChecksumType::Xxh3_64;
    std::printf(wide ? "%016llx  %s\n" : "%08llx  %s\n", static_cast<unsigned long long>(*v),
                a.positional[0].c_str());
    return 0;
}

int cmdListCodecs() {
    std::printf("%-10s %-24s %-8s %-8s %-16s %-9s %s\n", "name", "format", "library", "version", "levels",
                "ext", "capabilities");
    for (const auto& c : cmpr::availableCodecs()) {
        std::string caps;
        auto add = [&](bool on, std::string_view s) {
            if (on) {
                caps += caps.empty() ? "" : ",";
                caps += s;
            }
        };
        add(c.capabilities.streaming, "streaming");
        add(c.capabilities.hasMagic, "magic");
        add(c.capabilities.contentSizeField, "content-size");
        add(c.capabilities.nativeChecksum, c.capabilities.checksumOptional ? "checksum(opt)" : "checksum");
        add(c.capabilities.concatenation, "concat");
        add(c.capabilities.requiresKnownSize, "needs-size");
        std::printf("%-10s %-24s %-8s %-8s %-16s %-9s %s\n", std::string(c.name).c_str(),
                    std::string(c.displayName).c_str(), std::string(c.library).c_str(),
                    std::string(c.libraryVersion).c_str(),
                    std::format("{}..{} ({})", c.minLevel, c.maxLevel, c.defaultLevel).c_str(),
                    std::string(c.fileExtension).c_str(), caps.c_str());
    }
    return 0;
}

int cmdBenchmark(const Args& a) {
    requirePositional(a, 1);
    auto data = readWhole(fs::path(a.positional[0]));
    if (!data) {
        std::fprintf(stderr, "compressoryta-cli: cannot read '%s'\n", a.positional[0].c_str());
        return 1;
    }
    std::vector<cmpr::CompressionFormat> formats;
    if (a.codec) {
        std::string_view list = *a.codec;
        while (!list.empty()) {
            const auto comma = list.find(',');
            formats.push_back(parseCodec(list.substr(0, comma)));
            list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        }
    } else {
        for (const auto& c : cmpr::availableCodecs()) {
            formats.push_back(c.format);
        }
    }
    const cmpr::u64 size = data->size();
    const int iterations = a.iterations > 0 ? a.iterations
                                            : static_cast<int>(std::clamp<cmpr::u64>(
                                                  (64 * cmpr::kMiB) / std::max<cmpr::u64>(size, 1), 1, 50));
    cmpr::CompressionContext ctx;
    if (a.json) {
        std::printf("[\n");
    } else {
        std::printf("input: %s (%s), %d iteration(s), best time per direction\n", a.positional[0].c_str(),
                    humanSize(size).c_str(), iterations);
        std::printf("%-10s %6s %14s %9s %9s %12s %12s\n", "codec", "level", "compressed", "ratio", "saving%",
                    "comp MiB/s", "decomp MiB/s");
    }
    bool first = true;
    for (const auto f : formats) {
        cmpr::CompressionOptions co;
        co.format = f;
        co.level = a.level;
        co.limits = cmpr::ResourceLimits::unlimited();
        auto bound = cmpr::compressBound(f, size, co);
        if (!bound) {
            return fail(bound.error());
        }
        std::vector<std::byte> packed(static_cast<usize>(*bound));
        std::vector<std::byte> plain(static_cast<usize>(size));
        double bestC = 1e300;
        double bestD = 1e300;
        cmpr::CompressionResult info;
        for (int i = 0; i < iterations; ++i) {
            const auto t0 = std::chrono::steady_clock::now();
            auto r = ctx.compress(cmpr::ConstByteSpan(data->data(), data->size()), packed, co);
            const auto t1 = std::chrono::steady_clock::now();
            if (!r) {
                return fail(r.error());
            }
            info = *r;
            bestC = std::min(bestC, std::chrono::duration<double>(t1 - t0).count());
        }
        cmpr::DecompressionOptions d;
        d.format = f;
        d.expectedSize = size;
        d.limits = cmpr::ResourceLimits::unlimited();
        for (int i = 0; i < iterations; ++i) {
            const auto t0 = std::chrono::steady_clock::now();
            auto r = ctx.decompress(cmpr::ConstByteSpan(packed.data(), static_cast<usize>(info.outputSize)), plain, d);
            const auto t1 = std::chrono::steady_clock::now();
            if (!r) {
                return fail(r.error());
            }
            bestD = std::min(bestD, std::chrono::duration<double>(t1 - t0).count());
        }
        if (plain != *data) {
            std::fprintf(stderr, "compressoryta-cli: round trip mismatch for %s\n",
                         std::string(cmpr::formatName(f)).c_str());
            return 1;
        }
        const double mib = static_cast<double>(size) / static_cast<double>(cmpr::kMiB);
        const double cMBs = bestC > 0 ? mib / bestC : 0.0;
        const double dMBs = bestD > 0 ? mib / bestD : 0.0;
        if (a.json) {
            std::printf("%s  {\"codec\":\"%s\",\"level\":%d,\"original\":%llu,\"compressed\":%llu,\"ratio\":%.4f,"
                        "\"saving_percent\":%.3f,\"compress_mib_s\":%.2f,\"decompress_mib_s\":%.2f}",
                        first ? "" : ",\n", std::string(cmpr::formatName(f)).c_str(), info.level,
                        static_cast<unsigned long long>(size), static_cast<unsigned long long>(info.outputSize),
                        info.compressionRatio(), info.spaceSavingPercent(), cMBs, dMBs);
        } else {
            std::printf("%-10s %6d %14llu %9.3f %9.2f %12.1f %12.1f\n", std::string(cmpr::formatName(f)).c_str(),
                        info.level, static_cast<unsigned long long>(info.outputSize), info.compressionRatio(),
                        info.spaceSavingPercent(), cMBs, dMBs);
        }
        first = false;
    }
    if (a.json) {
        std::printf("\n]\n");
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const Args a = parseArgs(argc, argv);
    if (a.command == "compress") {
        return cmdCompress(a);
    }
    if (a.command == "decompress") {
        return cmdDecompress(a);
    }
    if (a.command == "info") {
        return cmdInfo(a);
    }
    if (a.command == "benchmark") {
        return cmdBenchmark(a);
    }
    if (a.command == "checksum") {
        return cmdChecksum(a);
    }
    if (a.command == "list-codecs") {
        return cmdListCodecs();
    }
    if (a.command == "version" || a.command == "--version") {
        const auto v = cmpr::libraryVersion();
        std::printf("compressoryta-cli %.*s (commit %.*s, C ABI %u)\n", static_cast<int>(v.string.size()),
                    v.string.data(), static_cast<int>(v.gitCommit.size()), v.gitCommit.data(), v.cAbiVersion);
        for (const auto& c : cmpr::availableCodecs()) {
            std::printf("  %-10s %.*s %.*s\n", std::string(c.name).c_str(), static_cast<int>(c.library.size()),
                        c.library.data(), static_cast<int>(c.libraryVersion.size()), c.libraryVersion.data());
        }
        return 0;
    }
    if (a.command == "help" || a.command == "--help" || a.command == "-h") {
        printUsage();
        return 0;
    }
    usageError(std::format("unknown command '{}'", a.command));
}
