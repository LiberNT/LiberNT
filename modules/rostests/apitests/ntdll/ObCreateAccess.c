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

START_TEST(ObCreateAccess)
{
    SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    NTSTATUS Status;

    Status = RtlAllocateAndInitializeSid(&WorldAuthority, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &World);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    TestCreateRights();
    TestTraverse();

    RtlFreeSid(World);
}
