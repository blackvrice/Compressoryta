#pragma once
// 시험 공용 도구: 결정적 데이터 생성 · 세는 Allocator · 임시 폴더.

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <compressoryta/Compressoryta.hpp>

namespace cmpr_test {

using namespace compressoryta;
using Bytes = std::vector<std::byte>;

inline Bytes toBytes(std::string_view s) {
    Bytes b(s.size());
    if (!s.empty()) {
        std::memcpy(b.data(), s.data(), s.size());
    }
    return b;
}

inline Bytes randomBytes(usize n, u32 seed = 1) {
    Bytes b(n);
    std::mt19937_64 rng(seed);
    usize i = 0;
    while (i + 8 <= n) {
        const u64 v = rng();
        std::memcpy(b.data() + i, &v, 8);
        i += 8;
    }
    while (i < n) {
        b[i++] = static_cast<std::byte>(rng() & 0xFF);
    }
    return b;
}

inline Bytes repeatedBytes(usize n, std::byte v = std::byte{0x41}) { return Bytes(n, v); }

// 사람이 쓴 문장 비슷한 텍스트 (단어 사전에서 결정적으로 고른다)
inline Bytes textBytes(usize n, u32 seed = 7) {
    static constexpr std::string_view kWords[] = {
        "the",  "compression", "of",     "data",   "stream", "frame",  "block",  "and",     "a",       "sdk",
        "game", "asset",       "packet", "server", "client", "buffer", "memory", "context", "decoder", "encoder",
        "fast", "level",       "ratio",  "zstd",   "lz4",    "gzip",   "zlib",   "chunk",   "window",  "checksum"};
    std::mt19937 rng(seed);
    std::string s;
    s.reserve(n + 16);
    while (s.size() < n) {
        s += kWords[rng() % std::size(kWords)];
        s += (rng() % 13 == 0) ? ".\n" : " ";
    }
    s.resize(n);
    return toBytes(s);
}

inline Bytes jsonBytes(usize n, u32 seed = 11) {
    std::mt19937 rng(seed);
    std::string s = "[";
    int id = 0;
    while (s.size() < n) {
        s += "{\"id\":" + std::to_string(id++) + ",\"name\":\"player_" + std::to_string(rng() % 1000) +
             "\",\"hp\":" + std::to_string(rng() % 100) + ",\"pos\":[" + std::to_string(rng() % 4096) + "," +
             std::to_string(rng() % 4096) + "],\"alive\":" + ((rng() & 1) != 0 ? "true" : "false") + "},";
    }
    s.resize(n);
    return toBytes(s);
}

inline ConstByteSpan span(const Bytes& b) { return {b.data(), b.size()}; }

// 할당 · 해제 수를 세는 Allocator (스레드 안전)
struct CountingAllocator {
    std::atomic<i64> live{0};
    std::atomic<u64> allocations{0};
    std::atomic<u64> deallocations{0};

    static void* allocate(void* user, usize size) {
        auto* self = static_cast<CountingAllocator*>(user);
        void* p = std::malloc(size);
        if (p != nullptr) {
            self->live.fetch_add(1);
            self->allocations.fetch_add(1);
        }
        return p;
    }
    static void deallocate(void* user, void* p) {
        auto* self = static_cast<CountingAllocator*>(user);
        self->live.fetch_sub(1);
        self->deallocations.fetch_add(1);
        std::free(p);
    }
    Allocator get() { return Allocator{&allocate, &deallocate, this}; }
};

// 시험마다 새 임시 폴더 (소멸 시 지운다)
class TempDir {
public:
    explicit TempDir(std::string_view tag) {
        std::random_device rd;
        path_ = std::filesystem::temp_directory_path() /
                ("compressoryta-test-" + std::string(tag) + "-" + std::to_string(rd()) + std::to_string(rd()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    [[nodiscard]] std::filesystem::path operator/(std::string_view name) const { return path_ / name; }

private:
    std::filesystem::path path_;
};

inline void writeFile(const std::filesystem::path& p, const Bytes& b) {
    std::FILE* f = nullptr;
#if defined(_WIN32)
    REQUIRE(_wfopen_s(&f, p.c_str(), L"wb") == 0);
#else
    f = std::fopen(p.c_str(), "wb");
#endif
    REQUIRE(f != nullptr);
    if (!b.empty()) {
        REQUIRE(std::fwrite(b.data(), 1, b.size(), f) == b.size());
    }
    std::fclose(f);
}

inline Bytes readFile(const std::filesystem::path& p) {
    std::FILE* f = nullptr;
#if defined(_WIN32)
    REQUIRE(_wfopen_s(&f, p.c_str(), L"rb") == 0);
#else
    f = std::fopen(p.c_str(), "rb");
#endif
    REQUIRE(f != nullptr);
    Bytes b;
    std::byte buf[65536];
    usize n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        b.insert(b.end(), buf, buf + n);
    }
    std::fclose(f);
    return b;
}

// 이 빌드에서 쓸 수 있는 형식 목록
inline std::vector<CompressionFormat> formats() {
    std::vector<CompressionFormat> v;
    for (const auto& c : availableCodecs()) {
        v.push_back(c.format);
    }
    return v;
}

inline std::vector<CompressionFormat> streamingFormats() {
    std::vector<CompressionFormat> v;
    for (const auto& c : availableCodecs()) {
        if (c.capabilities.streaming) {
            v.push_back(c.format);
        }
    }
    return v;
}

inline DecompressionOptions decompressOptionsFor(CompressionFormat f, usize originalSize) {
    DecompressionOptions d;
    d.format = f;
    if (f == CompressionFormat::Lz4Block) {
        d.expectedSize = originalSize;
    }
    return d;
}

} // namespace cmpr_test
