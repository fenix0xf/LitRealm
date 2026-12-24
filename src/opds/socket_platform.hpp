#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace litrealm::opds
{
    using native_socket_t = intptr_t;
    inline constexpr native_socket_t invalid_socket = -1;

    inline constexpr uint16_t poll_flag_read  = 1u << 0;
    inline constexpr uint16_t poll_flag_write = 1u << 1;
    inline constexpr uint16_t poll_flag_err   = 1u << 2;
    inline constexpr uint16_t poll_flag_hup   = 1u << 3;

    struct poll_item
    {
        native_socket_t fd{invalid_socket};
        uint16_t        events{};
        uint16_t        revents{};
    };

    enum class io_status
    {
        ok,
        would_block,
        closed,
        error,
    };

    // RAII Winsock2 lifetime guard on Windows; lightweight no-op on POSIX.
    class socket_runtime_guard
    {
    public:
        socket_runtime_guard();
        ~socket_runtime_guard();

        socket_runtime_guard(const socket_runtime_guard&)            = delete;
        socket_runtime_guard& operator=(const socket_runtime_guard&) = delete;

        [[nodiscard]] bool ok() const noexcept { return m_ok; }

    private:
        bool m_ok{};
    };

    // Non-blocking wakeup mechanism for interrupting poll()/WSAPoll() from another thread.
    // POSIX: eventfd (Linux) or self-pipe; Windows: loopback socket pair strictly bound to 127.0.0.1.
    class wakeup_channel
    {
    public:
        wakeup_channel() = default;
        ~wakeup_channel();

        wakeup_channel(const wakeup_channel&)            = delete;
        wakeup_channel& operator=(const wakeup_channel&) = delete;

        [[nodiscard]] std::expected<void, std::string> open();
        void                                           close() noexcept;
        void                                           signal() noexcept;
        void                                           drain() noexcept;
        [[nodiscard]] native_socket_t                  poll_fd() const noexcept { return m_read_fd; }

    private:
        native_socket_t m_read_fd{invalid_socket};
        native_socket_t m_write_fd{invalid_socket};
        bool            m_is_eventfd{};
#ifdef _WIN32
        std::mutex      m_signal_mutex;
#endif
    };

    [[nodiscard]] std::expected<native_socket_t, std::string> create_listen_socket(
        std::string_view bind_host,
        uint16_t         port,
        uint16_t&        actual_port);

    [[nodiscard]] native_socket_t accept_nonblocking(native_socket_t listen_fd) noexcept;
    [[nodiscard]] io_status       recv_nonblocking(native_socket_t fd, char* buf, size_t cap, size_t& out_n) noexcept;
    [[nodiscard]] io_status       send_nonblocking(native_socket_t fd, const char* buf, size_t len, size_t& out_n) noexcept;
    void                          close_socket(native_socket_t fd) noexcept;
    [[nodiscard]] int             socket_poll(std::span<poll_item> items, int timeout_ms) noexcept;

    // Enumerates candidate LAN IPv4 addresses (private RFC 1918 preferred), falling back to 127.0.0.1.
    [[nodiscard]] std::vector<std::string> enumerate_lan_ipv4();

    // Blocking loopback TCP helper for unit tests (avoids leaking Winsock/POSIX headers into tests).
    [[nodiscard]] std::expected<native_socket_t, std::string> connect_loopback_blocking(uint16_t port, int timeout_ms = 5000);
    [[nodiscard]] bool send_all_blocking(native_socket_t fd, std::string_view data) noexcept;
    [[nodiscard]] std::string recv_all_blocking(native_socket_t fd, size_t max_bytes = 4 * 1024 * 1024);
}
