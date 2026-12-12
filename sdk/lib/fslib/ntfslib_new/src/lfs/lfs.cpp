/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Log File Service (LFS) Implementation
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#define INITIAL_SYSTEM_PAGE_SIZE 4096
#define LOGFILE_PROBE_FIRST 0x200
#define LOGFILE_PROBE_LIMIT 0x10000

static BOOLEAN
IsPowerOfTwo(_In_ ULONG Value)
{
    return Value != 0 && (Value & (Value - 1)) == 0;
}

static BOOLEAN
IsValidRestartPage(_In_ PLfsRestartPage Page,
                   _In_ ULONG PageSize)
{
    if (RtlCompareMemory(Page->Signature, "RSTR", 4) != 4 ||
        Page->SystemPageSize != PageSize ||
        Page->RestartOffset > PageSize ||
        sizeof(LfsRestartArea) > PageSize - Page->RestartOffset)
    {
        return FALSE;
    }

    return TRUE;
}

static UINT64
GetRestartPageLsn(_In_ PLfsRestartPage Page)
{
    return reinterpret_cast<PLfsRestartArea>(
        reinterpret_cast<PUCHAR>(Page) + Page->RestartOffset)->CurrentLsn;
}

/* A page of the log can start at the offsets probed; an empty log has an empty record header at every one of them */
static NTSTATUS
IsLogFileEmpty(_In_ PFileRecord LogFile,
               _In_ PAttribute FileDataAttribute,
               _In_ ULONG LogFileSize,
               _Out_ PBOOLEAN Empty)
{
    ULONG Limit = min(LogFileSize, (ULONG)LOGFILE_PROBE_LIMIT);
    ULONG Offset;
    ULONG Magic;
    ULONG Remaining;
    NTSTATUS Status;

    *Empty = TRUE;
    for (Offset = 0; Offset < Limit; Offset = Offset ? Offset * 2 : LOGFILE_PROBE_FIRST)
    {
        Remaining = sizeof(Magic);
        Status = LogFile->CopyData(FileDataAttribute,
                                   reinterpret_cast<PUCHAR>(&Magic),
                                   &Remaining,
                                   Offset);
        if (!NT_SUCCESS(Status) || Remaining != 0)
            return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;

        if (Magic != 0xffffffff)
        {
            *Empty = FALSE;
            break;
        }
    }

    return STATUS_SUCCESS;
}

LogFileService::LogFileService(_In_ PVolume TargetVolume)
{
    // Store volume pointer
    DiskVolume = TargetVolume;
    LogFile = NULL;
    LogFileData = NULL;
    RestartPage1 = NULL;
    RestartPage2 = NULL;
    ClientMajorVersion = 0;
    ClientMinorVersion = 0;
}

LogFileService::~LogFileService()
{
    delete[] LogFileData;
}

NTSTATUS
LogFileService::InitializeLFS()
{
    NTSTATUS Status;
    PAttribute FileDataAttr;
    ULONGLONG AttributeSize;
    ULONG BytesRemaining, LogFileDataSize, LogFileSize, SystemPageSize;
    BOOLEAN LogFileEmpty, RestartPage1Valid, RestartPage2Valid;
    PLfsRestartPage SelectedPage;

    // Find the Log File.
    Status = DiskVolume->MFT->GetFileRecord(_LogFile, &LogFile);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Failed to find $LogFile!\n");
        return Status;
    }

    // Initialize the logfile data buffer
    FileDataAttr = LogFile->GetAttribute(TypeData, NULL);
    if (!FileDataAttr)
    {
        DPRINT1("Failed to find $DATA attribute!\n");
        delete LogFile;
        return STATUS_NOT_FOUND;
    }

    AttributeSize = GetAttributeDataSize(FileDataAttr);
    if (AttributeSize > MAXULONG)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Done;
    }
    LogFileSize = (ULONG)AttributeSize;
    LogFileDataSize = min(LogFileSize, 2 * INITIAL_SYSTEM_PAGE_SIZE);
    if (LogFileDataSize < sizeof(LfsRestartPage))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    LogFileData = new(PagedPool) UCHAR[LogFileDataSize];
    if (!LogFileData)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    // Read enough to discover the volume's system-page size.
    BytesRemaining = LogFileDataSize;
    Status = LogFile->CopyData(FileDataAttr,
                               LogFileData,
                               &BytesRemaining);
    if (!NT_SUCCESS(Status) || BytesRemaining != 0)
        goto Done;

    /*
     * An all-0xff $LogFile is the canonical empty journal used by mkntfs
     * and ntfs-3g. It has no restart-page version to decode and requires no
     * replay.
     */
    if (LogFileData[0] == 0xff)
    {
        Status = IsLogFileEmpty(LogFile,
                                FileDataAttr,
                                LogFileSize,
                                &LogFileEmpty);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (!LogFileEmpty)
        {
            LogFileEmpty = TRUE;
            for (ULONG Index = 0; Index < LogFileDataSize; Index++)
            {
                if (LogFileData[Index] != 0xff)
                {
                    LogFileEmpty = FALSE;
                    break;
                }
            }
            if (LogFileEmpty)
            {
                Status = PerformFileSystemRecovery();
                if (!NT_SUCCESS(Status))
                    goto Done;
            }
        }
        if (LogFileEmpty)
        {
            ClientMajorVersion = 0;
            ClientMinorVersion = 0;
            RestartPage1 = NULL;
            RestartPage2 = NULL;
            Status = STATUS_SUCCESS;
            goto Done;
        }
    }

    RestartPage1 = reinterpret_cast<PLfsRestartPage>(LogFileData);
    SystemPageSize = RestartPage1->SystemPageSize;
    if (!IsPowerOfTwo(SystemPageSize) ||
        SystemPageSize < DiskVolume->BytesPerSector ||
        SystemPageSize > 65536 ||
        LogFileSize < 2 * SystemPageSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (LogFileDataSize != 2 * SystemPageSize)
    {
        delete[] LogFileData;
        LogFileDataSize = 2 * SystemPageSize;
        LogFileData = new(PagedPool) UCHAR[LogFileDataSize];
        if (!LogFileData)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }

        BytesRemaining = LogFileDataSize;
        Status = LogFile->CopyData(FileDataAttr,
                                   LogFileData,
                                   &BytesRemaining);
        if (!NT_SUCCESS(Status) || BytesRemaining != 0)
            goto Done;
    }

    // Set the restart page pointers.
    RestartPage1 = (PLfsRestartPage)LogFileData;
    RestartPage2 = (PLfsRestartPage)(LogFileData + SystemPageSize);

    RestartPage1Valid =
        NT_SUCCESS(NtfsApplyFixup(
            reinterpret_cast<PNTFSRecordHeader>(RestartPage1),
            SystemPageSize,
            DiskVolume->BytesPerSector)) &&
        IsValidRestartPage(RestartPage1, SystemPageSize);
    RestartPage2Valid =
        NT_SUCCESS(NtfsApplyFixup(
            reinterpret_cast<PNTFSRecordHeader>(RestartPage2),
            SystemPageSize,
            DiskVolume->BytesPerSector)) &&
        IsValidRestartPage(RestartPage2, SystemPageSize);
    if (!RestartPage1Valid && !RestartPage2Valid)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (!RestartPage1Valid)
        SelectedPage = RestartPage2;
    else if (!RestartPage2Valid)
        SelectedPage = RestartPage1;
    else
        SelectedPage = GetRestartPageLsn(RestartPage2) >
                       GetRestartPageLsn(RestartPage1)
                       ? RestartPage2
                       : RestartPage1;

    ClientMajorVersion = SelectedPage->MajorVersion;
    ClientMinorVersion = SelectedPage->MinorVersion;

    if (ClientMajorVersion == 2 && ClientMinorVersion == 0)
    {
        SelectedRestartPage = SelectedPage;
        Status = PerformFileSystemRecovery();
        SelectedRestartPage = NULL;
        RestartPage1 = NULL;
        RestartPage2 = NULL;
        delete[] LogFileData;
        LogFileData = NULL;
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Log recovery failed (Status %lx)\n", Status);
            Status = STATUS_VOLUME_DIRTY;
            goto Done;
        }
        ClientMajorVersion = 0;
        ClientMinorVersion = 0;
        goto Done;
    }

    if (!IsSupportedClientVersion())
    {
        DPRINT1("Client version not supported! (%ld.%ld)\n", ClientMajorVersion, ClientMinorVersion);
        RestartPage1 = NULL;
        RestartPage2 = NULL;
        delete[] LogFileData;
        LogFileData = NULL; // The destructor frees it too.
        Status = STATUS_LOG_BLOCK_VERSION;
        goto Done;
    }

    /* Only a 2.0 log is replayed: an older one is written to only if it says its volume was closed cleanly */
    {
        PLfsRestartArea Area = reinterpret_cast<PLfsRestartArea>(
            reinterpret_cast<PUCHAR>(SelectedPage) + SelectedPage->RestartOffset);

        if (Area->ClientInUseList != 0xffff && !(Area->Flags & LFS_RESTART_AREA_CLEAN))
        {
            /*
             * A log older than 2.0 is never replayed, so the volume's own
             * dirty flag is what says whether it was closed cleanly. Windows
             * leaves a freshly formatted removable volume with a 1.1 log
             * whose restart area is not marked clean, and mounts it
             * read-write; refusing that made every such volume read-only.
             */
            USHORT VolumeFlags = 0;
            if (!NT_SUCCESS(DiskVolume->QueryVolumeFlags(&VolumeFlags)) ||
                (VolumeFlags & VOL_DIRTY))
            {
                DPRINT1("Log %ld.%ld was not closed cleanly and cannot be replayed\n",
                        ClientMajorVersion, ClientMinorVersion);
                Status = STATUS_VOLUME_DIRTY;
                goto Done;
            }
        }
    }

Done:
    delete LogFile;
    LogFile = NULL;
    return Status;
}

NTSTATUS
LogFileService::ShutdownLFS()
{
    /* Perform any cleanup necessary before shutting down LFS.
     * MS NTFS does at least these things:
     *     - Ensure RestartPage1 and RestartPage2 are identical.
     *     - Convert client version back from 2.0 to 1.1
     */

    DPRINT1("ShutdownLFS() is a STUB!\n");
    return STATUS_SUCCESS;
}
