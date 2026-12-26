/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check MPTCP limits, endpoints and event subscriptions through Generic Netlink
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _GNU_SOURCE
#include <net/if.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/mptcp.h>
#include <linux/tcp.h>
#include <stdint.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef SOL_MPTCP
#define SOL_MPTCP 284
#endif
#include <linux/genetlink.h>
#include <linux/netlink.h>

struct message
{
    struct nlmsghdr nl;
    struct genlmsghdr gen;
    unsigned char data[4096];
};

static unsigned checks, failures;

static int check(int result, int line, const char *expression)
{
    ++checks;
    if (!result)
    {
        ++failures;
        printf("PM failure at %d, %s (errno %d)\n", line, expression, errno);
    }
    return result;
}

#define CHECK(expr) check(!!(expr), __LINE__, #expr)

static void attribute(struct message *msg, unsigned type, const void *value, size_t size)
{
    struct nlattr *attr = (void *)((char *)msg + msg->nl.nlmsg_len);

    attr->nla_type = type;
    attr->nla_len = NLA_HDRLEN + size;
    memcpy((char *)attr + NLA_HDRLEN, value, size);
    msg->nl.nlmsg_len += NLA_ALIGN(attr->nla_len);
}

static int read_value(struct message *msg, unsigned type, void *value, size_t size)
{
    unsigned offset = NLMSG_HDRLEN + GENL_HDRLEN;
    unsigned length = msg->nl.nlmsg_len;

    while (offset + NLA_HDRLEN <= length)
    {
        struct nlattr *attr = (void *)((char *)msg + offset);

        if (attr->nla_len < NLA_HDRLEN || attr->nla_len > length - offset)
            return 0;
        if (attr->nla_type == type && attr->nla_len == NLA_HDRLEN + size)
        {
            memcpy(value, (char *)attr + NLA_HDRLEN, size);
            return 1;
        }
        offset += NLA_ALIGN(attr->nla_len);
    }
    return 0;
}

static int transact(int fd, struct message *msg, uint16_t family, unsigned cmd)
{
    static unsigned seq;
    struct sockaddr_nl kernel = { .nl_family = AF_NETLINK };
    ssize_t size;

    msg->nl.nlmsg_type = family;
    msg->nl.nlmsg_seq = ++seq;
    msg->nl.nlmsg_flags = NLM_F_REQUEST;
    if (family != GENL_ID_CTRL && cmd != MPTCP_PM_CMD_GET_LIMITS && cmd != MPTCP_PM_CMD_GET_ADDR)
        msg->nl.nlmsg_flags |= NLM_F_ACK;
    msg->gen.cmd = cmd;
    msg->gen.version = MPTCP_PM_VER;
    if (sendto(fd, msg, msg->nl.nlmsg_len, 0, (void *)&kernel, sizeof(kernel)) != msg->nl.nlmsg_len)
        return -errno;
    size = recv(fd, msg, sizeof(*msg), 0);
    if (size < 0)
        return -errno;
    if ((size_t)size < NLMSG_HDRLEN + GENL_HDRLEN || msg->nl.nlmsg_len > (unsigned)size || msg->nl.nlmsg_seq != seq)
        return -EIO;
    if (msg->nl.nlmsg_type == NLMSG_ERROR)
    {
        int error;
        memcpy(&error, NLMSG_DATA(&msg->nl), sizeof(error));
        return error;
    }
    return msg->nl.nlmsg_type == family ? 0 : -EPROTO;
}

static int limits(int fd, uint16_t family, int set, uint32_t paths, uint32_t accept)
{
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };
    uint32_t a, b;
    int error;

    if (set)
    {
        attribute(&msg, MPTCP_PM_ATTR_SUBFLOWS, &paths, sizeof(paths));
        attribute(&msg, MPTCP_PM_ATTR_RCV_ADD_ADDRS, &accept, sizeof(accept));
        return transact(fd, &msg, family, MPTCP_PM_CMD_SET_LIMITS);
    }
    error = transact(fd, &msg, family, MPTCP_PM_CMD_GET_LIMITS);
    if (error)
        return error;
    return read_value(&msg, MPTCP_PM_ATTR_SUBFLOWS, &a, sizeof(a)) && a == paths &&
           read_value(&msg, MPTCP_PM_ATTR_RCV_ADD_ADDRS, &b, sizeof(b)) && b == accept ? 0 : -EINVAL;
}

static struct nlattr *find_attr(void *data, size_t length, int type)
{
    while (length >= NLA_HDRLEN)
    {
        struct nlattr *attr = data;
        size_t step = NLA_ALIGN(attr->nla_len);

        if (attr->nla_len < NLA_HDRLEN || step > length)
            break;
        if ((attr->nla_type & NLA_TYPE_MASK) == type)
            return attr;
        data = (char *)data + step;
        length -= step;
    }
    return NULL;
}

static int event_group(struct message *msg)
{
    struct nlattr *groups = find_attr(msg->data, msg->nl.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN, CTRL_ATTR_MCAST_GROUPS);

    if (groups)
    {
        unsigned left = groups->nla_len - NLA_HDRLEN;
        struct nlattr *group = groups + 1;

        while (left >= NLA_HDRLEN && group->nla_len >= NLA_HDRLEN && (unsigned)NLA_ALIGN(group->nla_len) <= left)
        {
            struct nlattr *name = find_attr(group + 1, group->nla_len - NLA_HDRLEN, CTRL_ATTR_MCAST_GRP_NAME);
            struct nlattr *id = find_attr(group + 1, group->nla_len - NLA_HDRLEN, CTRL_ATTR_MCAST_GRP_ID);
            int value;

            if (name && id && name->nla_len == NLA_HDRLEN + sizeof(MPTCP_PM_EV_GRP_NAME) &&
                !memcmp(name + 1, MPTCP_PM_EV_GRP_NAME, sizeof(MPTCP_PM_EV_GRP_NAME)) &&
                id->nla_len == NLA_HDRLEN + sizeof(value))
            {
                memcpy(&value, id + 1, sizeof(value));
                return value;
            }
            left -= NLA_ALIGN(group->nla_len);
            group = (void *)((char *)group + NLA_ALIGN(group->nla_len));
        }
    }
    return 0;
}

static int group_id;

static int endpoint(int fd, uint16_t family, unsigned cmd, uint8_t id, int ipv6, uint32_t flags)
{
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };
    struct nlattr *nest = (void *)msg.data;
    uint16_t af = ipv6 ? AF_INET6 : AF_INET;
    unsigned char address[16];
    int result;

    inet_pton(af, ipv6 ? "2001:db8::8" : "192.0.2.42", address);
    if (cmd != MPTCP_PM_CMD_FLUSH_ADDRS)
    {
        attribute(&msg, MPTCP_PM_ATTR_ADDR | NLA_F_NESTED, &af, 0);
        attribute(&msg, MPTCP_PM_ADDR_ATTR_ID, &id, sizeof(id));
        if (cmd == MPTCP_PM_CMD_ADD_ADDR)
        {
            attribute(&msg, MPTCP_PM_ADDR_ATTR_FAMILY, &af, sizeof(af));
            attribute(&msg, ipv6 ? MPTCP_PM_ADDR_ATTR_ADDR6 : MPTCP_PM_ADDR_ATTR_ADDR4, address, ipv6 ? 16 : 4);
        }
        if (cmd == MPTCP_PM_CMD_ADD_ADDR || cmd == MPTCP_PM_CMD_SET_FLAGS)
            attribute(&msg, MPTCP_PM_ADDR_ATTR_FLAGS, &flags, sizeof(flags));
        nest->nla_len = msg.nl.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN;
    }
    result = transact(fd, &msg, family, cmd);
    if (result == 0 && cmd == MPTCP_PM_CMD_GET_ADDR)
    {
        struct nlattr *addr = find_attr(msg.data, msg.nl.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN, MPTCP_PM_ATTR_ADDR);
        uint32_t actual;
        uint8_t actual_id;
        uint16_t actual_af;
        unsigned char actual_address[16];

        if (!addr || addr->nla_len < NLA_HDRLEN)
            return -EIO;
        msg.nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN + addr->nla_len - NLA_HDRLEN;
        memmove(msg.data, addr + 1, addr->nla_len - NLA_HDRLEN);
        if (!read_value(&msg, MPTCP_PM_ADDR_ATTR_ID, &actual_id, sizeof(actual_id)) || actual_id != id ||
            !read_value(&msg, MPTCP_PM_ADDR_ATTR_FAMILY, &actual_af, sizeof(actual_af)) || actual_af != af ||
            !read_value(&msg, MPTCP_PM_ADDR_ATTR_FLAGS, &actual, sizeof(actual)) || actual != flags ||
            !read_value(&msg, ipv6 ? MPTCP_PM_ADDR_ATTR_ADDR6 : MPTCP_PM_ADDR_ATTR_ADDR4, actual_address, ipv6 ? 16 : 4) ||
            memcmp(actual_address, address, ipv6 ? 16 : 4) != 0)
            return -EIO;
    }
    return result;
}

static void listener_port(int fd, uint16_t family, int leave_open)
{
    struct sockaddr_in local = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };
    struct nlattr *nest = (void *)msg.data;
    socklen_t len = sizeof(local);
    uint8_t id = 49;
    uint32_t flags = MPTCP_PM_ADDR_FLAG_SIGNAL;
    uint16_t port;
    int probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (!CHECK(probe >= 0))
        return;
    if (!CHECK(bind(probe, (void *)&local, len) == 0) || !CHECK(getsockname(probe, (void *)&local, &len) == 0))
    {
        close(probe);
        return;
    }
    CHECK(close(probe) == 0);
    port = ntohs(local.sin_port);
    attribute(&msg, MPTCP_PM_ATTR_ADDR | NLA_F_NESTED, &id, 0);
    attribute(&msg, MPTCP_PM_ADDR_ATTR_FAMILY, &local.sin_family, sizeof(local.sin_family));
    attribute(&msg, MPTCP_PM_ADDR_ATTR_ID, &id, sizeof(id));
    attribute(&msg, MPTCP_PM_ADDR_ATTR_ADDR4, &local.sin_addr, sizeof(local.sin_addr));
    attribute(&msg, MPTCP_PM_ADDR_ATTR_PORT, &port, sizeof(port));
    attribute(&msg, MPTCP_PM_ADDR_ATTR_FLAGS, &flags, sizeof(flags));
    nest->nla_len = msg.nl.nlmsg_len - NLMSG_HDRLEN - GENL_HDRLEN;
    CHECK(transact(fd, &msg, family, MPTCP_PM_CMD_ADD_ADDR) == 0);
    probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (CHECK(probe >= 0))
    {
        CHECK(bind(probe, (void *)&local, len) == -1 && errno == EADDRINUSE);
        CHECK(close(probe) == 0);
    }
    if (leave_open)
        return;
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_DEL_ADDR, id, 0, 0) == 0);
    probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (CHECK(probe >= 0))
    {
        CHECK(bind(probe, (void *)&local, len) == 0);
        CHECK(close(probe) == 0);
    }
}

static void endpoints(int fd, uint16_t family)
{
    uint32_t sub = MPTCP_PM_ADDR_FLAG_SUBFLOW, signal = MPTCP_PM_ADDR_FLAG_SIGNAL;
    uint32_t opts = MPTCP_PM_ADDR_FLAG_BACKUP | MPTCP_PM_ADDR_FLAG_FULLMESH;

    CHECK(endpoint(fd, family, MPTCP_PM_CMD_ADD_ADDR, 17, 0, sub) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_GET_ADDR, 17, 0, sub) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_ADD_ADDR, 18, 0, sub) == -EEXIST);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_ADD_ADDR, 17, 1, signal) == -EBUSY);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_ADD_ADDR, 19, 1, signal) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_SET_FLAGS, 17, 0, opts) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_GET_ADDR, 17, 0, sub | opts) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_GET_ADDR, 19, 1, signal) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_DEL_ADDR, 17, 0, 0) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_GET_ADDR, 17, 0, sub) == -EINVAL);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_FLUSH_ADDRS, 0, 0, 0) == 0);
    CHECK(endpoint(fd, family, MPTCP_PM_CMD_GET_ADDR, 19, 1, signal) == -EINVAL);
}

static void events(int fd, uint16_t family, int client)
{
    struct mptcp_info info = {0};
    socklen_t len = sizeof(info);
    struct message msg;
    uint32_t token;
    unsigned created = 0, established = 0;
    ssize_t size;

    CHECK(getsockopt(client, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0);
    struct pollfd poller = { .fd = fd, .events = POLLIN };

    CHECK(poll(&poller, 1, 0) == 1 && (poller.revents & POLLIN));
    CHECK(recv(fd, &msg, sizeof(msg), MSG_DONTWAIT | MSG_PEEK) >= (ssize_t)(NLMSG_HDRLEN + GENL_HDRLEN));
    CHECK(poll(&poller, 1, 0) == 1 && (poller.revents & POLLIN));
    while ((size = recv(fd, &msg, sizeof(msg), MSG_DONTWAIT)) > 0)
    {
        uint16_t af, port;
        uint32_t ip;

        if (!CHECK((size_t)size >= NLMSG_HDRLEN + GENL_HDRLEN && msg.nl.nlmsg_len == (unsigned)size &&
                   msg.nl.nlmsg_seq == 0 && msg.nl.nlmsg_type == family))
            break;
        if (!read_value(&msg, MPTCP_ATTR_TOKEN, &token, sizeof(token)) || token != info.mptcpi_token)
            continue;
        if (msg.gen.cmd != MPTCP_EVENT_CREATED && msg.gen.cmd != MPTCP_EVENT_ESTABLISHED)
            continue;
        CHECK(read_value(&msg, MPTCP_ATTR_FAMILY, &af, sizeof(af)) && af == AF_INET);
        CHECK(read_value(&msg, MPTCP_ATTR_SPORT, &port, sizeof(port)) && port);
        CHECK(read_value(&msg, MPTCP_ATTR_DADDR4, &ip, sizeof(ip)) && ip == htonl(INADDR_LOOPBACK));
        if (msg.gen.cmd == MPTCP_EVENT_CREATED)
            ++created;
        else
            ++established;
    }
    CHECK(created == 1 && established == 1);
    CHECK(size == -1 && errno == EAGAIN);
    CHECK(poll(&poller, 1, 0) == 0);
}

static uint16_t resolve(int fd)
{
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };
    uint16_t family;

    attribute(&msg, CTRL_ATTR_FAMILY_NAME, MPTCP_PM_NAME, sizeof(MPTCP_PM_NAME));
    if (!CHECK(transact(fd, &msg, GENL_ID_CTRL, CTRL_CMD_GETFAMILY) == 0) ||
        !CHECK(read_value(&msg, CTRL_ATTR_FAMILY_ID, &family, sizeof(family))))
        return 0;
    group_id = event_group(&msg);
    CHECK(group_id > 0);
    return family;
}

static void check_limits(int fd, unsigned paths, unsigned accepted)
{
    struct mptcp_info info = {0};
    socklen_t len = sizeof(info);

    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0);
    CHECK(info.mptcpi_subflows_max == paths && info.mptcpi_add_addr_accepted_max == accepted);
}

static void listener_events(int fd, uint16_t family, int monitor)
{
    struct message msg;
    uint16_t port = 0;
    unsigned seen = 0;

    listener_port(fd, family, 0);
    while (recv(monitor, &msg, sizeof(msg), MSG_DONTWAIT) > 0)
    {
        uint16_t af, actual;
        uint32_t address;

        if (msg.gen.cmd != MPTCP_EVENT_LISTENER_CREATED && msg.gen.cmd != MPTCP_EVENT_LISTENER_CLOSED)
            continue;
        CHECK(msg.gen.cmd == (!seen ? MPTCP_EVENT_LISTENER_CREATED : MPTCP_EVENT_LISTENER_CLOSED));
        CHECK(read_value(&msg, MPTCP_ATTR_FAMILY, &af, sizeof(af)) && af == AF_INET);
        CHECK(read_value(&msg, MPTCP_ATTR_SADDR4, &address, sizeof(address)) && address == htonl(INADDR_LOOPBACK));
        if (CHECK(read_value(&msg, MPTCP_ATTR_SPORT, &actual, sizeof(actual)) && actual))
        {
            if (!seen)
                port = actual;
            CHECK(port == actual);
        }
        ++seen;
    }
    CHECK(seen == 2);
}

static void live(int fd, uint16_t family)
{
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t len = sizeof(addr);
    int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    int client = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    int child = -1;
    int monitor = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    char byte;

    struct sockaddr_nl local = { .nl_family = AF_NETLINK };
    if (!CHECK(monitor >= 0))
        goto done;
    CHECK(bind(monitor, (void *)&local, sizeof(local)) == 0);
    if (group_id)
        CHECK(setsockopt(monitor, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, &group_id, sizeof(group_id)) == 0);

    if (group_id)
        listener_events(fd, family, monitor);

    if (!CHECK(listener >= 0 && client >= 0) || !CHECK(bind(listener, (void *)&addr, len) == 0) ||
        !CHECK(listen(listener, 4) == 0) || !CHECK(getsockname(listener, (void *)&addr, &len) == 0))
        goto done;
    CHECK(limits(fd, family, 1, 1, 2) == 0);
    check_limits(listener, 0, 0);
    check_limits(client, 1, 2);
    if (!CHECK(connect(client, (void *)&addr, len) == 0))
        goto done;
    child = accept(listener, NULL, NULL);
    if (!CHECK(child >= 0))
        goto done;
    check_limits(child, 1, 2);
    if (CHECK(send(client, "1", 1, 0) == 1) && CHECK(recv(child, &byte, 1, 0) == 1) &&
        CHECK(send(child, "2", 1, 0) == 1) && CHECK(recv(client, &byte, 1, 0) == 1))
        events(monitor, family, client);
    CHECK(limits(fd, family, 1, 0, 0) == 0);
    check_limits(client, 0, 0);
    check_limits(child, 0, 0);
    if (group_id)
    {
        struct message msg;
        struct mptcp_info info = {0};
        socklen_t length = sizeof(info);
        unsigned closed = 0;

        CHECK(getsockopt(client, SOL_MPTCP, MPTCP_INFO, &info, &length) == 0);
        if (CHECK(shutdown(client, SHUT_WR) == 0))
            CHECK(recv(child, &byte, 1, 0) == 0);
        CHECK(close(child) == 0);
        child = -1;
        CHECK(recv(client, &byte, 1, 0) == 0);
        CHECK(close(client) == 0);
        client = -1;
        while (recv(monitor, &msg, sizeof(msg), MSG_DONTWAIT) > 0)
        {
            uint32_t token;

            if (msg.gen.cmd == MPTCP_EVENT_CLOSED && read_value(&msg, MPTCP_ATTR_TOKEN, &token, sizeof(token)) &&
                token == info.mptcpi_token)
                ++closed;
        }
        CHECK(closed == 1);
        CHECK(setsockopt(monitor, SOL_NETLINK, NETLINK_DROP_MEMBERSHIP, &group_id, sizeof(group_id)) == 0);
    }
done:
    if (monitor >= 0)
        CHECK(close(monitor) == 0);
    if (child >= 0)
        CHECK(close(child) == 0);
    if (client >= 0)
        CHECK(close(client) == 0);
    if (listener >= 0)
        CHECK(close(listener) == 0);
}

static void path_address(struct message *msg, unsigned type, uint8_t id, uint32_t address, uint16_t port, uint32_t flags)
{
    uint16_t af = AF_INET;
    unsigned start = msg->nl.nlmsg_len;
    struct nlattr *nest = (void *)((char *)msg + start);

    attribute(msg, type | NLA_F_NESTED, &af, 0);
    attribute(msg, MPTCP_PM_ADDR_ATTR_FAMILY, &af, sizeof(af));
    attribute(msg, MPTCP_PM_ADDR_ATTR_ID, &id, sizeof(id));
    attribute(msg, MPTCP_PM_ADDR_ATTR_ADDR4, &address, sizeof(address));
    if (port)
        attribute(msg, MPTCP_PM_ADDR_ATTR_PORT, &port, sizeof(port));
    if (flags)
        attribute(msg, MPTCP_PM_ADDR_ATTR_FLAGS, &flags, sizeof(flags));
    nest->nla_len = msg->nl.nlmsg_len - start;
}

static int command(int fd, uint16_t family, unsigned cmd, uint32_t token, uint8_t id, uint32_t address, uint16_t port, struct sockaddr_in *remote)
{
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };

    attribute(&msg, MPTCP_PM_ATTR_TOKEN, &token, sizeof(token));
    if (cmd == MPTCP_PM_CMD_REMOVE)
        attribute(&msg, MPTCP_PM_ATTR_LOC_ID, &id, sizeof(id));
    else
        path_address(&msg, MPTCP_PM_ATTR_ADDR, id, address, port, cmd == MPTCP_PM_CMD_ANNOUNCE ? MPTCP_PM_ADDR_FLAG_SIGNAL : 0);
    if (remote)
        path_address(&msg, MPTCP_PM_ATTR_ADDR_REMOTE, 0, remote->sin_addr.s_addr, ntohs(remote->sin_port), 0);
    return transact(fd, &msg, family, cmd);
}

static void userspace(int fd, uint16_t family)
{
    const char *path = "/proc/sys/net/mptcp/pm_type";
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct mptcp_info info = {0};
    socklen_t len = sizeof(addr);
    int ctl = open(path, O_WRONLY);
    int listener = -1, client = -1, child = -1;
    uint32_t token;
    char byte;

    if (!CHECK(ctl >= 0))
        return;
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    if (!CHECK(listener >= 0 && bind(listener, (void *)&addr, len) == 0) ||
        !CHECK(listen(listener, 4) == 0 && getsockname(listener, (void *)&addr, &len) == 0))
        goto done;
    if (!CHECK(write(ctl, "1", 1) == 1))
        goto done;
    client = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    CHECK(close(ctl) == 0);
    ctl = open(path, O_WRONLY);
    if (!CHECK(ctl >= 0 && write(ctl, "0", 1) == 1))
        goto done;
    if (!CHECK(client >= 0 && connect(client, (void *)&addr, len) == 0))
        goto done;
    child = accept(listener, NULL, NULL);
    if (!CHECK(child >= 0) || !CHECK(send(client, "a", 1, 0) == 1 && recv(child, &byte, 1, 0) == 1) ||
        !CHECK(send(child, "b", 1, 0) == 1 && recv(client, &byte, 1, 0) == 1))
        goto done;

    len = sizeof(info);
    if (!CHECK(getsockopt(client, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0))
        goto done;
    CHECK(info.mptcpi_subflows_max == 0 && info.mptcpi_add_addr_accepted_max == 0);
    token = info.mptcpi_token;
    CHECK(command(fd, family, MPTCP_PM_CMD_REMOVE, token, 21, 0, 0, NULL) == -EINVAL);
    CHECK(command(fd, family, MPTCP_PM_CMD_ANNOUNCE, token, 21, addr.sin_addr.s_addr, 0, NULL) == 0);
    CHECK(command(fd, family, MPTCP_PM_CMD_ANNOUNCE, token, 21, addr.sin_addr.s_addr, 0, NULL) == 0);
    CHECK(command(fd, family, MPTCP_PM_CMD_REMOVE, token, 21, 0, 0, NULL) == 0);
    CHECK(command(fd, family, MPTCP_PM_CMD_REMOVE, token, 21, 0, 0, NULL) == -EINVAL);
    CHECK(command(fd, family, MPTCP_PM_CMD_SUBFLOW_CREATE, token, 21, addr.sin_addr.s_addr, 0, NULL) == -EINVAL);
    CHECK(command(fd, family, MPTCP_PM_CMD_SUBFLOW_DESTROY, token, 21, addr.sin_addr.s_addr, 0, &addr) == -EINVAL);
    CHECK(command(fd, family, MPTCP_PM_CMD_SUBFLOW_CREATE, token, 21, addr.sin_addr.s_addr, 0, &addr) == 0);
    CHECK(send(client, "c", 1, 0) == 1 && recv(child, &byte, 1, 0) == 1 && byte == 'c');
    if (CHECK(getsockopt(child, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0))
        CHECK(command(fd, family, MPTCP_PM_CMD_ANNOUNCE, info.mptcpi_token, 21, addr.sin_addr.s_addr, 0, NULL) == -EINVAL);
done:
    if (ctl >= 0)
        CHECK(close(ctl) == 0);
    if (client >= 0)
        CHECK(close(client) == 0);
    if (child >= 0)
        CHECK(close(child) == 0);
    if (listener >= 0)
        CHECK(close(listener) == 0);
}

static void namespace_lifetime(void)
{
    if (!CHECK(unshare(CLONE_NEWNET) == 0))
        return;
    for (unsigned keep = 0; keep < 2; ++keep)
    {
        struct ifreq lo = { .ifr_name = "lo" };
        int stream = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
        int control = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
        uint16_t family = CHECK(control >= 0) ? resolve(control) : 0;

        lo.ifr_flags = IFF_UP;
        if (CHECK(stream >= 0) && CHECK(ioctl(stream, SIOCSIFFLAGS, &lo) == 0) && family)
            listener_port(control, family, 1);
        CHECK(close(control) == 0);
        if (!keep)
            CHECK(close(stream) == 0);
        /* Exercise both last-owner paths, process namespace and surviving socket. */
        CHECK(unshare(CLONE_NEWNET) == 0);
        if (keep)
        {
            struct mptcp_info info = {0};
            socklen_t len = sizeof(info);

            CHECK(getsockopt(stream, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0);
            CHECK(info.mptcpi_add_addr_signal_max == 1);
            CHECK(close(stream) == 0);
        }
    }
}

int main(void)
{
    int fd = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    uint16_t family = CHECK(fd >= 0) ? resolve(fd) : 0;

    if (family != 0)
    {
        struct mptcp_info info = {0};
        socklen_t len = sizeof(info);
        int stream;

        CHECK(limits(fd, family, 0, 2, 0) == 0);
        CHECK(limits(fd, family, 1, 0, 0) == 0);
        CHECK(limits(fd, family, 0, 0, 0) == 0);
        CHECK(limits(fd, family, 1, 3, 3) == 0);
        CHECK(limits(fd, family, 0, 3, 3) == 0);
        stream = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
        if (CHECK(stream >= 0))
        {
            CHECK(getsockopt(stream, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0);
            CHECK(info.mptcpi_subflows_max == 3 && info.mptcpi_add_addr_accepted_max == 3);
            CHECK(close(stream) == 0);
        }
        CHECK(limits(fd, family, 1, 1, UINT32_MAX) == -EINVAL);
        CHECK(limits(fd, family, 0, 3, 3) == 0);
        endpoints(fd, family);
        live(fd, family);
        CHECK(limits(fd, family, 1, 2, 0) == 0);
        userspace(fd, family);
        namespace_lifetime();
        if (CHECK(setuid(65534) == 0))
        {
            int restricted = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
            struct sockaddr_nl addr = { .nl_family = AF_NETLINK, .nl_pid = 2037 };

            if (CHECK(restricted >= 0) && group_id > 0 && group_id <= 32)
            {
                addr.nl_groups = 1U << (group_id - 1);
                CHECK(bind(restricted, (void *)&addr, sizeof(addr)) == -1 && errno == EPERM);
                addr.nl_groups = 0;
                ++addr.nl_pid;
                CHECK(bind(restricted, (void *)&addr, sizeof(addr)) == 0);
                CHECK(close(restricted) == 0);
            }
            CHECK(endpoint(fd, family, MPTCP_PM_CMD_ADD_ADDR, 2, 0, 0) == -EPERM);
            CHECK(command(fd, family, MPTCP_PM_CMD_REMOVE, 0, 21, 0, 0, NULL) == -EPERM);
            CHECK(limits(fd, family, 1, 3, 3) == -EPERM);
            CHECK(limits(fd, family, 0, 2, 0) == 0);
        }
    }
    if (fd >= 0)
        CHECK(close(fd) == 0);
    printf("PM %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
