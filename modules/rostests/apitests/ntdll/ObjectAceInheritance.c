/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests the access control entries an object directory passes down to what is created in it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <sddl.h>

#define MAX_ACES 4

typedef enum _EXPECTED_SID
{
    SidNone,
    SidWorld,
    SidSystem,
    SidAdministrators,
    SidCreatorOwner,
    SidObjectOwner
} EXPECTED_SID;

typedef struct _EXPECTED_ACE
{
    UCHAR Flags;
    ACCESS_MASK Mask;
    EXPECTED_SID Sid;
} EXPECTED_ACE;

typedef struct _INHERITANCE_CASE
{
    PCWSTR RootDescriptor;
    EXPECTED_ACE Directory[MAX_ACES];
    EXPECTED_ACE Event[MAX_ACES];
} INHERITANCE_CASE;

static const INHERITANCE_CASE Cases[] =
{
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;GA;;;WD)",
        { { 0x00, 0x000f000f, SidWorld }, { 0x0b, 0x10000000, SidWorld } },
        { { 0x00, 0x001f0003, SidWorld } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;GA;;;CO)",
        { { 0x00, 0x000f000f, SidObjectOwner }, { 0x0b, 0x10000000, SidCreatorOwner } },
        { { 0x00, 0x001f0003, SidObjectOwner } }
    },
    {
        L"D:(A;;GA;;;WD)(A;CIIO;GR;;;WD)",
        { { 0x00, 0x00020003, SidWorld }, { 0x0a, 0x80000000, SidWorld } },
        { { 0 } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;GRGW;;;SY)(A;OICIIO;GA;;;BA)",
        { { 0x00, 0x0002000f, SidSystem }, { 0x0b, 0xc0000000, SidSystem },
          { 0x00, 0x000f000f, SidAdministrators }, { 0x0b, 0x10000000, SidAdministrators } },
        { { 0x00, 0x00020003, SidSystem }, { 0x00, 0x001f0003, SidAdministrators } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;0x1f0003;;;WD)",
        { { 0x00, 0x000f0003, SidWorld }, { 0x0b, 0x001f0003, SidWorld } },
        { { 0 } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIONP;GA;;;WD)",
        { { 0x00, 0x000f000f, SidWorld } },
        { { 0 } }
    },
    {
        L"D:(A;OICI;GA;;;WD)",
        { { 0x03, 0x000f000f, SidWorld } },
        { { 0x00, 0x000f0003, SidWorld } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICI;GA;;;CO)",
        { { 0x00, 0x000f000f, SidObjectOwner }, { 0x0b, 0x000f000f, SidCreatorOwner } },
        { { 0x00, 0x000f0003, SidObjectOwner } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;0xf000f;;;CO)",
        { { 0x00, 0x000f000f, SidObjectOwner }, { 0x0b, 0x000f000f, SidCreatorOwner } },
        { { 0x00, 0x000f0003, SidObjectOwner } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;0xf000f;;;WD)",
        { { 0x03, 0x000f000f, SidWorld } },
        { { 0x00, 0x000f0003, SidWorld } }
    },
    {
        L"D:(A;;GA;;;WD)(A;CI;0xf000f;;;CO)",
        { { 0x00, 0x000f000f, SidObjectOwner }, { 0x0a, 0x000f000f, SidCreatorOwner } },
        { { 0 } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICINP;0xf000f;;;CO)",
        { { 0x00, 0x000f000f, SidObjectOwner } },
        { { 0 } }
    },
    {
        L"D:(A;OICI;0x1f000f;;;WD)",
        { { 0x03, 0x000f000f, SidWorld } },
        { { 0 } }
    },
    {
        L"D:(A;;GA;;;WD)(A;OICIIO;0x31f000f;;;WD)",
        { { 0x00, 0x000f000f, SidWorld }, { 0x0b, 0x031f000f, SidWorld } },
        { { 0 } }
    },
};

static
BOOLEAN
SidMatches(
    _In_ PSID Sid,
    _In_ EXPECTED_SID Expected,
    _In_ PSID Owner)
{
    static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    static SID System = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { SECURITY_LOCAL_SYSTEM_RID } };
    static SID CreatorOwner = { SID_REVISION, 1, { SECURITY_CREATOR_SID_AUTHORITY }, { SECURITY_CREATOR_OWNER_RID } };
    static struct
    {
        SID Sid;
        ULONG SecondSubAuthority;
    } Administrators = { { SID_REVISION, 2, { SECURITY_NT_AUTHORITY }, { SECURITY_BUILTIN_DOMAIN_RID } }, DOMAIN_ALIAS_RID_ADMINS };

    switch (Expected)
    {
        case SidWorld: return RtlEqualSid(Sid, &World);
        case SidSystem: return RtlEqualSid(Sid, &System);
        case SidAdministrators: return RtlEqualSid(Sid, &Administrators.Sid);
        case SidCreatorOwner: return RtlEqualSid(Sid, &CreatorOwner);
        case SidObjectOwner: return Owner != NULL && RtlEqualSid(Sid, Owner);
        default: return FALSE;
    }
}

static
VOID
CheckDacl(
    _In_ HANDLE Object,
    _In_ const EXPECTED_ACE *Expected,
    _In_ ULONG Case,
    _In_ PCSTR What)
{
    UCHAR Buffer[1024];
    PSECURITY_DESCRIPTOR Descriptor = Buffer;
    PACCESS_ALLOWED_ACE Ace;
    BOOLEAN Present, Defaulted;
    PSID Owner = NULL;
    PACL Dacl = NULL;
    ULONG Length, Count, i;
    NTSTATUS Status;

    for (Count = 0; Count < MAX_ACES && Expected[Count].Sid != SidNone; Count++)
        ;

    Status = NtQuerySecurityObject(Object, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                   Descriptor, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "%lu %s: NtQuerySecurityObject returned 0x%lx\n", Case, What, Status);
    if (!NT_SUCCESS(Status))
        return;

    RtlGetOwnerSecurityDescriptor(Descriptor, &Owner, &Defaulted);
    RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted);
    ok(Present && Dacl != NULL, "%lu %s: no access control list\n", Case, What);
    if (!Present || Dacl == NULL)
        return;

    ok(Dacl->AceCount == Count, "%lu %s: %u entries, expected %lu\n", Case, What, Dacl->AceCount, Count);
    for (i = 0; i < Count && i < Dacl->AceCount; i++)
    {
        Status = RtlGetAce(Dacl, i, (PVOID *)&Ace);
        ok(Status == STATUS_SUCCESS, "%lu %s: RtlGetAce(%lu) returned 0x%lx\n", Case, What, i, Status);
        if (!NT_SUCCESS(Status))
            continue;

        ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "%lu %s: entry %lu has type %u\n",
           Case, What, i, Ace->Header.AceType);
        ok(Ace->Header.AceFlags == Expected[i].Flags, "%lu %s: entry %lu has flags 0x%02x, expected 0x%02x\n",
           Case, What, i, Ace->Header.AceFlags, Expected[i].Flags);
        ok(Ace->Mask == Expected[i].Mask, "%lu %s: entry %lu grants 0x%08lx, expected 0x%08lx\n",
           Case, What, i, Ace->Mask, Expected[i].Mask);
        ok(SidMatches(&Ace->SidStart, Expected[i].Sid, Owner), "%lu %s: entry %lu names an unexpected holder\n",
           Case, What, i);
    }
}

static
VOID
TestExplicitMasks(VOID)
{
    static const EXPECTED_ACE Expected[MAX_ACES] = { { 0x00, 0x000f000f, SidWorld }, { 0x0b, 0x031f000f, SidWorld } };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    HANDLE Directory;
    NTSTATUS Status;
    BOOL Ret;

    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0x31f000f;;;WD)(A;OICIIO;0x31f000f;;;WD)",
                                                               SDDL_REVISION_1, &Descriptor, NULL);
    ok(Ret, "The descriptor was not converted: %lu\n", GetLastError());
    if (!Ret)
        return;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, Descriptor);
    Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    ok(Status == STATUS_SUCCESS, "The directory was not created: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        CheckDacl(Directory, Expected, 0, "created directory");
        Status = NtSetSecurityObject(Directory, DACL_SECURITY_INFORMATION, Descriptor);
        ok(Status == STATUS_SUCCESS, "The descriptor was not set: 0x%lx\n", Status);
        CheckDacl(Directory, Expected, 0, "changed directory");
        NtClose(Directory);
    }
    LocalFree(Descriptor);
}

static
VOID
CheckAuditMasks(
    _In_ HANDLE Object,
    _In_ const EXPECTED_ACE *Expected,
    _In_ PCSTR What)
{
    UCHAR Buffer[1024];
    PSECURITY_DESCRIPTOR Descriptor = Buffer;
    PSYSTEM_AUDIT_ACE Ace;
    BOOLEAN Present = FALSE, Defaulted;
    PACL Sacl = NULL;
    ULONG Length, Count, i;
    NTSTATUS Status;

    for (Count = 0; Count < MAX_ACES && Expected[Count].Sid != SidNone; Count++)
        ;

    Status = NtQuerySecurityObject(Object, SACL_SECURITY_INFORMATION, Descriptor, sizeof(Buffer), &Length);
    ok(Status == STATUS_SUCCESS, "%s: NtQuerySecurityObject returned 0x%lx\n", What, Status);
    if (!NT_SUCCESS(Status))
        return;

    RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Sacl, &Defaulted);
    ok(Present && Sacl != NULL, "%s: no audit list\n", What);
    if (!Present || Sacl == NULL)
        return;

    ok(Sacl->AceCount == Count, "%s: %u entries, expected %lu\n", What, Sacl->AceCount, Count);
    for (i = 0; i < Count && i < Sacl->AceCount; i++)
    {
        Status = RtlGetAce(Sacl, i, (PVOID *)&Ace);
        ok(Status == STATUS_SUCCESS, "%s: RtlGetAce(%lu) returned 0x%lx\n", What, i, Status);
        if (!NT_SUCCESS(Status))
            continue;

        ok(Ace->Header.AceType == SYSTEM_AUDIT_ACE_TYPE, "%s: entry %lu has type %u\n", What, i, Ace->Header.AceType);
        ok(Ace->Header.AceFlags == Expected[i].Flags, "%s: entry %lu has flags 0x%02x, expected 0x%02x\n",
           What, i, Ace->Header.AceFlags, Expected[i].Flags);
        ok(Ace->Mask == Expected[i].Mask, "%s: entry %lu audits 0x%08lx, expected 0x%08lx\n",
           What, i, Ace->Mask, Expected[i].Mask);
        ok(SidMatches(&Ace->SidStart, Expected[i].Sid, NULL), "%s: entry %lu names an unexpected holder\n", What, i);
    }
}

static
VOID
TestAuditMasks(VOID)
{
    static const EXPECTED_ACE Expected[MAX_ACES] = { { 0x40, 0x010f000f, SidWorld }, { 0x4b, 0x031f000f, SidWorld } };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    UNICODE_STRING Name;
    HANDLE Root, Directory;
    BOOLEAN Enabled;
    NTSTATUS Status;
    BOOL Ret;

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (Status == STATUS_PRIVILEGE_NOT_HELD)
    {
        skip("Audit lists need the security privilege\n");
        return;
    }
    ok(Status == STATUS_SUCCESS, "RtlAdjustPrivilege returned 0x%lx\n", Status);

    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;WD)S:(AU;SA;0x31f000f;;;WD)(AU;OICIIOSA;0x31f000f;;;WD)",
                                                               SDDL_REVISION_1, &Descriptor, NULL);
    ok(Ret, "The descriptor was not converted: %lu\n", GetLastError());
    if (Ret)
    {
        InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, Descriptor);
        Status = NtCreateDirectoryObject(&Root, DIRECTORY_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, &ObjectAttributes);
        ok(Status == STATUS_SUCCESS, "The root was not created: 0x%lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            CheckAuditMasks(Root, Expected, "created root");
            Status = NtSetSecurityObject(Root, SACL_SECURITY_INFORMATION, Descriptor);
            ok(Status == STATUS_SUCCESS, "The descriptor was not set: 0x%lx\n", Status);
            CheckAuditMasks(Root, Expected, "changed root");

            RtlInitUnicodeString(&Name, L"Directory");
            InitializeObjectAttributes(&ObjectAttributes, &Name, 0, Root, NULL);
            Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, &ObjectAttributes);
            ok(Status == STATUS_SUCCESS, "The directory was not created: 0x%lx\n", Status);
            if (NT_SUCCESS(Status))
            {
                CheckAuditMasks(Directory, Expected, "directory");
                NtClose(Directory);
            }
            NtClose(Root);
        }
        LocalFree(Descriptor);
    }
    RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, Enabled, FALSE, &Enabled);
}

static
VOID
TestInheritedEntries(VOID)
{
    static const struct
    {
        PCWSTR Root;
        PCWSTR Prefix;
        PCWSTR Suffix;
    } Entries[] =
    {
        { L"D:(A;;GA;;;WD)(A;OICIIO;0x100000;;;WD)", L"D:(A;OICIIO;0x100000;;;WD)", NULL },
        { L"D:(A;;GA;;;WD)(D;OICIIO;0x100000;;;WD)", L"D:(D;OICIIO;0x100000;;;WD)", NULL },
        { L"D:(A;;GA;;;WD)(A;OICI;0x100000;;;WD)", NULL, NULL },
        { L"D:(A;;GA;;;WD)(A;OICINP;0x100000;;;WD)", NULL, NULL },
        { L"D:(A;;GA;;;WD)(A;OI;0x100000;;;WD)", NULL, NULL },
        { L"D:(A;;GA;;;WD)(A;OI;0x100000;;;CO)", NULL, NULL },
        { L"D:(A;;GA;;;WD)(A;OIIO;0x100000;;;CO)", L"D:(A;OIIO;0x100000;;;CO)", NULL },
        { L"D:(A;;GA;;;WD)(A;OIIO;0x1;;;CO)", L"D:(A;OIIO;CC;;;CO)", NULL },
        { L"D:(A;;GA;;;WD)(A;OICIIO;0x100000;;;CO)", L"D:(A;;;;;", L")(A;OICIIO;0x100000;;;CO)" },
        { L"D:(A;;GA;;;WD)S:(AU;OICIIOSA;0x100000;;;WD)", L"S:(AU;OICIIOSA;0x100000;;;WD)", NULL },
    };
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    SECURITY_INFORMATION Wanted;
    UNICODE_STRING Name;
    ACCESS_MASK Access;
    HANDLE Root, Directory;
    BOOLEAN Audit, Enabled = FALSE, Privilege;
    UCHAR Buffer[1024];
    PWSTR Text, Found;
    NTSTATUS Status;
    ULONG Length, i;
    BOOL Ret;

    Privilege = NT_SUCCESS(RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, TRUE, FALSE, &Enabled));
    for (i = 0; i < RTL_NUMBER_OF(Entries); i++)
    {
        Audit = wcsstr(Entries[i].Root, L"S:(") != NULL;
        if (Audit && !Privilege)
        {
            skip("%lu: audit lists need the security privilege\n", i);
            continue;
        }
        Access = DIRECTORY_ALL_ACCESS | (Audit ? ACCESS_SYSTEM_SECURITY : 0);
        Wanted = Audit ? SACL_SECURITY_INFORMATION : DACL_SECURITY_INFORMATION;

        Ret = ConvertStringSecurityDescriptorToSecurityDescriptorW(Entries[i].Root, SDDL_REVISION_1,
                                                                   &Descriptor, NULL);
        ok(Ret, "%lu: the descriptor was not converted: %lu\n", i, GetLastError());
        if (!Ret)
            continue;

        InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, Descriptor);
        Status = NtCreateDirectoryObject(&Root, Access, &ObjectAttributes);
        ok(Status == STATUS_SUCCESS, "%lu: the root was not created: 0x%lx\n", i, Status);
        LocalFree(Descriptor);
        if (!NT_SUCCESS(Status))
            continue;

        RtlInitUnicodeString(&Name, L"Directory");
        InitializeObjectAttributes(&ObjectAttributes, &Name, 0, Root, NULL);
        Status = NtCreateDirectoryObject(&Directory, Access, &ObjectAttributes);
        ok(Status == STATUS_SUCCESS, "%lu: the directory was not created: 0x%lx\n", i, Status);
        if (NT_SUCCESS(Status))
        {
            Status = NtQuerySecurityObject(Directory, Wanted, Buffer, sizeof(Buffer), &Length);
            ok(Status == STATUS_SUCCESS, "%lu: NtQuerySecurityObject returned 0x%lx\n", i, Status);
            Ret = NT_SUCCESS(Status) &&
                  ConvertSecurityDescriptorToStringSecurityDescriptorW(Buffer, SDDL_REVISION_1, Wanted, &Text, NULL);
            ok(Ret, "%lu: the list was not converted: %lu\n", i, GetLastError());
            if (Ret)
            {
                if (!Entries[i].Prefix)
                {
                    ok(!wcsstr(Text, L";;;WD)") && !wcsstr(Text, L";;;CO)") && !wcsstr(Text, L";;;;;") && !wcsstr(Text, L"IO;"),
                       "%lu: inherited %ls\n", i, Text);
                }
                else if (!Entries[i].Suffix)
                {
                    ok(!wcscmp(Text, Entries[i].Prefix), "%lu: got %ls\n", i, Text);
                }
                else
                {
                    Found = wcsstr(Text, Entries[i].Suffix);
                    ok(!wcsncmp(Text, Entries[i].Prefix, wcslen(Entries[i].Prefix)) && Found &&
                       !wcscmp(Found, Entries[i].Suffix), "%lu: got %ls\n", i, Text);
                }
                LocalFree(Text);
            }
            NtClose(Directory);
        }
        NtClose(Root);
    }
    if (Privilege)
        RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, Enabled, FALSE, &Enabled);
}

START_TEST(ObjectAceInheritance)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    PSECURITY_DESCRIPTOR Descriptor;
    UNICODE_STRING Name;
    HANDLE Root, Directory, Nested, Event;
    WCHAR Path[64];
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Cases[i].RootDescriptor, SDDL_REVISION_1,
                                                                  &Descriptor, NULL))
        {
            ok(FALSE, "%lu: the descriptor was not converted: %lu\n", i, GetLastError());
            continue;
        }

        swprintf(Path, RTL_NUMBER_OF(Path), L"\\BaseNamedObjects\\ObjectAceInheritance%lu", i);
        RtlInitUnicodeString(&Name, Path);
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, Descriptor);
        Status = NtCreateDirectoryObject(&Root, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
        ok(Status == STATUS_SUCCESS, "%lu: the root was not created: 0x%lx\n", i, Status);
        LocalFree(Descriptor);
        if (!NT_SUCCESS(Status))
            continue;

        RtlInitUnicodeString(&Name, L"Directory");
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Root, NULL);
        Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
        ok(Status == STATUS_SUCCESS, "%lu: the directory was not created: 0x%lx\n", i, Status);
        if (NT_SUCCESS(Status))
        {
            CheckDacl(Directory, Cases[i].Directory, i, "directory");

            RtlInitUnicodeString(&Name, L"Nested");
            InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Directory, NULL);
            if (Cases[i].Event[0].Sid != SidNone)
            {
                Status = NtCreateDirectoryObject(&Nested, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
                ok(Status == STATUS_SUCCESS, "%lu: the nested directory was not created: 0x%lx\n", i, Status);
                if (NT_SUCCESS(Status))
                {
                    CheckDacl(Nested, Cases[i].Directory, i, "nested directory");
                    NtClose(Nested);
                }

                RtlInitUnicodeString(&Name, L"Event");
                InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Directory, NULL);
                Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, &ObjectAttributes, NotificationEvent, FALSE);
                ok(Status == STATUS_SUCCESS, "%lu: the event was not created: 0x%lx\n", i, Status);
                if (NT_SUCCESS(Status))
                {
                    CheckDacl(Event, Cases[i].Event, i, "event");
                    NtClose(Event);
                }
            }

            NtClose(Directory);
        }

        NtClose(Root);
    }

    TestExplicitMasks();
    TestAuditMasks();
    TestInheritedEntries();
}
