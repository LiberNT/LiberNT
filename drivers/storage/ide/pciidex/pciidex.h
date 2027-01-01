/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Common header: the devices of the driver and the parts that all its files use
 * COPYRIGHT:   Copyright 2005 Hervé Poussineau <hpoussin@reactos.org>
 *              Copyright 2023 Dmitry Borisov <di.sean@protonmail.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

/* wdmguid.h only defines its GUIDs where initguid.h comes first */
#include <ntddk.h>
#include <initguid.h>
#include <wdmguid.h>
#include <ntintsafe.h>
#include <ntstrsafe.h>
#include <debug/driverdbg.h>

/* ata_shared.h is made of the types of the three before it */
#include <ata.h>
#include <ide.h>
#include <scsi.h>
#include <libernt/drivers/ata/ata_shared.h>
#include <libernt/drivers/ata/ata_user.h>

#include "debug.h"

#define TAG_PCIIDEX             ((ULONG)'XedI')

/* The period of the timer that resets and polls a channel */
#define PORT_TIMER_TICK_MS      10

/* Constant tables that only pageable code reads */
#ifdef _MSC_VER
#pragma section("PAGECONS", read)
#endif
#define PAGED_TABLE             DATA_SEG("PAGECONS")
#define PCIIDEX_PAGED_DATA      PAGED_TABLE

/* Checked by a debug build, taken for granted by the optimizer of a release build */
#define ASSUME(Condition)       do { ASSERT(Condition); __assume(Condition); } while (0)

FORCEINLINE
BOOLEAN
IsPowerOfTwo(
    _In_ ULONG Value)
{
    return Value && !(Value & (Value - 1));
}

FORCEINLINE
ULONG
CountSetBits(
    _In_ ULONG Value)
{
    ULONG Count;

    for (Count = 0; Value; ++Count)
        Value &= Value - 1;

    return Count;
}

#include "atactrl.h"
#include "atachan.h"

/* DEVICES ********************************************************************/

#define DO_IS_FDO               0x80000000

/* Both kinds of devices start with this part. The dispatch routines tell them apart by the flag */
typedef struct PCIIDEX_COMMON COMMON_DEVICE_EXTENSION, *PCOMMON_DEVICE_EXTENSION;
struct PCIIDEX_COMMON
{
    PDEVICE_OBJECT Self;
    ULONG Flags;                            /* DO_IS_FDO: a controller */

    /* A controller has the next device of its stack here, a channel the extension of its controller */
    union { PDEVICE_OBJECT LowerDeviceObject; PVOID FdoExt; };

    /* Taken by each request, so that the device stays until the last one has ended */
    IO_REMOVE_LOCK Users;

    /* How many files of each kind the device has below it, changed by interlocked operations */
    LONG volatile PageFiles, HibernateFiles, DumpFiles;
};

#define IS_FDO(DeviceExtension)     (!!(((PCOMMON_DEVICE_EXTENSION)(DeviceExtension))->Flags & DO_IS_FDO))

typedef struct PCIIDEX_CONTROLLER_DEVICE FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
struct PCIIDEX_CONTROLLER_DEVICE
{
    struct PCIIDEX_COMMON Common;

    ATA_CONTROLLER Controller;
    ULONG ControllerNumber;
    PDEVICE_OBJECT Pdo;
    PDRIVER_OBJECT DriverObject;

    /* The channel devices */
    FAST_MUTEX ChannelsMutex;
    _Guarded_by_(ChannelsMutex) LIST_ENTRY PdoListHead;

    /* A miniport driver has its own data behind the extension */
    IDE_CONTROLLER_PROPERTIES Properties;
    PVOID MiniControllerExtension[];
};

typedef struct PCIIDEX_CHANNEL_DEVICE PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;
struct PCIIDEX_CHANNEL_DEVICE
{
    struct PCIIDEX_COMMON Common;

    LIST_ENTRY Link;
    ULONG Channel;

    /* NULL while the controller is stopped */
    struct _CHANNEL_DATA_COMMON *ChanData;

    /* The firmware has turned the channel off. Once the PnP manager knows, the next remove deletes the device */
    BOOLEAN IsGone;
    BOOLEAN IsReportedGone;
};

/* What a miniport driver has passed to PciIdeXInitialize */
typedef struct _PCIIDEX_DRIVER_EXTENSION
{
    ULONG MiniControllerExtensionSize;
    PCONTROLLER_PROPERTIES HwGetControllerProperties;
} PCIIDEX_DRIVER_EXTENSION, *PPCIIDEX_DRIVER_EXTENSION;

/* DISPATCH ROUTINES **********************************************************/

CODE_SEG("PAGE") DRIVER_INITIALIZE DriverEntry;
CODE_SEG("PAGE") DRIVER_ADD_DEVICE PciIdeXAddDevice;
CODE_SEG("PAGE") DRIVER_UNLOAD PciIdeXUnloadDriver;

_Dispatch_type_(IRP_MJ_PNP) CODE_SEG("PAGE") DRIVER_DISPATCH_PAGED PciIdeXDispatchPnp;
_Dispatch_type_(IRP_MJ_POWER) DRIVER_DISPATCH_RAISED PciIdeXDispatchPower;
_Dispatch_type_(IRP_MJ_SYSTEM_CONTROL) CODE_SEG("PAGE") DRIVER_DISPATCH_PAGED PciIdeXDispatchWmi;

IO_COMPLETION_ROUTINE PciIdeXPdoCompletionRoutine;

/* The driver that finds ISA controllers starts and removes them with these */
CODE_SEG("PAGE") CONTROLLER_PNP_START_DEVICE PciIdeXFdoStartDevice;
CODE_SEG("PAGE") CONTROLLER_PNP_REMOVE_DEVICE PciIdeXFdoRemoveDevice;

/* controller.c */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXPassDown(
    _In_ PDEVICE_OBJECT LowerDeviceObject,
    _Inout_ PIRP Irp);

/* PNP REQUESTS OF BOTH KINDS OF DEVICES **************************************/

typedef NTSTATUS
PCIIDEX_PNP_HANDLER(
    _In_ PCOMMON_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp);

CODE_SEG("PAGE") PCIIDEX_PNP_HANDLER PciIdeXPnpQueryDeviceUsageNotification;
CODE_SEG("PAGE") PCIIDEX_PNP_HANDLER PciIdeXPnpQueryPnpDeviceState;

/* Sends the request of a channel to its controller too. The capabilities are for a request that asks for them */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXPnpRepeatRequest(
    _In_ PCOMMON_DEVICE_EXTENSION DeviceExtension,
    _In_ PIRP Irp,
    _In_opt_ PDEVICE_CAPABILITIES Capabilities);

/* FIRMWARE *******************************************************************/

/* _GTM and _STM of a channel */
BOOLEAN
AtaAcpiGetTimingMode(
    _In_ PDEVICE_OBJECT Channel,
    _Out_ PIDE_ACPI_TIMING_MODE_BLOCK Timings);

NTSTATUS
AtaAcpiSetTimingMode(
    _In_ PDEVICE_OBJECT Channel,
    _In_ PIDE_ACPI_TIMING_MODE_BLOCK Timings,
    _In_opt_ PIDENTIFY_DEVICE_DATA FirstDrive,
    _In_opt_ PIDENTIFY_DEVICE_DATA SecondDrive);

/* _SDD and _GTF of a drive */
CODE_SEG("PAGE")
VOID
AtaAcpiSetDeviceData(
    _In_ PDEVICE_OBJECT Drive,
    _In_ PIDENTIFY_DEVICE_DATA IdentifyData);

CODE_SEG("PAGE")
PVOID
AtaAcpiGetTaskFile(
    _In_ PDEVICE_OBJECT Drive);

/* What the miniport driver of the controller says about a channel */
CODE_SEG("PAGE")
IDE_CHANNEL_STATE
PciIdeXChannelState(
    _In_ PFDO_DEVICE_EXTENSION Controller,
    _In_ ULONG Channel);

/* 0 unless the system runs in a safe mode */
extern NTSYSAPI ULONG InitSafeBootMode;
