#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A half-duplex miniport's HwStartIo and HwResetBus run under the interrupt lock
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
port = pathlib.Path(args.root) / 'drivers/storage/port/storport'


def extract(file, pattern, name, optional=False):
    source = (port / file).read_text().replace('\r\n', '\n')
    match = re.search(pattern, source)
    if not match and optional:
        return ''
    if not match:
        raise RuntimeError(name + ' not found in ' + file)
    return match.group(0) + '\n'


functions = ''
for name in ('PortStartIoSerialized', 'PortHalfDuplex'):
    functions += extract('precomp.h', r'(?ms)^FORCEINLINE\nBOOLEAN\n' + name + r'\(.*?^\}\n', name, True)
functions += extract('miniport.c', r'(?ms)^BOOLEAN\nMiniportStartIo\(.*?^\}\n', 'MiniportStartIo')
functions += extract('fdo.c', r'(?ms)^static\nBOOLEAN\nPortFdoResetBus\(.*?^\}\n', 'PortFdoResetBus')

fixture = r'''
#include <stdio.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PKIRQL, *PBOOLEAN;
typedef unsigned int ULONG;
typedef long long LONG64;
typedef void VOID, *PVOID;
typedef unsigned long long KSPIN_LOCK, EX_SPIN_LOCK;
#define TRUE 1
#define FALSE 0
#define NULL ((void *)0)
#define FORCEINLINE static inline
#define _In_
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define DIRQL 9
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
typedef enum { StorSynchronizeHalfDuplex, StorSynchronizeFullDuplex } STOR_SYNCHRONIZATION_MODEL;
typedef enum { InvalidLock, DpcLock, StartIoLock, InterruptLock } STOR_SPINLOCK;
typedef struct { STOR_SPINLOCK Lock; KIRQL OldIrql; } STOR_LOCK_HANDLE, *PSTOR_LOCK_HANDLE;
typedef struct { UCHAR Function; ULONG Length; UCHAR SrbStatus; } SCSI_REQUEST_BLOCK, *PSCSI_REQUEST_BLOCK;
typedef struct { PVOID HwDeviceExtension; } MINIPORT_EXTENSION;
typedef struct
{
    BOOLEAN (*HwStartIo)(PVOID, PSCSI_REQUEST_BLOCK);
    BOOLEAN (*HwResetBus)(PVOID, ULONG);
} HW_INITIALIZATION_DATA;
typedef struct
{
    BOOLEAN VirtualDevice;
    STOR_SYNCHRONIZATION_MODEL SynchronizationModel;
} PORT_CONFIGURATION_INFORMATION;
struct _FDO_DEVICE_EXTENSION;
typedef struct
{
    struct _FDO_DEVICE_EXTENSION *DeviceExtension;
    HW_INITIALIZATION_DATA *InitData;
    MINIPORT_EXTENSION *MiniportExtension;
    PORT_CONFIGURATION_INFORMATION PortConfig;
} MINIPORT, *PMINIPORT;
typedef struct _FDO_DEVICE_EXTENSION
{
    BOOLEAN DumpMode;
    ULONG PerfConcurrentChannels;
    BOOLEAN ResetActive;
    BOOLEAN BusResetActive;
    ULONG ResetPathId;
    KSPIN_LOCK RequestHoldLock;
    EX_SPIN_LOCK ChannelLock;
    MINIPORT Miniport;
} FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;

static KIRQL Irql;
static int Failures, StartIoHeld, InterruptHeld, ChannelHeld, Calls;
static int SawStartIo, SawInterrupt;
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); Failures++; } } while (0)
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeRaiseIrql(KIRQL New, PKIRQL Old) { ASSERT(New >= Irql); *Old = Irql; Irql = New; }
static void KeLowerIrql(KIRQL New) { ASSERT(New <= Irql); Irql = New; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, PKIRQL Old) { ASSERT(!*Lock); *Lock = 1; *Old = Irql; if (Irql < DISPATCH_LEVEL) Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { ASSERT(*Lock); *Lock = 0; Irql = Old; }
static void ExAcquireSpinLockSharedAtDpcLevel(EX_SPIN_LOCK *Lock) { (void)Lock; ASSERT(Irql == DISPATCH_LEVEL); ChannelHeld++; }
static void ExReleaseSpinLockSharedFromDpcLevel(EX_SPIN_LOCK *Lock) { (void)Lock; ChannelHeld--; }
static void ExAcquireSpinLockExclusiveAtDpcLevel(EX_SPIN_LOCK *Lock) { (void)Lock; ASSERT(Irql == DISPATCH_LEVEL); ChannelHeld++; }
static void ExReleaseSpinLockExclusiveFromDpcLevel(EX_SPIN_LOCK *Lock) { (void)Lock; ChannelHeld--; }
static BOOLEAN PortFdoTimeoutsStopped(PFDO_DEVICE_EXTENSION Extension) { (void)Extension; return FALSE; }
static void PortFdoStartRequestIo(PFDO_DEVICE_EXTENSION Extension, PSCSI_REQUEST_BLOCK Srb) { (void)Extension; (void)Srb; ASSERT(StartIoHeld || ChannelHeld); ASSERT(!InterruptHeld); }

static ULONG PortAcquireSpinLock(PFDO_DEVICE_EXTENSION Extension, STOR_SPINLOCK Lock, PVOID Context, PSTOR_LOCK_HANDLE Handle)
{
    (void)Extension; (void)Context;
    Handle->Lock = Lock;
    Handle->OldIrql = Irql;
    if (Lock == StartIoLock)
    {
        ASSERT(!StartIoHeld);
        ASSERT(!InterruptHeld);
        StartIoHeld = 1;
        Irql = DISPATCH_LEVEL;
    }
    else if (Lock == InterruptLock)
    {
        ASSERT(!InterruptHeld);
        InterruptHeld = 1;
        Irql = DIRQL;
    }
    return 0;
}

static void PortReleaseSpinLock(PFDO_DEVICE_EXTENSION Extension, PSTOR_LOCK_HANDLE Handle)
{
    (void)Extension;
    if (Handle->Lock == StartIoLock)
    {
        ASSERT(StartIoHeld);
        ASSERT(!InterruptHeld);
        StartIoHeld = 0;
    }
    else if (Handle->Lock == InterruptLock)
    {
        ASSERT(InterruptHeld);
        InterruptHeld = 0;
    }
    Irql = Handle->OldIrql;
}

static void Record(void)
{
    Calls++;
    SawStartIo = StartIoHeld;
    SawInterrupt = InterruptHeld;
}
static BOOLEAN HwStartIo(PVOID Context, PSCSI_REQUEST_BLOCK Srb) { (void)Context; (void)Srb; Record(); return TRUE; }
static BOOLEAN HwResetBus(PVOID Context, ULONG PathId) { (void)Context; ASSERT(PathId == 3); Record(); return TRUE; }
''' + functions + r'''
static void Setup(PFDO_DEVICE_EXTENSION Extension, HW_INITIALIZATION_DATA *Init, MINIPORT_EXTENSION *Hw,
                  STOR_SYNCHRONIZATION_MODEL Model, BOOLEAN Virtual, ULONG Channels)
{
    Init->HwStartIo = HwStartIo;
    Init->HwResetBus = HwResetBus;
    Extension->DumpMode = FALSE;
    Extension->PerfConcurrentChannels = Channels;
    Extension->ResetActive = TRUE;
    Extension->BusResetActive = FALSE;
    Extension->ResetPathId = 3;
    Extension->RequestHoldLock = 0;
    Extension->Miniport.DeviceExtension = Extension;
    Extension->Miniport.InitData = Init;
    Extension->Miniport.MiniportExtension = Hw;
    Extension->Miniport.PortConfig.VirtualDevice = Virtual;
    Extension->Miniport.PortConfig.SynchronizationModel = Model;
    Calls = SawStartIo = SawInterrupt = 0;
}

static void Run(const char *Case, STOR_SYNCHRONIZATION_MODEL Model, BOOLEAN Virtual, ULONG Channels,
                int StartIoLocked, int InterruptLocked)
{
    FDO_DEVICE_EXTENSION Extension;
    HW_INITIALIZATION_DATA Init;
    MINIPORT_EXTENSION Hw;
    SCSI_REQUEST_BLOCK Srb = { 0 };
    int Before = Failures;

    Setup(&Extension, &Init, &Hw, Model, Virtual, Channels);
    Irql = DISPATCH_LEVEL;
    ASSERT(MiniportStartIo(&Extension.Miniport, &Srb));
    ASSERT(Calls == 1);
    ASSERT(SawStartIo == StartIoLocked);
    ASSERT(SawInterrupt == InterruptLocked);
    ASSERT(Irql == DISPATCH_LEVEL);
    ASSERT(!StartIoHeld && !InterruptHeld && !ChannelHeld);
    ASSERT(MiniportStartIo(&Extension.Miniport, &Srb));
    ASSERT(Calls == 2);
    ASSERT(!StartIoHeld && !InterruptHeld && !ChannelHeld);
    printf("%s, HwStartIo: %s\n", Case, Failures == Before ? "ok" : "FAILED");
}

static void RunReset(const char *Case, STOR_SYNCHRONIZATION_MODEL Model, BOOLEAN Virtual, ULONG Channels,
                     int InterruptLocked)
{
    FDO_DEVICE_EXTENSION Extension;
    HW_INITIALIZATION_DATA Init;
    MINIPORT_EXTENSION Hw;
    int Before = Failures;

    Setup(&Extension, &Init, &Hw, Model, Virtual, Channels);
    Irql = PASSIVE_LEVEL;
    ASSERT(PortFdoResetBus(&Extension));
    ASSERT(Calls == 1);
    ASSERT(SawStartIo == 1);
    ASSERT(SawInterrupt == InterruptLocked);
    ASSERT(Extension.BusResetActive);
    ASSERT(Irql == PASSIVE_LEVEL);
    ASSERT(!StartIoHeld && !InterruptHeld && !ChannelHeld && !Extension.RequestHoldLock);
    printf("%s, HwResetBus: %s\n", Case, Failures == Before ? "ok" : "FAILED");
}

int main(void)
{
    Run("half duplex", StorSynchronizeHalfDuplex, FALSE, 1, 1, 1);
    Run("full duplex", StorSynchronizeFullDuplex, FALSE, 1, 1, 0);
    Run("half duplex, concurrent channels", StorSynchronizeHalfDuplex, FALSE, 2, 0, 0);
    Run("half duplex, virtual miniport", StorSynchronizeHalfDuplex, TRUE, 1, 0, 0);
    RunReset("half duplex", StorSynchronizeHalfDuplex, FALSE, 1, 1);
    RunReset("half duplex, concurrent channels", StorSynchronizeHalfDuplex, FALSE, 2, 1);
    RunReset("half duplex, virtual miniport", StorSynchronizeHalfDuplex, TRUE, 1, 1);
    RunReset("full duplex", StorSynchronizeFullDuplex, FALSE, 1, 0);
    RunReset("full duplex, concurrent channels", StorSynchronizeFullDuplex, FALSE, 2, 0);
    RunReset("full duplex, virtual miniport", StorSynchronizeFullDuplex, TRUE, 1, 0);
    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c_file = pathlib.Path(temp) / 'storport-half-duplex-test.c'
    exe = pathlib.Path(temp) / 'storport-half-duplex-test'
    c_file.write_text(fixture)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wno-unused-function', str(c_file), '-o', str(exe)], check=True)
    sys.exit(subprocess.run([str(exe)]).returncode)
