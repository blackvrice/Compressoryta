// 체크섬 구현.
//   CRC32 · CRC32C — slice-by-8 테이블 (컴파일 시점 생성, 외부 의존 없음 — 최소 빌드에서도 동작)
//   Adler-32       — RFC 1950, NMAX 5552 블록 누적
//   XXH32 · XXH64 · XXH3-64 — 내장 xxHash 0.8.x, XXH_INLINE_ALL (이 번역 단위 안에만, 심볼을 내보내지 않는다)
// 하드웨어 가속 (SSE4.2 crc32 · PCLMUL · ARMv8 CRC) 은 0.5.0 / 0.8.0 계획.

#include <array>
#include <bit>
#include <cctype>
#include <cstring>

#define XXH_INLINE_ALL
#define XXH_STATIC_LINKING_ONLY
#include <xxhash/xxhash.h>

#include <compressoryta/checksum/Checksum.hpp>

#include "core/Internal.hpp"

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

namespace {

using Table = std::array<std::array<u32, 256>, 8>;

constexpr Table makeTable(u32 poly) {
    Table t{};
    for (u32 i = 0; i < 256; ++i) {
        u32 c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) != 0 ? (c >> 1) ^ poly : c >> 1;
        }
        t[0][i] = c;
    }
    for (u32 i = 0; i < 256; ++i) {
        for (usize s = 1; s < 8; ++s) {
            t[s][i] = (t[s - 1][i] >> 8) ^ t[0][t[s - 1][i] & 0xFFu];
        }
    }
    return t;
}

constexpr Table kCrc32 = makeTable(0xEDB88320u);
constexpr Table kCrc32c = makeTable(0x82F63B78u);

// state: 반전된 내부 상태 (초기 0xFFFFFFFF)
u32 crcUpdate(const Table& t, u32 state, const u8* p, usize n) noexcept {
    while (n >= 8) {
        u32 lo = 0;
        u32 hi = 0;
        std::memcpy(&lo, p, 4);
        std::memcpy(&hi, p + 4, 4);
        if constexpr (std::endian::native == std::endian::big) {
            lo = std::byteswap(lo);
            hi = std::byteswap(hi);
        }
        lo ^= state;
        state = t[7][lo & 0xFF] ^ t[6][(lo >> 8) & 0xFF] ^ t[5][(lo >> 16) & 0xFF] ^ t[4][lo >> 24] ^
                t[3][hi & 0xFF] ^ t[2][(hi >> 8) & 0xFF] ^ t[1][(hi >> 16) & 0xFF] ^ t[0][hi >> 24];
        p += 8;
        n -= 8;
    }
    while (n-- != 0) {
        state = (state >> 8) ^ t[0][(state ^ *p++) & 0xFF];
    }
    return state;
}

u32 adlerUpdate(u32 adler, const u8* p, usize n) noexcept {
    constexpr u32 kBase = 65521;
    constexpr usize kNmax = 5552;
    u32 a = adler & 0xFFFF;
    u32 b = adler >> 16;
    while (n > 0) {
        usize block = n < kNmax ? n : kNmax;
        n -= block;
        while (block-- != 0) {
            a += *p++;
            b += a;
        }
        a %= kBase;
        b %= kBase;
    }
    return (b << 16) | a;
}

bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (usize i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

const u8* bytes(ConstByteSpan s) noexcept { return reinterpret_cast<const u8*>(s.data()); }

} // namespace

struct Checksum::State {
    u32 crc = 0xFFFFFFFFu;
    u32 adler = 1;
    XXH32_state_t* x32 = nullptr;
    XXH64_state_t* x64 = nullptr;
    XXH3_state_t* x3 = nullptr;

    ~State() {
        if (x32 != nullptr) {
            XXH32_freeState(x32);
        }
        if (x64 != nullptr) {
            XXH64_freeState(x64);
        }
        if (x3 != nullptr) {
            XXH3_freeState(x3);
        }
    }
};

std::string_view checksumName(ChecksumType type) noexcept {
    switch (type) {
    case ChecksumType::None: return "none";
    case ChecksumType::Crc32: return "crc32";
    case ChecksumType::Crc32c: return "crc32c";
    case ChecksumType::Adler32: return "adler32";
    case ChecksumType::Xxh32: return "xxh32";
    case ChecksumType::Xxh64: return "xxh64";
    case ChecksumType::Xxh3_64: return "xxh3";
    }
    return "unknown";
}

std::optional<ChecksumType> checksumFromName(std::string_view name) noexcept {
    for (u32 i = 0; i <= static_cast<u32>(ChecksumType::Xxh3_64); ++i) {
        const auto t = static_cast<ChecksumType>(i);
        if (iequals(name, checksumName(t))) {
            return t;
        }
    }
    if (iequals(name, "xxh3-64") || iequals(name, "xxh3_64")) {
        return ChecksumType::Xxh3_64;
    }
    if (iequals(name, "adler-32")) {
        return ChecksumType::Adler32;
    }
    return std::nullopt;
}

Result<u64> computeChecksum(ChecksumType type, ConstByteSpan data) {
    switch (type) {
    case ChecksumType::Crc32: return static_cast<u64>(static_cast<u32>(~crcUpdate(kCrc32, 0xFFFFFFFFu, bytes(data), data.size())));
    case ChecksumType::Crc32c: return static_cast<u64>(static_cast<u32>(~crcUpdate(kCrc32c, 0xFFFFFFFFu, bytes(data), data.size())));
    case ChecksumType::Adler32: return static_cast<u64>(adlerUpdate(1, bytes(data), data.size()));
    case ChecksumType::Xxh32: return static_cast<u64>(XXH32(data.data(), data.size(), 0));
    case ChecksumType::Xxh64: return static_cast<u64>(XXH64(data.data(), data.size(), 0));
    case ChecksumType::Xxh3_64: return static_cast<u64>(XXH3_64bits(data.data(), data.size()));
    case ChecksumType::None: return u64{0}; // 체크섬 없음
    }
    return makeError(ErrorCode::InvalidArgument, "checksum type must be one of crc32, crc32c, adler32, xxh32, xxh64, xxh3");
}

Result<Checksum> Checksum::create(ChecksumType type) {
    return detail::guarded([&]() -> Result<Checksum> {
        if (type == ChecksumType::None || static_cast<u32>(type) > static_cast<u32>(ChecksumType::Xxh3_64)) {
            return makeError(ErrorCode::InvalidArgument,
                             "checksum type must be one of crc32, crc32c, adler32, xxh32, xxh64, xxh3");
        }
        auto state = std::make_unique<State>();
        bool ok = true;
        switch (type) {
        case ChecksumType::Xxh32: ok = (state->x32 = XXH32_createState()) != nullptr; break;
        case ChecksumType::Xxh64: ok = (state->x64 = XXH64_createState()) != nullptr; break;
        case ChecksumType::Xxh3_64: ok = (state->x3 = XXH3_createState()) != nullptr; break;
        default: break;
        }
        if (!ok) {
            return makeError(ErrorCode::OutOfMemory, "checksum state allocation failed");
        }
        Checksum c(type, state.release());
        c.reset();
        return c;
    });
}

Checksum::Checksum(Checksum&& other) noexcept : type_(other.type_), state_(other.state_) { other.state_ = nullptr; }

Checksum& Checksum::operator=(Checksum&& other) noexcept {
    if (this != &other) {
        delete state_;
        type_ = other.type_;
        state_ = other.state_;
        other.state_ = nullptr;
    }
    return *this;
}

Checksum::~Checksum() { delete state_; }

void Checksum::reset() noexcept {
    if (state_ == nullptr) {
        return;
    }
    state_->crc = 0xFFFFFFFFu;
    state_->adler = 1;
    if (state_->x32 != nullptr) {
        XXH32_reset(state_->x32, 0);
    }
    if (state_->x64 != nullptr) {
        XXH64_reset(state_->x64, 0);
    }
    if (state_->x3 != nullptr) {
        XXH3_64bits_reset(state_->x3);
    }
}

void Checksum::update(ConstByteSpan data) noexcept {
    if (state_ == nullptr || data.empty()) {
        return;
    }
    switch (type_) {
    case ChecksumType::Crc32: state_->crc = crcUpdate(kCrc32, state_->crc, bytes(data), data.size()); break;
    case ChecksumType::Crc32c: state_->crc = crcUpdate(kCrc32c, state_->crc, bytes(data), data.size()); break;
    case ChecksumType::Adler32: state_->adler = adlerUpdate(state_->adler, bytes(data), data.size()); break;
    case ChecksumType::Xxh32: XXH32_update(state_->x32, data.data(), data.size()); break;
    case ChecksumType::Xxh64: XXH64_update(state_->x64, data.data(), data.size()); break;
    case ChecksumType::Xxh3_64: XXH3_64bits_update(state_->x3, data.data(), data.size()); break;
    case ChecksumType::None: break;
    }
}

u64 Checksum::value() const noexcept {
    if (state_ == nullptr) {
        return 0;
    }
    switch (type_) {
    case ChecksumType::Crc32:
    case ChecksumType::Crc32c: return static_cast<u64>(static_cast<u32>(~state_->crc));
    case ChecksumType::Adler32: return state_->adler;
    case ChecksumType::Xxh32: return XXH32_digest(state_->x32);
    case ChecksumType::Xxh64: return XXH64_digest(state_->x64);
    case ChecksumType::Xxh3_64: return XXH3_64bits_digest(state_->x3);
    case ChecksumType::None: break;
    }
    return 0;
}

} // namespace compressoryta
