#pragma once
// 체크섬 — 우발적인 데이터 손상 검출용. docs/Checksum.md
//
// ★ 일반 체크섬은 보안 기능이 아니다: 송신자 신원이나 악의적인 변조를 증명하지 못한다 (누구나 다시 계산할 수 있다).
//   인증 · 서명 · 암호화는 향후 별도 Cryptography SDK 의 범위다.
//
// 값은 u64 로 돌려준다 (32 비트 알고리즘은 하위 32 비트). 정의:
//   Crc32   — IEEE 802.3 반사 다항식 0xEDB88320, 초기값 · 최종 XOR 0xFFFFFFFF (zlib crc32 · gzip 과 같다)
//   Crc32c  — Castagnoli 반사 다항식 0x82F63B78, 초기값 · 최종 XOR 0xFFFFFFFF (iSCSI · ext4)
//   Adler32 — RFC 1950 (zlib 과 같다), 초기값 1
//   Xxh32 · Xxh64 · Xxh3_64 — xxHash 0.8 (seed 0)
// 스레드 안전: Checksum 객체 하나를 여러 스레드가 동시에 갱신하지 않는다. 서로 다른 객체는 자유.

#include <optional>
#include <string_view>

#include <compressoryta/core/Error.hpp>

namespace compressoryta::inline COMPRESSORYTA_ABI_NAMESPACE {

enum class ChecksumType : u32 {
    None = 0,
    Crc32 = 1,
    Crc32c = 2,
    Adler32 = 3,
    Xxh32 = 4,
    Xxh64 = 5,
    Xxh3_64 = 6,
};

[[nodiscard]] COMPRESSORYTA_API std::string_view checksumName(ChecksumType type) noexcept;
[[nodiscard]] COMPRESSORYTA_API std::optional<ChecksumType> checksumFromName(std::string_view name) noexcept;

// 한 번에 계산. None 은 0, 알 수 없는 값은 InvalidArgument
[[nodiscard]] COMPRESSORYTA_API Result<u64> computeChecksum(ChecksumType type, ConstByteSpan data);

// 스트리밍 계산: update 를 여러 번 불러도 한 번에 계산한 값과 같다.
class COMPRESSORYTA_API Checksum {
public:
    [[nodiscard]] static Result<Checksum> create(ChecksumType type);

    Checksum(Checksum&& other) noexcept;
    Checksum& operator=(Checksum&& other) noexcept;
    Checksum(const Checksum&) = delete;
    Checksum& operator=(const Checksum&) = delete;
    ~Checksum();

    void update(ConstByteSpan data) noexcept;
    [[nodiscard]] u64 value() const noexcept; // 지금까지의 값 (상태를 바꾸지 않는다 — 이어서 update 가능)
    void reset() noexcept;
    [[nodiscard]] ChecksumType type() const noexcept { return type_; }

private:
    struct State;
    Checksum(ChecksumType type, State* state) noexcept : type_(type), state_(state) {}
    ChecksumType type_ = ChecksumType::None;
    State* state_ = nullptr;
};

// 기대 체크섬 (해제 후 검증용)
struct ChecksumSpec {
    ChecksumType type = ChecksumType::None;
    u64 value = 0;
};

} // namespace compressoryta
