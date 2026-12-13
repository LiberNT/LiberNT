/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Contiguous memory and large pages after rounds of single-page allocations that leave a few pages behind
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define ROUNDS 24
#define KEEP_EVERY 64
#define MAXIMUM_ROUND (256 * 1024 * 1024)

START_TEST(MmContiguousAfterBurst)
{
    SYSTEM_BASIC_INFORMATION Basic;
    PHYSICAL_ADDRESS Low, High, Boundary;
    PUCHAR Kept[ROUNDS], Transient;
    SIZE_T RoundSize, KeptSize, Size, Index, Pages;
    ULONG Large = SharedUserData->LargePageMinimum;
    ULONG Round, Done = 0, Wrong = 0;
    PVOID Contiguous, LargeBase = NULL;
    NTSTATUS Status;

    Status = ZwQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    RoundSize = ((SIZE_T)Basic.NumberOfPhysicalPages / 8) * PAGE_SIZE;
    if (RoundSize > MAXIMUM_ROUND)
        RoundSize = MAXIMUM_ROUND;
    RoundSize &= ~((SIZE_T)KEEP_EVERY * PAGE_SIZE - 1);
    Pages = RoundSize / PAGE_SIZE;
    KeptSize = RoundSize / KEEP_EVERY;
    trace("%d rounds of %Iu MB of single pages, one page in %d kept\n", ROUNDS, RoundSize >> 20, KEEP_EVERY);

    RtlZeroMemory(Kept, sizeof(Kept));
    for (Round = 0; Round < ROUNDS; Round++)
    {
        Size = KeptSize;
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), (PVOID *)&Kept[Round], 0, &Size, MEM_RESERVE | MEM_COMMIT,
                                         PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
            break;
        Done++;

        Transient = NULL;
        Size = RoundSize;
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), (PVOID *)&Transient, 0, &Size, MEM_RESERVE | MEM_COMMIT,
                                         PAGE_READWRITE);
        if (!NT_SUCCESS(Status))
            break;

        KmtStartSeh()
            for (Index = 0; Index < Pages; Index++)
            {
                if (Index % KEEP_EVERY == 0)
                    Kept[Round][(Index / KEEP_EVERY) * PAGE_SIZE] = (UCHAR)(Round + Index / KEEP_EVERY);
                else
                    Transient[Index * PAGE_SIZE] = (UCHAR)Index;
            }
        KmtEndSeh(STATUS_SUCCESS);

        Size = 0;
        Status = ZwFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&Transient, &Size, MEM_RELEASE);
        if (!NT_SUCCESS(Status))
            break;
    }
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Done, (ULONG)ROUNDS);

    Low.QuadPart = 0;
    High.QuadPart = -1;
    Boundary.QuadPart = 0;
    Contiguous = MmAllocateContiguousMemorySpecifyCache(1024 * PAGE_SIZE, Low, High, Boundary, MmCached);
    ok(Contiguous != NULL, "no 4 MB of contiguous memory while %Iu MB of single pages are in use\n", (Done * KeptSize) >> 20);
    if (Contiguous)
        MmFreeContiguousMemorySpecifyCache(Contiguous, 1024 * PAGE_SIZE, MmCached);

    if (Large >= PAGE_SIZE)
    {
        Size = 2 * (SIZE_T)Large;
        Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &LargeBase, 0, &Size,
                                         MEM_RESERVE | MEM_COMMIT | MEM_LARGE_PAGES, PAGE_READWRITE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Size = 0;
            ZwFreeVirtualMemory(NtCurrentProcess(), &LargeBase, &Size, MEM_RELEASE);
        }
    }

    for (Round = 0; Round < Done; Round++)
    {
        KmtStartSeh()
            for (Index = 0; Index < Pages / KEEP_EVERY; Index++)
            {
                if (Kept[Round][Index * PAGE_SIZE] != (UCHAR)(Round + Index))
                    Wrong++;
            }
        KmtEndSeh(STATUS_SUCCESS);

        Size = 0;
        Status = ZwFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&Kept[Round], &Size, MEM_RELEASE);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    ok_eq_ulong(Wrong, 0UL);
}
