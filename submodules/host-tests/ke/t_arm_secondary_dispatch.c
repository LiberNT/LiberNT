/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARMv7 KeDispatchSecondaryInterrupt reaches passive-level interrupts on HAL secondary vectors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#define NTAPI
#define VOID void
#define _In_
#define _In_opt_
#define _Out_opt_
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) do { if (!(x)) { printf("ASSERT(%s) at line %d\n", #x, __LINE__); Failures++; } } while (0)
typedef unsigned char BOOLEAN, KIRQL, *PBOOLEAN;
typedef unsigned long ULONG, ULONG_PTR;
typedef void *PVOID;
typedef struct { int Unused; } KINTERRUPT, *PKINTERRUPT, *PKTRAP_FRAME;
#define max(a, b) ((a) > (b) ? (a) : (b))
static ULONG HalpArm64ExternalIntIdLimit(void) { return 0; }
#include "arm_secondary_vectors.h"
#include "arm_secondary_hal.h"
#define SECONDARY_BASE HalpSecondaryArchVectorBase()

static int Failures;
static BOOLEAN KiArmSecondaryInterruptServices;
static KIRQL CurrentIrql;
static KINTERRUPT Connected;
static ULONG PassiveVector, PassiveCalls, ServiceVector, ServiceCalls;
static BOOLEAN PassiveLevel;

static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
static KIRQL KfRaiseIrql(KIRQL Irql) { KIRQL Old = CurrentIrql; CurrentIrql = Irql; return Old; }
static void KfLowerIrql(KIRQL Irql) { CurrentIrql = Irql; }

static BOOLEAN KiDispatchPassiveInterrupt(ULONG Vector, PBOOLEAN IsLevel)
{
    PassiveCalls++;
    if (Vector != PassiveVector)
        return FALSE;
    if (IsLevel)
        *IsLevel = PassiveLevel;
    return TRUE;
}

static PKINTERRUPT KiArmInterruptHead(ULONG Vector)
{
    ASSERT(Vector < KI_ARM_INTERRUPT_VECTORS);
    return Vector == 0x40 ? &Connected : NULL;
}

static void KiArmServiceInterruptVector(ULONG Vector, PKTRAP_FRAME TrapFrame)
{
    (void)TrapFrame;
    ServiceVector = Vector;
    ServiceCalls++;
}

#include "arm_secondary_dispatch.h"

int main(void)
{
    KiArmSecondaryInterruptServices = TRUE;
    CHECK(SECONDARY_BASE >= KI_ARM_INTERRUPT_VECTORS);

    PassiveVector = SECONDARY_BASE + 3;
    PassiveLevel = TRUE;
    CHECK(!KeDispatchSecondaryInterrupt(PassiveVector, 0, NULL));
    CHECK(PassiveCalls == 1);
    CHECK(ServiceCalls == 0);

    PassiveLevel = FALSE;
    CHECK(KeDispatchSecondaryInterrupt(PassiveVector, 0, NULL));
    CHECK(PassiveCalls == 2);
    CHECK(ServiceCalls == 0);

    CHECK(!KeDispatchSecondaryInterrupt(SECONDARY_BASE + 4, 0, NULL));
    CHECK(ServiceCalls == 0);

    CHECK(KeDispatchSecondaryInterrupt(0x40, 0, NULL));
    CHECK(ServiceCalls == 1 && ServiceVector == 0x40);
    CHECK(CurrentIrql == PASSIVE_LEVEL);

    CHECK(!KeDispatchSecondaryInterrupt(0x41, 0, NULL));
    CHECK(ServiceCalls == 1);

    KiArmSecondaryInterruptServices = FALSE;
    PassiveCalls = 0;
    CHECK(!KeDispatchSecondaryInterrupt(PassiveVector, 0, NULL));
    CHECK(PassiveCalls == 0);

    if (!Failures)
        printf("arm secondary dispatch: passive interrupts on secondary vectors are dispatched\n");
    return Failures != 0;
}
