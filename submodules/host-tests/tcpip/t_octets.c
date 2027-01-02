/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface byte totals go beyond the 32 bits of the legacy interface table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/ipv4/interface.c"
#include "drivers/network/inet/links.c"
#include <hostrt.h>

LIST_ENTRY InterfaceListHead;
KSPIN_LOCK InterfaceListLock;
PIP_INTERFACE Loopback;
static IP_INTERFACE Interface;
static int References;
static UCHAR Copied[sizeof(IFEntry) + MAX_IFDESCR_LEN];

TDI_STATUS InfoCopyOut(PCHAR Data, UINT Size, PNDIS_BUFFER Output, PUINT Length)
{
    HOST_CHECK(Size <= sizeof(Copied));
    memcpy(Copied, Data, Size);
    return TDI_SUCCESS;
}

BOOLEAN IPReferenceInterface(PIP_INTERFACE Interface) { References++; return TRUE; }
VOID IPDereferenceInterface(PIP_INTERFACE Interface) { HOST_CHECK(References > 0); References--; }
UINT IPInterfaceMetric(PIP_INTERFACE Interface) { return 1; }
VOID IPQueryInterfaceErrors(PIP_INTERFACE Interface, PULONG64 InErrors, PULONG64 OutErrors) { *InErrors = *OutErrors = 0; }

int main(void)
{
    const LONG64 Boundary = 1LL << 32;
    IP4_INTERFACE_INFO_EX Info = {0};
    const IFEntry *Row = (const IFEntry *)Copied;
    TDIEntityID Id = {0};
    UINT Length = sizeof(Copied);

    KeInitializeSpinLock(&InterfaceListLock);
    InitializeListHead(&InterfaceListHead);
    InsertTailList(&InterfaceListHead, &Interface.ListEntry);
    Interface.Index = 7;
    Interface.Registered = TRUE;
    Interface.Stats.InBytes = 0xFFFFFFFF;
    Interface.Stats.OutBytes = 0xFFFFFFFF;
    InterlockedAdd64(&Interface.Stats.InBytes, 1);
    InterlockedAdd64(&Interface.Stats.OutBytes, 42);
    ((PIP4_INTERFACE_INFO)&Info)->Index = 7;
    HOST_CHECK(IPQueryInterfaceV4((PIP4_INTERFACE_INFO)&Info, sizeof(Info)) == STATUS_SUCCESS);
    HOST_CHECK((LONG64)Info.InOctets == Boundary && (LONG64)Info.OutOctets == Boundary + 41);
    HOST_CHECK(InfoTdiQueryGetInterfaceMIB(Id, &Interface, NULL, &Length) == TDI_SUCCESS);
    HOST_CHECK(Row->if_inoctets == 0 && Row->if_outoctets == 41);

    InterlockedAdd64(&Interface.Stats.InBytes, 0xFFFFFFFF);
    InterlockedAdd64(&Interface.Stats.InBytes, 2);
    HOST_CHECK(IPQueryInterfaceV4((PIP4_INTERFACE_INFO)&Info, sizeof(Info)) == STATUS_SUCCESS);
    HOST_CHECK((LONG64)Info.InOctets == 2 * Boundary + 1);

    Info.InOctets = Info.OutOctets = 5;
    HOST_CHECK(IPQueryInterfaceV4((PIP4_INTERFACE_INFO)&Info, sizeof(IP4_INTERFACE_INFO)) == STATUS_SUCCESS);
    HOST_CHECK(Info.InOctets == 5 && Info.OutOctets == 5);
    HOST_CHECK(References == 0);
    return HOST_CHECK_DONE();
}
