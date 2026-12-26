/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify the x86 interrupt records against ACPI 6.6 section 5.2.12
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
#define C_ASSERT(e) _Static_assert(e, #e)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#include "acpi_desc.h"
#include <madt.h>
#include "madt_faults.h"

typedef void VOID;
#define _In_
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define DPRINT00(...) ((void)0)
#define DPRINT01(...) ((void)0)
#define HalpAcpiRecordFault(table,reason,type,offset,id,apic) (Fault = (reason))
static ULONG Fault;
static struct { ULONG ProcessorCount; } HalpApicInfoTable;
static struct { ULONG ProcessorId; UCHAR LapicId; } HalpStaticProcessorIdentity[2];
#define HalpProcessorIdentity HalpStaticProcessorIdentity
#include "madt_cpu.h"

static void
TestProcessorLimit(void)
{
    HalpMadtRegisterProcessor(11, 5);
    assert(HalpApicInfoTable.ProcessorCount == 1 && !Fault);
    HalpMadtRegisterProcessor(12, 5);
    assert(HalpApicInfoTable.ProcessorCount == 1 && Fault == HalpAcpiFaultDuplicateId);
    HalpMadtRegisterProcessor(12, 255);
    assert(HalpApicInfoTable.ProcessorCount == 1 && Fault == HalpAcpiFaultProcessorIgnored);
    Fault = 0;
    HalpMadtRegisterProcessor(12, 254);
    assert(HalpApicInfoTable.ProcessorCount == 2 && !Fault);
    HalpMadtRegisterProcessor(13, 7);
    assert(HalpApicInfoTable.ProcessorCount == 2 && Fault == HalpAcpiFaultProcessorOverflow);
    assert(HalpProcessorIdentity[0].ProcessorId == 11 && HalpProcessorIdentity[0].LapicId == 5);
    assert(HalpProcessorIdentity[1].ProcessorId == 12 && HalpProcessorIdentity[1].LapicId == 254);
}

int main(void)
{
    static const UCHAR Records[] = {
        0, 8, 2, 4, 1, 0, 0, 0,
        1, 12, 9, 0, 0, 0, 0xc0, 0xfe, 0x20, 0, 0, 0,
        2, 10, 0, 5, 0x2f, 1, 0, 0, 0x0f, 0,
        9, 16, 0, 0, 0x45, 0x23, 1, 0, 2, 0, 0, 0, 0x89, 0x67, 0x45, 0x23
    };
    HALP_MADT_LOCAL_APIC Local;
    HALP_MADT_IO_APIC Io;
    HALP_MADT_INTERRUPT_OVERRIDE Override;
    HALP_MADT_LOCAL_X2APIC Extended;

    memcpy(&Local, Records, sizeof(Local));
    memcpy(&Io, Records + 8, sizeof(Io));
    memcpy(&Override, Records + 20, sizeof(Override));
    memcpy(&Extended, Records + 30, sizeof(Extended));
    assert(Local.Header.Type == HalpMadtLocalApic && Local.Header.Length == sizeof(Local));
    assert(Local.ProcessorId == 2 && Local.Id == 4 && Local.LapicFlags == 1);
    assert(Io.Header.Type == HalpMadtIoApic && Io.Header.Length == sizeof(Io));
    assert(Io.Id == 9 && Io.Address == 0xfec00000 && Io.GlobalIrqBase == 32);
    assert(Override.Header.Type == HalpMadtInterruptOverride && Override.Header.Length == sizeof(Override));
    assert(Override.Bus == 0 && Override.SourceIrq == 5 && Override.GlobalIrq == 303 && Override.IntiFlags == 15);
    assert(Extended.Header.Type == HalpMadtLocalX2Apic && Extended.Header.Length == sizeof(Extended));
    assert(Extended.LocalApicId == 0x12345 && Extended.LapicFlags == 2 && Extended.Uid == 0x23456789);
    TestProcessorLimit();
    return 0;
}
