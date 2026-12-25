/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether somebody between the client and the server changed what they agreed on (MS-SMB2 3.2.5.14.12)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <sys/socket.h>
#include "sdk/lib/3rdparty/libsmb2/lib/libsmb2.c"
#include "smb2-signing.h"
#include <hostcheck.h>

#define HEADER 64
#define ANSWER 24

unsigned int HostChecks, HostCheckFailures;

typedef enum { Right, Capabilities, Guid, Mode, Dialect, Short, Unsigned } CHANGE;

static int Ended, Result;

static void OnConnect(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    Ended++;
    Result = Status;
}

static void Put(uint8_t *Place, uint64_t Value, int Bytes)
{
    while (Bytes-- != 0)
    {
        *Place++ = (uint8_t)Value;
        Value >>= 8;
    }
}

static struct smb2_context *Connect(int *Server, uint16_t Version, int Sign)
{
    struct smb2_context *Ctx = smb2_init_context();
    struct connect_data *Data = calloc(1, sizeof(*Data));
    int Pair[2], i;

    HOST_CHECK(Ctx != NULL && Data != NULL && socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, Pair) == 0);
    *Server = Pair[1];
    Ctx->fd = Pair[0];
    Ctx->dialect = Version;
    Ctx->session_id = 0x1234;
    Ctx->credits = 10;
    Ctx->sign = Ctx->keyed = Sign;
    Ctx->session_key_size = SMB2_KEY_SIZE;
    Ctx->session_key = calloc(1, SMB2_KEY_SIZE);
    Ctx->capabilities = 0x47;
    Ctx->server_security_mode = 3;
    Ctx->offered_capabilities = 0x44;
    Ctx->offered_security_mode = 1;
    Ctx->offered_dialect_count = 5;
    for (i = 0; i < 5; i++)
        Ctx->offered_dialects[i] = (uint16_t)(0x202 + i);
    for (i = 0; i < SMB2_KEY_SIZE; i++)
        Ctx->signing_key[i] = Ctx->server_guid[i] = (uint8_t)(i + 1);
    Ended = 0;
    Result = 1;
    Data->cb = OnConnect;
    Data->server = strdup("server");
    Data->share = strdup("IPC$");
    Data->user = strdup("user");
    Ctx->connect_data = Data;
    Ctx->connect_data_owned = 1;
    tree_connect_cb(Ctx, SMB2_STATUS_SUCCESS, NULL, Data);
    return Ctx;
}

static void Close(struct smb2_context *Ctx, int Server)
{
    close(Server);
    smb2_destroy_context(Ctx);
}

static void Answer(struct smb2_context *Ctx, int Server, uint32_t Status, CHANGE Change)
{
    uint8_t Bytes[4 + HEADER + 48 + ANSWER] = { 0 }, *Header = Bytes + 4, *Body = Header + HEADER, *Info = Body + 48;
    size_t Length = Status != SMB2_STATUS_SUCCESS ? HEADER + 8 : HEADER + 48 + ANSWER;
    struct smb2_iovec Vectors[2] = { { Header, HEADER, NULL }, { Body, Length - HEADER, NULL } };

    Bytes[3] = (uint8_t)Length;
    memcpy(Header, "\xfeSMB", 4);
    Put(Header + 4, HEADER, 2);
    Put(Header + 8, Status, 4);
    Put(Header + 12, SMB2_IOCTL, 2);
    Put(Header + 14, 1, 2);
    Put(Header + 16, SMB2_FLAGS_SERVER_TO_REDIR | (Change != Unsigned ? SMB2_FLAGS_SIGNED : 0), 4);
    Put(Header + 40, 0x1234, 8);
    Put(Body, Status != SMB2_STATUS_SUCCESS ? 9 : 49, 2);
    if (Status == SMB2_STATUS_SUCCESS)
    {
        Put(Body + 4, SMB2_FSCTL_VALIDATE_NEGOTIATE_INFO, 4);
        memset(Body + 8, 0xff, 16);
        Put(Body + 24, HEADER + 48, 4);
        Put(Body + 32, HEADER + 48, 4);
        Put(Body + 36, Change == Short ? ANSWER - 1 : ANSWER, 4);
        Put(Info, Change == Capabilities ? 0x07 : 0x47, 4);
        memcpy(Info + 4, Ctx->server_guid, 16);
        Info[19] ^= Change == Guid;
        Put(Info + 20, Change == Mode ? 1 : 3, 2);
        Put(Info + 22, Change == Dialect ? SMB2_VERSION_0311 : Ctx->dialect, 2);
    }
    if (Change != Unsigned)
        HOST_CHECK(smb2_calc_signature(Ctx, Header + 48, Vectors, 2) == 0);
    HOST_CHECK(write(Server, Bytes, 4 + Length) == (ssize_t)(4 + Length));
    if (smb2_service(Ctx, POLLIN) < 0)
        HOST_CHECK(Change != Right || Status == SMB2_STATUS_ACCESS_DENIED);
}

static void TestAsked(uint16_t Version)
{
    uint8_t Bytes[400] = { 0 }, *Info = Bytes + 4 + HEADER + 56;
    struct smb2_context *Ctx;
    int Server, i;

    Ctx = Connect(&Server, Version, 1);
    HOST_CHECK_MSG(Ended == 0, "dialect %x: the connection is ready before the question", Version);
    HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
    HOST_CHECK(read(Server, Bytes, sizeof(Bytes)) >= 4 + HEADER + 56 + 34);
    HOST_CHECK(Bytes[4 + 12] == SMB2_IOCTL && (Bytes[4 + 16] & SMB2_FLAGS_SIGNED) != 0);
    HOST_CHECK(memcmp(Bytes + 4 + HEADER + 4, "\x04\x02\x14\x00", 4) == 0);
    for (i = 0; i < 16; i++)
        HOST_CHECK(Bytes[4 + HEADER + 8 + i] == 0xff);
    HOST_CHECK(Bytes[4 + HEADER + 28] == 34 && Bytes[4 + HEADER + 44] == ANSWER && Bytes[4 + HEADER + 48] == 1);
    HOST_CHECK(Info[0] == 0x44 && memcmp(Info + 4, smb2_get_client_guid(Ctx), 16) == 0);
    HOST_CHECK(Info[20] == 1 && Info[22] == 5);
    for (i = 0; i < 5; i++)
        HOST_CHECK(Info[24 + 2 * i] == 2 + i && Info[25 + 2 * i] == 2);
    Answer(Ctx, Server, SMB2_STATUS_SUCCESS, Right);
    HOST_CHECK_MSG(Ended == 1 && Result == 0, "dialect %x: %d ends, result %d: %s", Version, Ended, Result, smb2_get_error(Ctx));
    Close(Ctx, Server);
}

static void TestAnswer(uint32_t Status, CHANGE Change, int Good)
{
    uint8_t Bytes[400];
    struct smb2_context *Ctx;
    int Server;

    Ctx = Connect(&Server, SMB2_VERSION_0302, 1);
    HOST_CHECK(smb2_service(Ctx, POLLOUT) == 0);
    HOST_CHECK(read(Server, Bytes, sizeof(Bytes)) > 0);
    Answer(Ctx, Server, Status, Change);
    HOST_CHECK_MSG(Good ? Ended == 1 && Result == 0 : Ended == 0 || Result != 0, "status %08x change %d: %d ends, result %d",
                   Status, Change, Ended, Result);
    Close(Ctx, Server);
    HOST_CHECK(Ended == 1);
}

/* A server that does not know the password says that the logon is done. There is no key, whatever it says about encryption */
static void TestNoProof(uint16_t Version, uint16_t Flags, const char *Password, int Signed)
{
    uint8_t Bytes[4 + HEADER + 8] = { 0 }, Sent[2000], *Header = Bytes + 4;
    struct smb2_context *Ctx = smb2_init_context();
    struct connect_data *Data = calloc(1, sizeof(*Data));
    int Pair[2];
    ssize_t Size;

    HOST_CHECK(Ctx != NULL && Data != NULL && socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, Pair) == 0);
    Ctx->fd = Pair[0];
    Ctx->dialect = Version;
    Ctx->credits = 10;
    Ctx->sign = 1;
    Ctx->sec = SMB2_SEC_NTLMSSP;
    Ended = 0;
    Result = 1;
    Data->cb = OnConnect;
    Data->server = strdup("server");
    Data->share = strdup("IPC$");
    Data->user = strdup("user");
    Data->utf16_unc = smb2_utf8_to_utf16("\\\\server\\IPC$");
    Data->auth_data = ntlmssp_init_context("user", Password, "", "client", "12345678");
    Ctx->connect_data = Data;
    Ctx->connect_data_owned = 1;
    HOST_CHECK(send_session_setup_request(Ctx, Data, NULL, 0) == 0 && smb2_service(Ctx, POLLOUT) == 0);
    HOST_CHECK(read(Pair[1], Sent, sizeof(Sent)) > 4 + HEADER);

    Bytes[3] = HEADER + 8;
    memcpy(Header, "\xfeSMB", 4);
    Put(Header + 4, HEADER, 2);
    Put(Header + 12, SMB2_SESSION_SETUP, 2);
    Put(Header + 14, 10, 2);
    Put(Header + 16, SMB2_FLAGS_SERVER_TO_REDIR | (Signed ? SMB2_FLAGS_SIGNED : 0), 4);
    Put(Header + 40, 0x1234, 8);
    Put(Header + HEADER, 9, 2);
    Put(Header + HEADER + 2, Flags, 2);
    Put(Header + HEADER + 4, HEADER + 8, 2);
    HOST_CHECK(write(Pair[1], Bytes, sizeof(Bytes)) == sizeof(Bytes));
    smb2_service(Ctx, POLLIN);
    HOST_CHECK_MSG(Ended == 1 && Result != 0, "dialect %x, flags %x, signed %d: %d ends, result %d", Version, Flags, Signed, Ended, Result);
    if (Ended == 0)
        smb2_service(Ctx, POLLOUT);
    Size = read(Pair[1], Sent, sizeof(Sent));
    HOST_CHECK_MSG(Size <= 0, "dialect %x, flags %x, signed %d: the client goes on with %zd bytes", Version, Flags, Signed, Size);
    Close(Ctx, Pair[1]);
}

int main(void)
{
    static const uint16_t Before[] = { SMB2_VERSION_0202, SMB2_VERSION_0210, SMB2_VERSION_0300, SMB2_VERSION_0302 };
    struct smb2_context *Ctx;
    int Server, i;

    for (i = 0; i < 4; i++)
        TestAsked(Before[i]);
    TestAnswer(SMB2_STATUS_SUCCESS, Capabilities, 0);
    TestAnswer(SMB2_STATUS_SUCCESS, Guid, 0);
    TestAnswer(SMB2_STATUS_SUCCESS, Mode, 0);
    TestAnswer(SMB2_STATUS_SUCCESS, Dialect, 0);
    TestAnswer(SMB2_STATUS_SUCCESS, Short, 0);
    TestAnswer(SMB2_STATUS_SUCCESS, Unsigned, 0);
    TestAnswer(SMB2_STATUS_FILE_CLOSED, Unsigned, 0);
    TestAnswer(SMB2_STATUS_ACCESS_DENIED, Right, 0);
    TestAnswer(SMB2_STATUS_FILE_CLOSED, Right, 1);
    TestAnswer(SMB2_STATUS_NOT_SUPPORTED, Right, 1);
    TestAnswer(SMB2_STATUS_INVALID_DEVICE_REQUEST, Right, 1);

    for (i = 0; i < 8; i++)
    {
        static const uint16_t Encrypting[] = { SMB2_VERSION_0300, SMB2_VERSION_0302, SMB2_VERSION_0311, SMB2_VERSION_0210 };

        TestNoProof(Encrypting[i % 4], 0, "password", i >= 4);
        TestNoProof(Encrypting[i % 4], SMB2_SESSION_FLAG_IS_ENCRYPT_DATA, "password", i >= 4);
        TestNoProof(Encrypting[i % 4], SMB2_SESSION_FLAG_IS_NULL, "password", i >= 4);
        TestNoProof(Encrypting[i % 4], SMB2_SESSION_FLAG_IS_ENCRYPT_DATA | SMB2_SESSION_FLAG_IS_NULL, "password", i >= 4);
        TestNoProof(Encrypting[i % 4], SMB2_SESSION_FLAG_IS_ENCRYPT_DATA, NULL, i >= 4);
    }

    /* SMB 3.1.1 has the negotiation in its keys, and a guest has no key to ask with */
    for (i = 0; i < 2; i++)
    {
        Ctx = Connect(&Server, i ? SMB2_VERSION_0302 : SMB2_VERSION_0311, !i);
        HOST_CHECK(Ended == 1 && Result == 0 && Ctx->outqueue == NULL);
        Close(Ctx, Server);
    }
    return HOST_CHECK_DONE();
}
