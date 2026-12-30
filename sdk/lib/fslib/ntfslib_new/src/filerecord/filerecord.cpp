/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

FileRecord::FileRecord(_In_ PVolume DiskVolume,
                       _In_ ULONG FileRecordSize)
{
    // Save Volume pointer.
    this->DiskVolume = DiskVolume;
    RecordBufferSize = FileRecordSize;

    // Initialize data buffer and header pointer.
    Data = NULL;
    if (DiskVolume && FileRecordSize >= sizeof(PUCHAR))
    {
        NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
        if (DiskVolume->RecordPoolHead &&
            DiskVolume->RecordPoolBufferSize == FileRecordSize)
        {
            Data = DiskVolume->RecordPoolHead;
            DiskVolume->RecordPoolHead = *(PUCHAR*)Data;
            DiskVolume->RecordPoolCount--;
        }
        NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
    }
    if (!Data)
        Data = new(PagedPool, TAG_FILE_RECORD) UCHAR[FileRecordSize];
    Header = (PFileRecordHeader)Data;
}

FileRecord::FileRecord(_In_ PVolume DiskVolume) : FileRecord(DiskVolume, DiskVolume->MFT->FileRecordSize) { }

NTSTATUS
FileRecord::RefreshFrom(_In_ const FileRecord& Record)
{
    if (!Data || !Record.Data || DiskVolume != Record.DiskVolume ||
        RecordBufferSize != Record.RecordBufferSize ||
        RecordNumber != Record.RecordNumber ||
        Header->SequenceNumber != Record.Header->SequenceNumber ||
        BaseRecordOwner || Record.BaseRecordOwner)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (this == &Record)
        return STATUS_SUCCESS;

    ClearDataRunCache();
    ClearExtentCache();
    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;
    ForgetAttributeListRuns();
    InvalidateWofCompression();
    RtlCopyMemory(Data, Record.Data, RecordBufferSize);
    Header = reinterpret_cast<PFileRecordHeader>(Data);
    DurableStateUnknown |= Record.DurableStateUnknown;
    return STATUS_SUCCESS;
}

FileRecord::~FileRecord()
{
    ASSERT(PendingFileNameFields == 0);
    ClearDataRunCache();
    ClearExtentCache();
    if (AttributeListData)
        delete[] AttributeListData;
    ForgetAttributeListRuns();
    if (Data)
    {
        BOOLEAN Pooled = FALSE;

        if (DiskVolume && RecordBufferSize >= sizeof(PUCHAR))
        {
            NtfsAcquireMutex(&DiskVolume->RecordPoolMutex);
            if (DiskVolume->RecordPoolCount < 512 &&
                (DiskVolume->RecordPoolCount == 0 ||
                 DiskVolume->RecordPoolBufferSize == RecordBufferSize))
            {
                *(PUCHAR*)Data = DiskVolume->RecordPoolHead;
                DiskVolume->RecordPoolHead = Data;
                DiskVolume->RecordPoolBufferSize = RecordBufferSize;
                DiskVolume->RecordPoolCount++;
                Pooled = TRUE;
            }
            NtfsReleaseMutex(&DiskVolume->RecordPoolMutex);
        }
        if (!Pooled)
            delete[] Data;
    }
}
