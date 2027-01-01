/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARMv7 KeDispatchSecondaryInterrupt reaches passive-level interrupts on HAL secondary vectors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasmsource.h>
#include "ntos/hal/armcommon/halarm64.c"
#include "ntos/ke/passint.c"
#include "ntos/ke/arm/interrupt.c"
#include <hostasmsourceend.h>
#include <hostrt.h>

#define DEVICE_IRQL 5

volatile LONG EtwpKernelLoggerId;

static ULONG PassiveCalls, ServiceCalls, LinesOn, LinesOff;

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID Argument1, PVOID Argument2)
{
    PKI_PASSIVE_INTERRUPT Passive = CONTAINING_RECORD(Dpc, KI_PASSIVE_INTERRUPT, Dpc);

    HOST_CHECK(Argument1 == NULL && Argument2 == NULL && Passive->Pending == 1);
    PassiveCalls++;
    return TRUE;
}
KAFFINITY NTAPI KeSetSystemAffinityThreadEx(KAFFINITY Affinity) { HOST_CHECK(Affinity == 1); return 0; }
VOID NTAPI KeRevertToUserAffinityThreadEx(KAFFINITY Affinity) { HOST_CHECK(Affinity == 0); }

/* The interrupt controller and the lines behind it */
const HAL_ARM64_INTERRUPT_CONTROLLER *HalpArm64InterruptController;
BOOLEAN HalpSecondaryIsIntId(ULONG IntId) { return IntId >= HalpSecondaryArchVectorBase(); }
BOOLEAN HalpSecondaryEnable(ULONG IntId, KINTERRUPT_MODE Mode) { (void)IntId; (void)Mode; LinesOn++; return TRUE; }
VOID HalpSecondaryDisable(ULONG IntId) { (void)IntId; LinesOff++; }
VOID HalpGicEnableInterrupt(ULONG IntId) { HOST_CHECK(IntId == 0x40); LinesOn++; }
VOID HalpGicDisableInterrupt(ULONG IntId) { HOST_CHECK(IntId == 0x40); LinesOff++; }
VOID HalpGicSetInterruptPriority(ULONG IntId, ULONG Priority) { (void)Priority; HOST_CHECK(IntId == 0x40); }
VOID HalpArm64ProgramGicTrigger(ULONG IntId, BOOLEAN EdgeTriggered) { HOST_CHECK(IntId == 0x40 && !EdgeTriggered); }
VOID HalpGicRouteSpi(ULONG IntId, KAFFINITY Affinity) { HOST_CHECK(IntId == 0x40 && Affinity == 1); }

static BOOLEAN NTAPI Routine(PKINTERRUPT Interrupt, PVOID Context)
{
    HOST_CHECK(Context == &ServiceCalls && Interrupt->Vector == 0x40);
    HOST_CHECK(KeGetCurrentIrql() == DEVICE_IRQL);
    ServiceCalls++;
    return TRUE;
}

static VOID Prepare(PKINTERRUPT Interrupt, ULONG Vector, KIRQL Irql, KINTERRUPT_MODE Mode)
{
    static KSPIN_LOCK Lock;

    Interrupt->ServiceRoutine = Routine;
    Interrupt->ServiceContext = &ServiceCalls;
    Interrupt->ActualLock = &Lock;
    Interrupt->Vector = Vector;
    Interrupt->Irql = Interrupt->SynchronizeIrql = Irql;
    Interrupt->Mode = Mode;
}

int main(void)
{
    static const HAL_ARM64_INTERRUPT_CONTROLLER Largest = { .IntIdLimit = HAL_ARM64_CONTROLLER_INTID_MAX };
    static KINTERRUPT Device, Passive;
    ULONG Base = HalpSecondaryArchVectorBase();
    ULONG Allocations = HostPoolAllocations;

    HOST_CHECK(Base >= KI_ARM_INTERRUPT_VECTORS);
    HalpArm64InterruptController = &Largest;
    HOST_CHECK(HalpSecondaryArchVectorBase() == HAL_ARM64_CONTROLLER_INTID_MAX);
    HalpArm64InterruptController = NULL;
    Prepare(&Device, 0x40, DEVICE_IRQL, LevelSensitive);
    Prepare(&Passive, Base + 3, PASSIVE_LEVEL, LevelSensitive);
    HOST_CHECK(KeConnectInterrupt(&Device));
    HOST_CHECK(KeConnectInterrupt(&Passive));
    HOST_CHECK(LinesOn == 2);

    HOST_CHECK(!KeDispatchSecondaryInterrupt(Base + 3, 0, NULL));
    HOST_CHECK(!KeDispatchSecondaryInterrupt(0x40, 0, NULL));
    HOST_CHECK(PassiveCalls == 0 && ServiceCalls == 0);
    HOST_CHECK(NT_SUCCESS(KeInitializeSecondaryInterruptServices()));

    HOST_CHECK(!KeDispatchSecondaryInterrupt(Base + 3, 0, NULL));
    HOST_CHECK(PassiveCalls == 1 && ServiceCalls == 0);
    Passive.Mode = Latched;
    HOST_CHECK(KeDispatchSecondaryInterrupt(Base + 3, 0, NULL));
    HOST_CHECK(PassiveCalls == 2 && ServiceCalls == 0);

    HOST_CHECK(!KeDispatchSecondaryInterrupt(Base + 4, 0, NULL));
    HOST_CHECK(PassiveCalls == 2 && ServiceCalls == 0);

    HostIrql = DEVICE_IRQL;
    HOST_CHECK(KeDispatchSecondaryInterrupt(0x40, 0, NULL));
    HOST_CHECK(ServiceCalls == 1);
    HOST_CHECK(KeGetCurrentIrql() == DEVICE_IRQL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(!KeDispatchSecondaryInterrupt(0x41, 0, NULL));
    HOST_CHECK(ServiceCalls == 1);

    HOST_CHECK(KeDisconnectInterrupt(&Passive));
    HOST_CHECK(KeDisconnectInterrupt(&Device));
    HOST_CHECK(LinesOff == 2 && !Passive.Connected && !Device.Connected);
    HOST_CHECK(!KeDispatchSecondaryInterrupt(Base + 3, 0, NULL));
    HOST_CHECK(!KeDispatchSecondaryInterrupt(0x40, 0, NULL));
    HOST_CHECK(PassiveCalls == 2 && ServiceCalls == 1);
    /* The table of the processor stays, as the source says */
    HOST_CHECK(HostPoolAllocations - Allocations == HostPoolFrees + 1);
    return HOST_CHECK_DONE();
}
