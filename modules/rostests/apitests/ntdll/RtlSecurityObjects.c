/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test queries and creation of the security of private objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>

#define NONE ((PVOID)(ULONG_PTR)7)

typedef NTSTATUS (NTAPI *PFN_NPACL)(PACL *);
typedef NTSTATUS (NTAPI *PFN_CREATESD)(PRTL_ACE_DATA, ULONG, PSID, PSID, PSECURITY_DESCRIPTOR *);
typedef NTSTATUS (NTAPI *PFN_CREATEUSER)(PRTL_ACE_DATA, ULONG, PSID, PSID, BOOLEAN, PGENERIC_MAPPING, PSECURITY_DESCRIPTOR *);
typedef NTSTATUS (NTAPI *PFN_GRANTED)(ACCESS_MASK, PPRIVILEGE_SET, PULONG, HANDLE, PGENERIC_MAPPING, PACCESS_MASK);
typedef NTSTATUS (NTAPI *PFN_INSTANCE)(BOOLEAN, BOOLEAN, PLUID, PLUID, PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR,
                                       PSECURITY_DESCRIPTOR *, BOOLEAN, HANDLE, PGENERIC_MAPPING);

static GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
static SID System = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };

static
FARPROC
Find(
    _In_ PCSTR Name)
{
    FARPROC Function = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), Name);

    ok(Function != NULL, "%s is missing\n", Name);
    return Function;
}

static
VOID
AppendAce(
    _Inout_ PACL Acl,
    _In_ UCHAR Type,
    _In_ UCHAR Flags,
    _In_ ULONG Mask)
{
    struct { ACCESS_ALLOWED_ACE Ace; ULONG Rest[2]; } Data = { { { Type, Flags, 20 }, Mask } };

    memcpy(&Data.Ace.SidStart, &World, sizeof(World));
    ok_ntstatus(RtlAddAce(Acl, ACL_REVISION, MAXULONG, &Data, 20), STATUS_SUCCESS);
}

static
VOID
TestQuery(VOID)
{
    static const struct
    {
        SECURITY_INFORMATION Information;
        SECURITY_DESCRIPTOR_CONTROL Control;
        UCHAR SaclAces;
        BOOLEAN Dacl;
        BOOLEAN Owner;
        BOOLEAN Group;
    } Tests[] =
    {
        { 0, SE_SELF_RELATIVE },
        { OWNER_SECURITY_INFORMATION, SE_SELF_RELATIVE | SE_OWNER_DEFAULTED, 0, FALSE, TRUE },
        { GROUP_SECURITY_INFORMATION, SE_SELF_RELATIVE | SE_GROUP_DEFAULTED, 0, FALSE, FALSE, TRUE },
        { DACL_SECURITY_INFORMATION, 0x940C, 0, TRUE },
        { SACL_SECURITY_INFORMATION, 0xA830, 1 },
        { 0x10, 0xA830, 2 }, { 0x20, 0xA830, 0 }, { 0x40, 0xA830, 4 }, { 0x80, 0xA830, 8 }, { 0x100, 0xA830, 0 },
        { 0x18, 0xA830, 3 }, { 0x1F8, 0xA830, 15 },
        { 0x10000, SE_SELF_RELATIVE }, { 0xF0000000, SE_SELF_RELATIVE },
        { 0xF, 0xBC3F, 1, TRUE, TRUE, TRUE },
    };
    ULONG AclBuffers[2][64], Buffer[128], Index, Bit, Size, Needed, Last;
    SECURITY_DESCRIPTOR_CONTROL Control;
    SECURITY_DESCRIPTOR Absolute;
    PACL Dacl = (PACL)AclBuffers[0], Sacl = (PACL)AclBuffers[1], Acl;
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    NTSTATUS Status;
    PSID Sid;

    RtlCreateAcl(Dacl, 40, ACL_REVISION);
    AppendAce(Dacl, ACCESS_ALLOWED_ACE_TYPE, 0, 1);
    RtlCreateAcl(Sacl, sizeof(AclBuffers[1]), ACL_REVISION);
    AppendAce(Sacl, SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE, 0, 8);
    AppendAce(Sacl, SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1);
    AppendAce(Sacl, SYSTEM_MANDATORY_LABEL_ACE_TYPE, 0, 2);
    AppendAce(Sacl, SYSTEM_SCOPED_POLICY_ID_ACE_TYPE, 0, 4);
    RtlCreateSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    Absolute.Sbz1 = 0x5A;
    Absolute.Control = 0x7FFF;
    Absolute.Owner = &System;
    Absolute.Group = &World;
    Absolute.Dacl = Dacl;
    Absolute.Sacl = Sacl;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        SECURITY_INFORMATION Information = Tests[Index].Information;

        Size = 20 + (Tests[Index].Dacl ? 40 : 0) + (Tests[Index].Owner ? 12 : 0) + (Tests[Index].Group ? 12 : 0);
        if (Information & 0x1F8)
            Size += sizeof(ACL);
        for (Bit = 1; Bit < 16; Bit <<= 1)
            Size += Tests[Index].SaclAces & Bit ? 20 : 0;

        Needed = 0;
        memset(Buffer, 0xCC, sizeof(Buffer));
        Status = RtlQuerySecurityObject(&Absolute, Information, Buffer, Size - 1, &Needed);
        ok(Status == STATUS_BUFFER_TOO_SMALL && Needed == Size, "%lx: %lx, %lu bytes, expected %lu\n", Information, Status, Needed, Size);
        ok(Buffer[0] == 0xCCCCCCCC, "%lx: written\n", Information);
        Status = RtlQuerySecurityObject(&Absolute, Information, Buffer, Size, &Needed);
        ok(Status == STATUS_SUCCESS && Needed == Size, "%lx: %lx, %lu bytes\n", Information, Status, Needed);
        ok(((PUCHAR)Buffer)[1] == 0, "%lx: resource manager control %x\n", Information, ((PUCHAR)Buffer)[1]);
        ok(((PUCHAR)Buffer)[Size] == 0xCC, "%lx: written behind the end\n", Information);
        RtlGetControlSecurityDescriptor(Buffer, &Control, &Last);
        ok(Control == Tests[Index].Control, "%lx: control %x\n", Information, Control);

        RtlGetOwnerSecurityDescriptor(Buffer, &Sid, &Defaulted);
        ok(Tests[Index].Owner ? Sid && RtlEqualSid(Sid, &System) : !Sid, "%lx: owner %p\n", Information, Sid);
        RtlGetGroupSecurityDescriptor(Buffer, &Sid, &Defaulted);
        ok(Tests[Index].Group ? Sid && RtlEqualSid(Sid, &World) : !Sid, "%lx: group %p\n", Information, Sid);
        Acl = NULL;
        RtlGetDaclSecurityDescriptor(Buffer, &Present, &Acl, &Defaulted);
        ok(Tests[Index].Dacl ? Acl && !memcmp(Acl, Dacl, 28) : !Acl, "%lx: DACL %p\n", Information, Acl);
        Acl = NULL;
        RtlGetSaclSecurityDescriptor(Buffer, &Present, &Acl, &Defaulted);
        ok((Acl != NULL) == ((Information & 0x1F8) != 0), "%lx: SACL %p\n", Information, Acl);
        for (Last = 0, Bit = 0; Acl && NT_SUCCESS(RtlGetAce(Acl, Last, (PVOID *)&Ace)); Last++)
            Bit |= ((PACCESS_ALLOWED_ACE)Ace)->Mask;
        ok(Bit == Tests[Index].SaclAces, "%lx: SACL entries %lx\n", Information, Bit);
    }

    Absolute.Control = SE_DACL_PRESENT;
    ok_ntstatus(RtlQuerySecurityObject(&Absolute, 0xF, Buffer, sizeof(Buffer), &Needed), STATUS_SUCCESS);
    ok_eq_ulong(Needed, 84UL);
    Absolute.Revision = 9;
    ok_ntstatus(RtlQuerySecurityObject(&Absolute, 0xF, Buffer, sizeof(Buffer), &Needed), STATUS_SUCCESS);
    ok_int(((PUCHAR)Buffer)[0], 1);
}

static
VOID
TestAceData(VOID)
{
    PFN_CREATESD CreateSd = (PFN_CREATESD)Find("RtlCreateAndSetSD");
    PFN_CREATEUSER CreateUser = (PFN_CREATEUSER)Find("RtlCreateUserSecurityObject");
    PSID WorldSid = &World, SystemSid = &System;
    RTL_ACE_DATA Data[] =
    {
        { SYSTEM_AUDIT_ACE_TYPE, 0x40, 0x80, 1, &WorldSid }, { ACCESS_ALLOWED_ACE_TYPE, 0x40, 0x03, GENERIC_ALL, &SystemSid },
        { SYSTEM_AUDIT_ACE_TYPE, 0, 0xFF, 3, &WorldSid }, { ACCESS_DENIED_ACE_TYPE, 3, 8, 4, &WorldSid },
    };
    PSECURITY_DESCRIPTOR Descriptor;
    PISECURITY_DESCRIPTOR Header;
    PACCESS_ALLOWED_ACE Ace;
    NTSTATUS Status;
    ULONG Index;
    PSID Sid;
    PACL Acl;
    BOOLEAN Present, Defaulted;

    if (!CreateSd || !CreateUser)
        return;

    Descriptor = NONE;
    ok_ntstatus(CreateSd(Data, RTL_NUMBER_OF(Data), &World, &System, &Descriptor), STATUS_SUCCESS);
    if (Descriptor != NONE)
    {
        Header = Descriptor;
        ok_size_t(RtlSizeHeap(RtlGetProcessHeap(), 0, Header), sizeof(*Header) + 2 * (sizeof(ACL) + 2 * 24));
        ok(Header->Control == (SE_DACL_PRESENT | SE_SACL_PRESENT), "Control %x\n", Header->Control);
        ok(Header->Owner == &World && Header->Group == &System, "The SIDs were copied\n");
        ok(Header->Dacl == (PACL)(Header + 1) && Header->Sacl == (PACL)((PUCHAR)(Header + 1) + 56), "Lists at %p and %p\n",
           Header->Dacl, Header->Sacl);
        for (Index = 0; Index < RTL_NUMBER_OF(Data); Index++)
        {
            Acl = Index & 1 ? Header->Dacl : Header->Sacl;
            ok(Acl->AclRevision == ACL_REVISION && Acl->AclSize == 56 && Acl->AceCount == 2, "%lu: wrong list\n", Index);
            Ace = (PACCESS_ALLOWED_ACE)((PUCHAR)(Acl + 1) + 24 * (Index / 2));
            ok(Ace->Header.AceType == Data[Index].AceType && Ace->Header.AceSize == 24 && Ace->Mask == Data[Index].Mask &&
               Ace->Header.AceFlags == (Data[Index].InheritFlags | Data[Index].AceFlags) &&
               RtlEqualSid(&Ace->SidStart, *Data[Index].Sid), "%lu: wrong entry\n", Index);
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Header);
    }

    Descriptor = NONE;
    ok_ntstatus(CreateSd(Data, 0, NULL, NULL, &Descriptor), STATUS_SUCCESS);
    if (Descriptor != NONE)
    {
        Header = Descriptor;
        ok(Header->Control == SE_DACL_PRESENT && !Header->Dacl && !Header->Sacl, "Control %x\n", Header->Control);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Header);
    }

    Data[1].AceFlags = 0;
    Data[1].InheritFlags = 0;
    Descriptor = NONE;
    ok_ntstatus(CreateUser(&Data[1], 1, NULL, &World, FALSE, &Mapping, &Descriptor), STATUS_SUCCESS);
    if (Descriptor != NONE)
    {
        ok(((PISECURITY_DESCRIPTOR)Descriptor)->Control == (SE_DACL_PRESENT | SE_SELF_RELATIVE), "Control %x\n",
           ((PISECURITY_DESCRIPTOR)Descriptor)->Control);
        RtlGetGroupSecurityDescriptor(Descriptor, &Sid, &Defaulted);
        ok(Sid && RtlEqualSid(Sid, &World), "Wrong group\n");
        RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Acl, &Defaulted);
        ok(Acl && Acl->AceCount == 1 && ((PACCESS_ALLOWED_ACE)(Acl + 1))->Mask == FILE_ALL_ACCESS, "Wrong list\n");
        ok_ntstatus(RtlDeleteSecurityObject(&Descriptor), STATUS_SUCCESS);
        ok(Descriptor != NULL, "The pointer was cleared\n");
    }

    for (Index = 3; Index < 0x18; Index++)
    {
        Data[0].AceType = (UCHAR)Index;
        Descriptor = NONE;
        Status = CreateSd(Data, 1, NULL, NULL, &Descriptor);
        ok(Status == STATUS_INVALID_PARAMETER && Descriptor == NONE, "Type %lx: %lx\n", Index, Status);
    }
}

static
VOID
TestToken(VOID)
{
    PFN_GRANTED Granted = (PFN_GRANTED)Find("RtlNewSecurityGrantedAccess");
    PFN_INSTANCE Instance = (PFN_INSTANCE)Find("RtlNewInstanceSecurityObject");
    PFN_NPACL DefaultAcl = (PFN_NPACL)Find("RtlDefaultNpAcl");
    ULONG Buffer[16], Length, Index;
    ULONGLONG OwnerBuffer[16];
    TOKEN_STATISTICS Statistics;
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_DESCRIPTOR Creator;
    PACCESS_ALLOWED_ACE Ace;
    PPRIVILEGE_SET Set = (PPRIVILEGE_SET)Buffer;
    ACCESS_MASK Remaining;
    BOOLEAN Old, Enabled;
    LUID OldId, NewId;
    HANDLE Token;
    NTSTATUS Status;
    PACL Acl;

    ok_ntstatus(NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &Token), STATUS_SUCCESS);
    if (Granted)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        Length = 19;
        ok_ntstatus(Granted(GENERIC_READ, Set, &Length, NULL, &Mapping, &Remaining), STATUS_BUFFER_TOO_SMALL);
        ok(Length == 20 && Remaining == FILE_GENERIC_READ && Buffer[0] == 0xCCCCCCCC, "%lu bytes, access %lx\n", Length, Remaining);
        ok_ntstatus(Granted(GENERIC_READ, Set, &Length, NULL, &Mapping, &Remaining), STATUS_SUCCESS);
        ok(Set->PrivilegeCount == 0 && Set->Control == 0, "%lu privileges\n", Set->PrivilegeCount);

        for (Enabled = 0; Enabled < 2; Enabled++)
        {
            Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, Enabled, FALSE, &Old);
            if (!NT_SUCCESS(Status))
            {
                skip("The privilege is not held\n");
                break;
            }
            memset(Buffer, 0xCC, sizeof(Buffer));
            Length = 0;
            Status = Granted(ACCESS_SYSTEM_SECURITY | GENERIC_WRITE, Set, &Length, Token, &Mapping, &Remaining);
            ok(Status == (Enabled ? STATUS_BUFFER_TOO_SMALL : STATUS_PRIVILEGE_NOT_HELD), "Enabled %d: %lx\n", Enabled, Status);
            ok(Remaining == (FILE_GENERIC_WRITE | (Enabled ? 0 : ACCESS_SYSTEM_SECURITY)), "Enabled %d: %lx\n", Enabled, Remaining);
            Length = sizeof(Buffer);
            Status = Granted(ACCESS_SYSTEM_SECURITY, Set, &Length, Token, &Mapping, &Remaining);
            ok(Status == (Enabled ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD), "Enabled %d: %lx\n", Enabled, Status);
            if (NT_SUCCESS(Status))
            {
                ok(Remaining == 0 && Length == sizeof(Buffer), "Access %lx, %lu bytes\n", Remaining, Length);
                ok(Set->PrivilegeCount == 1 && Set->Control == 0 &&
                   Set->Privilege[0].Luid.LowPart == SE_SECURITY_PRIVILEGE && Set->Privilege[0].Luid.HighPart == 0,
                   "Set %lx %lx %lx %lx\n", Buffer[0], Buffer[1], Buffer[2], Buffer[3]);
                ok_hex(Set->Privilege[0].Attributes, SE_PRIVILEGE_USED_FOR_ACCESS);
            }
            ok_ntstatus(Granted(ACCESS_SYSTEM_SECURITY, Set, &Length, NULL, &Mapping, &Remaining), STATUS_PRIVILEGE_NOT_HELD);
        }
        RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, FALSE, FALSE, &Old);
    }

    if (Instance)
    {
        RtlCreateSecurityDescriptor(&Creator, SECURITY_DESCRIPTOR_REVISION);
        ok_ntstatus(NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length), STATUS_SUCCESS);
        for (Index = 0; Index < 8; Index++)
        {
            OldId = Statistics.ModifiedId;
            OldId.LowPart += Index & 4 ? 1 : 0;
            NewId.LowPart = 0;
            Descriptor = NONE;
            Status = Instance(Index & 1, (Index & 2) != 0, &OldId, &NewId, NULL, &Creator, &Descriptor, FALSE, Token, &Mapping);
            ok(Status == STATUS_SUCCESS, "%lu: %lx\n", Index, Status);
            ok(RtlEqualLuid(&NewId, &Statistics.ModifiedId), "%lu: token %lx\n", Index, NewId.LowPart);
            ok(Index ? Descriptor && Descriptor != NONE : !Descriptor, "%lu: descriptor %p\n", Index, Descriptor);
            if (Descriptor && Descriptor != NONE)
                RtlDeleteSecurityObject(&Descriptor);
        }
        ok_ntstatus(Instance(TRUE, TRUE, &OldId, &NewId, NULL, &Creator, &Descriptor, FALSE, NULL, &Mapping), STATUS_INVALID_HANDLE);
    }

    if (DefaultAcl)
    {
        ok_ntstatus(NtQueryInformationToken(Token, TokenOwner, OwnerBuffer, sizeof(OwnerBuffer), &Length), STATUS_SUCCESS);
        ok_ntstatus(DefaultAcl(&Acl), STATUS_SUCCESS);
        ok(Acl->AclRevision == ACL_REVISION && Acl->AceCount == 5, "%u entries\n", Acl->AceCount);
        for (Index = 0; Index < 5 && NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace)); Index++)
        {
            ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && Ace->Header.AceFlags == 0 &&
               Ace->Mask == (Index < 3 ? GENERIC_ALL : GENERIC_READ), "%lu: mask %lx\n", Index, Ace->Mask);
            if (Index == 2)
                ok(RtlEqualSid(&Ace->SidStart, ((PTOKEN_OWNER)OwnerBuffer)->Owner), "The third entry is not for the owner\n");
            if (Index == 3)
                ok(RtlEqualSid(&Ace->SidStart, &World), "The fourth entry is not for everyone\n");
        }
        ok_size_t(RtlSizeHeap(RtlGetProcessHeap(), 0, Acl), Acl->AclSize);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Acl);
    }
    NtClose(Token);
}

static
VOID
TestObjectType(VOID)
{
    static GUID Types[] = { { 0x12345678, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } }, { 0x87654321, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } } };
    NTSTATUS (NTAPI *NewObject)(PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR *, GUID *, BOOLEAN, ULONG,
                                HANDLE, PGENERIC_MAPPING) = (PVOID)Find("RtlNewSecurityObjectEx");
    ULONG Buffer[64];
    PACL Inherited = (PACL)Buffer, Dacl;
    SECURITY_DESCRIPTOR Parent;
    PSECURITY_DESCRIPTOR Result;
    ACL_SIZE_INFORMATION Sizes;
    BOOLEAN Present, Defaulted;
    NTSTATUS Status;
    HANDLE Token;
    ULONG Index;

    if (!NewObject)
        return;
    RtlCreateAcl(Inherited, sizeof(Buffer), ACL_REVISION_DS);
    Status = RtlAddAccessAllowedObjectAce(Inherited, ACL_REVISION_DS, OBJECT_INHERIT_ACE, FILE_GENERIC_READ, NULL, &Types[0], &World);
    ok(Status == STATUS_SUCCESS, "Got %lx\n", Status);
    Status = RtlAddAccessAllowedAceEx(Inherited, ACL_REVISION_DS, OBJECT_INHERIT_ACE, FILE_ALL_ACCESS, &System);
    ok(Status == STATUS_SUCCESS, "Got %lx\n", Status);
    RtlCreateSecurityDescriptor(&Parent, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Parent, &System, FALSE);
    RtlSetGroupSecurityDescriptor(&Parent, &System, FALSE);
    RtlSetDaclSecurityDescriptor(&Parent, TRUE, Inherited, FALSE);

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    ok(Status == STATUS_SUCCESS, "Got %lx\n", Status);
    for (Index = 0; Index < 3; Index++)
    {
        Result = NULL;
        Status = NewObject(&Parent, NULL, &Result, Index ? &Types[Index - 1] : NULL, FALSE, SEF_DACL_AUTO_INHERIT, Token, &Mapping);
        ok(Status == STATUS_SUCCESS && Result, "Type %lu: %lx\n", Index, Status);
        if (!NT_SUCCESS(Status))
            continue;
        Dacl = NULL;
        RtlGetDaclSecurityDescriptor(Result, &Present, &Dacl, &Defaulted);
        ok(Present && Dacl, "Type %lu: no list\n", Index);
        if (Dacl)
        {
            RtlQueryInformationAcl(Dacl, &Sizes, sizeof(Sizes), AclSizeInformation);
            ok(Sizes.AceCount == (Index == 1 ? 2 : 1), "Type %lu: %lu entries\n", Index, Sizes.AceCount);
        }
        RtlDeleteSecurityObject(&Result);
    }
    NtClose(Token);
}

START_TEST(RtlSecurityObjects)
{
    TestQuery();
    TestAceData();
    TestToken();
    TestObjectType();
}
