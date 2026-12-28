/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An SD storage driver succeeds a cancelled remove even when its bus interface cannot be reopened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef SFFP_SD
#include "drivers/storage/class/sffp_sd/sffp_sd.c"
#define EXTENSION SFFP_SD_EXTENSION
#define Pnp SffpSdPnp
#else
#include "drivers/storage/class/sffdisk/sffdisk.c"
#define EXTENSION SFFDISK_DEVICE_EXTENSION
#define Pnp SffdiskPnp
#endif
#include <hostrt.h>

static NTSTATUS OpenStatus, Completed = -1;

static NTSTATUS NTAPI InitializeInterface(PVOID Context, PSDBUS_INTERFACE_PARAMETERS InterfaceParameters)
{
    return STATUS_SUCCESS;
}

static VOID NTAPI InterfaceDereference(PVOID Context)
{
}

NTSTATUS SdBusOpenInterface(PDEVICE_OBJECT Pdo, PSDBUS_INTERFACE_STANDARD InterfaceStandard, USHORT Size, USHORT Version)
{
    InterfaceStandard->InitializeInterface = InitializeInterface;
    InterfaceStandard->InterfaceDereference = InterfaceDereference;
    return OpenStatus;
}

NTSTATUS SdBusSubmitRequest(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet)
{
    return STATUS_SUCCESS;
}

/* The lower drivers complete the IRP at once with the status it carries */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return Irp->IoStatus.Status;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completed = Irp->IoStatus.Status;
}

static NTSTATUS Send(EXTENSION *Extension)
{
    static DEVICE_OBJECT Device, Lower;
    static IO_STACK_LOCATION Stack[3];
    IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    Device.DeviceExtension = Extension;
    Extension->LowerDevice = &Lower;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[2];
    Irp.CurrentLocation = 3;
    Irp.StackCount = 3;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack[2].MajorFunction = IRP_MJ_PNP;
    Stack[2].MinorFunction = IRP_MN_CANCEL_REMOVE_DEVICE;
    Completed = -1;
    return Pnp(&Device, &Irp);
}

int main(void)
{
    static EXTENSION Extension;

#ifndef SFFP_SD
    KeInitializeEvent(&Extension.ChannelAvailable, NotificationEvent, FALSE);
#endif
    Extension.BusRequestsBlocked = TRUE;
    OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(Send(&Extension) == STATUS_SUCCESS, "a cancelled remove whose bus interface cannot be reopened failed");
    HOST_CHECK_MSG(Completed == STATUS_SUCCESS, "a cancelled remove whose bus interface cannot be reopened completed with 0x%08x",
                   Completed);
    HOST_CHECK_MSG(Extension.BusRequestsBlocked && !Extension.InterfaceOpen,
                   "bus requests were let through without a bus interface");
    OpenStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(Send(&Extension) == STATUS_SUCCESS && Completed == STATUS_SUCCESS, "a cancelled remove failed");
    HOST_CHECK_MSG(!Extension.BusRequestsBlocked && Extension.InterfaceOpen,
                   "a cancelled remove did not reopen the bus interface and let bus requests through");
    return HOST_CHECK_DONE();
}
