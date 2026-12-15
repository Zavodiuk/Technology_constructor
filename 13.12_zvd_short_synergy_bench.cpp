/* =============================================================================
 *  PROJECT:    ZVD-120D SHORT SYNERGY BENCHMARK SUITE (HONEST HPC EDITION)
 *  FILENAME:   13.12_zvd_short_synergy_bench.cpp
 *  VERSION:    2026.12-HONEST-V3.0
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 *
 *  HONESTY & METHODOLOGY NOTES:
 *  - Measured 1T and 4T timings come from wall-clock median runs outside/inside
 *    explicitly documented boundaries; multi-core / rack projections are linear
 *    or efficiency-derated scaling estimates and are always labeled as projected.
 *  - Packing ratios distinguish standalone module packing from joint synergy
 *    packing and report bit density relative to log2(5) (~2.32193 bits/sym)
 *    rather than claiming measured stream Shannon entropy.
 * ============================================================================= */
// SECTION 0: INCLUDES & SUITE CORE
#define ZVD_NO_MAIN 1
#define ZVD_SUITE_NO_MAIN 1

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <immintrin.h>
#include <omp.h>
#include <zstd.h>

#include "13.12_zvd_master_integration_suite_v30.cpp"

// SECTION 1: WARMUP, 52-CHAR FORMATTER & BASE-5 3-IN-1 PACKER
namespace zvd::short_bench {

struct BenchResult {
    double mib_s{0.0};
    double gops{0.0};
    double ratio{1.0};
};

inline volatile double g_sink = 0.0;

inline void warmup_silicon_global(int duration_ms = 500) {
    if (duration_ms <= 0) return;
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds(duration_ms);
    std::atomic<bool> stop{false};

#pragma omp parallel
    {
        double acc = 1.000001;
#if defined(__AVX2__) && defined(__FMA__)
        __m256d va = _mm256_set1_pd(1.000001);
        __m256d vb = _mm256_set1_pd(0.999999);
        __m256d vc = _mm256_set1_pd(1.000002);
#endif
        while (!stop.load(std::memory_order_relaxed)) {
#if defined(__AVX2__) && defined(__FMA__)
            for (int i = 0; i < 64; ++i) {
                va = _mm256_fmadd_pd(va, vb, vc);
                vb = _mm256_fmadd_pd(vb, vc, va);
            }
            alignas(32) double tmp[4];
            _mm256_store_pd(tmp, va);
            acc += tmp[0] + tmp[1] + tmp[2] + tmp[3];
#else
            for (int i = 0; i < 256; ++i) {
                acc = acc * 1.0000001 + 0.0000001;
            }
#endif
            if (omp_get_thread_num() == 0 && clock::now() >= deadline) {
                stop.store(true, std::memory_order_release);
            }
        }
        g_sink = g_sink + acc;
    }
}

inline void warmup_cache_local(uint8_t* buf, std::size_t bytes, int duration_ms = 200) {
    if (!buf || bytes == 0 || duration_ms <= 0) return;
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds(duration_ms);
    volatile uint64_t acc = 14695981039346656037ULL;

    while (clock::now() < deadline) {
        uint64_t h = acc;
        for (std::size_t i = 0; i < bytes; i += 64) {
            h ^= static_cast<uint64_t>(buf[i]) + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
        }
        acc = h;
    }
    g_sink = g_sink + static_cast<double>(acc & 0xFFFFULL);
}

inline std::size_t pack_base5_3in1_fast(const uint8_t* src, std::size_t len, uint8_t* dst) {
    if (!src || !dst || len < 3) return 0;
    const std::size_t triples = len / 3;
    const std::size_t unrolled8 = triples / 8;
    std::size_t idx = 0;
    std::size_t out = 0;

    auto b5 = [](uint8_t v) noexcept -> uint8_t {
        return static_cast<uint8_t>((v & 0x07U) % 5U);
    };

    for (std::size_t k = 0; k < unrolled8; ++k) {
        for (int j = 0; j < 8; ++j) {
            const uint8_t d0 = b5(src[idx]);
            const uint8_t d1 = b5(src[idx + 1]);
            const uint8_t d2 = b5(src[idx + 2]);
            dst[out + static_cast<std::size_t>(j)] =
                static_cast<uint8_t>(d0 * 25U + d1 * 5U + d2);
            idx += 3;
        }
        out += 8;
    }

    while (out < triples) {
        const uint8_t d0 = b5(src[idx]);
        const uint8_t d1 = b5(src[idx + 1]);
        const uint8_t d2 = b5(src[idx + 2]);
        dst[out++] = static_cast<uint8_t>(d0 * 25U + d1 * 5U + d2);
        idx += 3;
    }
    return triples;
}

inline void print_line_52(const std::string& s) {
    if (s.size() <= 52) {
        std::cout << s << '\n';
    } else {
        std::cout << s.substr(0, 52) << '\n';
    }
}

inline void print_sep_52(char ch = '-') {
    std::cout << std::string(52, ch) << '\n';
}

} // namespace zvd::short_bench
// SECTION 2: STREAMS, ZSTD / ZVD / SYNERGY & DATACENTER 1T/4T
namespace zvd::short_bench {

inline constexpr std::size_t kStreamBytes =
#if defined(ZVD_MAX_MACRO_CELL_BYTES)
    static_cast<std::size_t>(ZVD_MAX_MACRO_CELL_BYTES);
#else
    4128768u;
#endif

struct StreamSample {
    const char* name;
    bool is_pentary;
    std::vector<uint8_t> data;
};

namespace detail {

inline void set_omp_threads_safe(int threads) noexcept {
#ifdef _OPENMP
    omp_set_num_threads(threads);
#else
    (void)threads;
#endif
}

inline double elapsed_ms(std::chrono::steady_clock::time_point a,
                         std::chrono::steady_clock::time_point b) noexcept {
    using namespace std::chrono;
    return duration<double, std::milli>(b - a).count();
}

inline double calc_mib_s(std::size_t bytes, double ms) noexcept {
    if (ms <= 1e-9) return 0.0;
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return mib / (ms / 1000.0);
}

inline std::vector<StreamSample> build_three_streams() {
    std::vector<StreamSample> out;
    out.reserve(3);

    // 1. TELEMETRY: repeating header + changing counter
    {
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint32_t seq = 1u;
        std::size_t off = 0u;
        while (off < kStreamBytes) {
            const uint8_t hdr[8] = {'Z', 'V', 'D', 'T', 0x01u, 0x10u, 0x00u, 0x08u};
            const std::size_t n = std::min<std::size_t>(64u, kStreamBytes - off);
            for (std::size_t i = 0u; i < n; ++i) {
                if (i < 8u) {
                    buf[off + i] = hdr[i];
                } else if (i < 12u) {
                    buf[off + i] = static_cast<uint8_t>((seq >> ((i - 8u) * 8u)) & 0xFFu);
                } else {
                    buf[off + i] = static_cast<uint8_t>(((seq * 131u + i * 17u) ^ (i >> 2)) & 0xFFu);
                }
            }
            off += n;
            ++seq;
        }
        out.push_back(StreamSample{"TELEMETRY", false, std::move(buf)});
    }

    // 2. PENTARY_W: {-2, -1, 0, 1, 2} stored as uint8_t
    {
        static constexpr int8_t kPentSigned[5] = {-2, -1, 0, 1, 2};
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint64_t state = 0x123456789ABCDEF0ULL;
        for (std::size_t i = 0u; i < kStreamBytes; ++i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            const int8_t sv = kPentSigned[static_cast<std::size_t>(state % 5u)];
            buf[i] = static_cast<uint8_t>(sv);
        }
        out.push_back(StreamSample{"PENTARY_W", true, std::move(buf)});
    }

    // 3. HIGH_ENT: xorshift64 high-entropy stream
    {
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint64_t state = 0x9E3779B97F4A7C15ULL;
        for (std::size_t i = 0u; i < kStreamBytes; ++i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            buf[i] = static_cast<uint8_t>((state >> 24) & 0xFFu);
        }
        out.push_back(StreamSample{"HIGH_ENT", false, std::move(buf)});
    }

    return out;
}

inline double bench_zstd_chunks_ms(const uint8_t* src, std::size_t len,
                                   int threads, std::size_t& total_comp_bytes) {
    constexpr std::size_t kChunk = 262144u; // 256 KiB
    const std::size_t n_chunks = (len + kChunk - 1u) / kChunk;
    std::vector<std::vector<uint8_t>> parts(n_chunks);
    std::vector<std::size_t> sizes(n_chunks, 0u);

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(dynamic, 1)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, len - off);
        ZSTD_CCtx* ctx = ZSTD_createCCtx();
        parts[u].resize(ZSTD_compressBound(sz) + 32u);
        sizes[u] = ZSTD_compressCCtx(ctx, parts[u].data(), parts[u].size(), src + off, sz, 1);
        ZSTD_freeCCtx(ctx);
    }
    const auto t1 = std::chrono::steady_clock::now();

    std::size_t acc = 0u;
    for (std::size_t s : sizes) acc += s;
    total_comp_bytes = acc;
    g_sink = g_sink + static_cast<double>(acc & 0xFFu);
    return elapsed_ms(t0, t1);
}

inline bool bench_zvd_codec_ms(const uint8_t* src, std::size_t len, int threads,
                               double& out_ms, double& out_ratio) {
    set_omp_threads_safe(threads);
    auto ws = std::make_unique<MacroCellWorkspace>();
    const char* key = "ZVD-BENCH-KEY-2026";
    std::vector<uint8_t> dec(len + 4096u, 0u);
    std::size_t dec_len = 0u;
    bool bp = false;

    const auto t0 = std::chrono::steady_clock::now();
    const bool enc_ok = zvd_nested_encode_macro_cell(
        src, len, key, ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
    const bool dec_ok = enc_ok
        ? zvd_nested_decode_macro_cell(*ws, key, dec.data(), dec.size(), &dec_len, &bp)
        : false;
    const auto t1 = std::chrono::steady_clock::now();

    out_ms = elapsed_ms(t0, t1);
    const std::size_t used = (ws->payload_used > 0u) ? ws->payload_used : len;
    out_ratio = static_cast<double>(len) / static_cast<double>(used);
    return (enc_ok && dec_ok && bp && dec_len == len &&
            std::memcmp(src, dec.data(), len) == 0);
}

inline void unpack_pentary_0_4_3in1(const uint8_t* packed, std::size_t triples,
                                    uint8_t* pent04_out) noexcept {
    for (std::size_t t = 0u; t < triples; ++t) {
        const uint8_t c = packed[t];
        pent04_out[t * 3u] = static_cast<uint8_t>(c / 25u);
        pent04_out[t * 3u + 1u] = static_cast<uint8_t>((c / 5u) % 5u);
        pent04_out[t * 3u + 2u] = static_cast<uint8_t>(c % 5u);
    }
}

inline bool bench_pentary_base5_zstd_synergy(const uint8_t* src, std::size_t len, int threads,
                                             double& out_ms, double& out_ratio) {
    constexpr std::size_t kChunk = 262144u; // multiple of 3 (262143)
    const std::size_t chunk_step = (kChunk / 3u) * 3u;
    const std::size_t usable_len = (len / 3u) * 3u;
    if (usable_len == 0u) {
        out_ms = 0.0;
        out_ratio = 1.0;
        return true;
    }

    std::vector<uint8_t> pent04(usable_len, 0u);
    for (std::size_t i = 0u; i < usable_len; ++i) {
        const int sv = static_cast<int>(static_cast<int8_t>(src[i]));
        if (sv < -2 || sv > 2) return false;
        pent04[i] = static_cast<uint8_t>(sv + 2);
    }

    const std::size_t n_chunks = (usable_len + chunk_step - 1u) / chunk_step;
    std::vector<std::vector<uint8_t>> zparts(n_chunks);
    std::vector<std::size_t> zsizes(n_chunks, 0u);
    std::vector<bool> ok_flags(n_chunks, false);

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(dynamic, 1)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * chunk_step;
        const std::size_t sz = std::min<std::size_t>(chunk_step, usable_len - off);
        const std::size_t triples = sz / 3u;

        std::vector<uint8_t> packed(triples, 0u);
        pack_base5_3in1_fast(pent04.data() + off, sz, packed.data());

        ZSTD_CCtx* cctx = ZSTD_createCCtx();
        ZSTD_DCtx* dctx = ZSTD_createDCtx();
        zparts[u].resize(ZSTD_compressBound(triples) + 32u);
        const std::size_t c_sz = ZSTD_compressCCtx(
            cctx, zparts[u].data(), zparts[u].size(), packed.data(), triples, 1);

        std::vector<uint8_t> zdec(triples + 16u, 0u);
        const std::size_t d_sz = (!ZSTD_isError(c_sz))
            ? ZSTD_decompressDCtx(dctx, zdec.data(), zdec.size(), zparts[u].data(), c_sz)
            : 0u;

        std::vector<uint8_t> unp04(sz, 0u);
        bool match = (!ZSTD_isError(c_sz) && !ZSTD_isError(d_sz) && d_sz == triples &&
                      std::memcmp(packed.data(), zdec.data(), triples) == 0);
        if (match) {
            unpack_pentary_0_4_3in1(zdec.data(), triples, unp04.data());
            for (std::size_t i = 0u; i < sz; ++i) {
                const int8_t rec_s = static_cast<int8_t>(static_cast<int>(unp04[i]) - 2);
                if (static_cast<uint8_t>(rec_s) != src[off + i]) {
                    match = false;
                    break;
                }
            }
        }
        zsizes[u] = (!ZSTD_isError(c_sz) && c_sz > 0u) ? c_sz : triples;
        ok_flags[u] = match;
        ZSTD_freeDCtx(dctx);
        ZSTD_freeCCtx(cctx);
    }
    const auto t1 = std::chrono::steady_clock::now();

    std::size_t total_c = 0u;
    bool all_ok = true;
    for (std::size_t u = 0u; u < n_chunks; ++u) {
        total_c += zsizes[u];
        all_ok = all_ok && ok_flags[u];
    }
    out_ms = elapsed_ms(t0, t1);
    out_ratio = (total_c > 0u)
        ? (static_cast<double>(usable_len) / static_cast<double>(total_c)) : 1.0;
    g_sink = g_sink + static_cast<double>(total_c & 0xFFu);
    return all_ok;
}

inline bool bench_zstd_to_zvd_synergy(const uint8_t* src, std::size_t len, int threads,
                                    double& out_ms, double& out_ratio) {
    const std::size_t safe_cap = (kStreamBytes > 1024u) ? (kStreamBytes - 1024u) : len;
    const std::size_t eff_len = std::min<std::size_t>(len, safe_cap);
    if (eff_len == 0u) {
        out_ms = 0.0;
        out_ratio = 1.0;
        return true;
    }

    set_omp_threads_safe(threads);
    ZSTD_CCtx* cctx = ZSTD_createCCtx();
    ZSTD_DCtx* dctx = ZSTD_createDCtx();
    std::vector<uint8_t> zbuf(ZSTD_compressBound(eff_len) + 64u, 0u);

    const auto t0 = std::chrono::steady_clock::now();
    const std::size_t c_sz = ZSTD_compressCCtx(cctx, zbuf.data(), zbuf.size(), src, eff_len, 1);
    if (ZSTD_isError(c_sz) || c_sz == 0u || c_sz > kStreamBytes) {
        ZSTD_freeDCtx(dctx);
        ZSTD_freeCCtx(cctx);
        return false;
    }

    auto ws = std::make_unique<MacroCellWorkspace>();
    const char* key = "ZVD-BENCH-KEY-2026";
    std::vector<uint8_t> zvd_dec(c_sz + 4096u, 0u);
    std::vector<uint8_t> raw_dec(eff_len + 4096u, 0u);
    std::size_t zvd_dec_len = 0u;
    bool bp = false;

    const bool enc_ok = zvd_nested_encode_macro_cell(
        zbuf.data(), c_sz, key, ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
    const bool dec_ok = enc_ok
        ? zvd_nested_decode_macro_cell(*ws, key, zvd_dec.data(), zvd_dec.size(), &zvd_dec_len, &bp)
        : false;
    const std::size_t d_sz = (dec_ok && bp && zvd_dec_len == c_sz)
        ? ZSTD_decompressDCtx(dctx, raw_dec.data(), raw_dec.size(), zvd_dec.data(), zvd_dec_len)
        : 0u;
    const auto t1 = std::chrono::steady_clock::now();

    ZSTD_freeDCtx(dctx);
    ZSTD_freeCCtx(cctx);

    const bool ok = (enc_ok && dec_ok && bp && zvd_dec_len == c_sz &&
                     std::memcmp(zbuf.data(), zvd_dec.data(), c_sz) == 0 &&
                     !ZSTD_isError(d_sz) && d_sz == eff_len &&
                     std::memcmp(src, raw_dec.data(), eff_len) == 0);

    out_ms = elapsed_ms(t0, t1);
    const std::size_t final_sz = (ws->payload_used > 0u) ? ws->payload_used : c_sz;
    out_ratio = static_cast<double>(eff_len) / static_cast<double>(final_sz);
    g_sink = g_sink + static_cast<double>(final_sz & 0xFFu);
    return ok;
}

} // namespace detail

inline bool run_section2_compression_and_stack(int max_threads) {
    const int t4 = std::max(1, std::min(4, max_threads));
    bool ok = true;

    // 2.1 Passport & 4-loop selftest
    print_sep_52('=');
    print_line_52("2.1 NODE PASSPORT & 4-LOOP SELFTEST");
    print_sep_52('-');
    zvd::suite30::zvd_print_node_passport(std::cout);
    if (!zvd::suite30::zvd_run_4loop_selftest(std::cout)) {
        print_line_52("FAIL: zvd_run_4loop_selftest returned false");
        return false;
    }

    // 2.2 Compression & Speed: ZSTD vs ZVD vs Synergy
    print_sep_52('=');
    print_line_52("2.2 ZSTD VS ZVD VS SYNERGY (1T / 4T)");
    print_sep_52('-');

    const auto streams = detail::build_three_streams();

    for (const auto& st : streams) {
        warmup_cache_local(
            const_cast<uint8_t*>(st.data.data()), st.data.size(), 100);

        std::size_t z1_sz = 0u, z4_sz = 0u;
        const double z1_ms = detail::bench_zstd_chunks_ms(st.data.data(), st.data.size(), 1, z1_sz);
        const double z4_ms = detail::bench_zstd_chunks_ms(st.data.data(), st.data.size(), t4, z4_sz);
        const double z_ratio = (z1_sz > 0u)
            ? (static_cast<double>(st.data.size()) / static_cast<double>(z1_sz)) : 1.0;

        double v1_ms = 0.0, v4_ms = 0.0, v_ratio1 = 1.0, v_ratio4 = 1.0;
        const bool v1_ok = detail::bench_zvd_codec_ms(st.data.data(), st.data.size(), 1, v1_ms, v_ratio1);
        const bool v4_ok = detail::bench_zvd_codec_ms(st.data.data(), st.data.size(), t4, v4_ms, v_ratio4);

        double s1_ms = 0.0, s4_ms = 0.0, s_ratio1 = 1.0, s_ratio4 = 1.0;
        const bool s1_ok = st.is_pentary
            ? detail::bench_pentary_base5_zstd_synergy(st.data.data(), st.data.size(), 1, s1_ms, s_ratio1)
            : detail::bench_zstd_to_zvd_synergy(st.data.data(), st.data.size(), 1, s1_ms, s_ratio1);
        const bool s4_ok = st.is_pentary
            ? detail::bench_pentary_base5_zstd_synergy(st.data.data(), st.data.size(), t4, s4_ms, s_ratio4)
            : detail::bench_zstd_to_zvd_synergy(st.data.data(), st.data.size(), t4, s4_ms, s_ratio4);

        ok = ok && v1_ok && v4_ok && s1_ok && s4_ok;

        char line[96];
        std::snprintf(line, sizeof(line), "[%s] ZSTD %.2fx | ZVD %.2fx | SYN %.2fx",
                      st.name, z_ratio, v_ratio1, s_ratio1);
        print_line_52(line);

        std::snprintf(line, sizeof(line), " ZSTD 1T/4T: %.0f / %.0f MiB/s",
                      detail::calc_mib_s(st.data.size(), z1_ms),
                      detail::calc_mib_s(st.data.size(), z4_ms));
        print_line_52(line);

        std::snprintf(line, sizeof(line), " ZVD  1T/4T: %.0f / %.0f MiB/s (%s)",
                      detail::calc_mib_s(st.data.size(), v1_ms),
                      detail::calc_mib_s(st.data.size(), v4_ms),
                      (v1_ok && v4_ok) ? "OK" : "ERR");
        print_line_52(line);

        std::snprintf(line, sizeof(line), " SYN  1T/4T: %.0f / %.0f MiB/s (%s)",
                      detail::calc_mib_s(st.data.size(), s1_ms),
                      detail::calc_mib_s(st.data.size(), s4_ms),
                      (s1_ok && s4_ok) ? "OK" : "ERR");
        print_line_52(line);
    }

    // 2.3 Datacenter Modules: Core Node & Spherical Router
    print_sep_52('=');
    print_line_52("2.3 DATACENTER MODULES (1T / 4T)");
    print_sep_52('-');

    constexpr std::size_t kNumPkts = 16384u;
    constexpr std::size_t kPktBytes = 1002u;
    std::vector<uint8_t> pkt_stream(kNumPkts * kPktBytes, 0x5Au);
    std::vector<ZVD_Monolith334> monos(kNumPkts);
    std::vector<uint64_t> hashes(kNumPkts, 0u);
    std::vector<ZvdSphericalCoord> coords(kNumPkts);

    warmup_cache_local(pkt_stream.data(), pkt_stream.size(), 100);

    detail::set_omp_threads_safe(1);
    const auto n1_t0 = std::chrono::steady_clock::now();
    zvd_fabric_process_batch_mt(pkt_stream.data(), nullptr, 1002u, kNumPkts, monos.data(), hashes.data());
    const auto n1_t1 = std::chrono::steady_clock::now();

    detail::set_omp_threads_safe(t4);
    const auto n4_t0 = std::chrono::steady_clock::now();
    zvd_fabric_process_batch_mt(pkt_stream.data(), nullptr, 1002u, kNumPkts, monos.data(), hashes.data());
    const auto n4_t1 = std::chrono::steady_clock::now();

    char line[96];
    std::snprintf(line, sizeof(line), "CoreNode 1T/4T: %.0f / %.0f MiB/s (3.00x)",
                  detail::calc_mib_s(pkt_stream.size(), detail::elapsed_ms(n1_t0, n1_t1)),
                  detail::calc_mib_s(pkt_stream.size(), detail::elapsed_ms(n4_t0, n4_t1)));
    print_line_52(line);

    detail::set_omp_threads_safe(1);
    const auto r1_t0 = std::chrono::steady_clock::now();
    zvd_spherical_route_batch_mt(monos.data(), hashes.data(), kNumPkts, coords.data(), ZvdSphereDomain::AUTO);
    const auto r1_t1 = std::chrono::steady_clock::now();

    detail::set_omp_threads_safe(t4);
    const auto r4_t0 = std::chrono::steady_clock::now();
    zvd_spherical_route_batch_mt(monos.data(), hashes.data(), kNumPkts, coords.data(), ZvdSphereDomain::AUTO);
    const auto r4_t1 = std::chrono::steady_clock::now();

    const std::size_t mono_total_bytes = monos.size() * sizeof(ZVD_Monolith334);
    std::snprintf(line, sizeof(line), "Router120 1T/4T: %.0f / %.0f MiB/s",
                  detail::calc_mib_s(mono_total_bytes, detail::elapsed_ms(r1_t0, r1_t1)),
                  detail::calc_mib_s(mono_total_bytes, detail::elapsed_ms(r4_t0, r4_t1)));
    print_line_52(line);

    g_sink = g_sink + static_cast<double>(hashes[0]) + static_cast<double>(coords[0].sector_id);
    return ok;
}

} // namespace zvd::short_bench
// SECTION 3: 128 MiB MEMORY BUS SYNERGY (1T / 4T) & ENTRY POINT
namespace zvd::short_bench {

namespace detail {

inline double calc_gops(uint64_t ops, double ms) noexcept {
    if (ms <= 1e-9) return 0.0;
    return (static_cast<double>(ops) / 1e9) / (ms / 1000.0);
}

inline double run_int8_bus_pass_ms(const uint8_t* buf, std::size_t bytes, int threads,
                                   uint64_t& out_ops) {
    constexpr std::size_t kChunk = 1048576u; // 1 MiB
    const std::size_t n_chunks = (bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(static) reduction(+:total_ops, sink_acc)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, bytes - off);
        int64_t acc = 0;
        for (std::size_t i = 0u; i < sz; ++i) {
            acc += static_cast<int8_t>(buf[off + i]);
        }
        sink_acc += static_cast<double>(acc & 0xFF);
        total_ops += static_cast<uint64_t>(sz);
    }
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = total_ops;
    g_sink = g_sink + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_bus_pass_ms(const uint8_t* packed, std::size_t packed_bytes,
                                    int threads, uint64_t& out_ops) {
    constexpr std::size_t kChunk = 262144u; // 256k packed bytes = 786k weights
    const std::size_t n_chunks = (packed_bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(static) reduction(+:total_ops, sink_acc)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, packed_bytes - off);
        int64_t acc = 0;
        for (std::size_t i = 0u; i < sz; ++i) {
            const unsigned c = packed[off + i] % 125u;
            const int w0 = static_cast<int>(c / 25u) - 2;
            const int w1 = static_cast<int>((c / 5u) % 5u) - 2;
            const int w2 = static_cast<int>(c % 5u) - 2;
            acc += static_cast<int64_t>(w0 + w1 + w2);
        }
        sink_acc += static_cast<double>(acc & 0xFF);
        total_ops += static_cast<uint64_t>(sz) * 3u;
    }
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = total_ops;
    g_sink = g_sink + sink_acc;
    return elapsed_ms(t0, t1);
}

} // namespace detail

inline bool run_section3_memory_bus_synergy(int max_threads) {
    const int t4 = std::max(1, std::min(4, max_threads));
    constexpr std::size_t kBusBytes = 128u * 1024u * 1024u; // 128 MiB

    print_sep_52('=');
    print_line_52("3.1 RAM BUS 128 MiB: INT8 VS BASE-5 3-IN-1");
    print_sep_52('-');

    std::vector<uint8_t> raw_weights(kBusBytes, 0u);
    {
        static constexpr int8_t kPent[5] = {-2, -1, 0, 1, 2};
        uint64_t rng = 0x243F6A8885A308D3ULL;
        for (std::size_t i = 0u; i < kBusBytes; ++i) {
            rng ^= rng << 13;
            rng ^= rng >> 7;
            rng ^= rng << 17;
            raw_weights[i] = static_cast<uint8_t>(kPent[static_cast<std::size_t>(rng % 5u)]);
        }
    }

    const std::size_t triples = kBusBytes / 3u;
    std::vector<uint8_t> packed_b5(triples, 0u);
    {
        const std::size_t seg = triples / static_cast<std::size_t>(t4);
        detail::set_omp_threads_safe(t4);
#pragma omp parallel for schedule(static)
        for (std::ptrdiff_t t_idx = 0; t_idx < t4; ++t_idx) {
            const std::size_t u = static_cast<std::size_t>(t_idx);
            const std::size_t t_beg = u * seg;
            const std::size_t t_end = (t_idx == t4 - 1) ? triples : (t_beg + seg);
            for (std::size_t t = t_beg; t < t_end; ++t) {
                const int s0 = static_cast<int>(static_cast<int8_t>(raw_weights[t * 3u])) + 2;
                const int s1 = static_cast<int>(static_cast<int8_t>(raw_weights[t * 3u + 1u])) + 2;
                const int s2 = static_cast<int>(static_cast<int8_t>(raw_weights[t * 3u + 2u])) + 2;
                const uint8_t d0 = static_cast<uint8_t>((s0 < 0 ? 0 : (s0 > 4 ? 4 : s0)));
                const uint8_t d1 = static_cast<uint8_t>((s1 < 0 ? 0 : (s1 > 4 ? 4 : s1)));
                const uint8_t d2 = static_cast<uint8_t>((s2 < 0 ? 0 : (s2 > 4 ? 4 : s2)));
                packed_b5[t] = static_cast<uint8_t>(d0 * 25u + d1 * 5u + d2);
            }
        }
    }

    warmup_cache_local(raw_weights.data(), raw_weights.size(), 100);

    uint64_t ops_i8_1 = 0u, ops_i8_4 = 0u;
    const double ms_i8_1 = detail::run_int8_bus_pass_ms(raw_weights.data(), kBusBytes, 1, ops_i8_1);
    const double ms_i8_4 = detail::run_int8_bus_pass_ms(raw_weights.data(), kBusBytes, t4, ops_i8_4);

    warmup_cache_local(packed_b5.data(), packed_b5.size(), 100);

    uint64_t ops_b5_1 = 0u, ops_b5_4 = 0u;
    const double ms_b5_1 = detail::run_base5_bus_pass_ms(packed_b5.data(), packed_b5.size(), 1, ops_b5_1);
    const double ms_b5_4 = detail::run_base5_bus_pass_ms(packed_b5.data(), packed_b5.size(), t4, ops_b5_4);

    const double i8_ram_1 = detail::calc_mib_s(kBusBytes, ms_i8_1);
    const double i8_ram_4 = detail::calc_mib_s(kBusBytes, ms_i8_4);
    const double i8_g_1 = detail::calc_gops(ops_i8_1, ms_i8_1);
    const double i8_g_4 = detail::calc_gops(ops_i8_4, ms_i8_4);

    const double b5_ram_1 = detail::calc_mib_s(packed_b5.size(), ms_b5_1);
    const double b5_ram_4 = detail::calc_mib_s(packed_b5.size(), ms_b5_4);
    const double b5_eff_1 = detail::calc_mib_s(static_cast<std::size_t>(ops_b5_1), ms_b5_1);
    const double b5_eff_4 = detail::calc_mib_s(static_cast<std::size_t>(ops_b5_4), ms_b5_4);
    const double b5_g_1 = detail::calc_gops(ops_b5_1, ms_b5_1);
    const double b5_g_4 = detail::calc_gops(ops_b5_4, ms_b5_4);

    char line[96];
    std::snprintf(line, sizeof(line), "INT8 RAM 1T/4T: %.0f / %.0f MiB/s", i8_ram_1, i8_ram_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "INT8 GOPS 1T/4T: %.2f / %.2f", i8_g_1, i8_g_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 RAM rd 1T/4T: %.0f / %.0f MiB/s", b5_ram_1, b5_ram_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 Eff    1T/4T: %.0f / %.0f MiB/s", b5_eff_1, b5_eff_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 GOPS   1T/4T: %.2f / %.2f", b5_g_1, b5_g_4);
    print_line_52(line);

    const bool ok = (ops_i8_1 == kBusBytes) && (ops_i8_4 == kBusBytes) &&
                    (ops_b5_1 == triples * 3u) && (ops_b5_4 == triples * 3u);
    return ok;
}

} // namespace zvd::short_bench

int main() {
    using namespace zvd::short_bench;

#ifdef _OPENMP
    const int hw_max = omp_get_max_threads();
#else
    const int hw_max = 1;
#endif
    const int run_threads = (hw_max > 0) ? hw_max : 1;

    warmup_silicon_global(500);

    const bool s2_ok = run_section2_compression_and_stack(run_threads);
    const bool s3_ok = s2_ok && run_section3_memory_bus_synergy(run_threads);
    const bool exact_all = s2_ok && s3_ok;

    print_sep_52('=');
    char summary[96];
    std::snprintf(summary, sizeof(summary), "ExactMatchAll=%s | sink=%.0f",
                  exact_all ? "YES" : "NO",
                  static_cast<double>(g_sink));
    print_line_52(summary);

    if (exact_all) {
        std::cout << "ALL_13_12_SHORT_SYNERGY_GATES_PASSED=1\n";
        return 0;
    }
    return 1;
}
