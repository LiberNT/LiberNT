/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Session key of NTLM contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <rpc.h>
#define SECURITY_WIN32
#include <sspi.h>
#include <lm.h>

#define TEST_USER L"lntstream"
#define TEST_PASSWORD L"Str3am!Probe#2026"
#define MAX_TOKEN 12288

typedef struct _PEER
{
    CredHandle Cred;
    CtxtHandle Ctxt;
    BOOL HaveCred;
    BOOL HaveCtxt;
    ULONG Attr;
    BYTE Out[MAX_TOKEN];
    ULONG OutLen;
} PEER;

static PEER Client, Server;

static
SECURITY_STATUS
ClientStep(
    _In_ ULONG Flags)
{
    SecBuffer InBuf = { Server.OutLen, SECBUFFER_TOKEN, Server.Out };
    SecBuffer OutBuf = { MAX_TOKEN, SECBUFFER_TOKEN, Client.Out };
    SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &InBuf }, OutDesc = { SECBUFFER_VERSION, 1, &OutBuf };
    SECURITY_STATUS Status;
    TimeStamp Expiry;

    Status = InitializeSecurityContextW(&Client.Cred, Client.HaveCtxt ? &Client.Ctxt : NULL, NULL, Flags, 0,
                                        SECURITY_NATIVE_DREP, Client.HaveCtxt ? &InDesc : NULL, 0,
                                        &Client.Ctxt, &OutDesc, &Client.Attr, &Expiry);
    if (SUCCEEDED(Status))
        Client.HaveCtxt = TRUE;
    Client.OutLen = OutBuf.cbBuffer;
    return Status;
}

static
SECURITY_STATUS
ServerStep(VOID)
{
    SecBuffer InBuf = { Client.OutLen, SECBUFFER_TOKEN, Client.Out };
    SecBuffer OutBuf = { MAX_TOKEN, SECBUFFER_TOKEN, Server.Out };
    SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &InBuf }, OutDesc = { SECBUFFER_VERSION, 1, &OutBuf };
    SECURITY_STATUS Status;
    TimeStamp Expiry;

    Status = AcceptSecurityContext(&Server.Cred, Server.HaveCtxt ? &Server.Ctxt : NULL, &InDesc,
                                   ASC_REQ_CONNECTION, SECURITY_NATIVE_DREP, &Server.Ctxt, &OutDesc,
                                   &Server.Attr, &Expiry);
    if (SUCCEEDED(Status))
        Server.HaveCtxt = TRUE;
    Server.OutLen = OutBuf.cbBuffer;
    return Status;
}

static
VOID
Close(VOID)
{
    if (Client.HaveCtxt)
        DeleteSecurityContext(&Client.Ctxt);
    if (Server.HaveCtxt)
        DeleteSecurityContext(&Server.Ctxt);
    if (Client.HaveCred)
        FreeCredentialsHandle(&Client.Cred);
    if (Server.HaveCred)
        FreeCredentialsHandle(&Server.Cred);
    ZeroMemory(&Client, sizeof(Client));
    ZeroMemory(&Server, sizeof(Server));
}

static
SECURITY_STATUS
QueryKey(
    _In_ PEER *Peer,
    _Out_writes_bytes_(64) PBYTE Key,
    _Out_ PULONG Length)
{
    SecPkgContext_SessionKey SessionKey = { 0x55, NULL };
    SECURITY_STATUS Status = QueryContextAttributesW(&Peer->Ctxt, SECPKG_ATTR_SESSION_KEY, &SessionKey);

    *Length = 0;
    if (Status != SEC_E_OK)
        return Status;
    *Length = SessionKey.SessionKeyLength;
    memcpy(Key, SessionKey.SessionKey, min(SessionKey.SessionKeyLength, 64));
    FreeContextBuffer(SessionKey.SessionKey);
    return Status;
}

static
BOOL
Open(
    _In_ PCWSTR Package,
    _In_ ULONG Flags)
{
    WCHAR Domain[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = ARRAYSIZE(Domain);
    SEC_WINNT_AUTH_IDENTITY_W Id = { 0 };
    SECURITY_STATUS Status, KeyStatus;
    TimeStamp Expiry;
    BYTE Key[64];
    ULONG Length;

    GetComputerNameW(Domain, &Size);
    Id.User = TEST_USER;
    Id.UserLength = ARRAYSIZE(TEST_USER) - 1;
    Id.Domain = Domain;
    Id.DomainLength = Size;
    Id.Password = TEST_PASSWORD;
    Id.PasswordLength = ARRAYSIZE(TEST_PASSWORD) - 1;
    Id.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    Status = AcquireCredentialsHandleW(NULL, (PWSTR)Package, SECPKG_CRED_OUTBOUND, NULL, &Id, NULL, NULL,
                                       &Client.Cred, &Expiry);
    ok(Status == SEC_E_OK, "%ls: client credentials 0x%08lx\n", Package, Status);
    Client.HaveCred = Status == SEC_E_OK;
    Status = AcquireCredentialsHandleW(NULL, (PWSTR)Package, SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL,
                                       &Server.Cred, &Expiry);
    ok(Status == SEC_E_OK, "%ls: server credentials 0x%08lx\n", Package, Status);
    Server.HaveCred = Status == SEC_E_OK;
    if (!Client.HaveCred || !Server.HaveCred)
        return FALSE;

    Status = ClientStep(Flags);
    ok(Status == SEC_I_CONTINUE_NEEDED, "%ls: first client step 0x%08lx\n", Package, Status);
    Status = QueryKey(&Client, Key, &Length);
    ok(Status == SEC_E_INVALID_HANDLE, "%ls: key of an unfinished client 0x%08lx\n", Package, Status);
    Status = ServerStep();
    ok(Status == SEC_I_CONTINUE_NEEDED, "%ls: first server step 0x%08lx\n", Package, Status);
    KeyStatus = QueryKey(&Server, Key, &Length);
    ok(KeyStatus == SEC_E_INVALID_HANDLE, "%ls: key of an unfinished server 0x%08lx\n", Package, KeyStatus);
    while (Status == SEC_I_CONTINUE_NEEDED)
    {
        Status = ClientStep(Flags);
        if (FAILED(Status) || !Client.OutLen)
            break;
        Status = ServerStep();
    }
    ok(Status == SEC_E_OK, "%ls: last step 0x%08lx\n", Package, Status);
    return Status == SEC_E_OK;
}

static
VOID
TestKey(
    _In_ PCWSTR Package,
    _In_ ULONG Flags)
{
    BYTE ClientKey[64], ServerKey[64];
    ULONG ClientLength, ServerLength;
    SECURITY_STATUS Status;

    if (Open(Package, Flags))
    {
        Status = QueryKey(&Client, ClientKey, &ClientLength);
        ok(Status == SEC_E_OK, "%ls %lx: client key 0x%08lx\n", Package, Flags, Status);
        ok(ClientLength == 16, "%ls %lx: client key length %lu\n", Package, Flags, ClientLength);
        Status = QueryKey(&Server, ServerKey, &ServerLength);
        ok(Status == SEC_E_OK, "%ls %lx: server key 0x%08lx\n", Package, Flags, Status);
        ok(ServerLength == 16, "%ls %lx: server key length %lu\n", Package, Flags, ServerLength);
        ok(ClientLength == ServerLength && ClientLength && !memcmp(ClientKey, ServerKey, min(ClientLength, 64)),
           "%ls %lx: the keys differ\n", Package, Flags);
    }
    Close();
}

START_TEST(MessageStream)
{
    static const PCWSTR Packages[] = { L"NTLM", L"Negotiate" };
    USER_INFO_1 Info = { 0 };
    NET_API_STATUS Error;
    ULONG i;

    Info.usri1_name = TEST_USER;
    Info.usri1_password = TEST_PASSWORD;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    NetUserDel(NULL, TEST_USER);
    Error = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Error != NERR_Success)
    {
        skip("Creating the test user failed: %lu\n", Error);
        return;
    }

    for (i = 0; i < ARRAYSIZE(Packages); i++)
    {
        TestKey(Packages[i], ISC_REQ_CONFIDENTIALITY);
        TestKey(Packages[i], ISC_REQ_INTEGRITY);
        TestKey(Packages[i], 0);
    }

    Error = NetUserDel(NULL, TEST_USER);
    ok(Error == NERR_Success, "deleting the test user: %lu\n", Error);
}
