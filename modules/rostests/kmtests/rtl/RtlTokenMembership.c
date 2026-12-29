/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whom RtlCheckTokenMembership and RtlCheckTokenMembershipEx count as a member
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

/* For which flags a token is a member: one bit for every value from 0 to 3 */
#define NEVER 0x0
#define ALWAYS 0xF
#define WITH_ANY_FLAG 0xE
#define WITH_LPAC_FLAG 0xC

NTSTATUS NTAPI RtlCheckTokenMembership(_In_opt_ HANDLE TokenHandle, _In_ PSID SidToCheck, _Out_ PBOOLEAN IsMember);
typedef NTSTATUS (NTAPI *CHECK_MEMBERSHIP_EX)(HANDLE, PSID, ULONG, PBOOLEAN);

static CHECK_MEMBERSHIP_EX CheckEx;

static
VOID
Check(
    _In_ PCSTR Name,
    _In_opt_ HANDLE Token,
    _In_ PSID Sid,
    _In_ NTSTATUS Expected,
    _In_ ULONG Members)
{
    static const ULONG BadFlags[] = {4, 0x80000001};
    NTSTATUS Status;
    BOOLEAN Member;
    ULONG i;

    Member = 0xa5;
    Status = RtlCheckTokenMembership(Token, Sid, &Member);
    ok(Status == Expected, "%s: status %08lx, expected %08lx\n", Name, Status, Expected);
    ok(Member == (Members & 1), "%s: member %u, expected %lu\n", Name, Member, Members & 1);

    if (CheckEx == NULL) return;

    for (i = 0; i <= CTMF_VALID_FLAGS; i++)
    {
        Member = 0xa5;
        Status = CheckEx(Token, Sid, i, &Member);
        ok(Status == Expected, "%s, flags %lu: status %08lx, expected %08lx\n", Name, i, Status, Expected);
        ok(Member == ((Members >> i) & 1), "%s, flags %lu: member %u, expected %lu\n", Name, i, Member, (Members >> i) & 1);
    }
    for (i = 0; i < RTL_NUMBER_OF(BadFlags); i++)
    {
        Member = 0xa5;
        Status = CheckEx(Token, Sid, BadFlags[i], &Member);
        ok(Status == STATUS_INVALID_PARAMETER, "%s, flags %lx: status %08lx\n", Name, BadFlags[i], Status);
        ok(Member == FALSE, "%s, flags %lx: member %u\n", Name, BadFlags[i], Member);
    }
}

static
VOID
CheckContainer(
    _In_ ULONG Members)
{
    ULONG SidBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    UCHAR Buffer[sizeof(TOKEN_GROUPS) + SECURITY_MAX_SID_SIZE];
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_APP_PACKAGE_AUTHORITY};
    ULONG Length, IsContainer = 0;
    PSID AllPackages = SidBuffer;
    HANDLE Token;
    NTSTATUS Status;

    Status = ZwOpenThreadTokenEx(NtCurrentThread(), TOKEN_QUERY, TRUE, 0, &Token);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = ZwQueryInformationToken(Token, TokenIsAppContainer, &IsContainer, sizeof(IsContainer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(IsContainer, 1);

    Check("container of the thread", NULL, SeExports->SeWorldSid, STATUS_SUCCESS, Members);
    Check("container, everyone", Token, SeExports->SeWorldSid, STATUS_SUCCESS, Members);
    Check("container, nobody", Token, SeExports->SeNullSid, STATUS_SUCCESS, NEVER);

    Status = ZwQueryInformationToken(Token, TokenUser, Buffer, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Check("container, user", Token, ((PTOKEN_USER)Buffer)->User.Sid, STATUS_SUCCESS, Members);

    Status = ZwQueryInformationToken(Token, TokenAppContainerSid, Buffer, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Check("container, package", Token, ((PTOKEN_APPCONTAINER_INFORMATION)Buffer)->TokenAppContainer, STATUS_SUCCESS, NEVER);

    Status = ZwQueryInformationToken(Token, TokenCapabilities, Buffer, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(((PTOKEN_GROUPS)Buffer)->GroupCount, 1);
        if (((PTOKEN_GROUPS)Buffer)->GroupCount == 1)
            Check("container, capability", Token, ((PTOKEN_GROUPS)Buffer)->Groups[0].Sid, STATUS_SUCCESS, NEVER);
    }

    RtlInitializeSid(AllPackages, &Authority, 2);
    *RtlSubAuthoritySid(AllPackages, 0) = SECURITY_APP_PACKAGE_BASE_RID;
    *RtlSubAuthoritySid(AllPackages, 1) = SECURITY_BUILTIN_PACKAGE_ANY_PACKAGE;
    Check("container, all packages", Token, AllPackages, STATUS_SUCCESS, NEVER);
    ZwClose(Token);
}

static
VOID
CheckProcess(VOID)
{
    static const struct { PCSTR Name; NTSTATUS Status; ULONG Members; } Levels[] =
    {
        {"anonymous", STATUS_BAD_IMPERSONATION_LEVEL, NEVER},
        {"identification", STATUS_BAD_IMPERSONATION_LEVEL, NEVER},
        {"impersonation", STATUS_SUCCESS, ALWAYS},
        {"delegation", STATUS_SUCCESS, ALWAYS},
    };
    SECURITY_QUALITY_OF_SERVICE Qos = {sizeof(Qos), SecurityAnonymous, SECURITY_STATIC_TRACKING, FALSE};
    UCHAR Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Process, Copy;
    ULONG Length, Level;
    NTSTATUS Status;

    Check("process of the thread", NULL, SeExports->SeWorldSid, STATUS_SUCCESS, ALWAYS);

    Status = ZwOpenProcessTokenEx(NtCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, OBJ_KERNEL_HANDLE, &Process);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Check("primary", Process, SeExports->SeWorldSid, STATUS_SUCCESS, ALWAYS);
    Check("primary, nobody", Process, SeExports->SeNullSid, STATUS_SUCCESS, NEVER);
    Status = ZwQueryInformationToken(Process, TokenUser, Buffer, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Check("primary, user", Process, ((PTOKEN_USER)Buffer)->User.Sid, STATUS_SUCCESS, ALWAYS);
    Status = ZwQueryInformationToken(Process, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Check("primary, integrity", Process, ((PTOKEN_MANDATORY_LABEL)Buffer)->Label.Sid, STATUS_SUCCESS, NEVER);

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    for (Level = 0; Level < RTL_NUMBER_OF(Levels); Level++)
    {
        Qos.ImpersonationLevel = (SECURITY_IMPERSONATION_LEVEL)Level;
        Status = ZwDuplicateToken(Process, TOKEN_QUERY | TOKEN_IMPERSONATE, &Attributes, FALSE, TokenImpersonation, &Copy);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) continue;
        Check(Levels[Level].Name, Copy, SeExports->SeWorldSid, Levels[Level].Status, Levels[Level].Members);
        ZwClose(Copy);
    }

    Attributes.Attributes = 0;
    Qos.ImpersonationLevel = SecurityImpersonation;
    Status = ZwDuplicateToken(Process, TOKEN_QUERY, &Attributes, FALSE, TokenImpersonation, &Copy);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Check("handle of the process", Copy, SeExports->SeWorldSid, STATUS_SUCCESS, ALWAYS);
        ZwClose(Copy);
    }
    ZwClose(Process);
}

static
VOID
FindEx(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"RtlCheckTokenMembershipEx");

    CheckEx = (CHECK_MEMBERSHIP_EX)MmGetSystemRoutineAddress(&Name);
    ok(CheckEx != NULL, "RtlCheckTokenMembershipEx is missing\n");
}

START_TEST(RtlTokenMembership)
{
    SE_IMPERSONATION_STATE State;
    BOOLEAN Restore;

    FindEx();
    CheckContainer(WITH_ANY_FLAG);
    Restore = PsDisableImpersonation(PsGetCurrentThread(), &State);
    ok(Restore, "the thread did not impersonate\n");
    CheckProcess();
    if (Restore) PsRestoreImpersonation(PsGetCurrentThread(), &State);
}

START_TEST(RtlTokenMembershipLpac)
{
    FindEx();
    CheckContainer(WITH_LPAC_FLAG);
}

static
VOID
CheckThread(
    _In_ PCSTR Name,
    _In_ PSID Sid,
    _In_ ULONG Members)
{
    HANDLE Token;
    NTSTATUS Status;

    Check(Name, NULL, Sid, STATUS_SUCCESS, Members);
    Status = ZwOpenThreadTokenEx(NtCurrentThread(), TOKEN_QUERY, TRUE, OBJ_KERNEL_HANDLE, &Token);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Check(Name, Token, Sid, STATUS_SUCCESS, Members);
    ZwClose(Token);
}

START_TEST(RtlTokenMembershipDenied)
{
    FindEx();
    CheckThread("denied: everyone", SeExports->SeWorldSid, NEVER);
    CheckThread("denied: authenticated users", SeExports->SeAuthenticatedUsersSid, ALWAYS);
}

START_TEST(RtlTokenMembershipRestricted)
{
    FindEx();
    CheckThread("restricted: everyone", SeExports->SeWorldSid, ALWAYS);
    CheckThread("restricted: authenticated users", SeExports->SeAuthenticatedUsersSid, NEVER);
    CheckThread("restricted: nobody", SeExports->SeNullSid, NEVER);
}

START_TEST(RtlTokenMembershipLevel)
{
    FindEx();
    Check("identification of the thread", NULL, SeExports->SeWorldSid, STATUS_BAD_IMPERSONATION_LEVEL, NEVER);
}
