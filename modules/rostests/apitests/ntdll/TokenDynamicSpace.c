/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the room a token has for its primary group and its default DACL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/sefuncs.h>

#define TOKEN_ROOM 4096
#define SHORT_GROUP 12
#define LONG_GROUP 68

typedef struct _TEST_SID
{
    SID Sid;
    ULONG More[SID_MAX_SUB_AUTHORITIES - 1];
} TEST_SID;

static TEST_SID User, Group, Label, Package;
static DECLSPEC_ALIGN(8) UCHAR AclBuffer[0x10000], Answer[0x10000 + 64];

static VOID
MakeSid(TEST_SID *Sid, const SID_IDENTIFIER_AUTHORITY *Authority, UCHAR Count, ULONG First)
{
    ULONG i;

    RtlInitializeSid(&Sid->Sid, (PSID_IDENTIFIER_AUTHORITY)Authority, Count);
    for (i = 0; i < Count; i++)
        *RtlSubAuthoritySid(&Sid->Sid, i) = i == 0 ? First : 7100 + i;
}

static PACL
MakeAcl(ULONG Size, BOOLEAN Filled)
{
    PACL Acl = (PACL)AclBuffer;

    if (Size == 0)
        return NULL;
    RtlZeroMemory(AclBuffer, sizeof(AclBuffer));
    Acl->AclRevision = ACL_REVISION;
    Acl->AclSize = (USHORT)Size;
    if (Filled)
        ok_ntstatus(RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, &User), STATUS_SUCCESS);
    return Acl;
}

static NTSTATUS
MakeToken(PHANDLE Token, PSID PrimaryGroup, ULONG DaclSize)
{
    LUID Session = SYSTEM_LUID;
    LARGE_INTEGER Never = {{0xffffffff, 0x7fffffff}};
    OBJECT_ATTRIBUTES ObjectAttributes;
    TOKEN_SOURCE Source = {"apitest", {1, 0}};
    TOKEN_USER Holding = {{&User, 0}};
    struct { ULONG Count; SID_AND_ATTRIBUTES Entry[2]; } Groups = {2, {{&Group, SE_GROUP_ENABLED}, {&Label, SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED}}};
    TOKEN_OWNER Owner = {&User};
    TOKEN_PRIMARY_GROUP Primary = {PrimaryGroup};
    TOKEN_DEFAULT_DACL Dacl = {MakeAcl(DaclSize, FALSE)};
    TOKEN_PRIVILEGES None = {0};

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    *Token = NULL;
    return NtCreateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, TokenPrimary, &Session, &Never, &Holding,
                         (PTOKEN_GROUPS)&Groups, &None, &Owner, &Primary, &Dacl, &Source);
}

static NTSTATUS
SetDacl(HANDLE Token, ULONG Size, BOOLEAN Filled)
{
    TOKEN_DEFAULT_DACL Dacl = {MakeAcl(Size, Filled)};

    return NtSetInformationToken(Token, TokenDefaultDacl, &Dacl, sizeof(Dacl));
}

static NTSTATUS
SetGroup(HANDLE Token, PSID Sid)
{
    TOKEN_PRIMARY_GROUP Primary = {Sid};

    return NtSetInformationToken(Token, TokenPrimaryGroup, &Primary, sizeof(Primary));
}

static LUID
Modified(HANDLE Token)
{
    TOKEN_STATISTICS Statistics = {{0}};
    ULONG Size;

    ok_ntstatus(NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size), STATUS_SUCCESS);
    return Statistics.ModifiedId;
}

static VOID
CheckRoom(ULONG Line, HANDLE Token, ULONG Charged, PSID PrimaryGroup, ULONG DaclSize)
{
    PTOKEN_PRIMARY_GROUP Primary = (PVOID)Answer;
    PTOKEN_DEFAULT_DACL Dacl = (PVOID)Answer;
    TOKEN_STATISTICS Statistics = {{0}};
    ULONG Size, Available = Charged - RtlLengthSid(PrimaryGroup) - DaclSize, Found;
    NTSTATUS Status;

    Status = NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenStatistics returned 0x%lx\n", Status);
    ok_(__FILE__, Line)(Statistics.DynamicCharged == Charged, "charged %lu, expected %lu\n", Statistics.DynamicCharged, Charged);
    ok_(__FILE__, Line)(Statistics.DynamicAvailable == Available, "available %lu, expected %lu\n", Statistics.DynamicAvailable, Available);
    Status = NtQueryInformationToken(Token, TokenPrimaryGroup, Answer, sizeof(Answer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenPrimaryGroup returned 0x%lx\n", Status);
    ok_(__FILE__, Line)(NT_SUCCESS(Status) && RtlEqualSid(Primary->PrimaryGroup, PrimaryGroup), "wrong primary group\n");
    Status = NtQueryInformationToken(Token, TokenDefaultDacl, Answer, sizeof(Answer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenDefaultDacl returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Found = Dacl->DefaultDacl ? Dacl->DefaultDacl->AclSize : 0;
    ok_(__FILE__, Line)(Found == DaclSize, "the DACL has %lu bytes, expected %lu\n", Found, DaclSize);
}

#define ROOM(Token, Charged, PrimaryGroup, DaclSize) CheckRoom(__LINE__, Token, Charged, PrimaryGroup, DaclSize)

static VOID
CheckCopies(ULONG Line, HANDLE Token, ULONG Charged, PSID PrimaryGroup, ULONG DaclSize)
{
    HANDLE Copy = NULL;
    NTSTATUS Status;

    Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, NULL, FALSE, TokenPrimary, &Copy);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "NtDuplicateToken returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CheckRoom(Line, Copy, Charged, PrimaryGroup, DaclSize);
        NtClose(Copy);
    }
    Status = NtFilterToken(Token, 0, NULL, NULL, NULL, &Copy);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "NtFilterToken returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CheckRoom(Line, Copy, Charged, PrimaryGroup, DaclSize);
        NtClose(Copy);
    }
}

#define COPIES(Token, Charged, PrimaryGroup, DaclSize) CheckCopies(__LINE__, Token, Charged, PrimaryGroup, DaclSize)

static VOID
TestReplace(VOID)
{
    static const ULONG Sizes[] = {8, 100, 148, 1000, 500, 0, 3000, 8, TOKEN_ROOM - SHORT_GROUP, 0};
    HANDLE Token;
    LUID Before, After;
    ULONG i;

    ok_ntstatus(MakeToken(&Token, &User, 100), STATUS_SUCCESS);
    if (!Token)
        return;
    ROOM(Token, TOKEN_ROOM, &User, 100);

    ok_ntstatus(SetGroup(Token, &Group), STATUS_SUCCESS);
    ROOM(Token, TOKEN_ROOM, &Group, 100);
    ok_ntstatus(SetGroup(Token, &Group), STATUS_SUCCESS);
    ROOM(Token, TOKEN_ROOM, &Group, 100);
    ok_ntstatus(SetGroup(Token, &User), STATUS_SUCCESS);
    ROOM(Token, TOKEN_ROOM, &User, 100);

    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        ok_ntstatus(SetDacl(Token, Sizes[i], FALSE), STATUS_SUCCESS);
        ROOM(Token, TOKEN_ROOM, &User, Sizes[i]);
        COPIES(Token, TOKEN_ROOM, &User, Sizes[i]);
    }

    ok_ntstatus(SetDacl(Token, 200, FALSE), STATUS_SUCCESS);
    Before = Modified(Token);
    ok_ntstatus(SetDacl(Token, TOKEN_ROOM - SHORT_GROUP + 4, FALSE), STATUS_ALLOTTED_SPACE_EXCEEDED);
    ok_ntstatus(SetDacl(Token, 65532, FALSE), STATUS_ALLOTTED_SPACE_EXCEEDED);
    After = Modified(Token);
    ok(RtlEqualLuid(&Before, &After), "a refused DACL changed ModifiedId\n");
    ROOM(Token, TOKEN_ROOM, &User, 200);

    ok_ntstatus(SetDacl(Token, TOKEN_ROOM - LONG_GROUP + 4, FALSE), STATUS_SUCCESS);
    Before = Modified(Token);
    ok_ntstatus(SetGroup(Token, &Group), STATUS_ALLOTTED_SPACE_EXCEEDED);
    After = Modified(Token);
    ok(RtlEqualLuid(&Before, &After), "a refused group changed ModifiedId\n");
    ROOM(Token, TOKEN_ROOM, &User, TOKEN_ROOM - LONG_GROUP + 4);
    ok_ntstatus(SetDacl(Token, TOKEN_ROOM - LONG_GROUP, FALSE), STATUS_SUCCESS);
    ok_ntstatus(SetGroup(Token, &Group), STATUS_SUCCESS);
    ROOM(Token, TOKEN_ROOM, &Group, TOKEN_ROOM - LONG_GROUP);
    NtClose(Token);
}

static VOID
TestCreate(VOID)
{
    static const ULONG Sizes[] = {0, 8, TOKEN_ROOM - SHORT_GROUP, TOKEN_ROOM - SHORT_GROUP + 4, 5000, 65532};
    HANDLE Token;
    ULONG i, Charged;

    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        winetest_push_context("DACL of %lu", Sizes[i]);
        Charged = max(TOKEN_ROOM, Sizes[i] + SHORT_GROUP);
        ok_ntstatus(MakeToken(&Token, &User, Sizes[i]), STATUS_SUCCESS);
        if (Token)
        {
            ROOM(Token, Charged, &User, Sizes[i]);
            COPIES(Token, Charged, &User, Sizes[i]);
            ok_ntstatus(SetDacl(Token, 100, FALSE), STATUS_SUCCESS);
            ROOM(Token, Charged, &User, 100);
            COPIES(Token, Charged, &User, 100);
            if (Charged < 65532)
            {
                ok_ntstatus(SetDacl(Token, Charged - SHORT_GROUP + 4, FALSE), STATUS_ALLOTTED_SPACE_EXCEEDED);
                ROOM(Token, Charged, &User, 100);
                ok_ntstatus(SetDacl(Token, Charged - SHORT_GROUP, FALSE), STATUS_SUCCESS);
                ROOM(Token, Charged, &User, Charged - SHORT_GROUP);
            }
            NtClose(Token);
        }
        winetest_pop_context();
    }
}

static VOID
TestLowBox(VOID)
{
    static const ULONG Sizes[] = {28, 32, 128, 4000, TOKEN_ROOM - SHORT_GROUP - 48, TOKEN_ROOM - SHORT_GROUP - 44, TOKEN_ROOM - SHORT_GROUP};
    static const ULONG Empty[] = {8, 200};
    PTOKEN_DEFAULT_DACL Dacl = (PVOID)Answer;
    PACCESS_ALLOWED_ACE Ace;
    HANDLE Token, Box;
    NTSTATUS Status;
    ULONG i, Size, Total;

    ok_ntstatus(MakeToken(&Token, &User, 0), STATUS_SUCCESS);
    if (!Token)
        return;
    ok_ntstatus(NtCreateLowBoxToken(&Box, Token, TOKEN_ALL_ACCESS, NULL, &Package, 0, NULL, 0, NULL), STATUS_SUCCESS);
    ROOM(Box, TOKEN_ROOM, &User, 0);
    NtClose(Box);

    for (i = 0; i < RTL_NUMBER_OF(Empty); i++)
    {
        ok_ntstatus(SetDacl(Token, Empty[i], FALSE), STATUS_SUCCESS);
        Box = NULL;
        Status = NtCreateLowBoxToken(&Box, Token, TOKEN_ALL_ACCESS, NULL, &Package, 0, NULL, 0, NULL);
        ok(Status == STATUS_INVALID_PARAMETER, "an empty DACL of %lu gave 0x%lx\n", Empty[i], Status);
        if (Box)
            NtClose(Box);
    }

    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        winetest_push_context("DACL of %lu", Sizes[i]);
        ok_ntstatus(SetDacl(Token, Sizes[i], TRUE), STATUS_SUCCESS);
        Status = NtCreateLowBoxToken(&Box, Token, TOKEN_ALL_ACCESS, NULL, &Package, 0, NULL, 0, NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Total = Sizes[i] + 48;
            ROOM(Box, TOKEN_ROOM, &User, Total);
            ok_ntstatus(NtQueryInformationToken(Box, TokenDefaultDacl, Answer, sizeof(Answer), &Size), STATUS_SUCCESS);
            ok(Dacl->DefaultDacl && Dacl->DefaultDacl->AceCount == 2, "wrong DACL\n");
            if (Dacl->DefaultDacl && Dacl->DefaultDacl->AceCount == 2)
            {
                ok_ntstatus(RtlGetAce(Dacl->DefaultDacl, 0, (PVOID *)&Ace), STATUS_SUCCESS);
                ok(Ace->Mask == GENERIC_READ && RtlEqualSid(&Ace->SidStart, &User), "the first entry changed\n");
                ok_ntstatus(RtlGetAce(Dacl->DefaultDacl, 1, (PVOID *)&Ace), STATUS_SUCCESS);
                ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && Ace->Header.AceFlags == 0 &&
                   Ace->Mask == GENERIC_ALL && RtlEqualSid(&Ace->SidStart, &Package), "the second entry is not the package\n");
            }
            COPIES(Box, TOKEN_ROOM, &User, Total);
            Status = SetGroup(Box, &User);
            ok_ntstatus(Status, Total + SHORT_GROUP > TOKEN_ROOM ? STATUS_ALLOTTED_SPACE_EXCEEDED : STATUS_SUCCESS);
            ROOM(Box, TOKEN_ROOM, &User, Total);
            ok_ntstatus(SetDacl(Box, 100, FALSE), STATUS_SUCCESS);
            ROOM(Box, TOKEN_ROOM, &User, 100);
            NtClose(Box);
        }
        winetest_pop_context();
    }
    NtClose(Token);
}

START_TEST(TokenDynamicSpace)
{
    static const SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    static const SID_IDENTIFIER_AUTHORITY LabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    static const SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};

    if (!BorrowCreateToken())
    {
        skip("No token with SeCreateTokenPrivilege\n");
        return;
    }

    MakeSid(&User, &NtAuthority, 1, SECURITY_LOCAL_SYSTEM_RID);
    MakeSid(&Group, &NtAuthority, SID_MAX_SUB_AUTHORITIES, SECURITY_NT_NON_UNIQUE);
    MakeSid(&Label, &LabelAuthority, 1, SECURITY_MANDATORY_HIGH_RID);
    MakeSid(&Package, &PackageAuthority, SECURITY_APP_PACKAGE_RID_COUNT, SECURITY_APP_PACKAGE_BASE_RID);
    ok_eq_ulong(RtlLengthSid(&User), SHORT_GROUP);
    ok_eq_ulong(RtlLengthSid(&Group), LONG_GROUP);
    TestReplace();
    TestCreate();
    TestLowBox();
    SetThreadToken(NULL, NULL);
}
