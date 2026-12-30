/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetAdapterCx classifies a frame whose buffer cannot be mapped without reading it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netadaptercx/inc/netcx_prelude.h"
#include "drivers/network/netadaptercx/netcx/translator/nxpacketlayout.cpp"
#include <hostrt.h>
#include <setjmp.h>

static sigjmp_buf Faulted;

/* No system address is left for the frame */
extern "C" PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType,
                                                    PVOID BaseAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    return nullptr;
}

static BOOLEAN ReadThroughNull(PVOID Address)
{
    siglongjmp(Faulted, 1);
}

static int Classify(PUCHAR Frame)
{
    MDL Mdl = {};
    NET_BUFFER Buffer = {};

    if (Frame)
    {
        Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
        Mdl.MappedSystemVa = Frame;
    }
    NET_BUFFER_CURRENT_MDL(&Buffer) = &Mdl;
    NET_BUFFER_CURRENT_MDL_OFFSET(&Buffer) = 2;
    if (sigsetjmp(Faulted, 1))
        return -1;
    return static_cast<int>(NxGetPacketAddressType(NetPacketLayer2TypeEthernet, Buffer));
}

int main()
{
    static UCHAR Frames[3][8] =
    {
        { 0, 0, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 },
        { 0, 0, 0x01, 0x00, 0x5e, 0x00, 0x00, 0x01 },
        { 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff },
    };

    HostFaultHook = ReadThroughNull;
    HOST_CHECK(Classify(Frames[0]) == static_cast<int>(AddressType::Unicast));
    HOST_CHECK(Classify(Frames[1]) == static_cast<int>(AddressType::Multicast));
    HOST_CHECK(Classify(Frames[2]) == static_cast<int>(AddressType::Broadcast));
    HOST_CHECK_MSG(Classify(nullptr) == static_cast<int>(AddressType::Unicast),
                   "a frame that cannot be mapped was read through a null address");
    return HOST_CHECK_DONE();
}
