/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Attributes and directory of named objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static
BOOL
BasepOpenAppContainerObjectDirectory(
    _Out_ PHANDLE Directory)
{
    HANDLE Token;
    ULONG IsAppContainer = 0;
    ULONG Length;
    UCHAR Buffer[sizeof(PSID) + SECURITY_MAX_SID_SIZE];
    PSID PackageSid;
    UNICODE_STRING SidString, DirectoryName, SessionString;
    WCHAR NameBuffer[256], SessionBuffer[16];
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    *Directory = NULL;
    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    if (!NT_SUCCESS(Status)) return FALSE;

    Status = NtQueryInformationToken(Token, TokenIsAppContainer, &IsAppContainer, sizeof(IsAppContainer), &Length);
    if (!NT_SUCCESS(Status) || !IsAppContainer)
    {
        NtClose(Token);
        return FALSE;
    }

    Status = NtQueryInformationToken(Token, TokenAppContainerSid, Buffer, sizeof(Buffer), &Length);
    NtClose(Token);
    if (!NT_SUCCESS(Status)) return FALSE;
    PackageSid = *(PSID*)Buffer;
    if (!PackageSid) return FALSE;

    Status = RtlConvertSidToUnicodeString(&SidString, PackageSid, TRUE);
    if (!NT_SUCCESS(Status)) return FALSE;

    RtlInitEmptyUnicodeString(&SessionString, SessionBuffer, sizeof(SessionBuffer));
    RtlInitEmptyUnicodeString(&DirectoryName, NameBuffer, sizeof(NameBuffer) - sizeof(UNICODE_NULL));
    Status = RtlAppendUnicodeToString(&DirectoryName, L"\\Sessions\\");
    if (NT_SUCCESS(Status)) Status = RtlIntegerToUnicodeString(NtCurrentPeb()->SessionId, 10, &SessionString);
    if (NT_SUCCESS(Status)) Status = RtlAppendUnicodeStringToString(&DirectoryName, &SessionString);
    if (NT_SUCCESS(Status)) Status = RtlAppendUnicodeToString(&DirectoryName, L"\\AppContainerNamedObjects\\");
    if (NT_SUCCESS(Status)) Status = RtlAppendUnicodeStringToString(&DirectoryName, &SidString);
    RtlFreeUnicodeString(&SidString);
    if (!NT_SUCCESS(Status)) return FALSE;
    NameBuffer[DirectoryName.Length / sizeof(WCHAR)] = UNICODE_NULL;
    InitializeObjectAttributes(&ObjectAttributes,
                               &DirectoryName,
                               OBJ_CASE_INSENSITIVE,
                               NULL,
                               NULL);
    Status = NtOpenDirectoryObject(Directory,
                                   DIRECTORY_QUERY | DIRECTORY_TRAVERSE |
                                   DIRECTORY_CREATE_OBJECT | DIRECTORY_CREATE_SUBDIRECTORY,
                                   &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        DPRINT1("BasepOpenAppContainerObjectDirectory: %wZ failed 0x%lx\n", &DirectoryName, Status);
    return NT_SUCCESS(Status);
}

static
BOOLEAN
BasepOpenIsolatedObjectDirectory(
    _Out_ PHANDLE Directory)
{
    UCHAR Buffer[sizeof(TOKEN_BNO_ISOLATION_INFORMATION) + 256 * sizeof(WCHAR)];
    PTOKEN_BNO_ISOLATION_INFORMATION Isolation = (PTOKEN_BNO_ISOLATION_INFORMATION)Buffer;
    UNICODE_STRING Prefix, Name;
    WCHAR NameBuffer[384];
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Token;
    ULONG Length;
    NTSTATUS Status;

    *Directory = NULL;
    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    if (!NT_SUCCESS(Status)) return FALSE;

    Status = NtQueryInformationToken(Token, TokenBnoIsolation, Isolation, sizeof(Buffer), &Length);
    NtClose(Token);
    if (!NT_SUCCESS(Status) || !Isolation->IsolationEnabled || !Isolation->IsolationPrefix)
        return FALSE;

    RtlInitUnicodeString(&Prefix, Isolation->IsolationPrefix);
    RtlInitEmptyUnicodeString(&Name, NameBuffer, sizeof(NameBuffer) - sizeof(UNICODE_NULL));
    Status = RtlAppendUnicodeStringToString(&Name, &BaseStaticServerData->NamedObjectDirectory);
    if (NT_SUCCESS(Status)) Status = RtlAppendUnicodeToString(&Name, L"\\");
    if (NT_SUCCESS(Status)) Status = RtlAppendUnicodeStringToString(&Name, &Prefix);
    if (!NT_SUCCESS(Status)) return FALSE;
    NameBuffer[Name.Length / sizeof(WCHAR)] = UNICODE_NULL;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_OPENIF, NULL, NULL);
    Status = NtCreateDirectoryObject(Directory,
                                     DIRECTORY_QUERY | DIRECTORY_TRAVERSE |
                                     DIRECTORY_CREATE_OBJECT | DIRECTORY_CREATE_SUBDIRECTORY,
                                     &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        DPRINT1("BasepOpenIsolatedObjectDirectory: %wZ failed 0x%lx\n", &Name, Status);
    return NT_SUCCESS(Status);
}

/* A process of low rights may only pass through the directory of the session and has one of its own in there */
static
NTSTATUS
BasepOpenSessionObjectDirectory(
    _Out_ PHANDLE Directory)
{
    const ACCESS_MASK Access = DIRECTORY_QUERY | DIRECTORY_TRAVERSE | DIRECTORY_CREATE_OBJECT | DIRECTORY_CREATE_SUBDIRECTORY;
    UNICODE_STRING Restricted = RTL_CONSTANT_STRING(L"Restricted");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Session;
    NTSTATUS Status;

    *Directory = NULL;
    InitializeObjectAttributes(&ObjectAttributes, &BaseStaticServerData->NamedObjectDirectory, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenDirectoryObject(Directory, Access, &ObjectAttributes);
    if (Status != STATUS_ACCESS_DENIED)
        return Status;

    Status = NtOpenDirectoryObject(&Session, DIRECTORY_TRAVERSE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;
    InitializeObjectAttributes(&ObjectAttributes, &Restricted, OBJ_CASE_INSENSITIVE, Session, NULL);
    Status = NtOpenDirectoryObject(Directory, Access, &ObjectAttributes);
    NtClose(Session);
    return Status;
}

/* The directory belongs to the process, so it is opened without the token a thread impersonates */
NTSTATUS
WINAPI
BaseGetNamedObjectDirectory(
    _Out_ PHANDLE DirectoryHandle)
{
    static HANDLE Shared;
    HANDLE Directory = ReadPointerAcquire(&Shared), Token = NULL, None = NULL, Other;
    NTSTATUS Status, Restored;

    *DirectoryHandle = Directory;
    if (Directory)
        return STATUS_SUCCESS;

    Status = NtOpenThreadToken(NtCurrentThread(), TOKEN_IMPERSONATE, TRUE, &Token);
    if (NT_SUCCESS(Status))
        Status = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &None, sizeof(None));
    else if (Status == STATUS_NO_TOKEN)
        Status = STATUS_SUCCESS;

    if (NT_SUCCESS(Status))
    {
        if (!BasepOpenAppContainerObjectDirectory(&Directory) && !BasepOpenIsolatedObjectDirectory(&Directory))
            Status = BasepOpenSessionObjectDirectory(&Directory);
        if (Token)
        {
            Restored = NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
            ASSERT(NT_SUCCESS(Restored));
            if (!NT_SUCCESS(Restored))
                Status = Restored;
        }
    }
    if (Token)
        NtClose(Token);
    if (!NT_SUCCESS(Status))
    {
        if (Directory)
            NtClose(Directory);
        return Status;
    }

    ASSERT(Directory != NULL);
    Other = InterlockedCompareExchangePointer(&Shared, Directory, NULL);
    if (Other)
    {
        NtClose(Directory);
        Directory = Other;
    }
    *DirectoryHandle = Directory;
    return STATUS_SUCCESS;
}

/* What a process or thread without a name takes from its security attributes */
POBJECT_ATTRIBUTES
WINAPI
BaseFormatObjectAttributes(
    _Out_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ PSECURITY_ATTRIBUTES SecurityAttributes)
{
    if (!SecurityAttributes)
        return NULL;
    InitializeObjectAttributes(ObjectAttributes, NULL, SecurityAttributes->bInheritHandle ? OBJ_INHERIT : 0, NULL,
                               SecurityAttributes->lpSecurityDescriptor);
    return ObjectAttributes;
}

PLARGE_INTEGER
WINAPI
BaseFormatTimeOut(
    _Out_ PLARGE_INTEGER Timeout,
    _In_ DWORD Milliseconds)
{
    if (Milliseconds == INFINITE)
        return NULL;
    Timeout->QuadPart = Milliseconds * -10000LL;
    return Timeout;
}
