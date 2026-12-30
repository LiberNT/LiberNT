/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the error log packet NdisWriteEventLogEntry hands to the I/O manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/main.c"
#include <hostrt.h>

static UCHAR Entry[ERROR_LOG_MAXIMUM_SIZE];
static UCHAR EntrySize;
static PVOID EntryObject;
static ULONG Written;
static BOOLEAN FailAllocation;

PVOID NTAPI IoAllocateErrorLogEntry(PVOID IoObject, UCHAR Size)
{
    HOST_CHECK(Size >= sizeof(IO_ERROR_LOG_PACKET));
    HOST_CHECK(Size <= sizeof(Entry));
    if (FailAllocation)
        return NULL;
    EntryObject = IoObject;
    EntrySize = Size;
    memset(Entry, 0xCC, sizeof(Entry));
    return Entry;
}

VOID NTAPI IoWriteErrorLogEntry(PVOID ElEntry)
{
    HOST_CHECK(ElEntry == Entry);
    Written++;
}

int main(void)
{
    static const WCHAR First[] = L"\\Device\\Test";
    static const WCHAR Second[] = L"second";
    PCWSTR Strings[] = { First, Second };
    PIO_ERROR_LOG_PACKET Packet = (PIO_ERROR_LOG_PACKET)Entry;
    UCHAR Data[] = { 1, 2, 3, 4, 5 };
    ULONG LogHandle;
    PUCHAR Text;

    HOST_CHECK(NdisWriteEventLogEntry(&LogHandle, (NDIS_STATUS)0xC000138D, 0x1234, 2, Strings, sizeof(Data), Data) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Written == 1, "the event was not handed to the I/O manager");
    HOST_CHECK(EntryObject == &LogHandle);
    HOST_CHECK((ULONG)Packet->ErrorCode == 0xC000138D);
    HOST_CHECK(Packet->UniqueErrorValue == 0x1234);
    HOST_CHECK(Packet->DumpDataSize == 8);
    HOST_CHECK(Packet->DumpData[0] == 0x04030201);
    HOST_CHECK(Packet->DumpData[1] == 5);
    HOST_CHECK(Packet->NumberOfStrings == 2);
    HOST_CHECK(Packet->StringOffset == 52);
    HOST_CHECK(EntrySize == 52 + sizeof(First) + sizeof(Second));
    Text = Entry + 52;
    HOST_CHECK(memcmp(Text, First, sizeof(First)) == 0);
    HOST_CHECK(memcmp(Text + sizeof(First), Second, sizeof(Second)) == 0);

    FailAllocation = TRUE;
    HOST_CHECK(NdisWriteEventLogEntry(&LogHandle, (NDIS_STATUS)0xC000138D, 0, 0, NULL, 0, NULL) == NDIS_STATUS_RESOURCES);
    HOST_CHECK(Written == 1);
    return HOST_CHECK_DONE();
}
