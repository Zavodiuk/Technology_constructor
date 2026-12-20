// ============================================================================
// ZVD-120D HONEST HPC BENCHMARK SUITE
// File:      13.12_zvd_120_honest_bench.cpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology:
//   - Honest, separate single-thread (1T) and multi-thread (4T) measurements
//     without extrapolated projections, synthetic scaling, or MoE experts.
//   - Direct measurement and bold reporting of real compression/packing ratios
//     (Ratio) and real compute/bus throughput (GOPS / MiB/s).
// ============================================================================

#define ZVD_NO_MAIN 1
#define ZVD_SUITE_NO_MAIN 1

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <immintrin.h>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include "13.12_zvd_master_integration_suite_short.cpp"

#if defined(__has_include)
  #if __has_include("13.12_zvd_120_accelerator.hpp")
    #include "13.12_zvd_120_accelerator.hpp"
    #define ZVD_HAS_120_ACCELERATOR 1
  #else
    #define ZVD_HAS_120_ACCELERATOR 0
  #endif
#else
  #define ZVD_HAS_120_ACCELERATOR 0
#endif
// ============================================================================
// SECTION 1: WARMUP, BOLD 52-CHAR FORMATTER & BASE-5 3-IN-1 PACKER
// ============================================================================
namespace zvd::short_bench {

struct BenchResult {
    double mib_s{0.0};
    double gops{0.0};
    double ratio{1.0};
};

inline volatile double g_sink = 0.0;

inline void warmup_silicon_global(int duration_ms = 600) noexcept {
    if (duration_ms <= 0) {
        return;
    }
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds(duration_ms);
    std::atomic<bool> stop{false};

#if defined(_OPENMP)
#pragma omp parallel
#endif
    {
        int tid = 0;
#if defined(_OPENMP)
        tid = omp_get_thread_num();
#endif
        double acc = 1.0;

#if defined(__AVX2__)
        __m256i vi_acc = _mm256_set1_epi32(1);
        const __m256i vi_u8 = _mm256_setr_epi8(
            1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4,
            1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4);
        const __m256i vi_s8 = _mm256_set1_epi8(3);
        const __m256i ones16 = _mm256_set1_epi16(1);
#if defined(__FMA__)
        __m256d va = _mm256_set1_pd(1.0);
        __m256d vb = _mm256_set1_pd(0.999999);
        __m256d vc = _mm256_set1_pd(0.000001);
#endif
#endif

        while (!stop.load(std::memory_order_relaxed)) {
#if defined(__AVX2__)
            __m256i v_cur = vi_acc;
            for (int i = 0; i < 64; ++i) {
                const __m256i madd16 = _mm256_maddubs_epi16(vi_u8, vi_s8);
                const __m256i sum32 = _mm256_madd_epi16(madd16, ones16);
                v_cur = _mm256_add_epi32(v_cur, sum32);
#if defined(__FMA__)
                va = _mm256_fmadd_pd(va, vb, vc);
                vb = _mm256_fmadd_pd(vb, va, vc);
#endif
            }
            vi_acc = v_cur;
            alignas(32) int32_t itmp[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(itmp), vi_acc);
            acc += static_cast<double>(itmp[0]);
#if defined(__FMA__)
            alignas(32) double dtmp[4];
            _mm256_store_pd(dtmp, va);
            acc += dtmp[0];
#endif
#else
            for (int i = 0; i < 256; ++i) {
                acc = acc * 0.999999 + 0.000001;
            }
#endif
            if (tid == 0 && clock::now() >= deadline) {
                stop.store(true, std::memory_order_release);
            }
        }

        if (tid == 0) {
            g_sink = acc;
        }
    }
}

inline void warmup_cache_local(const uint8_t* buf, std::size_t bytes, int duration_ms = 200) noexcept {
    if (!buf || bytes == 0u || duration_ms <= 0) {
        return;
    }
    using clock = std::chrono::steady_clock;
    const auto deadline = clock::now() + std::chrono::milliseconds(duration_ms);
    uint64_t h = 14695981039346656037ULL;

    while (clock::now() < deadline) {
        for (std::size_t i = 0u; i < bytes; i += 64u) {
            h ^= static_cast<uint64_t>(buf[i]) + 0x9E3779B97F4A7C15ULL + (h << 6u) + (h >> 2u);
        }
    }
    g_sink = static_cast<double>(h & 0xFFFFULL);
}

inline std::size_t pack_base5_3in1_fast(const uint8_t* src, std::size_t len, uint8_t* dst) noexcept {
    if (!src || !dst || len < 3u) {
        return 0u;
    }
    const std::size_t triples = len / 3u;
    std::size_t out = 0u;
    std::size_t idx = 0u;

    auto b5 = [](uint8_t v) noexcept -> uint8_t {
        const uint8_t m = static_cast<uint8_t>(v & 0x07u);
        return static_cast<uint8_t>(m > 4u ? (m - 5u) : m);
    };

    for (; out + 4u <= triples; out += 4u, idx += 12u) {
        dst[out + 0u] = static_cast<uint8_t>(
            b5(src[idx + 0u]) * 25u + b5(src[idx + 1u]) * 5u + b5(src[idx + 2u]));
        dst[out + 1u] = static_cast<uint8_t>(
            b5(src[idx + 3u]) * 25u + b5(src[idx + 4u]) * 5u + b5(src[idx + 5u]));
        dst[out + 2u] = static_cast<uint8_t>(
            b5(src[idx + 6u]) * 25u + b5(src[idx + 7u]) * 5u + b5(src[idx + 8u]));
        dst[out + 3u] = static_cast<uint8_t>(
            b5(src[idx + 9u]) * 25u + b5(src[idx + 10u]) * 5u + b5(src[idx + 11u]));
    }
    while (out < triples) {
        dst[out++] = static_cast<uint8_t>(
            b5(src[idx]) * 25u + b5(src[idx + 1u]) * 5u + b5(src[idx + 2u]));
        idx += 3u;
    }
    return triples;
}

inline void print_line_52(const std::string& s) {
    if (s.size() <= 52u) {
        std::cout << s << '\n';
    } else {
        std::cout << s.substr(0u, 52u) << '\n';
    }
}

inline void print_bold_52(const std::string& s) {
    const std::string clipped = (s.size() <= 52u) ? s : s.substr(0u, 52u);
    std::cout << "\033[1m" << clipped << "\033[0m\n";
}

inline void print_sep_52(char ch = '-') {
    std::cout << std::string(52u, ch) << '\n';
}

} // namespace zvd::short_bench
// ============================================================================
// SECTION 2: STREAMS, CODEC & DATACENTER MODULES (HONEST 1T / MT)
// ============================================================================
#include <algorithm>

namespace zvd::short_bench {

inline constexpr std::size_t kStreamBytes =
#if defined(ZVD_MAX_MACRO_CELL_BYTES)
    static_cast<std::size_t>(ZVD_MAX_MACRO_CELL_BYTES);
#else
    4055040u;
#endif

struct StreamSample {
    const char* name;
    bool is_pentary;
    std::vector<uint8_t> data;
};

namespace detail {

inline void set_omp_threads_safe(int threads) noexcept {
#if defined(_OPENMP)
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
    if (ms <= 1e-9) {
        return 0.0;
    }
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return mib / (ms / 1000.0);
}

inline std::vector<StreamSample> build_five_streams() {
    std::vector<StreamSample> out;
    out.reserve(5u);

    // 1. TELEMETRY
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

    // 2. PENTARY_W: {-2, -1, 0, 1, 2}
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

    // 3. HIGH_ENT: xorshift64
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

    // 4. SPARSE_MIX: 60% zeros, 40% {-2, -1, 1, 2}
    {
        static constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        std::vector<uint8_t> buf(kStreamBytes, 0u);
        uint64_t state = 0x517CC1B727220A95ULL;
        for (std::size_t i = 0u; i < kStreamBytes; ++i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            const unsigned bucket = static_cast<unsigned>(state % 10u);
            const int8_t sv = (bucket < 6u)
                ? int8_t{0}
                : kNonZero[static_cast<std::size_t>((state >> 8) & 3u)];
            buf[i] = static_cast<uint8_t>(sv);
        }
        out.push_back(StreamSample{"SPARSE_MIX", true, std::move(buf)});
    }

    // 5. STRUCT_LOG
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

inline bool bench_zvd_optic_stream_ms(const uint8_t* src, std::size_t len, int threads,
                                      double& out_ms, double& out_ratio) {
    set_omp_threads_safe(threads);
    const char* key = "ZVD-BENCH-KEY-2026";
    const std::size_t num_blocks = (len + 65535u) >> 16;
    const std::size_t cap = sizeof(ZVD_OpticStreamHeader) +
                            num_blocks * (sizeof(ZVD_OpticDatacenterHeader) + 65536u) + 4096u;
    std::vector<uint8_t> packed(cap, 0u);
    std::vector<uint8_t> unpacked(len, 0u);
    std::size_t packed_sz = 0u;
    std::size_t unpacked_sz = 0u;
    bool bp = false;
    ZVD_Monolith334 root_mono{};

    const auto t0 = std::chrono::steady_clock::now();
    const bool p_ok = zvd_optic_stream_pack(
        101u, 202u, src, len, key, packed.data(), packed.size(), &packed_sz, &root_mono);
    const bool u_ok = p_ok
        ? zvd_optic_stream_unpack(packed.data(), packed_sz, 101u, 202u, key,
                                  unpacked.data(), unpacked.size(), &unpacked_sz, &bp)
        : false;
    const auto t1 = std::chrono::steady_clock::now();

    out_ms = elapsed_ms(t0, t1);
    out_ratio = (packed_sz > 0u)
        ? (static_cast<double>(len) / static_cast<double>(packed_sz))
        : 1.0;
    return (p_ok && u_ok && bp && unpacked_sz == len &&
            std::memcmp(src, unpacked.data(), len) == 0);
}

} // namespace detail

inline bool run_section2_compression_and_stack(int max_threads) {
    const int mt = std::max(1, max_threads);
    bool ok = true;
    char line[96];

    // 2.1 Passport & Triad Selftest
    print_sep_52('=');
    print_line_52("2.1 TRIAD PASSPORT & SELFTEST");
    print_sep_52('-');
    zvd::short_suite::zvd_print_short_passport(std::cout);
    if (!zvd::short_suite::zvd_run_short_selftest(std::cout)) {
        print_line_52("FAIL: zvd_run_short_selftest returned false");
        return false;
    }

    // 2.2 Compression & Throughput: Nested Codec (.zvd3) & Optic Stream (.zvdm)
    print_sep_52('=');
    std::snprintf(line, sizeof(line), "2.2 COMPRESSION & STREAM SPEED (1T / %dT)", mt);
    print_line_52(line);
    print_sep_52('-');

    const auto streams = detail::build_five_streams();

    for (const auto& st : streams) {
        warmup_cache_local(st.data.data(), st.data.size(), 100);

        double c1_ms = 0.0, c_mt_ms = 0.0, c_ratio1 = 1.0, c_ratio_mt = 1.0;
        const bool c1_ok = detail::bench_zvd_codec_ms(
            st.data.data(), st.data.size(), 1, c1_ms, c_ratio1);
        const bool c_mt_ok = detail::bench_zvd_codec_ms(
            st.data.data(), st.data.size(), mt, c_mt_ms, c_ratio_mt);

        double s1_ms = 0.0, s_mt_ms = 0.0, s_ratio1 = 1.0, s_ratio_mt = 1.0;
        const bool s1_ok = detail::bench_zvd_optic_stream_ms(
            st.data.data(), st.data.size(), 1, s1_ms, s_ratio1);
        const bool s_mt_ok = detail::bench_zvd_optic_stream_ms(
            st.data.data(), st.data.size(), mt, s_mt_ms, s_ratio_mt);

        ok = ok && c1_ok && c_mt_ok && s1_ok && s_mt_ok;
        (void)c_ratio1;
        (void)s_ratio1;

        std::snprintf(line, sizeof(line), "[%s] ZVD3 %.2fx | ZVDM %.2fx",
                      st.name, c_ratio_mt, s_ratio_mt);
        print_bold_52(line);

        std::snprintf(line, sizeof(line), " ZVD3 1T/%dT: %.0f / %.0f MiB/s (%s)",
                      mt,
                      detail::calc_mib_s(st.data.size(), c1_ms),
                      detail::calc_mib_s(st.data.size(), c_mt_ms),
                      (c1_ok && c_mt_ok) ? "OK" : "ERR");
        print_bold_52(line);

        std::snprintf(line, sizeof(line), " ZVDM 1T/%dT: %.0f / %.0f MiB/s (%s)",
                      mt,
                      detail::calc_mib_s(st.data.size(), s1_ms),
                      detail::calc_mib_s(st.data.size(), s_mt_ms),
                      (s1_ok && s_mt_ok) ? "OK" : "ERR");
        print_bold_52(line);
    }

    // 2.3 Datacenter Modules: Core Node & Spherical Router (Honest 1T vs mtT)
    print_sep_52('=');
    std::snprintf(line, sizeof(line), "2.3 DATACENTER MODULES (HONEST 1T / %dT)", mt);
    print_line_52(line);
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
    zvd_fabric_process_batch_mt(
        pkt_stream.data(), nullptr, kPktBytes, kNumPkts, monos.data(), hashes.data());
    const auto n1_t1 = std::chrono::steady_clock::now();

    detail::set_omp_threads_safe(mt);
    const auto n_mt_t0 = std::chrono::steady_clock::now();
    zvd_fabric_process_batch_mt(
        pkt_stream.data(), nullptr, kPktBytes, kNumPkts, monos.data(), hashes.data());
    const auto n_mt_t1 = std::chrono::steady_clock::now();

    const double n1_mib = detail::calc_mib_s(pkt_stream.size(), detail::elapsed_ms(n1_t0, n1_t1));
    const double n_mt_mib = detail::calc_mib_s(pkt_stream.size(), detail::elapsed_ms(n_mt_t0, n_mt_t1));
    const double n_pack_ratio =
        static_cast<double>(kPktBytes) / static_cast<double>(sizeof(ZVD_Monolith334));

    std::snprintf(line, sizeof(line), "CoreNode 1T/%dT: %.0f / %.0f MiB/s | %.2fx",
                  mt, n1_mib, n_mt_mib, n_pack_ratio);
    print_bold_52(line);

    detail::set_omp_threads_safe(1);
    const auto r1_t0 = std::chrono::steady_clock::now();
    zvd_spherical_route_batch_mt(
        monos.data(), hashes.data(), kNumPkts, coords.data(), ZvdSphereDomain::AUTO);
    const auto r1_t1 = std::chrono::steady_clock::now();

    detail::set_omp_threads_safe(mt);
    const auto r_mt_t0 = std::chrono::steady_clock::now();
    zvd_spherical_route_batch_mt(
        monos.data(), hashes.data(), kNumPkts, coords.data(), ZvdSphereDomain::AUTO);
    const auto r_mt_t1 = std::chrono::steady_clock::now();

    const std::size_t mono_total_bytes = monos.size() * sizeof(ZVD_Monolith334);
    const double r1_mib = detail::calc_mib_s(mono_total_bytes, detail::elapsed_ms(r1_t0, r1_t1));
    const double r_mt_mib = detail::calc_mib_s(mono_total_bytes, detail::elapsed_ms(r_mt_t0, r_mt_t1));

    std::snprintf(line, sizeof(line), "Router120 1T/%dT: %.0f / %.0f MiB/s", mt, r1_mib, r_mt_mib);
    print_bold_52(line);

    const double sink_val = g_sink;
    g_sink = sink_val + static_cast<double>(hashes[0]) + static_cast<double>(coords[0].sector_id);
    return ok;
}

} // namespace zvd::short_bench
// ============================================================================
// SECTION 3.1: GEMV SIMD KERNELS & 128 MiB BUS PASSES (PART 1/2)
// ============================================================================
namespace zvd::short_bench {

namespace detail {

inline double calc_gops(uint64_t ops, double ms) noexcept {
    if (ms <= 1e-9) {
        return 0.0;
    }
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

#if defined(__AVX512BW__) && defined(__AVX512F__)
inline int32_t hsum_epi32_avx512(__m512i v) noexcept {
    const __m256i lo256 = _mm512_castsi512_si256(v);
    const __m256i hi256 = _mm512_extracti64x4_epi64(v, 1);
    return hsum_epi32_avx2(_mm256_add_epi32(lo256, hi256));
}
#endif
#endif

inline double run_int8_gemv_pass_ms(const int8_t* W,
                                    const int8_t* x,
                                    int32_t* y,
                                    std::size_t M,
                                    std::size_t K,
                                    int threads,
                                    uint64_t& out_ops,
                                    int64_t& out_checksum) {
    out_ops = 0u;
    out_checksum = 0;
    if (!W || !x || !y || M == 0u || K == 0u) {
        return 0.0;
    }

    int64_t checksum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:checksum, sink_acc)
#endif
    for (std::ptrdiff_t m_idx = 0; m_idx < static_cast<std::ptrdiff_t>(M); ++m_idx) {
        const std::size_t m = static_cast<std::size_t>(m_idx);
        const int8_t* w_row = W + m * K;
        std::size_t k = 0u;
        int32_t acc = 0;

#if defined(__AVX512BW__) && defined(__AVX2__)
        __m512i vsum32_a = _mm512_setzero_si512();
        __m512i vsum32_b = _mm512_setzero_si512();

        auto step_int8_64 = [&](const int8_t* wp, const int8_t* xp, __m512i& vacc) noexcept {
            const __m512i vw8 = _mm512_loadu_si512(reinterpret_cast<const void*>(wp));
            const __m512i vx8 = _mm512_loadu_si512(reinterpret_cast<const void*>(xp));

            const __m256i w_lo8 = _mm512_castsi512_si256(vw8);
            const __m256i w_hi8 = _mm512_extracti64x4_epi64(vw8, 1);
            const __m256i x_lo8 = _mm512_castsi512_si256(vx8);
            const __m256i x_hi8 = _mm512_extracti64x4_epi64(vx8, 1);

            const __m512i w_lo16 = _mm512_cvtepi8_epi16(w_lo8);
            const __m512i w_hi16 = _mm512_cvtepi8_epi16(w_hi8);
            const __m512i x_lo16 = _mm512_cvtepi8_epi16(x_lo8);
            const __m512i x_hi16 = _mm512_cvtepi8_epi16(x_hi8);

            vacc = _mm512_add_epi32(vacc, _mm512_madd_epi16(w_lo16, x_lo16));
            vacc = _mm512_add_epi32(vacc, _mm512_madd_epi16(w_hi16, x_hi16));
        };

        for (; k + 128u <= K; k += 128u) {
            step_int8_64(w_row + k, x + k, vsum32_a);
            step_int8_64(w_row + k + 64u, x + k + 64u, vsum32_b);
        }
        if (k + 64u <= K) {
            step_int8_64(w_row + k, x + k, vsum32_a);
            k += 64u;
        }
        vsum32_a = _mm512_add_epi32(vsum32_a, vsum32_b);
        acc += hsum_epi32_avx512(vsum32_a);
#elif defined(__AVX2__)
        __m256i vsum32 = _mm256_setzero_si256();
        for (; k + 32u <= K; k += 32u) {
            const __m256i vw8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(w_row + k));
            const __m256i vx8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x + k));

            const __m128i w_lo8 = _mm256_castsi256_si128(vw8);
            const __m128i w_hi8 = _mm256_extracti128_si256(vw8, 1);
            const __m128i x_lo8 = _mm256_castsi256_si128(vx8);
            const __m128i x_hi8 = _mm256_extracti128_si256(vx8, 1);

            const __m256i w_lo16 = _mm256_cvtepi8_epi16(w_lo8);
            const __m256i w_hi16 = _mm256_cvtepi8_epi16(w_hi8);
            const __m256i x_lo16 = _mm256_cvtepi8_epi16(x_lo8);
            const __m256i x_hi16 = _mm256_cvtepi8_epi16(x_hi8);

            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_lo16, x_lo16));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_hi16, x_hi16));
        }
        acc += hsum_epi32_avx2(vsum32);
#endif
        for (; k < K; ++k) {
            acc += static_cast<int32_t>(w_row[k]) * static_cast<int32_t>(x[k]);
        }

        y[m] = acc;
        checksum += static_cast<int64_t>(acc);
        sink_acc += static_cast<double>(acc & 0xFF);
    }
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : : "memory");
#endif
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = 2ULL * static_cast<uint64_t>(M) * static_cast<uint64_t>(K);
    out_checksum = checksum;
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}
// ============================================================================
// SECTION 3.1: PENTARY GEMV SIMD KERNELS (PART 2/2)
// ============================================================================
inline double run_base5_arith_gemv_pass_ms(const uint8_t* packed_W,
                                          const int8_t* x,
                                          int32_t* y,
                                          std::size_t M,
                                          std::size_t K,
                                          int threads,
                                          uint64_t& out_ops,
                                          int64_t& out_checksum) {
    out_ops = 0u;
    out_checksum = 0;
    if (!packed_W || !x || !y || M == 0u || K == 0u) {
        return 0.0;
    }

    const std::size_t K_packed = K / 3u;
    int64_t checksum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();

    std::vector<int8_t> x0(K_packed);
    std::vector<int8_t> x1(K_packed);
    std::vector<int8_t> x2(K_packed);
    for (std::size_t j = 0u; j < K_packed; ++j) {
        x0[j] = x[j * 3u + 0u];
        x1[j] = x[j * 3u + 1u];
        x2[j] = x[j * 3u + 2u];
    }

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:checksum, sink_acc)
#endif
    for (std::ptrdiff_t m_idx = 0; m_idx < static_cast<std::ptrdiff_t>(M); ++m_idx) {
        const std::size_t m = static_cast<std::size_t>(m_idx);
        const uint8_t* p_row = packed_W + m * K_packed;
        std::size_t j = 0u;
        int32_t acc = 0;

#if defined(__AVX512BW__) && defined(__AVX512F__)
        const __m512i c205 = _mm512_set1_epi16(205);
        const __m512i c5 = _mm512_set1_epi16(5);
        const __m512i c2 = _mm512_set1_epi16(2);
        __m512i vsum32 = _mm512_setzero_si512();

        for (; j + 32u <= K_packed; j += 32u) {
            const __m256i raw8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_row + j));
            const __m512i c16 = _mm512_cvtepu8_epi16(raw8);

            const __m512i q1 = _mm512_srli_epi16(_mm512_mullo_epi16(c16, c205), 10);
            const __m512i d0 = _mm512_sub_epi16(c16, _mm512_mullo_epi16(q1, c5));
            const __m512i q2 = _mm512_srli_epi16(_mm512_mullo_epi16(q1, c205), 10);
            const __m512i d1 = _mm512_sub_epi16(q1, _mm512_mullo_epi16(q2, c5));

            const __m512i w_first = _mm512_sub_epi16(q2, c2);
            const __m512i w_mid = _mm512_sub_epi16(d1, c2);
            const __m512i w_last = _mm512_sub_epi16(d0, c2);

            const __m512i vx0 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x0.data() + j)));
            const __m512i vx1 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x1.data() + j)));
            const __m512i vx2 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x2.data() + j)));

            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_first, vx0));
            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_mid, vx1));
            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_last, vx2));
        }
        acc += hsum_epi32_avx512(vsum32);
#elif defined(__AVX2__)
        const __m256i c205 = _mm256_set1_epi16(205);
        const __m256i c5 = _mm256_set1_epi16(5);
        const __m256i c2 = _mm256_set1_epi16(2);
        __m256i vsum32 = _mm256_setzero_si256();

        for (; j + 16u <= K_packed; j += 16u) {
            const __m128i raw8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_row + j));
            const __m256i c16 = _mm256_cvtepu8_epi16(raw8);

            const __m256i q1 = _mm256_srli_epi16(_mm256_mullo_epi16(c16, c205), 10);
            const __m256i d0 = _mm256_sub_epi16(c16, _mm256_mullo_epi16(q1, c5));
            const __m256i q2 = _mm256_srli_epi16(_mm256_mullo_epi16(q1, c205), 10);
            const __m256i d1 = _mm256_sub_epi16(q1, _mm256_mullo_epi16(q2, c5));

            const __m256i w_first = _mm256_sub_epi16(q2, c2);
            const __m256i w_mid = _mm256_sub_epi16(d1, c2);
            const __m256i w_last = _mm256_sub_epi16(d0, c2);

            const __m256i vx0 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x0.data() + j)));
            const __m256i vx1 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x1.data() + j)));
            const __m256i vx2 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x2.data() + j)));

            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_first, vx0));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_mid, vx1));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_last, vx2));
        }
        acc += hsum_epi32_avx2(vsum32);
#endif
        for (; j < K_packed; ++j) {
            const unsigned c = static_cast<unsigned>(p_row[j]) % 125u;
            const unsigned q1 = c / 5u;
            const unsigned d0 = c - q1 * 5u;
            const unsigned q2 = q1 / 5u;
            const unsigned d1 = q1 - q2 * 5u;

            const int32_t w_first = static_cast<int32_t>(q2) - 2;
            const int32_t w_mid = static_cast<int32_t>(d1) - 2;
            const int32_t w_last = static_cast<int32_t>(d0) - 2;

            const std::size_t x_off = j * 3u;
            acc += w_first * static_cast<int32_t>(x[x_off + 0u]);
            acc += w_mid * static_cast<int32_t>(x[x_off + 1u]);
            acc += w_last * static_cast<int32_t>(x[x_off + 2u]);
        }

        y[m] = acc;
        checksum += static_cast<int64_t>(acc);
        sink_acc += static_cast<double>(acc & 0xFF);
    }
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : : "memory");
#endif
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = 2ULL * static_cast<uint64_t>(M) * static_cast<uint64_t>(K);
    out_checksum = checksum;
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_regvec_gemv_pass_ms(const uint8_t* packed_W,
                                           const int8_t* x,
                                           int32_t* y,
                                           std::size_t M,
                                           std::size_t K,
                                           int threads,
                                           uint64_t& out_ops,
                                           int64_t& out_checksum) {
    out_ops = 0u;
    out_checksum = 0;
    if (!packed_W || !x || !y || M == 0u || K == 0u) {
        return 0.0;
    }

    const std::size_t K_packed = K / 3u;
    int64_t checksum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();

    std::vector<int8_t> x0(K_packed);
    std::vector<int8_t> x1(K_packed);
    std::vector<int8_t> x2(K_packed);
    for (std::size_t j = 0u; j < K_packed; ++j) {
        x0[j] = x[j * 3u + 0u];
        x1[j] = x[j * 3u + 1u];
        x2[j] = x[j * 3u + 2u];
    }

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:checksum, sink_acc)
#endif
    for (std::ptrdiff_t m_idx = 0; m_idx < static_cast<std::ptrdiff_t>(M); ++m_idx) {
        const std::size_t m = static_cast<std::size_t>(m_idx);
        const uint8_t* p_row = packed_W + m * K_packed;
        std::size_t j = 0u;
        int32_t acc = 0;

#if defined(__AVX512BW__) && defined(__AVX512F__)
        const __m512i c205 = _mm512_set1_epi16(205);
        const __m512i c164 = _mm512_set1_epi16(164);
        const __m512i c5 = _mm512_set1_epi16(5);
        const __m512i c2 = _mm512_set1_epi16(2);
        __m512i vsum32 = _mm512_setzero_si512();

        for (; j + 32u <= K_packed; j += 32u) {
            const __m256i raw8 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p_row + j));
            const __m512i c16 = _mm512_cvtepu8_epi16(raw8);

            const __m512i q1 = _mm512_srli_epi16(_mm512_mullo_epi16(c16, c205), 10);
            const __m512i q2 = _mm512_srli_epi16(_mm512_mullo_epi16(c16, c164), 12);

            const __m512i w_first = _mm512_sub_epi16(q2, c2);
            const __m512i w_mid = _mm512_sub_epi16(
                _mm512_sub_epi16(q1, _mm512_mullo_epi16(q2, c5)), c2);
            const __m512i w_last = _mm512_sub_epi16(
                _mm512_sub_epi16(c16, _mm512_mullo_epi16(q1, c5)), c2);

            const __m512i vx0 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x0.data() + j)));
            const __m512i vx1 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x1.data() + j)));
            const __m512i vx2 = _mm512_cvtepi8_epi16(
                _mm256_loadu_si256(reinterpret_cast<const __m256i*>(x2.data() + j)));

            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_first, vx0));
            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_mid, vx1));
            vsum32 = _mm512_add_epi32(vsum32, _mm512_madd_epi16(w_last, vx2));
        }
        acc += hsum_epi32_avx512(vsum32);
#elif defined(__AVX2__)
        const __m256i c205 = _mm256_set1_epi16(205);
        const __m256i c164 = _mm256_set1_epi16(164);
        const __m256i c5 = _mm256_set1_epi16(5);
        const __m256i c2 = _mm256_set1_epi16(2);
        __m256i vsum32 = _mm256_setzero_si256();

        for (; j + 16u <= K_packed; j += 16u) {
            const __m128i raw8 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p_row + j));
            const __m256i c16 = _mm256_cvtepu8_epi16(raw8);

            const __m256i q1 = _mm256_srli_epi16(_mm256_mullo_epi16(c16, c205), 10);
            const __m256i q2 = _mm256_srli_epi16(_mm256_mullo_epi16(c16, c164), 12);

            const __m256i w_first = _mm256_sub_epi16(q2, c2);
            const __m256i w_mid = _mm256_sub_epi16(
                _mm256_sub_epi16(q1, _mm256_mullo_epi16(q2, c5)), c2);
            const __m256i w_last = _mm256_sub_epi16(
                _mm256_sub_epi16(c16, _mm256_mullo_epi16(q1, c5)), c2);

            const __m256i vx0 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x0.data() + j)));
            const __m256i vx1 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x1.data() + j)));
            const __m256i vx2 = _mm256_cvtepi8_epi16(
                _mm_loadu_si128(reinterpret_cast<const __m128i*>(x2.data() + j)));

            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_first, vx0));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_mid, vx1));
            vsum32 = _mm256_add_epi32(vsum32, _mm256_madd_epi16(w_last, vx2));
        }
        acc += hsum_epi32_avx2(vsum32);
#endif
        for (; j < K_packed; ++j) {
            const unsigned c = static_cast<unsigned>(p_row[j]) % 125u;
            const unsigned q2 = c / 25u;
            const unsigned rem = c - q2 * 25u;
            const unsigned q1 = rem / 5u;
            const unsigned q0 = rem - q1 * 5u;

            const int32_t w_first = static_cast<int32_t>(q2) - 2;
            const int32_t w_mid = static_cast<int32_t>(q1) - 2;
            const int32_t w_last = static_cast<int32_t>(q0) - 2;

            const std::size_t x_off = j * 3u;
            acc += w_first * static_cast<int32_t>(x[x_off + 0u]);
            acc += w_mid * static_cast<int32_t>(x[x_off + 1u]);
            acc += w_last * static_cast<int32_t>(x[x_off + 2u]);
        }

        y[m] = acc;
        checksum += static_cast<int64_t>(acc);
        sink_acc += static_cast<double>(acc & 0xFF);
    }
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : : "memory");
#endif
    const auto t1 = std::chrono::steady_clock::now();

    out_ops = 2ULL * static_cast<uint64_t>(M) * static_cast<uint64_t>(K);
    out_checksum = checksum;
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}

} // namespace detail
} // namespace zvd::short_bench
// ============================================================================
// SECTION 3.2: 128 MiB GEMV VERIFICATION & HONEST 1T / MT DRIVER
// ============================================================================
namespace zvd::short_bench {

inline bool run_section3_128mib_bus(int run_threads) {
    const int mt = std::max(1, run_threads);
    constexpr std::size_t M = 4096u;
    constexpr std::size_t K = 32766u; // divisible by 3; M * K = 134,209,536 (~128 MiB)
    constexpr std::size_t K_packed = K / 3u;
    static constexpr int8_t kPentTable[5] = {-2, -1, 0, 1, 2};
    char line[96];

    print_sep_52('=');
    std::snprintf(line, sizeof(line), "3.1-3.2 128 MiB GEMV 4096x32766 (1T/%dT)", mt);
    print_line_52(line);
    print_sep_52('-');

    std::vector<int8_t> W(M * K, 0);
    std::vector<int8_t> x(K, 0);
    uint64_t state = 0x243F6A8885A308D3ULL;
    for (std::size_t i = 0u; i < W.size(); ++i) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        W[i] = kPentTable[static_cast<std::size_t>(state % 5u)];
    }
    for (std::size_t k = 0u; k < K; ++k) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        x[k] = kPentTable[static_cast<std::size_t>(state % 5u)];
    }

    std::vector<uint8_t> packed_W(M * K_packed, 0u);
    std::vector<uint8_t> row_04(K, 0u);
    for (std::size_t m = 0u; m < M; ++m) {
        const int8_t* w_row = W.data() + m * K;
        for (std::size_t k = 0u; k < K; ++k) {
            row_04[k] = static_cast<uint8_t>(static_cast<int>(w_row[k]) + 2);
        }
        const std::size_t written = pack_base5_3in1_fast(
            row_04.data(), K, packed_W.data() + m * K_packed);
        if (written != K_packed) {
            return false;
        }
    }

    const double pack_ratio = (packed_W.size() > 0u)
        ? (static_cast<double>(M * K) / static_cast<double>(packed_W.size()))
        : 0.0;

    std::vector<int32_t> ref_y(M, 0);
    int64_t ref_checksum = 0;
#if defined(_OPENMP)
    detail::set_omp_threads_safe(mt);
#pragma omp parallel for schedule(static) reduction(+:ref_checksum)
#endif
    for (std::ptrdiff_t m_idx = 0; m_idx < static_cast<std::ptrdiff_t>(M); ++m_idx) {
        const std::size_t m = static_cast<std::size_t>(m_idx);
        const int8_t* w_row = W.data() + m * K;
        int64_t acc = 0;
        for (std::size_t k = 0u; k < K; ++k) {
            acc += static_cast<int64_t>(w_row[k]) * static_cast<int64_t>(x[k]);
        }
        const int32_t y_val = static_cast<int32_t>(acc);
        ref_y[m] = y_val;
        ref_checksum += static_cast<int64_t>(y_val);
    }

    auto verify_y = [&](const std::vector<int32_t>& y_cur, int64_t chk) -> bool {
        return (chk == ref_checksum) && (y_cur == ref_y);
    };

    warmup_cache_local(reinterpret_cast<const uint8_t*>(W.data()), W.size(), 100);
    warmup_cache_local(packed_W.data(), packed_W.size(), 100);
    warmup_cache_local(reinterpret_cast<const uint8_t*>(x.data()), x.size(), 100);

    std::vector<int32_t> y_out(M, 0);
    uint64_t warm_ops = 0u;
    int64_t warm_chk = 0;
    (void)detail::run_int8_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, mt, warm_ops, warm_chk);
    std::fill(y_out.begin(), y_out.end(), 0);
    (void)detail::run_base5_regvec_gemv_pass_ms(
        packed_W.data(), x.data(), y_out.data(), M, K, mt, warm_ops, warm_chk);

    bool all_verified = true;

    uint64_t ops_i8_1 = 0u, ops_i8_mt = 0u;
    int64_t chk_i8_1 = 0, chk_i8_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_i8_1 = detail::run_int8_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, 1, ops_i8_1, chk_i8_1);
    all_verified = all_verified && verify_y(y_out, chk_i8_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_i8_mt = detail::run_int8_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, mt, ops_i8_mt, chk_i8_mt);
    all_verified = all_verified && verify_y(y_out, chk_i8_mt);

    uint64_t ops_a_1 = 0u, ops_a_mt = 0u;
    int64_t chk_a_1 = 0, chk_a_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_a_1 = detail::run_base5_arith_gemv_pass_ms(
        packed_W.data(), x.data(), y_out.data(), M, K, 1, ops_a_1, chk_a_1);
    all_verified = all_verified && verify_y(y_out, chk_a_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_a_mt = detail::run_base5_arith_gemv_pass_ms(
        packed_W.data(), x.data(), y_out.data(), M, K, mt, ops_a_mt, chk_a_mt);
    all_verified = all_verified && verify_y(y_out, chk_a_mt);

    uint64_t ops_r_1 = 0u, ops_r_mt = 0u;
    int64_t chk_r_1 = 0, chk_r_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_r_1 = detail::run_base5_regvec_gemv_pass_ms(
        packed_W.data(), x.data(), y_out.data(), M, K, 1, ops_r_1, chk_r_1);
    all_verified = all_verified && verify_y(y_out, chk_r_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_r_mt = detail::run_base5_regvec_gemv_pass_ms(
        packed_W.data(), x.data(), y_out.data(), M, K, mt, ops_r_mt, chk_r_mt);
    all_verified = all_verified && verify_y(y_out, chk_r_mt);

    std::snprintf(line, sizeof(line), "Bus Ratio: %.2fx | Check: %s",
                  pack_ratio, all_verified ? "VERIFIED" : "MISMATCH");
    print_bold_52(line);

    std::snprintf(line, sizeof(line), "INT8 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_i8_1, ms_i8_1),
                  detail::calc_gops(ops_i8_mt, ms_i8_mt));
    print_bold_52(line);

    std::snprintf(line, sizeof(line), "B5Arith 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_a_1, ms_a_1),
                  detail::calc_gops(ops_a_mt, ms_a_mt));
    print_bold_52(line);

    std::snprintf(line, sizeof(line), "B5RegVec 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_r_1, ms_r_1),
                  detail::calc_gops(ops_r_mt, ms_r_mt));
    print_bold_52(line);

    return all_verified;
}

} // namespace zvd::short_bench
// ============================================================================
// SECTION 3.3: ZVD-120D ACCELERATOR (EFFECTIVE + EXECUTED GOPS & BASELINE)
// ============================================================================
namespace zvd::short_bench {

namespace detail {

inline uint64_t fill_sparse_pentary_xorshift(std::vector<int8_t>& buf,
                                            uint64_t seed) noexcept {
    static constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
    uint64_t rng = seed;
    uint64_t nnz = 0u;
    for (std::size_t i = 0u; i < buf.size(); ++i) {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        const unsigned bucket = static_cast<unsigned>(rng % 10u);
        const int8_t val = (bucket < 6u)
            ? int8_t{0}
            : kNonZero[static_cast<std::size_t>((rng >> 8) & 3u)];
        buf[i] = val;
        if (val != 0) {
            ++nnz;
        }
    }
    return nnz;
}

template <typename Fn>
inline double median_elapsed_ms(int repeats, Fn&& fn) {
    std::vector<double> times;
    times.reserve(static_cast<std::size_t>(repeats));
    for (int r = 0; r < repeats; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        asm volatile("" : : : "memory");
        const auto t1 = std::chrono::steady_clock::now();
        times.push_back(elapsed_ms(t0, t1));
    }
    std::sort(times.begin(), times.end());
    return times[static_cast<std::size_t>(repeats / 2)];
}

} // namespace detail

inline bool run_section3_3_accelerator_and_triad(int run_threads) {
    const int mt = std::max(1, run_threads);

    print_sep_52('=');
    print_line_52("3.3 ZVD-120D ACCELERATOR (HONEST DUAL-METRIC)");
    print_sep_52('-');

#if ZVD_HAS_120_ACCELERATOR
    char line[96];

    // --- Profile 1: [256x960] baseline matrix + gold verification ---
    constexpr std::size_t kBatch = 1024u;
    constexpr std::size_t kCols = 960u;
    constexpr std::size_t kRows = 256u;
    constexpr int kRepeatsSmall = 25;

    std::vector<int8_t> x_batch(kBatch * kCols, 0);
    std::vector<int32_t> y1(kBatch * kRows, 0);
    std::vector<int32_t> y_mt(kBatch * kRows, 0);
    const uint64_t nnz_x_small = detail::fill_sparse_pentary_xorshift(
        x_batch, 0xA5A5A5A55A5A5A5AULL);

    double ratio_small = 1.0;
    bool ok1 = true;
    bool ok_mt = true;

    detail::set_omp_threads_safe(1);
    ok1 = ok1 && zvd_accel_120d_eval_batch(
        x_batch.data(), kBatch, kCols, kRows, y1.data(), &ratio_small);
    const double ms1 = detail::median_elapsed_ms(kRepeatsSmall, [&]() {
        ok1 = ok1 && zvd_accel_120d_eval_batch(
            x_batch.data(), kBatch, kCols, kRows, y1.data(), &ratio_small);
    });

    detail::set_omp_threads_safe(mt);
    ok_mt = ok_mt && zvd_accel_120d_eval_batch(
        x_batch.data(), kBatch, kCols, kRows, y_mt.data(), &ratio_small);
    const double ms_mt = detail::median_elapsed_ms(kRepeatsSmall, [&]() {
        ok_mt = ok_mt && zvd_accel_120d_eval_batch(
            x_batch.data(), kBatch, kCols, kRows, y_mt.data(), &ratio_small);
    });

    const bool gold_small =
        zvd_accel_120d_verify_batch_exact(x_batch.data(), y1.data(), kBatch, kCols, kRows) &&
        zvd_accel_120d_verify_batch_exact(x_batch.data(), y_mt.data(), kBatch, kCols, kRows);
    const bool exact_small = ok1 && ok_mt && gold_small &&
        (std::memcmp(y1.data(), y_mt.data(), y1.size() * sizeof(int32_t)) == 0);

    const uint64_t dense_ops_small = static_cast<uint64_t>(kBatch) * kCols * kRows * 2u;
    const uint64_t exec_ops_small = nnz_x_small * kRows * 2u;

    std::snprintf(line, sizeof(line), "[256x960] Ratio: %.2fx vs INT8 (%s)",
                  ratio_small, exact_small ? "EXACT" : "ERR");
    print_bold_52(line);

    std::snprintf(line, sizeof(line), "Eff 1T/%dT:%.1f/%.1f | Exec:%.1f/%.1f GOPS",
                  mt,
                  detail::calc_gops(dense_ops_small, ms1),
                  detail::calc_gops(dense_ops_small, ms_mt),
                  detail::calc_gops(exec_ops_small, ms1),
                  detail::calc_gops(exec_ops_small, ms_mt));
    print_bold_52(line);

    // --- Profile 2: [1024x4096] full neural layer ---
    constexpr std::size_t kBatchBig = 1024u;
    constexpr std::size_t kColsBig = 4096u;
    constexpr std::size_t kRowsBig = 1024u;
    constexpr int kRepeatsBig = 15;

    std::vector<int8_t> x_big(kBatchBig * kColsBig, 0);
    std::vector<int32_t> y1_big(kBatchBig * kRowsBig, 0);
    std::vector<int32_t> y_mt_big(kBatchBig * kRowsBig, 0);
    const uint64_t nnz_x_big = detail::fill_sparse_pentary_xorshift(
        x_big, 0x5A5A5A5AA5A5A5A5ULL);

    double ratio_big = 1.0;
    bool ok1_big = true;
    bool ok_mt_big = true;

    detail::set_omp_threads_safe(1);
    ok1_big = ok1_big && zvd_accel_120d_eval_batch(
        x_big.data(), kBatchBig, kColsBig, kRowsBig, y1_big.data(), &ratio_big);
    const double ms1_big = detail::median_elapsed_ms(kRepeatsBig, [&]() {
        ok1_big = ok1_big && zvd_accel_120d_eval_batch(
            x_big.data(), kBatchBig, kColsBig, kRowsBig, y1_big.data(), &ratio_big);
    });

    detail::set_omp_threads_safe(mt);
    ok_mt_big = ok_mt_big && zvd_accel_120d_eval_batch(
        x_big.data(), kBatchBig, kColsBig, kRowsBig, y_mt_big.data(), &ratio_big);
    const double ms_mt_big = detail::median_elapsed_ms(kRepeatsBig, [&]() {
        ok_mt_big = ok_mt_big && zvd_accel_120d_eval_batch(
            x_big.data(), kBatchBig, kColsBig, kRowsBig, y_mt_big.data(), &ratio_big);
    });

    const std::size_t gold_big_batch = std::min<std::size_t>(kBatchBig, 16u);
    const bool gold_big = zvd_accel_120d_verify_batch_exact(
        x_big.data(), y1_big.data(), gold_big_batch, kColsBig, kRowsBig);
    const bool exact_big = ok1_big && ok_mt_big && gold_big &&
        (std::memcmp(y1_big.data(), y_mt_big.data(), y1_big.size() * sizeof(int32_t)) == 0);

    const uint64_t dense_ops_big =
        static_cast<uint64_t>(kBatchBig) * kColsBig * kRowsBig * 2u;
    const uint64_t exec_ops_big = nnz_x_big * kRowsBig * 2u;

    std::snprintf(line, sizeof(line), "[1024x4096] Ratio: %.2fx vs INT8 (%s)",
                  ratio_big, exact_big ? "EXACT" : "ERR");
    print_bold_52(line);

    std::snprintf(line, sizeof(line), "Eff 1T/%dT:%.1f/%.1f | Exec:%.1f/%.1f GOPS",
                  mt,
                  detail::calc_gops(dense_ops_big, ms1_big),
                  detail::calc_gops(dense_ops_big, ms_mt_big),
                  detail::calc_gops(exec_ops_big, ms1_big),
                  detail::calc_gops(exec_ops_big, ms_mt_big));
    print_bold_52(line);

    // --- Profile 3: [1024x4096 B=1] 1T LLM decode ---
    constexpr int kRepeatsB1 = 100;
    std::vector<int32_t> y_b1(kRowsBig, 0);
    bool ok_b1 = true;

    detail::set_omp_threads_safe(1);
    ok_b1 = ok_b1 && zvd_accel_120d_eval_batch(
        x_big.data(), 1u, kColsBig, kRowsBig, y_b1.data(), nullptr);
    const double ms_b1 = detail::median_elapsed_ms(kRepeatsB1, [&]() {
        ok_b1 = ok_b1 && zvd_accel_120d_eval_batch(
            x_big.data(), 1u, kColsBig, kRowsBig, y_b1.data(), nullptr);
    });

    const bool gold_b1 = zvd_accel_120d_verify_batch_exact(
        x_big.data(), y_b1.data(), 1u, kColsBig, kRowsBig);
    const bool exact_b1 = ok_b1 && gold_b1;

    uint64_t nnz_x_b1 = 0u;
    for (std::size_t i = 0u; i < kColsBig; ++i) {
        if (x_big[i] != 0) {
            ++nnz_x_b1;
        }
    }
    const uint64_t dense_ops_b1 = static_cast<uint64_t>(kColsBig) * kRowsBig * 2u;
    const uint64_t exec_ops_b1 = nnz_x_b1 * kRowsBig * 2u;

    std::snprintf(line, sizeof(line), "[1024x4096 B=1] Eff: %.2f GOPS | Exec: %.2f GOPS",
                  detail::calc_gops(dense_ops_b1, ms_b1),
                  detail::calc_gops(exec_ops_b1, ms_b1));
    print_bold_52(line);

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(y1[0]) + static_cast<double>(y_mt[0]) +
             static_cast<double>(y1_big[0]) + static_cast<double>(y_b1[0]);
    return exact_small && exact_big && exact_b1;
#else
    (void)mt;
    print_line_52("[13.12_zvd_120_accelerator.hpp: PENDING]");
    return true;
#endif
}

} // namespace zvd::short_bench
int main() {
    int mt = 1;
#if defined(_OPENMP)
    mt = omp_get_max_threads();
    if (mt < 1) {
        mt = 1;
    }
#endif

    zvd::short_bench::warmup_silicon_global(600);

    const bool ok2 = zvd::short_bench::run_section2_compression_and_stack(mt);
    const bool ok31 = zvd::short_bench::run_section3_128mib_bus(mt);
    const bool ok33 = zvd::short_bench::run_section3_3_accelerator_and_triad(mt);

    const bool all_ok = ok2 && ok31 && ok33;

    zvd::short_bench::print_sep_52('=');
    zvd::short_bench::print_bold_52(all_ok ? "BENCHMARK RESULT: PASS" : "BENCHMARK RESULT: FAIL");
    zvd::short_bench::print_sep_52('=');

    std::cout << "ALL_13_12_SHORT_SYNERGY_GATES_PASSED=" << (all_ok ? 1 : 0) << '\n';
    return all_ok ? 0 : 1;
}
