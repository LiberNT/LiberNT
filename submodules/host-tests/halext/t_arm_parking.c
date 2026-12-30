/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARMv7 HAL starts a processor through the ACPI parking protocol mailbox
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR, KAFFINITY;
typedef void *PVOID;
typedef void VOID;
typedef union { LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct { ULONG R0, R1, Pc; } CONTEXT_FRAME;
typedef struct { CONTEXT_FRAME ContextFrame; } KPROCESSOR_STATE, *PKPROCESSOR_STATE;
typedef struct { int Unused; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct { const char *Name; BOOLEAN (*Start)(ULONGLONG Mpidr, ULONGLONG EntryPoint); } HAL_ARM64_PROCESSOR_START;
typedef struct { ULONGLONG Mpidr, GicrBase, GiccBase; ULONG Flags, ParkingVersion; ULONGLONG ParkedAddress;
                 ULONG CpuInterfaceNumber; } HALP_ARM64_GICC_ENTRY;
typedef enum { MmNonCached, MmCached } MEMORY_CACHING_TYPE;
#define NTAPI
#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define PAGE_SIZE 0x1000u
#define MAXULONG 0xFFFFFFFFu
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define C_ASSERT(e) _Static_assert(e, #e)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define AFFINITY_MASK(n) ((KAFFINITY)1 << (n))
#define CHECK(x) do { Checks++; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) CHECK(x)
#define DPRINT1(...) ((void)0)
#define PSCI_FN_CPU_ON_32 0x84000003UL
#define PSCI_SUCCESS 0
#define HAL_ARM64_SGI_DPC 2

static int Checks, Failures;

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

static _Alignas(4096) unsigned char Pages[4][4096];
#define PAGE_OF(Physical) (Pages[((Physical) >> 12) & 3])
static PHYSICAL_ADDRESS MappedPhysical;
static ULONG MappedBytes, Maps;
static MEMORY_CACHING_TYPE MappedType;
static BOOLEAN MapFails;

static ULONG READ_REGISTER_ULONG(volatile ULONG *Register)
{
    Log(EvRead, (ULONG_PTR)Register & 0xFFF, *Register);
    return *Register;
}
static void WRITE_REGISTER_ULONG(volatile ULONG *Register, ULONG Value)
{
    Log(EvWrite, (ULONG_PTR)Register & 0xFFF, Value);
    *Register = Value;
}
#define ARM64_DSB(Option) Log(EvDsb, 0, 0)
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Physical, ULONG Bytes, MEMORY_CACHING_TYPE Type)
{
    Maps++;
    MappedPhysical = Physical;
    MappedBytes = Bytes;
    MappedType = Type;
    return MapFails ? NULL : PAGE_OF(Physical.QuadPart);
}
static VOID MmUnmapIoSpace(PVOID Address, ULONG Bytes)
{
    CHECK(Address == PAGE_OF(MappedPhysical.QuadPart));
    CHECK(Bytes == PAGE_SIZE);
    Log(EvUnmap, 0, 0);
}
static VOID HalpArm64SendSgi(KAFFINITY TargetSet, ULONG SgiId)
{
    Log(EvSgi, TargetSet, SgiId);
}

static struct { ULONG GiccEntryCount; HALP_ARM64_GICC_ENTRY GiccEntries[8]; } HalpArm64GicInfo;
static struct { BOOLEAN Present; } HalpArm64PsciInfo;
static ULONG HalpStartedProcessorCount;
static ULONG PsciCalls;
static LONG HalpPsciCall(ULONG Function, ULONGLONG Mpidr, ULONG Entry, ULONG Context)
{
    PsciCalls++;
    return PSCI_SUCCESS;
}

#include "arm_parking_code.h"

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
    KPROCESSOR_STATE State = { { 0x80001000, ENTRY_PHYS, 0x80002001 } };
    return HalStartNextProcessor(NULL, &State);
}

int main(void)
{
    const ULONG *Mailbox = (const ULONG *)PAGE_OF(0x82002000);

    /* Multi-processor Startup for ARM Platforms v1, 3.3 and 3.5: check the processor is parked, write the jump address, barrier, write its ID, barrier, interrupt. */
    Reset();
    CHECK(Start());
    CHECK(HalpStartedProcessorCount == 2);
    CHECK(Maps == 1 && MappedPhysical.QuadPart == 0x82002000 && MappedBytes == PAGE_SIZE && MappedType == MmNonCached);
    CHECK(EventCount == 8);
    CHECK(Events[0].Kind == EvRead && Events[0].Where == 0);
    CHECK(Events[1].Kind == EvWrite && Events[1].Where == 8 && Events[1].Value == ENTRY_PHYS);
    CHECK(Events[2].Kind == EvWrite && Events[2].Where == 12 && Events[2].Value == 0);
    CHECK(Events[3].Kind == EvDsb);
    CHECK(Events[4].Kind == EvWrite && Events[4].Where == 0 && Events[4].Value == 1);
    CHECK(Events[5].Kind == EvDsb);
    CHECK(Events[6].Kind == EvUnmap);
    CHECK(Events[7].Kind == EvSgi && Events[7].Where == 0x2 && Events[7].Value == HAL_ARM64_SGI_DPC);
    CHECK(Mailbox[0] == 1 && Mailbox[1] == 0 && Mailbox[2] == ENTRY_PHYS && Mailbox[3] == 0);

    /* A processor that is not parked keeps its mailbox; the next entry is tried. */
    Reset();
    memset(PAGE_OF(0x82002000), 0, 4);
    CHECK(Start());
    CHECK(HalpStartedProcessorCount == 3);
    CHECK(Maps == 2 && MappedPhysical.QuadPart == 0x82003000);
    CHECK(Events[0].Kind == EvRead && Events[1].Kind == EvUnmap);
    CHECK(Events[EventCount - 1].Kind == EvSgi && Events[EventCount - 1].Where == 0x4);

    /* No processor parked: nothing is started and nothing is signaled. */
    Reset();
    for (unsigned Index = 0; Index < 4; Index++)
        memset(Pages[Index], 0, 4);
    CHECK(!Start());
    CHECK(HalpStartedProcessorCount == 4 && Maps == 3);
    for (unsigned Index = 0; Index < EventCount && Index < 32; Index++)
        CHECK(Events[Index].Kind == EvRead || Events[Index].Kind == EvUnmap);

    /* The mailbox and the interrupt name the GIC CPU interface, not the processor's place in the MADT. */
    Reset();
    HalpArm64GicInfo.GiccEntries[1].CpuInterfaceNumber = 5;
    CHECK(Start());
    CHECK(Events[4].Kind == EvWrite && Events[4].Where == 0 && Events[4].Value == 5);
    CHECK(Events[7].Kind == EvSgi && Events[7].Where == 0x20);

    /* The mailbox cannot be mapped. */
    Reset();
    MapFails = TRUE;
    CHECK(!Start());
    CHECK(EventCount == 0);

    /* Entries the protocol does not describe are never mapped. */
    Reset();
    HalpArm64GicInfo.GiccEntries[1].ParkingVersion = 0;
    HalpArm64GicInfo.GiccEntries[2].ParkedAddress = 0;
    HalpArm64GicInfo.GiccEntries[3].ParkedAddress = 0x82004010;
    CHECK(!Start() && Maps == 0);
    Reset();
    HalpArm64GicInfo.GiccEntries[1].ParkedAddress = 0x100000000ULL;
    HalpArm64GicInfo.GiccEntries[2].ParkedAddress = 0xFFFFF000ULL;
    HalpArm64GicInfo.GiccEntries[3].CpuInterfaceNumber = 8;
    CHECK(Start() && HalpStartedProcessorCount == 3 && Maps == 1 && MappedPhysical.QuadPart == 0xFFFFF000ULL);
    CHECK(Events[EventCount - 1].Where == 0x4);

    /* PSCI and a registered start method come first. */
    Reset();
    HalpArm64PsciInfo.Present = TRUE;
    CHECK(Start() && PsciCalls == 1 && Maps == 0);
    Reset();
    HalpArmProcessorStart = &Registered;
    CHECK(Start() && RegisteredCalls == 1 && Maps == 0);

    /* Without the entry that finds its own block, the protocol cannot be used. */
    Reset();
    {
        KPROCESSOR_STATE State = { { 0x80001000, 0, 0x80002001 } };
        CHECK(!HalStartNextProcessor(NULL, &State) && Maps == 0);
    }

    printf("arm_parking: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
