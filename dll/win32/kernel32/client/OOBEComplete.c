/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     OOBEComplete
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "k32_api.h"
#include <ndk/cmfuncs.h>
#include <winreg.h>

BOOL
WINAPI
OOBEComplete(
    _Out_ PBOOL isOOBEComplete)
{
    static const UNICODE_STRING KeyPath = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\Setup");
    static const UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"OOBEInProgress");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE KeyHandle;
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Information;
        UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    } Value;
    ULONG Length, InProgress = 0;
    NTSTATUS Status;

    if (!isOOBEComplete)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    InitializeObjectAttributes(&ObjectAttributes, (PUNICODE_STRING)&KeyPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&KeyHandle, KEY_QUERY_VALUE, &ObjectAttributes);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryValueKey(KeyHandle, (PUNICODE_STRING)&ValueName, KeyValuePartialInformation,
                                 &Value, sizeof(Value), &Length);
        NtClose(KeyHandle);
    }

    if (NT_SUCCESS(Status))
    {
        if (Value.Information.Type == REG_DWORD && Value.Information.DataLength == sizeof(InProgress))
            RtlCopyMemory(&InProgress, Value.Information.Data, sizeof(InProgress));
    }
    else if (Status != STATUS_OBJECT_NAME_NOT_FOUND && Status != STATUS_BUFFER_OVERFLOW)
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    *isOOBEComplete = !InProgress;
    return TRUE;
}
