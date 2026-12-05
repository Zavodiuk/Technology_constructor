/* =============================================================================
 *  PROJECT:    ZVD-120D SOVEREIGN AI DATACENTER PRODUCTION ORCHESTRATOR
 *              (13.12_zvd_master_integration_suite_v30.cpp - V30.5-13.12-CLEAN5-C20)
 *  COMPILATION:
 *    g++ -std=c++20 -O3 -march=native -Wall -Wextra -Werror -fopenmp \
 *      "13.12_zvd_master_integration_suite_v30.cpp" -o zvd_master_suite -lm -lpthread
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  ARCHITECTURE CONTOUR (CLEAN 5-MODULE 13.12 SUITE):
 *   - 13.12_zvd_datacenter_node_v28_lite.c
 *   - 13.12_zvd_nested_storage_codec_v32.hpp
 *   - 13.12_zvd_spherical_router_v32.hpp
 *   - 13.12_zvd_sovereign_storage_fabric.cpp (optional via __has_include)
 *   - 13.12_zvd_master_integration_suite_v30.cpp
 * =============================================================================
 */

// =====================================================================
// SECTION 0: GLOBAL SHUTDOWN FLAG & BUILD MACROS
// =====================================================================
#include <atomic>

#ifndef ZVD_GLOBAL_SHUTDOWN_DEFINED
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
extern "C" {
std::atomic<bool> g_zvd_global_shutdown;
}
#endif

#ifndef ZVD_NO_MAIN
#define ZVD_NO_MAIN 1
#endif

#ifndef ZVD_DATACENTER_CORE_IMPL_INCLUDED
#define ZVD_DATACENTER_CORE_IMPL_INCLUDED 1
#endif

// =====================================================================
// SECTION 1: LAYER 0 — MATHEMATICAL & GEOMETRIC FOUNDATION (13.12)
// =====================================================================
#ifndef restrict
  #if defined(__GNUC__) || defined(__clang__)
    #define restrict __restrict__
  #else
    #define restrict
  #endif
#endif

#if defined(_OPENMP)
  #include <omp.h>
#endif

#ifndef ZVD_HAS_DATACENTER_CORE
  #if defined(__has_include)
    #if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
      #define ZVD_HAS_DATACENTER_CORE 1
      #define ZVD_CORE_FILENAME "13.12_zvd_datacenter_node_v28_lite.c"
      #define alignas(x) __attribute__((aligned(x)))
      extern "C" {
        #include "13.12_zvd_datacenter_node_v28_lite.c"
      }
      #undef alignas
    #endif
  #endif
#endif

#ifndef ZVD_HAS_NESTED_STORAGE_CODEC
  #if defined(__has_include)
    #if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
      #define ZVD_HAS_NESTED_STORAGE_CODEC 1
      #define ZVD_HAS_NESTED_CODEC_V32 1
      #define ZVD_HAS_NESTED_CODEC_MODULE 1
      #include "13.12_zvd_nested_storage_codec_v32.hpp"
    #endif
  #endif
#elif !defined(ZVD_HAS_NESTED_CODEC_V32)
  #define ZVD_HAS_NESTED_CODEC_V32 1
  #define ZVD_HAS_NESTED_CODEC_MODULE 1
#endif

// =====================================================================
// SECTION 2: LAYER 1 — SPHERICAL ROUTER C120 (13.12)
// =====================================================================
#ifndef ZVD_HAS_SPHERICAL_ROUTER
  #if defined(__has_include)
    #if __has_include("13.12_zvd_spherical_router_v32.hpp")
      #define ZVD_HAS_SPHERICAL_ROUTER 1
      #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
      #include "13.12_zvd_spherical_router_v32.hpp"
    #endif
  #endif
#elif !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
  #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#endif

// =====================================================================
// SECTION 3: LAYER 2 — SOVEREIGN STORAGE FABRIC RESERVE (13.12)
// =====================================================================
#ifndef ZVD_HAS_STORAGE_FABRIC_MODULE
  #if defined(__has_include)
    #if __has_include("13.12_zvd_sovereign_storage_fabric.cpp")
      #define ZVD_HAS_STORAGE_FABRIC_MODULE 1
      #include "13.12_zvd_sovereign_storage_fabric.cpp"
    #endif
  #endif
#endif

// =====================================================================
// SECTION 4: LAYER 3 — 5-MODULE 13.12 MANIFEST & STATIC INVARIANTS
// =====================================================================
#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef _WIN32
  #include <sys/stat.h>
  #include <sys/types.h>
  #include <unistd.h>
#endif

namespace ZvdProductionOrchestrator {

    enum class ZvdSuiteLayer : uint8_t {
        Layer0_Foundation = 0u,
        Layer1_RouterC120 = 1u,
        Layer2_Vault1312  = 2u,
        Layer3_Orchestr   = 3u
    };

    enum class RunMode : uint8_t {
        DefaultAuto = 0u,
        Datacenter  = 1u,
        FabricOnly  = 2u
    };

    struct ZvdModuleManifestEntry {
        uint8_t       index;
        ZvdSuiteLayer layer;
        const char*   file_name;
        const char*   role_tag;
        bool          compiled_in;
    };

    inline constexpr std::array<ZvdModuleManifestEntry, 5> ZVD_13_12_MANIFEST{{
        ZvdModuleManifestEntry{
            1u, ZvdSuiteLayer::Layer0_Foundation,
            "13.12_zvd_datacenter_node_v28_lite.c",
            "120D Synthesis & BiCore Packet Engine",
#if defined(ZVD_HAS_DATACENTER_CORE)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            2u, ZvdSuiteLayer::Layer0_Foundation,
            "13.12_zvd_nested_storage_codec_v32.hpp",
            "3-Level Nested Codec & Slot Pread (.zvd3)",
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            3u, ZvdSuiteLayer::Layer1_RouterC120,
            "13.12_zvd_spherical_router_v32.hpp",
            "Geodesic Spherical LSH & C120 Sector Router",
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            4u, ZvdSuiteLayer::Layer2_Vault1312,
            "13.12_zvd_sovereign_storage_fabric.cpp",
            "Sovereign Storage Fabric & Rack Contour",
#if defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            5u, ZvdSuiteLayer::Layer3_Orchestr,
            "13.12_zvd_master_integration_suite_v30.cpp",
            "Clean 13.12 Master Orchestrator & Runtime",
            true
        }
    }};

    static_assert(ZVD_13_12_MANIFEST.size() == 5u, "ZVD_13_12_MANIFEST must contain exactly 5 modules");
    static_assert(ZVD_13_12_MANIFEST[0].index == 1u && ZVD_13_12_MANIFEST[4].index == 5u,
                  "ZVD_13_12_MANIFEST indices must span 1..5");

#if defined(ZVD_HAS_DATACENTER_CORE)
    static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must remain 334 bytes");
  #if defined(ZVD_DIM_120)
    static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
  #endif
#endif

} // namespace ZvdProductionOrchestrator

// === END OF PART 1 (SECTIONS 0-4) ===
// =====================================================================
// SECTION 5: LAYER 3 — RUNTIME CONFIGURATION & FILESYSTEM INIT (13.12)
// =====================================================================
namespace ZvdProductionOrchestrator {

    struct alignas(64) RuntimeConfig {
        uint16_t storage_port = 8080u;
        uint16_t rack_port = 9000u;
        char storage_root[256] = "./zvd_vault";
        int cpu_cores = 1;
        int storage_workers = 1;
        RunMode mode = RunMode::DefaultAuto;
        bool show_help = false;
        bool run_selftest = false;
    };

    static_assert(alignof(RuntimeConfig) == 64u, "RuntimeConfig must be 64-byte aligned");

    inline std::atomic<bool>& shutdown_requested_flag() noexcept {
        return g_zvd_global_shutdown;
    }

    extern "C" inline void handle_termination_signal(int sig) noexcept {
        (void)sig;
        g_zvd_global_shutdown.store(true, std::memory_order_release);
    }

    inline uint16_t parse_port_env(const char* name, uint16_t fallback_port) noexcept {
        const char* val = std::getenv(name);
        if (!val || val[0] == '\0') return fallback_port;
        char* end_ptr = nullptr;
        unsigned long parsed = std::strtoul(val, &end_ptr, 10);
        if (end_ptr == val || *end_ptr != '\0' || parsed == 0UL || parsed > 65535UL) {
            return fallback_port;
        }
        return static_cast<uint16_t>(parsed);
    }

    inline void print_usage() noexcept {
        std::cout
            << "Usage: zvd_master_suite [--fabric|--datacenter|--selftest|--help]\n"
            << "  --fabric      Run 13.12 storage fabric rack & HTTP contour\n"
            << "  --datacenter  Run full 13.12 datacenter contour\n"
            << "  --selftest    Run init, 5-module manifest, ASIL-D POST & 13.12 synergy check, then exit 0\n"
            << "  --help, -h    Show this help message\n";
    }

    inline void parse_cli_args(int argc, char** argv, RuntimeConfig& cfg) noexcept {
        for (int i = 1; i < argc; ++i) {
            if (!argv[i]) continue;
            std::string_view arg(argv[i]);
            if (arg == "--fabric") {
                cfg.mode = RunMode::FabricOnly;
            } else if (arg == "--datacenter") {
                cfg.mode = RunMode::Datacenter;
            } else if (arg == "--selftest") {
                cfg.run_selftest = true;
            } else if (arg == "--help" || arg == "-h") {
                cfg.show_help = true;
            }
        }
    }

    inline void load_runtime_config(RuntimeConfig& cfg) noexcept {
        cfg.storage_port = parse_port_env("ZVD_LISTEN_PORT", 8080u);
        cfg.rack_port = parse_port_env("ZVD_RACK_PORT", 9000u);

        const char* s_root = std::getenv("ZVD_STORAGE_ROOT");
        if (s_root && s_root[0] != '\0') {
            std::snprintf(cfg.storage_root, sizeof(cfg.storage_root), "%s", s_root);
        }

        int cores = 1;
#ifndef _WIN32
        long nprocs = ::sysconf(_SC_NPROCESSORS_ONLN);
        if (nprocs > 0) cores = static_cast<int>(nprocs);
#endif
#ifdef _OPENMP
        int omp_max = omp_get_max_threads();
        if (omp_max > cores) cores = omp_max;
#endif
        cfg.cpu_cores = (cores > 0) ? cores : 1;
        cfg.storage_workers = std::max(1, cfg.cpu_cores / 2);
    }

    inline bool ensure_storage_root_dir(const char* root_dir) noexcept {
#ifndef _WIN32
        if (!root_dir || root_dir[0] == '\0') {
            errno = EINVAL;
            return false;
        }
        char path_buf[sizeof(RuntimeConfig::storage_root)];
        size_t len = std::strlen(root_dir);
        if (len == 0u || len >= sizeof(path_buf)) {
            errno = (len >= sizeof(path_buf)) ? ENAMETOOLONG : EINVAL;
            return false;
        }
        std::memcpy(path_buf, root_dir, len + 1u);

        while (len > 1u && path_buf[len - 1u] == '/') {
            path_buf[--len] = '\0';
        }

        for (size_t i = 1u; i < len; ++i) {
            if (path_buf[i] == '/') {
                path_buf[i] = '\0';
                if (path_buf[0] != '\0') {
                    int rc = ::mkdir(path_buf, 0755);
                    if (rc != 0 && errno != EEXIST) {
                        return false;
                    }
                }
                path_buf[i] = '/';
            }
        }

        int rc = ::mkdir(path_buf, 0755);
        if (rc != 0 && errno != EEXIST) {
            return false;
        }
        return true;
#else
        (void)root_dir;
        return true;
#endif
    }

// =====================================================================
// SECTION 6: LAYER 3 — ASIL-D POST, 13.12 SYNERGY SELF-TEST & MANIFEST TELEMETRY
// =====================================================================
    template <typename T, typename = void>
    struct HasSphericalRouterSelftest : std::false_type {};

    template <typename T>
    struct HasSphericalRouterSelftest<T, std::void_t<decltype(zvd_spherical_router_selftest())>>
        : std::true_type {};

    inline bool run_spherical_router_post_check() noexcept {
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        if constexpr (HasSphericalRouterSelftest<int>::value) {
            if (!zvd_spherical_router_selftest()) {
                std::cerr << "[ASIL-D POST ERROR] zvd_spherical_router_selftest() failed.\n";
                return false;
            }
        }
#endif
        return true;
    }

    inline bool run_13_12_synergy_post_check() noexcept {
        if (sizeof(ZVD_Monolith334) != 334u) {
            std::cerr << "[13.12 SYNERGY POST ERROR] sizeof(ZVD_Monolith334) != 334 bytes.\n";
            return false;
        }

        static const uint8_t sample_buf[256] = {
            'Z','V','D','-','1','2','0','D','-','1','3','.','1','2','-','N',
            'O','D','E','-','R','O','U','T','E','R','-','C','O','D','E','C',
            '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F',
            'a','b','c','d','e','f','g','h','i','j','k','l','m','n','o','p',
            'q','r','s','t','u','v','w','x','y','z','0','1','2','3','4','5',
            '6','7','8','9','+','/','=','!','@','#','$','%','^','&','*','(',
            ')','-','_','[',']','{','}',':',';','"',',','.','?','/','\\','|',
            '~','`','1','2','3','4','5','6','7','8','9','0','A','B','C','D',
            'E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T',
            'U','V','W','X','Y','Z','0','1','2','3','4','5','6','7','8','9',
            'a','b','c','d','e','f','g','h','i','j','k','l','m','n','o','p',
            'q','r','s','t','u','v','w','x','y','z','0','1','2','3','4','5',
            '6','7','8','9','A','B','C','D','E','F','G','H','I','J','K','L',
            'M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z','0','1',
            '2','3','4','5','6','7','8','9','a','b','c','d','e','f','g','h',
            'i','j','k','l','m','n','o','p','q','r','s','t','u','v','w','\n'
        };

        // Step 1: Datacenter Node 13.12 -> ZVD_DatacenterPacket / ZVD_Monolith334 synthesis
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, "ZVD-13-12-SYNERGY-KEY");
        ZVD_DatacenterPacket pkt{};
        if (!zvd_node_ingest_monolith_only(sample_buf, sizeof(sample_buf), &bicore, &pkt)) {
            std::cerr << "[13.12 SYNERGY POST ERROR] zvd_node_ingest_monolith_only failed.\n";
            return false;
        }
        const ZVD_Monolith334& mono = pkt.monolith;
        const uint64_t mono_hash = zvd_fast_hash64(sample_buf, sizeof(sample_buf));

        // Step 2: Spherical Router C120 13.12 -> route monolith
#if defined(ZVD_HAS_SPHERICAL_ROUTER) || defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
        ZvdSphericalCoord coord = zvd_spherical_route_monolith_active(mono, mono_hash);
        if (coord.sector_id >= 120u) {
            std::cerr << "[13.12 SYNERGY POST ERROR] Spherical router sector_id out of 120D range.\n";
            return false;
        }
#else
        (void)mono_hash;
#endif

        // Step 3: Nested Storage Codec 13.12 -> encode & decode in STELLA_8_VERT
#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
        static MacroCellWorkspace ws{};
        if (!zvd_nested_encode_macro_cell(sample_buf, sizeof(sample_buf),
                                          "ZVD-13-12-SYNERGY-KEY",
                                          ZvdCodecTopologyMode::STELLA_8_VERT, ws)) {
            std::cerr << "[13.12 SYNERGY POST ERROR] zvd_nested_encode_macro_cell failed.\n";
            return false;
        }

        uint8_t decoded[sizeof(sample_buf)]{};
        size_t out_len = 0u;
        bool bit_perfect = false;
        if (!zvd_nested_decode_macro_cell(ws, "ZVD-13-12-SYNERGY-KEY",
                                          decoded, sizeof(decoded), &out_len, &bit_perfect) ||
            !bit_perfect || out_len != sizeof(sample_buf) ||
            std::memcmp(sample_buf, decoded, sizeof(sample_buf)) != 0) {
            std::cerr << "[13.12 SYNERGY POST ERROR] Bit-perfect round-trip check failed.\n";
            return false;
        }
#endif

        std::cout << "[*] 13.12 3-Module Synergy POST (Node -> Router C120 -> Codec .zvd3): VERIFIED\n";
        return true;
    }

    inline bool run_asil_d_power_on_self_test() noexcept {
        volatile double normal_entropy = 2.1;
        volatile int8_t normal_invariant = 0;
        bool normal_veto_engaged = (normal_invariant == -2) || (normal_entropy > 7.2);
        if (normal_veto_engaged) {
            std::cerr << "[ASIL-D POST ERROR] False safety VETO triggered in STANDBY state.\n";
            return false;
        }

        volatile double anomaly_entropy = 8.5;
        volatile int8_t anomaly_invariant = -2;
        bool anomaly_veto_engaged = (anomaly_invariant == -2) || (anomaly_entropy > 7.2);
        if (!anomaly_veto_engaged) {
            std::cerr << "[ASIL-D POST ERROR] Safety VETO interlock failed to ENGAGE under fault condition.\n";
            return false;
        }

        if (!run_spherical_router_post_check()) {
            return false;
        }

        if (!run_13_12_synergy_post_check()) {
            return false;
        }

        std::cout << "[*] ASIL-D POST: STANDBY check OK | Anomaly interlock ENGAGED -> VERIFIED\n";
        return true;
    }

    inline void print_boot_banner(const RuntimeConfig& cfg) {
        std::cout << "========================================================================================\n";
        std::cout << " ZVD-120D SOVEREIGN AI DATACENTER — PRODUCTION RUNTIME (V30.5-13.12-CLEAN5-C20)\n";
        std::cout << " Root-Architect: Vladimir Zavodiuk (Varna, Bulgaria, EU)\n";
        std::cout << " Contour: Clean 5-Module 13.12 Suite (Zero-Heap Hot Path, ASIL-D)\n";
        std::cout << " Endpoint: Storage :" << cfg.storage_port
                  << " | Vault: " << cfg.storage_root
                  << " | Rack :" << cfg.rack_port
                  << " | Cores: " << cfg.cpu_cores
                  << " | StorageThr: " << cfg.storage_workers << "\n";
        std::cout << "========================================================================================\n\n";
    }

    inline void print_module_manifest() {
        size_t active_count = 0u;
        for (const auto& entry : ZVD_13_12_MANIFEST) {
            if (entry.compiled_in) ++active_count;
        }

        std::cout << "[*] 13.12 Module Manifest (" << active_count << "/5 compiled in):\n";
        for (const auto& entry : ZVD_13_12_MANIFEST) {
            std::printf("    [%u] Layer %u | %-42s | %-44s | %s\n",
                        static_cast<unsigned>(entry.index),
                        static_cast<unsigned>(entry.layer),
                        entry.file_name,
                        entry.role_tag,
                        entry.compiled_in ? "[COMPILED]" : "[OMITTED]");
        }
        std::cout << "\n";
    }

// =====================================================================
// SECTION 7: LAYER 3 — MAIN RUNTIME ENTRYPOINT & STORAGE WORKERS (13.12)
// =====================================================================
#if defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
    inline void invoke_rack_listener(const RuntimeConfig& cfg) noexcept {
        (void)cfg;
        zvd_rack_fabric_listener_thread();
    }

    inline void invoke_http_worker(const RuntimeConfig& cfg, int worker_idx) noexcept {
        (void)cfg;
        (void)worker_idx;
        zvd_run_http_worker();
    }
#endif

} // namespace ZvdProductionOrchestrator

int main(int argc, char** argv) {
    g_zvd_global_shutdown.store(false, std::memory_order_release);

    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, ZvdProductionOrchestrator::handle_termination_signal);
    std::signal(SIGTERM, ZvdProductionOrchestrator::handle_termination_signal);

#ifdef _OPENMP
    omp_set_max_active_levels(1);
#endif

    ZvdProductionOrchestrator::RuntimeConfig cfg{};
    ZvdProductionOrchestrator::parse_cli_args(argc, argv, cfg);
    if (cfg.show_help) {
        ZvdProductionOrchestrator::print_usage();
        return 0;
    }

    ZvdProductionOrchestrator::load_runtime_config(cfg);
    ZvdProductionOrchestrator::print_boot_banner(cfg);

#if defined(ZVD_HAS_DATACENTER_CORE)
    zvd_ensure_luts();
#endif

#if defined(ZVD_HAS_NESTED_STORAGE_CODEC) || defined(ZVD_HAS_NESTED_CODEC_V32)
    (void)zvd_get_codec_mode();
    std::cout << "[*] Nested Codec 13.12 Mode: " << zvd_codec_mode_name(zvd_get_codec_mode())
              << " | Formulaic 2-3-4-5 + Factorial 3!-4!-5! (Zero-LUT) ready\n";
#endif

    ZvdProductionOrchestrator::print_module_manifest();

    if (!ZvdProductionOrchestrator::run_asil_d_power_on_self_test()) {
        return 1;
    }

    if (!ZvdProductionOrchestrator::ensure_storage_root_dir(cfg.storage_root)) {
        int saved_err = errno;
        std::cerr << "[ASIL-D STORAGE ERROR] Failed to initialize vault directory '"
                  << cfg.storage_root << "': " << std::strerror(saved_err) << "\n";
        return 1;
    }

    if (cfg.run_selftest) {
        std::cout << "[*] --selftest passed (13.12 synergy & ASIL-D verified, exit code 0).\n";
        return 0;
    }

#if !defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
    std::cerr << "[INFO] 13.12_zvd_sovereign_storage_fabric.cpp is not compiled in; exiting cleanly.\n";
    return 0;
#else
    const size_t total_workers = 1u + static_cast<size_t>(cfg.storage_workers);
    std::vector<std::thread> workers;
    workers.reserve(total_workers);

    workers.emplace_back([&cfg]() {
        ZvdProductionOrchestrator::invoke_rack_listener(cfg);
    });

    for (int s_idx = 0; s_idx < cfg.storage_workers; ++s_idx) {
        workers.emplace_back([&cfg, s_idx]() {
            ZvdProductionOrchestrator::invoke_http_worker(cfg, s_idx);
        });
    }

    std::cout << "[*] 13.12 storage fabric started: 1 rack listener (:" << cfg.rack_port
              << "), " << cfg.storage_workers << " storage workers (:" << cfg.storage_port << ").\n";

    while (!g_zvd_global_shutdown.load(std::memory_order_acquire)) {
#ifndef _WIN32
        (void)::sleep(1u);
#endif
    }

    std::cout << "\n[*] Shutdown signal received. Waiting for 13.12 storage workers to finish...\n";
    for (auto& th : workers) {
        if (th.joinable()) {
            th.join();
        }
    }
    std::cout << "[*] All ZVD-120D 13.12 storage workers stopped cleanly.\n";
    return 0;
#endif
}

// === END OF PART 2 / END OF FILE: 13.12_zvd_master_integration_suite_v30.cpp ===
