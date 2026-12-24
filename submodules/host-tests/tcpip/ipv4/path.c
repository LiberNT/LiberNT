/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise IPv4 path lifetime and per-interface TCP MTU changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <stddef.h>
#include "../../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

#define ARRAYSIZE RTL_NUMBER_OF
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define STATUS_BUFFER_TOO_SMALL (-10)
#define STATUS_BUFFER_OVERFLOW (-11)
#define IGMPIsJoined(i, a) FALSE
#define LibTCPPathMtuExceeded(...) abort()
#define BuildRawIpPacket(...) STATUS_INVALID_PARAMETER
#define IPSendDatagram(...) abort()
#undef IPv4Checksum
#define IPv4Checksum(...) 0
#define ICMP_CODE_DU_FRAG_DF_SET 4
#define ICMP_TYPE_DEST_UNREACH 3
#define ICMP_TYPE_TIME_EXCEEDED 11
#define ICMP_CODE_TE_TTL 0
typedef struct { UCHAR Type, Code; USHORT Checksum; } *PICMP_HEADER;
typedef struct { UCHAR Protocol, TTL; } ADDRESS_FILE;

typedef struct
{
    ULONG Index;
    UCHAR Source[16], Destination[16], NextHop[16];
    ULONG PathMtu, LastReachable;
    BOOLEAN IsReachable;
    UCHAR Reserved[3];
    ULONGLONG LinkSpeed;
} IP_PATH_ROW, *PIP_PATH_ROW;

typedef struct
{
    ULONG NumEntries, Reserved;
    IP_PATH_ROW Rows[1];
} IP_PATH_TABLE, *PIP_PATH_TABLE;

static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    ASSERT(Entry != Head);
    RemoveEntryList(Entry);
    return Entry;
}

static BOOLEAN Removing;
VOID PmtuFlushInterface(PIP_INTERFACE Interface);

static VOID ReleaseOwner(PIP_INTERFACE Interface)
{
    IPDereferenceInterface(Interface);
    if (Removing && !References)
    {
        Interface->Registered = FALSE;
        PmtuFlushInterface(Interface);
    }
}

#define IPDereferenceInterface ReleaseOwner
#include "pmtu.c"
#undef IPDereferenceInterface

static void CheckRundown(void)
{
    IP_INTERFACE Local = {0}, Adapter = {0};
    IP_NTE Nte = {0};
    ULONG Address = DH2N(0xc0000201);
    IP_PATH_TABLE Table;
    NTSTATUS Status;
    ULONG Length;

    Loopback = &Local;
    Adapter.Registered = TRUE;
    Adapter.Index = 2;
    Adapter.MTU = 1500;
    AddrInitIPv4(&Adapter.Unicast, Address);
    Nte.Interface = &Adapter;
    Nte.Unicast = Adapter.Unicast;
    Nte.DadState = IpDadStatePreferred;
    InitializeListHead(&NetTableListHead);
    InsertTailList(&NetTableListHead, &Nte.ListEntry);
    Fail = TRUE;
    PathTouch(Loopback, Address, Address, Address);
    HOST_CHECK(!References && !Allocations);
    Fail = FALSE;
    PathTouch(Loopback, Address, Address, Address);
    PathTouch(Loopback, Address, Address, Address);
    Status = PathQuery(&Table, sizeof(Table), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Table.NumEntries == 1);
    HOST_CHECK(Table.Rows[0].Index == Adapter.Index && Table.Rows[0].PathMtu == Adapter.MTU);
    HOST_CHECK(!References && Allocations == 1);
    PmtuFlushInterface(&Adapter);
    Removing = TRUE;
    PathTouch(Loopback, Address, Address, Address);
    HOST_CHECK(!Adapter.Registered && !References);
    HOST_CHECK(!Allocations);
    Status = PathQuery(&Table, sizeof(Table), &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && !Table.NumEntries);
    PathFlush();
    Removing = FALSE;
    Loopback = NULL;
    InitializeListHead(&NetTableListHead);
}

int main(void)
{
    PmtuStartup();
    CheckRundown();
    return HOST_CHECK_DONE();
}
