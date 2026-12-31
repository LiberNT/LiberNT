/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            lib/rtl/heappage.c
 * PURPOSE:         RTL Page Heap implementation
 * PROGRAMMERS:     Copyright 2011 Aleksey Bragin
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <heap.h>
#include <libernt/verifier.h>

#define NDEBUG
#include <debug.h>

#define PAGE_HEAP_ALLOCATED_FILL 0xC0
#define PAGE_HEAP_FREED_FILL 0xF0
#define PAGE_HEAP_SUFFIX_FILL 0xD0
#define PAGE_HEAP_DELAYED_BYTES 0x100000

typedef struct _PAGE_HEAP
{
    HEAP Header;
    HEAP_LOCK LockStorage;
    PHEAP_LOCK Lock;
    HANDLE NodeHeap;
    RTL_AVL_TABLE Blocks;
    LIST_ENTRY Delayed;
    SIZE_T DelayedBytes;
} PAGE_HEAP, *PPAGE_HEAP;

typedef struct _PAGE_HEAP_BLOCK
{
    PUCHAR User;
    PVOID Base;
    SIZE_T CommitSize;
    SIZE_T Size;
    PVOID UserValue;
    ULONG UserFlags;
    BOOLEAN Busy;
    LIST_ENTRY DelayedEntry;
} PAGE_HEAP_BLOCK, *PPAGE_HEAP_BLOCK;

#define PAGE_HEAP_HEADER_FILL 0xEE

C_ASSERT(FIELD_OFFSET(PAGE_HEAP, Header) == 0);
C_ASSERT(sizeof(PAGE_HEAP) <= PAGE_SIZE);

VOID NTAPI AVrfInternalHeapFreeNotification(PVOID AllocationBase, SIZE_T AllocationSize);

BOOLEAN RtlpPageHeapEnabled = FALSE;
ULONG RtlpDphGlobalFlags;

static RTL_GENERIC_COMPARE_RESULTS NTAPI
RtlpComparePageBlocks(PRTL_AVL_TABLE Table, PVOID First, PVOID Second)
{
    PUCHAR FirstUser = ((PPAGE_HEAP_BLOCK)First)->User, SecondUser = ((PPAGE_HEAP_BLOCK)Second)->User;

    UNREFERENCED_PARAMETER(Table);
    if (FirstUser < SecondUser)
        return GenericLessThan;
    return (FirstUser > SecondUser) ? GenericGreaterThan : GenericEqual;
}

static PVOID NTAPI
RtlpAllocatePageNode(PRTL_AVL_TABLE Table, CLONG Size)
{
    return RtlAllocateHeap(((PPAGE_HEAP)Table->TableContext)->NodeHeap, 0, Size);
}

static VOID NTAPI
RtlpFreePageNode(PRTL_AVL_TABLE Table, PVOID Node)
{
    RtlFreeHeap(((PPAGE_HEAP)Table->TableContext)->NodeHeap, 0, Node);
}

static BOOLEAN
RtlpPageHeapExecutable(PPAGE_HEAP PageHeap)
{
    return (PageHeap->Header.Flags & HEAP_CREATE_ENABLE_EXECUTE) != 0;
}

static VOID
RtlpReleasePages(PPAGE_HEAP PageHeap, PVOID Base)
{
    SIZE_T Size = 0;
    NTSTATUS Status;

    Status = RtlpFreeHeapMemory(RtlpPageHeapExecutable(PageHeap), &Base, &Size, MEM_RELEASE);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
}

static PPAGE_HEAP_BLOCK
RtlpFindPageBlock(PPAGE_HEAP PageHeap, PVOID Ptr)
{
    PAGE_HEAP_BLOCK Key;

    Key.User = Ptr;
    return RtlLookupElementGenericTableAvl(&PageHeap->Blocks, &Key);
}

static BOOLEAN
RtlpPageBlockIntact(PPAGE_HEAP_BLOCK Block)
{
    PUCHAR Byte, End = (PUCHAR)Block->Base + Block->CommitSize;

    for (Byte = Block->User + Block->Size; Byte < End; ++Byte)
    {
        if (*Byte != PAGE_HEAP_SUFFIX_FILL)
            return FALSE;
    }
    return TRUE;
}

static PPAGE_HEAP_BLOCK
RtlpRequireBusyBlock(PPAGE_HEAP PageHeap, PVOID Ptr)
{
    PPAGE_HEAP_BLOCK Block = RtlpFindPageBlock(PageHeap, Ptr);

    if (!Block)
    {
        RtlApplicationVerifierStop(APPLICATION_VERIFIER_CORRUPTED_HEAP_BLOCK, "corrupted heap pointer or wrong heap",
                                   PageHeap, "Heap handle", Ptr, "Heap block", NULL, "", NULL, "");
        return NULL;
    }
    if (!Block->Busy)
    {
        RtlApplicationVerifierStop(APPLICATION_VERIFIER_DOUBLE_FREE, "block already freed",
                                   PageHeap, "Heap handle", Ptr, "Heap block", (PVOID)Block->Size, "Block size",
                                   NULL, "");
        return NULL;
    }
    if (!RtlpPageBlockIntact(Block))
    {
        RtlApplicationVerifierStop(APPLICATION_VERIFIER_CORRUPTED_HEAP_BLOCK_SUFFIX, "corrupted suffix pattern",
                                   PageHeap, "Heap handle", Ptr, "Heap block", (PVOID)Block->Size, "Block size",
                                   NULL, "");
        return NULL;
    }
    return Block;
}

static VOID
RtlpForgetPageBlock(PPAGE_HEAP PageHeap, PPAGE_HEAP_BLOCK Block)
{
    BOOLEAN Deleted;

    RtlpReleasePages(PageHeap, Block->Base);
    Deleted = RtlDeleteElementGenericTableAvl(&PageHeap->Blocks, Block);
    ASSERT(Deleted);
    UNREFERENCED_PARAMETER(Deleted);
}

static BOOLEAN
RtlpReleaseOldestDelayed(PPAGE_HEAP PageHeap)
{
    PPAGE_HEAP_BLOCK Block;

    if (IsListEmpty(&PageHeap->Delayed))
        return FALSE;
    Block = CONTAINING_RECORD(RemoveHeadList(&PageHeap->Delayed), PAGE_HEAP_BLOCK, DelayedEntry);
    ASSERT(!Block->Busy);
    ASSERT(PageHeap->DelayedBytes >= Block->CommitSize);
    PageHeap->DelayedBytes -= Block->CommitSize;
    RtlpForgetPageBlock(PageHeap, Block);
    return TRUE;
}

HANDLE
NTAPI
RtlpPageHeapCreate(
    ULONG Flags,
    PVOID Base,
    SIZE_T ReserveSize,
    SIZE_T CommitSize,
    PVOID Lock,
    PRTL_HEAP_PARAMETERS Parameters)
{
    PPAGE_HEAP PageHeap = NULL;
    SIZE_T Size = sizeof(*PageHeap), Release = 0;

    UNREFERENCED_PARAMETER(ReserveSize);
    UNREFERENCED_PARAMETER(CommitSize);
    if (Base || (Parameters && Parameters != HEAP_NO_PAGE_HEAP && Parameters->CommitRoutine))
        return NULL;
    if (!NT_SUCCESS(ZwAllocateVirtualMemory(NtCurrentProcess(), (PVOID *)&PageHeap, 0, &Size,
                                            MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
        return NULL;

    RtlFillMemory(&PageHeap->Header, sizeof(PageHeap->Header), PAGE_HEAP_HEADER_FILL);
    PageHeap->Header.Flags = Flags | HEAP_FLAG_PAGE_ALLOCS | (Lock ? HEAP_LOCK_USER_ALLOCATED : 0);
    PageHeap->Header.ForceFlags = PageHeap->Header.Flags;
    InitializeListHead(&PageHeap->Delayed);
    RtlInitializeGenericTableAvl(&PageHeap->Blocks, RtlpComparePageBlocks, RtlpAllocatePageNode, RtlpFreePageNode,
                                 PageHeap);
    PageHeap->NodeHeap = RtlCreateHeap(HEAP_GROWABLE, NULL, 0, 0, NULL, HEAP_NO_PAGE_HEAP);
    PageHeap->Lock = Lock ? Lock : &PageHeap->LockStorage;
    if (!PageHeap->NodeHeap || (!Lock && !NT_SUCCESS(RtlInitializeHeapLock(&PageHeap->Lock))))
    {
        if (PageHeap->NodeHeap)
            RtlDestroyHeap(PageHeap->NodeHeap);
        ZwFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&PageHeap, &Release, MEM_RELEASE);
        return NULL;
    }
    if (RtlpGetMode() == UserMode)
        RtlpAddHeapToProcessList(&PageHeap->Header);
    return PageHeap;
}

PVOID
NTAPI
RtlpPageHeapDestroy(
    HANDLE Handle)
{
    PPAGE_HEAP PageHeap = Handle;
    PPAGE_HEAP_BLOCK Block;
    SIZE_T Release = 0;

    if (RtlpGetMode() == UserMode)
    {
        if (Handle == RtlGetCurrentPeb()->ProcessHeap)
            return Handle;
        RtlpRemoveHeapFromProcessList(&PageHeap->Header);
    }
    while (!IsListEmpty(&PageHeap->Delayed))
        RtlpReleaseOldestDelayed(PageHeap);
    while ((Block = RtlEnumerateGenericTableAvl(&PageHeap->Blocks, TRUE)) != NULL)
    {
        AVrfInternalHeapFreeNotification(Block->User, Block->Size);
        RtlpForgetPageBlock(PageHeap, Block);
    }
    if (!(PageHeap->Header.Flags & HEAP_LOCK_USER_ALLOCATED))
        RtlDeleteHeapLock(PageHeap->Lock);
    RtlDestroyHeap(PageHeap->NodeHeap);
    ZwFreeVirtualMemory(NtCurrentProcess(), (PVOID *)&PageHeap, &Release, MEM_RELEASE);
    return NULL;
}

PVOID
RtlpPageHeapAllocate(PHEAP Heap, ULONG Flags, SIZE_T Size)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    BOOLEAN Executable = RtlpPageHeapExecutable(PageHeap), Inserted = FALSE;
    PAGE_HEAP_BLOCK Block;
    SIZE_T Rounded, Reserve;
    PVOID Address;

    RtlZeroMemory(&Block, sizeof(Block));
    if (Size > MAXLONG_PTR - 2 * PAGE_SIZE)
        goto Failed;
    Rounded = ROUND_UP(max(Size, 1), MEMORY_ALLOCATION_ALIGNMENT);
    Block.CommitSize = ROUND_UP(Rounded, PAGE_SIZE);
    Reserve = Block.CommitSize + PAGE_SIZE;

    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    while (!NT_SUCCESS(RtlpGetHeapMemory(Executable, &Block.Base, &Reserve, MEM_RESERVE)))
    {
        if (!RtlpReleaseOldestDelayed(PageHeap))
            goto Unlock;
        Block.Base = NULL;
        Reserve = Block.CommitSize + PAGE_SIZE;
    }
    Address = Block.Base;
    if (NT_SUCCESS(RtlpGetHeapMemory(Executable, &Address, &Block.CommitSize, MEM_COMMIT)))
    {
        Block.User = (PUCHAR)Block.Base + Block.CommitSize - Rounded;
        Block.Size = Size;
        Block.UserFlags = Flags & HEAP_SETTABLE_USER_FLAGS;
        Block.Busy = TRUE;
        RtlInsertElementGenericTableAvl(&PageHeap->Blocks, &Block, sizeof(Block), &Inserted);
    }
    if (Inserted)
    {
        if (!(Flags & HEAP_ZERO_MEMORY))
            RtlFillMemory(Block.User, Size, PAGE_HEAP_ALLOCATED_FILL);
        RtlFillMemory(Block.User + Size, Rounded - Size, PAGE_HEAP_SUFFIX_FILL);
    }
    else
    {
        RtlpReleasePages(PageHeap, Block.Base);
    }
Unlock:
    RtlLeaveHeapLock(PageHeap->Lock);
    if (Inserted)
        return Block.User;

Failed:
    RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_NO_MEMORY);
    if (Flags & HEAP_GENERATE_EXCEPTIONS)
        RtlpRaiseHeapNoMemory(Size);
    return NULL;
}

BOOLEAN
RtlpPageHeapFree(PHEAP Heap, ULONG Flags, PVOID Ptr)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;
    ULONG OldProtection;
    PVOID Address;
    SIZE_T Bytes;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    if (Block)
    {
        AVrfInternalHeapFreeNotification(Block->User, Block->Size);
        RtlFillMemory(Block->User, Block->Size, PAGE_HEAP_FREED_FILL);
        Address = Block->Base;
        Bytes = Block->CommitSize;
        if (RtlpPageHeapExecutable(PageHeap))
            Status = RtlpProtectExecutableMemory(&Address, &Bytes, PAGE_NOACCESS, &OldProtection);
        else
            Status = ZwProtectVirtualMemory(NtCurrentProcess(), &Address, &Bytes, PAGE_NOACCESS, &OldProtection);
        if (!NT_SUCCESS(Status))
            DPRINT1("Freed block %p stays accessible: 0x%08lx\n", Ptr, Status);

        Block->Busy = FALSE;
        InsertTailList(&PageHeap->Delayed, &Block->DelayedEntry);
        PageHeap->DelayedBytes += Block->CommitSize;
        while (PageHeap->DelayedBytes > PAGE_HEAP_DELAYED_BYTES)
            RtlpReleaseOldestDelayed(PageHeap);
    }
    RtlLeaveHeapLock(PageHeap->Lock);
    return Block != NULL;
}

PVOID
RtlpPageHeapReAllocate(PHEAP Heap, ULONG Flags, PVOID Ptr, SIZE_T Size)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block, NewBlock;
    PVOID NewPtr = NULL;
    BOOLEAN Known;

    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    Known = Block != NULL;
    if (Known && Size == Block->Size)
    {
        NewPtr = Ptr;
    }
    else if (Known && !(Flags & HEAP_REALLOC_IN_PLACE_ONLY))
    {
        NewPtr = RtlpPageHeapAllocate(Heap, Flags & ~HEAP_GENERATE_EXCEPTIONS, Size);
        if (NewPtr)
        {
            NewBlock = RtlpFindPageBlock(PageHeap, NewPtr);
            ASSERT(NewBlock != NULL);
            NewBlock->UserValue = Block->UserValue;
            if (!NewBlock->UserFlags)
                NewBlock->UserFlags = Block->UserFlags;
            RtlCopyMemory(NewPtr, Ptr, min(Size, Block->Size));
            RtlpPageHeapFree(Heap, Flags, Ptr);
        }
    }
    RtlLeaveHeapLock(PageHeap->Lock);
    if (Known && !NewPtr)
    {
        RtlSetLastWin32ErrorAndNtStatusFromNtStatus(STATUS_NO_MEMORY);
        if (Flags & HEAP_GENERATE_EXCEPTIONS)
            RtlpRaiseHeapNoMemory(Size);
    }
    return NewPtr;
}

SIZE_T
RtlpPageHeapSize(PHEAP Heap, ULONG Flags, PVOID Ptr)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;
    SIZE_T Size;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    Size = Block ? Block->Size : MAXULONG_PTR;
    RtlLeaveHeapLock(PageHeap->Lock);
    return Size;
}

BOOLEAN
RtlpPageHeapValidate(PHEAP Heap, ULONG Flags, PVOID Ptr)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;
    PVOID RestartKey = NULL;
    BOOLEAN Valid = TRUE;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    if (Ptr)
    {
        Block = RtlpFindPageBlock(PageHeap, Ptr);
        Valid = Block && Block->Busy && RtlpPageBlockIntact(Block);
    }
    else
    {
        while (Valid && (Block = RtlEnumerateGenericTableWithoutSplayingAvl(&PageHeap->Blocks, &RestartKey)) != NULL)
            Valid = !Block->Busy || RtlpPageBlockIntact(Block);
    }
    RtlLeaveHeapLock(PageHeap->Lock);
    return Valid;
}

BOOLEAN
RtlpPageHeapLock(PHEAP Heap)
{
    RtlEnterHeapLock(((PPAGE_HEAP)Heap)->Lock, TRUE);
    return TRUE;
}

BOOLEAN
RtlpPageHeapUnlock(PHEAP Heap)
{
    RtlLeaveHeapLock(((PPAGE_HEAP)Heap)->Lock);
    return TRUE;
}

BOOLEAN
RtlpPageHeapGetUserInfo(PHEAP Heap, ULONG Flags, PVOID Ptr, PVOID *UserValue, PULONG UserFlags)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    if (Block && UserValue)
        *UserValue = Block->UserValue;
    if (Block && UserFlags)
        *UserFlags = Block->UserFlags;
    RtlLeaveHeapLock(PageHeap->Lock);
    return Block != NULL;
}

BOOLEAN
RtlpPageHeapSetUserValue(PHEAP Heap, ULONG Flags, PVOID Ptr, PVOID UserValue)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    if (Block)
        Block->UserValue = UserValue;
    RtlLeaveHeapLock(PageHeap->Lock);
    return Block != NULL;
}

BOOLEAN
RtlpPageHeapSetUserFlags(PHEAP Heap, ULONG Flags, PVOID Ptr, ULONG Reset, ULONG Set)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;

    UNREFERENCED_PARAMETER(Flags);
    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    Block = RtlpRequireBusyBlock(PageHeap, Ptr);
    if (Block)
        Block->UserFlags = (Block->UserFlags & ~Reset) | (Set & HEAP_SETTABLE_USER_FLAGS);
    RtlLeaveHeapLock(PageHeap->Lock);
    return Block != NULL;
}

NTSTATUS
RtlpPageHeapWalk(PHEAP Heap, PRTL_HEAP_WALK_ENTRY WalkEntry)
{
    PPAGE_HEAP PageHeap = (PPAGE_HEAP)Heap;
    PPAGE_HEAP_BLOCK Block;
    PVOID RestartKey = NULL;

    RtlEnterHeapLock(PageHeap->Lock, TRUE);
    do
    {
        Block = RtlEnumerateGenericTableWithoutSplayingAvl(&PageHeap->Blocks, &RestartKey);
    } while (Block && (!Block->Busy || Block->User <= (PUCHAR)WalkEntry->DataAddress));
    if (Block)
    {
        WalkEntry->DataAddress = Block->User;
        WalkEntry->DataSize = Block->Size;
        WalkEntry->OverheadBytes = 0;
        WalkEntry->SegmentIndex = 0;
        WalkEntry->Flags = RTL_HEAP_ENTRY_BUSY | (USHORT)(Block->UserFlags >> HEAP_USER_FLAGS_SHIFT);
        WalkEntry->Block.Settable = (ULONG_PTR)Block->UserValue;
        WalkEntry->Block.TagIndex = 0;
        WalkEntry->Block.AllocatorBackTraceIndex = 0;
    }
    RtlLeaveHeapLock(PageHeap->Lock);
    return Block ? STATUS_SUCCESS : STATUS_NO_MORE_ENTRIES;
}
