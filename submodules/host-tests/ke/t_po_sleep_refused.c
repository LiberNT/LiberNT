/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that refuses the query does not keep the system awake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/po/sleep.c"
#include <hostrt.h>

static DEVICE_NODE RootNode, Node;
static DEVICE_OBJECT Device;
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } Request;
static BOOLEAN Refuse;

PDEVICE_NODE IopRootDeviceNode;
POP_POWER_ACTION PopAction;
SYSTEM_POWER_CAPABILITIES PopCapabilities;
BOOLEAN PopAoAc;
PCALLBACK_OBJECT PowerStateCallback;
ULONG KeProcessorCount = 1;
static NTSTATUS Transfer(BOOLEAN Sleeping) { (void)Sleeping; return STATUS_SUCCESS; }
static const KD_LINK Link = { .Save = Transfer, .Restore = Transfer };
const KD_LINK *KdpDebugLink = &Link;

VOID NTAPI ExNotifyCallback(PCALLBACK_OBJECT Callback, PVOID Argument1, PVOID Argument2) { (void)Callback; (void)Argument1; (void)Argument2; }
BOOLEAN NTAPI ExAcquireTimeRefreshLock(BOOLEAN Wait) { (void)Wait; return FALSE; }
VOID NTAPI PopFlushVolumes(BOOLEAN Wait) { (void)Wait; }
BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
VOID NTAPI PopPpmResumeFromSystemState(SYSTEM_POWER_STATE SystemState) { (void)SystemState; }

static CHAR Steps[32];

static VOID Step(CHAR What)
{
    SIZE_T Length = strlen(Steps);

    HOST_CHECK(Length + 1 < sizeof(Steps));
    if (Length + 1 < sizeof(Steps))
        Steps[Length] = What;
}

NTSTATUS IopTraverseDeviceTree(PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    return Context->Action(&Node, Context->Context);
}

PDEVICE_OBJECT NTAPI IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject) { return DeviceObject; }
NTSTATUS NTAPI IopGetSystemPowerDeviceObject(PDEVICE_OBJECT *DeviceObject) { *DeviceObject = NULL; return STATUS_NO_SUCH_DEVICE; }

PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    (void)ChargeQuota;
    HOST_CHECK(StackSize == 1);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Irp.StackCount = 1;
    Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(&Request.Irp + 1) + 1;
    return &Request.Irp;
}

VOID NTAPI IoFreeIrp(PIRP Irp) { HOST_CHECK(Irp == &Request.Irp); }

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    BOOLEAN Query = Stack->MinorFunction == IRP_MN_QUERY_POWER;

    Step(Query ? 'q' : 's');
    Step((CHAR)('0' + Stack->Parameters.Power.State.SystemState - PowerSystemWorking));
    Irp->IoStatus.Status = (Query && Refuse) ? STATUS_POWER_STATE_INVALID : STATUS_SUCCESS;
    HOST_CHECK(Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    return STATUS_SUCCESS;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    (void)Worker;
    Step('Z');
    ((PPOP_SLEEP_CALL)Context)->Status = STATUS_SUCCESS;
    return 0;
}

static VOID Sleep3(ULONG Flags, BOOLEAN Refused, PCSTR Expected)
{
    NTSTATUS Status;

    RtlZeroMemory(Steps, sizeof(Steps));
    Refuse = Refused;
    Status = PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, Flags);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!strcmp(Steps, Expected), "%s, not %s", Steps, Expected);
    HOST_CHECK(PopSleepInProgress == FALSE && PopAction.Action == PowerActionNone);
}

int main(void)
{
    InitializeListHead(&PopSleepDisableList);
    KeInitializeGuardedMutex(&PopStateHandlerLock);
    PopStateHandlers[PowerStateSleeping3].Type = PowerStateSleeping3;
    PopStateHandlers[PowerStateSleeping3].Handler = (PENTER_STATE_HANDLER)(ULONG_PTR)1;
    PopCapabilities.SystemS3 = TRUE;
    IopRootDeviceNode = &RootNode;
    Node.Level = 1;
    Node.State = DeviceNodeStarted;
    Node.PhysicalDeviceObject = &Device;
    Device.StackSize = 1;

    Sleep3(POWER_ACTION_QUERY_ALLOWED, FALSE, "q3s3Zs0");
    /* Measured on Windows 11 with SetSuspendState, with and without its Force */
    Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED, TRUE, "q3s0s3Zs0");
    Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_CRITICAL, TRUE, "q3s0s3Zs0");
    Sleep3(0, TRUE, "s3Zs0");
    return HOST_CHECK_DONE();
}
