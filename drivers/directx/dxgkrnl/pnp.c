/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     PnP dispatch for the dxgkrnl control device object and
 *              child PDO enumeration (monitor/output device objects)
 * COPYRIGHT:   Copyright 2024 LiberNT WDDM Team
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *
 * This file contains:
 *   1. DxgkDispatchPnp / DxgkDispatchPower — handlers for dxgkrnl's own
 *      control device (\Device\DxgKrnl).
 *   2. DxgkpQueryBusRelations — builds DEVICE_RELATIONS for the GPU FDO
 *      by calling DxgkDdiQueryChildRelations on the miniport.
 *   3. DxgkpCreateChildPdo / DxgkpDeleteChildPdo — child PDO lifecycle.
 *   4. DxgkpChildPdoPnpDispatch — PnP IRP handler for child PDOs
 *      (IRP_MN_QUERY_ID, IRP_MN_QUERY_DEVICE_RELATIONS, etc.).
 *
 * Miniport FDO PnP/Power is handled by DxgkpMiniportPnpDispatch /
 * DxgkpMiniportPowerDispatch in adapter.c.
 */

#include "dxgkrnl_private.h"
#include "pnp.h"
#include "vidmm.h"
#include "vidsch.h"
#include "hotplug_work_core.h"
#include "child_core.h"
#include <ntstrsafe.h>
#include <libernt/rddm/rxgkmonitor.h>
#include <acpiioct.h>
#include <libernt/drivers/acpi/acpipci.h>

static CONST GUID DxgkpGuidDevinterfaceBrightness =
    { 0xFDE5BBA4, 0xB3F9, 0x46FB, { 0xBD, 0xAA, 0x07, 0x28, 0xCE, 0x31, 0x00, 0xB4 } };
static CONST GUID DxgkpGuidDevinterfaceBrightness2 =
    { 0x148A3C98, 0x0ECD, 0x465A, { 0xB6, 0x34, 0xB0, 0x5F, 0x19, 0x5F, 0x77, 0x39 } };
static CONST GUID DxgkpGuidDevinterfaceBrightness3 =
    { 0x197A4A6E, 0x0391, 0x4322, { 0x96, 0xEA, 0xC2, 0x76, 0x0F, 0x88, 0x1D, 0x3A } };
static CONST GUID DxgkpGuidChildAcpiInterfaceStandard2 =
    { 0xE8695F63, 0x1831, 0x4870, { 0xA8, 0xCF, 0x9C, 0x2F, 0x03, 0xF9, 0xDC, 0xB5 } };

static NTSTATUS
DxgkpChildQueryAcpiInterface(
    _In_ PDXGK_CHILD_PDO_EXTENSION ChildExt,
    _In_ PIO_STACK_LOCATION Stack)
{
    PDXGKRNL_ADAPTER Adapter = ChildExt->ParentAdapter;
    ACPI_PCI_CHILD_NOTIFY_INTERFACE_INPUT Input;
    ACPI_INTERFACE_STANDARD2 Interface;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    PAGED_CODE();

    if (Stack->Parameters.QueryInterface.Version < 1 ||
        Stack->Parameters.QueryInterface.Size < sizeof(ACPI_INTERFACE_STANDARD2) ||
        Stack->Parameters.QueryInterface.Interface == NULL ||
        Adapter == NULL || Adapter->PhysicalDeviceObject == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (!ExAcquireRundownProtection(&Adapter->RemoveRundownRef))
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(&IoStatus, sizeof(IoStatus));
    Input.Signature = ACPI_PCI_CHILD_NOTIFY_INTERFACE_INPUT_SIGNATURE;
    Input.ChildAcpiUid = ChildExt->Descriptor.AcpiUid;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_QUERY_PCI_CHILD_NOTIFY_INTERFACE,
                                        Adapter->PhysicalDeviceObject,
                                        &Input,
                                        sizeof(Input),
                                        &Interface,
                                        sizeof(Interface),
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Status = IoCallDriver(Adapter->PhysicalDeviceObject, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = IoStatus.Status;
        }
        if (NT_SUCCESS(Status) && IoStatus.Information < sizeof(Interface))
            Status = STATUS_INVALID_BUFFER_SIZE;
        if (NT_SUCCESS(Status))
            RtlCopyMemory(Stack->Parameters.QueryInterface.Interface, &Interface, sizeof(Interface));
    }
    ExReleaseRundownProtection(&Adapter->RemoveRundownRef);

    DXGKRNL_TRACE("DxgkpChildQueryAcpiInterface: ChildUid=%lu AcpiUid=0x%lx -> 0x%08lX\n",
                  ChildExt->Descriptor.ChildUid, ChildExt->Descriptor.AcpiUid, Status);
    return NT_SUCCESS(Status) ? Status : STATUS_NOT_SUPPORTED;
}

typedef struct _DXGKP_POLL_CHILD_SNAPSHOT
{
    ULONG ChildUid;
    DXGK_CHILD_DEVICE_HPD_AWARENESS HpdAwareness;
} DXGKP_POLL_CHILD_SNAPSHOT, *PDXGKP_POLL_CHILD_SNAPSHOT;

typedef struct _DXGKP_POLL_CHILDREN_WORK
{
    PIO_WORKITEM WorkItem;
    PDXGKRNL_ADAPTER Adapter;
    BOOLEAN NonDestructiveOnly;
    BOOLEAN PollInterruptible;
    BOOLEAN DisableModeReset;
} DXGKP_POLL_CHILDREN_WORK, *PDXGKP_POLL_CHILDREN_WORK;

static BOOLEAN
DxgkpChildEligibleForPoll(
    _In_ DXGK_CHILD_DEVICE_HPD_AWARENESS HpdAwareness,
    _In_ BOOLEAN PollInterruptible)
{
    return HpdAwareness == HpdAwarenessPolled || (PollInterruptible && HpdAwareness == HpdAwarenessInterruptible);
}

static NTSTATUS
DxgkpSnapshotChildrenForPoll(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN PollInterruptible,
    _Outptr_result_buffer_maybenull_(*ChildCount) PDXGKP_POLL_CHILD_SNAPSHOT *Children,
    _Out_ PULONG ChildCount)
{
    PDXGKP_POLL_CHILD_SNAPSHOT Snapshot = NULL;
    PLIST_ENTRY Entry;
    LONG64 ExpectedEpoch;
    KIRQL OldIrql;
    NTSTATUS Status;
    ULONG Capacity = 0;
    ULONG Count = 0;

    *Children = NULL;
    *ChildCount = 0;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    ExpectedEpoch = Adapter->ChildEnumerationEpoch;
    Status = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch);
    if (!NT_SUCCESS(Status))
    {
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        return Status;
    }
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Present && Child->EnumerationEpoch == ExpectedEpoch && DxgkpChildEligibleForPoll(Child->Descriptor.ChildCapabilities.HpdAwareness, PollInterruptible))
            ++Capacity;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (Capacity == 0)
        return STATUS_SUCCESS;
    if (Capacity > MAXULONG / sizeof(*Snapshot))
        return STATUS_INTEGER_OVERFLOW;
    Snapshot = ExAllocatePoolWithTag(NonPagedPool, Capacity * sizeof(*Snapshot), TAG_DXGK_RESOURCES);
    if (Snapshot == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    Status = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch);
    if (!NT_SUCCESS(Status))
    {
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        ExFreePoolWithTag(Snapshot, TAG_DXGK_RESOURCES);
        return Status;
    }
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead && Count < Capacity; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->Present || Child->EnumerationEpoch != ExpectedEpoch || !DxgkpChildEligibleForPoll(Child->Descriptor.ChildCapabilities.HpdAwareness, PollInterruptible))
            continue;
        Snapshot[Count].ChildUid = Child->Descriptor.ChildUid;
        Snapshot[Count].HpdAwareness = Child->Descriptor.ChildCapabilities.HpdAwareness;
        ++Count;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    *Children = Snapshot;
    *ChildCount = Count;
    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpPublishChildConnection(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG ChildUid,
    _In_ DXGK_CHILD_DEVICE_HPD_AWARENESS ExpectedHpdAwareness,
    _In_ BOOLEAN ValidateHpdAwareness,
    _In_ BOOLEAN RecordAbsentOutput,
    _In_ BOOLEAN Connected,
    _Out_opt_ PBOOLEAN Found)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Changed = FALSE;
    BOOLEAN ChildFound = FALSE;
    BOOLEAN NewConnected = Connected ? TRUE : FALSE;

    if (Found != NULL)
        *Found = FALSE;

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Descriptor.ChildUid != ChildUid || Child->Descriptor.ChildDeviceType != TypeVideoOutput || (ValidateHpdAwareness && Child->Descriptor.ChildCapabilities.HpdAwareness != ExpectedHpdAwareness))
            continue;
        ChildFound = TRUE;
        NewConnected = DxgkChildResolveReportedConnection(Child->Descriptor.ChildCapabilities.HpdAwareness, NewConnected);
        if (Child->Connected != NewConnected)
        {
            Child->Connected = NewConnected;
            Child->EdidValid = FALSE;
            Child->StateGeneration++;
            if (NewConnected)
                Child->ConnectSequence = (ULONG64)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
            else
                (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
            Changed = TRUE;
        }
        break;
    }
    if (!ChildFound && RecordAbsentOutput)
    {
        ChildFound = DxgkChildRecordConnection(Adapter->ChildConnectionRecords,
                                               Adapter->ChildConnectionRecordCount,
                                               ChildUid, NewConnected, &Changed);
    }
    ASSERT(ChildFound || !Changed);
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (Found != NULL)
        *Found = ChildFound;
    if (Changed && NewConnected &&
        InterlockedCompareExchange(&Adapter->PostDisplayTakeOverDeferred, 0, 0) != 0)
    {
        IoInvalidateDeviceState(Adapter->PhysicalDeviceObject);
    }
    return Changed;
}

BOOLEAN
DxgkPnpHasConnectedMonitor(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    ULONG Index;
    BOOLEAN Connected = FALSE;

    ASSERT(Adapter != NULL);
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead && !Connected; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        Connected = Child->Present && Child->Connected && Child->Descriptor.ChildDeviceType == TypeVideoOutput;
    }
    for (Index = 0; Index < Adapter->ChildConnectionRecordCount && !Connected; Index++)
        Connected = Adapter->ChildConnectionRecords[Index].Observed && Adapter->ChildConnectionRecords[Index].Connected;
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return Connected;
}

NTSTATUS
DxgkPnpIndicateChildConnection(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG ChildUid,
    _In_ BOOLEAN Connected,
    _Out_ PBOOLEAN Changed)
{
    BOOLEAN Found;

    if (Adapter == NULL || Changed == NULL)
        return STATUS_INVALID_PARAMETER;

    *Changed = DxgkpPublishChildConnection(
                   Adapter,
                   ChildUid,
                   HpdAwarenessUninitialized,
                   FALSE,
                   TRUE,
                   Connected,
                   &Found);
    return Found ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

/*
 * DxgkPnpAddDynamicTarget
 *
 * TargetStatusConnected: a new target, NewUid, appeared downstream of the
 * reported target BaseUid.  TargetStatusJoined: targets are joined into a
 * new one, NewUid; each constituent is reported (BaseUid) in one batch.  The
 * new target becomes a video-output child like those of
 * DxgkDdiQueryChildRelations, with no monitor yet -- that arrives as
 * MonitorStatusConnected on it.  A constituent of a join is driven only
 * through the joined target from then on.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPnpAddDynamicTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG BaseUid,
    _In_ ULONG NewUid,
    _In_ D3DKMDT_VIDEO_OUTPUT_TECHNOLOGY Technology,
    _In_ BOOLEAN Join,
    _Out_ PBOOLEAN Changed)
{
    PDXGK_CHILD_PDO_EXTENSION NewChild = NULL;
    DXGK_CHILD_DESCRIPTOR Descriptor;
    PLIST_ENTRY Entry;
    ULONG64 Epoch;
    KIRQL OldIrql;
    BOOLEAN Exists = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    *Changed = FALSE;
    if (Adapter == NULL || NewUid == BaseUid)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    Epoch = Adapter->ChildEnumerationEpoch;
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (Child->Descriptor.ChildUid == NewUid)
        {
            Exists = TRUE;
            if (!Child->Present || Child->EnumerationEpoch != Epoch)
            {
                Child->Present = TRUE;
                Child->Connected = FALSE;
                Child->EdidValid = FALSE;
                Child->Dynamic = TRUE;
                Child->HasParent = !Join;
                Child->ParentUid = BaseUid;
                Child->EnumerationEpoch = Epoch;
                Child->StateGeneration++;
                *Changed = TRUE;
            }
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);

    if (!Exists)
    {
        RtlZeroMemory(&Descriptor, sizeof(Descriptor));
        Descriptor.ChildDeviceType = TypeVideoOutput;
        Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology = Technology;
        Descriptor.ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
        Descriptor.ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
        Descriptor.ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
        Descriptor.ChildUid = NewUid;
        Status = DxgkpCreateChildPdo(Adapter, &Descriptor, TRUE, FALSE, Epoch, &NewChild);
        if (!NT_SUCCESS(Status))
            return Status;
        NewChild->Dynamic = TRUE;
        NewChild->HasParent = !Join;
        NewChild->ParentUid = BaseUid;
    }

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    if (NewChild != NULL)
    {
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry)->Descriptor.ChildUid == NewUid)
                break;
        }
        if (Entry == &Adapter->ChildListHead && Adapter->ChildEnumerationEpoch == Epoch)
        {
            InsertTailList(&Adapter->ChildListHead, &NewChild->ListEntry);
            Adapter->ChildPdoCount++;
            NewChild = NULL;
            *Changed = TRUE;
        }
    }
    if (Join)
    {
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

            if (Child->Descriptor.ChildUid == BaseUid &&
                (!Child->Joined || Child->JoinedInto != NewUid))
            {
                Child->Joined = TRUE;
                Child->JoinedInto = NewUid;
                Child->StateGeneration++;
                *Changed = TRUE;
            }
        }
    }
    if (*Changed)
        (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (NewChild != NULL)
        DxgkpDeleteChildPdo(NewChild);
    DXGKRNL_TRACE("DxgkPnpAddDynamicTarget: target %lu %s target %lu (technology %d)\n",
                  NewUid, Join ? "joins" : "under", BaseUid, (int)Technology);
    return STATUS_SUCCESS;
}

/*
 * DxgkPnpRemoveTarget
 *
 * TargetStatusDisconnected: the target is gone, and with it every target
 * reached through it and the monitors on them, which the miniport does not
 * report separately.  A joined target goes when one of its constituents
 * does, and its constituents are released.  A target the miniport declared
 * in its child relations stays declared but loses its monitor.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPnpRemoveTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Uid,
    _Out_ PBOOLEAN Changed)
{
    ULONG Removed[32];
    ULONG RemovedCount = 0;
    ULONG Scan;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    BOOLEAN Found = FALSE;

    *Changed = FALSE;
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    Removed[RemovedCount++] = Uid;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Scan = 0; Scan < RemovedCount; Scan++)
    {
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            ULONG ChildUid = Child->Descriptor.ChildUid;
            BOOLEAN Goes = FALSE;

            if (ChildUid == Removed[Scan])
            {
                Found = TRUE;
                /* A constituent leaving takes its joined target along. */
                if (Child->Joined && RemovedCount < RTL_NUMBER_OF(Removed))
                    Removed[RemovedCount++] = Child->JoinedInto;
                Goes = TRUE;
            }
            else if (Child->Dynamic && Child->Present && Child->HasParent &&
                     Child->ParentUid == Removed[Scan] && RemovedCount < RTL_NUMBER_OF(Removed))
            {
                Removed[RemovedCount++] = ChildUid;
                continue;
            }
            else if (Child->Joined && Child->JoinedInto == Removed[Scan])
            {
                Child->Joined = FALSE;
                Child->StateGeneration++;
                *Changed = TRUE;
                continue;
            }
            if (!Goes || (!Child->Present && !Child->Connected))
                continue;
            if (Child->Dynamic)
                Child->Present = FALSE;
            Child->Connected = FALSE;
            Child->EdidValid = FALSE;
            Child->Joined = FALSE;
            Child->StateGeneration++;
            *Changed = TRUE;
        }
    }
    if (*Changed)
        (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    DXGKRNL_TRACE("DxgkPnpRemoveTarget: target %lu gone (%lu target(s) affected)\n",
                  Uid, RemovedCount);
    return Found ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
DxgkPnpResolveChildAcpiUid(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG ChildUid,
    _Out_ PULONG AcpiUid)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (Adapter == NULL || AcpiUid == NULL)
        return STATUS_INVALID_PARAMETER;

    *AcpiUid = 0;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink;
         Entry != &Adapter->ChildListHead;
         Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child =
            CONTAINING_RECORD(Entry,
                              DXGK_CHILD_PDO_EXTENSION,
                              ListEntry);

        if (Child->Present && Child->Descriptor.ChildUid == ChildUid)
        {
            *AcpiUid = Child->Descriptor.AcpiUid;
            Status = STATUS_SUCCESS;
            break;
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return Status;
}

VOID
DxgkPnpBeginChildEnumerationEpoch(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGK_CHILD_DESCRIPTOR OldDescriptors;
    PDXGK_CHILD_CONNECTION_RECORD OldRecords;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    PAGED_CODE();
    if (Adapter == NULL)
        return;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    OldDescriptors = Adapter->ChildDescriptors;
    Adapter->ChildDescriptors = NULL;
    OldRecords = Adapter->ChildConnectionRecords;
    Adapter->ChildConnectionRecords = NULL;
    Adapter->ChildConnectionRecordCount = 0;
    (VOID)DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        Child->Present = FALSE;
        Child->Connected = FALSE;
        Child->EdidValid = FALSE;
        Child->EnumerationEpoch = 0;
        Child->StateGeneration++;
    }
    (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (OldDescriptors != NULL)
        ExFreePoolWithTag(OldDescriptors, TAG_DXGK_RESOURCES);
    if (OldRecords != NULL)
        ExFreePoolWithTag(OldRecords, TAG_DXGK_RESOURCES);
}

static NTSTATUS
DxgkpCallDisplayDetectControl(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKDDI_DISPLAYDETECTCONTROL DisplayDetectControl,
    _In_ DXGK_DISPLAYDETECTCONTROLTYPE Type,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ BOOLEAN NonDestructiveOnly);

static NTSTATUS
DxgkpPollDisplayChildrenAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN NonDestructiveOnly,
    _In_ BOOLEAN PollInterruptible,
    _In_ BOOLEAN DisableModeReset)
{
    PDXGKP_POLL_CHILD_SNAPSHOT Children = NULL;
    PDXGKDDI_QUERY_CHILD_STATUS QueryChildStatus;
    PDXGKDDI_DISPLAYDETECTCONTROL DisplayDetectControl;
    NTSTATUS RebuildStatus;
    NTSTATUS Status;
    ULONG ChildCount = 0;
    ULONG Index;
    BOOLEAN ConnectionChanged = FALSE;
    BOOLEAN DetectRequested = FALSE;

    PAGED_CODE();
    if (!DxgkBeginKmdTransaction(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->State != DxgkAdapterStateStarted || InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) == 0 || Adapter->MiniportContext == NULL || Adapter->MiniportDeviceContext == NULL)
    {
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }
    if (Adapter->DevicePowerState != PowerDeviceD0 || Adapter->MiniportDeviceStopped)
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Cleanup;
    }
    Status = DxgkpSnapshotChildrenForPoll(Adapter, PollInterruptible, &Children, &ChildCount);
    if (!NT_SUCCESS(Status) || ChildCount == 0)
        goto Cleanup;
    DisplayDetectControl = DXGK_CB_FULL(Adapter, DxgkDdiDisplayDetectControl);
    if (DxgkChildPollsThroughDetectControl(DisplayDetectControl != NULL,
                                           DXGK_CB_FULL(Adapter, DxgkDdiQueryConnectionChange) != NULL))
    {
        Status = DxgkpCallDisplayDetectControl(Adapter, DisplayDetectControl, DXGK_DDCT_POLLALL, 0, NonDestructiveOnly);
        DetectRequested = NT_SUCCESS(Status);
        ChildCount = 0;
    }
    QueryChildStatus = DXGK_CB(Adapter, DxgkDdiQueryChildStatus);
    if (ChildCount != 0 && QueryChildStatus == NULL)
    {
        Status = STATUS_NOT_SUPPORTED;
        goto Cleanup;
    }
    for (Index = 0; Index < ChildCount; ++Index)
    {
        DXGK_CHILD_STATUS ChildStatus;

        RtlZeroMemory(&ChildStatus, sizeof(ChildStatus));
        ChildStatus.Type = StatusConnection;
        ChildStatus.ChildUid = Children[Index].ChildUid;
        _SEH2_TRY
        {
            Status = QueryChildStatus(Adapter->MiniportDeviceContext, &ChildStatus, NonDestructiveOnly);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
            break;
        if (DxgkpPublishChildConnection(Adapter, Children[Index].ChildUid, Children[Index].HpdAwareness, TRUE, FALSE, ChildStatus.HotPlug.Connected, NULL))
            ConnectionChanged = TRUE;
    }

Cleanup:
    DxgkEndKmdTransaction(Adapter);
    if (Children != NULL)
        ExFreePoolWithTag(Children, TAG_DXGK_RESOURCES);
    if (DetectRequested)
        (VOID)DxgkVidPnQueueConnectionChangeDrain(Adapter);
    if (ConnectionChanged)
    {
        RebuildStatus = STATUS_SUCCESS;
        if (!DisableModeReset)
            RebuildStatus = DxgkVidPnRebuildForHotPlug(Adapter);
        IoInvalidateDeviceRelations(Adapter->PhysicalDeviceObject, BusRelations);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(RebuildStatus))
            Status = RebuildStatus;
    }
    return Status;
}

static VOID
NTAPI
DxgkpPollDisplayChildrenWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PDXGKP_POLL_CHILDREN_WORK Work = Context;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(DeviceObject);
    Status = DxgkpPollDisplayChildrenAdapter(Work->Adapter, Work->NonDestructiveOnly, Work->PollInterruptible, Work->DisableModeReset);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkpPollDisplayChildrenWorker: adapter %p poll failed 0x%08lX\n", Work->Adapter, Status);
    IoFreeWorkItem(Work->WorkItem);
    DxgkDereferenceAdapter(Work->Adapter);
    ExFreePoolWithTag(Work, TAG_DXGK_RESOURCES);
}

static NTSTATUS
DxgkpAllocatePollDisplayChildrenWork(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST D3DKMT_POLLDISPLAYCHILDREN *PollRequest,
    _Outptr_ PDXGKP_POLL_CHILDREN_WORK *OutWork)
{
    PDXGKP_POLL_CHILDREN_WORK Work;

    *OutWork = NULL;
    Work = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Work), TAG_DXGK_RESOURCES);
    if (Work == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Work, sizeof(*Work));
    Work->WorkItem = IoAllocateWorkItem(Adapter->FunctionalDeviceObject);
    if (Work->WorkItem == NULL)
    {
        ExFreePoolWithTag(Work, TAG_DXGK_RESOURCES);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Work->Adapter = Adapter;
    Work->NonDestructiveOnly = PollRequest->NonDestructiveOnly;
    Work->PollInterruptible = PollRequest->PollInterruptible;
    Work->DisableModeReset = PollRequest->DisableModeReset;
    *OutWork = Work;
    return STATUS_SUCCESS;
}

/*
 * DxgkPnpQueuePollDisplayChildren
 *
 * Queues a connectivity poll of one adapter's children from kernel context,
 * on the same worker that D3DKMTPollDisplayChildren uses.  The poll is
 * non-destructive and interruptible: it answers a miniport's request to look
 * again, not a user's request to force detection.
 */
/*
 * DxgkPnpReadEdidExtensions -- see pnp.h.
 */
UCHAR
DxgkPnpReadEdidExtensions(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG ChildUid,
    _In_reads_bytes_(128) CONST UCHAR *BaseBlock,
    _Out_writes_(DXGKP_EDID_MAX_EXTENSIONS) UCHAR (*Extensions)[128])
{
    PDXGKDDI_QUERY_DEVICE_DESCRIPTOR QueryDeviceDescriptor;
    DXGK_DEVICE_DESCRIPTOR Descriptor;
    UCHAR Wanted, Read;
    NTSTATUS Status;

    PAGED_CODE();

    QueryDeviceDescriptor = DXGK_CB(Adapter, DxgkDdiQueryDeviceDescriptor);
    Wanted = BaseBlock[126];
    if (Wanted > DXGKP_EDID_MAX_EXTENSIONS)
        Wanted = DXGKP_EDID_MAX_EXTENSIONS;
    if (QueryDeviceDescriptor == NULL)
        return 0;

    for (Read = 0; Read < Wanted; Read++)
    {
        RtlZeroMemory(&Descriptor, sizeof(Descriptor));
        Descriptor.DescriptorOffset = 128 * (ULONG)(Read + 1);
        Descriptor.DescriptorLength = 128;
        Descriptor.DescriptorBuffer = Extensions[Read];
        if (DxgkBeginKmdTransactionWithin(Adapter, DXGKP_CHILD_IO_LEVEL_TWO_WAIT_MS) != STATUS_SUCCESS)
            break;
        ASSERT(Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());
        _SEH2_TRY
        {
            Status = QueryDeviceDescriptor(Adapter->MiniportDeviceContext,
                                           ChildUid, &Descriptor);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        DxgkEndKmdTransaction(Adapter);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_TRACE("DxgkPnpReadEdidExtensions: ChildUid %lu block %u "
                          "not read (0x%08lX)\n", ChildUid, Read + 1, Status);
            break;
        }
    }
    return Read;
}

NTSTATUS
DxgkPnpQueuePollDisplayChildren(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    D3DKMT_POLLDISPLAYCHILDREN Request;
    PDXGKP_POLL_CHILDREN_WORK  Work;
    NTSTATUS                   Status;

    PAGED_CODE();

    /* The worker drops this reference when it finishes. */
    if (!DxgkReferenceAdapter(Adapter))
        return STATUS_DEVICE_REMOVED;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.NonDestructiveOnly = 1;
    Request.PollInterruptible  = 1;

    Status = DxgkpAllocatePollDisplayChildrenWork(Adapter, &Request, &Work);
    if (!NT_SUCCESS(Status))
    {
        DxgkDereferenceAdapter(Adapter);
        return Status;
    }

    IoQueueWorkItem(Work->WorkItem, DxgkpPollDisplayChildrenWorker,
                    DelayedWorkQueue, Work);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkpPollDisplayChildrenRequest(
    _In_ CONST D3DKMT_POLLDISPLAYCHILDREN *PollRequest)
{
    PDXGKRNL_ADAPTER Adapters[MAX_ENUM_ADAPTERS] = {0};
    PDXGKRNL_ADAPTER RequestedAdapter = NULL;
    PDXGKP_POLL_CHILDREN_WORK WorkItems[MAX_ENUM_ADAPTERS] = {0};
    NTSTATUS FirstFailure = STATUS_SUCCESS;
    NTSTATUS Status;
    ULONG AdapterCount;
    ULONG Index;

    PAGED_CODE();
    /* Windows 11 polices neither the reserved flag bits nor a DisableModeReset
     * without SynchronousPolling; both are accepted. */
    if (PollRequest == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = DxgkReferenceAdapterByHandle(PollRequest->hAdapter, PsGetCurrentProcess(), &RequestedAdapter);
    if (!NT_SUCCESS(Status))
    {
        /* The handle lookup already reports an unusable D3DKMT handle as a
         * bad parameter, which is what Windows 11 returns here. */
        return Status == STATUS_DELETE_PENDING ? STATUS_DEVICE_REMOVED : Status;
    }
    if (PollRequest->PollAllAdapters)
    {
        AdapterCount = DxgkReferenceStartedAdapters(Adapters, RTL_NUMBER_OF(Adapters));
        if (RequestedAdapter->State != DxgkAdapterStateStarted)
        {
            for (Index = 0; Index < AdapterCount; ++Index)
                DxgkDereferenceAdapter(Adapters[Index]);
            DxgkDereferenceAdapter(RequestedAdapter);
            return STATUS_DEVICE_REMOVED;
        }
        DxgkDereferenceAdapter(RequestedAdapter);
        if (AdapterCount == 0)
            return STATUS_DEVICE_REMOVED;
    }
    else
    {
        Adapters[0] = RequestedAdapter;
        AdapterCount = 1;
    }
    if (PollRequest->SynchronousPolling)
    {
        for (Index = 0; Index < AdapterCount; ++Index)
        {
            Status = DxgkpPollDisplayChildrenAdapter(Adapters[Index], PollRequest->NonDestructiveOnly, PollRequest->PollInterruptible, PollRequest->DisableModeReset);
            if (NT_SUCCESS(FirstFailure) && !NT_SUCCESS(Status))
                FirstFailure = Status;
            DxgkDereferenceAdapter(Adapters[Index]);
        }
        return FirstFailure;
    }
    for (Index = 0; Index < AdapterCount; ++Index)
    {
        Status = DxgkpAllocatePollDisplayChildrenWork(Adapters[Index], PollRequest, &WorkItems[Index]);
        if (!NT_SUCCESS(Status))
        {
            FirstFailure = Status;
            break;
        }
    }
    if (!NT_SUCCESS(FirstFailure))
    {
        for (Index = 0; Index < AdapterCount; ++Index)
        {
            if (WorkItems[Index] != NULL)
            {
                IoFreeWorkItem(WorkItems[Index]->WorkItem);
                ExFreePoolWithTag(WorkItems[Index], TAG_DXGK_RESOURCES);
            }
            DxgkDereferenceAdapter(Adapters[Index]);
        }
        return FirstFailure;
    }
    for (Index = 0; Index < AdapterCount; ++Index)
        IoQueueWorkItem(WorkItems[Index]->WorkItem, DxgkpPollDisplayChildrenWorker, DelayedWorkQueue, WorkItems[Index]);
    return STATUS_SUCCESS;
}

/* ========================================================================
 * Control device dispatchers (unchanged)
 * ====================================================================== */

/*
 * DxgkDispatchPnp
 *
 * PnP IRP handler for the dxgkrnl control device.
 * The control device is not a real PnP device; complete all PnP IRPs with
 * STATUS_SUCCESS without forwarding (there is no lower device object).
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
NTAPI
DxgkDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    NTSTATUS DisplayStatus;

    /* Route \Device\Video0 PnP IRPs to the display handler */
    if (DxgkDisplayDispatchPnp(DeviceObject, Irp, &DisplayStatus))
        return DisplayStatus;

    DXGKRNL_TRACE("DxgkDispatchPnp: MinorFunction=%u\n",
                  IoGetCurrentIrpStackLocation(Irp)->MinorFunction);

    Irp->IoStatus.Status      = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/*
 * DxgkDispatchPower
 *
 * Power IRP handler for the dxgkrnl control device.
 * Complete power IRPs with STATUS_SUCCESS; start the next power IRP.
 *
 * IRQL: <= DISPATCH_LEVEL
 */
NTSTATUS
NTAPI
DxgkDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    PoStartNextPowerIrp(Irp);
    Irp->IoStatus.Status      = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* ========================================================================
 * Child PDO creation and deletion
 * ====================================================================== */

static BOOLEAN
DxgkpIsInternalVideoOutput(
    _In_ D3DKMDT_VIDEO_OUTPUT_TECHNOLOGY Technology)
{
    return Technology == D3DKMDT_VOT_INTERNAL ||
           Technology == D3DKMDT_VOT_DISPLAYPORT_EMBEDDED ||
           Technology == D3DKMDT_VOT_UDI_EMBEDDED;
}

static VOID
DxgkpDeleteChildDeviceObject(
    _In_ PDEVICE_OBJECT Pdo)
{
    PDXGK_CHILD_PDO_OBJECT Object = (PDXGK_CHILD_PDO_OBJECT)Pdo->DeviceExtension;

    if (Object->MonitorInterfaceName.Buffer != NULL)
        RtlFreeUnicodeString(&Object->MonitorInterfaceName);
    IoDeleteDevice(Pdo);
}

static NTSTATUS
DxgkpCreateChildDeviceObject(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGK_CHILD_PDO_EXTENSION Child,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    PDXGK_CHILD_PDO_OBJECT Object;
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    PAGED_CODE();

    *DeviceObject = NULL;
    Status = IoCreateDevice(Adapter->FunctionalDeviceObject->DriverObject,
                            sizeof(DXGK_CHILD_PDO_OBJECT),
                            NULL,
                            FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN | FILE_AUTOGENERATED_DEVICE_NAME,
                            FALSE,
                            &Pdo);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_ERR("DxgkpCreateChildDeviceObject: IoCreateDevice failed 0x%08lX\n", Status);
        return Status;
    }

    Object = (PDXGK_CHILD_PDO_OBJECT)Pdo->DeviceExtension;
    RtlZeroMemory(Object, sizeof(*Object));
    Object->Signature = DXGK_CHILD_PDO_SIGNATURE;
    Object->Child = Child;
    Pdo->Flags |= DO_POWER_PAGABLE;
    Pdo->Flags &= ~DO_DEVICE_INITIALIZING;
    *DeviceObject = Pdo;
    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpChildReportable(
    _In_ PDXGK_CHILD_PDO_EXTENSION Child,
    _In_ ULONG64 ExpectedEpoch)
{
    if (!Child->Present || Child->EnumerationEpoch != ExpectedEpoch)
        return FALSE;
    return Child->Descriptor.ChildDeviceType != TypeVideoOutput || Child->Connected;
}

static BOOLEAN
DxgkpChildWithheld(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGK_CHILD_PDO_EXTENSION Child)
{
    ASSERT(Child->ParentAdapter == Adapter);
    if (Child->Descriptor.ChildDeviceType == TypeVideoOutput && !Child->Reported &&
        DxgkHotPlugWorkCoreAwaitsRebuildLocked(Child->Connected, Child->ConnectSequence, Adapter->HotPlugRebuiltGeneration))
    {
        Child->AwaitsRebuild = TRUE;
        return TRUE;
    }
    /* A monitor that came back before the PnP manager saw it go leaves before its new device arrives */
    if (Child->Reported && Child->Connected && Child->ConnectSequence != Child->ReportedConnectSequence)
        Child->ReconnectPending = TRUE;
    return Child->ReconnectPending;
}

/* Whether the PnP manager has to ask again for monitors that waited for this rebuild */
BOOLEAN
DxgkPnpReleaseRebuiltMonitorsLocked(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PLIST_ENTRY Entry;
    BOOLEAN Released = FALSE;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->AwaitsRebuild ||
            DxgkHotPlugWorkCoreAwaitsRebuildLocked(Child->Connected, Child->ConnectSequence, Adapter->HotPlugRebuiltGeneration))
        {
            continue;
        }
        Child->AwaitsRebuild = FALSE;
        Released = Released || Child->Connected;
    }
    return Released;
}

static BOOLEAN
DxgkpChildCopyEdid(
    _In_ PDXGK_CHILD_PDO_EXTENSION Child,
    _Out_writes_bytes_(128 * (1 + DXGKP_EDID_MAX_EXTENSIONS)) PUCHAR Edid,
    _Out_ PULONG EdidLength)
{
    static const UCHAR Header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    PDXGKRNL_ADAPTER Adapter = Child->ParentAdapter;
    BOOLEAN Valid = FALSE;
    KIRQL OldIrql;
    UCHAR Count;

    *EdidLength = 0;
    if (Adapter == NULL)
        return FALSE;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    if (Child->EdidValid && Child->Connected)
    {
        Count = min(Child->EdidExtensionCount, (UCHAR)DXGKP_EDID_MAX_EXTENSIONS);
        RtlCopyMemory(Edid, Child->Edid, 128);
        RtlCopyMemory(Edid + 128, Child->EdidExtensions, Count * 128);
        *EdidLength = 128 * (1 + Count);
        Valid = TRUE;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (Valid && RtlCompareMemory(Edid, Header, sizeof(Header)) != sizeof(Header))
    {
        *EdidLength = 0;
        Valid = FALSE;
    }
    return Valid;
}

static BOOLEAN
DxgkpEdidPnpId(
    _In_reads_bytes_(128) CONST UCHAR *Edid,
    _Out_writes_(8) PWCHAR PnpId)
{
    USHORT Manufacturer = (USHORT)((Edid[8] << 8) | Edid[9]);
    USHORT Product = (USHORT)(Edid[10] | (Edid[11] << 8));
    WCHAR Letters[3];
    ULONG i;

    Letters[0] = (WCHAR)(((Manufacturer >> 10) & 0x1F) + L'@');
    Letters[1] = (WCHAR)(((Manufacturer >> 5) & 0x1F) + L'@');
    Letters[2] = (WCHAR)((Manufacturer & 0x1F) + L'@');
    for (i = 0; i < 3; i++)
    {
        if (Letters[i] < L'A' || Letters[i] > L'Z')
            return FALSE;
    }
    return NT_SUCCESS(RtlStringCchPrintfW(PnpId, 8, L"%c%c%c%04X",
                                          Letters[0], Letters[1], Letters[2], Product));
}

static VOID
DxgkpEdidMonitorName(
    _In_reads_bytes_(128) CONST UCHAR *Edid,
    _Out_writes_(14) PWCHAR Name)
{
    ULONG Offset, i, Length;

    Name[0] = UNICODE_NULL;
    for (Offset = 54; Offset <= 108; Offset += 18)
    {
        if (Edid[Offset] != 0 || Edid[Offset + 1] != 0 || Edid[Offset + 2] != 0 || Edid[Offset + 3] != 0xFC)
            continue;
        Length = 0;
        for (i = 5; i < 18 && Edid[Offset + i] != 0x0A && Edid[Offset + i] != 0; i++)
            Name[Length++] = (WCHAR)Edid[Offset + i];
        while (Length > 0 && Name[Length - 1] == L' ')
            Length--;
        Name[Length] = UNICODE_NULL;
        return;
    }
}

static NTSTATUS
DxgkpEnsureChildDeviceObjects(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG64 ExpectedEpoch)
{
    PAGED_CODE();

    for (;;)
    {
        PDXGK_CHILD_PDO_EXTENSION Pending = NULL;
        PDEVICE_OBJECT Published = NULL;
        PDEVICE_OBJECT Pdo;
        PLIST_ENTRY Entry;
        KIRQL OldIrql;
        NTSTATUS Status;

        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

            if (Child->DeviceObject == NULL && DxgkpChildReportable(Child, ExpectedEpoch))
            {
                Pending = Child;
                break;
            }
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        if (Pending == NULL)
            return STATUS_SUCCESS;

        Status = DxgkpCreateChildDeviceObject(Adapter, Pending, &Pdo);
        if (!NT_SUCCESS(Status))
            return Status;
        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        if (Pending->DeviceObject == NULL)
        {
            Pending->DeviceObject = Pdo;
            if (Pending->Descriptor.ChildDeviceType == TypeVideoOutput &&
                (InterlockedCompareExchange(&Adapter->ConsoleDisplayOff, 0, 0) || Pending->DevicePowerState != PowerDeviceD0))
            {
                Published = Pdo;
                ObReferenceObject(Published);
            }
            Pdo = NULL;
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        if (Published != NULL)
        {
            DxgkpChildFollowDisplayState(Adapter, Published);
            ObDereferenceObject(Published);
        }
        if (Pdo != NULL)
            DxgkpDeleteChildDeviceObject(Pdo);
    }
}

/*
 * DxgkpCreateChildPdo
 *
 * Allocate and initialise a PDO for one child device reported by the
 * miniport's DxgkDdiQueryChildRelations callback.  The PDO is created
 * under the miniport's DriverObject (same driver that owns the FDO)
 * so that IRP_MJ_PNP dispatches to DxgkpMiniportPnpDispatch.
 *
 * The caller must insert the returned extension into the adapter's
 * ChildListHead under ChildListLock.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkpCreateChildPdo(
    _In_  PDXGKRNL_ADAPTER          Adapter,
    _In_  PDXGK_CHILD_DESCRIPTOR    Descriptor,
    _In_  BOOLEAN                   ConnectionKnown,
    _In_  BOOLEAN                   Connected,
    _In_  ULONG64                   EnumerationEpoch,
    _Out_ PDXGK_CHILD_PDO_EXTENSION *ChildExtension)
{
    PDXGK_CHILD_PDO_EXTENSION  ChildExt;
    NTSTATUS                    Status;

    PAGED_CODE();

    *ChildExtension = NULL;

    ChildExt = ExAllocatePoolZero(NonPagedPool, sizeof(*ChildExt), TAG_DXGK_CHILD_PDO);
    if (ChildExt == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ChildExt->Signature      = DXGK_CHILD_PDO_SIGNATURE;
    ChildExt->ParentAdapter  = Adapter;
    ChildExt->DeviceObject   = NULL;
    ChildExt->Descriptor     = *Descriptor;
    ChildExt->Present        = TRUE;
    ChildExt->Connected      = ConnectionKnown && Connected;
    ChildExt->StateGeneration = 1;
    ChildExt->EnumerationEpoch = EnumerationEpoch;
    ChildExt->EdidValid      = FALSE;
    ChildExt->DevicePowerState = PowerDeviceD0;
    InitializeListHead(&ChildExt->ListEntry);

    /*
     * Query the monitor descriptor (EDID base block) for connected video
     * outputs through the documented DxgkDdiQueryDeviceDescriptor DDI.
     * STATUS_MONITOR_NO_DESCRIPTOR is a normal answer (fixed panels,
     * firmware-negotiated links); anything else non-successful is logged.
     */
    if (ChildExt->Connected &&
        Descriptor->ChildDeviceType == TypeVideoOutput &&
        Adapter->MiniportContext->InitData.s.DxgkDdiQueryDeviceDescriptor != NULL &&
        DxgkBeginKmdTransactionWithin(Adapter, DXGKP_CHILD_IO_LEVEL_TWO_WAIT_MS) == STATUS_SUCCESS)
    {
        DXGK_DEVICE_DESCRIPTOR DeviceDescriptor;

        ASSERT(Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());
        RtlZeroMemory(&DeviceDescriptor, sizeof(DeviceDescriptor));
        DeviceDescriptor.DescriptorOffset = 0;
        DeviceDescriptor.DescriptorLength = sizeof(ChildExt->Edid);
        DeviceDescriptor.DescriptorBuffer = ChildExt->Edid;

        Status = Adapter->MiniportContext->InitData.s.DxgkDdiQueryDeviceDescriptor(
                     Adapter->MiniportDeviceContext,
                     Descriptor->ChildUid,
                     &DeviceDescriptor);
        DxgkEndKmdTransaction(Adapter);

        if (NT_SUCCESS(Status))
        {
            ChildExt->EdidExtensionCount =
                DxgkPnpReadEdidExtensions(Adapter, Descriptor->ChildUid,
                                          ChildExt->Edid,
                                          ChildExt->EdidExtensions);
            ChildExt->EdidValid = TRUE;
            DXGKRNL_TRACE("DxgkpCreateChildPdo: EDID captured for "
                          "ChildUid %lu (%u extension block(s))\n",
                          Descriptor->ChildUid, ChildExt->EdidExtensionCount);
        }
        else if (Status != STATUS_MONITOR_NO_DESCRIPTOR &&
                 Status != STATUS_NOT_SUPPORTED)
        {
            DXGKRNL_WARN("DxgkpCreateChildPdo: QueryDeviceDescriptor "
                         "failed 0x%08lX for ChildUid %lu\n",
                         Status, Descriptor->ChildUid);
        }
    }

    DXGKRNL_TRACE("DxgkpCreateChildPdo: child %p ChildUid=%lu Type=%d "
                  "Hpd=%d Connected=%d\n",
                  ChildExt, Descriptor->ChildUid,
                  Descriptor->ChildDeviceType,
                  Descriptor->ChildCapabilities.HpdAwareness,
                  ChildExt->Connected);

    *ChildExtension = ChildExt;
    return STATUS_SUCCESS;
}

/*
 * DxgkpDeleteChildPdo
 *
 * Tear down and free a child PDO previously created by DxgkpCreateChildPdo.
 * The caller must have already removed the extension from the adapter's
 * ChildListHead.
 *
 * IRQL: PASSIVE_LEVEL
 */
VOID
DxgkpDeleteChildPdo(
    _In_ PDXGK_CHILD_PDO_EXTENSION ChildExtension)
{
    PAGED_CODE();

    if (ChildExtension == NULL)
        return;

    DXGKRNL_TRACE("DxgkpDeleteChildPdo: PDO %p ChildUid=%lu\n",
                  ChildExtension->DeviceObject,
                  ChildExtension->Descriptor.ChildUid);

    if (ChildExtension->DeviceObject != NULL)
        DxgkpDeleteChildDeviceObject(ChildExtension->DeviceObject);
    ExFreePoolWithTag(ChildExtension, TAG_DXGK_CHILD_PDO);
}

/* ========================================================================
 * Bus relations query
 * ====================================================================== */

#define DXGK_QUERY_CHILD_DMA_DRAIN_TIMEOUT_MS 1000

static NTSTATUS DxgkpWaitForQueryChildDmaIdle(_In_ PDXGKRNL_ADAPTER Adapter)
{
    LARGE_INTEGER Delay;
    ULONGLONG Start100ns = KeQueryInterruptTime();

    Delay.QuadPart = -(LONGLONG)(10 * 10 * 1000);
    for (;;)
    {
        BOOLEAN Outstanding;
        KIRQL OldIrql;

        DxgkRetireCompletedDmaBuffers(Adapter);
        KeAcquireSpinLock(&Adapter->SubmitDmaLock, &OldIrql);
        Outstanding = !IsListEmpty(&Adapter->SubmitDmaListHead) || !IsListEmpty(&Adapter->SubmitDmaRetireListHead) || InterlockedCompareExchange(&Adapter->SubmitDmaRetireActiveWorkers, 0, 0) != 0;
        KeReleaseSpinLock(&Adapter->SubmitDmaLock, OldIrql);
        if (!Outstanding)
            return STATUS_SUCCESS;
        if (KeQueryInterruptTime() - Start100ns >=
            (ULONGLONG)DXGK_QUERY_CHILD_DMA_DRAIN_TIMEOUT_MS * 10000)
            return STATUS_IO_TIMEOUT;
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
}

static BOOLEAN DxgkpCanRunQueryChildRelations(_In_ PDXGKRNL_ADAPTER Adapter, _In_ BOOLEAN DuringStart)
{
    return (Adapter->State == DxgkAdapterStateStarted || (DuringStart && Adapter->State == DxgkAdapterStateStarting)) && Adapter->DevicePowerState == PowerDeviceD0 && !Adapter->MiniportDeviceStopped && InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) != 0 && InterlockedCompareExchange(&Adapter->RundownStarted, 0, 0) == 0 && InterlockedCompareExchange(&Adapter->RemoveRundownStarted, 0, 0) == 0 && Adapter->MiniportContext != NULL && Adapter->MiniportDeviceContext != NULL && Adapter->MiniportContext->InitData.s.DxgkDdiQueryChildRelations != NULL;
}

static NTSTATUS DxgkpCallQueryChildRelationsLevel3(_In_ PDXGKRNL_ADAPTER Adapter, _Out_writes_bytes_(ChildRelationsSize) PDXGK_CHILD_DESCRIPTOR ChildRelations, _In_ ULONG ChildRelationsSize, _In_ BOOLEAN DuringStart)
{
    NTSTATUS ResumeStatus = STATUS_SUCCESS;
    NTSTATUS SchedulerStatus;
    NTSTATUS Status;
    BOOLEAN InterruptAdmissionClosed = FALSE;
    BOOLEAN KeepAdmissionBlocked = FALSE;
    BOOLEAN KmdExclusiveHeld = FALSE;
    BOOLEAN SchedulerSuspended = FALSE;
    BOOLEAN SubmitAdmissionClosed = FALSE;
    BOOLEAN VidMmQuiesced = FALSE;

    DxgkAcquireLevel3Transition(Adapter);
    if (InterlockedCompareExchange(&Adapter->SubmitDmaStopping, 1, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    SubmitAdmissionClosed = TRUE;
    DxgkWaitForSubmitDmaReservations(Adapter);

    SchedulerStatus = VidSchSuspendScheduler(Adapter);
    if (NT_SUCCESS(SchedulerStatus))
        SchedulerSuspended = Adapter->VidSchContext != NULL;
    else if (SchedulerStatus != STATUS_NOT_SUPPORTED)
    {
        Status = SchedulerStatus;
        goto Cleanup;
    }

    Status = DxgkpWaitForQueryChildDmaIdle(Adapter);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    DxgkBeginKmdExclusive(Adapter);
    KmdExclusiveHeld = TRUE;
    DxgkVidMmQuiesceAdapter(Adapter);
    VidMmQuiesced = TRUE;
    if (!DxgkpCanRunQueryChildRelations(Adapter, DuringStart))
    {
        KeepAdmissionBlocked = TRUE;
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    Status = DxgkVidMmPrepareForIdle(Adapter);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    InterruptAdmissionClosed = InterlockedCompareExchange(&Adapter->InterruptCallbacksBlocked, 1, 0) == 0;
    DxgkBlockInterruptCallbacks(Adapter);
    if (!DxgkpCanRunQueryChildRelations(Adapter, DuringStart))
    {
        KeepAdmissionBlocked = TRUE;
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    if (!DxgkAcquireMiniportCallback(Adapter))
    {
        KeepAdmissionBlocked = TRUE;
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }

    Status = Adapter->MiniportContext->InitData.s.DxgkDdiQueryChildRelations(Adapter->MiniportDeviceContext, ChildRelations, ChildRelationsSize);
    DxgkReleaseMiniportCallback(Adapter);
    if (NT_SUCCESS(Status))
        DxgkChildNormalizeDescriptors(ChildRelations, ChildRelationsSize / sizeof(*ChildRelations));

Cleanup:
    if (!KeepAdmissionBlocked && !DxgkpCanRunQueryChildRelations(Adapter, DuringStart))
        KeepAdmissionBlocked = TRUE;
    if (!KeepAdmissionBlocked && VidMmQuiesced)
        DxgkVidMmResumeAdapter(Adapter);
    if (!KeepAdmissionBlocked && SchedulerSuspended)
    {
        ResumeStatus = VidSchResumeScheduler(Adapter);
        if (!NT_SUCCESS(ResumeStatus) && ResumeStatus != STATUS_NOT_SUPPORTED)
        {
            DXGKRNL_ERR("DxgkpQueryBusRelations: scheduler resume failed 0x%08lX; retaining blocked admission\n", ResumeStatus);
            DxgkVidMmQuiesceAdapter(Adapter);
            KeepAdmissionBlocked = TRUE;
            if (NT_SUCCESS(Status))
                Status = ResumeStatus;
        }
    }
    if (InterruptAdmissionClosed && !KeepAdmissionBlocked && !DxgkpCanRunQueryChildRelations(Adapter, DuringStart))
        KeepAdmissionBlocked = TRUE;
    if (InterruptAdmissionClosed && !KeepAdmissionBlocked)
        DxgkUnblockInterruptCallbacks(Adapter);
    if (KmdExclusiveHeld)
        DxgkEndKmdExclusive(Adapter, !KeepAdmissionBlocked);
    else if (KeepAdmissionBlocked)
    {
        DxgkBeginKmdExclusive(Adapter);
        DxgkVidMmQuiesceAdapter(Adapter);
        DxgkEndKmdExclusive(Adapter, FALSE);
    }
    if (KeepAdmissionBlocked)
        DxgkPresentBeginStop(Adapter);
    if (!KeepAdmissionBlocked && SubmitAdmissionClosed)
        InterlockedExchange(&Adapter->SubmitDmaStopping, 0);
    DxgkReleaseLevel3Transition(Adapter);
    return Status;
}

static NTSTATUS
DxgkpQueryChildConnectionForEnumeration(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGK_CHILD_DESCRIPTOR Descriptor,
    _Inout_ PBOOLEAN MiniportBusy,
    _Out_ PBOOLEAN ConnectionKnown,
    _Out_ PBOOLEAN Connected)
{
    PDXGKDDI_QUERY_CHILD_STATUS QueryChildStatus;
    DXGK_CHILD_STATUS ChildStatus;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    *ConnectionKnown = FALSE;
    *Connected = FALSE;
    if (Descriptor->ChildDeviceType != TypeVideoOutput)
        return STATUS_SUCCESS;
    if (Descriptor->ChildCapabilities.HpdAwareness == HpdAwarenessAlwaysConnected)
    {
        *ConnectionKnown = TRUE;
        *Connected = TRUE;
        return STATUS_SUCCESS;
    }
    if (!DxgkChildConnectionFromStatusQuery(Descriptor->ChildCapabilities.HpdAwareness))
        return STATUS_SUCCESS;
    QueryChildStatus = DXGK_CB(Adapter, DxgkDdiQueryChildStatus);
    if (QueryChildStatus == NULL || *MiniportBusy)
        return STATUS_SUCCESS;
    RtlZeroMemory(&ChildStatus, sizeof(ChildStatus));
    ChildStatus.Type = StatusConnection;
    ChildStatus.ChildUid = Descriptor->ChildUid;
    Status = DxgkBeginKmdTransactionWithin(Adapter, DXGKP_CHILD_IO_LEVEL_TWO_WAIT_MS);
    if (Status == STATUS_DEVICE_BUSY)
    {
        DXGKRNL_WARN("DxgkpQueryBusRelations: ChildUid %lu and the children after it keep their last connection; another call held the miniport for %lu ms\n",
                     Descriptor->ChildUid, (ULONG)DXGKP_CHILD_IO_LEVEL_TWO_WAIT_MS);
        *MiniportBusy = TRUE;
        return STATUS_SUCCESS;
    }
    if (Status != STATUS_SUCCESS)
    {
        /* A child keeps its last known connection while a GPU reset holds the miniport */
        return DxgkResetHoldsMiniport(Adapter) ? STATUS_SUCCESS : STATUS_DELETE_PENDING;
    }
    ASSERT(Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());
    _SEH2_TRY
    {
        Status = QueryChildStatus(Adapter->MiniportDeviceContext, &ChildStatus, TRUE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    DxgkEndKmdTransaction(Adapter);
    DXGKRNL_TRACE("CHILD_CONNECTION: adapter=%p uid=%lu hpd=%u nondestructive=%u "
                 "status=0x%08lX connected=%u\n",
                 Adapter, Descriptor->ChildUid,
                 (UINT)Descriptor->ChildCapabilities.HpdAwareness,
                 1U, Status,
                 (UINT)(NT_SUCCESS(Status) && ChildStatus.HotPlug.Connected));
    if (NT_SUCCESS(Status))
    {
        *ConnectionKnown = TRUE;
        *Connected = ChildStatus.HotPlug.Connected ? TRUE : FALSE;
        return STATUS_SUCCESS;
    }
    DXGKRNL_WARN("DxgkpQueryBusRelations: QueryChildStatus failed 0x%08lX for ChildUid %lu; retaining the last interrupt observation\n", Status, Descriptor->ChildUid);
    return STATUS_SUCCESS;
}

static VOID
DxgkpQueryIntegratedDisplays(
    _Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKDDI_QUERYADAPTERINFO QueryAdapterInfo = DXGK_CB_FULL(Adapter, DxgkDdiQueryAdapterInfo);
    ULONG Index;

    PAGED_CODE();
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    ASSERT(Adapter->IntegratedDisplayCount <= RTL_NUMBER_OF(Adapter->IntegratedDisplayUids));
    for (Index = 0; Index < Adapter->IntegratedDisplayCount; Index++)
    {
        DXGK_QUERYINTEGRATEDDISPLAYIN Input;
        DXGK_QUERYINTEGRATEDDISPLAYOUT2 Output;
        DXGKARG_QUERYADAPTERINFO Args;
        NTSTATUS Status = STATUS_NOT_SUPPORTED;

        RtlZeroMemory(&Input, sizeof(Input));
        RtlZeroMemory(&Output, sizeof(Output));
        RtlZeroMemory(&Args, sizeof(Args));
        Input.TargetId = Adapter->IntegratedDisplayUids[Index];
        Adapter->IntegratedDisplayOrientations[Index] = DXGKP_DPO_0;
        /* TODO: DXGKQAITYPE_INTEGRATED_DISPLAY_DESCRIPTOR for WDDM 2.3 miniports */
        if (QueryAdapterInfo != NULL &&
            Adapter->MiniportContext->InitData.s.Version >= DXGKDDI_INTERFACE_VERSION_WDDM2_4)
        {
            Args.Type = DXGKQAITYPE_INTEGRATED_DISPLAY_DESCRIPTOR2;
            Args.pInputData = &Input;
            Args.InputDataSize = sizeof(Input);
            Args.pOutputData = &Output;
            Args.OutputDataSize = sizeof(Output);
            Status = QueryAdapterInfo(Adapter->MiniportDeviceContext, &Args);
        }
        if (NT_SUCCESS(Status))
            Adapter->IntegratedDisplayOrientations[Index] = Output.Flags.UndockedOrientation;
        ASSERT(Adapter->IntegratedDisplayOrientations[Index] <= DXGKP_DPO_270);
        DXGKRNL_INFO("INTEGRATED_DISPLAY: adapter %p target %lu descriptor 0x%08lX native %ux%u "
                     "orientation undocked %u docked %u\n",
                     Adapter, Input.TargetId, Status,
                     NT_SUCCESS(Status) ? Output.NativeTiming.ActiveSize.cx : 0,
                     NT_SUCCESS(Status) ? Output.NativeTiming.ActiveSize.cy : 0,
                     NT_SUCCESS(Status) ? (UINT)Output.Flags.UndockedOrientation : 0,
                     NT_SUCCESS(Status) ? (UINT)Output.Flags.DockedOrientation : 0);
    }
}

/* Query the fixed connector descriptors inside StartDevice's Level Three
 * boundary, before VidMm/paging/desktop allocations exist. BusRelations
 * publishes the PDOs later. Repeating this query after the desktop has been
 * created would require evicting its live primary and shadow allocations. */
NTSTATUS
DxgkPnpCacheInitialChildRelations(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGK_CHILD_DESCRIPTOR Children;
    PDXGK_CHILD_CONNECTION_RECORD Records;
    ULONG ChildrenSize;
    ULONG RecordCount;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->State == DxgkAdapterStateStarting);
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    if (Adapter->NumberOfChildren == 0)
        return STATUS_SUCCESS;
    if (DXGK_CB(Adapter, DxgkDdiQueryChildRelations) == NULL)
        return STATUS_NOT_SUPPORTED;
    if (Adapter->NumberOfChildren >= MAXULONG / sizeof(*Children))
        return STATUS_INTEGER_OVERFLOW;

    ChildrenSize = (Adapter->NumberOfChildren + 1) * sizeof(*Children);
    Children = ExAllocatePoolWithTag(NonPagedPool, ChildrenSize, TAG_DXGK_RESOURCES);
    if (Children == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Records = ExAllocatePoolZero(NonPagedPool, Adapter->NumberOfChildren * sizeof(*Records), TAG_DXGK_RESOURCES);
    if (Records == NULL)
    {
        ExFreePoolWithTag(Children, TAG_DXGK_RESOURCES);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Children, ChildrenSize);
    Status = DXGK_CB(Adapter, DxgkDdiQueryChildRelations)(
                 Adapter->MiniportDeviceContext, Children, ChildrenSize);
    if (NT_SUCCESS(Status))
    {
        Adapter->IntegratedDisplayCount =
            DxgkChildCollectIntegratedDisplayUids(Children, Adapter->NumberOfChildren + 1,
                                                  Adapter->IntegratedDisplayUids,
                                                  RTL_NUMBER_OF(Adapter->IntegratedDisplayUids));
        DxgkpQueryIntegratedDisplays(Adapter);
        DxgkChildNormalizeDescriptors(Children, Adapter->NumberOfChildren + 1);
        RecordCount = DxgkChildInitializeConnectionRecords(Children, Adapter->NumberOfChildren,
                                                           Records, Adapter->NumberOfChildren);
        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        ASSERT(Adapter->ChildEnumerationEpoch != 0);
        ASSERT(Adapter->ChildDescriptors == NULL);
        ASSERT(Adapter->ChildConnectionRecords == NULL && Adapter->ChildConnectionRecordCount == 0);
        Adapter->ChildDescriptors = Children;
        Adapter->ChildConnectionRecords = Records;
        Adapter->ChildConnectionRecordCount = RecordCount;
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        Children = NULL;
        Records = NULL;
    }
    if (Children != NULL)
        ExFreePoolWithTag(Children, TAG_DXGK_RESOURCES);
    if (Records != NULL)
        ExFreePoolWithTag(Records, TAG_DXGK_RESOURCES);
    return Status;
}

static NTSTATUS
DxgkpCallDisplayDetectControl(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKDDI_DISPLAYDETECTCONTROL DisplayDetectControl,
    _In_ DXGK_DISPLAYDETECTCONTROLTYPE Type,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ BOOLEAN NonDestructiveOnly)
{
    DXGKARG_DISPLAYDETECTCONTROL Args;
    NTSTATUS Status;

    ASSERT(DisplayDetectControl != NULL);
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread() ||
           Adapter->KmdTransactionOwnerThread == PsGetCurrentThread());
    Args = DxgkChildMakeDisplayDetectControl(Type, TargetId, NonDestructiveOnly);
    _SEH2_TRY
    {
        Status = DisplayDetectControl(Adapter->MiniportDeviceContext, &Args);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    DXGKRNL_TRACE("DxgkDdiDisplayDetectControl: adapter %p type %u -> 0x%08lX\n",
                  Adapter, (UINT)Type, Status);
    return Status;
}

NTSTATUS
DxgkPnpEnableHotPlugDetection(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKDDI_DISPLAYDETECTCONTROL DisplayDetectControl;
    BOOLEAN HasVideoOutput;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->State == DxgkAdapterStateStarting);
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    ASSERT(!Adapter->HotPlugDetectEnabled);
    DisplayDetectControl = DXGK_CB_FULL(Adapter, DxgkDdiDisplayDetectControl);
    if (DisplayDetectControl == NULL)
        return STATUS_SUCCESS;
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    HasVideoOutput = Adapter->ChildDescriptors != NULL &&
                     DxgkChildHasVideoOutput(Adapter->ChildDescriptors, Adapter->NumberOfChildren + 1);
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    if (!HasVideoOutput)
        return STATUS_SUCCESS;
    Status = DxgkpCallDisplayDetectControl(Adapter, DisplayDetectControl, DXGK_DDCT_ENABLEHPD, D3DDDI_ID_ALL, FALSE);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_ERR("DxgkPnpEnableHotPlugDetection: adapter %p refused to enable hot-plug detection 0x%08lX\n",
                    Adapter, Status);
        return Status;
    }
    Adapter->HotPlugDetectEnabled = TRUE;
    return STATUS_SUCCESS;
}

VOID
DxgkPnpDisableHotPlugDetection(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKDDI_DISPLAYDETECTCONTROL DisplayDetectControl;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    if (!Adapter->HotPlugDetectEnabled)
        return;
    Adapter->HotPlugDetectEnabled = FALSE;
    DisplayDetectControl = DXGK_CB_FULL(Adapter, DxgkDdiDisplayDetectControl);
    ASSERT(DisplayDetectControl != NULL);
    Status = DxgkpCallDisplayDetectControl(Adapter, DisplayDetectControl, DXGK_DDCT_DISABLEHPD, D3DDDI_ID_ALL, FALSE);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkPnpDisableHotPlugDetection: adapter %p failed 0x%08lX\n", Adapter, Status);
}

/* Creates or updates the record of every child of the adapter and lets the hot-plug worker set the displays up */
static
NTSTATUS
DxgkpEnumerateChildren(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ LONG64 ExpectedEpoch)
{
    PDXGK_CHILD_DESCRIPTOR     ChildRelations = NULL;
    PDXGK_CHILD_DESCRIPTOR     OldDescriptors = NULL;
    ULONG                      ChildRelationsSize;
    ULONG                      i;
    KIRQL                      OldIrql;
    NTSTATUS                   Status;
    BOOLEAN                    TopologyChanged = FALSE;
    BOOLEAN                    HaveDescriptors = FALSE;
    BOOLEAN                    MiniportBusy = FALSE;

    PAGED_CODE();
    ASSERT(ExpectedEpoch != 0);

    if (Adapter->NumberOfChildren == 0)
    {
        PLIST_ENTRY Entry;

        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        if (Adapter->ChildEnumerationEpoch != ExpectedEpoch)
        {
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            return STATUS_RETRY;
        }
        OldDescriptors = Adapter->ChildDescriptors;
        Adapter->ChildDescriptors = NULL;
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

            if (Child->Present || Child->Connected || Child->EdidValid || Child->EnumerationEpoch != ExpectedEpoch)
            {
                Child->Present = FALSE;
                Child->Connected = FALSE;
                Child->EdidValid = FALSE;
                Child->EnumerationEpoch = ExpectedEpoch;
                Child->StateGeneration++;
                TopologyChanged = TRUE;
            }
        }
        if (DxgkHotPlugWorkCorePublishEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch))
        {
            (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
            TopologyChanged = TRUE;
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
        if (OldDescriptors != NULL)
            ExFreePoolWithTag(OldDescriptors, TAG_DXGK_RESOURCES);
        if (TopologyChanged)
            (VOID)DxgkVidPnQueueHotPlugRebuild(Adapter);
        return STATUS_SUCCESS;
    }

    /*
     * Allocate the child descriptor array.  The WDDM contract requires
     * (NumberOfChildren + 1) entries: the miniport fills entries [0..N-1]
     * and leaves entry [N] zeroed as a sentinel.
     */
    ChildRelationsSize = (Adapter->NumberOfChildren + 1) *
                         sizeof(DXGK_CHILD_DESCRIPTOR);

    ChildRelations = (PDXGK_CHILD_DESCRIPTOR)ExAllocatePoolWithTag(
                         NonPagedPool,
                         ChildRelationsSize,
                         TAG_DXGK_RESOURCES);
    if (ChildRelations == NULL)
    {
        DXGKRNL_ERR("DxgkpQueryBusRelations: failed to allocate "
                     "child descriptor array (%lu bytes)\n",
                     ChildRelationsSize);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(ChildRelations, ChildRelationsSize);

    /* The connector descriptors include all potential children for this
     * start epoch. Hotplug changes their connection status, not this list.
     * Reuse the published descriptors without idling and evicting a live
     * adapter on every BusRelations query. The buffers are nonpaged because
     * ChildListLock also protects their lifetime and publication below. */
    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    if (Adapter->ChildEnumerationEpoch == ExpectedEpoch &&
        Adapter->ChildDescriptors != NULL)
    {
        RtlCopyMemory(ChildRelations, Adapter->ChildDescriptors, ChildRelationsSize);
        HaveDescriptors = TRUE;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    Status = HaveDescriptors ? STATUS_SUCCESS :
        DxgkpCallQueryChildRelationsLevel3(Adapter, ChildRelations, ChildRelationsSize, FALSE);

    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_ERR("DxgkpQueryBusRelations: DxgkDdiQueryChildRelations "
                     "failed 0x%08lX\n", Status);
        ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
        return Status;
    }

    /*
     * Walk the descriptor array and create PDOs for each valid child.
     * If a PDO already exists for a given ChildUid (from a previous
     * enumeration), reuse it.
     */
    for (i = 0; i < Adapter->NumberOfChildren; i++)
    {
        PDXGK_CHILD_DESCRIPTOR Desc = &ChildRelations[i];
        PDXGK_CHILD_PDO_EXTENSION ExistingChild = NULL;
        PLIST_ENTRY Entry;
        ULONG64 BaselineGeneration = 0;
        ULONG RecordSequence = 0;
        BOOLEAN ConnectionKnown = FALSE;
        BOOLEAN Connected = FALSE;
        BOOLEAN Found = FALSE;

        /* Skip uninitialised entries (sentinel). */
        if (Desc->ChildDeviceType == TypeUninitialized)
            continue;

        DXGKRNL_TRACE("DxgkpQueryBusRelations: child[%lu] Type=%d "
                      "ChildUid=%lu Hpd=%d\n",
                      i, Desc->ChildDeviceType, Desc->ChildUid,
                      Desc->ChildCapabilities.HpdAwareness);

        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        if (Adapter->ChildEnumerationEpoch != ExpectedEpoch)
        {
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
            return STATUS_RETRY;
        }
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            ExistingChild = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            if (ExistingChild->Descriptor.ChildUid == Desc->ChildUid)
            {
                Found = TRUE;
                BaselineGeneration = ExistingChild->StateGeneration;
                break;
            }
        }
        if (!Found)
        {
            PDXGK_CHILD_CONNECTION_RECORD Record =
                DxgkChildFindConnectionRecord(Adapter->ChildConnectionRecords,
                                              Adapter->ChildConnectionRecordCount, Desc->ChildUid);

            if (Record != NULL)
                RecordSequence = Record->Sequence;
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);

        Status = DxgkpQueryChildConnectionForEnumeration(Adapter, Desc, &MiniportBusy, &ConnectionKnown, &Connected);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
            return Status;
        }

        if (Found)
        {
            BOOLEAN ChildChanged = FALSE;

            KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
            if (Adapter->ChildEnumerationEpoch != ExpectedEpoch)
            {
                KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
                ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
                return STATUS_RETRY;
            }
            ExistingChild = NULL;
            for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
            {
                PDXGK_CHILD_PDO_EXTENSION Candidate = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

                if (Candidate->Descriptor.ChildUid == Desc->ChildUid)
                {
                    ExistingChild = Candidate;
                    break;
                }
            }
            if (ExistingChild != NULL)
            {
                BOOLEAN NewConnected = ExistingChild->Connected;
                BOOLEAN BecameConnected;

                if (Desc->ChildCapabilities.HpdAwareness == HpdAwarenessAlwaysConnected)
                    NewConnected = TRUE;
                else if (ConnectionKnown && ExistingChild->StateGeneration == BaselineGeneration)
                    NewConnected = Connected;
                ChildChanged = RtlCompareMemory(&ExistingChild->Descriptor, Desc, sizeof(*Desc)) != sizeof(*Desc) || !ExistingChild->Present || ExistingChild->Connected != NewConnected || ExistingChild->EnumerationEpoch != ExpectedEpoch;
                BecameConnected = NewConnected && !ExistingChild->Connected;
                ExistingChild->Descriptor = *Desc;
                ExistingChild->Present = TRUE;
                ExistingChild->Connected = NewConnected;
                ExistingChild->EnumerationEpoch = ExpectedEpoch;
                if (ChildChanged)
                {
                    LONG64 Generation;

                    ExistingChild->EdidValid = FALSE;
                    ExistingChild->StateGeneration++;
                    Generation = DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
                    if (BecameConnected)
                        ExistingChild->ConnectSequence = (ULONG64)Generation;
                    TopologyChanged = TRUE;
                }
            }
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            if (ExistingChild != NULL)
                continue;
        }

        {
            PDXGK_CHILD_PDO_EXTENSION NewChild = NULL;
            BOOLEAN Duplicate = FALSE;
            BOOLEAN EpochCurrent;

            Status = DxgkpCreateChildPdo(Adapter, Desc, ConnectionKnown, Connected, ExpectedEpoch, &NewChild);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_ERR("DxgkpQueryBusRelations: DxgkpCreateChildPdo "
                             "failed 0x%08lX for ChildUid %lu\n",
                             Status, Desc->ChildUid);
                ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
                return Status;
            }

            KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
            EpochCurrent = Adapter->ChildEnumerationEpoch == ExpectedEpoch;
            if (EpochCurrent)
            {
                for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
                {
                    PDXGK_CHILD_PDO_EXTENSION Candidate = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

                    if (Candidate->Descriptor.ChildUid == Desc->ChildUid)
                    {
                        Duplicate = TRUE;
                        break;
                    }
                }
                if (!Duplicate)
                {
                    PDXGK_CHILD_CONNECTION_RECORD Record =
                        DxgkChildFindConnectionRecord(Adapter->ChildConnectionRecords,
                                                      Adapter->ChildConnectionRecordCount, Desc->ChildUid);

                    if (Record != NULL)
                    {
                        BOOLEAN Resolved = DxgkChildResolveEnumeratedConnection(
                                               Desc->ChildCapabilities.HpdAwareness,
                                               ConnectionKnown, Connected, Record, RecordSequence);

                        if (Resolved != NewChild->Connected)
                        {
                            DXGKRNL_INFO("DxgkpQueryBusRelations: ChildUid %lu starts %s, as the miniport "
                                         "reported before its child object existed\n",
                                         Desc->ChildUid, Resolved ? "connected" : "disconnected");
                            NewChild->Connected = Resolved;
                            NewChild->EdidValid = FALSE;
                        }
                        Record->Observed = FALSE;
                    }
                    InsertTailList(&Adapter->ChildListHead, &NewChild->ListEntry);
                    Adapter->ChildPdoCount++;
                    (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
                    TopologyChanged = TRUE;
                    NewChild = NULL;
                }
            }
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            if (NewChild != NULL)
                DxgkpDeleteChildPdo(NewChild);
            if (!EpochCurrent)
            {
                ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
                return STATUS_RETRY;
            }
        }
    }

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    {
        PLIST_ENTRY Entry;

        if (Adapter->ChildEnumerationEpoch != ExpectedEpoch)
        {
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            ExFreePoolWithTag(ChildRelations, TAG_DXGK_RESOURCES);
            return STATUS_RETRY;
        }
        OldDescriptors = Adapter->ChildDescriptors;
        Adapter->ChildDescriptors = ChildRelations;
        for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            BOOLEAN Reported = FALSE;

            /* Run-time targets are reported through connection changes,
             * never in the child relations; they stay until removed. */
            if (Child->Dynamic && Child->EnumerationEpoch == ExpectedEpoch)
                continue;
            for (i = 0; i < Adapter->NumberOfChildren; ++i)
            {
                if (ChildRelations[i].ChildDeviceType != TypeUninitialized && ChildRelations[i].ChildUid == Child->Descriptor.ChildUid)
                {
                    Reported = TRUE;
                    break;
                }
            }
            if (!Reported && (Child->Present || Child->Connected || Child->EdidValid || Child->EnumerationEpoch != ExpectedEpoch))
            {
                Child->Present = FALSE;
                Child->Connected = FALSE;
                Child->EdidValid = FALSE;
                Child->EnumerationEpoch = ExpectedEpoch;
                Child->StateGeneration++;
                (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
                TopologyChanged = TRUE;
            }
        }
        if (DxgkHotPlugWorkCorePublishEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch))
        {
            (VOID)DxgkHotPlugWorkCorePublishLocked(&Adapter->HotPlugGeneration);
            TopologyChanged = TRUE;
        }
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    ChildRelations = NULL;
    if (OldDescriptors != NULL)
        ExFreePoolWithTag(OldDescriptors, TAG_DXGK_RESOURCES);
    if (TopologyChanged)
        (VOID)DxgkVidPnQueueHotPlugRebuild(Adapter);

    DxgkVidPnRefreshConnectedChildEdids(Adapter);
    return DxgkpEnsureChildDeviceObjects(Adapter, ExpectedEpoch);
}

static
LONG64
DxgkpReadChildEnumerationEpoch(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LONG64 Epoch;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    Epoch = Adapter->ChildEnumerationEpoch;
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return Epoch;
}

/* The displays of a started adapter do not wait for the PnP manager, whose queue other devices can hold up */
NTSTATUS
DxgkPnpEnumerateStartedAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LONG64 ExpectedEpoch;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Adapter->State != DxgkAdapterStateStarted || DXGK_CB(Adapter, DxgkDdiQueryChildRelations) == NULL)
        return STATUS_SUCCESS;
    ExpectedEpoch = DxgkpReadChildEnumerationEpoch(Adapter);
    if (ExpectedEpoch == 0)
        return STATUS_DEVICE_NOT_READY;
    return DxgkpEnumerateChildren(Adapter, ExpectedEpoch);
}

/*
 * DxgkpQueryBusRelations
 *
 * Called from DxgkpMiniportPnpDispatch when the PnP manager sends
 * IRP_MN_QUERY_DEVICE_RELATIONS(BusRelations) to the GPU FDO.
 *
 * This function:
 *   1. Calls DxgkDdiQueryChildRelations on the miniport to get the
 *      child device descriptor array.
 *   2. For each child device reported (TypeVideoOutput or TypeOther),
 *      creates a PDO if one does not already exist for that ChildUid.
 *   3. Builds a DEVICE_RELATIONS struct referencing all current child
 *      PDOs.
 *
 * The DEVICE_RELATIONS buffer is allocated from PagedPool and must be
 * freed by the I/O manager (as per the IRP contract).
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkpQueryBusRelations(
    _In_  PDXGKRNL_ADAPTER  Adapter,
    _Out_ PDEVICE_RELATIONS *Relations)
{
    LONG64   ExpectedEpoch;
    KIRQL    OldIrql;
    NTSTATUS Status;

    PAGED_CODE();

    *Relations = NULL;

    DXGKRNL_TRACE("DxgkpQueryBusRelations: Adapter %p NumberOfChildren=%lu\n",
                  Adapter, Adapter->NumberOfChildren);

    ExpectedEpoch = DxgkpReadChildEnumerationEpoch(Adapter);
    if (ExpectedEpoch == 0)
        return STATUS_DEVICE_NOT_READY;

    Status = DxgkpEnumerateChildren(Adapter, ExpectedEpoch);
    if (!NT_SUCCESS(Status))
        return Status;

    /*
     * Build the DEVICE_RELATIONS structure.  Include all child PDOs
     * whose Present flag is TRUE.  Each PDO gets a reference (ObRef)
     * as required by the DEVICE_RELATIONS contract.
     */
    {
        ULONG Count = 0;
        ULONG Idx = 0;
        PDEVICE_RELATIONS Rel;
        PLIST_ENTRY Entry;

        /* Count present children. */
        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        Status = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch);
        if (!NT_SUCCESS(Status))
        {
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            return Status;
        }
        for (Entry  = Adapter->ChildListHead.Flink;
             Entry != &Adapter->ChildListHead;
             Entry  = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child =
                CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            if (DxgkpChildReportable(Child, ExpectedEpoch) && Child->DeviceObject != NULL && !DxgkpChildWithheld(Adapter, Child))
                Count++;
        }
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);

        DXGKRNL_TRACE("DxgkpQueryBusRelations: %lu present children\n",
                      Count);

        Rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(
                  NonPagedPool,
                  FIELD_OFFSET(DEVICE_RELATIONS, Objects) +
                      Count * sizeof(PDEVICE_OBJECT),
                  TAG_DXGK_RESOURCES);

        if (Rel == NULL)
        {
            DXGKRNL_ERR("DxgkpQueryBusRelations: failed to allocate "
                         "DEVICE_RELATIONS for %lu children\n", Count);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        Rel->Count = Count;

        /* Fill in the PDO array and take references. */
        KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
        Status = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Adapter->ChildEnumerationEpoch, &Adapter->ChildRelationsEnumerated, ExpectedEpoch);
        if (!NT_SUCCESS(Status))
        {
            KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
            ExFreePoolWithTag(Rel, TAG_DXGK_RESOURCES);
            return Status;
        }
        for (Entry  = Adapter->ChildListHead.Flink;
             Entry != &Adapter->ChildListHead;
             Entry  = Entry->Flink)
        {
            PDXGK_CHILD_PDO_EXTENSION Child =
                CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);
            if (DxgkpChildWithheld(Adapter, Child))
            {
                Child->Reported = FALSE;
                continue;
            }
            Child->Reported = FALSE;
            if (Idx < Count && DxgkpChildReportable(Child, ExpectedEpoch) && Child->DeviceObject != NULL)
            {
                Rel->Objects[Idx] = Child->DeviceObject;
                ObReferenceObject(Child->DeviceObject);
                ASSERT(!Child->ReconnectPending);
                Child->Reported = TRUE;
                Child->ReportedConnectSequence = Child->ConnectSequence;
                Idx++;
            }
        }
        Rel->Count = Idx;
        KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);

        *Relations = Rel;
        if (InterlockedCompareExchange(&Adapter->PostDisplayTakeOverDeferred, 0, 0) != 0 &&
            DxgkPnpHasConnectedMonitor(Adapter))
        {
            IoInvalidateDeviceState(Adapter->PhysicalDeviceObject);
        }
    }

    return STATUS_SUCCESS;
}

/* ========================================================================
 * Child PDO PnP dispatch helpers
 * ====================================================================== */

/*
 * DxgkpChildCopyIdString
 *
 * Allocate a PagedPool WCHAR buffer and copy the given NUL-terminated
 * wide string into it.  Used to build IRP_MN_QUERY_ID responses.
 * Returns NULL on allocation failure.
 */
static PWCHAR
DxgkpChildCopyIdString(
    _In_ PCWSTR Source)
{
    SIZE_T Bytes;
    PWCHAR Buffer;

    Bytes = (wcslen(Source) + 1) * sizeof(WCHAR);
    Buffer = (PWCHAR)ExAllocatePoolWithTag(PagedPool, Bytes, TAG_DXGK_RESOURCES);
    if (Buffer != NULL)
        RtlCopyMemory(Buffer, Source, Bytes);
    return Buffer;
}

/*
 * DxgkpChildCopyMultiSzIdString
 *
 * Allocate a PagedPool WCHAR buffer for a REG_MULTI_SZ style ID list
 * containing one entry followed by a double-NUL terminator.
 */
static PWCHAR
DxgkpChildCopyMultiSzIdString(
    _In_ PCWSTR Source)
{
    SIZE_T Len;
    SIZE_T Bytes;
    PWCHAR Buffer;

    Len   = wcslen(Source);
    Bytes = (Len + 2) * sizeof(WCHAR);   /* string + NUL + extra NUL */
    Buffer = (PWCHAR)ExAllocatePoolWithTag(PagedPool, Bytes, TAG_DXGK_RESOURCES);
    if (Buffer != NULL)
    {
        RtlCopyMemory(Buffer, Source, Len * sizeof(WCHAR));
        Buffer[Len]     = L'\0';
        Buffer[Len + 1] = L'\0';
    }
    return Buffer;
}

/*
 * DxgkpChildPdoQueryId
 *
 * Handle IRP_MN_QUERY_ID for a child PDO.  Returns the device ID,
 * instance ID, and hardware IDs expected by the PnP manager for
 * monitor child devices.
 *
 * Device ID format:  DISPLAY\<EDID PnP ID> or DISPLAY\Default_Monitor
 * Instance ID format: UID<ChildUid>
 * Hardware IDs:      MONITOR\<EDID PnP ID> or MONITOR\Default_Monitor
 *
 * IRQL: PASSIVE_LEVEL
 */
static NTSTATUS
DxgkpChildPdoQueryId(
    _In_  PDXGK_CHILD_PDO_EXTENSION ChildExt,
    _In_  BUS_QUERY_ID_TYPE         IdType,
    _Out_ PVOID                     *Information)
{
    UCHAR Edid[128 * (1 + DXGKP_EDID_MAX_EXTENSIONS)];
    WCHAR PnpId[8];
    WCHAR Buffer[128];
    ULONG EdidLength;
    BOOLEAN HasPnpId = FALSE;
    PWCHAR Result;

    *Information = NULL;

    if (ChildExt->Descriptor.ChildDeviceType == TypeVideoOutput &&
        DxgkpChildCopyEdid(ChildExt, Edid, &EdidLength))
    {
        HasPnpId = DxgkpEdidPnpId(Edid, PnpId);
    }

    switch (IdType)
    {
        case BusQueryDeviceID:
            if (HasPnpId)
                RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"DISPLAY\\%s", PnpId);
            else
                RtlStringCchCopyW(Buffer, RTL_NUMBER_OF(Buffer), L"DISPLAY\\Default_Monitor");
            Result = DxgkpChildCopyIdString(Buffer);
            break;

        case BusQueryInstanceID:
            RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"UID%lu", ChildExt->Descriptor.ChildUid);
            Result = DxgkpChildCopyIdString(Buffer);
            break;

        case BusQueryHardwareIDs:
            if (HasPnpId)
                RtlStringCchPrintfW(Buffer, RTL_NUMBER_OF(Buffer), L"MONITOR\\%s", PnpId);
            else
                RtlStringCchCopyW(Buffer, RTL_NUMBER_OF(Buffer), L"MONITOR\\Default_Monitor");
            Result = DxgkpChildCopyMultiSzIdString(Buffer);
            break;

        case BusQueryCompatibleIDs:
            Result = DxgkpChildCopyMultiSzIdString(L"*PNP09FF");
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }

    if (Result == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    DXGKRNL_TRACE("DxgkpChildPdoQueryId: type %d = %ls\n", IdType, Result);
    *Information = Result;
    return STATUS_SUCCESS;
}

/* The adapter and target a monitor hangs off, as Windows 11 publishes them on the monitor device. */
static const DEVPROPKEY DxgkpMonitorGpuLuidKey =
    { { 0xca085853, 0x16ce, 0x48aa, { 0xb1, 0x14, 0xde, 0x9c, 0x72, 0x33, 0x42, 0x23 } }, 1 };
static const DEVPROPKEY DxgkpMonitorOutputIdKey =
    { { 0xca085853, 0x16ce, 0x48aa, { 0xb1, 0x14, 0xde, 0x9c, 0x72, 0x33, 0x42, 0x23 } }, 2 };

static VOID
DxgkpChildPublishMonitor(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PDXGK_CHILD_PDO_EXTENSION ChildExt)
{
    static UNICODE_STRING EdidName = RTL_CONSTANT_STRING(L"EDID");
    PDXGK_CHILD_PDO_OBJECT Object = (PDXGK_CHILD_PDO_OBJECT)Pdo->DeviceExtension;
    UCHAR Edid[128 * (1 + DXGKP_EDID_MAX_EXTENSIONS)];
    ULONG EdidLength;
    ULONG OutputId;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();

    if (ChildExt->Descriptor.ChildDeviceType != TypeVideoOutput)
        return;

    ASSERT(ChildExt->ParentAdapter != NULL);
    OutputId = ChildExt->Descriptor.ChildUid;
    Status = IoSetDevicePropertyData(Pdo, &DxgkpMonitorGpuLuidKey, LOCALE_NEUTRAL, 0, DEVPROP_TYPE_INT64,
                                     sizeof(ChildExt->ParentAdapter->AdapterLuid),
                                     &ChildExt->ParentAdapter->AdapterLuid);
    if (NT_SUCCESS(Status))
        Status = IoSetDevicePropertyData(Pdo, &DxgkpMonitorOutputIdKey, LOCALE_NEUTRAL, 0, DEVPROP_TYPE_UINT32,
                                         sizeof(OutputId), &OutputId);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkpChildPublishMonitor: monitor properties for ChildUid %lu: 0x%08lX\n",
                     ChildExt->Descriptor.ChildUid, Status);

    Status = IoOpenDeviceRegistryKey(Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_SET_VALUE, &Key);
    if (NT_SUCCESS(Status))
    {
        if (DxgkpChildCopyEdid(ChildExt, Edid, &EdidLength))
            Status = ZwSetValueKey(Key, &EdidName, 0, REG_BINARY, Edid, EdidLength);
        else
            Status = ZwDeleteValueKey(Key, &EdidName);
        ZwClose(Key);
    }
    if (!NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_NOT_FOUND)
        DXGKRNL_WARN("DxgkpChildPublishMonitor: EDID value for ChildUid %lu: 0x%08lX\n",
                     ChildExt->Descriptor.ChildUid, Status);

    if (Object->MonitorInterfaceName.Buffer == NULL)
    {
        Status = IoRegisterDeviceInterface(Pdo, &GUID_DEVINTERFACE_MONITOR, NULL, &Object->MonitorInterfaceName);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpChildPublishMonitor: monitor interface for ChildUid %lu: 0x%08lX\n",
                         ChildExt->Descriptor.ChildUid, Status);
            return;
        }
    }
    Status = IoSetDeviceInterfaceState(&Object->MonitorInterfaceName, TRUE);
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkpChildPublishMonitor: enabling the monitor interface for ChildUid %lu: 0x%08lX\n",
                     ChildExt->Descriptor.ChildUid, Status);
}

NTSTATUS
DxgkpChildQueryMonitorDescriptor(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PULONG Signature = (PULONG)DeviceObject->DeviceExtension;
    PDXGK_CHILD_PDO_EXTENSION ChildExt;
    PRXGK_MONITOR_DESCRIPTOR Descriptor;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;

    PAGED_CODE();

    if (Stack->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL || Irp->RequestorMode != KernelMode ||
        Signature == NULL || *Signature != DXGK_CHILD_PDO_SIGNATURE)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(RXGK_MONITOR_DESCRIPTOR))
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        C_ASSERT(RXGK_MONITOR_EDID_MAX_SIZE >= 128 * (1 + DXGKP_EDID_MAX_EXTENSIONS));
        ChildExt = ((PDXGK_CHILD_PDO_OBJECT)DeviceObject->DeviceExtension)->Child;
        Descriptor = Irp->AssociatedIrp.SystemBuffer;
        RtlZeroMemory(Descriptor, sizeof(*Descriptor));
        Descriptor->VideoOutputTechnology = ChildExt->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology;
        DxgkpChildCopyEdid(ChildExt, Descriptor->Edid, &Descriptor->EdidLength);
        Information = sizeof(*Descriptor);
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS
DxgkpChildEvalAcpiMethod(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDXGK_CHILD_PDO_EXTENSION ChildExt = ((PDXGK_CHILD_PDO_OBJECT)DeviceObject->DeviceExtension)->Child;
    PDXGKRNL_ADAPTER Adapter = ChildExt != NULL ? ChildExt->ParentAdapter : NULL;
    PACPI_PCI_CHILD_EVAL_INPUT_BUFFER ChildInput;
    ULONG InputSize = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputSize = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG ChildInputSize;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP AcpiIrp;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&IoStatus, sizeof(IoStatus));
    if (Irp->RequestorMode != KernelMode || Adapter == NULL || Adapter->PhysicalDeviceObject == NULL)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else if (InputSize < sizeof(ACPI_EVAL_INPUT_BUFFER) || InputSize > MAXULONG - sizeof(*ChildInput) ||
             Irp->AssociatedIrp.SystemBuffer == NULL)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (!ExAcquireRundownProtection(&Adapter->RemoveRundownRef))
    {
        Status = STATUS_DEVICE_NOT_READY;
    }
    else
    {
        ChildInputSize = sizeof(*ChildInput) + InputSize;
        ChildInput = ExAllocatePoolZero(PagedPool, ChildInputSize, TAG_DXGK_RESOURCES);
        if (ChildInput == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            ChildInput->Signature = ACPI_PCI_CHILD_EVAL_INPUT_BUFFER_SIGNATURE;
            ChildInput->ChildAcpiUid = ChildExt->Descriptor.AcpiUid;
            ChildInput->TotalSize = ChildInputSize;
            ChildInput->InputBufferOffset = sizeof(*ChildInput);
            ChildInput->InputBufferSize = InputSize;
            RtlCopyMemory(ACPI_PCI_CHILD_EVAL_GET_INPUT_BUFFER(ChildInput), Irp->AssociatedIrp.SystemBuffer, InputSize);

            KeInitializeEvent(&Event, NotificationEvent, FALSE);
            AcpiIrp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD_FOR_PCI_CHILD,
                                                    Adapter->PhysicalDeviceObject,
                                                    ChildInput,
                                                    ChildInputSize,
                                                    Irp->AssociatedIrp.SystemBuffer,
                                                    OutputSize,
                                                    FALSE,
                                                    &Event,
                                                    &IoStatus);
            if (AcpiIrp == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
            }
            else
            {
                Status = IoCallDriver(Adapter->PhysicalDeviceObject, AcpiIrp);
                if (Status == STATUS_PENDING)
                {
                    KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
                    Status = IoStatus.Status;
                }
            }
            ExFreePoolWithTag(ChildInput, TAG_DXGK_RESOURCES);
        }
        ExReleaseRundownProtection(&Adapter->RemoveRundownRef);
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_ERROR(Status) ? 0 : min(IoStatus.Information, OutputSize);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID
DxgkpChildWithdrawMonitor(
    _In_ PDEVICE_OBJECT Pdo)
{
    PDXGK_CHILD_PDO_OBJECT Object = (PDXGK_CHILD_PDO_OBJECT)Pdo->DeviceExtension;
    NTSTATUS Status;

    if (Object->MonitorInterfaceName.Buffer == NULL)
        return;

    Status = IoSetDeviceInterfaceState(&Object->MonitorInterfaceName, FALSE);
    if (!NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_NOT_FOUND)
        DXGKRNL_WARN("DxgkpChildWithdrawMonitor: disabling the monitor interface: 0x%08lX\n", Status);
}

/*
 * DxgkpChildPdoPnpDispatch
 *
 * Handle IRP_MJ_PNP for a child PDO (monitor or other output device).
 * This function is called from DxgkpMiniportPnpDispatch (adapter.c)
 * after it detects that the target device is a child PDO (via the
 * Signature check).
 *
 * Handles the following PnP minor codes:
 *   IRP_MN_QUERY_ID               — device/instance/hardware IDs
 *   IRP_MN_QUERY_DEVICE_RELATIONS — TargetDeviceRelation
 *   IRP_MN_QUERY_CAPABILITIES     — device capabilities
 *   IRP_MN_START_DEVICE           — succeed (PDO is self-contained)
 *   IRP_MN_STOP_DEVICE            — succeed
 *   IRP_MN_REMOVE_DEVICE          — clean up
 *   IRP_MN_SURPRISE_REMOVAL       — mark not present
 *   IRP_MN_QUERY_BUS_INFORMATION  — bus type info
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkpChildPdoPnpDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp)
{
    PDXGK_CHILD_PDO_EXTENSION ChildExt;
    PIO_STACK_LOCATION        Stack;
    NTSTATUS                  Status;

    PAGED_CODE();

    ChildExt = ((PDXGK_CHILD_PDO_OBJECT)DeviceObject->DeviceExtension)->Child;
    Stack    = IoGetCurrentIrpStackLocation(Irp);

    DXGKRNL_TRACE("DxgkpChildPdoPnpDispatch: PDO %p Minor=%u ChildUid=%lu\n",
                  DeviceObject, Stack->MinorFunction,
                  ChildExt->Descriptor.ChildUid);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_ID:
        {
            PVOID IdBuffer = NULL;
            Status = DxgkpChildPdoQueryId(
                         ChildExt,
                         Stack->Parameters.QueryId.IdType,
                         &IdBuffer);

            if (NT_SUCCESS(Status))
            {
                Irp->IoStatus.Information = (ULONG_PTR)IdBuffer;
            }
            else if (Status == STATUS_NOT_SUPPORTED)
            {
                /* Leave Information as-is for unsupported ID types. */
                Status = Irp->IoStatus.Status;
            }

            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_QUERY_DEVICE_RELATIONS:
        {
            if (Stack->Parameters.QueryDeviceRelations.Type ==
                TargetDeviceRelation)
            {
                /*
                 * TargetDeviceRelation: return a single-element
                 * DEVICE_RELATIONS pointing at this PDO itself.
                 */
                PDEVICE_RELATIONS Rel;
                Rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(
                          PagedPool,
                          sizeof(DEVICE_RELATIONS),
                          TAG_DXGK_RESOURCES);
                if (Rel == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                }
                else
                {
                    Rel->Count     = 1;
                    Rel->Objects[0] = DeviceObject;
                    ObReferenceObject(DeviceObject);
                    Irp->IoStatus.Information = (ULONG_PTR)Rel;
                    Status = STATUS_SUCCESS;
                }
            }
            else
            {
                /* BusRelations, EjectionRelations, etc. not applicable. */
                Status = Irp->IoStatus.Status;
            }

            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_QUERY_CAPABILITIES:
        {
            /*
             * Fill in minimal device capabilities for the child PDO.
             */
            PDEVICE_CAPABILITIES DevCaps =
                Stack->Parameters.DeviceCapabilities.Capabilities;

            if (DevCaps != NULL)
            {
                BOOLEAN Monitor = ChildExt->Descriptor.ChildDeviceType == TypeVideoOutput;

                DevCaps->DeviceD1        = FALSE;
                DevCaps->DeviceD2        = FALSE;
                DevCaps->EjectSupported  = FALSE;
                DevCaps->Removable       = Monitor &&
                    !DxgkpIsInternalVideoOutput(ChildExt->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology);
                /* Instance ID is only sibling-unique: PnP must prepend the
                 * parent prefix (two adapters both expose monitor UID 1). */
                DevCaps->UniqueID        = FALSE;
                DevCaps->SilentInstall   = TRUE;
                DevCaps->RawDeviceOK     = Monitor;
                DevCaps->SurpriseRemovalOK = TRUE;
                DevCaps->WakeFromD0      = FALSE;
                DevCaps->WakeFromD1      = FALSE;
                DevCaps->WakeFromD2      = FALSE;
                DevCaps->WakeFromD3      = FALSE;

                DevCaps->Address         = ChildExt->Descriptor.ChildUid;

                /* All device power states supported. */
                DevCaps->DeviceState[PowerSystemWorking] = PowerDeviceD0;
                DevCaps->DeviceState[PowerSystemSleeping1] = PowerDeviceD0;
                DevCaps->DeviceState[PowerSystemSleeping2] = PowerDeviceD3;
                DevCaps->DeviceState[PowerSystemSleeping3] = PowerDeviceD3;
                DevCaps->DeviceState[PowerSystemHibernate] = PowerDeviceD3;
                DevCaps->DeviceState[PowerSystemShutdown]  = PowerDeviceD3;
            }

            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_START_DEVICE:
        {
            DXGKRNL_TRACE("DxgkpChildPdoPnpDispatch: START_DEVICE ChildUid=%lu\n",
                          ChildExt->Descriptor.ChildUid);
            DxgkpChildPublishMonitor(DeviceObject, ChildExt);
            /* While its driver was replaced, the monitor may have refused a power request */
            if (ChildExt->ParentAdapter != NULL && ChildExt->Descriptor.ChildDeviceType == TypeVideoOutput &&
                (ChildExt->DevicePowerState == PowerDeviceD3) !=
                (InterlockedCompareExchange(&ChildExt->ParentAdapter->ConsoleDisplayOff, 0, 0) != FALSE))
            {
                DxgkpChildFollowDisplayState(ChildExt->ParentAdapter, DeviceObject);
            }
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_STOP_DEVICE:
        {
            DXGKRNL_TRACE("DxgkpChildPdoPnpDispatch: STOP_DEVICE ChildUid=%lu\n",
                          ChildExt->Descriptor.ChildUid);
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_SURPRISE_REMOVAL:
        {
            DxgkpChildWithdrawMonitor(DeviceObject);
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_REMOVE_DEVICE:
        {
            DXGKRNL_TRACE("DxgkpChildPdoPnpDispatch: REMOVE_DEVICE ChildUid=%lu\n",
                          ChildExt->Descriptor.ChildUid);

            BOOLEAN Delete = TRUE;
            BOOLEAN Reconnect = FALSE;

            DxgkpChildWithdrawMonitor(DeviceObject);
            if (ChildExt->ParentAdapter != NULL)
            {
                KIRQL OldIrql;
                KeAcquireSpinLock(&ChildExt->ParentAdapter->ChildListLock,
                                  &OldIrql);
                ASSERT(!(ChildExt->Reported && ChildExt->ReconnectPending));
                if (ChildExt->DeviceObject == DeviceObject)
                {
                    if (ChildExt->Reported)
                    {
                        Delete = FALSE;
                    }
                    else
                    {
                        ChildExt->DeviceObject = NULL;
                        Reconnect = ChildExt->ReconnectPending;
                        ChildExt->ReconnectPending = FALSE;
                    }
                }
                KeReleaseSpinLock(&ChildExt->ParentAdapter->ChildListLock,
                                  OldIrql);
                if (Reconnect)
                    IoInvalidateDeviceRelations(ChildExt->ParentAdapter->PhysicalDeviceObject, BusRelations);
            }

            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);

            /* Delete the device object after completing the IRP. */
            if (Delete)
                DxgkpDeleteChildDeviceObject(DeviceObject);
            return Status;
        }

        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
        {
            /* No resources required for monitor child PDOs. */
            Irp->IoStatus.Information = 0;
            Status = STATUS_SUCCESS;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_QUERY_DEVICE_TEXT:
        {
            /*
             * Return a friendly device description text.  The PnP
             * manager uses this for display in Device Manager.
             */
            if (Stack->Parameters.QueryDeviceText.DeviceTextType ==
                DeviceTextDescription)
            {
                UCHAR Edid[128 * (1 + DXGKP_EDID_MAX_EXTENSIONS)];
                WCHAR Name[14];
                WCHAR Text[40];
                ULONG EdidLength;
                SIZE_T Bytes;
                PWCHAR Buf;

                Name[0] = UNICODE_NULL;
                if (DxgkpChildCopyEdid(ChildExt, Edid, &EdidLength))
                    DxgkpEdidMonitorName(Edid, Name);
                if (ChildExt->Descriptor.ChildDeviceType == TypeVideoOutput &&
                    DxgkpIsInternalVideoOutput(ChildExt->Descriptor.ChildCapabilities.Type.VideoOutput.InterfaceTechnology))
                    RtlStringCchCopyW(Text, RTL_NUMBER_OF(Text), L"Integrated Monitor");
                else if (Name[0] != UNICODE_NULL)
                    RtlStringCchPrintfW(Text, RTL_NUMBER_OF(Text), L"Generic Monitor (%s)", Name);
                else
                    RtlStringCchCopyW(Text, RTL_NUMBER_OF(Text), L"Generic Monitor");
                Bytes = (wcslen(Text) + 1) * sizeof(WCHAR);
                Buf = (PWCHAR)ExAllocatePoolWithTag(PagedPool, Bytes, TAG_DXGK_RESOURCES);
                if (Buf != NULL)
                {
                    RtlCopyMemory(Buf, Text, Bytes);
                    Irp->IoStatus.Information = (ULONG_PTR)Buf;
                    Status = STATUS_SUCCESS;
                }
                else
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                }
            }
            else
            {
                Status = Irp->IoStatus.Status;
            }

            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        case IRP_MN_QUERY_INTERFACE:
        {
            /*
             * A child's driver asks for an interface the display miniport
             * provides for that child, named by its UID.  A PDO has nothing
             * below it, so an unanswered query completes as it arrived.
             */
            if (IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType,
                            &DxgkpGuidChildAcpiInterfaceStandard2))
            {
                Status = DxgkpChildQueryAcpiInterface(ChildExt, Stack);
            }
            else
            {
                Status = DxgkpMiniportQueryInterface(ChildExt->ParentAdapter,
                                                     (IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType,
                                                                  &DxgkpGuidDevinterfaceBrightness) ||
                                                      IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType,
                                                                  &DxgkpGuidDevinterfaceBrightness2) ||
                                                      IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType,
                                                                  &DxgkpGuidDevinterfaceBrightness3)) ?
                                                         DISPLAY_ADAPTER_HW_ID : ChildExt->Descriptor.ChildUid,
                                                     Stack);
            }
            if (Status == STATUS_NOT_SUPPORTED)
                Status = Irp->IoStatus.Status;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }

        default:
        {
            /*
             * For all other PnP minor codes, complete with whatever
             * status is already set.  PDOs do not forward IRPs.
             */
            Status = Irp->IoStatus.Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;
        }
    }
}
