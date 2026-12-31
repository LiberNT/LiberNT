/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A system service gets every parameter its table entry declares, up to the 19 of the x64 encoding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/amd64/traphandler.c"
#include <hostrt.h>
#include <stdio.h>

#define SLOTS_BELOW 64

KSERVICE_TABLE_DESCRIPTOR KeServiceDescriptorTable[SSDT_MAX_ENTRIES];
KSERVICE_TABLE_DESCRIPTOR KeServiceDescriptorTableShadow[SSDT_MAX_ENTRIES];
ULONG_PTR MmUserProbeAddress = MAXULONG_PTR;

static ULONG64 TestService(VOID) { return 0; }
static ULONG64 CompactService(VOID) { return 1; }
static LONG CompactTable[2];
static UCHAR CompactArgs[2];

BOOLEAN NTAPI KiIsCompactServiceTable(_In_opt_ const VOID *Base) { return Base == CompactTable; }

static ULONG_PTR ServiceBase[1] = { (ULONG_PTR)TestService };
static UCHAR ServiceArgs[1];
static ULONG64 TestProcess[0x400];
static ULONG64 Stack[SLOTS_BELOW + (sizeof(KTRAP_FRAME) / sizeof(ULONG64)) + 1];
static ULONG64 UserStack[1 + 20];

static VOID Run(ULONG Parameters)
{
    PKTRAP_FRAME TrapFrame = (PKTRAP_FRAME)&Stack[SLOTS_BELOW];
    PULONG64 Area = (PULONG64)((PUCHAR)TrapFrame - MAX_SYSCALL_PARAM_SIZE);
    PVOID Routine;
    ULONG Index;

    RtlZeroMemory(Stack, sizeof(Stack));
    for (Index = 0; Index < RTL_NUMBER_OF(UserStack); Index++)
        UserStack[Index] = 0x5000 + Index;

    ServiceArgs[0] = (UCHAR)(Parameters * sizeof(ULONG64));
    KeServiceDescriptorTable[0].Base = ServiceBase;
    KeServiceDescriptorTable[0].Limit = 1;
    KeServiceDescriptorTable[0].Number = ServiceArgs;
    KeGetCurrentThread()->ApcState.Process = (PKPROCESS)TestProcess;

    TrapFrame->Rax = 0;
    TrapFrame->Rsp = (ULONG64)(ULONG_PTR)UserStack;
    Routine = KiSystemCallHandler(TrapFrame, KeServiceDescriptorTable, KeServiceDescriptorTableShadow);

    HOST_CHECK_MSG(Routine == (PVOID)TestService, "%u parameters: the handler returned %p instead of the service",
                   (unsigned)Parameters, Routine);
    HOST_CHECK_MSG(Parameters * sizeof(ULONG64) <= MAX_SYSCALL_PARAM_SIZE,
                   "%u parameters do not fit the %u bytes the entry stub reserves", (unsigned)Parameters,
                   (unsigned)MAX_SYSCALL_PARAM_SIZE);
    if (Parameters * sizeof(ULONG64) > MAX_SYSCALL_PARAM_SIZE)
        return;
    for (Index = KI_REGISTER_PARAMS; Index < Parameters; Index++)
    {
        HOST_CHECK_MSG(Area[Index] == UserStack[1 + Index], "%u parameters: parameter %u is %#llx instead of %#llx",
                       (unsigned)Parameters, (unsigned)Index, (unsigned long long)Area[Index],
                       (unsigned long long)UserStack[1 + Index]);
    }
}

static VOID RunCompact(ULONG StackParameters)
{
    PKTRAP_FRAME TrapFrame = (PKTRAP_FRAME)&Stack[SLOTS_BELOW];
    PULONG64 Area = (PULONG64)((PUCHAR)TrapFrame - MAX_SYSCALL_PARAM_SIZE);
    LONG_PTR Offset = (PUCHAR)CompactService - (PUCHAR)CompactTable;
    PVOID Routine;
    ULONG Index;

    RtlZeroMemory(Stack, sizeof(Stack));
    for (Index = 0; Index < RTL_NUMBER_OF(UserStack); Index++)
        UserStack[Index] = 0x7000 + Index;

    /* A compacted entry holds the routine's offset from the table over the count of its stack parameters */
    CompactTable[1] = (LONG)((ULONG)Offset << 4) | (LONG)StackParameters;
    KeServiceDescriptorTable[0].Base = (PULONG_PTR)CompactTable;
    KeServiceDescriptorTable[0].Limit = 2;
    KeServiceDescriptorTable[0].Number = CompactArgs;
    KeGetCurrentThread()->ApcState.Process = (PKPROCESS)TestProcess;

    TrapFrame->Rax = 1;
    TrapFrame->Rsp = (ULONG64)(ULONG_PTR)UserStack;
    Routine = KiSystemCallHandler(TrapFrame, KeServiceDescriptorTable, KeServiceDescriptorTableShadow);

    HOST_CHECK_MSG(Routine == (PVOID)CompactService, "%u stack parameters: the handler returned %p instead of %p",
                   (unsigned)StackParameters, Routine, (PVOID)CompactService);
    for (Index = KI_REGISTER_PARAMS; Index < KI_REGISTER_PARAMS + StackParameters; Index++)
    {
        HOST_CHECK_MSG(Area[Index] == UserStack[1 + Index], "%u stack parameters: parameter %u is %#llx instead of %#llx",
                       (unsigned)StackParameters, (unsigned)Index, (unsigned long long)Area[Index],
                       (unsigned long long)UserStack[1 + Index]);
    }
}

int main(void)
{
    /* The x64 service table encodes the stack parameters in four bits: 4 in registers and up to 15 on the stack */
    Run(5);
    Run(16);
    Run(17);
    Run(19);
    RunCompact(0);
    RunCompact(2);
    RunCompact(15);
    return HOST_CHECK_DONE();
}
