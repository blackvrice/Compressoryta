// Checksum: 알려진 시험 벡터 · 스트리밍 일치 · 형식 체크섬 검증

#include "TestUtil.hpp"

using namespace cmpr_test;

namespace {

u64 sum(ChecksumType t, std::string_view s) {
    auto r = computeChecksum(t, span(toBytes(s)));
    REQUIRE(r.has_value());
    return *r;
}

} // namespace

TEST_CASE("checksum: known test vectors") {
    // CRC-32/ISO-HDLC, CRC-32C (Castagnoli) 의 표준 check 값 ("123456789")
    CHECK(sum(ChecksumType::Crc32, "123456789") == 0xCBF43926u);
    CHECK(sum(ChecksumType::Crc32c, "123456789") == 0xE3069283u);
    CHECK(sum(ChecksumType::Crc32, "") == 0u);
    CHECK(sum(ChecksumType::Crc32c, "") == 0u);
    // Adler-32 ("Wikipedia" 예제)
    CHECK(sum(ChecksumType::Adler32, "Wikipedia") == 0x11E60398u);
    CHECK(sum(ChecksumType::Adler32, "") == 1u);
    // xxHash 빈 입력 (seed 0)
    CHECK(sum(ChecksumType::Xxh32, "") == 0x02CC5D05u);
    CHECK(sum(ChecksumType::Xxh64, "") == 0xEF46DB3751D8E999ull);
    CHECK(sum(ChecksumType::Xxh3_64, "") == 0x2D06800538D394C2ull);
    CHECK(sum(ChecksumType::None, "anything") == 0u);
}

TEST_CASE("checksum: CRC32 and Adler32 agree with zlib reference values") {
    // zlib crc32/adler32 로 계산한 값 (python zlib 으로 교차 확인)
    CHECK(sum(ChecksumType::Crc32, "The quick brown fox jumps over the lazy dog") == 0x414FA339u);
    CHECK(sum(ChecksumType::Adler32, "The quick brown fox jumps over the lazy dog") == 0x5BDC0FDAu);
}

TEST_CASE("checksum: streaming update equals one-shot for every type and split") {
    const Bytes data = randomBytes(100003, 5);
    for (auto t : {ChecksumType::Crc32, ChecksumType::Crc32c, ChecksumType::Adler32, ChecksumType::Xxh32,
                   ChecksumType::Xxh64, ChecksumType::Xxh3_64}) {
        CAPTURE(checksumName(t));
        const u64 whole = *computeChecksum(t, span(data));
        for (usize step : {usize{1}, usize{3}, usize{7}, usize{64}, usize{4093}, usize{65536}}) {
            auto c = Checksum::create(t);
            REQUIRE(c.has_value());
            usize i = 0;
            // 1 바이트 단위는 앞 2000 바이트만 그 뒤는 큰 조각 (시간 절약)
            while (i < data.size()) {
                const usize n = std::min(step == 1 && i > 2000 ? usize{50000} : step, data.size() - i);
                c->update(ConstByteSpan(data.data() + i, n));
                i += n;
            }
            CHECK(c->value() == whole);
            // value 는 상태를 바꾸지 않는다
            CHECK(c->value() == whole);
            c->reset();
            c->update(span(data));
            CHECK(c->value() == whole);
        }
    }
}

TEST_CASE("checksum: names round trip and invalid type is rejected") {
    for (auto t : {ChecksumType::None, ChecksumType::Crc32, ChecksumType::Crc32c, ChecksumType::Adler32,
                   ChecksumType::Xxh32, ChecksumType::Xxh64, ChecksumType::Xxh3_64}) {
        auto back = checksumFromName(checksumName(t));
        REQUIRE(back.has_value());
        CHECK(*back == t);
    }
    CHECK_FALSE(checksumFromName("md5").has_value());
    auto bad = computeChecksum(static_cast<ChecksumType>(99), ConstByteSpan{});
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().code == ErrorCode::InvalidArgument);
    CHECK_FALSE(Checksum::create(static_cast<ChecksumType>(99)).has_value());
}

TEST_CASE("checksum: expectedChecksum verifies decompressed data") {
    const Bytes data = textBytes(50000);
    const u64 crc = *computeChecksum(ChecksumType::Crc32, span(data));
    for (const auto f : formats()) {
        CAPTURE(formatName(f));
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        DecompressionOptions d = decompressOptionsFor(f, data.size());
        d.expectedChecksum = ChecksumSpec{ChecksumType::Crc32, crc};
        auto ok = decompress(span(*packed), d);
        REQUIRE_MESSAGE(ok.has_value(), ok.error().describe());
        CHECK(*ok == data);
        d.expectedChecksum = ChecksumSpec{ChecksumType::Crc32, crc ^ 1};
        auto bad = decompress(span(*packed), d);
        REQUIRE_FALSE(bad.has_value());
        CHECK(bad.error().code == ErrorCode::ChecksumMismatch);
    }
}
