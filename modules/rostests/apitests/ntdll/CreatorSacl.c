/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the privileges a creator needs to name the system list of a new object, or to put it above itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define OWN_LEVEL SECURITY_MANDATORY_HIGH_RID
#define ABOVE SECURITY_MANDATORY_SYSTEM_RID
#define SACL_PRIVILEGE 1
#define LABEL_PRIVILEGE 2
#define AUDIT { SYSTEM_AUDIT_ACE_TYPE, SUCCESSFUL_ACCESS_ACE_FLAG, 1, 0 }
#define LABEL(Flags, Level) { SYSTEM_MANDATORY_LABEL_ACE_TYPE, Flags, 16, Level }

typedef struct { UCHAR Type, Flags, Authority; ULONG Rid; } TEST_ACE;

static const struct
{
    const char *Name;
    SECURITY_DESCRIPTOR_CONTROL Control;
    TEST_ACE Aces[2];
    ULONG Needs, Label;
    BOOLEAN IsNull;
} Lists[] =
{
    { "nothing", 0, { { 0 } }, 0, 0 },
    { "empty", SE_SACL_PRESENT, { { 0 } }, SACL_PRIVILEGE, 0 },
    { "null", SE_SACL_PRESENT, { { 0 } }, SACL_PRIVILEGE, 0, TRUE },
    { "audit", SE_SACL_PRESENT, { AUDIT }, SACL_PRIVILEGE, 0 },
    { "lower label", SE_SACL_PRESENT, { LABEL(0, OWN_LEVEL - 1) }, 0, OWN_LEVEL - 1 },
    { "own label", SE_SACL_PRESENT, { LABEL(0, OWN_LEVEL) }, 0, OWN_LEVEL },
    { "higher label", SE_SACL_PRESENT, { LABEL(0, ABOVE) }, LABEL_PRIVILEGE, ABOVE },
    { "policy", SE_SACL_PRESENT, { { SYSTEM_SCOPED_POLICY_ID_ACE_TYPE, 0, 17, 1 } }, SACL_PRIVILEGE, 0 },
    { "attribute", SE_SACL_PRESENT, { { SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE, 0, 1, 0 } }, 0, 0 },
    { "audit and higher label", SE_SACL_PRESENT, { AUDIT, LABEL(0, ABOVE) }, SACL_PRIVILEGE | LABEL_PRIVILEGE, ABOVE },
    { "defaulted audit", SE_SACL_PRESENT | SE_SACL_DEFAULTED, { AUDIT }, SACL_PRIVILEGE, 0 },
    { "defaulted empty", SE_SACL_PRESENT | SE_SACL_DEFAULTED, { { 0 } }, SACL_PRIVILEGE, 0 },
    { "defaulted null", SE_SACL_PRESENT | SE_SACL_DEFAULTED, { { 0 } }, SACL_PRIVILEGE, 0, TRUE },
    { "defaulted higher label", SE_SACL_PRESENT | SE_SACL_DEFAULTED, { LABEL(0, ABOVE) }, LABEL_PRIVILEGE, ABOVE },
    { "higher label for others", SE_SACL_PRESENT, { LABEL(INHERIT_ONLY_ACE | CONTAINER_INHERIT_ACE, ABOVE) }, LABEL_PRIVILEGE, ABOVE },
    { "two labels", SE_SACL_PRESENT, { LABEL(0, OWN_LEVEL), LABEL(0, ABOVE) }, 0, OWN_LEVEL },
};

enum { AnEvent, AKey, AFile, AChild, ObjectKinds };

static HANDLE ProcessToken, Client, Parent;

static BOOL Enable(HANDLE Token, ULONG Privilege, BOOL IsOn)
{
    TOKEN_PRIVILEGES Change = { 1, { { { Privilege, 0 }, IsOn ? SE_PRIVILEGE_ENABLED : 0 } } };

    return NtAdjustPrivilegesToken(Token, FALSE, &Change, 0, NULL, NULL) == STATUS_SUCCESS && IsOn;
}

static HANDLE CreateClient(ULONG Level)
{
    SECURITY_QUALITY_OF_SERVICE Qos = { sizeof(Qos), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE };
    SID Sid = { SID_REVISION, 1, SECURITY_MANDATORY_LABEL_AUTHORITY, { Level } };
    TOKEN_MANDATORY_LABEL Label = { { &Sid, SE_GROUP_INTEGRITY } };
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Token = NULL;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &Attributes, FALSE, TokenImpersonation, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    Status = NtSetInformationToken(Token, TokenIntegrityLevel, &Label, sizeof(Label));
    ok_hex(Status, STATUS_SUCCESS);
    return Token;
}

static void Wear(HANDLE Token)
{
    NTSTATUS Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));

    ok_hex(Status, STATUS_SUCCESS);
}

static void AddTestAce(PACL Acl, const TEST_ACE *Ace)
{
    /* One 64-bit number with the name X */
    static const ULONG Claim[] = { 20, 1, 0, 1, 24, 'X', 7, 0 };
    ULONG *Entry = (ULONG *)((PUCHAR)Acl + Acl->AclSize);
    USHORT Size = 20;

    Entry[1] = (Ace->Type == SYSTEM_MANDATORY_LABEL_ACE_TYPE) ? SYSTEM_MANDATORY_LABEL_NO_WRITE_UP :
               (Ace->Type == SYSTEM_AUDIT_ACE_TYPE) ? SYNCHRONIZE : 0;
    Entry[2] = 0x101;
    Entry[3] = (ULONG)Ace->Authority << 24;
    Entry[4] = Ace->Rid;
    if (Ace->Type == SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE)
    {
        RtlCopyMemory(&Entry[5], Claim, sizeof(Claim));
        Size += sizeof(Claim);
    }
    Entry[0] = Ace->Type | Ace->Flags << 8 | Size << 16;
    Acl->AclSize += Size;
    Acl->AceCount++;
}

static void BuildDescriptor(PSECURITY_DESCRIPTOR Descriptor, PACL Acl, ULONG AclSize, ULONG List)
{
    ULONG i;

    RtlZeroMemory(Acl, AclSize);
    Acl->AclRevision = (Lists[List].Aces[0].Type == SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE) ? ACL_REVISION_DS : ACL_REVISION;
    Acl->AclSize = sizeof(ACL);
    for (i = 0; i < 2 && Lists[List].Aces[i].Type; i++)
        AddTestAce(Acl, &Lists[List].Aces[i]);

    RtlCreateSecurityDescriptor(Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (Lists[List].Control & SE_SACL_PRESENT)
        RtlSetSaclSecurityDescriptor(Descriptor, TRUE, Lists[List].IsNull ? NULL : Acl,
                                     (Lists[List].Control & SE_SACL_DEFAULTED) != 0);
}

/* The level of the first label of an object, 0 without one */
static ULONG LabelOf(HANDLE Handle)
{
    ULONG Buffer[128], Length, i;
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    PACL Sacl;
    NTSTATUS Status;

    Status = NtQuerySecurityObject(Handle, LABEL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || !NT_SUCCESS(RtlGetSaclSecurityDescriptor(Buffer, &Present, &Sacl, &Defaulted)) || !Present || !Sacl)
        return 0;
    for (i = 0; i < Sacl->AceCount; i++)
    {
        if (NT_SUCCESS(RtlGetAce(Sacl, i, (PVOID *)&Ace)) && Ace->AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE)
            return *RtlSubAuthoritySid((PSID)&((PSYSTEM_MANDATORY_LABEL_ACE)Ace)->SidStart, 0);
    }
    return 0;
}

static NTSTATUS CreateAs(HANDLE Token, ULONG Kind, PSECURITY_DESCRIPTOR Descriptor, ULONG *Label)
{
    static UNICODE_STRING Key = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\CreatorSaclTest"), Child = RTL_CONSTANT_STRING(L"Child");
    WCHAR Path[MAX_PATH];
    UNICODE_STRING File = { 0 };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    if (Kind == AFile)
    {
        GetTempPathW(RTL_NUMBER_OF(Path) - 20, Path);
        wcscat(Path, L"CreatorSacl.tmp");
        ok(RtlDosPathNameToNtPathName_U(Path, &File, NULL, NULL), "no path\n");
    }
    InitializeObjectAttributes(&Attributes, Kind == AnEvent ? NULL : Kind == AFile ? &File : Kind == AKey ? &Key : &Child,
                               OBJ_CASE_INSENSITIVE, Kind == AChild ? Parent : NULL, Descriptor);
    if (Token) Wear(Token);
    if (Kind == AnEvent)
        Status = NtCreateEvent(&Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    else if (Kind == AFile)
        Status = NtCreateFile(&Handle, FILE_GENERIC_READ | DELETE, &Attributes, &Io, NULL, 0, FILE_SHARE_DELETE, FILE_CREATE,
                              FILE_SYNCHRONOUS_IO_NONALERT | FILE_DELETE_ON_CLOSE, NULL, 0);
    else
        Status = NtCreateKey(&Handle, KEY_ALL_ACCESS & ~(WRITE_DAC | WRITE_OWNER), &Attributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
    if (Token) Wear(NULL);

    /* A refused key can be left behind */
    if (Kind == AKey && !NT_SUCCESS(Status))
    {
        Attributes.SecurityDescriptor = NULL;
        if (NT_SUCCESS(NtOpenKey(&Handle, DELETE, &Attributes)))
        {
            NtDeleteKey(Handle);
            NtClose(Handle);
        }
    }

    *Label = 0;
    if (NT_SUCCESS(Status))
    {
        *Label = LabelOf(Handle);
        if (Kind == AKey || Kind == AChild) NtDeleteKey(Handle);
        NtClose(Handle);
    }
    if (File.Buffer) RtlFreeHeap(RtlGetProcessHeap(), 0, File.Buffer);
    return Status;
}

static ULONG Arm(ULONG Wanted)
{
    return (Enable(Client, SE_SECURITY_PRIVILEGE, Wanted & SACL_PRIVILEGE) ? SACL_PRIVILEGE : 0) |
           (Enable(Client, SE_RELABEL_PRIVILEGE, Wanted & LABEL_PRIVILEGE) ? LABEL_PRIVILEGE : 0);
}

static void TestNamed(void)
{
    ULONG Buffer[32], Kind, List, Wanted, Has, Label;
    SECURITY_DESCRIPTOR Descriptor;
    NTSTATUS Status, Expected;

    for (Wanted = 0; Wanted < 4; Wanted++)
    {
        Has = Arm(Wanted);
        for (Kind = AnEvent; Kind <= AFile; Kind++)
        {
            for (List = 0; List < RTL_NUMBER_OF(Lists); List++)
            {
                Expected = (Lists[List].Needs & ~Has) ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;
                BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), List);
                Status = CreateAs(Client, Kind, &Descriptor, &Label);
                ok(Status == Expected, "object %lu, %s, privileges %lu: 0x%lx, not 0x%lx\n", Kind, Lists[List].Name, Has, Status, Expected);
                ok(Label == (NT_SUCCESS(Expected) ? Lists[List].Label : 0), "object %lu, %s, privileges %lu: label 0x%lx\n", Kind,
                   Lists[List].Name, Has, Label);
            }
        }
    }
}

/* A label that comes from the container counts like one that was named */
static void TestInherited(void)
{
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\CreatorSaclParent");
    static const ULONG Levels[] = { SECURITY_MANDATORY_LOW_RID, OWN_LEVEL, ABOVE };
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    const TOKEN_MANDATORY_POLICY Off = { TOKEN_MANDATORY_POLICY_OFF };
    NTSTATUS Status, Expected;
    ULONG Buffer[32], i, Wanted, Has, Label;

    /* A creator that may not write up is refused by a higher key before its new key is looked at */
    if (!NT_SUCCESS(NtSetInformationToken(Client, TokenMandatoryPolicy, (PVOID)&Off, sizeof(Off))))
    {
        skip("The policy of a token cannot be changed\n");
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(Levels); i++)
    {
        const TEST_ACE Ace = LABEL(CONTAINER_INHERIT_ACE, Levels[i]);

        BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), 1);
        AddTestAce((PACL)Buffer, &Ace);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, &Descriptor);
        Status = NtCreateKey(&Parent, KEY_ALL_ACCESS, &Attributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
        if (Status == STATUS_PRIVILEGE_NOT_HELD)
        {
            skip("The process cannot make a key of level 0x%lx\n", Levels[i]);
            continue;
        }
        ok_hex(Status, STATUS_SUCCESS);
        for (Wanted = 0; Wanted < 4; Wanted++)
        {
            Has = Arm(Wanted);
            Expected = (Levels[i] > OWN_LEVEL && !(Has & LABEL_PRIVILEGE)) ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS;
            Status = CreateAs(Client, AChild, NULL, &Label);
            ok(Status == Expected, "below 0x%lx, privileges %lu: 0x%lx, not 0x%lx\n", Levels[i], Has, Status, Expected);
            ok(Label == (NT_SUCCESS(Expected) ? Levels[i] : 0), "below 0x%lx, privileges %lu: label 0x%lx\n", Levels[i], Has, Label);
        }
        NtDeleteKey(Parent);
        NtClose(Parent);
    }
}

/* Whoever duplicates a token above itself may do so, but not name a label above itself for it */
static void TestToken(void)
{
    static const ULONG Levels[] = { SECURITY_MANDATORY_LOW_RID, SECURITY_MANDATORY_MEDIUM_RID, OWN_LEVEL, ABOVE };
    ULONG Buffer[32], Creator, Asked, Highest, Length;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status, Expected;
    HANDLE Token, Copy;

    Status = NtQueryInformationToken(ProcessToken, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Highest = *RtlSubAuthoritySid(((PTOKEN_MANDATORY_LABEL)Buffer)->Label.Sid, 0);

    for (Creator = 0; Creator < RTL_NUMBER_OF(Levels); Creator++)
    {
        if (Levels[Creator] > Highest)
        {
            skip("The process cannot make a token of level 0x%lx\n", Levels[Creator]);
            continue;
        }
        Token = CreateClient(Levels[Creator]);
        Enable(Token, SE_RELABEL_PRIVILEGE, FALSE);
        for (Asked = 0; Asked <= RTL_NUMBER_OF(Levels); Asked++)
        {
            Expected = STATUS_SUCCESS;
            BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), 0);
            if (Asked < RTL_NUMBER_OF(Levels))
            {
                const TEST_ACE Ace = LABEL(0, Levels[Asked]);

                BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), 1);
                AddTestAce((PACL)Buffer, &Ace);
                if (Asked > Creator) Expected = STATUS_PRIVILEGE_NOT_HELD;
            }
            InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
            Copy = NULL;
            Wear(Token);
            Status = NtDuplicateToken(ProcessToken, TOKEN_QUERY, &Attributes, FALSE, TokenPrimary, &Copy);
            Wear(NULL);
            ok(Status == Expected, "level 0x%lx, label %lu: 0x%lx, not 0x%lx\n", Levels[Creator], Asked, Status, Expected);
            if (Copy) NtClose(Copy);
        }
        NtClose(Token);
    }
}

START_TEST(CreatorSacl)
{
    NTSTATUS Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &ProcessToken);

    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    if (!Enable(ProcessToken, SE_RELABEL_PRIVILEGE, TRUE))
        trace("The process does not hold the privilege to relabel\n");
    Enable(ProcessToken, SE_SECURITY_PRIVILEGE, TRUE);
    Client = CreateClient(OWN_LEVEL);
    TestNamed();
    TestInherited();
    TestToken();
    NtClose(Client);
    NtClose(ProcessToken);
}
