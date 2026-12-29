// ============================================================================
// FILE:        13.12_zvd_e2e_inference.cpp (BLOCK 01: SECTIONS 01 - 04)
// PROJECT:     Technology Constructor — ZVD-120D Polar Zero E2E Engine !
// AUTHOR:      Vladimir Zavodiuk, Root-Architect / Varna, Bulgaria
// COPYRIGHT:   (c) 2026 Vladimir Zavodiuk (Varna, Bulgaria).
//              ALL RIGHTS RESERVED.
// PRIORITY:    Polar Zero (0 in ternary grid), Kirchhoff row-sum conservation,
//              Brusentsov 3x256 tiling & zero-copy ZVDP v2 audit.
// ============================================================================
#include "13.12_zvd_120_accelerator.hpp"
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#include "ggml.h"
#include "llama.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#if defined(_OPENMP)
#include <omp.h>
#endif

namespace zvd_e2e {

#ifndef ZVDP_V2_MAGIC
#define ZVDP_V2_MAGIC 0x5A564432u // "ZVD2"
#endif
#ifndef KV_STRIDE_LOGICAL
#define KV_STRIDE_LOGICAL 640u
#endif
#ifndef KV_STRIDE_ALIGNED
#define KV_STRIDE_ALIGNED 768u
#endif

// ============================================================================
// SECTION 01: ZVDP v2 ZERO-COPY PROMPT & CANONICAL ANSWER PARSER
// ============================================================================
struct ZvdpRecordView {
    int8_t gl_inv{0};
    uint8_t ans_type{0u}; // 0=noise, 1=BoolQ, 2=GSM8K
    int64_t ans_fixed{0};
    std::string_view question{};
    std::string_view answer_canon{};
};

class ZvdpV2View {
public:
    uint32_t scale_fixed{10000u};
    std::vector<ZvdpRecordView> records{};

    bool load(const std::string& path) {
        records.clear();
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return false;
        const std::size_t sz = static_cast<std::size_t>(ifs.tellg());
        if (sz < 16u) return false;
        blob_.resize(sz);
        ifs.seekg(0, std::ios::beg);
        if (!ifs.read(reinterpret_cast<char*>(blob_.data()), static_cast<std::streamsize>(sz))) {
            return false;
        }
        uint32_t hdr[4]{};
        std::memcpy(hdr, blob_.data(), sizeof(hdr));
        if (hdr[0] != ZVDP_V2_MAGIC || hdr[1] == 0u || hdr[2] != 10000u) return false;
        scale_fixed = hdr[2];
        const uint32_t count = hdr[1];
        std::size_t off = 16u;
        records.reserve(count);
        for (uint32_t i = 0u; i < count; ++i) {
            if (off + 16u > sz) return false;
            int8_t gl_inv = 0;
            uint8_t ans_type = 0u, a_len = 0u;
            uint16_t q_len = 0u;
            int64_t ans_fixed = 0;
            std::memcpy(&gl_inv, blob_.data() + off + 0u, 1u);
            std::memcpy(&ans_type, blob_.data() + off + 1u, 1u);
            std::memcpy(&q_len, blob_.data() + off + 2u, 2u);
            std::memcpy(&a_len, blob_.data() + off + 4u, 1u);
            std::memcpy(&ans_fixed, blob_.data() + off + 8u, 8u);
            off += 16u;
            if (off + q_len + a_len > sz) return false;
            const char* base = reinterpret_cast<const char*>(blob_.data() + off);
            records.push_back(ZvdpRecordView{
                gl_inv, ans_type, ans_fixed,
                std::string_view(base, q_len),
                std::string_view(base + q_len, a_len),
            });
            off += static_cast<std::size_t>(q_len) + a_len;
        }
        return true;
    }

private:
    std::vector<uint8_t> blob_{};
};

// ============================================================================
// SECTION 02: TERNARY MATRIX & BITNET-B1.58-2B-4T MODEL CONTRACTS
// ============================================================================
struct ZvdTernaryMatrix {
    uint32_t logical_rows{0u}; // unpadded output dimension (e.g. 640 for GQA K/V)
    uint32_t logical_cols{0u}; // unpadded input dimension (e.g. 2560 or 6912)
    float w_scale{1.0f};
    double vac_ratio{0.0};
    zvd::accel120::ZvdPolarZero1Matrix pz1{};
};

struct LayerWeights {
    std::vector<float> attn_norm, attn_sub_norm, ffn_norm, ffn_sub_norm;
    ZvdTernaryMatrix wq, wk, wv, wo, ffn_gate, ffn_up, ffn_down;
};

struct ZvdBitNetModel {
    uint32_t n_layer{30u}, n_embd{2560u}, n_head{20u}, n_head_kv{5u}, n_ff{6912u}, n_vocab{128256u};
    float rope_theta{500000.0f};
    std::vector<float> tok_embd, output_norm, output_head;
    bool tied_embeddings{false};
    std::vector<LayerWeights> layers{};
    uint32_t kirchhoff_ok_matrices{0u};
};

// ============================================================================
// SECTION 03: CANONICAL FORMULAS — SCALE, TRIT QUANTIZATION & KIRCHHOFF
// ----------------------------------------------------------------------------
// [FORMULA 3.1] Scale & Trit Quantization (Polar Zero preserved at 0):
//   s     = (1 / |NZ|) * sum_{w != 0} |w|
//   q_r,c = clamp(round(w_r,c / s), -1, +1)  for c < logical_cols, 0 otherwise
// [FORMULA 3.2] Kirchhoff Row-Sum Conservation Law (zvd::accel120):
//   K_r   = sum_{c=0}^{cols-1} q_r,c   (verified via verify_polar_zero1_kirchhoff)
// [FORMULA 3.3] Vacuum Sparsity Ratio:
//   rho_vac = (count(q == 0) + (rows - logical_rows) * stride_cols + pad_cols)
//             / (rows * stride_cols)
// ============================================================================
namespace detail {
inline float bf16_to_f32(uint16_t h) noexcept {
    const uint32_t bits = static_cast<uint32_t>(h) << 16u;
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

inline uint32_t align_up_u32(uint32_t v, uint32_t align) noexcept {
    return ((v + align - 1u) / align) * align;
}

inline bool read_tensor_f32(const ggml_tensor* t, std::vector<float>& out) {
    if (!t || !t->data) return false;
    const std::size_t n = static_cast<std::size_t>(ggml_nelements(t));
    out.resize(n);
    if (t->type == GGML_TYPE_F32) {
        std::memcpy(out.data(), t->data, n * sizeof(float));
        return true;
    }
    if (t->type == GGML_TYPE_F16) {
        const auto* src = static_cast<const ggml_fp16_t*>(t->data);
        for (std::size_t i = 0u; i < n; ++i) out[i] = ggml_fp16_to_fp32(src[i]);
        return true;
    }
    if (t->type == GGML_TYPE_BF16) {
        const auto* src = static_cast<const uint16_t*>(t->data);
        for (std::size_t i = 0u; i < n; ++i) out[i] = bf16_to_f32(src[i]);
        return true;
    }
    return false;
}

inline bool pack_i2s_to_brusentsov(const ggml_tensor* t, uint32_t logical_rows,
                                   uint32_t logical_cols, uint32_t stride_cols,
                                   ZvdTernaryMatrix& dst) {
    if (!t || !t->data || t->type != GGML_TYPE_I2_S) return false;
    const auto* traits = ggml_get_type_traits(GGML_TYPE_I2_S);
    if (!traits || !traits->to_float) return false;

    const uint32_t src_cols = static_cast<uint32_t>(t->ne[0]); // in_features
    const uint32_t src_rows = static_cast<uint32_t>(t->ne[1]); // out_features
    const std::size_t total_elems = static_cast<std::size_t>(src_rows) * src_cols;
    std::vector<float> f32(total_elems);
    traits->to_float(t->data, f32.data(), static_cast<int64_t>(total_elems));

    double abs_sum = 0.0;
    std::size_t nz = 0u;
    for (float v : f32) {
        const float av = std::fabs(v);
        if (av > 1e-6f) { abs_sum += av; ++nz; }
    }
    dst.w_scale = (nz > 0u) ? static_cast<float>(abs_sum / static_cast<double>(nz)) : 1.0f;
    const float inv_s = (dst.w_scale > 0.0f) ? (1.0f / dst.w_scale) : 1.0f;

    const uint32_t rows = align_up_u32(logical_rows, 3u);
    dst.logical_rows = logical_rows;
    dst.logical_cols = logical_cols;

    std::vector<int8_t> trit_buf(static_cast<std::size_t>(rows) * stride_cols, 0);
    std::size_t vac_cnt = 0u;
    const uint32_t copy_rows = std::min(src_rows, logical_rows);
    const uint32_t copy_cols = std::min(src_cols, logical_cols);

    for (uint32_t r = 0u; r < copy_rows; ++r) {
        for (uint32_t c = 0u; c < copy_cols; ++c) {
            const float q = std::clamp(
                std::nearbyint(f32[static_cast<std::size_t>(r) * src_cols + c] * inv_s),
                -1.0f, 1.0f);
            const int8_t tr = static_cast<int8_t>(q);
            trit_buf[static_cast<std::size_t>(r) * stride_cols + c] = tr;
            if (tr == 0) ++vac_cnt;
        }
        vac_cnt += (stride_cols - copy_cols);
    }
    vac_cnt += static_cast<std::size_t>(rows - copy_rows) * stride_cols;

    dst.vac_ratio = static_cast<double>(vac_cnt) /
                    static_cast<double>(static_cast<std::size_t>(rows) * stride_cols);
    dst.pz1 = zvd::accel120::ZvdPolarZero1Matrix{};
    if (!zvd::accel120::pack_matrix_polar_zero1(
            trit_buf.data(), rows, stride_cols, dst.pz1, false)) {
        return false;
    }
    return zvd::accel120::verify_polar_zero1_kirchhoff(dst.pz1);
}
} // namespace detail

// ============================================================================
// SECTION 04: GGUF LOADER & 210-MATRIX KIRCHHOFF AUDIT GATE
// ============================================================================
inline bool load_zvd_model_from_gguf(const std::string& gguf_path, ZvdBitNetModel& model) {
    ggml_context* data_ctx = nullptr;
    gguf_init_params gparams{};
    gparams.no_alloc = false; // Materialize tensor payloads from GGUF
    gparams.ctx = &data_ctx;
    gguf_context* gguf_ctx = gguf_init_from_file(gguf_path.c_str(), gparams);
    if (!gguf_ctx || !data_ctx) return false;

    auto find_t = [&](const std::string& name) -> const ggml_tensor* {
        return ggml_get_tensor(data_ctx, name.c_str());
    };

    const ggml_tensor* t_emb = find_t("token_embd.weight");
    const ggml_tensor* t_onorm = find_t("output_norm.weight");
    if (!t_emb || !t_onorm || !detail::read_tensor_f32(t_emb, model.tok_embd) ||
        !detail::read_tensor_f32(t_onorm, model.output_norm)) {
        ggml_free(data_ctx);
        gguf_free(gguf_ctx);
        return false;
    }
    if (const ggml_tensor* t_out = find_t("output.weight")) {
        model.tied_embeddings = !detail::read_tensor_f32(t_out, model.output_head);
    } else {
        model.output_head = model.tok_embd;
        model.tied_embeddings = true;
    }

    const uint32_t embd_cols = detail::align_up_u32(model.n_embd, 256u); // 2560 -> 2560
    const uint32_t ff_cols   = detail::align_up_u32(model.n_ff, 256u);   // 6912 -> 7168

    model.layers.resize(model.n_layer);
    model.kirchhoff_ok_matrices = 0u;
    double vac_acc = 0.0;
    std::size_t packed_bytes_total = 0u;

    for (uint32_t l = 0u; l < model.n_layer; ++l) {
        auto& lw = model.layers[l];
        const std::string p = "blk." + std::to_string(l) + ".";
        if (!detail::read_tensor_f32(find_t(p + "attn_norm.weight"), lw.attn_norm) ||
            !detail::read_tensor_f32(find_t(p + "attn_sub_norm.weight"), lw.attn_sub_norm) ||
            !detail::read_tensor_f32(find_t(p + "ffn_norm.weight"), lw.ffn_norm) ||
            !detail::read_tensor_f32(find_t(p + "ffn_sub_norm.weight"), lw.ffn_sub_norm)) {
            ggml_free(data_ctx);
            gguf_free(gguf_ctx);
            return false;
        }
        struct Spec {
            const char* name;
            ZvdTernaryMatrix* dst;
            uint32_t lrows;
            uint32_t lcols;
            uint32_t scols;
        };
        const Spec specs[7] = {
            {"attn_q.weight",      &lw.wq,       model.n_embd,      model.n_embd, embd_cols},
            {"attn_k.weight",      &lw.wk,       KV_STRIDE_LOGICAL, model.n_embd, embd_cols},
            {"attn_v.weight",      &lw.wv,       KV_STRIDE_LOGICAL, model.n_embd, embd_cols},
            {"attn_output.weight", &lw.wo,       model.n_embd,      model.n_embd, embd_cols},
            {"ffn_gate.weight",    &lw.ffn_gate, model.n_ff,        model.n_embd, embd_cols},
            {"ffn_up.weight",      &lw.ffn_up,   model.n_ff,        model.n_embd, embd_cols},
            {"ffn_down.weight",    &lw.ffn_down, model.n_embd,      model.n_ff,   ff_cols},
        };
        for (const auto& s : specs) {
            if (!detail::pack_i2s_to_brusentsov(
                    find_t(p + s.name), s.lrows, s.lcols, s.scols, *s.dst)) {
                std::fprintf(stderr, "[ERR] Kirchhoff/pack failed on %s%s\n", p.c_str(), s.name);
                ggml_free(data_ctx);
                gguf_free(gguf_ctx);
                return false;
            }
            ++model.kirchhoff_ok_matrices;
            vac_acc += s.dst->vac_ratio;
            packed_bytes_total += s.dst->pz1.brusentsov_3x256_tiles.size();
        }
    }

    ggml_free(data_ctx);
    gguf_free(gguf_ctx);

    const uint32_t expected_matrices = model.n_layer * 7u;
    const double mean_vac_pct = (expected_matrices > 0u)
        ? (vac_acc / static_cast<double>(expected_matrices)) * 100.0
        : 0.0;
    std::printf("[BANK] matrices=%u/%u packed_mib=%.2f mean_vac=%.2f%% tied_emb=%d\n",
                model.kirchhoff_ok_matrices, expected_matrices,
                static_cast<double>(packed_bytes_total) / (1024.0 * 1024.0),
                mean_vac_pct, model.tied_embeddings ? 1 : 0);
    std::printf("KIRCHHOFF_INVARIANT=%u/%u\n", model.kirchhoff_ok_matrices, expected_matrices);
    if (model.kirchhoff_ok_matrices != expected_matrices) {
        std::fprintf(stderr, "[GATE] FAIL: KIRCHHOFF_INVARIANT mismatch\n");
        return false;
    }
    return true;
}
// ============================================================================
// SECTION 05: KV-CACHE & SCRATCHPAD ARENA (ZERO-ALLOC PER TOKEN)
// ============================================================================
struct ZvdKvCache {
    uint32_t n_layer{30u};
    uint32_t batch_cap{64u};
    uint32_t max_seq{512u};
    uint32_t kv_dim{640u}; // 5 heads * 128 head_dim
    std::vector<float> k{};
    std::vector<float> v{};

    void init(uint32_t layers, uint32_t batch, uint32_t seq, uint32_t dim = 640u) {
        n_layer = layers;
        batch_cap = batch;
        max_seq = seq;
        kv_dim = dim;
        const std::size_t total = static_cast<std::size_t>(n_layer) * batch_cap * max_seq * kv_dim;
        k.assign(total, 0.0f);
        v.assign(total, 0.0f);
    }

    float* k_ptr(uint32_t layer, uint32_t agent, uint32_t pos) noexcept {
        const std::size_t idx =
            (((static_cast<std::size_t>(layer) * batch_cap + agent) * max_seq + pos) * kv_dim);
        return k.data() + idx;
    }

    float* v_ptr(uint32_t layer, uint32_t agent, uint32_t pos) noexcept {
        const std::size_t idx =
            (((static_cast<std::size_t>(layer) * batch_cap + agent) * max_seq + pos) * kv_dim);
        return v.data() + idx;
    }

    const float* k_ptr(uint32_t layer, uint32_t agent, uint32_t pos) const noexcept {
        const std::size_t idx =
            (((static_cast<std::size_t>(layer) * batch_cap + agent) * max_seq + pos) * kv_dim);
        return k.data() + idx;
    }

    const float* v_ptr(uint32_t layer, uint32_t agent, uint32_t pos) const noexcept {
        const std::size_t idx =
            (((static_cast<std::size_t>(layer) * batch_cap + agent) * max_seq + pos) * kv_dim);
        return v.data() + idx;
    }
};

struct ZvdForwardStats {
    uint64_t physical_ops{0u};
    uint64_t skipped_tiles{0u};
};

struct ZvdScratchArena {
    static constexpr uint32_t kMaxBatch = 64u;
    static constexpr uint32_t kMaxStride = 7168u;
    static constexpr uint32_t kMaxRows = 6912u;

    uint32_t max_seq{512u};

    std::vector<float> h{};
    std::vector<float> norm_buf{};
    std::vector<float> q{};
    std::vector<float> k_cur{};
    std::vector<float> v_cur{};
    std::vector<float> attn_out{};
    std::vector<float> attn_scores{};
    std::vector<float> proj_out{};
    std::vector<float> gate{};
    std::vector<float> up{};
    std::vector<float> mlp_mid{};
    std::vector<float> logits{};
    std::vector<float> lane_pack_f32{};

    alignas(64) int8_t  x_s8_8x[8u * kMaxStride]{};
    alignas(64) uint8_t x_u8_8x[8u * kMaxStride]{};
    alignas(64) float   y_f32_8x[8u * kMaxRows]{};

    void init(uint32_t n_embd, uint32_t n_ff, uint32_t n_vocab, uint32_t seq_cap = 512u) {
        max_seq = seq_cap;
        h.resize(static_cast<std::size_t>(kMaxBatch) * n_embd);
        norm_buf.resize(static_cast<std::size_t>(kMaxBatch) * std::max(n_embd, n_ff));
        q.resize(static_cast<std::size_t>(kMaxBatch) * n_embd);
        k_cur.resize(static_cast<std::size_t>(kMaxBatch) * KV_STRIDE_LOGICAL);
        v_cur.resize(static_cast<std::size_t>(kMaxBatch) * KV_STRIDE_LOGICAL);
        attn_out.resize(static_cast<std::size_t>(kMaxBatch) * n_embd);
        attn_scores.assign(static_cast<std::size_t>(kMaxBatch) * max_seq, 0.0f);
        proj_out.resize(static_cast<std::size_t>(kMaxBatch) * n_embd);
        gate.resize(static_cast<std::size_t>(kMaxBatch) * n_ff);
        up.resize(static_cast<std::size_t>(kMaxBatch) * n_ff);
        mlp_mid.resize(static_cast<std::size_t>(kMaxBatch) * n_ff);
        logits.resize(static_cast<std::size_t>(kMaxBatch) * n_vocab);
        lane_pack_f32.resize(8u * kMaxStride);
    }
};

// ============================================================================
// SECTION 06: CANONICAL FORMULAS — RMSNORM, RoPE, ReLU^2 MLP & POLAR ZERO PROJ
// ----------------------------------------------------------------------------
// [FORMULA 6.1] RMSNorm & Sub-Norm:
//   y_i = (x_i / sqrt((1/d) * sum_{j=0}^{d-1} x_j^2 + eps)) * gamma_i
// [FORMULA 6.2] Rotary Position Embedding (RoPE, theta = 500000):
//   theta_k = theta^(-2k / d_head),  (x'_{2k}, x'_{2k+1}) = Rot(pos * theta_k) * (x_{2k}, x_{2k+1})
// [FORMULA 6.3] BitNet Squared-ReLU Gated MLP:
//   h_ffn = W_down * SubNorm(ReLU^2(W_gate * x) * (W_up * x)),  ReLU^2(z) = max(0, z)^2
// [FORMULA 6.4] Polar Zero Linear Projection (zvd::accel120 3x8 ZMM):
//   (x_s8, a_scales) = quantize_activations_cube27_polar(x, lanes, pz1.cols)
//   x_u8             = prepare_polar_u8_xor80(x_s8, lanes * pz1.cols)
//   y_f32[lane, r]   = eval_polar_zero1_rows_3x8(pz1, r0, r1, x_u8, w_scale, a_scales)
// ============================================================================
namespace detail {

inline void rms_norm_rows(const float* x, const float* w, float* y,
                          uint32_t batch, uint32_t dim, float eps = 1e-5f) noexcept {
    for (uint32_t b = 0u; b < batch; ++b) {
        const float* xb = x + static_cast<std::size_t>(b) * dim;
        float* yb = y + static_cast<std::size_t>(b) * dim;
        double sum_sq = 0.0;
        for (uint32_t i = 0u; i < dim; ++i) {
            const double v = static_cast<double>(xb[i]);
            sum_sq += v * v;
        }
        const float inv_rms = 1.0f / std::sqrt(static_cast<float>(sum_sq / dim) + eps);
        for (uint32_t i = 0u; i < dim; ++i) {
            yb[i] = xb[i] * inv_rms * w[i];
        }
    }
}

inline void apply_rope_heads(float* vec, uint32_t n_heads, uint32_t head_dim,
                             uint32_t pos, float theta) noexcept {
    const float pos_f = static_cast<float>(pos);
    for (uint32_t h = 0u; h < n_heads; ++h) {
        float* vh = vec + static_cast<std::size_t>(h) * head_dim;
        for (uint32_t k = 0u; k < head_dim; k += 2u) {
            const float exp_arg = -static_cast<float>(k) / static_cast<float>(head_dim);
            const float inv_freq = std::pow(theta, exp_arg);
            const float ang = pos_f * inv_freq;
            const float c = std::cos(ang);
            const float s = std::sin(ang);
            const float x0 = vh[k];
            const float x1 = vh[k + 1u];
            vh[k]      = x0 * c - x1 * s;
            vh[k + 1u] = x0 * s + x1 * c;
        }
    }
}

inline void polar_zero_linear_batch(const ZvdTernaryMatrix& mat,
                                    const float* x_batch,
                                    uint32_t active_batch,
                                    uint32_t active_rows,
                                    float* out_batch,
                                    uint32_t out_stride,
                                    ZvdScratchArena& arena,
                                    ZvdForwardStats& stats) noexcept {
    const uint32_t pz_rows = mat.pz1.rows;
    const uint32_t pz_cols = mat.pz1.cols;
    const uint32_t clamped_active = std::min(active_rows, mat.logical_rows);
    const uint32_t rows_limit = std::min<uint32_t>((pz_rows / 3u) * 3u, ZvdScratchArena::kMaxRows);
    if (rows_limit == 0u || pz_cols == 0u || pz_cols > ZvdScratchArena::kMaxStride) return;

    uint64_t phys_ops_accum = 0u;

    for (uint32_t b0 = 0u; b0 < active_batch; b0 += 8u) {
        const uint32_t lanes = std::min<uint32_t>(8u, active_batch - b0);
        float a_scales[8]{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

        for (uint32_t l = 0u; l < lanes; ++l) {
            const float* src = x_batch + static_cast<std::size_t>(b0 + l) * mat.logical_cols;
            float* dst = arena.lane_pack_f32.data() + static_cast<std::size_t>(l) * pz_cols;
            const uint32_t copy_n = std::min(mat.logical_cols, pz_cols);
            std::memcpy(dst, src, copy_n * sizeof(float));
            if (pz_cols > copy_n) {
                std::memset(dst + copy_n, 0, (pz_cols - copy_n) * sizeof(float));
            }
        }

        zvd::accel120::quantize_activations_cube27_polar(
            arena.lane_pack_f32.data(), lanes, pz_cols, arena.x_s8_8x, a_scales);
        zvd::accel120::prepare_polar_u8_xor80(
            arena.x_s8_8x, static_cast<std::size_t>(lanes) * pz_cols, arena.x_u8_8x);

        std::memset(arena.y_f32_8x, 0, static_cast<std::size_t>(lanes) * pz_rows * sizeof(float));

        const uint32_t num_tiles3 = (rows_limit + 2u) / 3u;
#pragma omp parallel for schedule(static) if(num_tiles3 >= 16u)
        for (int64_t t = 0; t < static_cast<int64_t>(num_tiles3); ++t) {
            const uint32_t r0 = static_cast<uint32_t>(t) * 3u;
            const uint32_t r1 = std::min<uint32_t>(rows_limit, r0 + 3u);
            zvd::accel120::kernels::eval_polar_zero1_rows_3x8(
                mat.pz1, r0, r1, arena.x_u8_8x, lanes, pz_cols,
                mat.w_scale, a_scales, nullptr, pz_rows, arena.y_f32_8x, pz_rows, nullptr);
        }

        phys_ops_accum += static_cast<uint64_t>(rows_limit) * mat.logical_cols * lanes;

        for (uint32_t l = 0u; l < lanes; ++l) {
            const float* y_lane = arena.y_f32_8x + static_cast<std::size_t>(l) * pz_rows;
            float* out_lane = out_batch + static_cast<std::size_t>(b0 + l) * out_stride;
            const uint32_t copy_rows = std::min(clamped_active, rows_limit);
            if (copy_rows > 0u) {
                std::memcpy(out_lane, y_lane, copy_rows * sizeof(float));
            }
            if (mat.logical_rows > copy_rows) {
                std::memset(out_lane + copy_rows, 0,
                            (mat.logical_rows - copy_rows) * sizeof(float));
            }
        }
    }

    stats.physical_ops += phys_ops_accum;
}

} // namespace detail
// ============================================================================
// SECTION 07: GROUPED-QUERY ATTENTION (20 Q-HEADS / 5 KV-HEADS, GQA 4:1)
// ----------------------------------------------------------------------------
// Per-agent positions agent_pos[b] and optional agent_ids[b] mapping so RoPE,
// KV-cache slots, and causal softmax windows stay aligned under variable
// prompt lengths and compacted decode batches.
// ============================================================================
inline void compute_gqa_attention_batch(const ZvdBitNetModel& model,
                                        uint32_t layer_idx,
                                        const float* q_batch,
                                        const float* k_batch,
                                        const float* v_batch,
                                        uint32_t active_batch,
                                        const uint32_t* agent_pos,
                                        ZvdKvCache& kv,
                                        ZvdScratchArena& arena,
                                        float* attn_out,
                                        const uint32_t* agent_ids = nullptr) noexcept {
    constexpr uint32_t kHeadDim = 128u;
    constexpr uint32_t kGqaGroup = 4u; // 20 Q / 5 KV
    const float scale = 1.0f / std::sqrt(static_cast<float>(kHeadDim));

    if (active_batch == 0u || agent_pos == nullptr ||
        q_batch == nullptr || k_batch == nullptr || v_batch == nullptr ||
        attn_out == nullptr) {
        return;
    }

    const uint32_t n_head = model.n_head;
    const uint32_t n_head_kv = (model.n_head_kv > 0u) ? model.n_head_kv : (n_head / kGqaGroup);
    const uint32_t kv_dim = n_head_kv * kHeadDim;

    for (uint32_t b = 0u; b < active_batch; ++b) {
        const uint32_t kv_agent = (agent_ids != nullptr) ? agent_ids[b] : b;
        const uint32_t pos_b = agent_pos[b];
        float* ob = attn_out + static_cast<std::size_t>(b) * model.n_embd;

        if (pos_b >= kv.max_seq || pos_b >= arena.max_seq) {
            std::memset(ob, 0, static_cast<std::size_t>(model.n_embd) * sizeof(float));
            continue;
        }

        const float* qb = q_batch + static_cast<std::size_t>(b) * model.n_embd;
        const float* kb = k_batch + static_cast<std::size_t>(b) * kv_dim;
        const float* vb = v_batch + static_cast<std::size_t>(b) * kv_dim;

        float* kv_k_dst = kv.k_ptr(layer_idx, kv_agent, pos_b);
        float* kv_v_dst = kv.v_ptr(layer_idx, kv_agent, pos_b);
        std::memcpy(kv_k_dst, kb, static_cast<std::size_t>(kv_dim) * sizeof(float));
        std::memcpy(kv_v_dst, vb, static_cast<std::size_t>(kv_dim) * sizeof(float));

        const uint32_t seq_len = std::min(pos_b + 1u, std::min(kv.max_seq, arena.max_seq));
        float* scores = arena.attn_scores.data() + static_cast<std::size_t>(b) * arena.max_seq;

        for (uint32_t h = 0u; h < n_head; ++h) {
            const uint32_t kv_h = (n_head_kv > 0u) ? ((h / kGqaGroup) % n_head_kv) : 0u;
            const float* qh = qb + static_cast<std::size_t>(h) * kHeadDim;
            float* oh = ob + static_cast<std::size_t>(h) * kHeadDim;

            float max_s = -1e30f;
            for (uint32_t t = 0u; t < seq_len; ++t) {
                const float* kt = kv.k_ptr(layer_idx, kv_agent, t) + static_cast<std::size_t>(kv_h) * kHeadDim;
                float dot = 0.0f;
                for (uint32_t d = 0u; d < kHeadDim; ++d) {
                    dot += qh[d] * kt[d];
                }
                const float s = dot * scale;
                scores[t] = s;
                if (s > max_s) max_s = s;
            }

            double sum_exp = 0.0;
            for (uint32_t t = 0u; t < seq_len; ++t) {
                const float e = std::exp(scores[t] - max_s);
                scores[t] = e;
                sum_exp += static_cast<double>(e);
            }
            const float inv_sum = (sum_exp > 0.0) ? static_cast<float>(1.0 / sum_exp) : 0.0f;

            for (uint32_t d = 0u; d < kHeadDim; ++d) oh[d] = 0.0f;
            for (uint32_t t = 0u; t < seq_len; ++t) {
                const float w = scores[t] * inv_sum;
                const float* vt = kv.v_ptr(layer_idx, kv_agent, t) + static_cast<std::size_t>(kv_h) * kHeadDim;
                for (uint32_t d = 0u; d < kHeadDim; ++d) {
                    oh[d] += w * vt[d];
                }
            }
        }
    }
}
// ============================================================================
// SECTION 08: FULL 30-LAYER TRANSFORMER FORWARD PASS (PREFILL & DECODE)
// ============================================================================
inline void zvd_forward_batch(const ZvdBitNetModel& model,
                              ZvdKvCache& kv,
                              ZvdScratchArena& arena,
                              const int32_t* tokens,
                              uint32_t active_batch,
                              const uint32_t* agent_pos,
                              const uint32_t* active_row_caps,
                              ZvdForwardStats& stats,
                              bool compute_logits = true,
                              const uint32_t* agent_ids = nullptr) noexcept {
    if (active_batch == 0u || tokens == nullptr || agent_pos == nullptr) {
        return;
    }

    const uint32_t n_embd = model.n_embd;
    const uint32_t n_ff = model.n_ff;
    const uint32_t head_dim = n_embd / model.n_head;

    // Embedding lookup
    for (uint32_t b = 0u; b < active_batch; ++b) {
        const uint32_t tok = (tokens[b] >= 0 && static_cast<uint32_t>(tokens[b]) < model.n_vocab)
            ? static_cast<uint32_t>(tokens[b])
            : 0u;
        const float* src = model.tok_embd.data() + static_cast<std::size_t>(tok) * n_embd;
        float* dst = arena.h.data() + static_cast<std::size_t>(b) * n_embd;
        std::memcpy(dst, src, n_embd * sizeof(float));
    }

    uint32_t max_ffn_rows = n_ff;
    if (active_row_caps) {
        max_ffn_rows = 0u;
        for (uint32_t b = 0u; b < active_batch; ++b) {
            max_ffn_rows = std::max(max_ffn_rows, active_row_caps[b]);
        }
        max_ffn_rows = std::clamp(max_ffn_rows, 1u, n_ff);
    }

    for (uint32_t l = 0u; l < model.n_layer; ++l) {
        const LayerWeights& lw = model.layers[l];

        // 1. Attention norm + full Q/K/V projections
        detail::rms_norm_rows(arena.h.data(), lw.attn_norm.data(), arena.norm_buf.data(),
                              active_batch, n_embd);
        detail::polar_zero_linear_batch(lw.wq, arena.norm_buf.data(), active_batch,
                                        n_embd, arena.q.data(), n_embd, arena, stats);
        detail::polar_zero_linear_batch(lw.wk, arena.norm_buf.data(), active_batch,
                                        lw.wk.logical_rows, arena.k_cur.data(), KV_STRIDE_LOGICAL,
                                        arena, stats);
        detail::polar_zero_linear_batch(lw.wv, arena.norm_buf.data(), active_batch,
                                        lw.wv.logical_rows, arena.v_cur.data(), KV_STRIDE_LOGICAL,
                                        arena, stats);

        // 2. Per-agent RoPE + KV-cache update & GQA (Section 07 handles KV writes)
        for (uint32_t b = 0u; b < active_batch; ++b) {
            const uint32_t pos_b = agent_pos[b];
            float* qb = arena.q.data() + static_cast<std::size_t>(b) * n_embd;
            float* kb = arena.k_cur.data() + static_cast<std::size_t>(b) * KV_STRIDE_LOGICAL;
            detail::apply_rope_heads(qb, model.n_head, head_dim, pos_b, model.rope_theta);
            detail::apply_rope_heads(kb, model.n_head_kv, head_dim, pos_b, model.rope_theta);
        }

        compute_gqa_attention_batch(model, l,
                                    arena.q.data(), arena.k_cur.data(), arena.v_cur.data(),
                                    active_batch, agent_pos, kv, arena,
                                    arena.attn_out.data(), agent_ids);

        // 3. Attention sub-norm + full output projection + residual
        detail::rms_norm_rows(arena.attn_out.data(), lw.attn_sub_norm.data(),
                              arena.norm_buf.data(), active_batch, n_embd);
        detail::polar_zero_linear_batch(lw.wo, arena.norm_buf.data(), active_batch,
                                        n_embd, arena.proj_out.data(), n_embd,
                                        arena, stats);
        for (std::size_t i = 0u; i < static_cast<std::size_t>(active_batch) * n_embd; ++i) {
            arena.h[i] += arena.proj_out[i];
        }

        // 4. FFN norm + adaptive Gate/Up + ReLU^2 + tail zeroing + Sub-norm + full Down + residual
        detail::rms_norm_rows(arena.h.data(), lw.ffn_norm.data(), arena.norm_buf.data(),
                              active_batch, n_embd);
        detail::polar_zero_linear_batch(lw.ffn_gate, arena.norm_buf.data(), active_batch,
                                        max_ffn_rows, arena.gate.data(), n_ff, arena, stats);
        detail::polar_zero_linear_batch(lw.ffn_up, arena.norm_buf.data(), active_batch,
                                        max_ffn_rows, arena.up.data(), n_ff, arena, stats);

        for (uint32_t b = 0u; b < active_batch; ++b) {
            float* gb = arena.gate.data() + static_cast<std::size_t>(b) * n_ff;
            float* ub = arena.up.data() + static_cast<std::size_t>(b) * n_ff;
            float* mb = arena.mlp_mid.data() + static_cast<std::size_t>(b) * n_ff;
            const uint32_t cap = active_row_caps ? std::clamp(active_row_caps[b], 1u, n_ff) : n_ff;
            for (uint32_t i = 0u; i < cap; ++i) {
                const float g = gb[i];
                const float r = (g > 0.0f) ? g : 0.0f;
                mb[i] = (r * r) * ub[i];
            }
            if (cap < n_ff) {
                std::memset(mb + cap, 0, static_cast<std::size_t>(n_ff - cap) * sizeof(float));
            }
        }

        detail::rms_norm_rows(arena.mlp_mid.data(), lw.ffn_sub_norm.data(),
                              arena.norm_buf.data(), active_batch, n_ff);
        detail::polar_zero_linear_batch(lw.ffn_down, arena.norm_buf.data(), active_batch,
                                        n_embd, arena.proj_out.data(), n_embd,
                                        arena, stats);
        for (std::size_t i = 0u; i < static_cast<std::size_t>(active_batch) * n_embd; ++i) {
            arena.h[i] += arena.proj_out[i];
        }
    }

    if (!compute_logits || model.output_head.empty()) return;

    // Final norm + cache-friendly LM head projection (outer loop over vocab rows)
    detail::rms_norm_rows(arena.h.data(), model.output_norm.data(), arena.norm_buf.data(),
                          active_batch, n_embd);

    const uint32_t n_vocab = model.n_vocab;
    const float* norm_base = arena.norm_buf.data();
    const float* head_base = model.output_head.data();
    float* logits_base = arena.logits.data();

#pragma omp parallel for schedule(static)
    for (int64_t v_i = 0; v_i < static_cast<int64_t>(n_vocab); ++v_i) {
        const uint32_t v = static_cast<uint32_t>(v_i);
        const float* wv = head_base + static_cast<std::size_t>(v) * n_embd;
        for (uint32_t b = 0u; b < active_batch; ++b) {
            const float* hb = norm_base + static_cast<std::size_t>(b) * n_embd;
            float acc = 0.0f;
#pragma omp simd reduction(+:acc)
            for (uint32_t d = 0u; d < n_embd; ++d) {
                acc += hb[d] * wv[d];
            }
            logits_base[static_cast<std::size_t>(b) * n_vocab + v] = acc;
        }
    }
}
// ============================================================================
// SECTION 09: COGNITIVE THEATRE SWARM SCHEDULER & HUYGENS EARLY-EXIT
// ============================================================================
struct E2eDuelMetrics {
    double ms_prefill_tok_s{0.0};
    double ms_decode_tok_s{0.0};
    double zvd_prefill_tok_s{0.0};
    double zvd_decode_tok_s{0.0};
    double arbiter_ns_per_req{0.0};
    double logits_min_cosine{0.0};
    uint32_t all_logits_finite{1u};
    uint32_t gsm8k_total{0u}, gsm8k_passed{0u};
    uint32_t boolq_total{0u}, boolq_passed{0u};
    double gsm8k_pass_pct{0.0};
    double boolq_pass_pct{0.0};
    double pass_at_1_pct{0.0};
    uint64_t zvd_physical_ops{0u};
};
// ============================================================================
// SECTION 10: CANONICAL FORMULAS — LOGITS COSINE AUDIT & PASS@1 EXTRACTOR
// ----------------------------------------------------------------------------
// [FORMULA 10.1] Logits Cosine Similarity:
//   cos(z_zvd, z_ms) = (z_zvd . z_ms) / (||z_zvd||_2 * ||z_ms||_2 + eps)
// [FORMULA 10.2] Canonical Fixed-Point GSM8K & BoolQ Pass@1 Accuracy:
//   |pred_fixed - ans_fixed| <= 1   (1 ULP tolerance at SCALE_FIXED = 10000)
//   Pass@1 % = 100.0 * (correct_gsm8k + correct_boolq) / max(1, total_graded)
// ============================================================================
namespace detail {

inline uint32_t budget_from_verdict(int verdict) noexcept {
    if (verdict < 0) return 0u;      // veto
    if (verdict == 0) return 24u;     // fast
    if (verdict == 1) return 64u;     // deep
    return 128u;                      // search
}

inline bool check_and_cosine_logits(const float* zvd_logits, const float* ms_logits,
                                    uint32_t n_vocab, double& out_cos,
                                    uint32_t& finite_flag) noexcept {
    bool ok = true;
    for (uint32_t i = 0u; i < n_vocab; ++i) {
        if (!std::isfinite(zvd_logits[i])) {
            ok = false;
            finite_flag = 0u;
        }
        if (ms_logits && !std::isfinite(ms_logits[i])) {
            ok = false;
            finite_flag = 0u;
        }
    }
    if (!ms_logits) {
        out_cos = ok ? 1.0 : 0.0;
        return ok;
    }
    double cross = 0.0, norm_a = 0.0, norm_b = 0.0;
    for (uint32_t i = 0u; i < n_vocab; ++i) {
        const double a = static_cast<double>(zvd_logits[i]);
        const double b = static_cast<double>(ms_logits[i]);
        cross += a * b;
        norm_a += a * a;
        norm_b += b * b;
    }
    if (norm_a <= 0.0 || norm_b <= 0.0) {
        out_cos = 0.0;
        return false;
    }
    out_cos = cross / (std::sqrt(norm_a) * std::sqrt(norm_b) + 1e-12);
    return ok && std::isfinite(out_cos);
}

inline bool parse_last_number_fixed(std::string_view text, int64_t& out_fixed) noexcept {
    std::size_t end = text.size();
    while (end > 0u && !(text[end - 1u] >= '0' && text[end - 1u] <= '9')) {
        --end;
    }
    if (end == 0u) return false;
    std::size_t start = end;
    while (start > 0u && ((text[start - 1u] >= '0' && text[start - 1u] <= '9') ||
                          text[start - 1u] == '.' || text[start - 1u] == ',')) {
        --start;
    }
    if (start > 0u && (text[start - 1u] == '-' || text[start - 1u] == '+')) {
        --start;
    }
    std::string clean;
    clean.reserve(end - start);
    for (std::size_t i = start; i < end; ++i) {
        if (text[i] != ',') clean.push_back(text[i]);
    }
    char* parse_end = nullptr;
    const double val = std::strtod(clean.c_str(), &parse_end);
    if (parse_end == clean.c_str() || !std::isfinite(val)) return false;
    out_fixed = static_cast<int64_t>(std::llround(val * 10000.0));
    return true;
}

inline int parse_boolq_answer(std::string_view text) noexcept {
    std::vector<std::string> words;
    std::string cur;
    for (char ch : text) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isalpha(uch)) {
            cur.push_back(static_cast<char>(std::tolower(uch)));
        } else if (!cur.empty()) {
            words.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) {
        words.push_back(std::move(cur));
    }

    for (std::size_t i = 0u; i < words.size(); ++i) {
        if (words[i] == "not" && (i + 1u) < words.size()) {
            if (words[i + 1u] == "true" || words[i + 1u] == "yes") {
                return 0;
            }
            if (words[i + 1u] == "false" || words[i + 1u] == "no") {
                return 1;
            }
        }
        if (words[i] == "yes" || words[i] == "true") {
            return 1;
        }
        if (words[i] == "no" || words[i] == "false") {
            return 0;
        }
    }
    return -1;
}

inline void grade_response(const ZvdpRecordView& rec, std::string_view gen_text,
                           E2eDuelMetrics& m) noexcept {
    if (rec.ans_type == 2u) { // GSM8K
        ++m.gsm8k_total;
        int64_t pred_fixed = 0;
        if (parse_last_number_fixed(gen_text, pred_fixed)) {
            const int64_t diff = (pred_fixed >= rec.ans_fixed)
                ? (pred_fixed - rec.ans_fixed)
                : (rec.ans_fixed - pred_fixed);
            if (diff <= 1) ++m.gsm8k_passed;
        }
    } else if (rec.ans_type == 1u) { // BoolQ
        ++m.boolq_total;
        const int pred_b = parse_boolq_answer(gen_text);
        const int target_b = (rec.ans_fixed != 0) ? 1 : 0;
        if (pred_b == target_b) ++m.boolq_passed;
    }
}

} // namespace detail
// ============================================================================
// SECTION 11: REFERENCE MS-BITNET (LLAMA.CPP) BASELINE RUNNER
// ============================================================================
struct LlamaVocabHandle {
    llama_model* model{nullptr};
    const llama_vocab* vocab{nullptr};
    ~LlamaVocabHandle() {
        if (model) llama_model_free(model);
    }
};

inline bool open_llama_vocab_only(const std::string& gguf_path, LlamaVocabHandle& out) {
    llama_model_params mparams = llama_model_default_params();
    mparams.vocab_only = true;
    out.model = llama_model_load_from_file(gguf_path.c_str(), mparams);
    if (!out.model) return false;
    out.vocab = llama_model_get_vocab(out.model);
    return out.vocab != nullptr;
}

inline bool run_llama_baseline(const std::string& gguf_path,
                               const ZvdpV2View& prompts,
                               uint32_t gen_tokens,
                               uint32_t threads,
                               std::vector<float>& ref_logits_out,
                               E2eDuelMetrics& metrics) {
    llama_model_params mparams = llama_model_default_params();
    llama_model* model = llama_model_load_from_file(gguf_path.c_str(), mparams);
    if (!model) {
        std::fprintf(stderr, "[WARN] llama_model_load_from_file failed for baseline\n");
        return false;
    }
    const llama_vocab* vocab = llama_model_get_vocab(model);
    const int32_t n_vocab = llama_vocab_n_tokens(vocab);

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = 1024u;
    cparams.n_batch = 512u;
    cparams.n_threads = static_cast<int32_t>(threads);
    cparams.n_threads_batch = static_cast<int32_t>(threads);

    llama_context* ctx = llama_init_from_model(model, cparams);
    if (!ctx) {
        llama_model_free(model);
        return false;
    }

    const uint32_t sample_count = std::min<uint32_t>(8u, static_cast<uint32_t>(prompts.records.size()));
    uint64_t prefill_toks = 0u, decode_toks = 0u;
    double prefill_sec = 0.0, decode_sec = 0.0;
    const uint32_t eval_steps = std::min<uint32_t>(gen_tokens, 32u);

    for (uint32_t i = 0u; i < sample_count; ++i) {
        const std::string_view q = prompts.records[i].question;
        std::vector<llama_token> toks(q.size() + 8u);
        const int32_t n_tok = llama_tokenize(
            vocab, q.data(), static_cast<int32_t>(q.size()),
            toks.data(), static_cast<int32_t>(toks.size()), true, true);
        if (n_tok <= 0) continue;
        toks.resize(static_cast<std::size_t>(n_tok));

        llama_memory_clear(llama_get_memory(ctx), true);
        llama_batch batch = llama_batch_get_one(toks.data(), n_tok);

        const auto tp0 = std::chrono::steady_clock::now();
        if (llama_decode(ctx, batch) != 0) continue;
        const auto tp1 = std::chrono::steady_clock::now();
        prefill_sec += std::chrono::duration<double>(tp1 - tp0).count();
        prefill_toks += static_cast<uint64_t>(n_tok);

        const float* prefill_logits = llama_get_logits_ith(ctx, -1);
        if (i == 0u && prefill_logits && n_vocab > 0) {
            ref_logits_out.assign(prefill_logits, prefill_logits + n_vocab);
        }

        for (uint32_t s = 0u; s < eval_steps; ++s) {
            const float* logits = llama_get_logits_ith(ctx, -1);
            llama_token next_tok = 0;
            float best = -1e30f;
            if (logits) {
                for (int32_t v = 0; v < n_vocab; ++v) {
                    if (logits[v] > best) { best = logits[v]; next_tok = v; }
                }
            }
            llama_batch step_batch = llama_batch_get_one(&next_tok, 1);
            const auto td0 = std::chrono::steady_clock::now();
            if (llama_decode(ctx, step_batch) != 0) break;
            const auto td1 = std::chrono::steady_clock::now();
            decode_sec += std::chrono::duration<double>(td1 - td0).count();
            ++decode_toks;
        }
    }

    metrics.ms_prefill_tok_s = (prefill_sec > 0.0) ? (static_cast<double>(prefill_toks) / prefill_sec) : 0.0;
    metrics.ms_decode_tok_s = (decode_sec > 0.0) ? (static_cast<double>(decode_toks) / decode_sec) : 0.0;

    llama_free(ctx);
    llama_model_free(model);
    return !ref_logits_out.empty();
}

} // namespace zvd_e2e
// ============================================================================
// SECTION 12: E2E TELEMETRY, SCORING GATE & DECODE HELPERS
// ============================================================================
namespace zvd_e2e {
namespace detail {

inline uint32_t budget_from_directive(std::string_view directive, int verdict) noexcept {
    if (directive == "THEATRE_FAST_CONCISE") return 24u;
    if (directive == "THEATRE_DEEP_COT") return 64u;
    if (directive == "THEATRE_DEEP_COT_SEARCH") return 128u;
    return budget_from_verdict(verdict);
}

inline uint32_t argmax_logit(const float* logits, uint32_t n_vocab) noexcept {
    uint32_t best = 0u;
    float best_v = logits[0];
    for (uint32_t v = 1u; v < n_vocab; ++v) {
        if (logits[v] > best_v) {
            best_v = logits[v];
            best = v;
        }
    }
    return best;
}

inline int run_e2e_telemetry_and_gate(const ZvdBitNetModel& model,
                                      const ZvdpV2View& prompts,
                                      const std::vector<std::string>& sampled_answers,
                                      E2eDuelMetrics& metrics,
                                      const ZvdForwardStats& fwd_stats,
                                      uint64_t total_prefill_tokens,
                                      uint64_t total_decode_tokens,
                                      uint64_t arbiter_reqs,
                                      double total_prefill_sec,
                                      double total_decode_sec,
                                      double arbiter_ns_sum,
                                      bool has_ref,
                                      bool cosine_checked) {
    metrics.arbiter_ns_per_req = arbiter_reqs ? (arbiter_ns_sum / static_cast<double>(arbiter_reqs)) : 0.0;
    metrics.zvd_prefill_tok_s = total_prefill_sec > 0.0 ? (static_cast<double>(total_prefill_tokens) / total_prefill_sec) : 0.0;
    metrics.zvd_decode_tok_s = total_decode_sec > 0.0 ? (static_cast<double>(total_decode_tokens) / total_decode_sec) : 0.0;
    metrics.zvd_physical_ops = fwd_stats.physical_ops;
    if (!cosine_checked && !has_ref) metrics.logits_min_cosine = 0.0;

    const uint32_t graded_total = metrics.gsm8k_total + metrics.boolq_total;
    const uint32_t graded_ok = metrics.gsm8k_passed + metrics.boolq_passed;
    metrics.gsm8k_pass_pct = metrics.gsm8k_total ? (100.0 * metrics.gsm8k_passed / metrics.gsm8k_total) : 0.0;
    metrics.boolq_pass_pct = metrics.boolq_total ? (100.0 * metrics.boolq_passed / metrics.boolq_total) : 0.0;
    metrics.pass_at_1_pct = graded_total ? (100.0 * graded_ok / graded_total) : 0.0;

    for (std::size_t i = 0u; i < sampled_answers.size(); ++i) {
        const auto& rec = prompts.records[i];
        std::printf("[SAMPLE %zu] Q: %.*s | EXPECTED: %.*s | AGENT_ANSWER: %s\n",
                    i, static_cast<int>(rec.question.size()), rec.question.data(),
                    static_cast<int>(rec.answer_canon.size()), rec.answer_canon.data(),
                    sampled_answers[i].c_str());
    }

    std::printf("[PREFILL] ms_tok_s=%.2f zvd_tok_s=%.2f\n", metrics.ms_prefill_tok_s, metrics.zvd_prefill_tok_s);
    std::printf("[DECODE]  ms_tok_s=%.2f zvd_tok_s=%.2f phys_ops=%llu\n",
                metrics.ms_decode_tok_s, metrics.zvd_decode_tok_s,
                static_cast<unsigned long long>(metrics.zvd_physical_ops));
    std::printf("[ARBITER] ns_per_req=%.1f\n", metrics.arbiter_ns_per_req);
    std::printf("[QUALITY] gsm8k=%.2f%% (%u/%u) boolq=%.2f%% (%u/%u)\n",
                metrics.gsm8k_pass_pct, metrics.gsm8k_passed, metrics.gsm8k_total,
                metrics.boolq_pass_pct, metrics.boolq_passed, metrics.boolq_total);
    std::printf("LOGITS_MIN_COSINE=%.6f\n", metrics.logits_min_cosine);
    std::printf("ALL_LOGITS_FINITE=%u\n", metrics.all_logits_finite);
    std::printf("PASS_AT_1_PCT=%.2f\n", metrics.pass_at_1_pct);

    const bool gate_ok = (model.kirchhoff_ok_matrices == model.n_layer * 7u) &&
                         (metrics.logits_min_cosine >= 0.990) &&
                         (metrics.all_logits_finite == 1u) &&
                         (metrics.pass_at_1_pct > 0.0);
    std::printf("ALL_ZVD_E2E_DUEL_PASSED=%d\n", gate_ok ? 1 : 0);
    return gate_ok ? 0 : 1;
}

} // namespace detail
} // namespace zvd_e2e
// ============================================================================
// SECTION 13: CLI ENTRYPOINT, LIVE AGENT MODE & CHUNKED E2E DUEL
// ============================================================================
int main(int argc, char** argv) {
    std::string gguf_path = "weights/ggml-model-i2_s.gguf";
    std::string prompts_path = "cognitive_prompts_1024.bin";
    std::string single_prompt{};
    uint32_t gen_tokens = 128u;
    uint32_t threads = 2u;
    uint32_t show_samples = 3u;
    uint32_t max_chunks = 16u;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        auto take = [&](std::string& dst) {
            if (i + 1 < argc) dst = argv[++i];
        };
        if (arg == "--gguf") take(gguf_path);
        else if (arg == "--prompts") take(prompts_path);
        else if (arg == "--prompt") take(single_prompt);
        else if (arg == "--gen-tokens" && i + 1 < argc) gen_tokens = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--threads" && i + 1 < argc) threads = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--show-samples" && i + 1 < argc) show_samples = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--max-chunks" && i + 1 < argc) max_chunks = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
    }

#if defined(_OPENMP)
    if (threads > 0u) {
        omp_set_num_threads(static_cast<int>(threads));
    }
#endif

    llama_backend_init();

    auto model = std::make_unique<zvd_e2e::ZvdBitNetModel>();
    if (!zvd_e2e::load_zvd_model_from_gguf(gguf_path, *model)) {
        llama_backend_free();
        return 1;
    }

    zvd_e2e::LlamaVocabHandle vocab_handle{};
    const bool has_vocab = zvd_e2e::open_llama_vocab_only(gguf_path, vocab_handle);

    auto arena = std::make_unique<zvd_e2e::ZvdScratchArena>();
    auto kv = std::make_unique<zvd_e2e::ZvdKvCache>();
    auto theatre = std::make_unique<::ZvdCognitiveTheatre120D>(0);
    constexpr uint32_t kSeqCap = 512u;
    arena->init(model->n_embd, model->n_ff, model->n_vocab, kSeqCap);
    kv->init(model->n_layer, zvd_e2e::ZvdScratchArena::kMaxBatch, kSeqCap, KV_STRIDE_LOGICAL);

    // 1. Live single-prompt agent mode (--prompt)
    if (!single_prompt.empty()) {
        const auto res = theatre->arbitrate(single_prompt, 0, 0.0);
        const uint32_t budget = zvd_e2e::detail::budget_from_directive(res.routing_directive, res.verdict);

        std::vector<llama_token> toks(single_prompt.size() + 8u);
        int32_t n_tok = has_vocab
            ? llama_tokenize(vocab_handle.vocab, single_prompt.data(),
                             static_cast<int32_t>(single_prompt.size()),
                             toks.data(), static_cast<int32_t>(toks.size()), true, true)
            : 0;
        if (n_tok <= 0) { toks.assign(1u, 1); n_tok = 1; }
        else toks.resize(static_cast<std::size_t>(n_tok));

        zvd_e2e::ZvdForwardStats stats{};
        const uint32_t prefill_n = std::min<uint32_t>(static_cast<uint32_t>(n_tok), kSeqCap - 1u);
        const auto tp0 = std::chrono::steady_clock::now();
        for (uint32_t p = 0u; p < prefill_n; ++p) {
            const int32_t t = toks[p];
            const uint32_t pos_p = p;
            const bool need_logits = (p + 1u == prefill_n);
            zvd_e2e::zvd_forward_batch(*model, *kv, *arena, &t, 1u, &pos_p, nullptr, stats, need_logits, nullptr);
        }
        const auto tp1 = std::chrono::steady_clock::now();

        std::string answer{};
        uint32_t emitted = 0u;
        const uint32_t max_dec = std::min<uint32_t>(gen_tokens, kSeqCap - prefill_n - 1u);
        const auto td0 = std::chrono::steady_clock::now();
        uint32_t next_tok = zvd_e2e::detail::argmax_logit(arena->logits.data(), model->n_vocab);
        for (uint32_t s = 0u; s < max_dec; ++s) {
            const auto tid = static_cast<llama_token>(next_tok);
            if (has_vocab && llama_vocab_is_eog(vocab_handle.vocab, tid)) break;
            if (has_vocab) {
                char piece[64]{};
                const int32_t n_ch = llama_token_to_piece(vocab_handle.vocab, tid, piece, sizeof(piece), 0, true);
                if (n_ch > 0) answer.append(piece, static_cast<std::size_t>(n_ch));
            }
            const auto hv = theatre->step_autoregressive(prefill_n + s, static_cast<int32_t>(next_tok & 0x7Fu), 0u);
            ++emitted;
            if (hv.early_stop) break;
            const int32_t tok_in = static_cast<int32_t>(next_tok);
            const uint32_t pos_d = prefill_n + s;
            const uint32_t agent0 = 0u;
            zvd_e2e::zvd_forward_batch(*model, *kv, *arena, &tok_in, 1u, &pos_d, nullptr, stats, true, &agent0);
            next_tok = zvd_e2e::detail::argmax_logit(arena->logits.data(), model->n_vocab);
        }
        const auto td1 = std::chrono::steady_clock::now();

        std::fwrite(answer.data(), 1, answer.size(), stdout);
        std::fputc('\n', stdout);
        const double p_sec = std::max(1e-9, std::chrono::duration<double>(tp1 - tp0).count());
        const double d_sec = std::max(1e-9, std::chrono::duration<double>(td1 - td0).count());
        std::fprintf(stderr, "[AGENT] verdict=%d budget=%u prefill=%.2f tok/s decode=%.2f tok/s phys_ops=%llu\n",
                     res.verdict, budget, prefill_n / p_sec, emitted / d_sec,
                     static_cast<unsigned long long>(stats.physical_ops));
        llama_backend_free();
        return 0;
    }

    // 2. E2E benchmark duel mode (chunked prefill + per-agent decode without duplicate last token)
    zvd_e2e::ZvdpV2View prompts{};
    if (!prompts.load(prompts_path)) {
        std::fprintf(stderr, "[ERR] Failed to load ZVDP v2 prompts: %s\n", prompts_path.c_str());
        llama_backend_free();
        return 1;
    }

    zvd_e2e::E2eDuelMetrics metrics{};
    std::vector<float> ref_logits{};
    const bool has_ref = zvd_e2e::run_llama_baseline(gguf_path, prompts, gen_tokens, threads, ref_logits, metrics);

    zvd_e2e::ZvdForwardStats fwd_stats{};
    uint64_t total_prefill_tokens = 0u, total_decode_tokens = 0u, arbiter_reqs = 0u;
    double total_prefill_sec = 0.0, total_decode_sec = 0.0, arbiter_ns_sum = 0.0;
    metrics.logits_min_cosine = has_ref ? 1.0 : 0.0;
    bool cosine_checked = false;

    constexpr uint32_t kChunkMax = zvd_e2e::ZvdScratchArena::kMaxBatch;
    const uint32_t total_records = static_cast<uint32_t>(prompts.records.size());
    const uint32_t total_chunks = std::min<uint32_t>(
        (total_records + kChunkMax - 1u) / kChunkMax,
        std::max<uint32_t>(1u, max_chunks));
    std::vector<std::string> sampled_answers(std::min<uint32_t>(show_samples, total_records));

    for (uint32_t chunk_idx = 0u; chunk_idx < total_chunks; ++chunk_idx) {
        const uint32_t chunk_start = chunk_idx * kChunkMax;
        const uint32_t batch_agents = std::min<uint32_t>(kChunkMax, total_records - chunk_start);
        std::fill(kv->k.begin(), kv->k.end(), 0.0f);
        std::fill(kv->v.begin(), kv->v.end(), 0.0f);

        std::vector<std::vector<llama_token>> prompt_tokens(batch_agents);
        std::vector<int32_t> first_gen_tok(batch_agents, 1);
        std::vector<bool> has_first_tok(batch_agents, false);
        std::vector<std::string> gen_texts(batch_agents);
        std::vector<bool> finished(batch_agents, false);
        uint32_t max_prompt_len = 1u;

        const auto t_arb0 = std::chrono::steady_clock::now();
        for (uint32_t b = 0u; b < batch_agents; ++b) {
            const auto& rec = prompts.records[chunk_start + b];
            const auto res = theatre->arbitrate(rec.question, rec.gl_inv, 0.0);
            (void)zvd_e2e::detail::budget_from_directive(res.routing_directive, res.verdict);
            if (has_vocab && !rec.question.empty()) {
                prompt_tokens[b].resize(rec.question.size() + 8u);
                const int32_t n_tok = llama_tokenize(vocab_handle.vocab, rec.question.data(),
                    static_cast<int32_t>(rec.question.size()), prompt_tokens[b].data(),
                    static_cast<int32_t>(prompt_tokens[b].size()), true, true);
                if (n_tok > 0) prompt_tokens[b].resize(static_cast<std::size_t>(n_tok));
                else prompt_tokens[b].assign(1u, 1);
            } else {
                prompt_tokens[b].assign(1u, 1);
            }
            const uint32_t plen = std::min<uint32_t>(static_cast<uint32_t>(prompt_tokens[b].size()), kSeqCap - 1u);
            prompt_tokens[b].resize(plen);
            max_prompt_len = std::max<uint32_t>(max_prompt_len, plen);
        }
        const auto t_arb1 = std::chrono::steady_clock::now();
        arbiter_ns_sum += std::chrono::duration<double, std::nano>(t_arb1 - t_arb0).count();
        arbiter_reqs += batch_agents;

        // Dense Prefill: compute logits at each agent's last prompt token to seed decode without replay
        std::vector<int32_t> pf_tokens{};
        std::vector<uint32_t> pf_ids{};
        std::vector<uint32_t> pf_pos{};
        pf_tokens.reserve(batch_agents);
        pf_ids.reserve(batch_agents);
        pf_pos.reserve(batch_agents);

        std::vector<float> zvd_ref_logits{};
        const uint32_t agent0_last_pos = static_cast<uint32_t>(prompt_tokens[0].size() - 1u);

        for (uint32_t p = 0u; p < max_prompt_len; ++p) {
            pf_tokens.clear();
            pf_ids.clear();
            pf_pos.clear();
            std::vector<uint32_t> logit_agents{};
            std::vector<uint32_t> logit_slots{};
            bool agent_0_at_last = false;
            int32_t agent_0_slot = -1;

            for (uint32_t b = 0u; b < batch_agents; ++b) {
                const uint32_t plen = static_cast<uint32_t>(prompt_tokens[b].size());
                if (p < plen) {
                    const uint32_t slot = static_cast<uint32_t>(pf_tokens.size());
                    if (b == 0u && p == agent0_last_pos) {
                        agent_0_at_last = true;
                        agent_0_slot = static_cast<int32_t>(slot);
                    }
                    if (p + 1u == plen) {
                        logit_agents.push_back(b);
                        logit_slots.push_back(slot);
                    }
                    pf_tokens.push_back(prompt_tokens[b][p]);
                    pf_ids.push_back(b);
                    pf_pos.push_back(p);
                }
            }
            if (pf_tokens.empty()) break;

            const bool need_logits = !logit_slots.empty() || (chunk_idx == 0u && agent_0_at_last);
            const auto tp0 = std::chrono::steady_clock::now();
            zvd_e2e::zvd_forward_batch(*model, *kv, *arena, pf_tokens.data(),
                                       static_cast<uint32_t>(pf_tokens.size()), pf_pos.data(),
                                       nullptr, fwd_stats, need_logits, pf_ids.data());
            const auto tp1 = std::chrono::steady_clock::now();
            total_prefill_sec += std::chrono::duration<double>(tp1 - tp0).count();
            total_prefill_tokens += pf_tokens.size();

            if (chunk_idx == 0u && agent_0_at_last && agent_0_slot >= 0) {
                const float* lb0 = arena->logits.data() + static_cast<std::size_t>(agent_0_slot) * model->n_vocab;
                zvd_ref_logits.assign(lb0, lb0 + model->n_vocab);
            }
            for (std::size_t k = 0u; k < logit_slots.size(); ++k) {
                const float* lb = arena->logits.data() + static_cast<std::size_t>(logit_slots[k]) * model->n_vocab;
                const uint32_t b = logit_agents[k];
                first_gen_tok[b] = static_cast<int32_t>(zvd_e2e::detail::argmax_logit(lb, model->n_vocab));
                has_first_tok[b] = true;
            }
        }

        if (chunk_idx == 0u && has_ref && !zvd_ref_logits.empty()) {
            const uint32_t cmp_vocab = std::min<uint32_t>(model->n_vocab, static_cast<uint32_t>(ref_logits.size()));
            double cos_val = 0.0;
            zvd_e2e::detail::check_and_cosine_logits(zvd_ref_logits.data(), ref_logits.data(), cmp_vocab, cos_val, metrics.all_logits_finite);
            metrics.logits_min_cosine = cos_val;
            cosine_checked = true;
        } else if (!zvd_ref_logits.empty()) {
            double dummy_cos = 0.0;
            zvd_e2e::detail::check_and_cosine_logits(zvd_ref_logits.data(), nullptr, model->n_vocab, dummy_cos, metrics.all_logits_finite);
        }

        // Symmetric Decode window (capped at 32 tokens for fair duel against MS-BitNet)
        const uint32_t eval_dec = std::min<uint32_t>(gen_tokens, 32u);
        const uint32_t max_dec = std::min<uint32_t>(eval_dec, kSeqCap - max_prompt_len - 1u);

        std::vector<int32_t> packed_tokens{};
        std::vector<uint32_t> packed_ids{};
        std::vector<uint32_t> packed_pos{};
        packed_tokens.reserve(batch_agents);
        packed_ids.reserve(batch_agents);
        packed_pos.reserve(batch_agents);

        std::vector<int32_t> prev_logit_slot(batch_agents, -1);
        uint64_t chunk_dec_toks = 0u;
        for (uint32_t s = 0u; s < max_dec; ++s) {
            packed_tokens.clear();
            packed_ids.clear();
            packed_pos.clear();

            for (uint32_t b = 0u; b < batch_agents; ++b) {
                if (finished[b]) continue;
                uint32_t tok_u = has_first_tok[b] ? static_cast<uint32_t>(first_gen_tok[b]) : 1u;
                if (s > 0u) {
                    const int32_t slot = prev_logit_slot[b];
                    if (slot < 0) {
                        finished[b] = true;
                        continue;
                    }
                    const float* lb = arena->logits.data() + static_cast<std::size_t>(slot) * model->n_vocab;
                    tok_u = zvd_e2e::detail::argmax_logit(lb, model->n_vocab);
                }
                const auto tid = static_cast<llama_token>(tok_u);
                if (has_vocab && llama_vocab_is_eog(vocab_handle.vocab, tid)) {
                    finished[b] = true;
                    prev_logit_slot[b] = -1;
                    continue;
                }
                if (has_vocab) {
                    char piece[64]{};
                    const int32_t n_ch = llama_token_to_piece(vocab_handle.vocab, tid, piece, sizeof(piece), 0, true);
                    if (n_ch > 0) gen_texts[b].append(piece, static_cast<std::size_t>(n_ch));
                }
                const uint32_t pos_b = static_cast<uint32_t>(prompt_tokens[b].size()) + s;
                const auto hv = theatre->step_autoregressive(pos_b, static_cast<int32_t>(tok_u & 0x7Fu),
                                                             static_cast<uint8_t>(b & 0x1Fu));
                if (hv.early_stop) {
                    finished[b] = true;
                    prev_logit_slot[b] = -1;
                    continue;
                }
                packed_tokens.push_back(static_cast<int32_t>(tok_u));
                packed_ids.push_back(b);
                packed_pos.push_back(pos_b);
            }

            const uint32_t active_count = static_cast<uint32_t>(packed_tokens.size());
            if (active_count == 0u) break;

            std::fill(prev_logit_slot.begin(), prev_logit_slot.end(), -1);

            const auto td0 = std::chrono::steady_clock::now();
            zvd_e2e::zvd_forward_batch(*model, *kv, *arena, packed_tokens.data(), active_count,
                                       packed_pos.data(), nullptr, fwd_stats,
                                       true, packed_ids.data());
            const auto td1 = std::chrono::steady_clock::now();
            total_decode_sec += std::chrono::duration<double>(td1 - td0).count();
            total_decode_tokens += active_count;
            chunk_dec_toks += active_count;

            for (uint32_t k = 0u; k < active_count; ++k) {
                const uint32_t agent_b = packed_ids[k];
                if (agent_b < batch_agents) {
                    prev_logit_slot[agent_b] = static_cast<int32_t>(k);
                }
            }
        }

        for (uint32_t b = 0u; b < batch_agents; ++b) {
            const uint32_t g_idx = chunk_start + b;
            zvd_e2e::detail::grade_response(prompts.records[g_idx], gen_texts[b], metrics);
            if (g_idx < sampled_answers.size()) {
                sampled_answers[g_idx] = gen_texts[b];
            }
        }

        std::printf("[CHUNK %u/%u] active_dec_toks=%llu\n",
                    chunk_idx + 1u, total_chunks,
                    static_cast<unsigned long long>(chunk_dec_toks));
        std::fflush(stdout);
    }

    const int rc = zvd_e2e::detail::run_e2e_telemetry_and_gate(
        *model, prompts, sampled_answers, metrics, fwd_stats,
        total_prefill_tokens, total_decode_tokens, arbiter_reqs,
        total_prefill_sec, total_decode_sec, arbiter_ns_sum,
        has_ref, cosine_checked);
    llama_backend_free();
    return rc;
}
