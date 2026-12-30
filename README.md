# ZVD-120D (Contour 13.12)

**Zero-LUT Polar Zero Compute Engine & Kirchhoff Cognitive Theatre**

**Root-Architect:** Vladimir Zavodiuk (Varna, Bulgaria)  
**Toolchain:** `-std=c++20 -O3 -march=x86-64-v4 -mavx512vnni -fopenmp -Wall -Wextra -Werror -pedantic`

> **Status:** Active R&D. Our engineering team is actively expanding the core runtime and autonomous agent layer, so this README is intentionally kept concise and focused strictly on verified benchmarks.

---

## Core Architecture

1. **Tri-Mode Polar Zero & LGZ-4 Matrix Accelerator** ([`13.12_zvd_120_accelerator.hpp`](https://github.com))
   - **Single Polar Zero (`-0 / 0 / +0`):** 2.00 bits/weight orthogonal bitmasks (`4.00x` memory reduction vs INT8) with register-resident `3x8 = 24 ZMM` AVX-512 VNNI kernels and zero lookup tables (Zero-LUT).
   - **Double Polar Zero (`--0 / -0 / 0 / +0 / ++0`) & LGZ-4:** Multiplier-free bit-shift arithmetic with strict per-row Kirchhoff conservation checks (`kirchhoff=90/90 PASS`).
2. **120D Kirchhoff Cognitive Theatre** ([`13.12_zvd_cognitive_theatre_v33.hpp`](https://github.com))
   - Zero-alloc, Zero-DIV `C_120` icosahedral arbiter, lock-free 81-branch ($3^4$) Lomonosov routing tree, and hierarchical ternary Captain tournament (`120 -> 40 -> 14 -> 5 -> 2 -> 1`).

---

## Verified Benchmark: ZVD-120D vs Official MS-BitNet (`2C / 2T`)

Head-to-head evaluation on **90 BitNet b1.58 MLP matrices** and **1,024 real prompts (GSM8K + BoolQ)** on **AMD EPYC 9V45 (2 physical cores, AVX-512 VNNI)**:

| Metric | Official MS-BitNet | ZVD-120D Engine | Gain / Verification |
| :--- | :--- | :--- | :--- |
| **Weight Memory (90 matrices)** | `1518.75 MiB` | **`379.98 MiB`** | **`4.00x` compression** vs INT8 |
| **Numerical & Kirchhoff Audit** | Reference (`1.0000`) | **`cos = 0.9991`** | **`kirchhoff = 90/90 PASS`** |
| **Arbiter Latency** | — | **`1496.1 ns/req`** | `fast=60 / deep=54 / search=14` |
| **Physical GEMM (Core Kernel)** | `579.5 GOPS` | **`1177.6 GOPS`** | **`2.03x` pure kernel speedup** |
| **Effective Speed (with Theatre)** | `579.4 GOPS` | **`6506.2 GOPS`** | **`11.23x` total speedup** |
| **Throughput & Energy / Task** | `1.42 task/s` (`21313.4 mJ`) | **`15.96 task/s` (`1889.0 mJ`)** | **`-91.1%` energy per task** |

* **Benchmark Source:** [`13.12_zvd_cognitive_duel.cpp`](https://github.com)
* **CI Verification:** `ALL_ZVD_COGNITIVE_DUEL_PASSED=1` (`elapsed=120s, rc=0`)
* 
