/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check when an overwrite may retire an open data stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "createdisk.h"

typedef enum
{
    Success,
    RejectDelete,
    AlreadyPending,
    RejectSecondDelete,
    RejectSize,
    RejectAttributes,
    CloseDuringOverwrite
} OVERWRITE_CASE;

/* The first stream has an open handle, the others have only what the driver still keeps of closed ones */
static PStreamContextBlock Named[STREAMS];

static VOID MarkPending(VOID)
{
    Named[0]->DeletePending = TRUE;
}

static VOID CloseHandle(VOID)
{
    HOST_CHECK(InterlockedDecrement(&Named[0]->UncleanCount) == 0 && !Named[0]->DeletePending);
}

static VOID CheckNotPending(VOID)
{
    HOST_CHECK(!Named[0]->DeletePending);
}

static VOID Overwrite(OVERWRITE_CASE Case)
{
    BOOLEAN Completed = Case == Success || Case == CloseDuringOverwrite;
    BOOLEAN Rejected = Case == RejectDelete || Case == AlreadyPending;
    BOOLEAN HasClosedStreams = Completed || Rejected || Case == RejectSecondDelete;
    NTSTATUS Expected = Completed ? STATUS_SUCCESS : Rejected ? STATUS_NOT_IMPLEMENTED : STATUS_IO_DEVICE_ERROR;
    PStreamContextBlock Main;
    LONG Allocated;
    FILE_OBJECT File;
    ULONG i;

    Records = 0;
    Mount();
    Disk.Attributes = FILE_ATTRIBUTE_ARCHIVE;
    Disk.Size = 1;
    Main = OpenStream(NULL);
    for (i = 0; i < STREAMS; ++i)
    {
        Disk.Streams[i] = HasClosedStreams || !i;
        Named[i] = OpenStream(StreamNames[i]);
        Named[i]->UncleanCount = !i;
    }
    Failure.Call = Rejected || Case == RejectSecondDelete ? DeleteCall :
                   Case == RejectSize ? SizeCall : Case == RejectAttributes ? AttributeCall : NoCall;
    Failure.Number = Case == RejectSecondDelete ? 2 : 1;
    Failure.Status = Expected;
    AtOplock = Case == AlreadyPending ? MarkPending : NULL;
    AtSize = Case == CloseDuringOverwrite ? CloseHandle : CheckNotPending;
    Allocated = HostPoolAllocations - HostPoolFrees;

    HOST_CHECK_MSG(Open(FILE_OVERWRITE_IF, 0, &File) == Expected, "case %d", Case);
    HOST_CHECK(Calls[DeleteCall] == (Rejected ? 1 : HasClosedStreams ? 2 : 0));
    HOST_CHECK(Calls[SizeCall] == (!Rejected && Case != RejectSecondDelete));
    HOST_CHECK(Calls[AttributeCall] == (Completed || Case == RejectAttributes));
    HOST_CHECK(Disk.Streams[0] && !Named[0]->Deleted && Named[0]->RequestedType == TypeData);
    HOST_CHECK(Named[0]->DeletePending == (Completed || Case == AlreadyPending));
    HOST_CHECK(Named[0]->UncleanCount == (Case != CloseDuringOverwrite));
    for (i = 1; HasClosedStreams && i < STREAMS; ++i)
    {
        HOST_CHECK(Disk.Streams[i] == !(Completed || (Case == RejectSecondDelete && i == 1)));
        HOST_CHECK(Named[i]->Deleted == !Disk.Streams[i] && !Named[i]->DeletePending);
        HOST_CHECK(Named[i]->RequestedType == (Disk.Streams[i] ? TypeData : TypeAttributeEndMarker));
    }
    HOST_CHECK(UsnReason == (Completed ? USN_REASON_DATA_TRUNCATION | USN_REASON_STREAM_CHANGE : 0));
    HOST_CHECK(Disk.Size == !Calls[AttributeCall]);
    HOST_CHECK(Main->CommonFCBHeader.FileSize.QuadPart == Disk.Size);
    HOST_CHECK(Main->CommonFCBHeader.ValidDataLength.QuadPart == Disk.Size);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Main->MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Main->PagingIoResource));
    HOST_CHECK(Main->ReferenceCount == 1 + Completed);
    /* A failed open leaves only the cached record */
    if (!Completed)
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocated + 1, "case %d keeps %d", Case,
                       (int)(HostPoolAllocations - HostPoolFrees - Allocated));
}

int main(void)
{
    Overwrite(Success);
    Overwrite(RejectDelete);
    Overwrite(AlreadyPending);
    Overwrite(RejectSecondDelete);
    Overwrite(RejectSize);
    Overwrite(RejectAttributes);
    Overwrite(CloseDuringOverwrite);
    return HOST_CHECK_DONE();
}
