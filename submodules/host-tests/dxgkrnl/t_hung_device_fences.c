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
static DXGKRNL_DEVICE TimedOut;
static DXGKRNL_SYNC_OBJECT TimedOutFence;
static UINT64 TimedOutWord;
static ULONG CancelledDevicePackets;
static DXGKRNL_DEVICE Closed;
static DXGKRNL_SYNC_OBJECT ClosedFence;
static UINT64 ClosedWord;

VOID
VidSchCancelDevicePackets(
    _In_ PDXGKRNL_ADAPTER CancelAdapter,
    _In_ PDXGKRNL_DEVICE CancelDevice,
    _In_ NTSTATUS CompletionStatus)
{
    HOST_CHECK_MSG(CancelAdapter == &Adapter && (CancelDevice == &TimedOut || CancelDevice == &Closed) && CompletionStatus == STATUS_DEVICE_REMOVED,
                   "the timed-out device's packets are cancelled as removed");
    CancelledDevicePackets++;
}

VOID
DxgkContextOrderWakeDevice(
    _In_ PDXGKRNL_DEVICE WokenDevice)
{
    HOST_CHECK_MSG(WokenDevice == &Device || WokenDevice == &TimedOut || WokenDevice == &Closed, "the hung device is woken");
    Wakes++;
}

VOID
DxgkContextOrderQueueDeviceWake(
    _In_ PDXGKRNL_DEVICE WokenDevice)
{
    HOST_CHECK_MSG(WokenDevice == &Device || WokenDevice == &TimedOut || WokenDevice == &Closed, "a fence of the hung device queues its device's wake");
}

static VOID
AddDeviceFence(
    _In_ PDXGKRNL_DEVICE Owner,
    _Out_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ UINT64 *Word,
    _In_ BOOLEAN NoSignalMaxValueOnTdr)
{
    *Word = 5;
    SyncObj->Device = Owner;
    SyncObj->PublicType = D3DDDI_MONITORED_FENCE;
    SyncObj->Info.Type = D3DDDI_MONITORED_FENCE;
    SyncObj->Flags.NoSignalMaxValueOnTdr = NoSignalMaxValueOnTdr;
    SyncObj->MonitoredValueKernelVa = Word;
    SyncObj->FenceValue = 5;
    KeInitializeEvent(&SyncObj->CpuEvent, NotificationEvent, FALSE);
    InsertTailList(&Owner->SyncObjListHead, &SyncObj->DeviceSyncObjListEntry);
}

static VOID
AddFence(
    _Out_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ UINT64 *Word,
    _In_ BOOLEAN NoSignalMaxValueOnTdr)
{
    AddDeviceFence(&Device, SyncObj, Word, NoSignalMaxValueOnTdr);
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

    TimedOut.Adapter = &Adapter;
    TimedOut.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ExInitializeFastMutex(&TimedOut.DeviceMutex);
    InitializeListHead(&TimedOut.SyncObjListHead);
    DxgkDeviceWorkCoreInitializeLedger(&TimedOut.WorkLedger, NULL);
    DxgkSyncWaitCoreInitializeRegistry(&TimedOut.SyncWaitRegistry);
    AddDeviceFence(&TimedOut, &TimedOutFence, &TimedOutWord, FALSE);
    HOST_CHECK_MSG(DxgkDeviceWorkCoreTryTransitionTerminal(&TimedOut.WorkLedger, &TimedOut.ExecutionState,
                                                          D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_HUNG),
                   "the GPU timeout marks the device hung before its engine is reset");
    DxgkDeviceCompleteHungRecovery(&Adapter, &TimedOut);
    HOST_CHECK_MSG(CancelledDevicePackets == 1, "the timed-out device's packets are cancelled once");
    HOST_CHECK_MSG(TimedOutWord == ~(UINT64)0,
                   "after the engine reset the timed-out device's fence page reads the maximum value (0x%llx)",
                   (unsigned long long)TimedOutWord);
    HOST_CHECK_MSG(TimedOutFence.FenceValue == ~(UINT64)0, "the timed-out device's fence reaches the maximum value");
    HOST_CHECK_MSG(TimedOutFence.TdrAffected == 1, "the timed-out device's fence is marked as affected by the reset");
    HOST_CHECK_MSG(Wakes == 2, "the timed-out device is woken");

    Closed.Adapter = &Adapter;
    Closed.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    ExInitializeFastMutex(&Closed.DeviceMutex);
    InitializeListHead(&Closed.SyncObjListHead);
    DxgkDeviceWorkCoreInitializeLedger(&Closed.WorkLedger, NULL);
    DxgkSyncWaitCoreInitializeRegistry(&Closed.SyncWaitRegistry);
    AddDeviceFence(&Closed, &ClosedFence, &ClosedWord, FALSE);
    HOST_CHECK_MSG(DxgkDeviceWorkCoreTryTransitionTerminal(&Closed.WorkLedger, &Closed.ExecutionState,
                                                          D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_HUNG),
                   "the GPU timeout marks the second device hung");
    DxgkDeviceSetExecutionState(&Closed, D3DKMT_DEVICEEXECUTION_STOPPED);
    HOST_CHECK_MSG(Closed.ExecutionState == D3DKMT_DEVICEEXECUTION_STOPPED, "the device closed during its engine reset is stopped");
    DxgkDeviceCompleteHungRecovery(&Adapter, &Closed);
    HOST_CHECK_MSG(CancelledDevicePackets == 2, "the packets of a device closed during its engine reset are cancelled");
    HOST_CHECK_MSG(ClosedFence.TdrAffected == 1, "the fence of a device closed during its engine reset is marked as affected by the reset");
    return HOST_CHECK_DONE();
}
