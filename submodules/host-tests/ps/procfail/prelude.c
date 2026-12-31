/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bindings for the failure paths of process creation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

typedef void VOID, *PVOID;
typedef int BOOLEAN, NTSTATUS;
typedef unsigned long long ULONG_PTR;
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES (-1)
#define STATUS_PROCESS_IS_TERMINATING (-2)
#define NT_SUCCESS(Status) ((Status) >= 0)

typedef struct _EPROCESS
{
    struct { int Unused; } Pcb;
    struct { PVOID ImageFileName; } SeAuditProcessCreationInfo;
    BOOLEAN HasAddressSpace, Minimal;
    int PriorityClass, DefaultHardErrorProcessing;
} EPROCESS, *PEPROCESS;

#define PSP_PROCESS_CREATE_PICO_MASK 0x100
#define PSP_PROCESS_CREATE_PICO_CLONE 0x200
#define PROCESS_CREATE_FLAGS_OVERRIDE_ADDRESS_SPACE 0x400
#define PSF_HAS_ADDRESS_SPACE_BIT 1
#define PSF_OVERRIDE_ADDRESS_SPACE_BIT 2
#define PSF2_PICO_CREATED_BIT 3
#define PspSetProcessFlag(Process, Bit) ((Bit) == PSF_HAS_ADDRESS_SPACE_BIT ? ((Process)->HasAddressSpace = TRUE) : 0)
#define PspClearProcessFlag(Process, Bit) \
    ((Bit) == PSF_HAS_ADDRESS_SPACE_BIT ? ((Process)->HasAddressSpace = FALSE) : 0)
#define PspSetProcessFlag2(...) ((void)0)
#define KiAndProcessorSets(...) ((void)0)
#define KiCopyProcessorSet(...) ((void)0)
#define KeInitializeProcess(...) ((void)0)
#define PspComputeQuantumAndPriority(...) ((void)0)
#define KeSetQuantumProcess(...) ((void)0)
#define PROCESS_LOCALS \
    PEPROCESS Clone = NULL; \
    NTSTATUS Status = STATUS_SUCCESS; \
    ULONG_PTR DirectoryTableBase[2] = { 0 }; \
    int Flags = 0; \
    PEPROCESS PsInitialSystemProcess = NULL; \
    PVOID AuditName = NULL; \
    (void)DirectoryTableBase; (void)Status

static int Registered;
static NTSTATUS CfgStatus, InitializeStatus;

static BOOLEAN
MmCreateProcessAddressSpace(int MinWs, PEPROCESS Process, ULONG_PTR *DirectoryTableBase)
{
    (void)MinWs; (void)Process; (void)DirectoryTableBase;
    ++Registered;
    return TRUE;
}

static VOID
MmDeleteProcessAddressSpace(PEPROCESS Process)
{
    --Registered;
    Process->HasAddressSpace = FALSE;
}

#define MmCreateProcessCfgBitmap(...) CfgStatus
#define MmInitializeProcessAddressSpace(...) InitializeStatus
static VOID DeleteProcess(PEPROCESS Process);
#define ObDereferenceObject(Process) DeleteProcess(Process)
