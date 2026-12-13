#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An abort racing a system DMA transmit completion cancels the FIFO drain, not the released transfer
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'sdk/lib/drivers/wdf/cx/sercx2.c').read_text()

functions = ''
for name in ('SerCx2NonPioAbort', 'SerCx2EvtDmaTransferComplete'):
    match = re.search(r'(?ms)^static\n(?:\w+\n)+' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL: %s not found in sercx2.c' % name)
        sys.exit(1)
    functions += match.group(0) + '\n'

fixture = r'''
#include <stdio.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PKIRQL;
typedef unsigned int ULONG;
typedef int NTSTATUS;
typedef void VOID, *PVOID;
typedef PVOID WDFDEVICE, WDFREQUEST, WDFDMATRANSACTION, WDFCONTEXT, SERCX2SYSTEMDMATRANSMIT, SERCX2SYSTEMDMARECEIVE;
typedef unsigned long long KSPIN_LOCK, *PKSPIN_LOCK;
typedef enum { WdfDmaDirectionReadFromDevice, WdfDmaDirectionWriteToDevice } WDF_DMA_DIRECTION;
typedef enum { DmaComplete, DmaAborted, DmaError, DmaCancelled } DMA_COMPLETION_STATUS;
typedef enum { SerCx2TransactionTypePio, SerCx2TransactionTypeSystemDma, SerCx2TransactionTypeCustom } SERCX2_TRANSACTION_TYPE;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define DPRINT1(...) ((void)0)
static int Failures;
#define ASSERT(x) do { if (!(x)) { printf("FAIL: assertion %s\n", #x); Failures++; } } while (0)
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)

typedef struct
{
    WDFREQUEST Request;
    SERCX2_TRANSACTION_TYPE Type;
    size_t Transferred;
    BOOLEAN Cleaning;
    BOOLEAN Draining;
    NTSTATUS AbortStatus;
    BOOLEAN AbortPending;
} SERCX2_TRANSACTION, *PSERCX2_TRANSACTION;
typedef struct
{
    KSPIN_LOCK Lock;
    SERCX2_TRANSACTION Tx;
    SERCX2_TRANSACTION Rx;
    SERCX2SYSTEMDMATRANSMIT SystemDmaTransmit;
} SERCX2_DEVICE_CONTEXT, *PSERCX2_DEVICE_CONTEXT;
typedef struct
{
    struct
    {
        VOID (*EvtSerCx2SystemDmaTransmitDrainFifo)(SERCX2SYSTEMDMATRANSMIT);
        BOOLEAN (*EvtSerCx2SystemDmaTransmitCancelDrainFifo)(SERCX2SYSTEMDMATRANSMIT);
    } TxConfig;
    WDFDMATRANSACTION Transaction;
} SERCX2_SYSTEM_DMA_CONTEXT, *PSERCX2_SYSTEM_DMA_CONTEXT;

static SERCX2_DEVICE_CONTEXT Device;
static SERCX2_SYSTEM_DMA_CONTEXT Dma;
static int Released, StoppedAfterRelease, Drains, DrainCancels, Finishes, Releases, RaceAt = -1;

static PSERCX2_DEVICE_CONTEXT SerCx2GetDeviceContext(WDFDEVICE Handle) { (void)Handle; return &Device; }
static PSERCX2_SYSTEM_DMA_CONTEXT SerCx2DmaFor(PSERCX2_DEVICE_CONTEXT Context, BOOLEAN Receive) { (void)Context; return Receive ? NULL : &Dma; }
static size_t WdfDmaTransactionGetBytesTransferred(WDFDMATRANSACTION T) { (void)T; return 64; }
static VOID WdfDmaTransactionDmaCompletedFinal(WDFDMATRANSACTION T, size_t Bytes, NTSTATUS *Status) { (void)T; (void)Bytes; *Status = STATUS_SUCCESS; }
static VOID WdfDmaTransactionRelease(WDFDMATRANSACTION T) { (void)T; Released = 1; }
static VOID WdfDmaTransactionStopSystemTransfer(WDFDMATRANSACTION T) { (void)T; StoppedAfterRelease += Released; }
static VOID SerCx2NonPioFinish(PSERCX2_DEVICE_CONTEXT C, PSERCX2_TRANSACTION T, NTSTATUS S, size_t I) { (void)C; (void)T; (void)S; (void)I; Finishes++; }
static VOID DrainFifo(SERCX2SYSTEMDMATRANSMIT O) { (void)O; Drains++; }
static BOOLEAN CancelDrainFifo(SERCX2SYSTEMDMATRANSMIT O) { (void)O; DrainCancels++; return FALSE; }

static VOID SerCx2NonPioAbort(WDFDEVICE, PSERCX2_TRANSACTION, WDFREQUEST, NTSTATUS);
static VOID KeAcquireSpinLock(PKSPIN_LOCK Lock, PKIRQL Old) { ASSERT(!*Lock); *Lock = 1; *Old = 0; }
static VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Old)
{
    (void)Old;
    ASSERT(*Lock);
    *Lock = 0;
    /* another processor times the write out as soon as the completion drops the lock */
    if (Releases++ == RaceAt)
        SerCx2NonPioAbort(&Device, &Device.Tx, NULL, STATUS_IO_TIMEOUT);
}
''' + functions + r'''
int main(void)
{
    static int Request;

    Dma.TxConfig.EvtSerCx2SystemDmaTransmitDrainFifo = DrainFifo;
    Dma.TxConfig.EvtSerCx2SystemDmaTransmitCancelDrainFifo = CancelDrainFifo;
    Dma.Transaction = &Dma;
    Device.SystemDmaTransmit = &Dma;
    Device.Tx.Request = &Request;
    Device.Tx.Type = SerCx2TransactionTypeSystemDma;

    RaceAt = 0;
    SerCx2EvtDmaTransferComplete(&Dma, &Device, &Device.Tx, WdfDmaDirectionWriteToDevice, DmaComplete);
    CHECK(Device.Tx.AbortPending);
    CHECK(StoppedAfterRelease == 0);
    CHECK(DrainCancels == 1);
    CHECK(Drains == 1);
    CHECK(Device.Tx.Draining);
    CHECK(Finishes == 0);
    CHECK(Device.Lock == 0);

    if (Failures)
        return 1;
    printf("sercx2 DMA drain abort: ok\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c = pathlib.Path(temp) / 'sercx2-drain.c'
    exe = pathlib.Path(temp) / 'sercx2-drain'
    c.write_text(fixture)
    subprocess.run([args.cc, '-O1', '-w', str(c), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    sys.exit(1 if result.returncode else 0)
