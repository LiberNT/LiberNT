/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS hands a returned NET_BUFFER_LIST chain to the miniport whole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stddef.h>

#define VOID void
#define NTAPI
#define _In_
typedef unsigned long ULONG;
typedef void *NDIS_HANDLE;

typedef struct _NET_BUFFER_LIST
{
    struct _NET_BUFFER_LIST *Next;
} NET_BUFFER_LIST, *PNET_BUFFER_LIST;
#define NET_BUFFER_LIST_NEXT_NBL(Nbl) ((Nbl)->Next)

typedef VOID (*RETURN_HANDLER)(NDIS_HANDLE, PNET_BUFFER_LIST, ULONG);

typedef struct _DRIVER_BLOCK
{
    struct
    {
        RETURN_HANDLER ReturnNetBufferListsHandler;
    } Characteristics;
} DRIVER_BLOCK;

typedef struct _NDIS6_ADAPTER_EXT
{
    DRIVER_BLOCK *DriverBlock;
    NDIS_HANDLE MiniportAdapterContext;
} NDIS6_ADAPTER_EXT, *PNDIS6_ADAPTER_EXT;

typedef struct _LOGICAL_ADAPTER
{
    PNDIS6_ADAPTER_EXT Ext;
} LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
#define NDIS6_EXT(Adapter) ((Adapter)->Ext)

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#include "ndis_terminal_return_code.h"

static ULONG Calls;
static ULONG Seen;
static ULONG LastFlags;
static NDIS_HANDLE LastContext;

static VOID CountingReturn(NDIS_HANDLE Context, PNET_BUFFER_LIST Chain, ULONG Flags)
{
    PNET_BUFFER_LIST Nbl;

    Calls++;
    LastFlags = Flags;
    LastContext = Context;
    for (Nbl = Chain; Nbl != NULL; Nbl = Nbl->Next)
        Seen++;
}

int main(void)
{
    DRIVER_BLOCK Driver = {{CountingReturn}};
    NDIS6_ADAPTER_EXT Ext = {&Driver, (NDIS_HANDLE)0x1234};
    LOGICAL_ADAPTER Adapter = {&Ext};
    NET_BUFFER_LIST Nbl[4];
    int i;

    for (i = 0; i < 3; i++)
        Nbl[i].Next = &Nbl[i + 1];
    Nbl[3].Next = NULL;

    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0);
    CHECK(Calls == 1);
    CHECK(Seen == 4);
    CHECK(LastContext == (NDIS_HANDLE)0x1234);

    Calls = 0;
    Seen = 0;
    Nbl[0].Next = NULL;
    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0x2);
    CHECK(Calls == 1);
    CHECK(Seen == 1);
    CHECK(LastFlags == 0x2);

    Calls = 0;
    Ndis6FilterTerminalReturn(NULL, &Nbl[0], 0);
    Ndis6FilterTerminalReturn(&Adapter, NULL, 0);
    CHECK(Calls == 0);

    Driver.Characteristics.ReturnNetBufferListsHandler = NULL;
    Ndis6FilterTerminalReturn(&Adapter, &Nbl[0], 0);
    CHECK(Calls == 0);

    printf("ndis terminal return: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
