/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory and registry of the console driver tests, with allocations that fail on request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostrt.h>
#include <stdlib.h>

typedef struct _REGISTRY_VALUE
{
    PCWSTR Key;
    PCWSTR Name;
    ULONG Type;
    const VOID *Data;
    ULONG Length;
} REGISTRY_VALUE;

#define SYSTEM_KEY L"\\Registry\\Machine\\System\\"

ULONG SACDebug;
static ULONG Blocks, Allocations, FailAllocation;
static ULONG OpenKeys;
static ACCESS_MASK KeyAccess, DeniedAccess;
static NTSTATUS ReadStatus;
static REGISTRY_VALUE Registry[8];

typedef struct DECLSPEC_ALIGN(16) _BLOCK_HEADER
{
    SIZE_T Size;
} BLOCK_HEADER;

static const WCHAR Guard[] = L"beyond";

PVOID NTAPI MyAllocatePool(SIZE_T PoolSize, ULONG Tag, PCHAR File, ULONG Line)
{
    BLOCK_HEADER *Header;

    if (++Allocations == FailAllocation)
        return NULL;
    Blocks++;
    Header = calloc(1, sizeof(*Header) + PoolSize + sizeof(Guard));
    Header->Size = PoolSize;
    memcpy((PUCHAR)(Header + 1) + PoolSize, Guard, sizeof(Guard));
    return Header + 1;
}

VOID NTAPI MyFreePool(PVOID *Block)
{
    BLOCK_HEADER *Header = (BLOCK_HEADER *)*Block - 1;

    HOST_CHECK_MSG(*Block != NULL, "no memory was freed");
    if (!*Block)
        return;
    HOST_CHECK_MSG(!memcmp((PUCHAR)*Block + Header->Size, Guard, sizeof(Guard)), "a block of %zu bytes was overrun",
                   (size_t)Header->Size);
    Blocks--;
    free(Header);
    *Block = NULL;
}

static VOID ResetStubs(ULONG Fail)
{
    Blocks = Allocations = OpenKeys = 0;
    KeyAccess = DeniedAccess = 0;
    ReadStatus = STATUS_SUCCESS;
    FailAllocation = Fail;
}

static VOID SetValue(PCWSTR Key, PCWSTR Name, ULONG Type, const VOID *Data, ULONG Length)
{
    REGISTRY_VALUE *Value = Registry;

    while (Value->Key && (wcscmp(Value->Key, Key) || wcscmp(Value->Name, Name)))
        Value++;
    HOST_CHECK(Value < Registry + RTL_NUMBER_OF(Registry));
    *Value = (REGISTRY_VALUE){ Key, Name, Type, Data, Length };
}

static BOOLEAN IsKey(HANDLE Key, PCUNICODE_STRING Name)
{
    PCWSTR Path = Key;

    return Name->Length == wcslen(Path) * sizeof(WCHAR) && !memcmp(Name->Buffer, Path, Name->Length);
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    ULONG i;

    HOST_CHECK_MSG(ObjectAttributes->Attributes & OBJ_KERNEL_HANDLE, "a key was opened with a user handle");
    for (i = 0; i < RTL_NUMBER_OF(Registry) && Registry[i].Key; i++)
    {
        if (IsKey((HANDLE)Registry[i].Key, ObjectAttributes->ObjectName))
        {
            if (DesiredAccess & DeniedAccess)
                return STATUS_ACCESS_DENIED;
            OpenKeys++;
            KeyAccess |= DesiredAccess;
            *KeyHandle = (HANDLE)Registry[i].Key;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName,
                               KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass, PVOID KeyValueInformation,
                               ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information = KeyValueInformation;
    ULONG i;

    HOST_CHECK(KeyValueInformationClass == KeyValuePartialInformation);
    for (i = 0; i < RTL_NUMBER_OF(Registry) && Registry[i].Key; i++)
    {
        if (Registry[i].Key != (PCWSTR)KeyHandle || !Registry[i].Data || !IsKey((HANDLE)Registry[i].Name, ValueName))
            continue;
        *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Registry[i].Length;
        if (Length < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
            return STATUS_BUFFER_TOO_SMALL;
        if (Length < *ResultLength)
            return STATUS_BUFFER_OVERFLOW;
        if (!NT_SUCCESS(ReadStatus))
            return ReadStatus;
        Information->TitleIndex = 0;
        Information->Type = Registry[i].Type;
        Information->DataLength = Registry[i].Length;
        memcpy(Information->Data, Registry[i].Data, Registry[i].Length);
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}
