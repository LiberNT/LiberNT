/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A client that may only be identified lends none of its privileges to the thread that wears its token
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const ULONG Needed[] =
{
    SE_LOCK_MEMORY_PRIVILEGE, SE_TCB_PRIVILEGE, SE_SECURITY_PRIVILEGE, SE_TAKE_OWNERSHIP_PRIVILEGE,
    SE_INC_BASE_PRIORITY_PRIVILEGE, SE_CREATE_PERMANENT_PRIVILEGE, SE_RESTORE_PRIVILEGE, SE_DEBUG_PRIVILEGE,
    SE_AUDIT_PRIVILEGE
};
static HANDLE ProcessToken, Event, Job;
static BOOLEAN HasRelabel;

static NTSTATUS SetPrivilege(HANDLE Token, ULONG Privilege, ULONG Attributes)
{
    TOKEN_PRIVILEGES Privileges = { 1, { { { Privilege, 0 }, Attributes } } };

    return NtAdjustPrivilegesToken(Token, FALSE, &Privileges, 0, NULL, NULL);
}

static HANDLE CreateClient(SECURITY_IMPERSONATION_LEVEL Level)
{
    SECURITY_QUALITY_OF_SERVICE Qos = { sizeof(Qos), Level, SECURITY_STATIC_TRACKING, FALSE };
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Token = NULL;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    ok_hex(NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &Attributes, FALSE, TokenImpersonation, &Token), STATUS_SUCCESS);
    return Token;
}

static NTSTATUS Wear(HANDLE Token)
{
    return NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
}

static NTSTATUS SetProcessClass(UCHAR Class)
{
    PROCESS_PRIORITY_CLASS Priority = { FALSE, Class };

    return NtSetInformationProcess(NtCurrentProcess(), ProcessPriorityClass, &Priority, sizeof(Priority));
}

static NTSTATUS SetThreadPriorityValue(KPRIORITY Priority)
{
    return NtSetInformationThread(NtCurrentThread(), ThreadPriority, &Priority, sizeof(Priority));
}

static NTSTATUS SetJobSchedulingClass(ULONG Class)
{
    JOBOBJECT_BASIC_LIMIT_INFORMATION Limits = { 0 };

    Limits.LimitFlags = JOB_OBJECT_LIMIT_SCHEDULING_CLASS;
    Limits.SchedulingClass = Class;
    return NtSetInformationJobObject(Job, JobObjectBasicLimitInformation, &Limits, sizeof(Limits));
}

static NTSTATUS LockSystemPage(void)
{
    static ULONG Page;
    PVOID Base = &Page;
    SIZE_T Size = sizeof(Page);
    NTSTATUS Status = NtLockVirtualMemory(NtCurrentProcess(), &Base, &Size, MAP_SYSTEM);

    if (NT_SUCCESS(Status))
        NtUnlockVirtualMemory(NtCurrentProcess(), &Base, &Size, MAP_SYSTEM);
    return Status;
}

static NTSTATUS ReadAuditPolicy(void)
{
    UCHAR Policy[64];
    ULONG Length;

    return NtQueryInformationToken(ProcessToken, TokenAuditPolicy, Policy, sizeof(Policy), &Length);
}

static NTSTATUS OpenOwnProcess(void)
{
    CLIENT_ID ClientId = { NtCurrentTeb()->ClientId.UniqueProcess, NULL };
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Process;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Status = NtOpenProcess(&Process, PROCESS_ALL_ACCESS, &Attributes, &ClientId);
    if (NT_SUCCESS(Status))
        NtClose(Process);
    return Status;
}

static NTSTATUS CreateOwnedEvent(PSID Owner)
{
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Handle;
    NTSTATUS Status;

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, Owner, FALSE);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    Status = NtCreateEvent(&Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
    return Status;
}

static NTSTATUS ChangeEventOwner(PSID Owner)
{
    SECURITY_DESCRIPTOR Descriptor;

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, Owner, FALSE);
    return NtSetSecurityObject(Event, OWNER_SECURITY_INFORMATION, &Descriptor);
}

static NTSTATUS WriteAudit(HANDLE Client)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ImpersonationPrivilege");
    PRIVILEGE_SET Privileges = { 1, 0, { { { SE_TCB_PRIVILEGE, 0 }, 0 } } };

    return NtPrivilegedServiceAuditAlarm(&Name, &Name, Client, &Privileges, TRUE);
}

/* What the client itself is asked for: its token says which privileges it has */
static void TestClient(HANDLE Client, NTSTATUS Expected)
{
    PRIVILEGE_SET Set = { 1, PRIVILEGE_SET_ALL_NECESSARY, { { { SE_TCB_PRIVILEGE, 0 }, 0 } } };
    BOOLEAN Holds = 0x55;

    ok_hex(NtPrivilegeCheck(Client, &Set, &Holds), Expected);
    ok_int(Holds, NT_SUCCESS(Expected) ? TRUE : 0x55);
    ok_hex(Set.Privilege[0].Attributes, NT_SUCCESS(Expected) ? SE_PRIVILEGE_USED_FOR_ACCESS : 0);
}

static void TestLevel(SECURITY_IMPERSONATION_LEVEL Level)
{
    static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    const BOOLEAN Lends = Level >= SecurityImpersonation;
    const NTSTATUS Expected = Lends ? STATUS_SUCCESS : STATUS_PRIVILEGE_NOT_HELD;
    HANDLE Client = CreateClient(Level);
    ULONG_PTR UserBuffer[(sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE) / sizeof(ULONG_PTR) + 1];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    NTSTATUS Status[15];
    ULONG Length;

    TestClient(Client, Level >= SecurityIdentification ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL);

    ok_hex(NtQueryInformationToken(ProcessToken, TokenUser, User, sizeof(UserBuffer), &Length), STATUS_SUCCESS);

    /* The checks of the test itself are made after the thread has taken the token off */
    Status[0] = Wear(Client);
    Status[1] = SetProcessClass(PROCESS_PRIORITY_CLASS_REALTIME);
    Status[2] = SetThreadPriorityValue(LOW_REALTIME_PRIORITY);
    Status[3] = SetJobSchedulingClass(7);
    Status[4] = NtMakePermanentObject(Event);
    Status[5] = LockSystemPage();
    Status[6] = ReadAuditPolicy();
    Status[7] = OpenOwnProcess();
    Status[8] = CreateOwnedEvent(&World);
    Status[9] = WriteAudit(Client);
    Status[10] = SetProcessClass(PROCESS_PRIORITY_CLASS_HIGH);
    Status[11] = CreateOwnedEvent(User->User.Sid);
    Status[12] = ChangeEventOwner(User->User.Sid);
    Status[13] = ChangeEventOwner(&World);
    Status[14] = Wear(NULL);

    winetest_push_context("level %d", Level);
    ok_hex(Status[0], STATUS_SUCCESS);
    ok_hex(Status[1], Expected);
    ok_hex(Status[2], Expected);
    ok_hex(Status[3], Expected);
    ok_hex(Status[4], Expected);
    ok_hex(Status[5], Expected);
    ok_hex(Status[6], Expected);
    ok_hex(Status[7], Lends ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL);
    ok_hex(Status[8], Lends ? STATUS_SUCCESS : STATUS_INVALID_OWNER);
    ok_hex(Status[9], Level >= SecurityIdentification ? STATUS_SUCCESS : STATUS_BAD_IMPERSONATION_LEVEL);
    ok_hex(Status[10], STATUS_SUCCESS);
    /* A new object may belong to the process while the client may only be identified */
    ok_hex(Status[11], Level >= SecurityIdentification ? STATUS_SUCCESS : STATUS_INVALID_OWNER);
    ok_hex(Status[12], Lends ? STATUS_SUCCESS : STATUS_INVALID_OWNER);
    ok_hex(Status[13], Lends ? STATUS_SUCCESS : STATUS_INVALID_OWNER);
    ok_hex(Status[14], STATUS_SUCCESS);
    winetest_pop_context();

    NtMakeTemporaryObject(Event);
    SetProcessClass(PROCESS_PRIORITY_CLASS_NORMAL);
    SetThreadPriorityValue(8);
    NtClose(Client);
}

/* The default list is the client's at every level, the default owner and group are the process' at identification level */
static void TestDefaults(SECURITY_IMPERSONATION_LEVEL Level)
{
    static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    static const ULONG Admins[] = { 0x201, 0x05000000, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS };
    ULONG_PTR UserBuffer[16], OwnerBuffer[16], GroupBuffer[16], ListBuffer[8], Buffer[64];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    PTOKEN_OWNER Owner = (PTOKEN_OWNER)OwnerBuffer;
    PTOKEN_PRIMARY_GROUP Group = (PTOKEN_PRIMARY_GROUP)GroupBuffer;
    HANDLE Client = CreateClient(Level), Handle = NULL;
    TOKEN_OWNER ClientOwner;
    TOKEN_PRIMARY_GROUP ClientGroup = { &World };
    TOKEN_DEFAULT_DACL ClientList = { (PACL)ListBuffer };
    BOOLEAN IsServer = Level == SecurityIdentification, Present, Defaulted;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;
    ULONG Length;
    PACL List;
    PSID Sid;

    winetest_push_context("defaults, level %d", Level);
    ok_hex(NtQueryInformationToken(ProcessToken, TokenUser, User, sizeof(UserBuffer), &Length), STATUS_SUCCESS);
    ok_hex(NtQueryInformationToken(ProcessToken, TokenOwner, Owner, sizeof(OwnerBuffer), &Length), STATUS_SUCCESS);
    ok_hex(NtQueryInformationToken(ProcessToken, TokenPrimaryGroup, Group, sizeof(GroupBuffer), &Length), STATUS_SUCCESS);

    ClientOwner.Owner = RtlEqualSid(Owner->Owner, User->User.Sid) ? (PSID)Admins : User->User.Sid;
    RtlCreateAcl((PACL)ListBuffer, sizeof(ListBuffer), ACL_REVISION);
    RtlAddAccessAllowedAce((PACL)ListBuffer, ACL_REVISION, EVENT_ALL_ACCESS, &World);
    ok_hex(NtSetInformationToken(Client, TokenOwner, &ClientOwner, sizeof(ClientOwner)), STATUS_SUCCESS);
    ok_hex(NtSetInformationToken(Client, TokenPrimaryGroup, &ClientGroup, sizeof(ClientGroup)), STATUS_SUCCESS);
    ok_hex(NtSetInformationToken(Client, TokenDefaultDacl, &ClientList, sizeof(ClientList)), STATUS_SUCCESS);

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    Wear(Client);
    Status = NtCreateEvent(&Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE);
    Wear(NULL);
    ok_hex(Status, STATUS_SUCCESS);

    if (NT_SUCCESS(Status))
    {
        Status = NtQuerySecurityObject(Handle, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                       DACL_SECURITY_INFORMATION, Buffer, sizeof(Buffer), &Length);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            RtlGetOwnerSecurityDescriptor(Buffer, &Sid, &Defaulted);
            ok(RtlEqualSid(Sid, IsServer ? Owner->Owner : ClientOwner.Owner), "Wrong owner\n");
            RtlGetGroupSecurityDescriptor(Buffer, &Sid, &Defaulted);
            ok(RtlEqualSid(Sid, IsServer ? Group->PrimaryGroup : &World), "Wrong group\n");
            RtlGetDaclSecurityDescriptor(Buffer, &Present, &List, &Defaulted);
            ok(Present && List && List->AceCount == 1, "Wrong list\n");
        }
        NtClose(Handle);
    }
    NtClose(Client);
    winetest_pop_context();
}

/* Either of two privileges is enough to take ownership, and the answer names the one that was used */
static void TestOwnership(void)
{
    static const ULONG Used[][2] =
    {
        { SE_TAKE_OWNERSHIP_PRIVILEGE, 0 }, { SE_RELABEL_PRIVILEGE, 0 },
        { SE_TAKE_OWNERSHIP_PRIVILEGE, SE_SECURITY_PRIVILEGE }, { SE_SECURITY_PRIVILEGE, SE_RELABEL_PRIVILEGE },
        { 0, 0 }, { SE_SECURITY_PRIVILEGE, 0 }
    };
    static const ULONG All[] = { SE_TAKE_OWNERSHIP_PRIVILEGE, SE_RELABEL_PRIVILEGE, SE_SECURITY_PRIVILEGE };
    static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { SECURITY_WORLD_RID } };
    GENERIC_MAPPING Mapping = { READ_CONTROL, WRITE_DAC, SYNCHRONIZE, STANDARD_RIGHTS_ALL };
    ULONG AclBuffer[16], Buffer[32], Length;
    PPRIVILEGE_SET Set = (PPRIVILEGE_SET)Buffer;
    SECURITY_DESCRIPTOR Descriptor;
    ACCESS_MASK Desired, Granted;
    NTSTATUS Status, Access;
    HANDLE Client;
    ULONG i, k;

    RtlCreateAcl((PACL)AclBuffer, sizeof(AclBuffer), ACL_REVISION);
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, &World, FALSE);
    RtlSetGroupSecurityDescriptor(&Descriptor, &World, FALSE);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, (PACL)AclBuffer, FALSE);

    for (i = 0; i < RTL_NUMBER_OF(Used); i++)
    {
        if (!HasRelabel && (Used[i][0] == SE_RELABEL_PRIVILEGE || Used[i][1] == SE_RELABEL_PRIVILEGE))
            continue;

        winetest_push_context("ownership %lu", i);
        Client = CreateClient(SecurityIdentification);
        Desired = 0;
        for (k = 0; k < RTL_NUMBER_OF(All); k++)
            SetPrivilege(Client, All[k], (Used[i][0] == All[k] || Used[i][1] == All[k]) ? SE_PRIVILEGE_ENABLED : 0);
        if (i != 5)
            Desired |= WRITE_OWNER;
        if (Used[i][0] == SE_SECURITY_PRIVILEGE || Used[i][1] == SE_SECURITY_PRIVILEGE)
            Desired |= ACCESS_SYSTEM_SECURITY;

        RtlFillMemory(Buffer, sizeof(Buffer), 0x55);
        Length = sizeof(Buffer);
        Granted = 0x55555555;
        Access = 0x55555555;
        Status = NtAccessCheck(&Descriptor, Client, Desired, &Mapping, Set, &Length, &Granted, &Access);
        ok_hex(Status, STATUS_SUCCESS);
        ok_hex(Access, i == 4 ? STATUS_ACCESS_DENIED : STATUS_SUCCESS);
        ok_hex(Granted, i == 4 ? 0 : Desired);
        ok_hex(Set->PrivilegeCount, (Used[i][0] != 0) + (Used[i][1] != 0));
        for (k = 0; k < 2 && Used[i][k] && k < Set->PrivilegeCount; k++)
        {
            ok_hex(Set->Privilege[k].Luid.LowPart, Used[i][k]);
            ok_hex(Set->Privilege[k].Attributes, SE_PRIVILEGE_USED_FOR_ACCESS);
        }
        NtClose(Client);
        winetest_pop_context();
    }
}

START_TEST(ImpersonationPrivilege)
{
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES Attributes;
    SECURITY_IMPERSONATION_LEVEL Level;
    ULONG i;

    if (!NT_SUCCESS(NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &ProcessToken)))
    {
        skip("no access to the own token\n");
        return;
    }
    for (i = 0; i < RTL_NUMBER_OF(Needed); i++)
    {
        if (SetPrivilege(ProcessToken, Needed[i], SE_PRIVILEGE_ENABLED) != STATUS_SUCCESS)
        {
            skip("the process does not have the privilege %lu\n", Needed[i]);
            NtClose(ProcessToken);
            return;
        }
    }

    HasRelabel = SetPrivilege(ProcessToken, SE_RELABEL_PRIVILEGE, SE_PRIVILEGE_ENABLED) == STATUS_SUCCESS;
    if (!HasRelabel)
        skip("the process does not have the relabel privilege\n");

    /* Without a descriptor the event would have no owner to change */
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, &Descriptor);
    ok_hex(NtCreateEvent(&Event, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, FALSE), STATUS_SUCCESS);
    ok_hex(NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS, NULL), STATUS_SUCCESS);

    for (Level = SecurityAnonymous; Level <= SecurityDelegation; Level++)
    {
        TestLevel(Level);
        TestDefaults(Level);
    }
    TestOwnership();

    NtClose(Job);
    NtClose(Event);
    NtClose(ProcessToken);
}
