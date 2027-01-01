/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the routines behind file and directory information share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

FORCEINLINE
BOOLEAN
NtfsHandleIsNamedStream(_In_ PFileContextBlock FileCB)
{
    return FileCB->RequestedType == TypeData && FileCB->RequestedStream && FileCB->RequestedStream[0];
}

FORCEINLINE
BOOLEAN
NtfsHandleIsDirectory(_In_ PFileContextBlock FileCB)
{
    return (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY) && !NtfsHandleIsNamedStream(FileCB);
}

/* setinfo.c: one change of a file, made with the main, the paging and the metadata resource held exclusive */
typedef struct _NTFS_CHANGE
{
    PVolumeContextBlock VolCB;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    PVOID Buffer;
    ULONG Length;
    ULONG JournalReason;
    BOOLEAN PagingMapStale;
} NTFS_CHANGE, *PNTFS_CHANGE;

typedef NTSTATUS NTFS_CHANGE_ROUTINE(_Inout_ PNTFS_CHANGE Change);

/* queryinfo.c */
NTSTATUS
NtfsReadReparseTag(_In_ PNtfsFileRecord Record, _In_ ULONG FileAttributes, _Out_ PULONG ReparseTag);

/* disposition.c */
NTFS_CHANGE_ROUTINE NtfsSetDisposition;

/* fileinfo.c */
NTFS_CHANGE_ROUTINE NtfsSetName;

NTSTATUS
NtfsCaptureNotifyName(_In_ PVolumeContextBlock VolCB, _In_ PFileContextBlock FileCB);
