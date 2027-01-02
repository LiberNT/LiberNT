/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Error Reporting flags, file and memory block registrations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <winternl.h>
#include <werapi.h>
#include <basewer.h>

typedef struct _WER_REGISTERED_ENTRY
{
    BASE_WER_ENTRY Shared;
    WCHAR Name[ANYSIZE_ARRAY];
} WER_REGISTERED_ENTRY, *PWER_REGISTERED_ENTRY;

static SRWLOCK WerRegistrationLock = SRWLOCK_INIT;
static ULONG WerRegisteredEntryCount;

static
BOOL
WerIsRecoveryInProgress(VOID)
{
    return (BaseWerGetState() & BASE_WER_RECOVERY_IN_PROGRESS) != 0;
}

static
PULONG64
WerGetChain(
    _In_ PBASE_WER_REGISTRATION Registration,
    _In_ BOOL Files)
{
    return Files ? &Registration->Files : &Registration->MemoryBlocks;
}

static
HRESULT
WerInsertEntry(
    _In_ BOOL Files,
    _In_ PWER_REGISTERED_ENTRY Entry)
{
    PBASE_WER_REGISTRATION Registration = BaseWerGetRegistration(TRUE);
    PULONG64 Link;

    if (!Registration)
    {
        RtlFreeHeap(GetProcessHeap(), 0, Entry);
        return E_OUTOFMEMORY;
    }

    Entry->Shared.Next = 0;
    AcquireSRWLockExclusive(&WerRegistrationLock);
    if (WerRegisteredEntryCount >= WER_MAX_REGISTERED_ENTRIES)
    {
        ReleaseSRWLockExclusive(&WerRegistrationLock);
        RtlFreeHeap(GetProcessHeap(), 0, Entry);
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }

    for (Link = WerGetChain(Registration, Files); *Link; Link = &((PBASE_WER_ENTRY)(ULONG_PTR)*Link)->Next);
    InterlockedExchange64((PLONG64)Link, (LONG64)(ULONG_PTR)Entry);
    WerRegisteredEntryCount++;
    ReleaseSRWLockExclusive(&WerRegistrationLock);
    return S_OK;
}

static
HRESULT
WerRemoveEntry(
    _In_ BOOL Files,
    _In_opt_ PVOID Address,
    _In_opt_ PCUNICODE_STRING FileName)
{
    PBASE_WER_REGISTRATION Registration = BaseWerGetRegistration(FALSE);
    PWER_REGISTERED_ENTRY Entry;
    UNICODE_STRING EntryName;
    PULONG64 Link;

    if (!Registration)
        return WER_E_NOT_FOUND;

    AcquireSRWLockExclusive(&WerRegistrationLock);
    for (Link = WerGetChain(Registration, Files); *Link; Link = &Entry->Shared.Next)
    {
        Entry = (PWER_REGISTERED_ENTRY)(ULONG_PTR)*Link;
        EntryName.Buffer = Entry->Name;
        EntryName.Length = EntryName.MaximumLength = (USHORT)Entry->Shared.NameLength;
        if (FileName ? RtlEqualUnicodeString(&EntryName, FileName, TRUE) :
                       Entry->Shared.Address == (ULONG_PTR)Address)
        {
            InterlockedExchange64((PLONG64)Link, (LONG64)Entry->Shared.Next);
            WerRegisteredEntryCount--;
            ReleaseSRWLockExclusive(&WerRegistrationLock);
            RtlFreeHeap(GetProcessHeap(), 0, Entry);
            return S_OK;
        }
    }

    ReleaseSRWLockExclusive(&WerRegistrationLock);
    return WER_E_NOT_FOUND;
}

HRESULT
WINAPI
WerGetFlags(
    _In_ HANDLE hProcess,
    _Out_ PDWORD pdwFlags)
{
    BASE_WER_REGISTRATION Registration;
    HRESULT Result;

    if (!hProcess || !pdwFlags)
        return E_INVALIDARG;

    /* FIXME: a handle with PROCESS_QUERY_INFORMATION but without PROCESS_VM_READ cannot read another process' flags */
    Result = BaseWerQueryRegistration(hProcess, &Registration);
    if (FAILED(Result))
        return Result;

    if (!(Registration.State & BASE_WER_FLAGS_SET))
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);

    *pdwFlags = Registration.Flags;
    return S_OK;
}

HRESULT
WINAPI
WerSetFlags(
    _In_ DWORD dwFlags)
{
    PBASE_WER_REGISTRATION Registration = BaseWerGetRegistration(TRUE);

    if (!Registration)
        return E_OUTOFMEMORY;

    AcquireSRWLockExclusive(&Registration->Lock);
    Registration->Flags = dwFlags;
    InterlockedOr(&Registration->State, BASE_WER_FLAGS_SET);
    ReleaseSRWLockExclusive(&Registration->Lock);
    return S_OK;
}

HRESULT
WINAPI
WerRegisterFile(
    _In_ PCWSTR pwzFile,
    _In_ WER_REGISTER_FILE_TYPE regFileType,
    _In_ DWORD dwFlags)
{
    PWER_REGISTERED_ENTRY Entry;
    SIZE_T Length;

    if (!pwzFile || !pwzFile[0] ||
        (regFileType != WerRegFileTypeUserDocument && regFileType != WerRegFileTypeOther))
    {
        return E_INVALIDARG;
    }

    Length = wcsnlen(pwzFile, MAX_PATH);
    if (Length >= MAX_PATH)
        return E_INVALIDARG;

    if (WerIsRecoveryInProgress())
        return WER_E_INVALID_STATE;

    Entry = RtlAllocateHeap(GetProcessHeap(), HEAP_ZERO_MEMORY,
                            FIELD_OFFSET(WER_REGISTERED_ENTRY, Name[Length + 1]));
    if (!Entry)
        return E_OUTOFMEMORY;

    Entry->Shared.Type = regFileType;
    Entry->Shared.Flags = dwFlags;
    Entry->Shared.NameLength = (ULONG)(Length * sizeof(WCHAR));
    Entry->Shared.Name = (ULONG_PTR)Entry->Name;
    RtlCopyMemory(Entry->Name, pwzFile, (Length + 1) * sizeof(WCHAR));

    return WerInsertEntry(TRUE, Entry);
}

HRESULT
WINAPI
WerUnregisterFile(
    _In_ PCWSTR pwzFilePath)
{
    UNICODE_STRING FileName;

    if (!pwzFilePath)
        return E_INVALIDARG;

    if (WerIsRecoveryInProgress())
        return WER_E_INVALID_STATE;

    RtlInitUnicodeString(&FileName, pwzFilePath);
    return WerRemoveEntry(TRUE, NULL, &FileName);
}

HRESULT
WINAPI
WerRegisterMemoryBlock(
    _In_ PVOID pvAddress,
    _In_ DWORD dwSize)
{
    PWER_REGISTERED_ENTRY Entry;

    if (!pvAddress || !dwSize || dwSize > WER_MAX_MEM_BLOCK_SIZE)
        return E_INVALIDARG;

    if (WerIsRecoveryInProgress())
        return WER_E_INVALID_STATE;

    Entry = RtlAllocateHeap(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (!Entry)
        return E_OUTOFMEMORY;

    Entry->Shared.Address = (ULONG_PTR)pvAddress;
    Entry->Shared.Size = dwSize;
    return WerInsertEntry(FALSE, Entry);
}

HRESULT
WINAPI
WerUnregisterMemoryBlock(
    _In_ PVOID pvAddress)
{
    if (!pvAddress)
        return E_INVALIDARG;

    if (WerIsRecoveryInProgress())
        return WER_E_INVALID_STATE;

    return WerRemoveEntry(FALSE, pvAddress, NULL);
}

#define WER_METADATA_COUNT 8
#define WER_METADATA_KEY_LENGTH 64
#define WER_METADATA_VALUE_LENGTH 128

/* TODO: crash reports do not carry the custom metadata */
static struct
{
    WCHAR Key[WER_METADATA_KEY_LENGTH];
    WCHAR Value[WER_METADATA_VALUE_LENGTH];
} WerMetadata[WER_METADATA_COUNT];

static
BOOL
WerIsMetadataKey(
    _In_ PCWSTR Key)
{
    SIZE_T i;

    for (i = 0; i < WER_METADATA_KEY_LENGTH && Key[i]; i++)
    {
        WCHAR c = Key[i];

        if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_')
            continue;
        if (!i || !((c >= L'0' && c <= L'9') || c == L'.' || c == L'-'))
            return FALSE;
    }
    return i > 0 && i < WER_METADATA_KEY_LENGTH && _wcsnicmp(Key, L"xml", 3) != 0;
}

static
BOOL
WerIsMetadataValue(
    _In_ PCWSTR Value)
{
    SIZE_T i;

    for (i = 0; i < WER_METADATA_VALUE_LENGTH && Value[i]; i++)
    {
        if (Value[i] < L' ' || Value[i] > L'~')
            return FALSE;
    }
    return i < WER_METADATA_VALUE_LENGTH;
}

HRESULT
WINAPI
WerRegisterCustomMetadata(
    _In_ PCWSTR key,
    _In_ PCWSTR value)
{
    ULONG Index, Free = WER_METADATA_COUNT;

    if (!key || !value || !WerIsMetadataKey(key) || !WerIsMetadataValue(value))
        return E_INVALIDARG;

    AcquireSRWLockExclusive(&WerRegistrationLock);
    for (Index = 0; Index < WER_METADATA_COUNT; Index++)
    {
        if (!wcscmp(WerMetadata[Index].Key, key))
            break;
        if (!WerMetadata[Index].Key[0] && Free == WER_METADATA_COUNT)
            Free = Index;
    }
    if (Index == WER_METADATA_COUNT)
        Index = Free;
    if (Index == WER_METADATA_COUNT)
    {
        ReleaseSRWLockExclusive(&WerRegistrationLock);
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    wcscpy(WerMetadata[Index].Key, key);
    wcscpy(WerMetadata[Index].Value, value);
    ReleaseSRWLockExclusive(&WerRegistrationLock);
    return S_OK;
}

HRESULT
WINAPI
WerUnregisterCustomMetadata(
    _In_ PCWSTR key)
{
    HRESULT hr = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    ULONG Index;

    if (!key)
        return E_INVALIDARG;

    AcquireSRWLockExclusive(&WerRegistrationLock);
    for (Index = 0; key[0] && Index < WER_METADATA_COUNT; Index++)
    {
        if (!wcscmp(WerMetadata[Index].Key, key))
        {
            WerMetadata[Index].Key[0] = UNICODE_NULL;
            hr = S_OK;
            break;
        }
    }
    ReleaseSRWLockExclusive(&WerRegistrationLock);
    return hr;
}
