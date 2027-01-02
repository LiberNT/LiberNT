/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The window manager's callout: one registered routine, an operation and a session-headed block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/psw32callout.c"
#include "ntos/ex/exwin32.c"
#include <hostrt.h>

typedef struct DECLSPEC_ALIGN(16) _TEST_BLOCK
{
    EX_CALLBACK_ROUTINE_BLOCK Block;
} TEST_BLOCK;

static TEST_BLOCK Blocks[4];
static ULONG BlocksAllocated;
static ULONG BlocksFreed;
static LONG BlocksReferenced;

PEX_CALLBACK_ROUTINE_BLOCK
NTAPI
ExAllocateCallBack(
    _In_ PEX_CALLBACK_FUNCTION Function,
    _In_ PVOID Context)
{
    PEX_CALLBACK_ROUTINE_BLOCK Block = &Blocks[BlocksAllocated++].Block;

    Block->Function = Function;
    Block->Context = Context;
    return Block;
}

VOID
NTAPI
ExFreeCallBack(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock)
{
    UNREFERENCED_PARAMETER(CallbackRoutineBlock);
    BlocksFreed++;
}

BOOLEAN
NTAPI
ExCompareExchangeCallBack(
    _Inout_ PEX_CALLBACK CallBack,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK NewBlock,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK OldBlock)
{
    if (CallBack->RoutineBlock.Object != OldBlock)
        return FALSE;
    CallBack->RoutineBlock.Object = NewBlock;
    return TRUE;
}

PEX_CALLBACK_ROUTINE_BLOCK
NTAPI
ExReferenceCallBackBlock(
    _Inout_ PEX_CALLBACK CallBack)
{
    if (CallBack->RoutineBlock.Object != NULL)
        BlocksReferenced++;
    return CallBack->RoutineBlock.Object;
}

VOID
NTAPI
ExDereferenceCallBackBlock(
    _Inout_ PEX_CALLBACK CallBack,
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock)
{
    HOST_CHECK(CallBack->RoutineBlock.Object == CallbackRoutineBlock);
    BlocksReferenced--;
}

PEX_CALLBACK_FUNCTION
NTAPI
ExGetCallBackBlockRoutine(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock)
{
    return CallbackRoutineBlock->Function;
}

PVOID
NTAPI
ExGetCallBackBlockContext(
    _In_ PEX_CALLBACK_ROUTINE_BLOCK CallbackRoutineBlock)
{
    return CallbackRoutineBlock->Context;
}

/* Sessions 0 and 1 have the window manager loaded, session 2 not yet, session 3 does not exist */
static UCHAR Sessions[3];
static ULONG CurrentSession = 1;
static ULONG CallerSession;
static char Trace[64];
static ULONG TraceLength;

static VOID TraceStep(char Step) { Trace[TraceLength++] = Step; Trace[TraceLength] = 0; }

ULONG NTAPI MmGetSessionIdEx(_In_ PEPROCESS Process) { UNREFERENCED_PARAMETER(Process); return CurrentSession; }

PVOID
NTAPI
MmGetSessionById(
    _In_ ULONG SessionId)
{
    TraceStep('G');
    return SessionId < RTL_NUMBER_OF(Sessions) ? &Sessions[SessionId] : NULL;
}

NTSTATUS
NTAPI
MmAttachSession(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState)
{
    UNREFERENCED_PARAMETER(ApcState);
    TraceStep('A');
    CallerSession = CurrentSession;
    CurrentSession = (ULONG)((PUCHAR)SessionEntry - Sessions);
    return STATUS_SUCCESS;
}

VOID
NTAPI
MmDetachSession(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState)
{
    UNREFERENCED_PARAMETER(SessionEntry);
    UNREFERENCED_PARAMETER(ApcState);
    TraceStep('D');
    CurrentSession = CallerSession;
}

VOID NTAPI MmQuitNextSession(_Inout_ PVOID SessionEntry) { UNREFERENCED_PARAMETER(SessionEntry); TraceStep('Q'); }
BOOLEAN NTAPI MmIsSessionAddress(_In_ PVOID Address) { UNREFERENCED_PARAMETER(Address); return TRUE; }
BOOLEAN NTAPI MmIsSessionImageAddress(_In_ PVOID Address) { UNREFERENCED_PARAMETER(Address); return CurrentSession != 2; }

typedef struct _TEST_CALL
{
    ULONG Count;
    PVOID Context;
    ULONG_PTR Operation;
    PVOID Parameters;
    UCHAR Block[0x60];
    ULONG Session;
    ULONG HeaderSession;
} TEST_CALL;

static TEST_CALL First;
static TEST_CALL Second;
static NTSTATUS FirstStatus = STATUS_SUCCESS;
static int FirstContext;
static int SecondContext;

static
NTSTATUS
NTAPI
RecordCall(
    _Inout_ TEST_CALL *Call,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Operation,
    _In_opt_ PVOID Parameters)
{
    PW32_CALLOUT_HEADER Header = Parameters;

    TraceStep('C');
    Call->Count++;
    Call->Context = Context;
    Call->Operation = (ULONG_PTR)Operation;
    Call->Parameters = Parameters;
    RtlCopyMemory(Call->Block, Parameters, sizeof(Call->Block));
    Call->Session = CurrentSession;
    Call->HeaderSession = Header->SessionId != NULL ? *Header->SessionId : MAXULONG;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FirstDispatch(_In_opt_ PVOID Context, _In_opt_ PVOID Operation, _In_opt_ PVOID Parameters)
{
    RecordCall(&First, Context, Operation, Parameters);
    return FirstStatus;
}

static NTSTATUS NTAPI SecondDispatch(_In_opt_ PVOID Context, _In_opt_ PVOID Operation, _In_opt_ PVOID Parameters)
{
    return RecordCall(&Second, Context, Operation, Parameters);
}

static ULONG BlockUlong(ULONG Offset) { return *(PULONG)&First.Block[Offset]; }
static ULONG_PTR BlockPointer(ULONG Offset) { return *(PULONG_PTR)&First.Block[Offset]; }

static VOID Reset(VOID) { RtlZeroMemory(&First, sizeof(First)); TraceLength = 0; Trace[0] = 0; FirstStatus = STATUS_SUCCESS; }

/* A window manager object keeps its session first in its body */
static ULONG Object0[8] = { 0 };
static ULONG Object1[8] = { 1 };
static ULONG Object2[8] = { 2 };
static ULONG Object3[8] = { 3 };

static
VOID
TestRegistration(VOID)
{
    W32_THREAD_CALLOUT Thread;

    RtlZeroMemory(&Thread, sizeof(Thread));
    HOST_CHECK(!PsWin32CalloutsEstablished());
    HOST_CHECK(KeGdiFlushUserBatch == NULL);
    HOST_CHECK(PsInvokeWin32Callout(W32CalloutThread, &Thread) == STATUS_SUCCESS);
    HOST_CHECK(First.Count == 0);

    HOST_CHECK(PsEstablishWin32Callouts(FirstDispatch, &FirstContext) == TRUE);
    HOST_CHECK(PsWin32CalloutsEstablished());
    HOST_CHECK(KeGdiFlushUserBatch != NULL);

    HOST_CHECK(PsEstablishWin32Callouts(SecondDispatch, &SecondContext) == TRUE);
    HOST_CHECK(BlocksAllocated == 2);
    HOST_CHECK(BlocksFreed == 1);

    Thread.Thread = (PETHREAD)(ULONG_PTR)0x1230;
    Thread.Event = W32_THREAD_ENDING;
    FirstStatus = STATUS_ALREADY_WIN32;
    HOST_CHECK(PsInvokeWin32Callout(W32CalloutThread, &Thread) == STATUS_ALREADY_WIN32);
    HOST_CHECK(First.Count == 1);
    HOST_CHECK(Second.Count == 0);
    HOST_CHECK(First.Context == &FirstContext);
    HOST_CHECK(First.Operation == 1);
    HOST_CHECK(First.Parameters == &Thread);
    HOST_CHECK(BlockUlong(0) == 0);
    HOST_CHECK(BlockPointer(8) == 0);
    HOST_CHECK(BlockPointer(0x10) == 0x1230);
    HOST_CHECK(BlockUlong(0x18) == 1);
    HOST_CHECK(strcmp(Trace, "C") == 0);
    HOST_CHECK(BlocksReferenced == 0);

    Reset();
    HOST_CHECK(KeGdiFlushUserBatch() == STATUS_SUCCESS);
    HOST_CHECK(First.Count == 1);
    HOST_CHECK(First.Operation == 7);
    HOST_CHECK(BlockUlong(0) == 0);
    HOST_CHECK(BlockPointer(8) == 0);
}

static
VOID
TestObjectMethods(VOID)
{
    PEPROCESS Process = (PEPROCESS)(ULONG_PTR)0x4560;
    ACCESS_MASK Access = 0x1ff;
    UNICODE_STRING Complete, Remaining;
    PVOID Found = (PVOID)(ULONG_PTR)1;

    Reset();
    HOST_CHECK(ExpDesktopOpen(ObOpenHandle, UserMode, Process, Object1, &Access, 3) == STATUS_SUCCESS);
    HOST_CHECK(First.Operation == 8);
    HOST_CHECK(BlockUlong(0) == W32_CALLOUT_FOR_SESSION);
    HOST_CHECK(First.HeaderSession == 1);
    HOST_CHECK(BlockUlong(0x10) == ObOpenHandle);
    HOST_CHECK(BlockPointer(0x18) == (ULONG_PTR)Process);
    HOST_CHECK(BlockPointer(0x20) == (ULONG_PTR)Object1);
    HOST_CHECK(BlockUlong(0x28) == 0x1ff);
    HOST_CHECK(BlockUlong(0x2c) == 3);
    HOST_CHECK(strcmp(Trace, "C") == 0);

    Reset();
    FirstStatus = STATUS_ACCESS_DENIED;
    HOST_CHECK(ExpDesktopOkToClose(Process, Object1, (HANDLE)(ULONG_PTR)0x44, UserMode) == FALSE);
    HOST_CHECK(First.Operation == 9);
    HOST_CHECK(BlockPointer(0x10) == (ULONG_PTR)Process);
    HOST_CHECK(BlockPointer(0x18) == (ULONG_PTR)Object1);
    HOST_CHECK(BlockPointer(0x20) == 0x44);
    HOST_CHECK(First.Block[0x28] == UserMode);

    Reset();
    ExpDesktopClose(Process, Object1, 2, 5);
    HOST_CHECK(First.Operation == 10);
    HOST_CHECK(BlockPointer(0x18) == (ULONG_PTR)Object1);
    HOST_CHECK(BlockUlong(0x20) == 2);
    HOST_CHECK(BlockUlong(0x24) == 5);

    Reset();
    ExpDesktopDelete(Object0);
    HOST_CHECK(First.Operation == 11);
    HOST_CHECK(BlockPointer(0x10) == (ULONG_PTR)Object0);
    HOST_CHECK(First.HeaderSession == 0);
    HOST_CHECK(First.Session == 0);
    HOST_CHECK(CurrentSession == 1);
    HOST_CHECK(strcmp(Trace, "GACDQ") == 0);

    Reset();
    HOST_CHECK(ExpWindowStationOkToClose(Process, Object1, (HANDLE)(ULONG_PTR)0x48, KernelMode) == TRUE);
    HOST_CHECK(First.Operation == 12);
    Reset();
    ExpWindowStationClose(Process, Object1, 1, 1);
    HOST_CHECK(First.Operation == 13);
    Reset();
    ExpWinStaObjectDelete(Object1);
    HOST_CHECK(First.Operation == 14);

    Reset();
    RtlInitUnicodeString(&Complete, L"\\Windows\\WindowStations\\WinSta0\\Default");
    RtlInitUnicodeString(&Remaining, L"\\Default");
    HOST_CHECK(ExpWinStaObjectParse(Object1, NULL, (PACCESS_STATE)(ULONG_PTR)0x7770, UserMode, OBJ_CASE_INSENSITIVE,
                                    &Complete, &Remaining, NULL, NULL, &Found) == STATUS_SUCCESS);
    HOST_CHECK(Found == NULL);
    HOST_CHECK(First.Operation == 15);
    HOST_CHECK(BlockPointer(0x10) == (ULONG_PTR)Object1);
    HOST_CHECK(BlockPointer(0x20) == 0x7770);
    HOST_CHECK(First.Block[0x28] == UserMode);
    HOST_CHECK(BlockUlong(0x2c) == OBJ_CASE_INSENSITIVE);
    HOST_CHECK(BlockPointer(0x30) == (ULONG_PTR)&Complete);
    HOST_CHECK(BlockPointer(0x38) == (ULONG_PTR)&Remaining);
    HOST_CHECK(BlockPointer(0x50) == (ULONG_PTR)&Found);

    Reset();
    HOST_CHECK(ExpWindowStationOpen(ObCreateHandle, KernelMode, Process, Object1, &Access, 1) == STATUS_SUCCESS);
    HOST_CHECK(First.Operation == 16);
    HOST_CHECK(BlockUlong(0x10) == ObCreateHandle);

    Reset();
    HOST_CHECK(ExpRawInputManagerOpen(ObOpenHandle, UserMode, Process, Object1, &Access, 1) == STATUS_SUCCESS);
    HOST_CHECK(First.Operation == 27);
    Reset();
    HOST_CHECK(ExpRawInputManagerOkToClose(Process, Object1, (HANDLE)(ULONG_PTR)0x4c, UserMode) == TRUE);
    HOST_CHECK(First.Operation == 28);
    Reset();
    ExpRawInputManagerClose(Process, Object1, 1, 1);
    HOST_CHECK(First.Operation == 29);

    /* The session of the object has no window manager mapped yet */
    Reset();
    ExpDesktopDelete(Object2);
    HOST_CHECK(First.Count == 0);
    HOST_CHECK(strcmp(Trace, "GADQ") == 0);
    HOST_CHECK(CurrentSession == 1);

    /* The session of the object is gone */
    Reset();
    ExpDesktopDelete(Object3);
    HOST_CHECK(First.Count == 0);
    HOST_CHECK(strcmp(Trace, "G") == 0);
    HOST_CHECK(BlocksReferenced == 0);
}

int main(void)
{
    TestRegistration();
    TestObjectMethods();
    return HOST_CHECK_DONE();
}
