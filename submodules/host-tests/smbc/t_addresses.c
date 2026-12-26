/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server with several addresses is reached as long as one of them answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include "smb2.h"
#include "libsmb2.h"
#include "libsmb2-private.h"
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;

#define MOST 40

static struct
{
    int Addresses;
    int Refused[MOST];      /* what connect says at once */
    int Sockets[MOST];
    int Tried;
    int Errors[1024];       /* what became of the attempt on a socket */
    int Answers, Status;
} Net;

int getaddrinfo(const char *Name, const char *Port, const struct addrinfo *Hints, struct addrinfo **List)
{
    int i;

    *List = NULL;
    for (i = Net.Addresses; i-- != 0;)
    {
        struct addrinfo *Entry = calloc(1, sizeof(*Entry) + sizeof(struct sockaddr_in6));

        Entry->ai_family = AF_INET;
        Entry->ai_addr = (struct sockaddr *)(Entry + 1);
        Entry->ai_addr->sa_family = AF_INET;
        Entry->ai_next = *List;
        *List = Entry;
    }
    return 0;
}

void freeaddrinfo(struct addrinfo *List)
{
    while (List != NULL)
    {
        struct addrinfo *Next = List->ai_next;

        free(List);
        List = Next;
    }
}

int connect(int Socket, const struct sockaddr *Address, socklen_t Length)
{
    int Index = Net.Tried++;

    Net.Sockets[Index] = Socket;
    Net.Errors[Socket] = 0;
    errno = Net.Refused[Index] != 0 ? Net.Refused[Index] : EINPROGRESS;
    return -1;
}

int getsockopt(int Socket, int Level, int Name, void *Value, socklen_t *Length)
{
    *(int *)Value = Net.Errors[Socket];
    return 0;
}

static void OnConnect(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    Net.Answers++;
    Net.Status = Status;
}

static struct smb2_context *Begin(int Addresses, int FirstRefused, int SecondRefused)
{
    struct smb2_context *Ctx = smb2_init_context();

    memset(&Net, 0, sizeof(Net));
    Net.Addresses = Addresses;
    Net.Refused[0] = FirstRefused;
    Net.Refused[1] = SecondRefused;
    HOST_CHECK(smb2_connect_async(Ctx, "nas", OnConnect, NULL) == 0);
    return Ctx;
}

static int Waiting(struct smb2_context *Ctx, int *Timeout)
{
    size_t Count;

    smb2_get_fds(Ctx, &Count, Timeout);
    return (int)Count;
}

static int Fail(struct smb2_context *Ctx, int Index, int Events, int Error)
{
    Net.Errors[Net.Sockets[Index]] = Error;
    return smb2_service_fd(Ctx, Net.Sockets[Index], Events);
}

static void Reach(struct smb2_context *Ctx, int Index)
{
    HOST_CHECK(Net.Answers == 0);
    HOST_CHECK(smb2_service_fd(Ctx, Net.Sockets[Index], POLLOUT) == 0);
    HOST_CHECK(Net.Answers == 1);
    HOST_CHECK(Net.Status == 0);
    HOST_CHECK(smb2_get_fd(Ctx) == Net.Sockets[Index]);
    smb2_destroy_context(Ctx);
}

int main(void)
{
    static const int Kinds[] = { POLLERR, POLLHUP, POLLOUT, POLLERR | POLLHUP | POLLOUT };
    struct smb2_context *Ctx;
    int Timeout, i, Order;

    for (i = 0; i < 4; i++)
    {
        for (Order = 0; Order < 2; Order++)
        {
            /* both are tried, one refuses while the other is still silent */
            Ctx = Begin(2, 0, 0);
            HOST_CHECK(smb2_service_fd(Ctx, -1, 0) == 0);
            HOST_CHECK(Waiting(Ctx, &Timeout) == 2);
            HOST_CHECK(Timeout == -1);
            HOST_CHECK(Fail(Ctx, Order, Kinds[i], ECONNREFUSED) == 0);
            HOST_CHECK(Waiting(Ctx, &Timeout) == 1);
            Reach(Ctx, !Order);
        }
        /* the first refuses before the next one is tried */
        Ctx = Begin(2, 0, 0);
        HOST_CHECK(Fail(Ctx, 0, Kinds[i], ECONNREFUSED) == 0);
        HOST_CHECK(Net.Tried == 2);
        Reach(Ctx, 1);
        /* and there is no way to the next one */
        Ctx = Begin(3, 0, ENETUNREACH);
        HOST_CHECK(Fail(Ctx, 0, Kinds[i], ECONNREFUSED) == 0);
        HOST_CHECK(Net.Tried == 3);
        Reach(Ctx, 2);
        /* nobody is left: one answer */
        Ctx = Begin(2, 0, 0);
        HOST_CHECK(smb2_service_fd(Ctx, -1, 0) == 0);
        HOST_CHECK(Fail(Ctx, 0, Kinds[i], ECONNREFUSED) == 0);
        HOST_CHECK(Net.Answers == 0);
        HOST_CHECK(Fail(Ctx, 1, Kinds[i], ETIMEDOUT) < 0);
        HOST_CHECK(Net.Answers == 1);
        HOST_CHECK(Net.Status != 0);
        smb2_destroy_context(Ctx);
        HOST_CHECK(Net.Answers == 1);
        Ctx = Begin(2, 0, ENETUNREACH);
        HOST_CHECK(Fail(Ctx, 0, Kinds[i], ECONNREFUSED) < 0);
        HOST_CHECK(Net.Answers == 1);
        HOST_CHECK(Net.Status != 0);
        smb2_destroy_context(Ctx);
        HOST_CHECK(Net.Answers == 1);
    }
    /* there is no way to the second address, as without IPv6, and the first one is slow */
    Ctx = Begin(2, 0, ENETUNREACH);
    HOST_CHECK(Waiting(Ctx, &Timeout) == 1);
    HOST_CHECK(Timeout > 0);
    HOST_CHECK(smb2_service_fd(Ctx, -1, 0) == 0);
    HOST_CHECK(Waiting(Ctx, &Timeout) == 1);
    HOST_CHECK(Timeout == -1);
    Reach(Ctx, 0);
    return HOST_CHECK_DONE();
}
