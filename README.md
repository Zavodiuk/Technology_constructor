# ZVD-120D (Contour 13.12)

> **Zero-LUT Pentary Compute, Storage & Spherical Routing Architecture**

[![Standard](https://img.shields.io/badge/standard-C%2B%2B20%20%2F%20C17-0f766e?style=flat-square)](#build--run)
[![Invariant](https://img.shields.io/badge/LUT-ZERO--LUT-1d4ed8?style=flat-square)](#architectural-overview)
[![Accuracy](https://img.shields.io/badge/accuracy-BIT--PERFECT%20%2F%20EXACT-15803d?style=flat-square)](#benchmark-1-matrix-accelerator--core-stack)
[![Hot Path](https://img.shields.io/badge/allocations-ZERO--MALLOC-334155?style=flat-square)](#architectural-overview)

**Root-Architect:** Vladimir Zavodiuk (Varna, Bulgaria)  
**Toolchain Flags:** `-O3 -march=native -mtune=native -fopenmp -Wall -Wextra -Werror -pedantic`

---

## Architectural Overview

**ZVD-120D** is a unified mathematical and systems architecture built around the **Unified Author's Canon** — combining the **Zavodyuk 62–63–64 Resonance Triad**, **LGZ 2–3–4–5 Algebra**, **Kirchhoff's First Law zero-bias shift**, and **Factorial-Horner cascades**.

Instead of relying on lookup tables (LUTs) or external BLAS/compression libraries for its core math, the stack evaluates operations through analytical register arithmetic across four integrated modules:

| Module | Artifact | Role & Key Mechanisms |
| :--- | :--- | :--- |
| **Datacenter Core Node** | `13.12_zvd_datacenter_node_v28_lite.c` | Zero-LUT Q12 Bhaskara–Newton trigonometry & icosahedral standing waves, 4-bank Q16 Shannon entropy with fast bypass, `2!–5!` factorial-Horner 120D synthesis, Gödel–Lukasiewicz invariant reduction, Pythagorean `3–4–5` directive lock, dual `5×5×5` tetracube projection into 334-byte monoliths (`ZVD_Monolith334`, **3.00×** packing), Rashomon variance audit, 64-bit Moiré wave cipher with $\mathbb{Z}_{2^{64}}$ Newton inversion, and Huygens optical channel framing (`ZVDO` / `ZVDM`). |
| **Spherical Geodesic Router** | `13.12_zvd_spherical_router_v32.hpp` | Zero-LUT Q15 sphere $S^2$ coordinates (120 antipodal `CODE`/`DATA` sectors × 16 radial shells), $O(1)$ golden-angle Q28 neighborhood scan with Huygens phase interference, Fibonacci coprime neighbor graph (`+13`, `+23`, `+37`), `3–4–5` Euclidean norm approximation, Kirchhoff–Huygens nodal lock, antipodal quorum replication, and 5-petal LSH vector search. |
| **Nested Micro-Tetra Storage Codec** | `13.12_zvd_nested_storage_codec_v32.hpp` | 14-slot micro-tetrahedron geometry (4 vertices + 6 edges + 4 faces), division-free $B^3$ ball coordinates, pentary vertex derivation, adaptive LGZ `2–3–4–5` multi-base encoder/decoder, `62–63–64` SIMD stream analyzer, AVX-512/AVX2 4-plane byte deinterleaving, involutory $C_{120}$ double-icosahedron transform, Horner–Zavodyuk degree 2–5 key derivation, 8×-unrolled `Wave64` ARX cipher, and lock-free single-slot `pread` + monolith resonance search. |
| **Universal Quadrant Matrix Accelerator** | `13.12_zvd_120_accelerator.hpp` | Analytical 4-in-1 2-bit quadrant packing (`LGZ-4`), `Vacuum-62` zero-block skipping, branchless 64-bit mask trimming, 4×-unrolled ZMM register accumulators, L1d `16×16` transpose with `xor 0x80` Kirchhoff bias compensation, and AVX-512 `maddubs_epi16` single-vector GEMV. |

---

## Benchmark 1: Matrix Accelerator & Core Stack

Verified against an independent `int64_t` reference (**EXACT**) on 60% zeros / 40% pentary weights `{-2, -1, +1, +2}` (and an 80% sparse profile) across 4 vCPU cloud runners:

| Workload / Module | Hardware Platform | Packing Ratio | Throughput (1T / 4T) | Status |
| :--- | :--- | :---: | :--- | :---: |
| **GEMM `[256x960]`** (60% sparse) | AMD EPYC 9V74 (AVX-512, 4 vCPU) | `4.19x` vs INT8 | **Eff:** `197.05 / 400.26 GOPS`<br>**Exec:** `78.87 / 160.10 GOPS` | `EXACT` |
| **GEMM `[1024x4096]`** (60% sparse) | AMD EPYC 9V74 (AVX-512, 4 vCPU) | `4.38x` vs INT8 | **Eff:** `171.64 / 379.84 GOPS`<br>**Exec:** `68.66 / 151.94 GOPS` | `EXACT` |
| **GEMM `[1024x4096]`** (AVX2 fallback) | AMD EPYC 7763 (Zen 3 AVX2, 4 vCPU) | `4.38x` vs INT8 | **Eff:** `102.50 / 214.05 GOPS`<br>**Exec:** `41.00 / 85.62 GOPS` | `EXACT` |
| **GEMM `[256x960]`** (80% sparse) | AMD EPYC 9V74 (AVX-512, 4 vCPU) | `5.32x` vs INT8 | **Eff:** `360.37 / 725.67 GOPS`<br>**Exec:** `72.07 / 145.13 GOPS` | `EXACT` |
| **GEMM `[1024x4096 B=1]`** (LLM Decode) | Intel Xeon 6975P-C / EPYC 9V74 | `4.38x–5.61x` | **Eff:** `3.54–4.94 GOPS` (1T) | `EXACT` |
| **Datacenter CoreNode & Router120** | AMD EPYC 9V74 (4 vCPU) | `3.00x` | **CoreNode:** `347 MiB/s`<br>**Router120:** `2,128 MiB/s` | `BIT-PERFECT` |

---

## Benchmark 2: Real Media Compression & 128 MiB RAM Bus

Head-to-head comparison against standard datacenter libraries (`zlib`, `ZSTD`, Google Highway, `oneDNN`, `OpenBLAS`) on real files and a 128 MiB memory bus (**VERIFIED**):

| Benchmark Stage | Kernel / Library | AMD EPYC 9V74 (1T / 4T) | Intel Xeon 8370C (1T / 4T) | Compression / Bus Ratio |
| :--- | :--- | :---: | :---: | :---: |
| **128 MiB RAM Bus Reduction** | **ZVD B5RegVec** (AVX-512 ZERO-LUT) | `34.34 / 74.58 GOPS` | `26.19 / 72.00 GOPS` | `3.00x` (VERIFIED) |
| **128 MiB RAM Bus Reduction** | **ZVD B5Arith** (AVX-512 ZERO-LUT) | `34.36 / 74.19 GOPS` | `26.05 / 71.83 GOPS` | `3.00x` (VERIFIED) |
| **128 MiB RAM Bus Reduction** | Google Highway (SIMD Baseline) | `15.42 / 39.75 GOPS` | `10.12 / 23.55 GOPS` | `1.00x` (VERIFIED) |
| **128 MiB RAM Bus Reduction** | Dense INT8 (AVX-512 Baseline) | `15.38 / 37.94 GOPS` | `10.85 / 27.24 GOPS` | `1.00x` (VERIFIED) |
| **128 MiB RAM Bus Reduction** | Intel oneDNN (`gemm_s8s8s32`) | `14.90 / 37.22 GOPS` | `10.44 / 25.56 GOPS` | `1.00x` (VERIFIED) |
| **128 MiB RAM Bus Reduction** | OpenBLAS (`cblas_sdot` FP32) | `6.21 / 10.91 GOPS` | `1.97 / 4.24 GOPS` | `0.25x` (VERIFIED) |
| **Real Uncompressed `VIDEO_YUV` (63.3 MiB)** | **ZVDM Optic Stream + 1D-Delta + Crypt** | `446 / 826 MiB/s` (`31.2 GOPS`) | `312 / 623 MiB/s` | `5.61x` (`memcmp == 0`) |
| **Real Uncompressed `VIDEO_YUV` (63.3 MiB)** | ZIP-1 (`zlib` unencrypted baseline) | `295 / 880 MiB/s` | `248 / 690 MiB/s` | `4.70x` (`memcmp == 0`) |

---
## Benchmarks & CI Workflows

1. **Matrix Accelerator & Core Stack (Honest 1T / nT):**
   * Benchmark Source: [`13.12_zvd_120_honest_bench.cpp`](13.12_zvd_120_honest_bench.cpp)
   * GitHub Actions Workflow: [` [`](https://github.com/Zavodiuk/Technology_constructor/blob/main/.github/workflows/zvd_120_honest_bench.yml)](.github/workflows/< [>](https://github.com/Zavodiuk/Technology_constructor/blob/main/.github/workflows/zvd_120_honest_bench.yml).yml)

2. **Real Media Compression & 128 MiB RAM Bus:**
   * Benchmark Source: [`13.12_zvd_media_qr_bench.cpp`](13.12_zvd_media_qr_bench.cpp)
   * GitHub Actions Workflow: [`.github/workflows/zvd_media_qr_bench.yml`](.github/workflows/zvd_media_qr_bench.yml)
   * 
    
