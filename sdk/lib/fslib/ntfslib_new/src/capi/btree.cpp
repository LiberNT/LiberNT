/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for BTree class and related classes
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

PNtfsDirectory
NtfsDirectoryCreate(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PNtfsDirectory>(new(NonPagedPool) Directory(reinterpret_cast<PVolume>(DiskVolume)));
}

void
NtfsDirectoryDestroy(
    _In_opt_ PNtfsDirectory Dir)
{
    delete reinterpret_cast<PDirectory>(Dir);
}

NTSTATUS
NtfsDirectoryGetFileBothDirInfo(
    _In_    PNtfsDirectory Dir,
    _In_    BOOLEAN ReturnSingleEntry,
    _In_    BOOLEAN RestartScan,
    _In_    PUNICODE_STRING FileNameFilter,
    _In_    FILE_INFORMATION_CLASS InformationClass,
    _Inout_ PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    return reinterpret_cast<PDirectory>(Dir)->GetFileBothDirInfo(ReturnSingleEntry,
                                                                 RestartScan,
                                                                 FileNameFilter,
                                                                 InformationClass,
                                                                 Buffer,
                                                                 BufferLength);
}

NTSTATUS
NtfsDirectoryLoadDirectory(
    _In_ PNtfsDirectory Dir,
    _In_ PNtfsFileRecord File)
{
    NTFS_FILE_RECORD_OPERATION(File);
    return reinterpret_cast<PDirectory>(Dir)->LoadDirectory(reinterpret_cast<PFileRecord>(File));
}

NTSTATUS
NtfsDirectoryLoadForEnumeration(
    _In_ PNtfsDirectory Dir,
    _In_ PNtfsFileRecord File)
{
    if (!Dir || !File)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(File);

    return reinterpret_cast<PDirectory>(Dir)->LoadDirectoryForEnumeration(
        reinterpret_cast<PFileRecord>(File));
}

NTSTATUS
NtfsDirectoryVisitNames(PNtfsVolume Volume, PNtfsFileRecord File, PNtfsDirectoryNameCallback Callback, void* Context)
{
    if (!Volume || !File || !Callback)
        return STATUS_INVALID_PARAMETER;
    NTFS_FILE_RECORD_OPERATION(File);
    Directory View(reinterpret_cast<PVolume>(Volume));
    return View.VisitNames(reinterpret_cast<PFileRecord>(File), Callback, Context);
}

NTSTATUS
NtfsDirectoryReadNext(
    _In_ PNtfsDirectory Dir,
    _In_ BOOLEAN RestartScan,
    _Out_ PNtfsDirectoryEntry Entry)
{
    if (!Dir || !Entry)
        return STATUS_INVALID_PARAMETER;

    return reinterpret_cast<PDirectory>(Dir)->GetNextEntry(RestartScan, Entry);
}

#ifdef __cplusplus
}
#endif
