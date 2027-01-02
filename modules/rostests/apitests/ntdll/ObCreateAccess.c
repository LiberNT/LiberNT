/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access a directory must grant before a name is created in it
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

#define BASE_ACCESS (DIRECTORY_QUERY | DIRECTORY_TRAVERSE | READ_CONTROL | WRITE_DAC | DELETE)

static PSID World;

static
NTSTATUS
MakeDirectory(
    _Out_ PHANDLE Directory,
    _In_opt_ HANDLE Root,
    _In_opt_ PCWSTR Name,
    _In_ ACCESS_MASK Granted)
{
    ULONG AclBuffer[64 / sizeof(ULONG)];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String;

    RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, Granted, World);
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);

    if (Name != NULL) RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, Name ? &String : NULL, OBJ_CASE_INSENSITIVE, Root, &Descriptor);
    *Directory = NULL;
    return NtCreateDirectoryObject(Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
}

static
NTSTATUS
CreateEventIn(
    _In_ HANDLE Root,
    _In_ PCWSTR Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String;
    HANDLE Event;
    NTSTATUS Status;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, &ObjectAttributes, NotificationEvent, FALSE);
    if (NT_SUCCESS(Status)) NtClose(Event);
    return Status;
}

static
NTSTATUS
CreateSubdirectoryIn(
    _In_ HANDLE Root,
    _In_ PCWSTR Name)
{
    HANDLE Directory;
    NTSTATUS Status;

    Status = MakeDirectory(&Directory, Root, Name, BASE_ACCESS);
    if (NT_SUCCESS(Status)) NtClose(Directory);
    return Status;
}

static
VOID
TestCreateRights(VOID)
{
    HANDLE Directory;
    NTSTATUS Status;

    Status = MakeDirectory(&Directory, NULL, NULL, BASE_ACCESS);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_hex(CreateEventIn(Directory, L"Event"), STATUS_ACCESS_DENIED);
        ok_hex(CreateSubdirectoryIn(Directory, L"Sub"), STATUS_ACCESS_DENIED);
        NtClose(Directory);
    }

    Status = MakeDirectory(&Directory, NULL, NULL, BASE_ACCESS | DIRECTORY_CREATE_OBJECT);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_hex(CreateEventIn(Directory, L"Event"), STATUS_SUCCESS);
        ok_hex(CreateSubdirectoryIn(Directory, L"Sub"), STATUS_ACCESS_DENIED);
        NtClose(Directory);
    }

    Status = MakeDirectory(&Directory, NULL, NULL, BASE_ACCESS | DIRECTORY_CREATE_SUBDIRECTORY);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_hex(CreateEventIn(Directory, L"Event"), STATUS_ACCESS_DENIED);
        ok_hex(CreateSubdirectoryIn(Directory, L"Sub"), STATUS_SUCCESS);
        NtClose(Directory);
    }
}

static
NTSTATUS
SetChangeNotifyPrivilege(
    _In_ HANDLE Token,
    _In_ BOOLEAN Enable)
{
    TOKEN_PRIVILEGES Privileges;

    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Luid.LowPart = SE_CHANGE_NOTIFY_PRIVILEGE;
    Privileges.Privileges[0].Luid.HighPart = 0;
    Privileges.Privileges[0].Attributes = Enable ? SE_PRIVILEGE_ENABLED : 0;
    return NtAdjustPrivilegesToken(Token, FALSE, &Privileges, 0, NULL, NULL);
}

static
NTSTATUS
CreateEventAs(
    _In_ HANDLE Token,
    _In_ HANDLE Root,
    _In_ PCWSTR Name)
{
    HANDLE NoToken = NULL;
    NTSTATUS Status;

    Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
    ok_hex(Status, STATUS_SUCCESS);
    Status = CreateEventIn(Root, Name);
    NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));
    return Status;
}

static
NTSTATUS
OpenEventAs(
    _In_ HANDLE Token,
    _In_ HANDLE Root,
    _In_ PCWSTR Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String;
    HANDLE NoToken = NULL;
    HANDLE Event;
    NTSTATUS Status;

    Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
    ok_hex(Status, STATUS_SUCCESS);
    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    Status = NtOpenEvent(&Event, EVENT_QUERY_STATE, &ObjectAttributes);
    if (NT_SUCCESS(Status)) NtClose(Event);
    NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));
    return Status;
}

static
VOID
TestTraverse(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Qos;
    HANDLE ProcessToken, Token, Directory, Mid, Sub;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &ProcessToken);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = SecurityImpersonation;
    Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
    Qos.EffectiveOnly = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(ProcessToken);
    if (!NT_SUCCESS(Status)) return;

    ok_hex(SetChangeNotifyPrivilege(Token, FALSE), STATUS_SUCCESS);

    Status = MakeDirectory(&Directory, NULL, NULL, BASE_ACCESS | DIRECTORY_CREATE_SUBDIRECTORY);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = MakeDirectory(&Mid, Directory, L"Mid",
                               DIRECTORY_CREATE_SUBDIRECTORY | DIRECTORY_QUERY | READ_CONTROL | WRITE_DAC | DELETE);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = MakeDirectory(&Sub, Mid, L"Sub",
                                   DIRECTORY_CREATE_OBJECT | DIRECTORY_QUERY | READ_CONTROL | WRITE_DAC | DELETE);
            ok_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok_hex(CreateEventAs(Token, Mid, L"Sub\\Event"), STATUS_ACCESS_DENIED);
                ok_hex(OpenEventAs(Token, Mid, L"Sub\\Event"), STATUS_ACCESS_DENIED);
                ok_hex(CreateEventAs(Token, Directory, L"Mid\\Sub\\Event"), STATUS_ACCESS_DENIED);
                ok_hex(CreateEventAs(Token, Sub, L"Event"), STATUS_SUCCESS);

                ok_hex(SetChangeNotifyPrivilege(Token, TRUE), STATUS_SUCCESS);
                ok_hex(CreateEventAs(Token, Directory, L"Mid\\Sub\\Event"), STATUS_SUCCESS);
                NtClose(Sub);
            }
            NtClose(Mid);
        }
        NtClose(Directory);
    }

    NtClose(Token);
}

static
ACCESS_MASK
GrantedAccess(
    _In_ HANDLE Handle)
{
    OBJECT_BASIC_INFORMATION Basic;

    RtlZeroMemory(&Basic, sizeof(Basic));
    ok_hex(NtQueryObject(Handle, ObjectBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
    return Basic.GrantedAccess;
}

static
VOID
CheckEvent(
    _In_ ACCESS_MASK Access,
    _In_opt_ PCWSTR Name,
    _In_ NTSTATUS Expected,
    _In_ ACCESS_MASK Granted)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String;
    HANDLE Event = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, Name ? &String : NULL, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateEvent(&Event, Access, &ObjectAttributes, NotificationEvent, FALSE);
    ok(Status == Expected, "Access 0x%lx, name %S: 0x%lx, expected 0x%lx\n", Access, Name ? Name : L"none", Status, Expected);
    if (NT_SUCCESS(Status))
    {
        ok_hex(GrantedAccess(Event), Granted);
        NtClose(Event);
    }
    else
    {
        ok_ptr(Event, NULL);
    }
}

/* The process holds the privilege, but a client that may only be identified does not lend its own */
static
VOID
TestIdentification(VOID)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Qos;
    HANDLE ProcessToken, Token, Job, NoToken = NULL;
    SECURITY_IMPERSONATION_LEVEL Level;
    NTSTATUS Status, Created;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &ProcessToken);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    for (Level = SecurityIdentification; Level <= SecurityImpersonation; Level++)
    {
        Qos.Length = sizeof(Qos);
        Qos.ImpersonationLevel = Level;
        Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
        Qos.EffectiveOnly = FALSE;
        InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
        ObjectAttributes.SecurityQualityOfService = &Qos;
        Status = NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Token);
        ok_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) break;

        Job = NULL;
        Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
        Created = NtCreateJobObject(&Job, JOB_OBJECT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL);
        NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));
        ok_hex(Status, STATUS_SUCCESS);
        ok_hex(Created, Level < SecurityImpersonation ? STATUS_PRIVILEGE_NOT_HELD : STATUS_SUCCESS);
        if (NT_SUCCESS(Created)) NtClose(Job);
        NtClose(Token);
    }
    NtClose(ProcessToken);
}

/* A system ACL that audits makes its creator ask for the access to it */
static
VOID
CheckAudited(
    _In_opt_ PCWSTR Name,
    _In_ NTSTATUS Expected)
{
    ULONG AclBuffer[64 / sizeof(ULONG)];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING String;
    HANDLE Event = NULL;
    NTSTATUS Status;

    RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    ok_hex(RtlAddAuditAccessAce(Acl, ACL_REVISION, EVENT_MODIFY_STATE, World, TRUE, FALSE), STATUS_SUCCESS);
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetSaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);
    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, Name ? &String : NULL, OBJ_CASE_INSENSITIVE, NULL, &Descriptor);
    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, &ObjectAttributes, NotificationEvent, FALSE);
    ok(Status == Expected, "Name %S: 0x%lx, expected 0x%lx\n", Name ? Name : L"none", Status, Expected);
    if (NT_SUCCESS(Status))
    {
        ok_hex(GrantedAccess(Event), EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
        NtClose(Event);
    }
}

/*
 * The creator of an object that is secured, by a name, a descriptor or its type, needs the privilege for the audit list.
 * Nothing is checked for one that is not.
 */
static
VOID
TestSystemSecurity(VOID)
{
    static const WCHAR Name[] = L"\\BaseNamedObjects\\ObCreateAccessAudit";
    OBJECT_ATTRIBUTES ObjectAttributes;
    LARGE_INTEGER Size;
    SECURITY_DESCRIPTOR Descriptor;
    UNICODE_STRING String;
    HANDLE Handle;
    BOOLEAN Before, Unused;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, FALSE, FALSE, &Before);
    if (!NT_SUCCESS(Status)) Before = FALSE;

    CheckEvent(EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL, STATUS_SUCCESS, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
    CheckEvent(ACCESS_SYSTEM_SECURITY | 0x8000, NULL, STATUS_SUCCESS, ACCESS_SYSTEM_SECURITY);
    CheckEvent(MAXIMUM_ALLOWED | ACCESS_SYSTEM_SECURITY, NULL, STATUS_SUCCESS, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
    CheckEvent(EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, Name, STATUS_PRIVILEGE_NOT_HELD, 0);
    CheckEvent(MAXIMUM_ALLOWED | ACCESS_SYSTEM_SECURITY, Name, STATUS_PRIVILEGE_NOT_HELD, 0);
    CheckEvent(MAXIMUM_ALLOWED, Name, STATUS_SUCCESS, EVENT_ALL_ACCESS);

    /* Nothing is left of the object that was refused */
    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&ObjectAttributes, &String, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenEvent(&Handle, EVENT_QUERY_STATE, &ObjectAttributes);
    ok_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    if (NT_SUCCESS(Status)) NtClose(Handle);

    /* The privilege is asked for before the name is looked up */
    Status = NtCreateEvent(&Handle, EVENT_ALL_ACCESS, &ObjectAttributes, NotificationEvent, FALSE);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckEvent(EVENT_ALL_ACCESS, Name, STATUS_OBJECT_NAME_COLLISION, 0);
        CheckEvent(EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, Name, STATUS_PRIVILEGE_NOT_HELD, 0);
        NtClose(Handle);
    }
    CheckAudited(Name, STATUS_PRIVILEGE_NOT_HELD);
    CheckAudited(NULL, STATUS_PRIVILEGE_NOT_HELD);

    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, &Descriptor);
    Handle = NULL;
    ok_hex(NtCreateEvent(&Handle, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, &ObjectAttributes, NotificationEvent, FALSE),
           STATUS_PRIVILEGE_NOT_HELD);
    ok_ptr(Handle, NULL);
    ok_hex(NtCreateDirectoryObject(&Handle, DIRECTORY_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL), STATUS_PRIVILEGE_NOT_HELD);
    ok_ptr(Handle, NULL);
    ok_hex(NtCreateJobObject(&Handle, JOB_OBJECT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL), STATUS_PRIVILEGE_NOT_HELD);
    ok_ptr(Handle, NULL);
    Size.QuadPart = 0x1000;
    Status = NtCreateSection(&Handle, SECTION_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL, &Size, PAGE_READWRITE, SEC_COMMIT, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) NtClose(Handle);

    Status = RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, TRUE, FALSE, &Unused);
    if (!NT_SUCCESS(Status))
    {
        skip("The security privilege is not held\n");
        return;
    }
    CheckEvent(EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, Name, STATUS_SUCCESS, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
    CheckEvent(MAXIMUM_ALLOWED, Name, STATUS_SUCCESS, EVENT_ALL_ACCESS);
    CheckEvent(MAXIMUM_ALLOWED | ACCESS_SYSTEM_SECURITY, Name, STATUS_SUCCESS, EVENT_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
    Handle = NULL;
    Status = NtCreateDirectoryObject(&Handle, DIRECTORY_ALL_ACCESS | ACCESS_SYSTEM_SECURITY, NULL);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_hex(GrantedAccess(Handle), DIRECTORY_ALL_ACCESS | ACCESS_SYSTEM_SECURITY);
        NtClose(Handle);
    }
    CheckAudited(Name, STATUS_SUCCESS);
    CheckAudited(NULL, STATUS_SUCCESS);
    TestIdentification();
    RtlAdjustPrivilege(SE_SECURITY_PRIVILEGE, Before, FALSE, &Unused);
}

START_TEST(ObCreateAccess)
{
    SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    NTSTATUS Status;

    Status = RtlAllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    TestCreateRights();
    TestTraverse();
    TestSystemSecurity();

    RtlFreeSid(World);
}
