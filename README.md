# ZVD-120D: an overlay for existing AI and storage stacks

**ZVD is not a replacement for GPUs, S3/NVMe, zstd, or a new AI model.** It is a
deterministic software sidecar that can sit in front of an existing stack and
remove two specific costs:

1. **random-access reads** from compressed objects;
2. **GPU work spent on requests that never needed a GPU.**

The rest of this README is about where that helps, where it does not, and how
the numbers were produced. Benchmark sources and CI workflows are linked at the
bottom.

---

## 1. Positioning: baseline vs baseline + ZVD

The useful comparison is not “ZVD vs the entire AI industry”. It is:

| | Baseline | Baseline + ZVD overlay |
|---|---|---|
| Storage | existing object store + zstd | same store + `.zvd3` sidecar/index |
| Read path | decompress the whole object | read only the needed 704-byte slot |
| Ingress | every request reaches the GPU | ZVD vetoes obvious junk, fast-paths simple requests |
| Search | flat scan over all cells | 120-sector router + petal-5 search |

ZVD does not own the data, does not replace the object store, and does not
replace GPU math. It adds an index/slot layer and an ingress filter around what
already exists.

---

## 2. Storage overlay: what improves

Benchmark: sparse 1 MiB tensor, 1,000 random 704-byte reads, `zstd -3` as the
baseline. Source: [`benchmarks/synergy_bench.cpp`](./benchmarks/synergy_bench.cpp),
workflow [`13_synergy_random_access_benchmark.yml`](./.github/workflows/13_synergy_random_access_benchmark.yml).

| Metric | Baseline (zstd) | Baseline + ZVD | Note |
|---|---:|---:|---|
| Stored size | 299,498 B | 296,443 B | +1.1% denser on this tensor |
| Compression ratio | 3.50x | 3.54x | not a general-purpose win |
| 1,000 random reads | 811.40 ms | **30.01 ms** | **27.04x** faster |
| Bytes read for 1,000 reads | 1,000 MB | **687.50 KB** | 1,489x less bus traffic |
| Bit-perfect | yes | yes | exact restore |

What this means:

- The **compression ratio is essentially tied**. ZVD is slightly denser on this
  synthetic tensor, but slower to encode/decode. Do not position it as a zstd
  replacement.
- The real win is **random access**: zstd has to decompress the object; ZVD
  reads one slot. That is valuable for sparse tensors, feature stores, and
  random sampling of large objects.
- “1,489x less I/O” is full-blob read vs one slot, not a compression ratio.

---

## 3. Ingress overlay: where GPU time is saved

This part is a **deterministic cost model**, not a GPU benchmark. The 15 ms
per-request GPU cost is an input assumption. Source:
[`benchmarks/synergy_bench.cpp`](./benchmarks/synergy_bench.cpp).

| Metric | Baseline (no ZVD) | Baseline + ZVD |
|---|---:|---:|
| Requests | 1,000 | 1,000 |
| GPU time | 15,000 ms (model) | 7,545.72 ms (model) |
| Attacks blocked at ingress | 0 / 300 | **300 / 300** |
| False positives | — | 4 |
| Fast-path | 0 | 297 |
| Deep CoT | 1,000 | 399 |
| ZVD CPU overhead | — | 0.72 ms / 1,000 requests |

Modeled speedup: **1.99x**. This is arithmetic on the stated 15 ms cost, not a
measured H100/B200 run. It becomes a real result only when the same workload is
run with and without the overlay on the same GPU.

---

## 4. Router: what improves, and the trade-off

Benchmark: 600 structured cells × 4,096 B, flat vault vs C120 spherical vault.
Source: [`benchmarks/router_bench.cpp`](./benchmarks/router_bench.cpp),
workflow [`10_spherical_router_benchmark.yml`](./.github/workflows/10_spherical_router_benchmark.yml).

| Metric | Flat vault | C120 + petal-5 |
|---|---:|---:|
| Stored size | 228,608 B | 228,608 B |
| Ratio vs raw | 10.75x | 10.75x |
| Search p50 | 1,438.15 µs | **890.24 µs** |
| Search p95 | 1,532.05 µs | **951.60 µs** |
| Exact match | yes | yes |

Search speedup: **1.62x p50**.

The v2 projection fixes the original degeneracy: **118 / 120 sectors** are used
instead of 6 / 120, and route calculation is **1,013 ns vs 1,899 ns** (1.87x
faster). But v2 is not a free win for search: the original v1 collapsed cells
into six sectors, so its five-sector petal almost always contained the target.
v2 spreads cells over 118 sectors, so the petal hits less often. On the same
synthetic vault, v1 showed 1.71x search speedup and v2 shows 1.62x. Exact match
is unchanged. The next step is petal/probe tuning, not reverting the math.

---

## 5. Where ZVD wins

- **Random-access reads** from large compressed objects: sparse tensors,
  feature stores, model weights, telemetry archives.
- **Sidecar indexing**: keep the existing S3/NVMe store; add `.zvd3` slots for
  fast reads instead of replacing the store.
- **Ingress filtering**: stop obvious attacks and fast-path simple requests
  before they consume GPU time.
- **Air-gapped / visual transfer** for small payloads: the QR messenger is a
  standalone contour, not part of the datacenter core.

## 6. Where it does not win

- **General compression**: zstd wins on speed and is effectively tied on ratio;
  ZVD is not a drop-in zstd replacement.
- **Matrix multiplication / training**: GPUs are the right tool; ZVD does not
  replace them.
- **Full-object scans**: if every byte is read, the slot advantage disappears.
- **LLM inference**: there is no GPU kernel, no model integration, and no
  end-to-end token/s benchmark in this repository.
- **Post-quantum cryptography**: the QR messenger uses ChaCha20-Poly1305 and a
  visual channel. It is not ML-KEM/ML-DSA and should not be presented as PQC.

---

## 7. Architecture

The production core is the 9-module master suite
([`13.11_zvd_master_integration_suite_v30.cpp`](./13.11_zvd_master_integration_suite_v30.cpp)):

- Layer 0: [`13.11_zvd_datacenter_node_v28_lite.c`](./13.11_zvd_datacenter_node_v28_lite.c)
  (120D synthesis, Lukasiewicz fold, LUTs);
- Layer 0: [`13.11_zvd_nested_storage_codec_v32.hpp`](./13.11_zvd_nested_storage_codec_v32.hpp)
  (nested codec, slots, `.zvd3`);
- Layer 1: [`13.11_zvd_local_ai_proxy.cpp`](./13.11_zvd_local_ai_proxy.cpp)
  (ingress proxy, cartridge bus);
- Layer 2: [`13.11_zvd_ddos_aegis_v30.hpp`](./13.11_zvd_ddos_aegis_v30.hpp),
  [`13.11_zvd_cognitive_theatre.hpp`](./13.11_zvd_cognitive_theatre.hpp);
- Layer 3: [`13.11_zvd_sovereign_storage_fabric.cpp`](./13.11_zvd_sovereign_storage_fabric.cpp),
  [`13.11_zvd_industry_bridge_v33.hpp`](./13.11_zvd_industry_bridge_v33.hpp);
- Layer 3: [`13.11_zvd_spherical_router_v32.hpp`](./13.11_zvd_spherical_router_v32.hpp).

Standalone contours outside the 9-module core:

- [`13.11_ZVD_QR_Messenger_v34.hpp`](./13.11_ZVD_QR_Messenger_v34.hpp) — visual
  crypto / QR messenger (compile smoke on `main`; photo round-trip is a separate
  PR);
- client edge accelerators (Android, Apple Silicon, ChromeOS, Windows).

---

## 8. Reproduce

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DZVD_USE_OPENSSL=ON -DZVD_USE_ZSTD=ON -DZVD_BUILD_BENCHMARKS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure

./build/zvd_master_suite --audit
./build/zvd_synergy_bench
./build/zvd_router_bench
```

Notes:

- `ulimit -s 65536` and `OMP_STACKSIZE=64M` are required for the release
  benchmark / storage fabric on Linux: the HTTP and OpenMP paths use large
  stack frames.
- CTest currently covers 20 targets on `main`. ASan/UBSan pass; leak detection
  is disabled (`detect_leaks=0`), so this is **not** a “zero leaks” claim.

---

## 9. Benchmarks, workflows, and methodology

- [`BENCHMARKS_RU.md`](./BENCHMARKS_RU.md) — methodology, numbers, limits.
- [`MODERNIZATION_PLAN_RU.md`](./MODERNIZATION_PLAN_RU.md) — build/test roadmap.
- [`benchmarks/synergy_bench.cpp`](./benchmarks/synergy_bench.cpp) — zstd vs
  ZVD storage overlay.
- [`benchmarks/router_bench.cpp`](./benchmarks/router_bench.cpp) — flat vs C120
  vault.
- [`13_synergy_random_access_benchmark.yml`](./.github/workflows/13_synergy_random_access_benchmark.yml)
- [`10_spherical_router_benchmark.yml`](./.github/workflows/10_spherical_router_benchmark.yml)
- [`11_unit_tests.yml`](./.github/workflows/11_unit_tests.yml)
- [`12_sanitizers.yml`](./.github/workflows/12_sanitizers.yml)
- [`zvd_ci.yml`](./.github/workflows/zvd_ci.yml)

All numbers above are synthetic and runner-dependent. Re-run the workflows for
the current commit; the artifacts are the source of truth.

---

## 10. Status and licensing

This is a research prototype, not a production service. There is no SLA, no
real-corpus benchmark, and no end-to-end LLM integration.

Licensing is deferred by the author. The current documents are kept in
[`licenses/`](./licenses/) without a new license being selected or granted.
For commercial use, contact the copyright holder.
