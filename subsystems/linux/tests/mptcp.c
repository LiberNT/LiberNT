/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the Linux MPTCP socket ABI and TCP fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <arpa/inet.h>
#include <errno.h>
#include <linux/mptcp.h>
#include <linux/tcp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef SOL_MPTCP
#define SOL_MPTCP 284
#endif

static unsigned checks, failures;

static int check(int result, int line, const char *expression)
{
    ++checks;
    if (!result)
    {
        ++failures;
        printf("MPTCP failure at %d, %s (errno %d)\n", line, expression, errno);
    }
    return result;
}

#define CHECK(expr) check(!!(expr), __LINE__, #expr)

static void query(int fd, int protocol, int active, int connected)
{
    struct mptcp_info info;
    struct {
        struct mptcp_subflow_data header;
        struct mptcp_subflow_addrs pair;
    } paths = { .header = { sizeof(paths.header), 0, 0, sizeof(paths.pair) } };
    socklen_t len;
    int value;

    len = sizeof(value);
    CHECK(getsockopt(fd, SOL_SOCKET, SO_PROTOCOL, &value, &len) == 0 && len == sizeof(value) && value == protocol);
    len = sizeof(value);
    CHECK(getsockopt(fd, IPPROTO_TCP, TCP_IS_MPTCP, &value, &len) == 0 && len == sizeof(value) && value == active);
    len = sizeof(info);
    if (!active)
    {
        int family;
        socklen_t size = sizeof(family);

        CHECK(getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &family, &size) == 0);
        CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_INFO, &info, &len) == -1 && errno == (family == AF_INET6 ? ENOPROTOOPT : EOPNOTSUPP));
        return;
    }
    if (!CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0 && len == sizeof(info)))
        return;
    CHECK(!!(info.mptcpi_flags & MPTCP_INFO_FLAG_REMOTE_KEY_RECEIVED) == connected);
    CHECK(!(info.mptcpi_flags & MPTCP_INFO_FLAG_FALLBACK));
    CHECK(connected ? info.mptcpi_subflows_total >= 1 : info.mptcpi_subflows_total == 0);
    len = 3;
    memset(&info, 0xff, sizeof(info));
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0 && len == 3 && info.mptcpi_subflows_max == 0xff);
    len = sizeof(paths.header) - 1;
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_SUBFLOW_ADDRS, &paths, &len) == -1 && errno == EINVAL);
    len = sizeof(paths);
    paths.header.num_subflows = 1;
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_TCPINFO, &paths, &len) == -1 && errno == EINVAL);
    paths.header.num_subflows = 0;
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_SUBFLOW_ADDRS, &paths, &len) == 0);
    CHECK(paths.header.size_kernel == sizeof(paths.pair));
    CHECK(len == (connected ? sizeof(paths) : sizeof(paths.header)));
    CHECK(connected ? paths.header.num_subflows >= 1 : paths.header.num_subflows == 0);
}

static void details(int fd, int family, uint16_t port, size_t bytes)
{
    struct mptcp_full_info full = {0};
    struct mptcp_subflow_info subflow = {0};
    struct tcp_info tcp = {0};
    struct {
        struct mptcp_subflow_data header;
        struct tcp_info tcp;
    } data = { .header = { sizeof(data.header), 0, 0, sizeof(tcp) } };
    struct {
        struct mptcp_subflow_data header;
        struct mptcp_subflow_addrs pair;
    } paths = { .header = { sizeof(paths.header), 0, 0, sizeof(paths.pair) } };
    socklen_t len = sizeof(data);

    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_TCPINFO, &data, &len) == 0 && len == sizeof(data));
    CHECK(data.header.size_kernel == sizeof(tcp) && data.header.num_subflows >= 1);
    CHECK(data.tcp.tcpi_state == 1 && data.tcp.tcpi_snd_mss != 0);
    len = sizeof(paths);
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_SUBFLOW_ADDRS, &paths, &len) == 0 && len == sizeof(paths));
    CHECK(paths.pair.sa_local.sa_family == family && paths.pair.sa_remote.sa_family == family);
    CHECK((family == AF_INET ? paths.pair.sin_remote.sin_port : paths.pair.sin6_remote.sin6_port) == port);
    full.size_arrays_user = 1;
    full.size_tcpinfo_user = sizeof(tcp);
    full.size_sfinfo_user = sizeof(subflow);
    full.subflow_info = (uintptr_t)&subflow;
    full.tcp_info = (uintptr_t)&tcp;
    len = sizeof(full);
    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_FULL_INFO, &full, &len) == 0 && len == sizeof(full));
    CHECK(full.size_tcpinfo_kernel == sizeof(tcp) && full.size_sfinfo_kernel == sizeof(subflow));
    CHECK(full.num_subflows >= 1 && subflow.id != 0 && tcp.tcpi_state == 1);
    CHECK(subflow.addrs.sa_family == family && subflow.addrs.sa_remote.sa_family == family);
    if (family == AF_INET)
    {
        CHECK(subflow.addrs.sin_local.sin_addr.s_addr == paths.pair.sin_local.sin_addr.s_addr);
        CHECK(subflow.addrs.sin_remote.sin_addr.s_addr == paths.pair.sin_remote.sin_addr.s_addr);
    }
    else
    {
        CHECK(IN6_ARE_ADDR_EQUAL(&subflow.addrs.sin6_local.sin6_addr, &paths.pair.sin6_local.sin6_addr));
        CHECK(IN6_ARE_ADDR_EQUAL(&subflow.addrs.sin6_remote.sin6_addr, &paths.pair.sin6_remote.sin6_addr));
    }
    CHECK(tcp.tcpi_bytes_sent >= bytes && tcp.tcpi_bytes_received >= bytes);
    CHECK(tcp.tcpi_data_segs_in && tcp.tcpi_data_segs_out);
    CHECK(tcp.tcpi_segs_in >= tcp.tcpi_data_segs_in && tcp.tcpi_segs_out >= tcp.tcpi_data_segs_out);
    CHECK(tcp.tcpi_snd_wnd && tcp.tcpi_rcv_space);
    CHECK(tcp.tcpi_pacing_rate && tcp.tcpi_max_pacing_rate == UINT64_MAX);
    CHECK(data.tcp.tcpi_pacing_rate && data.tcp.tcpi_max_pacing_rate == UINT64_MAX);
    CHECK(full.mptcp_info.mptcpi_bytes_received == bytes && full.mptcp_info.mptcpi_bytes_sent >= bytes);
}

static void run(int family, int server_protocol, int client_protocol)
{
    struct sockaddr_storage storage = {0}, peer = {0};
    struct sockaddr_in *v4 = (void *)&storage;
    struct sockaddr_in6 *v6 = (void *)&storage;
    struct sockaddr *address = (void *)&storage;
    socklen_t len = family == AF_INET ? sizeof(*v4) : sizeof(*v6);
    socklen_t peer_len = sizeof(peer);
    int negotiated = server_protocol == IPPROTO_MPTCP && client_protocol == IPPROTO_MPTCP;
    int listener = socket(family, SOCK_STREAM, server_protocol);
    int client = socket(family, SOCK_STREAM | SOCK_CLOEXEC, client_protocol);
    int server = -1;
    const char message[] = "Linux MPTCP";
    char received[sizeof(message)];

    printf("MPTCP family %d listener %d client %d\n", family, server_protocol, client_protocol);
    if (!CHECK(listener >= 0 && client >= 0))
        goto done;
    query(client, client_protocol, client_protocol == IPPROTO_MPTCP, 0);
    address->sa_family = family;
    if (family == AF_INET)
        v4->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    else
        v6->sin6_addr = in6addr_loopback;
    if (!CHECK(bind(listener, address, len) == 0) || !CHECK(listen(listener, 4) == 0) ||
        !CHECK(getsockname(listener, address, &len) == 0 && address->sa_family == family) ||
        !CHECK((family == AF_INET ? v4->sin_port : v6->sin6_port) != 0) ||
        !CHECK(connect(client, address, len) == 0))
        goto done;
    server = accept(listener, (struct sockaddr *)&peer, &peer_len);
    if (!CHECK(server >= 0 && peer.ss_family == family && peer_len == len))
        goto done;
    query(client, client_protocol, negotiated, 1);
    query(server, negotiated ? IPPROTO_MPTCP : IPPROTO_TCP, negotiated, 1);
    if (!CHECK(write(client, message, sizeof(message)) == sizeof(message)) ||
        !CHECK(recv(server, received, sizeof(received), MSG_WAITALL) == sizeof(received)) ||
        !CHECK(memcmp(received, message, sizeof(message)) == 0) ||
        !CHECK(write(server, message, sizeof(message)) == sizeof(message)) ||
        !CHECK(recv(client, received, sizeof(received), MSG_WAITALL) == sizeof(received)) ||
        !CHECK(memcmp(received, message, sizeof(message)) == 0))
        goto done;
    if (negotiated)
    {
        struct {
            struct mptcp_subflow_data header;
            struct tcp_info tcp;
        } data = { .header = { sizeof(data.header), 0, 0, sizeof(data.tcp) } };

        details(client, family, family == AF_INET ? v4->sin_port : v6->sin6_port, sizeof(message));
        if (CHECK(shutdown(server, SHUT_WR) == 0) && CHECK(read(client, received, 1) == 0))
        {
            len = sizeof(data);
            CHECK(getsockopt(client, SOL_MPTCP, MPTCP_TCPINFO, &data, &len) == 0 && data.tcp.tcpi_state == 1);
        }
    }
done:
    if (server >= 0)
        CHECK(close(server) == 0);
    if (client >= 0)
        CHECK(close(client) == 0);
    if (listener >= 0)
        CHECK(close(listener) == 0);
}

static void dual_stack(int protocol, int mapped)
{
    struct sockaddr_in6 addr = { .sin6_family = AF_INET6 }, peer = {0};
    struct sockaddr_in dest = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    int listener = socket(AF_INET6, SOCK_STREAM, protocol);
    int client = socket(mapped ? AF_INET6 : AF_INET, SOCK_STREAM, protocol);
    int server = -1, only = 1;
    socklen_t len = sizeof(addr);

    if (!CHECK(listener >= 0 && client >= 0))
        goto done;
    if (mapped)
        CHECK(inet_pton(AF_INET6, "::ffff:127.0.0.1", &addr.sin6_addr) == 1);
    if (!CHECK(bind(listener, (void *)&addr, len) == 0) || !CHECK(listen(listener, 4) == 0) ||
        !CHECK(getsockname(listener, (void *)&addr, &len) == 0 && addr.sin6_port))
        goto done;
    CHECK(setsockopt(listener, IPPROTO_IPV6, IPV6_V6ONLY, &only, sizeof(only)) == -1 && errno == EINVAL);
    dest.sin_port = addr.sin6_port;
    if (!CHECK(connect(client, mapped ? (void *)&addr : (void *)&dest, mapped ? sizeof(addr) : sizeof(dest)) == 0))
        goto done;
    server = accept(listener, (void *)&peer, &len);
    if (!CHECK(server >= 0 && len == sizeof(peer)))
        goto done;
    CHECK(peer.sin6_family == AF_INET6 && IN6_IS_ADDR_V4MAPPED(&peer.sin6_addr));
    query(server, protocol, protocol == IPPROTO_MPTCP, 1);
done:
    if (server >= 0)
        CHECK(close(server) == 0);
    if (client >= 0)
        CHECK(close(client) == 0);
    if (listener >= 0)
        CHECK(close(listener) == 0);
}

static void v6_only(void)
{
    int fd = socket(AF_INET6, SOCK_STREAM, IPPROTO_MPTCP);
    int one = 1;
    struct sockaddr_in6 addr = { .sin6_family = AF_INET6, .sin6_port = htons(80) };

    if (!CHECK(fd >= 0))
        return;
    CHECK(setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof(one)) == 0);
    CHECK(inet_pton(AF_INET6, "::ffff:127.0.0.1", &addr.sin6_addr) == 1);
    CHECK(bind(fd, (void *)&addr, sizeof(addr)) == -1 && errno == EINVAL);
    CHECK(connect(fd, (void *)&addr, sizeof(addr)) == -1 && errno == ENETUNREACH);
    CHECK(close(fd) == 0);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(socket(AF_INET, SOCK_DGRAM, IPPROTO_MPTCP) == -1 && errno == EPROTONOSUPPORT);
    run(AF_INET, IPPROTO_MPTCP, IPPROTO_MPTCP);
    run(AF_INET6, IPPROTO_MPTCP, IPPROTO_MPTCP);
    run(AF_INET, IPPROTO_TCP, IPPROTO_MPTCP);
    run(AF_INET, IPPROTO_MPTCP, IPPROTO_TCP);
    dual_stack(IPPROTO_MPTCP, 0);
    dual_stack(IPPROTO_MPTCP, 1);
    dual_stack(IPPROTO_TCP, 0);
    dual_stack(IPPROTO_TCP, 1);
    v6_only();
    printf("MPTCP %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
