// C ABI — C++ API 위의 얇은 계층. 모든 진입점은 예외를 잡아 cmpr_status 로 바꾼다.

#include <compressoryta/c_api/compressoryta.h>

#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;

static_assert(static_cast<int>(cmpr::ErrorCode::InternalError) == CMPR_ERROR_INTERNAL, "C ABI status mismatch");
static_assert(static_cast<int>(cmpr::ErrorCode::InvalidState) == CMPR_ERROR_INVALID_STATE, "C ABI status mismatch");
static_assert(static_cast<cmpr_format>(cmpr::CompressionFormat::Gzip) == CMPR_FORMAT_GZIP, "C ABI format mismatch");
static_assert(static_cast<cmpr_profile>(cmpr::CompressionProfile::Auto) == CMPR_PROFILE_AUTO, "C ABI profile mismatch");
static_assert(static_cast<cmpr_checksum_type>(cmpr::ChecksumType::Xxh3_64) == CMPR_CHECKSUM_XXH3_64, "C ABI checksum mismatch");
static_assert(static_cast<cmpr_stream_status>(cmpr::StreamStatus::Error) == CMPR_STREAM_ERROR, "C ABI stream status mismatch");

struct cmpr_context {
    cmpr_allocator allocator{};
    std::optional<cmpr::CompressionContext> ctx;
};

struct cmpr_stream {
    cmpr_allocator allocator{};
    std::optional<cmpr::CompressionStream> compressor;
    std::optional<cmpr::DecompressionStream> decompressor;
};

namespace {

thread_local std::string tLastError;

cmpr_status setError(cmpr::ErrorCode code, std::string message) {
    tLastError = std::move(message);
    return static_cast<cmpr_status>(code);
}

cmpr_status fail(const cmpr::Error& e) { return setError(e.code, e.describe()); }

template <class F>
cmpr_status guard(F&& f) noexcept {
    try {
        tLastError.clear();
        return f();
    } catch (const std::bad_alloc&) {
        return setError(cmpr::ErrorCode::OutOfMemory, "OutOfMemory: memory allocation failed");
    } catch (const std::exception& e) {
        try {
            return setError(cmpr::ErrorCode::InternalError, std::string("InternalError: ") + e.what());
        } catch (...) {
            return CMPR_ERROR_INTERNAL;
        }
    } catch (...) {
        return CMPR_ERROR_INTERNAL;
    }
}

cmpr_status invalid(const char* message) { return setError(cmpr::ErrorCode::InvalidArgument, std::string("InvalidArgument: ") + message); }

// struct_size 로 버전을 맞춘다: 아는 크기만큼 복사하고 나머지는 기본값
template <class T>
bool readVersioned(const T* in, T& out) noexcept {
    if (in == nullptr || in->struct_size < 2 * sizeof(uint32_t)) {
        return false;
    }
    const size_t n = in->struct_size < sizeof(T) ? in->struct_size : sizeof(T);
    std::memcpy(&out, in, n);
    out.struct_size = static_cast<uint32_t>(sizeof(T));
    return true;
}

void* adaptAllocate(void* user, size_t size) {
    auto* a = static_cast<cmpr_allocator*>(user);
    return a->allocate(a->user_data, size);
}
void adaptDeallocate(void* user, void* p) {
    auto* a = static_cast<cmpr_allocator*>(user);
    a->deallocate(a->user_data, p);
}

// cmpr_allocator → C++ Allocator (holder 의 주소가 고정되어 있어야 한다)
bool toAllocator(cmpr_allocator* holder, cmpr::Allocator& out) {
    if (holder->allocate == nullptr && holder->deallocate == nullptr) {
        out = {};
        return true;
    }
    if (holder->allocate == nullptr || holder->deallocate == nullptr) {
        return false;
    }
    out.allocate = adaptAllocate;
    out.deallocate = adaptDeallocate;
    out.userData = holder;
    return true;
}

cmpr::ResourceLimits toLimits(const cmpr_limits& l) {
    cmpr::ResourceLimits r;
    r.maxInputSize = l.max_input_size;
    r.maxOutputSize = l.max_output_size;
    r.maxMemoryUsage = l.max_memory_usage;
    r.maxWindowSize = l.max_window_size;
    r.maxFrameCount = l.max_frame_count;
    r.maxCompressionRatio = l.max_compression_ratio;
    return r;
}

bool toCompressOptions(const cmpr_compress_options* in, cmpr::CompressionOptions& out) {
    cmpr_compress_options o;
    cmpr_compress_options_init(&o, CMPR_FORMAT_ZSTD);
    if (!readVersioned(in, o)) {
        return false;
    }
    out.format = static_cast<cmpr::CompressionFormat>(o.format);
    if ((o.flags & CMPR_FLAG_DEFAULT_LEVEL) == 0) {
        out.level = o.level;
    } else {
        out.level.reset();
    }
    out.includeChecksum = (o.flags & CMPR_FLAG_CHECKSUM) != 0;
    out.storeContentSize = (o.flags & CMPR_FLAG_NO_CONTENT_SIZE) == 0;
    out.limits = toLimits(o.limits);
    return true;
}

bool toDecompressOptions(const cmpr_decompress_options* in, cmpr::DecompressionOptions& out) {
    cmpr_decompress_options o;
    cmpr_decompress_options_init(&o, CMPR_FORMAT_ZSTD);
    if (!readVersioned(in, o)) {
        return false;
    }
    out.format = static_cast<cmpr::CompressionFormat>(o.format);
    out.allowConcatenated = (o.flags & CMPR_DFLAG_SINGLE_FRAME) == 0;
    out.allowTrailingData = (o.flags & CMPR_DFLAG_ALLOW_TRAILING) != 0;
    if ((o.flags & CMPR_DFLAG_EXPECTED_SIZE) != 0) {
        out.expectedSize = o.expected_size;
    }
    if (o.checksum_type != CMPR_CHECKSUM_NONE) {
        out.expectedChecksum = cmpr::ChecksumSpec{static_cast<cmpr::ChecksumType>(o.checksum_type), o.checksum_value};
    }
    out.limits = toLimits(o.limits);
    return true;
}

cmpr::ConstByteSpan inSpan(const void* p, size_t n) { return {static_cast<const std::byte*>(p), n}; }
cmpr::ByteSpan outSpan(void* p, size_t n) { return {static_cast<std::byte*>(p), n}; }

const char* cstr(std::string_view s) { return s.empty() ? "" : s.data(); }

// 결과를 malloc 버퍼로 넘긴다 (cmpr_free_buffer = free)
cmpr_status handOver(const std::vector<std::byte>& data, void** outData, size_t* outSize) {
    void* p = std::malloc(data.empty() ? 1 : data.size());
    if (p == nullptr) {
        return setError(cmpr::ErrorCode::OutOfMemory, "OutOfMemory: result buffer allocation failed");
    }
    if (!data.empty()) {
        std::memcpy(p, data.data(), data.size());
    }
    *outData = p;
    *outSize = data.size();
    return CMPR_OK;
}

} // namespace

namespace {
template <class F>
cmpr_status withContext(cmpr_context* context, F&& f) {
    if (context != nullptr) {
        return f(*context->ctx);
    }
    cmpr::CompressionContext temp;
    return f(temp);
}
} // namespace

extern "C" {

uint32_t CMPR_CALL cmpr_get_version(void) {
    return (COMPRESSORYTA_VERSION_MAJOR << 16) | (COMPRESSORYTA_VERSION_MINOR << 8) | COMPRESSORYTA_VERSION_PATCH;
}

const char* CMPR_CALL cmpr_get_version_string(void) { return COMPRESSORYTA_VERSION_STRING; }

uint32_t CMPR_CALL cmpr_get_abi_version(void) { return CMPR_C_ABI_VERSION; }

const char* CMPR_CALL cmpr_get_error_message(cmpr_status status) {
    switch (status) {
    case CMPR_OK: return "OK";
    case CMPR_ERROR_UNKNOWN: return "unknown error";
    case CMPR_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case CMPR_ERROR_UNSUPPORTED_FORMAT: return "format not supported by this build";
    case CMPR_ERROR_UNSUPPORTED_OPERATION: return "operation not supported for this format";
    case CMPR_ERROR_BUFFER_TOO_SMALL: return "output buffer too small";
    case CMPR_ERROR_CORRUPTED_DATA: return "corrupted or invalid compressed data";
    case CMPR_ERROR_TRUNCATED_INPUT: return "compressed data is truncated";
    case CMPR_ERROR_CHECKSUM_MISMATCH: return "checksum mismatch";
    case CMPR_ERROR_LIMIT_EXCEEDED: return "resource limit exceeded";
    case CMPR_ERROR_OUT_OF_MEMORY: return "out of memory";
    case CMPR_ERROR_IO: return "I/O error";
    case CMPR_ERROR_FILE_EXISTS: return "output file already exists";
    case CMPR_ERROR_NOT_FOUND: return "file not found";
    case CMPR_ERROR_CANCELLED: return "operation cancelled";
    case CMPR_ERROR_INVALID_STATE: return "invalid state for this operation";
    case CMPR_ERROR_INTERNAL: return "internal error";
    default: return "unrecognized status code";
    }
}

const char* CMPR_CALL cmpr_get_last_error_detail(void) { return tLastError.c_str(); }

uint32_t CMPR_CALL cmpr_get_codec_count(void) { return static_cast<uint32_t>(cmpr::availableCodecs().size()); }

cmpr_status CMPR_CALL cmpr_get_codec_info(uint32_t index, cmpr_codec_info* info) {
    return guard([&]() -> cmpr_status {
        if (info == nullptr || info->struct_size < sizeof(uint32_t) * 2) {
            return invalid("info is NULL or info->struct_size is not set");
        }
        const auto codecs = cmpr::availableCodecs();
        if (index >= codecs.size()) {
            return invalid("codec index out of range");
        }
        const cmpr::CodecInfo& c = codecs[index];
        cmpr_codec_info r;
        std::memset(&r, 0, sizeof(r));
        r.struct_size = static_cast<uint32_t>(sizeof(r));
        r.format = static_cast<cmpr_format>(c.format);
        r.algorithm = static_cast<uint32_t>(c.algorithm);
        r.min_level = c.minLevel;
        r.max_level = c.maxLevel;
        r.default_level = c.defaultLevel;
        const auto& k = c.capabilities;
        r.capabilities = (k.streaming ? CMPR_CAP_STREAMING : 0u) | (k.selfDelimiting ? CMPR_CAP_SELF_DELIMITING : 0u) |
                         (k.hasMagic ? CMPR_CAP_MAGIC : 0u) | (k.contentSizeField ? CMPR_CAP_CONTENT_SIZE : 0u) |
                         (k.nativeChecksum ? CMPR_CAP_NATIVE_CHECKSUM : 0u) |
                         (k.checksumOptional ? CMPR_CAP_CHECKSUM_OPTIONAL : 0u) |
                         (k.concatenation ? CMPR_CAP_CONCATENATION : 0u) |
                         (k.requiresKnownSize ? CMPR_CAP_REQUIRES_KNOWN_SIZE : 0u);
        r.name = cstr(c.name);
        r.display_name = cstr(c.displayName);
        r.library = cstr(c.library);
        r.library_version = cstr(c.libraryVersion);
        r.file_extension = cstr(c.fileExtension);
        const size_t n = info->struct_size < sizeof(r) ? info->struct_size : sizeof(r);
        const uint32_t callerSize = info->struct_size;
        std::memcpy(info, &r, n);
        info->struct_size = callerSize < sizeof(r) ? callerSize : static_cast<uint32_t>(sizeof(r));
        return CMPR_OK;
    });
}

int CMPR_CALL cmpr_is_codec_supported(cmpr_format format) {
    const auto f = cmpr::formatFromId(format);
    return f && cmpr::isFormatSupported(*f) ? 1 : 0;
}

cmpr_status CMPR_CALL cmpr_detect_format(const void* data, size_t size, cmpr_format* out_format) {
    return guard([&]() -> cmpr_status {
        if ((data == nullptr && size != 0) || out_format == nullptr) {
            return invalid("NULL pointer");
        }
        const auto f = cmpr::detectFormat(inSpan(data, size));
        if (!f) {
            return setError(cmpr::ErrorCode::UnsupportedFormat, "UnsupportedFormat: no known magic number");
        }
        *out_format = static_cast<cmpr_format>(*f);
        return CMPR_OK;
    });
}

void CMPR_CALL cmpr_limits_init(cmpr_limits* limits) {
    if (limits == nullptr) {
        return;
    }
    const cmpr::ResourceLimits d;
    limits->max_input_size = d.maxInputSize;
    limits->max_output_size = d.maxOutputSize;
    limits->max_memory_usage = d.maxMemoryUsage;
    limits->max_window_size = d.maxWindowSize;
    limits->max_frame_count = d.maxFrameCount;
    limits->max_compression_ratio = d.maxCompressionRatio;
}

void CMPR_CALL cmpr_compress_options_init(cmpr_compress_options* options, cmpr_format format) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<uint32_t>(sizeof(*options));
    options->format = format;
    options->level = 0;
    options->flags = CMPR_FLAG_DEFAULT_LEVEL;
    cmpr_limits_init(&options->limits);
}

void CMPR_CALL cmpr_decompress_options_init(cmpr_decompress_options* options, cmpr_format format) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<uint32_t>(sizeof(*options));
    options->format = format;
    options->checksum_type = CMPR_CHECKSUM_NONE;
    cmpr_limits_init(&options->limits);
}

cmpr_status CMPR_CALL cmpr_compress_options_from_profile(cmpr_profile profile, cmpr_compress_options* options) {
    return guard([&]() -> cmpr_status {
        if (options == nullptr) {
            return invalid("options is NULL");
        }
        auto o = cmpr::optionsForProfile(static_cast<cmpr::CompressionProfile>(profile));
        if (!o) {
            return fail(o.error());
        }
        cmpr_compress_options_init(options, static_cast<cmpr_format>(o->format));
        options->level = o->level.value_or(0);
        options->flags = (o->level ? 0u : CMPR_FLAG_DEFAULT_LEVEL) | (o->includeChecksum ? CMPR_FLAG_CHECKSUM : 0u);
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_create_context(const cmpr_context_options* options, cmpr_context** out_context) {
    return guard([&]() -> cmpr_status {
        if (out_context == nullptr) {
            return invalid("out_context is NULL");
        }
        *out_context = nullptr;
        cmpr_context_options o{};
        o.struct_size = sizeof(o);
        if (options != nullptr && !readVersioned(options, o)) {
            return invalid("options->struct_size is not set");
        }
        auto* h = new cmpr_context();
        h->allocator = o.allocator;
        cmpr::ContextOptions co;
        if (!toAllocator(&h->allocator, co.allocator)) {
            delete h;
            return invalid("allocator must set both allocate and deallocate (or neither)");
        }
        h->ctx.emplace(co);
        *out_context = h;
        return CMPR_OK;
    });
}

void CMPR_CALL cmpr_destroy_context(cmpr_context* context) { delete context; }

cmpr_status CMPR_CALL cmpr_compress_bound(cmpr_format format, uint64_t input_size, uint64_t* out_bound) {
    return guard([&]() -> cmpr_status {
        if (out_bound == nullptr) {
            return invalid("out_bound is NULL");
        }
        auto b = cmpr::compressBound(static_cast<cmpr::CompressionFormat>(format), input_size);
        if (!b) {
            return fail(b.error());
        }
        *out_bound = *b;
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_compress(cmpr_context* context, const cmpr_compress_options* options, const void* src,
                                    size_t src_size, void* dst, size_t dst_capacity, size_t* out_written) {
    return guard([&]() -> cmpr_status {
        if ((src == nullptr && src_size != 0) || (dst == nullptr && dst_capacity != 0) || out_written == nullptr) {
            return invalid("NULL pointer");
        }
        *out_written = 0;
        cmpr::CompressionOptions o;
        if (!toCompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        return withContext(context, [&](cmpr::CompressionContext& ctx) -> cmpr_status {
            auto r = ctx.compress(inSpan(src, src_size), outSpan(dst, dst_capacity), o);
            if (!r) {
                return fail(r.error());
            }
            *out_written = static_cast<size_t>(r->outputSize);
            return CMPR_OK;
        });
    });
}

cmpr_status CMPR_CALL cmpr_compress_alloc(cmpr_context* context, const cmpr_compress_options* options, const void* src,
                                          size_t src_size, void** out_data, size_t* out_size) {
    return guard([&]() -> cmpr_status {
        if ((src == nullptr && src_size != 0) || out_data == nullptr || out_size == nullptr) {
            return invalid("NULL pointer");
        }
        *out_data = nullptr;
        *out_size = 0;
        cmpr::CompressionOptions o;
        if (!toCompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        return withContext(context, [&](cmpr::CompressionContext& ctx) -> cmpr_status {
            auto r = ctx.compress(inSpan(src, src_size), o);
            if (!r) {
                return fail(r.error());
            }
            return handOver(*r, out_data, out_size);
        });
    });
}

cmpr_status CMPR_CALL cmpr_decompress(cmpr_context* context, const cmpr_decompress_options* options, const void* src,
                                      size_t src_size, void* dst, size_t dst_capacity, size_t* out_written) {
    return guard([&]() -> cmpr_status {
        if ((src == nullptr && src_size != 0) || (dst == nullptr && dst_capacity != 0) || out_written == nullptr) {
            return invalid("NULL pointer");
        }
        *out_written = 0;
        cmpr::DecompressionOptions o;
        if (!toDecompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        return withContext(context, [&](cmpr::CompressionContext& ctx) -> cmpr_status {
            auto r = ctx.decompress(inSpan(src, src_size), outSpan(dst, dst_capacity), o);
            if (!r) {
                return fail(r.error());
            }
            *out_written = static_cast<size_t>(r->outputSize);
            return CMPR_OK;
        });
    });
}

cmpr_status CMPR_CALL cmpr_decompress_alloc(cmpr_context* context, const cmpr_decompress_options* options,
                                            const void* src, size_t src_size, void** out_data, size_t* out_size) {
    return guard([&]() -> cmpr_status {
        if ((src == nullptr && src_size != 0) || out_data == nullptr || out_size == nullptr) {
            return invalid("NULL pointer");
        }
        *out_data = nullptr;
        *out_size = 0;
        cmpr::DecompressionOptions o;
        if (!toDecompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        return withContext(context, [&](cmpr::CompressionContext& ctx) -> cmpr_status {
            auto r = ctx.decompress(inSpan(src, src_size), o);
            if (!r) {
                return fail(r.error());
            }
            return handOver(*r, out_data, out_size);
        });
    });
}

void CMPR_CALL cmpr_free_buffer(void* data) { std::free(data); }

cmpr_status CMPR_CALL cmpr_get_original_size(cmpr_format format, const void* src, size_t src_size, uint64_t* out_size,
                                             int* out_known) {
    return guard([&]() -> cmpr_status {
        if ((src == nullptr && src_size != 0) || out_size == nullptr || out_known == nullptr) {
            return invalid("NULL pointer");
        }
        auto r = cmpr::getContentSize(static_cast<cmpr::CompressionFormat>(format), inSpan(src, src_size));
        if (!r) {
            return fail(r.error());
        }
        *out_known = r->known ? 1 : 0;
        *out_size = r->size;
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_create_stream(const cmpr_compress_options* options, const cmpr_allocator* allocator,
                                         cmpr_stream** out_stream) {
    return guard([&]() -> cmpr_status {
        if (out_stream == nullptr) {
            return invalid("out_stream is NULL");
        }
        *out_stream = nullptr;
        cmpr::CompressionOptions o;
        if (!toCompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        auto* h = new cmpr_stream();
        if (allocator != nullptr) {
            h->allocator = *allocator;
        }
        cmpr::StreamOptions so;
        if (!toAllocator(&h->allocator, so.allocator)) {
            delete h;
            return invalid("allocator must set both allocate and deallocate (or neither)");
        }
        auto s = cmpr::CompressionStream::create(o, so);
        if (!s) {
            delete h;
            return fail(s.error());
        }
        h->compressor.emplace(std::move(*s));
        *out_stream = h;
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_create_decompress_stream(const cmpr_decompress_options* options,
                                                    const cmpr_allocator* allocator, cmpr_stream** out_stream) {
    return guard([&]() -> cmpr_status {
        if (out_stream == nullptr) {
            return invalid("out_stream is NULL");
        }
        *out_stream = nullptr;
        cmpr::DecompressionOptions o;
        if (!toDecompressOptions(options, o)) {
            return invalid("options is NULL or options->struct_size is not set");
        }
        auto* h = new cmpr_stream();
        if (allocator != nullptr) {
            h->allocator = *allocator;
        }
        cmpr::StreamOptions so;
        if (!toAllocator(&h->allocator, so.allocator)) {
            delete h;
            return invalid("allocator must set both allocate and deallocate (or neither)");
        }
        auto s = cmpr::DecompressionStream::create(o, so);
        if (!s) {
            delete h;
            return fail(s.error());
        }
        h->decompressor.emplace(std::move(*s));
        *out_stream = h;
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_begin_stream(cmpr_stream* stream, uint64_t pledged_size) {
    return guard([&]() -> cmpr_status {
        if (stream == nullptr || !stream->compressor) {
            return invalid("stream is NULL or not a compression stream");
        }
        auto r = stream->compressor->begin(pledged_size);
        return r ? CMPR_OK : fail(r.error());
    });
}

cmpr_status CMPR_CALL cmpr_update_stream(cmpr_stream* stream, const void* src, size_t src_size, size_t* out_consumed,
                                         void* dst, size_t dst_capacity, size_t* out_produced,
                                         cmpr_stream_status* out_status) {
    return guard([&]() -> cmpr_status {
        if (stream == nullptr || (src == nullptr && src_size != 0) || (dst == nullptr && dst_capacity != 0) ||
            out_consumed == nullptr || out_produced == nullptr || out_status == nullptr) {
            return invalid("NULL pointer");
        }
        *out_consumed = *out_produced = 0;
        auto r = stream->compressor ? stream->compressor->update(inSpan(src, src_size), outSpan(dst, dst_capacity))
                                    : stream->decompressor->update(inSpan(src, src_size), outSpan(dst, dst_capacity));
        *out_status = CMPR_STREAM_ERROR;
        if (!r) {
            return fail(r.error());
        }
        *out_consumed = r->bytesConsumed;
        *out_produced = r->bytesProduced;
        *out_status = static_cast<cmpr_stream_status>(r->status);
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_flush_stream(cmpr_stream* stream, void* dst, size_t dst_capacity, size_t* out_produced,
                                        cmpr_stream_status* out_status) {
    return guard([&]() -> cmpr_status {
        if (stream == nullptr || (dst == nullptr && dst_capacity != 0) || out_produced == nullptr ||
            out_status == nullptr) {
            return invalid("NULL pointer");
        }
        if (!stream->compressor) {
            return setError(cmpr::ErrorCode::UnsupportedOperation,
                            "UnsupportedOperation: flush is only defined for compression streams");
        }
        *out_produced = 0;
        *out_status = CMPR_STREAM_ERROR;
        auto r = stream->compressor->flush(outSpan(dst, dst_capacity));
        if (!r) {
            return fail(r.error());
        }
        *out_produced = r->bytesProduced;
        *out_status = static_cast<cmpr_stream_status>(r->status);
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_finish_stream(cmpr_stream* stream, void* dst, size_t dst_capacity, size_t* out_produced,
                                         cmpr_stream_status* out_status) {
    return guard([&]() -> cmpr_status {
        if (stream == nullptr || (dst == nullptr && dst_capacity != 0) || out_produced == nullptr ||
            out_status == nullptr) {
            return invalid("NULL pointer");
        }
        *out_produced = 0;
        *out_status = CMPR_STREAM_ERROR;
        if (stream->compressor) {
            auto r = stream->compressor->finish(outSpan(dst, dst_capacity));
            if (!r) {
                return fail(r.error());
            }
            *out_produced = r->bytesProduced;
            *out_status = static_cast<cmpr_stream_status>(r->status);
            return CMPR_OK;
        }
        auto r = stream->decompressor->finish();
        if (!r) {
            return fail(r.error());
        }
        *out_status = CMPR_STREAM_FINISHED;
        return CMPR_OK;
    });
}

cmpr_status CMPR_CALL cmpr_reset_stream(cmpr_stream* stream) {
    return guard([&]() -> cmpr_status {
        if (stream == nullptr) {
            return invalid("stream is NULL");
        }
        auto r = stream->compressor ? stream->compressor->reset() : stream->decompressor->reset();
        return r ? CMPR_OK : fail(r.error());
    });
}

void CMPR_CALL cmpr_destroy_stream(cmpr_stream* stream) { delete stream; }

cmpr_status CMPR_CALL cmpr_checksum(cmpr_checksum_type type, const void* data, size_t size, uint64_t* out_value) {
    return guard([&]() -> cmpr_status {
        if ((data == nullptr && size != 0) || out_value == nullptr) {
            return invalid("NULL pointer");
        }
        auto r = cmpr::computeChecksum(static_cast<cmpr::ChecksumType>(type), inSpan(data, size));
        if (!r) {
            return fail(r.error());
        }
        *out_value = *r;
        return CMPR_OK;
    });
}

} // extern "C"
