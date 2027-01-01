/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unloaded image history in the system image loader fixture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef struct _TEST_UNLOADED_DRIVER
{
    UNICODE_STRING Name;
    PVOID Start;
    PVOID End;
    ULONGLONG Time;
} TEST_UNLOADED_DRIVER;

static ULONGLONG ReadDuringReplacement(VOID)
{
    TEST_UNLOADED_DRIVER *Table = MmUnloadedDrivers;
    ULONG_PTR Index = (ULONG_PTR)MmLastUnloadedDrivers;

    HOST_CHECK(MmSystemLoadLock.OwnerThread == KeGetCurrentThread());
    HOST_CHECK(Index <= 50);
    if (Table && Index <= 50)
    {
        HOST_CHECK(Table[Index % 50].Name.Length == 0);
        HOST_CHECK(Table[Index % 50].Name.Buffer == NULL);
    }
    return KeQueryInterruptTime();
}

#undef KeQueryInterruptTime
#define KeQueryInterruptTime() ReadDuringReplacement()
#include "ntos/mm/nt/ntunloaded.c"
#undef KeQueryInterruptTime

static WCHAR LongName[UNICODE_STRING_MAX_CHARS];

static VOID SetLongName(PKLDR_DATA_TABLE_ENTRY Entry)
{
    RtlFillMemory(LongName, sizeof(LongName), 'L');
    Entry->BaseDllName.Buffer = LongName;
    Entry->BaseDllName.Length = Entry->BaseDllName.MaximumLength = sizeof(LongName);
}

static VOID UnloadWithoutRecord(BOOLEAN EmptyName)
{
    PVOID Table = MmUnloadedDrivers, Cursor = MmLastUnloadedDrivers;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PKLDR_DATA_TABLE_ENTRY Entry;
    PVOID Module;

    HOST_CHECK(Load(&Module) == STATUS_SUCCESS);
    if (!Module)
        return;

    Entry = Module;
    Entry->Flags &= ~LDRP_DEBUG_SYMBOLS_LOADED;
    if (EmptyName)
        Entry->BaseDllName.Length = 0;
    else if (Table != NULL)
        SetLongName(Entry);
    HostPoolFailAfter = 0;
    HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
    HOST_CHECK(HostPoolFailAfter == (EmptyName ? 0 : -1));
    HostPoolFailAfter = -1;
    HOST_CHECK(MmUnloadedDrivers == Table);
    HOST_CHECK(MmLastUnloadedDrivers == Cursor);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    HOST_CHECK(SectionReferences == 0 && IsListEmpty(&Published));
    HOST_CHECK(MmSystemLoadLock.OwnerThread == NULL);
}

static VOID CheckUnloadedDrivers(VOID)
{
    TEST_UNLOADED_DRIVER *Table = MmUnloadedDrivers;
    TEST_UNLOADED_DRIVER First, Last;
    PKLDR_DATA_TABLE_ENTRY Entry;
    PVOID Module;
    ULONG i, Outstanding;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"image.sys");

    HOST_CHECK((ULONG_PTR)MmLastUnloadedDrivers == 1);
    if (!Table)
        return;

    HOST_CHECK(RtlEqualUnicodeString(&Table[0].Name, &Name, FALSE));
    HOST_CHECK(Table[0].Name.MaximumLength == Name.Length);
    HOST_CHECK(Table[0].Start == TargetImage);
    HOST_CHECK((ULONG_PTR)Table[0].End == (ULONG_PTR)TargetImage + ROUND_TO_PAGES(TEST_IMAGE_SIZE));
    HOST_CHECK(Table[0].Time == 0x100000001ULL);
    HOST_CHECK(Table[1].Name.Length == 0 && Table[1].Name.Buffer == NULL);
    First = Table[0];

    for (i = 1; i < 50; i++)
    {
        HOST_CHECK(Load(&Module) == STATUS_SUCCESS);
        if (!Module)
            return;
        Entry = Module;
        Entry->BaseDllName.Buffer[0] = L'A' + i;
        HostSetInterruptTime(0x100000001ULL + i);
        HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
        HOST_CHECK(SectionReferences == 0 && IsListEmpty(&Published));
        HOST_CHECK(MmUnloadedDrivers == Table);
        HOST_CHECK((ULONG_PTR)MmLastUnloadedDrivers == i + 1);
        HOST_CHECK(Table[i].Time == 0x100000001ULL + i);
        HOST_CHECK(Table[i].Name.Length == Name.Length && Table[i].Name.Buffer && Table[i].Name.Buffer[0] == L'A' + i);
        HOST_CHECK(Table[0].Name.Buffer == First.Name.Buffer);
    }

    Last = Table[49];
    Outstanding = HostPoolAllocations - HostPoolFrees;
    UnloadWithoutRecord(TRUE);
    UnloadWithoutRecord(FALSE);
    HOST_CHECK(RtlEqualMemory(&Table[0], &First, sizeof(First)));
    HOST_CHECK(RtlEqualUnicodeString(&Table[0].Name, &Name, FALSE));

    HOST_CHECK(Load(&Module) == STATUS_SUCCESS);
    if (!Module)
        return;
    Entry = Module;
    Entry->BaseDllName.Buffer[0] = L'X';
    HostSetInterruptTime(0x100000033ULL);
    HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
    HOST_CHECK((ULONG_PTR)MmLastUnloadedDrivers == 1);
    HOST_CHECK(MmUnloadedDrivers == Table);
    HOST_CHECK(Table[0].Name.Length == Name.Length && Table[0].Name.Buffer && Table[0].Name.Buffer[0] == L'X');
    HOST_CHECK(Table[0].Time == 0x100000033ULL);
    HOST_CHECK(RtlEqualMemory(&Table[49], &Last, sizeof(Last)));
    HOST_CHECK(Table[49].Name.Buffer != NULL && Table[49].Name.Buffer[0] == L'A' + 49);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    HOST_CHECK(SectionReferences == 0 && IsListEmpty(&Published));

    HOST_CHECK(Load(&Module) == STATUS_SUCCESS);
    if (!Module)
        return;
    Entry = Module;
    Entry->Flags &= ~LDRP_DEBUG_SYMBOLS_LOADED;
    SetLongName(Entry);
    HOST_CHECK(MmUnloadSystemImage(Module) == STATUS_SUCCESS);
    HOST_CHECK((ULONG_PTR)MmLastUnloadedDrivers == 2);
    HOST_CHECK(Table[1].Name.Length == sizeof(LongName));
    HOST_CHECK(Table[1].Name.MaximumLength == sizeof(LongName));
    HOST_CHECK(Table[1].Name.Buffer != LongName);
    HOST_CHECK(Table[1].Name.Length == sizeof(LongName) && Table[1].Name.Buffer &&
               RtlEqualMemory(Table[1].Name.Buffer, LongName, sizeof(LongName)));
    HOST_CHECK(SectionReferences == 0 && IsListEmpty(&Published));
}
