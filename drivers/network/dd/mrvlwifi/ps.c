/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell firmware power save: PS_MODE_ENH, sleep confirm and host wake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

static
VOID
MrvlPsPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlPsGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

BOOLEAN
MrvlPsValidLevel(
    _In_ ULONG Level)
{
    return Level == DOT11_POWER_SAVING_NO_POWER_SAVING ||
           Level == DOT11_POWER_SAVING_FAST_PSP ||
           Level == DOT11_POWER_SAVING_MAX_PSP ||
           Level == DOT11_POWER_SAVING_MAXIMUM_LEVEL;
}

ULONG
MrvlPsBuildMode(
    _In_ BOOLEAN Enable,
    _Out_writes_bytes_(MRVL_PS_ENABLE_BODY_LENGTH) PUCHAR Body)
{
    PUCHAR Param;

    ASSERT(Body != NULL);

    MrvlPsPutLe16(Body, Enable ? MRVL_PS_ACTION_EN_AUTO_PS : MRVL_PS_ACTION_DIS_AUTO_PS);
    MrvlPsPutLe16(Body + 2, MRVL_PS_BITMAP_STA_PS);
    if (!Enable)
    {
        return MRVL_PS_DISABLE_BODY_LENGTH;
    }

    MrvlPsPutLe16(Body + 4, MRVL_PS_TLV_PS_PARAM);
    MrvlPsPutLe16(Body + 6, MRVL_PS_PARAM_LENGTH);
    Param = Body + MRVL_PS_DISABLE_BODY_LENGTH + MRVL_PS_TLV_HDR_LEN;
    MrvlPsPutLe16(Param, 0);
    MrvlPsPutLe16(Param + 2, MRVL_PS_MULTIPLE_DTIMS);
    MrvlPsPutLe16(Param + 4, MRVL_PS_BEACON_MISS_TIMEOUT);
    MrvlPsPutLe16(Param + 6, 0);
    MrvlPsPutLe16(Param + 8, 0);
    MrvlPsPutLe16(Param + 10, MRVL_PS_MODE_AUTO);
    MrvlPsPutLe16(Param + 12, MRVL_PS_DELAY_TO_PS_MS);
    ASSERT(Param + MRVL_PS_PARAM_LENGTH == Body + MRVL_PS_ENABLE_BODY_LENGTH);
    return MRVL_PS_ENABLE_BODY_LENGTH;
}

BOOLEAN
MrvlPsCardAwake(
    _In_ PMRVL_ADAPTER Adapter)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(Adapter->PsState >= MRVL_PS_AWAKE && Adapter->PsState <= MRVL_PS_WAKING);

    return Adapter->PsState == MRVL_PS_AWAKE || Adapter->PsState == MRVL_PS_PRE_SLEEP;
}

VOID
MrvlPsInterrupted(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    if (Adapter->PsState == MRVL_PS_ASLEEP || Adapter->PsState == MRVL_PS_WAKING)
    {
        Adapter->PsState = MRVL_PS_AWAKE;
    }
}

VOID
MrvlPsHandleEvent(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG EventId)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(EventId == MRVL_EVENT_PS_SLEEP || EventId == MRVL_EVENT_PS_AWAKE);

    if (EventId == MRVL_EVENT_PS_SLEEP)
    {
        Adapter->PsState = MRVL_PS_PRE_SLEEP;
    }
    else if (Adapter->PsState != MRVL_PS_SLEEP_CONFIRM)
    {
        Adapter->PsState = MRVL_PS_AWAKE;
    }
}

BOOLEAN
MrvlPsHandleResponse(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    USHORT Result;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    if (Adapter->PsState != MRVL_PS_SLEEP_CONFIRM ||
        Length < MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN ||
        MrvlPsGetLe16(Packet + 4) != (MRVL_CMD_802_11_PS_MODE_ENH | MRVL_CMD_RET_BIT))
    {
        return FALSE;
    }
    Result = MrvlPsGetLe16(Packet + 10);
    if (Result != MRVL_CMD_RESULT_OK)
    {
        DPRINT1("MRVL: sleep confirm refused (%u)\n", Result);
    }
    Adapter->PsState = Result == MRVL_CMD_RESULT_OK ? MRVL_PS_ASLEEP : MRVL_PS_AWAKE;
    return TRUE;
}

static
NTSTATUS
MrvlPsSendSleepConfirmLocked(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    UCHAR Body[MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH];
    ULONG WireLength;
    NTSTATUS Status;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(Adapter->PsState == MRVL_PS_PRE_SLEEP);

    MrvlPsPutLe16(Body, MRVL_PS_ACTION_SLEEP_CONFIRM);
    MrvlPsPutLe16(Body + 2, MRVL_PS_RESP_NEEDED);
    Adapter->CmdSequence = (Adapter->CmdSequence + 1) & MRVL_CMD_SEQ_MASK;
    Status = MrvlCmdBuild(Adapter->CmdBuffer, MRVL_CMD_WIRE_MAX, MRVL_CMD_802_11_PS_MODE_ENH, Adapter->CmdSequence,
                          Body, sizeof(Body), &WireLength);
    ASSERT(NT_SUCCESS(Status));
    if (NT_SUCCESS(Status))
    {
        Status = MrvlSdioOps.WritePort(&Adapter->Sdio, Adapter->IoPort + MRVL_CTRL_PORT, Adapter->CmdBuffer, WireLength);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: sleep confirm failed (0x%08lx)\n", Status);
        return Status;
    }
    Adapter->PsState = MRVL_PS_SLEEP_CONFIRM;
    return STATUS_SUCCESS;
}

static
NTSTATUS
MrvlPsRequestWakeLocked(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONGLONG Now)
{
    NTSTATUS Status;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(Adapter->PsState == MRVL_PS_ASLEEP);

    Status = MrvlSdioOps.WriteReg(&Adapter->Sdio, MRVL_REG_CONFIGURATION, MRVL_CONFIGURATION_HOST_POWER_UP);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: card wake failed (0x%08lx)\n", Status);
        return Status;
    }
    Adapter->PsWakeStart = Now;
    Adapter->PsState = MRVL_PS_WAKING;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlPsServiceLocked(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ BOOLEAN SendPending,
    _In_ ULONGLONG Now)
{
    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));

    switch (Adapter->PsState)
    {
        case MRVL_PS_PRE_SLEEP:
            return MrvlPsSendSleepConfirmLocked(Adapter);
        case MRVL_PS_ASLEEP:
            return SendPending ? MrvlPsRequestWakeLocked(Adapter, Now) : STATUS_SUCCESS;
        case MRVL_PS_WAKING:
            ASSERT(Now >= Adapter->PsWakeStart);
            if (Now - Adapter->PsWakeStart < MRVL_PS_WAKE_TIMEOUT_100NS)
            {
                return STATUS_SUCCESS;
            }
            DPRINT1("MRVL: card did not wake\n");
            Adapter->PsState = MRVL_PS_ASLEEP;
            return STATUS_IO_TIMEOUT;
        default:
            ASSERT(Adapter->PsState == MRVL_PS_AWAKE || Adapter->PsState == MRVL_PS_SLEEP_CONFIRM);
            return STATUS_SUCCESS;
    }
}

NTSTATUS
MrvlPsWakeLocked(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG TimeoutMs)
{
    ULONG Tries = TimeoutMs / (MRVL_CMD_POLL_DELAY_US / 1000);
    ULONG Waited = 0;
    BOOLEAN Got;
    NTSTATUS Status;

    ASSERT(MRVL_CMD_LOCK_HELD(Adapter));
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    for (;;)
    {
        switch (Adapter->PsState)
        {
            case MRVL_PS_AWAKE:
                return STATUS_SUCCESS;
            case MRVL_PS_PRE_SLEEP:
                Status = MrvlPsSendSleepConfirmLocked(Adapter);
                break;
            case MRVL_PS_ASLEEP:
                Status = MrvlPsRequestWakeLocked(Adapter, KeQueryInterruptTime());
                break;
            default:
                ASSERT(Adapter->PsState == MRVL_PS_SLEEP_CONFIRM || Adapter->PsState == MRVL_PS_WAKING);
                ASSERT(Adapter->Sdio.InterruptRegistered);
                if (InterlockedExchange(&Adapter->CardInterruptPending, 0) != 0)
                {
                    MrvlPsInterrupted(Adapter);
                    Status = MrvlIoDrain(Adapter, &Got);
                    MrvlSdioAcknowledgeInterrupt(&Adapter->Sdio);
                    if (Got)
                    {
                        DPRINT1("MRVL: unexpected command response dropped\n");
                    }
                    break;
                }
                if (Waited >= Tries)
                {
                    DPRINT1("MRVL: card did not wake for a command (state %ld)\n", Adapter->PsState);
                    if (Adapter->PsState == MRVL_PS_WAKING)
                    {
                        Adapter->PsState = MRVL_PS_ASLEEP;
                    }
                    return STATUS_IO_TIMEOUT;
                }
                MrvlSdioOps.Delay(&Adapter->Sdio, MRVL_CMD_POLL_DELAY_US);
                Waited++;
                Status = STATUS_SUCCESS;
                break;
        }
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
}

NDIS_STATUS
MrvlPsSetLevel(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Level)
{
    UCHAR Body[MRVL_PS_ENABLE_BODY_LENGTH];
    ULONG Length;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MrvlPsValidLevel(Adapter->PowerSavingLevel));

    if (!MrvlPsValidLevel(Level))
    {
        return NDIS_STATUS_INVALID_DATA;
    }
    if ((Level != DOT11_POWER_SAVING_NO_POWER_SAVING) != (Adapter->PowerSavingLevel != DOT11_POWER_SAVING_NO_POWER_SAVING))
    {
        Length = MrvlPsBuildMode(Level != DOT11_POWER_SAVING_NO_POWER_SAVING, Body);
        Status = MrvlCmdExchange(Adapter, MRVL_CMD_802_11_PS_MODE_ENH, Body, Length, NULL, 0, NULL);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("MRVL: power saving level %lu failed (0x%08lx)\n", Level, Status);
            return NDIS_STATUS_FAILURE;
        }
    }
    Adapter->PowerSavingLevel = Level;
    return NDIS_STATUS_SUCCESS;
}
