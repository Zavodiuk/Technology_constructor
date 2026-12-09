#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>

#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace {

constexpr std::size_t kTotalBytes = 16u * 1024u * 1024u;
constexpr std::size_t kBlockBytes = 4096u;
constexpr std::size_t kNumBlocks = kTotalBytes / kBlockBytes;

volatile uint64_t g_sink = 0ULL;

inline double now_sec() noexcept {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

inline uint64_t splitmix64(uint64_t &state) noexcept {
    state += 0x9E3779B97F4A7C15ULL;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

inline void tetra_split_scalar_block(const uint8_t *src, uint8_t *dst, std::size_t len) noexcept {
    const std::size_t q = len / 4u;
    uint8_t *p0 = dst;
    uint8_t *p1 = dst + q;
    uint8_t *p2 = dst + (2u * q);
    uint8_t *p3 = dst + (3u * q);
    for (std::size_t i = 0u; i < q; ++i) {
        p0[i] = src[4u * i + 0u];
        p1[i] = src[4u * i + 1u];
        p2[i] = src[4u * i + 2u];
        p3[i] = src[4u * i + 3u];
    }
}

#if defined(__AVX2__)
inline void tetra_split_avx2_block(const uint8_t *src, uint8_t *dst, std::size_t len) noexcept {
    const std::size_t q = len / 4u;
    uint8_t *p0 = dst;
    uint8_t *p1 = dst + q;
    uint8_t *p2 = dst + (2u * q);
    uint8_t *p3 = dst + (3u * q);

    const __m256i shuf = _mm256_setr_epi8(
        0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15,
        0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15
    );
    const __m256i perm_idx = _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7);

    std::size_t i = 0u;
    for (; i + 8u <= q; i += 8u) {
        const __m256i raw = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(src + 4u * i));
        const __m256i deint = _mm256_shuffle_epi8(raw, shuf);
        const __m256i out = _mm256_permutevar8x32_epi32(deint, perm_idx);

        const __m128i lo128 = _mm256_castsi256_si128(out);
        const __m128i hi128 = _mm256_extracti128_si256(out, 1);

        _mm_storel_epi64(reinterpret_cast<__m128i *>(p0 + i), lo128);
        _mm_storel_epi64(reinterpret_cast<__m128i *>(p1 + i), _mm_unpackhi_epi64(lo128, lo128));
        _mm_storel_epi64(reinterpret_cast<__m128i *>(p2 + i), hi128);
        _mm_storel_epi64(reinterpret_cast<__m128i *>(p3 + i), _mm_unpackhi_epi64(hi128, hi128));
    }
    for (; i < q; ++i) {
        p0[i] = src[4u * i + 0u];
        p1[i] = src[4u * i + 1u];
        p2[i] = src[4u * i + 2u];
        p3[i] = src[4u * i + 3u];
    }
}
#endif

inline void clamp_scalar(const uint8_t *src, uint8_t *dst, std::size_t len) noexcept {
    for (std::size_t i = 0u; i < len; ++i) {
        const int v = static_cast<int>(static_cast<int8_t>(src[i]));
        const int c = (v < -2) ? -2 : ((v > 2) ? 2 : v);
        dst[i] = static_cast<uint8_t>(static_cast<int8_t>(c));
    }
}

#if defined(__AVX2__)
inline void clamp_avx2(const uint8_t *src, uint8_t *dst, std::size_t len) noexcept {
    const __m256i lo = _mm256_set1_epi8(-2);
    const __m256i hi = _mm256_set1_epi8(2);
    std::size_t i = 0u;
    for (; i + 32u <= len; i += 32u) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(src + i));
        const __m256i c = _mm256_min_epi8(_mm256_max_epi8(v, lo), hi);
        _mm256_storeu_si256(reinterpret_cast<__m256i *>(dst + i), c);
    }
    for (; i < len; ++i) {
        const int v = static_cast<int>(static_cast<int8_t>(src[i]));
        const int c = (v < -2) ? -2 : ((v > 2) ? 2 : v);
        dst[i] = static_cast<uint8_t>(static_cast<int8_t>(c));
    }
}
#endif

inline void pyth345_scalar(const uint8_t *src, uint8_t *dst, const uint8_t mask[32], std::size_t len) noexcept {
    for (std::size_t i = 0u; i < len; ++i) {
        dst[i] = static_cast<uint8_t>(src[i] ^ mask[i & 31u]);
    }
}

#if defined(__AVX2__)
inline void pyth345_avx2(const uint8_t *src, uint8_t *dst, const uint8_t mask[32], std::size_t len) noexcept {
    const __m256i mvec = _mm256_load_si256(reinterpret_cast<const __m256i *>(mask));
    std::size_t i = 0u;
    for (; i + 32u <= len; i += 32u) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(src + i));
        const __m256i x = _mm256_xor_si256(v, mvec);
        _mm256_storeu_si256(reinterpret_cast<__m256i *>(dst + i), x);
    }
    for (; i < len; ++i) {
        dst[i] = static_cast<uint8_t>(src[i] ^ mask[i & 31u]);
    }
}
#endif

struct BenchResult {
    const char *name;
    double scalar_gbs;
    double scalar_gops;
    double avx2_gbs;
    double avx2_gops;
    double speedup;
    bool bit_perfect;
};

} // namespace

int main() {
    alignas(64) std::vector<uint8_t> input(kTotalBytes, 0u);
    alignas(64) std::vector<uint8_t> out_scalar(kTotalBytes, 0u);
    alignas(64) std::vector<uint8_t> out_avx2(kTotalBytes, 0u);
    alignas(32) uint8_t pyth_mask[32];

    uint64_t seed = 0x5A56443132305349ULL;
    for (std::size_t i = 0u; i < kTotalBytes; i += 8u) {
        const uint64_t w = splitmix64(seed);
        std::memcpy(input.data() + i, &w, 8u);
    }
    for (std::size_t k = 0u; k < 32u; ++k) {
        const unsigned u = static_cast<unsigned>(k);
        pyth_mask[k] = static_cast<uint8_t>(((u * 3u) ^ (u * 4u) ^ (u * 5u) ^ 0x5Au) & 0xFFu);
    }

    constexpr int kIters = 16;
    const double gib = static_cast<double>(kTotalBytes * static_cast<std::size_t>(kIters)) /
                       (1024.0 * 1024.0 * 1024.0);
    const double ops_total = static_cast<double>(kTotalBytes * static_cast<std::size_t>(kIters));

    BenchResult results[3]{};

    /* 1. Tetra-Plane Split Forward */
    double t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
        for (std::size_t b = 0u; b < kNumBlocks; ++b) {
            tetra_split_scalar_block(input.data() + b * kBlockBytes,
                                     out_scalar.data() + b * kBlockBytes, kBlockBytes);
        }
        g_sink = g_sink ^ out_scalar[0];
    }
    const double dt_s1 = now_sec() - t0;

    t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
#if defined(__AVX2__)
        for (std::size_t b = 0u; b < kNumBlocks; ++b) {
            tetra_split_avx2_block(input.data() + b * kBlockBytes,
                                   out_avx2.data() + b * kBlockBytes, kBlockBytes);
        }
#else
        for (std::size_t b = 0u; b < kNumBlocks; ++b) {
            tetra_split_scalar_block(input.data() + b * kBlockBytes,
                                     out_avx2.data() + b * kBlockBytes, kBlockBytes);
        }
#endif
        g_sink = g_sink ^ out_avx2[0];
    }
    const double dt_a1 = now_sec() - t0;
    results[0] = {
        "Tetra-Plane Split (4096B)",
        gib / dt_s1, ops_total / dt_s1 / 1e9,
        gib / dt_a1, ops_total / dt_a1 / 1e9,
        dt_s1 / dt_a1,
        std::memcmp(out_scalar.data(), out_avx2.data(), kTotalBytes) == 0
    };

    /* 2. Lukasiewicz Pentary Clamp [-2..+2] */
    t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
        clamp_scalar(input.data(), out_scalar.data(), kTotalBytes);
        g_sink = g_sink ^ out_scalar[0];
    }
    const double dt_s2 = now_sec() - t0;

    t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
#if defined(__AVX2__)
        clamp_avx2(input.data(), out_avx2.data(), kTotalBytes);
#else
        clamp_scalar(input.data(), out_avx2.data(), kTotalBytes);
#endif
        g_sink = g_sink ^ out_avx2[0];
    }
    const double dt_a2 = now_sec() - t0;
    results[1] = {
        "Lukasiewicz Clamp [-2..+2]",
        gib / dt_s2, ops_total / dt_s2 / 1e9,
        gib / dt_a2, ops_total / dt_a2 / 1e9,
        dt_s2 / dt_a2,
        std::memcmp(out_scalar.data(), out_avx2.data(), kTotalBytes) == 0
    };

    /* 3. Pythagorean 3-4-5 Stream Mix */
    t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
        pyth345_scalar(input.data(), out_scalar.data(), pyth_mask, kTotalBytes);
        g_sink = g_sink ^ out_scalar[0];
    }
    const double dt_s3 = now_sec() - t0;

    t0 = now_sec();
    for (int it = 0; it < kIters; ++it) {
#if defined(__AVX2__)
        pyth345_avx2(input.data(), out_avx2.data(), pyth_mask, kTotalBytes);
#else
        pyth345_scalar(input.data(), out_avx2.data(), pyth_mask, kTotalBytes);
#endif
        g_sink = g_sink ^ out_avx2[0];
    }
    const double dt_a3 = now_sec() - t0;
    results[2] = {
        "Pythagorean 3-4-5 Mix",
        gib / dt_s3, ops_total / dt_s3 / 1e9,
        gib / dt_a3, ops_total / dt_a3 / 1e9,
        dt_s3 / dt_a3,
        std::memcmp(out_scalar.data(), out_avx2.data(), kTotalBytes) == 0
    };

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "\n| Primitive | Scalar (GiB/s & GOPS) | AVX2 SIMD (GiB/s & GOPS) | SIMD Speedup | Integrity |\n";
    std::cout << "|---|---|---|---:|---|\n";

    bool all_ok = true;
    for (const auto &r : results) {
        const bool ok = r.bit_perfect && (r.avx2_gbs >= r.scalar_gbs * 0.95);
        if (!ok) {
            all_ok = false;
        }
        std::cout << "| " << r.name << " | "
                  << r.scalar_gbs << " GiB/s (" << r.scalar_gops << " GOPS) | "
                  << r.avx2_gbs << " GiB/s (" << r.avx2_gops << " GOPS) | "
                  << r.speedup << "x | "
                  << (r.bit_perfect ? "BIT-PERFECT" : "FAIL") << " |\n";
    }
    std::cout << "\n";

    return all_ok ? 0 : 1;
}
