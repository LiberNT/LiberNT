/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for NTLM and Negotiate with the credentials of the caller on one machine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <rpc.h>
#define SECURITY_WIN32
#include <sspi.h>
#include <stdio.h>

#define MAX_TOKEN 4096
#define SEALED (ISC_REQ_CONFIDENTIALITY | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT)
#define F_LOCAL_CALL 0x00004000
#define F_SUPPLIED   0x00003000
#define F_IDENTIFY   0x00100000
#define F_TARGET_INFO 0x00800000

typedef enum { ChangeNothing, ChangeContext, ChangeLocalFlag, ChangeMachine, ChangeDomain } CHANGE;

typedef struct
{
    CredHandle ClientCred, ServerCred;
    CtxtHandle Client, Server;
    BOOL HaveClientCred, HaveServerCred, HaveClient, HaveServer;
    BYTE Message[5][MAX_TOKEN];
    ULONG Length[5];
    SECURITY_STATUS Status[5];
    ULONG Attributes[5];
} EXCHANGE;

static EXCHANGE X;

static ULONG
Get32(const BYTE *Data)
{
    return Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static void
Close(void)
{
    if (X.HaveClient) DeleteSecurityContext(&X.Client);
    if (X.HaveServer) DeleteSecurityContext(&X.Server);
    if (X.HaveClientCred) FreeCredentialsHandle(&X.ClientCred);
    if (X.HaveServerCred) FreeCredentialsHandle(&X.ServerCred);
    ZeroMemory(&X, sizeof(X));
}

static BOOL
ExchangeAs(PCWSTR Package, PVOID Identity, ULONG ClientFlags, ULONG ServerFlags, PCWSTR Target, CHANGE Change)
{
    SecBuffer In, Out;
    SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &In }, OutDesc = { SECBUFFER_VERSION, 1, &Out };
    TimeStamp Expiry;
    ULONG i;

    ZeroMemory(&X, sizeof(X));
    X.HaveClientCred = AcquireCredentialsHandleW(NULL, (PWSTR)Package, SECPKG_CRED_OUTBOUND, NULL, Identity, NULL, NULL,
                                                 &X.ClientCred, &Expiry) == SEC_E_OK;
    X.HaveServerCred = AcquireCredentialsHandleW(NULL, (PWSTR)Package, SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL,
                                                 &X.ServerCred, &Expiry) == SEC_E_OK;
    ok(X.HaveClientCred && X.HaveServerCred, "No credentials\n");
    if (!X.HaveClientCred || !X.HaveServerCred)
        return FALSE;

    for (i = 0; i < 5; i++)
    {
        if (i == 4 && !X.Length[3])
            break;
        Out.cbBuffer = MAX_TOKEN;
        Out.BufferType = SECBUFFER_TOKEN;
        Out.pvBuffer = X.Message[i];
        if (i)
        {
            In.cbBuffer = X.Length[i - 1];
            In.BufferType = SECBUFFER_TOKEN;
            In.pvBuffer = X.Message[i - 1];
        }

        if (i & 1)
        {
            X.Status[i] = AcceptSecurityContext(&X.ServerCred, X.HaveServer ? &X.Server : NULL, &InDesc, ServerFlags,
                                                SECURITY_NATIVE_DREP, &X.Server, &OutDesc, &X.Attributes[i], &Expiry);
            if (X.Status[i] >= 0) X.HaveServer = TRUE;
        }
        else
        {
            X.Status[i] = InitializeSecurityContextW(&X.ClientCred, X.HaveClient ? &X.Client : NULL, (PWSTR)Target,
                                                     ClientFlags, 0, SECURITY_NATIVE_DREP, i ? &InDesc : NULL, 0,
                                                     &X.Client, &OutDesc, &X.Attributes[i], &Expiry);
            if (X.Status[i] >= 0) X.HaveClient = TRUE;
        }
        X.Length[i] = Out.cbBuffer;
        if (X.Status[i] < 0)
            return FALSE;

        if (i == 0 && Change == ChangeMachine)
            X.Message[0][Get32(X.Message[0] + 28)] ^= 1;
        if (i == 0 && Change == ChangeDomain)
            ZeroMemory(X.Message[0] + 16, 8);
        if (i == 1 && Change == ChangeContext)
            X.Message[1][32] ^= 1;
        if (i == 1 && Change == ChangeLocalFlag)
            X.Message[1][21] &= ~(F_LOCAL_CALL >> 8);
    }

    return X.Status[3] == SEC_E_OK && X.Status[4] == SEC_E_OK;
}

static BOOL
Exchange(PCWSTR Package, ULONG ClientFlags, ULONG ServerFlags, PCWSTR Target, CHANGE Change)
{
    return ExchangeAs(Package, NULL, ClientFlags, ServerFlags, Target, Change);
}

static BOOL
SameUser(HANDLE Token, HANDLE Other)
{
    BYTE A[256], B[256];
    DWORD Length;

    return GetTokenInformation(Token, TokenUser, A, sizeof(A), &Length) &&
           GetTokenInformation(Other, TokenUser, B, sizeof(B), &Length) &&
           EqualSid(((TOKEN_USER *)A)->User.Sid, ((TOKEN_USER *)B)->User.Sid);
}

static void
CheckToken(HANDLE Token, SECURITY_IMPERSONATION_LEVEL Expected)
{
    SECURITY_IMPERSONATION_LEVEL Level = -1;
    TOKEN_STATISTICS Own, Got;
    TOKEN_TYPE Type = 0;
    HANDLE Process;
    DWORD Length, OwnSession = 0, Session = 1000;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Process), "OpenProcessToken failed\n");
    ok(SameUser(Token, Process), "Not the user of the process\n");
    ok(GetTokenInformation(Token, TokenType, &Type, sizeof(Type), &Length), "TokenType failed\n");
    ok(Type == TokenImpersonation, "Type is %d\n", Type);
    ok(GetTokenInformation(Token, TokenImpersonationLevel, &Level, sizeof(Level), &Length), "Level failed\n");
    ok(Level == Expected, "Level is %d, expected %d\n", Level, Expected);
    ok(GetTokenInformation(Token, TokenStatistics, &Got, sizeof(Got), &Length), "Statistics failed\n");
    ok(GetTokenInformation(Process, TokenStatistics, &Own, sizeof(Own), &Length), "Statistics failed\n");
    ok(!memcmp(&Own.AuthenticationId, &Got.AuthenticationId, sizeof(LUID)), "Another logon session\n");
    ok(memcmp(&Own.TokenId, &Got.TokenId, sizeof(LUID)), "The same token\n");
    ok(Own.GroupCount == Got.GroupCount, "%lu groups, expected %lu\n", Got.GroupCount, Own.GroupCount);
    ok(Own.PrivilegeCount == Got.PrivilegeCount, "%lu privileges, expected %lu\n", Got.PrivilegeCount, Own.PrivilegeCount);
    GetTokenInformation(Token, TokenSessionId, &Session, sizeof(Session), &Length);
    GetTokenInformation(Process, TokenSessionId, &OwnSession, sizeof(OwnSession), &Length);
    ok(Session == OwnSession, "Session %lu, expected %lu\n", Session, OwnSession);
    CloseHandle(Process);
}

static void
TestSuccess(PCWSTR Package, PCWSTR Target)
{
    BOOL Ntlm = !_wcsicmp(Package, L"NTLM"), Done;
    SecPkgContext_NamesW Names;
    SecPkgContext_SessionKey ClientKey, ServerKey;
    WCHAR User[256], Domain[256], Full[520];
    DWORD UserLength = ARRAYSIZE(User), DomainLength = ARRAYSIZE(Domain), Length;
    BYTE Buffer[256];
    SID_NAME_USE Use;
    HANDLE Token = NULL, Thread;
    SECURITY_STATUS Status;
    ULONG i;

    winetest_push_context("%ls '%ls'", Package, Target ? Target : L"(none)");
    Done = Exchange(Package, SEALED, SEALED, Target, ChangeNothing);
    ok(Done, "Failed: %08lx %08lx %08lx %08lx\n", X.Status[0], X.Status[1], X.Status[2], X.Status[3]);

    if (Ntlm)
    {
        ok((Get32(X.Message[0] + 12) & F_SUPPLIED) == F_SUPPLIED, "Flags %08lx\n", Get32(X.Message[0] + 12));
        ok((Get32(X.Message[1] + 20) & F_LOCAL_CALL) != 0, "Flags %08lx\n", Get32(X.Message[1] + 20));
        ok((Get32(X.Message[1] + 20) & F_TARGET_INFO) != 0, "Flags %08lx\n", Get32(X.Message[1] + 20));
        ok(Get32(X.Message[1] + 32) || Get32(X.Message[1] + 36), "No context number\n");
        ok((Get32(X.Message[2] + 60) & F_LOCAL_CALL) != 0, "Flags %08lx\n", Get32(X.Message[2] + 60));
        for (i = 12; i < 60; i += 8)
            ok((Get32(X.Message[2] + i) & 0xffff) == 0, "Field %lu has %lu bytes\n", i, Get32(X.Message[2] + i) & 0xffff);
        ok(X.Attributes[2] == (0x00010000 | SEALED), "Attributes %08lx\n", X.Attributes[2]);
        ok(X.Attributes[3] == (0x00020000 | SEALED), "Attributes %08lx\n", X.Attributes[3]);
    }

    Status = QuerySecurityContextToken(&X.Server, &Token);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    if (Status == SEC_E_OK)
    {
        CheckToken(Token, SecurityImpersonation);
        CloseHandle(Token);
    }
    ok(QuerySecurityContextToken(&X.Client, &Token) != SEC_E_OK, "The client got a token\n");

    Status = ImpersonateSecurityContext(&X.Server);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    if (Status == SEC_E_OK)
    {
        ok(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Thread), "No thread token\n");
        CheckToken(Thread, SecurityImpersonation);
        CloseHandle(Thread);
        ok(RevertSecurityContext(&X.Server) == SEC_E_OK, "Revert failed\n");
        ok(!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Thread), "Still a thread token\n");
    }

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "OpenProcessToken failed\n");
    GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length);
    CloseHandle(Token);
    LookupAccountSidW(NULL, ((TOKEN_USER *)Buffer)->User.Sid, User, &UserLength, Domain, &DomainLength, &Use);
    _snwprintf(Full, ARRAYSIZE(Full), L"%s\\%s", Domain, User);
    for (i = 0; i < 2; i++)
    {
        Names.sUserName = NULL;
        Status = QueryContextAttributesW(i ? &X.Server : &X.Client, SECPKG_ATTR_NAMES, &Names);
        ok(Status == SEC_E_OK, "Status %08lx\n", Status);
        ok(Names.sUserName && !_wcsicmp(Names.sUserName, Full), "Name %ls, expected %ls\n",
           Names.sUserName ? Names.sUserName : L"(none)", Full);
        if (Names.sUserName) FreeContextBuffer(Names.sUserName);
    }

    ZeroMemory(&ClientKey, sizeof(ClientKey));
    ZeroMemory(&ServerKey, sizeof(ServerKey));
    Status = QueryContextAttributesW(&X.Client, SECPKG_ATTR_SESSION_KEY, &ClientKey);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    Status = QueryContextAttributesW(&X.Server, SECPKG_ATTR_SESSION_KEY, &ServerKey);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    ok(ClientKey.SessionKeyLength == 16 && ServerKey.SessionKeyLength == 16, "Lengths %lu %lu\n",
       ClientKey.SessionKeyLength, ServerKey.SessionKeyLength);
    ok(ClientKey.SessionKey && ServerKey.SessionKey && !memcmp(ClientKey.SessionKey, ServerKey.SessionKey, 16),
       "Different session keys\n");
    if (ClientKey.SessionKey) FreeContextBuffer(ClientKey.SessionKey);
    if (ServerKey.SessionKey) FreeContextBuffer(ServerKey.SessionKey);
    Close();
    winetest_pop_context();
}

static void
TestIdentify(void)
{
    HANDLE Token;
    SECURITY_STATUS Status;

    ok(Exchange(L"NTLM", SEALED | ISC_REQ_IDENTIFY, SEALED | ASC_REQ_IDENTIFY, NULL, ChangeNothing), "Failed\n");
    ok((Get32(X.Message[0] + 12) & F_IDENTIFY) != 0, "Flags %08lx\n", Get32(X.Message[0] + 12));
    ok(X.Attributes[2] == (0x00030000 | SEALED), "Attributes %08lx\n", X.Attributes[2]);
    ok(X.Attributes[3] == (0x000a0000 | SEALED), "Attributes %08lx\n", X.Attributes[3]);
    Status = QuerySecurityContextToken(&X.Server, &Token);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    if (Status == SEC_E_OK)
    {
        CheckToken(Token, SecurityIdentification);
        CloseHandle(Token);
    }
    Close();
}

static void
TestTargets(void)
{
    static const PCWSTR Good[] = { L"", L"http/localhost", L"http/LOCALHOST", L"http/localhost:8000", L"http/127.0.0.1",
                                   L"http/127.0.0.2", L"http/[::1]", L"http/::1", L"/localhost", L"http/localhost/other",
                                   L"other.example", L"user@realm", L"domain\\user", L" " };
    static const PCWSTR Bad[] = { L"http/other", L"http/other.example", L"a/b/c", L"http/other/localhost", L"/",
                                  L"http/", L"host/.", L"http/localhost.example" };
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1], Target[80];
    DWORD Length = ARRAYSIZE(Name);
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Good); i++)
        TestSuccess(L"NTLM", Good[i]);
    GetComputerNameW(Name, &Length);
    _snwprintf(Target, ARRAYSIZE(Target), L"http/%s", Name);
    TestSuccess(L"NTLM", Target);
    _snwprintf(Target, ARRAYSIZE(Target), L"http/%s:99", Name);
    TestSuccess(L"NTLM", Target);

    for (i = 0; i < ARRAYSIZE(Bad); i++)
    {
        winetest_push_context("'%ls'", Bad[i]);
        ok(!Exchange(L"NTLM", SEALED, SEALED, Bad[i], ChangeNothing), "Succeeded\n");
        ok(X.Status[2] == SEC_E_OK, "Client status %08lx\n", X.Status[2]);
        ok(X.Status[3] == SEC_E_LOGON_DENIED, "Server status %08lx\n", X.Status[3]);
        Close();
        winetest_pop_context();
    }
}

static void
TestChanged(void)
{
    static const CHANGE Changes[] = { ChangeContext, ChangeLocalFlag, ChangeMachine, ChangeDomain };
    HANDLE Token;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Changes); i++)
    {
        BOOL Done;

        winetest_push_context("Change %d", Changes[i]);
        Done = Exchange(L"NTLM", SEALED, SEALED, NULL, Changes[i]);
        ok(X.Status[2] == SEC_E_OK, "Client status %08lx\n", X.Status[2]);
        ok((Get32(X.Message[2] + 60) & F_LOCAL_CALL) == 0, "Flags %08lx\n", Get32(X.Message[2] + 60));
        if (Changes[i] == ChangeMachine || Changes[i] == ChangeDomain)
            ok((Get32(X.Message[1] + 20) & F_LOCAL_CALL) == 0, "Flags %08lx\n", Get32(X.Message[1] + 20));
        if (Done && QuerySecurityContextToken(&X.Server, &Token) == SEC_E_OK)
        {
            HANDLE Process;

            OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Process);
            ok(!SameUser(Token, Process), "The server got the token of the caller\n");
            CloseHandle(Process);
            CloseHandle(Token);
        }
        Close();
        winetest_pop_context();
    }
}

static void
TestReplay(void)
{
    SecBuffer In, Out;
    SecBufferDesc InDesc = { SECBUFFER_VERSION, 1, &In }, OutDesc = { SECBUFFER_VERSION, 1, &Out };
    BYTE Reply[MAX_TOKEN], Buffer[MAX_TOKEN];
    HANDLE Process, Token;
    CtxtHandle Second;
    CredHandle Cred;
    SECURITY_STATUS Status;
    TimeStamp Expiry;
    ULONG Length, Attributes;

    ok(Exchange(L"NTLM", SEALED, SEALED, NULL, ChangeNothing), "Failed\n");
    Length = X.Length[2];
    CopyMemory(Reply, X.Message[2], sizeof(Reply));
    Close();

    ok(AcquireCredentialsHandleW(NULL, L"NTLM", SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL, &Cred, &Expiry) == SEC_E_OK,
       "No credentials\n");
    ok(Exchange(L"NTLM", SEALED, SEALED, NULL, ChangeNothing), "Failed\n");
    In.cbBuffer = X.Length[0];
    In.BufferType = SECBUFFER_TOKEN;
    In.pvBuffer = X.Message[0];
    Out.cbBuffer = sizeof(Buffer);
    Out.BufferType = SECBUFFER_TOKEN;
    Out.pvBuffer = Buffer;
    Status = AcceptSecurityContext(&Cred, NULL, &InDesc, SEALED, SECURITY_NATIVE_DREP, &Second, &OutDesc, &Attributes, &Expiry);
    ok(Status == SEC_I_CONTINUE_NEEDED, "Status %08lx\n", Status);
    if (Status == SEC_I_CONTINUE_NEEDED)
    {
        In.cbBuffer = Length;
        In.pvBuffer = Reply;
        Out.cbBuffer = sizeof(Buffer);
        Status = AcceptSecurityContext(&Cred, &Second, &InDesc, SEALED, SECURITY_NATIVE_DREP, &Second, &OutDesc,
                                       &Attributes, &Expiry);
        Status = Status == SEC_E_OK ? QuerySecurityContextToken(&Second, &Token) : Status;
        if (Status == SEC_E_OK)
        {
            OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Process);
            ok(!SameUser(Token, Process), "An unanswered call gave the token of the caller\n");
            CloseHandle(Process);
            CloseHandle(Token);
        }
        else
            trace("An unanswered call ends with %08lx\n", Status);
        DeleteSecurityContext(&Second);
    }
    FreeCredentialsHandle(&Cred);
    Close();
}

static void
TestThreadToken(void)
{
    HANDLE Process, Reduced, Identify, Token;
    TOKEN_STATISTICS Statistics, Expected;
    CredHandle Cred;
    TimeStamp Expiry;
    SECURITY_STATUS Status;
    DWORD Length;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Process), "OpenProcessToken failed\n");
    ok(DuplicateToken(Process, SecurityIdentification, &Identify), "DuplicateToken failed\n");
    ok(SetThreadToken(NULL, Identify), "SetThreadToken failed\n");
    Status = AcquireCredentialsHandleW(NULL, L"NTLM", SECPKG_CRED_OUTBOUND, NULL, NULL, NULL, NULL, &Cred, &Expiry);
    ok(Status == SEC_E_NO_CREDENTIALS, "Status %08lx\n", Status);
    if (Status == SEC_E_OK) FreeCredentialsHandle(&Cred);
    Status = AcquireCredentialsHandleW(NULL, L"NTLM", SECPKG_CRED_INBOUND, NULL, NULL, NULL, NULL, &Cred, &Expiry);
    ok(Status == SEC_E_NO_CREDENTIALS, "Status %08lx\n", Status);
    if (Status == SEC_E_OK) FreeCredentialsHandle(&Cred);
    RevertToSelf();
    CloseHandle(Identify);

    ok(CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Token), "No reduced token\n");
    ok(DuplicateToken(Token, SecurityImpersonation, &Reduced), "DuplicateToken failed\n");
    CloseHandle(Token);
    ok(GetTokenInformation(Reduced, TokenStatistics, &Expected, sizeof(Expected), &Length), "Statistics failed\n");
    ok(SetThreadToken(NULL, Reduced), "SetThreadToken failed\n");
    ok(Exchange(L"NTLM", SEALED, SEALED, NULL, ChangeNothing), "Failed\n");
    RevertToSelf();
    Status = QuerySecurityContextToken(&X.Server, &Token);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    if (Status == SEC_E_OK)
    {
        ok(GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length), "Statistics failed\n");
        ok(Statistics.PrivilegeCount == Expected.PrivilegeCount, "%lu privileges, expected %lu\n",
           Statistics.PrivilegeCount, Expected.PrivilegeCount);
        CloseHandle(Token);
    }
    Close();
    CloseHandle(Reduced);
    CloseHandle(Process);
}

static void
TestNullSession(void)
{
    static SID AnonymousSid = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_ANONYMOUS_LOGON_RID } };
    BYTE Buffer[256];
    HANDLE Token;
    DWORD Length;
    SECURITY_STATUS Status;

    BOOL Done = Exchange(L"NTLM", ISC_REQ_NULL_SESSION, 0, NULL, ChangeNothing);

    ok(Done, "Failed: %08lx %08lx %08lx %08lx\n", X.Status[0], X.Status[1], X.Status[2], X.Status[3]);
    ok(X.Attributes[2] == 0x00040000, "Attributes %08lx\n", X.Attributes[2]);
    ok(X.Attributes[3] == 0x00100000, "Attributes %08lx\n", X.Attributes[3]);
    Status = QuerySecurityContextToken(&X.Server, &Token);
    ok(Status == SEC_E_OK, "Status %08lx\n", Status);
    if (Status == SEC_E_OK)
    {
        ok(GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length), "TokenUser failed\n");
        ok(EqualSid(((TOKEN_USER *)Buffer)->User.Sid, &AnonymousSid), "Not the anonymous user\n");
        CloseHandle(Token);
    }
    Close();
}

static void
CheckIdentity(PCWSTR Package, PVOID Identity, BOOL Caller, BOOL Empty)
{
    BOOL Done = ExchangeAs(Package, Identity, SEALED, SEALED, NULL, ChangeNothing);
    HANDLE Token, Process;

    if (Caller)
    {
        ok(Done, "Failed: %08lx %08lx %08lx %08lx\n", X.Status[0], X.Status[1], X.Status[2], X.Status[3]);
        if (Done && QuerySecurityContextToken(&X.Server, &Token) == SEC_E_OK)
        {
            OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Process);
            ok(SameUser(Token, Process), "Not the user of the process\n");
            CloseHandle(Process);
            CloseHandle(Token);
        }
    }
    else
    {
        ok(!Done, "Succeeded\n");
        if (Empty)
            ok(X.Status[2] == SEC_E_LOGON_DENIED, "Client status %08lx\n", X.Status[2]);
        else
            ok(X.Status[3] == SEC_E_LOGON_DENIED, "Server status %08lx\n", X.Status[3]);
    }
    Close();
}

static void
TestIdentities(PCWSTR Package)
{
    static const PCWSTR Lists[] = { NULL, L"", L"!Kerberos", L"NTLM", L"!Kerberos,NTLM" };
    static USHORT Nothing[] = { 0 };
    ULONG i, Ansi;

    for (i = 0; i < 8; i++)
    {
        for (Ansi = 0; Ansi < 2; Ansi++)
        {
            SEC_WINNT_AUTH_IDENTITY_W Identity = { 0 };

            winetest_push_context("%ls: empty strings %lu, ansi %lu", Package, i, Ansi);
            Identity.Flags = Ansi ? SEC_WINNT_AUTH_IDENTITY_ANSI : SEC_WINNT_AUTH_IDENTITY_UNICODE;
            if (i & 1) Identity.User = Nothing;
            if (i & 2) Identity.Domain = Nothing;
            if (i & 4) Identity.Password = Nothing;
            CheckIdentity(Package, &Identity, !(i & 5), i == 7);
            winetest_pop_context();
        }
    }
    for (i = 0; i < 2 * ARRAYSIZE(Lists); i++)
    {
        SEC_WINNT_AUTH_IDENTITY_EXW Identity = { 0 };

        winetest_push_context("%ls: extended %lu", Package, i);
        Identity.Version = SEC_WINNT_AUTH_IDENTITY_VERSION;
        Identity.Length = sizeof(Identity);
        Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
        Identity.PackageList = (PVOID)Lists[i / 2];
        Identity.PackageListLength = Lists[i / 2] ? wcslen(Lists[i / 2]) : 0;
        if (i & 1)
            Identity.User = Identity.Domain = Identity.Password = Nothing;
        CheckIdentity(Package, &Identity, !(i & 1), i & 1);
        winetest_pop_context();
    }
    {
        SEC_WINNT_AUTH_IDENTITY_W Identity = { 0 };

        winetest_push_context("%ls", Package);
        Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
        Identity.Domain = (USHORT *)L"DOM";
        Identity.DomainLength = 3;
        CheckIdentity(Package, &Identity, TRUE, FALSE);
        Identity.Password = (USHORT *)L"pw";
        Identity.PasswordLength = 2;
        CheckIdentity(Package, &Identity, FALSE, FALSE);
        winetest_pop_context();
    }
}

START_TEST(CurrentUser)
{
    TestSuccess(L"NTLM", NULL);
    TestSuccess(L"Negotiate", NULL);
    TestIdentify();
    TestTargets();
    TestChanged();
    TestReplay();
    TestThreadToken();
    TestNullSession();
    TestIdentities(L"NTLM");
    TestIdentities(L"Negotiate");
}
