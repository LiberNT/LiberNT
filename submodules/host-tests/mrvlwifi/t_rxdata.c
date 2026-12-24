/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport receive path: data packets and A-MSDU deaggregation into Native 802.11 frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001A)
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define MRVL_SDIO_TYPE_DATA 0
#define MRVL_SDIO_TYPE_EVENT 3
#define MRVL_SDIO_HDR_LEN 4
#define MRVL_SDIO_BLOCK_SIZE 256
#include "frame.h"

/* Values from the Windows SDK and WDK: ndis.h, windot11.h */
#define NDIS_STATUS_SUCCESS 0
#define NDIS_OBJECT_TYPE_DEFAULT 0x80
#define DOT11_EXTSTA_RECV_CONTEXT_REVISION_1 1
typedef int NDIS_STATUS;
typedef void *NDIS_HANDLE;
typedef long long LONG64;
typedef struct { UCHAR Type, Revision; USHORT Size; } NDIS_OBJECT_HEADER;
typedef struct
{
    NDIS_OBJECT_HEADER Header;
    ULONG uChCenterFrequency;
    USHORT usNumberOfMPDUsReceived;
    LONG lRSSI;
} DOT11_EXTSTA_RECV_CONTEXT;
typedef struct _MDL { PVOID Va; ULONG Length; } MDL, *PMDL;
typedef struct _NET_BUFFER_LIST
{
    struct _NET_BUFFER_LIST *Next;
    PVOID MiniportReserved[2];
    NDIS_HANDLE SourceHandle;
    NDIS_STATUS Status;
    PVOID MediaSpecificInformation;
    PMDL Mdl;
    ULONG DataLength;
} NET_BUFFER_LIST, *PNET_BUFFER_LIST;
#define NET_BUFFER_LIST_NEXT_NBL(n) ((n)->Next)
#define NET_BUFFER_LIST_STATUS(n) ((n)->Status)
#define NET_BUFFER_LIST_INFO(n, i) ((n)->i)
typedef struct { int Held; } NDIS_SPIN_LOCK;
typedef struct { int Signaled; } KEVENT;

#define MRVL_RX_FRAME_MAX (MRVL_DOT11_HDR_LEN + MRVL_SNAP_LEN + MRVL_ETH_MAX_PAYLOAD)
typedef struct _MRVL_RX_BUF
{
    PMDL Mdl;
    DOT11_EXTSTA_RECV_CONTEXT Context;
    UCHAR Frame[MRVL_RX_FRAME_MAX];
} MRVL_RX_BUF, *PMRVL_RX_BUF;

typedef struct _MRVL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    NDIS_SPIN_LOCK Lock;
    NDIS_HANDLE RxNblPool;
    PNET_BUFFER_LIST RxHead;
    PNET_BUFFER_LIST RxTail;
    ULONG RxCount;
    LONG OutstandingRx;
    KEVENT RxDrained;
    LONG Paused;
    LONG Halting;
    LONG64 RxOkCount;
    int Reorder;
    BOOLEAN Associated;
    UCHAR ConnectedBssid[MRVL_ADDRESS_LENGTH];
    LONG ConnectedRssi;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

#define MRVL_CMD_LOCK_HELD(a) ((a) != NULL)

static MRVL_ADAPTER Adapter;
static ULONG Allocs, Frees, Mdls, MdlFrees, Nbls, FailAlloc, FailNbl, Resets;
static ULONG ReorderRxCalls, BarCalls, ReorderUpdates;
static PNET_BUFFER_LIST NblList[16];

static PVOID MrvlAllocate(ULONG Size)
{
    if (FailAlloc != 0 && --FailAlloc == 0)
    {
        return NULL;
    }
    Allocs++;
    return calloc(1, Size);
}
static VOID MrvlFree(PVOID P) { Frees++; free(P); }
static PMDL IoAllocateMdl(PVOID Va, ULONG Length, BOOLEAN A, BOOLEAN B, PVOID C)
{
    PMDL Mdl = calloc(1, sizeof(*Mdl));

    (void)A; (void)B; (void)C;
    Mdls++;
    Mdl->Va = Va;
    Mdl->Length = Length;
    return Mdl;
}
static VOID IoFreeMdl(PMDL Mdl) { MdlFrees++; free(Mdl); }
static VOID MmBuildMdlForNonPagedPool(PMDL Mdl) { CHECK(Mdl != NULL); }
static PNET_BUFFER_LIST NdisAllocateNetBufferAndNetBufferList(NDIS_HANDLE Pool, USHORT C, USHORT B, PMDL Mdl, ULONG Off, ULONG Len)
{
    PNET_BUFFER_LIST Nbl;

    (void)Pool; (void)C; (void)B;
    CHECK(Off == 0 && Mdl->Length == Len);
    if (FailNbl != 0 && --FailNbl == 0)
    {
        return NULL;
    }
    Nbl = calloc(1, sizeof(*Nbl));
    Nbl->Mdl = Mdl;
    Nbl->DataLength = Len;
    if (Nbls < 16)
    {
        NblList[Nbls] = Nbl;
    }
    Nbls++;
    return Nbl;
}
static VOID NdisAcquireSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 0); L->Held = 1; }
static VOID NdisReleaseSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 1); L->Held = 0; }
static VOID KeResetEvent(KEVENT *E) { E->Signaled = 0; Resets++; }
static ULONGLONG KeQueryInterruptTime(void) { return 1; }
static LONG64 InterlockedIncrement64(LONG64 *P) { return ++*P; }
static VOID MrvlIoReorderUpdated(PMRVL_ADAPTER A) { (void)A; ReorderUpdates++; }
static VOID MrvlReorderBar(int *R, ULONG Tid, USHORT Ssn) { (void)R; (void)Tid; (void)Ssn; BarCalls++; }
VOID MrvlIoDeliverRx(PVOID Context, PVOID Packet);
static VOID MrvlReorderRx(int *R, ULONG Tid, USHORT Seq, PVOID Packet, ULONGLONG Now)
{
    (void)R; (void)Tid; (void)Seq; (void)Now;
    ReorderRxCalls++;
    MrvlIoDeliverRx(&Adapter, Packet);
}

#include "mrvlwifi_rxdata_frame.h"
#include "mrvlwifi_rxdata_io.h"

static const UCHAR Bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Station[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };
static const UCHAR Peer[6] = { 0x02, 0xBB, 0xCC, 0xDD, 0xEE, 0xF0 };
static const UCHAR SnapIp[8] = { 0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00 };

static void Reset(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.Associated = TRUE;
    Adapter.ConnectedRssi = -40;
    Adapter.RxDrained.Signaled = 1;
    memcpy(Adapter.ConnectedBssid, Bssid, 6);
    Allocs = Frees = Mdls = MdlFrees = Nbls = FailAlloc = FailNbl = Resets = 0;
    ReorderRxCalls = BarCalls = ReorderUpdates = 0;
    memset(NblList, 0, sizeof(NblList));
}

static void Release(void)
{
    PNET_BUFFER_LIST Nbl = Adapter.RxHead;

    while (Nbl != NULL)
    {
        PNET_BUFFER_LIST Next = Nbl->Next;
        PMRVL_RX_BUF Rb = Nbl->MiniportReserved[0];

        IoFreeMdl(Rb->Mdl);
        MrvlFree(Rb);
        free(Nbl);
        Adapter.OutstandingRx--;
        Nbl = Next;
    }
    Adapter.RxHead = Adapter.RxTail = NULL;
    Adapter.RxCount = 0;
    CHECK(Adapter.OutstandingRx == 0);
    CHECK(Allocs == Frees);
    CHECK(Mdls == MdlFrees);
}

/* SDIO data packet: header, rxpd with its body at offset 20, then the body. */
static ULONG MakePacket(UCHAR *P, USHORT Type, const UCHAR *Body, ULONG BodyLength)
{
    ULONG Total = 4 + 20 + BodyLength;

    memset(P, 0, Total);
    P[0] = (UCHAR)Total; P[1] = (UCHAR)(Total >> 8);
    P[2] = MRVL_SDIO_TYPE_DATA;
    P[4 + 2] = (UCHAR)BodyLength; P[4 + 3] = (UCHAR)(BodyLength >> 8);
    P[4 + 4] = 20;
    P[4 + 6] = (UCHAR)Type; P[4 + 7] = (UCHAR)(Type >> 8);
    P[4 + 8] = 0x10;
    P[4 + 10] = 0;
    memcpy(P + 24, Body, BodyLength);
    return Total;
}

/* A-MSDU subframe (IEEE 802.11 9.3.2.2.2): DA, SA, big-endian MSDU length, MSDU, padding to 4 bytes. */
static ULONG AddSubframe(UCHAR *Body, ULONG Offset, const UCHAR *Da, const UCHAR *Sa, ULONG MsduLength, UCHAR Fill, BOOLEAN Pad)
{
    memcpy(Body + Offset, Da, 6);
    memcpy(Body + Offset + 6, Sa, 6);
    Body[Offset + 12] = (UCHAR)(MsduLength >> 8);
    Body[Offset + 13] = (UCHAR)MsduLength;
    memcpy(Body + Offset + 14, SnapIp, MsduLength < 8 ? MsduLength : 8);
    if (MsduLength > 8)
    {
        memset(Body + Offset + 22, Fill, MsduLength - 8);
    }
    Offset += 14 + MsduLength;
    if (Pad)
    {
        while (Offset & 3)
        {
            Body[Offset++] = 0xEE;
        }
    }
    return Offset;
}

static void CheckFrame(PNET_BUFFER_LIST Nbl, const UCHAR *Da, const UCHAR *Sa, ULONG MsduLength, UCHAR Fill)
{
    PMRVL_RX_BUF Rb = Nbl->MiniportReserved[0];
    const UCHAR *F = Rb->Frame;

    CHECK(Nbl->DataLength == 24 + MsduLength);
    CHECK(Nbl->MediaSpecificInformation == &Rb->Context);
    CHECK(Rb->Context.lRSSI == -40 && Rb->Context.usNumberOfMPDUsReceived == 1);
    CHECK(F[0] == 0x08 && F[1] == 0x02 && F[2] == 0 && F[3] == 0);
    CHECK(memcmp(F + 4, Da, 6) == 0);
    CHECK(memcmp(F + 10, Bssid, 6) == 0);
    CHECK(memcmp(F + 16, Sa, 6) == 0);
    CHECK(F[22] == 0 && F[23] == 0);
    CHECK(memcmp(F + 24, SnapIp, 8) == 0);
    CHECK(F[32] == Fill && F[24 + MsduLength - 1] == Fill);
}

static void Handle(const UCHAR *P, ULONG Length)
{
    MrvlIoHandleData(&Adapter, P, Length);
}

static void TestPlainFrame(void)
{
    static UCHAR Eth[64], P[128];
    ULONG Len;

    Reset();
    memcpy(Eth, Station, 6);
    memcpy(Eth + 6, Peer, 6);
    Eth[12] = 0; Eth[13] = 50;
    memcpy(Eth + 14, SnapIp, 8);
    memset(Eth + 22, 0x77, 42);
    Len = MakePacket(P, 0, Eth, 64);
    Handle(P, Len);
    CHECK(ReorderRxCalls == 1);
    CHECK(Adapter.RxCount == 1 && Adapter.OutstandingRx == 1 && Resets == 1);
    CHECK(Adapter.RxHead != NULL && Adapter.RxHead == Adapter.RxTail);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, Station, Peer, 50, 0x77);
    }
    Release();
}

static void TestAmsduThreeSubframes(void)
{
    static UCHAR Body[4096], P[4200];
    ULONG Off, Len;
    PNET_BUFFER_LIST Nbl;

    Reset();
    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, TRUE);
    CHECK(Off == 116);
    Off = AddSubframe(Body, Off, Station, Bssid, 61, 0x22, TRUE);
    CHECK(Off == 116 + 76);
    Off = AddSubframe(Body, Off, Station, Peer, 1508, 0x33, FALSE);
    Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);

    CHECK(Adapter.RxCount == 3);
    CHECK(Adapter.OutstandingRx == 3);
    CHECK(Adapter.RxOkCount == 3);
    CHECK(Resets == 1);
    CHECK(ReorderRxCalls == 0);
    Nbl = Adapter.RxHead;
    CHECK(Nbl != NULL && Nbl == NblList[0]);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, Station, Peer, 100, 0x11);
        Nbl = Nbl->Next;
    }
    CHECK(Nbl != NULL && Nbl == NblList[1]);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, Station, Bssid, 61, 0x22);
        Nbl = Nbl->Next;
    }
    CHECK(Nbl != NULL && Nbl == NblList[2] && Nbl == Adapter.RxTail);
    if (Nbl != NULL)
    {
        CheckFrame(Nbl, Station, Peer, 1508, 0x33);
        CHECK(Nbl->Next == NULL);
    }
    Release();
}

static void TestAmsduMulticastAndTrailingPad(void)
{
    static const UCHAR Group[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB };
    static UCHAR Body[256], P[300];
    ULONG Off, Len;

    Reset();
    Off = AddSubframe(Body, 0, Group, Peer, 61, 0x44, TRUE);
    CHECK(Off == 76);
    Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);
    CHECK(Adapter.RxCount == 1 && ReorderRxCalls == 0);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, Group, Peer, 61, 0x44);
    }
    Release();
}

/* A malformed A-MSDU is dropped whole: nothing indicated, nothing leaked. */
static void CheckDropped(const UCHAR *Body, ULONG BodyLength)
{
    static UCHAR P[4200];
    ULONG Len;

    Reset();
    Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, BodyLength);
    Handle(P, Len);
    CHECK(Adapter.RxHead == NULL && Adapter.RxCount == 0);
    CHECK(Adapter.OutstandingRx == 0 && Adapter.RxOkCount == 0);
    CHECK(Nbls == 0 && Allocs == Frees && Mdls == MdlFrees);
    CHECK(ReorderRxCalls == 0);
}

static void TestAmsduMalformed(void)
{
    static const UCHAR Rfc1042[6] = { 0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00 };
    static UCHAR Body[4096];
    ULONG Off;

    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, TRUE);
    Off = AddSubframe(Body, Off, Station, Peer, 100, 0x22, FALSE);
    CheckDropped(Body, Off - 1);

    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, TRUE);
    CheckDropped(Body, Off + 13);

    Off = AddSubframe(Body, 0, Station, Peer, 1509, 0x11, FALSE);
    CheckDropped(Body, Off);

    Off = AddSubframe(Body, 0, Station, Peer, 0, 0x11, FALSE);
    CheckDropped(Body, Off);

    Off = AddSubframe(Body, 0, Rfc1042, Peer, 100, 0x11, TRUE);
    Off = AddSubframe(Body, Off, Station, Peer, 100, 0x22, FALSE);
    CheckDropped(Body, Off);

    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, TRUE);
    Off = AddSubframe(Body, Off, Rfc1042, Peer, 100, 0x22, FALSE);
    Reset();
    {
        static UCHAR P[4200];
        ULONG Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);

        Handle(P, Len);
        CHECK(Adapter.RxCount == 2);
        Release();
    }
}

static void TestAmsduAllocationFailure(void)
{
    static UCHAR Body[1024], P[1100];
    ULONG Off, Len;

    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, TRUE);
    Off = AddSubframe(Body, Off, Station, Peer, 100, 0x22, TRUE);
    Off = AddSubframe(Body, Off, Station, Peer, 100, 0x33, FALSE);
    Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);

    Reset();
    FailAlloc = 2;
    Handle(P, Len);
    CHECK(Adapter.RxCount == 1 && Adapter.OutstandingRx == 1);
    if (Adapter.RxHead != NULL)
    {
        CheckFrame(Adapter.RxHead, Station, Peer, 100, 0x11);
    }
    Release();

    Reset();
    FailNbl = 3;
    Handle(P, Len);
    CHECK(Adapter.RxCount == 2 && Adapter.OutstandingRx == 2);
    Release();
}

static void TestAmsduNotAssociated(void)
{
    static UCHAR Body[256], P[300];
    ULONG Off, Len;

    Reset();
    Adapter.Associated = FALSE;
    Off = AddSubframe(Body, 0, Station, Peer, 100, 0x11, FALSE);
    Len = MakePacket(P, MRVL_RX_PKT_TYPE_AMSDU, Body, Off);
    Handle(P, Len);
    CHECK(Adapter.RxCount == 0 && Allocs == 0);
    Release();
}

int main(void)
{
    TestPlainFrame();
    TestAmsduThreeSubframes();
    TestAmsduMulticastAndTrailingPad();
    TestAmsduMalformed();
    TestAmsduAllocationFailure();
    TestAmsduNotAssociated();
    printf("mrvlwifi rxdata: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
