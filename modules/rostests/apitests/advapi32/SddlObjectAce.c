/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for object entries of access lists in SDDL strings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "precomp.h"
#include <sddl.h>

#define ONE L"bf967aba-0de6-11d0-a285-00aa003049e2"
#define TWO L"00299570-246d-11d0-a768-00aa006e0529"

static const GUID First = { 0xbf967aba, 0x0de6, 0x11d0, { 0xa2, 0x85, 0x00, 0xaa, 0x00, 0x30, 0x49, 0xe2 } };
static const GUID Second = { 0x00299570, 0x246d, 0x11d0, { 0xa7, 0x68, 0x00, 0xaa, 0x00, 0x6e, 0x05, 0x29 } };

static void TestParse(void)
{
    static const struct
    {
        PCWSTR Sddl;
        BOOL Sacl;
        BYTE Type;
        BYTE Flags;
        DWORD Mask;
        const GUID *Object;
        const GUID *Inherited;
        WELL_KNOWN_SID_TYPE Sid;
        PCWSTR Back;
    } Tests[] =
    {
        { L"D:(OA;;CC;" ONE L";;BA)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, 0, 1, &First, NULL, WinBuiltinAdministratorsSid },
        { L"D:(OA;;CC;" ONE L";" TWO L";BA)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, 0, 1, &First, &Second, WinBuiltinAdministratorsSid },
        { L"D:(OA;;CC;;" TWO L";BA)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, 0, 1, NULL, &Second, WinBuiltinAdministratorsSid },
        { L"D:(OD;CI;CC;" ONE L";;WD)", FALSE, ACCESS_DENIED_OBJECT_ACE_TYPE, CONTAINER_INHERIT_ACE, 1, &First, NULL, WinWorldSid },
        { L"S:(OU;SA;CC;" ONE L";;WD)", TRUE, SYSTEM_AUDIT_OBJECT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, &First, NULL, WinWorldSid },
        { L"D:(OA;OICIIOID;RPWP;" ONE L";;CO)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE,
          OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE | INHERITED_ACE, 0x30, &First, NULL, WinCreatorOwnerSid },
        { L"D:(OA;;CC;;;BA)", FALSE, ACCESS_ALLOWED_ACE_TYPE, 0, 1, NULL, NULL, WinBuiltinAdministratorsSid, L"D:(A;;CC;;;BA)" },
        { L"D:(OD;;CC;;;BA)", FALSE, ACCESS_DENIED_ACE_TYPE, 0, 1, NULL, NULL, WinBuiltinAdministratorsSid, L"D:(D;;CC;;;BA)" },
        { L"S:(OU;SA;CC;;;BA)", TRUE, SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, NULL, NULL, WinBuiltinAdministratorsSid, L"S:(AU;SA;CC;;;BA)" },
        { L"D:(OA;;CC;BF967ABA-0DE6-11D0-A285-00AA003049E2;;BA)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, 0, 1, &First, NULL,
          WinBuiltinAdministratorsSid, L"D:(OA;;CC;" ONE L";;BA)" },
        { L"D:(oa;;CC;" ONE L";;BA)", FALSE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, 0, 1, &First, NULL,
          WinBuiltinAdministratorsSid, L"D:(OA;;CC;" ONE L";;BA)" },
    };
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Result, Present, Defaulted;
    ACCESS_ALLOWED_OBJECT_ACE *Object;
    ACCESS_ALLOWED_ACE *Ace;
    const GUID *Guid;
    DWORD Flags, Size;
    ULONG i, Length;
    PWSTR Back;
    PACL Acl;
    PSID Sid;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", wine_dbgstr_w(Tests[i].Sddl));
        Descriptor = NULL;
        SetLastError(0xdeadbeef);
        Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(Tests[i].Sddl, SDDL_REVISION_1, &Descriptor, &Length);
        ok(Result, "error %lu\n", GetLastError());
        if (!Result)
        {
            winetest_pop_context();
            continue;
        }

        Acl = NULL;
        Result = Tests[i].Sacl ? GetSecurityDescriptorSacl(Descriptor, &Present, &Acl, &Defaulted)
                               : GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted);
        ok(Result && Present && Acl != NULL, "result %d, present %d, list %p\n", Result, Present, Acl);
        ok(Acl->AclRevision == ACL_REVISION_DS, "revision %u\n", Acl->AclRevision);
        ok(Acl->AceCount == 1, "%u entries\n", Acl->AceCount);
        ok(IsValidAcl(Acl), "list is not valid\n");
        ok(GetAce(Acl, 0, (PVOID *)&Ace), "error %lu\n", GetLastError());

        Flags = (Tests[i].Object ? ACE_OBJECT_TYPE_PRESENT : 0) | (Tests[i].Inherited ? ACE_INHERITED_OBJECT_TYPE_PRESENT : 0);
        Object = (ACCESS_ALLOWED_OBJECT_ACE *)Ace;
        Sid = &Ace->SidStart;
        ok(Ace->Header.AceType == Tests[i].Type, "type %u\n", Ace->Header.AceType);
        ok(Ace->Header.AceFlags == Tests[i].Flags, "flags %#x\n", Ace->Header.AceFlags);
        ok(Ace->Mask == Tests[i].Mask, "mask %#lx\n", Ace->Mask);
        if (Flags)
        {
            ok(Object->Flags == Flags, "object flags %#lx\n", Object->Flags);
            Guid = &Object->ObjectType;
            if (Tests[i].Object) ok(IsEqualGUID(Guid, Tests[i].Object), "object %s\n", wine_dbgstr_guid(Guid));
            if (Tests[i].Object) Guid++;
            if (Tests[i].Inherited) ok(IsEqualGUID(Guid, Tests[i].Inherited), "inherited %s\n", wine_dbgstr_guid(Guid));
            if (Tests[i].Inherited) Guid++;
            Sid = (PSID)Guid;
        }
        ok(IsWellKnownSid(Sid, Tests[i].Sid), "wrong account\n");
        Size = (DWORD)((PBYTE)Sid - (PBYTE)Ace) + GetLengthSid(Sid);
        ok(Ace->Header.AceSize == Size, "entry size %u, expected %lu\n", Ace->Header.AceSize, Size);
        /* The room of the object flags stays when there is no GUID */
        ok(Acl->AclSize == sizeof(ACL) + Size + (Flags ? 0 : sizeof(DWORD)), "list size %u\n", Acl->AclSize);
        ok(Length == sizeof(SECURITY_DESCRIPTOR_RELATIVE) + Acl->AclSize, "size %lu\n", Length);

        Back = NULL;
        Result = ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1,
                                                                      DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION, &Back, NULL);
        ok(Result, "error %lu\n", GetLastError());
        if (Result) ok(!wcscmp(Back, Tests[i].Back ? Tests[i].Back : Tests[i].Sddl), "printed %s\n", wine_dbgstr_w(Back));
        LocalFree(Back);
        LocalFree(Descriptor);
        winetest_pop_context();
    }
}

static void TestMixedList(void)
{
    static const WCHAR Sddl[] = L"D:(A;;FA;;;SY)(OA;;CC;" ONE L";;BA)(A;;FR;;;WD)S:(AU;SA;CC;;;WD)";
    static const BYTE Types[] = { ACCESS_ALLOWED_ACE_TYPE, ACCESS_ALLOWED_OBJECT_ACE_TYPE, ACCESS_ALLOWED_ACE_TYPE };
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BOOL Result, Present, Defaulted;
    PACE_HEADER Ace;
    PWSTR Back = NULL;
    PACL Acl = NULL;
    ULONG i;

    Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(Sddl, SDDL_REVISION_1, &Descriptor, NULL);
    ok(Result, "error %lu\n", GetLastError());
    if (!Result) return;

    GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted);
    ok(Acl->AclRevision == ACL_REVISION_DS, "revision %u\n", Acl->AclRevision);
    ok(Acl->AceCount == ARRAYSIZE(Types), "%u entries\n", Acl->AceCount);
    for (i = 0; i < ARRAYSIZE(Types) && GetAce(Acl, i, (PVOID *)&Ace); i++)
        ok(Ace->AceType == Types[i], "entry %lu has type %u\n", i, Ace->AceType);
    GetSecurityDescriptorSacl(Descriptor, &Present, &Acl, &Defaulted);
    ok(Acl->AclRevision == ACL_REVISION, "revision %u\n", Acl->AclRevision);

    ok(ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1,
                                                            DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION, &Back, NULL),
       "error %lu\n", GetLastError());
    ok(Back != NULL && !wcscmp(Back, Sddl), "printed %s\n", wine_dbgstr_w(Back));
    LocalFree(Back);
    LocalFree(Descriptor);
}

static void TestErrors(void)
{
    static const struct
    {
        PCWSTR Sddl;
        DWORD Error;
    } Tests[] =
    {
        { L"D:(OA;;CC;{" ONE L"};;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;bf967aba;;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;bf967aba-0de6-11d0-a285-00aa003049eg;;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;" ONE L"x;;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;" ONE L";x;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;-0de6-11d0-a285-00aa003049e2;;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;bf967aba0de611d0a28500aa003049e2;;BA)", RPC_S_INVALID_STRING_UUID },
        { L"D:(OA;;CC;" ONE L")", ERROR_INVALID_PARAMETER },
        { L"D:(OA;;CC;" ONE L";;)", ERROR_NONE_MAPPED },
        { L"D:(OA;;CC;" ONE L";;XX)", ERROR_INVALID_SID },
        { L"D:(A;;CC;" ONE L";;BA)", ERROR_INVALID_ACL },
        { L"D:(A;;CC;;" ONE L";BA)", ERROR_INVALID_ACL },
        { L"D:(OB;;CC;" ONE L";;BA)", ERROR_INVALID_DATATYPE },
        { L"D:(O;;CC;" ONE L";;BA)", ERROR_INVALID_DATATYPE },
        { L"D:(ZZ;;CC;;;BA)", ERROR_INVALID_DATATYPE },
        { L"D:(;;CC;;;BA)", ERROR_INVALID_DATATYPE },
    };
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%s", wine_dbgstr_w(Tests[i].Sddl));
        Descriptor = NULL;
        SetLastError(0xdeadbeef);
        Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(Tests[i].Sddl, SDDL_REVISION_1, &Descriptor, NULL);
        ok(!Result, "string was accepted\n");
        ok(GetLastError() == Tests[i].Error, "error %lu, expected %lu\n", GetLastError(), Tests[i].Error);
        if (Result) LocalFree(Descriptor);
        winetest_pop_context();
    }
}

static void TestPrintTypes(void)
{
    static const struct
    {
        BYTE Type;
        PCWSTR Expected;
    } Tests[] =
    {
        { ACCESS_ALLOWED_OBJECT_ACE_TYPE, L"D:(OA;;CC;" ONE L";;WD)" },
        { ACCESS_DENIED_OBJECT_ACE_TYPE, L"D:(OD;;CC;" ONE L";;WD)" },
        { SYSTEM_AUDIT_OBJECT_ACE_TYPE, NULL },
        { SYSTEM_ALARM_OBJECT_ACE_TYPE, NULL },
    };
    SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    SECURITY_DESCRIPTOR Descriptor;
    ACCESS_ALLOWED_OBJECT_ACE *Ace;
    union
    {
        ACL Acl;
        BYTE Bytes[128];
    } List;
    PWSTR Text;
    BOOL Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("type %u", Tests[i].Type);
        memset(&List, 0, sizeof(List));
        Ace = (ACCESS_ALLOWED_OBJECT_ACE *)(&List.Acl + 1);
        Ace->Header.AceType = Tests[i].Type;
        Ace->Header.AceSize = FIELD_OFFSET(ACCESS_ALLOWED_OBJECT_ACE, InheritedObjectType) + sizeof(World);
        Ace->Mask = 1;
        Ace->Flags = ACE_OBJECT_TYPE_PRESENT;
        Ace->ObjectType = First;
        memcpy(&Ace->InheritedObjectType, &World, sizeof(World));
        List.Acl.AclRevision = ACL_REVISION_DS;
        List.Acl.AclSize = sizeof(ACL) + Ace->Header.AceSize;
        List.Acl.AceCount = 1;
        InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
        ok(SetSecurityDescriptorDacl(&Descriptor, TRUE, &List.Acl, FALSE), "error %lu\n", GetLastError());

        Text = NULL;
        SetLastError(0xdeadbeef);
        Result = ConvertSecurityDescriptorToStringSecurityDescriptorW(&Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, NULL);
        ok(Result == (Tests[i].Expected != NULL), "result %d\n", Result);
        if (!Result) ok(GetLastError() == ERROR_INVALID_ACL, "error %lu\n", GetLastError());
        if (Result && Tests[i].Expected) ok(!wcscmp(Text, Tests[i].Expected), "printed %s\n", wine_dbgstr_w(Text));
        if (Result) LocalFree(Text);
        winetest_pop_context();
    }
}

START_TEST(SddlObjectAce)
{
    TestParse();
    TestMixedList();
    TestErrors();
    TestPrintTypes();
}
