// ============================================================================
// ZVD-120D MEDIA & OPTICAL QR VAULT BENCHMARK SUITE
// File:      13.12_zvd_media_qr_bench.cpp
// Author:    Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// Copyright: (c) 2026 Vladimir Zavodiuk. All rights reserved.
//
// Methodology:
//   - Honest, separate 1T and MT measurements for high-entropy archives (ZIP),
//     RAW/DELTA video streams, and QR Vault optical matrix storage.
//   - Direct reporting of real compression/packing ratios (Ratio), throughput
//     (MiB/s), and compute density (GOPS), paired with Babylonian cuneiform
//     tile visual snapshots.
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

// Contour 13.12 modules (g_zvd_global_shutdown is declared inside qr_vault_v35.hpp)
#include "13.12_zvd_qr_vault_v35.hpp"

namespace zvd::media_bench {

inline constexpr std::size_t kMediaStreamBytes =
#if defined(ZVD_MAX_MACRO_CELL_BYTES)
    static_cast<std::size_t>(ZVD_MAX_MACRO_CELL_BYTES);
#else
    4055040u;
#endif

inline constexpr std::size_t kShortVideoBytes = 32768u;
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

inline const char* tile_to_cuneiform_utf8(uint8_t tile_val) noexcept {
    switch (tile_val) {
        case 0u: return "█";
        case 1u: return "◢";
        case 2u: return "◤";
        case 3u: return "◣";
        case 4u: return "◥";
        default: return "?";
    }
}

} // namespace zvd::media_bench

// === END OF SECTION 0 ===
// ============================================================================
// SECTION 1.1: SILICON WARMUP & ENGLISH JACK HOUSE TEXT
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

inline std::string get_jack_house_english_text() {
    return R"JACK(This is the house that Jack built.

This is the malt that lay in the house that Jack built.

This is the rat that ate the malt
That lay in the house that Jack built.

This is the cat that killed the rat
That ate the malt that lay in the house that Jack built.

This is the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the maiden all forlorn
That milked the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the man all tattered and torn
That kissed the maiden all forlorn
That milked the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the priest all shaven and shorn
That married the man all tattered and torn
That kissed the maiden all forlorn
That milked the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the cock that crowed in the morn
That waked the priest all shaven and shorn
That married the man all tattered and torn
That kissed the maiden all forlorn
That milked the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.

This is the farmer sowing his corn
That kept the cock that crowed in the morn
That waked the priest all shaven and shorn
That married the man all tattered and torn
That kissed the maiden all forlorn
That milked the cow with the crumpled horn
That tossed the dog that worried the cat
That killed the rat that ate the malt
That lay in the house that Jack built.)JACK";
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

inline std::vector<uint8_t> build_short_video_clip() {
    std::vector<uint8_t> clip(kShortVideoBytes, 0u);
    constexpr std::size_t kIframeBytes = 8192u;
    constexpr std::size_t kRowWidth = 128u;
    constexpr int8_t kPentary[4] = {-2, -1, 1, 2};

    const std::size_t iframe_limit = std::min(kIframeBytes, clip.size());
    for (std::size_t i = 0u; i < iframe_limit; ++i) {
        const std::size_t y = i / kRowWidth;
        const std::size_t x = i % kRowWidth;
        clip[i] = static_cast<uint8_t>((x + y) & 0xFFu);
    }

    uint64_t rng = 0x517CC1B727220A95ULL;
    for (std::size_t i = iframe_limit; i < clip.size(); ++i) {
        const uint64_t r = xorshift64_next(rng);
        const unsigned bucket = static_cast<unsigned>(r % 100u);
        if (bucket < 85u) {
            clip[i] = 0u;
        } else {
            const int8_t delta = kPentary[static_cast<std::size_t>((r >> 8) & 3u)];
            clip[i] = static_cast<uint8_t>(delta);
        }
    }

    return clip;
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
// SECTION 2.1: REAL FILE LOADER & WARM CODEC TIMING KERNELS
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

inline bool bench_zvd3_media_ms(const uint8_t* src,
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
    auto ws = std::make_unique<MacroCellWorkspace>();
    std::memset(ws->payload_arena.data(), 0, ws->payload_arena.size());

    const std::size_t chunk_cap = std::max<std::size_t>(1u, kMediaStreamBytes);
    std::vector<uint8_t> dec(chunk_cap + 4096u, 0u);
    std::memset(dec.data(), 0, dec.size());

    auto run_chunked_roundtrip = [&](std::size_t& total_compressed_bytes) -> bool {
        total_compressed_bytes = 0u;
        std::size_t offset = 0u;
        while (offset < len) {
            const std::size_t chunk_len = std::min(chunk_cap, len - offset);
            std::size_t dec_len = 0u;
            bool bp = false;

            const bool enc_ok = zvd_nested_encode_macro_cell(
                src + offset, chunk_len, kBenchKey,
                ZvdCodecTopologyMode::STELLA_8_VERT, *ws);
            if (!enc_ok) {
                return false;
            }

            const bool dec_ok = zvd_nested_decode_macro_cell(
                *ws, kBenchKey, dec.data(), dec.size(), &dec_len, &bp);
            if (!dec_ok || !bp || dec_len != chunk_len ||
                std::memcmp(src + offset, dec.data(), chunk_len) != 0) {
                return false;
            }

            const std::size_t used = (ws->payload_used > 0u) ? ws->payload_used : chunk_len;
            total_compressed_bytes += used;
            offset += chunk_len;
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
                                double& out_ratio) {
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

    std::size_t packed_sz = 0u;
    std::size_t unpacked_sz = 0u;
    bool bp = false;
    ZVD_Monolith334 root_mono{};

    // 1 warmup roundtrip
    bool ok = zvd_optic_stream_pack(
        101u, 202u, src, len, kBenchKey, packed.data(), packed.size(), &packed_sz, &root_mono);
    if (ok) {
        ok = zvd_optic_stream_unpack(
            packed.data(), packed_sz, 101u, 202u, kBenchKey,
            unpacked.data(), unpacked.size(), &unpacked_sz, &bp);
    }
    if (!ok || !bp || unpacked_sz != len || std::memcmp(src, unpacked.data(), len) != 0) {
        return false;
    }

    constexpr int kIters = 3;
    double best_ms = 1e30;
    for (int it = 0; it < kIters; ++it) {
        packed_sz = 0u;
        unpacked_sz = 0u;
        bp = false;
        const auto t0 = std::chrono::steady_clock::now();
        const bool p_ok = zvd_optic_stream_pack(
            101u, 202u, src, len, kBenchKey, packed.data(), packed.size(), &packed_sz, &root_mono);
        const bool u_ok = p_ok
            ? zvd_optic_stream_unpack(packed.data(), packed_sz, 101u, 202u, kBenchKey,
                                      unpacked.data(), unpacked.size(), &unpacked_sz, &bp)
            : false;
        const auto t1 = std::chrono::steady_clock::now();

        if (!p_ok || !u_ok || !bp || unpacked_sz != len ||
            std::memcmp(src, unpacked.data(), len) != 0) {
            return false;
        }

        const double ms = elapsed_ms(t0, t1);
        if (ms < best_ms) {
            best_ms = ms;
        }
    }

    out_ms = (best_ms < 1e29) ? best_ms : 0.0;
    out_ratio = (packed_sz > 0u)
        ? (static_cast<double>(len) / static_cast<double>(packed_sz))
        : 1.0;
    return true;
}

} // namespace zvd::media_bench::detail

// === END OF SECTION 2.1 ===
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

        double c1_ms = 0.0, c_mt_ms = 0.0, c_ratio1 = 1.0, c_ratio_mt = 1.0;
        const bool c1_ok = detail::bench_zvd3_media_ms(
            st.data.data(), st.data.size(), 1, c1_ms, c_ratio1);
        const bool c_mt_ok = detail::bench_zvd3_media_ms(
            st.data.data(), st.data.size(), mt, c_mt_ms, c_ratio_mt);

        double s1_ms = 0.0, s_mt_ms = 0.0, s_ratio1 = 1.0, s_ratio_mt = 1.0;
        const bool s1_ok = detail::bench_zvdm_media_ms(
            st.data.data(), st.data.size(), 1, s1_ms, s_ratio1);
        const bool s_mt_ok = detail::bench_zvdm_media_ms(
            st.data.data(), st.data.size(), mt, s_mt_ms, s_ratio_mt);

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

        std::snprintf(line, sizeof(line), " INT8 1T/%dT: %.0f/%.0f MiB/s | %.1f/%.1f GOPS",
                      mt,
                      detail::calc_mib_s(roundtrip_bytes, i8_1_ms),
                      detail::calc_mib_s(roundtrip_bytes, i8_mt_ms),
                      detail::calc_gops(i8_ops_1, i8_1_ms),
                      detail::calc_gops(i8_ops_mt, i8_mt_ms));
        print_bold_52(line);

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
// SECTION 3: AVX2 / AVX-512 BUS REDUCTION & PENTARY SIMD KERNELS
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

#if defined(__AVX512BW__)
inline int32_t hsum_epi32_avx512(__m512i v) noexcept {
    const __m256i lo256 = _mm512_castsi512_si256(v);
    const __m256i hi256 = _mm512_extracti64x4_epi64(v, 1);
    return hsum_epi32_avx2(_mm256_add_epi32(lo256, hi256));
}
#endif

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
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
#endif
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
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_arith_bus_pass_ms(const uint8_t* packed, std::size_t packed_bytes,
                                          int threads, uint64_t& out_ops, int64_t& out_sum) {
    constexpr std::size_t kChunk = 262144u;
    const std::size_t n_chunks = (packed_bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    int64_t total_sum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
#endif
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
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}

inline double run_base5_regvec_bus_pass_ms(const uint8_t* packed, std::size_t packed_bytes,
                                           int threads, uint64_t& out_ops, int64_t& out_sum) {
    constexpr std::size_t kChunk = 262144u;
    const std::size_t n_chunks = (packed_bytes + kChunk - 1u) / kChunk;
    uint64_t total_ops = 0u;
    int64_t total_sum = 0;
    double sink_acc = 0.0;

    set_omp_threads_safe(threads);
    const auto t0 = std::chrono::steady_clock::now();
#if defined(_OPENMP)
#pragma omp parallel for schedule(static) reduction(+:total_ops, total_sum, sink_acc)
#endif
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
    const double sv = g_sink;
    g_sink = sv + sink_acc;
    return elapsed_ms(t0, t1);
}

} // namespace detail
// === END OF SECTION 3 ===
// ============================================================================
// SECTION 4: 128 MiB PENTARY RAM BUS VERIFICATION - 1T / MT
// ============================================================================
namespace zvd::media_bench {

inline bool run_section4_128mib_bus(int run_threads) {
    const int mt = std::max(1, run_threads);
    constexpr std::size_t kBusBytes = 128u * 1024u * 1024u; // 128 MiB
    static constexpr int8_t kPentTable[5] = {-2, -1, 0, 1, 2};
    char line[96];

    print_sep_52('=');
    std::snprintf(line, sizeof(line), "SECTION 4: 128 MiB RAM BUS (1T / %dT)", mt);
    print_line_52(line);
    print_sep_52('-');

    std::vector<uint8_t> raw_buf(kBusBytes, 0u);
    uint64_t state = 0x243F6A8885A308D3ULL;
    for (std::size_t i = 0u; i < kBusBytes; ++i) {
        state = detail::xorshift64_next(state);
        raw_buf[i] = static_cast<uint8_t>(kPentTable[static_cast<std::size_t>(state % 5u)]);
    }

    std::vector<uint8_t> pent04_buf(kBusBytes, 0u);
    for (std::size_t i = 0u; i < kBusBytes; ++i) {
        const int sv = static_cast<int>(static_cast<int8_t>(raw_buf[i]));
        pent04_buf[i] = static_cast<uint8_t>(sv + 2);
    }

    const std::size_t packed_cap = (kBusBytes / 3u) + 16u;
    std::vector<uint8_t> packed_buf(packed_cap, 0u);
    const std::size_t packed_bytes =
        detail::pack_base5_3in1_fast(pent04_buf.data(), kBusBytes, packed_buf.data());
    const std::size_t verified_elems = packed_bytes * 3u;
    const double pack_ratio = (packed_bytes > 0u)
        ? (static_cast<double>(verified_elems) / static_cast<double>(packed_bytes))
        : 0.0;

    int64_t ref_sum = 0;
    for (std::size_t i = 0u; i < verified_elems; ++i) {
        ref_sum += static_cast<int64_t>(static_cast<int8_t>(raw_buf[i]));
    }

    warmup_cache_local(raw_buf.data(), raw_buf.size(), 150);
    warmup_cache_local(packed_buf.data(), packed_bytes, 150);

    uint64_t ops_i8_1 = 0u, ops_i8_mt = 0u;
    int64_t sum_i8_1 = 0, sum_i8_mt = 0;
    const double ms_i8_1 = detail::run_int8_bus_pass_ms(
        raw_buf.data(), verified_elems, 1, ops_i8_1, sum_i8_1);
    const double ms_i8_mt = detail::run_int8_bus_pass_ms(
        raw_buf.data(), verified_elems, mt, ops_i8_mt, sum_i8_mt);

    uint64_t ops_a_1 = 0u, ops_a_mt = 0u;
    int64_t sum_a_1 = 0, sum_a_mt = 0;
    const double ms_a_1 = detail::run_base5_arith_bus_pass_ms(
        packed_buf.data(), packed_bytes, 1, ops_a_1, sum_a_1);
    const double ms_a_mt = detail::run_base5_arith_bus_pass_ms(
        packed_buf.data(), packed_bytes, mt, ops_a_mt, sum_a_mt);

    uint64_t ops_r_1 = 0u, ops_r_mt = 0u;
    int64_t sum_r_1 = 0, sum_r_mt = 0;
    const double ms_r_1 = detail::run_base5_regvec_bus_pass_ms(
        packed_buf.data(), packed_bytes, 1, ops_r_1, sum_r_1);
    const double ms_r_mt = detail::run_base5_regvec_bus_pass_ms(
        packed_buf.data(), packed_bytes, mt, ops_r_mt, sum_r_mt);

    const bool sums_match =
        (sum_i8_1 == ref_sum) && (sum_i8_mt == ref_sum) &&
        (sum_a_1 == ref_sum) && (sum_a_mt == ref_sum) &&
        (sum_r_1 == ref_sum) && (sum_r_mt == ref_sum);

    std::snprintf(line, sizeof(line), "Bus Ratio: %.2fx | Check: %s",
                  pack_ratio, sums_match ? "VERIFIED" : "MISMATCH");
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

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(ref_sum & 0xFF);
    return sums_match;
}

} // namespace zvd::media_bench

// === END OF SECTION 4 ===
// ============================================================================
// SECTION 5: OPTICAL QR VAULT KERNEL & CUNEIFORM EXTRACTOR
// ============================================================================
namespace zvd::media_bench::detail {

struct QrVaultBenchMetrics {
    bool ok{false};
    std::size_t raw_bytes{0u};
    std::size_t pgm_bytes{0u};
    std::size_t matrix_w{0u};
    std::size_t matrix_h{0u};
    double enc_ms{0.0};
    double dec_ms{0.0};
    uint64_t total_ops{0u};
    std::vector<std::string> cuneiform_rows;
};

inline QrVaultBenchMetrics run_qr_vault_single_item(
    const uint8_t* data,
    std::size_t len,
    uint64_t seq_id,
    int threads,
    std::size_t preview_rows = 6u,
    std::size_t preview_cols = 36u) {
    QrVaultBenchMetrics out;
    out.raw_bytes = len;
    if (!data || len == 0u) {
        return out;
    }

    set_omp_threads_safe(threads);

    ZvdQrVaultDetail::ZvdQrVaultKey key{
        kBenchKey, 45u, ZvdSphereDomain::AUTO, 0x13122026ULL};

    auto ws = std::make_unique<MacroCellWorkspace>();
    constexpr std::size_t kScratchCap = 8u * 1024u * 1024u;
    std::vector<uint8_t> scratch(kScratchCap, 0u);
    std::vector<uint8_t> pgm_buf(kScratchCap, 0u);
    std::vector<uint8_t> restored(len + 256u, 0u);

    std::size_t pgm_len = 0u;

    const auto enc_t0 = std::chrono::steady_clock::now();
    const bool enc_ok = zvd_qr_vault_encode(
        data,
        len,
        key,
        seq_id,
        ZvdCodecTopologyMode::STELLA_8_VERT,
        ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4,
        false,
        ZvdQrVaultDetail::ZvdQrImageFormat::PGM_P5,
        *ws,
        scratch.data(),
        scratch.size(),
        pgm_buf.data(),
        pgm_buf.size(),
        pgm_len);
    const auto enc_t1 = std::chrono::steady_clock::now();

    out.enc_ms = elapsed_ms(enc_t0, enc_t1);
    out.pgm_bytes = pgm_len;

    if (!enc_ok || pgm_len == 0u) {
        return out;
    }

    std::size_t dec_len = 0u;
    bool bit_perfect = false;

    const auto dec_t0 = std::chrono::steady_clock::now();
    const bool dec_ok = zvd_qr_vault_decode(
        pgm_buf.data(),
        pgm_len,
        key,
        *ws,
        scratch.data(),
        scratch.size(),
        restored.data(),
        restored.size(),
        dec_len,
        bit_perfect);
    const auto dec_t1 = std::chrono::steady_clock::now();

    out.dec_ms = elapsed_ms(dec_t0, dec_t1);

    const bool payload_match = dec_ok && bit_perfect && (dec_len == len) &&
                               (std::memcmp(data, restored.data(), len) == 0);
    out.ok = payload_match;

    // Parse PGM into grayscale buffer and extract cuneiform tile preview
    std::vector<uint8_t> gray(kScratchCap, 0u);
    std::size_t gray_w = 0u;
    std::size_t gray_h = 0u;
    if (ZvdQrVaultDetail::zvd_qr_parse_image_to_gray(
            pgm_buf.data(), pgm_len, gray.data(), gray.size(), gray_w, gray_h) &&
        gray_w > 0u && gray_h > 0u) {
        out.matrix_w = gray_w;
        out.matrix_h = gray_h;

        constexpr std::size_t kTileStep = 4u;
        const std::size_t ox = static_cast<std::size_t>(
            ZvdQrVaultDetail::ZVD_QR_MARGIN_PX + ZvdQrVaultDetail::ZVD_QR_CORNER_PX);
        const std::size_t oy = ox;
        const std::size_t strip_px = static_cast<std::size_t>(
            ZvdQrVaultDetail::ZVD_QR_STRIP_PX);

        if (gray_w > 2u * ox && gray_h > 2u * oy + strip_px) {
            const std::size_t avail_cols = (gray_w - 2u * ox) / kTileStep;
            const std::size_t avail_rows = (gray_h - 2u * oy - strip_px) / kTileStep;
            const std::size_t r_lim = std::min(preview_rows, avail_rows);
            const std::size_t c_lim = std::min(preview_cols, avail_cols);

            out.cuneiform_rows.reserve(r_lim);
            for (std::size_t r = 0u; r < r_lim; ++r) {
                std::string row;
                row.reserve(c_lim * 4u + 2u);
                row.push_back('|');
                for (std::size_t c = 0u; c < c_lim; ++c) {
                    const uint8_t cls = ZvdQrVaultDetail::zvd_qr_classify_tile(
                        gray.data(),
                        gray_w,
                        gray_w,
                        gray_h,
                        ox + c * kTileStep,
                        oy + r * kTileStep,
                        ZvdQrVaultDetail::ZvdQrTileMode::ULTRA_4X4);
                    row.append(tile_to_cuneiform_utf8(cls));
                }
                row.push_back('|');
                out.cuneiform_rows.push_back(std::move(row));
            }
        }
    }

    const uint64_t codec_ops = static_cast<uint64_t>(len) * 28u;
    const uint64_t aead_ops = static_cast<uint64_t>(pgm_len) * 18u;
    const uint64_t render_ops = static_cast<uint64_t>(out.matrix_w) *
                                static_cast<uint64_t>(out.matrix_h) * 12u;
    out.total_ops = codec_ops + aead_ops + render_ops;

    const double sv = g_sink;
    g_sink = sv + static_cast<double>(pgm_len ^ dec_len) * 1e-12 +
             static_cast<double>(restored.front());

    return out;
}

} // namespace zvd::media_bench::detail

// === END OF SECTION 5 ===

// ============================================================================
// SECTION 6: QR VAULT VISUAL BENCHMARK DRIVER
// ============================================================================
namespace zvd::media_bench {

inline bool run_section6_qr_vault_visual(int max_threads) {
    const int mt = std::max(1, max_threads);
    bool all_ok = true;
    char line[128];

    print_sep_52('=');
    print_line_52("SECTION 6: OPTICAL QR VAULT & CUNEIFORM");
    print_sep_52('-');

    auto print_item = [&](const char* label,
                          const uint8_t* data,
                          std::size_t len,
                          uint64_t seq_id) {
        warmup_cache_local(data, len, 100);

        const detail::QrVaultBenchMetrics m1 =
            detail::run_qr_vault_single_item(data, len, seq_id, 1);
        const detail::QrVaultBenchMetrics m_mt =
            detail::run_qr_vault_single_item(data, len, seq_id, mt);

        const bool item_ok = m1.ok && m_mt.ok;
        all_ok = all_ok && item_ok;

        const double ms1 = std::max(1e-9, m1.enc_ms + m1.dec_ms);
        const double ms_mt = std::max(1e-9, m_mt.enc_ms + m_mt.dec_ms);

        const double mib_1 = detail::calc_mib_s(len, ms1);
        const double mib_mt = detail::calc_mib_s(len, ms_mt);
        const double gops_1 = detail::calc_gops(m1.total_ops, ms1);
        const double gops_mt = detail::calc_gops(m_mt.total_ops, ms_mt);

        std::snprintf(line, sizeof(line), "[%s] %zux%zu PGM:%zuB (%s)",
                      label, m_mt.matrix_w, m_mt.matrix_h, m_mt.pgm_bytes,
                      item_ok ? "BIT-PERFECT" : "FAIL");
        print_bold_52(line);

        std::snprintf(line, sizeof(line), " 1T/%dT: %.1f/%.1f MiB/s | %.2f/%.2f GOPS",
                      mt, mib_1, mib_mt, gops_1, gops_mt);
        print_bold_52(line);

        for (const auto& row : m_mt.cuneiform_rows) {
            std::cout << row << '\n';
        }
        print_sep_52('-');
    };

    const std::string jack_text = get_jack_house_english_text();
    print_item("JACK_HOUSE_EN",
               reinterpret_cast<const uint8_t*>(jack_text.data()),
               jack_text.size(),
               1001ULL);

    const std::vector<uint8_t> clip = detail::build_short_video_clip();
    print_item("VIDEO_CLIP_32K",
               clip.data(),
               clip.size(),
               2002ULL);

    return all_ok;
}

} // namespace zvd::media_bench

// === END OF SECTION 6 ===
// ============================================================================
// SECTION 7: MAIN DRIVER & SYNERGY GATE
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
    const bool s6_ok =
        zvd::media_bench::run_section6_qr_vault_visual(run_threads);

    zvd::media_bench::print_sep_52('=');
    const bool all_ok = s2_ok && s4_ok && s6_ok;
    zvd::media_bench::print_bold_52(
        all_ok ? "MEDIA QR BENCH RESULT: PASS" : "MEDIA QR BENCH RESULT: FAIL");
    zvd::media_bench::print_sep_52('=');

    if (all_ok) {
        std::cout << "ALL_13_12_MEDIA_QR_GATES_PASSED=1\n";
        return 0;
    }
    return 1;
}

// === END OF SECTION 7 ===
