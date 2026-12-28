/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List the event publishers and read their properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include "wevtapi_private.h"
#include <winreg.h>

#define NDEBUG
#include <libernt/debug.h>

#define EVENTLOG_KEY        L"SYSTEM\\CurrentControlSet\\Services\\EventLog"
#define MAX_KEY_NAME_LENGTH 256
#define NO_VALUE            0xffffffff

/* TODO: read the publishers that EvtArchiveExportedLog stored beside the log */
DWORD
CheckPublisherFile(PCWSTR Path)
{
    DWORD Attributes;

    if (Path == NULL)
        return ERROR_SUCCESS;
    if (*Path == UNICODE_NULL)
        return ERROR_INVALID_PARAMETER;
    Attributes = GetFileAttributesW(Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return GetLastError();
    return (Attributes & FILE_ATTRIBUTE_DIRECTORY) ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
}

static DWORD
AddPublisher(struct channel_path **Paths, PCWSTR Name, DWORD Length)
{
    struct channel_path **Entry, *New;

    for (Entry = Paths; *Entry != NULL; Entry = &(*Entry)->next)
    {
        if (_wcsicmp((*Entry)->name, Name) == 0)
            return ERROR_SUCCESS;
    }
    New = HeapAlloc(GetProcessHeap(), 0, sizeof(*New) + Length * sizeof(WCHAR));
    if (New == NULL)
        return ERROR_OUTOFMEMORY;
    New->next = NULL;
    New->length = Length + 1;
    CopyMemory(New->name, Name, New->length * sizeof(WCHAR));
    ASSERT(New->name[Length] == UNICODE_NULL);
    *Entry = New;
    return ERROR_SUCCESS;
}

static DWORD
AddPublishersOfLog(HKEY RootKey, PCWSTR LogName, struct channel_path **Paths)
{
    WCHAR Name[MAX_KEY_NAME_LENGTH];
    DWORD Index, Length, Error;
    HKEY LogKey;

    Error = RegOpenKeyExW(RootKey, LogName, 0, KEY_ENUMERATE_SUB_KEYS, &LogKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Error == ERROR_SUCCESS; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(LogKey, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_SUCCESS)
            Error = AddPublisher(Paths, Name, Length);
    }
    RegCloseKey(LogKey);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
}

static DWORD
CollectPublishers(struct channel_path **Paths)
{
    struct channel_path *Logs = NULL, *Log;
    HKEY RootKey;
    DWORD Error;

    Error = collect_channels(&Logs);
    if (Error == ERROR_SUCCESS)
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, EVENTLOG_KEY, 0, KEY_ENUMERATE_SUB_KEYS, &RootKey);
    if (Error == ERROR_SUCCESS)
    {
        for (Log = Logs; Error == ERROR_SUCCESS && Log != NULL; Log = Log->next)
        {
            Error = AddPublishersOfLog(RootKey, Log->name, Paths);
            if (Error == ERROR_ACCESS_DENIED || Error == ERROR_FILE_NOT_FOUND)
                Error = ERROR_SUCCESS;
        }
        RegCloseKey(RootKey);
    }
    free_channel_paths(Logs);
    return Error;
}

static BOOL
Finish(DWORD Error)
{
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

EVT_HANDLE
WINAPI
EvtOpenPublisherEnum(
    _In_opt_ EVT_HANDLE Session,
    _In_ DWORD Flags)
{
    struct channel_handle *Enumerator;
    DWORD Error;

    if (Flags != 0 || Session != NULL)
    {
        SetLastError(Flags != 0 ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
        return NULL;
    }
    Enumerator = alloc_channel(CHANNEL_PUBLISHER_ENUM);
    if (Enumerator == NULL)
        return NULL;
    Error = CollectPublishers(&Enumerator->paths);
    if (Error != ERROR_SUCCESS)
    {
        release_channel(Enumerator);
        SetLastError(Error);
        return NULL;
    }
    return register_channel(Enumerator);
}

BOOL
WINAPI
EvtNextPublisherId(
    _In_ EVT_HANDLE PublisherEnum,
    _In_ DWORD BufferSize,
    _Out_writes_to_opt_(BufferSize, *BufferUsed) PWSTR Buffer,
    _Out_ PDWORD BufferUsed)
{
    return next_channel_path(PublisherEnum, CHANNEL_PUBLISHER_ENUM, BufferSize, Buffer, BufferUsed);
}

static DWORD
PutString(PCWSTR Text, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    const SIZE_T Bytes = (wcslen(Text) + 1) * sizeof(WCHAR);

    *Used = (DWORD)(sizeof(*Buffer) + Bytes);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    Buffer->Type = EvtVarTypeString;
    Buffer->Count = 0;
    Buffer->StringVal = (PCWSTR)(Buffer + 1);
    CopyMemory(Buffer + 1, Text, Bytes);
    return ERROR_SUCCESS;
}

static DWORD
PutNumber(UINT32 Number, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    *Used = sizeof(*Buffer);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    Buffer->Type = EvtVarTypeUInt32;
    Buffer->Count = 0;
    Buffer->UInt32Val = Number;
    return ERROR_SUCCESS;
}

static DWORD
PutNull(DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    *Used = sizeof(*Buffer);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    ZeroMemory(Buffer, sizeof(*Buffer));
    return ERROR_SUCCESS;
}

static DWORD
PutGuid(DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    *Used = sizeof(*Buffer) + sizeof(GUID);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    ZeroMemory(Buffer, *Used);
    Buffer->Type = EvtVarTypeGuid;
    Buffer->GuidVal = (GUID *)(Buffer + 1);
    return ERROR_SUCCESS;
}

static DWORD
PutArray(const struct channel_handle *Publisher, DWORD Id, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    struct channel_handle *Array;

    *Used = sizeof(*Buffer);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    Array = alloc_channel(CHANNEL_OBJECT_ARRAY);
    if (Array == NULL)
        return ERROR_OUTOFMEMORY;
    Array->array = Id;
    if (Id == EvtPublisherMetadataChannelReferences && Publisher->log_name != NULL)
    {
        Array->log_name = CopyText(Publisher->log_name);
        if (Array->log_name == NULL)
        {
            release_channel(Array);
            return ERROR_OUTOFMEMORY;
        }
    }
    Buffer->Type = EvtVarTypeEvtHandle;
    Buffer->Count = 0;
    Buffer->EvtHandleVal = register_channel(Array);
    return ERROR_SUCCESS;
}

static DWORD
PutFile(const struct channel_handle *Publisher, PCWSTR Value, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    WCHAR Path[ARRAYSIZE(EVENTLOG_KEY) + 2 * MAX_KEY_NAME_LENGTH];
    PWSTR Text = NULL;
    DWORD Bytes, Error;
    HKEY Key;

    if (Publisher->log_name == NULL)
        return PutNull(Size, Buffer, Used);
    if (wcslen(Publisher->log_name) >= MAX_KEY_NAME_LENGTH || wcslen(Publisher->source) >= MAX_KEY_NAME_LENGTH)
        return ERROR_FILE_NOT_FOUND;
    wcscpy(Path, EVENTLOG_KEY L"\\");
    wcscat(Path, Publisher->log_name);
    if (Publisher->source[0] != UNICODE_NULL)
    {
        wcscat(Path, L"\\");
        wcscat(Path, Publisher->source);
    }
    ASSERT(wcslen(Path) < ARRAYSIZE(Path));
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? PutNull(Size, Buffer, Used) : Error;
    Error = RegGetValueW(Key, NULL, Value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, NULL, &Bytes);
    if (Error == ERROR_SUCCESS)
    {
        Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Bytes);
        if (Text == NULL)
            Error = ERROR_OUTOFMEMORY;
        else
            Error = RegGetValueW(Key, NULL, Value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Text, &Bytes);
    }
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS)
        Error = PutString(Text, Size, Buffer, Used);
    else if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_UNSUPPORTED_TYPE)
        Error = PutNull(Size, Buffer, Used);
    if (Text != NULL)
        HeapFree(GetProcessHeap(), 0, Text);
    return Error;
}

static DWORD
GetPublisherProperty(const struct channel_handle *Publisher, DWORD Id, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    switch (Id)
    {
        case EvtPublisherMetadataPublisherGuid:
            return PutGuid(Size, Buffer, Used);
        case EvtPublisherMetadataResourceFilePath:
            return PutNull(Size, Buffer, Used);
        case EvtPublisherMetadataParameterFilePath:
            return PutFile(Publisher, L"ParameterMessageFile", Size, Buffer, Used);
        case EvtPublisherMetadataMessageFilePath:
            return PutFile(Publisher, L"EventMessageFile", Size, Buffer, Used);
        case EvtPublisherMetadataHelpLink:
            return PutString(L"", Size, Buffer, Used);
        case EvtPublisherMetadataPublisherMessageID:
            return PutNumber(NO_VALUE, Size, Buffer, Used);
        case EvtPublisherMetadataChannelReferences:
        case EvtPublisherMetadataLevels:
        case EvtPublisherMetadataTasks:
        case EvtPublisherMetadataOpcodes:
        case EvtPublisherMetadataKeywords:
            return PutArray(Publisher, Id, Size, Buffer, Used);
        default:
            return ERROR_INVALID_PARAMETER;
    }
}

BOOL
WINAPI
EvtGetPublisherMetadataProperty(
    _In_ EVT_HANDLE PublisherMetadata,
    _In_ EVT_PUBLISHER_METADATA_PROPERTY_ID PropertyId,
    _In_ DWORD Flags,
    _In_ DWORD BufferSize,
    _Out_writes_bytes_to_opt_(BufferSize, *BufferUsed) PEVT_VARIANT Buffer,
    _Out_ PDWORD BufferUsed)
{
    struct channel_handle *Publisher;
    DWORD Error;

    if (Flags != 0 || BufferUsed == NULL || (BufferSize != 0 && Buffer == NULL))
        return Finish(ERROR_INVALID_PARAMETER);
    Publisher = acquire_channel(PublisherMetadata, CHANNEL_PUBLISHER);
    if (Publisher == NULL)
        return FALSE;
    Error = GetPublisherProperty(Publisher, PropertyId, BufferSize, Buffer, BufferUsed);
    release_channel(Publisher);
    return Finish(Error);
}

BOOL
WINAPI
EvtGetObjectArraySize(
    _In_ EVT_OBJECT_ARRAY_PROPERTY_HANDLE ObjectArray,
    _Out_ PDWORD ObjectArraySize)
{
    struct channel_handle *Array;

    if (ObjectArraySize == NULL)
        return Finish(ERROR_INVALID_PARAMETER);
    Array = acquire_channel(ObjectArray, CHANNEL_OBJECT_ARRAY);
    if (Array == NULL)
        return FALSE;
    *ObjectArraySize = Array->log_name != NULL;
    release_channel(Array);
    return Finish(ERROR_SUCCESS);
}

static BOOL
IsArrayMember(DWORD Array, DWORD Id)
{
    static const DWORD Next[] =
    {
        EvtPublisherMetadataChannelReferences, EvtPublisherMetadataLevels, EvtPublisherMetadataTasks,
        EvtPublisherMetadataOpcodes, EvtPublisherMetadataKeywords, EvtPublisherMetadataPropertyIdEND
    };
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Next) - 1; i++)
    {
        if (Next[i] == Array)
            return Id > Array && Id < Next[i + 1];
    }
    ASSERT(FALSE);
    return FALSE;
}

static UINT32
GetChannelId(PCWSTR LogName)
{
    if (_wcsicmp(LogName, L"System") == 0)
        return 8;
    if (_wcsicmp(LogName, L"Application") == 0)
        return 9;
    if (_wcsicmp(LogName, L"Security") == 0)
        return 10;
    return NO_VALUE;
}

static DWORD
GetChannelProperty(PCWSTR LogName, DWORD Id, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    switch (Id)
    {
        case EvtPublisherMetadataChannelReferencePath:
            return PutString(LogName, Size, Buffer, Used);
        case EvtPublisherMetadataChannelReferenceID:
            return PutNumber(GetChannelId(LogName), Size, Buffer, Used);
        case EvtPublisherMetadataChannelReferenceFlags:
            return PutNumber(EvtChannelReferenceImported, Size, Buffer, Used);
        default:
            ASSERT(Id == EvtPublisherMetadataChannelReferenceIndex || Id == EvtPublisherMetadataChannelReferenceMessageID);
            return PutNumber(NO_VALUE, Size, Buffer, Used);
    }
}

BOOL
WINAPI
EvtGetObjectArrayProperty(
    _In_ EVT_OBJECT_ARRAY_PROPERTY_HANDLE ObjectArray,
    _In_ DWORD PropertyId,
    _In_ DWORD ArrayIndex,
    _In_ DWORD Flags,
    _In_ DWORD BufferSize,
    _Out_writes_bytes_to_opt_(BufferSize, *BufferUsed) PEVT_VARIANT Buffer,
    _Out_ PDWORD BufferUsed)
{
    struct channel_handle *Array;
    DWORD Error;

    if (Flags != 0 || BufferUsed == NULL || (BufferSize != 0 && Buffer == NULL))
        return Finish(ERROR_INVALID_PARAMETER);
    Array = acquire_channel(ObjectArray, CHANNEL_OBJECT_ARRAY);
    if (Array == NULL)
        return FALSE;
    if (!IsArrayMember(Array->array, PropertyId))
        Error = ERROR_INVALID_PARAMETER;
    else if (Array->array != EvtPublisherMetadataChannelReferences)
        Error = ERROR_INVALID_DATA;
    else if (Array->log_name == NULL || ArrayIndex != 0)
        Error = ERROR_INVALID_PARAMETER;
    else
        Error = GetChannelProperty(Array->log_name, PropertyId, BufferSize, Buffer, BufferUsed);
    release_channel(Array);
    return Finish(Error);
}

EVT_HANDLE
WINAPI
EvtOpenEventMetadataEnum(
    _In_ EVT_HANDLE PublisherMetadata,
    _In_ DWORD Flags)
{
    struct channel_handle *Publisher;

    if (Flags != 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Publisher = acquire_channel(PublisherMetadata, CHANNEL_PUBLISHER);
    if (Publisher == NULL)
        return NULL;
    release_channel(Publisher);
    SetLastError(ERROR_FILE_NOT_FOUND);
    return NULL;
}
