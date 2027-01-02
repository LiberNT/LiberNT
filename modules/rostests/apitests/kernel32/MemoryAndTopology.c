/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and errors of the memory, NUMA and firmware table functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

BOOL WINAPI GetNumaHighestNodeNumber(PULONG HighestNodeNumber);

#define EXPECT(Call, Result, Error) \
    do { ULONGLONG Got; DWORD Last; SetLastError(0xdeadbeef); Got = (ULONG_PTR)(Call); Last = GetLastError(); \
         ok(Got == (ULONGLONG)(ULONG_PTR)(Result), "%s: result %I64x, expected %I64x\n", #Call, Got, (ULONGLONG)(ULONG_PTR)(Result)); \
         ok(Last == (Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

static void
TestVirtual(void)
{
    static const ULONG_PTR Bad[] = { 1, 0xfff, 0x1000, 0xffff, ~(ULONG_PTR)0 };
    static const DWORD Types[] = { MEM_RESERVE, MEM_COMMIT, MEM_RESERVE | MEM_COMMIT };
    MEMORY_BASIC_INFORMATION Info;
    DWORD Old, Granularity;
    ULONG_PTR Count = 1;
    ULONG Index, Type;
    PVOID Written[1], Block;

    for (Index = 0; Index < RTL_NUMBER_OF(Bad); Index++)
        for (Type = 0; Type < RTL_NUMBER_OF(Types); Type++)
            EXPECT(VirtualAlloc((PVOID)Bad[Index], 0x1000, Types[Type], PAGE_READWRITE), 0, ERROR_INVALID_PARAMETER);

    EXPECT(VirtualAllocExNuma(GetCurrentProcess(), NULL, 0x1000, MEM_RESERVE, PAGE_READWRITE, 77), 0, ERROR_INVALID_PARAMETER);
    EXPECT(VirtualProtect(NULL, 0, PAGE_READWRITE, NULL), 0, ERROR_NOACCESS);
    EXPECT(VirtualProtect(NULL, 1, PAGE_READWRITE, &Old), 0, ERROR_INVALID_ADDRESS);
    EXPECT(VirtualQuery((PVOID)~(ULONG_PTR)0, &Info, sizeof(Info)), 0, ERROR_INVALID_PARAMETER);
    EXPECT(VirtualQuery(NULL, &Info, 1), 0, ERROR_BAD_LENGTH);
    EXPECT(VirtualUnlock(&Info, 1), 0, ERROR_NOT_LOCKED);
    EXPECT(GetWriteWatch(0, &Info, 1, Written, &Count, &Granularity), 0xffffffff, ERROR_INVALID_PARAMETER);
    EXPECT(ResetWriteWatch(&Info, 1), 0xffffffff, ERROR_INVALID_PARAMETER);

    Block = VirtualAlloc(NULL, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Block != NULL, "error %lu\n", GetLastError());
    EXPECT(VirtualFree(Block, 0x3000, MEM_RELEASE), 0, ERROR_INVALID_PARAMETER);
    EXPECT(VirtualProtect((PCHAR)Block + 0x1000, 0x1000, PAGE_READONLY, &Old), TRUE, 0xdeadbeef);
    ok(Old == PAGE_READWRITE, "old protection %lx\n", Old);
    ok(VirtualQuery((PCHAR)Block + 0x1000, &Info, sizeof(Info)) == sizeof(Info), "error %lu\n", GetLastError());
    ok(Info.RegionSize == 0x1000 && Info.Protect == PAGE_READONLY, "size %Ix, protection %lx\n",
       (size_t)Info.RegionSize, Info.Protect);
    EXPECT(VirtualFree(Block, 0, MEM_RELEASE), TRUE, 0xdeadbeef);
}

static void
TestHeap(void)
{
    static const struct
    {
        DWORD Flags;
        SIZE_T Initial;
        SIZE_T Maximum;
        BOOL Grows;
    } Heaps[] =
    {
        { 0, 0, 0, TRUE },
        { 0, 0x10000, 0x1000, FALSE },
        { 0, 0x200000, 0x100000, FALSE },
        { 0x10000, 0, 0, TRUE },
        { 0, 0, 1, FALSE },
        { HEAP_GROWABLE, 0, 1, FALSE }
    };
    HANDLE Heap, List[1];
    ULONG Index;
    PVOID Block;

    for (Index = 0; Index < RTL_NUMBER_OF(Heaps); Index++)
    {
        Heap = HeapCreate(Heaps[Index].Flags, Heaps[Index].Initial, Heaps[Index].Maximum);
        ok(Heap != NULL, "heap %lu: error %lu\n", Index, GetLastError());
        if (!Heap)
            continue;
        ok(HeapAlloc(Heap, 0, 0x100) != NULL, "heap %lu holds no small block\n", Index);
        Block = HeapAlloc(Heap, 0, 0x200000);
        ok((Block != NULL) == Heaps[Index].Grows, "heap %lu: 2 MB block %p\n", Index, Block);
        EXPECT(HeapDestroy(Heap), TRUE, 0xdeadbeef);
    }
    EXPECT(HeapCreate(0, 0, (SIZE_T)1 << (sizeof(SIZE_T) * 8 - 16)), 0, ERROR_NOT_ENOUGH_MEMORY);
    EXPECT(HeapDestroy(GetProcessHeap()), FALSE, ERROR_INVALID_HANDLE);

    ok(GetProcessHeaps(0, NULL) >= 1, "no heap\n");
    ok(GetProcessHeaps(1, List) == GetProcessHeaps(0, NULL), "the count depends on the buffer\n");
}

static void
TestGlobal(void)
{
    HGLOBAL Handle;
    PVOID Pointer;
    ULONG Index;

    EXPECT(LocalAlloc(0x8000, 1), 0, ERROR_INVALID_PARAMETER);
    EXPECT(LocalAlloc(1, 1), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GlobalAlloc(1, 1), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GlobalAlloc(0x10000, 1), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GlobalFree(NULL), 0, 0xdeadbeef);
    EXPECT(LocalSize(NULL), 0, ERROR_INVALID_HANDLE);
    EXPECT(GlobalFlags(NULL), GMEM_INVALID_HANDLE, ERROR_INVALID_HANDLE);
    EXPECT(LocalLock((HLOCAL)8), 0, ERROR_INVALID_HANDLE);
    EXPECT(LocalUnlock((HLOCAL)8), 0, ERROR_INVALID_HANDLE);

    Handle = GlobalAlloc(GMEM_MOVEABLE, 0x100);
    Pointer = GlobalLock(Handle);
    ok(Pointer != NULL && Pointer != Handle, "handle %p, pointer %p\n", Handle, Pointer);
    EXPECT(GlobalFlags(Handle), 1, 0xdeadbeef);
    EXPECT(GlobalSize(Handle), 0x100, 0xdeadbeef);
    ok(GlobalHandle(Pointer) == Handle, "handle %p, expected %p\n", GlobalHandle(Pointer), Handle);
    EXPECT(GlobalUnlock(Handle), 0, ERROR_SUCCESS);
    EXPECT(GlobalUnlock(Handle), 0, ERROR_NOT_LOCKED);
    EXPECT(GlobalFree(Handle), 0, 0xdeadbeef);

    Handle = GlobalAlloc(GMEM_MOVEABLE, 0);
    EXPECT(GlobalLock(Handle), 0, ERROR_DISCARDED);
    EXPECT(GlobalFlags(Handle), GMEM_DISCARDED, 0xdeadbeef);
    EXPECT(GlobalSize(Handle), 0, 0xdeadbeef);
    EXPECT(GlobalFree(Handle), 0, 0xdeadbeef);

    Handle = LocalAlloc(LMEM_MOVEABLE | LMEM_DISCARDABLE, 1);
    EXPECT(LocalFlags(Handle), LMEM_DISCARDABLE, 0xdeadbeef);
    LocalFree(Handle);

    Handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE | GMEM_DISCARDABLE, 1);
    EXPECT(GlobalFlags(Handle), GMEM_DDESHARE | GMEM_DISCARDABLE, 0xdeadbeef);
    ok(GlobalReAlloc(Handle, 0, GMEM_MOVEABLE) == Handle, "error %lu\n", GetLastError());
    EXPECT(GlobalFlags(Handle), GMEM_DDESHARE | GMEM_DISCARDABLE | GMEM_DISCARDED, 0xdeadbeef);
    EXPECT(LocalReAlloc(Handle, 1, 0x8000), 0, ERROR_INVALID_PARAMETER);
    ok(GlobalReAlloc(Handle, 1, 0) == Handle, "error %lu\n", GetLastError());
    for (Index = 0; Index < 300; Index++)
        GlobalLock(Handle);
    EXPECT(GlobalFlags(Handle), GMEM_DDESHARE | GMEM_DISCARDABLE | 0xff, 0xdeadbeef);
    GlobalFree(Handle);
}

static void
CheckUserValue(HLOCAL Handle, PVOID Block, BOOL Moveable)
{
    PVOID Value = &Value;
    ULONG Flags = 0x55;

    ok(RtlGetUserInfoHeap(GetProcessHeap(), 0, Block, &Value, &Flags), "no user information\n");
    ok(Value == (Moveable ? (PVOID)Handle : (PVOID)&Value), "user value %p\n", Value);
    ok(Flags == (Moveable ? HEAP_SETTABLE_USER_FLAG1 : 0), "user flags %lx\n", Flags);
    ok(LocalHandle(Block) == Handle, "handle %p, expected %p\n", LocalHandle(Block), Handle);
}

static void
TestFixedBlocks(void)
{
    static const SIZE_T Sizes[] = { 12, 300, 0x20000 };
    HLOCAL Handle, Moved;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Sizes); Index++)
    {
        Handle = LocalAlloc(LMEM_FIXED, Sizes[Index]);
        CheckUserValue(Handle, Handle, FALSE);
        ok(LocalReAlloc(Handle, Sizes[Index], 0) == Handle, "size %Ix: error %lu\n", (size_t)Sizes[Index], GetLastError());
        Moved = LocalReAlloc(Handle, Sizes[Index] + 600, LMEM_MOVEABLE);
        ok(Moved != NULL, "size %Ix: error %lu\n", (size_t)Sizes[Index], GetLastError());
        CheckUserValue(Moved, Moved, FALSE);
        LocalFree(Moved);

        Handle = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, Sizes[Index]);
        CheckUserValue(Handle, Handle, FALSE);
        Handle = GlobalReAlloc(Handle, 0, GMEM_MODIFY | GMEM_MOVEABLE);
        CheckUserValue(Handle, GlobalLock(Handle), TRUE);
        GlobalUnlock(Handle);
        GlobalFree(Handle);

        Handle = LocalAlloc(LMEM_MOVEABLE, Sizes[Index]);
        CheckUserValue(Handle, LocalLock(Handle), TRUE);
        LocalUnlock(Handle);
        LocalFree(Handle);
    }

    Handle = LocalAlloc(LMEM_FIXED, 0x20000);
    EXPECT(LocalReAlloc(Handle, 0x20200, 0), 0, ERROR_NOT_ENOUGH_MEMORY);
    Moved = LocalReAlloc(Handle, 0x20200, LMEM_MOVEABLE);
    ok(Moved != NULL && Moved != Handle, "block %p stayed at %p\n", Handle, Moved);
    LocalFree(Moved);
}

static void
TestHandleTable(void)
{
    static HLOCAL Handles[0x10001];
    MEMORY_BASIC_INFORMATION Memory;
    ULONG Count, Index, Wrong = 0;

    Handles[0] = LocalAlloc(LMEM_MOVEABLE, 0);
    ok(VirtualQuery(Handles[0], &Memory, sizeof(Memory)) == sizeof(Memory), "error %lu\n", GetLastError());
    ok(Memory.State == MEM_COMMIT && Memory.RegionSize < 0x10000, "state %lx, %Ix bytes\n", Memory.State, (size_t)Memory.RegionSize);

    for (Count = 1; Count < ARRAYSIZE(Handles); Count++)
    {
        SetLastError(0xdeadbeef);
        Handles[Count] = LocalAlloc(LMEM_MOVEABLE, 0);
        if (!Handles[Count])
            break;
    }
    ok(Count > 0xf000 && Count <= 0x10000, "%lu handles\n", Count);
    ok(GetLastError() == ERROR_NOT_ENOUGH_MEMORY, "error %lu\n", GetLastError());
    for (Index = 0; Index < Count; Index++)
    {
        if (LocalFlags(Handles[Index]) != LMEM_DISCARDED || LocalFree(Handles[Index]))
            Wrong++;
    }
    ok(Wrong == 0, "%lu of %lu handles are wrong\n", Wrong, Count);
    Handles[0] = LocalAlloc(LMEM_MOVEABLE, 16);
    ok(LocalSize(Handles[0]) == 16, "error %lu\n", GetLastError());
    LocalFree(Handles[0]);
}

static void
TestNodes(void)
{
    GROUP_AFFINITY Affinity;
    PROCESSOR_NUMBER Number = { 0, 0, 0 };
    ULONGLONG Mask, Bytes;
    ULONG Highest, Processor;
    USHORT Node;
    UCHAR Small;

    EXPECT(GetNumaHighestNodeNumber(&Highest), TRUE, 0xdeadbeef);
    EXPECT(GetNumaNodeProcessorMask(0, &Mask), TRUE, 0xdeadbeef);
    ok(Mask != 0, "node 0 has no processor\n");
    EXPECT(GetNumaNodeProcessorMaskEx(0, &Affinity), TRUE, 0xdeadbeef);
    ok(Affinity.Mask == Mask && Affinity.Group == 0, "mask %Ix, group %u\n", (size_t)Affinity.Mask, Affinity.Group);
    EXPECT(GetNumaNodeProcessorMask((UCHAR)(Highest + 1), &Mask), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetNumaNodeProcessorMask(255, &Mask), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetNumaNodeProcessorMaskEx(0xffff, &Affinity), FALSE, ERROR_INVALID_PARAMETER);

    EXPECT(GetNumaProcessorNode(0, &Small), TRUE, 0xdeadbeef);
    ok(Small <= Highest, "node %u\n", Small);
    for (Processor = 63; Processor <= 255; Processor += 64)
    {
        EXPECT(GetNumaProcessorNode((UCHAR)Processor, &Small), FALSE, ERROR_INVALID_PARAMETER);
        ok(Small == 0xff, "processor %lu: node %u\n", Processor, Small);
    }
    Number.Group = 1;
    EXPECT(GetNumaProcessorNodeEx(&Number, &Node), FALSE, ERROR_INVALID_PARAMETER);
    ok(Node == 0xffff, "node %u\n", Node);
    Number.Group = 0;
    Number.Reserved = 1;
    EXPECT(GetNumaProcessorNodeEx(&Number, &Node), FALSE, ERROR_INVALID_PARAMETER);

    EXPECT(GetNumaAvailableMemoryNode(0, &Bytes), TRUE, 0xdeadbeef);
    EXPECT(GetNumaAvailableMemoryNodeEx(0xffff, &Bytes), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetNumaNodeNumberFromHandle(NULL, &Node), FALSE, ERROR_INVALID_HANDLE);
}

static void
TestSystem(void)
{
    MEMORYSTATUSEX Memory = { 3 };
    SYSTEM_INFO Info, Native;
    SIZE_T Minimum, Maximum;
    DWORD Allowed = 0, Used = 0, Length = 0, Flags;
    UINT Size;
    PVOID Buffer;

    GetSystemInfo(&Info);
    GetNativeSystemInfo(&Native);
    ok(Info.dwPageSize == 0x1000 && Info.dwAllocationGranularity == 0x10000, "page %lx, granularity %lx\n",
       Info.dwPageSize, Info.dwAllocationGranularity);
    ok(Info.lpMinimumApplicationAddress == (PVOID)0x10000, "minimum %p\n", Info.lpMinimumApplicationAddress);
    ok(Info.dwNumberOfProcessors == Native.dwNumberOfProcessors, "%lu and %lu processors\n",
       Info.dwNumberOfProcessors, Native.dwNumberOfProcessors);
    EXPECT(GetLargePageMinimum(), 0x200000, 0xdeadbeef);
    EXPECT(IsProcessorFeaturePresent(1000), FALSE, 0xdeadbeef);

    EXPECT(GlobalMemoryStatusEx(&Memory), FALSE, ERROR_INVALID_PARAMETER);
    Memory.dwLength = sizeof(Memory);
    EXPECT(GlobalMemoryStatusEx(&Memory), TRUE, 0xdeadbeef);
    ok(Memory.dwMemoryLoad <= 100 && Memory.ullAvailPhys <= Memory.ullTotalPhys, "load %lu\n", Memory.dwMemoryLoad);

    EXPECT(GetSystemRegistryQuota(&Allowed, &Used), TRUE, 0xdeadbeef);
    ok(Allowed == 0xffffffff, "quota %lx\n", Allowed);
    ok(Used != 0 && Used != 0xffffffff, "used %lx\n", Used);
    EXPECT(GetSystemRegistryQuota(NULL, NULL), TRUE, 0xdeadbeef);

    EXPECT(GetSystemFileCacheSize(&Minimum, &Maximum, &Flags), TRUE, 0xdeadbeef);
    EXPECT(SetSystemFileCacheSize(0, 0, 3), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetSystemFileCacheSize(0, 0, 0x10), FALSE, ERROR_INVALID_PARAMETER);

    EXPECT(GetLogicalProcessorInformation(NULL, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetLogicalProcessorInformation(NULL, &Length), FALSE, ERROR_INSUFFICIENT_BUFFER);
    ok(Length != 0, "no length\n");

    Size = EnumSystemFirmwareTables('RSMB', NULL, 0);
    EXPECT(EnumSystemFirmwareTables('RSMB', NULL, 0), 4, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(EnumSystemFirmwareTables('RSMB', &Flags, 2), 4, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(EnumSystemFirmwareTables('RSMB', &Flags, 4), 4, ERROR_SUCCESS);
    EXPECT(EnumSystemFirmwareTables('RSMB', (PVOID)1, 4096), 4, ERROR_NOACCESS);
    EXPECT(EnumSystemFirmwareTables('XXXX', NULL, 0), 0, ERROR_INVALID_FUNCTION);
    Size = GetSystemFirmwareTable('ACPI', 'PCAF', NULL, 0);
    ok(Size != 0 && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "size %u, error %lu\n", Size, GetLastError());
    Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
    EXPECT(GetSystemFirmwareTable('ACPI', 'PCAF', Buffer, 1), Size, ERROR_INSUFFICIENT_BUFFER);
    EXPECT(GetSystemFirmwareTable('ACPI', 'PCAF', Buffer, Size), Size, ERROR_SUCCESS);
    EXPECT(GetSystemFirmwareTable('ACPI', 'PCAF', (PVOID)1, Size), Size, ERROR_NOACCESS);
    HeapFree(GetProcessHeap(), 0, Buffer);
    EXPECT(GetSystemFirmwareTable('XXXX', 0, NULL, 0), 0, ERROR_INVALID_FUNCTION);

    EXPECT(GetFirmwareEnvironmentVariableW(NULL, NULL, NULL, 0), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetFirmwareEnvironmentVariableA(NULL, NULL, NULL, 0), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetFirmwareEnvironmentVariableW(L"x", NULL, NULL, 0), 0, ERROR_INVALID_PARAMETER);
    EXPECT(GetFirmwareEnvironmentVariableW(L"x", L"bad", NULL, 0), 0, ERROR_INVALID_PARAMETER);
}

static void
TestUnusablePointers(void)
{
    PUCHAR ReadOnly = VirtualAlloc(NULL, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READONLY);
    PVOID Reserved = (PUCHAR)VirtualAlloc(NULL, 0x1000, MEM_RESERVE, PAGE_READWRITE) + 0x100;
    PVOID System = (PVOID)(LONG_PTR)(LONG)0xdeadbee0;

    ok(ReadOnly != NULL, "error %lu\n", GetLastError());
    EXPECT(GlobalLock(ReadOnly + 0x40), ReadOnly + 0x40, 0xdeadbeef);
    EXPECT(LocalLock(ReadOnly + 0x40), ReadOnly + 0x40, 0xdeadbeef);
    EXPECT(GlobalLock(Reserved), Reserved, 0xdeadbeef);
    EXPECT(LocalLock(Reserved), Reserved, 0xdeadbeef);
    EXPECT(GlobalUnlock(Reserved), TRUE, 0xdeadbeef);
    EXPECT(LocalUnlock(Reserved), FALSE, ERROR_NOT_LOCKED);
    EXPECT(GlobalSize(Reserved), 0, ERROR_INVALID_HANDLE);
    EXPECT(LocalSize(Reserved), 0, ERROR_INVALID_HANDLE);
    EXPECT(GlobalHandle(Reserved), 0, ERROR_NOACCESS);
    EXPECT(LocalHandle(Reserved), 0, ERROR_NOACCESS);
    EXPECT(GlobalLock(System), 0, ERROR_INVALID_HANDLE);
    EXPECT(LocalLock(System), 0, 0xdeadbeef);
    VirtualFree(ReadOnly, 0, MEM_RELEASE);
    VirtualFree((PUCHAR)Reserved - 0x100, 0, MEM_RELEASE);
}

START_TEST(MemoryAndTopology)
{
    TestVirtual();
    TestHeap();
    TestFixedBlocks();
    TestHandleTable();
    TestGlobal();
    TestUnusablePointers();
    TestNodes();
    TestSystem();
}
