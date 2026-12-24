/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NTFS change journal interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _NTFS_USN_JOURNAL NTFS_USN_JOURNAL, *PNTFS_USN_JOURNAL;

/* Name and parent a record is written under, when they are not the handle's own link */
typedef struct _NTFS_USN_LINK
{
    ULONGLONG ParentReference;
    PCUNICODE_STRING Name;
    ULONG FileAttributes;
} NTFS_USN_LINK, *PNTFS_USN_LINK;

VOID
NtfsUsnInitializeVolume(_Out_ PVolumeContextBlock VolCB);

VOID
NtfsUsnMountVolume(_Inout_ PVolumeContextBlock VolCB);

VOID
NtfsUsnDismountVolume(_Inout_ PVolumeContextBlock VolCB);

NTSTATUS
NtfsUsnFileSystemControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                         _Inout_ PIRP Irp);

FORCEINLINE
BOOLEAN
NtfsUsnActive(_In_ PVolumeContextBlock VolCB)
{
    return ReadPointerAcquire((PVOID volatile *)&VolCB->UsnJournal) != NULL;
}

VOID
NtfsUsnPostChange(_In_ PVolumeContextBlock VolCB,
                  _In_ PFileContextBlock FileCB,
                  _In_ ULONG Reason,
                  _In_opt_ PNTFS_USN_LINK Link);

PVOID
NtfsUsnCaptureClose(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB);

VOID
NtfsUsnFinishClose(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _In_opt_ PVOID Captured);

VOID
NtfsUsnCompleteVolumeReads(_In_ PVolumeContextBlock VolCB,
                           _In_ PFILE_OBJECT FileObject,
                           _In_ NTSTATUS Status);

VOID
NtfsUsnCleanupVolumeOpen(_In_ PVolumeContextBlock VolCB,
                         _In_ PFILE_OBJECT FileObject);

VOID
NtfsUsnNoteDelete(_In_ PVolumeContextBlock VolCB,
                  _In_ ULONGLONG FileReference,
                  _In_ ULONG SourceInfo,
                  _In_ BOOLEAN LastLink);

VOID
NtfsUsnCloseDeletedFile(_In_ PVolumeContextBlock VolCB,
                        _In_ ULONGLONG FileReference,
                        _In_ ULONGLONG ParentReference,
                        _In_ PCUNICODE_STRING Name,
                        _In_ ULONG FileAttributes,
                        _In_ BOOLEAN LastLink);

ULONG
NtfsUsnWriteReason(_In_ PFileContextBlock FileCB,
                   _In_ LONGLONG Offset,
                   _In_ ULONG Length,
                   _In_ LONGLONG OldSize);

ULONG
NtfsUsnSizeReason(_In_ PFileContextBlock FileCB,
                  _In_ LONGLONG NewSize,
                  _In_ LONGLONG OldSize);
