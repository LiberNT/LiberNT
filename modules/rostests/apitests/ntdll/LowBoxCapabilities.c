/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which capabilities a low box token may be given
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/sefuncs.h>

#define MOST_CAPABILITIES 4096
#define ANY_ATTRIBUTES 0xE000007F
#define UNREADABLE ((PVOID)(ULONG_PTR)0x10)
#define BAD_HANDLE ((HANDLE)(ULONG_PTR)0x7770)

typedef struct _TEST_SID
{
    SID Sid;
    ULONG More[SID_MAX_SUB_AUTHORITIES - 1];
} TEST_SID;

static TEST_SID Package, ShortPackage, Sids[MOST_CAPABILITIES + 1];
static SID_AND_ATTRIBUTES Capabilities[MOST_CAPABILITIES + 1];
static HANDLE Own, LowBox;

static VOID
MakeSid(TEST_SID *Sid, UCHAR Authority, UCHAR Count, ULONG First, ULONG Second, ULONG Third)
{
    SID_IDENTIFIER_AUTHORITY Full = {{0, 0, 0, 0, 0, Authority}};
    ULONG i;

    RtlInitializeSid(&Sid->Sid, &Full, Count);
    for (i = 0; i < Count; i++)
        *RtlSubAuthoritySid(&Sid->Sid, i) = i == 0 ? First : i == 1 ? Second : i == 2 ? Third : i;
}

static VOID
Check(ULONG Line, HANDLE Base, PVOID PackageSid, ULONG Count, ULONG HandleCount, PVOID Handles, NTSTATUS Expected)
{
    HANDLE Token = NULL;
    NTSTATUS Status;

    Status = NtCreateLowBoxToken(&Token, Base, TOKEN_ALL_ACCESS, NULL, PackageSid, Count, Capabilities, HandleCount, Handles);
    ok_(__FILE__, Line)(Status == Expected, "status 0x%lx, expected 0x%lx\n", Status, Expected);
    if (NT_SUCCESS(Status))
        NtClose(Token);
}

#define GIVES(Expected, Count) Check(__LINE__, Own, &Package, Count, 0, NULL, Expected)
#define REFUSED(Expected, Base, PackageSid, Count, HandleCount, Handles) Check(__LINE__, Base, PackageSid, Count, HandleCount, Handles, Expected)

static VOID
TestTypes(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityAnonymous, SECURITY_STATIC_TRACKING, FALSE};
    HANDLE Base, Token;
    TOKEN_TYPE Type;
    NTSTATUS Status;
    ULONG Level, Size;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;
    for (Level = SecurityAnonymous; Level <= SecurityDelegation; Level++)
    {
        winetest_push_context("level %lu", Level);
        Quality.ImpersonationLevel = Level;
        Status = NtDuplicateToken(Own, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Base);
        ok_ntstatus(Status, STATUS_SUCCESS);
        Status = NtCreateLowBoxToken(&Token, Base, TOKEN_ALL_ACCESS, &ObjectAttributes, &Package, 0, NULL, 0, NULL);
        ok_ntstatus(Status, Level < SecurityImpersonation ? STATUS_BAD_IMPERSONATION_LEVEL : STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Type = 0;
            Status = NtQueryInformationToken(Token, TokenType, &Type, sizeof(Type), &Size);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok(Type == TokenPrimary, "the token has type %d\n", Type);
            NtClose(Token);
        }
        REFUSED(Level < SecurityImpersonation ? STATUS_BAD_IMPERSONATION_LEVEL : STATUS_INVALID_PARAMETER, Base, &Package, 2, 0, NULL);
        NtClose(Base);

        Status = NtDuplicateToken(LowBox, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Base);
        ok_ntstatus(Status, STATUS_SUCCESS);
        REFUSED(Level < SecurityImpersonation ? STATUS_BAD_IMPERSONATION_LEVEL : STATUS_ACCESS_DENIED, Base, &Package, 0, 0, NULL);
        NtClose(Base);
        winetest_pop_context();
    }
}

START_TEST(LowBoxCapabilities)
{
    static const struct { UCHAR Authority, Count; ULONG First, Second, Third; NTSTATUS Status; } Cases[] =
    {
        {15, 2, 3, 1, 0, STATUS_SUCCESS},
        {15, 3, 3, 1, 2, STATUS_SUCCESS},
        {15, 9, 3, 1, 2, STATUS_SUCCESS},
        {15, 15, 3, 1, 2, STATUS_SUCCESS},
        {15, 0, 0, 0, 0, STATUS_INVALID_PARAMETER},
        {15, 1, 3, 0, 0, STATUS_INVALID_PARAMETER},
        {15, 2, 0, 1, 0, STATUS_INVALID_PARAMETER},
        {15, 2, 2, 1, 0, STATUS_INVALID_PARAMETER},
        {15, 2, 2, 2, 0, STATUS_INVALID_PARAMETER},
        {15, 8, 2, 1, 2, STATUS_INVALID_PARAMETER},
        {15, 2, 4, 1, 0, STATUS_INVALID_PARAMETER},
        {1, 1, 0, 0, 0, STATUS_INVALID_PARAMETER},
        {3, 1, 4, 0, 0, STATUS_INVALID_PARAMETER},
        {5, 1, 18, 0, 0, STATUS_INVALID_PARAMETER},
        {5, 2, 3, 1, 0, STATUS_INVALID_PARAMETER},
        {5, 2, 32, 544, 0, STATUS_INVALID_PARAMETER},
        {16, 1, 4096, 0, 0, STATUS_INVALID_PARAMETER},
        {19, 2, 512, 0, 0, STATUS_INVALID_PARAMETER},
    };
    HANDLE Bad = BAD_HANDLE;
    NTSTATUS Status;
    ULONG i;

    MakeSid(&Package, 15, SECURITY_APP_PACKAGE_RID_COUNT, SECURITY_APP_PACKAGE_BASE_RID, 7500, GetCurrentProcessId());
    MakeSid(&ShortPackage, 15, 3, SECURITY_APP_PACKAGE_BASE_RID, 7500, 1);
    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &Own);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtCreateLowBoxToken(&LowBox, Own, TOKEN_ALL_ACCESS, NULL, &Package, 0, NULL, 0, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Capabilities[0].Sid = &Sids[0];
    Capabilities[0].Attributes = SE_GROUP_ENABLED;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        winetest_push_context("SID %lu", i);
        MakeSid(&Sids[0], Cases[i].Authority, Cases[i].Count, Cases[i].First, Cases[i].Second, Cases[i].Third);
        GIVES(Cases[i].Status, 1);
        winetest_pop_context();
    }

    MakeSid(&Sids[0], 15, 2, SECURITY_CAPABILITY_BASE_RID, 1, 0);
    for (i = 0; i < 32; i++)
    {
        winetest_push_context("attribute %lu", i);
        Capabilities[0].Attributes = 1UL << i;
        GIVES((ANY_ATTRIBUTES & (1UL << i)) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, 1);
        winetest_pop_context();
    }
    Capabilities[0].Attributes = 0;
    GIVES(STATUS_SUCCESS, 1);
    Capabilities[0].Attributes = ANY_ATTRIBUTES;
    GIVES(STATUS_SUCCESS, 1);

    for (i = 0; i < RTL_NUMBER_OF(Sids); i++)
    {
        MakeSid(&Sids[i], 15, 3, SECURITY_CAPABILITY_BASE_RID, 9, i);
        Capabilities[i].Sid = &Sids[i];
        Capabilities[i].Attributes = SE_GROUP_ENABLED;
    }
    GIVES(STATUS_SUCCESS, MOST_CAPABILITIES);
    GIVES(STATUS_INVALID_PARAMETER, MOST_CAPABILITIES + 1);

    REFUSED(STATUS_INVALID_HANDLE, BAD_HANDLE, &Package, MOST_CAPABILITIES + 1, 0, NULL);
    REFUSED(STATUS_INVALID_PARAMETER, Own, &ShortPackage, MOST_CAPABILITIES + 1, 0, NULL);
    REFUSED(STATUS_INVALID_PARAMETER_MIX, Own, &Package, MOST_CAPABILITIES + 1, 1, NULL);
    REFUSED(STATUS_INVALID_PARAMETER_MIX, Own, &Package, 0, 1, NULL);
    REFUSED(STATUS_INVALID_PARAMETER_MIX, BAD_HANDLE, &Package, 0, 1, NULL);
    REFUSED(STATUS_INVALID_PARAMETER_MIX, Own, &ShortPackage, 0, 1, NULL);
    REFUSED(STATUS_INVALID_PARAMETER, Own, NULL, 0, 1, NULL);
    REFUSED(STATUS_ACCESS_DENIED, LowBox, &Package, 2, 0, NULL);

    RtlCopySid(sizeof(Sids[1]), &Sids[1], &Sids[0]);
    Capabilities[1].Attributes = 0;
    GIVES(STATUS_INVALID_PARAMETER, 2);
    REFUSED(STATUS_INVALID_HANDLE, BAD_HANDLE, &Package, 2, 0, NULL);
    REFUSED(STATUS_INVALID_PARAMETER, LowBox, &Package, 2, 0, NULL);
    REFUSED(STATUS_INVALID_PACKAGE_SID_LENGTH, Own, &ShortPackage, 2, 0, NULL);
    REFUSED(STATUS_INVALID_PARAMETER, Own, &Package, 2, 1, &Bad);

    TestTypes();

    Capabilities[0].Sid = UNREADABLE;
    GIVES(STATUS_ACCESS_VIOLATION, 1);
    REFUSED(ProbeIsWow64() ? STATUS_ACCESS_VIOLATION : STATUS_INVALID_HANDLE, BAD_HANDLE, &Package, 1, 0, NULL);
    REFUSED(STATUS_ACCESS_VIOLATION, Own, &ShortPackage, 1, 0, NULL);

    NtClose(LowBox);
    NtClose(Own);
}
