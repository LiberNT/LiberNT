/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The flags of a USB host controller change only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include <hostatomic.h>
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
#include "drivers/usb/usbport/iface.c"
#include <hostrt.h>

static USBPORT_DEVICE_EXTENSION Extension;

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess,
                                       PHANDLE DevInstRegKey)
{
    *DevInstRegKey = (HANDLE)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data,
                             ULONG DataSize)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

static VOID NTAPI MiniportInterrupts(PVOID MiniPortExtension)
{
}

static VOID Check(const char *Change, ULONG Bit, BOOLEAN Set)
{
    HOST_CHECK_MSG(!!(Extension.Flags & Bit) == Set, "%s left the flags at 0x%X", Change, (unsigned)Extension.Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another context", Change);
    HostAtomicWatch(&Extension.Flags);
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_RHDEVICE_EXTENSION RootHub;
    static DEVICE_OBJECT Fdo, Pdo, Lower;

    Fdo.DeviceExtension = &Extension;
    Pdo.DeviceExtension = &RootHub;
    RootHub.FdoDevice = &Fdo;
    Extension.CommonExtension.LowerPdoDevice = &Lower;
    Extension.MiniPortInterface = &Interface;
    Interface.Packet.EnableInterrupts = MiniportInterrupts;
    Interface.Packet.DisableInterrupts = MiniportInterrupts;
    KeInitializeSpinLock(&Extension.MiniportSpinLock);
    KeInitializeSpinLock(&Extension.MiniportInterruptsSpinLock);
    HostAtomicWatch(&Extension.Flags);

    USBPORT_MiniportInterrupts(&Fdo, TRUE);
    Check("turning the interrupts on", USBPORT_FLAG_INTERRUPT_ENABLED, TRUE);
    USBHI_ControllerSelectiveSuspend(&Pdo, TRUE);
    Check("turning selective suspend on", USBPORT_FLAG_SELECTIVE_SUSPEND, TRUE);
    USBPORT_MiniportInterrupts(&Fdo, FALSE);
    Check("turning the interrupts off", USBPORT_FLAG_INTERRUPT_ENABLED, FALSE);
    USBHI_ControllerSelectiveSuspend(&Pdo, FALSE);
    Check("turning selective suspend off", USBPORT_FLAG_SELECTIVE_SUSPEND, FALSE);
    return HOST_CHECK_DONE();
}
