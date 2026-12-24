/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport receive drain: multi-port aggregated reads of the ready data ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001A)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define APC_LEVEL 1
typedef unsigned char KIRQL;
static KIRQL KeGetCurrentIrql(void) { return 0; }

#include "fwdl.h"
#include "cmd.h"
#include "port.h"

#define MRVL_CMD_LOCK_HELD(_Adapter) ((void)(_Adapter), 1)

typedef struct _MRVL_SDIO
{
    int Unused;
} MRVL_SDIO, *PMRVL_SDIO;

typedef struct _MRVL_ADAPTER
{
    MRVL_SDIO Sdio;
    MRVL_PORTS Ports;
    ULONG IoPort;
    PUCHAR RespBuffer;
    UCHAR MpRegs[MRVL_MP_REGS_LENGTH];
    PUCHAR RxBuffer;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

#define IO_PORT 0x10000
#define MAX_READS 32
#define MAX_PACKETS 32

/* The card: what each port holds, and every CMD53 the driver issued. */
static USHORT PortLength[MRVL_MAX_PORTS];
static UCHAR PortType[MRVL_MAX_PORTS];
static ULONG RdBitmap;
static ULONG ReadAddress[MAX_READS], ReadLength[MAX_READS], Reads;
static ULONG FailRead = ~0U;
static ULONG CardIoPort = IO_PORT;
static ULONG Regs;
static ULONG DataPort[MAX_PACKETS], DataLength[MAX_PACKETS], DataCount;
static ULONG EventCount;

static ULONG Round(ULONG Length)
{
    return (Length + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE * MRVL_SDIO_BLOCK_SIZE;
}

static void Fill(PUCHAR Buffer, ULONG Port)
{
    memset(Buffer, 0, Round(PortLength[Port]));
    Buffer[0] = (UCHAR)PortLength[Port];
    Buffer[1] = (UCHAR)(PortLength[Port] >> 8);
    Buffer[2] = PortType[Port];
    Buffer[4] = (UCHAR)(0xA0 + Port);
}

static NTSTATUS MrvlSdioReadRegs(PMRVL_SDIO Sdio, PUCHAR Buffer)
{
    ULONG i;

    (void)Sdio;
    Regs++;
    memset(Buffer, 0, MRVL_MP_REGS_LENGTH);
    Buffer[MRVL_MP_REG_RD_BITMAP_L] = (UCHAR)RdBitmap;
    Buffer[MRVL_MP_REG_RD_BITMAP_U] = (UCHAR)(RdBitmap >> 8);
    for (i = 0; i < MRVL_MAX_PORTS; i++)
    {
        Buffer[MRVL_MP_REG_RD_LEN_P0_L + 2 * i] = (UCHAR)PortLength[i];
        Buffer[MRVL_MP_REG_RD_LEN_P0_L + 2 * i + 1] = (UCHAR)(PortLength[i] >> 8);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS MrvlSdioReadPort(PMRVL_SDIO Sdio, ULONG Address, PUCHAR Buffer, ULONG Length)
{
    ULONG Offset = 0;
    ULONG Bits;
    ULONG Start;
    ULONG i;

    (void)Sdio;
    CHECK(Reads < MAX_READS);
    CHECK((Length % MRVL_SDIO_BLOCK_SIZE) == 0);
    if (Reads >= MAX_READS)
    {
        return STATUS_IO_DEVICE_ERROR;
    }
    ReadAddress[Reads] = Address;
    ReadLength[Reads] = Length;
    if (Reads++ == FailRead)
    {
        return STATUS_IO_DEVICE_ERROR;
    }

    if ((Address & MRVL_MPA_ADDR_BASE) == 0)
    {
        Start = Address - CardIoPort;
        CHECK(Start < MRVL_MAX_PORTS);
        CHECK(Length == Round(PortLength[Start]));
        Fill(Buffer, Start);
        return STATUS_SUCCESS;
    }

    Start = Address & 0xF;
    Bits = (Address >> 4) & 0xFF;
    CHECK((Address & ~0x1FFFU) == IO_PORT);
    for (i = 0; i < 8; i++)
    {
        if (Bits & (1U << i))
        {
            ULONG Port = (Start + i) & (MRVL_MAX_PORTS - 1);

            CHECK(Port != MRVL_CTRL_PORT);
            CHECK(Offset + Round(PortLength[Port]) <= Length);
            if (Offset + Round(PortLength[Port]) > Length)
            {
                return STATUS_IO_DEVICE_ERROR;
            }
            Fill(Buffer + Offset, Port);
            Offset += Round(PortLength[Port]);
        }
    }
    CHECK(Offset == Length);
    return STATUS_SUCCESS;
}

static VOID MrvlIoHandleData(PMRVL_ADAPTER Adapter, const UCHAR *Packet, ULONG Length)
{
    ULONG Port = Packet[4] - 0xA0;

    (void)Adapter;
    CHECK(Packet[2] == MRVL_SDIO_TYPE_DATA);
    CHECK(Port < MRVL_MAX_PORTS);
    CHECK((ULONG)(Packet[0] | (Packet[1] << 8)) == PortLength[Port % MRVL_MAX_PORTS]);
    CHECK(Length == Round(PortLength[Port % MRVL_MAX_PORTS]));
    if (DataCount < MAX_PACKETS)
    {
        DataPort[DataCount] = Port;
        DataLength[DataCount] = Length;
    }
    DataCount++;
}

static VOID MrvlIoHandleEvent(PMRVL_ADAPTER Adapter, const UCHAR *Packet, ULONG Length)
{
    (void)Adapter;
    (void)Length;
    CHECK(Packet[2] == MRVL_SDIO_TYPE_EVENT);
    EventCount++;
}

static BOOLEAN MrvlPsHandleResponse(PMRVL_ADAPTER Adapter, const UCHAR *Packet, ULONG Length)
{
    (void)Adapter; (void)Length;
    CHECK(Packet[2] == MRVL_SDIO_TYPE_CMD);
    return FALSE;
}

#include "mrvlwifi_rx_port.h"
#include "mrvlwifi_rx_io.h"

static UCHAR Resp[MRVL_FW_SCRATCH_SIZE];
static UCHAR Rx[MRVL_RX_AGGR_BUFFER_SIZE];

static void Reset(PMRVL_ADAPTER A, ULONG CurRdPort)
{
    memset(A, 0, sizeof(*A));
    MrvlPortsInit(&A->Ports, 1, 1, 0xFFFE);
    A->Ports.CurRdPort = CurRdPort;
    A->IoPort = IO_PORT;
    CardIoPort = IO_PORT;
    A->RespBuffer = Resp;
    A->RxBuffer = Rx;
    memset(PortLength, 0, sizeof(PortLength));
    memset(PortType, MRVL_SDIO_TYPE_DATA, sizeof(PortType));
    RdBitmap = 0;
    Reads = 0;
    FailRead = ~0U;
    Regs = 0;
    DataCount = 0;
    EventCount = 0;
}

static void Ready(ULONG Port, USHORT Length)
{
    RdBitmap |= 1U << Port;
    PortLength[Port] = Length;
}

static NTSTATUS Drain(PMRVL_ADAPTER A)
{
    BOOLEAN Got = TRUE;
    NTSTATUS Status = MrvlIoDrain(A, &Got);

    CHECK(Got == FALSE || Got == TRUE);
    return Status;
}

static void TestThreeInOneRead(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    Ready(1, 1500);
    Ready(2, 600);
    Ready(3, 256);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Regs == 1);
    CHECK(Reads == 1);
    CHECK(ReadAddress[0] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0x7 << 4)) + 1);
    CHECK(ReadLength[0] == 1536 + 768 + 256);
    CHECK(DataCount == 3);
    CHECK(DataPort[0] == 1 && DataPort[1] == 2 && DataPort[2] == 3);
    CHECK(DataLength[0] == 1536 && DataLength[1] == 768 && DataLength[2] == 256);
    CHECK(A.Ports.CurRdPort == 4);
}

static void TestSingleUsesPlainPort(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 5);
    Ready(5, 300);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 1);
    CHECK(ReadAddress[0] == IO_PORT + 5);
    CHECK(ReadLength[0] == 512);
    CHECK(DataCount == 1 && DataPort[0] == 5);
}

static void TestControlFirstThenAggregate(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    Ready(MRVL_CTRL_PORT, 40);
    PortType[MRVL_CTRL_PORT] = MRVL_SDIO_TYPE_EVENT;
    Ready(1, 1000);
    Ready(2, 1000);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 2);
    CHECK(ReadAddress[0] == IO_PORT + MRVL_CTRL_PORT);
    CHECK(ReadAddress[1] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0x3 << 4)) + 1);
    CHECK(EventCount == 1);
    CHECK(DataCount == 2);
}

static void TestWrapSkipsControlPort(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 14);
    Ready(14, 100);
    Ready(15, 100);
    Ready(1, 100);
    Ready(2, 100);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 1);
    CHECK(ReadAddress[0] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0x1B << 4)) + 14);
    CHECK(ReadLength[0] == 4 * 256);
    CHECK(DataCount == 4);
    CHECK(DataPort[0] == 14 && DataPort[1] == 15 && DataPort[2] == 1 && DataPort[3] == 2);
    CHECK(A.Ports.CurRdPort == 3);
}

static void TestPacketLimit(void)
{
    MRVL_ADAPTER A;
    ULONG i;

    Reset(&A, 1);
    for (i = 1; i <= 10; i++)
    {
        Ready(i, 200);
    }
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 2);
    CHECK(ReadAddress[0] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0xFF << 4)) + 1);
    CHECK(ReadLength[0] == 8 * 256);
    CHECK(ReadAddress[1] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0x3 << 4)) + 9);
    CHECK(ReadLength[1] == 2 * 256);
    CHECK(DataCount == 10);
    for (i = 0; i < 10 && i < MAX_PACKETS; i++)
    {
        CHECK(DataPort[i] == i + 1);
    }
}

static void TestBufferLimit(void)
{
    MRVL_ADAPTER A;
    ULONG i;

    Reset(&A, 1);
    for (i = 1; i <= 8; i++)
    {
        Ready(i, 2304);
    }
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 2);
    CHECK(ReadLength[0] == 7 * 2304);
    CHECK(ReadLength[0] <= MRVL_RX_AGGR_BUFFER_SIZE);
    CHECK(ReadAddress[1] == IO_PORT + 8);
    CHECK(DataCount == 8);
}

static void TestPortSpan(void)
{
    MRVL_ADAPTER A;
    ULONG i;

    Reset(&A, 12);
    for (i = 12; i <= 15; i++)
    {
        Ready(i, 100);
    }
    for (i = 1; i <= 4; i++)
    {
        Ready(i, 100);
    }
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 2);
    CHECK(ReadAddress[0] == (IO_PORT | MRVL_MPA_ADDR_BASE | (0xEF << 4)) + 12);
    CHECK(ReadLength[0] == 7 * 256);
    CHECK(ReadAddress[1] == IO_PORT + 4);
    CHECK(DataCount == 8);
    CHECK(DataPort[4] == 1 && DataPort[7] == 4);
}

static void TestReadFailure(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    Ready(1, 500);
    Ready(2, 500);
    FailRead = 0;
    CHECK(Drain(&A) == STATUS_IO_DEVICE_ERROR);
    CHECK(Reads == 1);
    CHECK(DataCount == 0);
}

static void TestNonDataDropped(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    Ready(1, 500);
    Ready(2, 500);
    Ready(3, 500);
    PortType[2] = MRVL_SDIO_TYPE_CMD;
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 1);
    CHECK(DataCount == 2);
    CHECK(DataPort[0] == 1 && DataPort[1] == 3);
}

static void TestUnalignedIoPortReadsSingly(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    A.IoPort = IO_PORT + 0x10;
    CardIoPort = A.IoPort;
    Ready(1, 500);
    Ready(2, 500);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 2);
    CHECK(ReadAddress[0] == IO_PORT + 0x10 + 1);
    CHECK(ReadAddress[1] == IO_PORT + 0x10 + 2);
    CHECK(DataCount == 2);
}

/* Data ports carry up to 4 KiB (mwifiex MWIFIEX_RX_DATA_BUF_SIZE): a 3839-byte A-MSDU with its headers needs more
 * than the 2312 bytes of a command or event on the control port. */
static void TestLargeDataPort(void)
{
    MRVL_ADAPTER A;

    Reset(&A, 1);
    Ready(1, 4 + 19 + 3839);
    Ready(2, 200);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(Reads == 1);
    CHECK(ReadLength[0] == 4096 + 256);
    CHECK(DataCount == 2);
    CHECK(DataPort[0] == 1 && DataLength[0] == 4096);

    Reset(&A, 1);
    Ready(1, 4096);
    CHECK(Drain(&A) == STATUS_SUCCESS);
    CHECK(DataCount == 1 && DataLength[0] == 4096);

    Reset(&A, 1);
    Ready(1, 4097);
    CHECK(Drain(&A) == STATUS_DEVICE_PROTOCOL_ERROR);
    CHECK(Reads == 0 && DataCount == 0);

    Reset(&A, 1);
    Ready(MRVL_CTRL_PORT, MRVL_FW_UPLD_SIZE + 1);
    PortType[MRVL_CTRL_PORT] = MRVL_SDIO_TYPE_EVENT;
    CHECK(Drain(&A) == STATUS_DEVICE_PROTOCOL_ERROR);
    CHECK(Reads == 0 && EventCount == 0);
}

static void TestAggrHelpers(void)
{
    MRVL_RX_AGGR G;
    ULONG i;

    MrvlRxAggrReset(&G);
    CHECK(G.Count == 0 && G.PortBits == 0 && G.Length == 0);
    CHECK(MrvlRxAggrAdd(&G, 3, 512));
    CHECK(G.StartPort == 3 && G.PortBits == 1 && G.Length == 512);
    CHECK(MrvlRxAggrAddress(&G, IO_PORT) == IO_PORT + 3);
    CHECK(!MrvlRxAggrAdd(&G, 3, 256));
    CHECK(!MrvlRxAggrAdd(&G, 2, 256));
    CHECK(MrvlRxAggrAdd(&G, 5, 256));
    CHECK(G.PortBits == 0x5 && G.Count == 2 && G.Length == 768);
    CHECK(!MrvlRxAggrAdd(&G, 4, 256));
    CHECK(!MrvlRxAggrAdd(&G, 11, 256));
    CHECK(MrvlRxAggrAdd(&G, 10, 256));
    CHECK(G.PortBits == 0x85);
    CHECK(MrvlRxAggrAddress(&G, IO_PORT) == (IO_PORT | MRVL_MPA_ADDR_BASE | (0x85 << 4)) + 3);

    MrvlRxAggrReset(&G);
    CHECK(MrvlRxAggrAdd(&G, 1, MRVL_RX_AGGR_BUFFER_SIZE - 256));
    CHECK(!MrvlRxAggrAdd(&G, 2, 512));
    CHECK(MrvlRxAggrAdd(&G, 2, 256));
    CHECK(G.Length == MRVL_RX_AGGR_BUFFER_SIZE);
    CHECK(!MrvlRxAggrAdd(&G, 3, 256));

    MrvlRxAggrReset(&G);
    for (i = 1; i <= MRVL_RX_AGGR_MAX_PACKETS; i++)
    {
        CHECK(MrvlRxAggrAdd(&G, i, 256));
    }
    CHECK(G.Count == MRVL_RX_AGGR_MAX_PACKETS);
    CHECK(!MrvlRxAggrAdd(&G, 9, 256));
    CHECK(G.Lengths[MRVL_RX_AGGR_MAX_PACKETS - 1] == 256);
}

int main(void)
{
    TestAggrHelpers();
    TestThreeInOneRead();
    TestSingleUsesPlainPort();
    TestControlFirstThenAggregate();
    TestWrapSkipsControlPort();
    TestPacketLimit();
    TestBufferLimit();
    TestPortSpan();
    TestReadFailure();
    TestNonDataDropped();
    TestUnalignedIoPortReadsSingly();
    TestLargeDataPort();
    printf("mrvlwifi rx: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
