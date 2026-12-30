/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _STM is evaluated at PASSIVE_LEVEL, before the controller lock is taken for the transfer timings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/chanops.c"
#include <hostrt.h>

ULONG InitSafeBootMode;
static int StmCalls, ModeCalls;
static KIRQL StmIrql, ModeIrql;

NTSTATUS AtaAcpiSetTimingMode(PDEVICE_OBJECT DeviceObject, PIDE_ACPI_TIMING_MODE_BLOCK TimingMode,
                              PIDENTIFY_DEVICE_DATA IdBlock1, PIDENTIFY_DEVICE_DATA IdBlock2)
{
    StmCalls++;
    StmIrql = KeGetCurrentIrql();
    return STATUS_SUCCESS;
}

static VOID SetMode(PATA_CONTROLLER Controller, ULONG Channel, PCHANNEL_DEVICE_CONFIG *DeviceList)
{
    ModeCalls++;
    ModeIrql = KeGetCurrentIrql();
}

int main(void)
{
    static ATA_CONTROLLER Controller;
    static PDO_DEVICE_EXTENSION Pdo;
    static CHANNEL_DATA_PATA Channel;
    static CHANNEL_DEVICE_CONFIG Device;
    PCHANNEL_DEVICE_CONFIG DeviceList[ATA_MAX_DEVICE] = { &Device };

    KeInitializeSpinLock(&Controller.Lock);
    Channel.Controller = &Controller;
    Channel.ChanInfo = CHANNEL_FLAG_HAS_ACPI_GTM;
    Channel.Current.TransferModeSupported = 0x3FF;
    Channel.SetTransferMode = SetMode;
    Channel.PdoExt = &Pdo;
    Device.IsNewDevice = TRUE;
    Device.IsFixedDisk = TRUE;
    Device.SupportedModes = 0x3FF;

    AtaCtrlSetTransferMode(&Channel, DeviceList);
    HOST_CHECK_MSG(StmCalls == 1 && StmIrql == PASSIVE_LEVEL, "_STM was evaluated %d times, at IRQL %u", StmCalls, StmIrql);
    HOST_CHECK_MSG(ModeCalls == 1 && ModeIrql == DISPATCH_LEVEL, "the timings were set %d times, at IRQL %u", ModeCalls,
                   ModeIrql);
    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "the transfer mode left the IRQL at %u", KeGetCurrentIrql());
    return HOST_CHECK_DONE();
}
