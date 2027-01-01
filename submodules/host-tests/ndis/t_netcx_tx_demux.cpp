/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     NetAdapterCx takes the transmit demultiplexing types of a Wi-Fi adapter
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/network/netadaptercx/inc/netcx_prelude.h"
#include "drivers/network/netadaptercx/netcx/translator/nxtxdemux.cpp"
#include "drivers/network/netadaptercx/netcx/translator/txuserprioritydemux.cpp"
#include "drivers/network/netadaptercx/netcx/translator/txpeeraddressdemux.cpp"
#include "drivers/network/netadaptercx/netcx/translator/txwmminfodemux.cpp"
#include "drivers/network/netadaptercx/netcx/translator/txscaling.cpp"
#include <hostrt.h>

static ULONG InvalidLoads;

/* The compiler calls this for a value its enumeration cannot hold */
extern "C" void __ubsan_handle_load_invalid_value(void *Data, void *Value) { InvalidLoads++; }

int main(void)
{
    static ULONG64 AppStorage[4096];
    Rtl::KArray<wistd::unique_ptr<NxTxXlat>, NonPagedPoolNx> Queues;
    NET_CLIENT_ADAPTER_TX_DEMUX Demux[2] = {};
    NET_CLIENT_ADAPTER_TX_DEMUX_CONFIGURATION Configuration = { sizeof(Configuration), Demux, RTL_NUMBER_OF(Demux) };
    const ULONG Peer = 2, WmmInfo = 3;

    Demux[0].Size = Demux[1].Size = sizeof(Demux[0]);
    RtlCopyMemory(&Demux[0].Type, &Peer, sizeof(Peer));
    Demux[0].Range = 7;
    RtlCopyMemory(&Demux[1].Type, &WmmInfo, sizeof(WmmInfo));
    Demux[1].Range = 4;

    TxScaling Scaling(*reinterpret_cast<NxTranslationApp *>(AppStorage), nullptr, Queues);
    HOST_CHECK(Scaling.Initialize(Configuration) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Scaling.GetNumberOfQueues() == 8 * 4, "%u queues", (unsigned)Scaling.GetNumberOfQueues());
    HOST_CHECK_MSG(InvalidLoads == 0, "%u types were read through an enumeration that cannot hold them", InvalidLoads);
    return HOST_CHECK_DONE();
}
