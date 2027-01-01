/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Give a new file the short name and creation time of the one it takes the place of
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

VOID
NtfsCaptureTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name,
    _Out_ PNTFS_TUNNEL_NAME Tunnel)
{
    PStreamContextBlock ParentStream;
    NtfsFileBasicInformation Basic;
    UNICODE_STRING ShortName;

    Tunnel->Valid = FALSE;
    if (NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY)
        return;
    if (!NT_SUCCESS(NtfsReferenceNameParent(VolCB, Name, &ParentStream, &Tunnel->LongName)))
        return;
    Tunnel->ParentReference = ParentStream->FileReference;
    NtfsDereferenceStreamContext(VolCB, ParentStream);
    if (!NT_SUCCESS(NtfsFileRecordGetBasicInformation(File, &Basic)) ||
        !NT_SUCCESS(NtfsMasterFileTableGetLinkShortName(NtfsVolumeGetMft(VolCB->DiskVolume), File,
                                                        Tunnel->ParentReference, &Tunnel->LongName, &ShortName)) ||
        ShortName.Length > sizeof(Tunnel->ShortBuffer) - sizeof(WCHAR))
    {
        return;
    }
    RtlCopyMemory(Tunnel->ShortBuffer, ShortName.Buffer, ShortName.Length);
    Tunnel->ShortName.Buffer = Tunnel->ShortBuffer;
    Tunnel->ShortName.Length = Tunnel->ShortName.MaximumLength = ShortName.Length;
    Tunnel->CreationTime = Basic.CreationTime;
    Tunnel->Valid = TRUE;
}

VOID
NtfsAddTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNTFS_TUNNEL_NAME Tunnel)
{
    if (!Tunnel->Valid)
        return;
    FsRtlAddToTunnelCache(&VolCB->Tunnel, Tunnel->ParentReference, &Tunnel->ShortName, &Tunnel->LongName, FALSE,
                          sizeof(Tunnel->CreationTime), &Tunnel->CreationTime);
}

BOOLEAN
NtfsFindTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING LeafName,
    _In_ BOOLEAN IsDirectory,
    _Out_ PNTFS_TUNNEL_NAME Tunnel)
{
    WCHAR LongBuffer[NTFS_MAX_FILE_NAME_LENGTH];
    UNICODE_STRING LongName;
    ULONG DataLength = sizeof(Tunnel->CreationTime);

    Tunnel->ParentReference = ParentReference;
    Tunnel->ShortName.Buffer = Tunnel->ShortBuffer;
    Tunnel->ShortName.Length = 0;
    Tunnel->ShortName.MaximumLength = sizeof(Tunnel->ShortBuffer);
    Tunnel->Valid = FALSE;
    if (IsDirectory)
        return FALSE;
    LongName.Buffer = LongBuffer;
    LongName.Length = 0;
    LongName.MaximumLength = sizeof(LongBuffer);
    Tunnel->Valid = FsRtlFindInTunnelCache(&VolCB->Tunnel, ParentReference, LeafName, &Tunnel->ShortName, &LongName,
                                           &DataLength, &Tunnel->CreationTime) &&
                    DataLength == sizeof(Tunnel->CreationTime);
    if (LongName.Buffer && LongName.Buffer != LongBuffer)
        ExFreePool(LongName.Buffer);
    return Tunnel->Valid;
}

VOID
NtfsApplyTunnelTime(
    _In_ PNtfsFileRecord File,
    _In_ PNTFS_TUNNEL_NAME Tunnel)
{
    NtfsFileBasicInformation Basic;

    if (!Tunnel->Valid)
        return;
    RtlZeroMemory(&Basic, sizeof(Basic));
    Basic.Fields = NTFS_BASIC_INFO_CREATION_TIME;
    Basic.CreationTime = Tunnel->CreationTime;
    (void)NtfsFileRecordSetBasicInformation(File, &Basic);
}
