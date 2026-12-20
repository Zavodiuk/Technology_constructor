// ============================================================================
// ZVD-120D MEDIA & STREAM BENCHMARK SUITE
// File:      13.12_zvd_media_qr_bench.cpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology:
//   - Honest, separate 1T and MT measurements for high-entropy archives (ZIP),
//     RAW/DELTA video streams, and 128 MiB pentary RAM bus reduction.
//   - Direct reporting of real compression/packing ratios (Ratio), throughput
//     (MiB/s), and compute density (GOPS) against datacenter baselines.
// ============================================================================

#define ZVD_NO_MAIN 1
#define ZVD_SUITE_NO_MAIN 1

#include <algorithm>
#include <array>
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
#include <string_view>
#include <thread>
#include <vector>
#include <immintrin.h>

#if defined(_OPENMP)
#include <omp.h>
#endif

#if defined(ZVD_HAS_ZLIB) && defined(__has_include)
#  if __has_include(<zlib.h>)
#    include <zlib.h>
#    define ZVD_USE_ZLIB 1
#  endif
#endif

#if defined(ZVD_HAS_ZSTD) && defined(__has_include)
#  if __has_include(<zstd.h>)
#    include <zstd.h>
#    define ZVD_USE_ZSTD 1
#  endif
#endif

#if defined(ZVD_HAS_OPENBLAS) && defined(__has_include)
#  if __has_include(<cblas.h>)
#    include <cblas.h>
#    define ZVD_USE_OPENBLAS 1
#  endif
#endif

#if defined(ZVD_HAS_ONEDNN) && defined(__has_include)
#  if __has_include(<dnnl.hpp>)
#    include <dnnl.hpp>
#    define ZVD_USE_ONEDNN 1
#  endif
#endif

#if defined(ZVD_HAS_HWY) && defined(__has_include)
#  if __has_include(<hwy/highway.h>)
#    include <hwy/highway.h>
#    define ZVD_USE_HWY 1
#  endif
#endif

inline std::atomic<bool> g_zvd_global_shutdown{false};

// Contour 13.12 codec & datacenter stream engine (QR Vault removed)
#include "13.12_zvd_nested_storage_codec_v32.hpp"

namespace zvd::media_bench {

inline constexpr std::size_t kMediaStreamBytes =
#if defined(ZVD_MAX_MACRO_CELL_BYTES)
    static_cast<std::size_t>(ZVD_MAX_MACRO_CELL_BYTES);
#else
    4055040u;
#endif

inline constexpr const char* kBenchKey = "ZVD-MEDIA-QR-KEY-2026";

struct MediaStreamSample {
    const char* name;
    uint32_t ops_per_byte;
    std::vector<uint8_t> data;
};

inline volatile double g_sink = 0.0;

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

inline double calc_gops(uint64_t ops, double ms) noexcept {
    if (ms <= 1e-9) {
        return 0.0;
    }
    return (static_cast<double>(ops) / 1e9) / (ms / 1000.0);
}

} // namespace detail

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

} // namespace zvd::media_bench

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1.1: SILICON WARMUP
// ============================================================================
namespace zvd::media_bench {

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

inline void warmup_cache_local(const uint8_t* buf, std::size_t bytes, int duration_ms = 150) noexcept {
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

} // namespace zvd::media_bench

// === END OF SECTION 1.1 ===
// ============================================================================
// SECTION 1.2: VIDEO & ZIP STREAM GENERATORS
// ============================================================================
namespace zvd::media_bench::detail {

inline uint64_t xorshift64_next(uint64_t& state) noexcept {
    uint64_t x = state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    state = x;
    return x;
}

inline std::vector<MediaStreamSample> build_media_streams(
    std::size_t stream_bytes = kMediaStreamBytes) {
    std::vector<MediaStreamSample> streams;
    streams.reserve(3u);

    // 1. ZIP_ARCHIVE: local file header signatures every 64 KiB + high-entropy payload
    {
        std::vector<uint8_t> buf(stream_bytes, 0u);
        uint64_t rng = 0x9E3779B97F4A7C15ULL;
        constexpr std::size_t kZipBlock = 65536u;
        static constexpr uint8_t kZipSig[8] = {
            'P', 'K', 0x03u, 0x04u, 0x14u, 0x00u, 0x00u, 0x00u
        };

        for (std::size_t i = 0u; i < stream_bytes; ++i) {
            const std::size_t rel = i % kZipBlock;
            if (rel < sizeof(kZipSig)) {
                buf[i] = kZipSig[rel];
            } else {
                const uint64_t r = xorshift64_next(rng);
                buf[i] = static_cast<uint8_t>(r >> ((rel & 7u) * 8u));
            }
        }
        streams.push_back(MediaStreamSample{"ZIP_ARCHIVE", 24u, std::move(buf)});
    }

    // 2. VIDEO_RAW_4K: scanline gradient (1920-byte stride) with slow frame drift & chroma spikes
    {
        std::vector<uint8_t> buf(stream_bytes, 0u);
        constexpr std::size_t kStride = 1920u;
        uint64_t rng = 0xD1B54A32D192ED03ULL;

        for (std::size_t i = 0u; i < stream_bytes; ++i) {
            const std::size_t row = i / kStride;
            const std::size_t col = i % kStride;
            const std::size_t frame_drift = (row / 2160u) * 7u;
            uint8_t px = static_cast<uint8_t>((col + (row * 3u) + frame_drift) & 0xFFu);

            const uint64_t r = xorshift64_next(rng);
            if ((r % 4096u) == 0u) {
                const int chroma_jump = static_cast<int>((r >> 16) % 161u) - 80;
                px = static_cast<uint8_t>(std::clamp(static_cast<int>(px) + chroma_jump, 0, 255));
            }
            buf[i] = px;
        }
        streams.push_back(MediaStreamSample{"VIDEO_RAW_4K", 32u, std::move(buf)});
    }

    // 3. VIDEO_DELTA_P: 85% zeros, 12% pentary {-2,-1,1,2}, 3% edge impulses {-48..+48}
    {
        std::vector<uint8_t> buf(stream_bytes, 0u);
        static constexpr int8_t kPentary[4] = {-2, -1, 1, 2};
        uint64_t rng = 0xA5A5A5A55A5A5A5AULL;

        for (std::size_t i = 0u; i < stream_bytes; ++i) {
            const uint64_t r = xorshift64_next(rng);
            const unsigned bucket = static_cast<unsigned>(r % 100u);
            if (bucket < 85u) {
                buf[i] = 0u;
            } else if (bucket < 97u) {
                const int8_t p = kPentary[static_cast<std::size_t>((r >> 8) & 3u)];
                buf[i] = static_cast<uint8_t>(p);
            } else {
                int impulse = static_cast<int>((r >> 16) % 97u) - 48;
                if (impulse == 0) {
                    impulse = 1;
                }
                buf[i] = static_cast<uint8_t>(static_cast<int8_t>(impulse));
            }
        }
        streams.push_back(MediaStreamSample{"VIDEO_DELTA_P", 36u, std::move(buf)});
    }

    return streams;
}

} // namespace zvd::media_bench::detail

// === END OF SECTION 1.2 ===
// ============================================================================
// SECTION 2.1.A.1: FILE LOADER, 1D DELTA FILTER & LGZ 3-4-5 PENTAD CODEC
// ============================================================================
namespace zvd::media_bench::detail {

inline bool try_load_file_capped(const char* path,
                                 std::size_t max_bytes,
                                 std::vector<uint8_t>& out) {
    out.clear();
    if (!path || *path == '\0' || max_bytes == 0u) {
        return false;
    }

    std::FILE* fp = std::fopen(path, "rb");
    if (!fp) {
        return false;
    }

    if (std::fseek(fp, 0L, SEEK_END) != 0) {
        std::fclose(fp);
        return false;
    }
    const long end_pos = std::ftell(fp);
    if (end_pos <= 0L) {
        std::fclose(fp);
        return false;
    }
    if (std::fseek(fp, 0L, SEEK_SET) != 0) {
        std::fclose(fp);
        return false;
    }

    const std::size_t file_bytes = static_cast<std::size_t>(end_pos);
    const std::size_t to_read = std::min(file_bytes, max_bytes);
    out.resize(to_read);

    const std::size_t read_bytes = std::fread(out.data(), 1u, to_read, fp);
    std::fclose(fp);

    if (read_bytes != to_read) {
        out.clear();
        return false;
    }
    return true;
}

inline void encode_delta1d_u8(const uint8_t* src,
                              std::size_t len,
                              uint8_t* dst) noexcept {
    if (!src || !dst || len == 0u) {
        return;
    }
    dst[0] = src[0];
    std::size_t i = 1u;
    for (; i + 4u <= len; i += 4u) {
        dst[i + 0u] = static_cast<uint8_t>(src[i + 0u] - src[i - 1u]);
        dst[i + 1u] = static_cast<uint8_t>(src[i + 1u] - src[i + 0u]);
        dst[i + 2u] = static_cast<uint8_t>(src[i + 2u] - src[i + 1u]);
        dst[i + 3u] = static_cast<uint8_t>(src[i + 3u] - src[i + 2u]);
    }
    for (; i < len; ++i) {
        dst[i] = static_cast<uint8_t>(src[i] - src[i - 1u]);
    }
}

inline void decode_delta1d_u8(const uint8_t* delta,
                              std::size_t len,
                              uint8_t* dst) noexcept {
    if (!delta || !dst || len == 0u) {
        return;
    }
    uint8_t prev = delta[0];
    dst[0] = prev;
    std::size_t i = 1u;
    for (; i + 4u <= len; i += 4u) {
        const uint8_t s0 = static_cast<uint8_t>(prev + delta[i + 0u]);
        const uint8_t s1 = static_cast<uint8_t>(s0 + delta[i + 1u]);
        const uint8_t s2 = static_cast<uint8_t>(s1 + delta[i + 2u]);
        const uint8_t s3 = static_cast<uint8_t>(s2 + delta[i + 3u]);
        dst[i + 0u] = s0;
        dst[i + 1u] = s1;
        dst[i + 2u] = s2;
        dst[i + 3u] = s3;
        prev = s3;
    }
    for (; i < len; ++i) {
        prev = static_cast<uint8_t>(prev + delta[i]);
        dst[i] = prev;
    }
}

inline void encode_bytes_to_lgz345_pentads(const uint8_t* src,
                                           std::size_t len,
                                           uint8_t* dst_pentads) noexcept {
    if (!src || !dst_pentads || len == 0u) {
        return;
    }
    unsigned prev_d = 2u;
    for (std::size_t i = 0u; i < len; ++i) {
        const uint8_t b = src[i];
        for (unsigned k = 0u; k < 4u; ++k) {
            const unsigned q = static_cast<unsigned>((b >> (k * 2u)) & 0x03u);
            const int w = static_cast<int>(q) - 2 + static_cast<int>(q >> 1u);
            const unsigned d = static_cast<unsigned>(w + 2);
            const unsigned raw_diff = d + 5u - prev_d;
            const unsigned q5 = (raw_diff * 205u) >> 10u;
            const unsigned diff_d = raw_diff - ((q5 << 2u) + q5);
            prev_d = d;
            dst_pentads[i * 4u + k] = static_cast<uint8_t>(
                static_cast<int8_t>(static_cast<int>(diff_d) - 2));
        }
    }
}

inline void decode_lgz345_pentads_to_bytes(const uint8_t* src_pentads,
                                           std::size_t len,
                                           uint8_t* dst) noexcept {
    if (!src_pentads || !dst || len == 0u) {
        return;
    }
    unsigned prev_d = 2u;
    for (std::size_t i = 0u; i < len; ++i) {
        uint8_t byte_out = 0u;
        for (unsigned k = 0u; k < 4u; ++k) {
            const unsigned diff_d = static_cast<unsigned>(
                static_cast<int>(static_cast<int8_t>(src_pentads[i * 4u + k])) + 2);
            const unsigned raw_sum = prev_d + diff_d;
            const unsigned q5 = (raw_sum * 205u) >> 10u;
            const unsigned d = raw_sum - ((q5 << 2u) + q5);
            prev_d = d;
            const uint8_t q = static_cast<uint8_t>((d - ((d + 1u) >> 2u)) & 0x03u);
            byte_out = static_cast<uint8_t>(byte_out | static_cast<uint8_t>(q << (k * 2u)));
        }
        dst[i] = byte_out;
    }
}

} // namespace zvd::media_bench::detail

// === END OF SECTION 2.1.A.1 ===
// ============================================================================
// SECTION 2.1.A.2: WARM CODEC TIMING KERNELS (INT8, ZLIB & ZSTD)
// ============================================================================
namespace zvd::media_bench::detail {

inline double bench_int8_media_baseline_ms(const uint8_t* src,
                                           std::size_t len,
                                           int threads,
                                           uint64_t& out_roundtrip_ops) {
    out_roundtrip_ops = 0u;
    if (!src || len == 0u) {
        return 0.0;
    }

    set_omp_threads_safe(threads);
    std::vector<uint8_t> tmp(len, 0u);
    std::memset(tmp.data(), 0x5Au, len);

    auto run_once = [&]() noexcept -> int64_t {
        std::memcpy(tmp.data(), src, len);
        int64_t sum = 0;
        const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(len);
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:sum)
#endif
        for (std::ptrdiff_t i = 0; i < n; ++i) {
            const std::size_t u = static_cast<std::size_t>(i);
            const int8_t a = static_cast<int8_t>(src[u]);
            const int8_t b = static_cast<int8_t>(tmp[u]);
            sum += static_cast<int64_t>(a) + static_cast<int64_t>(b);
        }
        return sum;
    };

    // 1 warmup pass
    const int64_t warmup_sum = run_once();
    double sink_acc = static_cast<double>(warmup_sum & 0xFF);

    constexpr int kIters = 5;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        const auto t0 = std::chrono::steady_clock::now();
        const int64_t s = run_once();
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
        sink_acc += static_cast<double>(s & 0xFF);
    }

    const double sv = g_sink;
    g_sink = sv + sink_acc;
    out_roundtrip_ops = static_cast<uint64_t>(len) * 2u;
    return (best_ms < 1e29) ? best_ms : 0.0;
}

#if defined(ZVD_USE_ZLIB)
inline bool bench_zlib_media_ms(const uint8_t* src,
                                std::size_t len,
                                int threads,
                                double& out_ms,
                                double& out_ratio) {
    out_ms = 0.0;
    out_ratio = 1.0;
    if (!src || len == 0u) {
        return false;
    }

    set_omp_threads_safe(threads);
    constexpr std::size_t kChunk = 1048576u; // 1 MiB
    const std::size_t n_chunks = (len + kChunk - 1u) / kChunk;

    std::vector<uLongf> bound_per_chunk(n_chunks, 0u);
    std::size_t total_cap = 0u;
    for (std::size_t c = 0u; c < n_chunks; ++c) {
        const std::size_t off = c * kChunk;
        const std::size_t sz = std::min(kChunk, len - off);
        const uLongf b = compressBound(static_cast<uLong>(sz));
        bound_per_chunk[c] = b;
        total_cap += static_cast<std::size_t>(b);
    }

    std::vector<uint8_t> comp_buf(total_cap, 0u);
    std::vector<std::size_t> comp_offsets(n_chunks, 0u);
    std::vector<uLongf> comp_sizes(n_chunks, 0u);
    {
        std::size_t cur = 0u;
        for (std::size_t c = 0u; c < n_chunks; ++c) {
            comp_offsets[c] = cur;
            cur += static_cast<std::size_t>(bound_per_chunk[c]);
        }
    }
    std::vector<uint8_t> dec_buf(len, 0u);

    auto run_once = [&](std::size_t& out_comp_bytes) noexcept -> bool {
        out_comp_bytes = 0u;
        int ok_flag = 1;
        std::size_t sum_comp = 0u;
        const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(n_chunks);

#if defined(_OPENMP)
#pragma omp parallel for schedule(dynamic, 1) reduction(+:sum_comp) reduction(&:ok_flag)
#endif
        for (std::ptrdiff_t idx = 0; idx < n; ++idx) {
            const std::size_t c = static_cast<std::size_t>(idx);
            const std::size_t off = c * kChunk;
            const std::size_t sz = std::min(kChunk, len - off);

            uLongf dest_len = bound_per_chunk[c];
            uint8_t* dst_ptr = comp_buf.data() + comp_offsets[c];
            const int z_enc = compress2(
                dst_ptr, &dest_len, src + off, static_cast<uLong>(sz), Z_BEST_SPEED);
            if (z_enc != Z_OK) {
                ok_flag = 0;
                continue;
            }

            uLongf uncomp_len = static_cast<uLongf>(sz);
            uint8_t* dec_ptr = dec_buf.data() + off;
            const int z_dec = uncompress(dec_ptr, &uncomp_len, dst_ptr, dest_len);
            if (z_dec != Z_OK || static_cast<std::size_t>(uncomp_len) != sz ||
                std::memcmp(src + off, dec_ptr, sz) != 0) {
                ok_flag = 0;
                continue;
            }

            comp_sizes[c] = dest_len;
            sum_comp += static_cast<std::size_t>(dest_len);
        }

        out_comp_bytes = sum_comp;
        return ok_flag != 0;
    };

    std::size_t total_comp_bytes = 0u;
    if (!run_once(total_comp_bytes)) {
        return false;
    }

    constexpr int kIters = 3;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        std::size_t iter_comp = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = run_once(iter_comp);
        const auto t1 = std::chrono::steady_clock::now();
        if (!ok) {
            return false;
        }
        total_comp_bytes = iter_comp;
        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
    }

    out_ms = (best_ms < 1e29) ? best_ms : 0.0;
    out_ratio = (total_comp_bytes > 0u)
        ? (static_cast<double>(len) / static_cast<double>(total_comp_bytes))
        : 1.0;

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(total_comp_bytes & 0xFFu);
    return true;
}
#endif

#if defined(ZVD_USE_ZSTD)
inline bool bench_zstd_media_ms(const uint8_t* src,
                                std::size_t len,
                                int threads,
                                double& out_ms,
                                double& out_ratio) {
    out_ms = 0.0;
    out_ratio = 1.0;
    if (!src || len == 0u) {
        return false;
    }

    set_omp_threads_safe(threads);
    constexpr std::size_t kChunk = 1048576u; // 1 MiB
    const std::size_t n_chunks = (len + kChunk - 1u) / kChunk;

    std::vector<std::size_t> bound_per_chunk(n_chunks, 0u);
    std::size_t total_cap = 0u;
    for (std::size_t c = 0u; c < n_chunks; ++c) {
        const std::size_t off = c * kChunk;
        const std::size_t sz = std::min(kChunk, len - off);
        const std::size_t b = ZSTD_compressBound(sz);
        bound_per_chunk[c] = b;
        total_cap += b;
    }

    std::vector<uint8_t> comp_buf(total_cap, 0u);
    std::vector<std::size_t> comp_offsets(n_chunks, 0u);
    {
        std::size_t cur = 0u;
        for (std::size_t c = 0u; c < n_chunks; ++c) {
            comp_offsets[c] = cur;
            cur += bound_per_chunk[c];
        }
    }
    std::vector<uint8_t> dec_buf(len, 0u);

    auto run_once = [&](std::size_t& out_comp_bytes) noexcept -> bool {
        out_comp_bytes = 0u;
        int ok_flag = 1;
        std::size_t sum_comp = 0u;
        const std::ptrdiff_t n = static_cast<std::ptrdiff_t>(n_chunks);

#if defined(_OPENMP)
#pragma omp parallel for schedule(dynamic, 1) reduction(+:sum_comp) reduction(&:ok_flag)
#endif
        for (std::ptrdiff_t idx = 0; idx < n; ++idx) {
            const std::size_t c = static_cast<std::size_t>(idx);
            const std::size_t off = c * kChunk;
            const std::size_t sz = std::min(kChunk, len - off);

            uint8_t* dst_ptr = comp_buf.data() + comp_offsets[c];
            const std::size_t c_sz = ZSTD_compress(
                dst_ptr, bound_per_chunk[c], src + off, sz, 1);
            if (ZSTD_isError(c_sz)) {
                ok_flag = 0;
                continue;
            }

            uint8_t* dec_ptr = dec_buf.data() + off;
            const std::size_t d_sz = ZSTD_decompress(dec_ptr, sz, dst_ptr, c_sz);
            if (ZSTD_isError(d_sz) || d_sz != sz ||
                std::memcmp(src + off, dec_ptr, sz) != 0) {
                ok_flag = 0;
                continue;
            }

            sum_comp += c_sz;
        }

        out_comp_bytes = sum_comp;
        return ok_flag != 0;
    };

    std::size_t total_comp_bytes = 0u;
    if (!run_once(total_comp_bytes)) {
        return false;
    }

    constexpr int kIters = 3;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        std::size_t iter_comp = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = run_once(iter_comp);
        const auto t1 = std::chrono::steady_clock::now();
        if (!ok) {
            return false;
        }
        total_comp_bytes = iter_comp;
        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
    }

    out_ms = (best_ms < 1e29) ? best_ms : 0.0;
    out_ratio = (total_comp_bytes > 0u)
        ? (static_cast<double>(len) / static_cast<double>(total_comp_bytes))
        : 1.0;

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(total_comp_bytes & 0xFFu);
    return true;
}
#endif

} // namespace zvd::media_bench::detail

// === END OF SECTION 2.1.A.2 ===
// ============================================================================
// SECTION 2.1.B: ZVD3 & ZVDM CODEC BENCHMARKS WITH OPTIONAL 1D DELTA FILTER
// ============================================================================
namespace zvd::media_bench::detail {

inline bool bench_zvd3_media_ms(const uint8_t* src,
                                std::size_t len,
                                int threads,
                                double& out_ms,
                                double& out_ratio,
                                bool use_delta_filter = false) {
    out_ms = 0.0;
    out_ratio = 1.0;
    if (!src || len == 0u) {
        return false;
    }

    set_omp_threads_safe(threads);
    auto ws = std::make_unique<MacroCellWorkspace>();
    std::memset(ws->payload_arena.data(), 0, ws->payload_arena.size());

    const std::size_t chunk_cap = std::max<std::size_t>(1u, kMediaStreamBytes);
    std::vector<uint8_t> dec(chunk_cap + 4096u, 0u);
    std::memset(dec.data(), 0, dec.size());

    std::vector<uint8_t> delta_src(use_delta_filter ? len : 0u, 0u);
    std::vector<uint8_t> restored_dst(use_delta_filter ? len : 0u, 0u);

    auto run_chunked_roundtrip = [&](std::size_t& total_compressed_bytes) -> bool {
        total_compressed_bytes = 0u;
        const uint8_t* enc_src = src;
        if (use_delta_filter) {
            encode_delta1d_u8(src, len, delta_src.data());
            enc_src = delta_src.data();
        }

        std::size_t offset = 0u;
        while (offset < len) {
            const std::size_t chunk_len = std::min(chunk_cap, len - offset);
            std::size_t dec_len = 0u;
            bool bp = false;

            const bool enc_ok = zvd_nested_encode_macro_cell(
                enc_src + offset, chunk_len, kBenchKey,
                ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
            if (!enc_ok) {
                return false;
            }

            const bool dec_ok = zvd_nested_decode_macro_cell(
                *ws, kBenchKey, dec.data(), dec.size(), &dec_len, &bp);
            if (!dec_ok || !bp || dec_len != chunk_len ||
                std::memcmp(enc_src + offset, dec.data(), chunk_len) != 0) {
                return false;
            }

            if (use_delta_filter) {
                std::memcpy(restored_dst.data() + offset, dec.data(), chunk_len);
            }

            const std::size_t used = (ws->payload_used > 0u) ? ws->payload_used : chunk_len;
            total_compressed_bytes += used;
            offset += chunk_len;
        }

        if (use_delta_filter) {
            decode_delta1d_u8(restored_dst.data(), len, restored_dst.data());
            if (std::memcmp(src, restored_dst.data(), len) != 0) {
                return false;
            }
        }
        return true;
    };

    // 1 warmup pass
    std::size_t total_compressed_bytes = 0u;
    if (!run_chunked_roundtrip(total_compressed_bytes)) {
        return false;
    }

    constexpr int kIters = 3;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        std::size_t iter_compressed_bytes = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = run_chunked_roundtrip(iter_compressed_bytes);
        const auto t1 = std::chrono::steady_clock::now();
        if (!ok) {
            return false;
        }
        total_compressed_bytes = iter_compressed_bytes;
        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
    }

    out_ms = (best_ms < 1e29) ? best_ms : 0.0;
    out_ratio = (total_compressed_bytes > 0u)
        ? (static_cast<double>(len) / static_cast<double>(total_compressed_bytes))
        : 1.0;
    return true;
}

inline bool bench_zvdm_media_ms(const uint8_t* src,
                                std::size_t len,
                                int threads,
                                double& out_ms,
                                double& out_ratio,
                                bool use_delta_filter = false) {
    out_ms = 0.0;
    out_ratio = 1.0;
    if (!src || len == 0u) {
        return false;
    }

    set_omp_threads_safe(threads);
    const std::size_t num_blocks = (len + 65535u) >> 16;
    const std::size_t cap = sizeof(ZVD_OpticStreamHeader) +
                            num_blocks * (sizeof(ZVD_OpticDatacenterHeader) + 65536u) + 4096u;
    std::vector<uint8_t> packed(cap, 0u);
    std::vector<uint8_t> unpacked(len, 0u);
    std::memset(packed.data(), 0, packed.size());
    std::memset(unpacked.data(), 0, unpacked.size());

    std::vector<uint8_t> delta_src(use_delta_filter ? len : 0u, 0u);
    std::vector<uint8_t> restored_dst(use_delta_filter ? len : 0u, 0u);

    std::size_t packed_sz = 0u;
    std::size_t unpacked_sz = 0u;
    bool bp = false;
    ZVD_Monolith334 root_mono{};

    auto run_once = [&](std::size_t& out_packed_sz) noexcept -> bool {
        out_packed_sz = 0u;
        const uint8_t* enc_src = src;
        if (use_delta_filter) {
            encode_delta1d_u8(src, len, delta_src.data());
            enc_src = delta_src.data();
        }

        packed_sz = 0u;
        unpacked_sz = 0u;
        bp = false;
        const bool p_ok = zvd_optic_stream_pack(
            101u, 202u, enc_src, len, kBenchKey, packed.data(), packed.size(), &packed_sz, &root_mono);
        const bool u_ok = p_ok
            ? zvd_optic_stream_unpack(packed.data(), packed_sz, 101u, 202u, kBenchKey,
                                      unpacked.data(), unpacked.size(), &unpacked_sz, &bp)
            : false;
        if (!p_ok || !u_ok || !bp || unpacked_sz != len) {
            return false;
        }

        if (use_delta_filter) {
            decode_delta1d_u8(unpacked.data(), len, restored_dst.data());
            if (std::memcmp(src, restored_dst.data(), len) != 0) {
                return false;
            }
        } else if (std::memcmp(src, unpacked.data(), len) != 0) {
            return false;
        }

        out_packed_sz = packed_sz;
        return true;
    };

    // 1 warmup roundtrip
    std::size_t total_packed_sz = 0u;
    if (!run_once(total_packed_sz)) {
        return false;
    }

    constexpr int kIters = 3;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        std::size_t iter_packed_sz = 0u;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = run_once(iter_packed_sz);
        const auto t1 = std::chrono::steady_clock::now();
        if (!ok) {
            return false;
        }
        total_packed_sz = iter_packed_sz;
        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
    }

    out_ms = (best_ms < 1e29) ? best_ms : 0.0;
    out_ratio = (total_packed_sz > 0u)
        ? (static_cast<double>(len) / static_cast<double>(total_packed_sz))
        : 1.0;
    return true;
}

} // namespace zvd::media_bench::detail

// === END OF SECTION 2.1.B ===
// ============================================================================
// SECTION 2.2: MEDIA STREAMS BENCHMARK DRIVER - MiB/s & GOPS
// ============================================================================
namespace zvd::media_bench {

inline bool run_section2_media_streams(int max_threads,
                                       const char* custom_video_path = nullptr) {
    const int mt = std::max(1, max_threads);
    constexpr std::size_t kRealFileCapBytes = 64u * 1024u * 1024u; // 64 MiB
    bool ok = true;
    char line[128];

    print_sep_52('=');
    std::snprintf(line, sizeof(line), "SECTION 2: MEDIA & ZIP BENCHMARK (1T / %dT)", mt);
    print_line_52(line);
    print_sep_52('-');

    auto syn_streams = detail::build_media_streams(kMediaStreamBytes);

    struct StreamEntry {
        std::string label;
        std::string src_tag;
        uint32_t ops_per_byte;
        std::vector<uint8_t> data;
    };

    std::vector<StreamEntry> entries;
    entries.reserve(3u);

    // 1. ZIP archive: real file if present, otherwise synthetic ZIP_ARCHIVE
    {
        std::vector<uint8_t> file_buf;
        if (detail::try_load_file_capped("/tmp/zvd_real_test.zip", kRealFileCapBytes, file_buf)) {
            entries.push_back(StreamEntry{"ZIP_TEST", "[REAL]", 24u, std::move(file_buf)});
        } else if (!syn_streams.empty()) {
            entries.push_back(StreamEntry{
                syn_streams[0].name, "[SYN]", syn_streams[0].ops_per_byte,
                std::move(syn_streams[0].data)});
        }
    }

    // 2. Video: custom path -> /tmp/zvd_real_video.mp4 -> synthetic VIDEO_RAW_4K
    {
        std::vector<uint8_t> file_buf;
        if (custom_video_path != nullptr &&
            detail::try_load_file_capped(custom_video_path, kRealFileCapBytes, file_buf)) {
            entries.push_back(StreamEntry{"VIDEO_USER", "[REAL]", 32u, std::move(file_buf)});
        } else if (detail::try_load_file_capped("/tmp/zvd_real_video.mp4", kRealFileCapBytes, file_buf)) {
            entries.push_back(StreamEntry{"VIDEO_MP4", "[REAL]", 32u, std::move(file_buf)});
        } else if (syn_streams.size() > 1u) {
            entries.push_back(StreamEntry{
                syn_streams[1].name, "[SYN]", syn_streams[1].ops_per_byte,
                std::move(syn_streams[1].data)});
        }
    }

    // 3. Video delta / raw YUV: real file if present, otherwise synthetic VIDEO_DELTA_P
    {
        std::vector<uint8_t> file_buf;
        if (detail::try_load_file_capped("/tmp/zvd_real_raw.yuv", kRealFileCapBytes, file_buf)) {
            entries.push_back(StreamEntry{"VIDEO_YUV", "[REAL]", 36u, std::move(file_buf)});
        } else if (syn_streams.size() > 2u) {
            entries.push_back(StreamEntry{
                syn_streams[2].name, "[SYN]", syn_streams[2].ops_per_byte,
                std::move(syn_streams[2].data)});
        }
    }

    double sink_acc = 0.0;

    for (const auto& st : entries) {
        if (st.data.empty()) {
            ok = false;
            continue;
        }

        warmup_cache_local(st.data.data(), st.data.size(), 100);

        uint64_t i8_ops_1 = 0u, i8_ops_mt = 0u;
        const double i8_1_ms = detail::bench_int8_media_baseline_ms(
            st.data.data(), st.data.size(), 1, i8_ops_1);
        const double i8_mt_ms = detail::bench_int8_media_baseline_ms(
            st.data.data(), st.data.size(), mt, i8_ops_mt);

#if defined(ZVD_USE_ZLIB)
        double z_1_ms = 0.0, z_mt_ms = 0.0, z_ratio1 = 1.0, z_ratio_mt = 1.0;
        const bool z_1_ok = detail::bench_zlib_media_ms(
            st.data.data(), st.data.size(), 1, z_1_ms, z_ratio1);
        const bool z_mt_ok = detail::bench_zlib_media_ms(
            st.data.data(), st.data.size(), mt, z_mt_ms, z_ratio_mt);
        ok = ok && z_1_ok && z_mt_ok;
        (void)z_ratio1;
#endif

#if defined(ZVD_USE_ZSTD)
        double zs_1_ms = 0.0, zs_mt_ms = 0.0, zs_ratio1 = 1.0, zs_ratio_mt = 1.0;
        const bool zs_1_ok = detail::bench_zstd_media_ms(
            st.data.data(), st.data.size(), 1, zs_1_ms, zs_ratio1);
        const bool zs_mt_ok = detail::bench_zstd_media_ms(
            st.data.data(), st.data.size(), mt, zs_mt_ms, zs_ratio_mt);
        ok = ok && zs_1_ok && zs_mt_ok;
        (void)zs_ratio1;
#endif

        const bool use_delta = (st.label == "VIDEO_YUV" || st.label == "VIDEO_RAW_4K");

        double c1_ms = 0.0, c_mt_ms = 0.0, c_ratio1 = 1.0, c_ratio_mt = 1.0;
        const bool c1_ok = detail::bench_zvd3_media_ms(
            st.data.data(), st.data.size(), 1, c1_ms, c_ratio1, use_delta);
        const bool c_mt_ok = detail::bench_zvd3_media_ms(
            st.data.data(), st.data.size(), mt, c_mt_ms, c_ratio_mt, use_delta);

        double s1_ms = 0.0, s_mt_ms = 0.0, s_ratio1 = 1.0, s_ratio_mt = 1.0;
        const bool s1_ok = detail::bench_zvdm_media_ms(
            st.data.data(), st.data.size(), 1, s1_ms, s_ratio1, use_delta);
        const bool s_mt_ok = detail::bench_zvdm_media_ms(
            st.data.data(), st.data.size(), mt, s_mt_ms, s_ratio_mt, use_delta);

        ok = ok && c1_ok && c_mt_ok && s1_ok && s_mt_ok;
        (void)c_ratio1;
        (void)s_ratio1;

        const std::size_t roundtrip_bytes = st.data.size() * 2u;
        const uint64_t pipeline_ops = static_cast<uint64_t>(roundtrip_bytes) *
                                      static_cast<uint64_t>(st.ops_per_byte);

        std::snprintf(line, sizeof(line), "[%s %s %.1fM] ZVD3 %.2fx | ZVDM %.2fx",
                      st.label.c_str(),
                      st.src_tag.c_str(),
                      static_cast<double>(st.data.size()) / (1024.0 * 1024.0),
                      c_ratio_mt,
                      s_ratio_mt);
        print_bold_52(line);

#if defined(ZVD_USE_ZLIB) && defined(ZVD_USE_ZSTD)
        std::snprintf(line, sizeof(line), " ZIP %.2fx | ZSTD %.2fx",
                      z_ratio_mt, zs_ratio_mt);
        print_bold_52(line);
#elif defined(ZVD_USE_ZLIB)
        std::snprintf(line, sizeof(line), " ZIP %.2fx", z_ratio_mt);
        print_bold_52(line);
#elif defined(ZVD_USE_ZSTD)
        std::snprintf(line, sizeof(line), " ZSTD %.2fx", zs_ratio_mt);
        print_bold_52(line);
#endif

        std::snprintf(line, sizeof(line), " INT8 1T/%dT: %.0f/%.0f MiB/s | %.1f/%.1f GOPS",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, i8_1_ms),
                      detail::calc_mib_s(roundtrip_bytes, i8_mt_ms),
                      detail::calc_gops(i8_ops_1, i8_1_ms),
                      detail::calc_gops(i8_ops_mt, i8_mt_ms));
        print_bold_52(line);

#if defined(ZVD_USE_ZLIB)
        std::snprintf(line, sizeof(line), " ZIP-1 1T/%dT: %.0f/%.0f MiB/s",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, z_1_ms),
                      detail::calc_mib_s(roundtrip_bytes, z_mt_ms));
        print_bold_52(line);
#endif

#if defined(ZVD_USE_ZSTD)
        std::snprintf(line, sizeof(line), " ZSTD-1 1T/%dT: %.0f/%.0f MiB/s",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, zs_1_ms),
                      detail::calc_mib_s(roundtrip_bytes, zs_mt_ms));
        print_bold_52(line);
#endif

        std::snprintf(line, sizeof(line), " ZVD3 1T/%dT: %.0f/%.0f MiB/s | %.1f/%.1f GOPS",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, c1_ms),
                      detail::calc_mib_s(roundtrip_bytes, c_mt_ms),
                      detail::calc_gops(pipeline_ops, c1_ms),
                      detail::calc_gops(pipeline_ops, c_mt_ms));
        print_bold_52(line);

        std::snprintf(line, sizeof(line), " ZVDM 1T/%dT: %.0f/%.0f MiB/s | %.1f/%.1f GOPS",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, s1_ms),
                      detail::calc_mib_s(roundtrip_bytes, s_mt_ms),
                      detail::calc_gops(pipeline_ops, s1_ms),
                      detail::calc_gops(pipeline_ops, s_mt_ms));
        print_bold_52(line);

        sink_acc += static_cast<double>(st.data.front()) + c_ratio_mt + s_ratio_mt;
    }

    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return ok;
}

} // namespace zvd::media_bench

// === END OF SECTION 2.2 ===
// ============================================================================
// SECTION 3.1.1: DATACENTER BUS GEMV KERNELS - HIGHWAY & OPENBLAS
// ============================================================================
namespace zvd::media_bench::detail {

#if defined(ZVD_USE_HWY)
inline double run_highway_gemv_pass_ms(const int8_t* W,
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

    namespace hn = hwy::HWY_NAMESPACE;
    const hn::ScalableTag<int8_t> d8;
    const hn::ScalableTag<int16_t> d16;
    const hn::ScalableTag<int32_t> d32;
    const std::size_t lanes8 = hn::Lanes(d8);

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

        auto vacc = hn::Zero(d32);
        std::size_t k = 0u;
        for (; k + lanes8 <= K; k += lanes8) {
            const auto vw = hn::LoadU(d8, w_row + k);
            const auto vx = hn::LoadU(d8, x + k);

            const auto w_lo = hn::PromoteLowerTo(d16, vw);
            const auto w_hi = hn::PromoteUpperTo(d16, vw);
            const auto x_lo = hn::PromoteLowerTo(d16, vx);
            const auto x_hi = hn::PromoteUpperTo(d16, vx);

            const auto p_lo = hn::Mul(w_lo, x_lo);
            const auto p_hi = hn::Mul(w_hi, x_hi);

            vacc = hn::Add(vacc, hn::PromoteLowerTo(d32, p_lo));
            vacc = hn::Add(vacc, hn::PromoteUpperTo(d32, p_lo));
            vacc = hn::Add(vacc, hn::PromoteLowerTo(d32, p_hi));
            vacc = hn::Add(vacc, hn::PromoteUpperTo(d32, p_hi));
        }

        int32_t acc = hn::ReduceSum(d32, vacc);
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
#endif

#if defined(ZVD_USE_OPENBLAS)
inline double run_openblas_gemv_pass_ms(const int8_t* W,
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

    const std::size_t mk = M * K;
    std::vector<float> fW(mk, 0.0f);
    std::vector<float> fx(K, 0.0f);
    std::vector<float> fy(M, 0.0f);

    for (std::size_t i = 0u; i < mk; ++i) {
        fW[i] = static_cast<float>(W[i]);
    }
    for (std::size_t k = 0u; k < K; ++k) {
        fx[k] = static_cast<float>(x[k]);
    }

    set_omp_threads_safe(threads);
#if defined(OPENBLAS_VERSION) || defined(ZVD_OPENBLAS_HAS_SET_THREADS)
    openblas_set_num_threads(threads);
#endif

    const auto t0 = std::chrono::steady_clock::now();
    cblas_sgemv(CblasRowMajor, CblasNoTrans,
                static_cast<blasint>(M),
                static_cast<blasint>(K),
                1.0f,
                fW.data(), static_cast<blasint>(K),
                fx.data(), 1,
                0.0f,
                fy.data(), 1);
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : : "memory");
#endif
    const auto t1 = std::chrono::steady_clock::now();

    int64_t checksum = 0;
    double sink_acc = 0.0;
    for (std::size_t m = 0u; m < M; ++m) {
        const int32_t val = static_cast<int32_t>(std::llround(fy[m]));
        y[m] = val;
        checksum += static_cast<int64_t>(val);
        sink_acc += static_cast<double>(val & 0xFF);
    }

    out_ops = 2ULL * static_cast<uint64_t>(M) * static_cast<uint64_t>(K);
    out_checksum = checksum;
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}
#endif

} // namespace zvd::media_bench::detail

// === END OF SECTION 3.1.1 ===
// ============================================================================
// SECTION 3.1.2: DATACENTER BUS GEMV KERNELS - ONEDNN
// ============================================================================
namespace zvd::media_bench::detail {

#if defined(ZVD_USE_ONEDNN)
inline double run_onednn_gemv_pass_ms(const int8_t* W,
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

    const int8_t ao = 0;
    const int8_t bo = 0;
    const int32_t co = 0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
    const dnnl::status st = dnnl::gemm_s8s8s32(
        'N', 'N', 'F',
        static_cast<dnnl::memory::dim>(M),
        1,
        static_cast<dnnl::memory::dim>(K),
        1.0f,
        W, static_cast<dnnl::memory::dim>(K), ao,
        x, 1, bo,
        0.0f,
        y, 1, &co);
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : : "memory");
#endif
    const auto t1 = std::chrono::steady_clock::now();

    int64_t checksum = 0;
    double sink_acc = 0.0;
    if (st == dnnl::status::success) {
        for (std::size_t m = 0u; m < M; ++m) {
            checksum += static_cast<int64_t>(y[m]);
            sink_acc += static_cast<double>(y[m] & 0xFF);
        }
    }

    out_ops = (st == dnnl::status::success)
        ? (2ULL * static_cast<uint64_t>(M) * static_cast<uint64_t>(K))
        : 0u;
    out_checksum = checksum;
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}
#endif

} // namespace zvd::media_bench::detail

// === END OF SECTION 3.1.2 ===
// ============================================================================
// SECTION 3.2.1: PACKER, HORIZONTAL SUMS & INT8 GEMV SIMD KERNEL
// ============================================================================
namespace zvd::media_bench::detail {

inline std::size_t pack_base5_3in1_fast(const uint8_t* src,
                                        std::size_t len,
                                        uint8_t* dst) noexcept {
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

} // namespace zvd::media_bench::detail

// === END OF SECTION 3.2.1 ===
// ============================================================================
// SECTION 3.2.2: PENTARY GEMV SIMD KERNELS - B5ARITH & B5REGVEC
// ============================================================================
namespace zvd::media_bench::detail {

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

            // Sequential division-free base-5 decomposition:
            //   q1 = floor(c / 5), d0 = c - 5*q1 (last / x2[j])
            //   q2 = floor(q1 / 5), d1 = q1 - 5*q2 (mid / x1[j])
            //   d2 = q2 (first / x0[j])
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

} // namespace zvd::media_bench::detail

// === END OF SECTION 3.2.2 ===
// ============================================================================
// SECTION 4: 128 MiB PENTARY RAM BUS GEMV VERIFICATION - 1T / MT
// ============================================================================
namespace zvd::media_bench {

inline bool run_section4_128mib_bus(int run_threads) {
    const int mt = std::max(1, run_threads);
    constexpr std::size_t M = 4096u;
    constexpr std::size_t K = 32766u; // divisible by 3; M * K = 134,209,536 (~128 MiB)
    constexpr std::size_t K_packed = K / 3u;
    static constexpr int8_t kPentTable[5] = {-2, -1, 0, 1, 2};
    char line[96];

    print_sep_52('=');
    std::snprintf(line, sizeof(line), "SECTION 4: 128 MiB GEMV 4096x32766 (1T/%dT)", mt);
    print_line_52(line);
    print_sep_52('-');

    std::vector<int8_t> W(M * K, 0);
    std::vector<int8_t> x(K, 0);
    uint64_t state = 0x243F6A8885A308D3ULL;
    for (std::size_t i = 0u; i < W.size(); ++i) {
        state = detail::xorshift64_next(state);
        W[i] = kPentTable[static_cast<std::size_t>(state % 5u)];
    }
    for (std::size_t k = 0u; k < K; ++k) {
        state = detail::xorshift64_next(state);
        x[k] = kPentTable[static_cast<std::size_t>(state % 5u)];
    }

    std::vector<uint8_t> packed_W(M * K_packed, 0u);
    std::vector<uint8_t> row_04(K, 0u);
    for (std::size_t m = 0u; m < M; ++m) {
        const int8_t* w_row = W.data() + m * K;
        for (std::size_t k = 0u; k < K; ++k) {
            row_04[k] = static_cast<uint8_t>(static_cast<int>(w_row[k]) + 2);
        }
        const std::size_t written = detail::pack_base5_3in1_fast(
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

#if defined(ZVD_USE_HWY)
    uint64_t ops_hwy_1 = 0u, ops_hwy_mt = 0u;
    int64_t chk_hwy_1 = 0, chk_hwy_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_hwy_1 = detail::run_highway_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, 1, ops_hwy_1, chk_hwy_1);
    all_verified = all_verified && verify_y(y_out, chk_hwy_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_hwy_mt = detail::run_highway_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, mt, ops_hwy_mt, chk_hwy_mt);
    all_verified = all_verified && verify_y(y_out, chk_hwy_mt);
#endif

#if defined(ZVD_USE_OPENBLAS)
    uint64_t ops_blas_1 = 0u, ops_blas_mt = 0u;
    int64_t chk_blas_1 = 0, chk_blas_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_blas_1 = detail::run_openblas_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, 1, ops_blas_1, chk_blas_1);
    all_verified = all_verified && verify_y(y_out, chk_blas_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_blas_mt = detail::run_openblas_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, mt, ops_blas_mt, chk_blas_mt);
    all_verified = all_verified && verify_y(y_out, chk_blas_mt);
#endif

#if defined(ZVD_USE_ONEDNN)
    uint64_t ops_dnnl_1 = 0u, ops_dnnl_mt = 0u;
    int64_t chk_dnnl_1 = 0, chk_dnnl_mt = 0;
    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_dnnl_1 = detail::run_onednn_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, 1, ops_dnnl_1, chk_dnnl_1);
    all_verified = all_verified && verify_y(y_out, chk_dnnl_1);

    std::fill(y_out.begin(), y_out.end(), 0);
    const double ms_dnnl_mt = detail::run_onednn_gemv_pass_ms(
        W.data(), x.data(), y_out.data(), M, K, mt, ops_dnnl_mt, chk_dnnl_mt);
    all_verified = all_verified && verify_y(y_out, chk_dnnl_mt);
#endif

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

#if defined(ZVD_USE_HWY)
    std::snprintf(line, sizeof(line), "HWY 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_hwy_1, ms_hwy_1),
                  detail::calc_gops(ops_hwy_mt, ms_hwy_mt));
    print_bold_52(line);
#endif

#if defined(ZVD_USE_OPENBLAS)
    std::snprintf(line, sizeof(line), "OpenBLAS 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_blas_1, ms_blas_1),
                  detail::calc_gops(ops_blas_mt, ms_blas_mt));
    print_bold_52(line);
#endif

#if defined(ZVD_USE_ONEDNN)
    std::snprintf(line, sizeof(line), "oneDNN 1T/%dT: %.2f / %.2f GOPS",
                  mt,
                  detail::calc_gops(ops_dnnl_1, ms_dnnl_1),
                  detail::calc_gops(ops_dnnl_mt, ms_dnnl_mt));
    print_bold_52(line);
#endif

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

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(ref_checksum & 0xFF);
    return all_verified;
}

} // namespace zvd::media_bench

// === END OF SECTION 4 ===
// ============================================================================
// SECTION 5: MAIN DRIVER & SYNERGY GATE
// ============================================================================
int main(int argc, char** argv) {
    int run_threads = 0;
#if defined(_OPENMP)
    run_threads = omp_get_max_threads();
#endif
    if (run_threads <= 0) {
        const unsigned int hw = std::thread::hardware_concurrency();
        run_threads = (hw > 0u) ? static_cast<int>(hw) : 4;
    }

    const char* custom_video_path = nullptr;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (!arg || *arg == '\0') {
            continue;
        }
        char* end_ptr = nullptr;
        const long parsed = std::strtol(arg, &end_ptr, 10);
        if (end_ptr != arg && *end_ptr == '\0' && parsed > 0L) {
            run_threads = static_cast<int>(parsed);
        } else if (custom_video_path == nullptr) {
            custom_video_path = arg;
        }
    }

    zvd::media_bench::warmup_silicon_global(600);

    const bool s2_ok =
        zvd::media_bench::run_section2_media_streams(run_threads, custom_video_path);
    const bool s4_ok =
        zvd::media_bench::run_section4_128mib_bus(run_threads);

    zvd::media_bench::print_sep_52('=');
    const bool all_ok = s2_ok && s4_ok;
    zvd::media_bench::print_bold_52(
        all_ok ? "MEDIA STREAM BENCH RESULT: PASS" : "MEDIA STREAM BENCH RESULT: FAIL");
    zvd::media_bench::print_sep_52('=');

    if (all_ok) {
        std::cout << "ALL_13_12_MEDIA_QR_GATES_PASSED=1\n";
        return 0;
    }
    return 1;
}

// === END OF SECTION 5 ===
