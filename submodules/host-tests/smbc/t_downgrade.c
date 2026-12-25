/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Somebody on the network changes what the client and the server agree on, in every version of the protocol
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <sys/socket.h>
#include "sdk/lib/3rdparty/libsmb2/lib/libsmb2.c"
#include "smb2-signing.h"
#include <hostcheck.h>

#define HEADER 64
#define SESSION 0x1234

unsigned int HostChecks, HostCheckFailures;

typedef enum
{
    Nothing,
    FewerDialects,   /* the client asks for less than it did */
    ClientMode,
    ClientCapabilities,
    ServerMode,      /* the server says less than it did */
    ServerCapabilities,
    ServerCipher,
    ServerGuid,
    BothEnds,        /* neither notices the other's part, but what is signed later */
    SetupUnsigned,   /* the mark of the signature is gone */
    ValidateDeleted, /* an answer that has no signature by its nature */
    ValidateUnsigned,
    AnyDialect,      /* the answer to a client that also speaks SMB1 */
    Attacks
} ATTACK;

static const char *const Names[] =
{
    "nothing", "fewer dialects", "client mode", "client capabilities", "server mode", "server capabilities",
    "server cipher", "server identity", "both ends", "logon unsigned", "session deleted", "question unsigned", "any dialect"
};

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

static uint64_t Get(const uint8_t *Place, int Bytes)
{
    uint64_t Value = 0;

    while (Bytes-- != 0)
        Value = Value << 8 | Place[Bytes];
    return Value;
}

/* the real server: what it heard, what it said and the keys that follow */
static struct smb2_context *Server;
static uint8_t Heard[2000], Said[2000];
static int Wire, HeardLength, SaidLength, Refused, Validated;
static uint32_t HeardCapabilities;
static uint16_t HeardMode, HeardDialects[8], HeardCount;

static void Hash(const uint8_t *Bytes, int Length)
{
    struct smb2_iovec Vector = { (uint8_t *)Bytes, Length, NULL };

    smb3_update_preauth_hash(Server, 1, &Vector);
}

static int Listen(struct smb2_context *Ctx)
{
    uint8_t Length[4];

    if (!SMB2_VALID_SOCKET(Ctx->fd) || smb2_service(Ctx, POLLOUT) != 0 || read(Wire, Length, 4) != 4)
        return -1;
    HeardLength = Length[1] << 16 | Length[2] << 8 | Length[3];
    HOST_CHECK(HeardLength >= HEADER && HeardLength <= (int)sizeof(Heard));
    HOST_CHECK(read(Wire, Heard, HeardLength) == HeardLength);
    return (int)Get(Heard + 12, 2);
}

static uint8_t *Begin(int Command, uint32_t Status, int BodyLength)
{
    memset(Said, 0, sizeof(Said));
    memcpy(Said, "\xfeSMB", 4);
    Put(Said + 4, HEADER, 2);
    Put(Said + 8, Status, 4);
    Put(Said + 12, Command, 2);
    Put(Said + 14, 10, 2);
    Put(Said + 16, SMB2_FLAGS_SERVER_TO_REDIR, 4);
    memcpy(Said + 24, Heard + 24, 8);
    Put(Said + 36, Command == SMB2_TREE_CONNECT || Command == SMB2_IOCTL ? 7 : 0, 4);
    Put(Said + 40, Command == SMB2_NEGOTIATE ? 0 : SESSION, 8);
    SaidLength = HEADER + BodyLength;
    return Said + HEADER;
}

static void Sign(void)
{
    struct smb2_iovec Vectors[2] = { { Said, HEADER, NULL }, { Said + HEADER, SaidLength - HEADER, NULL } };

    Said[16] |= SMB2_FLAGS_SIGNED;
    HOST_CHECK(smb2_calc_signature(Server, Said + 48, Vectors, 2) == 0);
}

static void Strip(void)
{
    Said[16] &= ~SMB2_FLAGS_SIGNED;
    memset(Said + 48, 0, 16);
}

static void Say(struct smb2_context *Ctx)
{
    uint8_t Length[4] = { 0, 0, (uint8_t)(SaidLength >> 8), (uint8_t)SaidLength };

    HOST_CHECK(write(Wire, Length, 4) == 4 && write(Wire, Said, SaidLength) == SaidLength);
    smb2_service(Ctx, POLLIN);
}

static void Negotiate(struct smb2_context *Ctx, uint16_t Highest, ATTACK Attack)
{
    uint8_t *Body, *Request = Heard + HEADER;
    int i, Contexts;

    if (Attack == FewerDialects || Attack == BothEnds)
        Put(Request + 2, Get(Request + 2, 2) - 1, 2);
    if (Attack == ClientMode)
        Request[4] ^= 1;
    if (Attack == ClientCapabilities || Attack == BothEnds)
        Request[8] ^= SMB2_GLOBAL_CAP_ENCRYPTION;
    Hash(Heard, HeardLength);
    HeardCount = (uint16_t)Get(Request + 2, 2);
    HeardMode = (uint16_t)Get(Request + 4, 2);
    HeardCapabilities = (uint32_t)Get(Request + 8, 4);
    HOST_CHECK(HeardCount <= 8);
    Server->dialect = 0;
    for (i = 0; i < HeardCount; i++)
    {
        HeardDialects[i] = (uint16_t)Get(Request + 36 + 2 * i, 2);
        if (HeardDialects[i] <= Highest)
            Server->dialect = HeardDialects[i];
    }
    HOST_CHECK(Server->dialect != 0);
    Contexts = Server->dialect == SMB2_VERSION_0311;
    Server->capabilities = Server->dialect == SMB2_VERSION_0202 ? 0 : Server->dialect == SMB2_VERSION_0210 ||
                           Contexts ? SMB2_GLOBAL_CAP_LARGE_MTU : SMB2_GLOBAL_CAP_LARGE_MTU | SMB2_GLOBAL_CAP_ENCRYPTION;
    Server->security_mode = SMB2_NEGOTIATE_SIGNING_ENABLED;

    Body = Begin(SMB2_NEGOTIATE, 0, Contexts ? 64 + 8 + 48 + 12 : 64);
    Put(Body, 65, 2);
    Put(Body + 2, Server->security_mode, 2);
    Put(Body + 4, Server->dialect, 2);
    memcpy(Body + 8, Server->server_guid, 16);
    Put(Body + 24, Server->capabilities, 4);
    for (i = 28; i < 40; i += 4)
        Put(Body + i, 0x100000, 4);
    Put(Body + 56, HEADER + 64, 2);
    if (Contexts)
    {
        Put(Body + 6, 2, 2);
        Put(Body + 58, 2, 2);
        Put(Body + 60, HEADER + 72, 4);
        Put(Body + 72, SMB2_PREAUTH_INTEGRITY_CAP, 2);
        Put(Body + 74, 38, 2);
        Put(Body + 80, 1, 2);
        Put(Body + 82, 32, 2);
        Put(Body + 84, 1, 2);
        Put(Body + 120, SMB2_ENCRYPTION_CAP, 2);
        Put(Body + 122, 4, 2);
        Put(Body + 128, 1, 2);
        Put(Body + 130, SMB2_ENCRYPTION_AES_128_CCM, 2);
    }
    Hash(Said, SaidLength);
    if (Attack == ServerMode)
        Body[2] ^= SMB2_NEGOTIATE_SIGNING_REQUIRED;
    if (Attack == ServerCapabilities || Attack == BothEnds)
        Body[24] ^= SMB2_GLOBAL_CAP_LARGE_MTU | SMB2_GLOBAL_CAP_ENCRYPTION;
    if (Attack == ServerCipher && Contexts)
        Put(Body + 130, 0, 2);
    if (Attack == ServerGuid)
        Body[8] ^= 1;
    if (Attack == AnyDialect)
        Put(Body + 4, 0x2ff, 2);
    Say(Ctx);
}

static void LogOn(struct smb2_context *Ctx, ATTACK Attack)
{
    struct connect_data *Data = Ctx->connect_data;
    uint8_t *Body, *Blob;

    Hash(Heard, HeardLength);
    Body = Begin(SMB2_SESSION_SETUP, SMB2_STATUS_MORE_PROCESSING_REQUIRED, 8 + 56 + 4);
    Blob = Body + 8;
    Put(Body, 9, 2);
    Put(Body + 4, HEADER + 8, 2);
    Put(Body + 6, 56 + 4, 2);
    memcpy(Blob, "NTLMSSP", 8);
    Put(Blob + 8, 2, 4);
    Put(Blob + 16, 56, 4);
    Put(Blob + 20, 0xE28A8215, 4);
    memcpy(Blob + 24, "87654321", 8);
    Put(Blob + 40, 4, 2);
    Put(Blob + 42, 4, 2);
    Put(Blob + 44, 56, 4);
    Hash(Said, SaidLength);
    Say(Ctx);
    if (Listen(Ctx) != SMB2_SESSION_SETUP)
        return;
    Hash(Heard, HeardLength);

    /* both know the password, so both have the key */
    HOST_CHECK(ntlmssp_get_session_key(Data->auth_data, &Server->session_key, &Server->session_key_size) == 0);
    smb2_create_signing_key(Server);
    Body = Begin(SMB2_SESSION_SETUP, 0, 8);
    Put(Body, 9, 2);
    Put(Body + 4, HEADER + 8, 2);
    Sign();
    if (Attack == SetupUnsigned)
        Strip();
    Say(Ctx);
}

static void Validate(struct smb2_context *Ctx, ATTACK Attack)
{
    const uint8_t *Asked = Heard + HEADER + 56;
    uint8_t *Body;
    int i, Same;

    /* MS-SMB2 3.3.5.15.12: the server ends the connection when it heard something else before */
    HOST_CHECK((Heard[16] & SMB2_FLAGS_SIGNED) != 0);
    Same = Get(Asked, 4) == HeardCapabilities && Get(Asked + 20, 2) == HeardMode && Get(Asked + 22, 2) == HeardCount;
    for (i = 0; Same && i < HeardCount; i++)
        Same = Get(Asked + 24 + 2 * i, 2) == HeardDialects[i];
    if (!Same)
    {
        Refused = 1;
        return;
    }
    Validated = 1;
    if (Attack == ValidateDeleted)
    {
        Body = Begin(SMB2_IOCTL, SMB2_STATUS_USER_SESSION_DELETED, 8);
        Put(Body, 9, 2);
        Say(Ctx);
        return;
    }
    Body = Begin(SMB2_IOCTL, 0, 48 + 24);
    Put(Body, 49, 2);
    Put(Body + 4, SMB2_FSCTL_VALIDATE_NEGOTIATE_INFO, 4);
    memset(Body + 8, 0xff, 16);
    Put(Body + 24, HEADER + 48, 4);
    Put(Body + 32, HEADER + 48, 4);
    Put(Body + 36, 24, 4);
    Put(Body + 48, Server->capabilities, 4);
    memcpy(Body + 52, Server->server_guid, 16);
    Put(Body + 68, Server->security_mode, 2);
    Put(Body + 70, Server->dialect, 2);
    Sign();
    if (Attack == ValidateUnsigned)
        Strip();
    Say(Ctx);
}

static void Run(uint16_t Highest, ATTACK Attack, int Signing)
{
    struct smb2_context *Ctx = smb2_init_context();
    struct connect_data *Data = calloc(1, sizeof(*Data));
    int Pair[2], i, Good, Command;

    Server = smb2_init_context();
    HOST_CHECK(Ctx != NULL && Server != NULL && Data != NULL && socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, Pair) == 0);
    Ended = Refused = Validated = 0;
    Result = 1;
    Wire = Pair[1];
    Ctx->fd = Pair[0];
    smb2_set_sign(Ctx, Signing);
    Ctx->server = strdup("server");
    smb2_set_user(Ctx, "joe");
    smb2_set_password(Ctx, "password");
    for (i = 0; i < 16; i++)
        Server->server_guid[i] = (uint8_t)(i + 1);
    Data->cb = OnConnect;
    Data->server = strdup("server");
    Data->share = strdup("IPC$");
    Data->user = strdup("joe");
    Data->utf16_unc = smb2_utf8_to_utf16("\\\\server\\IPC$");
    Ctx->connect_data = Data;
    Ctx->connect_data_owned = 1;
    connect_cb(Ctx, 0, NULL, Data);
    while (Ended == 0 && !Refused && (Command = Listen(Ctx)) >= 0)
    {
        if (Command == SMB2_NEGOTIATE)
            Negotiate(Ctx, Highest, Attack);
        else if (Command == SMB2_SESSION_SETUP)
            LogOn(Ctx, Attack);
        else if (Command == SMB2_TREE_CONNECT)
        {
            uint8_t *Body = Begin(SMB2_TREE_CONNECT, 0, 16);

            Put(Body, 16, 2);
            Body[2] = 2;
            if (Heard[16] & SMB2_FLAGS_SIGNED)
                Sign();
            Say(Ctx);
        }
        else if (Command == SMB2_IOCTL)
            Validate(Ctx, Attack);
        else
            break;
    }

    /* what a version does not have cannot be taken away */
    Good = Attack == Nothing || Attack == Attacks ||
           (Attack == ServerCipher && Highest != SMB2_VERSION_0311) ||
           (Attack == SetupUnsigned && !Signing && Highest != SMB2_VERSION_0311) ||
           ((Attack == ValidateDeleted || Attack == ValidateUnsigned) && Highest == SMB2_VERSION_0311);
    HOST_CHECK_MSG((Ended == 1 && Result == 0) == Good, "version %x, signing %d, %s: %d ends, result %d %s", Highest, Signing,
                   Names[Attack], Ended, Result, smb2_get_error(Ctx));
    if (Good && Highest != SMB2_VERSION_0311)
        HOST_CHECK_MSG(Validated, "version %x, signing %d: nobody asked what the server had heard", Highest, Signing);
    close(Wire);
    smb2_destroy_context(Ctx);
    smb2_destroy_context(Server);
}

int main(void)
{
    static const uint16_t Versions[] = { SMB2_VERSION_0202, SMB2_VERSION_0210, SMB2_VERSION_0300, SMB2_VERSION_0302, SMB2_VERSION_0311 };
    int Version, Attack, Signing;

    for (Version = 0; Version < 5; Version++)
        for (Attack = Nothing; Attack < Attacks; Attack++)
            for (Signing = 0; Signing < 2; Signing++)
                Run(Versions[Version], Attack, Signing);
    return HOST_CHECK_DONE();
}
