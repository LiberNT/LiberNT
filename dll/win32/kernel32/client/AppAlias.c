/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the program behind an execution alias of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

/* The layout was read from the files that build 26100 creates */
#define ALIAS_REPARSE_TAG 0x8000001B
#define ALIAS_VERSION 3

typedef struct _ALIAS_DATA
{
    ULONG Tag;
    USHORT Length;
    USHORT Reserved;
    ULONG Version;
    /* The family, the application user model ID, the program and "0", each with its terminator */
    WCHAR Text[ANYSIZE_ARRAY];
} ALIAS_DATA, *PALIAS_DATA;

#define ALIAS_TEXTS 4

typedef HRESULT (WINAPI *POPEN_APPLICATION_TOKEN)(PCWSTR Family, PCWSTR ApplicationUserModelId, PCWSTR Program, PHANDLE Token);

static
NTSTATUS
ReadAlias(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Outptr_ PALIAS_DATA *Alias,
    _Out_writes_(ALIAS_TEXTS) PCWSTR *Texts)
{
    /* The texts that are missing at the end are read as empty ones */
    const ULONG Room = MAXIMUM_REPARSE_DATA_BUFFER_SIZE + ALIAS_TEXTS * sizeof(WCHAR);
    IO_STATUS_BLOCK IoStatusBlock;
    PALIAS_DATA Data;
    NTSTATUS Status;
    HANDLE File;
    PCWSTR Text;
    ULONG Index;

    Status = NtOpenFile(&File, FILE_READ_ATTRIBUTES | SYNCHRONIZE, ObjectAttributes, &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN_REPARSE_POINT | FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return Status;
    Data = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Room);
    if (!Data)
    {
        NtClose(File);
        return STATUS_NO_MEMORY;
    }
    Status = NtFsControlFile(File, NULL, NULL, NULL, &IoStatusBlock, FSCTL_GET_REPARSE_POINT, NULL, 0, Data,
                             MAXIMUM_REPARSE_DATA_BUFFER_SIZE);
    NtClose(File);
    if (NT_SUCCESS(Status) && (Data->Tag != ALIAS_REPARSE_TAG || Data->Version != ALIAS_VERSION))
        Status = STATUS_IO_REPARSE_TAG_NOT_HANDLED;
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Data);
        return Status;
    }

    for (Text = Data->Text, Index = 0; Index < ALIAS_TEXTS; Index++)
    {
        Texts[Index] = Text;
        Text += wcslen(Text) + 1;
    }
    *Alias = Data;
    return STATUS_SUCCESS;
}

static
NTSTATUS
SetIdentityOfThread(
    _In_opt_ HANDLE Token)
{
    return NtSetInformationThread(NtCurrentThread(), ThreadImpersonationToken, &Token, sizeof(Token));
}

/* The new process gets the token of the user that is given, or else of this process, whatever parent is set and whoever the thread impersonates */
static
NTSTATUS
OpenTokenAs(
    _In_opt_ HANDLE UserToken,
    _In_reads_(ALIAS_TEXTS) PCWSTR const *Texts,
    _Out_ PHANDLE Token)
{
    SECURITY_QUALITY_OF_SERVICE Quality = { sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE };
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Previous = NULL, User = NULL;
    POPEN_APPLICATION_TOKEN OpenToken;
    HMODULE Module;
    NTSTATUS Status;
    HRESULT hr;

    Status = NtOpenThreadToken(NtCurrentThread(), TOKEN_IMPERSONATE, TRUE, &Previous);
    if (Status == STATUS_NO_TOKEN)
        Previous = NULL;
    else if (!NT_SUCCESS(Status))
        return Status;

    Status = Previous ? SetIdentityOfThread(NULL) : STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        goto Done;
    if (UserToken)
    {
        InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
        ObjectAttributes.SecurityQualityOfService = &Quality;
        Status = NtDuplicateToken(UserToken, TOKEN_IMPERSONATE | TOKEN_QUERY, &ObjectAttributes, FALSE, TokenImpersonation, &User);
    }
    /* It is loaded as the process, since an impersonated user can give drive letters another meaning, and stays for RPC */
    Module = NT_SUCCESS(Status) ? LoadLibraryExW(L"appxdeploymentclient.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32) : NULL;
    OpenToken = Module ? (POPEN_APPLICATION_TOKEN)GetProcAddress(Module, "LntOpenApplicationToken") : NULL;
    if (NT_SUCCESS(Status) && !OpenToken)
        Status = STATUS_IO_REPARSE_TAG_NOT_HANDLED;
    if (NT_SUCCESS(Status) && User)
        Status = SetIdentityOfThread(User);
    if (NT_SUCCESS(Status))
    {
        hr = OpenToken(Texts[0], Texts[1], Texts[2], Token);
        if (FAILED(hr))
        {
            DPRINT1("No token for the application %S: %lx\n", Texts[1], hr);
            Status = STATUS_IO_REPARSE_TAG_NOT_HANDLED;
        }
    }
    if ((User || Previous) && !NT_SUCCESS(SetIdentityOfThread(Previous)))
        RtlRaiseStatus(STATUS_BAD_IMPERSONATION_LEVEL);

Done:
    if (User)
        NtClose(User);
    if (Previous)
        NtClose(Previous);
    return Status;
}

/* TODO: Windows 11 also starts the program of an alias of kind "1", without an identity and with the ID before the arguments */
NTSTATUS
BasepOpenAlias(
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_opt_ HANDLE UserToken,
    _Outptr_ PWSTR *Program,
    _Out_ PHANDLE Token)
{
    PCWSTR Texts[ALIAS_TEXTS];
    PALIAS_DATA Alias;
    NTSTATUS Status;
    SIZE_T Size;

    *Program = NULL;
    *Token = NULL;
    Status = ReadAlias(ObjectAttributes, &Alias, Texts);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_IO_REPARSE_TAG_NOT_HANDLED;
    if (*Texts[3] && wcscmp(Texts[3], L"0"))
        goto Done;
    Size = (wcslen(Texts[2]) + 1) * sizeof(WCHAR);
    *Program = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!*Program)
    {
        Status = STATUS_NO_MEMORY;
        goto Done;
    }
    RtlCopyMemory(*Program, Texts[2], Size);

    /* The user can write the file, so the deployment service checks the program against the installed packages */
    Status = OpenTokenAs(UserToken, Texts, Token);

Done:
    if (!NT_SUCCESS(Status))
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, *Program);
        *Program = NULL;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Alias);
    return Status;
}
