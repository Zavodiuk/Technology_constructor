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

#if defined(__cplusplus) && !defined(restrict)
#define restrict __restrict__
#endif

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdalign.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <errno.h>
#include <limits.h>
#include <time.h>
#if defined(__AVX2__)
#include <immintrin.h>
#endif

#ifdef __cplusplus
#include <atomic>
extern std::atomic<bool> g_zvd_global_shutdown;
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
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
#define ZVD_STREAM_MAGIC               "ZVDM"
#define ZVD_STREAM_MAGIC_LEN           4
#define ZVD_ENTROPY_BYPASS_THRESHOLD   7.45

#define ZVD_OPTIC_FLAG_COMPRESSED      0x80000000U
#define ZVD_OPTIC_LEN_MASK             0x7FFFFFFFU
#define ZVD_OPTIC_MAX_BLOCK_BYTES      65536U
#define ZVD_LZ4_HASH_SLOTS             4096U
#define ZVD_LZ4_SMALL_HASH_LOG         10U
#define ZVD_LZ4_SMALL_HASH_SLOTS       1024U
#define ZVD_LZ4_SMALL_THRESHOLD        8192U
#define ZVD_LZ4_MIN_MATCH              4U
#define ZVD_LZ4_MAX_DISTANCE           65535U

#define ZVD_CORE_BATCH_SIZE            64
#define ZVD_CORE_DEDUP_RING_SIZE       4096
#define ZVD_MOIRE_PIPE_BYTES           960U
#define ZVD_MOIRE_NUM_LANES            16U
#define ZVD_MOIRE_SYNTH_SLOTS          64U
#define ZVD_HYPERSCALE_MIN_PACKETS     16U
#define ZVD_HYPERSCALE_MIN_BYTES       65536U
#define ZVD_BATCH_STACK_MAX            4096U

#if defined(__cplusplus)
#define ZVD_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define ZVD_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#else
typedef char zvd_static_assert_dummy[(cond) ? 1 : -1];
#define ZVD_STATIC_ASSERT(cond, msg) ((void)sizeof(zvd_static_assert_dummy))
#endif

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

typedef struct {
    char magic[ZVD_STREAM_MAGIC_LEN];
    uint32_t frame_count;
    uint64_t total_raw_bytes;
    uint64_t stream_root_hash64;
} ZVD_OpticStreamHeader;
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

typedef struct __attribute__((packed)) {
    char magic[ZVD_STREAM_MAGIC_LEN];
    uint32_t frame_count;
    uint64_t total_raw_bytes;
    uint64_t stream_root_hash64;
} ZVD_OpticStreamHeader;
#endif

ZVD_STATIC_ASSERT(sizeof(ZVD_Monolith334) == 334U, "ZVD_Monolith334 must be 334 bytes");
ZVD_STATIC_ASSERT(sizeof(ZVD_OpticDatacenterHeader) == 20U, "ZVD_OpticDatacenterHeader must be 20 bytes");
ZVD_STATIC_ASSERT(sizeof(ZVD_OpticStreamHeader) == 24U, "ZVD_OpticStreamHeader must be 24 bytes");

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
    uint8_t resonance_lock;
    ZVD_Monolith334 monolith;
} ZVD_DatacenterPacket;

/* =====================================================================
 * FORWARD DECLARATIONS (Strict C17 & C++20 compliance)
 * ===================================================================== */
static inline void zvd_init_luts(void) {}
static inline void zvd_ensure_luts(void) {}

static inline int32_t zvd_sin_q12(int deg);
static inline int32_t zvd_cos_q12(int deg);
static inline int16_t zvd_icosa_wave_q15(int h);

void zvd_unpack_base5_triplet(uint8_t code, int8_t out_vals[3]);

uint64_t zvd_fast_hash64(const uint8_t * restrict data, size_t len);
double zvd_shannon_entropy(const uint8_t * restrict data, size_t len);

#if defined(__cplusplus)
inline int8_t zvd_lukasiewicz_clamp(int val);
#else
static inline int8_t zvd_lukasiewicz_clamp(int val);
#endif
int8_t zvd_godel_lukasiewicz_reduce(const int8_t * restrict vec_120);
void zvd_pack_layer_lukasiewicz(const int8_t * restrict layer_500, uint8_t * restrict out_167);
void zvd_cube_pack_monolith(const ZVD_TetraCube120D * restrict cube, ZVD_Monolith334 * restrict out);
bool zvd_inspect_monolith(const ZVD_Monolith334 *monolith, double *out_dual_asymmetry);

int zvd_pythagorean_directive_lock(int val);
void zvd_stride_collapse_to_120(const uint8_t * restrict data, size_t len, float * restrict out_120);
float zvd_enterprise_synthesis_120d(
    const float * restrict collapsed_120,
    const ZVD_BiCore120D * restrict core,
    int8_t * restrict out_vec_120,
    uint8_t * restrict out_resonance_lock
);
void zvd_project_120d_to_dual_cube(const int8_t * restrict vec_120, ZVD_TetraCube120D * restrict out_cube);
void zvd_bicore_init(ZVD_BiCore120D * restrict core, int tid, int step_deg);
void zvd_bicore_init_from_key(ZVD_BiCore120D * restrict core, int tid, const char *passphrase);
void zvd_bicore_update_rotation(ZVD_BiCore120D * restrict core, double entropy);
float zvd_verify_dual_symmetry(const ZVD_TetraCube120D * restrict cube);
void zvd_rashomon_audit_120d(const int8_t * restrict state_120, ZVD_RashomonAudit * restrict out_audit);

void zvd_120d_moire_crypt_buffer(uint8_t *buffer, size_t len, const char *passphrase, size_t block_index, bool encrypt);
ZVD_Monolith334* zvd_codec345_encode_stream(const uint8_t *payload, size_t payload_len, size_t *out_num_monoliths);
uint8_t* zvd_codec345_decode_stream(const ZVD_Monolith334 *monoliths, size_t num_monoliths, size_t *out_payload_len, bool *out_bit_perfect);
ZVD_Monolith334* zvd_codec345_encode_stream_keyed(const uint8_t *payload, size_t payload_len, const char *passphrase, size_t *out_num_monoliths);
uint8_t* zvd_codec345_decode_stream_keyed(const ZVD_Monolith334 *monoliths, size_t num_monoliths, const char *passphrase, size_t *out_payload_len, bool *out_bit_perfect);

bool zvd_optic_frame_pack(uint16_t src_rack, uint16_t dst_rack, const uint8_t *payload, size_t payload_len, const char *passphrase, uint8_t *out_buf, size_t out_buf_cap, size_t *out_size);
bool zvd_optic_frame_unpack(const uint8_t *packet, size_t packet_size, const char *passphrase, uint8_t *out_payload, size_t out_cap, uint16_t *src_rack, uint16_t *dst_rack, size_t *payload_len, bool *bit_perfect);
bool zvd_optic_stream_pack(uint16_t src_rack, uint16_t dst_rack, const uint8_t *payload, size_t payload_len, const char *passphrase, uint8_t *out_buf, size_t out_buf_cap, size_t *out_size, ZVD_Monolith334 *out_root_monolith);
bool zvd_optic_stream_unpack(const uint8_t *stream_buf, size_t stream_size, uint16_t src_rack, uint16_t dst_rack, const char *passphrase, uint8_t *out_payload, size_t out_cap, size_t *out_payload_len, bool *bit_perfect);

bool zvd_node_ingest_monolith_only(const uint8_t * restrict raw_data, size_t len, ZVD_BiCore120D * restrict bi_core, ZVD_DatacenterPacket * restrict out_pkt);
size_t zvd_fabric_process_batch_mt(const uint8_t * restrict batch_buffer, const size_t * restrict packet_lens, size_t packet_size_fallback, size_t num_packets, ZVD_Monolith334 * restrict out_monoliths, uint64_t * restrict out_hashes);
int zvd_detect_cpu_cores(void);
void run_gateway_mode(int listen_port, const char *target_ip, int target_port);
/* =====================================================================
 * SUBSECTION 1: HARDWARE CORE DETECTION & ZERO-LUT ANALYTICAL GEODESICS
 * ===================================================================== */

static const int8_t ZVD_LUT_345[3][4] = {
    {-2, -2, -1, -1},
    {-1,  0,  0,  1},
    { 0,  1,  2,  2}
};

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

void zvd_unpack_base5_triplet(uint8_t code, int8_t out_vals[3]) {
    if (!out_vals) return;
    uint32_t c = (uint32_t)code;
    if (c >= 125U) {
        c -= 125U;
    }
    uint32_t q1 = (c * 205U) >> 10;
    uint32_t d0 = c - ((q1 << 2) + q1);
    uint32_t q2 = (q1 * 205U) >> 10;
    uint32_t d1 = q1 - ((q2 << 2) + q2);
    uint32_t d2 = q2;
    out_vals[0] = (int8_t)((int)d0 - 2);
    out_vals[1] = (int8_t)((int)d1 - 2);
    out_vals[2] = (int8_t)((int)d2 - 2);
}

static inline uint32_t zvd_mod360_u32(int deg) {
    if (deg < 0) {
        uint32_t ud = (uint32_t)(-(deg + 1)) + 1U;
        uint32_t q = (ud * 11651U) >> 22;
        uint32_t rem = ud - (q * 360U);
        while (rem >= 360U) rem -= 360U;
        return (rem == 0U) ? 0U : (360U - rem);
    }
    uint32_t ud = (uint32_t)deg;
    uint32_t q = (ud * 11651U) >> 22;
    uint32_t rem = ud - (q * 360U);
    while (rem >= 360U) rem -= 360U;
    return rem;
}

static inline int32_t zvd_sin_q12(int deg) {
    uint32_t d = zvd_mod360_u32(deg);
    int32_t sign = 1;
    if (d >= 180U) {
        sign = -1;
        d -= 180U;
    }
    if (d == 0U) return 0;
    if (d == 90U) return sign * 4096;

    uint32_t p = d * (180U - d);          /* [1 .. 8100] */
    uint32_t denom = 40500U - p;          /* [32400 .. 40499] */
    /* R0 ~ 2^31 / denom via linear slope around 36450 without '/' */
    uint32_t r = 53024U + (((40500U - denom) * 1630U) >> 10);
    /* 1 Newton-Raphson refinement step in Q31: r = r * (2^32 - denom * r) >> 31 */
    uint64_t prod = (uint64_t)denom * (uint64_t)r;
    uint64_t corr = (1ULL << 32) - prod;
    r = (uint32_t)(((uint64_t)r * corr) >> 31);

    uint64_t num = (uint64_t)p << 14;     /* 4 * p * 4096 = p * 16384 */
    int32_t val = (int32_t)((num * (uint64_t)r) >> 31);
    if (val > 4096) val = 4096;
    return sign * val;
}

static inline int32_t zvd_cos_q12(int deg) {
    return zvd_sin_q12(deg + 90);
}

static inline int16_t zvd_icosa_wave_q15(int h) {
    int deg_a = (h * 15) + 180;
    int deg_b = (h * 9) + 144;
    int32_t cw = zvd_cos_q12(deg_a);
    int32_t ccw = zvd_cos_q12(deg_b);
    int32_t coh_q12 = (cw << 1) + ccw;    /* [-12288 .. +12288] */

    /* Base standing wave in Q15: (coh_q12 / 1.5) * 8 = coh_q12 * (16 / 3) */
    int32_t wave_q15 = (coh_q12 * 21845) >> 12;

    /* Constructive phase-resonance gain when |coh_q12| > 7373 (1.8 * 4096) */
    int32_t abs_coh = (coh_q12 >= 0) ? coh_q12 : -coh_q12;
    if (abs_coh > 7373) {
        int32_t excess_q12 = abs_coh - 7373;
        if (excess_q12 > 4915) excess_q12 = 4915;
        int32_t gain_q12 = 4096 + ((excess_q12 * 853) >> 12);
        wave_q15 = (int32_t)(((int64_t)wave_q15 * (int64_t)gain_q12) >> 12);
    }

    if (wave_q15 > 32767) wave_q15 = 32767;
    if (wave_q15 < -32767) wave_q15 = -32767;
    return (int16_t)wave_q15;
}

/* === END OF SUBSECTION 1 === */
/* =====================================================================
 * SUBSECTION 2A: HASHING, 4-BANK Q16 ENTROPY & COMPACT STACK LZ4 CODEC
 * ===================================================================== */

uint64_t zvd_fast_hash64(const uint8_t * restrict data, size_t len) {
    uint64_t h = 0x9E3779B97F4A7C15ULL ^ (uint64_t)len;
    size_t n_blocks = len >> 3;
    const uint8_t *p = data;
    const uint8_t *end = data + (n_blocks << 3);
    for (; p < end; p += 8U) {
        uint64_t w;
        memcpy(&w, p, 8);
        h ^= w;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 31;
    }
    size_t tail_len = len & 7U;
    if (tail_len > 0) {
        uint64_t tail_val = 0;
        memcpy(&tail_val, data + (n_blocks << 3), tail_len);
        h ^= tail_val;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 31;
    }
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= h >> 33;
    return h;
}

static inline int64_t zvd_q16_x_log2_inv_x(uint32_t p_q16) {
    if (p_q16 == 0U || p_q16 >= 65536U) {
        return 0LL;
    }
    const int64_t c1_q16 = 236851LL;
    const int64_t c2_q16 = -298189LL;
    const int64_t c3_q16 = 61338LL;

    int64_t t = (int64_t)p_q16;
    int64_t h2 = c2_q16 + ((c3_q16 * t) >> 16);
    int64_t h1 = c1_q16 + ((h2 * t) >> 16);
    int64_t val_q16 = (h1 * t) >> 16;
    return (val_q16 > 0LL) ? val_q16 : 0LL;
}

double zvd_shannon_entropy(const uint8_t * restrict data, size_t len) {
    if (!data || len == 0U) return 0.0;

    alignas(64) uint32_t c0[256] = {0};
    alignas(64) uint32_t c1[256] = {0};
    alignas(64) uint32_t c2[256] = {0};
    alignas(64) uint32_t c3[256] = {0};

    size_t i = 0U;
    size_t word_end = len & ~(size_t)7U;

    for (; i < word_end; i += 8U) {
        uint64_t w = 0ULL;
        memcpy(&w, data + i, 8U);
        c0[(w >> 0)  & 0xFFU]++;
        c1[(w >> 8)  & 0xFFU]++;
        c2[(w >> 16) & 0xFFU]++;
        c3[(w >> 24) & 0xFFU]++;
        c0[(w >> 32) & 0xFFU]++;
        c1[(w >> 40) & 0xFFU]++;
        c2[(w >> 48) & 0xFFU]++;
        c3[(w >> 56) & 0xFFU]++;
    }

    for (; i < len; i++) {
        c0[data[i]]++;
    }

    int64_t sum_q16 = 0LL;
    const uint64_t ulen = (uint64_t)len;

    if (len == 65536U) {
        for (int b = 0; b < 256; b++) {
            uint32_t c = c0[b] + c1[b] + c2[b] + c3[b];
            if (c == 65536U) {
                return 0.0;
            }
            if (c != 0U) {
                sum_q16 += zvd_q16_x_log2_inv_x(c);
            }
        }
    } else {
        uint64_t inv_len_q48 = (ulen <= (1ULL << 47)) ? ((1ULL << 48) / ulen) : 0ULL;
        for (int b = 0; b < 256; b++) {
            uint64_t c = (uint64_t)c0[b] + (uint64_t)c1[b] + (uint64_t)c2[b] + (uint64_t)c3[b];
            if (c == ulen) {
                return 0.0;
            }
            if (c > 0ULL) {
                uint64_t scaled = (inv_len_q48 != 0ULL) ? ((c * inv_len_q48) >> 32) : ((c << 16) / ulen);
                uint32_t p_q16 = (scaled > 65535ULL) ? 65535U : (uint32_t)scaled;
                sum_q16 += zvd_q16_x_log2_inv_x(p_q16);
            }
        }
    }

    double entropy = (double)sum_q16 * (1.0 / 65536.0);
    if (entropy < 0.0) entropy = 0.0;
    if (entropy > 8.0) entropy = 8.0;
    return entropy;
}

static inline uint32_t zvd_lz4_read32(const uint8_t *p) {
    uint32_t v = 0U;
    memcpy(&v, p, sizeof(uint32_t));
    return v;
}

static inline void zvd_lz4_copy_match_safe(uint8_t *dst, size_t offset, size_t match_len) {
    const uint8_t *src = dst - offset;
    for (size_t k = 0U; k < match_len; k++) {
        dst[k] = src[k];
    }
}

static inline bool zvd_lz4_emit_token(
    uint8_t **op_ptr,
    const uint8_t *dst_end,
    const uint8_t *anchor,
    size_t lit_len,
    size_t match_len,
    uint16_t offset,
    bool has_match
) {
    uint8_t *op = *op_ptr;
    size_t ml_code = (has_match && match_len >= (size_t)ZVD_LZ4_MIN_MATCH)
        ? (match_len - (size_t)ZVD_LZ4_MIN_MATCH)
        : 0U;

    size_t extra_bytes = 1U + lit_len + (has_match ? 2U : 0U);
    if (lit_len >= 15U) {
        extra_bytes += ((lit_len - 15U) / 255U) + 1U;
    }
    if (has_match && ml_code >= 15U) {
        extra_bytes += ((ml_code - 15U) / 255U) + 1U;
    }
    if ((size_t)(dst_end - op) < extra_bytes) {
        return false;
    }

    uint8_t lit_tok = (lit_len < 15U) ? (uint8_t)lit_len : 15U;
    uint8_t ml_tok  = (ml_code < 15U) ? (uint8_t)ml_code : 15U;
    *op++ = (uint8_t)((lit_tok << 4) | ml_tok);

    if (lit_len >= 15U) {
        size_t rem = lit_len - 15U;
        while (rem >= 255U) {
            *op++ = 255U;
            rem -= 255U;
        }
        *op++ = (uint8_t)rem;
    }

    if (lit_len > 0U) {
        memcpy(op, anchor, lit_len);
        op += lit_len;
    }

    if (has_match) {
        *op++ = (uint8_t)(offset & 0xFFU);
        *op++ = (uint8_t)((offset >> 8) & 0xFFU);

        if (ml_code >= 15U) {
            size_t rem = ml_code - 15U;
            while (rem >= 255U) {
                *op++ = 255U;
                rem -= 255U;
            }
            *op++ = (uint8_t)rem;
        }
    }

    *op_ptr = op;
    return true;
}

static inline size_t zvd_lz4_compress_block_stack(
    const uint8_t * restrict src,
    size_t src_len,
    uint8_t * restrict dst,
    size_t dst_cap
) {
    if (!src || !dst || src_len == 0U || dst_cap == 0U) {
        return 0U;
    }
    if (src_len > 65536U) {
        return 0U;
    }

    const bool use_small_hash = (src_len <= (size_t)ZVD_LZ4_SMALL_THRESHOLD);
    const size_t active_slots = use_small_hash
        ? (size_t)ZVD_LZ4_SMALL_HASH_SLOTS
        : (size_t)ZVD_LZ4_HASH_SLOTS;
    const unsigned hash_shift = use_small_hash ? 22U : 20U;
    const uint32_t hash_mask = (uint32_t)(active_slots - 1U);

    alignas(64) uint16_t hash_table[ZVD_LZ4_HASH_SLOTS];
    memset(hash_table, 0, active_slots * sizeof(uint16_t));

    uint8_t *op = dst;
    const uint8_t * const dst_end = dst + dst_cap;
    const uint8_t * const src_end = src + src_len;
    const uint8_t * const mflimit = (src_len > 12U) ? (src_end - 12U) : src;

    size_t ip = 0U;
    size_t anchor = 0U;

    if (src_len >= 13U) {
        while ((src + ip) < mflimit) {
            uint32_t seq = zvd_lz4_read32(src + ip);
            uint32_t h = ((seq * 2654435761U) >> hash_shift) & hash_mask;
            uint16_t ref16 = hash_table[h];
            hash_table[h] = (uint16_t)(((ip + 1U) & 0xFFFFU));

            if (ref16 != 0U) {
                size_t ref_pos = (size_t)(ref16 - 1U);
                if (ref_pos < ip && (ip - ref_pos) <= (size_t)ZVD_LZ4_MAX_DISTANCE) {
                    if (zvd_lz4_read32(src + ref_pos) == seq) {
                        size_t lit_len = ip - anchor;
                        size_t match_len = (size_t)ZVD_LZ4_MIN_MATCH;
                        const size_t max_ml = (size_t)(src_end - (src + ip)) - 5U;
                        while (match_len < max_ml && src[ip + match_len] == src[ref_pos + match_len]) {
                            match_len++;
                        }
                        if (!zvd_lz4_emit_token(&op, dst_end, src + anchor, lit_len, match_len, (uint16_t)(ip - ref_pos), true)) {
                            return 0U;
                        }
                        ip += match_len;
                        anchor = ip;
                        if ((src + ip) < mflimit) {
                            uint32_t ph = ((zvd_lz4_read32(src + ip - 2U) * 2654435761U) >> hash_shift) & hash_mask;
                            hash_table[ph] = (uint16_t)(((ip - 1U) & 0xFFFFU));
                        }
                        continue;
                    }
                }
            }
            ip++;
        }
    }

    size_t last_lit = src_len - anchor;
    if (!zvd_lz4_emit_token(&op, dst_end, src + anchor, last_lit, 0U, 0U, false)) {
        return 0U;
    }

    size_t out_len = (size_t)(op - dst);
    if (out_len >= src_len) {
        return 0U;
    }
    return out_len;
}

static inline bool zvd_lz4_decompress_block_safe(
    const uint8_t * restrict src,
    size_t src_len,
    uint8_t * restrict dst,
    size_t dst_cap,
    size_t * restrict out_len
) {
    if (out_len) *out_len = 0U;
    if (!src || !dst || src_len == 0U || dst_cap == 0U) {
        return false;
    }

    const uint8_t *ip = src;
    const uint8_t * const src_end = src + src_len;
    uint8_t *op = dst;
    uint8_t * const dst_end = dst + dst_cap;

    while (ip < src_end) {
        uint8_t token = *ip++;
        size_t lit_len = (size_t)(token >> 4);
        if (lit_len == 15U) {
            uint8_t ext;
            do {
                if (ip >= src_end) return false;
                ext = *ip++;
                if (lit_len > (size_t)(src_end - ip) + 255U) return false;
                lit_len += (size_t)ext;
            } while (ext == 255U);
        }

        if (lit_len > (size_t)(src_end - ip) || lit_len > (size_t)(dst_end - op)) {
            return false;
        }
        if (lit_len > 0U) {
            memcpy(op, ip, lit_len);
            ip += lit_len;
            op += lit_len;
        }

        if (ip == src_end) {
            break;
        }

        if ((size_t)(src_end - ip) < 2U) {
            return false;
        }
        uint16_t offset = (uint16_t)((uint16_t)ip[0] | ((uint16_t)ip[1] << 8));
        ip += 2U;
        if (offset == 0U || (size_t)offset > (size_t)(op - dst)) {
            return false;
        }

        size_t match_len = (size_t)(token & 0x0FU) + (size_t)ZVD_LZ4_MIN_MATCH;
        if ((token & 0x0FU) == 15U) {
            uint8_t ext;
            do {
                if (ip >= src_end) return false;
                ext = *ip++;
                if (match_len > (size_t)(dst_end - op) + 255U) return false;
                match_len += (size_t)ext;
            } while (ext == 255U);
        }

        if (match_len > (size_t)(dst_end - op)) {
            return false;
        }

        zvd_lz4_copy_match_safe(op, (size_t)offset, match_len);
        op += match_len;
    }

    if (out_len) {
        *out_len = (size_t)(op - dst);
    }
    return true;
}

/* === END OF SUBSECTION 2A === */
/* =====================================================================
 * SUBSECTION 2B1 (1/3): LUKASIEWICZ GEODESICS, MONOLITH & DIRECTIVE LOCK
 * ===================================================================== */

#define ZVD_FACT_3        6
#define ZVD_FACT_4        24
#define ZVD_FACT_5        120
#define ZVD_FACT_345_SUM  150

#if defined(__cplusplus)
inline int8_t zvd_lukasiewicz_clamp(int val) {
    if (val > 2) return 2;
    if (val < -2) return -2;
    return (int8_t)val;
}
#else
static inline int8_t zvd_lukasiewicz_clamp(int val) {
    if (val > 2) return 2;
    if (val < -2) return -2;
    return (int8_t)val;
}
#endif

int8_t zvd_godel_lukasiewicz_reduce(const int8_t * restrict vec_120) {
    if (!vec_120) return 0;

    int m1 = 3, m2 = 3, m3 = 3;
    for (int i = 0; i < ZVD_DIM_60; i++) {
        int v = (int)zvd_lukasiewicz_clamp((int)vec_120[i]);
        if (v < m1) {
            m3 = m2;
            m2 = m1;
            m1 = v;
        } else if (v < m2) {
            m3 = m2;
            m2 = v;
        } else if (v < m3) {
            m3 = v;
        }
    }
    int min3_face = (m3 <= 2) ? m3 : 0;

    int64_t v_sum = 0LL;
    for (int i = ZVD_DIM_60; i < ZVD_DIM_120; i++) {
        v_sum += (int64_t)zvd_lukasiewicz_clamp((int)vec_120[i]);
    }
    uint32_t u_sum = (uint32_t)((v_sum >= 0LL) ? (v_sum + 30LL) : (-v_sum + 30LL));
    int mag = (int)((u_sum * 1093U) >> 16);
    int avg_vert = (v_sum >= 0LL) ? mag : -mag;
    int godel_max = (min3_face > avg_vert) ? min3_face : avg_vert;
    int luk_blend = (min3_face + avg_vert) >> 1;
    return zvd_lukasiewicz_clamp((godel_max + luk_blend) >> 1);
}

void zvd_pack_layer_lukasiewicz(const int8_t * restrict layer_500, uint8_t * restrict out_167) {
    if (!layer_500 || !out_167) return;
    zvd_ensure_luts();
    alignas(64) int8_t clamped[ZVD_CELLS_PER_LAYER];
    int i = 0;
#if defined(__AVX2__)
    const __m256i lo = _mm256_set1_epi8(-2);
    const __m256i hi = _mm256_set1_epi8(2);
    for (; i + 32 <= ZVD_CELLS_PER_LAYER; i += 32) {
        __m256i v = _mm256_loadu_si256((const __m256i *)(const void *)(layer_500 + i));
        __m256i c = _mm256_min_epi8(_mm256_max_epi8(v, lo), hi);
        _mm256_store_si256((__m256i *)(void *)(clamped + i), c);
    }
#endif
    for (; i < ZVD_CELLS_PER_LAYER; i++) {
        clamped[i] = zvd_lukasiewicz_clamp((int)layer_500[i]);
    }
    for (int b = 0; b < ZVD_LAYER_BYTES; b++) {
        int base_idx = b * 3;
        int d0 = (base_idx + 0 < ZVD_CELLS_PER_LAYER) ? ((int)clamped[base_idx + 0] + 2) : 0;
        int d1 = (base_idx + 1 < ZVD_CELLS_PER_LAYER) ? ((int)clamped[base_idx + 1] + 2) : 0;
        int d2 = (base_idx + 2 < ZVD_CELLS_PER_LAYER) ? ((int)clamped[base_idx + 2] + 2) : 0;
        unsigned int code = ((unsigned int)d2 * 25U) + ((unsigned int)d1 * 5U) + (unsigned int)d0;
        out_167[b] = (uint8_t)(code & 0xFFU);
    }
}

void zvd_cube_pack_monolith(const ZVD_TetraCube120D * restrict cube, ZVD_Monolith334 * restrict out) {
    if (!cube || !out) return;
    zvd_pack_layer_lukasiewicz(cube->face_data, out->face_packed);
    zvd_pack_layer_lukasiewicz(cube->vertex_data, out->vertex_packed);
}

bool zvd_inspect_monolith(const ZVD_Monolith334 *monolith, double *out_dual_asymmetry) {
    if (!monolith) return false;
    zvd_ensure_luts();

    int64_t face_energy = 0LL;
    int64_t vertex_energy = 0LL;
    int64_t diff_sq_sum = 0LL;

    for (int b = 0; b < ZVD_LAYER_BYTES; b++) {
        uint8_t f_code = monolith->face_packed[b];
        uint8_t v_code = monolith->vertex_packed[b];
        uint8_t max_code = (b == ZVD_LAYER_BYTES - 1) ? 25U : 125U;
        if (f_code >= max_code || v_code >= max_code) {
            return false;
        }

        int8_t f_tri[3];
        int8_t v_tri[3];
        zvd_unpack_base5_triplet(f_code, f_tri);
        zvd_unpack_base5_triplet(v_code, v_tri);
        int limit = (b == ZVD_LAYER_BYTES - 1) ? 2 : 3;

        for (int k = 0; k < limit; k++) {
            int f = (int)f_tri[k];
            int v = (int)v_tri[k];
            int d = f - v;
            face_energy += (int64_t)(f * f);
            vertex_energy += (int64_t)(v * v);
            diff_sq_sum += (int64_t)(d * d);
        }
    }

    int64_t denom = 2LL * (face_energy + vertex_energy + 1LL);
    double asym = (double)diff_sq_sum / (double)denom;
    if (asym < 0.0) asym = 0.0;
    if (asym > 1.0) asym = 1.0;

    if (out_dual_asymmetry) {
        *out_dual_asymmetry = asym;
    }
    return true;
}

int zvd_pythagorean_directive_lock(int val) {
    /* Egyptian triple 3^2 + 4^2 = 5^2 round-to-multiple-of-5 lock */
    int sign = (val < 0) ? -1 : 1;
    int abs_v = (val < 0) ? -val : val;
    uint32_t u = (uint32_t)(abs_v + 2);
    uint32_t q = (u * 205U) >> 10;
    int locked_abs = (int)((q << 2) + q);
    return sign * locked_abs;
}

/* === END OF SUBSECTION 2B1 === */
/* =====================================================================
 * SUBSECTION 2B2 (1/2): WAVE120 CACHE & QUANTUM-64 LGZ-345 STRIDE COLLAPSE
 * ===================================================================== */

#if !defined(__cplusplus)
#include <stdatomic.h>
#endif

#if defined(__cplusplus)
static inline const int16_t* zvd_get_wave120_cached(void) {
    struct Wave120Holder {
        alignas(64) int16_t w[ZVD_DIM_120];
        Wave120Holder() {
            for (int h = 0; h < ZVD_DIM_120; ++h) {
                w[h] = zvd_icosa_wave_q15(h);
            }
        }
    };
    static const Wave120Holder s_holder;
    return s_holder.w;
}
#else
static inline const int16_t* zvd_get_wave120_cached(void) {
#if defined(__GNUC__) || defined(__clang__)
    static _Alignas(64) int16_t s_wave120[ZVD_DIM_120];
#else
    static int16_t s_wave120[ZVD_DIM_120];
#endif
    static atomic_int s_wave_state = 0; /* 0 = uninit, 1 = init, 2 = ready */

    int state = atomic_load_explicit(&s_wave_state, memory_order_acquire);
    if (state == 2) {
        return s_wave120;
    }

    int expected = 0;
    if (atomic_compare_exchange_strong_explicit(
            &s_wave_state, &expected, 1,
            memory_order_acq_rel, memory_order_acquire)) {
        for (int h = 0; h < ZVD_DIM_120; ++h) {
            s_wave120[h] = zvd_icosa_wave_q15(h);
        }
        atomic_store_explicit(&s_wave_state, 2, memory_order_release);
        return s_wave120;
    }

    while (atomic_load_explicit(&s_wave_state, memory_order_acquire) != 2) {
#if defined(__x86_64__) || defined(__i386__)
        __builtin_ia32_pause();
#endif
    }
    return s_wave120;
}
#endif

#if defined(__AVX2__) && !(defined(__AVX512BW__) && defined(__AVX512F__))
static inline void zvd_collapse_tail_96_119_avx2(
    const uint8_t *row_ptr,
    int phase_neg,
    __m256i v_bias80,
    __m256i *acc6,
    __m256i *acc7
) {
    const __m128i raw16 = _mm_loadu_si128((const __m128i *)(const void *)(row_ptr + 96U));
    const __m256i raw256 = _mm256_castsi128_si256(raw16);
    if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(raw256, v_bias80)) != -1) {
        const __m128i centered16 = _mm_xor_si128(raw16, _mm256_castsi256_si128(v_bias80));
        const __m256i v16 = _mm256_cvtepi8_epi16(centered16);
        *acc6 = phase_neg ? _mm256_sub_epi16(*acc6, v16) : _mm256_add_epi16(*acc6, v16);
    }

    uint64_t tail8 = 0ULL;
    memcpy(&tail8, row_ptr + 112U, 8U);
    const __m128i raw8 = _mm_loadl_epi64((const __m128i *)(const void *)&tail8);
    const __m256i raw8_256 = _mm256_castsi128_si256(raw8);
    if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(raw8_256, v_bias80)) != -1) {
        const __m128i centered8 = _mm_xor_si128(raw8, _mm256_castsi256_si128(v_bias80));
        const __m256i v8 = _mm256_cvtepi8_epi16(centered8);
        *acc7 = phase_neg ? _mm256_sub_epi16(*acc7, v8) : _mm256_add_epi16(*acc7, v8);
    }
}
#endif

void zvd_stride_collapse_to_120(const uint8_t * restrict data, size_t len, float * restrict out_120) {
    if (!out_120) return;
    if (!data || len == 0U) {
        memset(out_120, 0, sizeof(float) * (size_t)ZVD_DIM_120);
        return;
    }

    /* Factorial scale from (2^8 - 1)(2^8 + 1) = 2^16 - 1 and factorial coefficients 2!, 3!, 4!, 5! */
    const float inv_q16 = 1.0f / 65536.0f;
    const float c_f2 = 1.0f / (float)2;                  /* 1 / 2! */
    const float c_f34 = (float)ZVD_FACT_3 / (float)ZVD_FACT_4; /* 3! / 4! = 6 / 24 = 0.25 */
    const float c_f5 = 1.0f / (float)ZVD_FACT_5;         /* 1 / 5! = 1 / 120 */

    if (len < (size_t)ZVD_DIM_120) {
        uint32_t ulen = (uint32_t)len;
        uint32_t acc = 0U;
        uint32_t src_idx = 0U;
        for (int i = 0; i < ZVD_DIM_120; i++) {
            int32_t centered = ((int32_t)data[src_idx] << 1) - 255;
            float x = (float)(centered * 257) * inv_q16;
            float x2 = x * x;
            out_120[i] = x * (1.0f + (x2 * c_f2 * (c_f34 - (x2 * c_f5))));

            acc += ulen;
            while (acc >= (uint32_t)ZVD_DIM_120) {
                acc -= (uint32_t)ZVD_DIM_120;
                if (src_idx + 1U < ulen) src_idx++;
            }
        }
        return;
    }

    /* Step 1: Register-resident Quantum-64 accumulation (64 + 56) */
    int64_t acc120[ZVD_DIM_120];
    memset(acc120, 0, sizeof(acc120));

    const size_t row_stride = (size_t)ZVD_DIM_120;
    const size_t full_rows = len / row_stride;
    const size_t kQuantum64 = 64U;

    for (size_t row_base = 0U; row_base < full_rows; row_base += kQuantum64) {
        size_t row_end = row_base + kQuantum64;
        if (row_end > full_rows) row_end = full_rows;

        const int phase_neg = (int)((((row_base >> 6U) * 7U) & 63U) & 1U);

#if defined(__cplusplus)
        alignas(64) int16_t q_acc[128];
#elif defined(__GNUC__) || defined(__clang__)
        _Alignas(64) int16_t q_acc[128];
#else
        int16_t q_acc[128];
#endif
        memset(q_acc, 0, sizeof(q_acc));

#if defined(__AVX512BW__) && defined(__AVX512F__)
        const __m512i v_bias80 = _mm512_set1_epi8((char)-128);
        const __mmask64 mask56 = (1ULL << 56) - 1ULL;
        const __m512i v_bias80_56 = _mm512_maskz_set1_epi8(mask56, (char)-128);

        __m512i acc0 = _mm512_setzero_si512();
        __m512i acc1 = _mm512_setzero_si512();
        __m512i acc2 = _mm512_setzero_si512();
        __m512i acc3 = _mm512_setzero_si512();

        for (size_t r = row_base; r < row_end; ++r) {
            const uint8_t *row_ptr = data + r * row_stride;

            const __m512i raw0 = _mm512_loadu_si512((const __m512i *)(const void *)row_ptr);
            if (_mm512_cmpeq_epi8_mask(raw0, v_bias80) != 0xFFFFFFFFFFFFFFFFULL) {
                const __m512i c0 = _mm512_xor_si512(raw0, v_bias80);
                const __m512i lo0 = _mm512_cvtepi8_epi16(_mm512_castsi512_si256(c0));
                const __m512i hi0 = _mm512_cvtepi8_epi16(_mm512_extracti64x4_epi64(c0, 1));
                if (phase_neg) {
                    acc0 = _mm512_sub_epi16(acc0, lo0);
                    acc1 = _mm512_sub_epi16(acc1, hi0);
                } else {
                    acc0 = _mm512_add_epi16(acc0, lo0);
                    acc1 = _mm512_add_epi16(acc1, hi0);
                }
            }

            const __m512i raw1 = _mm512_maskz_loadu_epi8(mask56, row_ptr + 64U);
            if (_mm512_cmpeq_epi8_mask(raw1, v_bias80_56) != 0xFFFFFFFFFFFFFFFFULL) {
                const __m512i c1 = _mm512_xor_si512(raw1, v_bias80_56);
                const __m512i lo1 = _mm512_cvtepi8_epi16(_mm512_castsi512_si256(c1));
                const __m512i hi1 = _mm512_cvtepi8_epi16(_mm512_extracti64x4_epi64(c1, 1));
                if (phase_neg) {
                    acc2 = _mm512_sub_epi16(acc2, lo1);
                    acc3 = _mm512_sub_epi16(acc3, hi1);
                } else {
                    acc2 = _mm512_add_epi16(acc2, lo1);
                    acc3 = _mm512_add_epi16(acc3, hi1);
                }
            }
        }

        _mm512_store_si512((__m512i *)(void *)(q_acc + 0U), acc0);
        _mm512_store_si512((__m512i *)(void *)(q_acc + 32U), acc1);
        _mm512_store_si512((__m512i *)(void *)(q_acc + 64U), acc2);
        _mm512_store_si512((__m512i *)(void *)(q_acc + 96U), acc3);
#elif defined(__AVX2__)
        const __m256i v_bias80 = _mm256_set1_epi8((char)-128);
        __m256i acc0 = _mm256_setzero_si256();
        __m256i acc1 = _mm256_setzero_si256();
        __m256i acc2 = _mm256_setzero_si256();
        __m256i acc3 = _mm256_setzero_si256();
        __m256i acc4 = _mm256_setzero_si256();
        __m256i acc5 = _mm256_setzero_si256();
        __m256i acc6 = _mm256_setzero_si256();
        __m256i acc7 = _mm256_setzero_si256();

        for (size_t r = row_base; r < row_end; ++r) {
            const uint8_t *row_ptr = data + r * row_stride;

            {
                const __m256i raw = _mm256_loadu_si256((const __m256i *)(const void *)(row_ptr + 0U));
                if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(raw, v_bias80)) != -1) {
                    const __m256i c = _mm256_xor_si256(raw, v_bias80);
                    const __m256i lo = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(c));
                    const __m256i hi = _mm256_cvtepi8_epi16(_mm256_extracti128_si256(c, 1));
                    acc0 = phase_neg ? _mm256_sub_epi16(acc0, lo) : _mm256_add_epi16(acc0, lo);
                    acc1 = phase_neg ? _mm256_sub_epi16(acc1, hi) : _mm256_add_epi16(acc1, hi);
                }
            }
            {
                const __m256i raw = _mm256_loadu_si256((const __m256i *)(const void *)(row_ptr + 32U));
                if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(raw, v_bias80)) != -1) {
                    const __m256i c = _mm256_xor_si256(raw, v_bias80);
                    const __m256i lo = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(c));
                    const __m256i hi = _mm256_cvtepi8_epi16(_mm256_extracti128_si256(c, 1));
                    acc2 = phase_neg ? _mm256_sub_epi16(acc2, lo) : _mm256_add_epi16(acc2, lo);
                    acc3 = phase_neg ? _mm256_sub_epi16(acc3, hi) : _mm256_add_epi16(acc3, hi);
                }
            }
            {
                const __m256i raw = _mm256_loadu_si256((const __m256i *)(const void *)(row_ptr + 64U));
                if (_mm256_movemask_epi8(_mm256_cmpeq_epi8(raw, v_bias80)) != -1) {
                    const __m256i c = _mm256_xor_si256(raw, v_bias80);
                    const __m256i lo = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(c));
                    const __m256i hi = _mm256_cvtepi8_epi16(_mm256_extracti128_si256(c, 1));
                    acc4 = phase_neg ? _mm256_sub_epi16(acc4, lo) : _mm256_add_epi16(acc4, lo);
                    acc5 = phase_neg ? _mm256_sub_epi16(acc5, hi) : _mm256_add_epi16(acc5, hi);
                }
            }
            zvd_collapse_tail_96_119_avx2(row_ptr, phase_neg, v_bias80, &acc6, &acc7);
        }

        _mm256_store_si256((__m256i *)(void *)(q_acc + 0U), acc0);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 16U), acc1);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 32U), acc2);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 48U), acc3);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 64U), acc4);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 80U), acc5);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 96U), acc6);
        _mm256_store_si256((__m256i *)(void *)(q_acc + 112U), acc7);
#else
        for (size_t r = row_base; r < row_end; ++r) {
            const uint8_t *row_ptr = data + r * row_stride;
            for (size_t c = 0U; c < row_stride; ++c) {
                const int32_t s = (int32_t)(int8_t)(row_ptr[c] ^ 0x80U);
                q_acc[c] = (int16_t)(phase_neg ? (q_acc[c] - s) : (q_acc[c] + s));
            }
        }
#endif

        for (size_t c = 0U; c < row_stride; ++c) {
            acc120[c] += (int64_t)q_acc[c];
        }
    }

    /* Tail bytes (len % 120) with the phase sign of full_rows */
    const size_t tail_offset = full_rows * row_stride;
    if (tail_offset < len) {
        const int tail_phase_neg = (int)((((full_rows >> 6U) * 7U) & 63U) & 1U);
        const size_t tail_len = len - tail_offset;
        for (size_t c = 0U; c < tail_len; ++c) {
            const int32_t s = (int32_t)(int8_t)(data[tail_offset + c] ^ 0x80U);
            acc120[c] += tail_phase_neg ? -(int64_t)s : (int64_t)s;
        }
    }

    /* Step 2: Lukasiewicz-Godel-Zavodiuk 3-4-5 triad convolution (40 triads) */
    for (size_t t = 0U; t < 40U; ++t) {
        const size_t idx = t * 3U;
        const int64_t v0 = acc120[idx + 0U];
        const int64_t v1 = acc120[idx + 1U];
        const int64_t v2 = acc120[idx + 2U];

        const int64_t e0 = (v0 << 1) + v0;
        const int64_t e1 = v1 << 2;
        const int64_t e2 = (v2 << 2) + v2;

        acc120[idx + 0U] = e0 + (e1 >> 2) - (e2 >> 3);
        acc120[idx + 1U] = e1 + (e2 >> 2) - (e0 >> 3);
        acc120[idx + 2U] = e2 + (e0 >> 2) - (e1 >> 3);
    }

    /* Step 3: Normalize to [-1.0f, +1.0f] and apply vectorized factorial Horner-Zavodiuk polynomial */
    int64_t max_abs = 0LL;
    for (size_t i = 0U; i < row_stride; ++i) {
        const int64_t a = (acc120[i] < 0LL) ? -acc120[i] : acc120[i];
        if (a > max_abs) max_abs = a;
    }
    if (max_abs <= 0LL) max_abs = 1LL;
    const float inv_max = 1.0f / (float)max_abs;

#if defined(__cplusplus)
    alignas(64) float tmp_out[128];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(64) float tmp_out[128];
#else
    float tmp_out[128];
#endif

#if defined(__AVX512F__)
    const __m512 v_inv_max = _mm512_set1_ps(inv_max);
    const __m512 v_one = _mm512_set1_ps(1.0f);
    const __m512 v_half = _mm512_set1_ps(0.5f);
    const __m512 v_qtr = _mm512_set1_ps(0.25f);
    const __m512 v_inv120 = _mm512_set1_ps(1.0f / 120.0f);
    const __m512 v_bridge = _mm512_set1_ps(150.0f / 2048.0f);
    const __m512 v_lo = _mm512_set1_ps(-1.0f);
    const __m512 v_hi = _mm512_set1_ps(1.0f);

    for (size_t i = 0U; i < 128U; i += 16U) {
        float lane_in[16];
        for (size_t k = 0U; k < 16U; ++k) {
            lane_in[k] = (i + k < row_stride) ? (float)acc120[i + k] : 0.0f;
        }
        const __m512 x = _mm512_mul_ps(_mm512_loadu_ps(lane_in), v_inv_max);
        const __m512 x2 = _mm512_mul_ps(x, x);
        const __m512 inner = _mm512_sub_ps(v_qtr, _mm512_mul_ps(x2, v_inv120));
        const __m512 poly = _mm512_add_ps(
            _mm512_mul_ps(x, _mm512_add_ps(v_one, _mm512_mul_ps(v_half, _mm512_mul_ps(x2, inner)))),
            _mm512_mul_ps(x, v_bridge)
        );
        const __m512 clamped = _mm512_min_ps(v_hi, _mm512_max_ps(v_lo, poly));
        _mm512_store_ps(tmp_out + i, clamped);
    }
#elif defined(__AVX2__)
    const __m256 v_inv_max = _mm256_set1_ps(inv_max);
    const __m256 v_one = _mm256_set1_ps(1.0f);
    const __m256 v_half = _mm256_set1_ps(0.5f);
    const __m256 v_qtr = _mm256_set1_ps(0.25f);
    const __m256 v_inv120 = _mm256_set1_ps(1.0f / 120.0f);
    const __m256 v_bridge = _mm256_set1_ps(150.0f / 2048.0f);
    const __m256 v_lo = _mm256_set1_ps(-1.0f);
    const __m256 v_hi = _mm256_set1_ps(1.0f);

    for (size_t i = 0U; i < 128U; i += 8U) {
        float lane_in[8];
        for (size_t k = 0U; k < 8U; ++k) {
            lane_in[k] = (i + k < row_stride) ? (float)acc120[i + k] : 0.0f;
        }
        const __m256 x = _mm256_mul_ps(_mm256_loadu_ps(lane_in), v_inv_max);
        const __m256 x2 = _mm256_mul_ps(x, x);
        const __m256 inner = _mm256_sub_ps(v_qtr, _mm256_mul_ps(x2, v_inv120));
        const __m256 poly = _mm256_add_ps(
            _mm256_mul_ps(x, _mm256_add_ps(v_one, _mm256_mul_ps(v_half, _mm256_mul_ps(x2, inner)))),
            _mm256_mul_ps(x, v_bridge)
        );
        const __m256 clamped = _mm256_min_ps(v_hi, _mm256_max_ps(v_lo, poly));
        _mm256_store_ps(tmp_out + i, clamped);
    }
#else
    for (size_t i = 0U; i < row_stride; ++i) {
        const float x = (float)acc120[i] * inv_max;
        const float x2 = x * x;
        float v = x * (1.0f + x2 * (0.5f * (0.25f - x2 * (1.0f / 120.0f)))) +
                  (x * (150.0f / 2048.0f));
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        tmp_out[i] = v;
    }
#endif

    memcpy(out_120, tmp_out, row_stride * sizeof(float));
}
/* =====================================================================
 * SUBSECTION 2B2 (2/2): SEMANTIC BASE & VECTORIZED 120D SYNTHESIS
 * ===================================================================== */

static inline int32_t zvd_sem_base_q10(int32_t x_q12, int32_t wave_q15, int32_t triad_step) {
    int32_t x = x_q12 >> 2;
    int32_t w = wave_q15 >> 5;

    /* Factorial-Horner cascade (2!, 3!, 4!, 5!) via bit shifts */
    int32_t d5 = (x << 7) - (x << 3);                         /* 5! * x = 120 * x */
    int32_t d4 = ((x << 4) + (x << 3)) + ((x * d5) >> 10);    /* 4! * x + 5! * x^2 */
    int32_t d3 = ((x << 2) + (x << 1)) + ((x * d4) >> 10);    /* 3! * x + ... + 5! * x^3 */
    int32_t d2 = (x << 1) + ((x * d3) >> 10);                 /* 2! * x + ... + 5! * x^4 */
    int32_t poly = (x * d2) >> 10;                            /* Degree-5 pentary polynomial */

    /* Factorial bridge (3! + 4! + 5! + triad_step) = (150 + triad_step) via bit shifts */
    int32_t bridge = (w << 7) + (w << 4) + (w << 2) + (w << 1) + (w * triad_step);
    return (poly >> 4) + (bridge >> 4);
}

float zvd_enterprise_synthesis_120d(
    const float * restrict collapsed_120,
    const ZVD_BiCore120D * restrict core,
    int8_t * restrict out_vec_120,
    uint8_t * restrict out_resonance_lock
) {
    if (!collapsed_120 || !core || !out_vec_120) return 0.0f;
    zvd_ensure_luts();

    const int16_t * restrict wave120 = zvd_get_wave120_cached();

    int ang_a = (int)zvd_mod360_u32(core->angle_deg_a);
    int ang_b = (int)zvd_mod360_u32(core->angle_deg_b);

    int32_t sin_a_q12 = zvd_sin_q12(ang_a);
    int32_t cos_a_q12 = zvd_cos_q12(ang_a);
    int32_t sin_b_q12 = zvd_sin_q12(ang_b);
    int32_t cos_b_q12 = zvd_cos_q12(ang_b);

    int shift_a = (ang_a * 171) >> 12;
    int shift_b = (ang_b * 171) >> 10;

#if defined(__cplusplus)
    alignas(64) int32_t ma_arr[ZVD_DIM_120];
    alignas(64) int32_t mb_arr[ZVD_DIM_120];
    alignas(64) int32_t triad_arr[ZVD_DIM_120];
    alignas(64) int32_t phase_diff_arr[ZVD_DIM_120];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(64) int32_t ma_arr[ZVD_DIM_120];
    _Alignas(64) int32_t mb_arr[ZVD_DIM_120];
    _Alignas(64) int32_t triad_arr[ZVD_DIM_120];
    _Alignas(64) int32_t phase_diff_arr[ZVD_DIM_120];
#else
    int32_t ma_arr[ZVD_DIM_120];
    int32_t mb_arr[ZVD_DIM_120];
    int32_t triad_arr[ZVD_DIM_120];
    int32_t phase_diff_arr[ZVD_DIM_120];
#endif

    int m_idx = 0;
    int triad_step = 3;
    for (int i = 0; i < ZVD_DIM_120; ++i) {
        int t_idx = (i + shift_a) & 15;
        int q_idx = (i + shift_b) & 15;
        ma_arr[i] = (int32_t)core->matrix_a[m_idx];
        mb_arr[i] = (int32_t)core->matrix_b[m_idx];
        triad_arr[i] = (int32_t)triad_step;
        phase_diff_arr[i] = (int32_t)((t_idx - q_idx) << 7);

        m_idx++;
        if (m_idx == 25) m_idx = 0;
        triad_step++;
        if (triad_step == 6) triad_step = 3;
    }

    int64_t energy_q12 = 0LL;
    int coherent_hits = 0;
    int i = 0;

#if defined(__AVX512F__) && defined(__AVX512BW__)
    const __m512 v_neg_one = _mm512_set1_ps(-1.0f);
    const __m512 v_pos_one = _mm512_set1_ps(1.0f);
    const __m512 v_scale4096 = _mm512_set1_ps(4096.0f);

    const __m512i v_cos_a = _mm512_set1_epi32(cos_a_q12);
    const __m512i v_sin_a = _mm512_set1_epi32(sin_a_q12);
    const __m512i v_cos_b = _mm512_set1_epi32(cos_b_q12);
    const __m512i v_sin_b = _mm512_set1_epi32(sin_b_q12);

    const __m512i v_c120 = _mm512_set1_epi32(120);
    const __m512i v_c8 = _mm512_set1_epi32(8);
    const __m512i v_c24 = _mm512_set1_epi32(24);
    const __m512i v_c6 = _mm512_set1_epi32(6);
    const __m512i v_c2 = _mm512_set1_epi32(2);
    const __m512i v_c150 = _mm512_set1_epi32(150);
    const __m512i v_hit_thresh = _mm512_set1_epi32(2048);
    const __m512i v_q_bias = _mm512_set1_epi32(1024);
    const __m128i v_lo128 = _mm_set1_epi8(-2);
    const __m128i v_hi128 = _mm_set1_epi8(2);

    for (; i + 16 <= ZVD_DIM_120; i += 16) {
        __m512 xf = _mm512_loadu_ps(collapsed_120 + i);
        xf = _mm512_max_ps(xf, v_neg_one);
        xf = _mm512_min_ps(xf, v_pos_one);
        const __m512i raw_q12 = _mm512_cvtps_epi32(_mm512_mul_ps(xf, v_scale4096));

        const __m256i w16 = _mm256_loadu_si256((const __m256i *)(const void *)(wave120 + i));
        const __m512i wave_q15 = _mm512_cvtepi16_epi32(w16);

        const __m512i x = _mm512_srai_epi32(raw_q12, 2);
        const __m512i w = _mm512_srai_epi32(wave_q15, 5);

        const __m512i d5 = _mm512_sub_epi32(_mm512_mullo_epi32(x, v_c120), _mm512_mullo_epi32(x, v_c8));
        const __m512i d4 = _mm512_add_epi32(
            _mm512_mullo_epi32(x, v_c24),
            _mm512_srai_epi32(_mm512_mullo_epi32(x, d5), 10)
        );
        const __m512i d3 = _mm512_add_epi32(
            _mm512_mullo_epi32(x, v_c6),
            _mm512_srai_epi32(_mm512_mullo_epi32(x, d4), 10)
        );
        const __m512i d2 = _mm512_add_epi32(
            _mm512_mullo_epi32(x, v_c2),
            _mm512_srai_epi32(_mm512_mullo_epi32(x, d3), 10)
        );
        const __m512i poly = _mm512_srai_epi32(_mm512_mullo_epi32(x, d2), 10);

        const __m512i triad_v = _mm512_loadu_si512((const __m512i *)(const void *)(triad_arr + i));
        const __m512i bridge = _mm512_mullo_epi32(w, _mm512_add_epi32(v_c150, triad_v));
        const __m512i sem_q10 = _mm512_add_epi32(_mm512_srai_epi32(poly, 4), _mm512_srai_epi32(bridge, 4));
        const __m512i sem_sh2 = _mm512_srai_epi32(sem_q10, 2);

        const __m512i ma_v = _mm512_loadu_si512((const __m512i *)(const void *)(ma_arr + i));
        const __m512i mb_v = _mm512_loadu_si512((const __m512i *)(const void *)(mb_arr + i));
        const __m512i pdiff_v = _mm512_loadu_si512((const __m512i *)(const void *)(phase_diff_arr + i));

        const __m512i rot_a_q12 = _mm512_add_epi32(
            _mm512_srai_epi32(
                _mm512_sub_epi32(_mm512_mullo_epi32(raw_q12, v_cos_a), _mm512_mullo_epi32(wave_q15, v_sin_a)),
                12
            ),
            _mm512_mullo_epi32(ma_v, sem_sh2)
        );
        const __m512i rot_b_q12 = _mm512_add_epi32(
            _mm512_srai_epi32(
                _mm512_add_epi32(_mm512_mullo_epi32(raw_q12, v_cos_b), _mm512_mullo_epi32(wave_q15, v_sin_b)),
                12
            ),
            _mm512_mullo_epi32(mb_v, sem_sh2)
        );

        const __m512i comb_q12 = _mm512_srai_epi32(
            _mm512_add_epi32(_mm512_add_epi32(rot_a_q12, rot_b_q12), pdiff_v),
            1
        );

        const __m512i abs_comb = _mm512_abs_epi32(comb_q12);
        const __mmask16 hit_mask = _mm512_cmp_epi32_mask(abs_comb, v_hit_thresh, _MM_CMPINT_GE);
        coherent_hits += (int)__builtin_popcount((unsigned int)hit_mask);

        const __m512i even_sq = _mm512_mul_epi32(comb_q12, comb_q12);
        const __m512i odd_comb = _mm512_srli_epi64(comb_q12, 32);
        const __m512i odd_sq = _mm512_mul_epi32(odd_comb, odd_comb);
#if defined(__cplusplus)
        alignas(64) int64_t sq_even_arr[8];
        alignas(64) int64_t sq_odd_arr[8];
#elif defined(__GNUC__) || defined(__clang__)
        _Alignas(64) int64_t sq_even_arr[8];
        _Alignas(64) int64_t sq_odd_arr[8];
#else
        int64_t sq_even_arr[8];
        int64_t sq_odd_arr[8];
#endif
        _mm512_storeu_si512((__m512i *)(void *)sq_even_arr, even_sq);
        _mm512_storeu_si512((__m512i *)(void *)sq_odd_arr, odd_sq);
        for (int k = 0; k < 8; ++k) {
            energy_q12 += sq_even_arr[k] + sq_odd_arr[k];
        }

        const __mmask16 non_neg = _mm512_cmp_epi32_mask(comb_q12, _mm512_setzero_epi32(), _MM_CMPINT_GE);
        const __m512i biased = _mm512_mask_sub_epi32(
            _mm512_add_epi32(comb_q12, v_q_bias),
            ~non_neg,
            comb_q12,
            v_q_bias
        );
        const __m512i q_val = _mm512_srai_epi32(biased, 11);
        __m128i packed16 = _mm512_cvtsepi32_epi8(q_val);
        packed16 = _mm_min_epi8(_mm_max_epi8(packed16, v_lo128), v_hi128);
        _mm_storeu_si128((__m128i *)(void *)(out_vec_120 + i), packed16);
    }
#elif defined(__AVX2__)
    const __m256 v_neg_one = _mm256_set1_ps(-1.0f);
    const __m256 v_pos_one = _mm256_set1_ps(1.0f);
    const __m256 v_scale4096 = _mm256_set1_ps(4096.0f);

    const __m256i v_cos_a = _mm256_set1_epi32(cos_a_q12);
    const __m256i v_sin_a = _mm256_set1_epi32(sin_a_q12);
    const __m256i v_cos_b = _mm256_set1_epi32(cos_b_q12);
    const __m256i v_sin_b = _mm256_set1_epi32(sin_b_q12);

    const __m256i v_c120 = _mm256_set1_epi32(120);
    const __m256i v_c8 = _mm256_set1_epi32(8);
    const __m256i v_c24 = _mm256_set1_epi32(24);
    const __m256i v_c6 = _mm256_set1_epi32(6);
    const __m256i v_c2 = _mm256_set1_epi32(2);
    const __m256i v_c150 = _mm256_set1_epi32(150);
    const __m256i v_hit_thresh = _mm256_set1_epi32(2047);
    const __m256i v_q_bias = _mm256_set1_epi32(1024);
    const __m256i v_zero = _mm256_setzero_si256();
    const __m256i v_lo8 = _mm256_set1_epi8(-2);
    const __m256i v_hi8 = _mm256_set1_epi8(2);

    for (; i + 8 <= ZVD_DIM_120; i += 8) {
        __m256 xf = _mm256_loadu_ps(collapsed_120 + i);
        xf = _mm256_max_ps(xf, v_neg_one);
        xf = _mm256_min_ps(xf, v_pos_one);
        const __m256i raw_q12 = _mm256_cvtps_epi32(_mm256_mul_ps(xf, v_scale4096));

        const __m128i w8 = _mm_loadu_si128((const __m128i *)(const void *)(wave120 + i));
        const __m256i wave_q15 = _mm256_cvtepi16_epi32(w8);

        const __m256i x = _mm256_srai_epi32(raw_q12, 2);
        const __m256i w = _mm256_srai_epi32(wave_q15, 5);

        const __m256i d5 = _mm256_sub_epi32(_mm256_mullo_epi32(x, v_c120), _mm256_mullo_epi32(x, v_c8));
        const __m256i d4 = _mm256_add_epi32(
            _mm256_mullo_epi32(x, v_c24),
            _mm256_srai_epi32(_mm256_mullo_epi32(x, d5), 10)
        );
        const __m256i d3 = _mm256_add_epi32(
            _mm256_mullo_epi32(x, v_c6),
            _mm256_srai_epi32(_mm256_mullo_epi32(x, d4), 10)
        );
        const __m256i d2 = _mm256_add_epi32(
            _mm256_mullo_epi32(x, v_c2),
            _mm256_srai_epi32(_mm256_mullo_epi32(x, d3), 10)
        );
        const __m256i poly = _mm256_srai_epi32(_mm256_mullo_epi32(x, d2), 10);

        const __m256i triad_v = _mm256_loadu_si256((const __m256i *)(const void *)(triad_arr + i));
        const __m256i bridge = _mm256_mullo_epi32(w, _mm256_add_epi32(v_c150, triad_v));
        const __m256i sem_q10 = _mm256_add_epi32(_mm256_srai_epi32(poly, 4), _mm256_srai_epi32(bridge, 4));
        const __m256i sem_sh2 = _mm256_srai_epi32(sem_q10, 2);

        const __m256i ma_v = _mm256_loadu_si256((const __m256i *)(const void *)(ma_arr + i));
        const __m256i mb_v = _mm256_loadu_si256((const __m256i *)(const void *)(mb_arr + i));
        const __m256i pdiff_v = _mm256_loadu_si256((const __m256i *)(const void *)(phase_diff_arr + i));

        const __m256i rot_a_q12 = _mm256_add_epi32(
            _mm256_srai_epi32(
                _mm256_sub_epi32(_mm256_mullo_epi32(raw_q12, v_cos_a), _mm256_mullo_epi32(wave_q15, v_sin_a)),
                12
            ),
            _mm256_mullo_epi32(ma_v, sem_sh2)
        );
        const __m256i rot_b_q12 = _mm256_add_epi32(
            _mm256_srai_epi32(
                _mm256_add_epi32(_mm256_mullo_epi32(raw_q12, v_cos_b), _mm256_mullo_epi32(wave_q15, v_sin_b)),
                12
            ),
            _mm256_mullo_epi32(mb_v, sem_sh2)
        );

        const __m256i comb_q12 = _mm256_srai_epi32(
            _mm256_add_epi32(_mm256_add_epi32(rot_a_q12, rot_b_q12), pdiff_v),
            1
        );

        const __m256i abs_comb = _mm256_abs_epi32(comb_q12);
        const __m256i hit_gt = _mm256_cmpgt_epi32(abs_comb, v_hit_thresh);
        const int hit_mask = _mm256_movemask_epi8(hit_gt);
        coherent_hits += __builtin_popcount((unsigned int)hit_mask) >> 2;

        const __m256i even_sq = _mm256_mul_epi32(comb_q12, comb_q12);
        const __m256i odd_comb = _mm256_srli_epi64(comb_q12, 32);
        const __m256i odd_sq = _mm256_mul_epi32(odd_comb, odd_comb);
#if defined(__cplusplus)
        alignas(64) int64_t sq_even_arr[4];
        alignas(64) int64_t sq_odd_arr[4];
#elif defined(__GNUC__) || defined(__clang__)
        _Alignas(64) int64_t sq_even_arr[4];
        _Alignas(64) int64_t sq_odd_arr[4];
#else
        int64_t sq_even_arr[4];
        int64_t sq_odd_arr[4];
#endif
        _mm256_storeu_si256((__m256i *)(void *)sq_even_arr, even_sq);
        _mm256_storeu_si256((__m256i *)(void *)sq_odd_arr, odd_sq);
        for (int k = 0; k < 4; ++k) {
            energy_q12 += sq_even_arr[k] + sq_odd_arr[k];
        }

        const __m256i is_neg = _mm256_cmpgt_epi32(v_zero, comb_q12);
        const __m256i add_b = _mm256_add_epi32(comb_q12, v_q_bias);
        const __m256i sub_b = _mm256_sub_epi32(comb_q12, v_q_bias);
        const __m256i biased = _mm256_blendv_epi8(add_b, sub_b, is_neg);
        const __m256i q_val = _mm256_srai_epi32(biased, 11);

        const __m256i p32_16 = _mm256_packs_epi32(q_val, q_val);
        const __m256i p16_8 = _mm256_packs_epi16(p32_16, p32_16);
        const __m256i clamped8 = _mm256_min_epi8(_mm256_max_epi8(p16_8, v_lo8), v_hi8);
        const __m128i lane0 = _mm256_castsi256_si128(clamped8);
        const uint32_t low32 = (uint32_t)_mm_cvtsi128_si32(lane0);
        const uint32_t high32 = (uint32_t)_mm_extract_epi32(lane0, 1);
        out_vec_120[i + 0] = (int8_t)((low32 >> 0) & 0xFFU);
        out_vec_120[i + 1] = (int8_t)((low32 >> 8) & 0xFFU);
        out_vec_120[i + 2] = (int8_t)((low32 >> 16) & 0xFFU);
        out_vec_120[i + 3] = (int8_t)((low32 >> 24) & 0xFFU);
        out_vec_120[i + 4] = (int8_t)((high32 >> 0) & 0xFFU);
        out_vec_120[i + 5] = (int8_t)((high32 >> 8) & 0xFFU);
        out_vec_120[i + 6] = (int8_t)((high32 >> 16) & 0xFFU);
        out_vec_120[i + 7] = (int8_t)((high32 >> 24) & 0xFFU);
    }
#endif

    for (; i < ZVD_DIM_120; ++i) {
        int32_t ma = ma_arr[i];
        int32_t mb = mb_arr[i];
        int32_t wave_q15 = (int32_t)wave120[i];

        float xf = collapsed_120[i];
        if (xf > 1.0f) xf = 1.0f;
        if (xf < -1.0f) xf = -1.0f;
        int32_t raw_q12 = (int32_t)(xf * 4096.0f);

        int32_t sem_q10 = zvd_sem_base_q10(raw_q12, wave_q15, triad_arr[i]);
        int32_t rot_a_q12 = ((raw_q12 * cos_a_q12 - wave_q15 * sin_a_q12) >> 12) + (ma * ((sem_q10 << 2) >> 4));
        int32_t rot_b_q12 = ((raw_q12 * cos_b_q12 + wave_q15 * sin_b_q12) >> 12) + (mb * ((sem_q10 << 2) >> 4));

        int32_t comb_q12 = ((rot_a_q12 + rot_b_q12) + phase_diff_arr[i]) >> 1;
        int32_t abs_comb = (comb_q12 >= 0) ? comb_q12 : -comb_q12;
        if (abs_comb >= 2048) {
            coherent_hits++;
        }

        int q_val = (comb_q12 >= 0) ? ((comb_q12 + 1024) >> 11) : ((comb_q12 - 1024) >> 11);
        out_vec_120[i] = zvd_lukasiewicz_clamp(q_val);
        energy_q12 += (int64_t)comb_q12 * (int64_t)comb_q12;
    }

    if (out_resonance_lock) {
        uint32_t lock_scaled = (((uint32_t)coherent_hits * 255U + 60U) * 2185U) >> 18;
        if (lock_scaled > 255U) lock_scaled = 255U;
        *out_resonance_lock = (uint8_t)lock_scaled;
    }

    double norm_energy = ((double)energy_q12 * (1.0 / 16777216.0)) * (1.0 / 120.0);
    return (float)norm_energy;
}

/* === END OF SUBSECTION 2B2 === */
/* =====================================================================
 * SUBSECTION 2B3 (3/3): DUAL TETRACUBE PROJECTION, BICORE & RASHOMON AUDIT
 * ===================================================================== */

static inline void zvd_project_face_branchless(
    int32_t v_raw,
    int32_t w_q15,
    int32_t hyper_q8,
    int32_t ellip_q8,
    int8_t * restrict out_face,
    int8_t * restrict out_vert
) {
    int32_t v = (int32_t)zvd_lukasiewicz_clamp((int)v_raw);
    int32_t nz_mask = -(v != 0);

    int32_t base_q8 = v << 8;
    int32_t face_acc = base_q8 + ((hyper_q8 * w_q15) >> 15);
    int32_t vert_acc = base_q8 - ((ellip_q8 * w_q15) >> 15);

    int32_t face_q = (face_acc >= 0) ? ((face_acc + 128) >> 8) : ((face_acc - 128) >> 8);
    int32_t vert_q = (vert_acc >= 0) ? ((vert_acc + 128) >> 8) : ((vert_acc - 128) >> 8);

    *out_face = zvd_lukasiewicz_clamp((int)(face_q & nz_mask));
    *out_vert = zvd_lukasiewicz_clamp((int)(vert_q & nz_mask));
}

void zvd_project_120d_to_dual_cube(const int8_t * restrict vec_120, ZVD_TetraCube120D * restrict out_cube) {
    if (!vec_120 || !out_cube) return;
    zvd_ensure_luts();

    const int16_t * restrict wave120 = zvd_get_wave120_cached();

    /* Flat Base-5 unroll over 5^3 = 125 nodes (500 cells), zero tables */
    for (uint32_t c = 0U; c < 125U; ++c) {
        const uint32_t q1 = (c * 205U) >> 10U;
        const int32_t z = (int32_t)(c - ((q1 << 2U) + q1));
        const uint32_t q2 = (c * 164U) >> 12U;
        const int32_t y = (int32_t)(q1 - ((q2 << 2U) + q2));
        const int32_t x = (int32_t)q2;

        const int32_t x_sq = x * x;
        const int32_t y_sq = y * y;
        const int32_t z_sq = z * z;

        const int32_t hyper_q8 = (x_sq - y_sq) << 4;
        const int32_t x3 = (x_sq << 1) + x_sq;
        const int32_t y4 = y_sq << 2;
        const int32_t z5 = (z_sq << 2) + z_sq;
        const int32_t ellip_q8 = (x3 + y4 + z5) << 3;

        const uint32_t cell = c * 4U;
        uint32_t q120 = (cell * 2185U) >> 18U;
        int idx0 = (int)(cell - (q120 * 120U));
        if (idx0 >= ZVD_DIM_120) idx0 -= ZVD_DIM_120;
        int idx1 = idx0 + ZVD_FACT_4;
        if (idx1 >= ZVD_DIM_120) idx1 -= ZVD_DIM_120;
        int idx2 = idx1 + ZVD_FACT_4;
        if (idx2 >= ZVD_DIM_120) idx2 -= ZVD_DIM_120;
        int idx3 = idx2 + ZVD_FACT_4;
        if (idx3 >= ZVD_DIM_120) idx3 -= ZVD_DIM_120;

        const uint32_t nz = (uint32_t)(
            (int32_t)vec_120[idx0] |
            (int32_t)vec_120[idx1] |
            (int32_t)vec_120[idx2] |
            (int32_t)vec_120[idx3]
        );
        if (nz == 0U) {
            memset(&out_cube->face_data[cell], 0, 4U);
            memset(&out_cube->vertex_data[cell], 0, 4U);
            continue;
        }

        int8_t f_tmp[4];
        int8_t v_tmp[4];

        zvd_project_face_branchless(
            (int32_t)vec_120[idx0], (int32_t)wave120[idx0],
            hyper_q8, ellip_q8, &f_tmp[0], &v_tmp[0]
        );
        zvd_project_face_branchless(
            (int32_t)vec_120[idx1], (int32_t)wave120[idx1],
            hyper_q8, ellip_q8, &f_tmp[1], &v_tmp[1]
        );
        zvd_project_face_branchless(
            (int32_t)vec_120[idx2], (int32_t)wave120[idx2],
            hyper_q8, ellip_q8, &f_tmp[2], &v_tmp[2]
        );
        zvd_project_face_branchless(
            (int32_t)vec_120[idx3], (int32_t)wave120[idx3],
            hyper_q8, ellip_q8, &f_tmp[3], &v_tmp[3]
        );

        memcpy(&out_cube->face_data[cell], f_tmp, 4U);
        memcpy(&out_cube->vertex_data[cell], v_tmp, 4U);
    }
}

void zvd_bicore_init(ZVD_BiCore120D * restrict core, int tid, int step_deg) {
    if (!core) return;
    zvd_ensure_luts();

    int s = (step_deg == 0) ? 1 : step_deg;
    int phase = tid & 0xFF;
    core->angle_deg_a = (int)zvd_mod360_u32(phase * 37);
    core->angle_deg_b = (int)zvd_mod360_u32(-phase * 55);
    core->step_deg = s;

    for (int r = 0; r < ZVD_CUBE; r++) {
        for (int c = 0; c < ZVD_CUBE; c++) {
            int idx = r * ZVD_CUBE + c;
            uint32_t r_sum = (uint32_t)(r + c + phase);
            uint32_t q3 = (r_sum * 21846U) >> 16;
            int lut_row = (int)(r_sum - ((q3 << 1) + q3));
            int lut_col = ((r * 3) + (c * 4) + (phase & 3)) & 3;
            int val_a = (int)ZVD_LUT_345[lut_row][lut_col];
            int val_b = zvd_pythagorean_directive_lock(-val_a);
            core->matrix_a[idx] = zvd_lukasiewicz_clamp(val_a);
            core->matrix_b[idx] = zvd_lukasiewicz_clamp(val_b);
        }
    }
}

void zvd_bicore_update_rotation(ZVD_BiCore120D * restrict core, double entropy) {
    if (!core) return;
    int ent_step = (int)(entropy * 4.0);
    if (ent_step < 1) ent_step = 1;
    int delta = (int)zvd_mod360_u32(core->step_deg + ent_step);

    core->angle_deg_a = (int)zvd_mod360_u32(core->angle_deg_a + delta);

    int rev_delta = (delta * 3) >> 1;
    core->angle_deg_b = (int)zvd_mod360_u32(core->angle_deg_b - rev_delta);
}

float zvd_verify_dual_symmetry(const ZVD_TetraCube120D * restrict cube) {
    if (!cube) return 0.0f;

    int64_t agree = 0LL;
    int i = 0;

#if defined(__AVX2__)
    const __m256i v_one = _mm256_set1_epi8(1);
    const __m256i v_w4 = _mm256_set1_epi8(4);
    const __m256i v_w3 = _mm256_set1_epi8(3);
    const __m256i v_zero = _mm256_setzero_si256();
    __m256i v_acc = _mm256_setzero_si256();

    for (; i + 32 <= ZVD_CELLS_PER_LAYER; i += 32) {
        const __m256i vf = _mm256_loadu_si256((const __m256i *)(const void *)(cube->face_data + i));
        const __m256i vv = _mm256_loadu_si256((const __m256i *)(const void *)(cube->vertex_data + i));

        const __m256i hi = _mm256_max_epi8(vf, vv);
        const __m256i lo = _mm256_min_epi8(vf, vv);
        const __m256i diff = _mm256_sub_epi8(hi, lo);

        const __m256i eq0 = _mm256_cmpeq_epi8(diff, v_zero);
        const __m256i eq1 = _mm256_cmpeq_epi8(diff, v_one);
        const __m256i term = _mm256_or_si256(
            _mm256_and_si256(eq0, v_w4),
            _mm256_and_si256(eq1, v_w3)
        );
        v_acc = _mm256_add_epi64(v_acc, _mm256_sad_epu8(term, v_zero));
    }

#if defined(__cplusplus)
    alignas(32) uint64_t lanes[4];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(32) uint64_t lanes[4];
#else
    uint64_t lanes[4];
#endif
    _mm256_storeu_si256((__m256i *)(void *)lanes, v_acc);
    agree += (int64_t)(lanes[0] + lanes[1] + lanes[2] + lanes[3]);
#endif

    for (; i < ZVD_CELLS_PER_LAYER; i++) {
        int f = (int)cube->face_data[i];
        int v = (int)cube->vertex_data[i];
        int diff = (f >= v) ? (f - v) : (v - f);
        if (diff <= 1) {
            agree += (int64_t)(4 - diff);
        }
    }

    double score = (double)agree * (1.0 / (double)(ZVD_CELLS_PER_LAYER * 4));
    if (score < 0.0) score = 0.0;
    if (score > 1.0) score = 1.0;
    return (float)score;
}

void zvd_rashomon_audit_120d(const int8_t * restrict state_120, ZVD_RashomonAudit * restrict out_audit) {
    if (!out_audit) return;
    memset(out_audit, 0, sizeof(*out_audit));
    if (!state_120) return;

    int min_v = 127;
    int max_v = -128;
    int64_t sum = 0LL;
    int64_t sum_sq = 0LL;
    int i = 0;

#if defined(__AVX2__)
    __m256i v_min = _mm256_set1_epi8(127);
    __m256i v_max = _mm256_set1_epi8(-128);
    __m256i v_sum32 = _mm256_setzero_si256();
    __m256i v_sumsq64 = _mm256_setzero_si256();
    const __m256i v_one16 = _mm256_set1_epi16(1);

    for (; i + 16 <= ZVD_DIM_120; i += 16) {
        const __m128i raw16 = _mm_loadu_si128((const __m128i *)(const void *)(state_120 + i));
        const __m256i v16 = _mm256_cvtepi8_epi16(raw16);

        const __m256i raw256 = _mm256_broadcastsi128_si256(raw16);
        v_min = _mm256_min_epi8(v_min, raw256);
        v_max = _mm256_max_epi8(v_max, raw256);

        v_sum32 = _mm256_add_epi32(v_sum32, _mm256_madd_epi16(v16, v_one16));

        const __m256i sq32 = _mm256_madd_epi16(v16, v16);
        const __m256i sq_lo = _mm256_cvtepi32_epi64(_mm256_castsi256_si128(sq32));
        const __m256i sq_hi = _mm256_cvtepi32_epi64(_mm256_extracti128_si256(sq32, 1));
        v_sumsq64 = _mm256_add_epi64(v_sumsq64, _mm256_add_epi64(sq_lo, sq_hi));
    }

#if defined(__cplusplus)
    alignas(32) int8_t min_lanes[32];
    alignas(32) int8_t max_lanes[32];
    alignas(32) int32_t sum_lanes[8];
    alignas(32) int64_t sq_lanes[4];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(32) int8_t min_lanes[32];
    _Alignas(32) int8_t max_lanes[32];
    _Alignas(32) int32_t sum_lanes[8];
    _Alignas(32) int64_t sq_lanes[4];
#else
    int8_t min_lanes[32];
    int8_t max_lanes[32];
    int32_t sum_lanes[8];
    int64_t sq_lanes[4];
#endif
    _mm256_storeu_si256((__m256i *)(void *)min_lanes, v_min);
    _mm256_storeu_si256((__m256i *)(void *)max_lanes, v_max);
    _mm256_storeu_si256((__m256i *)(void *)sum_lanes, v_sum32);
    _mm256_storeu_si256((__m256i *)(void *)sq_lanes, v_sumsq64);

    for (int k = 0; k < 16; ++k) {
        if ((int)min_lanes[k] < min_v) min_v = (int)min_lanes[k];
        if ((int)max_lanes[k] > max_v) max_v = (int)max_lanes[k];
    }
    for (int k = 0; k < 8; ++k) {
        sum += (int64_t)sum_lanes[k];
    }
    for (int k = 0; k < 4; ++k) {
        sum_sq += sq_lanes[k];
    }
#endif

    for (; i < ZVD_DIM_120; i++) {
        int v = (int)state_120[i];
        if (v < min_v) min_v = v;
        if (v > max_v) max_v = v;
        sum += (int64_t)v;
        sum_sq += (int64_t)v * (int64_t)v;
    }

    double mean = (double)sum * (1.0 / 120.0);
    double var = ((double)sum_sq * (1.0 / 120.0)) - (mean * mean);
    if (var < 0.0) var = 0.0;
    double std_dev = 0.0;
    if (var > 0.0) {
        double g = (var > 1.0) ? (var * 0.5) : 1.0;
        for (int it = 0; it < 6; ++it) {
            g = 0.5 * (g + (var / g));
        }
        std_dev = g;
    }
    double span = (double)(max_v - min_v);
    double risk = (std_dev * 0.6) + (span * 0.1);

    out_audit->mean_val = mean;
    out_audit->min_val = (double)min_v;
    out_audit->max_val = (double)max_v;
    out_audit->std_val = std_dev;
    out_audit->risk_index = risk;
}

/* === END OF SUBSECTION 2B3 === */
/* === END OF SUBSECTION 2B === */
 /* =====================================================================
 * SUBSECTION 3A1: FORMULAIC MOIRE HELPERS, LEHMER S5 & BICORE INIT
 * ===================================================================== */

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
    uint32_t ui = (uint32_t)i;
    uint32_t sub_block = (ui * 2185U) >> 18;
    uint32_t idx120 = ui - (sub_block * 120U);
    while (idx120 >= 120U) { idx120 -= 120U; sub_block++; }

    uint32_t raw_p = idx120 + (sub_block * 13U);
    uint32_t qp = (raw_p * 2185U) >> 18;
    int idx_p = (int)(raw_p - (qp * 120U));
    while (idx_p >= 120) idx_p -= 120;

    uint32_t raw_p2 = (uint32_t)idx_p + 41U + (sub_block * 7U);
    uint32_t qp2 = (raw_p2 * 2185U) >> 18;
    int idx_p2 = (int)(raw_p2 - (qp2 * 120U));
    while (idx_p2 >= 120) idx_p2 -= 120;

    uint32_t raw_p3 = (uint32_t)idx_p + 83U + (sub_block * 11U);
    uint32_t qp3 = (raw_p3 * 2185U) >> 18;
    int idx_p3 = (int)(raw_p3 - (qp3 * 120U));
    while (idx_p3 >= 120) idx_p3 -= 120;

    int p1 = (int)synth[idx_p];
    int p2 = (int)synth[idx_p2];
    int p3 = (int)synth[idx_p3];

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
    if (!passphrase) return 0ULL;
    return zvd_fast_hash64((const uint8_t *)passphrase, strlen(passphrase));
}

static void zvd_moire_build_synth_120(
    uint64_t p_hash,
    const char *passphrase,
    size_t block_index,
    int8_t out_synth_120[ZVD_DIM_120]
) {
    (void)passphrase;
    uint64_t st = p_hash ^ (((uint64_t)block_index + 1ULL) * 0x9E3779B97F4A7C15ULL);
    for (int g = 0; g < 15; g++) {
        uint64_t g_seed = ((uint64_t)(uint32_t)g + 1ULL) * 0x9E3779B97F4A7C15ULL;
        st = (3ULL * st) + (4ULL * g_seed) + (5ULL * (st ^ g_seed)) + 150ULL;
        st ^= st >> 29;
        st *= 0xBF58476D1CE4E5B9ULL;
        st ^= st >> 31;
        uint64_t w = st;
        int base = g << 3;
        for (int b = 0; b < 8; b++) {
            uint32_t u = (uint32_t)((w >> (b << 3)) & 0xFFU);
            out_synth_120[base + b] = (int8_t)((int)((u * 5U) >> 8) - 2);
        }
    }
}

void zvd_bicore_init_from_key(ZVD_BiCore120D * restrict core, int tid, const char *passphrase) {
    if (!core || !passphrase) return;
    uint64_t p_hash = zvd_fast_hash64((const uint8_t *)passphrase, strlen(passphrase));
    const int mid = ZVD_CUBE >> 1;
    for (int x = 0; x < ZVD_CUBE; x++) {
        for (int y = 0; y < ZVD_CUBE; y++) {
            int idx = x * ZVD_CUBE + y;
            if (x == mid && y == mid) {
                core->matrix_a[idx] = 0;
                core->matrix_b[idx] = 0;
            } else {
                uint64_t m_mix = (3ULL * p_hash) + (4ULL * (uint64_t)idx) + (5ULL * (p_hash ^ (uint64_t)idx)) + 150ULL;
                uint32_t u5 = (uint32_t)((m_mix ^ (m_mix >> 17)) & 0xFFU);
                int val_a = (int)((u5 * 5U) >> 8) - 2;
                if (((x + y) & 1) != 0) val_a = -val_a;
                int8_t ca = zvd_lukasiewicz_clamp(val_a);
                core->matrix_a[idx] = ca;
                core->matrix_b[idx] = zvd_lukasiewicz_clamp(-((int)ca));
            }
        }
    }
    uint32_t ang_a_raw = (uint32_t)((p_hash & 0xFFFFULL) + (uint64_t)((uint32_t)tid * 37U));
    uint32_t ang_b_raw = (uint32_t)(((p_hash >> 16) & 0xFFFFULL) + (uint64_t)((uint32_t)tid * 53U));
    core->angle_deg_a = (int)zvd_mod360_u32((int)ang_a_raw);
    core->angle_deg_b = (int)zvd_mod360_u32((int)ang_b_raw);

    uint32_t r17 = (uint32_t)((p_hash >> 32) & 0xFFFFU);
    uint32_t q17 = (r17 * 3855U) >> 16;
    uint32_t rem17 = r17 - (q17 * 17U);
    if (rem17 >= 17U) rem17 -= 17U;
    core->step_deg = (int)(3U + rem17);
}

/* === END OF SUBSECTION 3A1 === */
/* =====================================================================
 * SUBSECTION 3.1: 64-BIT LUKASIEWICZ-GODEL-ZAVODUK WAVE PIPELINE
 * ===================================================================== */

static inline uint64_t zvd_rotl64(uint64_t x, unsigned int r) {
    r &= 63U;
    return (r == 0U) ? x : ((x << r) | (x >> (64U - r)));
}

static inline uint64_t zvd_rotr64(uint64_t x, unsigned int r) {
    r &= 63U;
    return (r == 0U) ? x : ((x >> r) | (x << (64U - r)));
}

static inline uint64_t zvd_inv_mod2_64(uint64_t odd_val) {
    uint64_t x = odd_val | 1ULL;
    for (int iter = 0; iter < 6; iter++) {
        x = x * (2ULL - (odd_val * x));
    }
    return x;
}

static inline uint64_t zvd_load_u64_le(const uint8_t * restrict p) {
    uint64_t v = 0ULL;
    memcpy(&v, p, 8U);
    return v;
}

static inline void zvd_store_u64_le(uint8_t * restrict p, uint64_t v) {
    memcpy(p, &v, 8U);
}

typedef struct {
    uint64_t k_even;
    uint64_t k_odd;
    uint64_t inv_k_even;
    uint64_t inv_k_odd;
    uint64_t acc_l_init;
    uint64_t acc_r_init;
    uint64_t wave_step_l;
    uint64_t wave_step_r;
} ZVD_Wave64Schedule;

static void zvd_build_wave64_schedule(
    const int8_t * restrict synth,
    uint64_t p_hash,
    size_t block_index,
    uint8_t pipe_salt,
    ZVD_Wave64Schedule * restrict out_sched
) {
    uint64_t acc_e = 0x9E3779B97F4A7C15ULL ^ p_hash ^ ((uint64_t)block_index * 0xBF58476D1CE4E5B9ULL);
    uint64_t acc_o = 0x94D049BB133111EBULL ^ zvd_rotl64(p_hash, 17U) ^ ((uint64_t)pipe_salt * 0xD6E8FEB86659FD93ULL);
    uint64_t mix_l = acc_e;
    uint64_t mix_r = acc_o;

    for (int i = 0; i < ZVD_DIM_120; i += 8) {
        uint64_t sv = 0ULL;
        memcpy(&sv, synth + i, 8U);
        uint64_t m_e = (3ULL * acc_e) + (4ULL * sv) + (5ULL * (acc_e ^ sv)) + 150ULL;
        uint64_t m_o = (3ULL * acc_o) + (4ULL * sv) + (5ULL * (acc_o ^ sv)) + 150ULL;
        acc_e = (acc_e * 1315423911ULL) ^ zvd_rotl64(m_e, (unsigned int)(((i * 7) + 6) & 63));
        acc_o = (acc_o * 2654435761ULL) ^ zvd_rotl64(m_o, (unsigned int)(((i * 11) + 24) & 63));
        mix_l += acc_e ^ zvd_rotr64(acc_o, 13U);
        mix_r ^= acc_o + zvd_rotl64(acc_e, 29U);
    }

    uint64_t k_even = (acc_e << 1) | 1ULL;
    uint64_t k_odd = (acc_o << 1) | 1ULL;
    if (k_even == k_odd) k_odd ^= 0x100ULL;

    out_sched->k_even = k_even;
    out_sched->k_odd = k_odd;
    out_sched->inv_k_even = zvd_inv_mod2_64(k_even);
    out_sched->inv_k_odd = zvd_inv_mod2_64(k_odd);
    out_sched->acc_l_init = mix_l;
    out_sched->acc_r_init = mix_r;
    out_sched->wave_step_l = zvd_rotl64(k_even ^ mix_l, 17U) | 1ULL;
    out_sched->wave_step_r = zvd_rotl64(k_odd ^ mix_r, 31U) | 1ULL;
}

static inline void zvd_wave64_encrypt_row(
    uint64_t * restrict l_io,
    uint64_t * restrict r_io,
    uint64_t * restrict acc_l,
    uint64_t * restrict acc_r,
    const ZVD_Wave64Schedule * restrict sched
) {
    uint64_t al = *acc_l + sched->wave_step_l;
    uint64_t ar = *acc_r ^ sched->wave_step_r;
    uint64_t lgz = (3ULL * al) + (4ULL * ar) + (5ULL * (al ^ ar)) + 150ULL;

    uint64_t l = zvd_rotl64((*l_io ^ al) + lgz, 17U) * sched->k_even;
    uint64_t r = zvd_rotl64((*r_io ^ ar) + (lgz ^ al), 31U) * sched->k_odd;

    l ^= zvd_rotl64(r, 24U);
    r ^= zvd_rotl64(l, 41U);

    *l_io = l;
    *r_io = r;
    *acc_l = al ^ zvd_rotl64(l, 7U);
    *acc_r = ar + zvd_rotr64(r, 11U);
}

static inline void zvd_wave64_decrypt_row(
    uint64_t * restrict l_io,
    uint64_t * restrict r_io,
    uint64_t * restrict acc_l,
    uint64_t * restrict acc_r,
    const ZVD_Wave64Schedule * restrict sched
) {
    uint64_t al = *acc_l + sched->wave_step_l;
    uint64_t ar = *acc_r ^ sched->wave_step_r;
    uint64_t lgz = (3ULL * al) + (4ULL * ar) + (5ULL * (al ^ ar)) + 150ULL;

    uint64_t l = *l_io;
    uint64_t r = *r_io;

    *acc_l = al ^ zvd_rotl64(l, 7U);
    *acc_r = ar + zvd_rotr64(r, 11U);

    r ^= zvd_rotl64(l, 41U);
    l ^= zvd_rotl64(r, 24U);

    *l_io = (zvd_rotr64(l * sched->inv_k_even, 17U) - lgz) ^ al;
    *r_io = (zvd_rotr64(r * sched->inv_k_odd, 31U) - (lgz ^ al)) ^ ar;
}

static void zvd_wave64_tail_crypt_decrypt(
    uint8_t * restrict tail_ptr,
    size_t tail_len,
    uint64_t acc_l,
    uint64_t acc_r,
    bool encrypt
) {
    if (!tail_ptr || tail_len == 0U) return;

    uint64_t ks = acc_l ^ zvd_rotl64(acc_r, 19U);
    for (size_t k = 0U; k < tail_len; k++) {
        uint8_t stream_byte = (uint8_t)((ks >> ((k & 7U) * 8U)) & 0xFFU);
        uint8_t add_term = (uint8_t)((stream_byte + (uint8_t)((k * 29U) + 7U)) & 0xFFU);

        if (encrypt) {
            uint8_t v = (uint8_t)((tail_ptr[k] + add_term) & 0xFFU);
            tail_ptr[k] = (uint8_t)(v ^ stream_byte);
        } else {
            uint8_t v = (uint8_t)(tail_ptr[k] ^ stream_byte);
            tail_ptr[k] = (uint8_t)((v - add_term) & 0xFFU);
        }

        if ((k & 7U) == 7U) {
            ks = zvd_rotl64(ks + 0x9E3779B97F4A7C15ULL, 13U);
        }
    }
}

static inline void zvd_wave64_crypt_span_fast(
    uint8_t * restrict buf,
    size_t len,
    const ZVD_Wave64Schedule * restrict sched,
    uint64_t span_seed,
    bool encrypt
) {
    if (!buf || len == 0U || !sched) return;

    /* Mask-63 initialization across 4 parallel 128-bit wave lanes */
    uint64_t al0 = sched->acc_l_init ^ span_seed;
    uint64_t ar0 = sched->acc_r_init ^ zvd_rotl64(span_seed, 23U);
    uint64_t al1 = al0 ^ zvd_rotl64(sched->wave_step_l, 13U);
    uint64_t ar1 = ar0 + zvd_rotr64(sched->wave_step_r, 17U);
    uint64_t al2 = al0 + zvd_rotl64(sched->wave_step_r, 29U);
    uint64_t ar2 = ar0 ^ zvd_rotr64(sched->wave_step_l, 31U);
    uint64_t al3 = al0 ^ zvd_rotl64(span_seed, 41U);
    uint64_t ar3 = ar0 + zvd_rotr64(span_seed, 47U);

    const size_t full_q64 = len >> 6;
    const size_t body64 = full_q64 << 6;
    const size_t rem64 = len - body64;

    for (size_t q = 0U; q < full_q64; ++q) {
        uint8_t *p = buf + (q << 6);

#if defined(__GNUC__) || defined(__clang__)
        if (q + 1U < full_q64) {
            __builtin_prefetch(p + 64U, 1, 3);
        }
#endif

        uint64_t l0 = zvd_load_u64_le(p + 0U);
        uint64_t r0 = zvd_load_u64_le(p + 8U);
        uint64_t l1 = zvd_load_u64_le(p + 16U);
        uint64_t r1 = zvd_load_u64_le(p + 24U);
        uint64_t l2 = zvd_load_u64_le(p + 32U);
        uint64_t r2 = zvd_load_u64_le(p + 40U);
        uint64_t l3 = zvd_load_u64_le(p + 48U);
        uint64_t r3 = zvd_load_u64_le(p + 56U);

        /* Cross-resonance exchange in Z_64 (identical for encrypt & decrypt) */
        const uint64_t cross02 = zvd_rotl64(al0 ^ ar2, 19U);
        const uint64_t cross13 = zvd_rotl64(al1 + ar3, 23U);
        al0 ^= cross13;
        ar2 += cross02;
        al1 += cross02;
        ar3 ^= cross13;

        if (encrypt) {
            zvd_wave64_encrypt_row(&l0, &r0, &al0, &ar0, sched);
            zvd_wave64_encrypt_row(&l1, &r1, &al1, &ar1, sched);
            zvd_wave64_encrypt_row(&l2, &r2, &al2, &ar2, sched);
            zvd_wave64_encrypt_row(&l3, &r3, &al3, &ar3, sched);
        } else {
            zvd_wave64_decrypt_row(&l0, &r0, &al0, &ar0, sched);
            zvd_wave64_decrypt_row(&l1, &r1, &al1, &ar1, sched);
            zvd_wave64_decrypt_row(&l2, &r2, &al2, &ar2, sched);
            zvd_wave64_decrypt_row(&l3, &r3, &al3, &ar3, sched);
        }

        zvd_store_u64_le(p + 0U, l0);
        zvd_store_u64_le(p + 8U, r0);
        zvd_store_u64_le(p + 16U, l1);
        zvd_store_u64_le(p + 24U, r1);
        zvd_store_u64_le(p + 32U, l2);
        zvd_store_u64_le(p + 40U, r2);
        zvd_store_u64_le(p + 48U, l3);
        zvd_store_u64_le(p + 56U, r3);
    }

    if (rem64 > 0U) {
        const uint64_t acc_l = al0 ^ al1 ^ al2 ^ al3;
        const uint64_t acc_r = ar0 + ar1 + ar2 + ar3;

        uint8_t *tail_p = buf + body64;
        const size_t rem_rows = rem64 >> 4;
        uint64_t row_al = acc_l;
        uint64_t row_ar = acc_r;

        for (size_t r = 0U; r < rem_rows; ++r) {
            uint8_t *rp = tail_p + (r << 4);
            uint64_t rl = zvd_load_u64_le(rp + 0U);
            uint64_t rr = zvd_load_u64_le(rp + 8U);
            if (encrypt) {
                zvd_wave64_encrypt_row(&rl, &rr, &row_al, &row_ar, sched);
            } else {
                zvd_wave64_decrypt_row(&rl, &rr, &row_al, &row_ar, sched);
            }
            zvd_store_u64_le(rp + 0U, rl);
            zvd_store_u64_le(rp + 8U, rr);
        }

        const size_t byte_rem = rem64 & 15U;
        if (byte_rem > 0U) {
            zvd_wave64_tail_crypt_decrypt(
                tail_p + (rem_rows << 4), byte_rem, row_al, row_ar, encrypt
            );
        }
    }
}

void zvd_120d_moire_crypt_buffer(
    uint8_t * restrict buf,
    size_t len,
    const char *passphrase,
    size_t block_index,
    bool encrypt
) {
    if (!buf || len == 0U) return;

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t p_hash = zvd_moire_get_pass_hash(key);
    int8_t synth[ZVD_DIM_120];
    zvd_moire_build_synth_120(p_hash, key, block_index, synth);
    ZVD_Wave64Schedule sched;
    zvd_build_wave64_schedule(synth, p_hash, block_index, (uint8_t)(block_index & 0xFFU), &sched);

    uint64_t span_seed = ((uint64_t)block_index + 1ULL) * 0xBF58476D1CE4E5B9ULL;
    zvd_wave64_crypt_span_fast(buf, len, &sched, span_seed, encrypt);
}

static inline void zvd_codec345_crypt_monolith_334(
    uint8_t raw_cube[334],
    const ZVD_Wave64Schedule * restrict base_sched,
    uint64_t p_hash,
    size_t mono_idx,
    bool encrypt
) {
    (void)p_hash;
    uint64_t span_seed = ((uint64_t)mono_idx + 1ULL) * 0x9E3779B97F4A7C15ULL;
    zvd_wave64_crypt_span_fast(raw_cube, 334U, base_sched, span_seed, encrypt);
}

/* === END OF SUBSECTION 3.1 === */
/* =====================================================================
 * CODEC 3-4-5 KEYED STREAM ENCODE / DECODE
 * ===================================================================== */

static inline size_t zvd_ceil_div_322(size_t n) {
    if (n == 0U) return 0U;
    size_t num = n + 321U;
    size_t q = ((num >> 1) * 407U) >> 16;
    if ((q + 1U) * 322U <= num) ++q;
    return q;
}

ZVD_Monolith334 *zvd_codec345_encode_stream_keyed(
    const uint8_t * restrict data,
    size_t len,
    const char *passphrase,
    size_t * restrict out_count
) {
    if (out_count) *out_count = 0U;
    if (!data || len == 0U || !out_count) return NULL;

    zvd_ensure_luts();
    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t p_hash = zvd_moire_get_pass_hash(key);
    int8_t synth[ZVD_DIM_120];
    zvd_moire_build_synth_120(p_hash, key, 0U, synth);
    ZVD_Wave64Schedule base_sched;
    zvd_build_wave64_schedule(synth, p_hash, 0U, 0x5AU, &base_sched);

    const size_t payload_per_mono = (size_t)(ZVD_MONOLITH_SIZE - 12);
    size_t num_monos = zvd_ceil_div_322(len);
    if (num_monos == 0U) num_monos = 1U;

    ZVD_Monolith334 *monos = (ZVD_Monolith334 *)calloc(num_monos, sizeof(ZVD_Monolith334));
    if (!monos) return NULL;

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(num_monos >= 16U)
#endif
    for (size_t m = 0U; m < num_monos; m++) {
        alignas(64) uint8_t raw_cube[(size_t)ZVD_MONOLITH_SIZE];
        memset(raw_cube, 0, sizeof(raw_cube));
        size_t src_off = m * payload_per_mono;
        size_t chunk_sz = len - src_off;
        if (chunk_sz > payload_per_mono) chunk_sz = payload_per_mono;

        uint64_t len64 = (uint64_t)len;
        memcpy(raw_cube + 0U, &len64, 8U);
        memcpy(raw_cube + 8U, "ZVD3", 4U);
        memcpy(raw_cube + 12U, data + src_off, chunk_sz);

        zvd_codec345_crypt_monolith_334(raw_cube, &base_sched, p_hash, m, true);

        memcpy(monos[m].face_packed, raw_cube, (size_t)ZVD_LAYER_BYTES);
        memcpy(monos[m].vertex_packed, raw_cube + (size_t)ZVD_LAYER_BYTES, (size_t)ZVD_LAYER_BYTES);
    }

    *out_count = num_monos;
    return monos;
}

uint8_t *zvd_codec345_decode_stream_keyed(
    const ZVD_Monolith334 * restrict monoliths,
    size_t count,
    const char *passphrase,
    size_t * restrict out_len,
    bool * restrict out_bit_perfect
) {
    if (out_len) *out_len = 0U;
    if (out_bit_perfect) *out_bit_perfect = false;
    if (!monoliths || count == 0U || !out_len) return NULL;

    zvd_ensure_luts();
    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t p_hash = zvd_moire_get_pass_hash(key);
    int8_t synth[ZVD_DIM_120];
    zvd_moire_build_synth_120(p_hash, key, 0U, synth);
    ZVD_Wave64Schedule base_sched;
    zvd_build_wave64_schedule(synth, p_hash, 0U, 0x5AU, &base_sched);

    const size_t payload_per_mono = (size_t)(ZVD_MONOLITH_SIZE - 12);
    size_t max_cap = count * payload_per_mono;

    alignas(64) uint8_t cube0[(size_t)ZVD_MONOLITH_SIZE];
    memcpy(cube0, monoliths[0].face_packed, (size_t)ZVD_LAYER_BYTES);
    memcpy(cube0 + (size_t)ZVD_LAYER_BYTES, monoliths[0].vertex_packed, (size_t)ZVD_LAYER_BYTES);
    zvd_codec345_crypt_monolith_334(cube0, &base_sched, p_hash, 0U, false);

    if (memcmp(cube0 + 8U, "ZVD3", 4U) != 0) {
        return NULL;
    }

    uint64_t expected_total = 0ULL;
    memcpy(&expected_total, cube0 + 0U, 8U);
    if (expected_total == 0ULL || expected_total > (uint64_t)max_cap) {
        return NULL;
    }

    size_t needed_monos = zvd_ceil_div_322((size_t)expected_total);
    if (needed_monos != count) {
        return NULL;
    }

    uint8_t *out_buf = (uint8_t *)malloc((size_t)expected_total);
    if (!out_buf) return NULL;

    size_t first_take = ((size_t)expected_total < payload_per_mono) ? (size_t)expected_total : payload_per_mono;
    memcpy(out_buf, cube0 + 12U, first_take);

    int any_err = 0;
    if (count > 1U) {
#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(count >= 16U)
#endif
        for (size_t m = 1U; m < count; m++) {
            int local_err = 0;
#ifdef _OPENMP
#pragma omp atomic read
#endif
            local_err = any_err;

            if (!local_err) {
                alignas(64) uint8_t raw_cube[(size_t)ZVD_MONOLITH_SIZE];
                memcpy(raw_cube, monoliths[m].face_packed, (size_t)ZVD_LAYER_BYTES);
                memcpy(raw_cube + (size_t)ZVD_LAYER_BYTES, monoliths[m].vertex_packed, (size_t)ZVD_LAYER_BYTES);

                zvd_codec345_crypt_monolith_334(raw_cube, &base_sched, p_hash, m, false);

                uint64_t hdr_len64 = 0ULL;
                memcpy(&hdr_len64, raw_cube + 0U, 8U);

                if (memcmp(raw_cube + 8U, "ZVD3", 4U) != 0 || hdr_len64 != expected_total) {
#ifdef _OPENMP
#pragma omp atomic write
#endif
                    any_err = 1;
                } else {
                    size_t dst_off = m * payload_per_mono;
                    size_t rem_needed = (size_t)expected_total - dst_off;
                    size_t take = (rem_needed < payload_per_mono) ? rem_needed : payload_per_mono;
                    memcpy(out_buf + dst_off, raw_cube + 12U, take);
                }
            }
        }
    }

    if (any_err != 0) {
        free(out_buf);
        return NULL;
    }

    *out_len = (size_t)expected_total;
    if (out_bit_perfect) *out_bit_perfect = true;
    return out_buf;
}

ZVD_Monolith334 *zvd_codec345_encode_stream(
    const uint8_t * restrict data,
    size_t len,
    size_t * restrict out_count
) {
    return zvd_codec345_encode_stream_keyed(data, len, ZVD_DEFAULT_MASTER_KEY, out_count);
}

uint8_t *zvd_codec345_decode_stream(
    const ZVD_Monolith334 * restrict monoliths,
    size_t count,
    size_t * restrict out_len,
    bool * restrict out_bit_perfect
) {
    return zvd_codec345_decode_stream_keyed(monoliths, count, ZVD_DEFAULT_MASTER_KEY, out_len, out_bit_perfect);
}

/* =====================================================================
 * END OF SUBSECTION 3A2
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 3B (PART ONE): KIRCHHOFF-LGZ-HORNER ENTROPY & OPTICS
 * ===================================================================== */

#ifndef ZVD_OPTIC_COMPRESS_ENTROPY_MAX
#define ZVD_OPTIC_COMPRESS_ENTROPY_MAX 6.80
#endif

#if defined(__cplusplus)
#define ZVD_ALIGN64 alignas(64)
#else
#define ZVD_ALIGN64 _Alignas(64)
#endif

static inline uint32_t zvd_mod120_u32(uint32_t x) {
    uint32_t q = (x * 2185U) >> 18;
    uint32_t r = x - (q * 120U);
    while (r >= 120U) {
        r -= 120U;
    }
    return r;
}

static inline double zvd_kirchhoff_lgz_horner_entropy(const uint8_t * restrict data, size_t len) {
    if (!data || len == 0U) return 0.0;

    const size_t sample_len = (len <= 512U) ? len : 512U;
    size_t vac_count = 0U;
    uint64_t i_in = 0ULL;
    uint64_t i_out = 0ULL;
    uint64_t grad_sum = 0ULL;
    size_t i = 0U;

#if defined(__AVX2__)
    const __m256i v_128 = _mm256_set1_epi8((char)-128);
    const __m256i v_0 = _mm256_setzero_si256();
    const __m256i v_62 = _mm256_set1_epi8(62);
    const __m256i v_63 = _mm256_set1_epi8(63);
    const __m256i v_64 = _mm256_set1_epi8(64);

    __m256i v_acc_in = _mm256_setzero_si256();
    __m256i v_acc_out = _mm256_setzero_si256();
    __m256i v_acc_grad = _mm256_setzero_si256();
    uint8_t prev_tail = data[0];

    for (; i + 32U <= sample_len; i += 32U) {
        const __m256i cur = _mm256_loadu_si256((const __m256i *)(const void *)(data + i));

        /* Vacuum 62-63-64 detector: {0, 62, 63, 64} */
        const __m256i m0 = _mm256_cmpeq_epi8(cur, v_0);
        const __m256i m62 = _mm256_cmpeq_epi8(cur, v_62);
        const __m256i m63 = _mm256_cmpeq_epi8(cur, v_63);
        const __m256i m64 = _mm256_cmpeq_epi8(cur, v_64);
        const __m256i v_mask = _mm256_or_si256(
            _mm256_or_si256(m0, m62),
            _mm256_or_si256(m63, m64)
        );
        const uint32_t mov = (uint32_t)_mm256_movemask_epi8(v_mask);
        if (mov != 0U) {
#if defined(__GNUC__) || defined(__clang__)
            vac_count += (size_t)__builtin_popcount(mov);
#else
            for (unsigned b = 0U; b < 32U; ++b) {
                vac_count += (size_t)((mov >> b) & 1U);
            }
#endif
        }

        /* Kirchhoff currents at neutral node 128 */
        const __m256i cur_in = _mm256_subs_epu8(cur, v_128);
        const __m256i cur_out = _mm256_subs_epu8(v_128, cur);
        v_acc_in = _mm256_add_epi64(v_acc_in, _mm256_sad_epu8(cur_in, v_0));
        v_acc_out = _mm256_add_epi64(v_acc_out, _mm256_sad_epu8(cur_out, v_0));

        /* Longitudinal gradient |b[i] - b[i-1]| without memcpy */
        __m256i prev_v;
        if (i == 0U) {
            const __m256i hi_shift = _mm256_permute2x128_si256(cur, cur, 0x03);
            const __m256i shifted = _mm256_alignr_epi8(cur, hi_shift, 15);
            prev_v = _mm256_blend_epi32(cur, shifted, 0xFE);
            /* Zero out lane-0 self-difference via lane-0 blend */
            const __m256i lane0_mask = _mm256_setr_epi8(
                0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
                -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
            prev_v = _mm256_blendv_epi8(cur, prev_v, lane0_mask);
        } else {
            prev_v = _mm256_loadu_si256((const __m256i *)(const void *)(data + i - 1U));
        }
        const __m256i g_hi = _mm256_max_epu8(cur, prev_v);
        const __m256i g_lo = _mm256_min_epu8(cur, prev_v);
        v_acc_grad = _mm256_add_epi64(v_acc_grad, _mm256_sad_epu8(_mm256_sub_epi8(g_hi, g_lo), v_0));
        prev_tail = data[i + 31U];
    }

#if defined(__cplusplus)
    alignas(32) uint64_t in_lanes[4];
    alignas(32) uint64_t out_lanes[4];
    alignas(32) uint64_t grad_lanes[4];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(32) uint64_t in_lanes[4];
    _Alignas(32) uint64_t out_lanes[4];
    _Alignas(32) uint64_t grad_lanes[4];
#else
    uint64_t in_lanes[4];
    uint64_t out_lanes[4];
    uint64_t grad_lanes[4];
#endif
    _mm256_storeu_si256((__m256i *)(void *)in_lanes, v_acc_in);
    _mm256_storeu_si256((__m256i *)(void *)out_lanes, v_acc_out);
    _mm256_storeu_si256((__m256i *)(void *)grad_lanes, v_acc_grad);
    i_in += in_lanes[0] + in_lanes[1] + in_lanes[2] + in_lanes[3];
    i_out += out_lanes[0] + out_lanes[1] + out_lanes[2] + out_lanes[3];
    grad_sum += grad_lanes[0] + grad_lanes[1] + grad_lanes[2] + grad_lanes[3];

    if (i > 0U && i < sample_len) {
        const uint8_t cur_b = data[i];
        grad_sum += (cur_b >= prev_tail) ? (uint64_t)(cur_b - prev_tail) : (uint64_t)(prev_tail - cur_b);
    }
#endif

    for (; i < sample_len; ++i) {
        const uint8_t b = data[i];
        if (b == 0U || b == 62U || b == 63U || b == 64U) {
            vac_count++;
        }
        if (b > 128U) {
            i_in += (uint64_t)(b - 128U);
        } else if (b < 128U) {
            i_out += (uint64_t)(128U - b);
        }
        if (i > 0U) {
            const uint8_t p = data[i - 1U];
            grad_sum += (b >= p) ? (uint64_t)(b - p) : (uint64_t)(p - b);
        }
    }

    if ((vac_count * 20U) >= sample_len) {
        return 0.0;
    }

    const uint64_t i_total = i_in + i_out;
    const uint64_t i_diff = (i_in >= i_out) ? (i_in - i_out) : (i_out - i_in);
    const double k_imb = (double)i_diff / ((double)i_total + 1.0);

    const double e3 = 3.0 * ((double)i_total / ((double)sample_len * 64.0));
    const double grad_denom = (sample_len > 1U) ? ((double)(sample_len - 1U) * (256.0 / 3.0)) : (256.0 / 3.0);
    const double e4 = 4.0 * ((double)grad_sum / grad_denom);

    const double hyp = sqrt((e3 * e3) + (e4 * e4));
    double h_norm = hyp / 5.0;
    if (h_norm < 0.0) h_norm = 0.0;

    double u = h_norm * (1.0 - (0.75 * k_imb));
    if (u < 0.0) u = 0.0;
    if (u > 1.0) u = 1.0;

    const double u2 = u * u;
    const double poly = u * (1.0 + (u2 * 0.5 * (0.25 - (u2 / 120.0)))) + (u * (150.0 / 2048.0));
    double ent = poly * 7.45;
    if (ent < 0.0) ent = 0.0;
    if (ent > 8.0) ent = 8.0;
    return ent;
}

static uint64_t zvd_huygens_optic_channel_wave(uint16_t src_rack, uint16_t dst_rack, const char *passphrase) {
    zvd_ensure_luts();

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t key_h = zvd_fast_hash64((const uint8_t *)key, strlen(key));

    uint32_t raw_a = ((uint32_t)src_rack * 12U) + ((uint32_t)key_h & 0xFFU);
    uint32_t raw_b = ((uint32_t)dst_rack * 24U) + (((uint32_t)(key_h >> 16)) & 0xFFU);
    int idx_a = (int)zvd_mod120_u32(raw_a);
    int idx_b = (int)zvd_mod120_u32(raw_b);

    int32_t w_a = (int32_t)zvd_icosa_wave_q15(idx_a);
    int32_t w_b = (int32_t)zvd_icosa_wave_q15(idx_b);

    uint64_t diff_u = (uint64_t)((w_a >= w_b) ? (w_a - w_b) : (w_b - w_a));
    uint64_t avg_ab = (uint64_t)(((int64_t)w_a + (int64_t)w_b) >> 1);
    uint64_t coh_u = (uint64_t)((int64_t)avg_ab + 32768LL);

    uint64_t rack_bridge = (3ULL * (uint64_t)src_rack) +
                           (4ULL * (uint64_t)dst_rack) +
                           (5ULL * ((uint64_t)src_rack ^ (uint64_t)dst_rack)) +
                           150ULL;

    uint64_t wave = key_h ^
                    ((uint64_t)src_rack << 32) ^
                    ((uint64_t)dst_rack << 16) ^
                    (diff_u * 0x9E3779B97F4A7C15ULL) ^
                    (coh_u * 0xBF58476D1CE4E5B9ULL) ^
                    (rack_bridge * 0x94D049BB133111EBULL);

    wave ^= wave >> 30;
    wave *= 0xBF58476D1CE4E5B9ULL;
    wave ^= wave >> 27;
    wave *= 0x94D049BB133111EBULL;
    wave ^= wave >> 31;
    return wave;
}
/* =====================================================================
 * SUBSECTION 3B (PART TWO): OPTIC FRAME PACK & UNPACK
 * ===================================================================== */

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
    if (payload_len > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES) return false;

    zvd_ensure_luts();

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    const size_t hdr_sz = sizeof(ZVD_OpticDatacenterHeader);
    if (out_buf_cap < hdr_sz) return false;

    const size_t max_avail = out_buf_cap - hdr_sz;
    if (max_avail == 0U && payload_len > 0U) return false;

    uint8_t *body_dst = out_buf + hdr_sz;
    uint32_t flags_and_len = 0U;
    size_t body_len = 0U;

    const double ent = (payload_len > 0U) ? zvd_kirchhoff_lgz_horner_entropy(payload, payload_len) : 0.0;
    const bool try_compress = (payload_len >= (ZVD_LZ4_MIN_MATCH + 2U)) &&
                              (ent < ZVD_OPTIC_COMPRESS_ENTROPY_MAX);

    if (try_compress) {
        const size_t comp_sz = zvd_lz4_compress_block_stack(payload, payload_len, body_dst, max_avail);
        if (comp_sz > 0U && comp_sz < payload_len) {
            body_len = comp_sz;
            flags_and_len = ZVD_OPTIC_FLAG_COMPRESSED | (uint32_t)body_len;
        }
    }

    if (body_len == 0U) {
        if (payload_len > max_avail) return false;
        if (payload_len > 0U) {
            memcpy(body_dst, payload, payload_len);
        }
        body_len = payload_len;
        flags_and_len = (uint32_t)body_len;
    }

    const uint64_t raw_hash = zvd_fast_hash64(payload, payload_len);
    const uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
    const uint64_t sealed_hash = raw_hash ^ channel_wave;

    if (body_len > 0U) {
        const size_t block_idx = ((size_t)src_rack << 16) ^ (size_t)dst_rack ^ (body_len & 0xFFFFU);
        zvd_120d_moire_crypt_buffer(body_dst, body_len, key, block_idx, true);
    }

    ZVD_OpticDatacenterHeader hdr;
    memcpy(hdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN);
    hdr.source_rack_id = src_rack;
    hdr.target_rack_id = dst_rack;
    hdr.optic_payload_len = flags_and_len;
    hdr.optical_channel_hash = sealed_hash;

    memcpy(out_buf, &hdr, hdr_sz);
    *out_size = hdr_sz + body_len;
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
    if (payload_len) *payload_len = 0U;

    const size_t hdr_sz = sizeof(ZVD_OpticDatacenterHeader);
    if (!packet || packet_size < hdr_sz) return false;

    zvd_ensure_luts();

    ZVD_OpticDatacenterHeader hdr;
    memcpy(&hdr, packet, hdr_sz);

    if (memcmp(hdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN) != 0) {
        return false;
    }

    if (src_rack) *src_rack = hdr.source_rack_id;
    if (dst_rack) *dst_rack = hdr.target_rack_id;

    const bool is_compressed = (hdr.optic_payload_len & ZVD_OPTIC_FLAG_COMPRESSED) != 0U;
    const size_t body_len = (size_t)(hdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);

    if (body_len > packet_size - hdr_sz) return false;
    if (body_len > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES) return false;

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    const uint8_t *body_src = packet + hdr_sz;

    ZVD_ALIGN64 uint8_t work_buf[ZVD_OPTIC_MAX_BLOCK_BYTES];
    if (body_len > 0U) {
        memcpy(work_buf, body_src, body_len);
    }

    const size_t block_idx = ((size_t)hdr.source_rack_id << 16) ^ (size_t)hdr.target_rack_id ^ (body_len & 0xFFFFU);

    if (body_len > 0U) {
        zvd_120d_moire_crypt_buffer(work_buf, body_len, key, block_idx, false);
    }

    size_t actual_len = 0U;
    if (body_len == 0U) {
        actual_len = 0U;
    } else if (is_compressed) {
        if (out_payload != NULL && out_cap >= (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES) {
            if (!zvd_lz4_decompress_block_safe(work_buf, body_len, out_payload, out_cap, &actual_len)) {
                return false;
            }
        } else {
            ZVD_ALIGN64 uint8_t decomp_buf[ZVD_OPTIC_MAX_BLOCK_BYTES];
            if (!zvd_lz4_decompress_block_safe(work_buf, body_len, decomp_buf, sizeof(decomp_buf), &actual_len)) {
                return false;
            }
            if (actual_len > 0U) {
                if (!out_payload || out_cap < actual_len) return false;
                memcpy(out_payload, decomp_buf, actual_len);
            }
        }
    } else {
        actual_len = body_len;
        if (actual_len > 0U) {
            if (!out_payload || out_cap < actual_len) return false;
            memcpy(out_payload, work_buf, actual_len);
        }
    }

    const uint64_t actual_hash = (actual_len > 0U) ? zvd_fast_hash64(out_payload, actual_len) : zvd_fast_hash64(NULL, 0U);
    const uint64_t channel_wave = zvd_huygens_optic_channel_wave(hdr.source_rack_id, hdr.target_rack_id, key);
    const bool hash_ok = ((actual_hash ^ channel_wave) == hdr.optical_channel_hash);

    if (payload_len) *payload_len = actual_len;
    if (bit_perfect) *bit_perfect = hash_ok;
    return true;
}
/* =====================================================================
 * SUBSECTION 3B (PART THREE): FACTORIAL ENTROPY, NODE INGEST & BATCH
 * ===================================================================== */

static inline double zvd_factorial_horner_entropy(const uint8_t * restrict data, size_t len) {
    if (!data || len == 0U) return 0.0;

    const size_t sample_len = (len <= 512U) ? len : 512U;
    uint64_t sum_dev = 0ULL;
    uint64_t sum_grad = 0ULL;
    size_t i = 0U;

#if defined(__AVX2__)
    const __m256i v_128 = _mm256_set1_epi8((char)-128);
    const __m256i v_zero = _mm256_setzero_si256();
    __m256i v_acc_dev = _mm256_setzero_si256();
    __m256i v_acc_grad = _mm256_setzero_si256();
    uint8_t prev_byte = data[0];

    for (; i + 32U <= sample_len; i += 32U) {
        const __m256i cur = _mm256_loadu_si256((const __m256i *)(const void *)(data + i));

        const __m256i hi_c = _mm256_max_epu8(cur, v_128);
        const __m256i lo_c = _mm256_min_epu8(cur, v_128);
        const __m256i dev = _mm256_sub_epi8(hi_c, lo_c);
        v_acc_dev = _mm256_add_epi64(v_acc_dev, _mm256_sad_epu8(dev, v_zero));

        __m256i prev_v;
        if (i == 0U) {
            uint8_t shifted_bytes[32];
            shifted_bytes[0] = data[0];
            memcpy(shifted_bytes + 1, data + i, 31U);
            prev_v = _mm256_loadu_si256((const __m256i *)(const void *)shifted_bytes);
        } else {
            prev_v = _mm256_loadu_si256((const __m256i *)(const void *)(data + i - 1U));
        }
        const __m256i hi_g = _mm256_max_epu8(cur, prev_v);
        const __m256i lo_g = _mm256_min_epu8(cur, prev_v);
        const __m256i grad = _mm256_sub_epi8(hi_g, lo_g);
        v_acc_grad = _mm256_add_epi64(v_acc_grad, _mm256_sad_epu8(grad, v_zero));
        prev_byte = data[i + 31U];
    }

#if defined(__cplusplus)
    alignas(32) uint64_t dev_lanes[4];
    alignas(32) uint64_t grad_lanes[4];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(32) uint64_t dev_lanes[4];
    _Alignas(32) uint64_t grad_lanes[4];
#else
    uint64_t dev_lanes[4];
    uint64_t grad_lanes[4];
#endif
    _mm256_storeu_si256((__m256i *)(void *)dev_lanes, v_acc_dev);
    _mm256_storeu_si256((__m256i *)(void *)grad_lanes, v_acc_grad);
    sum_dev += dev_lanes[0] + dev_lanes[1] + dev_lanes[2] + dev_lanes[3];
    sum_grad += grad_lanes[0] + grad_lanes[1] + grad_lanes[2] + grad_lanes[3];

    if (i > 0U && i < sample_len) {
        const uint8_t cur_b = data[i];
        const uint64_t g = (cur_b >= prev_byte) ? (uint64_t)(cur_b - prev_byte) : (uint64_t)(prev_byte - cur_b);
        sum_grad += g;
    }
#endif

    for (; i < sample_len; ++i) {
        const uint8_t b = data[i];
        const uint64_t d = (b >= 128U) ? (uint64_t)(b - 128U) : (uint64_t)(128U - b);
        sum_dev += d;
        if (i > 0U) {
            const uint8_t p = data[i - 1U];
            const uint64_t g = (b >= p) ? (uint64_t)(b - p) : (uint64_t)(p - b);
            sum_grad += g;
        }
    }

    const double denom_len = (double)sample_len;
    const double spread = (double)sum_dev / (denom_len * 128.0);
    const double grad_denom = (sample_len > 1U) ? ((double)(sample_len - 1U) * 255.0) : 255.0;
    const double rough = (double)sum_grad / grad_denom;

    double u = ((3.0 * spread) + (4.0 * rough)) * (1.0 / 7.0);
    if (u < 0.0) u = 0.0;
    if (u > 1.0) u = 1.0;

    const double u2 = u * u;
    const double poly = u * (1.0 + u2 * (0.5 * (0.25 - u2 * (1.0 / 120.0)))) +
                        (u * (150.0 / 2048.0));
    double ent = poly * 7.45;
    if (ent < 0.0) ent = 0.0;
    if (ent > 8.0) ent = 8.0;
    return ent;
}

bool zvd_node_ingest_monolith_only(
    const uint8_t * restrict raw_data,
    size_t len,
    ZVD_BiCore120D * restrict bi_core,
    ZVD_DatacenterPacket * restrict out_pkt
) {
    if (!raw_data || len == 0 || !bi_core || !out_pkt) return false;
    zvd_ensure_luts();

    const uint64_t h64 = zvd_fast_hash64(raw_data, len);
    const double ent = zvd_factorial_horner_entropy(raw_data, len);

    zvd_bicore_update_rotation(bi_core, ent);

    ZVD_ALIGN64 float collapsed[ZVD_DIM_120];
    zvd_stride_collapse_to_120(raw_data, len, collapsed);

    ZVD_ALIGN64 int8_t vec_120[ZVD_DIM_120];
    uint8_t lock_val = 0U;
    const float synthesis_energy = zvd_enterprise_synthesis_120d(collapsed, bi_core, vec_120, &lock_val);

    const int8_t gl_inv = zvd_godel_lukasiewicz_reduce(vec_120);

    ZVD_RashomonAudit audit;
    zvd_rashomon_audit_120d(vec_120, &audit);

    ZVD_TetraCube120D dual_cube;
    zvd_project_120d_to_dual_cube(vec_120, &dual_cube);

    ZVD_Monolith334 monolith;
    zvd_cube_pack_monolith(&dual_cube, &monolith);

    int64_t agree = 0LL;
    int64_t face_energy = 0LL;
    int64_t vertex_energy = 0LL;
    int64_t diff_sq_sum = 0LL;
    int i = 0;

#if defined(__AVX2__)
    const __m256i v_one = _mm256_set1_epi8(1);
    const __m256i v_w4 = _mm256_set1_epi8(4);
    const __m256i v_w3 = _mm256_set1_epi8(3);
    const __m256i v_zero = _mm256_setzero_si256();
    __m256i v_agree = _mm256_setzero_si256();
    __m256i v_fsq = _mm256_setzero_si256();
    __m256i v_vsq = _mm256_setzero_si256();
    __m256i v_dsq = _mm256_setzero_si256();

    for (; i + 32 <= ZVD_CELLS_PER_LAYER; i += 32) {
        const __m256i vf = _mm256_loadu_si256((const __m256i *)(const void *)(dual_cube.face_data + i));
        const __m256i vv = _mm256_loadu_si256((const __m256i *)(const void *)(dual_cube.vertex_data + i));

        const __m256i hi = _mm256_max_epi8(vf, vv);
        const __m256i lo = _mm256_min_epi8(vf, vv);
        const __m256i diff = _mm256_sub_epi8(hi, lo);

        const __m256i eq0 = _mm256_cmpeq_epi8(diff, v_zero);
        const __m256i eq1 = _mm256_cmpeq_epi8(diff, v_one);
        const __m256i term = _mm256_or_si256(
            _mm256_and_si256(eq0, v_w4),
            _mm256_and_si256(eq1, v_w3)
        );
        v_agree = _mm256_add_epi64(v_agree, _mm256_sad_epu8(term, v_zero));

        const __m256i f_lo = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(vf));
        const __m256i f_hi = _mm256_cvtepi8_epi16(_mm256_extracti128_si256(vf, 1));
        const __m256i v_lo = _mm256_cvtepi8_epi16(_mm256_castsi256_si128(vv));
        const __m256i v_hi = _mm256_cvtepi8_epi16(_mm256_extracti128_si256(vv, 1));
        const __m256i d_lo = _mm256_sub_epi16(f_lo, v_lo);
        const __m256i d_hi = _mm256_sub_epi16(f_hi, v_hi);

        const __m256i f_p = _mm256_add_epi32(_mm256_madd_epi16(f_lo, f_lo), _mm256_madd_epi16(f_hi, f_hi));
        const __m256i v_p = _mm256_add_epi32(_mm256_madd_epi16(v_lo, v_lo), _mm256_madd_epi16(v_hi, v_hi));
        const __m256i d_p = _mm256_add_epi32(_mm256_madd_epi16(d_lo, d_lo), _mm256_madd_epi16(d_hi, d_hi));

        v_fsq = _mm256_add_epi64(v_fsq, _mm256_cvtepi32_epi64(_mm256_castsi256_si128(f_p)));
        v_fsq = _mm256_add_epi64(v_fsq, _mm256_cvtepi32_epi64(_mm256_extracti128_si256(f_p, 1)));
        v_vsq = _mm256_add_epi64(v_vsq, _mm256_cvtepi32_epi64(_mm256_castsi256_si128(v_p)));
        v_vsq = _mm256_add_epi64(v_vsq, _mm256_cvtepi32_epi64(_mm256_extracti128_si256(v_p, 1)));
        v_dsq = _mm256_add_epi64(v_dsq, _mm256_cvtepi32_epi64(_mm256_castsi256_si128(d_p)));
        v_dsq = _mm256_add_epi64(v_dsq, _mm256_cvtepi32_epi64(_mm256_extracti128_si256(d_p, 1)));
    }

#if defined(__cplusplus)
    alignas(32) uint64_t a_lanes[4];
    alignas(32) int64_t f_lanes[4];
    alignas(32) int64_t v_lanes[4];
    alignas(32) int64_t d_lanes[4];
#elif defined(__GNUC__) || defined(__clang__)
    _Alignas(32) uint64_t a_lanes[4];
    _Alignas(32) int64_t f_lanes[4];
    _Alignas(32) int64_t v_lanes[4];
    _Alignas(32) int64_t d_lanes[4];
#else
    uint64_t a_lanes[4];
    int64_t f_lanes[4];
    int64_t v_lanes[4];
    int64_t d_lanes[4];
#endif
    _mm256_storeu_si256((__m256i *)(void *)a_lanes, v_agree);
    _mm256_storeu_si256((__m256i *)(void *)f_lanes, v_fsq);
    _mm256_storeu_si256((__m256i *)(void *)v_lanes, v_vsq);
    _mm256_storeu_si256((__m256i *)(void *)d_lanes, v_dsq);
    for (int k = 0; k < 4; ++k) {
        agree += (int64_t)a_lanes[k];
        face_energy += f_lanes[k];
        vertex_energy += v_lanes[k];
        diff_sq_sum += d_lanes[k];
    }
#endif

    for (; i < ZVD_CELLS_PER_LAYER; i++) {
        const int f = (int)dual_cube.face_data[i];
        const int v = (int)dual_cube.vertex_data[i];
        const int d = f - v;
        const int abs_d = (d >= 0) ? d : -d;
        if (abs_d <= 1) {
            agree += (int64_t)(4 - abs_d);
        }
        face_energy += (int64_t)(f * f);
        vertex_energy += (int64_t)(v * v);
        diff_sq_sum += (int64_t)(d * d);
    }

    double sym_d = (double)agree * (1.0 / (double)(ZVD_CELLS_PER_LAYER * 4));
    if (sym_d < 0.0) sym_d = 0.0;
    if (sym_d > 1.0) sym_d = 1.0;
    const float sym_score = (float)sym_d;

    const int64_t denom = 2LL * (face_energy + vertex_energy + 1LL);
    double dual_asym = (double)diff_sq_sum / (double)denom;
    if (dual_asym < 0.0) dual_asym = 0.0;
    if (dual_asym > 1.0) dual_asym = 1.0;

    const float abs_syn = (synthesis_energy >= 0.0f) ? synthesis_energy : -synthesis_energy;

    out_pkt->fast_hash64 = h64;
    out_pkt->gl_invariant = gl_inv;
    out_pkt->original_size = len;
    out_pkt->entropy = ent;
    out_pkt->risk_index = audit.risk_index + (double)(abs_syn * 0.001f);
    out_pkt->dual_asymmetry = dual_asym + (double)(sym_score * 0.01f);
    out_pkt->compression_ratio = (double)len * (1.0 / (double)ZVD_MONOLITH_SIZE);
    out_pkt->resonance_lock = lock_val;
    out_pkt->monolith = monolith;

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
    if (!batch_buffer || num_packets == 0 || !out_monoliths) return 0;
    zvd_ensure_luts();

    size_t stack_offsets[ZVD_BATCH_STACK_MAX];
    size_t stack_sizes[ZVD_BATCH_STACK_MAX];
    size_t *offsets = stack_offsets;
    size_t *sizes = stack_sizes;
    bool heap_alloc = false;

    if (num_packets > (size_t)ZVD_BATCH_STACK_MAX) {
        if (num_packets > SIZE_MAX / sizeof(size_t)) return 0;
        offsets = (size_t *)malloc(num_packets * sizeof(size_t));
        sizes = (size_t *)malloc(num_packets * sizeof(size_t));
        if (!offsets || !sizes) {
            free(offsets);
            free(sizes);
            return 0;
        }
        heap_alloc = true;
    }

    size_t cur_off = 0;
    size_t total_batch_bytes = 0;
    for (size_t i = 0; i < num_packets; i++) {
        const size_t psz = (packet_lens != NULL) ? packet_lens[i] : packet_size_fallback;
        offsets[i] = cur_off;
        sizes[i] = psz;
        cur_off += psz;
        total_batch_bytes += psz;
    }

    size_t processed_count = 0;
    const bool use_mt = (num_packets >= (size_t)ZVD_HYPERSCALE_MIN_PACKETS) &&
                        (total_batch_bytes >= (size_t)ZVD_HYPERSCALE_MIN_BYTES);

    if (!use_mt) {
        ZVD_BiCore120D local_core;
        for (size_t idx = 0; idx < num_packets; idx++) {
            const size_t psz = sizes[idx];
            if (psz == 0) continue;

#if defined(__GNUC__) || defined(__clang__)
            if (idx + 1U < num_packets) {
                __builtin_prefetch(batch_buffer + offsets[idx + 1U], 0, 3);
            }
#endif
            zvd_bicore_init(&local_core, (int)(idx & 0xFFU), 1);

            ZVD_DatacenterPacket pkt;
            if (zvd_node_ingest_monolith_only(batch_buffer + offsets[idx], psz, &local_core, &pkt)) {
                out_monoliths[idx] = pkt.monolith;
                if (out_hashes != NULL) {
                    out_hashes[idx] = pkt.fast_hash64;
                }
                processed_count++;
            }
        }
    } else {
#ifdef _OPENMP
#pragma omp parallel reduction(+:processed_count)
#endif
        {
            ZVD_BiCore120D local_core;
            int tid = 0;
#ifdef _OPENMP
            tid = omp_get_thread_num();
#endif
            zvd_bicore_init(&local_core, tid, 1);

#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
            for (size_t idx = 0; idx < num_packets; idx++) {
                const size_t psz = sizes[idx];
                if (psz == 0) continue;

#if defined(__GNUC__) || defined(__clang__)
                if (idx + 1U < num_packets) {
                    __builtin_prefetch(batch_buffer + offsets[idx + 1U], 0, 3);
                }
#endif
                ZVD_DatacenterPacket pkt;
                if (zvd_node_ingest_monolith_only(batch_buffer + offsets[idx], psz, &local_core, &pkt)) {
                    out_monoliths[idx] = pkt.monolith;
                    if (out_hashes != NULL) {
                        out_hashes[idx] = pkt.fast_hash64;
                    }
                    processed_count++;
                }
            }
        }
    }

    if (heap_alloc) {
        free(offsets);
        free(sizes);
    }
    return processed_count;
}

/* END OF SUBSECTION 3B */
/* =====================================================================
 * INTEGRATED EDGE GATEWAY MODE (Pure C17 / C++20)
 * ===================================================================== */

#ifndef _WIN32
static volatile sig_atomic_t g_zvd_gateway_running = 1;

static void zvd_gateway_signal_handler(int sig) {
    (void)sig;
    g_zvd_gateway_running = 0;
#ifdef __cplusplus
    g_zvd_global_shutdown.store(true);
#endif
}
#endif

void run_gateway_mode(int listen_port, const char *target_ip, int target_port) {
    zvd_ensure_luts();
    if (listen_port <= 0 || listen_port > 65535 || target_port <= 0 || target_port > 65535 || !target_ip) {
        fprintf(stderr, "[ZVD-GATEWAY] Invalid parameters: listen_port=%d target_ip=%s target_port=%d\n",
                listen_port, target_ip ? target_ip : "(null)", target_port);
        return;
    }

#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        fprintf(stderr, "[ZVD-GATEWAY] WSAStartup failed\n");
        return;
    }

    SOCKET rx_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SOCKET tx_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (rx_sock == INVALID_SOCKET || tx_sock == INVALID_SOCKET) {
        fprintf(stderr, "[ZVD-GATEWAY] Failed to create UDP sockets\n");
        if (rx_sock != INVALID_SOCKET) closesocket(rx_sock);
        if (tx_sock != INVALID_SOCKET) closesocket(tx_sock);
        WSACleanup();
        return;
    }

    DWORD timeout_ms = 250;
    setsockopt(rx_sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout_ms, sizeof(timeout_ms));
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = zvd_gateway_signal_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int rx_sock = socket(AF_INET, SOCK_DGRAM, 0);
    int tx_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (rx_sock < 0 || tx_sock < 0) {
        fprintf(stderr, "[ZVD-GATEWAY] Failed to create UDP sockets: %s\n", strerror(errno));
        if (rx_sock >= 0) close(rx_sock);
        if (tx_sock >= 0) close(tx_sock);
        return;
    }

    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 250000;
    setsockopt(rx_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons((uint16_t)listen_port);

    if (bind(rx_sock, (const struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        fprintf(stderr, "[ZVD-GATEWAY] Bind failed on port %d\n", listen_port);
#ifdef _WIN32
        closesocket(rx_sock);
        closesocket(tx_sock);
        WSACleanup();
#else
        close(rx_sock);
        close(tx_sock);
#endif
        return;
    }

    struct sockaddr_in dst_addr;
    memset(&dst_addr, 0, sizeof(dst_addr));
    dst_addr.sin_family = AF_INET;
    dst_addr.sin_port = htons((uint16_t)target_port);
#ifdef _WIN32
    if (InetPtonA(AF_INET, target_ip, &dst_addr.sin_addr) != 1)
#else
    if (inet_pton(AF_INET, target_ip, &dst_addr.sin_addr) != 1)
#endif
    {
        fprintf(stderr, "[ZVD-GATEWAY] Invalid target IPv4 address: %s\n", target_ip);
#ifdef _WIN32
        closesocket(rx_sock);
        closesocket(tx_sock);
        WSACleanup();
#else
        close(rx_sock);
        close(tx_sock);
#endif
        return;
    }

    uint16_t src_rack = zvd_core_parse_u16_env("ZVD_SRC_RACK", 1U);
    uint16_t dst_rack = zvd_core_parse_u16_env("ZVD_DST_RACK", 2U);
    const char *env_key = getenv("ZVD_OPTIC_KEY");
    const char *key = (env_key && env_key[0] != '\0') ? env_key : ZVD_DEFAULT_MASTER_KEY;

    ZVD_BiCore120D core;
    zvd_bicore_init_from_key(&core, 0, key);

    const size_t max_packet_sz = 9000U;
    const size_t out_cap = max_packet_sz + sizeof(ZVD_OpticDatacenterHeader) + 256U;
    uint8_t *rx_buf = (uint8_t *)zvd_aligned_alloc_64(max_packet_sz);
    uint8_t *tx_buf = (uint8_t *)zvd_aligned_alloc_64(out_cap);
    if (!rx_buf || !tx_buf) {
        fprintf(stderr, "[ZVD-GATEWAY] Failed to allocate aligned gateway buffers\n");
        zvd_aligned_free_64(rx_buf);
        zvd_aligned_free_64(tx_buf);
#ifdef _WIN32
        closesocket(rx_sock);
        closesocket(tx_sock);
        WSACleanup();
#else
        close(rx_sock);
        close(tx_sock);
#endif
        return;
    }

    fprintf(stderr, "[ZVD-GATEWAY] Listening UDP :%d -> %s:%d (src_rack=%u, dst_rack=%u)\n",
            listen_port, target_ip, target_port, (unsigned)src_rack, (unsigned)dst_rack);

    uint64_t pkt_counter = 0ULL;
    while (true) {
#ifndef _WIN32
        if (!g_zvd_gateway_running) break;
#endif
#ifdef __cplusplus
        if (g_zvd_global_shutdown.load()) break;
#endif

        struct sockaddr_in peer_addr;
#ifdef _WIN32
        int peer_len = sizeof(peer_addr);
        int recv_sz = recvfrom(rx_sock, (char *)rx_buf, (int)max_packet_sz, 0,
                               (struct sockaddr *)&peer_addr, &peer_len);
        if (recv_sz == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAETIMEDOUT || err == WSAEINTR) continue;
            break;
        }
#else
        socklen_t peer_len = sizeof(peer_addr);
        ssize_t recv_sz = recvfrom(rx_sock, rx_buf, max_packet_sz, 0,
                                   (struct sockaddr *)&peer_addr, &peer_len);
        if (recv_sz < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            break;
        }
#endif
        if (recv_sz <= 0) continue;

        size_t in_len = (size_t)recv_sz;
        ZVD_DatacenterPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        (void)zvd_node_ingest_monolith_only(rx_buf, in_len, &core, &pkt);

        size_t framed_len = 0U;
        if (zvd_optic_frame_pack(src_rack, dst_rack, rx_buf, in_len, key, tx_buf, out_cap, &framed_len)) {
#ifdef _WIN32
            (void)sendto(tx_sock, (const char *)tx_buf, (int)framed_len, 0,
                       (const struct sockaddr *)&dst_addr, sizeof(dst_addr));
#else
            (void)sendto(tx_sock, tx_buf, framed_len, 0,
                       (const struct sockaddr *)&dst_addr, sizeof(dst_addr));
#endif
            pkt_counter++;
            if ((pkt_counter % 10000ULL) == 0ULL) {
                fprintf(stderr, "[ZVD-GATEWAY] Processed %llu packets (last ent=%.2f, lock=%u, hash=%016llx)\n",
                        (unsigned long long)pkt_counter,
                        pkt.entropy,
                        (unsigned)pkt.resonance_lock,
                        (unsigned long long)pkt.fast_hash64);
            }
        }
    }

    zvd_aligned_free_64(rx_buf);
    zvd_aligned_free_64(tx_buf);

#ifdef _WIN32
    closesocket(rx_sock);
    closesocket(tx_sock);
    WSACleanup();
#else
    close(rx_sock);
    close(tx_sock);
#endif
    fprintf(stderr, "[ZVD-GATEWAY] Shutdown complete. Total packets=%llu\n",
            (unsigned long long)pkt_counter);
}

  /* =====================================================================
 * SUBSECTION 3C: MULTI-FRAME ZVDM STREAMING PROTOCOL (ZVD_OpticStreamHeader + ZVDO)
 * ===================================================================== */

static inline uint64_t zvd_rotl64_3c(uint64_t x, unsigned int r) {
    unsigned int s = r & 63U;
    return (s == 0U) ? x : ((x << s) | (x >> (64U - s)));
}

static inline uint64_t zvd_huygens_stream_frame_wave(
    uint32_t frame_idx,
    uint32_t total_frames,
    uint64_t channel_wave
) {
    uint32_t raw_idx = (frame_idx * 24U) + (total_frames * 6U) + 150U;
    uint32_t q = (raw_idx * 2185U) >> 18;
    uint32_t idx = raw_idx - (q * 120U);
    while (idx >= 120U) {
        idx -= 120U;
    }

    int32_t w_q15 = (int32_t)zvd_icosa_wave_q15((int)idx);
    uint64_t w_u = (uint64_t)((int64_t)w_q15 + 32768LL);

    uint64_t fact_bridge = (3ULL * (uint64_t)frame_idx) +
                           (4ULL * (uint64_t)total_frames) +
                           (5ULL * (uint64_t)(frame_idx ^ total_frames)) +
                           150ULL;

    uint64_t f_wave = channel_wave ^
                      ((uint64_t)frame_idx << 32) ^
                      ((uint64_t)total_frames << 16) ^
                      (w_u * 0x9E3779B97F4A7C15ULL) ^
                      (fact_bridge * 0x94D049BB133111EBULL);

    f_wave ^= f_wave >> 30;
    f_wave *= 0xBF58476D1CE4E5B9ULL;
    f_wave ^= f_wave >> 27;
    f_wave *= 0x94D049BB133111EBULL;
    f_wave ^= f_wave >> 31;
    return f_wave;
}

static inline uint64_t zvd_lgz345_fold_hash(uint64_t acc, uint64_t f_hash, uint64_t f_wave) {
    uint64_t mix = (3ULL * f_hash) + (4ULL * f_wave) + (5ULL * (f_hash ^ f_wave)) + 150ULL;
    uint64_t r6 = zvd_rotl64_3c(mix, 6U);
    uint64_t r24 = zvd_rotl64_3c(f_hash ^ mix, 24U);
    uint64_t r56 = zvd_rotl64_3c(f_wave ^ mix, 56U);
    uint64_t next = acc ^ r6 ^ (r24 * 0x9E3779B97F4A7C15ULL) ^ (r56 * 0xBF58476D1CE4E5B9ULL);
    next ^= next >> 30;
    next *= 0x94D049BB133111EBULL;
    next ^= next >> 27;
    return next;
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

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    const size_t stream_hdr_sz = sizeof(ZVD_OpticStreamHeader);
    const size_t frame_hdr_sz = sizeof(ZVD_OpticDatacenterHeader);
    const size_t max_frame_sz = frame_hdr_sz + (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES;

    if (out_buf_cap < stream_hdr_sz) return false;

    uint64_t root_hash = zvd_fast_hash64(payload, payload_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);

    if (out_root_monolith) {
        ZVD_BiCore120D root_core;
        zvd_bicore_init_from_key(&root_core, 0, key);
        ZVD_DatacenterPacket root_pkt;
        memset(&root_pkt, 0, sizeof(root_pkt));
        if (payload_len > 0U) {
            size_t sample_len = (payload_len < 9000U) ? payload_len : 9000U;
            (void)zvd_node_ingest_monolith_only(payload, sample_len, &root_core, &root_pkt);
        } else {
            uint8_t zero_seed[16] = {0};
            (void)zvd_node_ingest_monolith_only(zero_seed, sizeof(zero_seed), &root_core, &root_pkt);
        }
        *out_root_monolith = root_pkt.monolith;
    }

    uint32_t frame_count = (payload_len == 0U)
        ? 0U
        : (uint32_t)(((uint64_t)payload_len + 65535ULL) >> 16);

    uint64_t lgz_fold = 0xA5A55A5A12345678ULL;
    size_t out_pos = stream_hdr_sz;

    if (frame_count > 0U) {
        enum { ZVD_STREAM_STACK_FRAMES = 1024U };

        size_t stack_sizes[ZVD_STREAM_STACK_FRAMES];
        uint64_t stack_hashes[ZVD_STREAM_STACK_FRAMES];
        int stack_ok[ZVD_STREAM_STACK_FRAMES];

        size_t *frame_sizes = stack_sizes;
        uint64_t *frame_hashes = stack_hashes;
        int *frame_ok = stack_ok;
        bool use_meta_heap = (frame_count > (uint32_t)ZVD_STREAM_STACK_FRAMES);

        if (use_meta_heap) {
            frame_sizes = (size_t *)malloc((size_t)frame_count * sizeof(size_t));
            frame_hashes = (uint64_t *)malloc((size_t)frame_count * sizeof(uint64_t));
            frame_ok = (int *)malloc((size_t)frame_count * sizeof(int));
            if (!frame_sizes || !frame_hashes || !frame_ok) {
                free(frame_sizes);
                free(frame_hashes);
                free(frame_ok);
                return false;
            }
        }

        uint8_t *flat_buf = (uint8_t *)malloc((size_t)frame_count * max_frame_sz);
        if (!flat_buf) {
            if (use_meta_heap) {
                free(frame_sizes);
                free(frame_hashes);
                free(frame_ok);
            }
            return false;
        }

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(frame_count >= 4U)
#endif
        for (uint32_t f = 0U; f < frame_count; f++) {
            size_t chunk_off = (size_t)f << 16;
            size_t rem = payload_len - chunk_off;
            size_t chunk_len = (rem > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES)
                ? (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES
                : rem;

            uint8_t *dst_slot = flat_buf + ((size_t)f * max_frame_sz);
            size_t f_sz = 0U;
            bool ok = zvd_optic_frame_pack(
                src_rack,
                dst_rack,
                payload + chunk_off,
                chunk_len,
                key,
                dst_slot,
                max_frame_sz,
                &f_sz
            );

            frame_sizes[f] = f_sz;
            frame_hashes[f] = zvd_fast_hash64(payload + chunk_off, chunk_len);
            frame_ok[f] = ok ? 1 : 0;
        }

        int all_frames_ok = 1;
        for (uint32_t f = 0U; f < frame_count; f++) {
            if (!frame_ok[f]) {
                all_frames_ok = 0;
                break;
            }
            size_t f_sz = frame_sizes[f];
            if (out_pos > out_buf_cap || (out_buf_cap - out_pos) < f_sz) {
                all_frames_ok = 0;
                break;
            }
            memcpy(out_buf + out_pos, flat_buf + ((size_t)f * max_frame_sz), f_sz);
            out_pos += f_sz;

            uint64_t f_wave = zvd_huygens_stream_frame_wave(f, frame_count, channel_wave);
            lgz_fold = zvd_lgz345_fold_hash(lgz_fold, frame_hashes[f], f_wave);
        }

        free(flat_buf);
        if (use_meta_heap) {
            free(frame_sizes);
            free(frame_hashes);
            free(frame_ok);
        }

        if (!all_frames_ok) {
            return false;
        }
    }

    uint64_t sealed_root_hash = root_hash ^ channel_wave ^ lgz_fold;

    ZVD_OpticStreamHeader shdr;
    memcpy(shdr.magic, ZVD_STREAM_MAGIC, ZVD_STREAM_MAGIC_LEN);
    shdr.frame_count = frame_count;
    shdr.total_raw_bytes = (uint64_t)payload_len;
    shdr.stream_root_hash64 = sealed_root_hash;
    memcpy(out_buf, &shdr, stream_hdr_sz);

    *out_size = out_pos;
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
    const size_t frame_hdr_sz = sizeof(ZVD_OpticDatacenterHeader);
    if (!stream_buf || stream_size < stream_hdr_sz) return false;

    zvd_ensure_luts();

    ZVD_OpticStreamHeader shdr;
    memcpy(&shdr, stream_buf, stream_hdr_sz);
    if (memcmp(shdr.magic, ZVD_STREAM_MAGIC, ZVD_STREAM_MAGIC_LEN) != 0) {
        return false;
    }

    if ((uint64_t)shdr.total_raw_bytes > (uint64_t)SIZE_MAX) {
        return false;
    }
    size_t expected_total = (size_t)shdr.total_raw_bytes;
    if (expected_total > 0U && (!out_payload || out_cap < expected_total)) {
        return false;
    }

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint32_t f_count = shdr.frame_count;
    size_t pos = stream_hdr_sz;
    size_t total_out = 0U;
    bool all_perfect = true;

    if (f_count > 0U) {
        enum { ZVD_UNPACK_STACK_FRAMES = 1024U };

        size_t stack_offsets[ZVD_UNPACK_STACK_FRAMES];
        size_t stack_sizes[ZVD_UNPACK_STACK_FRAMES];
        size_t *frame_offsets = stack_offsets;
        size_t *frame_sizes = stack_sizes;
        bool use_heap = (f_count > (uint32_t)ZVD_UNPACK_STACK_FRAMES);

        if (use_heap) {
            frame_offsets = (size_t *)malloc((size_t)f_count * sizeof(size_t));
            frame_sizes = (size_t *)malloc((size_t)f_count * sizeof(size_t));
            if (!frame_offsets || !frame_sizes) {
                free(frame_offsets);
                free(frame_sizes);
                return false;
            }
        }

        bool scan_ok = true;
        for (uint32_t f = 0U; f < f_count; f++) {
            if (pos > stream_size || (stream_size - pos) < frame_hdr_sz) {
                scan_ok = false;
                break;
            }

            ZVD_OpticDatacenterHeader fhdr;
            memcpy(&fhdr, stream_buf + pos, frame_hdr_sz);
            if (memcmp(fhdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN) != 0) {
                scan_ok = false;
                break;
            }

            size_t body_len = (size_t)(fhdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);
            if (body_len > (stream_size - pos - frame_hdr_sz)) {
                scan_ok = false;
                break;
            }

            size_t frame_total_sz = frame_hdr_sz + body_len;
            frame_offsets[f] = pos;
            frame_sizes[f] = frame_total_sz;
            pos += frame_total_sz;
        }

        if (!scan_ok) {
            if (use_heap) {
                free(frame_offsets);
                free(frame_sizes);
            }
            return false;
        }

        int unpack_fail = 0;
        int mismatch_flag = 0;

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(f_count >= 4U)
#endif
        for (uint32_t f = 0U; f < f_count; f++) {
            size_t chunk_off = (size_t)f << 16;
            size_t max_chunk_cap = (expected_total > chunk_off) ? (expected_total - chunk_off) : 0U;
            size_t chunk_out_len = 0U;
            bool frame_perfect = false;
            uint16_t f_src = 0U, f_dst = 0U;
            uint8_t *dst_ptr = (out_payload && chunk_off < out_cap) ? (out_payload + chunk_off) : NULL;
            size_t dst_avail = (out_payload && out_cap > chunk_off) ? (out_cap - chunk_off) : 0U;
            if (dst_avail > max_chunk_cap) {
                dst_avail = max_chunk_cap;
            }

            bool ok = zvd_optic_frame_unpack(
                stream_buf + frame_offsets[f],
                frame_sizes[f],
                key,
                dst_ptr,
                dst_avail,
                &f_src,
                &f_dst,
                &chunk_out_len,
                &frame_perfect
            );

            if (!ok) {
#ifdef _OPENMP
#pragma omp atomic write
#endif
                unpack_fail = 1;
            } else {
                if (f_src != src_rack || f_dst != dst_rack || !frame_perfect) {
#ifdef _OPENMP
#pragma omp atomic write
#endif
                    mismatch_flag = 1;
                }
            }
        }

        if (use_heap) {
            free(frame_offsets);
            free(frame_sizes);
        }

        if (unpack_fail) {
            return false;
        }
        if (mismatch_flag) {
            all_perfect = false;
        }

        total_out = expected_total;

        uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
        uint64_t lgz_fold = 0xA5A55A5A12345678ULL;
        for (uint32_t f = 0U; f < f_count; f++) {
            size_t chunk_off = (size_t)f << 16;
            size_t rem = total_out - chunk_off;
            size_t chunk_len = (rem > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES)
                ? (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES
                : rem;
            uint64_t f_hash = zvd_fast_hash64(out_payload + chunk_off, chunk_len);
            uint64_t f_wave = zvd_huygens_stream_frame_wave(f, f_count, channel_wave);
            lgz_fold = zvd_lgz345_fold_hash(lgz_fold, f_hash, f_wave);
        }

        uint64_t actual_root_hash = zvd_fast_hash64(out_payload, total_out);
        if ((actual_root_hash ^ channel_wave ^ lgz_fold) != shdr.stream_root_hash64) {
            all_perfect = false;
        }
    } else {
        if (expected_total != 0U) {
            return false;
        }
        uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
        uint64_t actual_root_hash = zvd_fast_hash64(NULL, 0U);
        uint64_t empty_fold = 0xA5A55A5A12345678ULL;
        if ((actual_root_hash ^ channel_wave ^ empty_fold) != shdr.stream_root_hash64) {
            all_perfect = false;
        }
    }

    if (out_payload_len) *out_payload_len = total_out;
    if (bit_perfect) *bit_perfect = all_perfect;
    return true;
}
/* =====================================================================
 * END OF SUBSECTION 3C
 * ===================================================================== */

#ifndef ZVD_NO_MAIN
int main(int argc, char **argv) {
    zvd_ensure_luts();
    if (argc >= 4) {
        int listen_port = atoi(argv[1]);
        const char *target_ip = argv[2];
        int target_port = atoi(argv[3]);
        run_gateway_mode(listen_port, target_ip, target_port);
        return 0;
    }

    ZVD_BiCore120D core;
    zvd_bicore_init(&core, 0, 1);

    const uint8_t sample[] = "ZVD-120D-HYPERSCALE-DATACENTER-CORE-SELF-TEST";
    ZVD_DatacenterPacket pkt;
    memset(&pkt, 0, sizeof(pkt));
    bool ok = zvd_node_ingest_monolith_only(sample, sizeof(sample) - 1U, &core, &pkt);
    printf("ZVD-120D node self-test: ok=%d cores=%d hash=%016llx lock=%u gl=%d\n",
           ok ? 1 : 0,
           zvd_detect_cpu_cores(),
           (unsigned long long)pkt.fast_hash64,
           (unsigned)pkt.resonance_lock,
           (int)pkt.gl_invariant);
    return ok ? 0 : 1;
}
#endif /* ZVD_NO_MAIN */

#endif /* ZVD_DATACENTER_NODE_V28_INCLUDED */
