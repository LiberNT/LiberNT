/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVX state in exceptions, thread contexts and user APCs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

extern NTSTATUS EnterWithYmm(HANDLE Thread, PCONTEXT Context, PVOID Pattern, PVOID Service);
extern BOOLEAN IsYmmUseTracked(VOID);
extern BYTE YmmFault, YmmResume;
extern VOID NTAPI YmmApc(PVOID NormalContext, PVOID Argument1, PVOID Argument2);

static BYTE Pattern[16 * sizeof(M128A)];
static BYTE *Expected;
static const BYTE StackMark = 0xa5;
static ULONG Exceptions, Apcs;
static BOOLEAN UseTracked;

/* Leaves a mark where the next exception frame goes */
static DECLSPEC_NOINLINE VOID
MarkStack(VOID)
{
    volatile BYTE Below[0x4000];
    ULONG Index;

    for (Index = 0; Index < sizeof(Below); ++Index)
        Below[Index] = StackMark;
}

/* An area the mask does not claim keeps what the stack held, or is cleared */
static VOID
CheckUnused(const BYTE *Area, ULONG Length)
{
    ULONG Index, Foreign = 0;

    for (Index = 0; Index < Length; ++Index)
        Foreign += Area[Index] != StackMark && Area[Index] != 0;
    ok(!Foreign, "%lu bytes of the unused area come from elsewhere\n", Foreign);
}

static VOID
CheckYmm(PCONTEXT Context, const char *Source)
{
    DWORD64 Mask = 0;
    DWORD Length = 0;
    PVOID Area;
    BOOL Success;

    Success = GetXStateFeaturesMask(Context, &Mask);
    ok(Success, "%s: no feature mask\n", Source);
    Area = LocateXStateFeature(Context, XSTATE_AVX, &Length);
    ok(Area && Length == sizeof(Pattern), "%s: invalid AVX area, length %lu\n", Source, Length);
    if (Expected || UseTracked)
        ok(!!(Mask & XSTATE_MASK_AVX) == !!Expected, "%s: unexpected AVX mask %I64x\n", Source, Mask);
    else
        skip("%s: the processor does not track the use of AVX\n", Source);
    if (!Area || Length != sizeof(Pattern))
        return;
    if (Expected)
        ok(!memcmp(Area, Expected, Length), "%s: wrong upper halves\n", Source);
    else
        CheckUnused(Area, Length);
}

static LONG CALLBACK
HandleFault(PEXCEPTION_POINTERS Info)
{
    if (Info->ExceptionRecord->ExceptionCode != STATUS_ILLEGAL_INSTRUCTION ||
        Info->ExceptionRecord->ExceptionAddress != &YmmFault)
        return EXCEPTION_CONTINUE_SEARCH;
    ++Exceptions;
    CheckYmm(Info->ContextRecord, "exception");
    Info->ContextRecord->Rip = (ULONG_PTR)&YmmResume;
    return EXCEPTION_CONTINUE_EXECUTION;
}

VOID
CheckApcContext(PCONTEXT Context)
{
    ++Apcs;
    if ((Context->ContextFlags & CONTEXT_XSTATE) == CONTEXT_XSTATE)
        CheckYmm(Context, "APC");
    else
        ok(!LocateXStateFeature(Context, XSTATE_AVX, NULL), "AVX present without CONTEXT_XSTATE\n");
}

static VOID
CheckThread(VOID)
{
    DWORD Length = 0;
    PCONTEXT Context = NULL;
    PVOID Buffer;
    NTSTATUS Status;
    BOOL Success;

    InitializeContext2(NULL, CONTEXT_ALL | CONTEXT_XSTATE, NULL, &Length, XSTATE_MASK_AVX);
    ok(Length >= sizeof(CONTEXT), "context length %lu\n", Length);
    if (Length < sizeof(CONTEXT))
        return;
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length);
    ok(Buffer != NULL, "cannot allocate context\n");
    if (!Buffer)
        return;
    Success = InitializeContext2(Buffer, CONTEXT_ALL | CONTEXT_XSTATE, &Context, &Length, XSTATE_MASK_AVX);
    ok(Success, "InitializeContext2 failed %lu\n", GetLastError());
    if (Success)
    {
        ok(SetXStateFeaturesMask(Context, XSTATE_MASK_AVX), "cannot request AVX\n");
        Status = EnterWithYmm(NtCurrentThread(), Context, Expected, NtGetContextThread);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
            CheckYmm(Context, "NtGetContextThread");
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
}

START_TEST(ExceptionXState)
{
    PVOID Handler;
    ULONG Index;
    NTSTATUS Status;

    if (!(GetEnabledXStateFeatures() & XSTATE_MASK_AVX))
    {
        skip("AVX is disabled\n");
        return;
    }
    UseTracked = IsYmmUseTracked();
    Handler = AddVectoredExceptionHandler(1, HandleFault);
    ok(Handler != NULL, "cannot install exception handler\n");
    if (!Handler)
        return;
    for (Index = 0; Index < sizeof(Pattern); ++Index)
        Pattern[Index] = (BYTE)(Index + 1);
    for (Index = 0; Index < 2; ++Index)
    {
        /* The kernel buffer of the first exception holds the pattern when the second one takes it again */
        Expected = Pattern;
        EnterWithYmm(NULL, NULL, Expected, NULL);
        Expected = Index ? NULL : Pattern;
        MarkStack();
        EnterWithYmm(NULL, NULL, Expected, NULL);
        ok_eq_ulong(Exceptions, 2 * Index + 2);
        CheckThread();
        Status = NtQueueApcThread(NtCurrentThread(), YmmApc, NULL, NULL, NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = EnterWithYmm(NULL, NULL, Expected, NtTestAlert);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok_eq_ulong(Apcs, Index + 1);
        }
    }
    ok(RemoveVectoredExceptionHandler(Handler), "cannot remove handler\n");
}
