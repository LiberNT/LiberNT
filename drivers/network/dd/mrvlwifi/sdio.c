/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SDIO transport over sdbuslib: CMD52, CMD53, function enable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define SDIO_CCCR_IOEx      0x02
#define SDIO_CCCR_IORx      0x03
#define SDIO_FBR_BLKSIZE    0x10
#define MRVL_FUNC_ENABLE_TRIES  500

static
NTSTATUS
MrvlSdioDirect(
    _In_ PMRVL_SDIO Sdio,
    _In_ UCHAR Function,
    _In_ BOOLEAN Write,
    _In_ ULONG Address,
    _Inout_ PUCHAR Value)
{
    SDBUS_REQUEST_PACKET Packet;
    NTSTATUS Status;

    ASSERT(Sdio != NULL);
    ASSERT(Value != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (!Sdio->Opened || Address > MRVL_SDIO_MAX_ADDRESS)
    {
        return STATUS_INVALID_PARAMETER;
    }

    SD_INIT_REQUEST_PACKET(&Packet, SDRF_IO_RW_DIRECT);
    Packet.Parameters.IoDirect.Function = Function;
    Packet.Parameters.IoDirect.Write = Write;
    Packet.Parameters.IoDirect.RawMode = FALSE;
    Packet.Parameters.IoDirect.Address = Address;
    Packet.Parameters.IoDirect.DataIn = Write ? *Value : 0;

    Status = SdBusSubmitRequest(Sdio->SdBus.Context, &Packet);
    if (NT_SUCCESS(Status) && !Write)
    {
        *Value = Packet.Parameters.IoDirect.DataOut;
    }
    return Status;
}

static
NTSTATUS
MrvlSdioReadReg(
    _In_ PVOID Context,
    _In_ ULONG Register,
    _Out_ PUCHAR Value)
{
    return MrvlSdioDirect(Context, MRVL_SDIO_FUNCTION, FALSE, Register, Value);
}

static
NTSTATUS
MrvlSdioWriteReg(
    _In_ PVOID Context,
    _In_ ULONG Register,
    _In_ UCHAR Value)
{
    return MrvlSdioDirect(Context, MRVL_SDIO_FUNCTION, TRUE, Register, &Value);
}

static
NTSTATUS
MrvlSdioTransfer(
    _In_ PMRVL_SDIO Sdio,
    _In_ BOOLEAN Write,
    _In_ BOOLEAN BlockMode,
    _In_ ULONG Address,
    _Inout_updates_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    SDBUS_REQUEST_PACKET Packet;
    PMDL Mdl;
    ULONG Count;
    NTSTATUS Status;

    ASSERT(Sdio != NULL);
    ASSERT(Buffer != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (!Sdio->Opened || Length == 0 || Address > MRVL_SDIO_MAX_ADDRESS)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (BlockMode)
    {
        if ((Length % MRVL_SDIO_BLOCK_SIZE) != 0)
        {
            return STATUS_INVALID_PARAMETER;
        }
        Count = Length / MRVL_SDIO_BLOCK_SIZE;
    }
    else
    {
        Count = Length;
    }
    if (Count > (BlockMode ? MRVL_SDIO_MAX_BLOCK_COUNT : MRVL_SDIO_MAX_BYTE_COUNT))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, NULL);
    if (Mdl == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    MmBuildMdlForNonPagedPool(Mdl);

    SD_INIT_REQUEST_PACKET(&Packet, SDRF_IO_RW_EXTENDED);
    Packet.Parameters.IoExtended.Function = MRVL_SDIO_FUNCTION;
    Packet.Parameters.IoExtended.Write = Write;
    Packet.Parameters.IoExtended.BlockMode = BlockMode;
    Packet.Parameters.IoExtended.Increment = FALSE;
    Packet.Parameters.IoExtended.Address = Address;
    Packet.Parameters.IoExtended.BlockCount = Count;
    Packet.Parameters.IoExtended.BlockSize = BlockMode ? MRVL_SDIO_BLOCK_SIZE : 0;
    Packet.Parameters.IoExtended.Mdl = Mdl;

    Status = SdBusSubmitRequest(Sdio->SdBus.Context, &Packet);
    IoFreeMdl(Mdl);
    return Status;
}

static
NTSTATUS
MrvlSdioWritePort(
    _In_ PVOID Context,
    _In_ ULONG Port,
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length)
{
    return MrvlSdioTransfer(Context, TRUE, TRUE, Port, (PUCHAR)Buffer, Length);
}

NTSTATUS
MrvlSdioReadPort(
    _In_ PMRVL_SDIO Sdio,
    _In_ ULONG Port,
    _Out_writes_bytes_(Length) PUCHAR Buffer,
    _In_ ULONG Length)
{
    return MrvlSdioTransfer(Sdio, FALSE, TRUE, Port, Buffer, Length);
}

NTSTATUS
MrvlSdioReadRegs(
    _In_ PMRVL_SDIO Sdio,
    _Out_writes_bytes_(MRVL_MP_REGS_LENGTH) PUCHAR Buffer)
{
    return MrvlSdioTransfer(Sdio, FALSE, FALSE, 0, Buffer, MRVL_MP_REGS_LENGTH);
}

static
VOID
MrvlSdioDelay(
    _In_ PVOID Context,
    _In_ ULONG Microseconds)
{
    LARGE_INTEGER Interval;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (Microseconds < 50)
    {
        KeStallExecutionProcessor(Microseconds);
        return;
    }
    Interval.QuadPart = -(LONGLONG)Microseconds * 10;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

const MRVL_SDIO_OPS MrvlSdioOps =
{
    MrvlSdioReadReg,
    MrvlSdioWriteReg,
    MrvlSdioWritePort,
    MrvlSdioDelay,
};

NTSTATUS
MrvlSdioOpen(
    _In_ PDEVICE_OBJECT Pdo,
    _Out_ PMRVL_SDIO Sdio)
{
    NTSTATUS Status;

    ASSERT(Pdo != NULL);
    ASSERT(Sdio != NULL);

    RtlZeroMemory(Sdio, sizeof(*Sdio));
    Status = SdBusOpenInterface(Pdo,
                                &Sdio->SdBus,
                                sizeof(SDBUS_INTERFACE_STANDARD),
                                SDBUS_INTERFACE_VERSION);
    if (NT_SUCCESS(Status))
    {
        Sdio->Opened = TRUE;
    }
    return Status;
}

VOID
MrvlSdioClose(
    _Inout_ PMRVL_SDIO Sdio)
{
    ASSERT(Sdio != NULL);
    ASSERT(!Sdio->InterruptRegistered);

    if (Sdio->Opened && Sdio->SdBus.InterfaceDereference != NULL)
    {
        Sdio->SdBus.InterfaceDereference(Sdio->SdBus.Context);
    }
    RtlZeroMemory(Sdio, sizeof(*Sdio));
}

static
NTSTATUS
MrvlSdioSetCallback(
    _In_ PMRVL_SDIO Sdio,
    _In_ PDEVICE_OBJECT Pdo,
    _In_opt_ PSDBUS_CALLBACK_ROUTINE Routine,
    _In_opt_ PVOID Context)
{
    SDBUS_INTERFACE_PARAMETERS Params;

    if (Sdio->SdBus.InitializeInterface == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Size = sizeof(Params);
    Params.SdioFlags = SDIO_FLAG_DO_NOT_MANAGE_IO_ENABLE;
    Params.TargetObject = Pdo;
    Params.DeviceGeneratesInterrupts = Routine != NULL;
    Params.CallbackAtDpcLevel = Routine != NULL;
    Params.CallbackRoutine = Routine;
    Params.CallbackRoutineContext = Context;
    return Sdio->SdBus.InitializeInterface(Sdio->SdBus.Context, &Params);
}

NTSTATUS
MrvlSdioEnableInterrupt(
    _Inout_ PMRVL_SDIO Sdio,
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PSDBUS_CALLBACK_ROUTINE Routine,
    _In_ PVOID Context)
{
    NTSTATUS Status;

    ASSERT(Sdio != NULL);
    ASSERT(Pdo != NULL);
    ASSERT(Routine != NULL);
    ASSERT(Sdio->Opened);
    ASSERT(!Sdio->InterruptRegistered);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = MrvlSdioSetCallback(Sdio, Pdo, Routine, Context);
    if (NT_SUCCESS(Status))
    {
        Sdio->InterruptRegistered = TRUE;
        Sdio->InterruptPdo = Pdo;
    }
    return Status;
}

VOID
MrvlSdioDisableInterrupt(
    _Inout_ PMRVL_SDIO Sdio)
{
    NTSTATUS Status;

    ASSERT(Sdio != NULL);
    ASSERT(Sdio->InterruptRegistered);
    ASSERT(Sdio->InterruptPdo != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Status = MrvlSdioSetCallback(Sdio, Sdio->InterruptPdo, NULL, NULL);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
    KeFlushQueuedDpcs();
    Sdio->InterruptRegistered = FALSE;
    Sdio->InterruptPdo = NULL;
}

NTSTATUS
MrvlSdioSetFunctionInterrupt(
    _In_ PMRVL_SDIO Sdio,
    _In_ BOOLEAN Enable)
{
    SDBUS_REQUEST_PACKET Packet;

    ASSERT(Sdio != NULL);
    ASSERT(Sdio->Opened);
    ASSERT(Sdio->InterruptRegistered);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    SD_INIT_REQUEST_PACKET(&Packet, SDRF_SET_PROPERTY);
    Packet.Parameters.GetSetProperty.Property = SDP_FUNCTION_INT_ENABLE;
    Packet.Parameters.GetSetProperty.Buffer = &Enable;
    Packet.Parameters.GetSetProperty.Length = sizeof(Enable);
    return SdBusSubmitRequest(Sdio->SdBus.Context, &Packet);
}

VOID
MrvlSdioAcknowledgeInterrupt(
    _In_ PMRVL_SDIO Sdio)
{
    NTSTATUS Status;

    ASSERT(Sdio != NULL);
    ASSERT(Sdio->InterruptRegistered);
    ASSERT(Sdio->SdBus.AcknowledgeInterrupt != NULL);

    Status = Sdio->SdBus.AcknowledgeInterrupt(Sdio->SdBus.Context);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
}

NTSTATUS
MrvlSdioEnableFunction(
    _In_ PMRVL_SDIO Sdio)
{
    UCHAR Enable, Ready;
    ULONG Tries;
    NTSTATUS Status;

    Status = MrvlSdioDirect(Sdio, 0, FALSE, SDIO_CCCR_IOEx, &Enable);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Enable |= (UCHAR)(1u << MRVL_SDIO_FUNCTION);
    Status = MrvlSdioDirect(Sdio, 0, TRUE, SDIO_CCCR_IOEx, &Enable);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    for (Tries = 0; Tries < MRVL_FUNC_ENABLE_TRIES; Tries++)
    {
        Status = MrvlSdioDirect(Sdio, 0, FALSE, SDIO_CCCR_IORx, &Ready);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        if (Ready & (1u << MRVL_SDIO_FUNCTION))
        {
            return STATUS_SUCCESS;
        }
        MrvlSdioDelay(Sdio, 10000);
    }

    Enable &= (UCHAR)~(1u << MRVL_SDIO_FUNCTION);
    (VOID)MrvlSdioDirect(Sdio, 0, TRUE, SDIO_CCCR_IOEx, &Enable);
    return STATUS_DEVICE_NOT_READY;
}

NTSTATUS
MrvlSdioSetBlockSize(
    _In_ PMRVL_SDIO Sdio,
    _In_ ULONG BlockSize)
{
    UCHAR Low = (UCHAR)BlockSize;
    UCHAR High = (UCHAR)(BlockSize >> 8);
    UCHAR VerifyLow, VerifyHigh;
    ULONG Fbr = MRVL_SDIO_FUNCTION * 0x100 + SDIO_FBR_BLKSIZE;
    NTSTATUS Status;

    if (BlockSize == 0 || BlockSize > 0x0FFF)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = MrvlSdioDirect(Sdio, 0, TRUE, Fbr, &Low);
    if (NT_SUCCESS(Status))
    {
        Status = MrvlSdioDirect(Sdio, 0, TRUE, Fbr + 1, &High);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlSdioDirect(Sdio, 0, FALSE, Fbr, &VerifyLow);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlSdioDirect(Sdio, 0, FALSE, Fbr + 1, &VerifyHigh);
    }
    if (NT_SUCCESS(Status) && (VerifyLow != Low || VerifyHigh != High))
    {
        Status = STATUS_DEVICE_DATA_ERROR;
    }
    return Status;
}
