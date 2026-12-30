/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reject stale metadata blocks read across a direct write
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"
#include <initializer_list>
#include "sdk/lib/fslib/ntfslib_new/src/volume/disk.cpp"
#include "sdk/lib/fslib/ntfslib_new/src/filerecord/write/filedata.cpp"

Volume::~Volume() = default;

static DEVICE_OBJECT D, Other;
static int FailAllocation;
static UCHAR Disk[5 * NTFS_CACHE_BLOCK_SIZE];
static int ChangeDuringRead, DirectWrites, OtherWrites, FailRead, Nested;

extern "C" PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    return FailAllocation && Tag == 'CftN' ? NULL : malloc(Size);
}

static int Reads, WatchWrite, CleanWrite, FailWriteBack, WriteBacks;

extern "C" VOID NTAPI ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql = (KIRQL)Mutex->OldIrql;
    if (WatchWrite && Mutex == &NtfsCacheMutex && NtfsCacheSlots[0].Owner && !NtfsCacheSlots[0].Dirty)
    {
        ASSERT(NtfsCacheSlots[0].Data != NULL);
        if (NtfsCacheSlots[0].Data[1] != Disk[1])
            CleanWrite = 1;
    }
    ExReleaseFastMutexUnsafe(Mutex);
    KeLowerIrql(OldIrql);
}

static ULONG Neighbor, CompetingSector;
static int FailDiskWrite, FailOnRead, UnguardedWrites;
static bool CacheAfterFlush;

static PDEVICE_OBJECT ActiveWriter()
{
    if (IsListEmpty(&NtfsCacheWriters))
        return NULL;
    return CONTAINING_RECORD(NtfsCacheWriters.Flink, NTFS_CACHE_WRITER, Entry)->Owner;
}

void* __cdecl operator new[](size_t Size, POOL_TYPE Pool, ULONG Tag) noexcept
{
    if (CacheAfterFlush && Tag == TAG_NTFS)
    {
        UCHAR Block[NTFS_CACHE_BLOCK_SIZE] = {42};
        HOST_CHECK(!NtfsCacheMutex.Owner && !ActiveWriter());
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 0, sizeof(Block), Block) == STATUS_SUCCESS);
    }
    return new UCHAR[Size];
}

static NTSTATUS ReadBytes(PDEVICE_OBJECT D, ULONGLONG Offset, ULONG Length, PUCHAR Out)
{
    if (NtfsCacheMutex.Owner || (Length != NTFS_CACHE_BLOCK_SIZE && Length != 512) || Offset > sizeof(Disk) - Length)
        abort();
    ++Reads;
    if ((FailRead && Length == NTFS_CACHE_BLOCK_SIZE) || Reads == FailOnRead)
        return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Out, Disk + Offset, Length);
    if (CacheAfterFlush && !ActiveWriter())
    {
        NTSTATUS Status = NtfsCacheWriteBackOne(D, 0);
        ASSERT(Status == STATUS_SUCCESS);
    }
    if (Nested)
    {
        UCHAR Value = 6;
        Nested = 0;
        HOST_CHECK(NtfsWriteVolumeContext(D, 512, 0, 1, &Value) == STATUS_SUCCESS);
    }
    if (CompetingSector && !ActiveWriter())
    {
        UCHAR Data[4096];
        ASSERT(Reads <= 4);
        ASSERT(Offset <= Neighbor && Neighbor < Offset + Length);
        memcpy(Data, Disk + Offset, Length);
        ++Data[Neighbor - Offset];
        HOST_CHECK(NtfsWriteDiskRangeKm(D, CompetingSector, Offset, Length, Data) == STATUS_SUCCESS);
    }
    else if (ChangeDuringRead)
    {
        ASSERT(Offset <= Neighbor && Neighbor < Offset + Length);
        ++Disk[Neighbor];
        NtfsCacheUpdateRange(D, Neighbor, 1, Disk + Neighbor);
        --ChangeDuringRead;
    }
    else if (OtherWrites)
    {
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
        NtfsCacheUpdateRange(D, NTFS_CACHE_SETS * NTFS_CACHE_BLOCK_SIZE, 1, Disk);
        NtfsCacheDiscardOwner(&Other);
        --OtherWrites;
    }
    return STATUS_SUCCESS;
}
static NTSTATUS WriteBytes(PDEVICE_OBJECT Owner, ULONGLONG Offset, ULONG Length, PUCHAR Data)
{
    ASSERT(!NtfsCacheMutex.Owner && Length <= sizeof(Disk) && Offset <= sizeof(Disk) - Length);
    if (Owner == &Other)
    {
        ASSERT(!Offset && Other.ReferenceCount == 4 && ActiveWriter() == Owner);
        ++WriteBacks;
        if (FailWriteBack)
            return STATUS_INSUFFICIENT_RESOURCES;
        ++Disk[0];
        NtfsCacheUpdateRange(&D, 0, 1, Disk);
        return STATUS_SUCCESS;
    }
    if (!NtfsCacheReady)
        ASSERT(!ActiveWriter());
    else if (ActiveWriter() != Owner)
        ++UnguardedWrites;
    if (FailDiskWrite)
        return STATUS_INSUFFICIENT_RESOURCES;
    ++DirectWrites;
    memcpy(Disk + Offset, Data, Length);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Transfer(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONGLONG Offset = Stack->Parameters.Write.ByteOffset.QuadPart;
    ULONG Length = Stack->Parameters.Write.Length;
    PUCHAR Buffer = (PUCHAR)Irp->UserBuffer;
    NTSTATUS Status = Stack->MajorFunction == IRP_MJ_READ ? ReadBytes(Device, Offset, Length, Buffer)
                                                         : WriteBytes(Device, Offset, Length, Buffer);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Length : 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

static bool WriteReleased(ULONG Set)
{
    if (NtfsPendingFills[Set])
        return false;
    return !NtfsCacheMutex.Owner && !ActiveWriter();
}

static void CheckRunWrite(ULONG Sector, int Changes, bool Continuous = false)
{
    static UCHAR First[4096], Last[4096], Input[4097];
    Volume V{};
    V.IoContext = &D;
    V.BytesPerSector = Sector;
    V.SectorsPerCluster = (UINT8)(4096 / Sector);
    V.SectorsInVolume = sizeof(Disk) / Sector;
    DataRun Tail = {nullptr, 4, 1, FALSE};
    DataRun Head = {&Tail, 2, 1, FALSE};

    memset(Disk, 0x11, sizeof(Disk));
    memset(Input, 0x77, sizeof(Input));
    NtfsCacheVictim(&D, 2)->Data = First;
    NtfsCacheVictim(&D, 4)->Data = Last;
    Neighbor = 4 * 4096 + 1;
    CompetingSector = Continuous ? Sector : 0;
    ChangeDuringRead = Continuous ? 0 : Changes;
    Reads = 0;
    NTSTATUS Status = WriteRunBytes(&V, &Head, 0, Input, sizeof(Input));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "sector %u, changes %d, status %d", Sector, Changes, Status);
    HOST_CHECK(WriteReleased(4));
    HOST_CHECK(!ChangeDuringRead && Reads <= 6);
    HOST_CHECK(!UnguardedWrites);
    HOST_CHECK(NtfsCacheDirtyCount == (Changes < 4 ? 2u : 1u));
    HOST_CHECK(D.ReferenceCount == (int)NtfsCacheDirtyCount);
    HOST_CHECK(NtfsCacheWriteBackOne(&D, 2) == STATUS_SUCCESS);
    HOST_CHECK(NtfsCacheWriteBackOne(&D, 4) == STATUS_SUCCESS);
    HOST_CHECK(!memcmp(Disk + 2 * sizeof(First), Input, sizeof(First)));
    HOST_CHECK(Disk[4 * sizeof(Last)] == Input[sizeof(First)]);
    HOST_CHECK(Disk[Neighbor] == 0x11 + Changes);
    HOST_CHECK(Disk[Neighbor + 1] == 0x11 && Disk[4 * sizeof(Last) - 1] == 0x11);
    NtfsCacheDiscardOwner(&D);
    HOST_CHECK(!D.ReferenceCount && !NtfsCacheDirtyCount && !NtfsCacheMutex.Owner && !ActiveWriter());
    Neighbor = CompetingSector = 0;
    ChangeDuringRead = DirectWrites = UnguardedWrites = 0;
}

int main()
{
    static DRIVER_OBJECT Driver;
    Driver.MajorFunction[IRP_MJ_READ] = Driver.MajorFunction[IRP_MJ_WRITE] = Transfer;
    D.DriverObject = Other.DriverObject = &Driver;
    NtfsCacheInitialize();

    for (ULONG Sector : {512u, 4096u})
    {
        for (int Changes : {0, 3, 4, 5})
            CheckRunWrite(Sector, Changes);
        CheckRunWrite(Sector, 4, true);
    }

    UCHAR Cross[] = {3, 4};
    for (int Ready : {0, 1})
    {
        NtfsCacheReady = Ready;
        memset(Disk, 1, sizeof(Disk));
        Reads = DirectWrites = 0;
        HOST_CHECK(NtfsWriteDiskRangeKm(&D, 512, 4095, sizeof(Cross), Cross) == STATUS_SUCCESS);
        HOST_CHECK(Reads == 2 && DirectWrites == 1 && !UnguardedWrites);
        HOST_CHECK(Disk[4094] == 1 && Disk[4095] == 3 && Disk[4096] == 4 && Disk[4097] == 1);
        HOST_CHECK(!ActiveWriter() && !NtfsCacheMutex.Owner && !D.ReferenceCount);
    }
    Reads = DirectWrites = UnguardedWrites = 0;

    static UCHAR Data[NTFS_CACHE_BLOCK_SIZE];
    UCHAR Bytes[2] = {0}, Write = 5;
    for (int Writing = 0; Writing <= 1; ++Writing)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        NtfsCacheSlots[1].Tag = NTFS_CACHE_EMPTY;
        D.ReferenceCount = NtfsCacheDirtyCount = 0;
        Disk[0] = Writing ? 7 : 8;
        Disk[1] = 2;
        ChangeDuringRead = Writing ? 2 : 1;
        NTSTATUS Status = Writing ? NtfsWriteVolumeContext(&D, 512, 1, 1, &Write)
                                  : NtfsReadVolumeContext(&D, 512, 0, 1, Bytes);
        HOST_CHECK(Status == STATUS_SUCCESS && !ChangeDuringRead && !NtfsCacheMutex.Owner);
        HOST_CHECK(!DirectWrites && NtfsCacheDirtyCount == (ULONG)Writing);
        HOST_CHECK(Writing || (!NtfsCacheProbe(&D, 0) && !D.ReferenceCount));
        HOST_CHECK(NtfsReadVolumeContext(&D, 512, 0, 2, Bytes) == STATUS_SUCCESS);
        HOST_CHECK(Bytes[0] == 9 && Bytes[1] == (Writing ? 5 : 2));
        HOST_CHECK(NtfsCacheProbe(&D, 0) == &NtfsCacheSlots[0] && D.ReferenceCount == 1);
        HOST_CHECK(!NtfsCacheMutex.Owner && NtfsCacheSlots[0].Dirty == Writing && NtfsCacheDirtyCount == (ULONG)Writing);
    }
    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    D.ReferenceCount = NtfsCacheDirtyCount = 0;
    ChangeDuringRead = 0;
    OtherWrites = 4;
    Disk[0] = 9;
    DirectWrites = 0;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
    HOST_CHECK(OtherWrites == 3 && !NtfsCacheMutex.Owner && !DirectWrites);
    HOST_CHECK(Data[0] == 9 && Data[1] == Write && NtfsCacheDirtyCount == 1);
    OtherWrites = 0;
    for (int Attempt = 0; Attempt < 3; ++Attempt)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = 0;
        FailAllocation = Attempt == 0;
        FailRead = Attempt == 1;
        Nested = Attempt == 2;
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(!NtfsCacheMutex.Owner && DirectWrites == (Attempt != 2));
        HOST_CHECK(NtfsCacheDirtyCount == (ULONG)(Attempt == 2) && D.ReferenceCount == (Attempt == 2));
        HOST_CHECK(Attempt == 2 ? Data[0] == 6 && Data[1] == Write : Disk[1] == Write);
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
    }
    for (ULONG Sector : {512u, 4096u})
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
        Disk[0] = 1;
        Disk[1] = 2;
        ChangeDuringRead = 5;
        HOST_CHECK(NtfsWriteVolumeContext(&D, Sector, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(Reads <= 6 && !ChangeDuringRead && DirectWrites == 1);
        HOST_CHECK(!NtfsCacheMutex.Owner && !NtfsCacheProbe(&D, 0) && !NtfsCacheDirtyCount && !D.ReferenceCount);
        HOST_CHECK(Disk[0] == 6);
        HOST_CHECK(Disk[1] == Write);

        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
        Disk[1] = 2;
        ChangeDuringRead = 3;
        WatchWrite = 1;
        HOST_CHECK(NtfsWriteVolumeContext(&D, Sector, 1, 1, &Write) == STATUS_SUCCESS);
        WatchWrite = 0;
        HOST_CHECK(!CleanWrite);
        CleanWrite = 0;
        HOST_CHECK(Reads == 4 && !ChangeDuringRead && !DirectWrites);
        HOST_CHECK(NtfsReadVolumeContext(&D, Sector, 0, 2, Bytes) == STATUS_SUCCESS);
        HOST_CHECK(Bytes[0] == Disk[0] && Bytes[1] == Write);
        HOST_CHECK(!NtfsCacheMutex.Owner && NtfsCacheDirtyCount == 1 && D.ReferenceCount == 1);
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
    }
    /* An allocation failure takes the sector read/modify/write path. */
    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
    Disk[0] = 1;
    Disk[1] = 2;
    ChangeDuringRead = FailAllocation = 1;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
    HOST_CHECK(!NtfsCacheMutex.Owner && DirectWrites == 1 && Reads == 2 && !D.ReferenceCount);
    HOST_CHECK(Disk[0] == 2 && Disk[1] == Write);
    FailAllocation = 0;
    for (int Failure : {1, 2, 0})
    {
        Reads = DirectWrites = 0;
        ChangeDuringRead = Failure == 1 ? 0 : 1;
        FailOnRead = Failure;
        FailDiskWrite = !Failure;
        Disk[1] = 2;
        HOST_CHECK(NtfsWriteDiskRangeKm(&D, 512, 1, 1, &Write) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(WriteReleased(0));
        HOST_CHECK(!DirectWrites && Disk[1] == 2 && !D.ReferenceCount);
    }
    FailDiskWrite = ChangeDuringRead = 0;

    Disk[0] = 1;
    CacheAfterFlush = true;
    HOST_CHECK(NtfsWriteDiskRangeKm(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
    CacheAfterFlush = false;
    HOST_CHECK(NtfsCacheWriteBackOne(&D, 0) == STATUS_SUCCESS);
    HOST_CHECK(Disk[0] == 42 && Disk[1] == Write);
    NtfsCacheDiscardOwner(&D);
    HOST_CHECK(!D.ReferenceCount && !NtfsCacheMutex.Owner && !ActiveWriter() && !NtfsCacheDirtyCount);

    /* A victim writeback drops the mutex after the read, before installation. */
    static UCHAR Second[NTFS_CACHE_BLOCK_SIZE];
    for (int Fail = 0; Fail <= 1; ++Fail)
    {
        NtfsCacheSlots[0] = {0, Data, &Other, 0, TRUE};
        NtfsCacheSlots[1] = {NTFS_CACHE_SETS, Second, &Other, 0, TRUE};
        Other.ReferenceCount = NtfsCacheDirtyCount = 2;
        D.ReferenceCount = DirectWrites = Reads = WriteBacks = 0;
        FailWriteBack = Fail;
        Disk[0] = 1;
        Disk[1] = 2;
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(!NtfsCacheMutex.Owner && WriteBacks == 1 && DirectWrites == Fail && Reads == 2);
        HOST_CHECK(NtfsCacheDirtyCount == 2 && Other.ReferenceCount == 1 + Fail && D.ReferenceCount == 1 - Fail);
        HOST_CHECK(Fail ? Disk[1] == Write && NtfsCacheSlots[0].Owner == &Other
                        : Data[0] == 2 && Data[1] == Write && NtfsCacheSlots[0].Owner == &D);
    }

    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    NtfsCacheSlots[1] = {NTFS_CACHE_EMPTY, Second, NULL, 0, FALSE};
    Other.ReferenceCount = D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
    UCHAR Full[NTFS_CACHE_BLOCK_SIZE] = {4, 7};
    WatchWrite = 1;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 0, sizeof(Full), Full) == STATUS_SUCCESS);
    HOST_CHECK(!NtfsCacheMutex.Owner && !Reads && !DirectWrites && !CleanWrite);
    HOST_CHECK(D.ReferenceCount == 1 && NtfsCacheDirtyCount == 1 && !memcmp(Data, Full, sizeof(Full)));
    return HOST_CHECK_DONE();
}
