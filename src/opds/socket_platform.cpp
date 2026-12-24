// Compiled with SKIP_PRECOMPILE_HEADERS ON: NEVER include pch.hpp or wx headers here so
// <winsock2.h> and <iphlpapi.h> never collide with wxWidgets' default <winsock.h>.

#include "opds/socket_platform.hpp"

#include <algorithm>
#include <cstring>
#include <format>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <iphlpapi.h>
#else
    #include <arpa/inet.h>
    #include <cerrno>
    #include <fcntl.h>
    #include <ifaddrs.h>
    #include <net/if.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <poll.h>
    #include <sys/socket.h>
    #include <sys/time.h>
    #include <unistd.h>
    #ifdef __linux__
        #include <sys/eventfd.h>
    #endif
#endif

namespace litrealm::opds
{
    namespace
    {
#ifdef _WIN32
        SOCKET to_win(const native_socket_t fd) noexcept
        {
            return fd == invalid_socket ? INVALID_SOCKET : static_cast<SOCKET>(fd);
        }

        native_socket_t from_win(const SOCKET s) noexcept
        {
            return s == INVALID_SOCKET ? invalid_socket : static_cast<native_socket_t>(s);
        }

        std::string last_socket_error()
        {
            return std::format("WSA error {}", ::WSAGetLastError());
        }

        bool set_nonblocking(const SOCKET s) noexcept
        {
            u_long mode = 1;
            return ::ioctlsocket(s, FIONBIO, &mode) == 0;
        }
#else
        std::string last_socket_error()
        {
            return std::strerror(errno);
        }

        bool set_nonblocking(const int fd) noexcept
        {
            const int flags = ::fcntl(fd, F_GETFL, 0);
            if (flags < 0) return false;
            return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
        }
#endif

        int ipv4_priority(const uint32_t host_order_ip) noexcept
        {
            const uint8_t a = static_cast<uint8_t>((host_order_ip >> 24) & 0xFFu);
            const uint8_t b = static_cast<uint8_t>((host_order_ip >> 16) & 0xFFu);
            if (a == 127) return 0; // loopback
            if (a == 169 && b == 254) return 1; // link-local APIPA
            if (a == 192 && b == 168) return 4; // typical home/office LAN
            if (a == 10) return 3;
            if (a == 172 && b >= 16 && b <= 31) return 3;
            return 2;
        }
    }

    socket_runtime_guard::socket_runtime_guard()
    {
#ifdef _WIN32
        WSADATA wsa{};
        m_ok = (::WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#else
        m_ok = true;
#endif
    }

    socket_runtime_guard::~socket_runtime_guard()
    {
#ifdef _WIN32
        if (m_ok)
        {
            ::WSACleanup();
        }
#endif
    }

    wakeup_channel::~wakeup_channel()
    {
        close();
    }

    std::expected<void, std::string> wakeup_channel::open()
    {
        close();
#ifdef _WIN32
        // Loopback socket pair strictly bound to 127.0.0.1 (never triggers Windows Firewall).
        SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET)
        {
            return std::unexpected{last_socket_error()};
        }

        const int exclusive = 1;
        ::setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));

        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port        = 0;

        if (::bind(listener, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0
            || ::listen(listener, 1) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(listener);
            return std::unexpected{err};
        }

        int addr_len = sizeof(addr);
        if (::getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &addr_len) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(listener);
            return std::unexpected{err};
        }

        SOCKET writer = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (writer == INVALID_SOCKET)
        {
            const std::string err = last_socket_error();
            ::closesocket(listener);
            return std::unexpected{err};
        }

        if (::connect(writer, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(writer);
            ::closesocket(listener);
            return std::unexpected{err};
        }

        sockaddr_in writer_local{};
        int         writer_local_len = sizeof(writer_local);
        if (::getsockname(writer, reinterpret_cast<sockaddr*>(&writer_local), &writer_local_len) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(writer);
            ::closesocket(listener);
            return std::unexpected{err};
        }

        sockaddr_in peer_addr{};
        int         peer_len = sizeof(peer_addr);
        SOCKET      reader   = ::accept(listener, reinterpret_cast<sockaddr*>(&peer_addr), &peer_len);
        ::closesocket(listener);
        if (reader == INVALID_SOCKET)
        {
            const std::string err = last_socket_error();
            ::closesocket(writer);
            return std::unexpected{err};
        }

        // Reject loopback hijack: accepted peer must match our own writer endpoint.
        if (peer_addr.sin_family != AF_INET
            || peer_addr.sin_addr.s_addr != writer_local.sin_addr.s_addr
            || peer_addr.sin_port != writer_local.sin_port)
        {
            ::closesocket(reader);
            ::closesocket(writer);
            return std::unexpected{"wakeup loopback peer mismatch"};
        }

        const int nodelay = 1;
        ::setsockopt(writer, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        ::setsockopt(reader, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        set_nonblocking(reader);
        set_nonblocking(writer);

        std::lock_guard lock{m_signal_mutex};
        m_read_fd  = from_win(reader);
        m_write_fd = from_win(writer);
        return {};
#elif defined(__linux__)
        const int efd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (efd >= 0)
        {
            m_read_fd    = efd;
            m_write_fd   = efd;
            m_is_eventfd = true;
            return {};
        }
        int fds[2]{-1, -1};
        if (::pipe(fds) != 0)
        {
            return std::unexpected{last_socket_error()};
        }
        set_nonblocking(fds[0]);
        set_nonblocking(fds[1]);
        ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        m_read_fd  = fds[0];
        m_write_fd = fds[1];
        return {};
#else
        int fds[2]{-1, -1};
        if (::pipe(fds) != 0)
        {
            return std::unexpected{last_socket_error()};
        }
        set_nonblocking(fds[0]);
        set_nonblocking(fds[1]);
        ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        m_read_fd  = fds[0];
        m_write_fd = fds[1];
        return {};
#endif
    }

    void wakeup_channel::close() noexcept
    {
#ifdef _WIN32
        std::lock_guard lock{m_signal_mutex};
        if (m_read_fd != invalid_socket)
        {
            ::closesocket(to_win(m_read_fd));
            m_read_fd = invalid_socket;
        }
        if (m_write_fd != invalid_socket)
        {
            ::closesocket(to_win(m_write_fd));
            m_write_fd = invalid_socket;
        }
#else
        if (m_is_eventfd)
        {
            if (m_read_fd != invalid_socket)
            {
                ::close(static_cast<int>(m_read_fd));
            }
            m_read_fd    = invalid_socket;
            m_write_fd   = invalid_socket;
            m_is_eventfd = false;
            return;
        }
        if (m_read_fd != invalid_socket)
        {
            ::close(static_cast<int>(m_read_fd));
            m_read_fd = invalid_socket;
        }
        if (m_write_fd != invalid_socket)
        {
            ::close(static_cast<int>(m_write_fd));
            m_write_fd = invalid_socket;
        }
#endif
    }

    void wakeup_channel::signal() noexcept
    {
#ifdef _WIN32
        std::lock_guard lock{m_signal_mutex};
        if (m_write_fd == invalid_socket)
        {
            return;
        }
        const char byte = 1;
        ::send(to_win(m_write_fd), &byte, 1, 0);
#else
        if (m_write_fd == invalid_socket)
        {
            return;
        }
        if (m_is_eventfd)
        {
            const uint64_t one = 1;
            const auto     n   = ::write(static_cast<int>(m_write_fd), &one, sizeof(one));
            (void)n;
        }
        else
        {
            const char byte = 1;
            const auto n    = ::write(static_cast<int>(m_write_fd), &byte, 1);
            (void)n;
        }
#endif
    }

    void wakeup_channel::drain() noexcept
    {
        if (m_read_fd == invalid_socket)
        {
            return;
        }
#ifdef _WIN32
        char buf[64];
        while (::recv(to_win(m_read_fd), buf, sizeof(buf), 0) > 0)
        {
        }
#else
        if (m_is_eventfd)
        {
            uint64_t val = 0;
            while (::read(static_cast<int>(m_read_fd), &val, sizeof(val)) > 0)
            {
            }
        }
        else
        {
            char buf[64];
            while (::read(static_cast<int>(m_read_fd), buf, sizeof(buf)) > 0)
            {
            }
        }
#endif
    }

    std::expected<native_socket_t, std::string> create_listen_socket(const std::string_view bind_host,
                                                                     const uint16_t         port,
                                                                     uint16_t&              actual_port)
    {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port   = ::htons(port);

        if (bind_host.empty() || bind_host == "0.0.0.0" || bind_host == "*")
        {
            addr.sin_addr.s_addr = ::htonl(INADDR_ANY);
        }
        else
        {
            std::string host_str{bind_host};
            if (::inet_pton(AF_INET, host_str.c_str(), &addr.sin_addr) != 1)
            {
                return std::unexpected{std::format("invalid IPv4 bind address: {}", host_str)};
            }
        }

#ifdef _WIN32
        SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET)
        {
            return std::unexpected{last_socket_error()};
        }

        // Prevent Windows port hijacking (never SO_REUSEADDR on Windows!).
        const int exclusive = 1;
        ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive));

        if (::bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(s);
            return std::unexpected{err};
        }

        if (::listen(s, 64) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(s);
            return std::unexpected{err};
        }

        sockaddr_in bound{};
        int         bound_len = sizeof(bound);
        if (::getsockname(s, reinterpret_cast<sockaddr*>(&bound), &bound_len) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(s);
            return std::unexpected{err};
        }
        actual_port = ::ntohs(bound.sin_port);

        if (!set_nonblocking(s))
        {
            const std::string err = last_socket_error();
            ::closesocket(s);
            return std::unexpected{err};
        }
        return from_win(s);
#else
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
        {
            return std::unexpected{last_socket_error()};
        }
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);

        const int reuse = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

        if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const std::string err = last_socket_error();
            ::close(fd);
            return std::unexpected{err};
        }

        if (::listen(fd, 64) != 0)
        {
            const std::string err = last_socket_error();
            ::close(fd);
            return std::unexpected{err};
        }

        sockaddr_in bound{};
        socklen_t   bound_len = sizeof(bound);
        if (::getsockname(fd, reinterpret_cast<sockaddr*>(&bound), &bound_len) != 0)
        {
            const std::string err = last_socket_error();
            ::close(fd);
            return std::unexpected{err};
        }
        actual_port = ::ntohs(bound.sin_port);

        if (!set_nonblocking(fd))
        {
            const std::string err = last_socket_error();
            ::close(fd);
            return std::unexpected{err};
        }
        return fd;
#endif
    }

    native_socket_t accept_nonblocking(const native_socket_t listen_fd) noexcept
    {
        if (listen_fd == invalid_socket)
        {
            return invalid_socket;
        }
#ifdef _WIN32
        SOCKET c = ::accept(to_win(listen_fd), nullptr, nullptr);
        if (c == INVALID_SOCKET)
        {
            return invalid_socket;
        }
        set_nonblocking(c);
        const int nodelay = 1;
        ::setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        return from_win(c);
#else
        const int c = ::accept(static_cast<int>(listen_fd), nullptr, nullptr);
        if (c < 0)
        {
            return invalid_socket;
        }
        ::fcntl(c, F_SETFD, FD_CLOEXEC);
        set_nonblocking(c);
        const int nodelay = 1;
        ::setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
        return c;
#endif
    }

    io_status recv_nonblocking(const native_socket_t fd, char* const buf, const size_t cap, size_t& out_n) noexcept
    {
        out_n = 0;
#ifdef _WIN32
        const int n = ::recv(to_win(fd), buf, static_cast<int>(std::min<size_t>(cap, 1024 * 1024)), 0);
        if (n > 0)
        {
            out_n = static_cast<size_t>(n);
            return io_status::ok;
        }
        if (n == 0)
        {
            return io_status::closed;
        }
        const int err = ::WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAEINTR)
        {
            return io_status::would_block;
        }
        return io_status::error;
#else
        for (;;)
        {
            const ssize_t n = ::recv(static_cast<int>(fd), buf, cap, 0);
            if (n > 0)
            {
                out_n = static_cast<size_t>(n);
                return io_status::ok;
            }
            if (n == 0)
            {
                return io_status::closed;
            }
            if (errno == EINTR)
            {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                return io_status::would_block;
            }
            return io_status::error;
        }
#endif
    }

    io_status send_nonblocking(const native_socket_t fd, const char* const buf, const size_t len, size_t& out_n) noexcept
    {
        out_n = 0;
        if (len == 0)
        {
            return io_status::ok;
        }
#ifdef _WIN32
        const int n = ::send(to_win(fd), buf, static_cast<int>(std::min<size_t>(len, 1024 * 1024)), 0);
        if (n > 0)
        {
            out_n = static_cast<size_t>(n);
            return io_status::ok;
        }
        if (n == 0)
        {
            return io_status::would_block;
        }
        const int err = ::WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAEINTR)
        {
            return io_status::would_block;
        }
        return io_status::error;
#else
        int flags = 0;
#ifdef MSG_NOSIGNAL
        flags |= MSG_NOSIGNAL;
#endif
        for (;;)
        {
            const ssize_t n = ::send(static_cast<int>(fd), buf, len, flags);
            if (n > 0)
            {
                out_n = static_cast<size_t>(n);
                return io_status::ok;
            }
            if (n == 0)
            {
                return io_status::would_block;
            }
            if (errno == EINTR)
            {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                return io_status::would_block;
            }
            return io_status::error;
        }
#endif
    }

    void close_socket(const native_socket_t fd) noexcept
    {
        if (fd == invalid_socket)
        {
            return;
        }
#ifdef _WIN32
        ::closesocket(to_win(fd));
#else
        ::close(static_cast<int>(fd));
#endif
    }

    int socket_poll(std::span<poll_item> items, const int timeout_ms) noexcept
    {
        if (items.empty())
        {
            return 0;
        }

#ifdef _WIN32
        std::vector<WSAPOLLFD> pfds(items.size());
        for (size_t i = 0; i < items.size(); ++i)
        {
            pfds[i].fd      = to_win(items[i].fd);
            pfds[i].events  = 0;
            pfds[i].revents = 0;
            if (items[i].events & poll_flag_read)  pfds[i].events |= POLLRDNORM;
            if (items[i].events & poll_flag_write) pfds[i].events |= POLLWRNORM;
        }

        const int rc = ::WSAPoll(pfds.data(), static_cast<ULONG>(pfds.size()), timeout_ms);
        if (rc <= 0)
        {
            return rc;
        }

        for (size_t i = 0; i < items.size(); ++i)
        {
            uint16_t r = 0;
            if (pfds[i].revents & (POLLRDNORM | POLLIN))  r |= poll_flag_read;
            if (pfds[i].revents & (POLLWRNORM | POLLOUT)) r |= poll_flag_write;
            if (pfds[i].revents & (POLLERR | POLLNVAL))   r |= poll_flag_err;
            if (pfds[i].revents & POLLHUP)                r |= poll_flag_hup;
            items[i].revents = r;
        }
        return rc;
#else
        std::vector<pollfd> pfds(items.size());
        for (size_t i = 0; i < items.size(); ++i)
        {
            pfds[i].fd      = static_cast<int>(items[i].fd);
            pfds[i].events  = 0;
            pfds[i].revents = 0;
            if (items[i].events & poll_flag_read)  pfds[i].events |= POLLIN;
            if (items[i].events & poll_flag_write) pfds[i].events |= POLLOUT;
        }

        int rc = 0;
        do
        {
            rc = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), timeout_ms);
        } while (rc < 0 && errno == EINTR);

        if (rc <= 0)
        {
            return rc;
        }

        for (size_t i = 0; i < items.size(); ++i)
        {
            uint16_t r = 0;
            if (pfds[i].revents & POLLIN)               r |= poll_flag_read;
            if (pfds[i].revents & POLLOUT)              r |= poll_flag_write;
            if (pfds[i].revents & (POLLERR | POLLNVAL)) r |= poll_flag_err;
            if (pfds[i].revents & POLLHUP)              r |= poll_flag_hup;
            items[i].revents = r;
        }
        return rc;
#endif
    }

    std::vector<std::string> enumerate_lan_ipv4()
    {
        struct candidate
        {
            int         prio{};
            std::string addr;
        };
        std::vector<candidate> found;

#ifdef _WIN32
        ULONG                buf_len = 16 * 1024;
        std::vector<uint8_t> buf(buf_len);
        ULONG                rc = ::GetAdaptersAddresses(AF_INET,
                                                         GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                                         nullptr,
                                                         reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()),
                                                         &buf_len);
        if (rc == ERROR_BUFFER_OVERFLOW)
        {
            buf.resize(buf_len);
            rc = ::GetAdaptersAddresses(AF_INET,
                                        GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                        nullptr,
                                        reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()),
                                        &buf_len);
        }
        if (rc == NO_ERROR)
        {
            for (const auto* ad = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buf.data()); ad; ad = ad->Next)
            {
                if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
                {
                    continue;
                }
                for (const auto* ua = ad->FirstUnicastAddress; ua; ua = ua->Next)
                {
                    if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET)
                    {
                        continue;
                    }
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(ua->Address.lpSockaddr);
                    char        ip_buf[INET_ADDRSTRLEN]{};
                    if (::inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf)))
                    {
                        const uint32_t host_ip = ::ntohl(sin->sin_addr.s_addr);
                        const int      prio    = ipv4_priority(host_ip);
                        if (prio > 0)
                        {
                            found.push_back(candidate{prio, ip_buf});
                        }
                    }
                }
            }
        }
#else
        ifaddrs* list = nullptr;
        if (::getifaddrs(&list) == 0 && list)
        {
            for (const ifaddrs* ifa = list; ifa; ifa = ifa->ifa_next)
            {
                if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
                {
                    continue;
                }
                if (!(ifa->ifa_flags & IFF_UP) || (ifa->ifa_flags & IFF_LOOPBACK))
                {
                    continue;
                }
                const auto* sin = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
                char        ip_buf[INET_ADDRSTRLEN]{};
                if (::inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf)))
                {
                    const uint32_t host_ip = ::ntohl(sin->sin_addr.s_addr);
                    const int      prio    = ipv4_priority(host_ip);
                    if (prio > 0)
                    {
                        found.push_back(candidate{prio, ip_buf});
                    }
                }
            }
            ::freeifaddrs(list);
        }
#endif

        std::ranges::sort(found, [](const candidate& a, const candidate& b)
        {
            if (a.prio != b.prio) return a.prio > b.prio;
            return a.addr < b.addr;
        });

        std::vector<std::string> out;
        for (const auto& c : found)
        {
            if (std::ranges::find(out, c.addr) == out.end())
            {
                out.push_back(c.addr);
            }
        }
        if (out.empty())
        {
            out.emplace_back("127.0.0.1");
        }
        return out;
    }

    namespace
    {
        bool set_recv_timeout_ms(const native_socket_t fd, const int timeout_ms) noexcept
        {
#ifdef _WIN32
            const DWORD ms = static_cast<DWORD>(std::max(1, timeout_ms));
            return ::setsockopt(to_win(fd), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms)) == 0;
#else
            timeval tv{};
            tv.tv_sec  = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            return ::setsockopt(static_cast<int>(fd), SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0;
#endif
        }

        bool set_send_timeout_ms(const native_socket_t fd, const int timeout_ms) noexcept
        {
#ifdef _WIN32
            const DWORD ms = static_cast<DWORD>(std::max(1, timeout_ms));
            return ::setsockopt(to_win(fd), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms)) == 0;
#else
            timeval tv{};
            tv.tv_sec  = timeout_ms / 1000;
            tv.tv_usec = (timeout_ms % 1000) * 1000;
            return ::setsockopt(static_cast<int>(fd), SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
#endif
        }
    }

    std::expected<native_socket_t, std::string> connect_loopback_blocking(const uint16_t port, const int timeout_ms)
    {
        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port        = ::htons(port);

#ifdef _WIN32
        SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) return std::unexpected{last_socket_error()};
        const native_socket_t fd = from_win(s);
        (void)set_recv_timeout_ms(fd, timeout_ms);
        (void)set_send_timeout_ms(fd, timeout_ms);
        if (::connect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const std::string err = last_socket_error();
            ::closesocket(s);
            return std::unexpected{err};
        }
        return fd;
#else
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return std::unexpected{last_socket_error()};
        (void)set_recv_timeout_ms(fd, timeout_ms);
        (void)set_send_timeout_ms(fd, timeout_ms);
        if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
        {
            const std::string err = last_socket_error();
            ::close(fd);
            return std::unexpected{err};
        }
        return fd;
#endif
    }

    bool send_all_blocking(const native_socket_t fd, const std::string_view data) noexcept
    {
        size_t sent = 0;
        while (sent < data.size())
        {
#ifdef _WIN32
            const int n = ::send(to_win(fd), data.data() + sent, static_cast<int>(data.size() - sent), 0);
            if (n <= 0) return false;
            sent += static_cast<size_t>(n);
#else
            int flags = 0;
#ifdef MSG_NOSIGNAL
            flags |= MSG_NOSIGNAL;
#endif
            const ssize_t n = ::send(static_cast<int>(fd), data.data() + sent, data.size() - sent, flags);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            sent += static_cast<size_t>(n);
#endif
        }
        return true;
    }

    std::string recv_all_blocking(const native_socket_t fd, const size_t max_bytes)
    {
        std::string out;
        char        buf[16384];
        while (out.size() < max_bytes)
        {
            const size_t want = std::min<size_t>(sizeof(buf), max_bytes - out.size());
#ifdef _WIN32
            const int n = ::recv(to_win(fd), buf, static_cast<int>(want), 0);
            if (n <= 0) break;
            out.append(buf, static_cast<size_t>(n));
#else
            const ssize_t n = ::recv(static_cast<int>(fd), buf, want, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            out.append(buf, static_cast<size_t>(n));
#endif
        }
        return out;
    }
}
