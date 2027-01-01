/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARMv7 HAL starts a processor through the ACPI parking protocol mailbox
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <arc/arc.h>
#include <ndk/kefuncs.h>
#include <halacpi_arm64.h>
#include <halarch.h>
#include "gic_internal.h"

#define PSCI_FN_CPU_ON_32 0x84000003UL

enum { EvRead, EvWrite, EvDsb, EvUnmap, EvSgi };
typedef struct { int Kind; ULONG_PTR Where; ULONG Value; } EVENT;
static EVENT Events[32];
static unsigned EventCount;
static void Log(int Kind, ULONG_PTR Where, ULONG Value)
{
    if (EventCount < sizeof(Events) / sizeof(Events[0]))
        Events[EventCount] = (EVENT){ Kind, Where, Value };
    EventCount++;
}

static ULONG ReadRegister(volatile ULONG *Register)
{
    Log(EvRead, (ULONG_PTR)Register & 0xFFF, *Register);
    return *Register;
}
static VOID WriteRegister(volatile ULONG *Register, ULONG Value)
{
    Log(EvWrite, (ULONG_PTR)Register & 0xFFF, Value);
    *Register = Value;
}
VOID __dsb(unsigned int Type) { Log(EvDsb, 0, 0); }

/* The registers a processor takes its two arguments in, by their ARMv7 names */
#define R0 X0
#define R1 X1
#define READ_REGISTER_ULONG ReadRegister
#define WRITE_REGISTER_ULONG WriteRegister
#include "ntos/hal/arm/start.c"
#include <hostrt.h>

static _Alignas(4096) unsigned char Pages[4][4096];
#define PAGE_OF(Physical) (Pages[((Physical) >> 12) & 3])
static PHYSICAL_ADDRESS MappedPhysical;
static ULONG MappedBytes, Maps;
static MEMORY_CACHING_TYPE MappedType;
static BOOLEAN MapFails;

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Physical, SIZE_T Bytes, MEMORY_CACHING_TYPE Type)
{
    Maps++;
    MappedPhysical = Physical;
    MappedBytes = Bytes;
    MappedType = Type;
    return MapFails ? NULL : PAGE_OF(Physical.QuadPart);
}
VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Bytes)
{
    HOST_CHECK(Address == PAGE_OF(MappedPhysical.QuadPart));
    HOST_CHECK(Bytes == PAGE_SIZE);
    Log(EvUnmap, 0, 0);
}
VOID HalpArm64SendSgi(KAFFINITY TargetSet, ULONG SgiId)
{
    Log(EvSgi, TargetSet, SgiId);
}

HALP_ARM64_GIC_INFO HalpArm64GicInfo;
HALP_ARM64_PSCI_INFO HalpArm64PsciInfo;
ULONG HalpStartedProcessorCount;
static ULONG PsciCalls;
LONG HalpPsciCall(ULONGLONG Function, ULONGLONG Mpidr, ULONGLONG Entry, ULONGLONG Context)
{
    PsciCalls++;
    return PSCI_SUCCESS;
}

static ULONG RegisteredCalls;
static BOOLEAN RegisteredStart(ULONGLONG Mpidr, ULONGLONG EntryPoint)
{
    RegisteredCalls++;
    return TRUE;
}
static const HAL_ARM64_PROCESSOR_START Registered = { "test", RegisteredStart };

#define ENTRY_PHYS 0x80001235u

/* The Surface RT: four ACPI 5.0 GICC entries, parking protocol version 1, a mailbox page each. */
static void Reset(void)
{
    ULONG Index;

    memset(&HalpArm64GicInfo, 0, sizeof(HalpArm64GicInfo));
    HalpArm64GicInfo.GiccEntryCount = 4;
    for (Index = 0; Index < 4; Index++)
    {
        HalpArm64GicInfo.GiccEntries[Index].Flags = 1;
        HalpArm64GicInfo.GiccEntries[Index].ParkingVersion = 1;
        HalpArm64GicInfo.GiccEntries[Index].ParkedAddress = 0x82001000 + Index * 0x1000;
        HalpArm64GicInfo.GiccEntries[Index].CpuInterfaceNumber = Index;
    }
    HalpArm64PsciInfo.Present = FALSE;
    HalpArmProcessorStart = NULL;
    HalpStartedProcessorCount = 1;
    EventCount = Maps = PsciCalls = RegisteredCalls = 0;
    MapFails = FALSE;
    memset(Pages, 0, sizeof(Pages));
    for (Index = 0; Index < 4; Index++)
        memset(Pages[Index], 0xFF, 4);
}

static BOOLEAN Start(void)
{
    KPROCESSOR_STATE State = { .ContextFrame = { .R0 = 0x80001000, .R1 = ENTRY_PHYS, .Pc = 0x80002001 } };
    return HalStartNextProcessor(NULL, &State);
}

int main(void)
{
    const ULONG *Mailbox = (const ULONG *)PAGE_OF(0x82002000);

    /* Multi-processor Startup for ARM Platforms v1, 3.3 and 3.5: check the processor is parked, write the jump address, barrier, write its ID, barrier, interrupt. */
    Reset();
    HOST_CHECK(Start());
    HOST_CHECK(HalpStartedProcessorCount == 2);
    HOST_CHECK(Maps == 1 && MappedPhysical.QuadPart == 0x82002000 && MappedBytes == PAGE_SIZE && MappedType == MmNonCached);
    HOST_CHECK(EventCount == 8);
    HOST_CHECK(Events[0].Kind == EvRead && Events[0].Where == 0);
    HOST_CHECK(Events[1].Kind == EvWrite && Events[1].Where == 8 && Events[1].Value == ENTRY_PHYS);
    HOST_CHECK(Events[2].Kind == EvWrite && Events[2].Where == 12 && Events[2].Value == 0);
    HOST_CHECK(Events[3].Kind == EvDsb);
    HOST_CHECK(Events[4].Kind == EvWrite && Events[4].Where == 0 && Events[4].Value == 1);
    HOST_CHECK(Events[5].Kind == EvDsb);
    HOST_CHECK(Events[6].Kind == EvUnmap);
    HOST_CHECK(Events[7].Kind == EvSgi && Events[7].Where == 0x2 && Events[7].Value == HAL_ARM64_SGI_DPC);
    HOST_CHECK(Mailbox[0] == 1 && Mailbox[1] == 0 && Mailbox[2] == ENTRY_PHYS && Mailbox[3] == 0);

    /* A processor that is not parked keeps its mailbox; the next entry is tried. */
    Reset();
    memset(PAGE_OF(0x82002000), 0, 4);
    HOST_CHECK(Start());
    HOST_CHECK(HalpStartedProcessorCount == 3);
    HOST_CHECK(Maps == 2 && MappedPhysical.QuadPart == 0x82003000);
    HOST_CHECK(Events[0].Kind == EvRead && Events[1].Kind == EvUnmap);
    HOST_CHECK(Events[EventCount - 1].Kind == EvSgi && Events[EventCount - 1].Where == 0x4);

    /* No processor parked: nothing is started and nothing is signaled. */
    Reset();
    for (unsigned Index = 0; Index < 4; Index++)
        memset(Pages[Index], 0, 4);
    HOST_CHECK(!Start());
    HOST_CHECK(HalpStartedProcessorCount == 4 && Maps == 3);
    for (unsigned Index = 0; Index < EventCount && Index < 32; Index++)
        HOST_CHECK(Events[Index].Kind == EvRead || Events[Index].Kind == EvUnmap);

    /* The mailbox and the interrupt name the GIC CPU interface, not the processor's place in the MADT. */
    Reset();
    HalpArm64GicInfo.GiccEntries[1].CpuInterfaceNumber = 5;
    HOST_CHECK(Start());
    HOST_CHECK(Events[4].Kind == EvWrite && Events[4].Where == 0 && Events[4].Value == 5);
    HOST_CHECK(Events[7].Kind == EvSgi && Events[7].Where == 0x20);

    /* The mailbox cannot be mapped. */
    Reset();
    MapFails = TRUE;
    HOST_CHECK(!Start());
    HOST_CHECK(EventCount == 0);

    /* Entries the protocol does not describe are never mapped. */
    Reset();
    HalpArm64GicInfo.GiccEntries[1].ParkingVersion = 0;
    HalpArm64GicInfo.GiccEntries[2].ParkedAddress = 0;
    HalpArm64GicInfo.GiccEntries[3].ParkedAddress = 0x82004010;
    HOST_CHECK(!Start() && Maps == 0);
    Reset();
    HalpArm64GicInfo.GiccEntries[1].ParkedAddress = 0x100000000ULL;
    HalpArm64GicInfo.GiccEntries[2].ParkedAddress = 0xFFFFF000ULL;
    HalpArm64GicInfo.GiccEntries[3].CpuInterfaceNumber = 8;
    HOST_CHECK(Start() && HalpStartedProcessorCount == 3 && Maps == 1 && MappedPhysical.QuadPart == 0xFFFFF000ULL);
    HOST_CHECK(Events[EventCount - 1].Where == 0x4);

    /* PSCI and a registered start method come first. */
    Reset();
    HalpArm64PsciInfo.Present = TRUE;
    HOST_CHECK(Start() && PsciCalls == 1 && Maps == 0);
    Reset();
    HalpArmProcessorStart = &Registered;
    HOST_CHECK(Start() && RegisteredCalls == 1 && Maps == 0);

    /* Without the entry that finds its own block, the protocol cannot be used. */
    Reset();
    {
        KPROCESSOR_STATE State = { .ContextFrame = { .R0 = 0x80001000, .Pc = 0x80002001 } };
        HOST_CHECK(!HalStartNextProcessor(NULL, &State) && Maps == 0);
    }

    return HOST_CHECK_DONE();
}
