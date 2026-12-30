/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unloaded system images published to debugger data readers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/nt/ntsysimg.h>
#define NDEBUG
#include <debug.h>

#define MI_UNLOADED_DRIVER_COUNT 50
#define MI_SHORT_NAME_BYTES (MAXIMUM_FILENAME_LENGTH * sizeof(WCHAR))

typedef struct _MI_UNLOADED_DRIVER
{
    UNICODE_STRING Name;
    PVOID Start;
    PVOID End;
    ULONGLONG Time;
} MI_UNLOADED_DRIVER;

C_ASSERT(sizeof(MI_UNLOADED_DRIVER) == sizeof(UNICODE_STRING) + 2 * sizeof(PVOID) + sizeof(ULONGLONG));
C_ASSERT(MI_SHORT_NAME_BYTES <= UNICODE_STRING_MAX_BYTES);

static MI_UNLOADED_DRIVER MiUnloadedDrivers[MI_UNLOADED_DRIVER_COUNT];
static PWCHAR MiUnloadedNames[MI_UNLOADED_DRIVER_COUNT][2];

VOID
MiRememberUnloadedDriver(
    _In_ PKLDR_DATA_TABLE_ENTRY Entry)
{
    MI_UNLOADED_DRIVER *Record;
    PCUNICODE_STRING Name;
    ULONG_PTR Index, Base, Size;
    BOOLEAN LongName;
    PWCHAR Buffer;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(MmSystemLoadLock.OwnerThread == KeGetCurrentThread());
    ASSERT(KeAreApcsDisabled());
    ASSERT(Entry != NULL);
    ASSERT(Entry->LoadCount == 0);
    ASSERT(Entry->InLoadOrderLinks.Flink == NULL);
    ASSERT(Entry->InLoadOrderLinks.Blink == NULL);
    ASSERT(Entry->DllBase != NULL);
    ASSERT(Entry->SizeOfImage != 0);

    Name = &Entry->BaseDllName;
    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Name->Length <= Name->MaximumLength);
    if (Name->Length == 0 || Name->Length > UNICODE_STRING_MAX_BYTES)
        return;

    ASSERT(Name->Buffer != NULL);
    Base = (ULONG_PTR)Entry->DllBase;
    Size = ROUND_TO_PAGES((ULONG_PTR)Entry->SizeOfImage);
    ASSERT(Size <= MAXULONG_PTR - Base);

    Index = (ULONG_PTR)ReadPointerAcquire(&MmLastUnloadedDrivers);
    ASSERT(Index <= MI_UNLOADED_DRIVER_COUNT);
    if (Index >= MI_UNLOADED_DRIVER_COUNT)
        Index = 0;

    ASSERT(Index < RTL_NUMBER_OF(MiUnloadedDrivers));
    Record = &MiUnloadedDrivers[Index];
    ASSERT(Record->Name.Length == Record->Name.MaximumLength);
    ASSERT((Record->Name.Length == 0) == (Record->Name.Buffer == NULL));
    LongName = Name->Length > MI_SHORT_NAME_BYTES;
    Buffer = MiUnloadedNames[Index][LongName];
    if (Buffer == NULL)
    {
        Buffer = ExAllocatePoolWithTag(NonPagedPoolNx, LongName ? UNICODE_STRING_MAX_BYTES : MI_SHORT_NAME_BYTES, TAG_LDR_WSTR);
        if (Buffer == NULL)
            return;
        MiUnloadedNames[Index][LongName] = Buffer;
    }

    WriteUShortNoFence(&Record->Name.Length, 0);
    WritePointerNoFence((PVOID *)&Record->Name.Buffer, NULL);
    KeMemoryBarrier();

    RtlCopyMemory(Buffer, Name->Buffer, Name->Length);
    Record->Start = Entry->DllBase;
    Record->End = (PVOID)(Base + Size);
    Record->Time = KeQueryInterruptTime();
    Record->Name.MaximumLength = Name->Length;
    WritePointerRelease((PVOID *)&Record->Name.Buffer, Buffer);
    WriteUShortRelease(&Record->Name.Length, Name->Length);

    if (Index == 0 && ReadPointerAcquire(&MmUnloadedDrivers) == NULL)
        WritePointerRelease(&MmUnloadedDrivers, MiUnloadedDrivers);
    WritePointerRelease(&MmLastUnloadedDrivers, (PVOID)(Index + 1));
}
