/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device hung by a GPU timeout signals its monitored fences to the maximum value
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/context.c"
#include <hostrt.h>

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Device;
static DXGKRNL_SYNC_OBJECT Signaled;
static DXGKRNL_SYNC_OBJECT Kept;
static UINT64 SignaledWord;
static UINT64 KeptWord;
static ULONG Wakes;

VOID
DxgkContextOrderWakeDevice(
    _In_ PDXGKRNL_DEVICE WokenDevice)
{
    HOST_CHECK_MSG(WokenDevice == &Device, "the hung device is woken");
    Wakes++;
}

VOID
DxgkContextOrderQueueDeviceWake(
    _In_ PDXGKRNL_DEVICE WokenDevice)
{
    HOST_CHECK_MSG(WokenDevice == &Device, "a fence of the hung device queues its device's wake");
}

static VOID
AddFence(
    _Out_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ UINT64 *Word,
    _In_ BOOLEAN NoSignalMaxValueOnTdr)
{
    *Word = 5;
    SyncObj->Device = &Device;
    SyncObj->PublicType = D3DDDI_MONITORED_FENCE;
    SyncObj->Info.Type = D3DDDI_MONITORED_FENCE;
    SyncObj->Flags.NoSignalMaxValueOnTdr = NoSignalMaxValueOnTdr;
    SyncObj->MonitoredValueKernelVa = Word;
    SyncObj->FenceValue = 5;
    KeInitializeEvent(&SyncObj->CpuEvent, NotificationEvent, FALSE);
    InsertTailList(&Device.SyncObjListHead, &SyncObj->DeviceSyncObjListEntry);
}

int main(void)
{
    Device.Adapter = &Adapter;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ExInitializeFastMutex(&Device.DeviceMutex);
    InitializeListHead(&Device.SyncObjListHead);
    DxgkDeviceWorkCoreInitializeLedger(&Device.WorkLedger, NULL);
    DxgkSyncWaitCoreInitializeRegistry(&Device.SyncWaitRegistry);
    AddFence(&Signaled, &SignaledWord, FALSE);
    AddFence(&Kept, &KeptWord, TRUE);

    DxgkDeviceSetExecutionState(&Device, D3DKMT_DEVICEEXECUTION_HUNG);

    HOST_CHECK_MSG(Device.ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG, "the device is hung");
    HOST_CHECK_MSG(SignaledWord == ~(UINT64)0, "the fence page of a signalable fence reads the maximum value");
    HOST_CHECK_MSG(Signaled.FenceValue == ~(UINT64)0, "a signalable fence reaches the maximum value");
    HOST_CHECK_MSG(Signaled.TdrAffected == 1, "a signalable fence is marked as affected by the reset");
    HOST_CHECK_MSG(KeptWord == 5, "the fence page of a NoSignalMaxValueOnTdr fence keeps its value");
    HOST_CHECK_MSG(Kept.FenceValue == 5, "a NoSignalMaxValueOnTdr fence keeps its value");
    HOST_CHECK_MSG(Kept.TdrAffected == 1, "a NoSignalMaxValueOnTdr fence is marked as affected by the reset");
    HOST_CHECK_MSG(Wakes == 1, "the device is woken once");
    return HOST_CHECK_DONE();
}
