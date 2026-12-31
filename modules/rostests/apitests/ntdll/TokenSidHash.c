/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an access check finds every SID of a token, and that the lookup hashes follow a changed label
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/sefuncs.h>

#define HOLDERS 72
#define CHECKED_RIGHT 1

typedef struct _TEST_SID
{
    SID Sid;
    ULONG More[SID_MAX_SUB_AUTHORITIES - 1];
} TEST_SID;

static TEST_SID User, Label, Holder[HOLDERS], Capability[HOLDERS];
static struct { ULONG Count; SID_AND_ATTRIBUTES Entry[HOLDERS + 1]; } List;
static UCHAR Answer[0x4000];

static VOID
MakeSid(TEST_SID *Sid, ULONG First, ULONG Last)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_NT_AUTHORITY};

    RtlInitializeSid(&Sid->Sid, &Authority, 3);
    *RtlSubAuthoritySid(&Sid->Sid, 0) = SECURITY_NT_NON_UNIQUE;
    *RtlSubAuthoritySid(&Sid->Sid, 1) = First;
    *RtlSubAuthoritySid(&Sid->Sid, 2) = Last;
}

static NTSTATUS
MakeToken(PHANDLE Token, ULONG LabelIndex)
{
    LUID Session = SYSTEM_LUID;
    LARGE_INTEGER Never = {{0xffffffff, 0x7fffffff}};
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES ObjectAttributes;
    TOKEN_SOURCE Source = {"apitest", {1, 0}};
    TOKEN_USER Holding = {{&User, 0}};
    TOKEN_OWNER Owner = {&User};
    TOKEN_PRIMARY_GROUP Primary = {&User};
    TOKEN_DEFAULT_DACL Dacl = {NULL};
    TOKEN_PRIVILEGES None = {0};
    SID_IDENTIFIER_AUTHORITY LabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    ULONG i;

    RtlInitializeSid(&Label.Sid, &LabelAuthority, 1);
    *RtlSubAuthoritySid(&Label.Sid, 0) = SECURITY_MANDATORY_HIGH_RID;

    for (i = 0, List.Count = 0; i < HOLDERS; i++)
    {
        if (i == LabelIndex)
        {
            List.Entry[List.Count].Sid = &Label;
            List.Entry[List.Count++].Attributes = SE_GROUP_INTEGRITY | SE_GROUP_INTEGRITY_ENABLED;
        }
        List.Entry[List.Count].Sid = &Holder[i];
        List.Entry[List.Count++].Attributes = i % 3 == 0 ? SE_GROUP_ENABLED : i % 3 == 1 ? SE_GROUP_USE_FOR_DENY_ONLY : 0;
    }

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;
    *Token = NULL;
    return NtCreateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, TokenImpersonation, &Session, &Never, &Holding,
                         (PTOKEN_GROUPS)&List, &None, &Owner, &Primary, &Dacl, &Source);
}

static BOOLEAN
Granted(HANDLE Token, PSID Sid, BOOLEAN Deny, BOOLEAN AllowUser)
{
    static GENERIC_MAPPING Mapping = {CHECKED_RIGHT, 2, 4, 7};
    UCHAR Buffer[512], Set[256];
    PACL Dacl = (PACL)Buffer;
    SECURITY_DESCRIPTOR Descriptor;
    ULONG Length = sizeof(Set);
    ACCESS_MASK Access = 0;
    NTSTATUS Status, Result = STATUS_UNSUCCESSFUL;

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, &User, FALSE);
    RtlSetGroupSecurityDescriptor(&Descriptor, &User, FALSE);
    RtlCreateAcl(Dacl, sizeof(Buffer), ACL_REVISION);
    if (Deny)
        RtlAddAccessDeniedAce(Dacl, ACL_REVISION, CHECKED_RIGHT, Sid);
    if (AllowUser)
        RtlAddAccessAllowedAce(Dacl, ACL_REVISION, CHECKED_RIGHT, &User);
    if (!Deny)
        RtlAddAccessAllowedAce(Dacl, ACL_REVISION, CHECKED_RIGHT, Sid);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Dacl, FALSE);
    Status = NtAccessCheck(&Descriptor, Token, CHECKED_RIGHT, &Mapping, (PPRIVILEGE_SET)Set, &Length, &Access, &Result);
    ok(Status == STATUS_SUCCESS, "NtAccessCheck returned 0x%lx\n", Status);
    ok(Result == STATUS_SUCCESS || Result == STATUS_ACCESS_DENIED, "the check came to 0x%lx\n", Result);
    return Result == STATUS_SUCCESS;
}

static ULONG
CheckHash(ULONG Line, const char *What, PSID_AND_ATTRIBUTES_HASH Hash, ULONG Count)
{
    SID_AND_ATTRIBUTES_HASH Own;

    ok_(__FILE__, Line)(Hash->SidCount == Count, "%s: %lu SIDs, expected %lu\n", What, Hash->SidCount, Count);
    if (Hash->SidCount != Count || Count == 0)
        return 0;
    RtlSidHashInitialize(Hash->SidAttr, Count, &Own);
    ok_(__FILE__, Line)(!memcmp(Hash->Hash, Own.Hash, sizeof(Own.Hash)), "%s: the hash does not belong to the SIDs\n", What);
    return Count;
}

static VOID
CheckHashes(ULONG Line, HANDLE Token, ULONG Groups, ULONG Restricted, ULONG Capabilities, ULONG Rid)
{
    PTOKEN_ACCESS_INFORMATION Access = (PVOID)Answer;
    ULONG Size, i, Found = MAXULONG;
    NTSTATUS Status;

    Status = NtQueryInformationToken(Token, TokenAccessInformation, Answer, sizeof(Answer), &Size);
    ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "TokenAccessInformation returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    CheckHash(Line, "RestrictedSidHash", Access->RestrictedSidHash, Restricted);
    CheckHash(Line, "CapabilitiesHash", Access->CapabilitiesHash, Capabilities);
    if (!CheckHash(Line, "SidHash", Access->SidHash, Groups))
        return;
    for (i = 0; i < Groups; i++)
        if (Access->SidHash->SidAttr[i].Attributes & SE_GROUP_INTEGRITY)
            Found = *RtlSubAuthoritySid(Access->SidHash->SidAttr[i].Sid, 0);
    ok_(__FILE__, Line)(Found == Rid, "the label is 0x%lx, expected 0x%lx\n", Found, Rid);
}

#define HASHES(Token, Groups, Restricted, Capabilities, Rid) CheckHashes(__LINE__, Token, Groups, Restricted, Capabilities, Rid)

static VOID
CheckGroups(HANDLE Token)
{
    TEST_SID Other;
    ULONG i;

    ok(Granted(Token, &User, FALSE, FALSE), "the user was not found\n");
    ok(!Granted(Token, &User, TRUE, TRUE), "the user was not found for a denial\n");
    for (i = 0; i < HOLDERS; i++)
    {
        ok(Granted(Token, &Holder[i], FALSE, FALSE) == (i % 3 == 0), "group %lu is wrong for an allowed entry\n", i);
        ok(Granted(Token, &Holder[i], TRUE, TRUE) == (i % 3 == 2), "group %lu is wrong for a denied entry\n", i);
        MakeSid(&Other, 5000 + i, *RtlSubAuthoritySid(&Holder[i].Sid, 2));
        ok(!Granted(Token, &Other, FALSE, FALSE), "a SID that ends like group %lu was found\n", i);
        ok(Granted(Token, &Other, TRUE, TRUE), "a SID that ends like group %lu was found for a denial\n", i);
    }
}

static NTSTATUS
Lower(HANDLE Token, ULONG Rid)
{
    TOKEN_MANDATORY_LABEL New = {{&Label, SE_GROUP_INTEGRITY}};

    *RtlSubAuthoritySid(&Label.Sid, 0) = Rid;
    return NtSetInformationToken(Token, TokenIntegrityLevel, &New, sizeof(New));
}

static VOID
TestGroups(ULONG LabelIndex)
{
    SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    SECURITY_QUALITY_OF_SERVICE Quality = {sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Token, Second;
    TEST_SID Package;
    NTSTATUS Status;
    ULONG i;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Quality;
    winetest_push_context("label at %lu", LabelIndex);
    Status = MakeToken(&Token, LabelIndex);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        winetest_pop_context();
        return;
    }

    HASHES(Token, HOLDERS + 2, 0, 0, SECURITY_MANDATORY_HIGH_RID);
    CheckGroups(Token);

    Status = Lower(Token, SECURITY_MANDATORY_MEDIUM_RID + 0x33);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HASHES(Token, HOLDERS + 2, 0, 0, SECURITY_MANDATORY_MEDIUM_RID + 0x33);
    CheckGroups(Token);
    Status = Lower(Token, SECURITY_MANDATORY_LOW_RID + 0x21);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HASHES(Token, HOLDERS + 2, 0, 0, SECURITY_MANDATORY_LOW_RID + 0x21);
    CheckGroups(Token);

    Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, NULL, FALSE, TokenPrimary, &Second);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HASHES(Second, HOLDERS + 2, 0, 0, SECURITY_MANDATORY_LOW_RID + 0x21);
    NtClose(Second);

    RtlInitializeSid(&Package.Sid, &PackageAuthority, SECURITY_APP_PACKAGE_RID_COUNT);
    for (i = 0; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(&Package.Sid, i) = i == 0 ? SECURITY_APP_PACKAGE_BASE_RID : 7400 + i;
    for (i = 0; i < HOLDERS; i++)
        List.Entry[i].Sid = &Capability[i], List.Entry[i].Attributes = SE_GROUP_ENABLED;
    Status = NtCreateLowBoxToken(&Second, Token, TOKEN_ALL_ACCESS, NULL, &Package, HOLDERS, List.Entry, 0, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        HASHES(Second, HOLDERS + 2, 0, HOLDERS, SECURITY_MANDATORY_LOW_RID);
        NtClose(Token);
        Token = Second;
        Status = NtDuplicateToken(Token, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Second);
        ok_ntstatus(Status, STATUS_SUCCESS);
        HASHES(Second, HOLDERS + 2, 0, HOLDERS, SECURITY_MANDATORY_LOW_RID);
        for (i = 0; i < HOLDERS; i++)
            ok(Granted(Second, &Capability[i], FALSE, TRUE), "capability %lu was not found\n", i);
        *RtlSubAuthoritySid(&Capability[0].Sid, 1) = 5000;
        ok(!Granted(Second, &Capability[0], FALSE, TRUE), "a SID that ends like a capability was found\n");
        *RtlSubAuthoritySid(&Capability[0].Sid, 1) = 100;
        NtClose(Second);
    }
    NtClose(Token);
    winetest_pop_context();
}

static VOID
TestRestricted(VOID)
{
    HANDLE Token, Second;
    TEST_SID Other;
    NTSTATUS Status;
    ULONG i;

    Status = MakeToken(&Token, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    List.Count = HOLDERS;
    for (i = 0; i < HOLDERS; i++)
        List.Entry[i].Sid = &Holder[i], List.Entry[i].Attributes = 0;
    Status = NtFilterToken(Token, 0, NULL, NULL, (PTOKEN_GROUPS)&List, &Second);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        HASHES(Second, HOLDERS + 2, HOLDERS, 0, SECURITY_MANDATORY_HIGH_RID);
        for (i = 0; i < HOLDERS; i++)
            ok(Granted(Second, &Holder[i], FALSE, TRUE), "restricted SID %lu was not found\n", i);
        MakeSid(&Other, 5000, *RtlSubAuthoritySid(&Holder[0].Sid, 2));
        ok(!Granted(Second, &Other, FALSE, TRUE), "a SID that ends like a restricted SID was found\n");
        NtClose(Second);
    }
    NtClose(Token);
}

/* A SID that ends right before memory that cannot be read */
static VOID
TestShortSid(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_NT_AUTHORITY};
    SID_AND_ATTRIBUTES Entry = {NULL, SE_GROUP_ENABLED};
    SID_AND_ATTRIBUTES_HASH Hash;
    PSID_AND_ATTRIBUTES Found = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    TEST_SID Long;
    ULONG Old, i;
    PUCHAR Pages = VirtualAlloc(NULL, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    ok(Pages != NULL, "no memory\n");
    if (!Pages)
        return;
    Entry.Sid = Pages + 0x1000 - RtlLengthRequiredSid(1);
    RtlInitializeSid(Entry.Sid, &Authority, 1);
    *RtlSubAuthoritySid(Entry.Sid, 0) = 77;
    VirtualProtect(Pages + 0x1000, 0x1000, PAGE_NOACCESS, &Old);
    RtlSidHashInitialize(&Entry, 1, &Hash);
    ok(RtlSidHashLookup(&Hash, Entry.Sid) == &Entry, "the SID was not found\n");

    RtlInitializeSid(&Long.Sid, &Authority, SID_MAX_SUB_AUTHORITIES);
    for (i = 0; i < SID_MAX_SUB_AUTHORITIES; i++)
        *RtlSubAuthoritySid(&Long.Sid, i) = 77;
    _SEH2_TRY
    {
        Found = RtlSidHashLookup(&Hash, &Long);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Found == NULL, "another SID was found\n");
    VirtualFree(Pages, 0, MEM_RELEASE);
}

START_TEST(TokenSidHash)
{
    SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    ULONG i;

    TestShortSid();
    if (!BorrowCreateToken())
    {
        skip("No token with SeCreateTokenPrivilege\n");
        return;
    }

    MakeSid(&User, 1, 500);
    for (i = 0; i < HOLDERS; i++)
        MakeSid(&Holder[i], 100 + i, i % 2 ? 0x1000 + i * 0x11 : 0x2042);
    for (i = 0; i < HOLDERS; i++)
    {
        RtlInitializeSid(&Capability[i].Sid, &PackageAuthority, 3);
        *RtlSubAuthoritySid(&Capability[i].Sid, 0) = SECURITY_CAPABILITY_BASE_RID;
        *RtlSubAuthoritySid(&Capability[i].Sid, 1) = 100 + i;
        *RtlSubAuthoritySid(&Capability[i].Sid, 2) = *RtlSubAuthoritySid(&Holder[i].Sid, 2);
    }
    TestGroups(0);
    TestGroups(40);
    TestGroups(68);
    TestRestricted();
    SetThreadToken(NULL, NULL);
}
