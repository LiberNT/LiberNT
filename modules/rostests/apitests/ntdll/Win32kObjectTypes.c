/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The object types the kernel creates for the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _EXPECTED_TYPE
{
    PCWSTR Name;
    ULONG InvalidAttributes;
    GENERIC_MAPPING GenericMapping;
    ULONG ValidAccessMask;
    BOOLEAN SecurityRequired;
    BOOLEAN MaintainHandleCount;
    ULONG PoolType;
} EXPECTED_TYPE;

static const EXPECTED_TYPE ExpectedTypes[] =
{
    { L"WindowStation", 0x130, { 0x20303, 0x2001c, 0x20060, 0xf037f }, 0xf037f, TRUE, TRUE, 512 },
    { L"Desktop", 0x130, { 0x20041, 0x200be, 0x20100, 0xf01ff }, 0xf01ff, TRUE, TRUE, 512 },
    { L"Composition", 0x130, { 0x20001, 0x20002, 0x20000, 0xf0003 }, 0xf0003, TRUE, TRUE, 512 },
    { L"RawInputManager", 0x130, { 0x20001, 0x20002, 0x20000, 0xf0003 }, 0xf0003, TRUE, TRUE, 512 },
    { L"CoreMessaging", 0x130, { 0x20000, 0x20000, 0x20000, 0xf0000 }, 0xf0000, TRUE, TRUE, 512 },
    { L"ActivationObject", 0x130, { 0x20001, 0x20002, 0x20000, 0xf0003 }, 0xf0003, TRUE, TRUE, 1 },
};

static UCHAR TypesBuffer[1 << 20];

static
POBJECT_TYPE_INFORMATION
FindType(
    _In_ PCUNICODE_STRING Name,
    _In_ ULONG Length)
{
    POBJECT_ALL_TYPES_INFORMATION AllTypes = (POBJECT_ALL_TYPES_INFORMATION)TypesBuffer;
    PUCHAR Entry = TypesBuffer + ALIGN_UP(sizeof(*AllTypes), ULONG_PTR);
    ULONG Index;

    for (Index = 0; Index < AllTypes->NumberOfTypes && Entry < TypesBuffer + Length; Index++)
    {
        POBJECT_TYPE_INFORMATION Type = (POBJECT_TYPE_INFORMATION)Entry;

        if (RtlEqualUnicodeString(&Type->TypeName, Name, FALSE))
            return Type;
        Entry += ALIGN_UP(sizeof(*Type) + Type->TypeName.MaximumLength, ULONG_PTR);
    }
    return NULL;
}

START_TEST(Win32kObjectTypes)
{
    ULONG Length = 0, Index;
    NTSTATUS Status;

    Status = NtQueryObject(NULL, ObjectTypesInformation, TypesBuffer, sizeof(TypesBuffer), &Length);
    ok(Status == STATUS_SUCCESS, "ObjectTypesInformation returned 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(ExpectedTypes); Index++)
    {
        const EXPECTED_TYPE *Expected = &ExpectedTypes[Index];
        POBJECT_TYPE_INFORMATION Type;
        UNICODE_STRING Name;

        RtlInitUnicodeString(&Name, Expected->Name);
        Type = FindType(&Name, Length);
        ok(Type != NULL, "%ls is not an object type\n", Expected->Name);
        if (Type == NULL)
            continue;

        trace("%ls: invalid 0x%lx mapping 0x%lx 0x%lx 0x%lx 0x%lx valid 0x%lx security %u handles %u pool %lu charges %lu %lu\n",
              Expected->Name, Type->InvalidAttributes, Type->GenericMapping.GenericRead, Type->GenericMapping.GenericWrite,
              Type->GenericMapping.GenericExecute, Type->GenericMapping.GenericAll, Type->ValidAccessMask,
              Type->SecurityRequired, Type->MaintainHandleCount, Type->PoolType, Type->DefaultPagedPoolCharge,
              Type->DefaultNonPagedPoolCharge);
        ok(Type->InvalidAttributes == Expected->InvalidAttributes, "%ls: invalid attributes 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->InvalidAttributes, Expected->InvalidAttributes);
        ok(Type->GenericMapping.GenericRead == Expected->GenericMapping.GenericRead, "%ls: generic read 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->GenericMapping.GenericRead, Expected->GenericMapping.GenericRead);
        ok(Type->GenericMapping.GenericWrite == Expected->GenericMapping.GenericWrite, "%ls: generic write 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->GenericMapping.GenericWrite, Expected->GenericMapping.GenericWrite);
        ok(Type->GenericMapping.GenericExecute == Expected->GenericMapping.GenericExecute, "%ls: generic execute 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->GenericMapping.GenericExecute, Expected->GenericMapping.GenericExecute);
        ok(Type->GenericMapping.GenericAll == Expected->GenericMapping.GenericAll, "%ls: generic all 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->GenericMapping.GenericAll, Expected->GenericMapping.GenericAll);
        ok(Type->ValidAccessMask == Expected->ValidAccessMask, "%ls: valid access 0x%lx, expected 0x%lx\n",
           Expected->Name, Type->ValidAccessMask, Expected->ValidAccessMask);
        ok(Type->SecurityRequired == Expected->SecurityRequired, "%ls: security required %u, expected %u\n",
           Expected->Name, Type->SecurityRequired, Expected->SecurityRequired);
        ok(Type->MaintainHandleCount == Expected->MaintainHandleCount, "%ls: maintains handle count %u, expected %u\n",
           Expected->Name, Type->MaintainHandleCount, Expected->MaintainHandleCount);
        ok(Type->PoolType == Expected->PoolType, "%ls: pool type %lu, expected %lu\n",
           Expected->Name, Type->PoolType, Expected->PoolType);
    }
}
