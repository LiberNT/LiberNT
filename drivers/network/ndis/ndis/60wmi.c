/*
 * PROJECT:     LiberNT NDIS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The power switches of an NDIS 6 adapter, which Windows offers through WMI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ndis6_internal.h"
#include <wmilib.h>
#include <wmistr.h>
#include <wmidata.h>

static const GUID Ndis6SwitchGuids[Ndis6SwitchMaximum] =
{
    MSPower_DeviceEnableGuid,
    MSPower_DeviceWakeEnableGuid,
    MSNdis_DeviceWakeOnMagicPacketOnlyGuid
};

C_ASSERT(MSPower_DeviceEnable_SIZE == sizeof(BOOLEAN));
C_ASSERT(MSPower_DeviceWakeEnable_SIZE == sizeof(BOOLEAN));
C_ASSERT(MSNdis_DeviceWakeOnMagicPacketOnly_SIZE == sizeof(BOOLEAN));
C_ASSERT(MSPower_DeviceEnable_Enable_ID == 1);
C_ASSERT(MSPower_DeviceWakeEnable_Enable_ID == 1);
C_ASSERT(MSNdis_DeviceWakeOnMagicPacketOnly_EnableWakeOnMagicPacketOnly_ID == 1);

static ULONG
Ndis6ListPowerSwitches(
    _In_ PNDIS6_ADAPTER_EXT Ext,
    _Out_writes_to_(Ndis6SwitchMaximum, return) WMIGUIDREGINFO *List)
{
    ULONG Count = 0;
    ULONG Switch;

    for (Switch = 0; Switch < Ndis6SwitchMaximum; Switch++)
    {
        if (!Ndis6HasPowerSwitch(Ext, (NDIS6_POWER_SWITCH)Switch))
            continue;
        List[Count].Guid = &Ndis6SwitchGuids[Switch];
        List[Count].InstanceCount = 1;
        List[Count].Flags = 0;
        Count++;
    }
    return Count;
}

static NDIS6_POWER_SWITCH
Ndis6SwitchFromIndex(
    _In_ PNDIS6_ADAPTER_EXT Ext,
    _In_ ULONG GuidIndex)
{
    WMIGUIDREGINFO List[Ndis6SwitchMaximum];
    ULONG Count = Ndis6ListPowerSwitches(Ext, List);

    ASSERT(GuidIndex < Count);
    UNREFERENCED_PARAMETER(Count);
    return (NDIS6_POWER_SWITCH)(List[GuidIndex].Guid - Ndis6SwitchGuids);
}

static PNDIS6_ADAPTER_EXT
Ndis6SwitchAdapter(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PNDIS6_ADAPTER_EXT Ext = NDIS6_EXT((PLOGICAL_ADAPTER)DeviceObject->DeviceExtension);

    ASSERT(Ext != NULL);
    return Ext;
}

static NTSTATUS NTAPI
Ndis6QuerySwitchRegistration(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PULONG RegFlags,
    _Inout_ PUNICODE_STRING InstanceName,
    _Out_ PUNICODE_STRING *RegistryPath,
    _Inout_ PUNICODE_STRING MofResourceName,
    _Out_ PDEVICE_OBJECT *Pdo)
{
    UNREFERENCED_PARAMETER(InstanceName);
    UNREFERENCED_PARAMETER(MofResourceName);

    *RegFlags = WMIREG_FLAG_INSTANCE_PDO;
    *RegistryPath = NULL;
    *Pdo = Ndis6SwitchAdapter(DeviceObject)->Adapter->NdisMiniportBlock.PhysicalDeviceObject;
    ASSERT(*Pdo != NULL);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Ndis6QuerySwitchData(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ ULONG GuidIndex,
    _In_ ULONG InstanceIndex,
    _In_ ULONG InstanceCount,
    _Out_writes_opt_(InstanceCount) PULONG InstanceLengthArray,
    _In_ ULONG BufferAvail,
    _Out_writes_bytes_opt_(BufferAvail) PUCHAR Buffer)
{
    PNDIS6_ADAPTER_EXT Ext = Ndis6SwitchAdapter(DeviceObject);
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;

    ASSERT(InstanceIndex == 0 && InstanceCount == 1);
    UNREFERENCED_PARAMETER(InstanceIndex);
    UNREFERENCED_PARAMETER(InstanceCount);

    if (Buffer != NULL && InstanceLengthArray != NULL && BufferAvail >= sizeof(BOOLEAN))
    {
        *(PBOOLEAN)Buffer = Ndis6QueryPowerSwitch(Ext, Ndis6SwitchFromIndex(Ext, GuidIndex));
        *InstanceLengthArray = sizeof(BOOLEAN);
        Status = STATUS_SUCCESS;
    }
    return WmiCompleteRequest(DeviceObject, Irp, Status, sizeof(BOOLEAN), IO_NO_INCREMENT);
}

static NTSTATUS NTAPI
Ndis6SetSwitchData(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ ULONG GuidIndex,
    _In_ ULONG InstanceIndex,
    _In_ ULONG BufferSize,
    _In_reads_bytes_(BufferSize) PUCHAR Buffer)
{
    PNDIS6_ADAPTER_EXT Ext = Ndis6SwitchAdapter(DeviceObject);
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    ASSERT(InstanceIndex == 0);
    UNREFERENCED_PARAMETER(InstanceIndex);

    if (BufferSize >= sizeof(BOOLEAN))
        Status = Ndis6SetPowerSwitch(Ext, Ndis6SwitchFromIndex(Ext, GuidIndex), *(PBOOLEAN)Buffer != FALSE);
    return WmiCompleteRequest(DeviceObject, Irp, Status, 0, IO_NO_INCREMENT);
}

static NTSTATUS NTAPI
Ndis6SetSwitchItem(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _In_ ULONG GuidIndex,
    _In_ ULONG InstanceIndex,
    _In_ ULONG DataItemId,
    _In_ ULONG BufferSize,
    _In_reads_bytes_(BufferSize) PUCHAR Buffer)
{
    if (DataItemId != 1)
        return WmiCompleteRequest(DeviceObject, Irp, STATUS_WMI_ITEMID_NOT_FOUND, 0, IO_NO_INCREMENT);
    return Ndis6SetSwitchData(DeviceObject, Irp, GuidIndex, InstanceIndex, BufferSize, Buffer);
}

VOID
Ndis6RegisterPowerSwitches(
    _Inout_ PNDIS6_ADAPTER_EXT Ext)
{
    WMIGUIDREGINFO List[Ndis6SwitchMaximum];
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Ndis6ListPowerSwitches(Ext, List) == 0)
        return;
    Status = IoWMIRegistrationControl(Ext->Adapter->NdisMiniportBlock.DeviceObject, WMIREG_ACTION_REGISTER);
    if (NT_SUCCESS(Status))
        InterlockedExchange(&Ext->SwitchesRegistered, TRUE);
    else
        DbgPrint("NDIS6: no power switches: 0x%08lx\n", (ULONG)Status);
}

/* Returns when no request for a switch is left */
VOID
Ndis6DeregisterPowerSwitches(
    _Inout_ PNDIS6_ADAPTER_EXT Ext)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (InterlockedExchange(&Ext->SwitchesRegistered, FALSE))
        (VOID)IoWMIRegistrationControl(Ext->Adapter->NdisMiniportBlock.DeviceObject, WMIREG_ACTION_DEREGISTER);
}

/* FALSE when the request belongs to the drivers below */
BOOLEAN
Ndis6DispatchPowerSwitch(
    _In_ PNDIS6_ADAPTER_EXT Ext,
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp,
    _Out_ PNTSTATUS Status)
{
    WMIGUIDREGINFO List[Ndis6SwitchMaximum];
    SYSCTL_IRP_DISPOSITION Disposition = IrpForward;
    WMILIB_CONTEXT Context;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.GuidList = List;
    Context.GuidCount = Ndis6ListPowerSwitches(Ext, List);
    Context.QueryWmiRegInfo = Ndis6QuerySwitchRegistration;
    Context.QueryWmiDataBlock = Ndis6QuerySwitchData;
    Context.SetWmiDataBlock = Ndis6SetSwitchData;
    Context.SetWmiDataItem = Ndis6SetSwitchItem;
    if (Context.GuidCount == 0)
        return FALSE;

    *Status = WmiSystemControl(&Context, DeviceObject, Irp, &Disposition);
    if (Disposition == IrpNotCompleted)
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Disposition == IrpProcessed || Disposition == IrpNotCompleted;
}
