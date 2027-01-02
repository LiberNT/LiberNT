/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise fast cached reads with a poisoned file record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define ASSERT(x) do { if (!(x)) { std::fprintf(stderr, "assertion failed: %s\n", #x); std::abort(); } } while (0)
#define _Function_class_(x)
#define NTAPI
#define DBG_UNREFERENCED_PARAMETER(x) ((void)(x))
#define FSRTL_CACHE_TOP_LEVEL_IRP 1
using VOID = void;

struct ERESOURCE { unsigned Acquisitions; };
using PERESOURCE = ERESOURCE*;
struct IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; };
using PIO_STATUS_BLOCK = IO_STATUS_BLOCK*;
struct DEVICE_OBJECT { void *DeviceExtension; };
using PDEVICE_OBJECT = DEVICE_OBJECT*;
struct IRP { int Unused; };
using PIRP = IRP*;
struct MDL { int Unused; };
using PMDL = MDL*;
struct FILE_BASIC_INFORMATION { int Unused; };
struct FILE_STANDARD_INFORMATION { int Unused; };
struct FILE_NETWORK_OPEN_INFORMATION { int Unused; };
using PFILE_BASIC_INFORMATION = FILE_BASIC_INFORMATION*;
using PFILE_STANDARD_INFORMATION = FILE_STANDARD_INFORMATION*;
using PFILE_NETWORK_OPEN_INFORMATION = FILE_NETWORK_OPEN_INFORMATION*;
using PUNICODE_STRING = UNICODE_STRING*;
struct FILE_LOCK { BOOLEAN Locked; };
using PFILE_LOCK = FILE_LOCK*;
struct OPLOCK { BOOLEAN Breaking; };
struct StreamContextBlock
{
    FILE_LOCK FileLock;
    OPLOCK Oplock;
    ERESOURCE MainResource;
};
using PStreamContextBlock = StreamContextBlock*;
struct FileContextBlock
{
    PNtfsFileRecord FileRec;
    BOOLEAN IsVolumeOpen;
    PStreamContextBlock StreamCB;
};
using PFileContextBlock = FileContextBlock*;
struct VolumeContextBlock
{
    BOOLEAN Dismounted;
};
using PVolumeContextBlock = VolumeContextBlock*;
struct FILE_OBJECT
{
    void *FsContext;
    void *FsContext2;
};
using PFILE_OBJECT = FILE_OBJECT*;

using PFAST_IO_READ = BOOLEAN (*)(PFILE_OBJECT, PLARGE_INTEGER, ULONG, BOOLEAN, ULONG, void*, PIO_STATUS_BLOCK, PDEVICE_OBJECT);
struct FAST_IO_DISPATCH
{
    ULONG SizeOfFastIoDispatch;
    void *FastIoCheckIfPossible;
    PFAST_IO_READ FastIoRead;
    void *FastIoWrite;
    void *FastIoQueryBasicInfo;
    void *FastIoQueryStandardInfo;
    VOID (*AcquireFileForNtCreateSection)(PFILE_OBJECT);
    VOID (*ReleaseFileForNtCreateSection)(PFILE_OBJECT);
    void *FastIoDetachDevice;
    void *FastIoQueryNetworkOpenInfo;
    BOOLEAN (*FastIoQueryOpen)(PIRP, PFILE_NETWORK_OPEN_INFORMATION, PDEVICE_OBJECT);
};

static int FileSystemDepth;
static int ExclusiveAcquisitions;
static bool RefuseShared;
static PIRP TopLevelIrp;
static BOOLEAN *ChangeOnAcquire;
static int CopyReadCalls;
static NTSTATUS DurableStatus = STATUS_SUCCESS;

static PFileContextBlock NtfsGetFileContext(PFILE_OBJECT FileObject)
{
    return static_cast<PFileContextBlock>(FileObject->FsContext2 ? FileObject->FsContext2 : FileObject->FsContext);
}

static PERESOURCE NtfsGetMainResource(PFileContextBlock FileCB)
{
    return &FileCB->StreamCB->MainResource;
}

static BOOLEAN ReadBooleanAcquire(BOOLEAN const volatile *Source) { return *Source; }
static void FsRtlEnterFileSystem() { ++FileSystemDepth; }
static void FsRtlExitFileSystem() { --FileSystemDepth; }
static BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (RefuseShared && !Wait)
        return FALSE;
    if (ChangeOnAcquire)
    {
        *ChangeOnAcquire = TRUE;
        ChangeOnAcquire = nullptr;
    }
    ++Resource->Acquisitions;
    return TRUE;
}
static BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN)
{
    ++ExclusiveAcquisitions;
    ++Resource->Acquisitions;
    return TRUE;
}
static void ExReleaseResourceLite(PERESOURCE Resource)
{
    --Resource->Acquisitions;
}
static void IoSetTopLevelIrp(PIRP Irp) { TopLevelIrp = Irp; }
static BOOLEAN FsRtlAreThereCurrentFileLocks(PFILE_LOCK Lock) { return Lock->Locked; }
static BOOLEAN FsRtlOplockIsFastIoPossible(OPLOCK *Oplock) { return !Oplock->Breaking; }
static BOOLEAN FsRtlCopyRead(PFILE_OBJECT, PLARGE_INTEGER, ULONG Length, BOOLEAN, ULONG,
                             void*, PIO_STATUS_BLOCK IoStatus, PDEVICE_OBJECT)
{
    ++CopyReadCalls;
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = Length;
    return TRUE;
}
static int QueryOpenCalls;
static BOOLEAN NtfsQueryOpen(PDEVICE_OBJECT, PIRP, PFILE_NETWORK_OPEN_INFORMATION) { ++QueryOpenCalls; return TRUE; }

extern "C" NTSTATUS NtfsFileRecordCheckDurableState(PNtfsFileRecord)
{
    return DurableStatus;
}

#include "../fastio.c"

static int Failures;

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "%s\n", Message);
        ++Failures;
    }
}

int main()
{
    StreamContextBlock Stream = {};
    FileContextBlock File = {};
    FILE_OBJECT Object = {};
    LARGE_INTEGER Offset = {};
    IO_STATUS_BLOCK IoStatus = {};
    UCHAR Byte = 0;
    int RecordOwner = 0;
    VolumeContextBlock Volume = {};
    DEVICE_OBJECT Device = {};

    Device.DeviceExtension = &Volume;

    File.FileRec = reinterpret_cast<PNtfsFileRecord>(&RecordOwner);
    File.StreamCB = &Stream;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;

    Check(NtfsFastIoRead(&Object, &Offset, 1, TRUE, 0, &Byte, &IoStatus, &Device),
          "unpoisoned fast cached read does not complete");
    Check(CopyReadCalls == 1 && IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 1,
          "unpoisoned fast cached read does not reach the cache");
    Check(Stream.MainResource.Acquisitions == 0,
          "unpoisoned fast cached read leaks its stream resource");

    CopyReadCalls = 0;
    IoStatus = {};
    Volume.Dismounted = TRUE;
    Check(!NtfsFastIoRead(&Object, &Offset, 1, TRUE, 0, &Byte, &IoStatus, &Device),
          "fast cached read on a dismounted volume does not fall back to the IRP path");
    Check(CopyReadCalls == 0,
          "fast cached read on a dismounted volume reads the cache");
    Check(Stream.MainResource.Acquisitions == 0,
          "fast cached read on a dismounted volume leaks its stream resource");
    Volume.Dismounted = FALSE;

    BOOLEAN *Changes[] = { &Volume.Dismounted, &Stream.FileLock.Locked, &Stream.Oplock.Breaking };
    for (auto Flag : Changes)
    {
        CopyReadCalls = 0;
        ChangeOnAcquire = Flag;
        IoStatus.Status = STATUS_FILE_CORRUPT_ERROR;
        IoStatus.Information = 9;
        Check(!NtfsFastIoRead(&Object, &Offset, 1, TRUE, 0, &Byte, &IoStatus, &Device),
              "fast read accepted a state changed during stream acquisition");
        Check(!ChangeOnAcquire && *Flag, "fast read did not reach the transition");
        Check(!CopyReadCalls && IoStatus.Status == STATUS_FILE_CORRUPT_ERROR && IoStatus.Information == 9,
              "declined fast read touched the cache or completion status");
        Check(!Stream.MainResource.Acquisitions, "declined fast read did not release the stream");
        *Flag = FALSE;
        ChangeOnAcquire = nullptr;
    }

    CopyReadCalls = 0;
    IoStatus = {};
    DurableStatus = STATUS_FILE_CORRUPT_ERROR;
    Check(NtfsFastIoRead(&Object, &Offset, 1, TRUE, 0, &Byte, &IoStatus, &Device),
          "poisoned fast cached read does not report completion");
    Check(CopyReadCalls == 0,
          "poisoned fast cached read consumes the warm cache");
    Check(IoStatus.Status == STATUS_FILE_CORRUPT_ERROR && IoStatus.Information == 0,
          "poisoned fast cached read reports the wrong status");
    Check(Stream.MainResource.Acquisitions == 0,
          "poisoned fast cached read leaks its stream resource");
    DurableStatus = STATUS_SUCCESS;

    CopyReadCalls = 0;
    RefuseShared = true;
    Check(!NtfsFastIoRead(&Object, &Offset, 1, FALSE, 0, &Byte, &IoStatus, &Device) && !CopyReadCalls,
          "fast read that may not wait did not give up on a held stream");
    Check(!NtfsAcqReadAhead(&File, FALSE), "read ahead that may not wait took a held stream");
    TopLevelIrp = nullptr;
    Check(!NtfsAcqLazyWrite(&File, FALSE) && !TopLevelIrp,
          "refused lazy write marked the thread as the cache manager's");
    Check(!FileSystemDepth && !Stream.MainResource.Acquisitions, "a refused stream was left entered");
    RefuseShared = false;

    Check(NtfsAcqReadAhead(&File, TRUE) && Stream.MainResource.Acquisitions == 1 && FileSystemDepth == 1 && !TopLevelIrp,
          "read ahead does not hold the stream");
    NtfsRelReadAhead(&File);
    Check(!FileSystemDepth && !Stream.MainResource.Acquisitions, "read ahead did not release the stream");

    Check(NtfsAcqLazyWrite(&File, TRUE) && Stream.MainResource.Acquisitions == 1 && FileSystemDepth == 1 &&
          TopLevelIrp == (PIRP)FSRTL_CACHE_TOP_LEVEL_IRP,
          "lazy write does not hold the stream for the cache manager");
    NtfsRelLazyWrite(&File);
    Check(!FileSystemDepth && !Stream.MainResource.Acquisitions && !TopLevelIrp, "lazy write did not release the stream");
    Check(!ExclusiveAcquisitions, "the cache manager was given the stream exclusively");

    FastIoDispatch.AcquireFileForNtCreateSection(&Object);
    Check(ExclusiveAcquisitions == 1 && Stream.MainResource.Acquisitions == 1 && FileSystemDepth == 1,
          "a new section does not hold the stream exclusively");
    FastIoDispatch.ReleaseFileForNtCreateSection(&Object);
    Check(!Stream.MainResource.Acquisitions && !FileSystemDepth, "a new section did not release the stream");

    FILE_OBJECT Closed = {};
    FastIoDispatch.AcquireFileForNtCreateSection(&Closed);
    FastIoDispatch.ReleaseFileForNtCreateSection(&Closed);
    Check(ExclusiveAcquisitions == 1 && !FileSystemDepth, "a file object without a context took a lock");

    Check(FastIoDispatch.SizeOfFastIoDispatch == sizeof(FastIoDispatch) && FastIoDispatch.FastIoRead == NtfsFastIoRead,
          "the table does not offer the fast read");
    Check(!FastIoDispatch.FastIoCheckIfPossible && !FastIoDispatch.FastIoWrite && !FastIoDispatch.FastIoQueryBasicInfo &&
          !FastIoDispatch.FastIoQueryStandardInfo && !FastIoDispatch.FastIoQueryNetworkOpenInfo &&
          !FastIoDispatch.FastIoDetachDevice,
          "the table offers a request that is only served by an IRP");
    Check(FastIoDispatch.FastIoQueryOpen(nullptr, nullptr, &Device) && QueryOpenCalls == 1,
          "the table does not offer the query by name");
    return Failures ? 1 : 0;
}
