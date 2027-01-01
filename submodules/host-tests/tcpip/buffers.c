/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet allocation rollback and copying across MDLs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/packet.c"
#include "ndis-packets.h"

PVOID NTAPI
MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE Mode, MEMORY_CACHING_TYPE Type, PVOID Address, ULONG BugCheck, ULONG Priority)
{
    HOST_CHECK(Mode == KernelMode && !BugCheck);
    return NULL;
}

static BOOLEAN Balanced(VOID) { return HostPoolAllocations == HostPoolFrees; }

static PMDL Describe(PMDL Mdl, PMDL Next, PVOID Data, ULONG Length)
{
    MmInitializeMdl(Mdl, Data, Length);
    Mdl->Next = Next;
    MmBuildMdlForNonPagedPool(Mdl);
    return Mdl;
}

static VOID CheckAllocation(UINT Length)
{
    PNDIS_PACKET Frame;
    CHAR Bytes[4096] = {1, 2, 3};
    PCHAR Data;
    LONG Fail;
    UINT Size;

    for (Fail = 0; Fail < 3; ++Fail)
    {
        HostPoolFailAfter = Fail;
        HOST_CHECK(AllocatePacketWithBuffer(&Frame, Bytes, Length) == NDIS_STATUS_RESOURCES);
        HOST_CHECK(Balanced() && !Frame && HostPoolFailAfter == -1);
    }
    HOST_CHECK(AllocatePacketWithBuffer(&Frame, Bytes, Length) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Frame && !PC(Frame)->DLComplete && !PC(Frame)->Context && !PC(Frame)->PacketType);
    GetDataPtr(Frame, 0, &Data, &Size);
    HOST_CHECK(Size == Length && Data != Bytes && !memcmp(Data, Bytes, Length));
    GetDataPtr(Frame, Length, &Data, &Size);
    HOST_CHECK(!Data && !Size);
    FreeNdisPacket(Frame);
    HOST_CHECK(Balanced());
}

int main(void)
{
    CHAR Output[8] = ".......", First[] = "ab", Last[] = "cde";
    MDL Start, Empty, End, Target, Tail;
    NDIS_PACKET Source = {0};
    PCHAR Data;

    Describe(&End, NULL, Last, 3);
    Describe(&Empty, &End, Last, 0);
    Describe(&Start, &Empty, First, 2);
    Describe(&Tail, NULL, Output + 3, 4);
    Describe(&Target, &Tail, Output, 3);
    Source.Private.Head = &Start;

    HOST_CHECK(MapTransferBuffer(NULL, 0, &Data) == STATUS_SUCCESS && !Data);
    HOST_CHECK(MapTransferBuffer(NULL, 1, &Data) == STATUS_INVALID_BUFFER_SIZE && !Data);
    HOST_CHECK(MapTransferBuffer(&Start, 3, &Data) == STATUS_INVALID_BUFFER_SIZE && !Data);
    HOST_CHECK(MapTransferBuffer(&Start, 2, &Data) == STATUS_SUCCESS && Data == First);
    PacketDataInitialize();
    CheckAllocation(32);
    CheckAllocation(4096);
    HOST_CHECK(CopyPacketToBufferChain(&Target, 1, &Source, 1, MAXULONG) == 4 && !strcmp(Output, ".bcde.."));
    HOST_CHECK(CopyBufferToBufferChain(&Target, 2, "0123456", 7) == 5 && !strcmp(Output, ".b01234"));
    HOST_CHECK(CopyPacketToBuffer(Output, &Source, MAXULONG, 7) == 0 && !strcmp(Output, ".b01234"));

    /* A buffer that cannot be mapped ends the copy */
    End.MdlFlags = 0;
    HOST_CHECK(MapTransferBuffer(&End, 2, &Data) == STATUS_INSUFFICIENT_RESOURCES && !Data);
    HOST_CHECK(CopyPacketToBuffer(Output, &Source, 0, 7) == 2 && !strcmp(Output, "ab01234"));
    PacketDataShutdown();
    HOST_CHECK(Balanced());
    return HOST_CHECK_DONE();
}
