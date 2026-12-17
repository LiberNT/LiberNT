/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for MEM_RESET and MEM_RESET_UNDO
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#ifndef MEM_RESET_UNDO
#define MEM_RESET_UNDO 0x1000000
#endif

#define PAGES 8
#define FILL  0x5a

static NTSTATUS Request(void *Address, SIZE_T Size, ULONG Type, ULONG Protect)
{
    PVOID Base = Address;

    return NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, Type, Protect);
}

static NTSTATUS Reset(BYTE *Memory, UINT First, UINT Count)
{
    return Request(Memory + First * PAGE_SIZE, Count * PAGE_SIZE, MEM_RESET, PAGE_NOACCESS);
}

/* Undoes the reset of every page alone, a set bit of the mask stands for a page whose contents were kept */
static ULONG UndoEach(BYTE *Memory, UINT Count)
{
    ULONG Kept = 0;
    UINT i;

    for (i = 0; i < Count; i++)
    {
        NTSTATUS Status = Request(Memory + i * PAGE_SIZE, PAGE_SIZE, MEM_RESET_UNDO, PAGE_NOACCESS);

        ok(Status == STATUS_SUCCESS || Status == STATUS_PTE_CHANGED, "page %u: 0x%08lx\n", i, Status);
        if (Status == STATUS_SUCCESS)
            Kept |= 1u << i;
    }
    return Kept;
}

static BYTE *NewMemory(UINT Count)
{
    BYTE *Memory = VirtualAlloc(NULL, Count * PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);

    ok(Memory != NULL, "no memory\n");
    if (Memory)
        FillMemory(Memory, Count * PAGE_SIZE, FILL);
    return Memory;
}

static void TestParameters(void)
{
    static const struct
    {
        ULONG Protect;
        BOOL Valid;
    } Protections[] =
    {
        { PAGE_READWRITE, TRUE }, { PAGE_READONLY, TRUE }, { PAGE_NOACCESS, TRUE }, { PAGE_EXECUTE_READWRITE, TRUE },
        { PAGE_READWRITE | PAGE_GUARD, TRUE }, { 0, FALSE }, { 3, FALSE }, { PAGE_GUARD, FALSE }, { 0x1234, FALSE }
    };
    static const ULONG Types[] =
    {
        MEM_RESET | MEM_RESET_UNDO, MEM_RESET_UNDO | MEM_COMMIT, MEM_RESET_UNDO | MEM_RESERVE, MEM_RESET_UNDO | MEM_TOP_DOWN,
        MEM_RESET | MEM_COMMIT, MEM_RESET | MEM_RESERVE
    };
    BYTE *Memory = NewMemory(PAGES);
    UINT i;

    if (!Memory)
        return;
    for (i = 0; i < _countof(Protections); i++)
    {
        const NTSTATUS Expected = Protections[i].Valid ? STATUS_SUCCESS : STATUS_INVALID_PAGE_PROTECTION;
        /* Windows 11 24H2 refuses unknown protection bits with another status */
        const NTSTATUS Older = Protections[i].Protect == 0x1234 ? STATUS_NOT_SUPPORTED : Expected;
        NTSTATUS Status = Request(Memory, 2 * PAGE_SIZE, MEM_RESET, Protections[i].Protect);

        ok(Status == Expected || broken(Status == Older), "reset with 0x%lx: 0x%08lx\n", Protections[i].Protect, Status);
        Status = Request(Memory, 2 * PAGE_SIZE, MEM_RESET_UNDO, Protections[i].Protect);
        ok(Status == Expected || broken(Status == Older), "undo with 0x%lx: 0x%08lx\n", Protections[i].Protect, Status);
    }
    for (i = 0; i < _countof(Types); i++)
        ok(Request(Memory, PAGE_SIZE, Types[i], PAGE_READWRITE) == STATUS_INVALID_PARAMETER, "type 0x%lx\n", Types[i]);

    ok_hex(Request(Memory, 0, MEM_RESET, PAGE_READWRITE), STATUS_INVALID_PARAMETER);
    ok_hex(Request(Memory, 0, MEM_RESET_UNDO, PAGE_READWRITE), STATUS_INVALID_PARAMETER);
    ok_hex(Request(NULL, PAGE_SIZE, MEM_RESET, PAGE_READWRITE), STATUS_CONFLICTING_ADDRESSES);
    ok_hex(Request(NULL, PAGE_SIZE, MEM_RESET_UNDO, PAGE_READWRITE), STATUS_CONFLICTING_ADDRESSES);
    ok_hex(UndoEach(Memory, PAGES), 0);
    VirtualFree(Memory, 0, MEM_RELEASE);

    ok_hex(Request(Memory, PAGE_SIZE, MEM_RESET, PAGE_READWRITE), STATUS_CONFLICTING_ADDRESSES);
    ok_hex(Request(Memory, PAGE_SIZE, MEM_RESET_UNDO, PAGE_READWRITE), STATUS_CONFLICTING_ADDRESSES);
    ok_hex(Request(GetModuleHandleW(NULL), PAGE_SIZE, MEM_RESET, PAGE_NOACCESS), STATUS_USER_MAPPED_FILE);
    ok_hex(Request(GetModuleHandleW(NULL), PAGE_SIZE, MEM_RESET_UNDO, PAGE_NOACCESS), STATUS_USER_MAPPED_FILE);
}

static void TestRanges(void)
{
    static const struct
    {
        ULONG Offset, Size;
        ULONG Pages;
    } Tests[] =
    {
        { 0, 0x1000, 0x01 }, { 1, 0x1000, 0 }, { 1, 0x1001, 0 }, { 1, 0x1fff, 0x02 }, { 1, 0x2000, 0x02 }, { 1, 0x2fff, 0x06 },
        { 0, 1, 0 }, { 0, 0xfff, 0 }, { 0, 0x1001, 0x01 }, { 0, 0x1fff, 0x01 }, { 0xfff, 1, 0 }, { 0xfff, 2, 0 },
        { 0xfff, 0x1001, 0x02 }, { 0xfff, 0x1002, 0x02 }, { 0x800, 0x1800, 0x02 }, { 0x1000, 0x1001, 0x02 },
        { 0xfff, 0x2001, 0x06 }, { 1, 0x5000, 0x1e }, { 0x3001, 0x2000, 0x10 }, { 0, 0x6000, 0x3f }, { 0, 0x7000, 0x3f },
        { 0x5000, 0x1001, 0x20 }, { 0x5001, 0xfff, 0 }, { 0x5001, 0x1000, 0 }
    };
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        BYTE *Memory = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_READWRITE);
        PVOID Base = Memory + Tests[i].Offset;
        SIZE_T Size = Tests[i].Size;
        ULONG Kept;
        NTSTATUS Status;

        ok(VirtualAlloc(Memory, 6 * PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE) == Memory, "error %lu\n", GetLastError());
        FillMemory(Memory, 6 * PAGE_SIZE, FILL);
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_RESET, PAGE_READWRITE);
        ok(Status == (Tests[i].Pages ? STATUS_SUCCESS : STATUS_CONFLICTING_ADDRESSES), "0x%lx+0x%lx: 0x%08lx\n",
           Tests[i].Offset, Tests[i].Size, Status);
        if (Tests[i].Pages)
        {
            const SIZE_T Start = ROUND_TO_PAGES(Tests[i].Offset);
            const SIZE_T End = (Tests[i].Offset + Tests[i].Size) & ~(SIZE_T)(PAGE_SIZE - 1);

            ok(Base == Memory + Start && Size == End - Start, "0x%lx+0x%lx: returned 0x%Ix+0x%Ix\n", Tests[i].Offset,
               Tests[i].Size, (size_t)((BYTE *)Base - Memory), (size_t)Size);
        }
        else
        {
            ok(Base == Memory + Tests[i].Offset && Size == Tests[i].Size, "0x%lx+0x%lx: a refused call returned 0x%Ix+0x%Ix\n",
               Tests[i].Offset, Tests[i].Size, (size_t)((BYTE *)Base - Memory), (size_t)Size);
        }
        Kept = UndoEach(Memory, 6);
        ok(Kept == Tests[i].Pages, "0x%lx+0x%lx: reset the pages 0x%lx, not 0x%lx\n", Tests[i].Offset, Tests[i].Size, Kept,
           Tests[i].Pages);
        VirtualFree(Memory, 0, MEM_RELEASE);
    }
}

static void TestContents(void)
{
    BYTE *Memory = NewMemory(PAGES);
    DWORD Old;
    UINT i;

    if (!Memory)
        return;

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok_hex(UndoEach(Memory, PAGES), 0xff);
    ok_hex(UndoEach(Memory, PAGES), 0);
    for (i = 0; i < PAGES; i++)
        ok(Memory[i * PAGE_SIZE] == FILL, "page %u holds 0x%x\n", i, Memory[i * PAGE_SIZE]);

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(Memory[0] == FILL && Memory[PAGE_SIZE] == FILL, "a read lost the contents\n");
    ok_hex(UndoEach(Memory, PAGES), 0xff);

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    Memory[0] = 1;
    Memory[2 * PAGE_SIZE] = 2;
    ok_hex(UndoEach(Memory, PAGES), 0xfa);
    ok(Memory[0] == 1 && Memory[2 * PAGE_SIZE] == 2, "a write got lost\n");

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    Memory[0] = 3;
    ok_hex(Reset(Memory, 0, 1), STATUS_SUCCESS);
    ok_hex(UndoEach(Memory, PAGES), 0xff);

    ok_hex(Reset(Memory, 2, 2), STATUS_SUCCESS);
    ok_hex(Request(Memory, PAGES * PAGE_SIZE, MEM_RESET_UNDO, PAGE_NOACCESS), STATUS_PTE_CHANGED);
    ok_hex(UndoEach(Memory, PAGES), 0);

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(VirtualProtect(Memory, PAGE_SIZE, PAGE_READONLY, &Old), "error %lu\n", GetLastError());
    ok(VirtualProtect(Memory + PAGE_SIZE, PAGE_SIZE, PAGE_NOACCESS, &Old), "error %lu\n", GetLastError());
    ok_hex(UndoEach(Memory, PAGES), 0xff);
    ok_hex(Reset(Memory, 0, 2), STATUS_SUCCESS);
    ok_hex(UndoEach(Memory, 2), 0x3);
    ok(VirtualProtect(Memory, 2 * PAGE_SIZE, PAGE_READWRITE, &Old), "error %lu\n", GetLastError());

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(VirtualLock(Memory, PAGE_SIZE), "error %lu\n", GetLastError());
    ok(VirtualUnlock(Memory, PAGE_SIZE), "error %lu\n", GetLastError());
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    ok_hex(UndoEach(Memory, PAGES), 0xff);

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    ok(Memory[0] == 3, "a read after a trim found 0x%x\n", Memory[0]);
    Memory[PAGE_SIZE] = 4;
    ok_hex(UndoEach(Memory, PAGES), 0xfd);

    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(VirtualAlloc(Memory, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE) != NULL, "error %lu\n", GetLastError());
    ok(VirtualFree(Memory + PAGE_SIZE, 2 * PAGE_SIZE, MEM_DECOMMIT), "error %lu\n", GetLastError());
    ok(VirtualAlloc(Memory + PAGE_SIZE, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE) != NULL, "error %lu\n", GetLastError());
    ok_hex(UndoEach(Memory, PAGES), 0xf9);
    ok(Memory[PAGE_SIZE] == 0, "a new page holds 0x%x\n", Memory[PAGE_SIZE]);
    VirtualFree(Memory, 0, MEM_RELEASE);

    Memory = VirtualAlloc(NULL, PAGES * PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok_hex(UndoEach(Memory, PAGES), 0);
    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(Memory[0] == 0, "a fresh page holds 0x%x\n", Memory[0]);
    Memory[PAGE_SIZE] = 1;
    ok_hex(UndoEach(Memory, PAGES), 0xfc);
    VirtualFree(Memory, 0, MEM_RELEASE);
}

static void TestOtherProcessAccess(void)
{
    BYTE *Memory = NewMemory(PAGES);
    BYTE Value = 9;
    SIZE_T Done;

    if (!Memory)
        return;
    ok_hex(Reset(Memory, 0, PAGES), STATUS_SUCCESS);
    ok(ReadProcessMemory(GetCurrentProcess(), Memory + PAGE_SIZE, &Value, 1, &Done) && Value == FILL, "read 0x%x\n", Value);
    Value = 9;
    ok(WriteProcessMemory(GetCurrentProcess(), Memory + 2 * PAGE_SIZE, &Value, 1, &Done), "error %lu\n", GetLastError());
    ok_hex(UndoEach(Memory, PAGES), 0xfb);
    ok(Memory[2 * PAGE_SIZE] == 9, "the write got lost\n");
    VirtualFree(Memory, 0, MEM_RELEASE);
}

static void TestSection(void)
{
    HANDLE Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, PAGES * PAGE_SIZE, NULL);
    ULONG Kept;
    BYTE *First = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0), *Second = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);

    ok(First && Second, "views %p and %p\n", First, Second);
    if (!First || !Second)
        return;
    FillMemory(First, PAGES * PAGE_SIZE, FILL);

    ok_hex(UndoEach(First, PAGES), 0);
    ok_hex(UndoEach(Second, PAGES), 0);
    ok_hex(Reset(First, 0, 3), STATUS_SUCCESS);
    ok_hex(UndoEach(Second, PAGES), 0x07);
    ok_hex(UndoEach(First, PAGES), 0);

    ok_hex(Reset(First, 1, 2), STATUS_SUCCESS);
    First[PAGE_SIZE] = 1;
    Second[2 * PAGE_SIZE] = 2;
    /* A view only notices its own writes */
    Kept = UndoEach(Second, PAGES);
    ok(Kept & 0x02, "a write through the other view lost the page\n");
    ok(!(Kept & 0x04), "a write through the view kept the page\n");
    ok(!(Kept & ~0x06), "pages 0x%lx were kept\n", Kept);
    ok_hex(UndoEach(First, PAGES), 0);
    ok(Second[PAGE_SIZE] == 1 && First[2 * PAGE_SIZE] == 2 && First[0] == FILL, "the contents are 0x%x 0x%x 0x%x\n",
       First[0], First[PAGE_SIZE], First[2 * PAGE_SIZE]);

    ok_hex(Reset(First, 0, 2), STATUS_SUCCESS);
    ok_hex(Reset(Second, 1, 2), STATUS_SUCCESS);
    ok_hex(UndoEach(First, PAGES), 0x07);

    First[4 * PAGE_SIZE] = 1;
    Second[5 * PAGE_SIZE] = 2;
    ok_hex(Reset(First, 4, 2), STATUS_SUCCESS);
    /* Windows 11 26H1 also forgets what the other view wrote before */
    Kept = UndoEach(Second, PAGES);
    ok(Kept == 0x10 || broken(Kept == 0x30), "pages 0x%lx were kept\n", Kept);
    ok_hex(UndoEach(First, PAGES), 0);
    ok_hex(Reset(Second, 4, 2), STATUS_SUCCESS);
    ok_hex(UndoEach(Second, PAGES), 0x30);

    ok_hex(Reset(First, 0, 2), STATUS_SUCCESS);
    ok(UnmapViewOfFile(First), "error %lu\n", GetLastError());
    ok_hex(UndoEach(Second, PAGES), 0x03);
    ok_hex(Reset(Second, 4, 2), STATUS_SUCCESS);
    ok(UnmapViewOfFile(Second), "error %lu\n", GetLastError());
    First = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
    ok(First != NULL, "error %lu\n", GetLastError());
    if (First)
    {
        ok_hex(UndoEach(First, PAGES), 0x30);
        ok_hex(UndoEach(First, PAGES), 0);
        UnmapViewOfFile(First);
    }
    CloseHandle(Section);
}

/* A model of the kept pages against random operations: the kernel has to agree after every step */
static void TestRandom(void)
{
    enum { Steps = 4000, Count = 32 };
    BYTE *Memory = NewMemory(Count);
    BYTE Contents[Count];
    ULONG Seed = 1, Marked = 0, Untouched = 0, Wrong = 0, Step;

    if (!Memory)
        return;
    FillMemory(Contents, sizeof(Contents), FILL);
    for (Step = 0; Step < Steps && Wrong < 5; Step++)
    {
        ULONG First, Length, Range, Operation;
        NTSTATUS Status;
        UINT i;

        Seed = Seed * 1103515245u + 12345u;
        First = (Seed >> 16) % Count;
        Seed = Seed * 1103515245u + 12345u;
        Length = 1 + (Seed >> 16) % min(6, Count - First);
        Seed = Seed * 1103515245u + 12345u;
        Operation = (Seed >> 16) % 7;
        Range = ((1u << Length) - 1) << First;

        switch (Operation)
        {
            case 0:
            case 1:
                Status = Reset(Memory, First, Length);
                if (Status != STATUS_SUCCESS)
                    Wrong++, ok(FALSE, "step %lu: reset 0x%08lx\n", Step, Status);
                Marked |= Range;
                break;

            case 2:
                for (i = First; i < First + Length; i++)
                    Memory[i * PAGE_SIZE] = Contents[i] = (BYTE)Step;
                Marked &= ~Range;
                Untouched &= ~Range;
                break;

            case 3:
                for (i = First; i < First + Length; i++)
                {
                    if (!(Untouched & (1u << i)) && Memory[i * PAGE_SIZE] != Contents[i])
                        Wrong++, ok(FALSE, "step %lu: page %u holds 0x%x, not 0x%x\n", Step, i, Memory[i * PAGE_SIZE], Contents[i]);
                }
                break;

            case 4:
                Status = Request(Memory + First * PAGE_SIZE, Length * PAGE_SIZE, MEM_RESET_UNDO, PAGE_NOACCESS);
                if (Status != ((Marked & Range) == Range ? STATUS_SUCCESS : STATUS_PTE_CHANGED))
                    Wrong++, ok(FALSE, "step %lu: undo of 0x%lx with 0x%lx marked: 0x%08lx\n", Step, Range, Marked, Status);
                Marked &= ~Range;
                break;

            case 5:
                if (!((Seed >> 8) & 3))
                    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
                break;

            default:
                VirtualFree(Memory + First * PAGE_SIZE, PAGE_SIZE, MEM_DECOMMIT);
                VirtualAlloc(Memory + First * PAGE_SIZE, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE);
                Contents[First] = 0;
                Marked &= ~(1u << First);
                Untouched |= 1u << First;
                break;
        }
    }
    ok(!Wrong, "%lu steps went wrong\n", Wrong);
    VirtualFree(Memory, 0, MEM_RELEASE);
}

START_TEST(NtAllocateVirtualMemoryReset)
{
    TestParameters();
    TestRanges();
    TestContents();
    TestOtherProcessAccess();
    TestSection();
    TestRandom();
}
