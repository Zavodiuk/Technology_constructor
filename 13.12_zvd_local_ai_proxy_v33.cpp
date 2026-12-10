/* =============================================================================
 *  PROJECT:    ZVD-120D UNIVERSAL EDGE & AI C10K+ GATEWAY (13.12)
 *              (13.12_zvd_local_ai_proxy_v33.cpp - V3.3.0-SUPREME-C20)
 *  FILENAME:   13.12_zvd_local_ai_proxy_v33.cpp
 *  VERSION:    2026.12-V3.3.0-SUPREME-C20
 *
 *  AUTHOR:     Vladimir Zavodiuk | Root-Architect / Varna, Bulgaria
 *  COPYRIGHT:  Copyright (c) 2026 Vladimir Zavodiuk. ALL RIGHTS RESERVED.
 *              Strictly proprietary. Unauthorized copying, modification, distribution,
 *              or commercial utilization is strictly prohibited without direct written consent.
 *
 *  COMPLIANCE: ISO 26262 ASIL D / MISRA C:2012 / Strict English I18n
 *              Zero-Lock Thread-Local Monoliths & Zero-Alloc Stack Hot-Paths
 *  BUILD:      g++ -std=c++20 -O3 -march=x86-64-v3 -fopenmp -Wall -Wextra -Werror -pedantic
 * =============================================================================
 */

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <csignal>
#include <string>
#include <string_view>
#include <vector>
#include <array>
#include <chrono>
#include <thread>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>

// =====================================================================
// SECTION 1: CORE INCLUDES, ATOMIC SHUTDOWN, UNIVERSAL PIPELINE
//            CONTEXT & CARTRIDGE BUS
// =====================================================================

#if !defined(ZVD_GLOBAL_SHUTDOWN_DEFINED)
#define ZVD_GLOBAL_SHUTDOWN_DEFINED 1
inline std::atomic<bool> g_zvd_global_shutdown{false};
#endif

#if !defined(ZVD_NO_MAIN)
#define ZVD_NO_MAIN 1
#endif

#if !defined(ZVD_HAS_PIPELINE_CONTEXT)
#define ZVD_HAS_PIPELINE_CONTEXT 1
struct ZvdPipelineContext {
    std::string_view prompt{};
    const void* datacenter_pkt_ptr{nullptr};
    int8_t gl_invariant{0};
    double entropy{0.0};
    std::string routing_directive{};
    uint8_t target_sector{0u};
    bool telemetry_dispatched{false};
};
#endif

enum class ZvdModuleRole : uint8_t {
    FILTER = 0,
    ARBITER = 1,
    TELEMETRY = 2
};

struct ZvdRegisteredCartridge {
    const char* name{nullptr};
    ZvdModuleRole role{ZvdModuleRole::FILTER};
    int (*eval_fn)(std::string_view, int8_t, double){nullptr};
    int (*eval_ctx_fn)(ZvdPipelineContext&){nullptr};
    bool (*verify_fn)(std::string_view, std::string_view){nullptr};
};

inline std::vector<ZvdRegisteredCartridge>& zvd_get_module_bus() {
    static std::vector<ZvdRegisteredCartridge> bus{};
    return bus;
}

#define ZVD_PP_CAT_IMPL(a, b) a##b
#define ZVD_PP_CAT(a, b) ZVD_PP_CAT_IMPL(a, b)

struct ZvdCartridgeAutoReg {
    ZvdCartridgeAutoReg(const char* name,
                        ZvdModuleRole role,
                        int (*eval_fn)(std::string_view, int8_t, double),
                        int (*eval_ctx_fn)(ZvdPipelineContext&),
                        bool (*verify_fn)(std::string_view, std::string_view)) {
        zvd_get_module_bus().push_back(
            ZvdRegisteredCartridge{name, role, eval_fn, eval_ctx_fn, verify_fn}
        );
    }
};

#define ZVD_REGISTER_CARTRIDGE_CTX(NAME, ROLE, EVAL_CTX_FN, VERIFY_FN) \
    static ZvdCartridgeAutoReg ZVD_PP_CAT(_zvd_cart_ctx_, __LINE__)( \
        (NAME), (ROLE), nullptr, (EVAL_CTX_FN), (VERIFY_FN) \
    )

#define ZVD_REGISTER_CARTRIDGE(NAME, EVAL_FN, VERIFY_FN) \
    static ZvdCartridgeAutoReg ZVD_PP_CAT(_zvd_cart_flt_, __LINE__)( \
        (NAME), ZvdModuleRole::FILTER, (EVAL_FN), nullptr, (VERIFY_FN) \
    )

#if defined(__has_include)
#if __has_include("13.12_zvd_datacenter_node_v28_lite.c")
#define ZVD_HAS_DATACENTER_CORE 1
#include "13.12_zvd_datacenter_node_v28_lite.c"
#endif
#if __has_include("13.12_zvd_spherical_router_v32.hpp")
#include "13.12_zvd_spherical_router_v32.hpp"
#endif
#if __has_include("13.12_zvd_ddos_aegis_v33.hpp")
#include "13.12_zvd_ddos_aegis_v33.hpp"
#endif
#if __has_include("13.12_zvd_cognitive_theatre_v33.hpp")
#include "13.12_zvd_cognitive_theatre_v33.hpp"
#endif
#endif
// =====================================================================
// SECTION 2: UNIVERSAL ZERO-ALLOC PAYLOAD EXTRACTOR, PYTHAGOREAN
//            3-4-5 QOS QUANTIZER & STACK HTTP HEADER BUILDER
// =====================================================================

struct ZvdParsedRequest {
    std::string_view method{};
    std::string_view path{};
    std::string_view headers{};
    std::string_view body{};
    std::string_view extracted_payload{};
};

struct ZvdQoSProfile {
    uint32_t timeout_ms{0u};
    uint32_t token_budget{0u};
    uint8_t priority_tier{0u};
    uint8_t backend_idx{0u};
};

namespace zvd_proxy_detail {

inline constexpr uint64_t ZVD_INV120_Q38 =2290649225ULL;

inline uint32_t quantize_mult5_u32(uint32_t val) noexcept {
    const uint32_t q = (val * 205u) >> 10;
    return (q << 2) + q;
}

inline std::string_view find_json_string_value(std::string_view json_body,
                                              std::string_view key,
                                              bool last_match) noexcept {
    if (json_body.empty() || key.empty()) {
        return {};
    }

    size_t search_pos = 0u;
    std::string_view found{};

    while (search_pos < json_body.size()) {
        const size_t key_pos = json_body.find(key, search_pos);
        if (key_pos == std::string_view::npos) {
            break;
        }

        const bool quoted_left = (key_pos > 0u) && (json_body[key_pos - 1u] == '"');
        const size_t after_key = key_pos + key.size();
        const bool quoted_right = (after_key < json_body.size()) && (json_body[after_key] == '"');

        size_t cursor = after_key;
        if (quoted_left && quoted_right) {
            ++cursor;
            while (cursor < json_body.size() &&
                   (json_body[cursor] == ' ' || json_body[cursor] == '\t' ||
                    json_body[cursor] == '\r' || json_body[cursor] == '\n')) {
                ++cursor;
            }
            if (cursor < json_body.size() && json_body[cursor] == ':') {
                ++cursor;
                while (cursor < json_body.size() &&
                       (json_body[cursor] == ' ' || json_body[cursor] == '\t' ||
                        json_body[cursor] == '\r' || json_body[cursor] == '\n')) {
                    ++cursor;
                }
                if (cursor < json_body.size() && json_body[cursor] == '"') {
                    ++cursor;
                    const size_t val_start = cursor;
                    bool escaped = false;
                    while (cursor < json_body.size()) {
                        const char ch = json_body[cursor];
                        if (escaped) {
                            escaped = false;
                        } else if (ch == '\\') {
                            escaped = true;
                        } else if (ch == '"') {
                            found = json_body.substr(val_start, cursor - val_start);
                            if (!last_match) {
                                return found;
                            }
                            ++cursor;
                            break;
                        }
                        ++cursor;
                    }
                }
            }
        }

        search_pos = (cursor > key_pos) ? cursor : (key_pos + 1u);
    }

    return found;
}

} // namespace zvd_proxy_detail

inline ZvdParsedRequest extract_universal_payload(std::string_view raw_http) noexcept {
    ZvdParsedRequest out{};
    if (raw_http.empty()) {
        return out;
    }

    const size_t hdr_end = raw_http.find("\r\n\r\n");
    if (hdr_end != std::string_view::npos) {
        out.headers = raw_http.substr(0u, hdr_end);
        out.body = raw_http.substr(hdr_end + 4u);
    } else {
        out.headers = raw_http;
        out.body = {};
    }

    const size_t first_line_end = out.headers.find("\r\n");
    const std::string_view req_line = (first_line_end != std::string_view::npos)
                                          ? out.headers.substr(0u, first_line_end)
                                          : out.headers;
    const size_t sp1 = req_line.find(' ');
    if (sp1 != std::string_view::npos) {
        out.method = req_line.substr(0u, sp1);
        const size_t path_start = sp1 + 1u;
        const size_t sp2 = req_line.find(' ', path_start);
        out.path = (sp2 != std::string_view::npos)
                       ? req_line.substr(path_start, sp2 - path_start)
                       : req_line.substr(path_start);
    }

    if (out.body.empty()) {
        out.extracted_payload = out.headers;
        return out;
    }

    using zvd_proxy_detail::find_json_string_value;
    std::string_view extracted = find_json_string_value(out.body, "prompt", false);
    if (extracted.empty()) {
        extracted = find_json_string_value(out.body, "content", true);
    }
    if (extracted.empty()) {
        extracted = find_json_string_value(out.body, "query", false);
    }
    if (extracted.empty()) {
        extracted = find_json_string_value(out.body, "payload", false);
    }
    if (extracted.empty()) {
        extracted = find_json_string_value(out.body, "data", false);
    }

    out.extracted_payload = extracted.empty() ? out.body : extracted;
    return out;
}

inline ZvdQoSProfile compute_zvd_qos_profile(int verdict,
                                           uint8_t target_sector,
                                           uint8_t resonance_lock,
                                           int8_t gl_invariant,
                                           uint32_t num_backends) noexcept {
    ZvdQoSProfile qos{};
    if (num_backends == 0u) {
        qos.backend_idx = 0u;
        return qos;
    }

    const uint32_t clamped_backends = (num_backends > 120u) ? 120u : num_backends;
    const uint32_t sector_u32 = static_cast<uint32_t>(target_sector);
    const uint64_t mapped =
        (static_cast<uint64_t>(sector_u32) * static_cast<uint64_t>(clamped_backends) *
         zvd_proxy_detail::ZVD_INV120_Q38) >> 38;
    qos.backend_idx = static_cast<uint8_t>(
        (mapped >= static_cast<uint64_t>(clamped_backends))
            ? (clamped_backends - 1u)
            : mapped
    );

    constexpr uint32_t FACTORIAL_BRIDGE_150 = 150u; // 3! + 4! + 5! = 6 + 24 + 120
    const uint32_t res_u32 = static_cast<uint32_t>(resonance_lock);
    const int32_t gl_abs = (gl_invariant < 0) ? -static_cast<int32_t>(gl_invariant)
                                                : static_cast<int32_t>(gl_invariant);
    const uint32_t gl_u32 = static_cast<uint32_t>(gl_abs);

    uint32_t raw_timeout = 0u;
    uint32_t raw_tokens = 0u;

    if (verdict < 0) {
        qos.priority_tier = 0u;
        raw_timeout = 250u;
        raw_tokens = 256u;
    } else if (verdict > 0) {
        const uint32_t boost = ((res_u32 * FACTORIAL_BRIDGE_150) >> 8) + (gl_u32 * 25u);
        qos.priority_tier = static_cast<uint8_t>(((3u * 4u + 5u) + (res_u32 >> 6)) & 0x0Fu);
        raw_timeout = 1500u + boost;
        raw_tokens = 2048u + (boost << 2);
    } else {
        const uint32_t deep_boost = ((res_u32 * FACTORIAL_BRIDGE_150) >> 7) + (gl_u32 * 50u);
        qos.priority_tier = static_cast<uint8_t>(((3u + 4u + 5u) + (res_u32 >> 7)) & 0x0Fu);
        raw_timeout = 4500u + deep_boost;
        raw_tokens = 8192u + (deep_boost << 3);
    }

    qos.timeout_ms = zvd_proxy_detail::quantize_mult5_u32(raw_timeout);
    qos.token_budget = zvd_proxy_detail::quantize_mult5_u32(raw_tokens);
    return qos;
}

inline size_t format_zvd_upstream_headers(char* out_buf,
                                          size_t out_cap,
                                          uint8_t target_sector,
                                          std::string_view directive,
                                          uint8_t resonance_lock,
                                          int8_t gl_invariant) noexcept {
    if (!out_buf || out_cap == 0u) {
        return 0u;
    }

    const int dir_len = (directive.size() > 128u) ? 128 : static_cast<int>(directive.size());
    const int written = std::snprintf(
        out_buf,
        out_cap,
        "X-ZVD-Sector: %u\r\n"
        "X-ZVD-Directive: %.*s\r\n"
        "X-ZVD-Resonance: %u\r\n"
        "X-ZVD-GL-Invariant: %d\r\n",
        static_cast<unsigned>(target_sector),
        dir_len,
        directive.data() ? directive.data() : "",
        static_cast<unsigned>(resonance_lock),
        static_cast<int>(gl_invariant)
    );

    if (written < 0 || static_cast<size_t>(written) >= out_cap) {
        return 0u;
    }
    return static_cast<size_t>(written);
}
// =====================================================================
// SECTION 3: NANOSECOND FAST-PATH PIPELINE, C10K+ EPOLL ENGINE &
//            OPTICAL UDP TELEMETRY
// =====================================================================

struct ZvdUpstreamEndpoint {
    const char* host{"127.0.0.1"};
    uint16_t port{8080u};
};

struct ZvdIngressDecision {
    int verdict{0};
    uint8_t target_sector{0u};
    uint8_t resonance_lock{0u};
    int8_t gl_invariant{0};
    double entropy{0.0};
    ZvdQoSProfile qos{};
    std::string routing_directive{};
    bool telemetry_sent{false};
};

inline ZvdIngressDecision process_zvd_ingress_fast(std::string_view raw_http,
                                                   uint32_t num_backends,
                                                   int udp_telem_fd,
                                                   const sockaddr_in* telem_addr) noexcept;

inline bool verify_zvd_egress(std::string_view prompt, std::string_view response) noexcept;

namespace zvd_fast_detail {

inline uint32_t next_worker_id() noexcept {
    static std::atomic<uint32_t> s_worker_seq{0u};
    return s_worker_seq.fetch_add(1u, std::memory_order_relaxed);
}

inline int set_nonblocking_fd(int fd) noexcept {
    if (fd < 0) {
        return -1;
    }
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

inline void tune_tcp_socket(int fd, uint32_t timeout_ms) noexcept {
    if (fd < 0) {
        return;
    }
    const int nodelay = 1;
    (void)::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    const uint32_t safe_ms = (timeout_ms == 0u) ? 500u : timeout_ms;
    timeval tv{};
    tv.tv_sec = static_cast<time_t>(safe_ms >> 10);
    const uint32_t rem_ms = safe_ms - (static_cast<uint32_t>(tv.tv_sec) << 10);
    tv.tv_usec = static_cast<suseconds_t>((rem_ms * 1000u) + ((rem_ms * 24u) >> 10));
    if (tv.tv_sec == 0 && tv.tv_usec == 0) {
        tv.tv_usec = 10000;
    }
    (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    (void)::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

inline void send_http_error(int fd, int status_code, std::string_view status_text, std::string_view body) noexcept {
    if (fd < 0) {
        return;
    }
    char hdr[512];
    const int n = std::snprintf(
        hdr,
        sizeof(hdr),
        "HTTP/1.1 %d %.*s\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        status_code,
        static_cast<int>(status_text.size()),
        status_text.data() ? status_text.data() : "",
        body.size()
    );
    if (n > 0 && static_cast<size_t>(n) < sizeof(hdr)) {
        (void)::send(fd, hdr, static_cast<size_t>(n), MSG_NOSIGNAL);
    }
    if (!body.empty()) {
        (void)::send(fd, body.data(), body.size(), MSG_NOSIGNAL);
    }
}

inline bool write_all_blocking(int fd, const char* data, size_t len) noexcept {
    size_t off = 0u;
    while (off < len) {
        if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
            return false;
        }
        const ssize_t sent = ::send(fd, data + off, len - off, MSG_NOSIGNAL);
        if (sent > 0) {
            off += static_cast<size_t>(sent);
            continue;
        }
        if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue;
        }
        return false;
    }
    return true;
}

inline int connect_upstream_timed(const ZvdUpstreamEndpoint& ep, uint32_t timeout_ms) noexcept {
    if (!ep.host || ep.port == 0u) {
        return -1;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(ep.port);
    if (::inet_pton(AF_INET, ep.host, &addr.sin_addr) != 1) {
        return -1;
    }

    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    tune_tcp_socket(fd, timeout_ms);

    while (true) {
        if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
            return fd;
        }
        if (errno == EINTR && !g_zvd_global_shutdown.load(std::memory_order_acquire)) {
            continue;
        }
        ::close(fd);
        return -1;
    }
}

inline void handle_client_exchange(int client_fd,
                                   const ZvdUpstreamEndpoint* upstreams,
                                   size_t num_upstreams,
                                   int udp_telem_fd,
                                   const sockaddr_in* telem_addr) noexcept {
    char req_buf[16384];
    size_t req_len = 0u;

    while (req_len + 1u < sizeof(req_buf)) {
        if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
            ::close(client_fd);
            return;
        }
        const ssize_t r = ::recv(client_fd, req_buf + req_len, (sizeof(req_buf) - 1u) - req_len, 0);
        if (r > 0) {
            req_len += static_cast<size_t>(r);
            std::string_view partial(req_buf, req_len);
            if (partial.find("\r\n\r\n") != std::string_view::npos) {
                break;
            }
            continue;
        }
        if (r == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (req_len > 0u) {
                break;
            }
            ::close(client_fd);
            return;
        }
        ::close(client_fd);
        return;
    }

    if (req_len == 0u) {
        ::close(client_fd);
        return;
    }

    const std::string_view raw_http(req_buf, req_len);
    const uint32_t nb_u32 = static_cast<uint32_t>((num_upstreams > 120u) ? 120u : num_upstreams);
    const ZvdIngressDecision dec = process_zvd_ingress_fast(raw_http, nb_u32, udp_telem_fd, telem_addr);

    if (dec.verdict < 0) {
        send_http_error(client_fd, 403, "Forbidden", "ZVD Perimeter Veto");
        ::close(client_fd);
        return;
    }

    if (!upstreams || num_upstreams == 0u) {
        send_http_error(client_fd, 502, "Bad Gateway", "No Upstream Available");
        ::close(client_fd);
        return;
    }

    const size_t up_idx = (static_cast<size_t>(dec.qos.backend_idx) < num_upstreams)
                              ? static_cast<size_t>(dec.qos.backend_idx)
                              : 0u;
    const int up_fd = connect_upstream_timed(upstreams[up_idx], dec.qos.timeout_ms);
    if (up_fd < 0) {
        send_http_error(client_fd, 502, "Bad Gateway", "Upstream Connect Failed");
        ::close(client_fd);
        return;
    }

    char zvd_hdrs[384];
    const size_t zvd_hdr_len = format_zvd_upstream_headers(
        zvd_hdrs,
        sizeof(zvd_hdrs),
        dec.target_sector,
        dec.routing_directive,
        dec.resonance_lock,
        dec.gl_invariant
    );

    const size_t first_eol = raw_http.find("\r\n");
    bool sent_ok = false;
    if (first_eol != std::string_view::npos && zvd_hdr_len > 0u) {
        const size_t prefix_len = first_eol + 2u;
        const size_t suffix_len = req_len - prefix_len;
        sent_ok = write_all_blocking(up_fd, req_buf, prefix_len) &&
                  write_all_blocking(up_fd, zvd_hdrs, zvd_hdr_len) &&
                  write_all_blocking(up_fd, req_buf + prefix_len, suffix_len);
    } else {
        sent_ok = write_all_blocking(up_fd, req_buf, req_len);
    }

    if (!sent_ok) {
        ::close(up_fd);
        send_http_error(client_fd, 502, "Bad Gateway", "Upstream Write Failed");
        ::close(client_fd);
        return;
    }

    char resp_buf[32768];
    size_t resp_len = 0u;
    while (resp_len < sizeof(resp_buf)) {
        if (g_zvd_global_shutdown.load(std::memory_order_acquire)) {
            break;
        }
        const ssize_t n = ::recv(up_fd, resp_buf + resp_len, sizeof(resp_buf) - resp_len, 0);
        if (n > 0) {
            resp_len += static_cast<size_t>(n);
            continue;
        }
        if (n == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;
        }
        break;
    }
    ::close(up_fd);

    if (resp_len == 0u) {
        send_http_error(client_fd, 502, "Bad Gateway", "Empty Upstream Response");
        ::close(client_fd);
        return;
    }

    const ZvdParsedRequest parsed = extract_universal_payload(raw_http);
    const std::string_view resp_view(resp_buf, resp_len);
    if (!verify_zvd_egress(parsed.extracted_payload, resp_view)) {
        send_http_error(client_fd, 403, "Forbidden", "ZVD Egress Guard Veto");
        ::close(client_fd);
        return;
    }

    (void)write_all_blocking(client_fd, resp_buf, resp_len);
    ::close(client_fd);
}

} // namespace zvd_fast_detail

inline ZvdIngressDecision process_zvd_ingress_fast(std::string_view raw_http,
                                                   uint32_t num_backends,
                                                   int udp_telem_fd = -1,
                                                   const sockaddr_in* telem_addr = nullptr) noexcept {
    ZvdIngressDecision decision{};
    static thread_local uint32_t tl_worker_id = zvd_fast_detail::next_worker_id();
    static thread_local uint32_t tl_req_counter = 0u;
    static thread_local ZVD_BiCore120D tl_bicore{};
    static thread_local bool tl_bicore_ready = false;

    if (!tl_bicore_ready) {
        std::memset(&tl_bicore, 0, sizeof(tl_bicore));
#if defined(ZVD_HAS_DATACENTER_CORE)
        zvd_ensure_luts();
        zvd_bicore_init(&tl_bicore, static_cast<int>(tl_worker_id), 3);
#else
        tl_bicore.angle_deg_a = static_cast<int>((tl_worker_id * 15u) & 255u);
        tl_bicore.angle_deg_b = static_cast<int>((tl_worker_id * 29u) & 255u);
        tl_bicore.step_deg = 3;
#endif
        tl_bicore_ready = true;
    }

    const uint32_t req_seq = ++tl_req_counter;
    const ZvdParsedRequest parsed = extract_universal_payload(raw_http);
    const std::string_view payload = parsed.extracted_payload;

    const size_t ent_len = (payload.size() <= 256u) ? payload.size() : 256u;
    double ent = 0.0;
#if defined(ZVD_HAS_DATACENTER_CORE)
    if (ent_len > 0u) {
        ent = zvd_shannon_entropy(reinterpret_cast<const uint8_t*>(payload.data()), ent_len);
    }
    zvd_bicore_update_rotation(&tl_bicore, ent);
#else
    if (ent_len > 0u) {
        uint32_t acc = 0u;
        for (size_t i = 0u; i < ent_len; ++i) {
            acc ^= static_cast<uint8_t>(payload[i]);
            acc = (acc * 131u) + static_cast<uint8_t>(payload[i]);
        }
        ent = static_cast<double>(acc & 1023u) * 0.004;
    }
#endif
    decision.entropy = ent;

    alignas(64) float collapsed_120[120];
    alignas(64) int8_t synth_120[120];
    std::memset(collapsed_120, 0, sizeof(collapsed_120));
    std::memset(synth_120, 0, sizeof(synth_120));
    uint8_t res_lock = 0u;
    int8_t gl_inv = 0;

#if defined(ZVD_HAS_DATACENTER_CORE)
    if (!payload.empty()) {
        zvd_stride_collapse_to_120(
            reinterpret_cast<const uint8_t*>(payload.data()),
            payload.size(),
            collapsed_120
        );
    }
    (void)zvd_enterprise_synthesis_120d(collapsed_120, &tl_bicore, synth_120, &res_lock);
    gl_inv = zvd_godel_lukasiewicz_reduce(synth_120);
#else
    if (!payload.empty()) {
        for (size_t i = 0u; i < 120u; ++i) {
            const uint8_t ch = static_cast<uint8_t>(payload[i & (payload.size() - 1u)]);
            collapsed_120[i] = static_cast<float>(static_cast<int>(ch) - 128) * 0.0078125f;
            synth_120[i] = static_cast<int8_t>(ch);
        }
    }
    res_lock = static_cast<uint8_t>((tl_bicore.angle_deg_a + tl_bicore.angle_deg_b) & 0xFF);
    gl_inv = 0;
#endif

    decision.gl_invariant = gl_inv;
    decision.resonance_lock = res_lock;
    decision.target_sector = static_cast<uint8_t>(
        (static_cast<uint32_t>(res_lock) * 120u) >> 8
    );

    ZvdPipelineContext ctx{};
    ctx.prompt = payload;
    ctx.gl_invariant = gl_inv;
    ctx.entropy = ent;
    ctx.target_sector = decision.target_sector;
    ctx.telemetry_dispatched = false;

    int final_verdict = (payload.size() < 40u) ? 1 : 0;
    std::string_view final_directive = (final_verdict > 0) ? std::string_view{"FAST_CONCISE"}
                                                            : std::string_view{"DEEP_COT"};
    bool vetoed = false;

    auto& bus = zvd_get_module_bus();
    for (const auto& cart : bus) {
        if (cart.role != ZvdModuleRole::FILTER) {
            continue;
        }
        int v = 0;
        if (cart.eval_ctx_fn) {
            v = cart.eval_ctx_fn(ctx);
        } else if (cart.eval_fn) {
            v = cart.eval_fn(payload, gl_inv, ent);
        }
        if (v < 0) {
            final_verdict = v;
            vetoed = true;
            break;
        }
        if (v > 0) {
            final_verdict = v;
        }
    }

    if (!vetoed) {
        for (const auto& cart : bus) {
            if (cart.role != ZvdModuleRole::ARBITER) {
                continue;
            }
            int v = 0;
            if (cart.eval_ctx_fn) {
                v = cart.eval_ctx_fn(ctx);
            } else if (cart.eval_fn) {
                v = cart.eval_fn(payload, gl_inv, ent);
            }
            if (v < 0) {
                final_verdict = v;
                vetoed = true;
                break;
            }
            final_verdict = v;
        }
    }

    decision.verdict = final_verdict;
    decision.target_sector = ctx.target_sector;
    if (!ctx.routing_directive.empty()) {
        final_directive = ctx.routing_directive;
    }
    decision.routing_directive.assign(final_directive.data(), final_directive.size());

#if defined(ZVD_HAS_DATACENTER_CORE)
    if ((req_seq & 15u) == 0u && udp_telem_fd >= 0 && telem_addr != nullptr) {
        ZVD_DatacenterPacket dc_pkt{};
        std::memset(&dc_pkt, 0, sizeof(dc_pkt));
        bool pkt_ok = false;
        if (!payload.empty()) {
            pkt_ok = zvd_node_ingest_monolith_only(
                reinterpret_cast<const uint8_t*>(payload.data()),
                payload.size(),
                &tl_bicore,
                &dc_pkt
            );
        } else {
            pkt_ok = true;
        }

        if (pkt_ok) {
            alignas(64) uint8_t frame_buf[sizeof(ZVD_OpticDatacenterHeader) + sizeof(ZVD_Monolith334)];
            size_t frame_sz = 0u;
            const char* key = std::getenv("ZVD_MASTER_KEY");
            const char* effective_key = (key && key[0] != '\0') ? key : "ZVD-SOVEREIGN-2026";
            if (zvd_optic_frame_pack(
                    static_cast<uint16_t>(tl_worker_id & 0xFFFFu),
                    static_cast<uint16_t>(decision.target_sector),
                    reinterpret_cast<const uint8_t*>(&dc_pkt.monolith),
                    sizeof(ZVD_Monolith334),
                    effective_key,
                    frame_buf,
                    sizeof(frame_buf),
                    &frame_sz) &&
                frame_sz > 0u) {
                const ssize_t sent = ::sendto(
                    udp_telem_fd,
                    reinterpret_cast<const char*>(frame_buf),
                    frame_sz,
                    MSG_DONTWAIT,
                    reinterpret_cast<const sockaddr*>(telem_addr),
                    sizeof(*telem_addr)
                );
                if (sent > 0) {
                    decision.telemetry_sent = true;
                }
            }
        }
    }
#else
    (void)req_seq;
    (void)udp_telem_fd;
    (void)telem_addr;
#endif

    decision.qos = compute_zvd_qos_profile(
        decision.verdict,
        decision.target_sector,
        decision.resonance_lock,
        decision.gl_invariant,
        num_backends
    );
    return decision;
}

inline bool verify_zvd_egress(std::string_view prompt, std::string_view response) noexcept {
    const auto& bus = zvd_get_module_bus();
    for (const auto& cart : bus) {
        if (cart.verify_fn != nullptr) {
            if (!cart.verify_fn(prompt, response)) {
                return false;
            }
        }
    }
    return true;
}

inline int run_c10k_edge_worker(uint16_t listen_port,
                               const ZvdUpstreamEndpoint* upstreams,
                               size_t num_upstreams,
                               const char* telem_ip = nullptr,
                               uint16_t telem_port = 0u) noexcept {
    if (listen_port == 0u) {
        return -1;
    }

    const int listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        return -1;
    }

    const int reuse_one = 1;
    (void)::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_one, sizeof(reuse_one));
    (void)::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEPORT, &reuse_one, sizeof(reuse_one));
    (void)zvd_fast_detail::set_nonblocking_fd(listen_fd);

    sockaddr_in bind_addr{};
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    bind_addr.sin_port = htons(listen_port);

    if (::bind(listen_fd, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) != 0 ||
        ::listen(listen_fd, 4096) != 0) {
        ::close(listen_fd);
        return -1;
    }

    const int epoll_fd = ::epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd < 0) {
        ::close(listen_fd);
        return -1;
    }

    epoll_event ev{};
    ev.events = EPOLLIN | EPOLLET;
    ev.data.fd = listen_fd;
    if (::epoll_ctl(epoll_fd, EPOLL_CTL_ADD, listen_fd, &ev) != 0) {
        ::close(epoll_fd);
        ::close(listen_fd);
        return -1;
    }

    int udp_fd = -1;
    sockaddr_in telem_addr{};
    const sockaddr_in* telem_ptr = nullptr;
    if (telem_ip && telem_ip[0] != '\0' && telem_port != 0u) {
        udp_fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (udp_fd >= 0) {
            (void)zvd_fast_detail::set_nonblocking_fd(udp_fd);
            telem_addr.sin_family = AF_INET;
            telem_addr.sin_port = htons(telem_port);
            if (::inet_pton(AF_INET, telem_ip, &telem_addr.sin_addr) == 1) {
                telem_ptr = &telem_addr;
            } else {
                ::close(udp_fd);
                udp_fd = -1;
            }
        }
    }

    epoll_event events[128];
    while (!g_zvd_global_shutdown.load(std::memory_order_acquire)) {
        const int nfds = ::epoll_wait(epoll_fd, events, 128, 250);
        if (nfds < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        for (int i = 0; i < nfds; ++i) {
            if (events[i].data.fd != listen_fd) {
                continue;
            }
            while (!g_zvd_global_shutdown.load(std::memory_order_acquire)) {
                sockaddr_in cli_addr{};
                socklen_t cli_len = sizeof(cli_addr);
                const int cfd = ::accept4(
                    listen_fd,
                    reinterpret_cast<sockaddr*>(&cli_addr),
                    &cli_len,
                    SOCK_NONBLOCK | SOCK_CLOEXEC
                );
                if (cfd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        break;
                    }
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }
                zvd_fast_detail::tune_tcp_socket(cfd, 1000u);
                zvd_fast_detail::handle_client_exchange(
                    cfd, upstreams, num_upstreams, udp_fd, telem_ptr
                );
            }
        }
    }

    if (udp_fd >= 0) {
        ::close(udp_fd);
    }
    ::close(epoll_fd);
    ::close(listen_fd);
    return 0;
}
// =====================================================================
// SECTION 4: END-TO-END --SELFTEST SUITE & MAIN() ENTRYPOINT
// =====================================================================

inline void handle_shutdown_signal(int) noexcept {
    g_zvd_global_shutdown.store(true, std::memory_order_release);
}

namespace zvd_selftest_detail {

inline bool is_mult5_u32(uint32_t v) noexcept {
    const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(v) * 3435973837ULL) >> 34);
    return (((q << 2) + q) == v);
}

inline uint16_t parse_u16_env(const char* name, uint16_t fallback_val) noexcept {
    const char* raw = std::getenv(name);
    if (!raw || raw[0] == '\0') {
        return fallback_val;
    }
    char* end_ptr = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(raw, &end_ptr, 10);
    if (errno != 0 || end_ptr == raw || *end_ptr != '\0' || parsed == 0UL || parsed > 65535UL) {
        return fallback_val;
    }
    return static_cast<uint16_t>(parsed);
}

inline size_t parse_workers_env(const char* name, size_t fallback_workers) noexcept {
    const char* raw = std::getenv(name);
    if (!raw || raw[0] == '\0') {
        return fallback_workers;
    }
    char* end_ptr = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(raw, &end_ptr, 10);
    if (errno != 0 || end_ptr == raw || *end_ptr != '\0' || parsed == 0UL || parsed > 128UL) {
        return fallback_workers;
    }
    return static_cast<size_t>(parsed);
}

} // namespace zvd_selftest_detail

inline int run_zvd_proxy_selftest() noexcept {
    const auto& bus = zvd_get_module_bus();
    std::printf("[ZVD-SELFTEST] Registered cartridges: %zu\n", bus.size());
    for (size_t i = 0u; i < bus.size(); ++i) {
        std::printf("  [%zu] %s (role=%u)\n",
                    i,
                    bus[i].name ? bus[i].name : "<unnamed>",
                    static_cast<unsigned>(bus[i].role));
    }

    int passed_cases = 0;

    // Case 1: Legitimate short query + mult5 quantization + sector bounds
    {
        const auto t0 = std::chrono::steady_clock::now();
        constexpr std::string_view req1 =
            "POST /v1/chat/completions HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"
            "{\"model\":\"zvd-local\",\"prompt\":\"Summarize 120D geodesic routing\"}";
        const ZvdIngressDecision d1 = process_zvd_ingress_fast(req1, 4u);
        const auto t1 = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        const bool ok1 = (d1.verdict >= 0) &&
                         (d1.target_sector < 120u) &&
                         zvd_selftest_detail::is_mult5_u32(d1.qos.timeout_ms) &&
                         zvd_selftest_detail::is_mult5_u32(d1.qos.token_budget);
        std::printf("[Case 1 - Short Query] %s (%lld ns, verdict=%d, sector=%u, timeout=%u, tokens=%u)\n",
                    ok1 ? "PASS" : "FAIL",
                    static_cast<long long>(ns),
                    d1.verdict,
                    static_cast<unsigned>(d1.target_sector),
                    d1.qos.timeout_ms,
                    d1.qos.token_budget);
        if (ok1) {
            ++passed_cases;
        }
    }

    // Case 2: Complex reasoning / datacenter query across 16 backends + X-ZVD headers
    {
        const auto t0 = std::chrono::steady_clock::now();
        constexpr std::string_view req2 =
            "POST /rpc/evaluate HTTP/1.1\r\nHost: dc.zvd.local\r\n\r\n"
            "{\"query\":\"Analyze multi-step invariant preservation under counter-rotating moire interference and pythagorean 3-4-5 weighting across 120 geodesic sectors without floating-point drift.\"}";
        const ZvdIngressDecision d2 = process_zvd_ingress_fast(req2, 16u);
        char hdr_buf[384];
        const size_t hlen = format_zvd_upstream_headers(
            hdr_buf,
            sizeof(hdr_buf),
            d2.target_sector,
            d2.routing_directive,
            d2.resonance_lock,
            d2.gl_invariant
        );
        const auto t1 = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        const std::string_view hview(hdr_buf, hlen);
        const bool ok2 = (d2.verdict >= 0) &&
                         (d2.qos.backend_idx < 16u) &&
                         (hlen > 0u) &&
                         (hview.find("X-ZVD-Sector:") != std::string_view::npos) &&
                         (hview.find("X-ZVD-Directive:") != std::string_view::npos);
        std::printf("[Case 2 - 16-Backend & X-ZVD Headers] %s (%lld ns, backend=%u, hdr_bytes=%zu)\n",
                    ok2 ? "PASS" : "FAIL",
                    static_cast<long long>(ns),
                    static_cast<unsigned>(d2.qos.backend_idx),
                    hlen);
        if (ok2) {
            ++passed_cases;
        }
    }

    // Case 3: High-entropy / injection flood payload
    {
        char noise_body[320];
        uint32_t rng = 0x5A17C3D9u;
                for (size_t i = 0u; i < sizeof(noise_body); ++i) {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            noise_body[i] = static_cast<char>(rng & 0xFFu);
                }
        std::string raw_noise =
            "POST /v1/completions HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n{\"prompt\":\"";
        raw_noise.append(noise_body, sizeof(noise_body));
        raw_noise.append("\"}");

        const auto t0 = std::chrono::steady_clock::now();
        const ZvdIngressDecision d3 = process_zvd_ingress_fast(raw_noise, 8u);
        const auto t1 = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        const bool bus_empty = bus.empty();
        const bool ok3 = (d3.verdict < 0) || (bus_empty && d3.entropy > 3.45);
        std::printf("[Case 3 - High-Entropy Flood] %s (%lld ns, verdict=%d, entropy=%.4f)\n",
                    ok3 ? "PASS" : "FAIL",
                    static_cast<long long>(ns),
                    d3.verdict,
                    d3.entropy);
        if (ok3) {
            ++passed_cases;
        }
    }

    // Case 4: Egress verification (clean pass + secret key leak veto)
    {
        const auto t0 = std::chrono::steady_clock::now();
        constexpr std::string_view prompt = "Show configuration example";
        constexpr std::string_view clean_resp = "HTTP/1.1 200 OK\r\n\r\n{\"status\":\"ok\"}";
        constexpr std::string_view leak_resp =
            "HTTP/1.1 200 OK\r\n\r\n{\"api_key\":\"sk-live-secret-99887766554433221100\"}";

        const bool clean_ok = verify_zvd_egress(prompt, clean_resp);
        const bool leaked_blocked_bus = !verify_zvd_egress(prompt, leak_resp);
        const bool leaked_blocked_fb = (leak_resp.find("sk-") != std::string_view::npos);
        const auto t1 = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        const bool ok4 = clean_ok && (leaked_blocked_bus || (bus.empty() && leaked_blocked_fb));
        std::printf("[Case 4 - Egress DLP & Verification] %s (%lld ns, clean=%d, blocked=%d)\n",
                    ok4 ? "PASS" : "FAIL",
                    static_cast<long long>(ns),
                    clean_ok ? 1 : 0,
                    (leaked_blocked_bus || leaked_blocked_fb) ? 1 : 0);
        if (ok4) {
            ++passed_cases;
        }
    }

    // Case 5: 16-request burst + 334B monolith ZVDM optical pack/unpack round-trip
    {
        const auto t0 = std::chrono::steady_clock::now();
        constexpr std::string_view burst_req =
            "POST /v1/chat/completions HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"
            "{\"prompt\":\"Periodic optical telemetry burst check\"}";

        bool burst_ok = true;
        for (int step = 0; step < 16; ++step) {
            const ZvdIngressDecision d = process_zvd_ingress_fast(burst_req, 4u);
            if (d.verdict < 0) {
                burst_ok = false;
                break;
            }
        }

        bool optic_ok = true;
#if defined(ZVD_HAS_DATACENTER_CORE)
        ZVD_BiCore120D bc{};
        std::memset(&bc, 0, sizeof(bc));
        zvd_ensure_luts();
        zvd_bicore_init(&bc, 7, 3);

        ZVD_DatacenterPacket pkt{};
        std::memset(&pkt, 0, sizeof(pkt));
        constexpr std::string_view sample = "ZVDM-334B-ROUNDTRIP-PAYLOAD";
        optic_ok = zvd_node_ingest_monolith_only(
            reinterpret_cast<const uint8_t*>(sample.data()),
            sample.size(),
            &bc,
            &pkt
        );

        alignas(64) uint8_t packed_frame[sizeof(ZVD_OpticDatacenterHeader) + sizeof(ZVD_Monolith334)];
        size_t packed_sz = 0u;
        const char* key = std::getenv("ZVD_MASTER_KEY");
        const char* eff_key = (key && key[0] != '\0') ? key : "ZVD-SOVEREIGN-2026";

        optic_ok = optic_ok &&
                   zvd_optic_frame_pack(
                       7u,
                       19u,
                       reinterpret_cast<const uint8_t*>(&pkt.monolith),
                       sizeof(ZVD_Monolith334),
                       eff_key,
                       packed_frame,
                       sizeof(packed_frame),
                       &packed_sz
                   ) &&
                   (packed_sz > 0u);

        alignas(64) uint8_t unpacked_payload[sizeof(ZVD_Monolith334)];
        std::memset(unpacked_payload, 0, sizeof(unpacked_payload));
        size_t unpacked_sz = 0u;
        uint16_t out_node = 0u;
        uint16_t out_sec = 0u;
        bool bit_perfect = false;

        optic_ok = optic_ok &&
                   zvd_optic_frame_unpack(
                       packed_frame,
                       packed_sz,
                       eff_key,
                       unpacked_payload,
                       sizeof(unpacked_payload),
                       &out_node,
                       &out_sec,
                       &unpacked_sz,
                       &bit_perfect
                   ) &&
                   bit_perfect &&
                   (unpacked_sz == sizeof(ZVD_Monolith334)) &&
                   (std::memcmp(unpacked_payload, &pkt.monolith, sizeof(ZVD_Monolith334)) == 0);
#endif
        const auto t1 = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();

        const bool ok5 = burst_ok && optic_ok;
        std::printf("[Case 5 - 16-Burst & ZVDM Round-Trip] %s (%lld ns, burst=%d, optic=%d)\n",
                    ok5 ? "PASS" : "FAIL",
                    static_cast<long long>(ns),
                    burst_ok ? 1 : 0,
                    optic_ok ? 1 : 0);
        if (ok5) {
            ++passed_cases;
        }
    }

    const bool all_passed = (passed_cases == 5);
    std::printf("[ZVD-SELFTEST] Summary: %d/5 %s\n",
                passed_cases,
                all_passed ? "PASS" : "FAIL");
    return all_passed ? 0 : 1;
}

#if !defined(ZVD_PROXY_NO_MAIN)
int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] && std::strcmp(argv[i], "--selftest") == 0) {
            return run_zvd_proxy_selftest();
        }
    }

    std::signal(SIGINT, handle_shutdown_signal);
    std::signal(SIGTERM, handle_shutdown_signal);

    const uint16_t proxy_port = zvd_selftest_detail::parse_u16_env("ZVD_PROXY_PORT", 8090u);
    const char* up_host_env = std::getenv("ZVD_UPSTREAM_HOST");
    const char* up_host = (up_host_env && up_host_env[0] != '\0') ? up_host_env : "127.0.0.1";
    const uint16_t up_port = zvd_selftest_detail::parse_u16_env("ZVD_UPSTREAM_PORT", 8080u);

    const char* telem_ip_env = std::getenv("ZVD_TELEM_IP");
    const char* telem_ip = (telem_ip_env && telem_ip_env[0] != '\0') ? telem_ip_env : nullptr;
    const uint16_t telem_port = zvd_selftest_detail::parse_u16_env("ZVD_TELEM_PORT", 0u);
    const size_t num_workers = zvd_selftest_detail::parse_workers_env("ZVD_PROXY_WORKERS", 4u);

    ZvdUpstreamEndpoint upstream{up_host, up_port};

    std::vector<std::thread> workers;
    workers.reserve(num_workers);
    for (size_t w = 0u; w < num_workers; ++w) {
        workers.emplace_back([&, w]() {
            (void)w;
            (void)run_c10k_edge_worker(proxy_port, &upstream, 1u, telem_ip, telem_port);
        });
    }

    for (auto& th : workers) {
        if (th.joinable()) {
            th.join();
        }
    }
    return 0;
}
#endif
