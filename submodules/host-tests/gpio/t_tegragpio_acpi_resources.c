/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Tegra GPIO driver takes the controller from ACPI resources that split it into windows per bank
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NTAPI
#define VOID void
#define _In_
#define _Out_
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define ASSERT(x) do { if (!(x)) { printf("%s: ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define DPRINT1(...)
#define DPRINT(...)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182)
#define CmResourceTypeInterrupt 2
#define CmResourceTypeMemory 3
#define MmNonCached 0
#define RtlZeroMemory(p, n) memset((p), 0, (n))
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned long ULONG, *PULONG;
typedef long NTSTATUS;
typedef void *PVOID, *WDFDEVICE;
typedef union { struct { ULONG LowPart; long HighPart; } u; long long QuadPart; } PHYSICAL_ADDRESS;
typedef struct
{
    UCHAR Type;
    union { struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory; struct { ULONG Vector; } Interrupt; } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct { ULONG Count; CM_PARTIAL_RESOURCE_DESCRIPTOR Descriptors[32]; } RESOURCE_LIST, *WDFCMRESLIST;

static const char *Scenario;
static long long MappedStart;
static ULONG MappedLength;
static UCHAR Registers[0x1000];

static ULONG WdfCmResourceListGetCount(WDFCMRESLIST List) { return List->Count; }
static PCM_PARTIAL_RESOURCE_DESCRIPTOR WdfCmResourceListGetDescriptor(WDFCMRESLIST List, ULONG Index)
{
    return Index < List->Count ? &List->Descriptors[Index] : NULL;
}
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS Start, ULONG Length, int Cache)
{
    (void)Cache;
    MappedStart = Start.QuadPart;
    MappedLength = Length;
    return Registers;
}
static void MmUnmapIoSpace(PVOID Base, ULONG Length) { (void)Base; (void)Length; MappedLength = 0; }
static void TegraGpioQuiesce(PVOID Context) { (void)Context; }

#include "tegragpio_acpi_resources.h"

static void AddMemory(RESOURCE_LIST *List, long long Start, ULONG Length)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &List->Descriptors[List->Count++];
    Resource->Type = CmResourceTypeMemory;
    Resource->u.Memory.Start.QuadPart = Start;
    Resource->u.Memory.Length = Length;
}

static void AddInterrupt(RESOURCE_LIST *List, ULONG Vector)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &List->Descriptors[List->Count++];
    Resource->Type = CmResourceTypeInterrupt;
    Resource->u.Interrupt.Vector = Vector;
}

static void Expect(const char *Name, NTSTATUS Status, NTSTATUS WantStatus, long long WantStart, ULONG WantLength)
{
    if (Status != WantStatus || (WantStatus == STATUS_SUCCESS && (MappedStart != WantStart || MappedLength != WantLength)))
    {
        printf("FAIL %s: status 0x%lx mapped 0x%llx+0x%lx, expected 0x%lx 0x%llx+0x%lx\n", Name, (ULONG)Status,
               MappedStart, MappedLength, (ULONG)WantStatus, WantStart, WantLength);
        exit(1);
    }
}

int main(void)
{
    static const ULONG SurfaceIrq[8] = { 0x40, 0x41, 0x42, 0x43, 0x57, 0x77, 0x79, 0x9D };
    TEGRAGPIO_CONTEXT Context;
    RESOURCE_LIST List;
    NTSTATUS Status;
    ULONG Bank;

    /* Surface RT \_SB.GPIO _CRS: per bank Memory32Fixed(base, 0x80), Memory32Fixed(base + 0x80, 0x80), Interrupt */
    Scenario = "Surface RT ACPI windows";
    memset(&List, 0, sizeof(List));
    for (Bank = 0; Bank < 8; Bank++)
    {
        AddMemory(&List, 0x6000D000 + Bank * 0x100, 0x80);
        AddMemory(&List, 0x6000D080 + Bank * 0x100, 0x80);
        AddInterrupt(&List, SurfaceIrq[Bank]);
    }
    MappedStart = 0; MappedLength = 0;
    Status = TegraGpioPrepareController(NULL, &Context, &List, &List);
    Expect(Scenario, Status, STATUS_SUCCESS, 0x6000D000, 0x800);
    for (Bank = 0; Bank < 8; Bank++)
    {
        if (Context.BankInterrupt[Bank] != Bank * 3 + 2)
        {
            printf("FAIL %s: bank %lu interrupt resource %lu, expected %lu\n", Scenario, Bank,
                   Context.BankInterrupt[Bank], Bank * 3 + 2);
            return 1;
        }
    }

    Scenario = "device tree single window";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x1000);
    AddInterrupt(&List, 0x40);
    MappedStart = 0; MappedLength = 0;
    Status = TegraGpioPrepareController(NULL, &Context, &List, &List);
    Expect(Scenario, Status, STATUS_SUCCESS, 0x6000D000, 0x1000);

    Scenario = "windows with a gap";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x80);
    AddMemory(&List, 0x6000D100, 0x700);
    AddInterrupt(&List, 0x40);
    MappedStart = 0; MappedLength = 0;
    Status = TegraGpioPrepareController(NULL, &Context, &List, &List);
    Expect(Scenario, Status, STATUS_DEVICE_CONFIGURATION_ERROR, 0, 0);

    Scenario = "too short";
    memset(&List, 0, sizeof(List));
    AddMemory(&List, 0x6000D000, 0x400);
    AddInterrupt(&List, 0x40);
    MappedStart = 0; MappedLength = 0;
    Status = TegraGpioPrepareController(NULL, &Context, &List, &List);
    Expect(Scenario, Status, STATUS_DEVICE_CONFIGURATION_ERROR, 0, 0);

    printf("PASS\n");
    return 0;
}
