// Compressoryta 기본 벤치마크.
//
//   compressoryta_bench [--sizes 64,1K,64K,1M,16M] [--types text,json,...] [--codecs zstd,lz4,...]
//                       [--levels default|all] [--min-time 0.2] [--json out.json] [--markdown out.md] [--large]
//
// 측정값 (모두 이 프로세스에서 실제로 잰 값):
//   Compression Ratio = Original / Compressed (빈 데이터는 0)
//   Space Saving (%)  = (1 - Compressed / Original) × 100 (빈 데이터는 0)
//   Throughput        = Original 바이트 / 시간 (압축 · 해제 모두 원본 크기 기준), MiB/s
//   Latency           = 호출 1 회의 벽시계 시간 분포 (P50 · P95 · P99, 평균)
//   Peak Memory       = codec 작업 메모리의 최대 동시 사용량 (Allocator 경유, 입출력 버퍼 제외)
//   Allocations       = 호출 1 회당 codec 할당 횟수 (Context 재사용 상태)
// 시간 측정: 준비 1 회 뒤 min-time 동안 반복 (최소 5 회), Context 재사용.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <compressoryta/Compressoryta.hpp>

namespace cmpr = compressoryta;
namespace fs = std::filesystem;
using Bytes = std::vector<std::byte>;

namespace {

Bytes fromString(const std::string& s) {
    Bytes b(s.size());
    if (!s.empty()) {
        std::memcpy(b.data(), s.data(), s.size());
    }
    return b;
}

// ---- 데이터 생성 (결정적) ----
Bytes genText(size_t n, std::mt19937& rng) {
    static const char* words[] = {"the", "of", "and", "compression", "data", "is", "a", "to", "in", "stream",
                                  "frame", "that", "for", "it", "with", "as", "was", "on", "be", "at", "by",
                                  "this", "had", "not", "are", "but", "from", "or", "have", "an", "they", "which"};
    std::string s;
    s.reserve(n + 64);
    // Zipf 비슷한 분포: 앞쪽 단어가 더 자주
    while (s.size() < n) {
        const auto r = rng() % 1000;
        const size_t idx = static_cast<size_t>(std::sqrt(static_cast<double>(r)) * 32 / 32) % std::size(words);
        s += words[idx];
        s += (rng() % 17 == 0) ? ".\n" : " ";
    }
    s.resize(n);
    return fromString(s);
}

Bytes genJson(size_t n, std::mt19937& rng) {
    std::string s = "[";
    int id = 0;
    while (s.size() < n) {
        s += std::format("{{\"id\":{},\"user\":\"player_{}\",\"score\":{},\"level\":{},\"items\":[{},{},{}],"
                         "\"online\":{}}},\n",
                         id++, rng() % 5000, rng() % 100000, rng() % 60, rng() % 900, rng() % 900, rng() % 900,
                         (rng() & 1) ? "true" : "false");
    }
    s.resize(n);
    return fromString(s);
}

Bytes genXml(size_t n, std::mt19937& rng) {
    std::string s = "<?xml version=\"1.0\"?>\n<assets>\n";
    while (s.size() < n) {
        s += std::format("  <asset id=\"{}\" type=\"{}\"><path>textures/{}/{}.png</path><size>{}</size></asset>\n",
                         rng() % 100000, (rng() & 1) ? "texture" : "mesh", rng() % 40, rng() % 10000,
                         rng() % 10000000);
    }
    s.resize(n);
    return fromString(s);
}

Bytes genLog(size_t n, std::mt19937& rng) {
    static const char* lv[] = {"INFO", "INFO", "INFO", "DEBUG", "WARN", "ERROR"};
    static const char* msg[] = {"connection accepted", "packet received", "asset loaded", "cache miss",
                                "retrying request", "player joined", "tick overrun"};
    std::string s;
    unsigned long long t = 1700000000000ull;
    while (s.size() < n) {
        t += rng() % 50;
        s += std::format("{} [{}] worker-{} {} id={} latency={}ms\n", t, lv[rng() % 6], rng() % 16,
                         msg[rng() % 7], rng() % 1000000, rng() % 300);
    }
    s.resize(n);
    return fromString(s);
}

Bytes genGameState(size_t n, std::mt19937& rng) {
    // 엔티티 구조체 배열 (float 위치가 천천히 변한다 · 상태 플래그)
    Bytes b(n);
    struct Entity {
        uint32_t id;
        float x, y, z;
        float vx, vy;
        uint16_t hp;
        uint8_t team, flags;
    };
    Entity e{};
    size_t pos = 0;
    uint32_t id = 0;
    std::uniform_real_distribution<float> d(-1.0f, 1.0f);
    while (pos < n) {
        e.id = id++;
        e.x = static_cast<float>(id % 1000) + d(rng) * 0.01f;
        e.y = static_cast<float>(id % 300) * 0.5f;
        e.z = 0.0f;
        e.vx = d(rng) > 0.8f ? d(rng) : 0.0f;
        e.vy = 0.0f;
        e.hp = static_cast<uint16_t>(100 - rng() % 3);
        e.team = static_cast<uint8_t>(id % 4);
        e.flags = static_cast<uint8_t>(rng() % 100 < 90 ? 1 : rng());
        const size_t k = std::min(sizeof(e), n - pos);
        std::memcpy(b.data() + pos, &e, k);
        pos += k;
    }
    return b;
}

Bytes genRawImage(size_t n, std::mt19937& rng) {
    // 16 비트 단일 채널 과학 이미지: 부드러운 기울기 + 센서 잡음
    Bytes b(n);
    const size_t w = 1024;
    std::normal_distribution<double> noise(0.0, 12.0);
    for (size_t i = 0; i + 1 < n; i += 2) {
        const size_t px = i / 2;
        const double x = static_cast<double>(px % w);
        const double y = static_cast<double>(px / w);
        const double v = 20000.0 + 8000.0 * std::sin(x / 90.0) * std::cos(y / 70.0) + noise(rng);
        const auto u = static_cast<uint16_t>(std::clamp(v, 0.0, 65535.0));
        b[i] = static_cast<std::byte>(u & 0xFF);
        b[i + 1] = static_cast<std::byte>(u >> 8);
    }
    return b;
}

Bytes genRandom(size_t n, std::mt19937& rng) {
    Bytes b(n);
    for (auto& x : b) {
        x = static_cast<std::byte>(rng());
    }
    return b;
}

Bytes genRepeated(size_t n, std::mt19937&) {
    Bytes b(n);
    const char* pat = "ABCDABCDABCDXYZ_";
    for (size_t i = 0; i < n; ++i) {
        b[i] = static_cast<std::byte>(pat[i % 16]);
    }
    return b;
}

Bytes genCompressed(size_t n, std::mt19937& rng) {
    // 이미 압축된 데이터: 텍스트를 zstd (없으면 다른 codec) 로 압축한 바이트를 n 까지 이어 붙인다
    Bytes out;
    cmpr::CompressionOptions o;
    o.format = cmpr::availableCodecs().back().format;
    for (const auto& c : cmpr::availableCodecs()) {
        if (c.format == cmpr::CompressionFormat::Zstd) {
            o.format = c.format;
        }
    }
    if (o.format == cmpr::CompressionFormat::Store) {
        return genRandom(n, rng);
    }
    while (out.size() < n) {
        const Bytes t = genText(std::max<size_t>(n, 4096), rng);
        auto p = cmpr::compress(t, o);
        if (!p) {
            return genRandom(n, rng);
        }
        out.insert(out.end(), p->begin(), p->end());
    }
    out.resize(n);
    return out;
}

Bytes sourceCorpus() {
    // 이 저장소의 C++ 소스 (실제 코드). 없으면 빈 값
    Bytes all;
#if defined(CMPR_BENCH_SOURCE_DIR)
    std::error_code ec;
    for (const char* sub : {"src", "include", "tests"}) {
        const fs::path root = fs::path(CMPR_BENCH_SOURCE_DIR) / sub;
        if (!fs::exists(root, ec)) {
            continue;
        }
        std::vector<fs::path> files;
        for (const auto& e : fs::recursive_directory_iterator(root, ec)) {
            const auto ext = e.path().extension();
            if (e.is_regular_file() && (ext == ".cpp" || ext == ".hpp" || ext == ".h" || ext == ".c") &&
                e.path().string().find("third_party") == std::string::npos) {
                files.push_back(e.path());
            }
        }
        std::sort(files.begin(), files.end());
        for (const auto& p : files) {
            std::ifstream in(p, std::ios::binary);
            std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const Bytes b = fromString(s);
            all.insert(all.end(), b.begin(), b.end());
        }
    }
#endif
    return all;
}

const Bytes& corpusBytes() {
    static const Bytes corpus = sourceCorpus();
    return corpus;
}

Bytes genCpp(size_t n, std::mt19937& rng) {
    const Bytes& corpus = corpusBytes();
    if (corpus.empty()) {
        return genText(n, rng);
    }
    Bytes b;
    b.reserve(n);
    while (b.size() < n) {
        const size_t k = std::min(corpus.size(), n - b.size());
        b.insert(b.end(), corpus.begin(), corpus.begin() + static_cast<std::ptrdiff_t>(k));
    }
    return b;
}

struct DataType {
    const char* name;
    Bytes (*gen)(size_t, std::mt19937&);
};

const DataType kTypes[] = {
    {"text", genText},         {"json", genJson},     {"xml", genXml},         {"cpp-source", genCpp},
    {"log", genLog},           {"game-state", genGameState}, {"raw-image16", genRawImage},
    {"repeated", genRepeated}, {"random", genRandom}, {"precompressed", genCompressed},
};

std::optional<size_t> parseSize(std::string s) {
    size_t mul = 1;
    if (!s.empty() && (s.back() == 'K' || s.back() == 'k')) {
        mul = 1024;
        s.pop_back();
    } else if (!s.empty() && (s.back() == 'M' || s.back() == 'm')) {
        mul = 1024 * 1024;
        s.pop_back();
    } else if (!s.empty() && (s.back() == 'G' || s.back() == 'g')) {
        mul = 1024ull * 1024 * 1024;
        s.pop_back();
    }
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) {
        return std::nullopt;
    }
    return std::stoull(s) * mul;
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    size_t a = 0;
    while (a <= s.size()) {
        const size_t b = s.find(',', a);
        out.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) {
            break;
        }
        a = b + 1;
    }
    return out;
}

std::string sizeLabel(size_t n) {
    if (n >= 1024ull * 1024 * 1024 && n % (1024ull * 1024 * 1024) == 0) {
        return std::format("{}GB", n >> 30);
    }
    if (n >= 1024 * 1024 && n % (1024 * 1024) == 0) {
        return std::format("{}MB", n >> 20);
    }
    if (n >= 1024 && n % 1024 == 0) {
        return std::format("{}KB", n >> 10);
    }
    return std::format("{}B", n);
}

struct Row {
    std::string type, codec, sizeLabel;
    int level = 0;
    size_t original = 0, compressed = 0;
    double ratio = 0, saving = 0, cMBs = 0, dMBs = 0;
    double cMean = 0, cP50 = 0, cP95 = 0, cP99 = 0;
    double dMean = 0, dP50 = 0, dP95 = 0, dP99 = 0; // 마이크로초
    unsigned long long cPeakMem = 0, dPeakMem = 0;
    double cAllocs = 0, dAllocs = 0;
    size_t iterations = 0;
};

double pct(std::vector<double>& v, double p) {
    if (v.empty()) {
        return 0;
    }
    std::sort(v.begin(), v.end());
    const size_t idx = std::min(v.size() - 1, static_cast<size_t>(std::ceil(p / 100.0 * static_cast<double>(v.size()))) - (p > 0 ? 1 : 0));
    return v[idx];
}

} // namespace

int main(int argc, char** argv) {
    std::vector<size_t> sizes = {64, 256, 1024, 4096, 16384, 65536, 262144, 1 << 20, 16 << 20};
    std::vector<std::string> typeFilter;
    std::vector<std::string> codecFilter;
    bool allLevels = false;
    double minTime = 0.2;
    std::string jsonPath;
    std::string mdPath;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--sizes") {
            sizes.clear();
            for (const auto& s : split(next())) {
                auto v = parseSize(s);
                if (!v) {
                    std::fprintf(stderr, "bad size %s\n", s.c_str());
                    return 2;
                }
                sizes.push_back(*v);
            }
        } else if (a == "--large") {
            sizes.push_back(64ull << 20);
            sizes.push_back(256ull << 20);
        } else if (a == "--types") {
            typeFilter = split(next());
        } else if (a == "--codecs") {
            codecFilter = split(next());
        } else if (a == "--levels") {
            allLevels = next() == "all";
        } else if (a == "--min-time") {
            minTime = std::stod(next());
        } else if (a == "--json") {
            jsonPath = next();
        } else if (a == "--markdown") {
            mdPath = next();
        } else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }

    std::vector<Row> rows;
    const auto clock = [] { return std::chrono::steady_clock::now(); };
    for (const auto& type : kTypes) {
        if (!typeFilter.empty() && std::find(typeFilter.begin(), typeFilter.end(), type.name) == typeFilter.end()) {
            continue;
        }
        for (const size_t size : sizes) {
            if (type.gen == genCpp && size > std::max<size_t>(corpusBytes().size(), 1)) {
                // 실제 소스 말뭉치보다 큰 크기는 말뭉치 반복이 되어 압축률이 부풀려진다 — 측정하지 않는다
                std::printf("%-13s %-6s (skipped: larger than the %zu-byte source corpus)\n", type.name,
                            sizeLabel(size).c_str(), corpusBytes().size());
                continue;
            }
            std::mt19937 rng(static_cast<unsigned>(size * 2654435761u) ^ 0x5bd1e995u);
            const Bytes input = type.gen(size, rng);
            for (const auto& codec : cmpr::availableCodecs()) {
                if (!codecFilter.empty() &&
                    std::find(codecFilter.begin(), codecFilter.end(), std::string(codec.name)) == codecFilter.end()) {
                    continue;
                }
                std::vector<int> levels{codec.defaultLevel};
                if (allLevels && codec.maxLevel > codec.minLevel) {
                    levels = {std::max(codec.minLevel, 1), codec.defaultLevel, codec.maxLevel};
                    if (codec.minLevel < 0) {
                        levels.insert(levels.begin(), std::max(codec.minLevel, -10));
                    }
                    levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
                }
                for (const int level : levels) {
                    // 방향마다 새 Context: 최대 메모리가 이 codec · 이 방향의 작업 메모리만 반영하도록
                    cmpr::CompressionContext cctx;
                    cmpr::CompressionContext dctx;
                    cmpr::CompressionOptions co;
                    co.format = codec.format;
                    co.level = level;
                    co.limits = cmpr::ResourceLimits::unlimited();
                    auto bound = cmpr::compressBound(codec.format, input.size(), co);
                    if (!bound) {
                        std::fprintf(stderr, "%s\n", bound.error().describe().c_str());
                        return 1;
                    }
                    Bytes packed(static_cast<size_t>(*bound));
                    Bytes plain(input.size());
                    cmpr::DecompressionOptions d;
                    d.format = codec.format;
                    d.expectedSize = input.size();
                    d.limits = cmpr::ResourceLimits::unlimited();

                    // 준비 1 회 (codec 상태 만들기)
                    auto warm = cctx.compress(input, packed, co);
                    if (!warm) {
                        std::fprintf(stderr, "%s\n", warm.error().describe().c_str());
                        return 1;
                    }
                    const size_t csize = static_cast<size_t>(warm->outputSize);
                    const cmpr::ConstByteSpan packedSpan(packed.data(), csize);
                    if (!dctx.decompress(packedSpan, plain, d) || plain != input) {
                        std::fprintf(stderr, "round trip mismatch: %s %s\n", type.name, std::string(codec.name).c_str());
                        return 1;
                    }
                    Row row;
                    row.type = type.name;
                    row.codec = std::string(codec.name);
                    row.sizeLabel = sizeLabel(size);
                    row.level = warm->level;
                    row.original = input.size();
                    row.compressed = csize;
                    row.ratio = warm->compressionRatio();
                    row.saving = warm->spaceSavingPercent();

                    auto measure = [&](bool compressDir, double& mbs, double& mean, double& p50, double& p95,
                                       double& p99, unsigned long long& peak, double& allocs) {
                        cmpr::CompressionContext& ctx = compressDir ? cctx : dctx;
                        ctx.resetStatistics(); // 최대 메모리 = 준비 호출로 만든 상태 크기부터
                        std::vector<double> lat;
                        const auto start = clock();
                        size_t iters = 0;
                        double total = 0;
                        while (iters < 5 || (std::chrono::duration<double>(clock() - start).count() < minTime &&
                                             iters < 2000000)) {
                            const auto t0 = clock();
                            const bool ok = compressDir ? ctx.compress(input, packed, co).has_value()
                                                        : ctx.decompress(packedSpan, plain, d).has_value();
                            const double dt = std::chrono::duration<double>(clock() - t0).count();
                            if (!ok) {
                                std::fprintf(stderr, "benchmark call failed\n");
                                std::exit(1);
                            }
                            lat.push_back(dt * 1e6);
                            total += dt;
                            ++iters;
                        }
                        const auto& st = ctx.statistics();
                        peak = st.peakMemoryUsage;
                        allocs = static_cast<double>(st.allocationCount) / static_cast<double>(iters);
                        mean = total / static_cast<double>(iters) * 1e6;
                        mbs = total > 0 ? static_cast<double>(input.size()) * static_cast<double>(iters) / total /
                                              (1024.0 * 1024.0)
                                        : 0;
                        p50 = pct(lat, 50);
                        p95 = pct(lat, 95);
                        p99 = pct(lat, 99);
                        row.iterations = std::max(row.iterations, iters);
                    };
                    measure(true, row.cMBs, row.cMean, row.cP50, row.cP95, row.cP99, row.cPeakMem, row.cAllocs);
                    measure(false, row.dMBs, row.dMean, row.dP50, row.dP95, row.dP99, row.dPeakMem, row.dAllocs);
                    std::printf("%-13s %-6s %-10s L%-3d %10zu -> %10zu  ratio %8.3f  save %7.2f%%  C %9.1f MiB/s  "
                                "D %9.1f MiB/s  C-P99 %9.1fus  mem %8llu\n",
                                row.type.c_str(), row.sizeLabel.c_str(), row.codec.c_str(), row.level, row.original,
                                row.compressed, row.ratio, row.saving, row.cMBs, row.dMBs, row.cP99, row.cPeakMem);
                    std::fflush(stdout);
                    rows.push_back(row);
                }
            }
        }
    }

    const auto v = cmpr::libraryVersion();
    if (!jsonPath.empty()) {
        std::ofstream o(jsonPath);
        o << "{\n  \"library\": \"" << v.string << "\",\n  \"hardware_threads\": " << std::thread::hardware_concurrency()
          << ",\n  \"rows\": [\n";
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            o << std::format("    {{\"type\":\"{}\",\"size\":\"{}\",\"codec\":\"{}\",\"level\":{},\"original\":{},"
                             "\"compressed\":{},\"ratio\":{:.4f},\"saving_percent\":{:.3f},\"compress_mib_s\":{:.2f},"
                             "\"decompress_mib_s\":{:.2f},\"compress_us\":{{\"mean\":{:.3f},\"p50\":{:.3f},"
                             "\"p95\":{:.3f},\"p99\":{:.3f}}},\"decompress_us\":{{\"mean\":{:.3f},\"p50\":{:.3f},"
                             "\"p95\":{:.3f},\"p99\":{:.3f}}},\"compress_peak_codec_memory\":{},"
                             "\"decompress_peak_codec_memory\":{},\"compress_allocs_per_call\":{:.2f},"
                             "\"decompress_allocs_per_call\":{:.2f},\"iterations\":{}}}{}\n",
                             r.type, r.sizeLabel, r.codec, r.level, r.original, r.compressed, r.ratio, r.saving,
                             r.cMBs, r.dMBs, r.cMean, r.cP50, r.cP95, r.cP99, r.dMean, r.dP50, r.dP95, r.dP99,
                             r.cPeakMem, r.dPeakMem, r.cAllocs, r.dAllocs, r.iterations,
                             i + 1 < rows.size() ? "," : "");
        }
        o << "  ]\n}\n";
    }
    if (!mdPath.empty()) {
        std::ofstream o(mdPath);
        o << "| Data | Size | Codec | Level | Compressed | Ratio | Saving % | Comp MiB/s | Decomp MiB/s | "
             "Comp P50/P95/P99 µs | Decomp P50/P95/P99 µs | Comp peak mem | Decomp peak mem |\n";
        o << "|---|---|---|---:|---:|---:|---:|---:|---:|---|---|---:|---:|\n";
        for (const auto& r : rows) {
            o << std::format("| {} | {} | {} | {} | {} | {:.3f} | {:.2f} | {:.1f} | {:.1f} | {:.1f} / {:.1f} / {:.1f} | "
                             "{:.1f} / {:.1f} / {:.1f} | {} | {} |\n",
                             r.type, r.sizeLabel, r.codec, r.level, r.compressed, r.ratio, r.saving, r.cMBs, r.dMBs,
                             r.cP50, r.cP95, r.cP99, r.dP50, r.dP95, r.dP99, r.cPeakMem, r.dPeakMem);
        }
    }
    return 0;
}
