/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state of one file system control and the routines that carry it out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* winioctl.h has them, ntifs.h has not */
#ifndef FSCTL_GET_EXTERNAL_BACKING
#define FSCTL_GET_EXTERNAL_BACKING CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 196, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define FSCTL_DELETE_EXTERNAL_BACKING CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 197, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#endif

typedef struct _NTFS_CONTROL
{
    PDEVICE_OBJECT VolumeDevice;
    PVolumeContextBlock VolCB;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PIRP Irp;
    PVOID Input;            /* the same buffer as Output, unless the control is METHOD_NEITHER */
    PVOID Output;
    ULONG InputLength;
    ULONG OutputLength;
    ULONG_PTR Information;
    ULONG JournalReason;
} NTFS_CONTROL, *PNTFS_CONTROL;

typedef enum _NTFS_CONTROL_LOCK
{
    NtfsControlQueries,         /* the main resource shared */
    NtfsControlChangesRecord,   /* the main resource exclusive */
    NtfsControlChangesData      /* the main and the paging resource exclusive */
} NTFS_CONTROL_LOCK;

typedef enum _NTFS_CONTROL_CACHE
{
    NtfsKeepCache,
    NtfsFlushCache,
    NtfsPurgeCache
} NTFS_CONTROL_CACHE;

typedef NTSTATUS NTFS_CONTROL_ROUTINE(_Inout_ PNTFS_CONTROL Control);

FORCEINLINE
BOOLEAN
NtfsControlHasFile(_In_ PNTFS_CONTROL Control)
{
    return Control->FileCB->FileRec && !Control->FileCB->IsVolumeOpen;
}

FORCEINLINE
BOOLEAN
NtfsControlHasDirectory(_In_ PNTFS_CONTROL Control)
{
    return !!(NtfsFileRecordGetHeader(Control->FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
}

FORCEINLINE
NTSTATUS
NtfsRequireVolume(_In_ PNTFS_CONTROL Control, _In_ NTSTATUS Refusal)
{
    if (NtfsVolumeDismountStarted(Control->VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    return Control->FileCB->IsVolumeOpen ? STATUS_SUCCESS : Refusal;
}

/* fsctrl.c: a begin that fails holds nothing and has no end */
NTSTATUS
NtfsBeginControl(_In_ PNTFS_CONTROL Control, _In_ NTFS_CONTROL_LOCK Lock);

VOID
NtfsEndControl(_In_ PNTFS_CONTROL Control, _In_ NTFS_CONTROL_LOCK Lock);

NTSTATUS
NtfsBeginDataChange(_In_ PNTFS_CONTROL Control, _In_ NTFS_CONTROL_CACHE Cache);

VOID
NtfsEndDataChange(_In_ PNTFS_CONTROL Control, _In_ BOOLEAN Changed);

NTSTATUS
NtfsCommitCachedData(_In_ PNTFS_CONTROL Control, _In_ BOOLEAN Purge);

NTSTATUS
NtfsCaptureControlInput(_In_ PNTFS_CONTROL Control, _Out_writes_bytes_(Length) PVOID Input, _In_ ULONG Length,
                        _In_ ULONG Alignment);

NTSTATUS
NtfsReturnControlOutput(_Inout_ PNTFS_CONTROL Control, _In_reads_bytes_(HeaderLength) const VOID *Header,
                        _In_ ULONG HeaderLength, _In_reads_bytes_(DataLength) const VOID *Data, _In_ ULONG DataLength);

/* reparse.c */
NTFS_CONTROL_ROUTINE NtfsGetReparsePoint;
NTFS_CONTROL_ROUTINE NtfsSetReparsePoint;
NTFS_CONTROL_ROUTINE NtfsDeleteReparsePoint;
NTFS_CONTROL_ROUTINE NtfsGetExternalBacking;
NTFS_CONTROL_ROUTINE NtfsDeleteExternalBacking;

/* objectid.c */
NTFS_CONTROL_ROUTINE NtfsGetObjectId;
NTFS_CONTROL_ROUTINE NtfsCreateOrGetObjectId;
NTFS_CONTROL_ROUTINE NtfsSetObjectId;
NTFS_CONTROL_ROUTINE NtfsSetObjectIdExtended;
NTFS_CONTROL_ROUTINE NtfsDeleteObjectId;

/* allocation.c */
NTFS_CONTROL_ROUTINE NtfsSetSparse;
NTFS_CONTROL_ROUTINE NtfsSetZeroData;
NTFS_CONTROL_ROUTINE NtfsGetCompression;
NTFS_CONTROL_ROUTINE NtfsSetCompression;
NTFS_CONTROL_ROUTINE NtfsQueryAllocatedRanges;
NTFS_CONTROL_ROUTINE NtfsGetRetrievalPointers;
NTFS_CONTROL_ROUTINE NtfsMoveFile;

/* volumedata.c */
NTFS_CONTROL_ROUTINE NtfsGetVolumeBitmap;
NTFS_CONTROL_ROUTINE NtfsGetVolumeData;
NTFS_CONTROL_ROUTINE NtfsGetFileRecord;
NTFS_CONTROL_ROUTINE NtfsIsVolumeDirty;
NTFS_CONTROL_ROUTINE NtfsMarkVolumeDirty;

/* resize.c */
NTFS_CONTROL_ROUTINE NtfsExtendVolume;
NTFS_CONTROL_ROUTINE NtfsShrinkVolume;
