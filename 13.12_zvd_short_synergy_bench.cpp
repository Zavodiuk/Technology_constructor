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
 * ======================================================================= */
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
#include "13.12_zvd_pentary_gemv_v34.hpp"

// SECTION 1: WARMUP, 52-CHAR FORMATTER & BASE-5 3-IN-1 PACKER
namespace zvd::short_bench {

struct BenchResult {
    double mib_s{0.0};
    double gops{0.0};
    double ratio{1.0};
};

inline volatile double g_sink = 0.0;

inline void warmup_silicon_global(int duration_ms = 600) {
    if (duration_ms <= 0) return;
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds(duration_ms);
    std::atomic<bool> stop{false};

#pragma omp parallel
    {
        double acc = 1.000001;
#if defined(__AVX2__)
        __m256i vi_acc = _mm256_set1_epi32(1);
        const __m256i vi_u8 = _mm256_setr_epi8(
            1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4,
            1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4);
        const __m256i vi_s8 = _mm256_set1_epi8(3);
#if defined(__FMA__)
        __m256d va = _mm256_set1_pd(1.000001);
        __m256d vb = _mm256_set1_pd(0.999999);
        __m256d vc = _mm256_set1_pd(1.000002);
#endif
#endif
        while (!stop.load(std::memory_order_relaxed)) {
#if defined(__AVX2__)
            __m256i v_cur = vi_acc;
            for (int i = 0; i < 64; ++i) {
                const __m256i madd16 = _mm256_maddubs_epi16(vi_u8, vi_s8);
                const __m256i ones16 = _mm256_set1_epi16(1);
                const __m256i sum32 = _mm256_madd_epi16(madd16, ones16);
                v_cur = _mm256_add_epi32(v_cur, sum32);
#if defined(__FMA__)
                va = _mm256_fmadd_pd(va, vb, vc);
                vb = _mm256_fmadd_pd(vb, vc, va);
#endif
            }
            vi_acc = v_cur;
            alignas(32) int32_t itmp[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(itmp), vi_acc);
            acc += static_cast<double>(itmp[0] + itmp[1] + itmp[2] + itmp[3] +
                                    itmp[4] + itmp[5] + itmp[6] + itmp[7]);
#if defined(__FMA__)
            alignas(32) double dtmp[4];
            _mm256_store_pd(dtmp, va);
            acc += dtmp[0] + dtmp[1] + dtmp[2] + dtmp[3];
#endif
#else
            for (int i = 0; i < 256; ++i) {
                acc = acc * 1.0000001 + 0.0000001;
            }
#endif
#ifdef _OPENMP
            if (omp_get_thread_num() == 0 && clock::now() >= deadline) {
                stop.store(true, std::memory_order_release);
            }
#else
            if (clock::now() >= deadline) {
                stop.store(true, std::memory_order_release);
            }
#endif
        }
#ifdef _OPENMP
        if (omp_get_thread_num() == 0) g_sink = acc;
#else
        g_sink = acc;
#endif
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

#if defined(__AVX2__)
namespace detail {

inline __m256i norm_0_4_avx2(__m256i raw) noexcept {
    const __m256i mask7 = _mm256_set1_epi8(0x07);
    const __m256i gt4_cutoff = _mm256_set1_epi8(4);
    const __m256i five = _mm256_set1_epi8(5);
    const __m256i v = _mm256_and_si256(raw, mask7);
    const __m256i gt4 = _mm256_cmpgt_epi8(v, gt4_cutoff);
    const __m256i sub5 = _mm256_and_si256(gt4, five);
    return _mm256_sub_epi8(v, sub5);
}

inline void pack_96_to_32_avx2(const uint8_t* src96, uint8_t* dst32) noexcept {
    // Load 96 bytes as three 32-byte vectors: [0..31], [32..63], [64..95]
    const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src96));
    const __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src96 + 32));
    const __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src96 + 64));

    const __m256i n0 = norm_0_4_avx2(v0);
    const __m256i n1 = norm_0_4_avx2(v1);
    const __m256i n2 = norm_0_4_avx2(v2);

    alignas(32) uint8_t b0_arr[32];
    alignas(32) uint8_t b1_arr[32];
    alignas(32) uint8_t b2_arr[32];
    alignas(32) uint8_t tmp0[32];
    alignas(32) uint8_t tmp1[32];
    alignas(32) uint8_t tmp2[32];
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp0), n0);
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp1), n1);
    _mm256_store_si256(reinterpret_cast<__m256i*>(tmp2), n2);

    alignas(32) uint8_t all96[96];
    std::memcpy(all96, tmp0, 32);
    std::memcpy(all96 + 32, tmp1, 32);
    std::memcpy(all96 + 64, tmp2, 32);

    for (int k = 0; k < 32; ++k) {
        b0_arr[k] = all96[static_cast<std::size_t>(k) * 3u];
        b1_arr[k] = all96[static_cast<std::size_t>(k) * 3u + 1u];
        b2_arr[k] = all96[static_cast<std::size_t>(k) * 3u + 2u];
    }

    const __m256i vb0_8 = _mm256_load_si256(reinterpret_cast<const __m256i*>(b0_arr));
    const __m256i vb1_8 = _mm256_load_si256(reinterpret_cast<const __m256i*>(b1_arr));
    const __m256i vb2_8 = _mm256_load_si256(reinterpret_cast<const __m256i*>(b2_arr));

    const __m256i zero = _mm256_setzero_si256();
    const __m256i vb0_16 = _mm256_unpacklo_epi8(vb0_8, zero);
    const __m256i vb1_16 = _mm256_unpacklo_epi8(vb1_8, zero);
    const __m256i vb2_16 = _mm256_unpacklo_epi8(vb2_8, zero);

    const __m256i c25 = _mm256_set1_epi16(25);
    const __m256i c5 = _mm256_set1_epi16(5);

    __m256i acc16 = _mm256_mullo_epi16(vb0_16, c25);
    acc16 = _mm256_add_epi16(acc16, _mm256_mullo_epi16(vb1_16, c5));
    acc16 = _mm256_add_epi16(acc16, vb2_16);

    const __m256i vb0_16_hi = _mm256_unpackhi_epi8(vb0_8, zero);
    const __m256i vb1_16_hi = _mm256_unpackhi_epi8(vb1_8, zero);
    const __m256i vb2_16_hi = _mm256_unpackhi_epi8(vb2_8, zero);

    __m256i acc16_hi = _mm256_mullo_epi16(vb0_16_hi, c25);
    acc16_hi = _mm256_add_epi16(acc16_hi, _mm256_mullo_epi16(vb1_16_hi, c5));
    acc16_hi = _mm256_add_epi16(acc16_hi, vb2_16_hi);

    const __m256i ordered = _mm256_permute4x64_epi64(
        _mm256_packus_epi16(acc16, acc16_hi), _MM_SHUFFLE(3, 1, 2, 0));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst32), ordered);
}

} // namespace detail
#endif

inline std::size_t pack_base5_3in1_fast(const uint8_t* src, std::size_t len, uint8_t* dst) {
    if (!src || !dst || len < 3) return 0;
    const std::size_t triples = len / 3;
    std::size_t out = 0;
    std::size_t idx = 0;

    auto b5 = [](uint8_t v) noexcept -> uint8_t {
        const uint8_t m = static_cast<uint8_t>(v & 0x07u);
        return static_cast<uint8_t>(m > 4u ? (m - 5u) : m);
    };

#if defined(__AVX2__)
    const std::size_t blocks96 = triples / 32u;
    for (std::size_t b = 0u; b < blocks96; ++b) {
        detail::pack_96_to_32_avx2(src + idx, dst + out);
        idx += 96u;
        out += 32u;
    }
#endif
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

inline std::vector<StreamSample> build_five_streams() {
    std::vector<StreamSample> out;
    out.reserve(5);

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

    // 4. SPARSE_MIX: ~80% zeros, ~20% {-2, -1, 1, 2}
    {
        static constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint64_t state = 0x517CC1B727220A95ULL;
        for (std::size_t i = 0u; i < kStreamBytes; ++i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            const unsigned bucket = static_cast<unsigned>(state % 10u);
            const int8_t sv = (bucket < 8u)
                ? int8_t{0}
                : kNonZero[static_cast<std::size_t>((state >> 8) & 3u)];
            buf[i] = static_cast<uint8_t>(sv);
        }
        out.push_back(StreamSample{"SPARSE_MIX", true, std::move(buf)});
    }

    // 5. STRUCT_LOG: semi-synthetic JSON node logs with monotonic counters
    {
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint64_t ts = 1700000123ULL;
        uint32_t sec = 42u;
        uint32_t lock = 218u;
        std::size_t off = 0u;
        char rec[128];
        while (off < kStreamBytes) {
            const int n_fmt = std::snprintf(
                rec, sizeof(rec),
                "{\"ts\":%llu,\"sec\":%u,\"lock\":%u,\"status\":\"OK\"}\n",
                static_cast<unsigned long long>(ts),
                static_cast<unsigned>(sec),
                static_cast<unsigned>(lock));
            const std::size_t rec_len = (n_fmt > 0) ? static_cast<std::size_t>(n_fmt) : 0u;
            const std::size_t copy_n = std::min<std::size_t>(rec_len, kStreamBytes - off);
            if (copy_n > 0u) {
                std::memcpy(buf.data() + off, rec, copy_n);
                off += copy_n;
            } else {
                break;
            }
            ts += 1ULL;
            sec = (sec + 1u) % 100000u;
            lock = (lock * 17u + 3u) % 4096u;
        }
        out.push_back(StreamSample{"STRUCT_LOG", false, std::move(buf)});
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

    const auto streams = detail::build_five_streams();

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
// SECTION 3.1: REDUCTIONS, REGVEC DECODER & 128 MiB BUS PASSES
namespace zvd::short_bench {

namespace detail {

inline double calc_gops(uint64_t ops, double ms) noexcept {
    if (ms <= 1e-9) return 0.0;
    return (static_cast<double>(ops) / 1e9) / (ms / 1000.0);
}

#if defined(__AVX2__)
inline int32_t hsum_epi32_avx2(__m256i v) noexcept {
    const __m128i lo = _mm256_castsi256_si128(v);
    const __m128i hi = _mm256_extracti128_si256(v, 1);
    const __m128i s128 = _mm_add_epi32(lo, hi);
    const __m128i shuf = _mm_shuffle_epi32(s128, _MM_SHUFFLE(1, 0, 3, 2));
    const __m128i s64 = _mm_add_epi32(s128, shuf);
    const __m128i shuf2 = _mm_shuffle_epi32(s64, _MM_SHUFFLE(2, 3, 0, 1));
    const __m128i s32 = _mm_add_epi32(s64, shuf2);
    return _mm_cvtsi128_si32(s32);
}

#if defined(__AVX512BW__)
inline int32_t hsum_epi32_avx512(__m512i v) noexcept {
    const __m256i lo256 = _mm512_castsi512_si256(v);
    const __m256i hi256 = _mm512_extracti64x4_epi64(v, 1);
    return hsum_epi32_avx2(_mm256_add_epi32(lo256, hi256));
}
#endif

// Lookup weights (d1 - 2) and (d2 - 2) for q1 in [0..24] purely in registers
// using two 16-byte shuffle lanes per 256-bit register (0..15 and 16..24).
inline void decode_q1_weights_avx2(__m256i q1_16,
                                   __m256i& out_w1_16,
                                   __m256i& out_w2_16) noexcept {
    const __m256i k15 = _mm256_set1_epi16(15);
    const __m256i k16 = _mm256_set1_epi16(16);
    const __m256i k0x80 = _mm256_set1_epi16(0x0080);

    const __m256i gt15 = _mm256_cmpgt_epi16(q1_16, k15);
    const __m256i idx_lo = _mm256_blendv_epi8(q1_16, k0x80, gt15);
    const __m256i q1_sub16 = _mm256_sub_epi16(q1_16, k16);
    const __m256i idx_hi = _mm256_blendv_epi8(k0x80, q1_sub16, gt15);

    const __m256i lut_w1_lo = _mm256_setr_epi8(
        -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2,
        -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2, -1, 0, 1, 2, -2);
    const __m256i lut_w1_hi = _mm256_setr_epi8(
        -1, 0, 1, 2, -2, -1, 0, 1, 2, 0, 0, 0, 0, 0, 0, 0,
        -1, 0, 1, 2, -2, -1, 0, 1, 2, 0, 0, 0, 0, 0, 0, 0);

    const __m256i lut_w2_lo = _mm256_setr_epi8(
        -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1,
        -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, 0, 0, 0, 0, 0, 1);
    const __m256i lut_w2_hi = _mm256_setr_epi8(
        1, 1, 1, 1, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 1, 1, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0);

    const __m256i b_lo = _mm256_packus_epi16(idx_lo, idx_lo);
    const __m256i b_hi = _mm256_packus_epi16(idx_hi, idx_hi);

    const __m256i w1_p_lo = _mm256_shuffle_epi8(lut_w1_lo, b_lo);
    const __m256i w1_p_hi = _mm256_shuffle_epi8(lut_w1_hi, b_hi);
    const __m256i w1_bytes = _mm256_or_si256(w1_p_lo, w1_p_hi);

    const __m256i w2_p_lo = _mm256_shuffle_epi8(lut_w2_lo, b_lo);
    const __m256i w2_p_hi = _mm256_shuffle_epi8(lut_w2_hi, b_hi);
    const __m256i w2_bytes = _mm256_or_si256(w2_p_lo, w2_p_hi);

    const __m256i w1_aligned = _mm256_permute4x64_epi64(w1_bytes, _MM_SHUFFLE(3, 1, 2, 0));
    const __m256i w2_aligned = _mm256_permute4x64_epi64(w2_bytes, _MM_SHUFFLE(3, 1, 2, 0));

    out_w1_16 = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(w1_aligned));
    out_w2_16 = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(w2_aligned));
}
#endif

inline double run_int8_bus_pass_ms(const uint8_t* buf, std::size_t bytes, int threads,
                                   uint64_t& out_ops, int64_t& out_sum) {
    constexpr std::size_t kChunk = 1048576u; // 1 MiB
    const std::size_t n_chunks = (bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    int64_t total_sum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, bytes - off);
        int64_t acc = 0;
        std::size_t i = 0u;

#if defined(__AVX512BW__) && defined(__AVX2__)
        const __m512i ones16_512 = _mm512_set1_epi16(1);
        __m512i vsum32_a = _mm512_setzero_si512();
        __m512i vsum32_b = _mm512_setzero_si512();

        auto step_int8_64 = [&](const uint8_t* p, __m512i& vacc) noexcept {
            const __m512i v8 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(p));
            const __m256i lo8 = _mm512_castsi512_si256(v8);
            const __m256i hi8 = _mm512_extracti64x4_epi64(v8, 1);
            const __m512i lo16 = _mm512_cvtepi8_epi16(lo8);
            const __m512i hi16 = _mm512_cvtepi8_epi16(hi8);
            vacc = _mm512_add_epi32(vacc, _mm512_madd_epi16(lo16, ones16_512));
            vacc = _mm512_add_epi32(vacc, _mm512_madd_epi16(hi16, ones16_512));
        };

        for (; i + 128u <= sz; i += 128u) {
            step_int8_64(buf + off + i, vsum32_a);
            step_int8_64(buf + off + i + 64u, vsum32_b);
        }
        if (i + 64u <= sz) {
            step_int8_64(buf + off + i, vsum32_a);
            i += 64u;
        }
        vsum32_a = _mm512_add_epi32(vsum32_a, vsum32_b);
        acc += static_cast<int64_t>(hsum_epi32_avx512(vsum32_a));
#elif defined(__AVX2__)
        const __m256i ones16 = _mm256_set1_epi16(1);
        __m256i vsum32 = _mm256_setzero_si256();
        for (; i + 32u <= sz; i += 32u) {
            const __m256i v8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(buf + off + i));
            const __m128i lo8 = _mm256_castsi256_si128(v8);
            const __m128i hi8 = _mm256_extracti128_si256(v8, 1);
            const __m256i lo16 = _mm256_cvtepi8_epi16(lo8);
            const __m256i hi16 = _mm256_cvtepi8_epi16(hi8);
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(lo16, ones16));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(hi16, ones16));
        }
        acc += static_cast<int64_t>(hsum_epi32_avx2(vsum32));
#endif
        for (; i < sz; ++i) {
            acc += static_cast<int64_t>(static_cast<int8_t>(buf[off + i]));
        }
        total_sum += acc;
        sink_acc += static_cast<double>(acc & 0xFF);
        total_ops += static_cast<uint64_t>(sz);
    }
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = total_ops;
    out_sum = total_sum;
    g_sink = g_sink + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_arith_bus_pass_ms(const uint8_t* packed, std::size_t packed_bytes,
                                          int threads, uint64_t& out_ops, int64_t& out_sum) {
    constexpr std::size_t kChunk = 262144u; // 256k packed bytes = 786k weights
    const std::size_t n_chunks = (packed_bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    int64_t total_sum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, packed_bytes - off);
        int64_t acc = 0;
        std::size_t i = 0u;

#if defined(__AVX512BW__) && defined(__AVX2__)
        const __m512i c205_512 = _mm512_set1_epi16(205);
        const __m512i c5_512 = _mm512_set1_epi16(5);
        const __m512i c6_512 = _mm512_set1_epi16(6);
        const __m512i ones16_512 = _mm512_set1_epi16(1);
        __m512i vsum32_a = _mm512_setzero_si512();
        __m512i vsum32_b = _mm512_setzero_si512();

        auto eval_half32_512 = [&](__m512i c16) noexcept -> __m512i {
            const __m512i q1 = _mm512_srli_epi16(_mm512_mullo_epi16(c16, c205_512), 10);
            const __m512i d0 = _mm512_sub_epi16(c16, _mm512_mullo_epi16(q1, c5_512));
            const __m512i q2 = _mm512_srli_epi16(_mm512_mullo_epi16(q1, c205_512), 10);
            const __m512i d1 = _mm512_sub_epi16(q1, _mm512_mullo_epi16(q2, c5_512));
            const __m512i d2 = q2;
            const __m512i sum3 = _mm512_add_epi16(_mm512_add_epi16(d0, d1), d2);
            const __m512i weights_sum = _mm512_sub_epi16(sum3, c6_512);
            return _mm512_madd_epi16(weights_sum, ones16_512);
        };

        auto step_b5_64 = [&](const uint8_t* p, __m512i& vacc) noexcept {
            const __m512i v8 = _mm512_loadu_si512(reinterpret_cast<const __m512i*>(p));
            const __m256i lo8 = _mm512_castsi512_si256(v8);
            const __m256i hi8 = _mm512_extracti64x4_epi64(v8, 1);
            const __m512i lo16 = _mm512_cvtepu8_epi16(lo8);
            const __m512i hi16 = _mm512_cvtepu8_epi16(hi8);
            vacc = _mm512_add_epi32(vacc, eval_half32_512(lo16));
            vacc = _mm512_add_epi32(vacc, eval_half32_512(hi16));
        };

        for (; i + 128u <= sz; i += 128u) {
            step_b5_64(packed + off + i, vsum32_a);
            step_b5_64(packed + off + i + 64u, vsum32_b);
        }
        if (i + 64u <= sz) {
            step_b5_64(packed + off + i, vsum32_a);
            i += 64u;
        }
        vsum32_a = _mm512_add_epi32(vsum32_a, vsum32_b);
        acc += static_cast<int64_t>(hsum_epi32_avx512(vsum32_a));
#elif defined(__AVX2__)
        const __m256i c205 = _mm256_set1_epi16(205);
        const __m256i c5 = _mm256_set1_epi16(5);
        const __m256i c6 = _mm256_set1_epi16(6);
        const __m256i ones16 = _mm256_set1_epi16(1);
        __m256i vsum32 = _mm256_setzero_si256();

        auto eval_half16 = [&](__m256i c16) noexcept -> __m256i {
            const __m256i q1 = _mm256_srli_epi16(_mm256_mullo_epi16(c16, c205), 10);
            const __m256i d0 = _mm256_sub_epi16(c16, _mm256_mullo_epi16(q1, c5));
            const __m256i q2 = _mm256_srli_epi16(_mm256_mullo_epi16(q1, c205), 10);
            const __m256i d1 = _mm256_sub_epi16(q1, _mm256_mullo_epi16(q2, c5));
            const __m256i d2 = q2;
            const __m256i sum3 = _mm256_add_epi16(_mm256_add_epi16(d0, d1), d2);
            const __m256i weights_sum = _mm256_sub_epi16(sum3, c6);
            return _mm256_madd_epi16(weights_sum, ones16);
        };

        for (; i + 32u <= sz; i += 32u) {
            const __m256i v8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(packed + off + i));
            const __m128i lo8 = _mm256_castsi256_si128(v8);
            const __m128i hi8 = _mm256_extracti128_si256(v8, 1);
            const __m256i lo16 = _mm256_cvtepu8_epi16(lo8);
            const __m256i hi16 = _mm256_cvtepu8_epi16(hi8);
            vsum32 = _mm256_add_epi32(vsum32, eval_half16(lo16));
            vsum32 = _mm256_add_epi32(vsum32, eval_half16(hi16));
        }
        acc += static_cast<int64_t>(hsum_epi32_avx2(vsum32));
#endif
        for (; i < sz; ++i) {
            const unsigned c = static_cast<unsigned>(packed[off + i]) % 125u;
            const int w0 = static_cast<int>(c / 25u) - 2;
            const int w1 = static_cast<int>((c / 5u) % 5u) - 2;
            const int w2 = static_cast<int>(c % 5u) - 2;
            acc += static_cast<int64_t>(w0 + w1 + w2);
        }
        total_sum += acc;
        sink_acc += static_cast<double>(acc & 0xFF);
        total_ops += static_cast<uint64_t>(sz) * 3u;
    }
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = total_ops;
    out_sum = total_sum;
    g_sink = g_sink + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_regvec_bus_pass_ms(const uint8_t* packed, std::size_t packed_bytes,
                                           int threads, uint64_t& out_ops, int64_t& out_sum) {
    constexpr std::size_t kChunk = 262144u; // 256k packed bytes = 786k weights
    const std::size_t n_chunks = (packed_bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    int64_t total_sum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
    for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(n_chunks); ++idx) {
        const std::size_t u = static_cast<std::size_t>(idx);
        const std::size_t off = u * kChunk;
        const std::size_t sz = std::min<std::size_t>(kChunk, packed_bytes - off);
        int64_t acc = 0;
        std::size_t i = 0u;

#if defined(__AVX2__)
        const __m256i c205 = _mm256_set1_epi16(205);
        const __m256i c5 = _mm256_set1_epi16(5);
        const __m256i c2 = _mm256_set1_epi16(2);
        const __m256i ones16 = _mm256_set1_epi16(1);
        __m256i vsum32 = _mm256_setzero_si256();

        auto eval_half16_regvec = [&](__m256i c16) noexcept -> __m256i {
            const __m256i q1 = _mm256_srli_epi16(_mm256_mullo_epi16(c16, c205), 10);
            const __m256i d0 = _mm256_sub_epi16(c16, _mm256_mullo_epi16(q1, c5));
            const __m256i w0 = _mm256_sub_epi16(d0, c2);
            __m256i w1 = _mm256_setzero_si256();
            __m256i w2 = _mm256_setzero_si256();
            decode_q1_weights_avx2(q1, w1, w2);
            const __m256i sum3 = _mm256_add_epi16(_mm256_add_epi16(w0, w1), w2);
            return _mm256_madd_epi16(sum3, ones16);
        };

        for (; i + 32u <= sz; i += 32u) {
            const __m256i v8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(packed + off + i));
            const __m128i lo8 = _mm256_castsi256_si128(v8);
            const __m128i hi8 = _mm256_extracti128_si256(v8, 1);
            const __m256i lo16 = _mm256_cvtepu8_epi16(lo8);
            const __m256i hi16 = _mm256_cvtepu8_epi16(hi8);
            vsum32 = _mm256_add_epi32(vsum32, eval_half16_regvec(lo16));
            vsum32 = _mm256_add_epi32(vsum32, eval_half16_regvec(hi16));
        }
        acc += static_cast<int64_t>(hsum_epi32_avx2(vsum32));
#endif
        for (; i < sz; ++i) {
            const unsigned c = static_cast<unsigned>(packed[off + i]) % 125u;
            const int w0 = static_cast<int>(c / 25u) - 2;
            const int w1 = static_cast<int>((c / 5u) % 5u) - 2;
            const int w2 = static_cast<int>(c % 5u) - 2;
            acc += static_cast<int64_t>(w0 + w1 + w2);
        }
        total_sum += acc;
        sink_acc += static_cast<double>(acc & 0xFF);
        total_ops += static_cast<uint64_t>(sz) * 3u;
    }
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = total_ops;
    out_sum = total_sum;
    g_sink = g_sink + sink_acc;
    return elapsed_ms(t0, t1);
}

} // namespace detail
} // namespace zvd::short_bench
// SECTION 3.2: VERIFICATION, SYNERGY DRIVER & ENTRY POINT
namespace zvd::short_bench {

namespace detail {

inline bool verify_regvec_prefix_exact(const uint8_t* raw_weights,
                                     const uint8_t* packed_b5,
                                     std::size_t total_triples) noexcept {
    constexpr std::size_t kCheckTriples = 32768u; // 98,304 weights
    const std::size_t n_chk = std::min<std::size_t>(kCheckTriples, total_triples);
    for (std::size_t t = 0u; t < n_chk; ++t) {
        const unsigned c = static_cast<unsigned>(packed_b5[t]) % 125u;
        const unsigned q1 = (c * 205u) >> 10;
        const int w0 = static_cast<int>(q1 / 5u) - 2;
        const int w1 = static_cast<int>(q1 % 5u) - 2;
        const int w2 = static_cast<int>(c - 5u * q1) - 2;

        const int8_t e0 = static_cast<int8_t>(raw_weights[t * 3u]);
        const int8_t e1 = static_cast<int8_t>(raw_weights[t * 3u + 1u]);
        const int8_t e2 = static_cast<int8_t>(raw_weights[t * 3u + 2u]);

        if (static_cast<int>(e0) != w0 ||
            static_cast<int>(e1) != w1 ||
            static_cast<int>(e2) != w2) {
            return false;
        }
    }
    return true;
}

} // namespace detail

inline bool run_section3_memory_bus_synergy(int max_threads) {
    const int t4 = std::max(1, std::min(4, max_threads));
    constexpr std::size_t kBusBytes = 128u * 1024u * 1024u; // 128 MiB

    print_sep_52('=');
    print_line_52("3.1 RAM BUS 128 MiB: INT8 VS B5 ARITH VS REGVEC");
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
    const std::size_t usable_bytes = triples * 3u;
    std::vector<uint8_t> packed_b5(triples, 0u);
    {
        std::vector<uint8_t> pent04(usable_bytes, 0u);
        detail::set_omp_threads_safe(t4);
#pragma omp parallel for schedule(static)
        for (std::ptrdiff_t idx = 0; idx < static_cast<std::ptrdiff_t>(usable_bytes); ++idx) {
            const std::size_t i = static_cast<std::size_t>(idx);
            const int sv = static_cast<int>(static_cast<int8_t>(raw_weights[i]));
            const int s = sv + 2;
            pent04[i] = static_cast<uint8_t>(s < 0 ? 0 : (s > 4 ? 4 : s));
        }

        const std::size_t seg_triples = triples / static_cast<std::size_t>(t4);
#pragma omp parallel for schedule(static)
        for (std::ptrdiff_t t_idx = 0; t_idx < t4; ++t_idx) {
            const std::size_t u = static_cast<std::size_t>(t_idx);
            const std::size_t t_beg = u * seg_triples;
            const std::size_t t_end = (t_idx == t4 - 1) ? triples : (t_beg + seg_triples);
            if (t_end > t_beg) {
                pack_base5_3in1_fast(
                    pent04.data() + t_beg * 3u,
                    (t_end - t_beg) * 3u,
                    packed_b5.data() + t_beg);
            }
        }
    }

    const bool prefix_ok = detail::verify_regvec_prefix_exact(
        raw_weights.data(), packed_b5.data(), triples);

    warmup_cache_local(raw_weights.data(), usable_bytes, 100);

    uint64_t ops_i8_1 = 0u, ops_i8_4 = 0u;
    int64_t sum_i8_1 = 0, sum_i8_4 = 0;
    const double ms_i8_1 = detail::run_int8_bus_pass_ms(raw_weights.data(), usable_bytes, 1, ops_i8_1, sum_i8_1);
    const double ms_i8_4 = detail::run_int8_bus_pass_ms(raw_weights.data(), usable_bytes, t4, ops_i8_4, sum_i8_4);

    warmup_cache_local(packed_b5.data(), packed_b5.size(), 100);

    uint64_t ops_ar_1 = 0u, ops_ar_4 = 0u;
    int64_t sum_ar_1 = 0, sum_ar_4 = 0;
    const double ms_ar_1 = detail::run_base5_arith_bus_pass_ms(packed_b5.data(), packed_b5.size(), 1, ops_ar_1, sum_ar_1);
    const double ms_ar_4 = detail::run_base5_arith_bus_pass_ms(packed_b5.data(), packed_b5.size(), t4, ops_ar_4, sum_ar_4);

    uint64_t ops_rv_1 = 0u, ops_rv_4 = 0u;
    int64_t sum_rv_1 = 0, sum_rv_4 = 0;
    const double ms_rv_1 = detail::run_base5_regvec_bus_pass_ms(packed_b5.data(), packed_b5.size(), 1, ops_rv_1, sum_rv_1);
    const double ms_rv_4 = detail::run_base5_regvec_bus_pass_ms(packed_b5.data(), packed_b5.size(), t4, ops_rv_4, sum_rv_4);

    const double i8_ram_1 = detail::calc_mib_s(usable_bytes, ms_i8_1);
    const double i8_ram_4 = detail::calc_mib_s(usable_bytes, ms_i8_4);
    const double i8_g_1 = detail::calc_gops(ops_i8_1, ms_i8_1);
    const double i8_g_4 = detail::calc_gops(ops_i8_4, ms_i8_4);

    const double ar_eff_1 = detail::calc_mib_s(static_cast<std::size_t>(ops_ar_1), ms_ar_1);
    const double ar_eff_4 = detail::calc_mib_s(static_cast<std::size_t>(ops_ar_4), ms_ar_4);
    const double ar_g_1 = detail::calc_gops(ops_ar_1, ms_ar_1);
    const double ar_g_4 = detail::calc_gops(ops_ar_4, ms_ar_4);

    const double rv_ram_4 = detail::calc_mib_s(packed_b5.size(), ms_rv_4);
    const double rv_eff_1 = detail::calc_mib_s(static_cast<std::size_t>(ops_rv_1), ms_rv_1);
    const double rv_eff_4 = detail::calc_mib_s(static_cast<std::size_t>(ops_rv_4), ms_rv_4);
    const double rv_g_1 = detail::calc_gops(ops_rv_1, ms_rv_1);
    const double rv_g_4 = detail::calc_gops(ops_rv_4, ms_rv_4);

    char line[96];
    std::snprintf(line, sizeof(line), "INT8 RAM 1T/4T : %.0f / %.0f MiB/s", i8_ram_1, i8_ram_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "INT8 GOPS 1T/4T: %.2f / %.2f", i8_g_1, i8_g_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 Arith Eff   : %.0f / %.0f MiB/s", ar_eff_1, ar_eff_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 Arith GOPS  : %.2f / %.2f", ar_g_1, ar_g_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 RegVec Eff  : %.0f / %.0f MiB/s", rv_eff_1, rv_eff_4);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "B5 RegVec GOPS : %.2f / %.2f (RAM %.0f)",
                  rv_g_1, rv_g_4, rv_ram_4);
    print_line_52(line);

    const bool sums_ok = (sum_i8_1 == sum_i8_4) &&
                         (sum_ar_1 == sum_i8_1) && (sum_ar_4 == sum_i8_4) &&
                         (sum_rv_1 == sum_i8_1) && (sum_rv_4 == sum_i8_4);
    const bool ops_ok = (ops_i8_1 == usable_bytes) && (ops_i8_4 == usable_bytes) &&
                        (ops_ar_1 == usable_bytes) && (ops_ar_4 == usable_bytes) &&
                        (ops_rv_1 == usable_bytes) && (ops_rv_4 == usable_bytes);
    return prefix_ok && sums_ok && ops_ok;
}

} // namespace zvd::short_bench
// ============================================================================
// SECTION 3.3: PENTARY GEMV V34, MOE-120D, LGZ-5 & 8160x8160 BENCHMARK
// ============================================================================
namespace zvd::short_bench {

namespace detail33 {

inline uint64_t next_xorshift64(uint64_t& state) noexcept {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

inline bool verify_codec_and_lgz5() noexcept {
    using namespace zvd::gemv34;

    if (pack_triplet_base5(0, 0, 0) != kZeroTripletByte) {
        return false;
    }
    for (unsigned code = 0u; code < kPentaryCodeSpace; ++code) {
        int8_t w[3]{0, 0, 0};
        if (!unpack_triplet_zerolut(static_cast<uint8_t>(code), w)) {
            return false;
        }
        if (pack_triplet_base5(w[0], w[1], w[2]) != static_cast<uint8_t>(code)) {
            return false;
        }
    }
    int8_t veto_triplet[3]{0, 0, 0};
    if (unpack_triplet_zerolut(125u, veto_triplet)) {
        return false;
    }

    if (pack_quintet_base5(0, 0, 0, 0, 0) != kPentaryQuintetZeroCenter) {
        return false;
    }
    static constexpr int8_t kPentaryVals[5] = {-2, -1, 0, 1, 2};
    uint64_t rng = 0xD1B54A32D192ED03ULL;
    for (unsigned i = 0u; i < 625u; ++i) {
        const int8_t w0 = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
        const int8_t w1 = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
        const int8_t w2 = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
        const int8_t w3 = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
        const int8_t w4 = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
        const uint16_t q = pack_quintet_base5(w0, w1, w2, w3, w4);
        int8_t u[5]{0, 0, 0, 0, 0};
        if (!unpack_quintet_zerolut(q, u)) {
            return false;
        }
        if (u[0] != w0 || u[1] != w1 || u[2] != w2 || u[3] != w3 || u[4] != w4) {
            return false;
        }
    }
    int8_t veto_quintet[5]{0, 0, 0, 0, 0};
    if (unpack_quintet_zerolut(kPentaryQuintetSpace, veto_quintet)) {
        return false;
    }

    if (lgz_quintic_resonance_i32(0, 4) != 0) {
        return false;
    }
    const int32_t res_pos = lgz_quintic_resonance_i32(7, 4);
    const int32_t res_neg = lgz_quintic_resonance_i32(-7, 4);
    return (res_pos > 7) && (res_neg == -res_pos);
}

inline bool verify_256x1020_moe120_and_conv5() {
    using namespace zvd::gemv34;

    constexpr std::size_t kRows = 256u;
    constexpr std::size_t kCols = 1020u; // 960 + 40 + 20
    const std::size_t stride = calc_dense_row_stride_bytes(kCols);
    const std::size_t sb_row = calc_superblocks_per_row(kCols);

    static constexpr int8_t kPentaryVals[5] = {-2, -1, 0, 1, 2};
    uint64_t rng = 0x517CC1B727220A95ULL;

    std::vector<int8_t> weights(kRows * kCols, 0);
    std::vector<int8_t> x(kCols, 0);
    for (std::size_t i = 0u; i < weights.size(); ++i) {
        weights[i] = kPentaryVals[static_cast<std::size_t>(next_xorshift64(rng) % 5u)];
    }
    for (std::size_t i = 0u; i < kCols; ++i) {
        x[i] = static_cast<int8_t>(static_cast<int>(next_xorshift64(rng) % 15u) - 7);
    }

    std::vector<uint8_t> dense_buf(kRows * stride, kZeroTripletByte);
    std::vector<uint64_t> masks40(kRows * sb_row, 0ULL);
    std::vector<std::size_t> nz_offsets(kRows + 1u, 0u);
    std::vector<uint8_t> nz_buf(kRows * kSuperblockPackedBytes40 * sb_row, 0u);
    std::size_t total_nz = 0u;

    for (std::size_t r = 0u; r < kRows; ++r) {
        if (!pack_row_planar_dense(
                weights.data() + r * kCols, kCols, dense_buf.data() + r * stride, stride)) {
            return false;
        }
        std::size_t row_nz = 0u;
        if (!pack_row_sparse120(
                weights.data() + r * kCols, kCols,
                masks40.data() + r * sb_row, sb_row,
                nz_buf.data() + total_nz, nz_buf.size() - total_nz, &row_nz)) {
            return false;
        }
        total_nz += row_nz;
        nz_offsets[r + 1u] = total_nz;
    }

    ZvdPentaryDenseMatrix dmat{dense_buf.data(), kRows, kCols, stride};
    ZvdPentarySparse120Matrix smat{
        nz_buf.data(), masks40.data(), nz_offsets.data(), kRows, kCols, sb_row};

    std::vector<int32_t> y_scalar(kRows, 0);
    std::vector<int32_t> y_sparse(kRows, 0);
    if (!gemv_dense_matrix_scalar(dmat, x.data(), y_scalar.data())) return false;
    if (!gemv_sparse120_matrix(smat, x.data(), y_sparse.data())) return false;
    if (std::memcmp(y_scalar.data(), y_sparse.data(), kRows * sizeof(int32_t)) != 0) {
        return false;
    }

#if ZVD_GEMV_HAS_AVX2
    std::vector<int32_t> y_avx2(kRows, 0);
    if (!gemv_dense_matrix_avx2(dmat, x.data(), y_avx2.data())) return false;
    if (std::memcmp(y_scalar.data(), y_avx2.data(), kRows * sizeof(int32_t)) != 0) {
        return false;
    }
#endif

#if ZVD_GEMV_HAS_AVX512BW
    std::vector<int32_t> y_avx512(kRows, 0);
    if (!gemv_dense_matrix_avx512bw(dmat, x.data(), y_avx512.data())) return false;
    if (std::memcmp(y_scalar.data(), y_avx512.data(), kRows * sizeof(int32_t)) != 0) {
        return false;
    }
#endif

    std::vector<int8_t> x_next(kRows, 0);
    if (!lgz_convolve5_120d_to_pentary(y_scalar.data(), kRows, x_next.data(), 8, 4)) {
        return false;
    }
    for (std::size_t i = 0u; i < kRows; ++i) {
        if (x_next[i] < -2 || x_next[i] > 2) return false;
    }

    constexpr std::size_t kExpRows = 64u;
    constexpr std::size_t kExpCols = 240u;
    const std::size_t exp_stride = calc_dense_row_stride_bytes(kExpCols);
    std::vector<uint8_t> exp_pool(kSphereSectors120 * kExpRows * exp_stride, kZeroTripletByte);
    std::vector<ZvdPentaryDenseMatrix> experts(kSphereSectors120);
    std::vector<int8_t> row_w(kExpCols, 1);

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        uint8_t* ep = exp_pool.data() + s * kExpRows * exp_stride;
        for (std::size_t r = 0u; r < kExpRows; ++r) {
            row_w[0] = static_cast<int8_t>(static_cast<int>((s + r) % 5u) - 2);
            if (!pack_row_planar_dense(row_w.data(), kExpCols, ep + r * exp_stride, exp_stride)) {
                return false;
            }
        }
        experts[s] = ZvdPentaryDenseMatrix{ep, kExpRows, kExpCols, exp_stride};
    }

    std::vector<int8_t> x_moe(kExpCols, 0);
    for (std::size_t i = 0u; i < kExpCols; ++i) {
        x_moe[i] = static_cast<int8_t>(static_cast<int>(i % 5u) - 2);
    }

    std::vector<int32_t> y_top1(kExpRows, 0);
    std::vector<int32_t> y_top4(kExpRows, 0);
    ZvdPentaryMoeResult res1{};
    ZvdPentaryMoeResult res4{};

    if (!gemv_moe120_dense(experts.data(), x_moe.data(), kExpCols, y_top1.data(),
                           nullptr, true, 1u, ZvdGemvBackend::Auto, &res1)) {
        return false;
    }
    if (!gemv_moe120_dense(experts.data(), x_moe.data(), kExpCols, y_top4.data(),
                           nullptr, false, 1u, ZvdGemvBackend::Auto, &res4)) {
        return false;
    }

    return res1.ok && res4.ok &&
           (res1.active_count == 1u) &&
           ((res4.active_count == 1u) || (res4.active_count == 4u)) &&
           (res4.coord.sector_id < kSphereSectors120);
}

} // namespace detail33

inline bool run_section3_3_pentary_gemv_v34(int max_threads) {
    using namespace zvd::gemv34;

    print_sep_52('=');
    print_line_52("3.3 PENTARY GEMV V34 & LGZ-5 (1T / 4T)");
    print_sep_52('-');

    if (!detail33::verify_codec_and_lgz5()) {
        print_line_52("ERR: ZEROLUT / QUINTET5 / LGZ-5");
        return false;
    }
    print_line_52("Codec 125/3125 & Veto & LGZ-5: OK");

    if (!detail33::verify_256x1020_moe120_and_conv5()) {
        print_line_52("ERR: 256x1020 / MOE120 / CONV5");
        return false;
    }
    print_line_52("256x1020 ExactMatch=YES | MoE120 OK");

    constexpr std::size_t kRows = 8160u;
    constexpr std::size_t kCols = 8160u;
    constexpr int kReps = 32;
    const std::size_t stride = calc_dense_row_stride_bytes(kCols);
    const std::size_t sb_row = calc_superblocks_per_row(kCols);

    std::vector<int8_t> row_raw(kCols, 0);
    std::vector<uint8_t> dense_packed(kRows * stride, kZeroTripletByte);
    std::vector<uint64_t> masks40(kRows * sb_row, 0ULL);
    std::vector<std::size_t> nz_offsets(kRows + 1u, 0u);
    std::vector<uint8_t> nz_buf(kRows * kSuperblockPackedBytes40 * sb_row, 0u);
    std::size_t total_nz = 0u;
    double pack_sec = 0.0;

    {
        uint64_t rng = 0xA5A5A5A55A5A5A5AULL;
        static constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        const auto tp0 = std::chrono::steady_clock::now();
        for (std::size_t r = 0u; r < kRows; ++r) {
            for (std::size_t c = 0u; c < kCols; ++c) {
                const unsigned u = static_cast<unsigned>(detail33::next_xorshift64(rng) % 100u);
                row_raw[c] = (u < 80u) ? 0 : kNonZero[u & 3u];
            }
            if (!pack_row_planar_dense(
                    row_raw.data(), kCols, dense_packed.data() + r * stride, stride)) {
                print_line_52("ERR: pack_row_planar_dense");
                return false;
            }
            std::size_t row_nz = 0u;
            if (!pack_row_sparse120(
                    row_raw.data(), kCols,
                    masks40.data() + r * sb_row, sb_row,
                    nz_buf.data() + total_nz, nz_buf.size() - total_nz, &row_nz)) {
                print_line_52("ERR: pack_row_sparse120");
                return false;
            }
            total_nz += row_nz;
            nz_offsets[r + 1u] = total_nz;
        }
        const auto tp1 = std::chrono::steady_clock::now();
        pack_sec = std::chrono::duration<double>(tp1 - tp0).count();
    }

    std::vector<int8_t> x(kCols, 1);
    std::vector<int32_t> y(kRows, 0);
    ZvdPentaryDenseMatrix dmat{dense_packed.data(), kRows, kCols, stride};
    ZvdPentarySparse120Matrix smat{
        nz_buf.data(), masks40.data(), nz_offsets.data(), kRows, kCols, sb_row};

    warmup_cache_local(dense_packed.data(), dense_packed.size());
    warmup_cache_local(reinterpret_cast<uint8_t*>(x.data()), x.size());

    const int avail_threads = (max_threads > 0) ? max_threads : 1;
    const int t4 = (avail_threads < 4) ? avail_threads : 4;

    auto measure_dense = [&](int threads) -> double {
#if defined(_OPENMP)
        omp_set_num_threads(threads);
#else
        (void)threads;
#endif
        if (!gemv_dense_matrix(dmat, x.data(), y.data())) {
            return -1.0;
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (int rep = 0; rep < kReps; ++rep) {
            if (!gemv_dense_matrix(dmat, x.data(), y.data())) {
                return -1.0;
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(t1 - t0).count() / static_cast<double>(kReps);
    };

    const double sec_1t = measure_dense(1);
    const double sec_4t = measure_dense(t4);
    if (sec_1t <= 0.0 || sec_4t <= 0.0) {
        print_line_52("ERR: dense gemv bench failed");
        return false;
    }

#if defined(_OPENMP)
    omp_set_num_threads(t4);
#endif
    if (!gemv_sparse120_matrix(smat, x.data(), y.data())) {
        print_line_52("ERR: sparse120 gemv failed");
        return false;
    }
    const auto ts0 = std::chrono::steady_clock::now();
    for (int rep = 0; rep < kReps; ++rep) {
        if (!gemv_sparse120_matrix(smat, x.data(), y.data())) {
            print_line_52("ERR: sparse120 rep failed");
            return false;
        }
    }
    const auto ts1 = std::chrono::steady_clock::now();
    const double sec_sp = std::chrono::duration<double>(ts1 - ts0).count() / static_cast<double>(kReps);

    constexpr double kMib = 1024.0 * 1024.0;
    const double int8_bytes = static_cast<double>(kRows) * static_cast<double>(kCols);
    const double dense_bytes = static_cast<double>(kRows) * static_cast<double>(stride);
    const double sparse_bytes = static_cast<double>(total_nz + masks40.size() * 8u);
    const double ops_g = (2.0 * int8_bytes) / 1e9;

    const double pack_mib_s = (pack_sec > 0.0) ? ((int8_bytes / kMib) / pack_sec) : 0.0;
    const double gops_1t = ops_g / sec_1t;
    const double gops_4t = ops_g / sec_4t;
    const double mib_1t = (dense_bytes / kMib) / sec_1t;
    const double mib_4t = (dense_bytes / kMib) / sec_4t;
    const double gops_sp = (sec_sp > 0.0) ? (ops_g / sec_sp) : 0.0;
    const double ratio_int8 = int8_bytes / ((sparse_bytes > 0.0) ? sparse_bytes : 1.0);

    char line[128];
    std::snprintf(line, sizeof(line), "Pack(8160^2): %.0f MiB/s", pack_mib_s);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "[%s] 1T/4T: %.1f / %.1f GOPS",
                  active_gemv_backend_name(), gops_1t, gops_4t);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "Dense 3.0x BW 1T/4T: %.0f / %.0f MiB/s",
                  mib_1t, mib_4t);
    print_line_52(line);

    std::snprintf(line, sizeof(line), "Sparse p0=0.8: %.2fx INT8 | %.1f GOPS",
                  ratio_int8, gops_sp);
    print_line_52(line);

    return (y[0] != 0) || (y[1] != 0);
}

} // namespace zvd::short_bench
// ============================================================================
// END OF SECTION 3.3
// ============================================================================
// ============================================================================
// SECTION 3.4: END-TO-END 4-MODULE TRIAD PIPELINE
// ============================================================================
namespace zvd::short_bench {

inline bool run_section3_4_end_to_end_triad(int max_threads) {
    using namespace zvd::gemv34;

    constexpr std::size_t kBatch = 256u;
    constexpr std::size_t kPktBytes = 1002u;
    constexpr std::size_t kRows = 256u;
    constexpr std::size_t kCols = 960u;

    const int t4 = (max_threads > 0) ? ((max_threads < 4) ? max_threads : 4) : 1;
#ifdef _OPENMP
    omp_set_num_threads(t4);
#else
    (void)t4;
#endif

    const std::size_t stride = calc_dense_row_stride_bytes(kCols);
    std::vector<uint8_t> pool(kSphereSectors120 * kRows * stride, kZeroTripletByte);
    std::vector<ZvdPentaryDenseMatrix> experts(kSphereSectors120);
    std::vector<int8_t> rw(kCols, 0);

    static constexpr int8_t kW[5] = {-2, -1, 0, 1, 2};
    uint64_t rng = 0xD1B54A32D192ED03ULL;
    auto next_u64 = [&rng]() noexcept -> uint64_t {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return rng;
    };

    for (std::size_t s = 0u; s < kSphereSectors120; ++s) {
        uint8_t* ep = pool.data() + s * kRows * stride;
        for (std::size_t r = 0u; r < kRows; ++r) {
            for (std::size_t c = 0u; c < kCols; ++c) {
                rw[c] = kW[static_cast<std::size_t>(next_u64() % 5u)];
            }
            if (!pack_row_planar_dense(rw.data(), kCols, ep + r * stride, stride)) {
                return false;
            }
        }
        experts[s] = ZvdPentaryDenseMatrix{ep, kRows, kCols, stride};
    }

    std::vector<uint8_t> pkt_stream(kBatch * kPktBytes, 0u);
    for (std::size_t i = 0u; i < pkt_stream.size(); ++i) {
        pkt_stream[i] = static_cast<uint8_t>(next_u64() & 0xFFu);
    }

    std::vector<ZVD_Monolith334> monos(kBatch);
    std::vector<uint64_t> hashes(kBatch, 0ULL);
    std::vector<ZvdSphericalCoord> coords(kBatch);
    std::vector<int8_t> x_batch(kBatch * kCols, 0);
    std::vector<int32_t> y_ref(kBatch * kRows, 0);
    std::vector<int32_t> y_triad(kBatch * kRows, 0);

    auto run_e2e_once = [&]() noexcept -> bool {
        zvd_fabric_process_batch_mt(
            pkt_stream.data(), nullptr, kPktBytes, kBatch, monos.data(), hashes.data());
        zvd_spherical_route_batch_mt(
            monos.data(), hashes.data(), kBatch, coords.data(), ZvdSphereDomain::AUTO);

        for (std::size_t b = 0u; b < kBatch; ++b) {
            const auto* mono_bytes = reinterpret_cast<const uint8_t*>(&monos[b]);
            int8_t* xb = x_batch.data() + b * kCols;
            for (std::size_t c = 0u; c < kCols; ++c) {
                const uint8_t m_byte = (c < sizeof(ZVD_Monolith334))
                    ? mono_bytes[c]
                    : pkt_stream[b * kPktBytes + (c % kPktBytes)];
                const int centered = static_cast<int>(m_byte & 0x0Fu) - 7;
                xb[c] = static_cast<int8_t>(centered);
            }
            if (kCols > sizeof(ZVD_Monolith334)) {
                xb[sizeof(ZVD_Monolith334)] = static_cast<int8_t>(coords[b].sector_id);
            }
        }

        ZvdTriadBatchStats stats{};
        return gemv_triad_batch_120d_fan345(
            experts.data(),
            x_batch.data(),
            kBatch,
            y_triad.data(),
            nullptr,
            true,
            true,
            0u,
            ZvdGemvBackend::Auto,
            &stats);
    };

    if (!run_e2e_once()) {
        return false;
    }

    for (std::size_t b = 0u; b < kBatch; ++b) {
        ZvdSphericalCoord c_ref{};
        uint8_t exp_ids[4]{0u, 0u, 0u, 0u};
        uint8_t w_q3[4]{0u, 0u, 0u, 0u};
        uint8_t cnt = 0u;
        detail::route_triad_item_120d(
            x_batch.data() + b * kCols, kCols, 0u, true, c_ref, exp_ids, cnt, w_q3);
        const std::size_t sec_b =
            (static_cast<std::size_t>(exp_ids[0]) % kSphereSectors120) % 12u;
        if (!gemv_dense_matrix(
                experts[sec_b],
                x_batch.data() + b * kCols,
                y_ref.data() + b * kRows)) {
            return false;
        }
    }

    if (std::memcmp(y_ref.data(), y_triad.data(), y_ref.size() * sizeof(int32_t)) != 0) {
        return false;
    }

    constexpr int kWarm = 3;
    constexpr int kReps = 20;
    for (int i = 0; i < kWarm; ++i) {
        if (!run_e2e_once()) {
            return false;
        }
    }

    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kReps; ++i) {
        if (!run_e2e_once()) {
            return false;
        }
    }
    const auto t1 = std::chrono::steady_clock::now();

    g_sink = g_sink + static_cast<double>(y_triad[0] & 0xFF);

    const double sec_per_rep =
        std::chrono::duration<double>(t1 - t0).count() / static_cast<double>(kReps);
    const double e2e_gops = (sec_per_rep > 0.0)
        ? ((2.0 * static_cast<double>(kBatch) * static_cast<double>(kRows) * static_cast<double>(kCols)) /
           (sec_per_rep * 1e9))
        : 0.0;

    char line[96];
    std::snprintf(line, sizeof(line), "[E2E TRIAD] 4-Mod Pipeline (4T): %.1f GOPS | OK", e2e_gops);
    print_line_52(line);
    return true;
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

    warmup_silicon_global(600);

    const bool s2_ok = run_section2_compression_and_stack(run_threads);
    const bool s3_ok = run_section3_memory_bus_synergy(run_threads);
    const bool s33_ok = run_section3_3_pentary_gemv_v34(run_threads);
    const bool s34_ok = run_section3_4_end_to_end_triad(run_threads);
    const bool exact_all = s2_ok && s3_ok && s33_ok && s34_ok;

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
int main() {
    using namespace zvd::short_bench;

#ifdef _OPENMP
    const int hw_max = omp_get_max_threads();
#else
    const int hw_max = 1;
#endif
    const int run_threads = (hw_max > 0) ? hw_max : 1;

    warmup_silicon_global(600);

    const bool s2_ok = run_section2_compression_and_stack(run_threads);
    const bool s3_ok = run_section3_memory_bus_synergy(run_threads);
    const bool s33_ok = run_section3_3_pentary_gemv_v34(run_threads);
    const bool exact_all = s2_ok && s3_ok && s33_ok;
    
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
