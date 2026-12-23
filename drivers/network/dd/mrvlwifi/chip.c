/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     88W8797 bring-up: firmware download, polled host commands, hardware specification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

#define MRVL_HW_SPEC_ADDRESS_OFFSET     8
#define MRVL_HW_SPEC_FW_RELEASE_OFFSET  18
#define MRVL_HW_SPEC_FW_CAP_OFFSET      34
#define MRVL_HW_SPEC_DOT11N_CAP_OFFSET  38
#define MRVL_HW_SPEC_MCS_OFFSET         42
#define MRVL_HW_SPEC_MP_END_PORT_OFFSET 43
#define MRVL_HW_SPEC_MIN_LENGTH         45
#define MRVL_HW_SPEC_BODY_LENGTH        63

PVOID
MrvlAllocate(
    _In_ SIZE_T Size)
{
    PVOID Buffer = ExAllocatePoolWithTag(NonPagedPool, Size, MRVL_TAG);

    if (Buffer != NULL)
    {
        RtlZeroMemory(Buffer, Size);
    }
    return Buffer;
}

VOID
MrvlFree(
    _In_ PVOID Buffer)
{
    ASSERT(Buffer != NULL);
    ExFreePoolWithTag(Buffer, MRVL_TAG);
}

static
NTSTATUS
MrvlReadFirmwareFile(
    _Outptr_result_bytebuffer_(*Size) PUCHAR *Buffer,
    _Out_ PULONG Size)
{
    UNICODE_STRING FileName = RTL_CONSTANT_STRING(MRVL_FW_PATH);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    FILE_STANDARD_INFORMATION FileInfo;
    HANDLE Handle;
    NTSTATUS Status;
    PUCHAR Data;
    ULONG Length;

    *Buffer = NULL;
    *Size = 0;

    InitializeObjectAttributes(&ObjectAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle,
                          GENERIC_READ | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ,
                          FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
                          NULL,
                          0);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = ZwQueryInformationFile(Handle, &IoStatus, &FileInfo, sizeof(FileInfo), FileStandardInformation);
    if (!NT_SUCCESS(Status) || FileInfo.EndOfFile.HighPart != 0 || FileInfo.EndOfFile.LowPart == 0)
    {
        ZwClose(Handle);
        return NT_SUCCESS(Status) ? STATUS_FILE_INVALID : Status;
    }

    Length = FileInfo.EndOfFile.LowPart;
    Data = MrvlAllocate(Length);
    if (Data == NULL)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Data, Length, NULL, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status) || IoStatus.Information != Length)
    {
        MrvlFree(Data);
        return NT_SUCCESS(Status) ? STATUS_END_OF_FILE : Status;
    }

    *Buffer = Data;
    *Size = Length;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlCmdExchangeTimeout(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT CmdId,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_writes_bytes_to_opt_(ResponseCapacity, *ResponseLength) PUCHAR Response,
    _In_ ULONG ResponseCapacity,
    _Out_opt_ PULONG ResponseLength,
    _In_ ULONG TimeoutMs)
{
    ULONG WireLength = 0;
    ULONG Tries;
    ULONG Waited;
    ULONG RespBodyLength;
    BOOLEAN Got = FALSE;
    USHORT Sequence = 0;
    USHORT Result;
    const UCHAR *RespBody;
    PCSTR Step = "wake";
    NTSTATUS Status;

    ASSERT(Adapter != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    if (ResponseLength != NULL)
    {
        *ResponseLength = 0;
    }

    KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);

    Status = MrvlPsWakeLocked(Adapter, TimeoutMs);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Adapter->PsState == MRVL_PS_AWAKE);
        Adapter->CmdSequence = (Adapter->CmdSequence + 1) & MRVL_CMD_SEQ_MASK;
        Sequence = Adapter->CmdSequence;
        ASSERT((Sequence & ~MRVL_CMD_SEQ_MASK) == 0);
        Step = "build";
        Status = MrvlCmdBuild(Adapter->CmdBuffer, MRVL_CMD_WIRE_MAX, CmdId, Sequence, Body, BodyLength, &WireLength);
    }
    if (NT_SUCCESS(Status))
    {
        Step = "write command";
        Status = MrvlSdioOps.WritePort(&Adapter->Sdio, Adapter->IoPort + MRVL_CTRL_PORT, Adapter->CmdBuffer, WireLength);
    }
    Tries = TimeoutMs / (MRVL_CMD_POLL_DELAY_US / 1000);
    for (Waited = 0; NT_SUCCESS(Status) && !Got; Waited++)
    {
        Step = "wait response";
        Status = MrvlIoDrain(Adapter, &Got);
        if (NT_SUCCESS(Status) && !Got)
        {
            if (Waited >= Tries)
            {
                Status = STATUS_IO_TIMEOUT;
                break;
            }
            MrvlSdioOps.Delay(&Adapter->Sdio, MRVL_CMD_POLL_DELAY_US);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: command 0x%04x sequence %u failed at '%s' (0x%08lx), wire %lu, polls %lu\n",
                CmdId, Sequence, Step, Status, WireLength, Waited);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlCmdParseResponse(Adapter->RespBuffer, MRVL_FW_SCRATCH_SIZE, CmdId, Sequence, &Result, &RespBody, &RespBodyLength);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("MRVL: command 0x%04x sequence %u: bad response (0x%08lx)\n", CmdId, Sequence, Status);
        }
    }
    if (NT_SUCCESS(Status) && Result != MRVL_CMD_RESULT_OK)
    {
        DPRINT1("MRVL: command 0x%04x failed with firmware result %u\n", CmdId, Result);
        Status = STATUS_UNSUCCESSFUL;
    }
    if (NT_SUCCESS(Status) && Response != NULL)
    {
        if (RespBodyLength > ResponseCapacity)
        {
            RespBodyLength = ResponseCapacity;
        }
        RtlCopyMemory(Response, RespBody, RespBodyLength);
        if (ResponseLength != NULL)
        {
            *ResponseLength = RespBodyLength;
        }
    }

    if (Adapter->PsState == MRVL_PS_PRE_SLEEP)
    {
        MrvlIoWake(Adapter);
    }
    KeReleaseMutex(&Adapter->CmdLock, FALSE);
    MrvlIoIndicateRx(Adapter);
    return Status;
}

NTSTATUS
MrvlCmdExchange(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT CmdId,
    _In_reads_bytes_opt_(BodyLength) const UCHAR *Body,
    _In_ ULONG BodyLength,
    _Out_writes_bytes_to_opt_(ResponseCapacity, *ResponseLength) PUCHAR Response,
    _In_ ULONG ResponseCapacity,
    _Out_opt_ PULONG ResponseLength)
{
    return MrvlCmdExchangeTimeout(Adapter, CmdId, Body, BodyLength, Response, ResponseCapacity, ResponseLength, MRVL_CMD_TIMEOUT_MS);
}

NTSTATUS
MrvlSetMacControl(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ USHORT Action)
{
    UCHAR Body[4] = { (UCHAR)Action, (UCHAR)(Action >> 8), 0, 0 };

    return MrvlCmdExchange(Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL);
}

static
NTSTATUS
MrvlGetHardwareSpec(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Spec[MRVL_HW_SPEC_BODY_LENGTH + 64];
    UCHAR Request[MRVL_HW_SPEC_BODY_LENGTH] = {0};
    ULONG Length;
    NTSTATUS Status;

    Status = MrvlCmdExchange(Adapter, MRVL_CMD_GET_HW_SPEC, Request, sizeof(Request), Spec, sizeof(Spec), &Length);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (Length < MRVL_HW_SPEC_MIN_LENGTH)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }

    RtlCopyMemory(Adapter->PermanentAddress, Spec + MRVL_HW_SPEC_ADDRESS_OFFSET, MRVL_ADDRESS_LENGTH);
    RtlCopyMemory(Adapter->CurrentAddress, Adapter->PermanentAddress, MRVL_ADDRESS_LENGTH);
    Adapter->FwRelease = (ULONG)Spec[MRVL_HW_SPEC_FW_RELEASE_OFFSET] |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 1] << 8) |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 2] << 16) |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 3] << 24);
    Adapter->FwCapInfo = (ULONG)Spec[MRVL_HW_SPEC_FW_CAP_OFFSET] |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_CAP_OFFSET + 1] << 8) |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_CAP_OFFSET + 2] << 16) |
                         ((ULONG)Spec[MRVL_HW_SPEC_FW_CAP_OFFSET + 3] << 24);
    Adapter->Dot11nDevCap = (ULONG)Spec[MRVL_HW_SPEC_DOT11N_CAP_OFFSET] |
                            ((ULONG)Spec[MRVL_HW_SPEC_DOT11N_CAP_OFFSET + 1] << 8) |
                            ((ULONG)Spec[MRVL_HW_SPEC_DOT11N_CAP_OFFSET + 2] << 16) |
                            ((ULONG)Spec[MRVL_HW_SPEC_DOT11N_CAP_OFFSET + 3] << 24);
    Adapter->DevMcsSupport = Spec[MRVL_HW_SPEC_MCS_OFFSET];
    Adapter->MpEndPort = (USHORT)(Spec[MRVL_HW_SPEC_MP_END_PORT_OFFSET] |
                                  (Spec[MRVL_HW_SPEC_MP_END_PORT_OFFSET + 1] << 8));
    return MrvlPortsSetEndPort(&Adapter->Ports, Adapter->MpEndPort);
}

static
NTSTATUS
MrvlSetHtTxConfig(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Body[MRVL_HT_TX_CFG_BODY_LENGTH] = {0};
    USHORT Config;

    ASSERT(Adapter != NULL);

    if ((Adapter->FwCapInfo & MRVL_FW_CAP_11N) == 0)
    {
        return STATUS_SUCCESS;
    }
    Config = MrvlAssocHtTxConfig(Adapter->FwCapInfo, Adapter->Dot11nDevCap);
    Body[0] = (UCHAR)MRVL_CMD_ACT_SET;
    Body[2] = (UCHAR)Config;
    Body[3] = (UCHAR)(Config >> 8);
    return MrvlCmdExchange(Adapter, MRVL_CMD_11N_CFG, Body, sizeof(Body), NULL, 0, NULL);
}

static
VOID
MrvlChipDisableInterrupts(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(Adapter != NULL);

    if (!Adapter->Sdio.InterruptRegistered)
    {
        return;
    }
    (VOID)MrvlSdioOps.WriteReg(&Adapter->Sdio, MRVL_REG_HOST_INT_MASK, 0);
    (VOID)MrvlSdioSetFunctionInterrupt(&Adapter->Sdio, FALSE);
    MrvlSdioDisableInterrupt(&Adapter->Sdio);
    InterlockedExchange(&Adapter->CardInterruptPending, 0);
}

static
NTSTATUS
MrvlChipEnableInterrupts(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    NTSTATUS Status;

    ASSERT(Adapter != NULL);
    ASSERT(!Adapter->Sdio.InterruptRegistered);

    Status = MrvlSdioEnableInterrupt(&Adapter->Sdio, Adapter->Pdo, MrvlIoCardInterrupt, Adapter);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MrvlSdioSetFunctionInterrupt(&Adapter->Sdio, TRUE);
    if (!NT_SUCCESS(Status))
    {
        MrvlSdioDisableInterrupt(&Adapter->Sdio);
        return Status;
    }
    Status = MrvlSdioOps.WriteReg(&Adapter->Sdio, MRVL_REG_HOST_INT_MASK, MRVL_HOST_INT_ENABLE);
    if (!NT_SUCCESS(Status))
    {
        MrvlChipDisableInterrupts(Adapter);
    }
    return Status;
}

NTSTATUS
MrvlChipBringUp(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    static const MRVL_SDIO_REGS Regs = MRVL_SDIO_REGS_87XX;
    PUCHAR Image = NULL;
    ULONG ImageLength;
    BOOLEAN AlreadyRunning;
    UCHAR Value;
    UCHAR Poll = 0;
    UCHAR FwLow = 0;
    UCHAR FwHigh = 0;
    PCSTR Stage = "alloc";
    NTSTATUS Status;

    ASSERT(Adapter != NULL);
    ASSERT(Adapter->Pdo != NULL);

    Adapter->Regs = Regs;
    KeInitializeMutex(&Adapter->CmdLock, 0);
    MrvlPortsInit(&Adapter->Ports, 1, 1, 0xFFFE);

    Adapter->CmdBuffer = MrvlAllocate(MRVL_CMD_WIRE_MAX);
    Adapter->RespBuffer = MrvlAllocate(MRVL_FW_SCRATCH_SIZE);
    Adapter->RxBuffer = MrvlAllocate(MRVL_RX_AGGR_BUFFER_SIZE);
    Adapter->TxWire = MrvlAllocate(MRVL_CMD_WIRE_MAX);
    Adapter->TxFrame = MrvlAllocate(MRVL_RX_FRAME_MAX);
    if (Adapter->CmdBuffer == NULL || Adapter->RespBuffer == NULL || Adapter->RxBuffer == NULL ||
        Adapter->TxWire == NULL || Adapter->TxFrame == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Stage = "sdio open";
    Status = MrvlSdioOpen(Adapter->Pdo, &Adapter->Sdio);
    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }
    Stage = "enable function";
    Status = MrvlSdioEnableFunction(&Adapter->Sdio);
    if (NT_SUCCESS(Status))
    {
        Stage = "block size";
        Status = MrvlSdioSetBlockSize(&Adapter->Sdio, MRVL_SDIO_BLOCK_SIZE);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "io port";
        Status = MrvlSdioReadIoPort(&Adapter->Regs, &MrvlSdioOps, &Adapter->Sdio, &Adapter->IoPort);
    }
    if (NT_SUCCESS(Status))
    {
        (VOID)MrvlSdioOps.ReadReg(&Adapter->Sdio, Adapter->Regs.PollReg, &Poll);
        (VOID)MrvlSdioOps.ReadReg(&Adapter->Sdio, Adapter->Regs.FwStatus0Reg, &FwLow);
        (VOID)MrvlSdioOps.ReadReg(&Adapter->Sdio, Adapter->Regs.FwStatus1Reg, &FwHigh);
        DPRINT("MRVL: card up, io port 0x%06lx, poll reg 0x%02x, firmware status 0x%02x%02x\n",
                Adapter->IoPort, Poll, FwHigh, FwLow);
        Stage = "firmware file";
        Status = MrvlReadFirmwareFile(&Image, &ImageLength);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "firmware download";
        Status = MrvlFwDownload(&Adapter->Regs,
                                &MrvlSdioOps,
                                &Adapter->Sdio,
                                Adapter->IoPort,
                                Image,
                                ImageLength,
                                Adapter->CmdBuffer,
                                &AlreadyRunning);
        MrvlFree(Image);
        DPRINT("MRVL: firmware download (0x%08lx), image %lu bytes, already running %u\n",
               Status, ImageLength, AlreadyRunning);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("MRVL: firmware download failed (0x%08lx)\n", Status);
        }
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "interrupt reset";
        Status = MrvlSdioOps.ReadReg(&Adapter->Sdio, MRVL_REG_HOST_INT_RSR, &Value);
    }
    if (NT_SUCCESS(Status))
    {
        Value |= MRVL_INT_RSR_ALL;
        Status = MrvlSdioOps.WriteReg(&Adapter->Sdio, MRVL_REG_HOST_INT_RSR, Value);
    }
    if (NT_SUCCESS(Status))
    {
        Status = MrvlSdioOps.ReadReg(&Adapter->Sdio, MRVL_REG_MISC_CFG, &Value);
    }
    if (NT_SUCCESS(Status))
    {
        Value |= MRVL_MISC_CFG_AUTO_REENABLE;
        Status = MrvlSdioOps.WriteReg(&Adapter->Sdio, MRVL_REG_MISC_CFG, Value);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "FUNC_INIT";
        Status = MrvlCmdExchange(Adapter, MRVL_CMD_FUNC_INIT, NULL, 0, NULL, 0, NULL);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "GET_HW_SPEC";
        Status = MrvlGetHardwareSpec(Adapter);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "11N_CFG";
        Status = MrvlSetHtTxConfig(Adapter);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "MAC_CONTROL";
        Status = MrvlSetMacControl(Adapter, MRVL_MAC_CONTROL_RX_ON | MRVL_MAC_CONTROL_TX_ON | MRVL_MAC_CONTROL_ETHERNETII);
    }
    if (NT_SUCCESS(Status))
    {
        Stage = "card interrupt";
        Status = MrvlChipEnableInterrupts(Adapter);
    }

    if (!NT_SUCCESS(Status))
    {
        goto Fail;
    }
    return Status;

Fail:
    DPRINT1("MRVL: bring-up failed at %s (0x%08lx)\n", Stage, Status);
    MrvlChipTearDown(Adapter);
    return Status;
}

VOID
MrvlChipTearDown(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(Adapter != NULL);

    MrvlChipDisableInterrupts(Adapter);
    MrvlSdioClose(&Adapter->Sdio);
    if (Adapter->CmdBuffer != NULL)
    {
        MrvlFree(Adapter->CmdBuffer);
        Adapter->CmdBuffer = NULL;
    }
    if (Adapter->RespBuffer != NULL)
    {
        MrvlFree(Adapter->RespBuffer);
        Adapter->RespBuffer = NULL;
    }
    if (Adapter->RxBuffer != NULL)
    {
        MrvlFree(Adapter->RxBuffer);
        Adapter->RxBuffer = NULL;
    }
    if (Adapter->TxWire != NULL)
    {
        MrvlFree(Adapter->TxWire);
        Adapter->TxWire = NULL;
    }
    if (Adapter->TxFrame != NULL)
    {
        MrvlFree(Adapter->TxFrame);
        Adapter->TxFrame = NULL;
    }
}
