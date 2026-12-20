// 스트리밍 압축 · 해제

#include <algorithm>

#include "TestUtil.hpp"

using namespace cmpr_test;

namespace {

// 입력을 inChunk 씩, 출력 버퍼는 outChunk 크기로 — 부분 입력 · 부분 출력
Bytes streamCompress(const CompressionOptions& o, const Bytes& data, usize inChunk, usize outChunk,
                     std::optional<u64> pledged = std::nullopt) {
    auto s = CompressionStream::create(o);
    REQUIRE_MESSAGE(s.has_value(), s.error().describe());
    CHECK(s->status() == StreamStatus::Ready);
    if (pledged) {
        REQUIRE(s->begin(*pledged).has_value());
    }
    Bytes out;
    Bytes buf(outChunk);
    usize pos = 0;
    while (pos < data.size()) {
        const usize n = std::min(inChunk, data.size() - pos);
        usize used = 0;
        do {
            auto st = s->update(ConstByteSpan(data.data() + pos + used, n - used), buf);
            REQUIRE_MESSAGE(st.has_value(), st.error().describe());
            used += st->bytesConsumed;
            out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
            CHECK((st->status == StreamStatus::NeedInput || st->status == StreamStatus::NeedOutput));
        } while (used < n);
        pos += n;
    }
    for (int guard = 0;; ++guard) {
        REQUIRE(guard < 10000000);
        auto st = s->finish(buf);
        REQUIRE_MESSAGE(st.has_value(), st.error().describe());
        out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
        if (st->status == StreamStatus::Finished) {
            break;
        }
        CHECK(st->status == StreamStatus::NeedOutput);
    }
    CHECK(s->status() == StreamStatus::Finished);
    CHECK(s->totalInput() == data.size());
    CHECK(s->totalOutput() == out.size());
    return out;
}

Result<Bytes> streamDecompress(const DecompressionOptions& o, const Bytes& packed, usize inChunk, usize outChunk,
                               DecompressionResult* info = nullptr) {
    auto s = DecompressionStream::create(o);
    if (!s) {
        return std::unexpected(s.error());
    }
    Bytes out;
    Bytes buf(outChunk);
    usize pos = 0;
    for (int guard = 0;; ++guard) {
        REQUIRE(guard < 50000000);
        const usize n = std::min(inChunk, packed.size() - pos);
        auto st = s->update(ConstByteSpan(packed.data() + pos, n), buf);
        if (!st) {
            return std::unexpected(st.error());
        }
        pos += st->bytesConsumed;
        out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
        if (st->status == StreamStatus::NeedOutput) {
            continue;
        }
        if (pos >= packed.size()) {
            break;
        }
        if (st->bytesConsumed == 0 && st->bytesProduced == 0 && st->status == StreamStatus::Finished) {
            break; // 뒤 데이터에서 멈췄다
        }
    }
    auto r = s->finish();
    if (!r) {
        return std::unexpected(r.error());
    }
    if (info != nullptr) {
        *info = *r;
    }
    return out;
}

} // namespace

TEST_CASE("stream: round trip with partial input and partial output") {
    const Bytes data = textBytes(200000);
    struct Shape {
        usize in;
        usize out;
    };
    const Shape shapes[] = {{1, 1}, {7, 3}, {4096, 1}, {1, 65536}, {65536, 65536}, {1 << 20, 17}};
    for (const auto f : streamingFormats()) {
        for (const auto& sh : shapes) {
            CAPTURE(formatName(f));
            CAPTURE(sh.in);
            CAPTURE(sh.out);
            const bool tiny = sh.in == 1 && sh.out == 1;
            const Bytes& input = tiny ? data : data; // 같은 데이터 (아래에서 작은 경우 잘라 쓴다)
            Bytes sample(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(tiny ? 20000 : input.size()));
            const Bytes packed = streamCompress(CompressionOptions{.format = f}, sample, sh.in, sh.out);
            // 메모리 API 로 해제
            auto plain = decompress(span(packed), DecompressionOptions{.format = f});
            REQUIRE_MESSAGE(plain.has_value(), plain.error().describe());
            CHECK(*plain == sample);
            // 스트림 API 로 해제 (같은 조각 크기)
            auto plain2 = streamDecompress(DecompressionOptions{.format = f}, packed, sh.in, sh.out);
            REQUIRE_MESSAGE(plain2.has_value(), plain2.error().describe());
            CHECK(*plain2 == sample);
        }
    }
}

TEST_CASE("stream: memory-compressed data decodes through the stream API") {
    const Bytes data = jsonBytes(150000);
    for (const auto f : streamingFormats()) {
        auto packed = compress(span(data), CompressionOptions{.format = f, .includeChecksum = f == CompressionFormat::Zstd});
        REQUIRE(packed.has_value());
        DecompressionResult info;
        auto plain = streamDecompress(DecompressionOptions{.format = f}, *packed, 333, 1000, &info);
        REQUIRE(plain.has_value());
        CAPTURE(formatName(f));
        CHECK(*plain == data);
        CHECK(info.outputSize == data.size());
        CHECK(info.inputConsumed == packed->size());
    }
}

TEST_CASE("stream: flush makes all data so far decodable") {
    const Bytes part1 = textBytes(30000, 1);
    const Bytes part2 = textBytes(20000, 2);
    for (const auto f : streamingFormats()) {
        CAPTURE(formatName(f));
        auto s = CompressionStream::create(CompressionOptions{.format = f});
        REQUIRE(s.has_value());
        Bytes out;
        Bytes buf(512);
        auto feed = [&](const Bytes& d) {
            usize used = 0;
            while (used < d.size()) {
                auto st = s->update(ConstByteSpan(d.data() + used, d.size() - used), buf);
                REQUIRE(st.has_value());
                used += st->bytesConsumed;
                out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
            }
        };
        feed(part1);
        for (;;) {
            auto st = s->flush(buf);
            REQUIRE_MESSAGE(st.has_value(), st.error().describe());
            out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
            if (st->status == StreamStatus::Processing) {
                break;
            }
            REQUIRE(st->status == StreamStatus::NeedOutput);
        }
        // 두 번째 flush (새 입력 없음) 는 바로 끝난다
        auto again = s->flush(buf);
        REQUIRE(again.has_value());
        CHECK(again->status == StreamStatus::Processing);
        out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(again->bytesProduced));

        // 지금까지의 출력만으로 part1 을 모두 복원할 수 있다 (프레임은 아직 열려 있다)
        auto ds = DecompressionStream::create(DecompressionOptions{.format = f});
        REQUIRE(ds.has_value());
        Bytes recovered(part1.size() + 100);
        usize consumed = 0;
        usize produced = 0;
        for (int guard = 0; guard < 100000; ++guard) {
            auto st = ds->update(ConstByteSpan(out.data() + consumed, out.size() - consumed),
                                 ByteSpan(recovered.data() + produced, recovered.size() - produced));
            REQUIRE(st.has_value());
            consumed += st->bytesConsumed;
            produced += st->bytesProduced;
            if (st->status != StreamStatus::NeedOutput && consumed == out.size()) {
                break;
            }
        }
        CHECK(produced == part1.size());
        recovered.resize(produced);
        CHECK(recovered == part1);
        // 잘린 스트림 (finish 전) 은 정상 완료가 아니다
        if (f != CompressionFormat::Store) {
            auto fin = ds->finish();
            REQUIRE_FALSE(fin.has_value());
            CHECK(fin.error().code == ErrorCode::TruncatedInput);
        }

        feed(part2);
        for (;;) {
            auto st = s->finish(buf);
            REQUIRE(st.has_value());
            out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
            if (st->status == StreamStatus::Finished) {
                break;
            }
        }
        Bytes all = part1;
        all.insert(all.end(), part2.begin(), part2.end());
        auto plain = decompress(span(out), DecompressionOptions{.format = f});
        REQUIRE(plain.has_value());
        CHECK(*plain == all);
    }
}

TEST_CASE("stream: reset reuses the stream for a new frame") {
    const Bytes a = textBytes(10000, 1);
    const Bytes b = jsonBytes(12000, 2);
    for (const auto f : streamingFormats()) {
        auto s = CompressionStream::create(CompressionOptions{.format = f});
        REQUIRE(s.has_value());
        Bytes buf(1 << 20);
        auto one = [&](const Bytes& d) {
            auto st = s->update(span(d), buf);
            REQUIRE(st.has_value());
            Bytes out(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(st->bytesProduced));
            auto fin = s->finish(ByteSpan(buf));
            REQUIRE(fin.has_value());
            REQUIRE(fin->status == StreamStatus::Finished);
            out.insert(out.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(fin->bytesProduced));
            return out;
        };
        const Bytes pa = one(a);
        // Finished 뒤 update 는 InvalidState
        auto late = s->update(span(a), buf);
        REQUIRE_FALSE(late.has_value());
        CHECK(late.error().code == ErrorCode::InvalidState);
        REQUIRE(s->reset().has_value());
        CHECK(s->status() == StreamStatus::Ready);
        const Bytes pb = one(b);
        CAPTURE(formatName(f));
        CHECK(*decompress(span(pa), DecompressionOptions{.format = f}) == a);
        CHECK(*decompress(span(pb), DecompressionOptions{.format = f}) == b);
    }
}

TEST_CASE("stream: pledged size is recorded and enforced") {
    const Bytes data = textBytes(40000);
    for (const auto f : {CompressionFormat::Zstd, CompressionFormat::Lz4Frame}) {
        if (!isFormatSupported(f)) {
            continue;
        }
        const Bytes packed = streamCompress(CompressionOptions{.format = f}, data, 1000, 4096, data.size());
        auto cs = getContentSize(f, span(packed));
        REQUIRE(cs.has_value());
        CHECK(cs->known);
        CHECK(cs->size == data.size());
        // 적게 넣고 finish
        auto s = CompressionStream::create(CompressionOptions{.format = f});
        REQUIRE(s.has_value());
        REQUIRE(s->begin(data.size()).has_value());
        Bytes buf(1 << 20);
        REQUIRE(s->update(ConstByteSpan(data.data(), 100), buf).has_value());
        auto fin = s->finish(buf);
        REQUIRE_FALSE(fin.has_value());
        CHECK(fin.error().code == ErrorCode::InvalidArgument);
        CHECK(s->status() == StreamStatus::Error);
        // Error 상태에서는 reset 전까지 사용 불가
        auto again = s->update(span(data), buf);
        REQUIRE_FALSE(again.has_value());
        CHECK(again.error().code == ErrorCode::InvalidState);
        // 많이 넣으면 update 가 거부
        REQUIRE(s->reset().has_value());
        REQUIRE(s->begin(10).has_value());
        auto over = s->update(ConstByteSpan(data.data(), 11), buf);
        REQUIRE_FALSE(over.has_value());
        CHECK(over.error().code == ErrorCode::InvalidArgument);
    }
}

TEST_CASE("stream: begin after data is InvalidState") {
    auto s = CompressionStream::create(CompressionOptions{.format = CompressionFormat::Store});
    REQUIRE(s.has_value());
    Bytes buf(100);
    REQUIRE(s->update(span(toBytes("abc")), buf).has_value());
    auto b = s->begin(3);
    REQUIRE_FALSE(b.has_value());
    CHECK(b.error().code == ErrorCode::InvalidState);
}

TEST_CASE("stream: empty stream round trip") {
    for (const auto f : streamingFormats()) {
        const Bytes packed = streamCompress(CompressionOptions{.format = f}, {}, 1, 64);
        auto plain = streamDecompress(DecompressionOptions{.format = f}, packed, 1, 1);
        REQUIRE(plain.has_value());
        CHECK(plain->empty());
    }
}

TEST_CASE("stream: empty input is not a valid frame (except Store)") {
    for (const auto f : streamingFormats()) {
        auto r = decompress(ConstByteSpan{}, DecompressionOptions{.format = f});
        CAPTURE(formatName(f));
        if (f == CompressionFormat::Store) {
            REQUIRE(r.has_value());
            CHECK(r->empty());
        } else {
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error().code == ErrorCode::TruncatedInput);
        }
    }
}

TEST_CASE("stream: truncated stream is TruncatedInput, never success") {
    const Bytes data = textBytes(100000);
    for (const auto f : streamingFormats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        for (usize cut : {usize{1}, usize{4}, packed->size() / 2, packed->size() - 1}) {
            CAPTURE(formatName(f));
            CAPTURE(cut);
            Bytes truncated(packed->begin(), packed->begin() + static_cast<std::ptrdiff_t>(cut));
            auto r = decompress(span(truncated), DecompressionOptions{.format = f});
            REQUIRE_FALSE(r.has_value());
            CHECK((r.error().code == ErrorCode::TruncatedInput || r.error().code == ErrorCode::CorruptedData));
            auto r2 = streamDecompress(DecompressionOptions{.format = f}, truncated, 100, 4096);
            REQUIRE_FALSE(r2.has_value());
            CHECK((r2.error().code == ErrorCode::TruncatedInput || r2.error().code == ErrorCode::CorruptedData));
        }
    }
}

TEST_CASE("stream: concatenated frames decode as one stream") {
    const Bytes a = textBytes(30000, 1);
    const Bytes b = jsonBytes(25000, 2);
    for (const auto f : {CompressionFormat::Zstd, CompressionFormat::Lz4Frame, CompressionFormat::Gzip}) {
        if (!isFormatSupported(f)) {
            continue;
        }
        CAPTURE(formatName(f));
        auto pa = compress(span(a), CompressionOptions{.format = f});
        auto pb = compress(span(b), CompressionOptions{.format = f});
        REQUIRE(pa.has_value());
        REQUIRE(pb.has_value());
        Bytes cat = *pa;
        cat.insert(cat.end(), pb->begin(), pb->end());
        Bytes expect = a;
        expect.insert(expect.end(), b.begin(), b.end());
        DecompressionResult info;
        auto plain = decompress(span(cat), DecompressionOptions{.format = f}, &info);
        REQUIRE_MESSAGE(plain.has_value(), plain.error().describe());
        CHECK(*plain == expect);
        CHECK(info.frameCount == 2);
        auto plain2 = streamDecompress(DecompressionOptions{.format = f}, cat, 1, 7);
        REQUIRE(plain2.has_value());
        CHECK(*plain2 == expect);
        // 이어 붙이기 끔: 두 번째 프레임은 뒤 데이터
        DecompressionOptions single{.format = f, .allowConcatenated = false};
        auto r = decompress(span(cat), single);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::CorruptedData);
        single.allowTrailingData = true;
        auto first = decompress(span(cat), single, &info);
        REQUIRE(first.has_value());
        CHECK(*first == a);
        CHECK(info.inputConsumed == pa->size());
        // 프레임 수 제한
        DecompressionOptions limited{.format = f};
        limited.limits.maxFrameCount = 1;
        auto lim = decompress(span(cat), limited);
        REQUIRE_FALSE(lim.has_value());
        CHECK(lim.error().code == ErrorCode::LimitExceeded);
    }
}

TEST_CASE("stream: trailing garbage is rejected unless allowed") {
    const Bytes data = textBytes(5000);
    for (const auto f : streamingFormats()) {
        if (f == CompressionFormat::Store) {
            continue;
        }
        CAPTURE(formatName(f));
        auto packed = compress(span(data), CompressionOptions{.format = f});
        REQUIRE(packed.has_value());
        Bytes withTail = *packed;
        for (const char c : std::string_view("TRAILING-GARBAGE")) {
            withTail.push_back(static_cast<std::byte>(c));
        }
        auto r = decompress(span(withTail), DecompressionOptions{.format = f});
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().code == ErrorCode::CorruptedData);
        DecompressionResult info;
        auto ok = decompress(span(withTail), DecompressionOptions{.format = f, .allowTrailingData = true}, &info);
        REQUIRE_MESSAGE(ok.has_value(), ok.error().describe());
        CHECK(*ok == data);
        CHECK(info.inputConsumed == packed->size());
        auto st = streamDecompress(DecompressionOptions{.format = f, .allowTrailingData = true}, withTail, 3, 100);
        REQUIRE(st.has_value());
        CHECK(*st == data);
    }
}

TEST_CASE("stream: LZ4 Block has no streaming mode") {
    if (!isFormatSupported(CompressionFormat::Lz4Block)) {
        return;
    }
    auto c = CompressionStream::create(CompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE_FALSE(c.has_value());
    CHECK(c.error().code == ErrorCode::UnsupportedOperation);
    auto d = DecompressionStream::create(DecompressionOptions{.format = CompressionFormat::Lz4Block});
    REQUIRE_FALSE(d.has_value());
    CHECK(d.error().code == ErrorCode::UnsupportedOperation);
}

TEST_CASE("stream: empty output buffer while output is pending is rejected (no spin)") {
    if (!isFormatSupported(CompressionFormat::Zstd)) {
        return;
    }
    const Bytes data = textBytes(100000);
    auto packed = compress(span(data), CompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(packed.has_value());
    auto ds = DecompressionStream::create(DecompressionOptions{.format = CompressionFormat::Zstd});
    REQUIRE(ds.has_value());
    Bytes small(10);
    auto st = ds->update(span(*packed), small);
    REQUIRE(st.has_value());
    REQUIRE(st->status == StreamStatus::NeedOutput);
    auto spin = ds->update(ConstByteSpan(packed->data() + st->bytesConsumed, packed->size() - st->bytesConsumed), {});
    REQUIRE_FALSE(spin.has_value());
    CHECK(spin.error().code == ErrorCode::InvalidArgument);
    CHECK(ds->status() == StreamStatus::Error);
    REQUIRE(ds->reset().has_value());
    CHECK(ds->status() == StreamStatus::Ready);
}

TEST_CASE("stream: output limit applies to streams with unknown size") {
    const Bytes data = repeatedBytes(4 << 20);
    for (const auto f : streamingFormats()) {
        CompressionOptions co{.format = f, .storeContentSize = false};
        auto packed = compress(span(data), co);
        REQUIRE(packed.has_value());
        DecompressionOptions d{.format = f};
        d.limits.maxOutputSize = 1 << 20;
        auto r = streamDecompress(d, *packed, 65536, 65536);
        REQUIRE_FALSE(r.has_value());
        CAPTURE(formatName(f));
        CHECK(r.error().code == ErrorCode::LimitExceeded);
    }
}
