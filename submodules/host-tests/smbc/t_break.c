/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server takes back a lease or an oplock on a connection whose messages are signed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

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

static struct smb2_context *Connect(int *Server)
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
    smb2_set_oplock_or_lease_break_callback(Ctx, OnBreak);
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
    HOST_CHECK(write(Server, Bytes, Length) == (ssize_t)Length);
    return smb2_service(Ctx, POLLIN);
}

/* MS-SMB2 3.3.4.6 and 3.3.4.7: the server does not sign the notice, and 3.2.5.1.3: the client does not ask for it */
static void TestNotice(void)
{
    uint8_t Bytes[200], Lease[44] = { 44 }, Oplock[24] = { 24, 0, SMB2_OPLOCK_LEVEL_II };
    struct smb2_context *Ctx;
    int Server, i;

    Ctx = Connect(&Server);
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

/* everything else without a signature still ends the connection */
static void TestAnswer(void)
{
    static const uint8_t Body[4] = { 4 };
    static const uint64_t Ids[] = { 0, ~0ull };
    struct smb2_context *Ctx;
    uint8_t Bytes[200];
    int Server, i;

    for (i = 0; i < 2; i++)
    {
        struct smb2_pdu *Pdu;

        Ctx = Connect(&Server);
        Pdu = smb2_cmd_echo_async(Ctx, OnEcho, NULL);
        HOST_CHECK(Pdu != NULL);
        smb2_queue_pdu(Ctx, Pdu);
        HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
        HOST_CHECK(read(Server, Bytes, sizeof(Bytes)) >= 4 + HEADER + 4 && Bytes[4 + 24] == 0);
        Receive(Ctx, Server, Bytes, Message(Bytes, SMB2_ECHO, Ids[i], Body, sizeof(Body)));
        HOST_CHECK(Answered == 0 && Broken == 0);
        if (i == 0)
            HOST_CHECK_MSG(strstr(smb2_get_error(Ctx), "not signed") != NULL, "%s", smb2_get_error(Ctx));
        Close(Ctx, Server);
    }
}

int main(void)
{
    TestNotice();
    TestAnswer();
    return HOST_CHECK_DONE();
}
