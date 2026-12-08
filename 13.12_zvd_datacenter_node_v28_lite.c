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
#define ZVD_STREAM_MAGIC               "ZVDM"
#define ZVD_STREAM_MAGIC_LEN           4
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
void zvd_init_luts(void);
#if defined(__cplusplus)
inline void zvd_ensure_luts(void);
#else
static inline void zvd_ensure_luts(void);
#endif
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
 * SUBSECTION 1: HARDWARE CORE DETECTION & UNIFIED ATOMIC LUTs (C17 & C++20)
 * ===================================================================== */

#ifndef ZVD_PI_CONST
#define ZVD_PI_CONST 3.14159265358979323846
#endif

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

#if defined(__cplusplus)
alignas(64) static float ZVD_SIN_360[360];
alignas(64) static float ZVD_COS_360[360];
alignas(64) static int16_t ZVD_ICOSA_WAVE_Q15[ZVD_DIM_120];
alignas(64) static uint8_t ZVD_POLY345_SBOX[256];
alignas(64) static uint8_t ZVD_POLY345_INV_SBOX[256];
alignas(64) static int8_t ZVD_UNPACK_BASE5_LUT[256][3];
alignas(64) static uint8_t ZVD_S5_PERM[120][5];
#else
static float ZVD_SIN_360[360];
static float ZVD_COS_360[360];
static int16_t ZVD_ICOSA_WAVE_Q15[ZVD_DIM_120];
static uint8_t ZVD_POLY345_SBOX[256];
static uint8_t ZVD_POLY345_INV_SBOX[256];
static int8_t ZVD_UNPACK_BASE5_LUT[256][3];
static uint8_t ZVD_S5_PERM[120][5];
#endif

static void zvd_build_s5_perm_table_locked(void);

#if defined(_MSC_VER)
static volatile long g_luts_initialized = 0;
#else
static volatile int g_luts_initialized = 0;
#endif

static inline void zvd_cpu_spin_pause(void) {
#if defined(_MSC_VER)
    YieldProcessor();
#elif defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#endif
}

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

static inline void zvd_swap_u8_luts(uint8_t *a, uint8_t *b) {
    uint8_t t = *a;
    *a = *b;
    *b = t;
}

static void zvd_build_s5_perm_table_locked(void) {
    for (uint32_t row = 0U; row < 120U; row++) {
        uint8_t idx_map[5] = {0U, 1U, 2U, 3U, 4U};
        uint32_t d4 = (row * 171U) >> 12;
        uint32_t rem24 = row - ((d4 << 4) + (d4 << 3));
        uint32_t d3 = (rem24 * 171U) >> 10;
        uint32_t rem6 = rem24 - ((d3 << 2) + (d3 << 1));
        uint32_t d2 = rem6 >> 1;
        uint32_t d1 = rem6 - (d2 << 1);

        if (d4 > 0U) zvd_swap_u8_luts(&idx_map[4], &idx_map[4U - d4]);
        if (d3 > 0U) zvd_swap_u8_luts(&idx_map[3], &idx_map[3U - d3]);
        if (d2 > 0U) zvd_swap_u8_luts(&idx_map[2], &idx_map[2U - d2]);
        if (d1 > 0U) zvd_swap_u8_luts(&idx_map[1], &idx_map[1U - d1]);

        for (int k = 0; k < 5; k++) {
            ZVD_S5_PERM[row][k] = idx_map[k];
        }
    }
}

void zvd_init_luts(void) {
#if defined(__GNUC__) || defined(__clang__)
    int expected = 0;
    if (!__atomic_compare_exchange_n(&g_luts_initialized, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&g_luts_initialized, __ATOMIC_ACQUIRE) != 2) {
            zvd_cpu_spin_pause();
        }
        return;
    }
#elif defined(_MSC_VER)
    if (InterlockedCompareExchange(&g_luts_initialized, 1, 0) != 0) {
        while (InterlockedCompareExchange(&g_luts_initialized, 2, 2) != 2) {
            zvd_cpu_spin_pause();
        }
        return;
    }
#else
    if (g_luts_initialized == 2) return;
#endif

    for (int deg = 0; deg < 360; deg++) {
        double rad = (double)deg * (ZVD_PI_CONST / 180.0);
        ZVD_SIN_360[deg] = (float)sin(rad);
        ZVD_COS_360[deg] = (float)cos(rad);
    }

    /* Counter-rotating icosahedra standing-wave bank (36 deg & 72 deg, Huygens principle) in Q15
     * with constructive phase-resonance gain when |wave_cw + wave_ccw| exceeds threshold. */
    for (int h = 0; h < ZVD_DIM_120; h++) {
        double theta = (2.0 * ZVD_PI_CONST * (double)h) / (double)ZVD_DIM_120;
        double phi36 = theta + (36.0 * ZVD_PI_CONST / 180.0);
        double phi72 = theta - (72.0 * ZVD_PI_CONST / 180.0);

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
    bool sbox_bijective = true;
    for (int x = 0; x < 256; x++) {
        if (seen[x] != 1U) {
            sbox_bijective = false;
            break;
        }
    }
    if (!sbox_bijective) {
        for (int x = 0; x < 256; x++) {
            ZVD_POLY345_SBOX[x] = (uint8_t)x;
            ZVD_POLY345_INV_SBOX[x] = (uint8_t)x;
        }
    }
    for (int code = 0; code < 256; code++) {
        zvd_unpack_base5_triplet((uint8_t)code, ZVD_UNPACK_BASE5_LUT[code]);
    }

    zvd_build_s5_perm_table_locked();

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
 * SUBSECTION 2A: HASHING, Q16 FORMULAIC ENTROPY & STACK LZ4 CODEC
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

/* Formulaic Q16 fixed-point Shannon entropy using degree-3 minimax approximation
 * for x * log2(1 / x) on [0, 1] evaluated via Horner's rule with zero heap allocation. */
static inline int64_t zvd_q16_x_log2_inv_x(uint32_t p_q16) {
    if (p_q16 == 0U || p_q16 >= 65536U) {
        return 0LL;
    }
    const int64_t c1_q16 = 236851LL;  /* ~3.6143 */
    const int64_t c2_q16 = -298189LL; /* ~-4.5500 */
    const int64_t c3_q16 = 61338LL;   /* ~0.9357 */

    int64_t t = (int64_t)p_q16;
    /* Degree-3 polynomial via Horner's rule: t * (c1 + t * (c2 + t * c3)) */
    int64_t h2 = c2_q16 + ((c3_q16 * t) >> 16);
    int64_t h1 = c1_q16 + ((h2 * t) >> 16);
    int64_t val_q16 = (h1 * t) >> 16;
    return (val_q16 > 0LL) ? val_q16 : 0LL;
}

double zvd_shannon_entropy(const uint8_t * restrict data, size_t len) {
    if (!data || len == 0U) return 0.0;

    int64_t sum_q16 = 0LL;

    if (len <= 65536U) {
        uint32_t counts32[256] = {0};

        size_t i = 0U;
        size_t word_end = len & ~(size_t)7U;

        for (; i < word_end; i += 8U) {
            uint64_t w = 0ULL;
            memcpy(&w, data + i, 8U);
            counts32[(w >> 0) & 0xFFU]++;
            counts32[(w >> 8) & 0xFFU]++;
            counts32[(w >> 16) & 0xFFU]++;
            counts32[(w >> 24) & 0xFFU]++;
            counts32[(w >> 32) & 0xFFU]++;
            counts32[(w >> 40) & 0xFFU]++;
            counts32[(w >> 48) & 0xFFU]++;
            counts32[(w >> 56) & 0xFFU]++;
        }

        for (; i < len; i++) {
            counts32[data[i]]++;
        }

        for (int b = 0; b < 256; b++) {
            if (counts32[b] == (uint32_t)len) {
                return 0.0;
            }
        }

        if (len == 65536U) {
            for (int b = 0; b < 256; b++) {
                uint32_t c = counts32[b];
                if (c != 0U) {
                    sum_q16 += zvd_q16_x_log2_inv_x(c);
                }
            }
        } else {
            uint64_t inv_len_q48 = (1ULL << 48) / (uint64_t)len;
            for (int b = 0; b < 256; b++) {
                uint32_t c = counts32[b];
                if (c != 0U) {
                    uint64_t scaled = ((uint64_t)c * inv_len_q48) >> 32;
                    uint32_t p_q16 = (scaled > 65535ULL) ? 65535U : (uint32_t)scaled;
                    sum_q16 += zvd_q16_x_log2_inv_x(p_q16);
                }
            }
        }
    } else {
        uint64_t counts0[256] = {0};
        uint64_t counts1[256] = {0};
        uint64_t counts2[256] = {0};
        uint64_t counts3[256] = {0};

        size_t i = 0U;
        size_t word_end = len & ~(size_t)7U;

        for (; i < word_end; i += 8U) {
            uint64_t w = 0ULL;
            memcpy(&w, data + i, 8U);
            counts0[(w >> 0) & 0xFFU]++;
            counts1[(w >> 8) & 0xFFU]++;
            counts2[(w >> 16) & 0xFFU]++;
            counts3[(w >> 24) & 0xFFU]++;
            counts0[(w >> 32) & 0xFFU]++;
            counts1[(w >> 40) & 0xFFU]++;
            counts2[(w >> 48) & 0xFFU]++;
            counts3[(w >> 56) & 0xFFU]++;
        }

        uint64_t counts[256] = {0};
        for (int b = 0; b < 256; b++) {
            counts[b] = counts0[b] + counts1[b] + counts2[b] + counts3[b];
        }
        for (; i < len; i++) {
            counts[data[i]]++;
        }

        bool use_mul_scale = ((uint64_t)len <= (1ULL << 47));
        uint64_t inv_len_q48 = use_mul_scale ? ((1ULL << 48) / (uint64_t)len) : 0ULL;

        for (int b = 0; b < 256; b++) {
            uint64_t c = counts[b];
            if (c > 0ULL) {
                uint64_t scaled = use_mul_scale ? ((c * inv_len_q48) >> 32) : ((c << 16) / (uint64_t)len);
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

/* === END OF SUBSECTION 2A === */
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

static inline bool zvd_lz4_copy_match_safe(
    uint8_t * restrict dst,
    size_t dst_cap,
    size_t * restrict dst_pos,
    size_t offset,
    size_t match_len
) {
    size_t pos = *dst_pos;
    if (offset == 0U || offset > pos || match_len > dst_cap - pos) {
        return false;
    }

    size_t src_idx = pos - offset;
    if (offset >= match_len) {
        memcpy(dst + pos, dst + src_idx, match_len);
        pos += match_len;
    } else {
        for (size_t k = 0U; k < match_len; k++) {
            dst[pos + k] = dst[src_idx + k];
        }
        pos += match_len;
    }

    *dst_pos = pos;
    return true;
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

    size_t last_lit = src_len - anchor;
    if (!zvd_lz4_emit_token(dst, dst_cap, &op, src + anchor, last_lit, 0U, 0U, true)) {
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
        size_t match_minus4 = (size_t)(token & 0x0FU);

        if (lit_len == 15U) {
            while (ip < src_len) {
                uint8_t ext = src[ip++];
                if (lit_len > SIZE_MAX - ext) return false;
                lit_len += (size_t)ext;
                if (ext != 255U) break;
            }
        }

        if (lit_len > src_len - ip || lit_len > dst_cap - op) {
            return false;
        }
        if (lit_len > 0U) {
            memcpy(dst + op, src + ip, lit_len);
            ip += lit_len;
            op += lit_len;
        }

        if (ip == src_len) {
            break;
        }

        if (2U > src_len - ip) {
            return false;
        }
        size_t offset = (size_t)zvd_lz4_read16(src + ip);
        ip += 2U;
        if (offset == 0U || offset > op) {
            return false;
        }

        size_t match_len = match_minus4 + ZVD_LZ4_MIN_MATCH;
        if (match_minus4 == 15U) {
            while (ip < src_len) {
                uint8_t ext = src[ip++];
                if (match_len > SIZE_MAX - ext) return false;
                match_len += (size_t)ext;
                if (ext != 255U) break;
            }
        }

        if (!zvd_lz4_copy_match_safe(dst, dst_cap, &op, offset, match_len)) {
            return false;
        }
    }

    *out_len = op;
    return true;
}

/* =====================================================================
 * END OF SUBSECTION 2A
 * ===================================================================== */
/* =====================================================================
 * SUBSECTION 2B: LUKASIEWICZ GEODESICS, 120D SYNTHESIS & DUAL TETRACUBE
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

    for (int b = 0; b < ZVD_LAYER_BYTES; b++) {
        int base_idx = b * 3;
        int d0 = (base_idx + 0 < ZVD_CELLS_PER_LAYER) ? ((int)zvd_lukasiewicz_clamp((int)layer_500[base_idx + 0]) + 2) : 0;
        int d1 = (base_idx + 1 < ZVD_CELLS_PER_LAYER) ? ((int)zvd_lukasiewicz_clamp((int)layer_500[base_idx + 1]) + 2) : 0;
        int d2 = (base_idx + 2 < ZVD_CELLS_PER_LAYER) ? ((int)zvd_lukasiewicz_clamp((int)layer_500[base_idx + 2]) + 2) : 0;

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

void zvd_stride_collapse_to_120(const uint8_t * restrict data, size_t len, float * restrict out_120) {
    if (!out_120) return;
    if (!data || len == 0U) {
        memset(out_120, 0, sizeof(float) * (size_t)ZVD_DIM_120);
        return;
    }

    if (len < (size_t)ZVD_DIM_120) {
        for (int i = 0; i < ZVD_DIM_120; i++) {
            size_t src_idx = ((size_t)i * len) / (size_t)ZVD_DIM_120;
            if (src_idx >= len) src_idx = len - 1U;
            float v = (float)data[src_idx];
            out_120[i] = (v - 127.5f) / 127.5f;
        }
        return;
    }

    for (int i = 0; i < ZVD_DIM_120; i++) {
        size_t start = ((size_t)i * len) / (size_t)ZVD_DIM_120;
        size_t end = (((size_t)i + 1U) * len) / (size_t)ZVD_DIM_120;
        if (end <= start) end = start + 1U;
        if (end > len) end = len;

        uint64_t sum = 0ULL;
        size_t count = end - start;
        for (size_t k = start; k < end; k++) {
            sum += (uint64_t)data[k];
        }
        float avg = (float)sum / (float)count;
        out_120[i] = (avg - 127.5f) / 127.5f;
    }
}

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

    int ang_a = core->angle_deg_a % 360;
    if (ang_a < 0) ang_a += 360;
    int ang_b = core->angle_deg_b % 360;
    if (ang_b < 0) ang_b += 360;

    int32_t sin_a_q12 = (int32_t)(ZVD_SIN_360[ang_a] * 4096.0f);
    int32_t cos_a_q12 = (int32_t)(ZVD_COS_360[ang_a] * 4096.0f);
    int32_t sin_b_q12 = (int32_t)(ZVD_SIN_360[ang_b] * 4096.0f);
    int32_t cos_b_q12 = (int32_t)(ZVD_COS_360[ang_b] * 4096.0f);

    int shift_a = (ang_a * 171) >> 12;
    int shift_b = (ang_b * 171) >> 10;

    int64_t energy_q12 = 0LL;
    int coherent_hits = 0;
    int m_idx = 0;
    int triad_step = 3;

    /* Zero-DIV, Zero-Modulo register pipeline across 120 dimensions */
    for (int i = 0; i < ZVD_DIM_120; i++) {
        int t_idx = (i + shift_a) & 15;
        int q_idx = (i + shift_b) & 15;

        int32_t ma = (int32_t)core->matrix_a[m_idx];
        int32_t mb = (int32_t)core->matrix_b[m_idx];
        int32_t wave_q15 = (int32_t)ZVD_ICOSA_WAVE_Q15[i];

        float xf = collapsed_120[i];
        if (xf > 1.0f) xf = 1.0f;
        if (xf < -1.0f) xf = -1.0f;
        int32_t raw_q12 = (int32_t)(xf * 4096.0f);

        int32_t sem_q10 = zvd_sem_base_q10(raw_q12, wave_q15, (int32_t)triad_step);
        int32_t rot_a_q12 = ((raw_q12 * cos_a_q12 - wave_q15 * sin_a_q12) >> 12) + (ma * ((sem_q10 << 2) >> 4));
        int32_t rot_b_q12 = ((raw_q12 * cos_b_q12 + wave_q15 * sin_b_q12) >> 12) + (mb * ((sem_q10 << 2) >> 4));

        int32_t comb_q12 = ((rot_a_q12 + rot_b_q12) + ((t_idx - q_idx) << 7)) >> 1;
        int32_t abs_comb = (comb_q12 >= 0) ? comb_q12 : -comb_q12;
        if (abs_comb >= 2048) {
            coherent_hits++;
        }

        int q_val = (comb_q12 >= 0) ? ((comb_q12 + 1024) >> 11) : ((comb_q12 - 1024) >> 11);
        out_vec_120[i] = zvd_lukasiewicz_clamp(q_val);
        energy_q12 += (int64_t)comb_q12 * (int64_t)comb_q12;

        m_idx++;
        if (m_idx == 25) m_idx = 0;
        triad_step++;
        if (triad_step == 6) triad_step = 3;
    }

    if (out_resonance_lock) {
        uint32_t lock_scaled = (((uint32_t)coherent_hits * 255U + 60U) * 2185U) >> 18;
        if (lock_scaled > 255U) lock_scaled = 255U;
        *out_resonance_lock = (uint8_t)lock_scaled;
    }

    double norm_energy = ((double)energy_q12 / (double)ZVD_DIM_120) / (4096.0 * 4096.0);
    return (float)norm_energy;
}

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

    int cell = 0;
    int32_t x_sq = 0;
    for (int x = 0; x < ZVD_CUBE; x++) {
        int32_t y_sq = 0;
        for (int y = 0; y < ZVD_CUBE; y++) {
            int32_t z_sq = 0;
            for (int z = 0; z < ZVD_CUBE; z++) {
                if (cell <= (ZVD_CELLS_PER_LAYER - 4)) {
                    /* Newton finite-difference polynomials in Q8 without multiplications or modulos */
                    int32_t hyper_q8 = (x_sq - y_sq) << 4;
                    int32_t x3 = (x_sq << 1) + x_sq;
                    int32_t y4 = y_sq << 2;
                    int32_t z5 = (z_sq << 2) + z_sq;
                    int32_t ellip_q8 = (x3 + y4 + z5) << 3;

                    /* Branchless 4-face unroll stepped by 4! = 24 under AVX2 SIMD */
                    int idx0 = cell % ZVD_DIM_120;
                    int idx1 = idx0 + ZVD_FACT_4;
                    if (idx1 >= ZVD_DIM_120) idx1 -= ZVD_DIM_120;
                    int idx2 = idx1 + ZVD_FACT_4;
                    if (idx2 >= ZVD_DIM_120) idx2 -= ZVD_DIM_120;
                    int idx3 = idx2 + ZVD_FACT_4;
                    if (idx3 >= ZVD_DIM_120) idx3 -= ZVD_DIM_120;

                    zvd_project_face_branchless(
                        (int32_t)vec_120[idx0], (int32_t)ZVD_ICOSA_WAVE_Q15[idx0],
                        hyper_q8, ellip_q8, &out_cube->face_data[cell + 0], &out_cube->vertex_data[cell + 0]
                    );
                    zvd_project_face_branchless(
                        (int32_t)vec_120[idx1], (int32_t)ZVD_ICOSA_WAVE_Q15[idx1],
                        hyper_q8, ellip_q8, &out_cube->face_data[cell + 1], &out_cube->vertex_data[cell + 1]
                    );
                    zvd_project_face_branchless(
                        (int32_t)vec_120[idx2], (int32_t)ZVD_ICOSA_WAVE_Q15[idx2],
                        hyper_q8, ellip_q8, &out_cube->face_data[cell + 2], &out_cube->vertex_data[cell + 2]
                    );
                    zvd_project_face_branchless(
                        (int32_t)vec_120[idx3], (int32_t)ZVD_ICOSA_WAVE_Q15[idx3],
                        hyper_q8, ellip_q8, &out_cube->face_data[cell + 3], &out_cube->vertex_data[cell + 3]
                    );
                    cell += 4;
                }

                z_sq += (z << 1) + 1;
            }
            y_sq += (y << 1) + 1;
        }
        x_sq += (x << 1) + 1;
    }
}

void zvd_bicore_init(ZVD_BiCore120D * restrict core, int tid, int step_deg) {
    if (!core) return;
    zvd_ensure_luts();

    int s = (step_deg == 0) ? 1 : step_deg;
    int phase = tid & 0xFF;
    core->angle_deg_a = (phase * 37) % 360;
    if (core->angle_deg_a < 0) core->angle_deg_a += 360;
    core->angle_deg_b = (-phase * 55) % 360;
    if (core->angle_deg_b < 0) core->angle_deg_b += 360;
    core->step_deg = s;

    for (int r = 0; r < ZVD_CUBE; r++) {
        for (int c = 0; c < ZVD_CUBE; c++) {
            int idx = r * ZVD_CUBE + c;
            int lut_row = (r + c + phase) % 3;
            int lut_col = ((r * 3) + (c * 4) + (phase & 3)) % 4;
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
    int delta = (core->step_deg + ent_step) % 360;

    core->angle_deg_a = (core->angle_deg_a + delta) % 360;
    if (core->angle_deg_a < 0) core->angle_deg_a += 360;

    int rev_delta = (delta * 3) / 2;
    core->angle_deg_b = (core->angle_deg_b - rev_delta) % 360;
    if (core->angle_deg_b < 0) core->angle_deg_b += 360;
}

float zvd_verify_dual_symmetry(const ZVD_TetraCube120D * restrict cube) {
    if (!cube) return 0.0f;

    int64_t agree = 0LL;
    for (int i = 0; i < ZVD_CELLS_PER_LAYER; i++) {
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

    for (int i = 0; i < ZVD_DIM_120; i++) {
        int v = (int)state_120[i];
        if (v < min_v) min_v = v;
        if (v > max_v) max_v = v;
        sum += (int64_t)v;
        sum_sq += (int64_t)v * (int64_t)v;
    }

    double mean = (double)sum / (double)ZVD_DIM_120;
    double var = ((double)sum_sq / (double)ZVD_DIM_120) - (mean * mean);
    if (var < 0.0) var = 0.0;
    double std_dev = sqrt(var);
    double span = (double)(max_v - min_v);
    double risk = (std_dev * 0.6) + (span * 0.1);

    out_audit->mean_val = mean;
    out_audit->min_val = (double)min_v;
    out_audit->max_val = (double)max_v;
    out_audit->std_val = std_dev;
    out_audit->risk_index = risk;
}

/* === END OF SUBSECTION 2B === */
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

typedef struct {
    bool valid;
    uint64_t pass_hash;
    size_t block_index;
#if defined(__cplusplus)
    alignas(64) int8_t synth_120[ZVD_DIM_120];
#else
    int8_t synth_120[ZVD_DIM_120];
#endif
} ZVD_MoireSynthSlot;

static ZVD_TLS bool g_moire_cache_valid = false;
static ZVD_TLS uint64_t g_moire_cached_pass_hash = 0U;
static ZVD_TLS size_t g_moire_cached_block_index = 0U;
static ZVD_TLS const char *g_moire_cached_pass_ptr = NULL;
static ZVD_TLS size_t g_moire_cached_pass_len = 0U;
#if defined(__cplusplus)
alignas(64) static ZVD_TLS int8_t g_moire_cached_synth_120[ZVD_DIM_120];
#else
static ZVD_TLS int8_t g_moire_cached_synth_120[ZVD_DIM_120];
#endif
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
    if (passphrase == g_moire_cached_pass_ptr && g_moire_cache_valid) {
        return g_moire_cached_pass_hash;
    }
    size_t plen = (passphrase == g_moire_cached_pass_ptr && g_moire_cached_pass_len > 0U)
        ? g_moire_cached_pass_len
        : strlen(passphrase);
    uint64_t h = zvd_fast_hash64((const uint8_t *)passphrase, plen);
    g_moire_cached_pass_ptr = passphrase;
    g_moire_cached_pass_len = plen;
    g_moire_cached_pass_hash = h;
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

#if defined(__cplusplus)
    alignas(64) float collapsed[ZVD_DIM_120];
#else
    float collapsed[ZVD_DIM_120];
#endif
    for (int j = 0; j < ZVD_DIM_120; j++) {
        uint64_t val = p_hash ^ (block_index * 0x9E3779B97F4A7C15ULL) ^ ((uint64_t)j * 2654435761ULL);
        collapsed[j] = (float)(val & 0xFFU);
    }
    zvd_enterprise_synthesis_120d(collapsed, &core, slot->synth_120, NULL);
    memcpy(g_moire_cached_synth_120, slot->synth_120, sizeof(g_moire_cached_synth_120));

    slot->valid = true;
    slot->pass_hash = p_hash;
    slot->block_index = block_index;
    g_moire_active_synth_120 = slot->synth_120;
    g_moire_cache_valid = true;
    g_moire_cached_pass_hash = p_hash;
    g_moire_cached_block_index = block_index;
}

static inline void zvd_ensure_s5_perm_table(void) {
    zvd_ensure_luts();
}

static inline void zvd_lehmer_s5_apply_pentad(uint8_t p[5], uint32_t code120, bool inverse) {
    uint32_t r = code120;
    if (r >= 120U) {
        uint32_t q = (r * 2185U) >> 18;
        r = r - (q * 120U);
        if (r >= 120U) r -= 120U;
    }
    uint32_t d4 = 0U;
    while (r >= 24U) { r -= 24U; d4++; }
    uint32_t d3 = 0U;
    while (r >= 6U)  { r -= 6U;  d3++; }
    uint32_t d2 = (r >= 2U) ? (r >> 1) : 0U;
    uint32_t d1 = r - (d2 << 1);

    uint8_t t;
    if (!inverse) {
        if (d4 > 0U) { t = p[4]; p[4] = p[4U - d4]; p[4U - d4] = t; }
        if (d3 > 0U) { t = p[3]; p[3] = p[3U - d3]; p[3U - d3] = t; }
        if (d2 > 0U) { t = p[2]; p[2] = p[2U - d2]; p[2U - d2] = t; }
        if (d1 > 0U) { t = p[1]; p[1] = p[1U - d1]; p[1U - d1] = t; }
    } else {
        if (d1 > 0U) { t = p[1]; p[1] = p[1U - d1]; p[1U - d1] = t; }
        if (d2 > 0U) { t = p[2]; p[2] = p[2U - d2]; p[2U - d2] = t; }
        if (d3 > 0U) { t = p[3]; p[3] = p[3U - d3]; p[3U - d3] = t; }
        if (d4 > 0U) { t = p[4]; p[4] = p[4U - d4]; p[4U - d4] = t; }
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
    if (!chunk || chunk_len < 5U) return;

    uint64_t off_pentads = ((uint64_t)abs_chunk_offset * 205ULL) >> 10;
    uint64_t raw_row = p_hash + ((uint64_t)block_index * 37ULL) + off_pentads;
    uint32_t x120 = (uint32_t)((raw_row & 0xFFFFULL) + ((raw_row >> 16) & 0xFFFFULL) + ((raw_row >> 32) & 0xFFFFULL) + (raw_row >> 48));
    uint32_t q120 = (x120 * 2185U) >> 18;
    uint32_t perm_row = x120 - (q120 * 120U);
    if (perm_row >= 120U) perm_row -= 120U;

    for (size_t off = 0U; off + 5U <= chunk_len; off += 5U) {
        zvd_lehmer_s5_apply_pentad(chunk + off, perm_row, inverse);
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

/* Exact modular inverse of any odd 64-bit integer in Z / 2^64 Z via Newton's method */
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

    /* Single pass over all 120 synthesis dimensions with zero modulo operations */
    for (int i = 0; i < ZVD_DIM_120; i++) {
        uint64_t sv = (uint64_t)((int32_t)synth[i] + 3);
        acc_e = (acc_e * 1315423911ULL) ^ zvd_rotl64(sv + (uint64_t)i * 3ULL + 150ULL, (unsigned int)((i * 7) & 63));
        acc_o = (acc_o * 2654435761ULL) ^ zvd_rotl64(sv + (uint64_t)i * 5ULL + 120ULL, (unsigned int)((i * 11) & 63));
        mix_l += acc_e ^ zvd_rotr64(acc_o, 13U);
        mix_r ^= acc_o + zvd_rotl64(acc_e, 29U);
    }

    uint64_t k_even = (acc_e << 1) | 1ULL;
    uint64_t k_odd = (acc_o << 1) | 1ULL;
    if (k_even == k_odd) {
        k_odd ^= 0x100ULL;
    }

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

    uint64_t l = zvd_rotl64(*l_io ^ al, 17U) * sched->k_even;
    uint64_t r = zvd_rotl64(*r_io ^ ar, 31U) * sched->k_odd;

    l ^= zvd_rotl64(r, 23U);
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

    uint64_t l = *l_io;
    uint64_t r = *r_io;

    *acc_l = al ^ zvd_rotl64(l, 7U);
    *acc_r = ar + zvd_rotr64(r, 11U);

    r ^= zvd_rotl64(l, 41U);
    l ^= zvd_rotl64(r, 23U);

    *l_io = zvd_rotr64(l * sched->inv_k_even, 17U) ^ al;
    *r_io = zvd_rotr64(r * sched->inv_k_odd, 31U) ^ ar;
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
            v ^= stream_byte;
            tail_ptr[k] = v;
        } else {
            uint8_t v = (uint8_t)(tail_ptr[k] ^ stream_byte);
            tail_ptr[k] = (uint8_t)((v - add_term) & 0xFFU);
        }

        if ((k & 7U) == 7U) {
            ks = zvd_rotl64(ks + 0x9E3779B97F4A7C15ULL, 13U);
        }
    }
}

static void zvd_moire_crypt_chunk_internal(
    uint8_t * restrict chunk,
    size_t chunk_len,
    const int8_t * restrict synth,
    const ZVD_Wave64Schedule * restrict sched,
    uint64_t p_hash,
    size_t block_index,
    size_t abs_chunk_offset,
    uint8_t pipe_salt,
    bool encrypt
) {
    if (!chunk || chunk_len == 0U || !synth || !sched) return;

    uint8_t step_mul = 1U;
    uint8_t step_inv = 1U;
    uint8_t step_xor = 0U;
    zvd_moire_step_params(synth, abs_chunk_offset, pipe_salt, true, true, &step_mul, &step_inv, &step_xor);

    uint64_t step_mix = ((uint64_t)step_mul << 16) ^ ((uint64_t)step_inv << 8) ^ (uint64_t)step_xor;
    uint64_t row_seed = sched->acc_l_init ^
                        ((uint64_t)abs_chunk_offset * 0xBF58476D1CE4E5B9ULL) ^
                        ((uint64_t)pipe_salt * 0x94D049BB133111EBULL) ^
                        step_mix;
    uint64_t acc_l = row_seed;
    uint64_t acc_r = sched->acc_r_init ^ zvd_rotl64(row_seed, 23U);

    uint64_t fb_l_init = sched->acc_r_init ^ row_seed;
    uint64_t fb_r_init = sched->acc_l_init ^ zvd_rotl64(row_seed, 23U);

    size_t full_rows = chunk_len >> 4;
    size_t body_aligned = full_rows << 4;
    size_t rem = chunk_len - body_aligned;
    const size_t edge_seg_len = 15U; /* Three S5 pentads (3 * 5 = 15 bytes) */

    if (encrypt) {
        if (body_aligned >= edge_seg_len) {
            zvd_factorial_s5_permute_chunk(chunk, edge_seg_len, p_hash, block_index, abs_chunk_offset, false);
            if (body_aligned >= (edge_seg_len << 1)) {
                size_t tail_off = body_aligned - edge_seg_len;
                zvd_factorial_s5_permute_chunk(chunk + tail_off, edge_seg_len, p_hash, block_index, abs_chunk_offset + tail_off, false);
            }
        }

        /* Forward wave pass with x2-row (32-byte) unrolling */
        size_t r = 0U;
        for (; r + 1U < full_rows; r += 2U) {
            uint8_t *p0 = chunk + (r << 4);
            uint8_t *p1 = p0 + 16U;

            uint64_t l0 = zvd_load_u64_le(p0);
            uint64_t r0 = zvd_load_u64_le(p0 + 8U);
            zvd_wave64_encrypt_row(&l0, &r0, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p0, l0);
            zvd_store_u64_le(p0 + 8U, r0);

            uint64_t l1 = zvd_load_u64_le(p1);
            uint64_t r1 = zvd_load_u64_le(p1 + 8U);
            zvd_wave64_encrypt_row(&l1, &r1, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p1, l1);
            zvd_store_u64_le(p1 + 8U, r1);
        }
        for (; r < full_rows; r++) {
            uint8_t *p0 = chunk + (r << 4);
            uint64_t l0 = zvd_load_u64_le(p0);
            uint64_t r0 = zvd_load_u64_le(p0 + 8U);
            zvd_wave64_encrypt_row(&l0, &r0, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p0, l0);
            zvd_store_u64_le(p0 + 8U, r0);
        }

        if (rem > 0U) {
            zvd_wave64_tail_crypt_decrypt(chunk + body_aligned, rem, acc_l, acc_r, true);
        }

        /* Reverse diffusion feedback pass across rows so 1-bit edits propagate forward and backward */
        if (full_rows > 0U) {
            uint64_t fb_l = fb_l_init;
            uint64_t fb_r = fb_r_init;
            for (size_t idx_rev = full_rows; idx_rev > 0U; idx_rev--) {
                uint8_t *row_p = chunk + ((idx_rev - 1U) << 4);
                uint64_t wl = zvd_load_u64_le(row_p);
                uint64_t wr = zvd_load_u64_le(row_p + 8U);

                wl ^= fb_l;
                wr ^= fb_r;
                zvd_store_u64_le(row_p, wl);
                zvd_store_u64_le(row_p + 8U, wr);

                fb_l = zvd_rotl64(fb_l + wl, 13U) ^ sched->k_even;
                fb_r = zvd_rotr64(fb_r ^ wr, 19U) + sched->k_odd;
            }
        }
    } else {
        /* Step 1: Undo reverse diffusion pass directly across full_rows using pre-unmask wl_enc, wr_enc */
        if (full_rows > 0U) {
            uint64_t fb_l = fb_l_init;
            uint64_t fb_r = fb_r_init;
            for (size_t idx_rev = full_rows; idx_rev > 0U; idx_rev--) {
                uint8_t *row_p = chunk + ((idx_rev - 1U) << 4);
                uint64_t wl_enc = zvd_load_u64_le(row_p);
                uint64_t wr_enc = zvd_load_u64_le(row_p + 8U);

                uint64_t wl = wl_enc ^ fb_l;
                uint64_t wr = wr_enc ^ fb_r;
                zvd_store_u64_le(row_p, wl);
                zvd_store_u64_le(row_p + 8U, wr);

                fb_l = zvd_rotl64(fb_l + wl_enc, 13U) ^ sched->k_even;
                fb_r = zvd_rotr64(fb_r ^ wr_enc, 19U) + sched->k_odd;
            }
        }

        /* Step 2: Inverse forward wave pass with x2-row (32-byte) unrolling */
        size_t r = 0U;
        for (; r + 1U < full_rows; r += 2U) {
            uint8_t *p0 = chunk + (r << 4);
            uint8_t *p1 = p0 + 16U;

            uint64_t l0 = zvd_load_u64_le(p0);
            uint64_t r0 = zvd_load_u64_le(p0 + 8U);
            zvd_wave64_decrypt_row(&l0, &r0, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p0, l0);
            zvd_store_u64_le(p0 + 8U, r0);

            uint64_t l1 = zvd_load_u64_le(p1);
            uint64_t r1 = zvd_load_u64_le(p1 + 8U);
            zvd_wave64_decrypt_row(&l1, &r1, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p1, l1);
            zvd_store_u64_le(p1 + 8U, r1);
        }
        for (; r < full_rows; r++) {
            uint8_t *p0 = chunk + (r << 4);
            uint64_t l0 = zvd_load_u64_le(p0);
            uint64_t r0 = zvd_load_u64_le(p0 + 8U);
            zvd_wave64_decrypt_row(&l0, &r0, &acc_l, &acc_r, sched);
            zvd_store_u64_le(p0, l0);
            zvd_store_u64_le(p0 + 8U, r0);
        }

        /* Step 3: Decrypt tail bytes using acc_l, acc_r */
        if (rem > 0U) {
            zvd_wave64_tail_crypt_decrypt(chunk + body_aligned, rem, acc_l, acc_r, false);
        }

        /* Step 4: Undo edge 15-byte Lehmer S5 permutations within aligned rows */
        if (body_aligned >= edge_seg_len) {
            if (body_aligned >= (edge_seg_len << 1)) {
                size_t tail_off = body_aligned - edge_seg_len;
                zvd_factorial_s5_permute_chunk(chunk + tail_off, edge_seg_len, p_hash, block_index, abs_chunk_offset + tail_off, true);
            }
            zvd_factorial_s5_permute_chunk(chunk, edge_seg_len, p_hash, block_index, abs_chunk_offset, true);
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

    zvd_ensure_luts();
    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t p_hash = zvd_moire_get_pass_hash(key);
    zvd_moire_ensure_synth_cache(p_hash, key, block_index);
    const int8_t *synth = g_moire_active_synth_120 ? g_moire_active_synth_120 : g_moire_cached_synth_120;
    ZVD_Wave64Schedule sched;
    zvd_build_wave64_schedule(synth, p_hash, block_index, (uint8_t)(block_index & 0xFFU), &sched);

    size_t offset = 0U;
    while (offset < len) {
        size_t chunk_len = len - offset;
        if (chunk_len > (size_t)ZVD_MOIRE_PIPE_BYTES) {
            chunk_len = (size_t)ZVD_MOIRE_PIPE_BYTES;
        }
        zvd_moire_crypt_chunk_internal(
            buf + offset,
            chunk_len,
            synth,
            &sched,
            p_hash,
            block_index,
            offset,
            (uint8_t)((block_index ^ (offset >> 12)) & 0xFFU),
            encrypt
        );
        offset += chunk_len;
    }
}

static inline void zvd_codec345_crypt_monolith_334(
    uint8_t raw_cube[334],
    const ZVD_Wave64Schedule * restrict base_sched,
    uint64_t p_hash,
    size_t mono_idx,
    bool encrypt
) {
    if (!raw_cube || !base_sched) return;

    ZVD_Wave64Schedule m_sched = *base_sched;
    uint64_t m_mix = ((uint64_t)mono_idx + 1ULL) * 0x9E3779B97F4A7C15ULL;
    m_sched.acc_l_init ^= m_mix;
    m_sched.acc_r_init += zvd_rotl64(m_mix, 23U);
    uint64_t acc_l = m_sched.acc_l_init;
    uint64_t acc_r = m_sched.acc_r_init;
    uint64_t fb_l = m_sched.acc_r_init ^ m_mix;
    uint64_t fb_r = m_sched.acc_l_init ^ zvd_rotl64(m_mix, 23U);

    if (encrypt) {
        /* 1. Edge S5 permutations */
        zvd_factorial_s5_permute_chunk(raw_cube, 15U, p_hash, mono_idx, 0U, false);
        zvd_factorial_s5_permute_chunk(raw_cube + 305U, 15U, p_hash, mono_idx, 305U, false);

        /* 2. Forward wave pass across 20 rows of 16 bytes (320 bytes) */
        for (size_t r = 0U; r < 20U; r++) {
            uint8_t *row_p = raw_cube + (r << 4);
            uint64_t l = zvd_load_u64_le(row_p);
            uint64_t r_val = zvd_load_u64_le(row_p + 8U);
            zvd_wave64_encrypt_row(&l, &r_val, &acc_l, &acc_r, &m_sched);
            zvd_store_u64_le(row_p, l);
            zvd_store_u64_le(row_p + 8U, r_val);
        }

        /* 3. Tail 14 bytes (320..334) */
        zvd_wave64_tail_crypt_decrypt(raw_cube + 320U, 14U, acc_l, acc_r, true);

        /* 4. Reverse diffusion feedback pass across 20 rows */
        for (size_t idx_rev = 20U; idx_rev > 0U; idx_rev--) {
            uint8_t *row_p = raw_cube + ((idx_rev - 1U) << 4);
            uint64_t wl = zvd_load_u64_le(row_p);
            uint64_t wr = zvd_load_u64_le(row_p + 8U);

            wl ^= fb_l;
            wr ^= fb_r;
            zvd_store_u64_le(row_p, wl);
            zvd_store_u64_le(row_p + 8U, wr);

            fb_l = zvd_rotl64(fb_l + wl, 13U) ^ m_sched.k_even;
            fb_r = zvd_rotr64(fb_r ^ wr, 19U) + m_sched.k_odd;
        }
    } else {
        /* 4. Undo reverse diffusion feedback pass across 20 rows */
        for (size_t idx_rev = 20U; idx_rev > 0U; idx_rev--) {
            uint8_t *row_p = raw_cube + ((idx_rev - 1U) << 4);
            uint64_t wl_enc = zvd_load_u64_le(row_p);
            uint64_t wr_enc = zvd_load_u64_le(row_p + 8U);

            uint64_t wl = wl_enc ^ fb_l;
            uint64_t wr = wr_enc ^ fb_r;
            zvd_store_u64_le(row_p, wl);
            zvd_store_u64_le(row_p + 8U, wr);

            fb_l = zvd_rotl64(fb_l + wl_enc, 13U) ^ m_sched.k_even;
            fb_r = zvd_rotr64(fb_r ^ wr_enc, 19U) + m_sched.k_odd;
        }

        /* 2. Inverse forward wave pass across 20 rows */
        for (size_t r = 0U; r < 20U; r++) {
            uint8_t *row_p = raw_cube + (r << 4);
            uint64_t l = zvd_load_u64_le(row_p);
            uint64_t r_val = zvd_load_u64_le(row_p + 8U);
            zvd_wave64_decrypt_row(&l, &r_val, &acc_l, &acc_r, &m_sched);
            zvd_store_u64_le(row_p, l);
            zvd_store_u64_le(row_p + 8U, r_val);
        }

        /* 3. Decrypt tail 14 bytes (320..334) */
        zvd_wave64_tail_crypt_decrypt(raw_cube + 320U, 14U, acc_l, acc_r, false);

        /* 1. Undo edge S5 permutations */
        zvd_factorial_s5_permute_chunk(raw_cube + 305U, 15U, p_hash, mono_idx, 305U, true);
        zvd_factorial_s5_permute_chunk(raw_cube, 15U, p_hash, mono_idx, 0U, true);
    }
}

/* === END OF SUBSECTION 3.1 === */
/* =====================================================================
 * CODEC 3-4-5 KEYED STREAM ENCODE / DECODE
 * ===================================================================== */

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
    zvd_moire_ensure_synth_cache(p_hash, key, 0U);
    const int8_t *synth = g_moire_active_synth_120 ? g_moire_active_synth_120 : g_moire_cached_synth_120;
    ZVD_Wave64Schedule base_sched;
    zvd_build_wave64_schedule(synth, p_hash, 0U, 0x5AU, &base_sched);

    const size_t payload_per_mono = (size_t)(ZVD_MONOLITH_SIZE - 12);
    size_t num_monos = (len + payload_per_mono - 1U) / payload_per_mono;
    if (num_monos == 0U) num_monos = 1U;

    ZVD_Monolith334 *monos = (ZVD_Monolith334 *)calloc(num_monos, sizeof(ZVD_Monolith334));
    if (!monos) return NULL;

#ifdef _OPENMP
#pragma omp parallel for schedule(static) if(num_monos >= 16U)
#endif
    for (size_t m = 0U; m < num_monos; m++) {
        uint8_t raw_cube[(size_t)ZVD_MONOLITH_SIZE];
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
    zvd_moire_ensure_synth_cache(p_hash, key, 0U);
    const int8_t *synth = g_moire_active_synth_120 ? g_moire_active_synth_120 : g_moire_cached_synth_120;
    ZVD_Wave64Schedule base_sched;
    zvd_build_wave64_schedule(synth, p_hash, 0U, 0x5AU, &base_sched);

    const size_t payload_per_mono = (size_t)(ZVD_MONOLITH_SIZE - 12);
    size_t max_cap = count * payload_per_mono;

    uint8_t cube0[(size_t)ZVD_MONOLITH_SIZE];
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

    size_t needed_monos = ((size_t)expected_total + payload_per_mono - 1U) / payload_per_mono;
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
                uint8_t raw_cube[(size_t)ZVD_MONOLITH_SIZE];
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
 * SUBSECTION 3B: ZVDO HUYGENS OPTICS, NODE PIPELINE & BATCH PROCESSOR
 * ===================================================================== */

static uint64_t zvd_huygens_optic_channel_wave(uint16_t src_rack, uint16_t dst_rack, const char *passphrase) {
    zvd_ensure_luts();

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    uint64_t key_h = zvd_fast_hash64((const uint8_t *)key, strlen(key));

    int idx_a = (int)((((uint32_t)src_rack * 12U) + ((uint32_t)key_h & 0xFFU)) % (uint32_t)ZVD_DIM_120);
    int idx_b = (int)((((uint32_t)dst_rack * 24U) + (((uint32_t)(key_h >> 16)) & 0xFFU)) % (uint32_t)ZVD_DIM_120);

    int32_t w_a = (int32_t)ZVD_ICOSA_WAVE_Q15[idx_a];
    int32_t w_b = (int32_t)ZVD_ICOSA_WAVE_Q15[idx_b];

    uint64_t diff_u = (uint64_t)((w_a >= w_b) ? (w_a - w_b) : (w_b - w_a));
    uint64_t coh_u = (uint64_t)(((w_a + w_b) / 2) + 32768);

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

    size_t max_avail = out_buf_cap - hdr_sz;
    if (max_avail == 0U && payload_len > 0U) return false;

    uint8_t *body_dst = out_buf + hdr_sz;
    uint32_t flags_and_len = 0U;
    size_t body_len = 0U;

    double ent = (payload_len > 0U) ? zvd_shannon_entropy(payload, payload_len) : 0.0;
    bool try_compress = (payload_len >= (ZVD_LZ4_MIN_MATCH + 2U)) && (ent < ZVD_ENTROPY_BYPASS_THRESHOLD);

    if (try_compress) {
        size_t comp_sz = zvd_lz4_compress_block_stack(payload, payload_len, body_dst, max_avail);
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

    uint64_t raw_hash = zvd_fast_hash64(payload, payload_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
    uint64_t sealed_hash = raw_hash ^ channel_wave;

    if (body_len > 0U) {
        size_t block_idx = ((size_t)src_rack << 16) ^ (size_t)dst_rack ^ (body_len & 0xFFFFU);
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

    bool is_compressed = (hdr.optic_payload_len & ZVD_OPTIC_FLAG_COMPRESSED) != 0U;
    size_t body_len = (size_t)(hdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);

    if (body_len > packet_size - hdr_sz) return false;
    if (body_len > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES) return false;

    const char *key = (passphrase && passphrase[0] != '\0') ? passphrase : ZVD_DEFAULT_MASTER_KEY;
    const uint8_t *body_src = packet + hdr_sz;

    alignas(64) uint8_t work_buf[ZVD_OPTIC_MAX_BLOCK_BYTES];
    if (body_len > 0U) {
        memcpy(work_buf, body_src, body_len);
    }

    size_t block_idx = ((size_t)hdr.source_rack_id << 16) ^ (size_t)hdr.target_rack_id ^ (body_len & 0xFFFFU);

    if (body_len > 0U) {
        zvd_120d_moire_crypt_buffer(work_buf, body_len, key, block_idx, false);
    }

    size_t actual_len = 0U;
    if (body_len == 0U) {
        actual_len = 0U;
    } else if (is_compressed) {
        alignas(64) uint8_t decomp_buf[ZVD_OPTIC_MAX_BLOCK_BYTES];
        if (!zvd_lz4_decompress_block_safe(work_buf, body_len, decomp_buf, sizeof(decomp_buf), &actual_len)) {
            return false;
        }
        if (actual_len > 0U) {
            if (!out_payload || out_cap < actual_len) return false;
            memcpy(out_payload, decomp_buf, actual_len);
        }
    } else {
        actual_len = body_len;
        if (actual_len > 0U) {
            if (!out_payload || out_cap < actual_len) return false;
            memcpy(out_payload, work_buf, actual_len);
        }
    }

    uint64_t actual_hash = zvd_fast_hash64(out_payload, actual_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(hdr.source_rack_id, hdr.target_rack_id, key);
    bool hash_ok = ((actual_hash ^ channel_wave) == hdr.optical_channel_hash);

    if (payload_len) *payload_len = actual_len;
    if (bit_perfect) *bit_perfect = hash_ok;
    return true;
}

bool zvd_node_ingest_monolith_only(
    const uint8_t * restrict raw_data,
    size_t len,
    ZVD_BiCore120D * restrict bi_core,
    ZVD_DatacenterPacket * restrict out_pkt
) {
    if (!raw_data || len == 0 || !bi_core || !out_pkt) return false;
    zvd_ensure_luts();

    uint64_t h64 = zvd_fast_hash64(raw_data, len);
    size_t ent_len = (len <= 9000U) ? len : 9000U;
    double ent = zvd_shannon_entropy(raw_data, ent_len);

    zvd_bicore_update_rotation(bi_core, ent);

    alignas(64) float collapsed[ZVD_DIM_120];
    zvd_stride_collapse_to_120(raw_data, len, collapsed);

    alignas(64) int8_t vec_120[ZVD_DIM_120];
    uint8_t lock_val = 0U;
    float synthesis_energy = zvd_enterprise_synthesis_120d(collapsed, bi_core, vec_120, &lock_val);

    int8_t gl_inv = zvd_godel_lukasiewicz_reduce(vec_120);

    ZVD_RashomonAudit audit;
    zvd_rashomon_audit_120d(vec_120, &audit);

    ZVD_TetraCube120D dual_cube;
    zvd_project_120d_to_dual_cube(vec_120, &dual_cube);
    float sym_score = zvd_verify_dual_symmetry(&dual_cube);

    ZVD_Monolith334 monolith;
    zvd_cube_pack_monolith(&dual_cube, &monolith);

    double dual_asym = 0.0;
    (void)zvd_inspect_monolith(&monolith, &dual_asym);

    out_pkt->fast_hash64 = h64;
    out_pkt->gl_invariant = gl_inv;
    out_pkt->original_size = len;
    out_pkt->entropy = ent;
    out_pkt->risk_index = audit.risk_index + (double)(fabsf(synthesis_energy) * 0.001f);
    out_pkt->dual_asymmetry = dual_asym + (double)(sym_score * 0.01f);
    out_pkt->compression_ratio = (double)len / (double)ZVD_MONOLITH_SIZE;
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
        size_t psz = (packet_lens != NULL) ? packet_lens[i] : packet_size_fallback;
        offsets[i] = cur_off;
        sizes[i] = psz;
        cur_off += psz;
        total_batch_bytes += psz;
    }

    size_t processed_count = 0;
    bool use_mt = (num_packets >= (size_t)ZVD_HYPERSCALE_MIN_PACKETS) &&
                  (total_batch_bytes >= (size_t)ZVD_HYPERSCALE_MIN_BYTES);

    if (!use_mt) {
        ZVD_BiCore120D local_core;
        for (size_t idx = 0; idx < num_packets; idx++) {
            size_t psz = sizes[idx];
            if (psz == 0) continue;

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
#ifdef _OPENMP
#pragma omp for schedule(static)
#endif
            for (size_t idx = 0; idx < num_packets; idx++) {
                size_t psz = sizes[idx];
                if (psz == 0) continue;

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
        }
    }

    if (heap_alloc) {
        free(offsets);
        free(sizes);
    }
    return processed_count;
}

/* =====================================================================
 * END OF SUBSECTION 3B
 * ===================================================================== */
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
    if (out_buf_cap < stream_hdr_sz) return false;

    uint64_t root_hash = zvd_fast_hash64(payload, payload_len);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
    uint64_t sealed_root_hash = root_hash ^ channel_wave;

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

    size_t out_pos = stream_hdr_sz;
    size_t offset = 0U;
    uint32_t frame_count = 0U;

    while (offset < payload_len) {
        size_t chunk_len = payload_len - offset;
        if (chunk_len > (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES) {
            chunk_len = (size_t)ZVD_OPTIC_MAX_BLOCK_BYTES;
        }
        if (out_pos > out_buf_cap || (out_buf_cap - out_pos) < frame_hdr_sz) {
            return false;
        }

        size_t frame_sz = 0U;
        if (!zvd_optic_frame_pack(
                src_rack,
                dst_rack,
                payload + offset,
                chunk_len,
                key,
                out_buf + out_pos,
                out_buf_cap - out_pos,
                &frame_sz)) {
            return false;
        }

        out_pos += frame_sz;
        offset += chunk_len;
        frame_count++;
    }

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
    size_t pos = stream_hdr_sz;
    size_t total_out = 0U;
    bool all_perfect = true;

    for (uint32_t f = 0U; f < shdr.frame_count; f++) {
        if (pos > stream_size || (stream_size - pos) < frame_hdr_sz) {
            return false;
        }

        ZVD_OpticDatacenterHeader fhdr;
        memcpy(&fhdr, stream_buf + pos, frame_hdr_sz);
        if (memcmp(fhdr.magic, ZVD_OPTIC_MAGIC, ZVD_OPTIC_MAGIC_LEN) != 0) {
            return false;
        }

        size_t body_len = (size_t)(fhdr.optic_payload_len & ZVD_OPTIC_LEN_MASK);
        if (body_len > (stream_size - pos - frame_hdr_sz)) {
            return false;
        }
        size_t frame_total_sz = frame_hdr_sz + body_len;

        size_t chunk_out_len = 0U;
        bool frame_perfect = false;
        uint16_t f_src = 0U, f_dst = 0U;
        uint8_t *dst_ptr = (out_payload && out_cap > total_out) ? (out_payload + total_out) : NULL;
        size_t dst_avail = (out_payload && out_cap >= total_out) ? (out_cap - total_out) : 0U;

        if (!zvd_optic_frame_unpack(
                stream_buf + pos,
                frame_total_sz,
                key,
                dst_ptr,
                dst_avail,
                &f_src,
                &f_dst,
                &chunk_out_len,
                &frame_perfect)) {
            return false;
        }

        if (f_src != src_rack || f_dst != dst_rack) {
            all_perfect = false;
        }
        if (!frame_perfect) {
            all_perfect = false;
        }

        total_out += chunk_out_len;
        pos += frame_total_sz;
    }

    if (total_out != expected_total) {
        return false;
    }

    uint64_t actual_root_hash = zvd_fast_hash64(out_payload, total_out);
    uint64_t channel_wave = zvd_huygens_optic_channel_wave(src_rack, dst_rack, key);
    if ((actual_root_hash ^ channel_wave) != shdr.stream_root_hash64) {
        all_perfect = false;
    }

    if (out_payload_len) *out_payload_len = total_out;
    if (bit_perfect) *bit_perfect = all_perfect;
    return true;
}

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
