/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the system list and the label of a new object, and what a creator needs to name them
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
    SID Sid = { SID_REVISION, 1, { SECURITY_MANDATORY_LABEL_AUTHORITY }, { Level } };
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

/* The level of the first label of an object, 0 without one, and the policy in it */
static ULONG LabelOf(HANDLE Handle, ULONG *Policy)
{
    ULONG Buffer[128], Length, i;
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    PACL Sacl;
    NTSTATUS Status;

    *Policy = 0;
    Status = NtQuerySecurityObject(Handle, LABEL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || !NT_SUCCESS(RtlGetSaclSecurityDescriptor(Buffer, &Present, &Sacl, &Defaulted)) || !Present || !Sacl)
        return 0;
    for (i = 0; i < Sacl->AceCount; i++)
    {
        if (!NT_SUCCESS(RtlGetAce(Sacl, i, (PVOID *)&Ace)) || Ace->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE) continue;
        *Policy = ((PSYSTEM_MANDATORY_LABEL_ACE)Ace)->Mask;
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
    ULONG Policy;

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
        *Label = LabelOf(Handle, &Policy);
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

/* A new token has the label it is asked to have, else one of its creator's level, whatever the level of the token itself is */
static void TestToken(void)
{
    static const ULONG Levels[] = { SECURITY_MANDATORY_LOW_RID, SECURITY_MANDATORY_MEDIUM_RID, OWN_LEVEL, ABOVE };
    ULONG Buffer[32], Creator, Asked, Highest, Length, Label, Policy;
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
                /* The policy of the type is added to the one that is asked for */
                Buffer[3] = SYSTEM_MANDATORY_LABEL_NO_READ_UP;
                if (Asked > Creator) Expected = STATUS_PRIVILEGE_NOT_HELD;
            }
            InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
            Copy = NULL;
            Wear(Token);
            Status = NtDuplicateToken(ProcessToken, TOKEN_QUERY | READ_CONTROL, &Attributes, FALSE, TokenPrimary, &Copy);
            Wear(NULL);
            ok(Status == Expected, "level 0x%lx, label %lu: 0x%lx, not 0x%lx\n", Levels[Creator], Asked, Status, Expected);
            if (!Copy) continue;

            Label = LabelOf(Copy, &Policy);
            ok(Label == Levels[Asked < RTL_NUMBER_OF(Levels) ? Asked : Creator], "level 0x%lx, label %lu: label 0x%lx\n",
               Levels[Creator], Asked, Label);
            ok(Policy == (SYSTEM_MANDATORY_LABEL_NO_WRITE_UP | (Asked < RTL_NUMBER_OF(Levels) ? SYSTEM_MANDATORY_LABEL_NO_READ_UP : 0)),
               "level 0x%lx, label %lu: policy 0x%lx\n", Levels[Creator], Asked, Policy);
            NtClose(Copy);
        }

        /* A job is labelled in the same way */
        InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
        Wear(Token);
        Status = NtCreateJobObject(&Copy, JOB_OBJECT_ALL_ACCESS, &Attributes);
        Wear(NULL);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Label = LabelOf(Copy, &Policy);
            ok(Label == Levels[Creator], "level 0x%lx: job of level 0x%lx\n", Levels[Creator], Label);
            ok(Policy == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, "level 0x%lx: job with policy 0x%lx\n", Levels[Creator], Policy);
            NtClose(Copy);
        }
        NtClose(Token);
    }
}

/* The token of a new process is its creator's like any other, unless the process is given one: then it is the token's own */
static void TestProcessToken(void)
{
    static const ULONG Levels[] = { SECURITY_MANDATORY_LOW_RID, SECURITY_MANDATORY_MEDIUM_RID };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Name[MAX_PATH];
    HANDLE Token, Given, Child;
    ULONG Case, Label, Policy;
    NTSTATUS Status;
    BOOL Made;

    GetModuleFileNameW(NULL, Name, RTL_NUMBER_OF(Name));
    for (Case = 0; Case < 6; Case++)
    {
        const ULONG Worn = Levels[Case & 1], Due = (Case >= 4) ? OWN_LEVEL : (Case >= 2) ? Levels[!(Case & 1)] : Worn;

        Token = CreateClient(Worn);
        Given = CreateClient(Due);
        Wear(Token);
        if (Case >= 2)
            Made = CreateProcessAsUserW(Given, Name, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process);
        else
            Made = CreateProcessW(Name, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process);
        Wear(NULL);
        ok(Made, "case %lu: error %lu\n", Case, GetLastError());
        if (Made)
        {
            Status = NtOpenProcessToken(Process.hProcess, READ_CONTROL, &Child);
            ok_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                Label = LabelOf(Child, &Policy);
                ok(Label == Due, "case %lu: label 0x%lx, not 0x%lx\n", Case, Label, Due);
                ok(Policy == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, "case %lu: policy 0x%lx\n", Case, Policy);
                NtClose(Child);
            }
            TerminateProcess(Process.hProcess, 0);
            NtClose(Process.hThread);
            NtClose(Process.hProcess);
        }
        NtClose(Given);
        NtClose(Token);
    }
}

static void BuildTrustLabel(PSECURITY_DESCRIPTOR Descriptor, ULONG *Buffer, ULONG Flags, ULONG Type, ULONG Level)
{
    const ULONG List[] = { ACL_REVISION | 32 << 16, 1, SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE | Flags << 8 | 24 << 16, READ_CONTROL,
                           0x201, 19u << 24, Type, Level };

    RtlCopyMemory(Buffer, List, sizeof(List));
    RtlCreateSecurityDescriptor(Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetSaclSecurityDescriptor(Descriptor, TRUE, (PACL)Buffer, FALSE);
}

/* How many entries of the system list of an object are of a type */
static ULONG CountEntries(HANDLE Handle, UCHAR Type)
{
    ULONG Buffer[128], Length, i, Count = 0;
    BOOLEAN Present, Defaulted;
    PACE_HEADER Ace;
    PACL Sacl = NULL;
    NTSTATUS Status;

    Status = NtQuerySecurityObject(Handle, SACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION | ATTRIBUTE_SECURITY_INFORMATION |
                                   PROCESS_TRUST_LABEL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || !NT_SUCCESS(RtlGetSaclSecurityDescriptor(Buffer, &Present, &Sacl, &Defaulted)) || !Present || !Sacl)
        return 0;
    for (i = 0; i < Sacl->AceCount; i++)
    {
        if (NT_SUCCESS(RtlGetAce(Sacl, i, (PVOID *)&Ace)) && Ace->AceType == Type) Count++;
    }
    return Count;
}

/* Nobody without a trust level of its own names one, whatever privileges it holds */
static void TestTrustLabel(void)
{
    static const struct { ULONG Flags, Type, Level; } Trust[] =
    {
        { 0, 0, 0 }, { 0, SECURITY_PROCESS_PROTECTION_TYPE_LITE_RID, SECURITY_PROCESS_PROTECTION_LEVEL_APP_RID },
        { 0, SECURITY_PROCESS_PROTECTION_TYPE_FULL_RID, SECURITY_PROCESS_PROTECTION_LEVEL_WINTCB_RID },
        { INHERIT_ONLY_ACE | CONTAINER_INHERIT_ACE, SECURITY_PROCESS_PROTECTION_TYPE_LITE_RID, SECURITY_PROCESS_PROTECTION_LEVEL_APP_RID },
    };
    ULONG Buffer[32], i, Wanted, Kind, Label;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    HANDLE Event;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    for (i = 0; i < RTL_NUMBER_OF(Trust); i++)
    {
        BuildTrustLabel(&Descriptor, Buffer, Trust[i].Flags, Trust[i].Type, Trust[i].Level);
        for (Wanted = 0; Wanted < 4; Wanted++)
        {
            Arm(Wanted);
            for (Kind = AnEvent; Kind <= AFile; Kind++)
            {
                Status = CreateAs(Client, Kind, &Descriptor, &Label);
                ok(Status == STATUS_ACCESS_DENIED, "object %lu, trust label %lu, privileges %lu: 0x%lx\n", Kind, i, Wanted, Status);
            }
        }

        RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
        RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
        Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, &Attributes, NotificationEvent, FALSE);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) continue;

        BuildTrustLabel(&Descriptor, Buffer, Trust[i].Flags, Trust[i].Type, Trust[i].Level);
        Status = NtSetSecurityObject(Event, PROCESS_TRUST_LABEL_SECURITY_INFORMATION, &Descriptor);
        ok_hex(Status, STATUS_ACCESS_DENIED);
        Status = NtSetSecurityObject(Event, SACL_SECURITY_INFORMATION | PROCESS_TRUST_LABEL_SECURITY_INFORMATION, &Descriptor);
        ok_hex(Status, STATUS_ACCESS_DENIED);
        Status = NtSetSecurityObject(Event, SACL_SECURITY_INFORMATION, &Descriptor);
        ok_hex(Status, STATUS_SUCCESS);
        ok_int(CountEntries(Event, SYSTEM_PROCESS_TRUST_LABEL_ACE_TYPE), 0);
        Status = NtQuerySecurityObject(Event, PROCESS_TRUST_LABEL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Label);
        ok_hex(Status, STATUS_SUCCESS);
        ok_hex(((PISECURITY_DESCRIPTOR)Buffer)->Control, SE_SELF_RELATIVE | SE_SACL_PRESENT);
        RtlSetSaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
        Status = NtSetSecurityObject(Event, PROCESS_TRUST_LABEL_SECURITY_INFORMATION, &Descriptor);
        ok_hex(Status, STATUS_ACCESS_DENIED);
        NtClose(Event);
    }
}

/* Whoever sets the audit entries alone sets no label and no attribute, whatever its list says */
static void TestAuditAlone(void)
{
    static const UCHAR Types[] = { SYSTEM_MANDATORY_LABEL_ACE_TYPE, SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE };
    static const TEST_ACE Audit = AUDIT;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    ULONG Buffer[64], Held, Given, i;
    NTSTATUS Status;
    HANDLE Event;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    for (i = 0; i < 9; i++)
    {
        Held = i / 3;
        Given = i % 3;
        BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), Held == 1 ? 5 : Held == 2 ? 8 : 0);
        RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, NULL, FALSE);
        Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, &Attributes, NotificationEvent, FALSE);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) continue;

        BuildDescriptor(&Descriptor, (PACL)Buffer, sizeof(Buffer), Given == 1 ? 5 : Given == 2 ? 8 : 1);
        AddTestAce((PACL)Buffer, &Audit);
        Status = NtSetSecurityObject(Event, SACL_SECURITY_INFORMATION, &Descriptor);
        ok_hex(Status, STATUS_SUCCESS);
        ok(CountEntries(Event, SYSTEM_AUDIT_ACE_TYPE) == 1, "held %lu, given %lu: no audit entry\n", Held, Given);
        ok(CountEntries(Event, Types[0]) == (Held == 1), "held %lu, given %lu: label\n", Held, Given);
        ok(CountEntries(Event, Types[1]) == (Held == 2), "held %lu, given %lu: attribute\n", Held, Given);
        NtClose(Event);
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
    TestProcessToken();
    TestTrustLabel();
    TestAuditAlone();
    NtClose(Client);
    NtClose(ProcessToken);
}
