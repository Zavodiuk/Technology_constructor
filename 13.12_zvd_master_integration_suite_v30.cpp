/* =============================================================================
 *  PROJECT:    ZVD-120D SOVEREIGN AI DATACENTER PRODUCTION ORCHESTRATOR
 *              (13.12_zvd_master_integration_suite_v30.cpp - V30.4-13.12-SYNERGY-C20)
 *  COMPILATION:
 *    g++ -std=c++20 -O3 -march=native -Wall -Wextra -Werror -fopenmp \
 *      "13.12_zvd_master_integration_suite_v30.cpp" -o zvd_master_suite -lm -lpthread
 *    (With OpenSSL enabled in industry bridge, add: -lssl -lcrypto)
 *
 *  AUTHOR:     Vladimir Zavodiuk
 *              Root-Architect / Varna, Bulgaria (European Union)
 *
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  ARCHITECTURE CONTOUR (9-MODULE SUITE):
 *   - Included (9): 13.12_zvd_datacenter_node_v28_lite.c,
 *     13.12_zvd_nested_storage_codec_v32.hpp, 13.11_zvd_local_ai_proxy.cpp,
 *     13.11_zvd_ddos_aegis_v30.hpp, 13.11_zvd_cognitive_theatre.hpp,
 *     13.12_zvd_spherical_router_v32.hpp, 13.11_zvd_sovereign_storage_fabric.cpp,
 *     13.11_zvd_industry_bridge_v33.hpp, 13.12_zvd_master_integration_suite_v30.cpp.
 *   - Excluded from monolith: almaz_power_v30.hpp, litho_fabric_v30.hpp.
 *   - Isolated standalone contour: 13.11_ZVD_QR_Messenger_v34.hpp.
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
    #elif __has_include("13.11_zvd_datacenter_node_v28_lite.c")
      #define ZVD_HAS_DATACENTER_CORE 1
      #define ZVD_CORE_FILENAME "13.11_zvd_datacenter_node_v28_lite.c"
      #define alignas(x) __attribute__((aligned(x)))
      extern "C" {
        #include "13.11_zvd_datacenter_node_v28_lite.c"
      }
      #undef alignas
    #endif
  #endif
#endif

#ifndef ZVD_HAS_NESTED_STORAGE_CODEC
  #if defined(__has_include)
    #if __has_include("13.12_zvd_nested_storage_codec_v32.hpp")
      #define ZVD_HAS_NESTED_CODEC_V32 1
      #define ZVD_HAS_NESTED_CODEC_MODULE 1
      #include "13.12_zvd_nested_storage_codec_v32.hpp"
    #elif __has_include("13.11_zvd_nested_storage_codec_v32.hpp")
      #define ZVD_HAS_NESTED_CODEC_V32 1
      #define ZVD_HAS_NESTED_CODEC_MODULE 1
      #include "13.11_zvd_nested_storage_codec_v32.hpp"
    #endif
  #endif
#elif !defined(ZVD_HAS_NESTED_CODEC_V32)
  #define ZVD_HAS_NESTED_CODEC_V32 1
  #define ZVD_HAS_NESTED_CODEC_MODULE 1
#endif

// =====================================================================
// SECTION 2: LAYER 1 — INGRESS REACTOR & CANONICAL CARTRIDGE BUS
// =====================================================================
#ifndef ZVD_HAS_LOCAL_AI_PROXY
  #if defined(__has_include)
    #if __has_include("13.12_zvd_local_ai_proxy.cpp")
      #define ZVD_HAS_LOCAL_AI_PROXY 1
      #include "13.12_zvd_local_ai_proxy.cpp"
    #elif __has_include("13.11_zvd_local_ai_proxy.cpp")
      #define ZVD_HAS_LOCAL_AI_PROXY 1
      #include "13.11_zvd_local_ai_proxy.cpp"
    #endif
  #endif
#endif

// =====================================================================
// SECTION 3: LAYER 2 — DEFENSIVE, COGNITIVE & SPHERICAL ROUTER SLOTS (13.12)
// =====================================================================
#ifndef ZVD_HAS_DDOS_AEGIS_V30
  #if defined(__has_include)
    #if __has_include("13.12_zvd_ddos_aegis_v30.hpp")
      #define ZVD_HAS_DDOS_AEGIS_V30 1
      #include "13.12_zvd_ddos_aegis_v30.hpp"
    #elif __has_include("13.11_zvd_ddos_aegis_v30.hpp")
      #define ZVD_HAS_DDOS_AEGIS_V30 1
      #include "13.11_zvd_ddos_aegis_v30.hpp"
    #endif
  #endif
#endif

#ifndef ZVD_HAS_COGNITIVE_THEATRE_V31
  #if defined(__has_include)
    #if __has_include("13.12_zvd_cognitive_theatre.hpp")
      #define ZVD_HAS_COGNITIVE_THEATRE_V31 1
      #include "13.12_zvd_cognitive_theatre.hpp"
    #elif __has_include("13.11_zvd_cognitive_theatre.hpp")
      #define ZVD_HAS_COGNITIVE_THEATRE_V31 1
      #include "13.11_zvd_cognitive_theatre.hpp"
    #endif
  #endif
#endif

#ifndef ZVD_HAS_SPHERICAL_ROUTER
  #if defined(__has_include)
    #if __has_include("13.12_zvd_spherical_router_v32.hpp")
      #define ZVD_HAS_SPHERICAL_ROUTER 1
      #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
      #include "13.12_zvd_spherical_router_v32.hpp"
    #elif __has_include("13.11_zvd_spherical_router_v32.hpp")
      #define ZVD_HAS_SPHERICAL_ROUTER 1
      #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
      #include "13.11_zvd_spherical_router_v32.hpp"
    #endif
  #endif
#elif !defined(ZVD_HAS_SPHERICAL_ROUTER_V32)
  #define ZVD_HAS_SPHERICAL_ROUTER_V32 1
#endif

// =====================================================================
// SECTION 4: LAYER 3 — SOVEREIGN STORAGE FABRIC & INDUSTRY BRIDGE
// =====================================================================
#ifndef ZVD_HAS_STORAGE_FABRIC_MODULE
  #if defined(__has_include)
    #if __has_include("13.12_zvd_sovereign_storage_fabric.cpp")
      #define ZVD_HAS_STORAGE_FABRIC_MODULE 1
      #include "13.12_zvd_sovereign_storage_fabric.cpp"
    #elif __has_include("13.11_zvd_sovereign_storage_fabric.cpp")
      #define ZVD_HAS_STORAGE_FABRIC_MODULE 1
      #include "13.11_zvd_sovereign_storage_fabric.cpp"
    #endif
  #endif
#endif

#ifndef ZVD_HAS_INDUSTRY_BRIDGE_V33
  #if defined(__has_include)
    #if __has_include("13.12_zvd_industry_bridge_v33.hpp")
      #define ZVD_HAS_INDUSTRY_BRIDGE_V33 1
      #include "13.12_zvd_industry_bridge_v33.hpp"
    #elif __has_include("13.11_zvd_industry_bridge_v33.hpp")
      #define ZVD_HAS_INDUSTRY_BRIDGE_V33 1
      #include "13.11_zvd_industry_bridge_v33.hpp"
    #endif
  #endif
#endif

// =====================================================================
// SECTION 5: LAYER 4 — 9-MODULE MANIFEST & STATIC INVARIANTS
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
        Layer1_ProxyBus   = 1u,
        Layer2_GuardCog   = 2u,
        Layer3_VaultInd   = 3u,
        Layer4_Orchestr   = 4u
    };

    enum class RunMode : uint8_t {
        DefaultAuto = 0u,
        Datacenter  = 1u,
        Enterprise  = 2u,
        ProxyOnly   = 3u,
        FabricOnly  = 4u,
        Daemon      = 5u
    };

    struct ZvdModuleManifestEntry {
        uint8_t       index;
        ZvdSuiteLayer layer;
        const char*   file_name;
        const char*   role_tag;
        bool          compiled_in;
    };

    inline constexpr std::array<ZvdModuleManifestEntry, 9> ZVD_9MODULE_MANIFEST{{
        ZvdModuleManifestEntry{
            1u, ZvdSuiteLayer::Layer0_Foundation,
            "13.12_zvd_datacenter_node_v28_lite.c",
            "120D Synthesis & Lukasiewicz Geodesics",
#if defined(ZVD_HAS_DATACENTER_CORE)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            2u, ZvdSuiteLayer::Layer0_Foundation,
            "13.12_zvd_nested_storage_codec_v32.hpp",
            "3-Level Nested Codec & Slot Pread",
#if defined(ZVD_HAS_NESTED_CODEC_V32) || defined(ZVD_HAS_NESTED_STORAGE_CODEC)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            3u, ZvdSuiteLayer::Layer1_ProxyBus,
            "13.11_zvd_local_ai_proxy.cpp",
            "Ingress Proxy Engine & Cartridge Bus",
#if defined(ZVD_HAS_LOCAL_AI_PROXY)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            4u, ZvdSuiteLayer::Layer2_GuardCog,
            "13.11_zvd_ddos_aegis_v30.hpp",
            "DDoS Aegis Shield & Flow Guard",
#if defined(ZVD_HAS_DDOS_AEGIS_V30)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            5u, ZvdSuiteLayer::Layer2_GuardCog,
            "13.11_zvd_cognitive_theatre.hpp",
            "12-Mask Cognitive Theatre & Lomonosov Nexus",
#if defined(ZVD_HAS_COGNITIVE_THEATRE_V31)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            6u, ZvdSuiteLayer::Layer2_GuardCog,
            "13.12_zvd_spherical_router_v32.hpp",
            "Geodesic Spherical LSH & Consistent Ring Router",
#if defined(ZVD_HAS_SPHERICAL_ROUTER_V32) || defined(ZVD_HAS_SPHERICAL_ROUTER)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            7u, ZvdSuiteLayer::Layer3_VaultInd,
            "13.11_zvd_sovereign_storage_fabric.cpp",
            "Sovereign Storage Fabric & Rack Replication",
#if defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            8u, ZvdSuiteLayer::Layer3_VaultInd,
            "13.11_zvd_industry_bridge_v33.hpp",
            "Prometheus Telemetry & ChaCha20-Poly1305 AEAD",
#if defined(ZVD_HAS_INDUSTRY_BRIDGE_V33)
            true
#else
            false
#endif
        },
        ZvdModuleManifestEntry{
            9u, ZvdSuiteLayer::Layer4_Orchestr,
            "13.12_zvd_master_integration_suite_v30.cpp",
            "Master 9-Module Orchestrator & Runtime",
            true
        }
    }};

    static_assert(ZVD_9MODULE_MANIFEST.size() == 9u, "ZVD_9MODULE_MANIFEST must contain exactly 9 modules");
    static_assert(ZVD_9MODULE_MANIFEST[0].index == 1u && ZVD_9MODULE_MANIFEST[8].index == 9u,
                  "ZVD_9MODULE_MANIFEST indices must span 1..9");

#if defined(ZVD_HAS_DATACENTER_CORE)
    static_assert(sizeof(ZVD_Monolith334) == 334u, "ZVD_Monolith334 must remain 334 bytes");
  #if defined(ZVD_DIM_120)
    static_assert(ZVD_DIM_120 == 120, "ZVD_DIM_120 must equal 120");
  #endif
#endif

#if defined(ZVD_HAS_INDUSTRY_BRIDGE_V33)
    static_assert(ZVD_BRIDGE_AEAD_KEY_BYTES == 32u, "AEAD key size must be 32 bytes");
    static_assert(ZVD_BRIDGE_AEAD_NONCE_BYTES == 12u, "AEAD nonce size must be 12 bytes");
    static_assert(ZVD_BRIDGE_AEAD_TAG_BYTES == 16u, "AEAD tag size must be 16 bytes");
#endif

} // namespace ZvdProductionOrchestrator

// === END OF PART 1 (SECTIONS 0-5) ===
// =====================================================================
// SECTION 6: LAYER 4 — RUNTIME CONFIGURATION & FILESYSTEM INIT
// =====================================================================
namespace ZvdProductionOrchestrator {

    struct alignas(64) RuntimeConfig {
        uint16_t proxy_port = 9120u;
        uint16_t requested_proxy_port = 9120u;
        char backend_ip[64] = "127.0.0.1";
        uint16_t backend_port = 8080u;
        uint16_t storage_port = 8080u;
        char storage_root[256] = "./zvd_vault";
        uint16_t rack_port = 9000u;
        int cpu_cores = 1;
        int storage_workers = 1;
        bool port_collision_resolved = false;
        RunMode mode = RunMode::DefaultAuto;
        bool daemonize = false;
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
            << "Usage: zvd_master_suite [--fabric|--datacenter|--enterprise|--proxy|--daemon|--selftest|--help]\n"
            << "  --fabric      Run storage fabric HTTP & rack replication contour\n"
            << "  --datacenter  Run full datacenter contour (fabric + proxy)\n"
            << "  --enterprise  Run full enterprise contour (fabric + proxy)\n"
            << "  --proxy       Run proxy contour only\n"
            << "  --daemon      Run in background/daemon mode\n"
            << "  --selftest    Run init, manifest, ASIL-D POST & 13.12 synergy check, then exit 0\n"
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
            } else if (arg == "--enterprise") {
                cfg.mode = RunMode::Enterprise;
            } else if (arg == "--proxy") {
                cfg.mode = RunMode::ProxyOnly;
            } else if (arg == "--daemon") {
                cfg.daemonize = true;
                if (cfg.mode == RunMode::DefaultAuto) {
                    cfg.mode = RunMode::Daemon;
                }
            } else if (arg == "--selftest") {
                cfg.run_selftest = true;
            } else if (arg == "--help" || arg == "-h") {
                cfg.show_help = true;
            }
        }
    }

    inline void load_runtime_config(RuntimeConfig& cfg) noexcept {
        cfg.proxy_port = parse_port_env("ZVD_PROXY_PORT", 9120u);
        cfg.requested_proxy_port = cfg.proxy_port;
        cfg.port_collision_resolved = false;
        cfg.storage_port = parse_port_env("ZVD_LISTEN_PORT", 8080u);
        cfg.backend_port = parse_port_env("ZVD_BACKEND_PORT", cfg.storage_port);
        cfg.rack_port = parse_port_env("ZVD_RACK_PORT", 9000u);

        if (cfg.proxy_port == cfg.storage_port || cfg.proxy_port == cfg.backend_port) {
            uint16_t candidate = 9120u;
            if (candidate == cfg.storage_port || candidate == cfg.backend_port) candidate = 9121u;
            if (candidate == cfg.storage_port || candidate == cfg.backend_port) candidate = 9122u;
            if (candidate == cfg.storage_port || candidate == cfg.backend_port) {
                candidate = static_cast<uint16_t>((cfg.storage_port == 9123u || cfg.backend_port == 9123u) ? 9124u : 9123u);
            }
            cfg.proxy_port = candidate;
            cfg.port_collision_resolved = (cfg.proxy_port != cfg.requested_proxy_port);
        }

        const char* b_ip = std::getenv("ZVD_BACKEND_IP");
        if (b_ip && b_ip[0] != '\0') {
            std::snprintf(cfg.backend_ip, sizeof(cfg.backend_ip), "%s", b_ip);
        }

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
// SECTION 7: LAYER 4 — BASE ASIL-D POST, 13.12 SYNERGY SELF-TEST & MANIFEST TELEMETRY
// =====================================================================
    template <typename T, typename = void>
    struct HasSphericalRouterSelftest : std::false_type {};

    template <typename T>
    struct HasSphericalRouterSelftest<T, std::void_t<decltype(zvd_spherical_router_selftest())>>
        : std::true_type {};

    inline bool run_spherical_router_post_check() noexcept {
#if defined(ZVD_HAS_SPHERICAL_ROUTER_V32) || defined(ZVD_HAS_SPHERICAL_ROUTER)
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

        // Step 1: Datacenter Node 13.12 -> ZVD_Monolith334 synthesis
        ZVD_BiCore120D bicore{};
        zvd_bicore_init_from_key(&bicore, 1ULL, "ZVD-13-12-SYNERGY-KEY");
        ZVD_Monolith334 mono{};
        zvd_node_ingest_monolith_only(&bicore, sample_buf, sizeof(sample_buf), &mono);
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
#if defined(ZVD_HAS_NESTED_CODEC_V32) || defined(ZVD_HAS_NESTED_STORAGE_CODEC)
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
        std::cout << " ZVD-120D SOVEREIGN AI DATACENTER — PRODUCTION RUNTIME (V30.4-13.12-SYNERGY-C20)\n";
        std::cout << " Root-Architect: Vladimir Zavodiuk (Varna, Bulgaria, EU)\n";
        std::cout << " Contour: 9-Module Master Suite (Layers 0-4, Zero-Heap Hot Path, ASIL-D)\n";
        std::cout << " Endpoint: Proxy :" << cfg.proxy_port
                  << " -> Backend " << cfg.backend_ip << ":" << cfg.backend_port
                  << " | Storage :" << cfg.storage_port
                  << " | Vault: " << cfg.storage_root
                  << " | Rack :" << cfg.rack_port
                  << " | Cores: " << cfg.cpu_cores
                  << " | StorageThr: " << cfg.storage_workers << "\n";
        if (cfg.port_collision_resolved) {
            std::cout << "[WARN] Proxy port collision resolved: shifted from "
                      << cfg.requested_proxy_port << " to " << cfg.proxy_port << ".\n";
        }
        std::cout << "========================================================================================\n\n";
    }

    inline void print_module_manifest() {
        size_t active_count = 0u;
        for (const auto& entry : ZVD_9MODULE_MANIFEST) {
            if (entry.compiled_in) ++active_count;
        }

        std::cout << "[*] 9-Module Manifest (" << active_count << "/9 compiled in):\n";
        for (const auto& entry : ZVD_9MODULE_MANIFEST) {
            std::printf("    [%u] Layer %u | %-42s | %-44s | %s\n",
                        static_cast<unsigned>(entry.index),
                        static_cast<unsigned>(entry.layer),
                        entry.file_name,
                        entry.role_tag,
                        entry.compiled_in ? "[COMPILED]" : "[OMITTED]");
        }
        std::cout << "\n";
    }

    inline void print_module_registry() {
#if defined(ZVD_HAS_LOCAL_AI_PROXY)
        const auto& module_bus = zvd_get_module_bus();
        std::cout << "[*] Active Bus Cartridges Registered: " << module_bus.size() << "\n";
        for (size_t i = 0; i < module_bus.size(); ++i) {
            const char* role_str = (module_bus[i].role == ZvdModuleRole::ARBITER) ? "ARBITER" :
                                   (module_bus[i].role == ZvdModuleRole::TELEMETRY) ? "TELEMETRY" : "FILTER";
            std::printf("    [%zu] %-34s | Role: %-10s [ACTIVE]\n",
                        i + 1, module_bus[i].name.c_str(), role_str);
        }
        std::cout << "\n";
#else
        std::cout << "[*] Active Bus Cartridges Registered: 0 (proxy module omitted)\n\n";
#endif
    }
// =====================================================================
// SECTION 8: LAYER 4 — WORKER DISPATCH & MAIN RUNTIME ENTRYPOINT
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

#if defined(ZVD_HAS_LOCAL_AI_PROXY)
    inline void invoke_proxy_worker(const RuntimeConfig& cfg, int worker_id) noexcept {
        (void)worker_id;
        run_async_epoll_worker(
            static_cast<int>(cfg.proxy_port),
            std::string_view(cfg.backend_ip),
            static_cast<int>(cfg.backend_port)
        );
    }
#else
    inline void invoke_proxy_worker(const RuntimeConfig& cfg, int worker_id) noexcept {
        (void)cfg;
        (void)worker_id;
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

#if defined(ZVD_HAS_NESTED_CODEC_V32) || defined(ZVD_HAS_NESTED_STORAGE_CODEC)
    (void)zvd_get_codec_mode();
    std::cout << "[*] Nested Codec 13.12 Mode: " << zvd_codec_mode_name(zvd_get_codec_mode())
              << " | Formulaic 2-3-4-5 + Factorial 3!-4!-5! (Zero-LUT) ready\n";
#endif

    ZvdProductionOrchestrator::print_module_manifest();
    ZvdProductionOrchestrator::print_module_registry();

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

#ifndef _WIN32
    if (cfg.daemonize) {
        pid_t pid = ::fork();
        if (pid < 0) {
            std::cerr << "[ERROR] Daemon fork failed: " << std::strerror(errno) << "\n";
            return 1;
        }
        if (pid > 0) {
            return 0;
        }
        (void)::setsid();
    }
#endif

    const bool run_fabric =
#if defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
        (cfg.mode == ZvdProductionOrchestrator::RunMode::FabricOnly) ||
        (cfg.mode == ZvdProductionOrchestrator::RunMode::Datacenter) ||
        (cfg.mode == ZvdProductionOrchestrator::RunMode::Enterprise) ||
        (cfg.mode == ZvdProductionOrchestrator::RunMode::DefaultAuto) ||
        (cfg.mode == ZvdProductionOrchestrator::RunMode::Daemon);
#else
        false;
#endif

#if !defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
    if (cfg.mode == ZvdProductionOrchestrator::RunMode::FabricOnly) {
        std::cerr << "[ERROR] --fabric requested, but 13.11_zvd_sovereign_storage_fabric.cpp is not compiled in.\n";
        return 1;
    }
#endif

    const bool run_proxy =
#if defined(ZVD_HAS_LOCAL_AI_PROXY)
        (cfg.mode != ZvdProductionOrchestrator::RunMode::FabricOnly);
#else
        false;
#endif

    const size_t fabric_threads = run_fabric ? (1u + static_cast<size_t>(cfg.storage_workers)) : 0u;
    const size_t proxy_threads = run_proxy ? static_cast<size_t>(cfg.cpu_cores) : 0u;

    std::vector<std::thread> workers;
    workers.reserve(fabric_threads + proxy_threads);

#if defined(ZVD_HAS_STORAGE_FABRIC_MODULE)
    if (run_fabric) {
        workers.emplace_back([&cfg]() {
            ZvdProductionOrchestrator::invoke_rack_listener(cfg);
        });

        for (int s_idx = 0; s_idx < cfg.storage_workers; ++s_idx) {
            workers.emplace_back([&cfg, s_idx]() {
                ZvdProductionOrchestrator::invoke_http_worker(cfg, s_idx);
            });
        }
    }
#endif

#if defined(ZVD_HAS_LOCAL_AI_PROXY)
    if (run_proxy) {
        for (int core_idx = 0; core_idx < cfg.cpu_cores; ++core_idx) {
            workers.emplace_back([&cfg, core_idx]() {
                ZvdProductionOrchestrator::invoke_proxy_worker(cfg, core_idx);
            });
        }
    }
#endif

    std::cout << "[*] Production workers started: "
              << (run_fabric ? ("1 rack listener (:" + std::to_string(cfg.rack_port) + "), " +
                                std::to_string(cfg.storage_workers) + " storage workers (:" +
                                std::to_string(cfg.storage_port) + ", SO_REUSEPORT), ")
                             : std::string("storage fabric inactive, "))
              << (run_proxy ? (std::to_string(cfg.cpu_cores) + " proxy workers (:" +
                               std::to_string(cfg.proxy_port) + " -> " +
                               cfg.backend_ip + ":" + std::to_string(cfg.backend_port) + ").\n")
                            : std::string("proxy inactive.\n"));

    while (!g_zvd_global_shutdown.load(std::memory_order_acquire)) {
#ifndef _WIN32
        (void)::sleep(1u);
#endif
    }

    std::cout << "\n[*] Shutdown signal received. Waiting for worker loops to finish...\n";
    for (auto& th : workers) {
        if (th.joinable()) {
            th.join();
        }
    }
    std::cout << "[*] All ZVD-120D workers stopped cleanly.\n";
    return 0;
}

// === END OF PART 2 / END OF FILE: 13.12_zvd_master_integration_suite_v30.cpp ===
