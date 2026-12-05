/* =============================================================================
 *  PROJECT:    ZVD-120D HYPERSCALE DATACENTER PROD CORE LITE (PRODUCTION READY)
 *              (13.12_zvd_datacenter_node_v28_lite.c - V29.0-13.12-FACTORIAL-C17)
 *  FILENAME:   13.12_zvd_datacenter_node_v28_lite.c
 *  VERSION:    2026.12-V29.0-13.12-FACTORIAL-C17
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk
 *              ALL RIGHTS RESERVED
 *
 *  LICENSE:    Proprietary. All rights reserved.
 * =============================================================================
 */
#ifndef ZVD_DATACENTER_NODE_V28_INCLUDED
#define ZVD_DATACENTER_NODE_V28_INCLUDED

#ifndef ZVD_DATACENTER_NODE_13_12
#define ZVD_DATACENTER_NODE_13_12 1
#endif

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdalign.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <time.h>

#ifdef __cplusplus
#include <atomic>
extern std::atomic<bool> g_zvd_global_shutdown;
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifdef _WIN32
#include <windows.h>
#include <malloc.h>
#else
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef ZVD_DEFAULT_MASTER_KEY
#define ZVD_DEFAULT_MASTER_KEY "ZVD-SOVEREIGN-ENTERPRISE-2026"
#endif

#define ZVD_DIM_120                    120
#define ZVD_DIM_60                     60
#define ZVD_CUBE                       5
#define ZVD_N_FACES                    4
#define ZVD_CELLS_PER_LAYER            500
#define ZVD_LAYER_BYTES                167
#define ZVD_MONOLITH_SIZE              334
#define ZVD_OPTIC_MAGIC                "ZVDO"
#define ZVD_OPTIC_MAGIC_LEN            4
#define ZVD_ENTROPY_BYPASS_THRESHOLD   7.45

#define ZVD_OPTIC_FLAG_COMPRESSED      0x80000000U
#define ZVD_OPTIC_LEN_MASK             0x7FFFFFFFU
#define ZVD_OPTIC_MAX_BLOCK_BYTES      65536U
#define ZVD_LZ4_HASH_SLOTS             4096U
#define ZVD_LZ4_MIN_MATCH              4U
#define ZVD_LZ4_MAX_DISTANCE           65535U

#define ZVD_CORE_BATCH_SIZE            64
#define ZVD_CORE_DEDUP_RING_SIZE       4096
#define ZVD_MOIRE_PIPE_BYTES           960U

/* =====================================================================
 * ALIGNED MEMORY & ENV PARSING HELPERS (C17 & C++20)
 * ===================================================================== */

static inline void *zvd_aligned_alloc_64(size_t size) {
    if (size == 0U) return NULL;
    size_t aligned_sz = ((size + 63U) / 64U) * 64U;
#ifdef _WIN32
    return _aligned_malloc(aligned_sz, 64U);
#else
    void *ptr = NULL;
    size_t align = (sizeof(void *) > 64U) ? sizeof(void *) : 64U;
    if (posix_memalign(&ptr, align, aligned_sz) != 0) {
        return NULL;
    }
    return ptr;
#endif
}

static inline void zvd_aligned_free_64(void *ptr) {
    if (!ptr) return;
#ifdef _WIN32
    _aligned_free(ptr);
#else
    free(ptr);
#endif
}

static inline uint16_t zvd_core_parse_u16_env(const char *name, uint16_t fallback) {
    if (!name) return fallback;
    const char *val = getenv(name);
    if (!val || val[0] == '\0') return fallback;
    errno = 0;
    char *end_ptr = NULL;
    unsigned long parsed = strtoul(val, &end_ptr, 10);
    if (errno != 0 || end_ptr == val || *end_ptr != '\0' || parsed == 0UL || parsed > 65535UL) {
        return fallback;
    }
    return (uint16_t)parsed;
}

/* =====================================================================
 * DATA STRUCTURES
 * ===================================================================== */

typedef struct {
    alignas(64) int8_t face_data[ZVD_CELLS_PER_LAYER];
    alignas(64) int8_t vertex_data[ZVD_CELLS_PER_LAYER];
} ZVD_TetraCube120D;

#if defined(_MSC_VER)
#pragma pack(push, 1)
typedef struct {
    uint8_t face_packed[ZVD_LAYER_BYTES];
    uint8_t vertex_packed[ZVD_LAYER_BYTES];
} ZVD_Monolith334;

typedef struct {
    char magic[ZVD_OPTIC_MAGIC_LEN];
    uint16_t source_rack_id;
    uint16_t target_rack_id;
    uint32_t optic_payload_len;
    uint64_t optical_channel_hash;
} ZVD_OpticDatacenterHeader;
#pragma pack(pop)
#else
typedef struct __attribute__((packed)) {
    uint8_t face_packed[ZVD_LAYER_BYTES];
    uint8_t vertex_packed[ZVD_LAYER_BYTES];
} ZVD_Monolith334;

typedef struct __attribute__((packed)) {
    char magic[ZVD_OPTIC_MAGIC_LEN];
    uint16_t source_rack_id;
    uint16_t target_rack_id;
    uint32_t optic_payload_len;
    uint64_t optical_channel_hash;
} ZVD_OpticDatacenterHeader;
#endif

typedef struct {
    alignas(64) int8_t matrix_a[25];
    alignas(64) int8_t matrix_b[25];
    int angle_deg_a;
    int angle_deg_b;
    int step_deg;
} ZVD_BiCore120D;

typedef struct {
    double mean_val;
    double min_val;
    double max_val;
    double std_val;
    double risk_index;
} ZVD_RashomonAudit;

typedef struct {
    uint64_t fast_hash64;
    int8_t gl_invariant;
    size_t original_size;
    double entropy;
    double risk_index;
    double dual_asymmetry;
    double compression_ratio;
    ZVD_Monolith334 monolith;
} ZVD_DatacenterPacket;

/* =====================================================================
 * FORWARD DECLARATIONS (Strict C17 & C++20 compliance)
 * ===================================================================== */
void zvd_init_luts(void);
void zvd_ensure_luts(void);
uint64_t zvd_fast_hash64(const uint8_t * restrict data, size_t len);
double zvd_shannon_entropy(const uint8_t * restrict data, size_t len);
int8_t zvd_godel_lukasiewicz_reduce(const int8_t * restrict vec_120);
void zvd_pack_layer_lukasiewicz(const int8_t * restrict layer_500, uint8_t * restrict out_167);
void zvd_cube_pack_monolith(const ZVD_TetraCube120D * restrict cube, ZVD_Monolith334 * restrict out);
void zvd_bicore_init(ZVD_BiCore120D * restrict core, int tid, int step_deg);
void zvd_bicore_update_rotation(ZVD_BiCore120D * restrict core, double entropy);
void zvd_stride_collapse_to_120(const uint8_t * restrict data, size_t len, float * restrict out_120);
float zvd_enterprise_synthesis_120d(const float * restrict collapsed_120, const ZVD_BiCore120D * restrict core, int8_t * restrict out_vec_120);
void zvd_project_120d_to_dual_cube(const int8_t * restrict vec_120, ZVD_TetraCube120D * restrict out_cube);
float zvd_verify_dual_symmetry(const ZVD_TetraCube120D * restrict cube);
void zvd_rashomon_audit_120d(const int8_t * restrict state_120, ZVD_RashomonAudit * restrict out_audit);
bool zvd_inspect_monolith(const ZVD_Monolith334 *monolith, double *out_dual_asymmetry);
void zvd_bicore_init_from_key(ZVD_BiCore120D * restrict core, int tid, const char *passphrase);
void zvd_120d_moire_crypt_buffer(uint8_t *buffer, size_t len, const char *passphrase, size_t block_index, bool encrypt);
bool zvd_optic_frame_pack(uint16_t src_rack, uint16_t dst_rack, const uint8_t *payload, size_t payload_len, const char *passphrase, uint8_t *out_buf, size_t out_buf_cap, size_t *out_size);
bool zvd_optic_frame_unpack(const uint8_t *packet, size_t packet_size, const char *passphrase, uint8_t *out_payload, size_t out_cap, uint16_t *src_rack, uint16_t *dst_rack, size_t *payload_len, bool *bit_perfect);
bool zvd_optic_stream_pack(uint16_t src_rack, uint16_t dst_rack, const uint8_t *payload, size_t payload_len, const char *passphrase, uint8_t *out_buf, size_t out_buf_cap, size_t *out_size, ZVD_Monolith334 *out_root_monolith);
bool zvd_optic_stream_unpack(const uint8_t *stream_buf, size_t stream_size, uint16_t src_rack, uint16_t dst_rack, const char *passphrase, uint8_t *out_payload, size_t out_cap, size_t *out_payload_len, bool *bit_perfect);
bool zvd_node_ingest_monolith_only(const uint8_t * restrict raw_data, size_t len, ZVD_BiCore120D * restrict bi_core, ZVD_DatacenterPacket * restrict out_pkt);
size_t zvd_fabric_process_batch_mt(const uint8_t * restrict batch_buffer, const size_t * restrict packet_lens, size_t packet_size_fallback, size_t num_packets, ZVD_Monolith334 * restrict out_monoliths, uint64_t * restrict out_hashes);
int zvd_detect_cpu_cores(void);
int zvd_pythagorean_directive_lock(int val);
ZVD_Monolith334* zvd_codec345_encode_stream(const uint8_t *payload, size_t payload_len, size_t *out_num_monoliths);
uint8_t* zvd_codec345_decode_stream(const ZVD_Monolith334 *monoliths, size_t num_monoliths, size_t *out_payload_len, bool *out_bit_perfect);
void run_gateway_mode(int listen_port, const char *target_ip, int target_port);

/* =====================================================================
 * HARDWARE CORE DETECTION & UNIFIED ATOMIC LUTs (C17 & C++20)
 * ===================================================================== */

int zvd_detect_cpu_cores(void) {
#ifdef _OPENMP
    return omp_get_max_threads();
#elif defined(_WIN32)
    SYSTEM_INFO sysinfo;
    GetSystemInfo(&sysinfo);
    return (int)sysinfo.dwNumberOfProcessors;
#elif defined(_SC_NPROCESSORS_ONLN)
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    return (cores > 0) ? (int)cores : 1;
#else
    return 1;
#endif
}

static const int8_t ZVD_LUT_345[3][4] = {
    {-2, -2, -1, -1},
    {-1,  0,  0,  1},
    { 0,  1,  2,  2}
};

alignas(64) static float ZVD_SIN_360[360];
alignas(64) static float ZVD_COS_360[360];
alignas(64) static int16_t ZVD_ICOSA_WAVE_Q15[ZVD_DIM_120];
alignas(64) static uint8_t ZVD_POLY345_SBOX[256];
alignas(64) static uint8_t ZVD_POLY345_INV_SBOX[256];
alignas(64) static int8_t ZVD_UNPACK_BASE5_LUT[256][3];

#if defined(_MSC_VER)
static volatile long g_luts_initialized = 0;
#else
static volatile int g_luts_initialized = 0;
#endif

static inline uint8_t zvd_poly345_step(uint8_t x) {
    uint32_t ux = (uint32_t)x;
    uint32_t x2 = (ux * ux) & 0xFFU;
    uint32_t x3 = (x2 * ux) & 0xFFU;
    uint32_t x4 = (x3 * ux) & 0xFFU;
    uint32_t x5 = (x4 * ux) & 0xFFU;
    return (uint8_t)((ux + (2U * x2) + (4U * x3) + (8U * x4) + (16U * x5)) & 0xFFU);
}

static inline uint8_t zvd_eval_poly345_u8(uint8_t x) {
    uint8_t p1 = zvd_poly345_step(x);
    /* Invertible GF(2)^8 bit-rotation mixing breaks mod-256 triangularity */
    uint8_t rot = (uint8_t)(((p1 << 3) | (p1 >> 5)) ^ ((p1 << 5) | (p1 >> 3)) ^ p1);
    uint8_t p2 = zvd_poly345_step(rot);
    return (uint8_t)(p2 ^ 0x5AU);
}

void zvd_init_luts(void) {
#if defined(__GNUC__) || defined(__clang__)
    int expected = 0;
    if (!__atomic_compare_exchange_n(&g_luts_initialized, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&g_luts_initialized, __ATOMIC_ACQUIRE) != 2) {}
        return;
    }
#elif defined(_MSC_VER)
    if (InterlockedCompareExchange(&g_luts_initialized, 1, 0) != 0) {
        while (InterlockedCompareExchange(&g_luts_initialized, 2, 2) != 2) {}
        return;
    }
#else
    if (g_luts_initialized == 2) return;
#endif

    for (int deg = 0; deg < 360; deg++) {
        double rad = (double)deg * (M_PI / 180.0);
        ZVD_SIN_360[deg] = (float)sin(rad);
        ZVD_COS_360[deg] = (float)cos(rad);
    }

    /* Counter-rotating icosahedra standing-wave bank (36 deg & 72 deg, Huygens principle) in Q15
     * with constructive phase-resonance gain when |wave_cw + wave_ccw| exceeds threshold. */
    for (int h = 0; h < ZVD_DIM_120; h++) {
        double theta = (2.0 * M_PI * (double)h) / (double)ZVD_DIM_120;
        double phi36 = theta + (36.0 * M_PI / 180.0);
        double phi72 = theta - (72.0 * M_PI / 180.0);

        double wave_cw  = cos(5.0 * phi36) + 0.5 * cos(3.0 * phi72);
        double wave_ccw = cos(-5.0 * phi36) + 0.5 * cos(-3.0 * phi72);
        double coh_sum  = wave_cw + wave_ccw;
        double huygens_standing = (0.5 * coh_sum) / 1.5;

        double abs_coh = fabs(coh_sum);
        if (abs_coh > 1.8) {
            double excess = (abs_coh - 1.8) / 1.2;
            if (excess > 1.0) excess = 1.0;
            huygens_standing *= (1.0 + 0.25 * excess);
        }

        double scaled = huygens_standing * 32767.0;
        if (scaled > 32767.0) scaled = 32767.0;
        if (scaled < -32767.0) scaled = -32767.0;
        ZVD_ICOSA_WAVE_Q15[h] = (int16_t)(scaled >= 0.0 ? (scaled + 0.5) : (scaled - 0.5));
    }

    /* Reversible degree 3-4-5 polynomial S-box & inverse S-box over Z / 256 Z */
    uint8_t seen[256] = {0};
    for (int x = 0; x < 256; x++) {
        uint8_t fx = zvd_eval_poly345_u8((uint8_t)x);
        ZVD_POLY345_SBOX[x] = fx;
        ZVD_POLY345_INV_SBOX[fx] = (uint8_t)x;
        seen[fx]++;
    }
    for (int x = 0; x < 256; x++) {
        if (seen[x] != 1U) {
            /* Deterministic fallback bijection guard */
            ZVD_POLY345_SBOX[x] = (uint8_t)x;
            ZVD_POLY345_INV_SBOX[x] = (uint8_t)x;
        }
    }

    for (int code = 0; code < 256; code++) {
        int temp = code;
        int a = temp % 5; temp /= 5;
        int b = temp % 5; temp /= 5;
        int c = temp % 5;
        ZVD_UNPACK_BASE5_LUT[code][0] = (int8_t)(a - 2);
        ZVD_UNPACK_BASE5_LUT[code][1] = (int8_t)(b - 2);
        ZVD_UNPACK_BASE5_LUT[code][2] = (int8_t)(c - 2);
    }

#if defined(__GNUC__) || defined(__clang__)
    __atomic_store_n(&g_luts_initialized, 2, __ATOMIC_RELEASE);
#elif defined(_MSC_VER)
    InterlockedExchange(&g_luts_initialized, 2);
#else
    g_luts_initialized = 2;
#endif
}

#if defined(__cplusplus)
inline void zvd_ensure_luts(void)
#else
static inline void zvd_ensure_luts(void)
#endif
{
#if defined(__GNUC__) || defined(__clang__)
    if (__atomic_load_n(&g_luts_initialized, __ATOMIC_ACQUIRE) != 2) {
        zvd_init_luts();
    }
#elif defined(_MSC_VER)
    if (InterlockedCompareExchange(&g_luts_initialized, 2, 2) != 2) {
        zvd_init_luts();
    }
#else
    if (g_luts_initialized != 2) {
        zvd_init_luts();
    }
#endif
}
/* =====================================================================
 * SUBSECTION 2A: HASHING, 4-WAY SHANNON ENTROPY & STACK LZ4 CODEC
 * ===================================================================== */

uint64_t zvd_fast_hash64(const uint8_t * restrict data, size_t len) {
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ (uint64_t)len;
    size_t n_blocks = len / 8;
    for (size_t i = 0; i < n_blocks; i++) {
        uint64_t w;
        memcpy(&w, data + i * 8, 8);
        h ^= w;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 31;
    }
    size_t tail_len = len % 8;
    if (tail_len > 0) {
        uint64_t tail_val = 0;
        memcpy(&tail_val, data + n_blocks * 8, tail_len);
        h ^= tail_val;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 31;
    }
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= h >> 33;
    return h;
}

double zvd_shannon_entropy(const uint8_t * restrict data, size_t len) {
    if (len == 0) return 0.0;

    uint64_t counts0[256] = {0};
    uint64_t counts1[256] = {0};
    uint64_t counts2[256] = {0};
    uint64_t counts3[256] = {0};

    size_t i = 0;
    size_t unroll_end = len & ~(size_t)3U;

    for (; i < unroll_end; i += 4) {
        counts0[data[i]]++;
        counts1[data[i + 1]]++;
        counts2[data[i + 2]]++;
        counts3[data[i + 3]]++;
    }

    uint64_t counts[256] = {0};
    for (int b = 0; b < 256; b++) {
        counts[b] = counts0[b] + counts1[b] + counts2[b] + counts3[b];
    }
    for (; i < len; i++) {
        counts[data[i]]++;
    }

    double entropy = 0.0;
    double f_len = (double)len;
    for (int b = 0; b < 256; b++) {
        if (counts[b] > 0) {
            double p = (double)counts[b] / f_len;
            entropy -= p * log2(p);
        }
    }
    return entropy;
}

/* =====================================================================
 * ZERO-ALLOC STACK LZ4-COMPATIBLE LOSSLESS BLOCK CODEC
 * ===================================================================== */

static inline uint32_t zvd_lz4_read32(const uint8_t * restrict p) {
    uint32_t v = 0;
    memcpy(&v, p, 4);
    return v;
}

static inline void zvd_lz4_write16(uint8_t * restrict p, uint16_t v) {
    memcpy(p, &v, 2);
}

static inline uint16_t zvd_lz4_read16(const uint8_t * restrict p) {
    uint16_t v = 0;
    memcpy(&v, p, 2);
    return v;
}

static inline uint32_t zvd_lz4_hash4(uint32_t seq) {
    return ((seq * 2654435761U) >> 20) & (ZVD_LZ4_HASH_SLOTS - 1U);
}

static inline bool zvd_lz4_emit_token(
    uint8_t * restrict dst,
    size_t dst_cap,
    size_t * restrict dst_pos,
    const uint8_t * restrict literals,
    size_t lit_len,
    uint16_t offset,
    size_t match_len_minus4,
    bool is_last_block
) {
    size_t pos = *dst_pos;
    if (pos >= dst_cap) return false;

    uint8_t lit_nibble = (lit_len < 15U) ? (uint8_t)lit_len : 15U;
    uint8_t match_nibble = 0U;
    if (!is_last_block) {
        match_nibble = (match_len_minus4 < 15U) ? (uint8_t)match_len_minus4 : 15U;
    }

    dst[pos++] = (uint8_t)((lit_nibble << 4) | match_nibble);

    if (lit_len >= 15U) {
        size_t rem = lit_len - 15U;
        while (rem >= 255U) {
            if (pos >= dst_cap) return false;
            dst[pos++] = 255U;
            rem -= 255U;
        }
        if (pos >= dst_cap) return false;
        dst[pos++] = (uint8_t)rem;
    }

    if (lit_len > 0U) {
        if (lit_len > dst_cap - pos) return false;
        memcpy(dst + pos, literals, lit_len);
        pos += lit_len;
    }

    if (!is_last_block) {
        if (2U > dst_cap - pos) return false;
        zvd_lz4_write16(dst + pos, offset);
        pos += 2U;

        if (match_len_minus4 >= 15U) {
            size_t rem = match_len_minus4 - 15U;
            while (rem >= 255U) {
                if (pos >= dst_cap) return false;
                dst[pos++] = 255U;
                rem -= 255U;
            }
            if (pos >= dst_cap) return false;
            dst[pos++] = (uint8_t)rem;
        }
    }

    *dst_pos = pos;
    return true;
}

static size_t zvd_lz4_compress_block_stack(
    const uint8_t * restrict src,
    size_t src_len,
    uint8_t * restrict dst,
    size_t dst_cap
) {
    if (!src || !dst || src_len < (ZVD_LZ4_MIN_MATCH + 2U) || src_len > ZVD_OPTIC_MAX_BLOCK_BYTES || dst_cap == 0U) {
        return 0U;
    }

    alignas(64) uint16_t hash_table[ZVD_LZ4_HASH_SLOTS];
    memset(hash_table, 0, sizeof(hash_table));

    size_t ip = 0U;
    size_t anchor = 0U;
    size_t op = 0U;
    const size_t mflimit = src_len - ZVD_LZ4_MIN_MATCH;

    while (ip < mflimit) {
        uint32_t h = zvd_lz4_hash4(zvd_lz4_read32(src + ip));
        uint16_t ref16 = hash_table[h];
        /* Store 1-based index so 0 cleanly denotes an empty slot while preserving ip == 0 */
        hash_table[h] = (uint16_t)(((ip + 1U) & 0xFFFFU));

        if (ref16 != 0U) {
            size_t ref = (size_t)(ref16 - 1U);
            if (ip > ref && (ip - ref) <= ZVD_LZ4_MAX_DISTANCE) {
                if (zvd_lz4_read32(src + ref) == zvd_lz4_read32(src + ip)) {
                    size_t lit_len = ip - anchor;
                    size_t m_idx = ip + ZVD_LZ4_MIN_MATCH;
                    size_t r_idx = ref + ZVD_LZ4_MIN_MATCH;
                    while (m_idx < src_len && src[m_idx] == src[r_idx]) {
                        m_idx++;
                        r_idx++;
                    }
                    size_t match_len = m_idx - ip;
                    size_t match_minus4 = (match_len >= ZVD_LZ4_MIN_MATCH) ? (match_len - ZVD_LZ4_MIN_MATCH) : 0U;
                    uint16_t offset = (uint16_t)(ip - ref);

                    if (!zvd_lz4_emit_token(dst, dst_cap, &op, src + anchor, lit_len, offset, match_minus4, false)) {
                        return 0U;
                    }
                    if (op >= src_len) {
                        return 0U;
                    }

                    ip += match_len;
                    anchor = ip;
                    continue;
                }
            }
        }
        ip++;
    }

    size_t tail_lit = src_len - anchor;
    if (!zvd_lz4_emit_token(dst, dst_cap, &op, src + anchor, tail_lit, 0U, 0U, true)) {
        return 0U;
    }

    if (op >= src_len) {
        return 0U;
    }
    return op;
}

static bool zvd_lz4_decompress_block_safe(
    const uint8_t * restrict src,
    size_t src_len,
    uint8_t * restrict dst,
    size_t dst_cap,
    size_t * restrict out_len
) {
    if (!src || !dst || !out_len || src_len == 0U || dst_cap == 0U) {
        return false;
    }

    size_t ip = 0U;
    size_t op = 0U;

    while (ip < src_len) {
        uint8_t token = src[ip++];
        size_t lit_len = (size_t)(token >> 4);
        size_t match_nibble = (size_t)(token & 0x0FU);

        if (lit_len == 15U) {
            while (true) {
                if (ip >= src_len) return false;
                uint8_t ext = src[ip++];
                if (lit_len > SIZE_MAX - (size_t)ext) return false;
                lit_len += (size_t)ext;
                if (ext != 255U) break;
            }
        }

        if (lit_len > src_len - ip) return false;
        if (lit_len > dst_cap - op) return false;

        if (lit_len > 0U) {
            memcpy(dst + op, src + ip, lit_len);
            ip += lit_len;
            op += lit_len;
        }

        if (ip == src_len) {
            break;
        }

        if (2U > src_len - ip) return false;
        uint16_t offset = zvd_lz4_read16(src + ip);
        ip += 2U;

        if (offset == 0U || (size_t)offset > op) {
            return false;
        }

        size_t match_len = match_nibble + ZVD_LZ4_MIN_MATCH;
        if (match_nibble == 15U) {
            while (true) {
                if (ip >= src_len) return false;
                uint8_t ext = src[ip++];
                if (match_len > SIZE_MAX - (size_t)ext) return false;
                match_len += (size_t)ext;
                if (ext != 255U) break;
            }
        }

        if (match_len > dst_cap - op) return false;

        size_t match_src = op - (size_t)offset;
        for (size_t k = 0U; k < match_len; k++) {
            dst[op + k] = dst[match_src + k];
        }
        op += match_len;
    }

    *out_len = op;
    return true;
}

/* =====================================================================
 * END OF SUBSECTION 2A
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 2B: LUKASIEWICZ GEODESY, FORMULAIC 120D SYNTHESIS & CUBE
 * ===================================================================== */

#if defined(__cplusplus)
inline int8_t zvd_lukasiewicz_clamp(int val)
#else
static inline int8_t zvd_lukasiewicz_clamp(int val)
#endif
{
    if (val < -2) return -2;
    if (val > 2) return 2;
    return (int8_t)val;
}

int8_t zvd_godel_lukasiewicz_reduce(const int8_t * restrict vec_120) {
    int8_t min1 = 2, min2 = 2, min3 = 2;
    for (int i = 0; i < 60; i++) {
        int8_t val = vec_120[i];
        if (val < min1) {
            min3 = min2;
            min2 = min1;
            min1 = val;
        } else if (val < min2) {
            min3 = min2;
            min2 = val;
        } else if (val < min3) {
            min3 = val;
        }
    }
    int8_t robust_godel = min3;

    int sum = 0;
    for (int i = 60; i < 120; i++) {
        sum += (int)vec_120[i];
    }
    int mean_v60 = (sum >= 0) ? ((sum + 30) / 60) : ((sum - 30) / 60);

    int combined = ((int)robust_godel + mean_v60 + 1) / 2;
    return zvd_lukasiewicz_clamp(combined);
}

void zvd_pack_layer_lukasiewicz(const int8_t * restrict layer_500, uint8_t * restrict out_167) {
    if (!layer_500 || !out_167) return;
    int idx = 0;
    for (int i = 0; i < 498; i += 3) {
        int a = zvd_lukasiewicz_clamp(layer_500[i]) + 2;
        int b = zvd_lukasiewicz_clamp(layer_500[i + 1]) + 2;
        int c = zvd_lukasiewicz_clamp(layer_500[i + 2]) + 2;
        out_167[idx++] = (uint8_t)(a + 5 * b + 25 * c);
    }
    int a = zvd_lukasiewicz_clamp(layer_500[498]) + 2;
    int b = zvd_lukasiewicz_clamp(layer_500[499]) + 2;
    out_167[166] = (uint8_t)(a + 5 * b);
}

void zvd_cube_pack_monolith(const ZVD_TetraCube120D * restrict cube, ZVD_Monolith334 * restrict out) {
    if (!cube || !out) return;
    zvd_pack_layer_lukasiewicz(cube->face_data, out->face_packed);
    zvd_pack_layer_lukasiewicz(cube->vertex_data, out->vertex_packed);
}

bool zvd_inspect_monolith(const ZVD_Monolith334 *monolith, double *out_dual_asymmetry) {
    if (!monolith || !out_dual_asymmetry) return false;
    zvd_ensure_luts();

    long long sum_abs = 0;
    int cell_count = 0;

    for (int i = 0; i < 166; i++) {
        uint8_t f_code = monolith->face_packed[i];
        uint8_t v_code = monolith->vertex_packed[i];
        if (f_code >= 125 || v_code >= 125) {
            return false;
        }
        for (int k = 0; k < 3; k++) {
            int f_val = (int)ZVD_UNPACK_BASE5_LUT[f_code][k];
            int v_val = (int)ZVD_UNPACK_BASE5_LUT[v_code][k];
            int diff = f_val + v_val;
            sum_abs += (diff < 0 ? -diff : diff);
            cell_count++;
        }
    }

    uint8_t f_tail = monolith->face_packed[166];
    uint8_t v_tail = monolith->vertex_packed[166];
    if (f_tail >= 25 || v_tail >= 25) {
        return false;
    }
    for (int k = 0; k < 2; k++) {
        int f_val = (int)ZVD_UNPACK_BASE5_LUT[f_tail][k];
        int v_val = (int)ZVD_UNPACK_BASE5_LUT[v_tail][k];
        int diff = f_val + v_val;
        sum_abs += (diff < 0 ? -diff : diff);
        cell_count++;
    }

    *out_dual_asymmetry = (cell_count > 0) ? ((double)sum_abs / (double)cell_count) : 0.0;
    return (*out_dual_asymmetry >= 0.0 && *out_dual_asymmetry <= 4.0);
}

/* =====================================================================
 * BICORE, 1:1.5 COUNTER-ROTATING MOIRE & PYTHAGOREAN LOCK (FACTORIAL)
 * ===================================================================== */

/* Factorial harmonic bridge: 3! + 4! + 5! = 6 + 24 + 120 = 150 */
#define ZVD_FACT_3 6
#define ZVD_FACT_4 24
#define ZVD_FACT_5 120
#define ZVD_FACT_345_SUM 150

static inline int32_t zvd_sem_base_q10(int t_idx, int q_idx) {
    int32_t d3 = t_idx + 3; /* {3, 4, 5} */
    int32_t d4 = q_idx + 1; /* {1, 2, 3, 4} */
    int32_t c3 = d3 * d3 * d3;
    int32_t c4 = d4 * d4 * d4 * d4;
    return 16 * c3 + 4 * c4 + ZVD_FACT_345_SUM;
}

int zvd_pythagorean_directive_lock(int val) {
    /* Egyptian 3^2 + 4^2 = 5^2 identity locked to multiples of 5 without sqrt() */
    int abs_v = (val < 0) ? -val : val;
    int mag5 = (((abs_v * 5) + 2) / 5) * 5;
    return (val >= 0) ? mag5 : -mag5;
}

void zvd_stride_collapse_to_120(const uint8_t * restrict data, size_t len, float * restrict out_120) {
    if (!out_120) return;
    if (!data || len == 0) {
        memset(out_120, 0, ZVD_DIM_120 * sizeof(float));
        return;
    }

    size_t step = (len > ZVD_DIM_120) ? (len / ZVD_DIM_120) : 1;
    if (step == 0) step = 1;

    for (int i = 0; i < ZVD_DIM_120; i++) {
        size_t start = (size_t)i * step;
        if (start >= len) {
            out_120[i] = 0.0f;
            continue;
        }
        size_t end = start + step;
        if (end > len) end = len;
        size_t span = end - start;

        uint64_t sum = 0ULL;
        size_t j = start;
        size_t unroll_end = start + (span & ~(size_t)3U);
        for (; j < unroll_end; j += 4U) {
            sum += (uint64_t)data[j] +
                   (uint64_t)data[j + 1U] +
                   (uint64_t)data[j + 2U] +
                   (uint64_t)data[j + 3U];
        }
        for (; j < end; j++) {
            sum += (uint64_t)data[j];
        }

        double avg = (double)sum / (double)span;
        out_120[i] = (float)(avg / 128.0 - 1.0);
    }
}

float zvd_enterprise_synthesis_120d(const float * restrict collapsed_120, const ZVD_BiCore120D * restrict core, int8_t * restrict out_vec_120) {
    if (!collapsed_120 || !core || !out_vec_120) return 0.0f;

    int deg_a = ((core->angle_deg_a % 360) + 360) % 360;
    int deg_b = ((core->angle_deg_b % 360) + 360) % 360;

    int32_t sin_a_q15 = (int32_t)(ZVD_SIN_360[deg_a] * 32767.0f);
    int32_t cos_a_q15 = (int32_t)(ZVD_COS_360[deg_a] * 32767.0f);
    int32_t sin_b_q15 = (int32_t)(ZVD_SIN_360[deg_b] * 32767.0f);
    int32_t cos_b_q15 = (int32_t)(ZVD_COS_360[deg_b] * 32767.0f);

    int shift_a = deg_a / 3;
    int shift_b = deg_b / 3;

    /* Running counters without inner modulo or division; factorial steps 4!=24 and 3!=6 */
    int t_idx = 0;
    int q_idx = 0;
    int triad_step = 0;
    int m_idx = 0;

    int idx_a = shift_a;
    if (idx_a >= ZVD_DIM_120) idx_a -= ZVD_DIM_120;

    int idx_b = shift_b;
    if (idx_b >= ZVD_DIM_120) idx_b -= ZVD_DIM_120;

    int32_t total_interference_q15 = 0;

    for (int i = 0; i < ZVD_DIM_120; i++) {
        int32_t raw_i = (int32_t)collapsed_120[i];

        /* Factorial cascade offsets: 24 (4!) and 6 (3!) in register-friendly wrap-free form */
        int idx_a_f24 = idx_a + ZVD_FACT_4;
        if (idx_a_f24 >= ZVD_DIM_120) idx_a_f24 -= ZVD_DIM_120;

        int idx_b_f6 = idx_b + ZVD_FACT_3;
        if (idx_b_f6 >= ZVD_DIM_120) idx_b_f6 -= ZVD_DIM_120;

        int32_t wave_a_q15 = ((int32_t)ZVD_ICOSA_WAVE_Q15[idx_a] * 3 + (int32_t)ZVD_ICOSA_WAVE_Q15[idx_a_f24]) >> 2;
        int32_t wave_b_q15 = ((int32_t)ZVD_ICOSA_WAVE_Q15[idx_b] * 3 + (int32_t)ZVD_ICOSA_WAVE_Q15[idx_b_f6]) >> 2;

        int32_t sign_ab = (int32_t)core->matrix_a[m_idx] * (int32_t)core->matrix_b[m_idx];
        int32_t sem_base = zvd_sem_base_q10(t_idx, q_idx);

        int32_t proj_a_q15 = (wave_a_q15 * cos_a_q15 + wave_b_q15 * sin_a_q15) >> 15;
        int32_t proj_b_q15 = (wave_b_q15 * cos_b_q15 - wave_a_q15 * sin_b_q15) >> 15;

        int32_t coh_raw = ((proj_a_q15 + proj_b_q15) * 64) >> 15;
        int32_t coh_mod_q8 = (coh_raw > 64) ? 64 : ((coh_raw < -64) ? -64 : coh_raw);

        int32_t sem_q10 = (sem_base * (256 + coh_mod_q8)) >> 8;
        int32_t sem_sat = (sem_q10 > 32767) ? 32767 : ((sem_q10 < -32767) ? -32767 : sem_q10);

        int32_t moire_q15 = (proj_a_q15 * sign_ab + ((proj_b_q15 * sem_sat) >> 10)) >> 1;
        int32_t combined_q15 = ((raw_i << 12) + moire_q15) >> 1;

        int row = (combined_q15 > 4096) ? 2 : ((combined_q15 < -4096) ? 0 : 1);
        int col = ((i + (sign_ab > 0 ? 1 : 0)) & 3);
        int8_t pentit = zvd_lukasiewicz_clamp((int32_t)ZVD_LUT_345[row][col]);

        out_vec_120[i] = pentit;
        total_interference_q15 += ((int32_t)pentit * 8192);

        /* Advance running counters directly in registers */
        t_idx++;
        if (t_idx == 3) {
            t_idx = 0;
            q_idx++;
            if (q_idx == 4) {
                q_idx = 0;
            }
        }

        triad_step++;
        if (triad_step == 12) {
            triad_step = 0;
            t_idx = 0;
            q_idx = 0;
        }

        m_idx++;
        if (m_idx == 25) {
            m_idx = 0;
        }

        idx_a++;
        if (idx_a == ZVD_DIM_120) {
            idx_a = 0;
        }

        idx_b++;
        if (idx_b == ZVD_DIM_120) {
            idx_b = 0;
        }
    }

    return (float)total_interference_q15 / 32768.0f;
}

void zvd_project_120d_to_dual_cube(const int8_t * restrict vec_120, ZVD_TetraCube120D * restrict out_cube) {
    if (!vec_120 || !out_cube) return;

    int32_t face_acc[ZVD_CELLS_PER_LAYER] = {0};
    int32_t vert_acc[ZVD_CELLS_PER_LAYER] = {0};

    for (int x = 0; x < ZVD_CUBE; x++) {
        for (int y = 0; y < ZVD_CUBE; y++) {
            int32_t dx = x - 2;
            int32_t dy = y - 2;
            int32_t r2 = dx * dx + dy * dy; /* 0..8 */

            /* Degree-2 hyperbolic and degree-3 elliptic polynomial approximations in Q8 */
            int32_t hyper_q8 = 256 + (42 * r2) + (3 * r2 * r2);
            int32_t ellip_q8 = (180 * r2 - 14 * r2 * r2);

            int32_t base_cell = (x * ZVD_CUBE + y) * ZVD_N_FACES;

            for (int z = 0; z < ZVD_CUBE; z++) {
                int32_t z_phase = z * 30;
                int32_t z_cell_off = z * 20;
                for (int f = 0; f < ZVD_N_FACES; f++) {
                    int32_t idx120 = base_cell + z_phase + f * 7;
                    if (idx120 >= ZVD_DIM_120) idx120 -= ZVD_DIM_120;

                    int32_t v = (int32_t)zvd_lukasiewicz_clamp((int32_t)vec_120[idx120]);
                    int32_t cell = base_cell + z_cell_off + f;
                    if (cell >= ZVD_CELLS_PER_LAYER) cell %= ZVD_CELLS_PER_LAYER;

                    /* +F60 on face_data and dual antisymmetric -V60 on vertex_data */
                    face_acc[cell] += (v * hyper_q8) >> 8;
                    vert_acc[cell] -= (v * ellip_q8) >> 8;
                }
            }
        }
    }

    for (int c = 0; c < ZVD_CELLS_PER_LAYER; c++) {
        out_cube->face_data[c] = zvd_lukasiewicz_clamp(face_acc[c]);
        out_cube->vertex_data[c] = zvd_lukasiewicz_clamp(vert_acc[c]);
    }
}

void zvd_bicore_init(ZVD_BiCore120D * restrict core, int tid, int step_deg) {
    if (!core) return;
    int mid = ZVD_CUBE / 2;
    for (int x = 0; x < ZVD_CUBE; x++) {
        for (int y = 0; y < ZVD_CUBE; y++) {
            int idx = x * ZVD_CUBE + y;
            if (x == mid && y == mid) {
                core->matrix_a[idx] = 0;
                core->matrix_b[idx] = 0;
            } else if (((x + y) & 1) == 0) {
                core->matrix_a[idx] = 1;
                core->matrix_b[idx] = -1;
            } else {
                core->matrix_a[idx] = -1;
                core->matrix_b[idx] = 1;
            }
        }
    }
    int safe_step = (step_deg > 0) ? (step_deg % 360) : 5;
    if (safe_step == 0) safe_step = 5;
    core->step_deg = safe_step;
    core->angle_deg_a = ((tid * 37) % 360 + 360) % 360;
    core->angle_deg_b = ((-tid * 55) % 360 + 360) % 360;
}

void zvd_bicore_update_rotation(ZVD_BiCore120D * restrict core, double entropy) {
    if (!core) return;
    double scale = 0.5 + (entropy / 8.0);
    if (scale < 0.25) scale = 0.25;
    if (scale > 2.0) scale = 2.0;

    int da = (int)((double)core->step_deg * scale);
    if (da < 1) da = 1;
    int db = (int)(((double)da * 1.5) + 0.5);
    if (db < 1) db = 1;

    core->angle_deg_a = (core->angle_deg_a + da) % 360;
    core->angle_deg_b = ((core->angle_deg_b - db) % 360 + 360) % 360;
}

float zvd_verify_dual_symmetry(const ZVD_TetraCube120D * restrict cube) {
    if (!cube) return 0.0f;
    double sum_abs = 0.0;
    for (int c = 0; c < ZVD_CELLS_PER_LAYER; c++) {
        double diff = (double)cube->face_data[c] + (double)cube->vertex_data[c];
        sum_abs += fabs(diff);
    }
    return (float)(sum_abs / (double)ZVD_CELLS_PER_LAYER);
}

void zvd_rashomon_audit_120d(const int8_t * restrict state_120, ZVD_RashomonAudit * restrict out_audit) {
    if (!state_120 || !out_audit) return;
    double sum = 0.0;
    double sum_sq = 0.0;
    int8_t min_v = state_120[0];
    int8_t max_v = state_120[0];

    for (int i = 0; i < ZVD_DIM_120; i++) {
        int8_t v = state_120[i];
        if (v < min_v) min_v = v;
        if (v > max_v) max_v = v;
        double dv = (double)v;
        sum += dv;
        sum_sq += dv * dv;
    }

    double n = (double)ZVD_DIM_120;
    double mean = sum / n;
    double var = (sum_sq / n) - (mean * mean);
    if (var < 0.0) var = 0.0;
    double std_v = sqrt(var);

    out_audit->mean_val = mean;
    out_audit->min_val = (double)min_v;
    out_audit->max_val = (double)max_v;
    out_audit->std_val = std_v;
    out_audit->risk_index = fabs(mean) + (std_v * 0.5);
}

/* =====================================================================
 * END OF SUBSECTION 2B
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 3A1: FORMULAIC MOIRE HELPERS, LEHMER S5 & BICORE INIT
 * ===================================================================== */

#if defined(__cplusplus)
#define ZVD_TLS thread_local
#else
#define ZVD_TLS _Thread_local
#endif

#ifndef ZVD_MOIRE_NUM_LANES
#define ZVD_MOIRE_NUM_LANES 16U
#endif

#ifndef ZVD_MOIRE_SYNTH_SLOTS
#define ZVD_MOIRE_SYNTH_SLOTS 64U
#endif

typedef struct {
    bool valid;
    uint64_t pass_hash;
    size_t block_index;
    alignas(64) int8_t synth_120[ZVD_DIM_120];
} ZVD_MoireSynthSlot;

static ZVD_TLS bool g_moire_cache_valid = false;
static ZVD_TLS uint64_t g_moire_cached_pass_hash = 0U;
static ZVD_TLS size_t g_moire_cached_block_index = 0U;
static ZVD_TLS const char *g_moire_cached_pass_ptr = NULL;
static ZVD_TLS size_t g_moire_cached_pass_len = 0U;
static ZVD_TLS alignas(64) int8_t g_moire_cached_synth_120[ZVD_DIM_120];
static ZVD_TLS ZVD_MoireSynthSlot g_moire_synth_ring[ZVD_MOIRE_SYNTH_SLOTS];
static ZVD_TLS const int8_t *g_moire_active_synth_120 = NULL;

static inline uint8_t zvd_inv_mod256_newton(uint8_t mul) {
    uint8_t inv_mul = mul;
    inv_mul = (uint8_t)(inv_mul * (uint8_t)(2U - (uint8_t)(mul * inv_mul)));
    inv_mul = (uint8_t)(inv_mul * (uint8_t)(2U - (uint8_t)(mul * inv_mul)));
    inv_mul = (uint8_t)(inv_mul * (uint8_t)(2U - (uint8_t)(mul * inv_mul)));
    inv_mul = (uint8_t)(inv_mul * (uint8_t)(2U - (uint8_t)(mul * inv_mul)));
    return inv_mul;
}

static inline void zvd_moire_step_params(
    const int8_t * restrict synth,
    size_t i,
    uint8_t pipe_salt,
    bool need_mul,
    bool need_inv_mul,
    uint8_t * restrict out_mul,
    uint8_t * restrict out_inv_mul,
    uint8_t * restrict out_xor_mask
) {
    size_t sub_block = i / (size_t)ZVD_DIM_120;
    size_t idx120 = i % (size_t)ZVD_DIM_120;

    int idx_p = (int)((i + sub_block * 13U) % (size_t)ZVD_DIM_120);
    int p1 = (int)synth[idx_p];
    int p2 = (int)synth[(idx_p + 41 + (int)(sub_block * 7U)) % ZVD_DIM_120];
    int p3 = (int)synth[(idx_p + 83 + (int)(sub_block * 11U)) % ZVD_DIM_120];

    int a1 = (p1 < 0) ? -p1 : p1;
    int a2 = (p2 < 0) ? -p2 : p2;
    int a3 = (p3 < 0) ? -p3 : p3;

    uint8_t mul = (uint8_t)((((a1 * 16 + a2 * 4 + a3) * 2) + 1) & 0xFF);
    uint8_t xor_mask = (uint8_t)(((uint8_t)((p1 + 2) * 51 + (p2 + 2) * 7 + (p3 + 2) + (int)idx120)) ^ pipe_salt);

    if (out_mul) *out_mul = need_mul ? mul : 1U;
    if (out_inv_mul) *out_inv_mul = need_inv_mul ? zvd_inv_mod256_newton(mul) : 1U;
    if (out_xor_mask) *out_xor_mask = xor_mask;
}

static inline uint64_t zvd_moire_get_pass_hash(const char *passphrase) {
    if (passphrase == g_moire_cached_pass_ptr && g_moire_cache_valid) {
        return g_moire_cached_pass_hash;
    }
    size_t plen = (passphrase == g_moire_cached_pass_ptr && g_moire_cached_pass_len > 0U)
        ? g_moire_cached_pass_len
        : strlen(passphrase);
    uint64_t h = zvd_fast_hash64((const uint8_t *)passphrase, plen);
    g_moire_cached_pass_ptr = passphrase;
    g_moire_cached_pass_len = plen;
    return h;
}

static void zvd_moire_ensure_synth_cache(uint64_t p_hash, const char *passphrase, size_t block_index) {
    size_t slot_idx = block_index & (ZVD_MOIRE_SYNTH_SLOTS - 1U);
    ZVD_MoireSynthSlot *slot = &g_moire_synth_ring[slot_idx];

    if (slot->valid &&
        slot->pass_hash == p_hash &&
        slot->block_index == block_index) {
        g_moire_active_synth_120 = slot->synth_120;
        g_moire_cache_valid = true;
        g_moire_cached_pass_hash = p_hash;
        g_moire_cached_block_index = block_index;
        return;
    }

    ZVD_BiCore120D core;
    zvd_bicore_init_from_key(&core, 0, passphrase);

    int dynamic_step = (int)((float)core.step_deg / 3.0f);
    if (dynamic_step < 1) dynamic_step = 1;
    size_t steps = (block_index + 1U) % 360U;
    int total_shift = (int)((steps * (size_t)dynamic_step) % 360U);
    core.angle_deg_a = (core.angle_deg_a + total_shift) % 360;
    core.angle_deg_b = (core.angle_deg_b - total_shift + 360) % 360;

    alignas(64) float collapsed[ZVD_DIM_120];
    for (int j = 0; j < ZVD_DIM_120; j++) {
        uint64_t val = p_hash ^ (block_index * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)j * 2654435761ULL);
        collapsed[j] = (float)(val & 0xFFU);
    }
    zvd_enterprise_synthesis_120d(collapsed, &core, slot->synth_120);
    memcpy(g_moire_cached_synth_120, slot->synth_120, sizeof(g_moire_cached_synth_120));

    slot->valid = true;
    slot->pass_hash = p_hash;
    slot->block_index = block_index;
    g_moire_active_synth_120 = slot->synth_120;
    g_moire_cache_valid = true;
    g_moire_cached_pass_hash = p_hash;
    g_moire_cached_block_index = block_index;
}

static inline void zvd_swap_u8(uint8_t *a, uint8_t *b) {
    uint8_t t = *a;
    *a = *b;
    *b = t;
}

/* Factoradic / Lehmer code permutation over S5 (5! = 120) with bases 4!=24, 3!=6, 2!=2, 1!=1 */
static inline void zvd_lehmer_s5_apply_pentad(uint8_t p[5], uint32_t code120, bool inverse) {
    uint32_t row = code120 % 120U;
    uint32_t d4 = row / 24U;          /* in 0..4 */
    uint32_t rem24 = row % 24U;
    uint32_t d3 = rem24 / 6U;          /* in 0..3 */
    uint32_t rem6 = rem24 % 6U;
    uint32_t d2 = rem6 / 2U;           /* in 0..2 */
    uint32_t d1 = rem6 % 2U;           /* in 0..1 */

    if (!inverse) {
        if (d4 > 0U) zvd_swap_u8(&p[4], &p[4U - d4]);
        if (d3 > 0U) zvd_swap_u8(&p[3], &p[3U - d3]);
        if (d2 > 0U) zvd_swap_u8(&p[2], &p[2U - d2]);
        if (d1 > 0U) zvd_swap_u8(&p[1], &p[1U - d1]);
    } else {
        if (d1 > 0U) zvd_swap_u8(&p[1], &p[1U - d1]);
        if (d2 > 0U) zvd_swap_u8(&p[2], &p[2U - d2]);
        if (d3 > 0U) zvd_swap_u8(&p[3], &p[3U - d3]);
        if (d4 > 0U) zvd_swap_u8(&p[4], &p[4U - d4]);
    }
}

static void zvd_factorial_s5_permute_chunk(
    uint8_t * restrict chunk,
    size_t chunk_len,
    uint64_t p_hash,
    size_t block_index,
    size_t abs_chunk_offset,
    bool inverse
) {
    size_t full_pentads = chunk_len / 5U;
    if (full_pentads == 0U) return;

    uint32_t perm_row = (uint32_t)((p_hash + (uint64_t)block_index * 37ULL + (uint64_t)(abs_chunk_offset / 5U)) % 120ULL);

    for (size_t p = 0U; p < full_pentads; p++) {
        uint8_t pent[5] = {
            chunk[p * 5U + 0U],
            chunk[p * 5U + 1U],
            chunk[p * 5U + 2U],
            chunk[p * 5U + 3U],
            chunk[p * 5U + 4U]
        };
        zvd_lehmer_s5_apply_pentad(pent, perm_row, inverse);
        chunk[p * 5U + 0U] = pent[0];
        chunk[p * 5U + 1U] = pent[1];
        chunk[p * 5U + 2U] = pent[2];
        chunk[p * 5U + 3U] = pent[3];
        chunk[p * 5U + 4U] = pent[4];

        perm_row++;
        if (perm_row >= 120U) {
            perm_row = 0U;
        }
    }
}

void zvd_bicore_init_from_key(ZVD_BiCore120D * restrict core, int tid, const char *passphrase) {
    if (!core || !passphrase) return;
    int mid = ZVD_CUBE / 2;
    for (int x = 0; x < ZVD_CUBE; x++) {
        for (int y = 0; y < ZVD_CUBE; y++) {
            int idx = x * ZVD_CUBE + y;
            if (x == mid && y == mid) {
                core->matrix_a[idx] = 0; core->matrix_b[idx] = 0;
            } else if ((x + y) % 2 == 0) {
                core->matrix_a[idx] = 1; core->matrix_b[idx] = -1;
            } else {
                core->matrix_a[idx] = -1; core->matrix_b[idx] = 1;
            }
        }
    }
    uint64_t p_hash = zvd_fast_hash64((const uint8_t*)passphrase, strlen(passphrase));
    core->angle_deg_a = (int)((p_hash + (uint64_t)(tid * 37)) % 360);
    core->angle_deg_b = (int)(((p_hash >> 8) + (uint64_t)(tid * 53)) % 360);
    core->step_deg = (int)(3 + (p_hash % 17));
}

/* =====================================================================
 * END OF SUBSECTION 3A1
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 3A2: 120D MOIRE SPN PIPE & CODEC 3-4-5 STREAM
 * ===================================================================== */

void zvd_120d_moire_crypt_buffer(uint8_t *buffer, size_t len, const char *passphrase, size_t block_index, bool encrypt) {
    if (!buffer || len == 0 || !passphrase) return;
    zvd_ensure_luts();

    uint64_t p_hash = zvd_moire_get_pass_hash(passphrase);
    zvd_moire_ensure_synth_cache(p_hash, passphrase, block_index);
    const int8_t * restrict synth = g_moire_active_synth_120 ? g_moire_active_synth_120 : g_moire_cached_synth_120;

    size_t pipe_cap = (len < (size_t)ZVD_MOIRE_PIPE_BYTES) ? len : (size_t)ZVD_MOIRE_PIPE_BYTES;
    alignas(64) uint8_t mul_base[ZVD_MOIRE_PIPE_BYTES];
    alignas(64) uint8_t inv_base[ZVD_MOIRE_PIPE_BYTES];
    alignas(64) uint8_t xor_base[ZVD_MOIRE_PIPE_BYTES];

    for (size_t i = 0U; i < pipe_cap; i++) {
        uint8_t m = 1U, im = 1U, xm = 0U;
        zvd_moire_step_params(synth, i, 0U, true, !encrypt, &m, &im, &xm);
        mul_base[i] = m;
        inv_base[i] = im;
        xor_base[i] = xm;
    }

    size_t pos = 0U;
    size_t pipe_index = 0U;

    while (pos < len) {
        size_t chunk_len = len - pos;
        if (chunk_len > (size_t)ZVD_MOIRE_PIPE_BYTES) {
            chunk_len = (size_t)ZVD_MOIRE_PIPE_BYTES;
        }

        uint8_t pipe_salt = (uint8_t)(pipe_index * 131U);
        uint8_t * restrict dst = buffer + pos;
        size_t full_rows = chunk_len / ZVD_MOIRE_NUM_LANES;
        size_t rem = chunk_len % ZVD_MOIRE_NUM_LANES;
        size_t full_bytes = full_rows * ZVD_MOIRE_NUM_LANES;

        if (encrypt) {
            /* Pass 1: fused SBOX + mul + xor + forward 16-lane cascade + factorial quad-mix + left-to-right register mix */
            alignas(64) uint8_t acc[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
            for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                acc[lane] = (uint8_t)(xor_base[lane] ^ pipe_salt);
            }

            for (size_t row = 0U; row < full_rows; row++) {
                size_t base = row * ZVD_MOIRE_NUM_LANES;
                uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t idx = base + lane;
                    uint8_t b = ZVD_POLY345_SBOX[dst[idx]];
                    uint8_t x_mask = (uint8_t)(xor_base[idx] ^ pipe_salt);
                    uint8_t y = (uint8_t)((b * mul_base[idx]) ^ x_mask);
                    uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(y ^ acc[lane])];
                    acc[lane] = v;
                    row_vec[lane] = v;
                }
                /* Factorial 4-element register rotation within 16-byte row */
                for (size_t q = 0U; q < ZVD_MOIRE_NUM_LANES; q += 4U) {
                    uint8_t t0 = row_vec[q + 0U];
                    row_vec[q + 0U] = (uint8_t)(row_vec[q + 1U] ^ 0x18U); /* 24 = 4! */
                    row_vec[q + 1U] = (uint8_t)(row_vec[q + 2U] ^ 0x06U); /* 6  = 3! */
                    row_vec[q + 2U] = (uint8_t)(row_vec[q + 3U] ^ 0x02U); /* 2  = 2! */
                    row_vec[q + 3U] = (uint8_t)(t0 ^ 0x01U);             /* 1  = 1! */
                }
                /* Left-to-right cross-lane mix in registers */
                for (size_t lane = 1U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    row_vec[lane] = ZVD_POLY345_SBOX[(uint8_t)(row_vec[lane] ^ row_vec[lane - 1U])];
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    dst[base + lane] = row_vec[lane];
                }
            }

            for (size_t lane = 0U; lane < rem; lane++) {
                size_t idx = full_bytes + lane;
                uint8_t b = ZVD_POLY345_SBOX[dst[idx]];
                uint8_t x_mask = (uint8_t)(xor_base[idx] ^ pipe_salt);
                uint8_t y = (uint8_t)((b * mul_base[idx]) ^ x_mask);
                uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(y ^ acc[lane])];
                acc[lane] = v;
                dst[idx] = v;
            }

            /* Pass 2: reverse 16-lane cascade + right-to-left register mix + Lehmer factoradic S5 permutation */
            if (rem > 0U) {
                for (size_t lane = 0U; lane < rem; lane++) {
                    size_t idx = full_bytes + lane;
                    uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(dst[idx] ^ mul_base[idx])];
                    acc[lane] = v;
                    dst[idx] = v;
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = rem; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t last_idx = (full_rows > 0U) ? ((full_rows - 1U) * ZVD_MOIRE_NUM_LANES + lane) : lane;
                    acc[lane] = mul_base[last_idx];
                }
                for (size_t row = full_rows; row > 0U; row--) {
                    size_t base = (row - 1U) * ZVD_MOIRE_NUM_LANES;
                    uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(dst[base + lane] ^ acc[lane])];
                        acc[lane] = v;
                        row_vec[lane] = v;
                    }
                    /* Right-to-left cross-lane mix in registers */
                    for (size_t lane = ZVD_MOIRE_NUM_LANES - 2U; ; lane--) {
                        row_vec[lane] = ZVD_POLY345_SBOX[(uint8_t)(row_vec[lane] ^ row_vec[lane + 1U])];
                        if (lane == 0U) break;
                    }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        dst[base + lane] = row_vec[lane];
                    }
                }
            } else if (full_rows > 0U) {
                size_t last_base = (full_rows - 1U) * ZVD_MOIRE_NUM_LANES;
                uint8_t last_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t last_idx = last_base + lane;
                    uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(dst[last_idx] ^ mul_base[last_idx])];
                    acc[lane] = v;
                    last_vec[lane] = v;
                }
                for (size_t lane = ZVD_MOIRE_NUM_LANES - 2U; ; lane--) {
                    last_vec[lane] = ZVD_POLY345_SBOX[(uint8_t)(last_vec[lane] ^ last_vec[lane + 1U])];
                    if (lane == 0U) break;
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    dst[last_base + lane] = last_vec[lane];
                }

                for (size_t row = full_rows - 1U; row > 0U; row--) {
                    size_t base = (row - 1U) * ZVD_MOIRE_NUM_LANES;
                    uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        uint8_t v = ZVD_POLY345_SBOX[(uint8_t)(dst[base + lane] ^ acc[lane])];
                        acc[lane] = v;
                        row_vec[lane] = v;
                    }
                    for (size_t lane = ZVD_MOIRE_NUM_LANES - 2U; ; lane--) {
                        row_vec[lane] = ZVD_POLY345_SBOX[(uint8_t)(row_vec[lane] ^ row_vec[lane + 1U])];
                        if (lane == 0U) break;
                    }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        dst[base + lane] = row_vec[lane];
                    }
                }
            }

            zvd_factorial_s5_permute_chunk(dst, chunk_len, p_hash, block_index, pos, false);
        } else {
            /* Inverse pass 2: inverse Lehmer factoradic S5 permutation + undo right-to-left mix + inverse reverse cascade */
            zvd_factorial_s5_permute_chunk(dst, chunk_len, p_hash, block_index, pos, true);

            alignas(64) uint8_t prev_c[16];
            if (rem > 0U) {
                for (size_t lane = 0U; lane < rem; lane++) {
                    size_t idx = full_bytes + lane;
                    uint8_t c_val = dst[idx];
                    dst[idx] = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ mul_base[idx]);
                    prev_c[lane] = c_val;
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = rem; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t last_idx = (full_rows > 0U) ? ((full_rows - 1U) * ZVD_MOIRE_NUM_LANES + lane) : lane;
                    prev_c[lane] = mul_base[last_idx];
                }
                for (size_t row = full_rows; row > 0U; row--) {
                    size_t base = (row - 1U) * ZVD_MOIRE_NUM_LANES;
                    uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        row_vec[lane] = dst[base + lane];
                    }
                    /* Undo right-to-left mix in registers */
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES - 1U; lane++) {
                        row_vec[lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[row_vec[lane]] ^ row_vec[lane + 1U]);
                    }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        uint8_t c_val = row_vec[lane];
                        dst[base + lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ prev_c[lane]);
                        prev_c[lane] = c_val;
                    }
                }
            } else if (full_rows > 0U) {
                size_t last_base = (full_rows - 1U) * ZVD_MOIRE_NUM_LANES;
                uint8_t last_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    last_vec[lane] = dst[last_base + lane];
                }
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES - 1U; lane++) {
                    last_vec[lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[last_vec[lane]] ^ last_vec[lane + 1U]);
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t last_idx = last_base + lane;
                    uint8_t c_val = last_vec[lane];
                    dst[last_idx] = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ mul_base[last_idx]);
                    prev_c[lane] = c_val;
                }

                for (size_t row = full_rows - 1U; row > 0U; row--) {
                    size_t base = (row - 1U) * ZVD_MOIRE_NUM_LANES;
                    uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        row_vec[lane] = dst[base + lane];
                    }
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES - 1U; lane++) {
                        row_vec[lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[row_vec[lane]] ^ row_vec[lane + 1U]);
                    }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                    for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                        uint8_t c_val = row_vec[lane];
                        dst[base + lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ prev_c[lane]);
                        prev_c[lane] = c_val;
                    }
                }
            }

            /* Inverse pass 1: undo left-to-right mix + undo factorial 4-step rotation + inverse forward cascade + inv_mul + INV_SBOX */
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
            for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                prev_c[lane] = (uint8_t)(xor_base[lane] ^ pipe_salt);
            }

            for (size_t row = 0U; row < full_rows; row++) {
                size_t base = row * ZVD_MOIRE_NUM_LANES;
                uint8_t row_vec[16];
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    row_vec[lane] = dst[base + lane];
                }
                /* Undo left-to-right cross-lane mix in registers */
                for (size_t lane = ZVD_MOIRE_NUM_LANES - 1U; lane > 0U; lane--) {
                    row_vec[lane] = (uint8_t)(ZVD_POLY345_INV_SBOX[row_vec[lane]] ^ row_vec[lane - 1U]);
                }
                /* Undo factorial 4-element register rotation */
                for (size_t q = 0U; q < ZVD_MOIRE_NUM_LANES; q += 4U) {
                    uint8_t r0 = (uint8_t)(row_vec[q + 0U] ^ 0x18U);
                    uint8_t r1 = (uint8_t)(row_vec[q + 1U] ^ 0x06U);
                    uint8_t r2 = (uint8_t)(row_vec[q + 2U] ^ 0x02U);
                    uint8_t r3 = (uint8_t)(row_vec[q + 3U] ^ 0x01U);
                    row_vec[q + 0U] = r3;
                    row_vec[q + 1U] = r0;
                    row_vec[q + 2U] = r1;
                    row_vec[q + 3U] = r2;
                }
#if defined(__GNUC__)
#pragma GCC ivdep
#endif
                for (size_t lane = 0U; lane < ZVD_MOIRE_NUM_LANES; lane++) {
                    size_t idx = base + lane;
                    uint8_t c_val = row_vec[lane];
                    uint8_t y = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ prev_c[lane]);
                    prev_c[lane] = c_val;
                    uint8_t x_mask = (uint8_t)(xor_base[idx] ^ pipe_salt);
                    uint8_t b = (uint8_t)((y ^ x_mask) * inv_base[idx]);
                    dst[idx] = ZVD_POLY345_INV_SBOX[b];
                }
            }

            for (size_t lane = 0U; lane < rem; lane++) {
                size_t idx = full_bytes + lane;
                uint8_t c_val = dst[idx];
                uint8_t y = (uint8_t)(ZVD_POLY345_INV_SBOX[c_val] ^ prev_c[lane]);
                prev_c[lane] = c_val;
                uint8_t x_mask = (uint8_t)(xor_base[idx] ^ pipe_salt);
                uint8_t b = (uint8_t)((y ^ x_mask) * inv_base[idx]);
                dst[idx] = ZVD_POLY345_INV_SBOX[b];
            }
        }

        pos += chunk_len;
        pipe_index++;
    }
}

ZVD_Monolith334* zvd_codec345_encode_stream(const uint8_t *payload, size_t payload_len, size_t *out_num_monoliths) {
    if (!payload || !out_num_monoliths) return NULL;
    if ((uint64_t)payload_len > UINT64_MAX - 12ULL) return NULL;

    uint64_t len64 = (uint64_t)payload_len;
    size_t header_len = 12U;
    size_t total_stream_len = header_len + payload_len;
    if (total_stream_len > SIZE_MAX - (size_t)ZVD_MONOLITH_SIZE + 1U) return NULL;

    size_t num_cubes = (total_stream_len + (size_t)ZVD_MONOLITH_SIZE - 1U) / (size_t)ZVD_MONOLITH_SIZE;
    if (num_cubes == 0U || num_cubes > SIZE_MAX / sizeof(ZVD_Monolith334)) return NULL;

    ZVD_Monolith334 *monoliths = (ZVD_Monolith334 *)calloc(num_cubes, sizeof(ZVD_Monolith334));
    if (!monoliths) return NULL;

    uint8_t *raw_cubes = (uint8_t *)monoliths;
    memcpy(raw_cubes, &len64, 8);
    memcpy(raw_cubes + 8, "data", 4);
    if (payload_len > 0U) {
        memcpy(raw_cubes + 12, payload, payload_len);
    }

    for (size_t i = 0; i < num_cubes; i++) {
        zvd_120d_moire_crypt_buffer((uint8_t *)&monoliths[i], ZVD_MONOLITH_SIZE, "ZVD-CODEC-345", i, true);
    }

    *out_num_monoliths = num_cubes;
    return monoliths;
}

uint8_t* zvd_codec345_decode_stream(const ZVD_Monolith334 *monoliths, size_t num_monoliths, size_t *out_payload_len, bool *out_bit_perfect) {
    if (!monoliths || num_monoliths == 0 || !out_payload_len) return NULL;

    if (num_monoliths > SIZE_MAX / ZVD_MONOLITH_SIZE) {
        if (out_bit_perfect) *out_bit_perfect = false;
        return NULL;
    }

    size_t total_stream_len = num_monoliths * ZVD_MONOLITH_SIZE;
    uint8_t *full_stream = (uint8_t *)malloc(total_stream_len);
    if (!full_stream) return NULL;

    for (size_t i = 0; i < num_monoliths; i++) {
        ZVD_Monolith334 block = monoliths[i];
        zvd_120d_moire_crypt_buffer((uint8_t*)&block, ZVD_MONOLITH_SIZE, "ZVD-CODEC-345", i, false);
        memcpy(full_stream + (i * ZVD_MONOLITH_SIZE), &block, ZVD_MONOLITH_SIZE);
    }

    if (total_stream_len < 12 || memcmp(full_stream + 8, "data", 4) != 0) {
        free(full_stream);
        if (out_bit_perfect) *out_bit_perfect = false;
        return NULL;
    }

    uint64_t orig_len = 0;
    memcpy(&orig_len, full_stream, 8);

    if (orig_len > (uint64_t)(total_stream_len - 12) || orig_len > (uint64_t)SIZE_MAX) {
        free(full_stream);
        if (out_bit_perfect) *out_bit_perfect = false;
        return NULL;
    }

    uint8_t *payload = (uint8_t *)malloc((size_t)orig_len);
    if (!payload) {
        free(full_stream);
        return NULL;
    }
    memcpy(payload, full_stream + 12, (size_t)orig_len);
    free(full_stream);

    *out_payload_len = (size_t)orig_len;
    if (out_bit_perfect) *out_bit_perfect = true;
    return payload;
}

/* =====================================================================
 * END OF SUBSECTION 3A2
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 3B: ZVDO HUYGENS OPTICS, OPENMP BATCHER & UDP GATEWAY
 * ===================================================================== */

static inline uint64_t zvd_huygens_optic_channel_wave(uint16_t src_rack, uint16_t dst_rack) {
    size_t idx_a = ((size_t)src_rack * 12U) % (size_t)ZVD_DIM_120;
    size_t idx_b = ((size_t)dst_rack * 24U) % (size_t)ZVD_DIM_120;

    int64_t w_a = (int64_t)ZVD_ICOSA_WAVE_Q15[idx_a];
    int64_t w_b = (int64_t)ZVD_ICOSA_WAVE_Q15[idx_b];

    uint64_t sum_u  = (uint64_t)(w_a + w_b);
    uint64_t diff_u = (uint64_t)(w_a - w_b);

    return (sum_u * 0x9E3779B97F4A7C15ULL) ^ (diff_u * 0xBF58476D1CE4E5B9ULL);
}

bool zvd_optic_frame_pack(
    uint16_t src_rack,
    uint16_t dst_rack,
    const uint8_t *payload,
    size_t payload_len,
    const char *passphrase,
    uint8_t *out_buf,
    size_t out_buf_cap,
    size_t *out_size
) {
    if (!out_buf || !out_size) return false;
    if (payload_len > 0U && !payload) return false;
    if (payload_len > (size_t)ZVD_OPTIC_LEN_MASK) return false;

    zvd_ensure_luts();

    const size_t hdr_size = sizeof(ZVD_OpticDatacenterHeader);
    if (out_buf_cap < hdr_size) return false;

    alignas(64) uint8_t comp_scratch[ZVD_OPTIC_MAX_BLOCK_BYTES + 1024U];
    const uint8_t *frame_body = payload;
    size_t body_len = payload_len;
    bool compressed = false;

    if (payload_len >= (ZVD_LZ4_MIN_MATCH + 2U) && payload_len <= ZVD_OPTIC_MAX_BLOCK_BYTES) {
        double ent = zvd_shannon_entropy(payload, payload_len);
        if (ent < ZVD_ENTROPY_BYPASS_THRESHOLD) {
            size_t c_len = zvd_lz4_compress_block_stack(payload, payload_len, comp_scratch, sizeof(comp_scratch));
            if (c_len > 0U && c_len < payload_len) {
                frame_body = comp_scratch;
                body_len = c_len;
                compressed = true;
            }
        }
    }

    if (body_len > out_buf_cap - hdr_size) {
        return false;
    }

    if (body_len > 0U) {
        memcpy(out_buf + hdr_size, frame_body, body_len);
        if (passphrase && passphrase[0] != '\0') {
            zvd_120d_moire_crypt_buffer(out_buf + hdr_size, body_len, passphrase, (size_t)src_rack ^ (size_t)dst_rack, true);
        }
    }

    uint32_t flags_and_len = (uint32_t)body_len;
    if (compressed) {
        flags_and_len |= ZVD_OPTIC_FLAG_COMPRESSED;
    }

    uint64_t body_hash = zvd_fast_hash64(out_buf + hdr_size, body_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack);

    ZVD_OpticDatacenterHeader hdr;
    memcpy(hdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN);
    hdr.source_rack_id = src_rack;
    hdr.target_rack_id = dst_rack;
    hdr.optic_payload_len = flags_and_len;
    hdr.optical_channel_hash = body_hash ^ channel_wave;

    memcpy(out_buf, &hdr, hdr_size);
    *out_size = hdr_size + body_len;
    return true;
}

bool zvd_optic_frame_unpack(
    const uint8_t *packet,
    size_t packet_size,
    const char *passphrase,
    uint8_t *out_payload,
    size_t out_cap,
    uint16_t *src_rack,
    uint16_t *dst_rack,
    size_t *payload_len,
    bool *bit_perfect
) {
    if (bit_perfect) *bit_perfect = false;
    const size_t hdr_size = sizeof(ZVD_OpticDatacenterHeader);
    if (!packet || packet_size < hdr_size) return false;

    zvd_ensure_luts();

    ZVD_OpticDatacenterHeader hdr;
    memcpy(&hdr, packet, hdr_size);

    if (memcmp(hdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN) != 0) {
        return false;
    }

    size_t body_len = (size_t)(hdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);
    bool compressed = (hdr.optic_payload_len & ZVD_OPTIC_FLAG_COMPRESSED) != 0U;

    if (body_len > packet_size - hdr_size) {
        return false;
    }

    const uint8_t *body_ptr = packet + hdr_size;
    uint64_t actual_hash = zvd_fast_hash64(body_ptr, body_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(hdr.source_rack_id, hdr.target_rack_id);
    bool hash_ok = ((actual_hash ^ channel_wave) == hdr.optical_channel_hash);

    alignas(64) uint8_t work_buf[ZVD_OPTIC_MAX_BLOCK_BYTES + 1024U];
    if (body_len > sizeof(work_buf)) {
        return false;
    }
    if (body_len > 0U) {
        memcpy(work_buf, body_ptr, body_len);
        if (passphrase && passphrase[0] != '\0') {
            zvd_120d_moire_crypt_buffer(work_buf, body_len, passphrase, (size_t)hdr.source_rack_id ^ (size_t)hdr.target_rack_id, false);
        }
    }

    size_t final_len = 0U;
    if (compressed) {
        if (!out_payload || out_cap == 0U) return false;
        if (!zvd_lz4_decompress_block_safe(work_buf, body_len, out_payload, out_cap, &final_len)) {
            return false;
        }
    } else {
        final_len = body_len;
        if (final_len > 0U) {
            if (!out_payload || out_cap < final_len) return false;
            memcpy(out_payload, work_buf, final_len);
        }
    }

    if (src_rack) *src_rack = hdr.source_rack_id;
    if (dst_rack) *dst_rack = hdr.target_rack_id;
    if (payload_len) *payload_len = final_len;
    if (bit_perfect) *bit_perfect = hash_ok;
    return true;
}

/* =====================================================================
 * NODE PIPELINE & OPENMP BATCH PROCESSOR (Factorial Single-Pass)
 * ===================================================================== */

bool zvd_node_ingest_monolith_only(
    const uint8_t * restrict raw_data,
    size_t len,
    ZVD_BiCore120D * restrict bi_core,
    ZVD_DatacenterPacket * restrict out_pkt
) {
    if (!out_pkt || !raw_data || !bi_core) return false;
    memset(out_pkt, 0, sizeof(ZVD_DatacenterPacket));
    out_pkt->original_size = len;
    out_pkt->fast_hash64 = zvd_fast_hash64(raw_data, len);

    size_t ent_len = (len <= 512U) ? len : 512U;
    out_pkt->entropy = zvd_shannon_entropy(raw_data, ent_len);
    zvd_bicore_update_rotation(bi_core, out_pkt->entropy);

    alignas(64) float collapsed[ZVD_DIM_120];
    zvd_stride_collapse_to_120(raw_data, len, collapsed);

    alignas(64) int8_t synth_120[ZVD_DIM_120];
    zvd_enterprise_synthesis_120d(collapsed, bi_core, synth_120);

    out_pkt->gl_invariant = zvd_godel_lukasiewicz_reduce(synth_120);

    ZVD_RashomonAudit audit;
    zvd_rashomon_audit_120d(synth_120, &audit);
    out_pkt->risk_index = audit.risk_index;

    ZVD_TetraCube120D cube;
    zvd_project_120d_to_dual_cube(synth_120, &cube);
    out_pkt->dual_asymmetry = zvd_verify_dual_symmetry(&cube);
    zvd_cube_pack_monolith(&cube, &out_pkt->monolith);

    out_pkt->compression_ratio = (double)len / (double)ZVD_MONOLITH_SIZE;
    return true;
}

size_t zvd_fabric_process_batch_mt(
    const uint8_t * restrict batch_buffer,
    const size_t * restrict packet_lens,
    size_t packet_size_fallback,
    size_t num_packets,
    ZVD_Monolith334 * restrict out_monoliths,
    uint64_t * restrict out_hashes
) {
    if (!batch_buffer || !out_monoliths || !out_hashes || num_packets == 0) return 0;
    size_t processed_count = 0;

    size_t stack_offsets[4096];
    size_t *dynamic_offsets = NULL;
    size_t *offsets = stack_offsets;

    if (num_packets > 4096) {
        dynamic_offsets = (size_t *)malloc(num_packets * sizeof(size_t));
        if (!dynamic_offsets) return 0;
        offsets = dynamic_offsets;
    }

    if (packet_lens) {
        size_t running_off = 0;
        for (size_t i = 0; i < num_packets; i++) {
            if (packet_lens[i] > SIZE_MAX - running_off) {
                free(dynamic_offsets);
                return 0;
            }
            offsets[i] = running_off;
            running_off += packet_lens[i];
        }
    } else {
        if (packet_size_fallback > 0 && num_packets > SIZE_MAX / packet_size_fallback) {
            free(dynamic_offsets);
            return 0;
        }
        for (size_t i = 0; i < num_packets; i++) {
            offsets[i] = i * packet_size_fallback;
        }
    }

#pragma omp parallel
    {
#ifdef _OPENMP
        (void)omp_get_thread_num();
#endif
        ZVD_BiCore120D local_core;
        zvd_bicore_init(&local_core, 0, 1);

#pragma omp for schedule(static) reduction(+:processed_count)
        for (int64_t i = 0; i < (int64_t)num_packets; i++) {
            size_t idx = (size_t)i;
            size_t curr_len = packet_lens ? packet_lens[idx] : packet_size_fallback;
            size_t offset = offsets[idx];

            const uint8_t *pkt_data = batch_buffer + offset;
            ZVD_DatacenterPacket pkt;
            if (zvd_node_ingest_monolith_only(pkt_data, curr_len, &local_core, &pkt)) {
                out_monoliths[idx] = pkt.monolith;
                out_hashes[idx] = pkt.fast_hash64;
                processed_count++;
            }
        }
    }

    if (dynamic_offsets) {
        free(dynamic_offsets);
    }
    return processed_count;
}

/* =====================================================================
 * INTEGRATED EDGE GATEWAY MODE (NETWORK ROUTER & PROXY)
 * ===================================================================== */

static volatile sig_atomic_t g_gateway_running = 1;

#if defined(__GNUC__) || defined(__clang__)
__attribute__((unused))
#endif
static void handle_gateway_signal(int sig) {
    (void)sig;
    g_gateway_running = 0;
#if defined(__cplusplus)
    g_zvd_global_shutdown.store(true, std::memory_order_release);
#endif
}

#if defined(__cplusplus)
static inline bool zvd_gateway_should_run(void) {
    return g_gateway_running && !g_zvd_global_shutdown.load(std::memory_order_acquire);
}
#else
static inline bool zvd_gateway_should_run(void) {
    return g_gateway_running != 0;
}
#endif

void run_gateway_mode(int listen_port, const char *target_ip, int target_port) {
#ifdef _WIN32
    fprintf(stderr, "[!] Gateway mode is optimized and supported on Linux/POSIX socket environments.\n");
    (void)listen_port; (void)target_ip; (void)target_port;
    return;
#else
    if (!target_ip) {
        fprintf(stderr, "[!] Target IP is NULL\n");
        return;
    }

    const char *master_key = getenv("ZVD_MASTER_KEY");
    if (!master_key) master_key = ZVD_DEFAULT_MASTER_KEY;

    uint16_t src_rack = zvd_core_parse_u16_env("ZVD_SRC_RACK", 101U);
    uint16_t dst_rack = zvd_core_parse_u16_env("ZVD_DST_RACK", 202U);

#if !defined(ZVD_NO_MAIN) || (ZVD_NO_MAIN == 0)
    signal(SIGINT, handle_gateway_signal);
    signal(SIGTERM, handle_gateway_signal);
#endif

    zvd_ensure_luts();

    int sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd < 0) { perror("socket"); return; }

    int opt = 1;
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(sockfd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    struct sockaddr_in servaddr;
    memset(&servaddr, 0, sizeof(servaddr));
    servaddr.sin_family = AF_INET;
    servaddr.sin_addr.s_addr = INADDR_ANY;
    servaddr.sin_port = htons((uint16_t)listen_port);

    if (bind(sockfd, (struct sockaddr *)&servaddr, sizeof(servaddr)) < 0) {
        perror("bind"); close(sockfd); return;
    }

    int flags = fcntl(sockfd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);
    }

    struct sockaddr_in target_addr;
    memset(&target_addr, 0, sizeof(target_addr));
    target_addr.sin_family = AF_INET;
    target_addr.sin_port = htons((uint16_t)target_port);
    if (inet_pton(AF_INET, target_ip, &target_addr.sin_addr) != 1) {
        fprintf(stderr, "[!] Invalid target IPv4 address: %s\n", target_ip);
        close(sockfd);
        return;
    }

    printf("\n[*] ZVD Lite Edge Gateway running on port %d -> Target %s:%d (Rack %u -> %u)\n",
           listen_port, target_ip, target_port, src_rack, dst_rack);

    size_t max_packet_sz = 9000U;
    size_t batch_in_bytes = (size_t)ZVD_CORE_BATCH_SIZE * max_packet_sz;
    size_t aligned_lens_bytes = (size_t)ZVD_CORE_BATCH_SIZE * sizeof(size_t);
    size_t aligned_out_bytes = (size_t)ZVD_CORE_BATCH_SIZE * sizeof(ZVD_Monolith334);
    size_t aligned_hashes_bytes = (size_t)ZVD_CORE_BATCH_SIZE * sizeof(uint64_t);

    uint8_t *batch_in = (uint8_t *)zvd_aligned_alloc_64(batch_in_bytes);
    size_t *batch_lens = (size_t *)zvd_aligned_alloc_64(aligned_lens_bytes);
    ZVD_Monolith334 *batch_out = (ZVD_Monolith334 *)zvd_aligned_alloc_64(aligned_out_bytes);
    uint64_t *batch_hashes = (uint64_t *)zvd_aligned_alloc_64(aligned_hashes_bytes);
    uint64_t *seen_hashes = (uint64_t *)calloc(ZVD_CORE_DEDUP_RING_SIZE, sizeof(uint64_t));
    uint8_t *seen_valid = (uint8_t *)calloc(ZVD_CORE_DEDUP_RING_SIZE, sizeof(uint8_t));

    if (!batch_in || !batch_lens || !batch_out || !batch_hashes || !seen_hashes || !seen_valid) {
        fprintf(stderr, "[!] Gateway allocation failed\n");
        close(sockfd);
        zvd_aligned_free_64(batch_in);
        zvd_aligned_free_64(batch_lens);
        zvd_aligned_free_64(batch_out);
        zvd_aligned_free_64(batch_hashes);
        free(seen_hashes);
        free(seen_valid);
        return;
    }

    struct timespec idle_sleep;
    idle_sleep.tv_sec = 0;
    idle_sleep.tv_nsec = 1000000L;

    while (zvd_gateway_should_run()) {
        size_t count = 0;
        struct sockaddr_in cliaddr;
        size_t current_batch_bytes = 0;

        memset(batch_hashes, 0, aligned_hashes_bytes);

        while (count < (size_t)ZVD_CORE_BATCH_SIZE) {
            if (current_batch_bytes + max_packet_sz > batch_in_bytes) {
                break;
            }

            socklen_t len = (socklen_t)sizeof(cliaddr);
            ssize_t n = recvfrom(sockfd, batch_in + current_batch_bytes, max_packet_sz, 0,
                                 (struct sockaddr *)&cliaddr, &len);
            if (n < 0) {
                if (errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR) break;
                perror("recvfrom");
                break;
            }

            if (n == 0) {
                break;
            }

            batch_lens[count] = (size_t)n;
            current_batch_bytes += (size_t)n;
            count++;
        }

        if (count == 0) {
            nanosleep(&idle_sleep, NULL);
            continue;
        }

        size_t processed = zvd_fabric_process_batch_mt(batch_in, batch_lens, 0, count, batch_out, batch_hashes);

        for (size_t i = 0; i < processed; i++) {
            uint64_t h = batch_hashes[i];
            size_t ring_idx = (size_t)(h & ((size_t)ZVD_CORE_DEDUP_RING_SIZE - 1U));

            if (seen_valid[ring_idx] && seen_hashes[ring_idx] == h) continue;
            seen_hashes[ring_idx] = h;
            seen_valid[ring_idx] = 1;

            double asymmetry = 0.0;
            if (!zvd_inspect_monolith(&batch_out[i], &asymmetry)) continue;

            alignas(64) uint8_t optic_frame[sizeof(ZVD_OpticDatacenterHeader) + sizeof(ZVD_Monolith334)];
            size_t optic_size = 0;

            if (zvd_optic_frame_pack(
                src_rack, dst_rack,
                (const uint8_t *)&batch_out[i], sizeof(ZVD_Monolith334),
                master_key, optic_frame, sizeof(optic_frame), &optic_size
            )) {
                sendto(sockfd, optic_frame, optic_size, 0,
                       (struct sockaddr *)&target_addr, sizeof(target_addr));
            }
        }
    }

    printf("[*] Shutting down ZVD Lite Edge Gateway...\n");
    zvd_aligned_free_64(batch_in);
    zvd_aligned_free_64(batch_lens);
    zvd_aligned_free_64(batch_out);
    zvd_aligned_free_64(batch_hashes);
    free(seen_hashes);
    free(seen_valid);
    close(sockfd);
#endif
}

/* =====================================================================
 * END OF SUBSECTION 3B
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 3C: MULTI-FRAME ZVDO STREAMING (ANY SIZE)
 * ===================================================================== */

#define ZVD_STREAM_MAGIC               "ZVDM"
#define ZVD_STREAM_MAGIC_LEN           4U

#if defined(_MSC_VER)
#pragma pack(push, 1)
typedef struct {
    char magic[ZVD_STREAM_MAGIC_LEN];
    uint32_t frame_count;
    uint64_t total_raw_bytes;
    uint64_t stream_root_hash64;
} ZVD_OpticStreamHeader;
#pragma pack(pop)
#else
typedef struct __attribute__((packed)) {
    char magic[ZVD_STREAM_MAGIC_LEN];
    uint32_t frame_count;
    uint64_t total_raw_bytes;
    uint64_t stream_root_hash64;
} ZVD_OpticStreamHeader;
#endif

static inline size_t zvd_optic_frame_max_wire_bytes(size_t chunk_len) {
    size_t worst_lz4 = chunk_len + (chunk_len / 255U) + 32U;
    return sizeof(ZVD_OpticDatacenterHeader) + worst_lz4;
}

bool zvd_optic_stream_pack(
    uint16_t src_rack,
    uint16_t dst_rack,
    const uint8_t *payload,
    size_t payload_len,
    const char *passphrase,
    uint8_t *out_buf,
    size_t out_buf_cap,
    size_t *out_size,
    ZVD_Monolith334 *out_root_monolith
) {
    if (!out_buf || !out_size) return false;
    if (payload_len > 0U && !payload) return false;

    zvd_ensure_luts();

    const size_t stream_hdr_sz = sizeof(ZVD_OpticStreamHeader);
    if (out_buf_cap < stream_hdr_sz) return false;

    const size_t max_chunk = (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES;
    size_t frames_sz = (payload_len == 0U) ? 0U : ((payload_len + max_chunk - 1U) / max_chunk);
    if (frames_sz > (size_t)UINT32_MAX) return false;

    size_t pos = stream_hdr_sz;
    size_t src_off = 0U;

    for (size_t f = 0U; f < frames_sz; f++) {
        size_t rem = payload_len - src_off;
        size_t chunk_len = (rem < max_chunk) ? rem : max_chunk;
        size_t max_frame_wire = zvd_optic_frame_max_wire_bytes(chunk_len);

        if (max_frame_wire > out_buf_cap - pos) {
            return false;
        }

        uint16_t phased_src = (uint16_t)((uint32_t)src_rack ^ (uint32_t)(f & 0xFFFFU));
        size_t frame_wire_sz = 0U;

        if (!zvd_optic_frame_pack(
            phased_src,
            dst_rack,
            payload + src_off,
            chunk_len,
            passphrase,
            out_buf + pos,
            out_buf_cap - pos,
            &frame_wire_sz
        )) {
            return false;
        }

        pos += frame_wire_sz;
        src_off += chunk_len;
    }

    uint64_t root_hash = zvd_fast_hash64(payload, payload_len);

    if (out_root_monolith) {
        ZVD_BiCore120D root_core;
        const char *seed_key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
        zvd_bicore_init_from_key(&root_core, (int)(src_rack ^ dst_rack), seed_key);

        ZVD_DatacenterPacket root_pkt;
        if (zvd_node_ingest_monolith_only(payload, payload_len, &root_core, &root_pkt)) {
            *out_root_monolith = root_pkt.monolith;
        } else {
            memset(out_root_monolith, 0, sizeof(ZVD_Monolith334));
        }
    }

    ZVD_OpticStreamHeader shdr;
    memcpy(shdr.magic, ZVD_STREAM_MAGIC, ZVD_STREAM_MAGIC_LEN);
    shdr.frame_count = (uint32_t)frames_sz;
    shdr.total_raw_bytes = (uint64_t)payload_len;
    shdr.stream_root_hash64 = root_hash;

    memcpy(out_buf, &shdr, stream_hdr_sz);
    *out_size = pos;
    return true;
}

bool zvd_optic_stream_unpack(
    const uint8_t *stream_buf,
    size_t stream_size,
    uint16_t src_rack,
    uint16_t dst_rack,
    const char *passphrase,
    uint8_t *out_payload,
    size_t out_cap,
    size_t *out_payload_len,
    bool *bit_perfect
) {
    if (bit_perfect) *bit_perfect = false;
    if (out_payload_len) *out_payload_len = 0U;

    const size_t stream_hdr_sz = sizeof(ZVD_OpticStreamHeader);
    if (!stream_buf || stream_size < stream_hdr_sz) return false;

    zvd_ensure_luts();

    ZVD_OpticStreamHeader shdr;
    memcpy(&shdr, stream_buf, stream_hdr_sz);

    if (memcmp(shdr.magic, ZVD_STREAM_MAGIC, ZVD_STREAM_MAGIC_LEN) != 0) {
        return false;
    }

    if (shdr.total_raw_bytes > (uint64_t)SIZE_MAX) {
        return false;
    }

    size_t total_raw = (size_t)shdr.total_raw_bytes;
    if (total_raw > 0U && (!out_payload || out_cap < total_raw)) {
        return false;
    }

    const size_t max_chunk = (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES;
    size_t expected_frames = (total_raw == 0U) ? 0U : ((total_raw + max_chunk - 1U) / max_chunk);
    if ((size_t)shdr.frame_count != expected_frames) {
        return false;
    }

    size_t pos = stream_hdr_sz;
    size_t dst_off = 0U;
    bool all_frames_ok = true;

    for (size_t f = 0U; f < expected_frames; f++) {
        if (pos + sizeof(ZVD_OpticDatacenterHeader) > stream_size) {
            return false;
        }

        ZVD_OpticDatacenterHeader fhdr;
        memcpy(&fhdr, stream_buf + pos, sizeof(ZVD_OpticDatacenterHeader));
        if (memcmp(fhdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN) != 0) {
            return false;
        }

        size_t f_body_len = (size_t)(fhdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);
        size_t f_wire_len = sizeof(ZVD_OpticDatacenterHeader) + f_body_len;
        if (f_body_len > stream_size - (pos + sizeof(ZVD_OpticDatacenterHeader))) {
            return false;
        }

        size_t rem_raw = total_raw - dst_off;
        size_t expected_chunk = (rem_raw < max_chunk) ? rem_raw : max_chunk;
        size_t unpacked_chunk = 0U;
        bool frame_bit_ok = false;

        if (!zvd_optic_frame_unpack(
            stream_buf + pos,
            f_wire_len,
            passphrase,
            out_payload + dst_off,
            expected_chunk,
            NULL,
            NULL,
            &unpacked_chunk,
            &frame_bit_ok
        )) {
            return false;
        }

        uint16_t expected_phased_src = (uint16_t)((uint32_t)src_rack ^ (uint32_t)(f & 0xFFFFU));
        if (fhdr.source_rack_id != expected_phased_src ||
            fhdr.target_rack_id != dst_rack ||
            unpacked_chunk != expected_chunk ||
            !frame_bit_ok) {
            all_frames_ok = false;
        }

        pos += f_wire_len;
        dst_off += unpacked_chunk;
    }

    if (dst_off != total_raw) {
        return false;
    }

    uint64_t actual_root_hash = zvd_fast_hash64(out_payload, total_raw);
    if (out_payload_len) *out_payload_len = total_raw;
    if (bit_perfect) *bit_perfect = (all_frames_ok && (actual_root_hash == shdr.stream_root_hash64));
    return true;
}

#if !defined(ZVD_NO_MAIN) || (ZVD_NO_MAIN == 0)
int main(int argc, char **argv) {
    int listen_port = (argc > 1) ? atoi(argv[1]) : 9000;
    const char *target_ip = (argc > 2) ? argv[2] : "127.0.0.1";
    int target_port = (argc > 3) ? atoi(argv[3]) : 9001;
    run_gateway_mode(listen_port, target_ip, target_port);
    return 0;
}
#endif

#endif /* ZVD_DATACENTER_NODE_V28_INCLUDED */

/* =====================================================================
 * END OF FILE: 13.12_zvd_datacenter_node_v28_lite.c
 * ===================================================================== */
