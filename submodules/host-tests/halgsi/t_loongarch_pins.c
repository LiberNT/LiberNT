/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Replay ACPI wired interrupt routing and LS7A pin programming
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <libernt/hal/acpi_pci.h>
#include <hostrt.h>
#include "la64_regs.h"

#define HALP_LA64_INVALID_VECTOR MAXULONG
static HALP_LA64_PLATFORM HalpLa64Platform;
static ULONG Registers[0x400 / sizeof(ULONG)], Writes, LastOffset;
static PUCHAR HalpLa64PchPic = (PUCHAR)Registers;
static KSPIN_LOCK HalpLa64PchLock;

#undef KeAcquireSpinLockRaiseToSynch
#undef KeReleaseSpinLock
#define KeAcquireSpinLockRaiseToSynch(Lock) ((KIRQL)(*(Lock))++)
#define KeReleaseSpinLock(Lock, Old) HOST_CHECK(--*(Lock) == (Old))

static ULONG
HalpLa64PchRead(ULONG Offset)
{
    return Registers[Offset / sizeof(ULONG)];
}

static VOID
HalpLa64PchWrite(ULONG Offset, ULONG Value)
{
    LastOffset = Offset;
    Writes++;
    Registers[Offset / sizeof(ULONG)] = Value;
}

#include "la64_pins.h"
#include "la64_uart.h"

static VOID
CheckPin(ULONG Pin, UCHAR Polarity, UCHAR Trigger)
{
    ULONG Gsi = Pin + 64;
    ULONG Offset = (Pin / 32) * 4, Bit = 1u << (Pin % 32);
    ULONG Other = ~Bit;
    ULONG Before;

    Registers[(0x020 + Offset) / 4] = MAXULONG;
    Registers[(0x060 + Offset) / 4] = Other;
    Registers[(0x3e0 + Offset) / 4] = Other;
    Registers[(0x080 + Offset) / 4] = 0;
    Writes = 0;
    HalpSetAcpiInterruptShape(Gsi, Polarity, Trigger);
    HalpSetAcpiInterruptShape(Gsi, Polarity, Trigger);
    HOST_CHECK(Writes == 0);
    HalpLa64UnmaskPin(Pin);
    HOST_CHECK(LastOffset == 0x020 + Offset);
    HOST_CHECK(HalpLa64PchRead(0x020 + Offset) == Other);
    HOST_CHECK(HalpLa64PchRead(0x060 + Offset) == (Trigger == HAL_ACPI_TRIGGER_EDGE ? MAXULONG : Other));
    HOST_CHECK(HalpLa64PchRead(0x3e0 + Offset) == (Polarity == HAL_ACPI_POLARITY_LOW ? MAXULONG : Other));
    HOST_CHECK(HalpLa64PchRead(0x080 + Offset) ==
               (Trigger == HAL_ACPI_TRIGGER_EDGE || Polarity == HAL_ACPI_POLARITY_LOW ? Bit : 0));
    HOST_CHECK(HalpLa64Pins[Pin].ActiveEdge == (Trigger == HAL_ACPI_TRIGGER_EDGE));
    Before = Writes;
    HalpSetAcpiInterruptShape(Gsi, Polarity ^ 1, Trigger);
    HalpLa64UnmaskPin(Pin);
    HOST_CHECK(Writes == Before);
    HOST_CHECK(HalpLa64Pins[Pin].ActiveEdge == (Trigger == HAL_ACPI_TRIGGER_EDGE));
    Registers[(0x020 + Offset) / 4] = MAXULONG;
    HalpSetAcpiInterruptShape(Gsi, Polarity, Trigger);
    HalpLa64UnmaskPin(Pin);
    HOST_CHECK(HalpLa64PchRead(0x060 + Offset) == Other);
    HOST_CHECK(HalpLa64PchRead(0x3e0 + Offset) == Other);
    HOST_CHECK(!HalpLa64Pins[Pin].ActiveEdge);
}

int main(void)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Memory, Irq;

    HalpLa64Platform.UartBase = 0x1fe001e0;
    HalpLa64Platform.UartCount = 4;
    HalpLa64Platform.UartFirstIrq = 2;
    HalpLa64Platform.PchMsiFirstVector = 32;
    HOST_CHECK(HalpLa64GetUartResource(3, &Memory, &Irq));
    HOST_CHECK(Irq.u.Interrupt.Vector == 5 && Irq.u.Interrupt.Level == 5);
    HOST_CHECK(HalpLa64WiredVector(Irq.u.Interrupt.Vector, TRUE) == 5);
    HOST_CHECK(HalpLa64WiredVector(26, TRUE) == 26);
    HOST_CHECK(HalpLa64WiredVector(32, TRUE) == MAXULONG);
    HalpLa64Platform.PchGsiBase = 64;
    HalpLa64Platform.PchMsiFirstVector = 64;
    HalpLa64Platform.LioIntcBase = 0x1fe01400;
    HalpLa64Platform.UartFirstIrq = 266;
    HalpLa64Platform.UartCount = 1;
    HOST_CHECK(HalpLa64GetUartResource(0, &Memory, &Irq));
    HOST_CHECK(Irq.u.Interrupt.Vector == 26 && Irq.u.Interrupt.Level == 26);
    HOST_CHECK(Irq.Flags == CM_RESOURCE_INTERRUPT_LATCHED);
    HOST_CHECK(HalpLa64WiredVector(Irq.u.Interrupt.Vector, TRUE) == 266);
    HOST_CHECK(!HalpLa64GetUartResource(1, &Memory, &Irq));
    HOST_CHECK(HalpLa64WiredVector(266, TRUE) == MAXULONG);
    HOST_CHECK(HalpLa64WiredVector(26, FALSE) == MAXULONG);
    HOST_CHECK(HalpLa64WiredVector(63, TRUE) == MAXULONG);
    HOST_CHECK(HalpLa64WiredVector(73, TRUE) == 9);
    HOST_CHECK(HalpLa64WiredVector(88, TRUE) == 24);
    HOST_CHECK(HalpLa64WiredVector(89, TRUE) == 25);
    HOST_CHECK(HalpLa64WiredVector(108, TRUE) == 44);
    HOST_CHECK(HalpLa64WiredVector(112, FALSE) == 48);
    HOST_CHECK(HalpLa64WiredVector(128, TRUE) == MAXULONG);
    HOST_CHECK(HalpLa64WiredVector(MAXULONG, TRUE) == MAXULONG);
    HalpSetAcpiInterruptShape(26, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    HalpSetAcpiInterruptShape(128, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(!HalpLa64Pins[26].Seen && !HalpLa64Pins[0].Seen);
    CheckPin(9, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    CheckPin(31, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_LEVEL);
    CheckPin(32, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE);
    CheckPin(63, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    HalpSetAcpiInterruptShape(80, HAL_ACPI_POLARITY_BOTH, HAL_ACPI_TRIGGER_EDGE);
    HalpSetAcpiInterruptShape(80, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(HalpLa64Pins[16].Conflict);
    HalpSetAcpiInterruptShape(81, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    HalpSetAcpiInterruptShape(81, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(HalpLa64Pins[17].Conflict);
    return HOST_CHECK_DONE();
}
