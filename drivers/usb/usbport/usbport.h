/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort declarations
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <ntstrsafe.h>
#include <windef.h>
#include <wdmguid.h>
#include <stdio.h>

#include <usb.h>
#include <usbioctl.h>
#include <usbuser.h>
#include <hubbusif.h>
#include <usbbusif.h>
#include <usbdlib.h>
#include <drivers/usbport/usbmport.h>
#include <libernt/drivers/dumpstor.h>
#include <libernt/drivers/usbcapability.h>

/* usbdi.h, which comes with hubbusif.h, turns the flag of a transfer into a macro with a parameter */
#undef USBD_TRANSFER_DIRECTION
#define USBD_TRANSFER_DIRECTION USBD_TRANSFER_DIRECTION_IN

#define USB_PORT_TAG             'pbsu'
#define USBPORT_DUMP_CONTEXT_TAG 'pDsU'

/* Times: of the timer and of a control request in ms (USB 2.0, 9.2.6.4), of the wait for the other controllers in 100 ns */
#define USBPORT_TIMER_PERIOD             500
#define USBPORT_CONTROL_TRANSFER_TIMEOUT 5000
#define USBPORT_COMPANION_WAIT_TIMEOUT   (30ULL * 1000 * 1000 * 10)

#define USBPORT_DUMP_MAX_TRANSFER 0x100000

/* The hub address in the endpoint properties behind the translator of a root hub */
#define USBPORT_INTEGRATED_TT_HUB_ADDRESS 0

/* The high bit closes the gate, the low bits count who is inside */
#define USBPORT_ISR_DPC_RUNDOWN_STOPPING ((LONG)0x80000000)

/* The programming interfaces that the PCI specification has for USB controllers */
enum
{
    USBPORT_PCI_UHCI = 0x00,
    USBPORT_PCI_OHCI = 0x10,
    USBPORT_PCI_EHCI = 0x20
};

/* The first parameter of BUGCODE_USB_DRIVER */
enum
{
    USBPORT_BUGCODE_INTERNAL_ERROR = 1,
    USBPORT_BUGCODE_DOUBLE_SUBMIT = 2,
    USBPORT_BUGCODE_MINIPORT = 3,
    USBPORT_BUGCODE_IRP_PENDING = 4,
    USBPORT_BUGCODE_ASSERTION = 7
};

/* USBPORT_InvalidateEndpointHandler: who visits the endpoint */
enum
{
    USBPORT_VISIT_BY_NOBODY,
    USBPORT_VISIT_BY_THREAD,
    USBPORT_VISIT_BY_DPC,
    USBPORT_VISIT_AT_NEXT_FRAME
};

/* USBPORT_TRANSFER.Direction, 0 without data */
enum
{
    USBPORT_FROM_DEVICE = 1,
    USBPORT_TO_DEVICE
};

/* USBPORT_CONTROLLER.HcWakeState */
enum
{
    USBPORT_HC_WAKE_IDLE,
    USBPORT_HC_WAKE_ARMED,
    USBPORT_HC_WAKE_CANCELLING,
    USBPORT_HC_WAKE_SENT,     /* passed down, the IRP can be cancelled */
    USBPORT_HC_WAKE_STOPPING, /* IoCancelIrp is called for it */
    USBPORT_HC_WAKE_HELD      /* it ended meanwhile, whoever cancels completes it */
};

/* USBPORT_PNP_OBJECT.PnpStateFlags */
#define USBPORT_PNP_NEW     (1u << 0)
#define USBPORT_PNP_STARTED (1u << 1)
#define USBPORT_PNP_FAILED  (1u << 2)
#define USBPORT_PNP_STOPPED (1u << 3)

/* USBPORT_CONTROLLER.Flags. What the controller is able to do */
#define USBPORT_HC_COMPANION        (1u << 0)
#define USBPORT_HC_POLLED           (1u << 1)
#define USBPORT_HC_MAY_IDLE         (1u << 2)
#define USBPORT_HC_CAN_WAKE         (1u << 3)
#define USBPORT_HC_USED_BY_FIRMWARE (1u << 4) /* before the driver came */
/* What has been set up for it */
#define USBPORT_HC_LISTED              (1u << 8)
#define USBPORT_HC_HAS_DOS_NAME        (1u << 9)
#define USBPORT_HC_INTERRUPT_CONNECTED (1u << 10)
#define USBPORT_HC_DIAGNOSTICS         (1u << 11)
/* What it is doing */
#define USBPORT_HC_STARTED       (1u << 16)
#define USBPORT_HC_SUSPENDED     (1u << 17)
#define USBPORT_HC_INTERRUPTS_ON (1u << 18)
#define USBPORT_HC_PORTS_POWERED (1u << 19) /* and each one belongs to this controller or to its companion */
#define USBPORT_HC_HUB_WAITS     (1u << 20) /* until that is so */
#define USBPORT_HC_THREAD_ENDS   (1u << 21)

/* USBPORT_CONTROLLER.MiniPortFlags */
#define USBPORT_MPFLAG_INTERRUPTS_ENABLED (1u << 0)
#define USBPORT_MPFLAG_SUSPENDED          (1u << 1)

/* USBPORT_CONTROLLER.TimerFlags */
#define USBPORT_TIMER_RUNS          (1u << 0)
#define USBPORT_TIMER_IDLE_QUEUED   (1u << 1)
#define USBPORT_TIMER_HC_SUSPENDED  (1u << 2)
#define USBPORT_TIMER_HC_RESUMES    (1u << 3)
#define USBPORT_TIMER_HUB_SUSPENDED (1u << 4)
#define USBPORT_TIMER_WAKES         (1u << 5)

/* USBPORT_DEVICE.Flags */
#define USBPORT_DEVICE_REMOVED  (1u << 0)
#define USBPORT_DEVICE_ROOT_HUB (1u << 1)
#define USBPORT_DEVICE_USB2_HUB (1u << 2)

/* USBPORT_PIPE.Flags */
#define USBPORT_PIPE_CLOSED       (1u << 0)
#define USBPORT_PIPE_NO_BANDWIDTH (1u << 1) /* its largest packet has no bytes */

/* USBPORT_ENDPOINT.Flags */
#define USBPORT_ENDPOINT_DMA         (1u << 0)
#define USBPORT_ENDPOINT_HUB_CONTROL (1u << 1)
#define USBPORT_ENDPOINT_OPENED      (1u << 2)
#define USBPORT_ENDPOINT_IS_CLOSED   (1u << 3)
#define USBPORT_ENDPOINT_LOST        (1u << 4) /* the controller knows nothing of it any more */
#define USBPORT_ENDPOINT_ABORTING    (1u << 5)
#define USBPORT_ENDPOINT_DRAINED     (1u << 6) /* the next isochronous transfer starts anew */
#define USBPORT_ENDPOINT_REVISIT     (1u << 7) /* somebody found the endpoint locked and has to come again */
#define USBPORT_ENDPOINT_TT_BUFFER   (1u << 8) /* the translator holds a transaction of a transfer that was taken back */

/* USBPORT_TRANSFER.Flags. What the transfer is */
#define USBPORT_TRANSFER_ISO    (1u << 0)
#define USBPORT_TRANSFER_PARENT (1u << 1)
#define USBPORT_TRANSFER_PART   (1u << 2)
#define USBPORT_TRANSFER_DUMP   (1u << 3)
/* How far it is */
#define USBPORT_TRANSFER_MAP_QUEUED    (1u << 8) /* TransferLink is on MapTransferList, guarded by MapTransferSpinLock */
#define USBPORT_TRANSFER_MAPPED        (1u << 9)
#define USBPORT_TRANSFER_SUBMITTED     (1u << 10)
#define USBPORT_TRANSFER_COMPLETED_BIT 11
#define USBPORT_TRANSFER_COMPLETED     (1u << USBPORT_TRANSFER_COMPLETED_BIT)
/* Why it ends early */
#define USBPORT_TRANSFER_CANCELLED   (1u << 16)
#define USBPORT_TRANSFER_ABORTED     (1u << 17)
#define USBPORT_TRANSFER_TIMED_OUT   (1u << 18)
#define USBPORT_TRANSFER_DEVICE_GONE (1u << 19)

/* The UsbdFlags of an URB: what the driver has to give back with it. Drivers send URBs whose field was never set to 0 */
#define USBPORT_URB_OWN_MDL      0x00000002
#define USBPORT_URB_HAS_TRANSFER 0x00000020
#define USBPORT_URB_LOCKED_MDL   0x00000080 /* the pages of the MDL that came with the URB */

#if defined(_MSC_VER)
#define USBPORT_RETURN_ADDRESS() _ReturnAddress()
#else
#define USBPORT_RETURN_ADDRESS() __builtin_return_address(0)
#endif

#if DBG
#define USBPORT_LOG_IRQL(Tag) DPRINT("%s (IRQL=%lu)\n", Tag, (ULONG)KeGetCurrentIrql())
#define USBPORT_ASSERT_PASSIVE(Tag) \
    do \
    { \
        if (KeGetCurrentIrql() > PASSIVE_LEVEL) \
            DPRINT1("%s needs PASSIVE_LEVEL, not %lu\n", Tag, (ULONG)KeGetCurrentIrql()); \
        ASSERT(KeGetCurrentIrql() <= PASSIVE_LEVEL); \
    } while (0)
#else
#define USBPORT_LOG_IRQL(Tag) ((void)0)
#define USBPORT_ASSERT_PASSIVE(Tag) ((void)0)
#endif

#include "porttypes.h"
#include "ttbudget.h"
#include "portfuncs.h"
#include "helpers.h"
