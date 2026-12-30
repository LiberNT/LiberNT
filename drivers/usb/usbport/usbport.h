/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort declarations
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ntifs.h>
#include <windef.h>
#include <stdio.h>
#include <wdmguid.h>
#include <ntstrsafe.h>
#include <usb.h>
#include <usbioctl.h>
#include <hubbusif.h>
#include <usbbusif.h>
#include <usbdlib.h>
#include <usbuser.h>
#include <drivers/usbport/usbmport.h>
#include <libernt/drivers/dumpstor.h>
#include <libernt/drivers/usbcapability.h>

#define USB_PORT_TAG 'pbsu'
#define USBPORT_DUMP_CONTEXT_TAG 'pDsU'

/* hubbusif.h includes usbdi.h, which makes a macro with a parameter of it */
#ifdef USBD_TRANSFER_DIRECTION
#undef USBD_TRANSFER_DIRECTION
#define USBD_TRANSFER_DIRECTION 0x00000001
#endif

#define PCI_INTERFACE_USB_ID_UHCI 0x00
#define PCI_INTERFACE_USB_ID_OHCI 0x10
#define PCI_INTERFACE_USB_ID_EHCI 0x20

#define URB_FUNCTION_MAX 0x38

#define USBPORT_RECIPIENT_PORT BMREQUEST_TO_OTHER

#define FEATURE_PORT_ENABLE         1
#define FEATURE_PORT_SUSPEND        2
#define FEATURE_PORT_RESET          4
#define FEATURE_PORT_POWER          8
#define FEATURE_C_PORT_CONNECTION   16
#define FEATURE_C_PORT_ENABLE       17
#define FEATURE_C_PORT_SUSPEND      18
#define FEATURE_C_PORT_OVER_CURRENT 19
#define FEATURE_C_PORT_RESET        20

#define FEATURE_C_HUB_LOCAL_POWER   0
#define FEATURE_C_HUB_OVER_CURRENT  1

/* USBPORT_InvalidateEndpointHandler: who visits the endpoint */
#define INVALIDATE_ENDPOINT_ONLY          0
#define INVALIDATE_ENDPOINT_WORKER_THREAD 1
#define INVALIDATE_ENDPOINT_WORKER_DPC    2
#define INVALIDATE_ENDPOINT_INT_NEXT_SOF  3

#define USBPORT_DMA_DIRECTION_FROM_DEVICE 1
#define USBPORT_DMA_DIRECTION_TO_DEVICE   2

/* USB 2.0, 9.2.6.4: a control request with a data stage ends within 5 seconds */
#define USBPORT_CONTROL_TRANSFER_TIMEOUT    5000
#define USBPORT_COMPANION_WAIT_TIMEOUT      (30ULL * 1000 * 1000 * 10)
#define USBPORT_DEFAULT_ISOCH_PATH_DELAY_MS 1
#define USBPORT_DUMP_MAX_TRANSFER           0x100000

/* The hub address in the endpoint properties behind the translator of a root hub */
#define USBPORT_INTEGRATED_TT_HUB_ADDRESS 0

/* The high bit closes the gate, the low bits count who is inside */
#define USBPORT_ISR_DPC_RUNDOWN_STOPPING  ((LONG)0x80000000)
#define USBPORT_TT_CLEAR_RUNDOWN_STOPPING ((LONG)0x80000000)

/* USBPORT_DEVICE_EXTENSION.Flags */
#define USBPORT_FLAG_INT_CONNECTED      0x00000001
#define USBPORT_FLAG_HC_STARTED         0x00000002
#define USBPORT_FLAG_HC_POLLING         0x00000004
#define USBPORT_FLAG_WORKER_THREAD_ON   0x00000008
#define USBPORT_FLAG_WORKER_THREAD_EXIT 0x00000010
#define USBPORT_FLAG_HC_SUSPEND         0x00000100
#define USBPORT_FLAG_INTERRUPT_ENABLED  0x00000400
#define USBPORT_FLAG_SELECTIVE_SUSPEND  0x00000800
#define USBPORT_FLAG_DOS_SYMBOLIC_NAME  0x00010000
#define USBPORT_FLAG_LEGACY_SUPPORT     0x00080000
#define USBPORT_FLAG_HC_WAKE_SUPPORT    0x00200000
#define USBPORT_FLAG_DIAGNOSTIC_MODE    0x00800000
#define USBPORT_FLAG_COMPANION_HC       0x01000000
#define USBPORT_FLAG_REGISTERED_FDO     0x02000000
#define USBPORT_FLAG_NO_HACTION         0x04000000
#define USBPORT_FLAG_BIOS_DISABLE_SS    0x08000000
#define USBPORT_FLAG_PWR_AND_CHIRP_LOCK 0x10000000
#define USBPORT_FLAG_RH_STOPPED         0x20000000
#define USBPORT_FLAG_POWER_AND_CHIRP_OK 0x40000000
#define USBPORT_FLAG_RH_INIT_CALLBACK   0x80000000

/* USBPORT_DEVICE_EXTENSION.MiniPortFlags */
#define USBPORT_MPFLAG_INTERRUPTS_ENABLED 0x00000001
#define USBPORT_MPFLAG_SUSPENDED          0x00000002

/* USBPORT_DEVICE_EXTENSION.TimerFlags */
#define USBPORT_TMFLAG_TIMER_QUEUED      0x00000001
#define USBPORT_TMFLAG_HC_SUSPENDED      0x00000002
#define USBPORT_TMFLAG_HC_RESUME         0x00000004
#define USBPORT_TMFLAG_RH_SUSPENDED      0x00000008
#define USBPORT_TMFLAG_WAKE              0x00000020
#define USBPORT_TMFLAG_IDLE_QUEUEITEM_ON 0x00000040

/* USBPORT_DEVICE_EXTENSION.HcWakeState */
#define USBPORT_HC_WAKE_IDLE       0
#define USBPORT_HC_WAKE_ARMED      1
#define USBPORT_HC_WAKE_CANCELLING 2
#define USBPORT_HC_WAKE_SENT       3 /* passed down, the IRP can be cancelled */
#define USBPORT_HC_WAKE_STOPPING   4 /* IoCancelIrp is called for it */
#define USBPORT_HC_WAKE_HELD       5 /* it ended meanwhile, whoever cancels completes it */

/* USBPORT_COMMON_DEVICE_EXTENSION.PnpStateFlags */
#define USBPORT_PNP_STATE_NOT_INIT 0x00000001
#define USBPORT_PNP_STATE_STARTED  0x00000002
#define USBPORT_PNP_STATE_FAILED   0x00000004
#define USBPORT_PNP_STATE_STOPPED  0x00000008

/* USBPORT_DEVICE_HANDLE.Flags */
#define DEVICE_HANDLE_FLAG_ROOTHUB 0x00000002
#define DEVICE_HANDLE_FLAG_REMOVED 0x00000008
#define DEVICE_HANDLE_FLAG_USB2HUB 0x00000010

/* USBPORT_PIPE_HANDLE.Flags */
#define PIPE_HANDLE_FLAG_CLOSED           0x00000001
#define PIPE_HANDLE_FLAG_NULL_PACKET_SIZE 0x00000002

/* USBPORT_ENDPOINT.Flags */
#define ENDPOINT_FLAG_DMA_TYPE      0x00000001
#define ENDPOINT_FLAG_ROOTHUB_EP0   0x00000002
#define ENDPOINT_FLAG_NUKE          0x00000008
#define ENDPOINT_FLAG_QUEUENE_EMPTY 0x00000010
#define ENDPOINT_FLAG_ABORTING      0x00000020
#define ENDPOINT_FLAG_IDLE          0x00000100
#define ENDPOINT_FLAG_OPENED        0x00000200
#define ENDPOINT_FLAG_CLOSED        0x00000400
#define ENDPOINT_FLAG_VISIT         0x00000800 /* somebody found the endpoint locked and has to come again */

/* The UsbdFlags of an URB */
#define USBD_FLAG_ALLOCATED_MDL      0x00000002
#define USBD_FLAG_NOT_ISO_TRANSFER   0x00000010
#define USBD_FLAG_ALLOCATED_TRANSFER 0x00000020

/* USBPORT_TRANSFER.Flags */
#define TRANSFER_FLAG_CANCELED      0x00000001
#define TRANSFER_FLAG_DMA_MAPPED    0x00000002
#define TRANSFER_FLAG_HIGH_SPEED    0x00000004
#define TRANSFER_FLAG_SUBMITED      0x00000008
#define TRANSFER_FLAG_ABORTED       0x00000010
#define TRANSFER_FLAG_ISO           0x00000020
#define TRANSFER_FLAG_DEVICE_GONE   0x00000080
#define TRANSFER_FLAG_SPLITED       0x00000100
#define TRANSFER_FLAG_COMPLETED     0x00000200
#define TRANSFER_FLAG_COMPLETED_BIT 9
#define TRANSFER_FLAG_PARENT        0x00000400
#define TRANSFER_FLAG_BOUNCE        0x00000800
#define TRANSFER_FLAG_REUSABLE      0x00001000
#define TRANSFER_FLAG_ALLOCATED_MDL 0x00002000
#define TRANSFER_FLAG_DUMP          0x00004000
#define TRANSFER_FLAG_TIMED_OUT     0x00008000
#define TRANSFER_FLAG_MAP_QUEUED    0x00010000 /* TransferLink is on MapTransferList, guarded by MapTransferSpinLock */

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

PVOID USBPORT_AllocPoolWithTagDbg(_In_ POOL_TYPE PoolType, _In_ SIZE_T NumberOfBytes, _In_ ULONG Tag, _In_ PCSTR File, _In_ ULONG Line);
VOID USBPORT_FreePoolWithTagDbg(_In_ PVOID P, _In_ ULONG Tag, _In_ PCSTR File, _In_ ULONG Line);

#define ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag) \
    USBPORT_AllocPoolWithTagDbg((PoolType), (NumberOfBytes), (Tag), __FILE__, __LINE__)
#define ExFreePoolWithTag(P, Tag) \
    USBPORT_FreePoolWithTagDbg((P), (Tag), __FILE__, __LINE__)
#else
#define USBPORT_LOG_IRQL(Tag) ((void)0)
#define USBPORT_ASSERT_PASSIVE(Tag) ((void)0)
#endif

#include "porttypes.h"
#include "ttbudget.h"
#include "portfuncs.h"
