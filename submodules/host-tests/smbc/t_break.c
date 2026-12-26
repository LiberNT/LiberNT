/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The library on the wire: a server takes back a lease or an oplock, a client comes back after a lost connection,
 *              and a guest asks for a share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include "libsmb2-private.h"
#include <hostcheck.h>

#define HEADER 64

unsigned int HostChecks, HostCheckFailures;

static int Broken, Answered;
static struct smb2_oplock_or_lease_break_reply Last;

static void OnBreak(struct smb2_context *Ctx, int Status, struct smb2_oplock_or_lease_break_reply *Break, uint8_t *Level,
                    uint32_t *State)
{
    if (Status != 0 || Break == NULL)
        return;
    Last = *Break;
    Broken++;
    *Level = SMB2_OPLOCK_LEVEL_NONE;
    *State = SMB2_LEASE_STATE_NO_AUTO_ACK;
}

static void OnEcho(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    if (Status == 0)
        Answered++;
}

static void Put(uint8_t *Place, uint64_t Value, int Bytes)
{
    while (Bytes-- != 0)
    {
        *Place++ = (uint8_t)Value;
        Value >>= 8;
    }
}

/* a message of the server without a signature, with the length in front that TCP needs */
static size_t Message(uint8_t *Bytes, int Command, uint64_t MessageId, const uint8_t *Body, size_t Length)
{
    memset(Bytes, 0, 4 + HEADER);
    Bytes[2] = (uint8_t)((HEADER + Length) >> 8);
    Bytes[3] = (uint8_t)(HEADER + Length);
    Bytes += 4;
    memcpy(Bytes, "\xfeSMB", 4);
    Put(Bytes + 4, HEADER, 2);
    Put(Bytes + 12, Command, 2);
    Put(Bytes + 16, SMB2_FLAGS_SERVER_TO_REDIR, 4);
    Put(Bytes + 24, MessageId, 8);
    Put(Bytes + 40, Command == SMB2_OPLOCK_BREAK ? 0 : 0x1234, 8);
    memcpy(Bytes + HEADER, Body, Length);
    return 4 + HEADER + Length;
}

static size_t Received, Sent;
static void OnTraffic(struct smb2_context *Ctx, size_t In, size_t Out) { Received += In; Sent += Out; }

static struct smb2_context *Connect(int *Server, int Encrypted)
{
    struct smb2_context *Ctx = smb2_init_context();
    int Pair[2], i;

    HOST_CHECK(Ctx != NULL && socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, Pair) == 0);
    *Server = Pair[1];
    Ctx->fd = Pair[0];
    Ctx->dialect = SMB2_VERSION_0311;
    Ctx->session_id = 0x1234;
    Ctx->credits = 1;
    Ctx->sign = 1;
    Ctx->session_key_size = SMB2_KEY_SIZE;
    Ctx->session_key = calloc(1, SMB2_KEY_SIZE);
    for (i = 0; i < SMB2_KEY_SIZE; i++)
        Ctx->signing_key[i] = (uint8_t)i;
    Ctx->seal = Ctx->enc_keys_ready = Encrypted;
    smb2_set_oplock_or_lease_break_callback(Ctx, OnBreak);
    smb2_set_traffic_callback(Ctx, OnTraffic);
    Received = Sent = 0;
    Broken = Answered = 0;
    memset(&Last, 0, sizeof(Last));
    return Ctx;
}

static void Close(struct smb2_context *Ctx, int Server)
{
    close(Server);
    smb2_destroy_context(Ctx);
}

static int Receive(struct smb2_context *Ctx, int Server, const uint8_t *Bytes, size_t Length)
{
    size_t Before = Received;
    int Result;

    HOST_CHECK(write(Server, Bytes, Length) == (ssize_t)Length);
    Result = smb2_service(Ctx, POLLIN);
    if (Result == 0)
        HOST_CHECK_MSG(Received == Before + Length, "%zu bytes counted as %zu", Length, Received - Before);
    return Result;
}

/* MS-SMB2 3.3.4.6 and 3.3.4.7: the server does not sign the notice, and 3.2.5.1.3: the client does not ask for it.
 * The notice belongs to no session, so a server does not encrypt it either */
static void TestNotice(int Encrypted)
{
    uint8_t Bytes[200], Lease[44] = { 44 }, Oplock[24] = { 24, 0, SMB2_OPLOCK_LEVEL_II };
    struct smb2_context *Ctx;
    int Server, i;

    Ctx = Connect(&Server, Encrypted);
    Put(Lease + 4, 1, 4);
    for (i = 0; i < 16; i++)
        Lease[8 + i] = (uint8_t)(0xa0 + i);
    Put(Lease + 24, SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING, 4);
    Put(Lease + 28, SMB2_LEASE_READ_CACHING, 4);
    for (i = 1; i <= 2; i++)
    {
        HOST_CHECK(Receive(Ctx, Server, Bytes, Message(Bytes, SMB2_OPLOCK_BREAK, ~0ull, Lease, sizeof(Lease))) == 0);
        HOST_CHECK(Broken == i);
        HOST_CHECK(Last.break_type == SMB2_BREAK_TYPE_LEASE_NOTIFICATION);
        HOST_CHECK(memcmp(Last.lock.lease.lease_key, Lease + 8, 16) == 0);
        HOST_CHECK(Last.lock.lease.flags == 1 && Last.lock.lease.new_lease_state == SMB2_LEASE_READ_CACHING);
    }
    HOST_CHECK(Receive(Ctx, Server, Bytes, Message(Bytes, SMB2_OPLOCK_BREAK, ~0ull, Oplock, sizeof(Oplock))) == 0);
    HOST_CHECK(Broken == 3 && Last.break_type == SMB2_BREAK_TYPE_OPLOCK_NOTIFICATION);
    HOST_CHECK(Last.lock.oplock.oplock_level == SMB2_OPLOCK_LEVEL_II);
    Close(Ctx, Server);
}

/* everything else that is not protected still ends the connection */
static void TestAnswer(int Encrypted)
{
    static const uint8_t Body[4] = { 4 };
    static const uint64_t Ids[] = { 0, ~0ull };
    struct smb2_context *Ctx;
    uint8_t Bytes[200];
    int Server, i;
    ssize_t Size;

    for (i = 0; i < 2; i++)
    {
        struct smb2_pdu *Pdu;

        Ctx = Connect(&Server, Encrypted);
        Pdu = smb2_cmd_echo_async(Ctx, OnEcho, NULL);
        HOST_CHECK(Pdu != NULL);
        smb2_queue_pdu(Ctx, Pdu);
        HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
        Size = read(Server, Bytes, sizeof(Bytes));
        HOST_CHECK(Size >= 4 + HEADER + 4 && Bytes[4] == (Encrypted ? 0xfd : 0xfe));
        HOST_CHECK_MSG(Sent == (size_t)Size && Received == 0, "%zd bytes: %zu sent, %zu received", Size, Sent, Received);
        Receive(Ctx, Server, Bytes, Message(Bytes, SMB2_ECHO, Ids[i], Body, sizeof(Body)));
        HOST_CHECK(Answered == 0 && Broken == 0);
        if (i == 0 || Encrypted)
            HOST_CHECK_MSG(strstr(smb2_get_error(Ctx), Encrypted ? "Unencrypted" : "not signed") != NULL, "%s", smb2_get_error(Ctx));
        Close(Ctx, Server);
    }
}

/* nor may it come behind a notice in the same message */
static void TestBehindNotice(int Encrypted)
{
    static const uint8_t Body[4] = { 4 };
    uint8_t Bytes[400], Second[200], Lease[48] = { 44 };
    struct smb2_context *Ctx;
    struct smb2_pdu *Pdu;
    size_t First, Length;
    int Server;

    Ctx = Connect(&Server, Encrypted);
    Pdu = smb2_cmd_echo_async(Ctx, OnEcho, NULL);
    smb2_queue_pdu(Ctx, Pdu);
    HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
    First = Message(Bytes, SMB2_OPLOCK_BREAK, ~0ull, Lease, sizeof(Lease));
    Length = Message(Second, SMB2_ECHO, 0, Body, sizeof(Body)) - 4;
    Put(Bytes + 4 + 20, First - 4, 4);
    memcpy(Bytes + First, Second + 4, Length);
    Length += First;
    Bytes[2] = (uint8_t)((Length - 4) >> 8);
    Bytes[3] = (uint8_t)(Length - 4);
    Receive(Ctx, Server, Bytes, Length);
    HOST_CHECK(Answered == 0);
    Close(Ctx, Server);
}

/* A message holds as many notices as a server likes. Every one takes a few of the client's vectors, and some take one more */
static void TestManyNotices(int Encrypted)
{
    static const uint8_t Oplock[32] = { 24, 0, SMB2_OPLOCK_LEVEL_II };
    static uint8_t Bytes[100 * (4 + HEADER + 32)];
    uint8_t One[4 + HEADER + 32];
    struct smb2_context *Ctx;
    int Server, Padded, i;
    size_t Length, Size;

    for (Padded = 0; Padded < 5; Padded++)
    {
        Ctx = Connect(&Server, Encrypted);
        Length = 0;
        for (i = 0; i < 100; i++)
        {
            Size = Message(One, SMB2_OPLOCK_BREAK, ~0ull, Oplock, i < Padded ? 32 : 24) - 4;
            Put(One + 4 + 20, i < 99 ? Size : 0, 4);
            memcpy(Bytes + 4 + Length, One + 4, Size);
            Length += Size;
        }
        Bytes[0] = Bytes[1] = 0;
        Bytes[2] = (uint8_t)(Length >> 8);
        Bytes[3] = (uint8_t)Length;
        HOST_CHECK_MSG(Receive(Ctx, Server, Bytes, 4 + Length) < 0, "%d padded: the message was taken", Padded);
        Close(Ctx, Server);
    }
}

/* what the client sends next, without the length in front */
static size_t Next(struct smb2_context *Ctx, int Server, uint8_t *Bytes, size_t Size)
{
    struct pollfd Fds[2] = { { Server, POLLIN } };
    size_t Got = 0;

    while (Got < 4 || Got < 4 + (size_t)(Bytes[2] << 8 | Bytes[3]))
    {
        Fds[1].fd = smb2_get_fd(Ctx);
        Fds[1].events = (short)smb2_which_events(Ctx);
        Fds[0].revents = Fds[1].revents = 0;
        if (poll(Fds, 2, 60000) <= 0 || (Fds[1].revents != 0 && smb2_service(Ctx, Fds[1].revents) < 0))
            return 0;
        if (Fds[0].revents != 0)
        {
            ssize_t Part = read(Server, Bytes + Got, Size - Got);

            if (Part <= 0)
                return 0;
            Got += (size_t)Part;
        }
    }
    memmove(Bytes, Bytes + 4, Got - 4);
    return Got - 4;
}

static void OnConnect(struct smb2_context *Ctx, int Status, void *Data, void *Context) { }

/* MS-SMB2 2.2.3 and 2.2.5: the client says who it is, and which session it had */
static void TestComesBack(uint64_t Previous)
{
    static const uint8_t Guid[SMB2_GUID_SIZE] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    uint8_t Bytes[2000], Negotiated[64] = { 65, 0, 1, 0, 0x10, 0x02 }, Id[8];
    struct sockaddr_in Address = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t Length = sizeof(Address);
    int Listener = socket(AF_INET, SOCK_STREAM, 0), Server;
    struct smb2_context *Ctx = smb2_init_context();
    size_t Size;
    char Name[40];

    HOST_CHECK(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0 && listen(Listener, 1) == 0);
    HOST_CHECK(getsockname(Listener, (struct sockaddr *)&Address, &Length) == 0);
    snprintf(Name, sizeof(Name), "127.0.0.1:%d", ntohs(Address.sin_port));
    smb2_set_client_guid(Ctx, Guid);
    if (Previous != 0)
        smb2_set_previous_session_id(Ctx, Previous);
    smb2_set_user(Ctx, "user");
    smb2_set_password(Ctx, "password");
    if (smb2_connect_share_async(Ctx, Name, "share", NULL, OnConnect, NULL) != 0)
    {
        HOST_CHECK_MSG(0, "no connection: %s", smb2_get_error(Ctx));
        close(Listener);
        smb2_destroy_context(Ctx);
        return;
    }
    Server = accept(Listener, NULL, NULL);
    HOST_CHECK(Server >= 0);
    Size = Next(Ctx, Server, Bytes, sizeof(Bytes));
    HOST_CHECK(Size > HEADER + 36 && memcmp(Bytes + HEADER + 12, Guid, sizeof(Guid)) == 0);
    Put(Negotiated + 28, 65536, 4);
    Put(Negotiated + 32, 65536, 4);
    Put(Negotiated + 36, 65536, 4);
    Put(Negotiated + 56, HEADER + 64, 2);
    Size = Message(Bytes, SMB2_NEGOTIATE, 0, Negotiated, sizeof(Negotiated));
    Put(Bytes + 4 + 14, 1, 2);
    Put(Bytes + 4 + 40, 0, 8);
    HOST_CHECK(write(Server, Bytes, Size) == (ssize_t)Size);
    Size = Next(Ctx, Server, Bytes, sizeof(Bytes));
    Put(Id, Previous, 8);
    HOST_CHECK_MSG(Size > HEADER + 24 && Bytes[12] == SMB2_SESSION_SETUP && memcmp(Bytes + HEADER + 16, Id, 8) == 0,
                   "%zu bytes: %s", Size, smb2_get_error(Ctx));
    close(Server);
    close(Listener);
    smb2_destroy_context(Ctx);
}

/* MS-SMB2 3.2.4.2.4: with SMB 3.1.1 the request for a share is signed, but not for a guest or nobody, who have no key */
static void TestShareRequest(int Guest, int Nobody)
{
    static const uint16_t Path[] = { '\\', '\\', 's', '\\', 'd' };
    struct smb2_tree_connect_request Request = { 0, 0, sizeof(Path), (uint16_t *)Path };
    uint8_t Bytes[200];
    struct smb2_context *Ctx;
    struct smb2_pdu *Pdu;
    int Server, Signed;

    Ctx = Connect(&Server, 0);
    Ctx->sign = 0;
    Ctx->guest = Guest;
    Ctx->nobody = Nobody;
    Pdu = smb2_cmd_tree_connect_async(Ctx, &Request, OnEcho, NULL);
    HOST_CHECK(Pdu != NULL);
    smb2_queue_pdu(Ctx, Pdu);
    HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
    HOST_CHECK(read(Server, Bytes, sizeof(Bytes)) > 4 + HEADER && Bytes[4 + 12] == SMB2_TREE_CONNECT);
    Signed = (Bytes[4 + 16] & SMB2_FLAGS_SIGNED) != 0;
    HOST_CHECK_MSG(Signed == (!Guest && !Nobody), "guest %d, nobody %d: signed %d", Guest, Nobody, Signed);
    Close(Ctx, Server);
}

int main(void)
{
    TestShareRequest(0, 0);
    TestShareRequest(1, 0);
    TestShareRequest(0, 1);
    TestComesBack(0);
    TestComesBack(0x1122334455667788ull);
    TestBehindNotice(0);
    TestBehindNotice(1);
    TestManyNotices(0);
    TestManyNotices(1);
    TestNotice(0);
    TestNotice(1);
    TestAnswer(0);
    TestAnswer(1);
    return HOST_CHECK_DONE();
}
