/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Power, bridge and reset control for the render-only miniport's V3D
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <ntddk.h>
#include <dispmprt.h>
#include "wddm_hw.h"
#include <libernt/rpiq_mailbox.h>

/* BCM2711 addresses from the brcm,bcm2711-pm node (pm, asb) and the VideoCore mailbox. */
#define V3D42_MBOX_BASE        0xfe00b880ULL
#define V3D42_PM_GRAFX         0xfe10010cULL
#define V3D42_ASB_V3D          0xfec11008ULL

enum
{
    TagGetClockState = 0x00030001, TagSetClockState = 0x00038001, TagGetMeasuredRate = 0x00030047,
    TagGetDomainState = 0x00030030, TagSetDomainState = 0x00038030,
    ClockV3d = 5, DomainV3d = 11,
    PmPassword = 0x5a000000, GrafxV3dReset = 0x40,
    AsbStop = 1, AsbStoppedEmpty = 7, AsbRunning = 4,
    IntMaskSet = 0x60
};

static BOOLEAN
V3d42Property(V3D42_HW *Hw, ULONG Tag, ULONG Id, PULONG Value)
{
    ULONG Buffer[8];

    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL && Hw->FirmwareMailbox);
    Buffer[0] = 8 * sizeof(ULONG);
    Buffer[1] = 0;
    Buffer[2] = Tag;
    Buffer[3] = 2 * sizeof(ULONG);
    Buffer[4] = 0;
    Buffer[5] = Id;
    Buffer[6] = *Value;
    Buffer[7] = 0;
    if (!NT_SUCCESS(RpiqFirmwareProperty(Hw->FirmwareMailbox, Buffer, sizeof(Buffer)))) return FALSE;
    if (Buffer[0] != sizeof(Buffer) || Buffer[1] != 0x80000000 || Buffer[2] != Tag ||
        Buffer[3] != 2 * sizeof(ULONG) || Buffer[4] != (0x80000000 | 2 * sizeof(ULONG)) ||
        (Buffer[5] != Id && (Tag != TagSetDomainState || Buffer[5] != 0)) || Buffer[7] != 0)
    {
        return FALSE;
    }
    *Value = Buffer[6];
    return TRUE;
}

static ULONG
V3d42ClockRate(V3D42_HW *Hw)
{
    ULONG State = MAXULONG, Rate = MAXULONG;
    if (!V3d42Property(Hw, TagGetClockState, ClockV3d, &State) || State != 1 ||
        !V3d42Property(Hw, TagGetMeasuredRate, ClockV3d, &Rate) || Rate == MAXULONG)
        return 0;
    return Rate;
}

static BOOLEAN
V3d42SetClock(V3D42_HW *Hw, ULONG On)
{
    ULONG Value = On;
    return V3d42Property(Hw, TagSetClockState, ClockV3d, &Value) && Value == On;
}

static BOOLEAN
V3d42BridgeStop(PULONG Control, BOOLEAN Stop)
{
    ULONG Value = READ_REGISTER_ULONG(Control);
    if (Value == MAXULONG) return FALSE;
    WRITE_REGISTER_ULONG(Control, PmPassword | (Value & 0x00fffffe) | (Stop ? AsbStop : 0));
    for (ULONG Poll = 0; Poll <= 5; ++Poll)
    {
        Value = READ_REGISTER_ULONG(Control);
        if (Value != MAXULONG && (Value & 3) == (Stop ? 3u : 0u)) return TRUE;
        KeStallExecutionProcessor(1);
    }
    return FALSE;
}

static BOOLEAN
V3d42StopBridges(V3D42_HW *Hw)
{
    return V3d42BridgeStop(Hw->Asb, TRUE) && V3d42BridgeStop(Hw->Asb + 1, TRUE) &&
           READ_REGISTER_ULONG(Hw->Asb) == AsbStoppedEmpty && READ_REGISTER_ULONG(Hw->Asb + 1) == AsbStoppedEmpty;
}

static BOOLEAN
V3d42StartBridges(V3D42_HW *Hw)
{
    if (!V3d42ClockRate(Hw) || !V3d42BridgeStop(Hw->Asb + 1, FALSE) || !V3d42BridgeStop(Hw->Asb, FALSE) ||
        READ_REGISTER_ULONG(Hw->Asb + 1) != AsbRunning || READ_REGISTER_ULONG(Hw->Asb) != AsbRunning)
        return FALSE;
    /* Reset leaves sources such as SPILLUSE unmasked on the shared line; waits unmask only what they arm. */
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)Hw->Hub + IntMaskSet), MAXULONG);
    WRITE_REGISTER_ULONG((PULONG)((PUCHAR)Hw->Core + IntMaskSet), MAXULONG);
    return TRUE;
}

static NTSTATUS
V3d42PowerOn(V3D42_HW *Hw)
{
    PHYSICAL_ADDRESS Address;
    NTSTATUS Status;
    ULONG State = MAXULONG;

    Address.QuadPart = V3D42_MBOX_BASE;
    Status = RpiqFirmwareOpen(Address, &Hw->FirmwareMailbox);
    if (!NT_SUCCESS(Status)) return Status;
    Address.QuadPart = V3D42_PM_GRAFX;
    Hw->Grafx = MmMapIoSpace(Address, sizeof(ULONG), MmNonCached);
    Address.QuadPart = V3D42_ASB_V3D;
    Hw->Asb = MmMapIoSpace(Address, 2 * sizeof(ULONG), MmNonCached);
    if (!Hw->Grafx || !Hw->Asb) return STATUS_INSUFFICIENT_RESOURCES;

    if (!V3d42Property(Hw, TagGetDomainState, DomainV3d, &State) || State > 1) return STATUS_DEVICE_NOT_READY;
    if (!State)
    {
        State = 1;
        Hw->PoweredOn = TRUE;
        if (!V3d42Property(Hw, TagSetDomainState, DomainV3d, &State))
            return STATUS_DEVICE_POWER_FAILURE;
        State = MAXULONG;
        if (!V3d42Property(Hw, TagGetDomainState, DomainV3d, &State) || State != 1)
            return STATUS_DEVICE_POWER_FAILURE;
    }
    if (READ_REGISTER_ULONG(Hw->Grafx) == MAXULONG || !(READ_REGISTER_ULONG(Hw->Grafx) & GrafxV3dReset) ||
        READ_REGISTER_ULONG(Hw->Asb) != AsbStoppedEmpty || READ_REGISTER_ULONG(Hw->Asb + 1) != AsbStoppedEmpty)
        return STATUS_DEVICE_NOT_READY;
    if (!V3d42StartBridges(Hw))
    {
        (VOID)V3d42StopBridges(Hw);
        return STATUS_DEVICE_HARDWARE_ERROR;
    }
    Hw->Open = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
V3d42ResetHardware(V3D42_HW *Hw)
{
    ULONG Value, Actual, Rate;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Hw || !Hw->Open) return STATUS_INVALID_DEVICE_STATE;
    Hw->Open = FALSE;
    if (!V3d42StopBridges(Hw)) return STATUS_DEVICE_HARDWARE_ERROR;
    for (ULONG Phase = 0; Phase < 4; ++Phase)
    {
        if (!V3d42SetClock(Hw, Phase & 1)) goto Failed;
        if (!(Phase & 1))
        {
            Value = READ_REGISTER_ULONG(Hw->Grafx);
            if (Value == MAXULONG) goto Failed;
            Value = (Value & 0x00ffffbf) | (Phase ? GrafxV3dReset : 0);
            WRITE_REGISTER_ULONG(Hw->Grafx, PmPassword | Value);
            Actual = READ_REGISTER_ULONG(Hw->Grafx);
            if (Actual == MAXULONG || ((Actual ^ Value) & GrafxV3dReset)) goto Failed;
        }
        else if (Phase == 1)
        {
            /* Hold reset for at least 32 V3D clock cycles. */
            Rate = V3d42ClockRate(Hw);
            if (Rate < 1000000) goto Failed;
            KeStallExecutionProcessor(1 + 31999999 / Rate);
        }
    }
    if (!V3d42StartBridges(Hw)) goto Failed;
    Hw->Open = TRUE;
    return STATUS_SUCCESS;
Failed:
    (VOID)V3d42StopBridges(Hw);
    return STATUS_DEVICE_HARDWARE_ERROR;
}

NTSTATUS
V3d42CloseHardware(V3D42_HW *Hw)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG State = 0;
    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    NT_ASSERT(!Hw->Open || (Hw->Asb && Hw->FirmwareMailbox));
    NT_ASSERT(!Hw->PoweredOn || (Hw->Asb && Hw->FirmwareMailbox && Hw->Grafx));
    if ((Hw->Open || Hw->PoweredOn) && !V3d42StopBridges(Hw)) Status = STATUS_DEVICE_HARDWARE_ERROR;
    else if (Hw->PoweredOn)
    {
        (VOID)V3d42Property(Hw, TagSetDomainState, DomainV3d, &State);
        State = MAXULONG;
        if (!V3d42Property(Hw, TagGetDomainState, DomainV3d, &State) || State)
            Status = STATUS_DEVICE_POWER_FAILURE;
    }
    if (Hw->Asb) MmUnmapIoSpace(Hw->Asb, 2 * sizeof(ULONG));
    if (Hw->Grafx) MmUnmapIoSpace(Hw->Grafx, sizeof(ULONG));
    if (Hw->FirmwareMailbox) RpiqFirmwareClose(Hw->FirmwareMailbox);
    if (Hw->Core) MmUnmapIoSpace(Hw->Core, 0x4000);
    if (Hw->Hub) MmUnmapIoSpace(Hw->Hub, 0x4000);
    RtlZeroMemory(Hw, sizeof(*Hw));
    return Status;
}

NTSTATUS
V3d42OpenHardware(V3D42_HW *Hw, PDXGKRNL_INTERFACE Interface, PDEVICE_OBJECT Pdo)
{
    DXGK_DEVICE_INFO Info = {0};
    PHYSICAL_ADDRESS Hub = {0}, Core = {0};
    BOOLEAN Interrupt = FALSE;
    PCM_PARTIAL_RESOURCE_LIST Resources;
    ULONG I;
    NTSTATUS Status;

    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Hw || !Interface || !Interface->DxgkCbGetDeviceInformation || !Pdo)
        return STATUS_INVALID_PARAMETER;
    if (Hw->Hub || Hw->Core || Hw->FirmwareMailbox || Hw->Open) return STATUS_INVALID_DEVICE_STATE;
    Status = Interface->DxgkCbGetDeviceInformation(Interface->DeviceHandle, &Info);
    if (!NT_SUCCESS(Status)) return Status;
    if (Info.PhysicalDeviceObject != Pdo || !Info.TranslatedResourceList ||
        Info.TranslatedResourceList->Count != 1)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Resources = &Info.TranslatedResourceList->List[0].PartialResourceList;
    for (I = 0; I < Resources->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR R = &Resources->PartialDescriptors[I];
        if (R->Type == CmResourceTypeInterrupt)
        {
            if (Interrupt || (R->Flags & (CM_RESOURCE_INTERRUPT_MESSAGE | CM_RESOURCE_INTERRUPT_LATCHED)))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            Interrupt = TRUE;
        }
        if (R->Type != CmResourceTypeMemory || R->u.Memory.Length < 0x4000)
            continue;
        if (R->u.Memory.Start.QuadPart == 0xfec00000)
        {
            Hub = R->u.Memory.Start;
            if (R->u.Memory.Length >= 0x8000) Core.QuadPart = Hub.QuadPart + 0x4000;
        }
        if (R->u.Memory.Start.QuadPart == 0xfec04000) Core = R->u.Memory.Start;
    }
    if (!Hub.QuadPart || !Core.QuadPart || !Interrupt) return STATUS_DEVICE_CONFIGURATION_ERROR;
    Hw->Hub = MmMapIoSpace(Hub, 0x4000, MmNonCached);
    Hw->Core = MmMapIoSpace(Core, 0x4000, MmNonCached);
    Status = Hw->Hub && Hw->Core ? V3d42PowerOn(Hw) : STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        Hw->HubIdent[1] = READ_REGISTER_ULONG((PULONG)Hw->Hub + 3);
        if (Hw->HubIdent[1] != 0x000e1124)
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        else
        {
            for (I = 0; I < RTL_NUMBER_OF(Hw->HubIdent); ++I)
                if (I != 1) Hw->HubIdent[I] = READ_REGISTER_ULONG((PULONG)Hw->Hub + 2 + I);
            for (I = 0; I < RTL_NUMBER_OF(Hw->CoreIdent); ++I)
                Hw->CoreIdent[I] = READ_REGISTER_ULONG((PULONG)Hw->Core + I);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        NTSTATUS Cleanup = V3d42CloseHardware(Hw);
        if (!NT_SUCCESS(Cleanup)) return Cleanup;
    }
    return Status;
}
