/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finding the file or the known section a module name stands for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

UNICODE_STRING LdrApiDefaultExtension = RTL_CONSTANT_STRING(L".DLL");

const UNICODE_STRING LdrpWow64Directory = RTL_CONSTANT_STRING(L"\\SysWOW64\\");
const UNICODE_STRING LdrpLogicalDirectory = RTL_CONSTANT_STRING(L"\\System32\\");
C_ASSERT(sizeof(L"\\SysWOW64\\") == sizeof(L"\\System32\\"));

static
BOOLEAN
LdrpIsSeparator(
    _In_ WCHAR Character)
{
    return Character == L'\\' || Character == L'/';
}

BOOLEAN
LdrpHasSeparator(
    _In_ PCUNICODE_STRING Name)
{
    ULONG i;

    for (i = 0; i < Name->Length / sizeof(WCHAR) && Name->Buffer[i] != UNICODE_NULL; i++)
    {
        if (LdrpIsSeparator(Name->Buffer[i]))
            return TRUE;
    }
    return FALSE;
}

/* What follows Directory in the path of a system DLL of a 32-bit process on a 64-bit system */
BOOLEAN
NTAPI
LdrpGetWow64SystemDllSuffix(
    _In_ PCUNICODE_STRING Name,
    _In_ PCUNICODE_STRING Directory,
    _Out_ PUNICODE_STRING Suffix)
{
    UNICODE_STRING Root, Rest;

    if (sizeof(PVOID) != sizeof(ULONG) || !NtCurrentTeb()->WowTebOffset)
        return FALSE;

    RtlInitUnicodeString(&Root, SharedUserData->NtSystemRoot);
    if (!RtlPrefixUnicodeString(&Root, Name, TRUE))
        return FALSE;

    Rest.Buffer = Name->Buffer + Root.Length / sizeof(WCHAR);
    Rest.Length = Rest.MaximumLength = Name->Length - Root.Length;
    if (!RtlPrefixUnicodeString(Directory, &Rest, TRUE))
        return FALSE;

    Suffix->Buffer = Rest.Buffer + Directory->Length / sizeof(WCHAR);
    Suffix->Length = Suffix->MaximumLength = Rest.Length - Directory->Length;
    return TRUE;
}

/* Gives a name without an extension the default one. A period at the end asks for none and is no part of the name. */
NTSTATUS
LdrpCompleteDllName(
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER Complete)
{
    ULONG Length = DllName->Length / sizeof(WCHAR), i = Length;
    NTSTATUS Status;

    while (i > 0 && DllName->Buffer[i - 1] != L'.' && !LdrpIsSeparator(DllName->Buffer[i - 1]))
        i--;

    Complete->Name.Length = 0;
    if (i > 0 && DllName->Buffer[i - 1] == L'.')
    {
        while (Length > 0 && DllName->Buffer[Length - 1] == L'.')
            Length--;
        return LdrpAppendName(Complete, DllName->Buffer, Length * sizeof(WCHAR));
    }

    Status = LdrpAppendName(Complete, DllName->Buffer, DllName->Length);
    if (NT_SUCCESS(Status))
        Status = LdrpAppendName(Complete, LdrApiDefaultExtension.Buffer, LdrApiDefaultExtension.Length);
    return Status;
}

/* The name of a file, and no period in it */
static
BOOLEAN
LdrpNeedsExtension(
    _In_ PCUNICODE_STRING DllName)
{
    ULONG Length = DllName->Length / sizeof(WCHAR), i = Length;

    while (i > 0 && DllName->Buffer[i - 1] != L'.' && !LdrpIsSeparator(DllName->Buffer[i - 1]))
        i--;
    return i < Length && (i == 0 || DllName->Buffer[i - 1] != L'.');
}

static
BOOLEAN
LdrpIsWellFormed(
    _In_ PCUNICODE_STRING Name)
{
    return !((Name->Length | Name->MaximumLength) & 1) && Name->Length <= Name->MaximumLength &&
           (Name->Buffer != NULL || Name->MaximumLength == 0);
}

static
BOOLEAN
LdrpHasApiSetPrefix(
    _In_ PCUNICODE_STRING Name)
{
    return Name->Length >= 4 * sizeof(WCHAR) &&
           (_wcsnicmp(Name->Buffer, L"api-", 4) == 0 || _wcsnicmp(Name->Buffer, L"ext-", 4) == 0);
}

/*
 * Looks a module name up in the API sets, the private DLLs of the program and the activation context. Target is DllName
 * itself or, when Redirected is TRUE, Redirection. The caller frees Redirection in any case. Raises an exception for a
 * name that cannot be read.
 */
NTSTATUS
LdrpRedirectDllName(
    _In_ PUNICODE_STRING DllName,
    _Out_ PUNICODE_STRING Redirection,
    _Outptr_ PUNICODE_STRING *Target,
    _Out_ PBOOLEAN Redirected,
    _Out_ PBOOLEAN ApiSetRedirected)
{
    PUNICODE_STRING Name = DllName, Found = NULL;
    LDRP_NAME_BUFFER Complete;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlInitEmptyUnicodeString(Redirection, NULL, 0);
    *Target = DllName;
    *Redirected = FALSE;
    *ApiSetRedirected = FALSE;

    /* The API sets come first, and they do not look at the size of the buffer */
    if (!LdrpIsWellFormed(DllName) && !LdrpHasApiSetPrefix(DllName))
        return STATUS_INVALID_PARAMETER;

    /* An empty name needs a buffer all the same */
    if (DllName->Buffer == NULL)
        RtlRaiseStatus(STATUS_ACCESS_VIOLATION);

    LdrpInitializeNameBuffer(&Complete);
    if (LdrpNeedsExtension(DllName))
    {
        Status = LdrpCompleteDllName(DllName, &Complete);
        Name = &Complete.Name;
    }
    if (NT_SUCCESS(Status))
    {
        Status = LdrpApplyFileNameRedirection(Name, &LdrApiDefaultExtension, NULL, Redirection, &Found, Redirected,
                                              ApiSetRedirected);
    }
    if (NT_SUCCESS(Status) && *Redirected)
        *Target = Found;
    LdrpFreeNameBuffer(&Complete);
    return Status;
}

/* A file, a directory, a drive or a medium that is not there all mean that there is no such DLL */
NTSTATUS
LdrpDllStatusFromFileStatus(
    _In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_NO_SUCH_FILE:
        case STATUS_NO_MEDIA_IN_DEVICE:
        case STATUS_OBJECT_NAME_INVALID:
        case STATUS_OBJECT_NAME_NOT_FOUND:
        case STATUS_OBJECT_PATH_INVALID:
        case STATUS_OBJECT_PATH_NOT_FOUND:
        case STATUS_OBJECT_PATH_SYNTAX_BAD:
        case STATUS_DEVICE_NOT_READY:
        case STATUS_DEVICE_OFF_LINE:
            return STATUS_DLL_NOT_FOUND;

        default:
            return Status;
    }
}

NTSTATUS
LdrpResolveDllPath(
    _In_z_ PCWSTR Path,
    _Inout_ PLDRP_NAME_BUFFER FullPath)
{
    NTSTATUS Status;

    Status = LdrpGetFullDllPath(Path, FullPath);
    if (NT_SUCCESS(Status))
        Status = LdrpDllStatusFromFileStatus(LdrpQueryDllFile(&FullPath->Name));
    return Status;
}

/* These say nothing about the directories that follow */
static
BOOLEAN
LdrpIsSearchedPast(
    _In_ NTSTATUS Status)
{
    return Status == STATUS_DLL_NOT_FOUND || Status == STATUS_ACCESS_DENIED || Status == STATUS_SHARING_VIOLATION ||
           Status == STATUS_LOGON_FAILURE;
}

/* On return SearchPath is what follows the directory that has the file */
NTSTATUS
LdrpSearchDll(
    _Inout_ PCWSTR *SearchPath,
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER FullPath)
{
    NTSTATUS Status = STATUS_DLL_NOT_FOUND;
    PCWSTR Directory = *SearchPath, End;
    LDRP_NAME_BUFFER Candidate;

    LdrpInitializeNameBuffer(&Candidate);
    while (*Directory != UNICODE_NULL && LdrpIsSearchedPast(Status))
    {
        for (End = Directory; *End != UNICODE_NULL && *End != L';'; End++);

        if (End != Directory)
        {
            Candidate.Name.Length = 0;
            Status = LdrpAppendName(&Candidate, Directory, (PUCHAR)End - (PUCHAR)Directory);
            if (NT_SUCCESS(Status) && !LdrpIsSeparator(End[-1]))
                Status = LdrpAppendName(&Candidate, L"\\", sizeof(WCHAR));
            if (NT_SUCCESS(Status))
                Status = LdrpAppendName(&Candidate, DllName->Buffer, DllName->Length);
            if (NT_SUCCESS(Status))
                Status = LdrpResolveDllPath(Candidate.Name.Buffer, FullPath);
        }
        Directory = *End == L';' ? End + 1 : End;
    }
    LdrpFreeNameBuffer(&Candidate);

    *SearchPath = Directory;
    return LdrpIsSearchedPast(Status) ? STATUS_DLL_NOT_FOUND : Status;
}

/* STATUS_DLL_NOT_FOUND sends the caller to the file system */
NTSTATUS
LdrpOpenKnownDll(
    _In_ PCUNICODE_STRING DllName,
    _Inout_ PLDRP_NAME_BUFFER FullPath,
    _Out_ PHANDLE SectionHandle)
{
    UNICODE_STRING Name = *DllName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    LdrpEnsureLoaderLockIsHeld();
    *SectionHandle = NULL;

    /* A name that the activation context redirects is not that of the known DLL */
    Status = RtlFindActivationContextSectionString(0, NULL, ACTIVATION_CONTEXT_SECTION_DLL_REDIRECTION, &Name, NULL);
    if (NT_SUCCESS(Status))
        return STATUS_DLL_NOT_FOUND;
    if (Status != STATUS_SXS_SECTION_NOT_FOUND && Status != STATUS_SXS_KEY_NOT_FOUND)
        return Status;

    FullPath->Name.Length = 0;
    Status = LdrpAppendName(FullPath, LdrpKnownDllPath.Buffer, LdrpKnownDllPath.Length);
    if (NT_SUCCESS(Status))
        Status = LdrpAppendName(FullPath, L"\\", sizeof(WCHAR));
    if (NT_SUCCESS(Status))
        Status = LdrpAppendName(FullPath, Name.Buffer, Name.Length);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, LdrpKnownDllObjectDirectory, NULL);
    Status = NtOpenSection(SectionHandle, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_QUERY, &ObjectAttributes);
    if (NT_SUCCESS(Status))
        return STATUS_SUCCESS;

    *SectionHandle = NULL;
    return Status == STATUS_OBJECT_NAME_NOT_FOUND ? STATUS_DLL_NOT_FOUND : Status;
}
