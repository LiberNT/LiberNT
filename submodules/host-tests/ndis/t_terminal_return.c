/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS hands a returned NET_BUFFER_LIST chain to the miniport whole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60thunk_rx.c"
#include <hostrt.h>

static ULONG Calls, Seen, LastFlags;
static NDIS_HANDLE LastContext;

static VOID NTAPI
CountingReturn(NDIS_HANDLE Context, PNET_BUFFER_LIST Chain, ULONG Flags)
{
    Calls++;
    LastFlags = Flags;
    LastContext = Context;
    for (; Chain != NULL; Chain = NET_BUFFER_LIST_NEXT_NBL(Chain))
        Seen++;
}

int main(void)
{
    static NDIS6_DRIVER_BLOCK Driver;
    static NDIS6_ADAPTER_EXT Ext;
    static LOGICAL_ADAPTER Adapter;
    static NET_BUFFER_LIST Nbl[4];
    ULONG i;

    Driver.Characteristics.ReturnNetBufferListsHandler = CountingReturn;
    Ext.DriverBlock = &Driver;
    Ext.MiniportAdapterContext = (NDIS_HANDLE)0x1234;
    Adapter.Ndis6Context = &Ext;
    for (i = 0; i < 3; i++)
        NET_BUFFER_LIST_NEXT_NBL(&Nbl[i]) = &Nbl[i + 1];

    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0);
    HOST_CHECK(Calls == 1 && Seen == 4);
    HOST_CHECK(LastContext == (NDIS_HANDLE)0x1234);

    Calls = Seen = 0;
    NET_BUFFER_LIST_NEXT_NBL(&Nbl[0]) = NULL;
    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0x2);
    HOST_CHECK(Calls == 1 && Seen == 1 && LastFlags == 0x2);

    Calls = 0;
    Ndis6FilterTerminalReturn(NULL, &Nbl[0], 0);
    Ndis6FilterTerminalReturn(&Adapter, NULL, 0);
    HOST_CHECK(Calls == 0);

    Driver.Characteristics.ReturnNetBufferListsHandler = NULL;
    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0);
    HOST_CHECK(Calls == 0);
    return HOST_CHECK_DONE();
}
