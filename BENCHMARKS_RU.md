# ZVD-120D: comparative benchmarks

Date: 2026-12-03. Everything below was run from the fork
`mikech76/Technology_constructor` on GitHub Actions (ubuntu-latest) or in the
local `gcc:13` container. Fixed seed, bit-perfect checks included.

## Build and tests

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DZVD_USE_OPENSSL=ON -DZVD_USE_ZSTD=ON -DZVD_BUILD_BENCHMARKS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Current result: **20/20 tests pass** (also run by `11_unit_tests.yml`):

- `zvd_smoke` — monolith size, nested codec, router, storage;
- `zvd_smoke_bigstack` — same with a 64 MiB stack;
- `zvd_router_v2` — old vs new projection;
- 15 `module_*` tests — Android, Apple, ChromeOS, Windows, litho,
  polymer, FADEC, turbine, EV, ICE, optic, radio, modem, drone, quant;
- `zvd_router_bench` — flat vs spherical vault;
- `zvd_synergy_bench` — zstd vs ZVD, ratio + random access.

ASan + UBSan build (tests only): **3/3 pass** — `zvd_smoke`,
`zvd_smoke_bigstack`, `zvd_router_v2`. Leak detection is off; the focus is
memory errors and undefined behaviour in the codec/router paths.

## 1. Router projection: before / after

The original `zvd_spherical_route_monolith` used three parity expressions with
the same period, so `x == y == z` for every monolith. The route collapsed to a
few sectors. V2 uses three independent integer sign tables (500 entries each),
precomputed at compile time.

| metric | v1 (before) | v2 (after) |
|---|---:|---:|
| unique sectors on 1000 random monoliths | **6 / 120** | **118 / 120** |
| route time, ns/op (GitHub ubuntu-latest) | 1965.27 | **1262.92** |
| relative time | 1.00x | **0.64x** (36% faster) |
| route time, ns/op (local gcc:13 Docker) | 2560.51 | 1870.75 |
| local relative time | 1.00x | 0.73x (27% faster) |

V2 is both better distributed and faster, because the modulo work moved out of
the 500-step loop into `constexpr` tables. The original function is kept for
A/B comparison; V2 is the one to use.

### V2 is now the default, and search pays for it

`zvd_spherical_put_cell` / `zvd_spherical_search_by_vector` use
`zvd_spherical_route_monolith_active`, which defaults to V2. On the local
600-cell synthetic vault:

| path | V1 active | V2 active |
|---|---:|---:|
| flat search p50 | 1789.33 us | 1785.53 us |
| spherical search p50 | 1087.13 us | 1144.74 us |
| speedup | 1.65x | 1.56x |
| exact match | YES | YES |

GitHub runner, V2 active: flat **1201.29 us**, spherical **751.74 us**, **1.60x** p50, exact match YES. V1 active on the same runner was 1.71x. The difference is the petal hit rate, not the route math.

This is expected and worth writing down: V1 collapsed all cells into six
sectors, so the five-sector petal almost always contained the target. That made
the synthetic search look better than the routing actually was. V2 spreads the
cells over 118 sectors; the target is now less likely to be in the petal, so
the fallback path runs more often. Exact match still holds.

The next engineering step is not to revert the math, but to tune the petal
selection / add a second probe and measure hit rate. Reverting to V1 would make
the benchmark prettier and the router wrong.

Build the old behavior explicitly with:

```bash
cmake -S . -B build-v1 -DZVD_ROUTER_USE_V2=OFF
```

Reproduce:

```bash
./build/zvd_router_v2_test
```

## 2. Compression: zstd vs ZVD

GitHub Actions run `09`, sparse 1 MiB tensor (75% zeros, 20% quantized `-2..2`,
5% outliers):

| codec | stored bytes | ratio | encode p50 | decode p50 | bit-perfect |
|---|---:|---:|---:|---:|---|
| zstd -3 | 299,498 | 3.50x | 4.89 ms | 1.32 ms | YES |
| ZVD payload | 292,731 | **3.58x** | 10.42 ms | 7.78 ms | YES |
| ZVD `.zvd3` file | 296,443 | **3.54x** | 13.88 ms (put) | 8.02 ms (full file) | YES |

What this means:

- ZVD stores slightly less than zstd on this tensor (3.54x vs 3.50x), but is
  ~2.1x slower to encode and ~5.9x slower to decode.
- The 21.92x number from the master-suite benchmark is a **different synthetic
  tensor**. It is real for that tensor, not a universal compression ratio.
- The original `09` workflow measured `zstd` by spawning a process with
  `std::system` for every read. That measured process startup, not the codec.
  The fixed benchmark uses `libzstd` in-process.

## 3. Random access: zstd full decode vs ZVD slot pread

Same 1 MiB object, 1000 random 704-byte slot reads:

| path | 1000 reads | p50 | p95 | bytes/query |
|---|---:|---:|---:|---:|
| zstd full-object decode | 1327.70 ms | — | — | 1,048,576 |
| ZVD `.zvd3` pread | **41.52 ms** | 0.04 ms | 0.06 ms | 704 |

Random-access speedup: **31.98x**. This is the real advantage: zstd has no
random access and must decompress the whole object; ZVD reads one slot.

## 4. Spherical router: flat vs 120-sector vault

GitHub Actions run `10`, 600 cells × 4096 B:

| metric | flat vault | spherical petal-5 |
|---|---:|---:|
| stored bytes | 228,608 | 228,608 |
| ratio vs raw | 10.75x | 10.75x |
| search p50 | 1095.95 us | **642.70 us** |
| search p95 | 1114.96 us | **661.24 us** |
| exact match | YES | YES |

Measured speedup: **1.71x p50**. The old workflow called this “C60 / petal-4”;
the code actually uses 120 sectors and a 5-sector petal, so the names were
corrected.

## 5. Master suite audit and core benchmark

GitHub Actions run `01`:

- 10-module manifest: **10/10 compiled**;
- 1-thread core: **0.43 GB/s**, 2.27 GOPS, 9557.8 ns/pkt, fold 12.26x;
- nested codec on the master-suite tensor: **21.92x** (1,048,576 → 47,830 B),
  encode **146.1 MB/s**, decode **505.6 MB/s**, bit-perfect YES;
- DDoS Aegis: 2.38 Mrps, 419.6 ns/req;
- Theatre: 0.88 Mdec/s, 1131.5 ns/decision;
- CI verdict: all checks bit-perfect PASS.

## 6. What changed in the tests

| before | after |
|---|---|
| `09` measured zstd via `std::system`, no ratio printed | in-process `libzstd`, ratio + encode/decode + bit-perfect |
| `09` used `q % 140` as a micro-slot index | reads real active slots from the `.zvd3` directory |
| `09` gated on `io_reduction > 100` (trivial) | gates on bit-perfect, ratio, and measured access speed |
| `10` was named C60/petal-4 | C120/petal-5, ratio + p50/p95 + exact match |
| `10` failed CI on `speedup > 1.0` | exact match is the gate; speed is reported, not flaky |
| `02` duplicated a broken older benchmark | removed |
| release benchmark crashed | `ulimit -s 65536` + `OMP_STACKSIZE=64M`, documented |

## 7. Limits

- The tensors are synthetic. Real PDF/JSON/weights will give different ratios.
- The AI block in `09` is a deterministic cost model, not a GPU benchmark.
  It is labelled as such in the output.
- The 21.92x nested-codec number is one specific tensor; it is not a promise.
- Numbers depend on the runner. Compare ratios and relative speed, not absolute
  nanoseconds across machines.
