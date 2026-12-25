/*
 * PROJECT:     LiberNT Linux subsystem tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise per-namespace MPTCP path limits through Generic Netlink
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
    if (family != GENL_ID_CTRL && cmd == MPTCP_PM_CMD_SET_LIMITS)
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

static uint16_t resolve(int fd)
{
    struct message msg = { .nl.nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN };
    uint16_t family;

    attribute(&msg, CTRL_ATTR_FAMILY_NAME, MPTCP_PM_NAME, sizeof(MPTCP_PM_NAME));
    if (!CHECK(transact(fd, &msg, GENL_ID_CTRL, CTRL_CMD_GETFAMILY) == 0) ||
        !CHECK(read_value(&msg, CTRL_ATTR_FAMILY_ID, &family, sizeof(family))))
        return 0;
    return family;
}

static void check_limits(int fd, unsigned paths, unsigned accepted)
{
    struct mptcp_info info = {0};
    socklen_t len = sizeof(info);

    CHECK(getsockopt(fd, SOL_MPTCP, MPTCP_INFO, &info, &len) == 0);
    CHECK(info.mptcpi_subflows_max == paths && info.mptcpi_add_addr_accepted_max == accepted);
}

static void live(int fd, uint16_t family)
{
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t len = sizeof(addr);
    int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    int client = socket(AF_INET, SOCK_STREAM, IPPROTO_MPTCP);
    int child = -1;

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
    CHECK(limits(fd, family, 1, 0, 0) == 0);
    check_limits(client, 0, 0);
    check_limits(child, 0, 0);
done:
    if (child >= 0)
        CHECK(close(child) == 0);
    if (client >= 0)
        CHECK(close(client) == 0);
    if (listener >= 0)
        CHECK(close(listener) == 0);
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
        live(fd, family);
        CHECK(limits(fd, family, 1, 2, 0) == 0);
        if (CHECK(setuid(65534) == 0))
        {
            CHECK(limits(fd, family, 1, 3, 3) == -EPERM);
            CHECK(limits(fd, family, 0, 2, 0) == 0);
        }
    }
    if (fd >= 0)
        CHECK(close(fd) == 0);
    printf("PM %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
