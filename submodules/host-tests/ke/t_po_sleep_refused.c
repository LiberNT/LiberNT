/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device that refuses the query does not keep the system awake
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/po/sleep.c"
#include <hostrt.h>

static DEVICE_NODE RootNode, Nodes[3];
static DEVICE_OBJECT Devices[3];
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } Request;
static ULONG Refusing;
static POWER_ACTION Expected;

PDEVICE_NODE IopRootDeviceNode;
POP_POWER_ACTION PopAction;
SYSTEM_POWER_CAPABILITIES PopCapabilities;
BOOLEAN PopAoAc;
PCALLBACK_OBJECT PowerStateCallback;
ULONG KeProcessorCount = 1;
static LONG PortHeld;

VOID NTAPI KdpPortLock(VOID) { PortHeld++; }
VOID NTAPI KdpPortUnlock(VOID) { PortHeld--; }

/* The clock may poll the debugger's adapter at any time, so its state changes only with the port held */
static NTSTATUS Transfer(BOOLEAN Sleeping)
{
    HOST_CHECK(Sleeping && PortHeld == 1);
    return STATUS_SUCCESS;
}

static const KD_LINK Link = { .Save = Transfer, .Restore = Transfer };
const KD_LINK *KdpDebugLink = &Link;

VOID NTAPI ExNotifyCallback(PCALLBACK_OBJECT Callback, PVOID Argument1, PVOID Argument2) { (void)Callback; (void)Argument1; (void)Argument2; }
BOOLEAN NTAPI ExAcquireTimeRefreshLock(BOOLEAN Wait) { (void)Wait; return FALSE; }
VOID NTAPI PopFlushVolumes(BOOLEAN Wait) { (void)Wait; }
BOOLEAN NTAPI PopLockConsoleOnWake(VOID) { return FALSE; }
VOID NTAPI PopPpmResumeFromSystemState(SYSTEM_POWER_STATE SystemState) { (void)SystemState; }

static CHAR Steps[96];

static VOID Step(CHAR Device, CHAR What, ULONG State)
{
    SIZE_T Length = strlen(Steps);
    int Written = snprintf(Steps + Length, sizeof(Steps) - Length, "%s%c%c%u", Length ? " " : "", Device, What, (unsigned)State);

    HOST_CHECK(Written > 0 && (SIZE_T)Written < sizeof(Steps) - Length);
}

VOID NTAPI IopSleepIommu(VOID) { Step('I', 's', 3); }
VOID NTAPI IopWakeIommu(VOID) { Step('I', 's', 0); }

NTSTATUS IopTraverseDeviceTree(PDEVICETREE_TRAVERSE_CONTEXT Context)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Nodes); i++)
        HOST_CHECK(Context->Action(&Nodes[i], Context->Context) == STATUS_SUCCESS);
    return STATUS_SUCCESS;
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
    ULONG Index = (ULONG)(DeviceObject - Devices);

    HOST_CHECK(Index < RTL_NUMBER_OF(Devices));
    HOST_CHECK(Stack->Parameters.Power.Type == SystemPowerState);
    HOST_CHECK_MSG(Stack->Parameters.Power.ShutdownType == Expected, "action %u", (unsigned)Stack->Parameters.Power.ShutdownType);
    Step((CHAR)('A' + Index), Query ? 'q' : 's', Stack->Parameters.Power.State.SystemState - PowerSystemWorking);
    Irp->IoStatus.Status = (Query && (Refusing & (1u << Index))) ? STATUS_POWER_STATE_INVALID : STATUS_SUCCESS;
    HOST_CHECK(Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    return STATUS_SUCCESS;
}

ULONG_PTR NTAPI KeIpiGenericCall(PKIPI_BROADCAST_WORKER Worker, ULONG_PTR Context)
{
    (void)Worker;
    Step('Z', 'z', 3);
    ((PPOP_SLEEP_CALL)Context)->Status = STATUS_SUCCESS;
    return 0;
}

#define QUERY "Cq3 Aq3 Bq3 "
#define STAY  "As0 Bs0 Cs0 "
#define SLEEP "Cs3 As3 Bs3 Is3 Zz3 Is0 As0 Bs0 Cs0"

static VOID Sleep3(ULONG Flags, ULONG Refuse, PCSTR Order)
{
    NTSTATUS Status;

    RtlZeroMemory(Steps, sizeof(Steps));
    Refusing = Refuse;
    Expected = PowerActionSleep;
    Status = PopSleepSystem(PowerActionSleep, PowerSystemSleeping3, Flags);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!strcmp(Steps, Order), "refused by %u, flags 0x%x: %s, not %s", (unsigned)Refuse, (unsigned)Flags, Steps, Order);
    HOST_CHECK(PopSleepInProgress == FALSE && PopAction.Action == PowerActionNone);
}

int main(void)
{
    ULONG i;

    InitializeListHead(&PopSleepDisableList);
    KeInitializeGuardedMutex(&PopStateHandlerLock);
    PopStateHandlers[PowerStateSleeping3].Type = PowerStateSleeping3;
    PopStateHandlers[PowerStateSleeping3].Handler = (PENTER_STATE_HANDLER)(ULONG_PTR)1;
    PopCapabilities.SystemS3 = TRUE;
    IopRootDeviceNode = &RootNode;
    for (i = 0; i < RTL_NUMBER_OF(Nodes); i++)
    {
        Nodes[i].Level = i == 2 ? 2 : 1;
        Nodes[i].State = DeviceNodeStarted;
        Nodes[i].PhysicalDeviceObject = &Devices[i];
        Devices[i].StackSize = 1;
    }

    /* Bit 0 is A, bit 1 is B on the same level, bit 2 is C below a bridge; the order was measured on Windows 11 */
    for (i = 0; i < 1u << RTL_NUMBER_OF(Nodes); i++)
    {
        PCSTR Order = i ? QUERY STAY SLEEP : QUERY SLEEP;

        Sleep3(0, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_UI_ALLOWED, i, Order);
        Sleep3(POWER_ACTION_OVERRIDE_APPS, i, Order);
        Sleep3(POWER_ACTION_CRITICAL, i, Order);
        Sleep3(POWER_ACTION_QUERY_ALLOWED | POWER_ACTION_CRITICAL, i, Order);
    }
    return HOST_CHECK_DONE();
}
