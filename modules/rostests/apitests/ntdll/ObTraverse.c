/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Traverse checking when an object below a directory is opened
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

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
OpenWithImpersonation(
    _In_opt_ HANDLE Token,
    _In_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE NoToken = NULL;
    HANDLE Event;
    NTSTATUS Status;

    if (Token != NULL)
    {
        Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
        ok_hex(Status, STATUS_SUCCESS);
    }

    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenEvent(&Event, EVENT_QUERY_STATE, &ObjectAttributes);
    if (NT_SUCCESS(Status))
        NtClose(Event);

    if (Token != NULL)
        NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));

    return Status;
}

static
VOID
CheckTraverse(
    _In_ PUNICODE_STRING EventName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Qos;
    HANDLE ProcessToken, Token;
    NTSTATUS Status;

    /* With SeChangeNotifyPrivilege enabled the directory is passed without a check */
    ok_hex(OpenWithImpersonation(NULL, EventName), STATUS_SUCCESS);

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE, &ProcessToken);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = SecurityImpersonation;
    Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
    Qos.EffectiveOnly = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(ProcessToken, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(ProcessToken);
    if (!NT_SUCCESS(Status))
        return;

    /* The same subject without the privilege is held to the directory's DACL */
    ok_hex(SetChangeNotifyPrivilege(Token, FALSE), STATUS_SUCCESS);
    ok_hex(OpenWithImpersonation(Token, EventName), STATUS_ACCESS_DENIED);

    ok_hex(SetChangeNotifyPrivilege(Token, TRUE), STATUS_SUCCESS);
    ok_hex(OpenWithImpersonation(Token, EventName), STATUS_SUCCESS);

    NtClose(Token);
}

/* The caller's token with only Everyone and the logon type groups left, and no way past a directory's DACL */
static
HANDLE
CreateEveryoneToken(VOID)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    ULONG UserBuffer[(sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE) / sizeof(ULONG) + 1];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    struct
    {
        TOKEN_GROUPS Groups;
        SID_AND_ATTRIBUTES More[1];
    } Disable;
    TOKEN_PRIVILEGES Delete;
    OBJECT_ATTRIBUTES ObjectAttributes;
    SECURITY_QUALITY_OF_SERVICE Qos;
    HANDLE ProcessToken, Filtered = NULL, Token = NULL;
    PSID Administrators = NULL;
    ULONG Length;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &ProcessToken);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;

    Status = NtQueryInformationToken(ProcessToken, TokenUser, User, sizeof(UserBuffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Status = RtlAllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                             0, 0, 0, 0, 0, 0, &Administrators);
    if (NT_SUCCESS(Status))
    {
        Disable.Groups.GroupCount = 2;
        Disable.Groups.Groups[0].Sid = User->User.Sid;
        Disable.Groups.Groups[0].Attributes = 0;
        Disable.More[0].Sid = Administrators;
        Disable.More[0].Attributes = 0;
        Delete.PrivilegeCount = 1;
        Delete.Privileges[0].Luid.LowPart = SE_CHANGE_NOTIFY_PRIVILEGE;
        Delete.Privileges[0].Luid.HighPart = 0;
        Delete.Privileges[0].Attributes = 0;
        Status = NtFilterToken(ProcessToken, 0, &Disable.Groups, &Delete, NULL, &Filtered);
        ok_hex(Status, STATUS_SUCCESS);
        RtlFreeSid(Administrators);
    }
    NtClose(ProcessToken);
    if (Filtered == NULL)
        return NULL;

    Qos.Length = sizeof(Qos);
    Qos.ImpersonationLevel = SecurityImpersonation;
    Qos.ContextTrackingMode = SECURITY_STATIC_TRACKING;
    Qos.EffectiveOnly = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    ObjectAttributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(Filtered, TOKEN_ALL_ACCESS, &ObjectAttributes, FALSE, TokenImpersonation, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(Filtered);
    return NT_SUCCESS(Status) ? Token : NULL;
}

/* Every directory on the way to the system directory lets Everyone through; the one of a disk does not */
static
VOID
CheckSystemRootPath(VOID)
{
    static const struct
    {
        PCWSTR Path;
        NTSTATUS Status;
    } Directories[] =
    {
        { L"\\Device", STATUS_SUCCESS },
        { L"\\ArcName", STATUS_SUCCESS },
        { L"\\Device\\Harddisk0", STATUS_ACCESS_DENIED },
    };
    static const WCHAR DiskPrefix[] = L"\\Device\\Harddisk";
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name, Target;
    WCHAR Link[MAX_PATH] = L"\\SystemRoot", TargetBuffer[MAX_PATH];
    HANDLE Handle, Token, NoToken = NULL;
    PWCHAR End;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < 8; i++)
    {
        /* The volume's own name ends the walk; \\Device\\HarddiskN\\ is a directory of the object manager */
        ok(_wcsnicmp(Link, DiskPrefix, RTL_NUMBER_OF(DiskPrefix) - 1) || !iswdigit(Link[RTL_NUMBER_OF(DiskPrefix) - 1]),
           "The system directory is reached through %S\n", Link);

        RtlInitUnicodeString(&Name, Link);
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
        if (!NT_SUCCESS(Status))
        {
            End = wcsrchr(Link, L'\\');
            if (End == NULL || End == Link)
                break;
            *End = UNICODE_NULL;
            continue;
        }
        RtlInitEmptyUnicodeString(&Target, TargetBuffer, sizeof(TargetBuffer) - sizeof(WCHAR));
        Status = NtQuerySymbolicLinkObject(Handle, &Target, NULL);
        ok_hex(Status, STATUS_SUCCESS);
        NtClose(Handle);
        if (!NT_SUCCESS(Status))
            break;
        TargetBuffer[Target.Length / sizeof(WCHAR)] = UNICODE_NULL;
        trace("%S -> %S\n", Link, TargetBuffer);
        StringCbCopyW(Link, sizeof(Link), TargetBuffer);
    }

    Token = CreateEveryoneToken();
    if (Token == NULL)
        return;

    for (i = 0; i < RTL_NUMBER_OF(Directories); i++)
    {
        RtlInitUnicodeString(&Name, Directories[i].Path);
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
        ok_hex(Status, STATUS_SUCCESS);
        Status = NtOpenDirectoryObject(&Handle, DIRECTORY_TRAVERSE, &ObjectAttributes);
        NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &NoToken, sizeof(NoToken));
        ok(Status == Directories[i].Status, "%S: 0x%lx\n", Directories[i].Path, Status);
        if (NT_SUCCESS(Status))
            NtClose(Handle);
    }

    NtClose(Token);
}

START_TEST(ObTraverse)
{
    SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    ULONG AclBuffer[64 / sizeof(ULONG)];
    PACL Acl = (PACL)AclBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING DirectoryName, EventName;
    WCHAR DirectoryBuffer[96], EventBuffer[112];
    PSID World = NULL;
    HANDLE Directory, Event;
    NTSTATUS Status;

    CheckSystemRootPath();

    Status = RtlAllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    /* Everyone may create and list, but nobody is granted traversal */
    RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION,
                           DIRECTORY_CREATE_OBJECT | DIRECTORY_QUERY | READ_CONTROL | WRITE_DAC | DELETE,
                           World);
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);

    StringCbPrintfW(DirectoryBuffer, sizeof(DirectoryBuffer), L"\\BaseNamedObjects\\ObTraverse%lu",
                    HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess));
    StringCbPrintfW(EventBuffer, sizeof(EventBuffer), L"%s\\Event", DirectoryBuffer);
    RtlInitUnicodeString(&DirectoryName, DirectoryBuffer);
    RtlInitUnicodeString(&EventName, EventBuffer);

    InitializeObjectAttributes(&ObjectAttributes, &DirectoryName, OBJ_CASE_INSENSITIVE, NULL, &Descriptor);
    Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, &EventName, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, &ObjectAttributes, NotificationEvent, FALSE);
        ok_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            CheckTraverse(&EventName);
            NtClose(Event);
        }
        NtClose(Directory);
    }

    RtlFreeSid(World);
}
