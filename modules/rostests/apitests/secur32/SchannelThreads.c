/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests one thread encrypting while another decrypts on the same Schannel context
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>

#define MESSAGE_COUNT 2000
#define MESSAGE_SIZE 1000
#define RECORD_SIZE (MESSAGE_SIZE + 512)
#define TOKEN_SIZE 0x8000

typedef struct _RECORD
{
    ULONG Size;
    BYTE Data[RECORD_SIZE];
} RECORD;

typedef struct _DIRECTION
{
    PCtxtHandle Context;
    RECORD *Records;
    HANDLE Start;
    BYTE Seed;
    ULONG Done;
    SECURITY_STATUS Status;
    ULONG BadMessages;
} DIRECTION;

static WCHAR Container[] = L"LiberNTSchannelThreads";
static WCHAR Provider[] = MS_ENH_RSA_AES_PROV_W;
static SecPkgContext_StreamSizes Sizes;

static BYTE
MessageByte(
    _In_ BYTE Seed,
    _In_ ULONG Message,
    _In_ ULONG Offset)
{
    return (BYTE)(Seed + Message * 7 + (Message >> 8) + Offset);
}

static SECURITY_STATUS
EncryptRecord(
    _In_ PCtxtHandle Context,
    _In_ BYTE Seed,
    _In_ ULONG Message,
    _Out_ RECORD *Record)
{
    SecBuffer Buffers[4];
    SecBufferDesc Desc = { SECBUFFER_VERSION, ARRAYSIZE(Buffers), Buffers };
    SECURITY_STATUS Status;
    ULONG i;

    Buffers[0].BufferType = SECBUFFER_STREAM_HEADER;
    Buffers[0].cbBuffer = Sizes.cbHeader;
    Buffers[0].pvBuffer = Record->Data;
    Buffers[1].BufferType = SECBUFFER_DATA;
    Buffers[1].cbBuffer = MESSAGE_SIZE;
    Buffers[1].pvBuffer = Record->Data + Sizes.cbHeader;
    Buffers[2].BufferType = SECBUFFER_STREAM_TRAILER;
    Buffers[2].cbBuffer = Sizes.cbTrailer;
    Buffers[2].pvBuffer = Record->Data + Sizes.cbHeader + MESSAGE_SIZE;
    Buffers[3].BufferType = SECBUFFER_EMPTY;
    Buffers[3].cbBuffer = 0;
    Buffers[3].pvBuffer = NULL;
    for (i = 0; i < MESSAGE_SIZE; i++)
        Record->Data[Sizes.cbHeader + i] = MessageByte(Seed, Message, i);

    Status = EncryptMessage(Context, 0, &Desc, 0);
    Record->Size = Buffers[0].cbBuffer + Buffers[1].cbBuffer + Buffers[2].cbBuffer;
    return Status;
}

static SECURITY_STATUS
DecryptRecord(
    _In_ PCtxtHandle Context,
    _In_ BYTE Seed,
    _In_ ULONG Message,
    _Inout_ RECORD *Record,
    _Out_ BOOL *Matches)
{
    SecBuffer Buffers[4] = { { Record->Size, SECBUFFER_DATA, Record->Data } };
    SecBufferDesc Desc = { SECBUFFER_VERSION, ARRAYSIZE(Buffers), Buffers };
    SECURITY_STATUS Status;
    ULONG i;

    *Matches = FALSE;
    Status = DecryptMessage(Context, &Desc, 0, NULL);
    if (Status != SEC_E_OK)
        return Status;
    if (Buffers[1].BufferType != SECBUFFER_DATA || Buffers[1].cbBuffer != MESSAGE_SIZE)
        return Status;
    for (i = 0; i < MESSAGE_SIZE; i++)
    {
        if (((BYTE *)Buffers[1].pvBuffer)[i] != MessageByte(Seed, Message, i))
            return Status;
    }
    *Matches = TRUE;
    return Status;
}

static DWORD WINAPI
EncryptThread(
    _In_ PVOID Parameter)
{
    DIRECTION *Direction = Parameter;

    WaitForSingleObject(Direction->Start, INFINITE);
    for (Direction->Done = 0; Direction->Done < MESSAGE_COUNT; Direction->Done++)
    {
        Direction->Status = EncryptRecord(Direction->Context, Direction->Seed, Direction->Done,
                                          &Direction->Records[Direction->Done]);
        if (Direction->Status != SEC_E_OK)
            break;
    }
    return 0;
}

static DWORD WINAPI
DecryptThread(
    _In_ PVOID Parameter)
{
    DIRECTION *Direction = Parameter;
    BOOL Matches;

    if (Direction->Start)
        WaitForSingleObject(Direction->Start, INFINITE);
    for (Direction->Done = 0; Direction->Done < MESSAGE_COUNT; Direction->Done++)
    {
        Direction->Status = DecryptRecord(Direction->Context, Direction->Seed, Direction->Done,
                                          &Direction->Records[Direction->Done], &Matches);
        if (Direction->Status != SEC_E_OK)
            break;
        if (!Matches)
            Direction->BadMessages++;
    }
    return 0;
}

static PCCERT_CONTEXT
CreateServerCertificate(VOID)
{
    CRYPT_KEY_PROV_INFO KeyInfo = { Container, Provider, PROV_RSA_AES, 0, 0, NULL, AT_KEYEXCHANGE };
    CRYPT_ALGORITHM_IDENTIFIER Algorithm = { (LPSTR)szOID_RSA_SHA256RSA };
    PCCERT_CONTEXT Certificate = NULL;
    CERT_NAME_BLOB Name;
    BYTE NameData[64];
    HCRYPTPROV Prov;
    HCRYPTKEY Key;
    BOOL Ret;

    CryptAcquireContextW(&Prov, Container, Provider, PROV_RSA_AES, CRYPT_DELETEKEYSET);
    Ret = CryptAcquireContextW(&Prov, Container, Provider, PROV_RSA_AES, CRYPT_NEWKEYSET);
    ok(Ret, "CryptAcquireContext failed: %#lx\n", GetLastError());
    if (!Ret)
        return NULL;
    Ret = CryptGenKey(Prov, AT_KEYEXCHANGE, (2048 << 16) | CRYPT_EXPORTABLE, &Key);
    ok(Ret, "CryptGenKey failed: %#lx\n", GetLastError());
    if (Ret)
    {
        Name.cbData = sizeof(NameData);
        Name.pbData = NameData;
        Ret = CertStrToNameW(X509_ASN_ENCODING, L"CN=localhost", CERT_X500_NAME_STR, NULL, NameData, &Name.cbData, NULL);
        ok(Ret, "CertStrToName failed: %#lx\n", GetLastError());
        Certificate = CertCreateSelfSignCertificate(Prov, &Name, 0, &KeyInfo, &Algorithm, NULL, NULL, NULL);
        ok(Certificate != NULL, "CertCreateSelfSignCertificate failed: %#lx\n", GetLastError());
        CryptDestroyKey(Key);
    }
    CryptReleaseContext(Prov, 0);
    return Certificate;
}

static BOOL
Connect(
    _In_ PCredHandle ClientCred,
    _In_ PCredHandle ServerCred,
    _Out_ PCtxtHandle Client,
    _Out_ PCtxtHandle Server)
{
    static BYTE Tokens[2][TOKEN_SIZE];
    SECURITY_STATUS Status[2] = { SEC_I_CONTINUE_NEEDED, SEC_I_CONTINUE_NEEDED };
    BOOL Created[2] = { FALSE, FALSE };
    ULONG Pending = 0, Attributes, Side, Turn;

    for (Turn = 0; Turn < 10 && (Status[0] != SEC_E_OK || Status[1] != SEC_E_OK); Turn++)
    {
        SecBuffer In[2] = { { Pending, SECBUFFER_TOKEN, Tokens[!(Turn & 1)] }, { 0, SECBUFFER_EMPTY, NULL } };
        SecBuffer Out[1] = { { TOKEN_SIZE, SECBUFFER_TOKEN, Tokens[Turn & 1] } };
        SecBufferDesc InDesc = { SECBUFFER_VERSION, ARRAYSIZE(In), In };
        SecBufferDesc OutDesc = { SECBUFFER_VERSION, ARRAYSIZE(Out), Out };

        Side = Turn & 1;
        if (Side == 0)
            Status[0] = InitializeSecurityContextW(ClientCred, Created[0] ? Client : NULL, (SEC_WCHAR *)L"localhost",
                                                   ISC_REQ_CONFIDENTIALITY | ISC_REQ_STREAM | ISC_REQ_MANUAL_CRED_VALIDATION,
                                                   0, 0, Created[0] ? &InDesc : NULL, 0, Client, &OutDesc, &Attributes, NULL);
        else
            Status[1] = AcceptSecurityContext(ServerCred, Created[1] ? Server : NULL, &InDesc,
                                              ASC_REQ_CONFIDENTIALITY | ASC_REQ_STREAM, 0, Server, &OutDesc, &Attributes,
                                              NULL);
        if (Status[Side] != SEC_E_OK && Status[Side] != SEC_I_CONTINUE_NEEDED)
            break;
        Created[Side] = TRUE;
        Pending = Out[0].cbBuffer;
    }
    ok(Status[0] == SEC_E_OK && Status[1] == SEC_E_OK, "handshake: client %#lx, server %#lx\n", Status[0], Status[1]);
    if (Status[0] == SEC_E_OK && Status[1] == SEC_E_OK)
        return TRUE;
    if (Created[0])
        DeleteSecurityContext(Client);
    if (Created[1])
        DeleteSecurityContext(Server);
    return FALSE;
}

static VOID
TestBothDirections(
    _In_ PCtxtHandle Client,
    _In_ PCtxtHandle Server)
{
    DIRECTION Send = { Client }, Receive = { Client }, Check = { Server };
    SECURITY_STATUS Status = SEC_E_OK;
    HANDLE Threads[2];
    ULONG i;

    Send.Records = HeapAlloc(GetProcessHeap(), 0, MESSAGE_COUNT * sizeof(RECORD));
    Receive.Records = HeapAlloc(GetProcessHeap(), 0, MESSAGE_COUNT * sizeof(RECORD));
    Send.Start = Receive.Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Send.Records && Receive.Records && Send.Start, "no memory\n");
    if (!Send.Records || !Receive.Records || !Send.Start)
        return;
    Send.Seed = Check.Seed = 0x11;
    Receive.Seed = 0x77;

    for (i = 0; i < MESSAGE_COUNT && Status == SEC_E_OK; i++)
        Status = EncryptRecord(Server, Receive.Seed, i, &Receive.Records[i]);
    ok(Status == SEC_E_OK, "server message %lu: %#lx\n", i, Status);

    Threads[0] = CreateThread(NULL, 0, EncryptThread, &Send, 0, NULL);
    Threads[1] = CreateThread(NULL, 0, DecryptThread, &Receive, 0, NULL);
    ok(Threads[0] && Threads[1], "CreateThread failed: %lu\n", GetLastError());
    SetEvent(Send.Start);
    WaitForMultipleObjects(ARRAYSIZE(Threads), Threads, TRUE, INFINITE);
    CloseHandle(Threads[0]);
    CloseHandle(Threads[1]);

    ok(Send.Done == MESSAGE_COUNT, "encrypted %lu messages, then %#lx\n", Send.Done, Send.Status);
    ok(Receive.Done == MESSAGE_COUNT, "decrypted %lu messages, then %#lx\n", Receive.Done, Receive.Status);
    ok(Receive.BadMessages == 0, "%lu messages decrypted to other data\n", Receive.BadMessages);

    if (Send.Done == MESSAGE_COUNT)
    {
        Check.Records = Send.Records;
        DecryptThread(&Check);
        ok(Check.Done == MESSAGE_COUNT, "the server decrypted %lu messages, then %#lx\n", Check.Done, Check.Status);
        ok(Check.BadMessages == 0, "%lu messages reached the server with other data\n", Check.BadMessages);
    }
    CloseHandle(Send.Start);
    HeapFree(GetProcessHeap(), 0, Send.Records);
    HeapFree(GetProcessHeap(), 0, Receive.Records);
}

START_TEST(SchannelThreads)
{
    SCHANNEL_CRED Cred = { SCHANNEL_CRED_VERSION };
    CredHandle ClientCred, ServerCred;
    CtxtHandle Client, Server;
    PCCERT_CONTEXT Certificate;
    SECURITY_STATUS Status;
    HCRYPTPROV Prov;

    Certificate = CreateServerCertificate();
    if (!Certificate)
        return;

    Cred.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT;
    Cred.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_CRED_MANUAL_CRED_VALIDATION;
    Status = AcquireCredentialsHandleW(NULL, (SEC_WCHAR *)UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL, &Cred, NULL, NULL,
                                       &ClientCred, NULL);
    ok(Status == SEC_E_OK, "client credentials: %#lx\n", Status);
    if (Status == SEC_E_OK)
    {
        Cred.grbitEnabledProtocols = SP_PROT_TLS1_2_SERVER;
        Cred.cCreds = 1;
        Cred.paCred = &Certificate;
        Status = AcquireCredentialsHandleW(NULL, (SEC_WCHAR *)UNISP_NAME_W, SECPKG_CRED_INBOUND, NULL, &Cred, NULL, NULL,
                                           &ServerCred, NULL);
        ok(Status == SEC_E_OK, "server credentials: %#lx\n", Status);
        if (Status == SEC_E_OK)
        {
            if (Connect(&ClientCred, &ServerCred, &Client, &Server))
            {
                Status = QueryContextAttributesW(&Client, SECPKG_ATTR_STREAM_SIZES, &Sizes);
                ok(Status == SEC_E_OK, "stream sizes: %#lx\n", Status);
                ok(Sizes.cbHeader + MESSAGE_SIZE + Sizes.cbTrailer <= RECORD_SIZE, "header %lu, trailer %lu\n",
                   Sizes.cbHeader, Sizes.cbTrailer);
                if (Status == SEC_E_OK && Sizes.cbHeader + MESSAGE_SIZE + Sizes.cbTrailer <= RECORD_SIZE)
                    TestBothDirections(&Client, &Server);
                DeleteSecurityContext(&Client);
                DeleteSecurityContext(&Server);
            }
            FreeCredentialsHandle(&ServerCred);
        }
        FreeCredentialsHandle(&ClientCred);
    }
    CertFreeCertificateContext(Certificate);
    CryptAcquireContextW(&Prov, Container, Provider, PROV_RSA_AES, CRYPT_DELETEKEYSET);
}
