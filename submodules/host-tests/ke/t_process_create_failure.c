/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process whose creation fails after it got its address space is deleted together with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NTAPI
#define PAGED_CODE()
#define _In_
#define _In_opt_
#define _Outptr_
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_COMMITMENT_LIMIT ((NTSTATUS)0xC000012D)
#define IMAGE_FILE_MACHINE_NATIVE 0x8664
#define IMAGE_FILE_MACHINE_AMD64 0x8664
#define KI_EMULATED_USER_MACHINE 0x14c
#define PSP_PAGE_PRIORITY_NORMAL 5
#define PROCESS_PRIORITY_CLASS_NORMAL 2
#define PROCESS_PRIORITY_CLASS_HIGH 3
#define PROCESS_PRIORITY_CLASS_REALTIME 4
#define PROCESS_CREATE_FLAGS_NO_DEBUG_INHERIT 2
#define PROCESS_CREATE_FLAGS_OVERRIDE_ADDRESS_SPACE 0x10
#define PSP_PROCESS_CREATE_PICO_MASK 0x30000000
#define PSP_PROCESS_CREATE_PICO_CLONE 0x20000000
#define PSP_CONTROL_FLOW_GUARD_POLICY 7
#define SEM_FAILCRITICALERRORS 1
#define SEM_NOALIGNMENTFAULTEXCEPT 4
#define KI_PROCESS_AFFINITY_EXTENSION 0
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define InitializeListHead(l) ((l)->Flink = (l)->Blink = (l))
#define ExInitializePushLock(l) (*(l) = 0)
#define ExInitializeRundownProtection(r) (*(r) = 0)
#define InterlockedIncrement64(p) (++*(p))
#define ASSERT(e) CHECK(e)
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d, stage %d: %s failed\n", __LINE__, Stage, #e); } } while (0)

typedef void VOID, *PVOID, *HANDLE, *POBJECT_ATTRIBUTES, *POBJECT_TYPE, *PACCESS_TOKEN;
typedef unsigned char BOOLEAN, UCHAR;
typedef char KPROCESSOR_MODE;
typedef unsigned short USHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef unsigned long long ULONGLONG;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef struct { long long QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { int Name; } OBJECT_NAME_INFORMATION, *POBJECT_NAME_INFORMATION;
typedef struct { ULONG Bits; } KI_PROCESSOR_SET[1], KI_PROCESS_AFFINITY, *PKI_PROCESS_AFFINITY;
typedef struct { int Unused; } KPROCESS, *PKPROCESS;
typedef struct { USHORT Machine; } SECTION_IMAGE_INFORMATION;
typedef enum { IoPriorityNormal = 2 } IO_PRIORITY_HINT;
typedef enum { PsProcessPriorityBackground } PSPROCESSPRIORITYMODE;
typedef struct _EPROCESS
{
    KPROCESS Pcb;
    LIST_ENTRY ThreadListHead, JobLinks, SessionProcessLinks, MmProcessLinks, TimerResolutionLink;
    ULONG_PTR ProcessLock, ThreadListLock, AddressCreationLock, RundownProtect;
    LARGE_INTEGER CreateTime;
    ULONGLONG SequenceNumber;
    NTSTATUS ExitStatus;
    USHORT Machine;
    ULONG DefaultPagePriority, DefaultIoPriority, DefaultHardErrorProcessing;
    HANDLE InheritedFromUniqueProcessId, UniqueProcessId;
    UCHAR PriorityClass;
    BOOLEAN NoDebugInherit, Minimal, OverrideAddressSpace, PicoCreated, HasAddressSpace;
    struct { POBJECT_NAME_INFORMATION ImageFileName; } SeAuditProcessCreationInfo;
} EPROCESS, *PEPROCESS;

typedef enum { None, Security, Primary, Space, CfgBitmap, Layout, SystemDll } STAGE;

static STAGE Stage;
static unsigned Checks, Failures, SpaceCreated, SpaceDeleted, Deleted;
static EPROCESS SystemProcess, Memory;
static OBJECT_NAME_INFORMATION AuditedName;
static PEPROCESS PsInitialSystemProcess = &SystemProcess;
static POBJECT_TYPE PsProcessType;
static ULONGLONG PspProcessSequenceNumber;
static signed char PspPriorityTable[8];
static struct { ULONG Bitmap[1]; } KeActiveProcessors;

static NTSTATUS Fails(STAGE Which) { return Stage == Which ? STATUS_COMMITMENT_LIMIT : STATUS_SUCCESS; }
static NTSTATUS ObCreateObject(KPROCESSOR_MODE a, POBJECT_TYPE b, POBJECT_ATTRIBUTES c, KPROCESSOR_MODE d, PVOID e, ULONG Size, ULONG f, ULONG g, PVOID *Object)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g;
    CHECK(Size == sizeof(Memory));
    memset(&Memory, 0xcc, sizeof(Memory));
    *Object = &Memory;
    return STATUS_SUCCESS;
}
static VOID ObDereferenceObject(PVOID Object)
{
    PEPROCESS Process = Object;

    Deleted++;
    if (Process->HasAddressSpace)
    {
        CHECK(SpaceCreated == 1);
        SpaceDeleted++;
    }
}
static VOID KiAttachProcessAffinity(PKPROCESS a, PKI_PROCESS_AFFINITY b) { (void)a; (void)b; }
static VOID KeQuerySystemTime(PLARGE_INTEGER Time) { Time->QuadPart = 1; }
static NTSTATUS MmGetSectionImageInformation(PVOID a, SECTION_IMAGE_INFORMATION *b) { (void)a; b->Machine = IMAGE_FILE_MACHINE_NATIVE; return STATUS_SUCCESS; }
static VOID PspInheritQuota(PEPROCESS a, PEPROCESS b) { (void)a; (void)b; }
static VOID ObInheritDeviceMap(PEPROCESS a, PEPROCESS b) { (void)a; (void)b; }
static NTSTATUS PspInitializeProcessSecurity(PEPROCESS a, PEPROCESS b) { (void)a; (void)b; return Fails(Security); }
static NTSTATUS PspAssignPrimaryToken(PEPROCESS a, HANDLE b, PACCESS_TOKEN c) { (void)a; (void)b; (void)c; return Fails(Primary); }
static BOOLEAN MmCreateProcessAddressSpace(ULONG a, PEPROCESS b, PULONG_PTR c) { (void)a; (void)b; c[0] = c[1] = 0x1000; if (Stage == Space) return FALSE; SpaceCreated++; return TRUE; }
static ULONG *KiProcessAffinity(PKPROCESS a) { static ULONG Bits = 1; (void)a; return &Bits; }
static VOID KiAndProcessorSets(KI_PROCESSOR_SET a, ULONG *b, ULONG *c) { a->Bits = *b & *c; }
static VOID KiCopyProcessorSet(KI_PROCESSOR_SET a, ULONG *b) { a->Bits = *b; }
static VOID KeInitializeProcess(PKPROCESS a, signed char b, KI_PROCESSOR_SET c, PULONG_PTR d, BOOLEAN e) { (void)a; (void)b; (void)c; (void)e; CHECK(d[0] != 0); }
static VOID PspComputeQuantumAndPriority(PEPROCESS a, PSPROCESSPRIORITYMODE b, UCHAR *c) { (void)a; (void)b; *c = 6; }
static VOID KeSetQuantumProcess(PKPROCESS a, UCHAR b) { (void)a; (void)b; }
static NTSTATUS MmCreateProcessCfgBitmap(PEPROCESS a, PVOID b, ULONGLONG c) { (void)a; (void)b; (void)c; return Fails(CfgBitmap); }
static NTSTATUS MmInitializeProcessAddressSpace(PEPROCESS a, PEPROCESS b, PVOID c, PULONG d, POBJECT_NAME_INFORMATION *e) { (void)a; (void)b; (void)c; (void)d; *e = &AuditedName; return Fails(Layout); }
static NTSTATUS PspMapSystemDll(PEPROCESS a, PVOID *b, BOOLEAN c) { (void)a; (void)b; (void)c; return Fails(SystemDll); }

#include "process_create_failure.h"

static VOID
Create(STAGE Which, PEPROCESS Parent, PVOID Section, NTSTATUS Expected)
{
    PEPROCESS Process = (PEPROCESS)(uintptr_t)1;
    NTSTATUS Status;

    Stage = Which;
    SpaceCreated = SpaceDeleted = Deleted = 0;
    Status = PspAllocateProcess(NULL, 0, Parent, Section, &Memory, 0, 0, &Process);
    CHECK(Status == Expected);
    CHECK((Process != NULL) == NT_SUCCESS(Expected));
    CHECK(Memory.SeAuditProcessCreationInfo.ImageFileName == (Which == None || Which >= Layout ? &AuditedName : NULL));
    CHECK(Deleted == (NT_SUCCESS(Expected) ? 0 : 1));
    CHECK(SpaceCreated == (Which == None || Which >= CfgBitmap));
    CHECK(SpaceDeleted == (NT_SUCCESS(Expected) ? 0 : SpaceCreated));
    if (NT_SUCCESS(Expected))
        CHECK(Process->HasAddressSpace);
}

int
main(void)
{
    static EPROCESS Parent;
    int Section;

    KeActiveProcessors.Bitmap[0] = 1;
    Create(None, &Parent, &Section, STATUS_SUCCESS);
    Create(None, &Parent, NULL, STATUS_SUCCESS);
    Create(None, PsInitialSystemProcess, NULL, STATUS_SUCCESS);
    Create(Security, &Parent, &Section, STATUS_COMMITMENT_LIMIT);
    Create(Primary, &Parent, &Section, STATUS_COMMITMENT_LIMIT);
    Create(Space, &Parent, &Section, STATUS_INSUFFICIENT_RESOURCES);
    Create(CfgBitmap, &Parent, &Section, STATUS_COMMITMENT_LIMIT);
    Create(Layout, &Parent, &Section, STATUS_COMMITMENT_LIMIT);
    Create(Layout, &Parent, NULL, STATUS_COMMITMENT_LIMIT);
    Create(SystemDll, &Parent, &Section, STATUS_COMMITMENT_LIMIT);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
