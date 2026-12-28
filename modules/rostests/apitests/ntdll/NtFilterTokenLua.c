/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which tokens are elevated and what LUA_TOKEN takes from them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include <tlhelp32.h>

#define DEFAULT_GROUP (SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED)
#define PLAIN_USER L"S-1-5-21-1-2-3-1002"
#define FIRST_PRIVILEGE SE_CREATE_TOKEN_PRIVILEGE
#define LAST_PRIVILEGE SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE

typedef struct _TEST_SID
{
    SID Sid;
    ULONG Rest[SID_MAX_SUB_AUTHORITIES - 1];
} TEST_SID;

typedef struct _TEST_TOKEN
{
    ULONG Elevated;
    ULONG Restricted;
    ULONG GroupAttributes;
    ULONGLONG Privileges;
} TEST_TOKEN;

static const struct
{
    PCWSTR Name;
    BOOLEAN Powerful;
} Groups[] =
{
    {L"S-1-5-32-544", TRUE},
    {L"S-1-5-32-545", FALSE},
    {L"S-1-5-32-546", FALSE},
    {L"S-1-5-32-547", TRUE},
    {L"S-1-5-32-548", TRUE},
    {L"S-1-5-32-549", TRUE},
    {L"S-1-5-32-550", TRUE},
    {L"S-1-5-32-551", TRUE},
    {L"S-1-5-32-552", FALSE},
    {L"S-1-5-32-553", TRUE},
    {L"S-1-5-32-554", TRUE},
    {L"S-1-5-32-555", FALSE},
    {L"S-1-5-32-556", TRUE},
    {L"S-1-5-32-557", FALSE},
    {L"S-1-5-32-558", FALSE},
    {L"S-1-5-32-559", FALSE},
    {L"S-1-5-32-562", FALSE},
    {L"S-1-5-32-568", FALSE},
    {L"S-1-5-32-569", TRUE},
    {L"S-1-5-32-573", FALSE},
    {L"S-1-5-32-578", FALSE},
    {L"S-1-5-32-580", FALSE},
    {L"S-1-5-21-1-2-3-498", TRUE},
    {L"S-1-5-21-1-2-3-500", FALSE},
    {L"S-1-5-21-1-2-3-512", TRUE},
    {L"S-1-5-21-1-2-3-513", FALSE},
    {L"S-1-5-21-1-2-3-514", FALSE},
    {L"S-1-5-21-1-2-3-515", FALSE},
    {L"S-1-5-21-1-2-3-516", TRUE},
    {L"S-1-5-21-1-2-3-517", TRUE},
    {L"S-1-5-21-1-2-3-518", TRUE},
    {L"S-1-5-21-1-2-3-519", TRUE},
    {L"S-1-5-21-1-2-3-520", TRUE},
    {L"S-1-5-21-1-2-3-521", TRUE},
    {L"S-1-5-21-1-2-3-522", FALSE},
    {L"S-1-5-21-1-2-3-525", FALSE},
    {L"S-1-5-21-1-2-3-526", FALSE},
    {L"S-1-5-21-1-2-3-527", FALSE},
    {L"S-1-5-21-1-2-3-553", TRUE},
    {L"S-1-5-21-1-2-3-571", FALSE},
    {L"S-1-5-21-1-2-3-572", FALSE},
    {L"S-1-5-21-1-2-3-1001", FALSE},
    {L"S-1-5-21-1-2-3-114", TRUE},
    {L"S-1-5-21-1-2-3-544", TRUE},
    {L"S-1-5-21-512-1-2-3", FALSE},
    {L"S-1-5-21-1-2-512", TRUE},
    {L"S-1-5-21-1-2-3-4-512", TRUE},
    {L"S-1-5-21-1-512", TRUE},
    {L"S-1-5-21-512", TRUE},
    {L"S-1-5-22-1-2-3-512", TRUE},
    {L"S-1-5-22-512", TRUE},
    {L"S-1-5-5-0-512", TRUE},
    {L"S-1-5-80-1-2-3-4-512", FALSE},
    {L"S-1-5-80-1-544", FALSE},
    {L"S-1-5-80-512", FALSE},
    {L"S-1-5-80", FALSE},
    {L"S-1-1-80-1-2-3-4-512", FALSE},
    {L"S-1-5-512", TRUE},
    {L"S-1-5-544", TRUE},
    {L"S-1-5-32-512", TRUE},
    {L"S-1-5-32-519", TRUE},
    {L"S-1-5-32-114", TRUE},
    {L"S-1-5-32-1-544", TRUE},
    {L"S-1-5-32-1-512", TRUE},
    {L"S-1-5-33-544", TRUE},
    {L"S-1-5-33-114", TRUE},
    {L"S-1-1-512", TRUE},
    {L"S-1-1-21-1-2-3-512", TRUE},
    {L"S-1-2-32-544", TRUE},
    {L"S-1-12-1-2-3-4-512", TRUE},
    {L"S-1-5-4", FALSE},
    {L"S-1-5-6", FALSE},
    {L"S-1-5-18", FALSE},
    {L"S-1-5-113", FALSE},
    {L"S-1-5-114", TRUE},
};

static const ULONGLONG DangerousPrivileges =
    1ULL << SE_CREATE_TOKEN_PRIVILEGE | 1ULL << SE_TCB_PRIVILEGE | 1ULL << SE_TAKE_OWNERSHIP_PRIVILEGE |
    1ULL << SE_LOAD_DRIVER_PRIVILEGE | 1ULL << SE_BACKUP_PRIVILEGE | 1ULL << SE_RESTORE_PRIVILEGE |
    1ULL << SE_DEBUG_PRIVILEGE | 1ULL << SE_IMPERSONATE_PRIVILEGE | 1ULL << SE_RELABEL_PRIVILEGE |
    1ULL << SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE;

static const ULONGLONG HarmlessPrivileges =
    1ULL << SE_SHUTDOWN_PRIVILEGE | 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE | 1ULL << SE_UNDOCK_PRIVILEGE |
    1ULL << SE_INC_WORKING_SET_PRIVILEGE | 1ULL << SE_TIME_ZONE_PRIVILEGE;

static BOOLEAN
MakeSid(PCWSTR Name, TEST_SID *Sid)
{
    PSID Allocated;
    BOOL Success;

    Success = ConvertStringSidToSidW(Name, &Allocated);
    ok(Success, "%ls is no SID\n", Name);
    if (!Success)
        return FALSE;
    CopySid(sizeof(*Sid), Sid, Allocated);
    LocalFree(Allocated);
    return TRUE;
}

/* NtCreateToken needs a privilege that only few system processes hold */
static BOOLEAN
MayCreateTokens(VOID)
{
    BOOLEAN Old;

    return NT_SUCCESS(RtlAdjustPrivilege(SE_CREATE_TOKEN_PRIVILEGE, TRUE, TRUE, &Old));
}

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
        Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_DUPLICATE, &Token))
        {
            if (DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &Copy))
            {
                Found = SetThreadToken(NULL, Copy) && MayCreateTokens();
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

static HANDLE
CreateTestToken(PCWSTR UserName, PSID Group, ULONG GroupAttributes, ULONGLONG Privileges, ULONG PrivilegeAttributes)
{
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(NULL, 0);
    DECLSPEC_ALIGN(16) UCHAR GroupSpace[FIELD_OFFSET(TOKEN_GROUPS, Groups[2])] = {0};
    DECLSPEC_ALIGN(16) UCHAR PrivilegeSpace[FIELD_OFFSET(TOKEN_PRIVILEGES, Privileges[LAST_PRIVILEGE + 1])] = {0};
    PTOKEN_GROUPS Members = (PTOKEN_GROUPS)GroupSpace;
    PTOKEN_PRIVILEGES Held = (PTOKEN_PRIVILEGES)PrivilegeSpace;
    PSID_AND_ATTRIBUTES Member = Members->Groups;
    PLUID_AND_ATTRIBUTES Privilege = Held->Privileges;
    LUID Session = SYSTEM_LUID;
    LARGE_INTEGER Never = {{MAXULONG, MAXLONG}};
    TOKEN_SOURCE Source = {"LntTest"};
    TOKEN_PRIMARY_GROUP Primary;
    TEST_SID User, Everyone;
    TOKEN_USER Owner = {{0}};
    HANDLE Token = NULL;
    NTSTATUS Status;
    ULONG I;

    if (!MakeSid(UserName, &User) || !MakeSid(L"S-1-1-0", &Everyone))
        return NULL;
    Attributes.SecurityQualityOfService = &Quality;
    Owner.User.Sid = &User;
    Primary.PrimaryGroup = &Everyone;
    Member->Sid = &Everyone;
    Member->Attributes = DEFAULT_GROUP;
    Members->GroupCount = 1;
    if (Group)
    {
        ++Member;
        Member->Sid = Group;
        Member->Attributes = GroupAttributes;
        ++Members->GroupCount;
    }
    for (I = FIRST_PRIVILEGE; I <= LAST_PRIVILEGE; ++I)
    {
        if (!(Privileges >> I & 1))
            continue;
        Privilege->Luid.LowPart = I;
        Privilege->Attributes = PrivilegeAttributes;
        ++Privilege;
        ++Held->PrivilegeCount;
    }
    Status = NtCreateToken(&Token, TOKEN_ALL_ACCESS, &Attributes, TokenPrimary, &Session, &Never, &Owner, Members, Held, NULL, &Primary, NULL, &Source);
    ok(Status == STATUS_SUCCESS, "NtCreateToken returned 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? Token : NULL;
}

static BOOLEAN
ReadToken(HANDLE Token, PSID Group, TEST_TOKEN *State)
{
    union { TOKEN_GROUPS Groups; TOKEN_PRIVILEGES Privileges; UCHAR Space[2048]; } Buffer;
    TOKEN_ELEVATION Elevation = {0xdead};
    NTSTATUS Status;
    ULONG Size, I;

    RtlZeroMemory(State, sizeof(*State));
    Status = NtQueryInformationToken(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size);
    ok(Status == STATUS_SUCCESS, "TokenElevation returned 0x%lx\n", Status);
    State->Elevated = Elevation.TokenIsElevated;
    Status = NtQueryInformationToken(Token, TokenHasRestrictions, &State->Restricted, sizeof(State->Restricted), &Size);
    ok(Status == STATUS_SUCCESS, "TokenHasRestrictions returned 0x%lx\n", Status);
    Status = NtQueryInformationToken(Token, TokenGroups, &Buffer, sizeof(Buffer), &Size);
    ok(Status == STATUS_SUCCESS, "TokenGroups returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    for (I = 0; Group && I < Buffer.Groups.GroupCount; ++I)
        if (RtlEqualSid(Buffer.Groups.Groups[I].Sid, Group))
            State->GroupAttributes = Buffer.Groups.Groups[I].Attributes;
    Status = NtQueryInformationToken(Token, TokenPrivileges, &Buffer, sizeof(Buffer), &Size);
    ok(Status == STATUS_SUCCESS, "TokenPrivileges returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    for (I = 0; I < Buffer.Privileges.PrivilegeCount; ++I)
        State->Privileges |= 1ULL << Buffer.Privileges.Privileges[I].Luid.LowPart;
    return TRUE;
}

static BOOLEAN
FilterToken(HANDLE Token, ULONG Flags, PSID Group, TEST_TOKEN *State)
{
    HANDLE Filtered;
    NTSTATUS Status;
    BOOLEAN Success;

    Status = NtFilterToken(Token, Flags, NULL, NULL, NULL, &Filtered);
    ok(Status == STATUS_SUCCESS, "NtFilterToken returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Success = ReadToken(Filtered, Group, State);
    NtClose(Filtered);
    return Success;
}

static VOID
TestGroups(VOID)
{
    TEST_TOKEN State;
    TEST_SID Sid;
    HANDLE Token;
    ULONG I;

    for (I = 0; I < ARRAYSIZE(Groups); ++I)
    {
        if (!MakeSid(Groups[I].Name, &Sid))
            continue;
        Token = CreateTestToken(PLAIN_USER, &Sid, DEFAULT_GROUP, 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE, SE_PRIVILEGE_ENABLED);
        if (!Token)
            continue;
        if (ReadToken(Token, &Sid, &State))
        {
            ok(State.Elevated == Groups[I].Powerful, "%ls: elevated %lu\n", Groups[I].Name, State.Elevated);
            ok(State.Restricted == 0, "%ls: restricted %lu\n", Groups[I].Name, State.Restricted);
        }
        if (FilterToken(Token, LUA_TOKEN, &Sid, &State))
        {
            ok(State.Elevated == 0, "%ls: elevated %lu after the filter\n", Groups[I].Name, State.Elevated);
            ok(State.Restricted == Groups[I].Powerful, "%ls: restricted %lu after the filter\n", Groups[I].Name, State.Restricted);
            ok(State.GroupAttributes == (Groups[I].Powerful ? SE_GROUP_USE_FOR_DENY_ONLY : DEFAULT_GROUP), "%ls: attributes 0x%lx after the filter\n", Groups[I].Name, State.GroupAttributes);
            ok(State.Privileges == 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE, "%ls: privileges 0x%I64x after the filter\n", Groups[I].Name, State.Privileges);
        }
        NtClose(Token);
    }
}

static ULONG
ElevatedBy(UCHAR Authority, UCHAR Count, ULONG First, ULONG Last)
{
    SID_IDENTIFIER_AUTHORITY Identifier = {{0, 0, 0, 0, 0, Authority}};
    TEST_TOKEN State;
    TEST_SID Sid;
    HANDLE Token;
    ULONG I;

    RtlInitializeSid(&Sid, &Identifier, Count);
    for (I = 0; I < Count; ++I)
        *RtlSubAuthoritySid(&Sid, I) = I;
    *RtlSubAuthoritySid(&Sid, 0) = First;
    *RtlSubAuthoritySid(&Sid, Count - 1) = Last;
    Token = CreateTestToken(PLAIN_USER, &Sid, DEFAULT_GROUP, 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE, SE_PRIVILEGE_ENABLED);
    if (!Token)
        return MAXULONG;
    if (!ReadToken(Token, &Sid, &State))
        State.Elevated = MAXULONG;
    NtClose(Token);
    return State.Elevated;
}

static VOID
TestSidParts(VOID)
{
    static const ULONG Powerful[] = {114, 498, 512, 516, 517, 518, 519, 520, 521, 544, 547, 548, 549, 550, 551, 553, 554, 556, 569};
    ULONG I, Next = 0, Elevated;
    BOOLEAN Expected;

    for (I = 0; I < 1100; ++I)
    {
        Expected = Next < ARRAYSIZE(Powerful) && Powerful[Next] == I;
        Next += Expected;
        Elevated = ElevatedBy(5, 5, SECURITY_NT_NON_UNIQUE, I);
        ok(Elevated == Expected, "last part %lu: elevated %lu\n", I, Elevated);
    }
    for (I = 0; I < 256; ++I)
    {
        Elevated = ElevatedBy(5, 6, I, DOMAIN_GROUP_RID_ADMINS);
        ok(Elevated == (I < SECURITY_MIN_BASE_RID || I > SECURITY_MAX_BASE_RID), "first part %lu: elevated %lu\n", I, Elevated);
    }
    for (I = 0; I < 32; ++I)
    {
        Elevated = ElevatedBy(I, 5, SECURITY_NT_NON_UNIQUE, DOMAIN_GROUP_RID_ADMINS);
        ok(Elevated == 1, "authority %lu: elevated %lu\n", I, Elevated);
    }
}

static VOID
TestUser(VOID)
{
    static const struct
    {
        PCWSTR Name;
        BOOLEAN Powerful;
    } Users[] = {{L"S-1-5-21-1-2-3-500", FALSE}, {L"S-1-5-21-1-2-3-512", TRUE}, {L"S-1-5-32-544", TRUE}, {L"S-1-5-18", FALSE}};
    struct { TOKEN_USER User; UCHAR Space[SECURITY_MAX_SID_SIZE]; } Buffer;
    HANDLE Token, Filtered;
    TEST_TOKEN State;
    NTSTATUS Status;
    ULONG Size, I;

    for (I = 0; I < ARRAYSIZE(Users); ++I)
    {
        Token = CreateTestToken(Users[I].Name, NULL, 0, 1ULL << SE_AUDIT_PRIVILEGE, SE_PRIVILEGE_ENABLED);
        if (!Token)
            continue;
        if (ReadToken(Token, NULL, &State))
            ok(State.Elevated == Users[I].Powerful, "user %ls: elevated %lu\n", Users[I].Name, State.Elevated);
        if (FilterToken(Token, LUA_TOKEN, NULL, &State))
        {
            ok(State.Elevated == 0, "user %ls: elevated %lu after the filter\n", Users[I].Name, State.Elevated);
            ok(State.Restricted == Users[I].Powerful, "user %ls: restricted %lu after the filter\n", Users[I].Name, State.Restricted);
            ok(State.Privileges == (Users[I].Powerful ? 0 : 1ULL << SE_AUDIT_PRIVILEGE), "user %ls: privileges 0x%I64x after the filter\n", Users[I].Name, State.Privileges);
        }
        Status = NtFilterToken(Token, LUA_TOKEN, NULL, NULL, NULL, &Filtered);
        ok(Status == STATUS_SUCCESS, "user %ls: NtFilterToken returned 0x%lx\n", Users[I].Name, Status);
        if (NT_SUCCESS(Status))
        {
            Status = NtQueryInformationToken(Filtered, TokenUser, &Buffer, sizeof(Buffer), &Size);
            ok(Status == STATUS_SUCCESS, "user %ls: TokenUser returned 0x%lx\n", Users[I].Name, Status);
            if (NT_SUCCESS(Status))
                ok(Buffer.User.User.Attributes == (Users[I].Powerful ? SE_GROUP_USE_FOR_DENY_ONLY : 0), "user %ls: attributes 0x%lx after the filter\n", Users[I].Name, Buffer.User.User.Attributes);
            NtClose(Filtered);
        }
        NtClose(Token);
    }
}

static VOID
TestPrivileges(VOID)
{
    static const ULONG Attributes[] = {0, SE_PRIVILEGE_ENABLED | SE_PRIVILEGE_ENABLED_BY_DEFAULT};
    ULONGLONG Bit, Expected;
    TEST_TOKEN State;
    TEST_SID Admins;
    HANDLE Token;
    ULONG I, J;

    if (!MakeSid(L"S-1-5-32-544", &Admins))
        return;
    for (I = FIRST_PRIVILEGE; I <= LAST_PRIVILEGE; ++I)
    {
        Bit = 1ULL << I;
        for (J = 0; J < ARRAYSIZE(Attributes); ++J)
        {
            Token = CreateTestToken(PLAIN_USER, NULL, 0, Bit, Attributes[J]);
            if (!Token)
                continue;
            if (ReadToken(Token, NULL, &State))
                ok(State.Elevated == !!(DangerousPrivileges & Bit), "privilege %lu/%lu: elevated %lu\n", I, J, State.Elevated);
            if (FilterToken(Token, LUA_TOKEN, NULL, &State))
            {
                Expected = Bit & ~DangerousPrivileges;
                ok(State.Privileges == Expected, "privilege %lu/%lu: 0x%I64x after the filter\n", I, J, State.Privileges);
                ok(State.Elevated == 0, "privilege %lu/%lu: elevated after the filter\n", I, J);
                ok(State.Restricted == !Expected, "privilege %lu/%lu: restricted %lu after the filter\n", I, J, State.Restricted);
            }
            NtClose(Token);
        }
        Token = CreateTestToken(PLAIN_USER, &Admins, DEFAULT_GROUP, Bit, 0);
        if (!Token)
            continue;
        if (FilterToken(Token, LUA_TOKEN, &Admins, &State))
            ok(State.Privileges == (Bit & HarmlessPrivileges), "privilege %lu: 0x%I64x left to an administrator\n", I, State.Privileges);
        NtClose(Token);
    }
}

static VOID
TestGroupStates(VOID)
{
    static const struct
    {
        ULONG Attributes;
        ULONG Filtered;
        BOOLEAN Elevated;
        BOOLEAN Strict;
        BOOLEAN Restricted;
    } Cases[] =
    {
        {DEFAULT_GROUP, SE_GROUP_USE_FOR_DENY_ONLY, TRUE, TRUE, FALSE},
        {DEFAULT_GROUP | SE_GROUP_OWNER, SE_GROUP_USE_FOR_DENY_ONLY, TRUE, TRUE, FALSE},
        {SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED, SE_GROUP_USE_FOR_DENY_ONLY, TRUE, TRUE, FALSE},
        {SE_GROUP_ENABLED, SE_GROUP_USE_FOR_DENY_ONLY, TRUE, TRUE, FALSE},
        {0, SE_GROUP_USE_FOR_DENY_ONLY, TRUE, TRUE, FALSE},
        {SE_GROUP_USE_FOR_DENY_ONLY, SE_GROUP_USE_FOR_DENY_ONLY, FALSE, FALSE, TRUE},
    };
    ULONGLONG Privileges = 1ULL << SE_AUDIT_PRIVILEGE | 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE;
    TEST_TOKEN State;
    TEST_SID Admins;
    HANDLE Token;
    ULONG I;

    if (!MakeSid(L"S-1-5-32-544", &Admins))
        return;
    for (I = 0; I < ARRAYSIZE(Cases); ++I)
    {
        Token = CreateTestToken(PLAIN_USER, &Admins, Cases[I].Attributes, Privileges, SE_PRIVILEGE_ENABLED);
        if (!Token)
            continue;
        if (ReadToken(Token, &Admins, &State))
            ok(State.Elevated == Cases[I].Elevated, "%lu: elevated %lu\n", I, State.Elevated);
        if (FilterToken(Token, LUA_TOKEN, &Admins, &State))
        {
            ok(State.GroupAttributes == Cases[I].Filtered, "%lu: attributes 0x%lx after the filter\n", I, State.GroupAttributes);
            ok(State.Privileges == (Cases[I].Strict ? Privileges & HarmlessPrivileges : Privileges), "%lu: privileges 0x%I64x after the filter\n", I, State.Privileges);
            ok(State.Restricted == (Cases[I].Strict || Cases[I].Restricted), "%lu: restricted %lu after the filter\n", I, State.Restricted);
        }
        if (FilterToken(Token, 0, &Admins, &State))
        {
            ok(State.GroupAttributes == Cases[I].Attributes, "%lu: attributes 0x%lx without a flag\n", I, State.GroupAttributes);
            ok(State.Privileges == Privileges, "%lu: privileges 0x%I64x without a flag\n", I, State.Privileges);
            ok(State.Restricted == Cases[I].Restricted, "%lu: restricted %lu without a flag\n", I, State.Restricted);
        }
        if (FilterToken(Token, LUA_TOKEN | DISABLE_MAX_PRIVILEGE, &Admins, &State))
            ok(State.Privileges == 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE, "%lu: privileges 0x%I64x with both flags\n", I, State.Privileges);
        NtClose(Token);
    }
}

static VOID
TestRestrictions(VOID)
{
    static const struct
    {
        ULONG Attributes;
        PCWSTR Disabled;
        ULONG Deleted;
        PCWSTR Restricting;
        BOOLEAN Restricted;
    } Cases[] =
    {
        {DEFAULT_GROUP, NULL, 0, NULL, FALSE},
        {DEFAULT_GROUP, L"S-1-5-32-545", 0, NULL, TRUE},
        {DEFAULT_GROUP, PLAIN_USER, 0, NULL, TRUE},
        {DEFAULT_GROUP, L"S-1-5-4", 0, NULL, FALSE},
        {DEFAULT_GROUP, NULL, SE_AUDIT_PRIVILEGE, NULL, TRUE},
        {DEFAULT_GROUP, NULL, SE_DEBUG_PRIVILEGE, NULL, FALSE},
        {DEFAULT_GROUP, NULL, 0, L"S-1-1-0", TRUE},
        {0, NULL, 0, NULL, FALSE},
        {SE_GROUP_USE_FOR_DENY_ONLY, NULL, 0, NULL, TRUE},
        {SE_GROUP_USE_FOR_DENY_ONLY, L"S-1-5-32-545", 0, NULL, TRUE},
        {SE_GROUP_USE_FOR_DENY_ONLY, L"S-1-5-4", 0, NULL, TRUE},
    };
    ULONGLONG Privileges = 1ULL << SE_AUDIT_PRIVILEGE | 1ULL << SE_CHANGE_NOTIFY_PRIVILEGE;
    TOKEN_GROUPS Disabled = {1}, Restricting = {1};
    TOKEN_PRIVILEGES Deleted = {1};
    TEST_SID Users, Named, Limit;
    HANDLE Token, Filtered;
    TEST_TOKEN State;
    NTSTATUS Status;
    ULONG I;

    if (!MakeSid(L"S-1-5-32-545", &Users))
        return;
    for (I = 0; I < ARRAYSIZE(Cases); ++I)
    {
        if (Cases[I].Disabled && !MakeSid(Cases[I].Disabled, &Named))
            continue;
        if (Cases[I].Restricting && !MakeSid(Cases[I].Restricting, &Limit))
            continue;
        Disabled.Groups[0].Sid = &Named;
        Restricting.Groups[0].Sid = &Limit;
        Deleted.Privileges[0].Luid.LowPart = Cases[I].Deleted;
        Token = CreateTestToken(PLAIN_USER, &Users, Cases[I].Attributes, Privileges, SE_PRIVILEGE_ENABLED);
        if (!Token)
            continue;
        if (ReadToken(Token, &Users, &State))
            ok(State.Restricted == !!(Cases[I].Attributes & SE_GROUP_USE_FOR_DENY_ONLY), "%lu: restricted %lu when created\n", I, State.Restricted);
        Status = NtFilterToken(Token, 0, Cases[I].Disabled ? &Disabled : NULL, Cases[I].Deleted ? &Deleted : NULL, Cases[I].Restricting ? &Restricting : NULL, &Filtered);
        ok(Status == STATUS_SUCCESS, "%lu: NtFilterToken returned 0x%lx\n", I, Status);
        NtClose(Token);
        if (!NT_SUCCESS(Status))
            continue;
        if (ReadToken(Filtered, &Users, &State))
            ok(State.Restricted == Cases[I].Restricted, "%lu: restricted %lu\n", I, State.Restricted);
        if (Cases[I].Restricting)
        {
            Status = NtFilterToken(Filtered, 0, NULL, NULL, NULL, &Token);
            ok(Status == STATUS_INVALID_PARAMETER, "%lu: a second call returned 0x%lx\n", I, Status);
            if (NT_SUCCESS(Status))
                NtClose(Token);
        }
        else if (FilterToken(Filtered, 0, &Users, &State))
        {
            ok(State.Restricted == Cases[I].Restricted, "%lu: restricted %lu after a second call\n", I, State.Restricted);
        }
        NtClose(Filtered);
    }
}

START_TEST(NtFilterTokenLua)
{
    if (!MayCreateTokens() && !BorrowSystemToken())
    {
        skip("no process holds the privilege to create tokens\n");
        return;
    }
    TestGroups();
    TestSidParts();
    TestUser();
    TestPrivileges();
    TestGroupStates();
    TestRestrictions();
    SetThreadToken(NULL, NULL);
}
