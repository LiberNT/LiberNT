/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for linking the tokens of two logon sessions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lm.h>
#include <tlhelp32.h>

#define TEST_USER L"LntLinkTest"
#define TEST_PASSWORD L"Lnt!Link#2026q"

static BOOLEAN
SetPrivilege(ULONG Privilege, BOOLEAN Enable)
{
    BOOLEAN Old;

    return NT_SUCCESS(RtlAdjustPrivilege(Privilege, Enable, TRUE, &Old));
}

/* Only few system processes hold the privilege that linking needs */
static BOOLEAN
BorrowSystemToken(VOID)
{
    PROCESSENTRY32W Entry = {sizeof(Entry)};
    HANDLE Snapshot, Process, Token, Copy;
    BOOLEAN Old, Found = FALSE;
    BOOL More;

    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Old);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_DUPLICATE, &Token))
        {
            if (DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
            {
                Found = SetThreadToken(NULL, Copy) && SetPrivilege(SE_CREATE_TOKEN_PRIVILEGE, TRUE) && SetPrivilege(SE_TCB_PRIVILEGE, TRUE);
                if (!Found)
                    SetThreadToken(NULL, NULL);
                CloseHandle(Copy);
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
    return Found;
}

static NTSTATUS
Link(HANDLE Token, HANDLE Partner)
{
    TOKEN_LINKED_TOKEN Linked = {Partner};

    return NtSetInformationToken(Token, TokenLinkedToken, &Linked, sizeof(Linked));
}

static ULONG
ElevationType(HANDLE Token)
{
    ULONG Type = 0xdead, Size;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenElevationType, &Type, sizeof(Type), &Size);

    ok(Status == STATUS_SUCCESS, "TokenElevationType returned 0x%lx\n", Status);
    return Type;
}

static TOKEN_STATISTICS
Statistics(HANDLE Token)
{
    TOKEN_STATISTICS Data = {{0}};
    ULONG Size;
    NTSTATUS Status = NtQueryInformationToken(Token, TokenStatistics, &Data, sizeof(Data), &Size);

    ok(Status == STATUS_SUCCESS, "TokenStatistics returned 0x%lx\n", Status);
    return Data;
}

static HANDLE
Copy(HANDLE Token, TOKEN_TYPE Type)
{
    HANDLE New = NULL;

    ok(DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, Type, &New), "DuplicateTokenEx failed %lu\n", GetLastError());
    return New;
}

static HANDLE
Narrow(HANDLE Token, ACCESS_MASK Access)
{
    HANDLE New = NULL;

    ok(DuplicateHandle(GetCurrentProcess(), Token, GetCurrentProcess(), &New, Access, FALSE, 0), "DuplicateHandle failed %lu\n", GetLastError());
    return New;
}

static VOID
TestPartner(HANDLE Token, HANDLE Partner, BOOLEAN Trusted)
{
    TOKEN_STATISTICS Expected = Statistics(Partner), Found, Again;
    OBJECT_BASIC_INFORMATION Basic;
    TOKEN_LINKED_TOKEN Linked = {NULL}, Second = {NULL};
    ULONG Size = 0;
    NTSTATUS Status;

    SetPrivilege(SE_TCB_PRIVILEGE, Trusted);
    Status = NtQueryInformationToken(Token, TokenLinkedToken, &Linked, sizeof(Linked), &Size);
    ok(Status == STATUS_SUCCESS, "[%u] TokenLinkedToken returned 0x%lx\n", Trusted, Status);
    ok(Size == sizeof(Linked), "[%u] length %lu\n", Trusted, Size);
    Status = NtQueryInformationToken(Token, TokenLinkedToken, &Second, sizeof(Second), &Size);
    ok(Status == STATUS_SUCCESS, "[%u] TokenLinkedToken again returned 0x%lx\n", Trusted, Status);
    SetPrivilege(SE_TCB_PRIVILEGE, TRUE);
    if (!Linked.LinkedToken || !Second.LinkedToken)
        return;

    Found = Statistics(Linked.LinkedToken);
    Again = Statistics(Second.LinkedToken);
    ok(RtlEqualLuid(&Found.AuthenticationId, &Expected.AuthenticationId), "[%u] another session answered\n", Trusted);
    ok(RtlEqualLuid(&Found.ModifiedId, &Expected.ModifiedId), "[%u] another modified id\n", Trusted);
    ok(!RtlEqualLuid(&Found.TokenId, &Expected.TokenId), "[%u] the partner itself answered\n", Trusted);
    ok(!RtlEqualLuid(&Found.TokenId, &Again.TokenId), "[%u] the same token answered twice\n", Trusted);
    ok(Found.TokenType == (Trusted ? TokenPrimary : TokenImpersonation), "[%u] type %u\n", Trusted, Found.TokenType);
    if (!Trusted)
        ok(Found.ImpersonationLevel == SecurityIdentification, "level %u\n", Found.ImpersonationLevel);
    ok(ElevationType(Linked.LinkedToken) == ElevationType(Partner), "[%u] elevation type %lu\n", Trusted, ElevationType(Linked.LinkedToken));

    Status = NtQueryObject(Linked.LinkedToken, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(Status == STATUS_SUCCESS, "NtQueryObject returned 0x%lx\n", Status);
    ok(Basic.GrantedAccess == TOKEN_ALL_ACCESS, "[%u] access 0x%lx\n", Trusted, Basic.GrantedAccess);
    ok(Basic.Attributes == 0, "[%u] attributes 0x%lx\n", Trusted, Basic.Attributes);

    CloseHandle(Linked.LinkedToken);
    CloseHandle(Second.LinkedToken);
}

static VOID
TestRefusals(HANDLE First, HANDLE Second)
{
    HANDLE Impersonation = Copy(First, TokenImpersonation), OtherImpersonation = Copy(Second, TokenImpersonation);
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL), Thread = NULL, System, Weak;
    TOKEN_LINKED_TOKEN Linked;
    ULONG Size;
    NTSTATUS Status;

    Status = NtQueryInformationToken(First, TokenLinkedToken, &Linked, sizeof(Linked), &Size);
    ok(Status == STATUS_NO_SUCH_LOGON_SESSION, "an unlinked token returned 0x%lx\n", Status);
    ok(ElevationType(First) == TokenElevationTypeDefault, "elevation type %lu\n", ElevationType(First));

    SetPrivilege(SE_CREATE_TOKEN_PRIVILEGE, FALSE);
    Status = Link(First, Second);
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "without the privilege: 0x%lx\n", Status);
    Status = Link(First, NULL);
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "without the privilege or a partner: 0x%lx\n", Status);
    SetPrivilege(SE_CREATE_TOKEN_PRIVILEGE, TRUE);

    Weak = Narrow(First, TOKEN_QUERY);
    Status = Link(Weak, Second);
    ok(Status == STATUS_ACCESS_DENIED, "a token open for query: 0x%lx\n", Status);
    Status = Link(Second, Weak);
    ok(Status == STATUS_ACCESS_DENIED, "a partner open for query: 0x%lx\n", Status);
    CloseHandle(Weak);
    Weak = Narrow(First, TOKEN_ADJUST_DEFAULT);
    Status = Link(Weak, Second);
    ok(Status == STATUS_ACCESS_DENIED, "a token open for change: 0x%lx\n", Status);
    Status = Link(Second, Weak);
    ok(Status == STATUS_ACCESS_DENIED, "a partner open for change: 0x%lx\n", Status);
    CloseHandle(Weak);

    Status = Link(First, NULL);
    ok(Status == STATUS_INVALID_HANDLE, "no partner: 0x%lx\n", Status);
    Status = Link(First, Event);
    ok(Status == STATUS_OBJECT_TYPE_MISMATCH, "an event as partner: 0x%lx\n", Status);
    Status = Link(Impersonation, Second);
    ok(Status == STATUS_INVALID_PARAMETER, "an impersonation token: 0x%lx\n", Status);
    Status = Link(First, OtherImpersonation);
    ok(Status == STATUS_INVALID_PARAMETER, "an impersonation token as partner: 0x%lx\n", Status);

    ok(OpenThreadToken(GetCurrentThread(), TOKEN_ALL_ACCESS, TRUE, &Thread), "OpenThreadToken failed %lu\n", GetLastError());
    System = Copy(Thread, TokenPrimary);
    Status = Link(System, Second);
    ok(Status == STATUS_INVALID_PARAMETER, "the system session: 0x%lx\n", Status);
    Status = Link(System, NULL);
    ok(Status == STATUS_INVALID_PARAMETER, "the system session without a partner: 0x%lx\n", Status);
    Status = Link(First, System);
    ok(Status == STATUS_INVALID_PARAMETER, "the system session as partner: 0x%lx\n", Status);

    ok(ElevationType(First) == TokenElevationTypeDefault, "elevation type %lu after refusals\n", ElevationType(First));
    ok(ElevationType(Second) == TokenElevationTypeDefault, "elevation type %lu after refusals\n", ElevationType(Second));

    CloseHandle(System);
    CloseHandle(Thread);
    CloseHandle(Event);
    CloseHandle(OtherImpersonation);
    CloseHandle(Impersonation);
}

static VOID
TestLink(HANDLE Full, HANDLE Limited, HANDLE Third)
{
    HANDLE Early = Copy(Full, TokenPrimary), Late, Filtered = NULL;
    TOKEN_STATISTICS Before = Statistics(Full), PartnerBefore = Statistics(Limited), After;
    TOKEN_LINKED_TOKEN Linked = {NULL};
    ULONG Value, Size;
    NTSTATUS Status;

    Status = Link(Full, Limited);
    ok(Status == STATUS_SUCCESS, "linking returned 0x%lx\n", Status);
    if (Status != STATUS_SUCCESS)
        goto Done;

    After = Statistics(Full);
    ok(RtlEqualLuid(&Before.ModifiedId, &After.ModifiedId), "linking modified the token\n");
    After = Statistics(Limited);
    ok(RtlEqualLuid(&PartnerBefore.ModifiedId, &After.ModifiedId), "linking modified the partner\n");

    ok(ElevationType(Full) == TokenElevationTypeFull, "first token: %lu\n", ElevationType(Full));
    ok(ElevationType(Limited) == TokenElevationTypeLimited, "second token: %lu\n", ElevationType(Limited));
    ok(ElevationType(Early) == TokenElevationTypeFull, "a copy made before: %lu\n", ElevationType(Early));
    Late = Copy(Limited, TokenImpersonation);
    ok(ElevationType(Late) == TokenElevationTypeLimited, "a copy made after: %lu\n", ElevationType(Late));
    CloseHandle(Late);
    ok(CreateRestrictedToken(Full, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Filtered), "CreateRestrictedToken failed %lu\n", GetLastError());
    ok(ElevationType(Filtered) == TokenElevationTypeFull, "a filtered token: %lu\n", ElevationType(Filtered));
    TestPartner(Filtered, Limited, TRUE);
    CloseHandle(Filtered);

    TestPartner(Full, Limited, TRUE);
    TestPartner(Full, Limited, FALSE);
    TestPartner(Limited, Full, TRUE);
    TestPartner(Limited, Full, FALSE);

    Status = Link(Full, Limited);
    ok(Status == STATUS_INVALID_PARAMETER, "linking again returned 0x%lx\n", Status);
    Status = Link(Limited, Full);
    ok(Status == STATUS_INVALID_PARAMETER, "linking the other way returned 0x%lx\n", Status);
    Status = Link(Third, Full);
    ok(Status == STATUS_INVALID_PARAMETER, "a linked partner returned 0x%lx\n", Status);
    Status = Link(Early, Third);
    ok(Status == STATUS_INVALID_PARAMETER, "a copy of a linked token returned 0x%lx\n", Status);
    ok(ElevationType(Third) == TokenElevationTypeDefault, "third token: %lu\n", ElevationType(Third));

    Value = 1;
    Status = NtSetInformationToken(Limited, TokenPrivateNameSpace, &Value, sizeof(Value));
    ok(Status == STATUS_SUCCESS, "TokenPrivateNameSpace returned 0x%lx\n", Status);
    Status = NtQueryInformationToken(Full, TokenLinkedToken, &Linked, sizeof(Linked), &Size);
    ok(Status == STATUS_SUCCESS, "TokenLinkedToken returned 0x%lx\n", Status);
    if (Linked.LinkedToken)
    {
        Status = NtQueryInformationToken(Linked.LinkedToken, TokenPrivateNameSpace, &Value, sizeof(Value), &Size);
        ok(Status == STATUS_SUCCESS, "TokenPrivateNameSpace returned 0x%lx\n", Status);
        ok(Value == 0, "a change made after linking is seen\n");
        After = Statistics(Linked.LinkedToken);
        ok(RtlEqualLuid(&PartnerBefore.ModifiedId, &After.ModifiedId), "the partner's later modified id is seen\n");
        CloseHandle(Linked.LinkedToken);
    }

Done:
    CloseHandle(Early);
}

START_TEST(LinkedToken)
{
    USER_INFO_1 UserInfo = {0};
    HANDLE Tokens[3] = {NULL};
    NET_API_STATUS NetStatus;
    ULONG Index;

    NetUserDel(NULL, TEST_USER);
    UserInfo.usri1_name = TEST_USER;
    UserInfo.usri1_password = TEST_PASSWORD;
    UserInfo.usri1_priv = USER_PRIV_USER;
    UserInfo.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    NetStatus = NetUserAdd(NULL, 1, (LPBYTE)&UserInfo, NULL);
    if (NetStatus == ERROR_ACCESS_DENIED)
    {
        skip("Creating a user needs administrator rights\n");
        return;
    }
    ok(NetStatus == NERR_Success, "NetUserAdd failed %lu\n", NetStatus);
    if (NetStatus != NERR_Success)
        return;

    for (Index = 0; Index < ARRAYSIZE(Tokens); Index++)
        ok(LogonUserW(TEST_USER, L".", TEST_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &Tokens[Index]), "LogonUserW failed %lu\n", GetLastError());

    if (Tokens[0] && Tokens[1] && Tokens[2])
    {
        if (BorrowSystemToken())
        {
            TestRefusals(Tokens[0], Tokens[1]);
            TestLink(Tokens[0], Tokens[1], Tokens[2]);
            SetThreadToken(NULL, NULL);
        }
        else
        {
            skip("No system process lends its token\n");
        }
    }

    for (Index = 0; Index < ARRAYSIZE(Tokens); Index++)
        if (Tokens[Index]) CloseHandle(Tokens[Index]);
    NetUserDel(NULL, TEST_USER);
}
