/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve a transaction log and its staging files until recovery succeeds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfspch.h"
#include <hostrt.h>
#include "txf_types.h"

typedef enum
{
    NoFailure,
    DeviceName,
    OpenStaging,
    Enumerate,
    ReadLog,
    QueryFirst,
    DeleteFirst,
    DeleteSecond,
    Flush,
    RemoveLog,
    BadLog,
    UnknownState,
    NoStaging,
    NoEntries,
    StartTransaction,
    FailSweep,
    QueryTarget,
    ApplyFailed
} FAILURE;

static const UNICODE_STRING Source = RTL_CONSTANT_STRING(L"\\a");
static const UNICODE_STRING Target = RTL_CONSTANT_STRING(L"\\b");
static const UNICODE_STRING Staged = RTL_CONSTANT_STRING(NTFS_TXF_STAGING_ROOT L"\\1.tmp");
static VolumeContextBlock Volume;
static DEVICE_OBJECT Device;
static FAILURE Failure;
static BOOLEAN LogPresent, Present[2], Locked, Prepared, Replaced;
static ULONG Sweeps, Discards, Opens, Closes, Applied[2];
static ULONG Moves, Links, Copies, Flushes;

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.TxfStagingLock && !Locked);
    Locked = TRUE;
    if (Failure == StartTransaction)
        Volume.TxfActiveCount = 1;
}

VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    HOST_CHECK(Lock == &Volume.TxfStagingLock && Locked);
    Locked = FALSE;
}

static NTSTATUS NtfsTxfEnsureDeviceName(PVolumeContextBlock V, PDEVICE_OBJECT D)
{
    HOST_CHECK(Locked && V == &Volume && D == &Device);
    return Failure == DeviceName ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS;
}

static NTSTATUS NtfsTxfOpenStaging(PVolumeContextBlock V, BOOLEAN Create, PHANDLE Handle)
{
    HOST_CHECK(Locked && !Create && Volume.TxfRecoveryThread == PsGetCurrentThread());
    if (Failure == OpenStaging)
        return STATUS_DEVICE_NOT_READY;
    if (Failure == NoStaging)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *Handle = &Device;
    Opens++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    HOST_CHECK(Handle == &Device && Locked);
    Closes++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryDirectoryFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context,
                                    PIO_STATUS_BLOCK Io, PVOID Data, ULONG Size, FILE_INFORMATION_CLASS Class,
                                    BOOLEAN Single, PUNICODE_STRING Pattern, BOOLEAN Restart)
{
    PFILE_DIRECTORY_INFORMATION Entry = Data;
    static const WCHAR Name[] = L"1.log";

    HOST_CHECK(Locked && Handle == &Device && Single && Restart);
    if (Failure == Enumerate)
        return STATUS_IO_DEVICE_ERROR;
    if (Failure == NoEntries)
        return STATUS_NO_MORE_FILES;
    if (!LogPresent)
        return STATUS_NO_SUCH_FILE;
    Entry->FileAttributes = FILE_ATTRIBUTE_NORMAL;
    Entry->FileNameLength = sizeof(Name) - sizeof(WCHAR);
    RtlCopyMemory(Entry->FileName, Name, Entry->FileNameLength);
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsTxfReadLog(PVolumeContextBlock V, PCUNICODE_STRING Path,
                               PNTFS_TXF_LOG_HEADER *Log, PULONG Size)
{
    ULONG Step = NtfsTxfLogRecordSize(2 * sizeof(WCHAR), 0, 0);
    ULONG Index;

    *Log = NULL;
    HOST_CHECK(LogPresent && NtfsTxfUnder(&NtfsTxfStagingRoot, Path));
    if (Failure == ReadLog)
        return STATUS_IO_DEVICE_ERROR;
    *Size = NTFS_TXF_LOG_HEADER_SIZE + 2 * Step;
    *Log = ExAllocatePoolZero(PagedPool, *Size, TAG_NTFS_TXF);
    if (!*Log)
        return STATUS_INSUFFICIENT_RESOURCES;
    (*Log)->Count = 2;
    (*Log)->RecordBytes = 2 * Step;
    (*Log)->State = Prepared ? NTFS_TXF_LOG_PREPARED : NTFS_TXF_LOG_COMMITTED;
    if (Failure == UnknownState)
        (*Log)->State = 0;
    for (Index = 0; Index < 2; Index++)
    {
        PNTFS_TXF_LOG_RECORD Record = (PNTFS_TXF_LOG_RECORD)((PUCHAR)*Log + NTFS_TXF_LOG_HEADER_SIZE + Index * Step);
        PWCHAR Name = (PWCHAR)(Record + 1);

        Record->Kind = NtfsTxfDeleted;
        Record->Identity = Index + 1;
        Record->NameLength = 2 * sizeof(WCHAR);
        Name[0] = L'\\';
        Name[1] = (WCHAR)(L'a' + Index);
    }
    return STATUS_SUCCESS;
}

static BOOLEAN NtfsTxfValidLog(PNTFS_TXF_LOG_HEADER Log, ULONG Size)
{
    return Failure != BadLog && Log->Count == 2 && Size == NTFS_TXF_LOG_HEADER_SIZE + Log->RecordBytes;
}

static NTSTATUS NtfsTxfQuery(PVolumeContextBlock V, PCUNICODE_STRING Name, PNTFS_TXF_INFO Info)
{
    ULONG Index = NtfsTxfEqual(Name, &Staged) ? 0 : Name->Buffer[1] - L'a';

    HOST_CHECK(Index < 2);
    if (Failure == (Index ? QueryTarget : QueryFirst))
        return STATUS_IO_DEVICE_ERROR;
    if (Index >= 2 || !Present[Index])
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Info->FileReference = !Index && Replaced ? 99 : Index + 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsTxfDeleteOne(PVolumeContextBlock V, PCUNICODE_STRING Name)
{
    ULONG Index;

    if (NtfsTxfUnder(&NtfsTxfStagingRoot, Name))
    {
        if (Failure == RemoveLog)
            return STATUS_IO_DEVICE_ERROR;
        LogPresent = FALSE;
        return STATUS_SUCCESS;
    }
    Index = Name->Buffer[1] - L'a';
    HOST_CHECK(Index < 2 && Present[Index]);
    if (Index >= 2 || Failure == (Index ? DeleteSecond : DeleteFirst))
        return STATUS_IO_DEVICE_ERROR;
    Present[Index] = FALSE;
    Applied[Index]++;
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsTxfSetName(PVolumeContextBlock V, PCUNICODE_STRING From, PCUNICODE_STRING To, BOOLEAN Link)
{
    HOST_CHECK(NtfsTxfEqual(From, &Source) || (!Link && NtfsTxfEqual(From, &Staged)));
    HOST_CHECK(NtfsTxfEqual(To, &Target));
    if (Link)
        Links++;
    else
        Moves++;
    return Failure == ApplyFailed ? STATUS_DISK_FULL : STATUS_SUCCESS;
}

static NTSTATUS NtfsTxfCopyData(PVolumeContextBlock V, PCUNICODE_STRING Path, PCUNICODE_STRING To,
                                ULONGLONG Id, BOOLEAN Replace)
{
    HOST_CHECK(NtfsTxfEqual(Path, &Staged) && !To && Id == 1 && Replace);
    Copies++;
    return Failure == ApplyFailed ? STATUS_DISK_FULL : STATUS_SUCCESS;
}

NTSTATUS NtfsFlushVolume(PVolumeContextBlock V, BOOLEAN Purge)
{
    Flushes++;
    return Failure == Flush ? STATUS_IO_DEVICE_ERROR : STATUS_SUCCESS;
}

static VOID NtfsTxfDiscardLogged(PVolumeContextBlock V, PNTFS_TXF_LOG_HEADER Log) { Discards++; }

static NTSTATUS NtfsTxfDeleteTree(PVolumeContextBlock V, PCUNICODE_STRING Path, BOOLEAN ChildrenOnly)
{
    HOST_CHECK(ChildrenOnly && NtfsTxfEqual(Path, &NtfsTxfStagingRoot));
    Sweeps++;
    if (Failure == FailSweep)
        return STATUS_DEVICE_NOT_READY;
    LogPresent = FALSE;
    return STATUS_SUCCESS;
}

#include "txf_recovery.h"

static VOID Recover(VOID)
{
    ULONG Allocations = HostPoolAllocations, Frees = HostPoolFrees;

    NtfsTxfRecoverIfPending(&Volume, &Device);
    HOST_CHECK(!Locked && !Volume.TxfRecoveryThread);
    HOST_CHECK(Closes == Opens);
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees - Frees);
}

static VOID Reset(VOID)
{
    Volume.TxfRecoveryPending = TRUE;
    LogPresent = Present[0] = Present[1] = TRUE;
    Sweeps = Discards = Opens = Closes = Applied[0] = Applied[1] = 0;
    Moves = Links = Copies = Flushes = 0;
    Prepared = Replaced = FALSE;
    Failure = NoFailure;
}

static VOID CheckStep(NTFS_TXF_KIND Kind)
{
    NTSTATUS Status;

    Reset();
    Present[1] = FALSE;
    Failure = QueryFirst;
    Status = NtfsTxfApplyStep(&Volume, Kind, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR && !Flushes && !Moves && !Links && !Copies);

    Failure = NoFailure;
    Present[0] = FALSE;
    Status = NtfsTxfApplyStep(&Volume, Kind, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_SUCCESS && !Flushes && !Moves && !Links && !Copies);

    Present[0] = TRUE;
    Failure = ApplyFailed;
    Status = NtfsTxfApplyStep(&Volume, Kind, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_DISK_FULL && !Flushes);
    Failure = NoFailure;
    Status = NtfsTxfApplyStep(&Volume, Kind, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_SUCCESS && Flushes == 1);
    HOST_CHECK(Moves == ((Kind == NtfsTxfCreated || Kind == NtfsTxfRenamed) ? 2 : 0));
    HOST_CHECK(Links == (Kind == NtfsTxfLinked ? 2 : 0));
    HOST_CHECK(Copies == (Kind == NtfsTxfShadow ? 2 : 0));
}

static VOID CheckLink(VOID)
{
    NTSTATUS Status;

    Reset();
    Failure = QueryTarget;
    Status = NtfsTxfApplyStep(&Volume, NtfsTxfLinked, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_IO_DEVICE_ERROR && !Links && !Flushes);
    Reset();
    Failure = QueryFirst;
    Status = NtfsTxfApplyStep(&Volume, NtfsTxfLinked, 2, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_SUCCESS && !Links && !Flushes);
    Reset();
    Replaced = TRUE;
    Status = NtfsTxfApplyStep(&Volume, NtfsTxfLinked, 1, &Target, &Source, &Staged);
    HOST_CHECK(Status == STATUS_SUCCESS && !Links && !Flushes);
}

static VOID CheckRetry(FAILURE Step, LONG FailPool)
{
    Reset();
    Failure = Step;
    HostPoolFailAfter = FailPool;
    Recover();
    HostPoolFailAfter = -1;
    HOST_CHECK(Volume.TxfRecoveryPending && LogPresent);
    HOST_CHECK(!Sweeps);
    HOST_CHECK(!Discards);
    HOST_CHECK(!Applied[1] || Step == RemoveLog);
    Failure = NoFailure;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && !LogPresent);
    HOST_CHECK(Applied[0] == 1 && Applied[1] == 1);
    HOST_CHECK(Sweeps == 1);
    Recover();
    HOST_CHECK(Sweeps == 1);
}

int main(void)
{
    FAILURE Step;

    ExInitializeFastMutex(&Volume.TxfMutex);
    InitializeListHead(&Volume.TxfTransactions);
    CheckStep(NtfsTxfCreated);
    CheckStep(NtfsTxfShadow);
    CheckStep(NtfsTxfRenamed);
    CheckStep(NtfsTxfLinked);
    CheckLink();
    for (Step = DeviceName; Step <= UnknownState; Step++)
        CheckRetry(Step, -1);
    CheckRetry(NoFailure, 0);
    CheckRetry(NoFailure, 1);
    CheckRetry(NoFailure, 2);

    Reset();
    Prepared = TRUE;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && !LogPresent && Discards == 1);
    HOST_CHECK(!Applied[0] && !Applied[1]);
    Reset();
    Volume.TxfActiveCount = 1;
    Recover();
    HOST_CHECK(Volume.TxfRecoveryPending && LogPresent && !Opens);
    Volume.TxfActiveCount = 0;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && !LogPresent && Sweeps == 1);

    Reset();
    Failure = StartTransaction;
    Recover();
    HOST_CHECK(Volume.TxfRecoveryPending && LogPresent && !Opens);
    Volume.TxfActiveCount = 0;
    Failure = NoFailure;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && !LogPresent && Sweeps == 1);

    Reset();
    Failure = DeleteSecond;
    Recover();
    HOST_CHECK(Volume.TxfRecoveryPending && LogPresent && !Present[0] && Present[1]);
    Present[0] = Replaced = TRUE;
    Failure = NoFailure;
    Recover();
    HOST_CHECK(!LogPresent && !Volume.TxfRecoveryPending);
    HOST_CHECK(Present[0] && !Present[1] && Applied[0] == 1 && Applied[1] == 1);

    Reset();
    Failure = FailSweep;
    Recover();
    HOST_CHECK(Volume.TxfRecoveryPending && !LogPresent && Sweeps == 1);
    Failure = NoFailure;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && Sweeps == 2);
    HOST_CHECK(Applied[0] == 1 && Applied[1] == 1);

    Reset();
    Failure = NoStaging;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && !Sweeps && !Opens);
    Reset();
    Failure = NoEntries;
    LogPresent = FALSE;
    Recover();
    HOST_CHECK(!Volume.TxfRecoveryPending && Sweeps == 1 && !Discards);
    return HOST_CHECK_DONE();
}
