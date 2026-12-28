/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Kernelmode glue
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntifs.h>
#include <ntfs_km.h>
#include <ntfslib_new_internal.h>

#ifdef __cplusplus
extern "C" {
#endif

void*
NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    if (PoolType == NonPagedPool)
        PoolType = NonPagedPoolNx;
    return ExAllocatePoolWithTag(PoolType, Size, Tag);
}

void NtfsFreePool(void* pObject)
{
    ExFreePool(pObject);
}

void
NtfsInitializeMutex(PFAST_MUTEX Mutex)
{
    ExInitializeFastMutex(Mutex);
}

void
NtfsAcquireMutex(PFAST_MUTEX Mutex)
{
    ExAcquireFastMutex(Mutex);
}

void
NtfsReleaseMutex(PFAST_MUTEX Mutex)
{
    ExReleaseFastMutex(Mutex);
}

void*
NtfsReadPointerAcquire(void* const volatile* Source)
{
    return ReadPointerAcquire(Source);
}

void
NtfsWritePointerRelease(void* volatile* Destination, void* Value)
{
    WritePointerRelease(Destination, Value);
}

unsigned long long
NtfsQueryTicks(void)
{
    return (unsigned long long)KeQueryPerformanceCounter(NULL).QuadPart;
}

NTSTATUS
NtfsQuerySystemTime(_Out_ PULONGLONG NtfsTime)
{
    LARGE_INTEGER Current;

    if (!NtfsTime)
        return STATUS_INVALID_PARAMETER;
    KeQuerySystemTime(&Current);
    if (Current.QuadPart < 0)
        return STATUS_INVALID_DEVICE_STATE;
    *NtfsTime = (ULONGLONG)Current.QuadPart;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsGenerate8dot3Name(_In_ PCUNICODE_STRING Name,
                      _Inout_ PGENERATE_NAME_CONTEXT Context,
                      _Inout_ PUNICODE_STRING ShortName)
{
    return RtlGenerate8dot3Name(Name, FALSE, Context, ShortName);
}

#ifdef __cplusplus
}
#endif


static NTSTATUS WriteDisk(_In_ PDEVICE_OBJECT DeviceObject, _In_ ULONGLONG Offset,
                          _In_ ULONG Length, _In_ PUCHAR Buffer);

/* METADATA BLOCK CACHE *****************************************************/

/*
 * Every metadata lookup otherwise costs a synchronous disk round trip, and
 * directory walks revisit the same index and MFT blocks constantly. A small
 * direct-mapped cache of fixed blocks removes the repeats. Writes go straight
 * to the disk and drop whatever they overlap, so the cache never holds data
 * the volume does not.
 */
#define NTFS_CACHE_BLOCK_SHIFT 12u
#define NTFS_CACHE_BLOCK_SIZE  (1UL << NTFS_CACHE_BLOCK_SHIFT)
C_ASSERT(NTFS_CACHE_BLOCK_SIZE == NTFS_METADATA_BLOCK_SIZE);
#define NTFS_CACHE_SLOTS       4096
#define NTFS_CACHE_WAYS        2
#define NTFS_CACHE_SETS        (NTFS_CACHE_SLOTS / NTFS_CACHE_WAYS)
#define NTFS_CACHE_SET_MASK    (NTFS_CACHE_SETS - 1u)
#define NTFS_DISK_IO_CHUNK_SIZE 0x100000UL

typedef struct _NTFS_CACHE_SLOT
{
    ULONGLONG Tag;
    PUCHAR Data;
    PDEVICE_OBJECT Owner; // referenced while the slot is occupied
    ULONGLONG Generation;
    BOOLEAN Dirty;
} NTFS_CACHE_SLOT;

static NTFS_CACHE_SLOT NtfsCacheSlots[NTFS_CACHE_SLOTS];
static ULONG NtfsCacheDirtyCount = 0;


/* Above this many blocks held back, write some out before taking on more.
 * Only a slice is committed at a time so no single write pays for the whole
 * backlog. */
/* High enough that a whole small-file workload defers cleanly; the flush
 * path and volume teardown write everything back outside the hot window,
 * which is exactly the bargain the FAT driver gets from the lazy writer. */
#define NTFS_CACHE_DIRTY_LIMIT 1280
#define NTFS_CACHE_DIRTY_SLICE 128
static FAST_MUTEX NtfsCacheMutex;

struct NTFS_PENDING_FILL
{
    PDEVICE_OBJECT Owner;
    ULONGLONG Block;
    ULONGLONG Version;
    NTFS_PENDING_FILL* Next;
};
static NTFS_PENDING_FILL* NtfsPendingFills[NTFS_CACHE_SETS];
static ULONGLONG NtfsCacheWriteVersion[NTFS_CACHE_SETS];

static
VOID
NtfsCacheNoteWrite(_In_ PDEVICE_OBJECT Owner, _In_ ULONGLONG Block, _In_ BOOLEAN WholeVolume = FALSE)
{
    ULONG Set = Block & NTFS_CACHE_SET_MASK;
    ASSERT(NtfsCacheMutex.Owner == KeGetCurrentThread());
    ++NtfsCacheWriteVersion[Set];
    /* Unrelated blocks sharing the counter must not force a writer to retry. */
    for (NTFS_PENDING_FILL* Fill = NtfsPendingFills[Set]; Fill; Fill = Fill->Next)
    {
        if (Fill->Owner != Owner || (!WholeVolume && Fill->Block != Block))
            ++Fill->Version;
    }
}

static
VOID
NtfsCacheBeginFillLocked(_Out_ NTFS_PENDING_FILL* Fill, _In_ PDEVICE_OBJECT Owner, _In_ ULONGLONG Block)
{
    ULONG Set = Block & NTFS_CACHE_SET_MASK;
    ASSERT(NtfsCacheMutex.Owner == KeGetCurrentThread());
    *Fill = {Owner, Block, NtfsCacheWriteVersion[Set], NtfsPendingFills[Set]};
    NtfsPendingFills[Set] = Fill;
}

static
BOOLEAN
NtfsCacheEndFillLocked(_Inout_ NTFS_PENDING_FILL* Fill)
{
    ULONG Set = Fill->Block & NTFS_CACHE_SET_MASK;
    ASSERT(NtfsCacheMutex.Owner == KeGetCurrentThread());
    NTFS_PENDING_FILL** Link = &NtfsPendingFills[Set];
    while (*Link != Fill)
    {
        ASSERT(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Fill->Next;
    return Fill->Version == NtfsCacheWriteVersion[Set];
}

/* Serialize the disk writebacks of a volume without holding the cache mutex at APC_LEVEL. Volumes do not wait for
 * each other: the disk of one can be a file on another, whose writebacks then complete those of the first.
 * The first writer of a volume in the list writes, the others wait for their own event. */
typedef struct _NTFS_CACHE_WRITER
{
    LIST_ENTRY Entry;
    PDEVICE_OBJECT Owner;
    KEVENT Turn;
} NTFS_CACHE_WRITER, *PNTFS_CACHE_WRITER;

static LIST_ENTRY NtfsCacheWriters;
static volatile LONG NtfsCacheReady = 0;
static volatile LONG NtfsCacheInitializing = 0;
static KTIMER NtfsCacheLazyTimer;
static KDPC NtfsCacheLazyDpc;
static WORK_QUEUE_ITEM NtfsCacheLazyItem;
static KEVENT NtfsCacheLazyIdle;
static volatile LONG NtfsCacheLazyArmed = 0;
static volatile LONG NtfsCacheLazyStopped = 0;

#define NTFS_CACHE_LAZY_DIVISOR 8

static KDEFERRED_ROUTINE NtfsCacheLazyDpcRoutine;
static WORKER_THREAD_ROUTINE NtfsCacheLazyWorker;

#define NTFS_CACHE_EMPTY ((ULONGLONG)~0ULL)

static
VOID
NtfsCacheDiscardAll(VOID)
{
    ULONG Index;

    for (Index = 0; Index < NTFS_CACHE_SLOTS; Index++)
    {
        NtfsCacheSlots[Index].Tag = NTFS_CACHE_EMPTY;
        NtfsCacheSlots[Index].Dirty = FALSE;
    }
    NtfsCacheDirtyCount = 0;
}

/* Both ways of a block's set, matching slot or NULL. Caller holds the lock. */
static
NTFS_CACHE_SLOT*
NtfsCacheProbe(_In_ PDEVICE_OBJECT Owner,
               _In_ ULONGLONG Block)
{
    NTFS_CACHE_SLOT* Set =
        &NtfsCacheSlots[(Block & NTFS_CACHE_SET_MASK) * NTFS_CACHE_WAYS];

    if (Set[0].Tag == Block && Set[0].Owner == Owner)
        return &Set[0];
    if (Set[1].Tag == Block && Set[1].Owner == Owner)
        return &Set[1];
    return NULL;
}

/* Where a new block should land: its own slot, else an empty way, else a
 * clean way, else way zero. Preferring clean ways keeps an install from
 * forcing a write-back when its neighbour is hot and modified. */
static
NTFS_CACHE_SLOT*
NtfsCacheVictim(_In_ PDEVICE_OBJECT Owner,
                _In_ ULONGLONG Block)
{
    NTFS_CACHE_SLOT* Set =
        &NtfsCacheSlots[(Block & NTFS_CACHE_SET_MASK) * NTFS_CACHE_WAYS];

    if (Set[0].Tag == Block && Set[0].Owner == Owner)
        return &Set[0];
    if (Set[1].Tag == Block && Set[1].Owner == Owner)
        return &Set[1];
    if (Set[0].Tag == NTFS_CACHE_EMPTY)
        return &Set[0];
    if (Set[1].Tag == NTFS_CACHE_EMPTY)
        return &Set[1];
    if (!Set[0].Dirty)
        return &Set[0];
    if (!Set[1].Dirty)
        return &Set[1];
    return &Set[0];
}

/* The first writer in the list for a volume, or NULL. Caller holds the lock. */
static
PNTFS_CACHE_WRITER
NtfsCacheFirstWriter(_In_ PDEVICE_OBJECT Owner)
{
    PLIST_ENTRY Entry;

    for (Entry = NtfsCacheWriters.Flink; Entry != &NtfsCacheWriters; Entry = Entry->Flink)
    {
        PNTFS_CACHE_WRITER Writer = CONTAINING_RECORD(Entry, NTFS_CACHE_WRITER, Entry);

        if (Writer->Owner == Owner)
            return Writer;
    }
    return NULL;
}

static
VOID
NtfsCacheBeginWriteback(_In_ PDEVICE_OBJECT Owner,
                        _Out_ PNTFS_CACHE_WRITER Writer)
{
    BOOLEAN Wait;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(Owner != NULL);

    KeEnterCriticalRegion();
    Writer->Owner = Owner;
    KeInitializeEvent(&Writer->Turn, NotificationEvent, FALSE);
    ExAcquireFastMutex(&NtfsCacheMutex);
    Wait = NtfsCacheFirstWriter(Owner) != NULL;
    InsertTailList(&NtfsCacheWriters, &Writer->Entry);
    ExReleaseFastMutex(&NtfsCacheMutex);
    if (Wait)
        KeWaitForSingleObject(&Writer->Turn, Executive, KernelMode, FALSE, NULL);
}

/* The next writer cannot leave before it takes the lock, so its event is still there when it is set. */
static
VOID
NtfsCacheEndWriteback(_Inout_ PNTFS_CACHE_WRITER Writer)
{
    PNTFS_CACHE_WRITER Next;

    ExAcquireFastMutex(&NtfsCacheMutex);
    ASSERT(NtfsCacheFirstWriter(Writer->Owner) == Writer);
    RemoveEntryList(&Writer->Entry);
    Next = NtfsCacheFirstWriter(Writer->Owner);
    if (Next)
        KeSetEvent(&Next->Turn, IO_NO_INCREMENT, FALSE);
    ExReleaseFastMutex(&NtfsCacheMutex);
    KeLeaveCriticalRegion();
}

static
VOID
NtfsCacheInitialize(VOID)
{
    if (InterlockedCompareExchange(&NtfsCacheInitializing, 1, 0) == 0)
    {
        ExInitializeFastMutex(&NtfsCacheMutex);
        InitializeListHead(&NtfsCacheWriters);
        RtlZeroMemory(NtfsCacheSlots, sizeof(NtfsCacheSlots));
        NtfsCacheDiscardAll();
        KeInitializeTimer(&NtfsCacheLazyTimer);
        KeInitializeDpc(&NtfsCacheLazyDpc, NtfsCacheLazyDpcRoutine, NULL);
        ExInitializeWorkItem(&NtfsCacheLazyItem, NtfsCacheLazyWorker, NULL);
        KeInitializeEvent(&NtfsCacheLazyIdle, NotificationEvent, TRUE);
        InterlockedExchange(&NtfsCacheReady, TRUE);
    }
    else
    {
        LARGE_INTEGER Interval;
        Interval.QuadPart = -10000; // Only contended during first initialization.
        while (!InterlockedCompareExchange(&NtfsCacheReady, 0, 0))
            KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    }
}

/* Drops every block overlapping [Offset, Offset + Length). */
static
VOID
NtfsCacheInvalidateRange(_In_ PDEVICE_OBJECT Owner,
                         _In_ ULONGLONG Offset,
                         _In_ ULONG Length)
{
    ULONGLONG Block;
    ULONGLONG LastBlock;

    if (!NtfsCacheReady || !Length)
        return;

    Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
    LastBlock = (Offset + Length - 1) >> NTFS_CACHE_BLOCK_SHIFT;

    ExAcquireFastMutex(&NtfsCacheMutex);
    for (; Block <= LastBlock; Block++)
    {
        NTFS_CACHE_SLOT* Slot = NtfsCacheProbe(Owner, Block);
        NtfsCacheNoteWrite(Owner, Block);

        if (Slot)
        {
            if (Slot->Dirty)
            {
                Slot->Dirty = FALSE;
                NtfsCacheDirtyCount--;
            }
            Slot->Tag = NTFS_CACHE_EMPTY;
            Slot->Generation++;
            ObDereferenceObjectDeferDelete(Slot->Owner);
            Slot->Owner = NULL;
        }
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
}

/* Held changes stay; a clean copy of bytes rewritten behind the cache's back goes */
static
VOID
NtfsCacheDropCleanRange(_In_ PDEVICE_OBJECT Owner,
                        _In_ ULONGLONG Offset,
                        _In_ ULONG Length)
{
    ULONGLONG Block;
    ULONGLONG LastBlock;

    if (!NtfsCacheReady || !Length)
        return;

    Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
    LastBlock = (Offset + Length - 1) >> NTFS_CACHE_BLOCK_SHIFT;
    ExAcquireFastMutex(&NtfsCacheMutex);
    for (; Block <= LastBlock; Block++)
    {
        NTFS_CACHE_SLOT* Slot = NtfsCacheProbe(Owner, Block);
        NtfsCacheNoteWrite(Owner, Block);

        if (Slot && !Slot->Dirty)
        {
            Slot->Tag = NTFS_CACHE_EMPTY;
            Slot->Generation++;
            ObDereferenceObjectDeferDelete(Slot->Owner);
            Slot->Owner = NULL;
        }
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
}

/*
 * Writes go to the volume, so the blocks we already hold can simply take the
 * same bytes instead of being dropped. Discarding them would make every
 * metadata update cost a re-read of the surrounding index and MFT blocks.
 */
static
VOID
NtfsCacheUpdateRange(_In_ PDEVICE_OBJECT Owner,
                     _In_ ULONGLONG Offset, _In_ ULONG Length,
                     _In_reads_bytes_(Length) PUCHAR Data)
{
    ULONG Remaining = Length;
    ULONGLONG Current = Offset;
    PUCHAR In = Data;

    if (!NtfsCacheReady || !Length)
        return;

    ExAcquireFastMutex(&NtfsCacheMutex);
    while (Remaining)
    {
        ULONGLONG Block = Current >> NTFS_CACHE_BLOCK_SHIFT;
        ULONG BlockOffset = (ULONG)(Current & (NTFS_CACHE_BLOCK_SIZE - 1));
        ULONG Chunk = min(Remaining, NTFS_CACHE_BLOCK_SIZE - BlockOffset);
        NTFS_CACHE_SLOT* Slot = NtfsCacheProbe(Owner, Block);
        NtfsCacheNoteWrite(Owner, Block);

        if (Slot && Slot->Data)
        {
            RtlCopyMemory(Slot->Data + BlockOffset, In, Chunk);
            Slot->Generation++;
        }

        In += Chunk;
        Current += Chunk;
        Remaining -= Chunk;
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
}

/*
 * Metadata is rewritten constantly and usually overwritten again moments
 * later, so updates are held in the cache and committed in batches. Reads are
 * served from the same blocks, so a held-back write is never invisible to the
 * code that reads it back; callers that bypass the cache flush first.
 *
 * The disk transfer must happen with the mutex dropped: it waits on an IRP,
 * and the fast mutex holds APC_LEVEL where that completion could never run.
 */
static
NTSTATUS
NtfsCacheWriteBackOne(_In_ PDEVICE_OBJECT Owner,
                      _In_ ULONGLONG Block)
{
    PUCHAR Staged;
    NTSTATUS Status = STATUS_SUCCESS;
    NTFS_CACHE_SLOT* Slot;
    PDEVICE_OBJECT Target = NULL;
    ULONGLONG Generation = 0;
    NTFS_CACHE_WRITER Writer;

    Staged = (PUCHAR)ExAllocatePoolUninitialized(NonPagedPoolNx,
                                                NTFS_CACHE_BLOCK_SIZE, 'CftN');
    if (!Staged)
        return STATUS_INSUFFICIENT_RESOURCES;

    NtfsCacheBeginWriteback(Owner, &Writer);
    ExAcquireFastMutex(&NtfsCacheMutex);
    Slot = NtfsCacheProbe(Owner, Block);
    if (Slot && Slot->Dirty && Slot->Data)
    {
        RtlCopyMemory(Staged, Slot->Data, NTFS_CACHE_BLOCK_SIZE);
        Target = Slot->Owner;
        ObReferenceObject(Target);
        Generation = Slot->Generation;
        // Keep dirty data unevictable until the write actually succeeds.
    }
    ExReleaseFastMutex(&NtfsCacheMutex);

    if (Target)
    {
        Status = WriteDisk(Target, Block << NTFS_CACHE_BLOCK_SHIFT,
                           NTFS_CACHE_BLOCK_SIZE, Staged);
        ExAcquireFastMutex(&NtfsCacheMutex);
        Slot = NtfsCacheProbe(Target, Block);
        if (NT_SUCCESS(Status) && Slot && Slot->Dirty &&
            Slot->Generation == Generation)
        {
            Slot->Dirty = FALSE;
            NtfsCacheDirtyCount--;
        }
        ExReleaseFastMutex(&NtfsCacheMutex);
        ObDereferenceObject(Target);
    }
    NtfsCacheEndWriteback(&Writer);
    ExFreePoolWithTag(Staged, 'CftN');
    return Status;
}

#define NTFS_CACHE_WRITEBACK_RUN 16

/* Clean blocks never join a run: a clean copy may be older than a direct write in flight behind the cache. */
static
NTSTATUS
NtfsCacheWriteBackRun(_In_ PDEVICE_OBJECT Owner,
                      _In_ ULONGLONG Block,
                      _Out_ PULONG Written)
{
    ULONGLONG Generations[NTFS_CACHE_WRITEBACK_RUN];
    NTSTATUS Status = STATUS_SUCCESS;
    NTFS_CACHE_SLOT* Slot;
    NTFS_CACHE_WRITER Writer;
    ULONG Count;
    ULONG Index;
    PUCHAR Staged;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(Owner != NULL);
    ASSERT(Block != NTFS_CACHE_EMPTY);

    *Written = 0;
    Staged = (PUCHAR)ExAllocatePoolUninitialized(NonPagedPoolNx,
                                                NTFS_CACHE_WRITEBACK_RUN * NTFS_CACHE_BLOCK_SIZE,
                                                'CftN');
    if (!Staged)
    {
        *Written = 1;
        return NtfsCacheWriteBackOne(Owner, Block);
    }

    NtfsCacheBeginWriteback(Owner, &Writer);
    ExAcquireFastMutex(&NtfsCacheMutex);
    for (Count = 0; Count < NTFS_CACHE_WRITEBACK_RUN; Count++)
    {
        Slot = NtfsCacheProbe(Owner, Block + Count);
        if (!Slot || !Slot->Dirty || !Slot->Data)
            break;
        RtlCopyMemory(Staged + Count * NTFS_CACHE_BLOCK_SIZE, Slot->Data, NTFS_CACHE_BLOCK_SIZE);
        Generations[Count] = Slot->Generation;
    }
    if (Count != 0)
        ObReferenceObject(Owner);
    ExReleaseFastMutex(&NtfsCacheMutex);

    if (Count != 0)
    {
        ASSERT(Count <= NTFS_CACHE_WRITEBACK_RUN);
        Status = WriteDisk(Owner, Block << NTFS_CACHE_BLOCK_SHIFT,
                           Count * NTFS_CACHE_BLOCK_SIZE, Staged);
        ExAcquireFastMutex(&NtfsCacheMutex);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            Slot = NtfsCacheProbe(Owner, Block + Index);
            if (Slot && Slot->Dirty && Slot->Generation == Generations[Index])
            {
                ASSERT(NtfsCacheDirtyCount != 0);
                Slot->Dirty = FALSE;
                NtfsCacheDirtyCount--;
            }
        }
        ExReleaseFastMutex(&NtfsCacheMutex);
        ObDereferenceObject(Owner);
    }
    NtfsCacheEndWriteback(&Writer);
    ExFreePoolWithTag(Staged, 'CftN');
    *Written = Count;
    return Status;
}

static
NTSTATUS
NtfsCacheFlushSome(_In_ ULONG Budget)
{
    static ULONG NextSlot;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;
    ULONG Written = 0;

    if (!NtfsCacheReady)
        return STATUS_SUCCESS;

    for (Index = 0; Index < NTFS_CACHE_SLOTS && Written < Budget; Index++)
    {
        NTFS_CACHE_SLOT* Slot;
        ULONGLONG Block;
        BOOLEAN Dirty;
        PDEVICE_OBJECT Owner;

        ExAcquireFastMutex(&NtfsCacheMutex);
        ASSERT(NextSlot < NTFS_CACHE_SLOTS);
        Slot = &NtfsCacheSlots[NextSlot];
        NextSlot = (NextSlot + 1) % NTFS_CACHE_SLOTS;
        Block = Slot->Tag;
        Dirty = Slot->Dirty;
        Owner = Slot->Owner;
        if (Owner)
            ObReferenceObject(Owner);
        ExReleaseFastMutex(&NtfsCacheMutex);

        if (Dirty && Owner && Block != NTFS_CACHE_EMPTY)
        {
            ULONG Run;
            NTSTATUS One = NtfsCacheWriteBackRun(Owner, Block, &Run);

            if (!NT_SUCCESS(One))
                Status = One;
            Written += max(Run, 1UL);
        }
        if (Owner)
            ObDereferenceObject(Owner);
    }
    return Status;
}

static
NTSTATUS
NtfsCacheFlushAll(_In_opt_ PDEVICE_OBJECT OnlyOwner)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    if (!NtfsCacheReady)
        return STATUS_SUCCESS;

    for (Index = 0; Index < NTFS_CACHE_SLOTS; Index++)
    {
        ULONGLONG Block;
        BOOLEAN Dirty;
        PDEVICE_OBJECT Owner;

        ExAcquireFastMutex(&NtfsCacheMutex);
        Block = NtfsCacheSlots[Index].Tag;
        Dirty = NtfsCacheSlots[Index].Dirty;
        Owner = NtfsCacheSlots[Index].Owner;
        if (Owner)
            ObReferenceObject(Owner);
        ExReleaseFastMutex(&NtfsCacheMutex);

        if (Dirty && Owner && Block != NTFS_CACHE_EMPTY &&
            (!OnlyOwner || OnlyOwner == Owner))
        {
            ULONG Run;
            NTSTATUS One = NtfsCacheWriteBackRun(Owner, Block, &Run);

            if (!NT_SUCCESS(One))
                Status = One;
        }
        if (Owner)
            ObDereferenceObject(Owner);
    }
    return Status;
}

static
VOID
NtfsCacheScheduleLazyWrite(VOID)
{
    LARGE_INTEGER DueTime;

    if (NtfsCacheLazyStopped || InterlockedCompareExchange(&NtfsCacheLazyArmed, 1, 0) != 0)
        return;

    DueTime.QuadPart = -10 * 1000 * 1000;
    KeSetTimer(&NtfsCacheLazyTimer, DueTime, &NtfsCacheLazyDpc);
}

static
VOID
NTAPI
NtfsCacheLazyDpcRoutine(_In_ PKDPC Dpc,
                        _In_opt_ PVOID DeferredContext,
                        _In_opt_ PVOID SystemArgument1,
                        _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeClearEvent(&NtfsCacheLazyIdle);
    ExQueueWorkItem(&NtfsCacheLazyItem, DelayedWorkQueue);
}

static
VOID
NTAPI
NtfsCacheLazyWorker(_In_opt_ PVOID Parameter)
{
    ULONG Budget = NtfsCacheDirtyCount / NTFS_CACHE_LAZY_DIVISOR;

    UNREFERENCED_PARAMETER(Parameter);

    if (Budget < NTFS_CACHE_DIRTY_SLICE)
        Budget = NTFS_CACHE_DIRTY_SLICE;
    NtfsCacheFlushSome(Budget);

    InterlockedExchange(&NtfsCacheLazyArmed, 0);
    if (NtfsCacheDirtyCount != 0)
        NtfsCacheScheduleLazyWrite();
    KeSetEvent(&NtfsCacheLazyIdle, IO_NO_INCREMENT, FALSE);
}

/* Commits anything held for [Offset, Offset + Length) so the caller may read
 * or write those bytes on the disk directly. */
static
NTSTATUS
NtfsCacheFlushRange(_In_ PDEVICE_OBJECT Owner,
                    _In_ ULONGLONG Offset,
                    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONGLONG Block;
    ULONGLONG LastBlock;

    if (!NtfsCacheReady || !Length || NtfsCacheDirtyCount == 0)
        return STATUS_SUCCESS;


    Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
    LastBlock = (Offset + Length - 1) >> NTFS_CACHE_BLOCK_SHIFT;

    if (LastBlock - Block >= NTFS_CACHE_SLOTS)
    {
        ULONG Index;

        for (Index = 0; Index < NTFS_CACHE_SLOTS; Index++)
        {
            ULONGLONG Tag;
            BOOLEAN Dirty;

            ExAcquireFastMutex(&NtfsCacheMutex);
            Tag = NtfsCacheSlots[Index].Tag;
            Dirty = NtfsCacheSlots[Index].Dirty && NtfsCacheSlots[Index].Owner == Owner;
            ExReleaseFastMutex(&NtfsCacheMutex);
            if (!Dirty || Tag == NTFS_CACHE_EMPTY || Tag < Block || Tag > LastBlock)
                continue;

            NTSTATUS One = NtfsCacheWriteBackOne(Owner, Tag);
            if (!NT_SUCCESS(One))
                Status = One;
        }
        return Status;
    }

    for (; Block <= LastBlock; Block++)
    {
        NTSTATUS One;
        BOOLEAN Dirty;

        /* Nearly every block a large transfer walks is clean, and committing
         * one costs a staging buffer, so look before paying for it. */
        {
            NTFS_CACHE_SLOT* Slot;

            ExAcquireFastMutex(&NtfsCacheMutex);
            Slot = NtfsCacheProbe(Owner, Block);
            Dirty = (Slot != NULL && Slot->Dirty);
            ExReleaseFastMutex(&NtfsCacheMutex);
        }
        if (!Dirty)
            continue;

        One = NtfsCacheWriteBackOne(Owner, Block);
        if (!NT_SUCCESS(One))
            Status = One;
    }
    return Status;
}

/* TRUE when the whole block was served from memory. */
static
BOOLEAN
NtfsCacheCopyOut(_In_ PDEVICE_OBJECT Owner,
                 _In_ ULONGLONG Block, _In_ ULONG BlockOffset,
                 _In_ ULONG Length, _Out_writes_bytes_(Length) PUCHAR Buffer,
                 _Out_ ULONGLONG* Version)
{
    NTFS_CACHE_SLOT* Slot;
    BOOLEAN Hit = FALSE;

    ASSERT(NtfsCacheReady);
    ASSERT(Version != NULL);

    ExAcquireFastMutex(&NtfsCacheMutex);
    *Version = NtfsCacheWriteVersion[Block & NTFS_CACHE_SET_MASK];
    Slot = NtfsCacheProbe(Owner, Block);
    if (Slot && Slot->Data)
    {
        RtlCopyMemory(Buffer, Slot->Data + BlockOffset, Length);
        Hit = TRUE;
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
    return Hit;
}

static
VOID
NtfsCacheInstallLocked(_In_ PDEVICE_OBJECT Owner,
                       _In_ ULONGLONG Block,
                       _In_reads_bytes_(NTFS_CACHE_BLOCK_SIZE) PUCHAR Data,
                       _In_opt_ const ULONGLONG* ExpectedVersion)
{
    NTFS_CACHE_SLOT* Slot;
    ASSERT(NtfsCacheMutex.Owner == KeGetCurrentThread());
    ASSERT(Data != NULL);

    /* Never lose an update by dropping the block that is being replaced. */
    Slot = NtfsCacheVictim(Owner, Block);
    if (Slot->Dirty && (Slot->Tag != Block || Slot->Owner != Owner))
    {
        ULONGLONG Victim = Slot->Tag;
        PDEVICE_OBJECT VictimOwner = Slot->Owner;
        ObReferenceObject(VictimOwner);

        ExReleaseFastMutex(&NtfsCacheMutex);
        NTSTATUS Status = NtfsCacheWriteBackOne(VictimOwner, Victim);
        ObDereferenceObject(VictimOwner);
        ExAcquireFastMutex(&NtfsCacheMutex);
        if (!NT_SUCCESS(Status))
            return;
        Slot = NtfsCacheVictim(Owner, Block);
    }
    // A concurrent writer may have dirtied the newly selected victim.
    // Cache fills must also preserve newer dirty data for this same block.
    if (Slot->Dirty || (ExpectedVersion && *ExpectedVersion != NtfsCacheWriteVersion[Block & NTFS_CACHE_SET_MASK]) ||
        NtfsCacheProbe(Owner, Block))
        return;
    if (!Slot->Data)
    {
        Slot->Data = (PUCHAR)ExAllocatePoolUninitialized(NonPagedPoolNx,
                                                         NTFS_CACHE_BLOCK_SIZE,
                                                         'CftN');
        if (!Slot->Data)
            return;
    }
    RtlCopyMemory(Slot->Data, Data, NTFS_CACHE_BLOCK_SIZE);
    Slot->Tag = Block;
    ObReferenceObject(Owner);
    if (Slot->Owner)
        ObDereferenceObjectDeferDelete(Slot->Owner);
    Slot->Owner = Owner;
    Slot->Generation++;
    Slot->Dirty = FALSE;
}

static
VOID
NtfsCacheInstall(_In_ PDEVICE_OBJECT Owner,
                 _In_ ULONGLONG Block,
                 _In_reads_bytes_(NTFS_CACHE_BLOCK_SIZE) PUCHAR Data,
                 _In_ const ULONGLONG* ExpectedVersion)
{
    if (!NtfsCacheReady)
        return;

    ExAcquireFastMutex(&NtfsCacheMutex);
    NtfsCacheInstallLocked(Owner, Block, Data, ExpectedVersion);
    ExReleaseFastMutex(&NtfsCacheMutex);
}

static
VOID
NtfsCacheDiscardOwner(_In_ PDEVICE_OBJECT DeviceObject)
{
    ULONG Index;

    /*
     * Failed mount probes cache clean data from raw volumes. A formatter writes
     * below the filesystem, so a later probe of the same device must not reuse
     * that data. Preserve dirty blocks in case a mounted volume is still active.
     */
    ExAcquireFastMutex(&NtfsCacheMutex);
    for (Index = 0; Index < NTFS_CACHE_SETS; ++Index)
        NtfsCacheNoteWrite(DeviceObject, Index, TRUE);
    for (Index = 0; Index < NTFS_CACHE_SLOTS; Index++)
    {
        if (NtfsCacheSlots[Index].Owner == DeviceObject &&
            !NtfsCacheSlots[Index].Dirty)
        {
            NtfsCacheSlots[Index].Tag = NTFS_CACHE_EMPTY;
            NtfsCacheSlots[Index].Generation++;
            ObDereferenceObjectDeferDelete(NtfsCacheSlots[Index].Owner);
            NtfsCacheSlots[Index].Owner = NULL;
        }
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
}

NTSTATUS
NtfsDiskPrepareMountKm(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG SectorBytes)
{
    if (!DeviceObject || (SectorBytes != 512 && SectorBytes != 4096))
        return STATUS_INVALID_PARAMETER;

    NtfsCacheInitialize();
    NtfsCacheDiscardOwner(DeviceObject);
    return STATUS_SUCCESS;
}

VOID
NtfsDiskReleaseKm(_In_ PDEVICE_OBJECT DeviceObject)
{
    NtfsCacheDiscardOwner(DeviceObject);
}

typedef struct _NTFS_DISK_IO_CONTEXT
{
    KEVENT Event;
    IO_STATUS_BLOCK IoStatus;
    PVOID Buffer;
    ULONG Length;
} NTFS_DISK_IO_CONTEXT, *PNTFS_DISK_IO_CONTEXT;

static
NTSTATUS
NTAPI
NtfsDiskIoCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PNTFS_DISK_IO_CONTEXT IoContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoContext = static_cast<PNTFS_DISK_IO_CONTEXT>(Context);
    IoContext->IoStatus = Irp->IoStatus;
    KeSetEvent(&IoContext->Event, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
NtfsFreeDiskIoIrp(
    _In_ PIRP Irp,
    _In_ PNTFS_DISK_IO_CONTEXT IoContext)
{
    PMDL Mdl;

    if (FlagOn(Irp->Flags, IRP_BUFFERED_IO))
    {
        if (FlagOn(Irp->Flags, IRP_INPUT_OPERATION) &&
            !NT_ERROR(IoContext->IoStatus.Status) &&
            IoContext->IoStatus.Status != STATUS_VERIFY_REQUIRED)
        {
            ULONG_PTR BytesToCopy;

            BytesToCopy = min(IoContext->IoStatus.Information,
                              static_cast<ULONG_PTR>(IoContext->Length));
            RtlCopyMemory(IoContext->Buffer,
                          Irp->AssociatedIrp.SystemBuffer,
                          BytesToCopy);
        }

        if (FlagOn(Irp->Flags, IRP_DEALLOCATE_BUFFER))
            ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    }

    while ((Mdl = Irp->MdlAddress))
    {
        Irp->MdlAddress = Mdl->Next;
        if (FlagOn(Mdl->MdlFlags, MDL_PAGES_LOCKED))
            MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }

    IoFreeIrp(Irp);
}

static
NTSTATUS
NtfsPerformDiskIo(
    _In_ UCHAR MajorFunction,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONGLONG Offset,
    _In_ ULONG Length,
    _Inout_updates_bytes_(Length) PUCHAR Buffer)
{
    NTFS_DISK_IO_CONTEXT IoContext;
    PIO_STACK_LOCATION IoStack;
    PIRP Irp;
    PUCHAR IoBuffer;
    ULONG_PTR BytesToCopy;
    NTSTATUS Status;

    PAGED_CODE();

    if (!DeviceObject || (Length != 0 && !Buffer))
        return STATUS_INVALID_PARAMETER;

    IoBuffer = Buffer;
    if (Length != 0 &&
        ((ULONG_PTR)Buffer & DeviceObject->AlignmentRequirement) != 0)
    {
        IoBuffer = new(NonPagedPool, TAG_NTFS) UCHAR[Length];
        if (!IoBuffer)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (MajorFunction == IRP_MJ_WRITE)
            RtlCopyMemory(IoBuffer, Buffer, Length);
    }

    KeInitializeEvent(&IoContext.Event, NotificationEvent, FALSE);
    IoContext.IoStatus.Status = STATUS_PENDING;
    IoContext.IoStatus.Information = 0;
    IoContext.Buffer = IoBuffer;
    IoContext.Length = Length;

    /*
     * IoBuildSynchronousFsdRequest completes through a kernel APC. Filesystem
     * callers can have normal kernel APCs disabled, so waiting on its event
     * would deadlock. Stop completion at our routine and own the IRP instead.
     */
    Irp = IoBuildAsynchronousFsdRequest(MajorFunction,
                                        DeviceObject,
                                        IoBuffer,
                                        Length,
                                        reinterpret_cast<PLARGE_INTEGER>(&Offset),
                                        &IoContext.IoStatus);
    if (!Irp)
    {
        if (IoBuffer != Buffer)
            delete[] IoBuffer;
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    IoStack = IoGetNextIrpStackLocation(Irp);
    SetFlag(IoStack->Flags, SL_OVERRIDE_VERIFY_VOLUME);
    IoSetCompletionRoutine(Irp,
                           NtfsDiskIoCompletion,
                           &IoContext,
                           TRUE,
                           TRUE,
                           TRUE);

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&IoContext.Event,
                              Executive,
                              KernelMode,
                              FALSE,
                              NULL);
    }

    NT_ASSERT(IoContext.IoStatus.Status != STATUS_PENDING);
    Status = IoContext.IoStatus.Status;
    if (NT_SUCCESS(Status) && IoContext.IoStatus.Information != Length)
        Status = STATUS_DATA_ERROR;
    NtfsFreeDiskIoIrp(Irp, &IoContext);

    if (MajorFunction == IRP_MJ_READ &&
        NT_SUCCESS(Status) &&
        IoBuffer != Buffer)
    {
        BytesToCopy = min(IoContext.IoStatus.Information,
                          static_cast<ULONG_PTR>(Length));
        RtlCopyMemory(Buffer, IoBuffer, BytesToCopy);
    }
    if (IoBuffer != Buffer)
        delete[] IoBuffer;

    NT_ASSERT(Status != STATUS_VERIFY_REQUIRED);
    return Status;
}

NTSTATUS
ReadDisk(_In_ PDEVICE_OBJECT DeviceObject,
         _In_ ULONGLONG Offset,
         _In_ ULONG Length,
         _Out_ PUCHAR Buffer)
{
    NTSTATUS Status;

    do
    {
        ULONG Chunk = min(Length, NTFS_DISK_IO_CHUNK_SIZE);

        Status = NtfsPerformDiskIo(IRP_MJ_READ,
                                   DeviceObject,
                                   Offset,
                                   Chunk,
                                   Buffer);
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    } while (NT_SUCCESS(Status) && Length);

    return Status;
}

NTSTATUS
WriteDisk(_In_ PDEVICE_OBJECT DeviceObject,
          _In_ ULONGLONG Offset,
          _In_ ULONG Length,
          _In_ PUCHAR Buffer)
{
    NTSTATUS Status;

    do
    {
        ULONG Chunk = min(Length, NTFS_DISK_IO_CHUNK_SIZE);

        Status = NtfsPerformDiskIo(IRP_MJ_WRITE,
                                   DeviceObject,
                                   Offset,
                                   Chunk,
                                   Buffer);
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    } while (NT_SUCCESS(Status) && Length);

    return Status;
}

#ifdef __cplusplus
extern "C" {
#endif

struct _NTFS_BLOCK_READ
{
    PDEVICE_OBJECT Device;
    ULONGLONG Block;
    ULONGLONG Version;
    UCHAR Data[NTFS_CACHE_BLOCK_SIZE];
};

NTFS_BLOCK_READ *
NtfsPrepareBlockReadKm(_In_ PDEVICE_OBJECT Device, _In_ ULONGLONG Offset, _In_ ULONG Length)
{
    ULONGLONG Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
    if (!NtfsCacheReady || !Length || Length > NTFS_CACHE_BLOCK_SIZE - (Offset & (NTFS_CACHE_BLOCK_SIZE - 1)))
        return NULL;

    ExAcquireFastMutex(&NtfsCacheMutex);
    BOOLEAN Cached = NtfsCacheProbe(Device, Block) != NULL;
    ULONGLONG Version = NtfsCacheWriteVersion[Block & NTFS_CACHE_SET_MASK];
    ExReleaseFastMutex(&NtfsCacheMutex);
    if (Cached)
        return NULL;

    NTFS_BLOCK_READ *Read = (NTFS_BLOCK_READ *)ExAllocatePoolUninitialized(NonPagedPoolNx, sizeof(*Read), 'CftN');
    if (Read)
    {
        Read->Device = Device;
        ObReferenceObject(Device);
        Read->Block = Block;
        Read->Version = Version;
    }
    return Read;
}

VOID
NtfsFetchBlockKm(_Inout_ NTFS_BLOCK_READ *Read)
{
    NTSTATUS Status = ReadDisk(Read->Device, Read->Block << NTFS_CACHE_BLOCK_SHIFT, sizeof(Read->Data), Read->Data);
    if (NT_SUCCESS(Status))
        NtfsCacheInstall(Read->Device, Read->Block, Read->Data, &Read->Version);
    ObDereferenceObject(Read->Device);
    ExFreePoolWithTag(Read, 'CftN');
}

#define NTFS_READ_AHEAD_BLOCKS 16

ULONG
NtfsCountUncachedBlocksKm(_In_ PDEVICE_OBJECT Device,
                          _In_ ULONGLONG Offset,
                          _In_ ULONGLONG Length,
                          _In_ ULONG Limit)
{
    ULONGLONG Block;
    ULONGLONG LastBlock;
    ULONG Count = 0;

    NT_ASSERT(Device != NULL);
    if (!NtfsCacheReady || !Length || Offset > ~(ULONGLONG)0 - Length)
        return 0;

    LastBlock = (Offset + Length - 1) >> NTFS_CACHE_BLOCK_SHIFT;
    ExAcquireFastMutex(&NtfsCacheMutex);
    for (Block = Offset >> NTFS_CACHE_BLOCK_SHIFT; Block <= LastBlock && Count < Limit; Block++)
    {
        if (!NtfsCacheProbe(Device, Block))
            Count++;
    }
    ExReleaseFastMutex(&NtfsCacheMutex);
    NT_ASSERT(Count <= Limit);
    return Count;
}

ULONG
NtfsReadAheadBlocksKm(_In_ PDEVICE_OBJECT Device,
                      _In_ ULONGLONG Offset,
                      _In_ ULONGLONG Length,
                      _In_ ULONG Limit)
{
    ULONGLONG Versions[NTFS_READ_AHEAD_BLOCKS];
    ULONGLONG Block;
    ULONGLONG LastBlock;
    ULONGLONG First;
    ULONG Count;
    ULONG Index;
    ULONG Read = 0;
    PUCHAR Buffer;

    NT_ASSERT(Device != NULL);
    NT_ASSERT(KeGetCurrentIrql() < APC_LEVEL);
    if (!NtfsCacheReady || !Length || !Limit || Offset > ~(ULONGLONG)0 - Length)
        return 0;

    Buffer = (PUCHAR)ExAllocatePoolUninitialized(NonPagedPoolNx,
                                                NTFS_READ_AHEAD_BLOCKS * NTFS_CACHE_BLOCK_SIZE,
                                                'CftN');
    if (!Buffer)
        return 0;

    Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
    LastBlock = (Offset + Length - 1) >> NTFS_CACHE_BLOCK_SHIFT;
    while (Block <= LastBlock && Read < Limit)
    {
        /* Each version is taken before the read is sent, so a write that lands meanwhile rejects the fill */
        ExAcquireFastMutex(&NtfsCacheMutex);
        while (Block <= LastBlock && NtfsCacheProbe(Device, Block))
            Block++;
        First = Block;
        Count = 0;
        while (Block <= LastBlock &&
               Count < NTFS_READ_AHEAD_BLOCKS &&
               Read + Count < Limit &&
               !NtfsCacheProbe(Device, Block))
        {
            Versions[Count++] = NtfsCacheWriteVersion[Block & NTFS_CACHE_SET_MASK];
            Block++;
        }
        ExReleaseFastMutex(&NtfsCacheMutex);
        if (!Count)
            break;

        NT_ASSERT(Count <= NTFS_READ_AHEAD_BLOCKS);
        if (!NT_SUCCESS(ReadDisk(Device, First << NTFS_CACHE_BLOCK_SHIFT, Count << NTFS_CACHE_BLOCK_SHIFT, Buffer)))
            break;
        for (Index = 0; Index < Count; Index++)
            NtfsCacheInstall(Device, First + Index, Buffer + ((SIZE_T)Index << NTFS_CACHE_BLOCK_SHIFT), &Versions[Index]);
        Read += Count;
    }

    ExFreePoolWithTag(Buffer, 'CftN');
    NT_ASSERT(Read <= Limit);
    return Read;
}

NTSTATUS
NtfsReadVolumeContext(_In_opt_ void* Context,
                      _In_ ULONG SectorBytes,
                      _In_ ULONGLONG Offset,
                      _In_ ULONG Length,
                      _Inout_ PUCHAR Buffer)
{
    NTSTATUS Status;
    PDEVICE_OBJECT DeviceObject;
    PUCHAR ReadBuffer;
    ULONGLONG SectorAlignedOffset;
    ULONG SectorAlignedLength;

    ASSERT(Length);
    DeviceObject = static_cast<PDEVICE_OBJECT>(Context);
    if (!DeviceObject ||
        (SectorBytes != 512 && SectorBytes != 4096))
    {
        return STATUS_INVALID_PARAMETER;
    }

    /*
     * Metadata is read over and over from the same handful of index and MFT
     * blocks, so satisfy the request from whole cached blocks when we can and
     * otherwise fetch the covering block once, keeping it for next time.
     */
    /*
     * Only metadata-sized requests go through the cache. Splitting a bulk
     * streaming read into block-sized fetches would cost far more than the
     * repeats it saves.
     */
    if (NtfsCacheReady && Length <= NTFS_CACHE_BLOCK_SIZE)
    {
        ULONG Remaining = Length;
        ULONGLONG Current = Offset;
        PUCHAR Out = Buffer;

        while (Remaining)
        {
            ULONGLONG Block = Current >> NTFS_CACHE_BLOCK_SHIFT;
            ULONG BlockOffset = (ULONG)(Current & (NTFS_CACHE_BLOCK_SIZE - 1));
            ULONG Chunk = min(Remaining, NTFS_CACHE_BLOCK_SIZE - BlockOffset);
            ULONGLONG Version;

            if (!NtfsCacheCopyOut(DeviceObject, Block, BlockOffset, Chunk, Out, &Version))
            {
                PUCHAR BlockData = (PUCHAR)ExAllocatePoolUninitialized(
                    NonPagedPoolNx, NTFS_CACHE_BLOCK_SIZE, 'CftN');

                if (!BlockData)
                    break;

                Status = ReadDisk(DeviceObject,
                                  Block << NTFS_CACHE_BLOCK_SHIFT,
                                  NTFS_CACHE_BLOCK_SIZE,
                                  BlockData);
                if (!NT_SUCCESS(Status))
                {
                    ExFreePoolWithTag(BlockData, 'CftN');
                    break;
                }

                RtlCopyMemory(Out, BlockData + BlockOffset, Chunk);
                NtfsCacheInstall(DeviceObject, Block, BlockData, &Version);
                ExFreePoolWithTag(BlockData, 'CftN');
            }

            Out += Chunk;
            Current += Chunk;
            Remaining -= Chunk;
        }

        if (!Remaining)
            return STATUS_SUCCESS;
        /* Anything left over falls through to a plain read below. */
    }

    /* This read goes to the disk, so anything held back for it must be there. */
    NTSTATUS FlushStatus = NtfsCacheFlushRange(DeviceObject, Offset, Length);
    if (!NT_SUCCESS(FlushStatus))
        return FlushStatus;

    SectorAlignedOffset = Offset - (Offset % SectorBytes);
    SectorAlignedLength = ALIGN_UP_BY((Offset - SectorAlignedOffset) + Length,
                                      SectorBytes);

    if (SectorAlignedOffset == Offset
        && SectorAlignedLength == Length)
    {
        // Read directly to the supplied buffer.
        Status = ReadDisk(DeviceObject,
                          SectorAlignedOffset,
                          SectorAlignedLength,
                          Buffer);
    }

    else
    {
        ULONG Skip = (ULONG)(Offset - SectorAlignedOffset);
        ULONG Chunk = min(SectorAlignedLength, NTFS_DISK_IO_CHUNK_SIZE);
        ULONG Done = 0;

        // Create the read buffer
        ReadBuffer = new(NonPagedPool) UCHAR[Chunk];
        if (!ReadBuffer)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = STATUS_SUCCESS;
        while (NT_SUCCESS(Status) && Done < SectorAlignedLength)
        {
            ULONG Piece = min(Chunk, SectorAlignedLength - Done);
            ULONG From = max(Done, Skip);
            ULONG To = min(Done + Piece, Skip + Length);

            // Fill the read buffer.
            Status = ReadDisk(DeviceObject,
                              SectorAlignedOffset + Done,
                              Piece,
                              ReadBuffer);

            if (NT_SUCCESS(Status) && To > From)
            {
                // Copy the contents we need into the supplied buffer.
                RtlCopyMemory(Buffer + (From - Skip),
                              ReadBuffer + (From - Done),
                              To - From);
            }
            Done += Piece;
        }

        // Free read buffer
        delete[] ReadBuffer;
    }

    return Status;
}

NTSTATUS
NtfsFlushVolumeContext(_In_opt_ void* Context)
{
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();
    DeviceObject = static_cast<PDEVICE_OBJECT>(Context);
    if (!DeviceObject)
        return STATUS_INVALID_PARAMETER;

    Status = NtfsCacheFlushAll(DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    return NtfsDiskFlushMediaKm(DeviceObject);
}

NTSTATUS
NtfsWriteVolumeContext(_In_opt_ void* Context,
                       _In_ ULONG SectorBytes,
                       _In_ ULONGLONG Offset,
                       _In_ ULONG Length,
                       _Inout_ PUCHAR Buffer)
{
    PDEVICE_OBJECT DeviceObject;

    DeviceObject = static_cast<PDEVICE_OBJECT>(Context);
    if (!DeviceObject ||
        (SectorBytes != 512 && SectorBytes != 4096))
    {
        return STATUS_INVALID_PARAMETER;
    }

    /*
     * Metadata is rewritten constantly and usually superseded moments later,
     * so a write that fits inside one block is held in the cache and
     * committed in batches. Reads come from those same blocks, so a held-back
     * write is never invisible; anything reaching the volume another way
     * flushes first.
     */
    if (NtfsCacheReady && Length <= NTFS_CACHE_BLOCK_SIZE)
    {
        ULONGLONG Block = Offset >> NTFS_CACHE_BLOCK_SHIFT;
        ULONG BlockOffset = (ULONG)(Offset & (NTFS_CACHE_BLOCK_SIZE - 1));

        if (BlockOffset + Length <= NTFS_CACHE_BLOCK_SIZE)
        {
            const ULONG MaxFillAttempts = 4;
            NTFS_CACHE_SLOT* Slot;

            ExAcquireFastMutex(&NtfsCacheMutex);
            Slot = NtfsCacheProbe(DeviceObject, Block);
            if (!Slot && Length == NTFS_CACHE_BLOCK_SIZE)
            {
                /* A full overwrite needs no disk snapshot. */
                NtfsCacheInstallLocked(DeviceObject, Block, Buffer, NULL);
                Slot = NtfsCacheProbe(DeviceObject, Block);
            }
            for (ULONG Attempt = 1; !Slot && Length < NTFS_CACHE_BLOCK_SIZE; ++Attempt)
            {
                NTFS_PENDING_FILL Fill;
                NtfsCacheBeginFillLocked(&Fill, DeviceObject, Block);
                ExReleaseFastMutex(&NtfsCacheMutex);

                PUCHAR Staged = (PUCHAR)ExAllocatePoolUninitialized(
                    NonPagedPoolNx, NTFS_CACHE_BLOCK_SIZE, 'CftN');
                NTSTATUS Status = Staged ? ReadDisk(DeviceObject, Block << NTFS_CACHE_BLOCK_SHIFT,
                                                    NTFS_CACHE_BLOCK_SIZE, Staged)
                                         : STATUS_INSUFFICIENT_RESOURCES;

                ExAcquireFastMutex(&NtfsCacheMutex);
                if (NT_SUCCESS(Status))
                    NtfsCacheInstallLocked(DeviceObject, Block, Staged, &Fill.Version);
                if (Staged)
                    ExFreePoolWithTag(Staged, 'CftN');

                BOOLEAN Current = NtfsCacheEndFillLocked(&Fill);
                Slot = NtfsCacheProbe(DeviceObject, Block);
                if (Slot || Current)
                    break;

                /* Never merge a stale block or spin indefinitely under sustained writes. */
                if (Attempt == MaxFillAttempts)
                {
                    ExReleaseFastMutex(&NtfsCacheMutex);
                    return STATUS_RETRY;
                }
            }

            if (Slot)
            {
                ASSERT(Slot->Data != NULL);
                RtlCopyMemory(Slot->Data + BlockOffset, Buffer, Length);
                Slot->Generation++;
                NtfsCacheNoteWrite(DeviceObject, Block);
                if (!Slot->Dirty)
                {
                    Slot->Dirty = TRUE;
                    NtfsCacheDirtyCount++;
                }
                BOOLEAN Flush = NtfsCacheDirtyCount > NTFS_CACHE_DIRTY_LIMIT;
                ExReleaseFastMutex(&NtfsCacheMutex);
                if (Flush)
                    NtfsCacheFlushSome(NTFS_CACHE_DIRTY_SLICE);
                NtfsCacheScheduleLazyWrite();
                return STATUS_SUCCESS;
            }
            ExReleaseFastMutex(&NtfsCacheMutex);
        }
    }

    return NtfsWriteDiskRangeKm(DeviceObject, SectorBytes, Offset, Length, Buffer);
}

extern "C"
BOOLEAN
NtfsClustersCoverCacheBlocksKm(_In_ ULONGLONG ClusterBytes)
{
    return ClusterBytes != 0 && ClusterBytes % NTFS_CACHE_BLOCK_SIZE == 0;
}

extern "C"
NTSTATUS
NtfsDiskFlushMediaKm(_In_ PDEVICE_OBJECT DeviceObject)
{
    return NtfsPerformDiskIo(IRP_MJ_FLUSH_BUFFERS, DeviceObject, 0, 0, NULL);
}

extern "C"
NTSTATUS
NtfsWriteDiskRangeKm(_In_opt_ void *Context, _In_ ULONG SectorBytes,
                     _In_ ULONGLONG Offset, _In_ ULONG Length, _Inout_ PUCHAR Buffer)
{
    PDEVICE_OBJECT Device = static_cast<PDEVICE_OBJECT>(Context);
    if (!Device || (Length && !Buffer) || !SectorBytes || SectorBytes > NTFS_DISK_IO_CHUNK_SIZE ||
        NTFS_DISK_IO_CHUNK_SIZE % SectorBytes || Offset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    if (!Length)
        return STATUS_SUCCESS;
    NTSTATUS Status = NtfsCacheFlushRange(Device, Offset, Length);
    if (!NT_SUCCESS(Status))
        return Status;

    ULONG Skip = (ULONG)(Offset % SectorBytes);
    if (!Skip && Length % SectorBytes == 0)
    {
        Status = WriteDisk(Device, Offset, Length, Buffer);
    }
    else
    {
        ULONGLONG DiskOffset = Offset - Skip;
        ULONG Tail = (ULONG)((Offset + Length) % SectorBytes);
        ULONG Pad = Tail ? SectorBytes - Tail : 0;
        ULONGLONG Rounded = (ULONGLONG)Skip + Length + Pad;
        if (DiskOffset > ~(ULONGLONG)0 - Rounded)
            return STATUS_INVALID_PARAMETER;
        ULONG Capacity = (ULONG)min(Rounded, (ULONGLONG)NTFS_DISK_IO_CHUNK_SIZE);
        PUCHAR Staged = new(NonPagedPool, TAG_NTFS) UCHAR[Capacity];
        if (!Staged)
            return STATUS_INSUFFICIENT_RESOURCES;
        ULONG Copied = 0;
        while (NT_SUCCESS(Status) && Rounded)
        {
            ULONG Piece = (ULONG)min(Rounded, (ULONGLONG)Capacity);
            ULONG Bytes = min(Length - Copied, Piece - Skip);
            /* A cache miss can fall back to a single-block sector merge. */
            NTFS_PENDING_FILL Fill;
            ULONGLONG Block = DiskOffset >> NTFS_CACHE_BLOCK_SHIFT;
            BOOLEAN Guard = NtfsCacheReady && !Copied &&
                            Block == ((DiskOffset + Rounded - 1) >> NTFS_CACHE_BLOCK_SHIFT);
            if (Guard)
            {
                ExAcquireFastMutex(&NtfsCacheMutex);
                NtfsCacheBeginFillLocked(&Fill, Device, Block);
                ExReleaseFastMutex(&NtfsCacheMutex);
            }
            if (Skip)
                Status = ReadDisk(Device, DiskOffset, SectorBytes, Staged);
            if (NT_SUCCESS(Status) && Piece == Rounded && Pad && (!Skip || Piece != SectorBytes))
                Status = ReadDisk(Device, DiskOffset + Piece - SectorBytes, SectorBytes, Staged + Piece - SectorBytes);
            if (Guard)
            {
                ExAcquireFastMutex(&NtfsCacheMutex);
                BOOLEAN Current = NtfsCacheEndFillLocked(&Fill);
                ExReleaseFastMutex(&NtfsCacheMutex);
                if (!Current && NT_SUCCESS(Status))
                {
                    delete[] Staged;
                    return STATUS_RETRY;
                }
            }
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(Staged + Skip, Buffer + Copied, Bytes);
                Status = WriteDisk(Device, DiskOffset, Piece, Staged);
            }
            Copied += Bytes;
            DiskOffset += Piece;
            Rounded -= Piece;
            Skip = 0;
        }
        ASSERT(!NT_SUCCESS(Status) || Copied == Length);
        delete[] Staged;
    }

    if (NT_SUCCESS(Status))
        NtfsCacheUpdateRange(Device, Offset, Length, Buffer);
    else
        NtfsCacheDropCleanRange(Device, Offset, Length);
    return Status;
}

BOOLEAN
NtfsIsNameInExpression(_In_     PUNICODE_STRING Expression,
                       _In_     PUNICODE_STRING Name,
                       _In_     BOOLEAN IgnoreCase,
                       _In_opt_ PWCHAR UpcaseTable)
{
    return FsRtlIsNameInExpression(Expression,
                                   Name,
                                   IgnoreCase,
                                   UpcaseTable);
}

#ifdef __cplusplus
}
#endif

extern "C"
NTSTATUS
NtfsDiskFlushKm(VOID)
{
    return NtfsCacheFlushAll(NULL);
}

extern "C"
NTSTATUS
NtfsDiskUnloadKm(VOID)
{
    if (!NtfsCacheReady)
        return STATUS_SUCCESS;

    InterlockedExchange(&NtfsCacheLazyStopped, 1);
    KeCancelTimer(&NtfsCacheLazyTimer);
    KeFlushQueuedDpcs();
    KeWaitForSingleObject(&NtfsCacheLazyIdle, Executive, KernelMode, FALSE, NULL);
    return NtfsCacheFlushAll(NULL);
}

extern "C"
NTSTATUS
NtfsDiskFlushVolumeKm(_In_ PDEVICE_OBJECT DeviceObject)
{
    if (!DeviceObject)
        return STATUS_INVALID_PARAMETER;
    return NtfsCacheFlushAll(DeviceObject);
}

extern "C"
NTSTATUS
NtfsDiskFlushRangeKm(_In_ PDEVICE_OBJECT DeviceObject,
                    _In_ ULONGLONG Offset,
                    _In_ ULONG Length)
{
    if (!DeviceObject || Offset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    return NtfsCacheFlushRange(DeviceObject, Offset, Length);
}

extern "C"
NTSTATUS
NtfsDiskBeginDirectWriteKm(_In_ PDEVICE_OBJECT DeviceObject,
                           _In_ ULONGLONG Offset,
                           _In_ ULONG Length)
{
    if (!DeviceObject || !Length || Offset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    if (((Offset | Length) & (NTFS_CACHE_BLOCK_SIZE - 1)) != 0)
        return STATUS_NOT_SUPPORTED;
    return NtfsCacheFlushRange(DeviceObject, Offset, Length);
}

extern "C"
VOID
NtfsDiskEndDirectWriteKm(_In_ PDEVICE_OBJECT DeviceObject,
                         _In_ ULONGLONG Offset,
                         _In_ ULONG Length)
{
    NT_ASSERT(DeviceObject != NULL);
    NT_ASSERT(Length != 0);
    NT_ASSERT(((Offset | Length) & (NTFS_CACHE_BLOCK_SIZE - 1)) == 0);
    NtfsCacheInvalidateRange(DeviceObject, Offset, Length);
}

extern "C"
VOID
NtfsDiskDropCleanRangeKm(_In_ PDEVICE_OBJECT DeviceObject,
                         _In_ ULONGLONG Offset,
                         _In_ ULONG Length)
{
    NT_ASSERT(DeviceObject != NULL);
    if (!Length || Offset > ~(ULONGLONG)0 - Length)
        return;
    NtfsCacheDropCleanRange(DeviceObject, Offset, Length);
}

extern "C"
NTSTATUS
NtfsDiskReadKm(_In_ PDEVICE_OBJECT DeviceObject,
               _In_ ULONG SectorBytes,
               _In_ ULONGLONG Offset,
               _In_ ULONG Length,
               _Out_writes_bytes_(Length) PVOID Buffer)
{
    if (!DeviceObject || !Buffer || !Length || Offset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    return NtfsReadVolumeContext(DeviceObject,
                                 SectorBytes,
                                 Offset,
                                 Length,
                                 (PUCHAR)Buffer);
}

extern "C"
NTSTATUS
NtfsDiskWriteKm(_In_ PDEVICE_OBJECT DeviceObject,
                _In_ ULONG SectorBytes,
                _In_ ULONGLONG Offset,
                _In_ ULONG Length,
                _In_reads_bytes_(Length) const VOID* Buffer)
{
    if (!DeviceObject || !Buffer || !Length || Offset > ~(ULONGLONG)0 - Length)
        return STATUS_INVALID_PARAMETER;
    return NtfsWriteVolumeContext(DeviceObject,
                                  SectorBytes,
                                  Offset,
                                  Length,
                                  (PUCHAR)Buffer);
}
