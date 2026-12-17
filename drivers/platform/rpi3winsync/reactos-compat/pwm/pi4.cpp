/*
 * PROJECT:     LiberNT Raspberry Pi audio
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Pi 4 headphone resources and firmware PWM clock ownership
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifndef UNIT_TEST
#include "driver.h"
#include "rpi_audio_platform.h"
extern "C" {
#include <libernt/rpiq_mailbox.h>
}

static NTSTATUS
Pi4Memory(IO_RESOURCE_DESCRIPTOR *Descriptor, ULONG64 Base, ULONG64 Bytes)
{
    if (!Bytes || Bytes > MAXULONG || Base > MAXLONGLONG - Bytes)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->Type = CmResourceTypeMemory;
    Descriptor->ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptor->Flags = CM_RESOURCE_MEMORY_READ_WRITE;
    Descriptor->u.Memory.Length = (ULONG)Bytes;
    Descriptor->u.Memory.Alignment = 1;
    Descriptor->u.Memory.MinimumAddress.QuadPart = Base;
    Descriptor->u.Memory.MaximumAddress.QuadPart = Base + Bytes - 1;
    return STATUS_SUCCESS;
}

NTSTATUS
Rpi4PwmFilterRequirements(WDFIORESREQLIST Requirements)
{
    IO_RESOURCE_DESCRIPTOR Descriptors[5];
    FDT_DRIVER_TREE Tree;
    ULONG64 Base, Bytes, Type, Spi, Flags;
    ULONG Mask, Length;
    const VOID *Interrupts;
    const CHAR *Names;
    NTSTATUS Status;

    PAGED_CODE();
    RtlZeroMemory(Descriptors, sizeof(Descriptors));
    Status = FdtDriverOpenByAddress("brcm,bcm2835-dma", 0xfe007000, &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    Names = static_cast<const CHAR *>(
        FdtGetProperty(&Tree.Fdt, Tree.Node, "interrupt-names", &Length));
    if (!Names || Length < 5 || RtlCompareMemory(Names, "dma0", 5) != 5)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    Interrupts = FdtGetProperty(&Tree.Fdt, Tree.Node, "interrupts", &Length);
    if (!FdtReadU32(&Tree.Fdt, Tree.Node, "brcm,dma-channel-mask", &Mask) ||
        !(Mask & 1) ||
        !FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) || Bytes < 0x100 ||
        !Interrupts || !FdtReadCells(Interrupts, Length, 0, 1, &Type) ||
        !FdtReadCells(Interrupts, Length, 1, 1, &Spi) ||
        !FdtReadCells(Interrupts, Length, 2, 1, &Flags) ||
        Type != 0 || Spi != 80 || Flags != 4)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    if (NT_SUCCESS(Status))
        Status = Pi4Memory(&Descriptors[0], Base, 0x100);
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        return Status;

    Descriptors[3].Type = CmResourceTypeInterrupt;
    Descriptors[3].ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptors[3].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    Descriptors[3].u.Interrupt.MinimumVector = (ULONG)Spi + 32;
    Descriptors[3].u.Interrupt.MaximumVector = (ULONG)Spi + 32;
    Descriptors[4].Type = CmResourceTypeDma;
    Descriptors[4].ShareDisposition = CmResourceShareDeviceExclusive;
    Descriptors[4].Flags = CM_RESOURCE_DMA_V3;
    Descriptors[4].u.DmaV3.Channel = 0;
    Descriptors[4].u.DmaV3.RequestLine = 1;
    Descriptors[4].u.DmaV3.TransferWidth = Width32Bits;

    Status = FdtDriverOpenByAddress("brcm,bcm2835-pwm", 0xfe20c800, &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) ||
        Bytes < sizeof(PWM_REGS))
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else
        Status = Pi4Memory(&Descriptors[1], Base, sizeof(PWM_REGS));
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = FdtDriverOpenByCompatible("brcm,bcm2711-cprman", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) ||
        Bytes < 0xa0 + sizeof(CM_PWM_REGS) || Base > MAXLONGLONG - 0xa8)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else
        Status = Pi4Memory(&Descriptors[2], Base + 0xa0, sizeof(CM_PWM_REGS));
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        return Status;

    for (ULONG Index = 0; Index < WdfIoResourceRequirementsListGetCount(Requirements); ++Index)
    {
        WDFIORESLIST List = WdfIoResourceRequirementsListGetIoResList(Requirements, Index);
        while (WdfIoResourceListGetCount(List))
            WdfIoResourceListRemove(List, 0);
        for (ULONG Item = 0; Item < RTL_NUMBER_OF(Descriptors); ++Item)
        {
            Status = WdfIoResourceListAppendDescriptor(List, &Descriptors[Item]);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }
    return STATUS_SUCCESS;
}
#endif

NTSTATUS
RpiPwmValidateAudioConfig(PDEVICE_CONTEXT Context,
                         PBCM_PWM_AUDIO_CONFIG Config,
                         PULONG PacketSize)
{
    if (!Config->RequestedBufferSize || Config->RequestedBufferSize > DMA_BUFFER_SIZE ||
        !Config->NotificationsPerBuffer ||
        Config->RequestedBufferSize % Config->NotificationsPerBuffer ||
        Config->PwmRange != 2268)
        return STATUS_INVALID_PARAMETER;

    ULONG Bytes = Config->RequestedBufferSize / Config->NotificationsPerBuffer;
    if (Bytes <= AUDIO_PACKET_LAST_CHUNK_SIZE || Bytes % 8)
        return STATUS_INVALID_PARAMETER;

    ULONG Packets = DMA_BUFFER_SIZE / Bytes;
    if (Packets < 2 || Packets > Context->dmaMaxPackets)
        return STATUS_INVALID_PARAMETER;

    Context->dmaNumPackets = Packets;
    Context->dmaPacketsToPrimePreset = Packets / 4;
    if (!Context->dmaPacketsToPrimePreset)
        Context->dmaPacketsToPrimePreset = 1;
    *PacketSize = Bytes;
    return STATUS_SUCCESS;
}

static NTSTATUS
Pi4ClockProperty(PDEVICE_CONTEXT Context, ULONG Tag, PULONG Value)
{
    ULONG Message[9] = {0};
    ULONG Bytes = Tag == 0x38002 ? sizeof(Message) : sizeof(Message) - sizeof(ULONG);
    NTSTATUS Status;

    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Context->firmwareMailbox)
    {
        DbgPrint("bcm2836pwm: Pi 4 clock request without firmware mailbox\n");
        return STATUS_DEVICE_NOT_READY;
    }
    Message[0] = Bytes;
    Message[2] = Tag;
    Message[3] = Bytes - 6 * sizeof(ULONG);
    Message[5] = 10;
    Message[6] = *Value;
    if (Tag == 0x38002)
        Message[7] = 1;
    Status = RpiqFirmwareProperty(Context->firmwareMailbox, Message, Bytes);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "bcm2836pwm: clock tag %08lx failed %08lx\n", Tag, Status);
        return Status;
    }
    if (Message[1] != 0x80000000 || Message[2] != Tag ||
        !(Message[4] & 0x80000000) || (Message[4] & 0x7fffffff) < 8 ||
        Message[5] != 10)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    *Value = Message[6];
    return STATUS_SUCCESS;
}

NTSTATUS
Rpi4PwmAudioClock(PDEVICE_CONTEXT Context, BOOLEAN Enable)
{
    ULONG Value;
    NTSTATUS Status;

    NT_ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Enable && !Context->audioClockOwned)
    {
        Context->savedClockRate = 0;
        Status = Pi4ClockProperty(Context, 0x30002, &Context->savedClockRate);
        if (!NT_SUCCESS(Status))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "bcm2836pwm: PWM clock query status=%08lx rate=%lu\n",
                       Status, Context->savedClockRate);
            return Status;
        }
        Context->savedClockState = 0;
        Status = Pi4ClockProperty(Context, 0x30001, &Context->savedClockState);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Context->savedClockState & 2)
            return STATUS_NOT_SUPPORTED;
        if (!Context->savedClockRate && (Context->savedClockState & 1))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "bcm2836pwm: running PWM clock has no configured rate\n");
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
        Context->audioClockOwned = TRUE;
    }
    if (!Context->audioClockOwned)
        return STATUS_SUCCESS;

    if (!Enable)
    {
        Value = 0;
        Status = Pi4ClockProperty(Context, 0x38001, &Value);
        if (!NT_SUCCESS(Status) || (Value & 3))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "bcm2836pwm: disabling PWM clock for restore failed %08lx state=%08lx\n",
                       Status, Value);
            return NT_SUCCESS(Status) ? STATUS_DEVICE_CONFIGURATION_ERROR : Status;
        }
    }

    Value = Enable ? 125000000 : Context->savedClockRate;
    Status = Pi4ClockProperty(Context, 0x38002, &Value);
    if (NT_SUCCESS(Status) && Value != (Enable ? 125000000 : Context->savedClockRate))
        Status = STATUS_NOT_SUPPORTED;
    if (NT_SUCCESS(Status))
    {
        Value = Enable ? 1 : Context->savedClockState & 1;
        Status = Pi4ClockProperty(Context, 0x38001, &Value);
        if (NT_SUCCESS(Status) && (Value & 3) !=
            (Enable ? 1u : Context->savedClockState & 1))
        {
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                       "bcm2836pwm: PWM clock state=%08lx, expected=%08lx\n",
                       Value, Enable ? 1u : Context->savedClockState & 1);
            Status = STATUS_DEVICE_CONFIGURATION_ERROR;
        }
    }
    if (NT_SUCCESS(Status) && !Enable)
        Context->audioClockOwned = FALSE;
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("bcm2836pwm: Pi 4 clock %s failed: %08lx\n",
                 Enable ? "enable" : "restore", Status);
        if (Enable)
        {
            NTSTATUS Restore = Rpi4PwmAudioClock(Context, FALSE);
            if (!NT_SUCCESS(Restore))
                DbgPrint("bcm2836pwm: Pi 4 clock rollback failed: %08lx\n", Restore);
        }
    }
    return Status;
}

#ifndef UNIT_TEST
NTSTATUS
Rpi4PwmPrepare(PDEVICE_CONTEXT Context)
{
    FDT_DRIVER_TREE Tree;
    ULONG64 Base, Bytes;
    PHYSICAL_ADDRESS Address;
    PULONG Registers;
    ULONG Value;
    NTSTATUS Status;

    PAGED_CODE();
    NT_ASSERT(Context->bcm2711 && Context->dmaChannelRegs);
    if (READ_REGISTER_ULONG(&Context->dmaChannelRegs->CS) & DMA_CS_ACTIVE)
        return STATUS_DEVICE_BUSY;
    Status = FdtDriverOpenByCompatible("brcm,bcm2711-gpio", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) ||
        Bytes < 0x14 || Base > MAXLONGLONG - 0x14)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    FdtDriverClose(&Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    Address.QuadPart = Base + 0x10;
    Registers = static_cast<PULONG>(MmMapIoSpace(Address, sizeof(ULONG), MmNonCached));
    if (!Registers)
        return STATUS_INSUFFICIENT_RESOURCES;
    Value = READ_REGISTER_ULONG(Registers);
    MmUnmapIoSpace(Registers, sizeof(ULONG));
    if ((Value & 0x3f) != 0x24)
    {
        DbgPrint("bcm2836pwm: Pi 4 firmware has not selected headphone pins: %08lx\n", Value);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    Address.QuadPart = 0xfe204e00;
    Registers = static_cast<PULONG>(MmMapIoSpace(Address, sizeof(ULONG), MmNonCached));
    if (!Registers)
        return STATUS_INSUFFICIENT_RESOURCES;
    Value = READ_REGISTER_ULONG(Registers);
    MmUnmapIoSpace(Registers, sizeof(ULONG));
    if (!(Value & (1u << 23)))
    {
        DbgPrint("bcm2836pwm: Pi 4 DREQ1 is assigned to DSI0\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    Status = FdtDriverOpenByCompatible("brcm,bcm2835-mbox", &Tree);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!FdtDriverReadReg(&Tree, Tree.Node, 0, &Base, &Bytes) ||
        Bytes < 0x40 || Base > MAXLONGLONG)
        Status = STATUS_DEVICE_CONFIGURATION_ERROR;
    else
    {
        Address.QuadPart = Base;
        Status = RpiqFirmwareOpen(Address, &Context->firmwareMailbox);
    }
    FdtDriverClose(&Tree);
    return Status;
}
#endif

NTSTATUS
Rpi4PwmRelease(PDEVICE_CONTEXT Context)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PAGED_CODE();
    if (Context->firmwareMailbox)
    {
        Status = Rpi4PwmAudioClock(Context, FALSE);
        RpiqFirmwareClose(Context->firmwareMailbox);
        Context->firmwareMailbox = NULL;
        Context->audioClockOwned = FALSE;
    }
    return Status;
}
