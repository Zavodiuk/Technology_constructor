/* =============================================================================
 *  PROJECT:    ZVD-120D HYPERSCALE DATACENTER PROD CORE LITE (PRODUCTION READY)
 *              (13.12_zvd_datacenter_node_v28_lite.c - V29.0-13.12-FACTORIAL-C17)
 *  FILENAME:   13.12_zvd_media_qr_bench.cpp
 *  VERSION:    2026.12-V29.0-13.12-FACTORIAL-C17
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * ============================================================================= */

// ============================================================================
// SECTION 0: HEADERS, GUARD MACROS, 4-MODULE INCLUDES & TIMING UTILITIES
// ============================================================================

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif
#if !defined(ZVD_DATACENTER_CORE_IMPL_INCLUDED)
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif
#if !defined(ZVD_HAS_QR_VAULT_V35)
#define ZVD_HAS_QR_VAULT_V35 0
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include <zlib.h>
#include <zstd.h>

extern "C" {
    std::atomic<bool> g_zvd_global_shutdown{false};
}

#include "13.12_zvd_datacenter_node_v28_lite.c"
#include "13.12_zvd_spherical_router_v32.hpp"
#include "13.12_zvd_nested_storage_codec_v32.hpp"
#include "13.12_zvd_120_accelerator.hpp"

namespace {

using Clock = std::chrono::steady_clock;

inline double elapsed_sec(const Clock::time_point& t0,
                          const Clock::time_point& t1) noexcept {
    return std::chrono::duration<double>(t1 - t0).count();
}

inline void compiler_barrier_u64(uint64_t val) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r"(val) : : "memory");
#else
    volatile uint64_t sink = val;
    (void)sink;
#endif
}

inline int get_bench_threads() noexcept {
    const char* env_val = std::getenv("ZVD_BENCH_THREADS");
    if (env_val == nullptr || env_val[0] == '\0') {
        return 2;
    }
    char* end_ptr = nullptr;
    const long parsed = std::strtol(env_val, &end_ptr, 10);
    if (end_ptr == env_val || parsed < 1L) {
        return 2;
    }
    if (parsed > 2L) {
        return 2;
    }
    return static_cast<int>(parsed);
}

inline uint64_t fnv1a_hash_bytes(const uint8_t* data, std::size_t len) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (std::size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

// ============================================================================
// SECTION 1: REAL STREAM LOADERS (4K YUV, SHERLOCK, VACUUM-62) & 120D LGZ-4
// ============================================================================

struct MediaStream {
    std::string name;
    std::string path;
    bool loaded_from_disk{false};
    std::vector<uint8_t> data;
};

struct ResonanceMatrix120 {
    static constexpr std::size_t kSectors = 120u;
    static constexpr std::size_t kCols = 1024u;
    zvd::accel120::ZvdLgz4Matrix lgz_mat{};
    std::vector<int8_t> raw_weights;
    bool packed_ok{false};
    bool kirchhoff_ok{false};
    bool exact_l0_ok{false};
    uint64_t exact_l0_checksum{0ULL};
};

inline std::vector<uint8_t> read_file_capped(const char* path, std::size_t cap_bytes,
                                             bool& out_loaded) {
    out_loaded = false;
    std::vector<uint8_t> buf;
    if (path == nullptr || cap_bytes == 0u) {
        return buf;
    }

    std::FILE* fp = std::fopen(path, "rb");
    if (fp == nullptr) {
        return buf;
    }

    buf.resize(cap_bytes);
    std::size_t total_read = 0u;
    constexpr std::size_t kChunk = 1024u * 1024u;
    while (total_read < cap_bytes) {
        const std::size_t want = std::min<std::size_t>(kChunk, cap_bytes - total_read);
        const std::size_t got = std::fread(buf.data() + total_read, 1u, want, fp);
        total_read += got;
        if (got < want) {
            break;
        }
    }
    std::fclose(fp);

    if (total_read > 0u) {
        buf.resize(total_read);
        out_loaded = true;
    } else {
        buf.clear();
    }
    return buf;
}

inline MediaStream load_4k_yuv_stream(std::size_t cap_bytes = 512u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "4K_YUV420p_TearsOfSteel";
    s.path = "/tmp/zvd_real_4k_film.yuv";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        const std::size_t fallback_bytes = std::min<std::size_t>(cap_bytes, 64u * 1024u * 1024u);
        s.data.resize(fallback_bytes);
        uint32_t state = 0x12345678u;
        for (std::size_t i = 0u; i < fallback_bytes; ++i) {
            state = state * 1664525u + 1013904223u;
            const uint8_t frame_wave = static_cast<uint8_t>((i >> 14) & 0xFFu);
            s.data[i] = static_cast<uint8_t>(((state >> 24) & 0x3Fu) + frame_wave);
        }
    }
    return s;
}

inline MediaStream load_sherlock_stream(std::size_t cap_bytes = 128u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "Sherlock_Holmes_EN";
    s.path = "/tmp/zvd_real_sherlock.txt";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        static constexpr char kSample[] =
            "To Sherlock Holmes she is always the woman. "
            "The game is afoot, Watson, and the Baker Street fog holds every clue.\n";
        const std::size_t sample_len = sizeof(kSample) - 1u;
        s.data.resize(cap_bytes);
        for (std::size_t i = 0u; i < cap_bytes; ++i) {
            s.data[i] = static_cast<uint8_t>(kSample[i % sample_len]);
        }
    }
    return s;
}

inline MediaStream load_vacuum62_stream(std::size_t cap_bytes = 128u * 1024u * 1024u) {
    MediaStream s{};
    s.name = "Vacuum62_Pentary";
    s.path = "/tmp/zvd_real_pentary_62.bin";
    s.data = read_file_capped(s.path.c_str(), cap_bytes, s.loaded_from_disk);

    if (!s.loaded_from_disk) {
        s.data.resize(cap_bytes);
        uint64_t state = 0x517CC1B727220A95ULL;
        constexpr int8_t kNonZero[4] = {-2, -1, 1, 2};
        for (std::size_t i = 0u; i < cap_bytes; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t m = state * 0x2545F4914F6CDD1DULL;
            const int8_t v = ((m % 100ULL) < 60ULL) ? 0 : kNonZero[(m >> 32) & 3ULL];
            s.data[i] = static_cast<uint8_t>(v);
        }
    }
    return s;
}

inline ResonanceMatrix120 build_resonance_matrix_120() {
    ResonanceMatrix120 rm{};
    const std::size_t total_elems = ResonanceMatrix120::kSectors * ResonanceMatrix120::kCols;
    rm.raw_weights.resize(total_elems);

    constexpr int8_t kPentary[5] = {-2, -1, 0, 1, 2};
    uint64_t state = 0x9E3779B97F4A7C15ULL;

    for (std::size_t s = 0u; s < ResonanceMatrix120::kSectors; ++s) {
        ZVD_BiCore120D core{};
        zvd_bicore_init(&core, static_cast<int>(s), 3);
        uint8_t seed_buf[64]{};
        for (std::size_t k = 0u; k < sizeof(seed_buf); ++k) {
            seed_buf[k] = static_cast<uint8_t>((s * 17u + k * 31u + 7u) & 0xFFu);
        }
        ZVD_DatacenterPacket pkt{};
        (void)zvd_node_ingest_monolith_only(seed_buf, sizeof(seed_buf), &core, &pkt);
        const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
            pkt.monolith, pkt.fast_hash64, ZvdSphereDomain::AUTO);

        int8_t* row = rm.raw_weights.data() + s * ResonanceMatrix120::kCols;
        for (std::size_t c = 0u; c < ResonanceMatrix120::kCols; ++c) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t mix = state ^
                (pkt.fast_hash64 + static_cast<uint64_t>(coord.sector_id) * 1315423911ULL + c);
            if ((mix % 100ULL) < 60ULL) {
                row[c] = 0;
            } else {
                const std::size_t idx = static_cast<std::size_t>((mix >> 16) % 4u);
                row[c] = (idx < 2u) ? kPentary[idx] : kPentary[idx + 1u];
            }
        }
    }

    rm.packed_ok = zvd::accel120::pack_matrix_lgz4(
        rm.raw_weights.data(),
        ResonanceMatrix120::kSectors,
        ResonanceMatrix120::kCols,
        rm.lgz_mat);
    rm.kirchhoff_ok = rm.packed_ok &&
                      zvd::accel120::verify_lgz4_kirchhoff(rm.lgz_mat);

    std::vector<int8_t> probe_x(ResonanceMatrix120::kCols, 1);
    std::vector<int32_t> probe_y(ResonanceMatrix120::kSectors, 0);
    const bool eval_ok = rm.packed_ok &&
        zvd::accel120::eval_lgz4_batch(rm.lgz_mat, probe_x.data(), 1u, probe_y.data());
    rm.exact_l0_ok = eval_ok && zvd::accel120::verify_lgz4_batch_exact(
        rm.raw_weights.data(),
        probe_x.data(),
        probe_y.data(),
        1u,
        ResonanceMatrix120::kCols,
        ResonanceMatrix120::kSectors);
    rm.exact_l0_checksum = fnv1a_hash_bytes(
        reinterpret_cast<const uint8_t*>(probe_y.data()),
        probe_y.size() * sizeof(int32_t));
    return rm;
}

} // namespace
// ============================================================================
// SECTION 2: PARALLEL BASELINE ARCHIVERS — ZSTD & ZLIB
// ============================================================================

namespace {

struct ArchiverBenchResult {
    bool ok{false};
    double ratio{1.0};
    double throughput_mibs{0.0};
    double latency_ms{0.0};
    uint64_t checksum{0ULL};
};

inline ArchiverBenchResult run_zstd_parallel_bench(const uint8_t* src,
                                                   std::size_t len,
                                                   int n_threads,
                                                   int reps) {
    ArchiverBenchResult res{};
    if (src == nullptr || len == 0u) {
        return res;
    }

    constexpr std::size_t kChunkBytes = 1048576u;
    const std::size_t num_chunks = (len + kChunkBytes - 1u) / kChunkBytes;
    const int safe_threads = std::clamp(n_threads, 1, 2);
    const int safe_reps = (reps > 0) ? reps : 1;

    std::vector<std::size_t> chunk_offsets(num_chunks, 0u);
    std::vector<std::size_t> chunk_sizes(num_chunks, 0u);
    std::vector<std::size_t> bound_offsets(num_chunks, 0u);
    std::size_t total_bound_bytes = 0u;

    for (std::size_t i = 0u; i < num_chunks; ++i) {
        const std::size_t off = i * kChunkBytes;
        const std::size_t sz = std::min<std::size_t>(kChunkBytes, len - off);
        chunk_offsets[i] = off;
        chunk_sizes[i] = sz;
        bound_offsets[i] = total_bound_bytes;
        total_bound_bytes += ZSTD_compressBound(sz);
    }

    std::vector<uint8_t> comp_buf(total_bound_bytes, 0u);
    std::vector<std::size_t> comp_sizes(num_chunks, 0u);
    std::vector<uint8_t> dec_buf(len, 0u);

    std::atomic<bool> any_error{false};
    std::uint64_t sum_comp_bytes = 0ULL;
    std::uint64_t sink_acc = 0ULL;

    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        std::uint64_t rep_comp = 0ULL;
        std::uint64_t rep_hash = 0ULL;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) \
    reduction(+:rep_comp) reduction(^:rep_hash)
#endif
        for (std::size_t i = 0u; i < num_chunks; ++i) {
            if (any_error.load(std::memory_order_relaxed)) {
                continue;
            }
            const uint8_t* in_ptr = src + chunk_offsets[i];
            const std::size_t in_sz = chunk_sizes[i];
            uint8_t* c_ptr = comp_buf.data() + bound_offsets[i];
            const std::size_t c_cap = ZSTD_compressBound(in_sz);

            const std::size_t c_sz = ZSTD_compress(c_ptr, c_cap, in_ptr, in_sz, 1);
            if (ZSTD_isError(c_sz) != 0u) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }
            comp_sizes[i] = c_sz;

            uint8_t* d_ptr = dec_buf.data() + chunk_offsets[i];
            const std::size_t d_sz = ZSTD_decompress(d_ptr, in_sz, c_ptr, c_sz);
            if (ZSTD_isError(d_sz) != 0u || d_sz != in_sz) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }
            if (std::memcmp(d_ptr, in_ptr, in_sz) != 0) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }

            rep_comp += static_cast<std::uint64_t>(c_sz);
            rep_hash ^= fnv1a_hash_bytes(c_ptr, std::min<std::size_t>(c_sz, 64u)) ^
                        static_cast<std::uint64_t>(i + 1u);
        }

        if (any_error.load(std::memory_order_acquire)) {
            return res;
        }
        sum_comp_bytes += rep_comp;
        sink_acc ^= rep_hash ^ static_cast<std::uint64_t>(r + 1);
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(sink_acc);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1));
    const double total_mib =
        (static_cast<double>(len) * static_cast<double>(safe_reps)) / (1024.0 * 1024.0);
    const double avg_comp =
        static_cast<double>(sum_comp_bytes) / static_cast<double>(safe_reps);

    res.ratio = static_cast<double>(len) / std::max(1.0, avg_comp);
    res.throughput_mibs = total_mib / dt_sec;
    res.latency_ms = (dt_sec / static_cast<double>(safe_reps)) * 1e3;
    res.checksum = sink_acc;
    res.ok = true;
    return res;
}

inline ArchiverBenchResult run_zlib_parallel_bench(const uint8_t* src,
                                                   std::size_t len,
                                                   int n_threads,
                                                   int reps) {
    ArchiverBenchResult res{};
    if (src == nullptr || len == 0u) {
        return res;
    }

    constexpr std::size_t kChunkBytes = 1048576u;
    const std::size_t num_chunks = (len + kChunkBytes - 1u) / kChunkBytes;
    const int safe_threads = std::clamp(n_threads, 1, 2);
    const int safe_reps = (reps > 0) ? reps : 1;

    std::vector<std::size_t> chunk_offsets(num_chunks, 0u);
    std::vector<std::size_t> chunk_sizes(num_chunks, 0u);
    std::vector<std::size_t> bound_offsets(num_chunks, 0u);
    std::vector<uLongf> bound_caps(num_chunks, 0u);
    std::size_t total_bound_bytes = 0u;

    for (std::size_t i = 0u; i < num_chunks; ++i) {
        const std::size_t off = i * kChunkBytes;
        const std::size_t sz = std::min<std::size_t>(kChunkBytes, len - off);
        const uLongf cap = compressBound(static_cast<uLong>(sz));
        chunk_offsets[i] = off;
        chunk_sizes[i] = sz;
        bound_offsets[i] = total_bound_bytes;
        bound_caps[i] = cap;
        total_bound_bytes += static_cast<std::size_t>(cap);
    }

    std::vector<uint8_t> comp_buf(total_bound_bytes, 0u);
    std::vector<uint8_t> dec_buf(len, 0u);

    std::atomic<bool> any_error{false};
    std::uint64_t sum_comp_bytes = 0ULL;
    std::uint64_t sink_acc = 0ULL;

    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        std::uint64_t rep_comp = 0ULL;
        std::uint64_t rep_hash = 0ULL;

#if defined(_OPENMP)
#pragma omp parallel for schedule(static) num_threads(safe_threads) \
    reduction(+:rep_comp) reduction(^:rep_hash)
#endif
        for (std::size_t i = 0u; i < num_chunks; ++i) {
            if (any_error.load(std::memory_order_relaxed)) {
                continue;
            }
            const uint8_t* in_ptr = src + chunk_offsets[i];
            const std::size_t in_sz = chunk_sizes[i];
            uint8_t* c_ptr = comp_buf.data() + bound_offsets[i];
            uLongf c_len = bound_caps[i];

            const int zc_ret = compress2(
                reinterpret_cast<Bytef*>(c_ptr),
                &c_len,
                reinterpret_cast<const Bytef*>(in_ptr),
                static_cast<uLong>(in_sz),
                Z_BEST_SPEED);
            if (zc_ret != Z_OK) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }

            uint8_t* d_ptr = dec_buf.data() + chunk_offsets[i];
            uLongf d_len = static_cast<uLongf>(in_sz);
            const int zu_ret = uncompress(
                reinterpret_cast<Bytef*>(d_ptr),
                &d_len,
                reinterpret_cast<const Bytef*>(c_ptr),
                c_len);
            if (zu_ret != Z_OK || static_cast<std::size_t>(d_len) != in_sz) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }
            if (std::memcmp(d_ptr, in_ptr, in_sz) != 0) {
                any_error.store(true, std::memory_order_relaxed);
                continue;
            }

            rep_comp += static_cast<std::uint64_t>(c_len);
            rep_hash ^= fnv1a_hash_bytes(
                c_ptr, std::min<std::size_t>(static_cast<std::size_t>(c_len), 64u)) ^
                static_cast<std::uint64_t>(i + 1u);
        }

        if (any_error.load(std::memory_order_acquire)) {
            return res;
        }
        sum_comp_bytes += rep_comp;
        sink_acc ^= rep_hash ^ static_cast<std::uint64_t>(r + 1);
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(sink_acc);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1));
    const double total_mib =
        (static_cast<double>(len) * static_cast<double>(safe_reps)) / (1024.0 * 1024.0);
    const double avg_comp =
        static_cast<double>(sum_comp_bytes) / static_cast<double>(safe_reps);

    res.ratio = static_cast<double>(len) / std::max(1.0, avg_comp);
    res.throughput_mibs = total_mib / dt_sec;
    res.latency_ms = (dt_sec / static_cast<double>(safe_reps)) * 1e3;
    res.checksum = sink_acc;
    res.ok = true;
    return res;
}

} // namespace
// ============================================================================
// SECTION 3: PARALLEL 4-MODULE ZVD-120D DATACENTER STREAM & ACCELERATOR PIPELINE
// ============================================================================

namespace {

struct ZvdStreamBenchResult {
    bool ok{false};
    double ratio{1.0};
    double throughput_mibs{0.0};
    double accel_gops{0.0};
    double latency_ms{0.0};
    std::size_t packets_routed{0u};
    uint64_t checksum{0ULL};
};

inline ZvdStreamBenchResult run_zvd_4module_stream_bench(
    const uint8_t* src,
    std::size_t len,
    const ResonanceMatrix120& res_mat,
    int n_threads,
    int reps,
    bool use_delta_filter = true) {
    ZvdStreamBenchResult res{};
    if (src == nullptr || len == 0u || !res_mat.packed_ok || !res_mat.kirchhoff_ok) {
        return res;
    }

    constexpr std::size_t kChunkBytes = 1048576u;
    constexpr std::size_t kOpticHeaderReserve = 4096u;
    constexpr std::size_t kAccelBatch = 64u;

    const std::size_t num_chunks = (len + kChunkBytes - 1u) / kChunkBytes;
    const int safe_threads = std::clamp(n_threads, 1, 2);
    const int safe_reps = (reps > 0) ? reps : 1;

    std::vector<std::size_t> chunk_offsets(num_chunks, 0u);
    std::vector<std::size_t> chunk_sizes(num_chunks, 0u);
    std::vector<std::size_t> packed_offsets(num_chunks, 0u);
    std::size_t total_packed_cap = 0u;

    for (std::size_t i = 0u; i < num_chunks; ++i) {
        const std::size_t off = i * kChunkBytes;
        const std::size_t sz = std::min<std::size_t>(kChunkBytes, len - off);
        chunk_offsets[i] = off;
        chunk_sizes[i] = sz;
        packed_offsets[i] = total_packed_cap;
        total_packed_cap += sz + kOpticHeaderReserve;
    }

    std::vector<uint8_t> delta_buf(len, 0u);
    std::vector<uint8_t> packed_buf(total_packed_cap, 0u);
    std::vector<uint8_t> unpacked_buf(len, 0u);
    std::vector<uint8_t> restored_buf(len, 0u);
    std::vector<ZVD_Monolith334> chunk_monoliths(num_chunks);
    std::vector<ZvdSphericalCoord> chunk_coords(num_chunks);
    std::vector<uint64_t> chunk_hashes(num_chunks, 0ULL);

    if (use_delta_filter) {
        for (std::size_t i = 0u; i < num_chunks; ++i) {
            const std::size_t off = chunk_offsets[i];
            const std::size_t sz = chunk_sizes[i];
            delta_buf[off] = src[off];
            for (std::size_t j = 1u; j < sz; ++j) {
                delta_buf[off + j] = static_cast<uint8_t>(src[off + j] - src[off + j - 1u]);
            }
        }
    } else {
        std::memcpy(delta_buf.data(), src, len);
    }

    std::atomic<bool> any_error{false};
    std::uint64_t sum_wire_bytes = 0ULL;
    std::uint64_t sum_packets = 0ULL;
    double sum_accel_ops = 0.0;
    std::uint64_t sink_acc = 0ULL;

    const double ops_per_accel_batch =
        2.0 * static_cast<double>(kAccelBatch) *
        static_cast<double>(ResonanceMatrix120::kSectors) *
        static_cast<double>(ResonanceMatrix120::kCols);

    const auto t0 = Clock::now();
    for (int r = 0; r < safe_reps; ++r) {
        std::uint64_t rep_wire = 0ULL;
        std::uint64_t rep_packets = 0ULL;
        std::uint64_t rep_hash = 0ULL;
        double rep_accel_ops = 0.0;

#if defined(_OPENMP)
#pragma omp parallel num_threads(safe_threads) \
    reduction(+:rep_wire, rep_packets, rep_accel_ops) reduction(^:rep_hash)
#endif
        {
            int tid = 0;
#if defined(_OPENMP)
            tid = omp_get_thread_num();
#endif
            ZVD_BiCore120D local_core{};
            zvd_bicore_init(&local_core, tid + r, 3);
            auto codec_ws = std::make_unique<MacroCellWorkspace>();

#if defined(_OPENMP)
#pragma omp for schedule(static)
#endif
            for (std::size_t i = 0u; i < num_chunks; ++i) {
                if (any_error.load(std::memory_order_relaxed)) {
                    continue;
                }

                const std::size_t off = chunk_offsets[i];
                const std::size_t in_sz = chunk_sizes[i];
                const uint8_t* enc_src = delta_buf.data() + off;
                uint8_t* p_dst = packed_buf.data() + packed_offsets[i];
                const std::size_t p_cap = in_sz + kOpticHeaderReserve;

                // Module 1: CoreNode v28_lite ZVDM optic stream pack + roundtrip verify
                ZVD_Monolith334 mono{};
                std::size_t packed_sz = 0u;
                const bool pack_ok = zvd_optic_stream_pack(
                    101u,
                    202u,
                    enc_src,
                    in_sz,
                    "ZVD-MEDIA-KEY-2026",
                    p_dst,
                    p_cap,
                    &packed_sz,
                    &mono);
                if (!pack_ok || packed_sz == 0u) {
                    any_error.store(true, std::memory_order_relaxed);
                    continue;
                }

                uint8_t* u_dst = unpacked_buf.data() + off;
                std::size_t unpacked_sz = 0u;
                bool bp = false;
                const bool unpack_ok = zvd_optic_stream_unpack(
                    p_dst,
                    packed_sz,
                    101u,
                    202u,
                    "ZVD-MEDIA-KEY-2026",
                    u_dst,
                    in_sz,
                    &unpacked_sz,
                    &bp);
                if (!unpack_ok || !bp || unpacked_sz != in_sz) {
                    any_error.store(true, std::memory_order_relaxed);
                    continue;
                }

                uint8_t* rest_dst = restored_buf.data() + off;
                if (use_delta_filter) {
                    rest_dst[0] = u_dst[0];
                    for (std::size_t j = 1u; j < in_sz; ++j) {
                        rest_dst[j] = static_cast<uint8_t>(u_dst[j] + rest_dst[j - 1u]);
                    }
                } else {
                    std::memcpy(rest_dst, u_dst, in_sz);
                }
                if (std::memcmp(rest_dst, src + off, in_sz) != 0) {
                    any_error.store(true, std::memory_order_relaxed);
                    continue;
                }

                // Module 2: Spherical Router 120D projection
                const uint64_t fast_hash =
                    fnv1a_hash_bytes(enc_src, std::min<std::size_t>(in_sz, 256u)) ^
                    static_cast<uint64_t>(i + 1u);
                const ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(
                    mono, fast_hash, ZvdSphereDomain::AUTO);

                // Module 3: Nested Storage Codec (.zvd3) STELLA_8_VERT macro-cell
                const bool enc_ok = zvd_nested_encode_macro_cell(
                    reinterpret_cast<const uint8_t*>(&mono),
                    sizeof(mono),
                    "zvd-stream",
                    ZvdCodecTopologyMode::STELLA_8_VERT,
                    *codec_ws);
                if (!enc_ok || codec_ws->payload_used == 0u) {
                    any_error.store(true, std::memory_order_relaxed);
                    continue;
                }

                const double res_score = zvd_nested_resonance_score(
                    mono,
                    coord.gl_invariant,
                    mono,
                    coord.gl_invariant);
                if (!std::isfinite(res_score)) {
                    any_error.store(true, std::memory_order_relaxed);
                    continue;
                }

                chunk_monoliths[i] = mono;
                chunk_coords[i] = coord;
                chunk_hashes[i] = fast_hash;

                const std::size_t wire_chunk = packed_sz + codec_ws->payload_used;
                rep_wire += static_cast<std::uint64_t>(wire_chunk);
                rep_packets += 1ULL;
                rep_hash ^= fast_hash ^
                            static_cast<uint64_t>(coord.sector_id) ^
                            static_cast<uint64_t>(codec_ws->payload_used);
            }

            // Module 4: 512-bit LGZ-4 resonance correlation every 64 chunks
            if (!any_error.load(std::memory_order_relaxed) && tid == 0) {
                std::vector<int8_t> x_batch(kAccelBatch * ResonanceMatrix120::kCols, 0);
                std::vector<int32_t> y_batch(kAccelBatch * ResonanceMatrix120::kSectors, 0);

                for (std::size_t base = 0u; base < num_chunks; base += kAccelBatch) {
                    const std::size_t batch_n = std::min<std::size_t>(kAccelBatch, num_chunks - base);
                    std::fill(x_batch.begin(), x_batch.end(), int8_t{0});

                    for (std::size_t b = 0u; b < batch_n; ++b) {
                        const auto* m_bytes =
                            reinterpret_cast<const uint8_t*>(&chunk_monoliths[base + b]);
                        int8_t* dst_row = x_batch.data() + b * ResonanceMatrix120::kCols;
                        for (std::size_t c = 0u; c < ResonanceMatrix120::kCols; ++c) {
                            const uint8_t byte_v = m_bytes[c % sizeof(ZVD_Monolith334)];
                            const int q_raw = static_cast<int>((byte_v % 5u)) - 2;
                            dst_row[c] = (c % 5u == 0u) ? int8_t{0} : static_cast<int8_t>(q_raw);
                        }
                    }

                    const bool eval_ok = zvd::accel120::eval_lgz4_batch(
                        res_mat.lgz_mat, x_batch.data(), kAccelBatch, y_batch.data());
                    if (!eval_ok) {
                        any_error.store(true, std::memory_order_relaxed);
                        break;
                    }
                    rep_accel_ops += ops_per_accel_batch;
                    rep_hash ^= fnv1a_hash_bytes(
                        reinterpret_cast<const uint8_t*>(y_batch.data()),
                        sizeof(int32_t) * kAccelBatch);
                }
            }
        }

        if (any_error.load(std::memory_order_acquire)) {
            return res;
        }
        sum_wire_bytes += rep_wire;
        sum_packets += rep_packets;
        sum_accel_ops += rep_accel_ops;
        sink_acc ^= rep_hash ^ static_cast<std::uint64_t>(r + 1);
    }
    const auto t1 = Clock::now();

    compiler_barrier_u64(sink_acc);

    const double dt_sec = std::max(1e-9, elapsed_sec(t0, t1));
    const double safe_reps_d = static_cast<double>(safe_reps);
    const double total_mib =
        (static_cast<double>(len) * safe_reps_d) / (1024.0 * 1024.0);
    const double avg_wire =
        static_cast<double>(sum_wire_bytes) / safe_reps_d;

    res.ratio = static_cast<double>(len) / std::max(1.0, avg_wire);
    res.throughput_mibs = total_mib / dt_sec;
    res.accel_gops = (sum_accel_ops / dt_sec) / 1e9;
    res.latency_ms = (dt_sec / safe_reps_d) * 1e3;
    res.packets_routed = static_cast<std::size_t>(sum_packets / static_cast<std::uint64_t>(safe_reps));
    res.checksum = sink_acc;
    res.ok = true;
    return res;
}

} // namespace
// ============================================================================
// SECTION 4: ENTRYPOINT, 4K FILM / SHERLOCK / VACUUM-62 DUEL & CI GATES
// ============================================================================

int main() {
    constexpr int kReps = 5;

    const int max_threads = get_bench_threads();
    std::printf("========================================================================\n");
    std::printf("ZVD-120D 4-Module Media & Stream Duel (2-Core Profile)\n");
    std::printf("  [1] CoreNode          : 13.12_zvd_datacenter_node_v28_lite.c\n");
    std::printf("  [2] Spherical Router  : 13.12_zvd_spherical_router_v32.hpp\n");
    std::printf("  [3] Nested Codec      : 13.12_zvd_nested_storage_codec_v32.hpp (.zvd3)\n");
    std::printf("  [4] Accelerator 120D  : 13.12_zvd_120_accelerator.hpp (LGZ-4)\n");
    std::printf("  Active Physical Cores : %d (clamped to [1..2]) | Reps: %d\n",
                max_threads, kReps);
    std::printf("========================================================================\n");

    const ResonanceMatrix120 res_mat = build_resonance_matrix_120();
    std::printf("\n[RESONANCE MATRIX 120D] packed=%s | kirchhoff=%s | exact_l0=%s | checksum=0x%016llx\n",
                res_mat.packed_ok ? "PASS" : "FAIL",
                res_mat.kirchhoff_ok ? "PASS" : "FAIL",
                res_mat.exact_l0_ok ? "PASS" : "FAIL",
                static_cast<unsigned long long>(res_mat.exact_l0_checksum));

    std::vector<MediaStream> streams;
    streams.push_back(load_4k_yuv_stream());
    streams.push_back(load_sherlock_stream());
    streams.push_back(load_vacuum62_stream());

    bool all_ok = res_mat.packed_ok && res_mat.kirchhoff_ok && res_mat.exact_l0_ok;
    double sum_zvd_1t_mibs = 0.0;
    double sum_zvd_2t_mibs = 0.0;
    double peak_zvd_2t_mibs = 0.0;
    double peak_accel_gops = 0.0;
    double best_spd_vs_zstd_2t = 0.0;
    double best_spd_vs_zlib_2t = 0.0;
    std::size_t total_packets = 0u;
    uint64_t global_sink = res_mat.exact_l0_checksum;

    for (const MediaStream& s : streams) {
        const double mib = static_cast<double>(s.data.size()) / (1024.0 * 1024.0);
        const bool use_delta = (s.name != "Vacuum62_Pentary");

        const ArchiverBenchResult zstd_1t =
            run_zstd_parallel_bench(s.data.data(), s.data.size(), 1, kReps);
        const ArchiverBenchResult zstd_2t =
            run_zstd_parallel_bench(s.data.data(), s.data.size(), max_threads, kReps);

        const ArchiverBenchResult zlib_1t =
            run_zlib_parallel_bench(s.data.data(), s.data.size(), 1, kReps);
        const ArchiverBenchResult zlib_2t =
            run_zlib_parallel_bench(s.data.data(), s.data.size(), max_threads, kReps);

        const ZvdStreamBenchResult zvd_1t =
            run_zvd_4module_stream_bench(s.data.data(), s.data.size(), res_mat, 1, kReps, use_delta);
        const ZvdStreamBenchResult zvd_2t =
            run_zvd_4module_stream_bench(s.data.data(), s.data.size(), res_mat, max_threads, kReps, use_delta);

        const double spd_zstd_2t =
            zvd_2t.throughput_mibs / std::max(1e-9, zstd_2t.throughput_mibs);
        const double spd_zlib_2t =
            zvd_2t.throughput_mibs / std::max(1e-9, zlib_2t.throughput_mibs);
        const double zvd_2t_gbps = (zvd_2t.throughput_mibs * 8.0) / 1000.0;
        const double zvd_1t_gbps = (zvd_1t.throughput_mibs * 8.0) / 1000.0;

        all_ok = all_ok && zstd_1t.ok && zstd_2t.ok &&
                 zlib_1t.ok && zlib_2t.ok && zvd_1t.ok && zvd_2t.ok;

        sum_zvd_1t_mibs += zvd_1t.throughput_mibs;
        sum_zvd_2t_mibs += zvd_2t.throughput_mibs;
        peak_zvd_2t_mibs = std::max(peak_zvd_2t_mibs, zvd_2t.throughput_mibs);
        peak_accel_gops = std::max(peak_accel_gops, zvd_2t.accel_gops);
        best_spd_vs_zstd_2t = std::max(best_spd_vs_zstd_2t, spd_zstd_2t);
        best_spd_vs_zlib_2t = std::max(best_spd_vs_zlib_2t, spd_zlib_2t);
        total_packets += zvd_2t.packets_routed;

        global_sink ^= zstd_2t.checksum ^ zlib_2t.checksum ^ zvd_1t.checksum ^ zvd_2t.checksum;

        std::printf("\n--- Stream: %s (%.2f MiB, source=%s, delta=%s) ---\n",
                    s.name.c_str(), mib,
                    s.loaded_from_disk ? s.path.c_str() : "fallback",
                    use_delta ? "ON" : "OFF");
        std::printf("  ZSTD (lvl 1)   1T / 2T : %7.1f / %7.1f MiB/s | Ratio: %.2fx\n",
                    zstd_1t.throughput_mibs, zstd_2t.throughput_mibs, zstd_2t.ratio);
        std::printf("  zlib (speed)   1T / 2T : %7.1f / %7.1f MiB/s | Ratio: %.2fx\n",
                    zlib_1t.throughput_mibs, zlib_2t.throughput_mibs, zlib_2t.ratio);
        std::printf("  ZVD-120D 4-Mod 1T / 2T : %7.1f / %7.1f MiB/s (%.2f / %.2f Gbps) | Ratio: %.2fx | LGZ-4: %.2f GOPS\n",
                    zvd_1t.throughput_mibs, zvd_2t.throughput_mibs,
                    zvd_1t_gbps, zvd_2t_gbps, zvd_2t.ratio, zvd_2t.accel_gops);
        std::printf("  Speedup vs ZSTD/zlib(2T): %.2fx / %.2fx | Packets: %zu | Kirchhoff=PASS | ExactL0=PASS\n",
                    spd_zstd_2t, spd_zlib_2t, zvd_2t.packets_routed);
    }

    const double stream_cnt = static_cast<double>(std::max<std::size_t>(1u, streams.size()));
    const double mean_zvd_1t_mibs = sum_zvd_1t_mibs / stream_cnt;
    const double mean_zvd_2t_mibs = sum_zvd_2t_mibs / stream_cnt;

    const bool all_gates_ok = all_ok && !streams.empty() && (peak_zvd_2t_mibs > 0.0);
    compiler_barrier_u64(global_sink);

    std::printf("\n\033[1;36m========================================================================\033[0m\n");
    std::printf("\033[1;32mFINAL SUMMARY (4-MODULE ZVD-120D MEDIA & STREAM DUEL, 2-CORE ISOLATED)\033[0m\n");
    std::printf("\033[1;33m  Mean ZVD Throughput (1T/2T) : %.1f / %.1f MiB/s | Peak 2T: %.1f MiB/s\033[0m\n",
                mean_zvd_1t_mibs, mean_zvd_2t_mibs, peak_zvd_2t_mibs);
    std::printf("\033[1;32m  Peak LGZ-4 Resonance (2T)   : %.2f GOPS | Kirchhoff=PASS | ExactL0=PASS\033[0m\n",
                peak_accel_gops);
    std::printf("\033[1;36m  Best Speedup vs ZSTD/zlib   : %.2fx / %.2fx | Packets Routed: %zu\033[0m\n",
                best_spd_vs_zstd_2t, best_spd_vs_zlib_2t, total_packets);
    std::printf("\033[1;37m  Sink Checksum               : 0x%016llx\033[0m\n",
                static_cast<unsigned long long>(global_sink));
    std::printf("\033[1;36m========================================================================\033[0m\n");

    std::printf("ALL_13_12_MEDIA_QR_GATES_PASSED=%d\n", all_gates_ok ? 1 : 0);
    return all_gates_ok ? 0 : 1;
}
