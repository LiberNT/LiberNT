/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Handles of window procedures seen through the other character set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_WINPROC 'pW3W'
#define W32K_WINPROC_STEP 32UL
#define W32K_WINPROC_LIMIT (0xFFFFUL - W32kProcCount)

/* One procedure in one character set that a caller of the other one saw: it counts as an object until its class goes */
typedef struct _W32K_CALL_PROC
{
    W32K_USER_OBJECT Header;
    LIST_ENTRY Link;
    ULONG_PTR Proc;
    BOOLEAN Ansi;
} W32K_CALL_PROC, *PW32K_CALL_PROC;

static
BOOLEAN
W32kAddCallProc(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _Inout_ PW32K_CLASS Class,
    _In_ ULONG_PTR Proc,
    _In_ BOOLEAN Ansi)
{
    PW32K_CALL_PROC CallProc;
    PLIST_ENTRY Entry;
    HANDLE Handle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Class->CallProcs.Flink; Entry != &Class->CallProcs; Entry = Entry->Flink)
    {
        CallProc = CONTAINING_RECORD(Entry, W32K_CALL_PROC, Link);
        if (CallProc->Proc == Proc && CallProc->Ansi == Ansi)
            return TRUE;
    }
    CallProc = W32kCreateUserObject(W32kUserCallProc, sizeof(*CallProc), FullProcess->Process, &Handle);
    if (CallProc == NULL)
        return FALSE;
    CallProc->Proc = Proc;
    CallProc->Ansi = Ansi;
    InsertTailList(&Class->CallProcs, &CallProc->Link);
    return TRUE;
}

VOID
W32kFreeCallProcs(
    _Inout_ PW32K_CLASS Class)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&Class->CallProcs))
        W32kDestroyUserObject(CONTAINING_RECORD(RemoveHeadList(&Class->CallProcs), W32K_CALL_PROC, Link));
}

const W32K_PROC_ENTRY *
W32kFindClientProc(
    _In_ PW32K_FULL_PROCESS FullProcess,
    _In_ ULONG_PTR Handle)
{
    ULONG_PTR Index = Handle & 0xFFFF;

    ASSERT(W32kIsUserLocked());

    if ((Handle >> 16) != W32K_WINPROC_HANDLE || Index < W32kProcCount ||
        Index - W32kProcCount >= FullProcess->ClientProcCount)
    {
        return NULL;
    }
    return &FullProcess->ClientProcs[Index - W32kProcCount];
}

/* Entries stay until the process exits: a handle may be in use long after the window it was read from is gone */
ULONG_PTR
W32kGetClientProcHandle(
    _Inout_ PW32K_FULL_PROCESS FullProcess,
    _In_ ULONG_PTR Proc,
    _In_ BOOLEAN Ansi)
{
    PW32K_PROC_ENTRY Grown;
    ULONG Capacity;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(FullProcess->ClientProcCount <= FullProcess->ClientProcCapacity);

    if (Proc == 0 || (Proc >> 16) == W32K_WINPROC_HANDLE)
        return Proc;
    for (Index = 0; Index < FullProcess->ClientProcCount; Index++)
    {
        if (FullProcess->ClientProcs[Index].Proc == Proc && FullProcess->ClientProcs[Index].Ansi == Ansi)
            return W32K_BUILTIN_WINPROC(W32kProcCount + Index);
    }
    if (Index == W32K_WINPROC_LIMIT)
        return Proc;
    if (Index == FullProcess->ClientProcCapacity)
    {
        Capacity = min(Index + max(Index, W32K_WINPROC_STEP), W32K_WINPROC_LIMIT);
        ASSERT(Capacity > Index);
        Grown = ExAllocatePoolZero(PagedPool, Capacity * sizeof(*Grown), W32K_TAG_WINPROC);
        if (Grown == NULL)
            return Proc;
        if (Index != 0)
        {
            RtlCopyMemory(Grown, FullProcess->ClientProcs, Index * sizeof(*Grown));
            ExFreePoolWithTag(FullProcess->ClientProcs, W32K_TAG_WINPROC);
        }
        FullProcess->ClientProcs = Grown;
        FullProcess->ClientProcCapacity = Capacity;
    }
    FullProcess->ClientProcs[Index].Proc = Proc;
    FullProcess->ClientProcs[Index].Ansi = Ansi;
    FullProcess->ClientProcCount = Index + 1;
    return W32K_BUILTIN_WINPROC(W32kProcCount + Index);
}

VOID
W32kFreeClientProcs(
    _Inout_ PW32K_FULL_PROCESS FullProcess)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (FullProcess->ClientProcs != NULL)
        ExFreePoolWithTag(FullProcess->ClientProcs, W32K_TAG_WINPROC);
    FullProcess->ClientProcs = NULL;
    FullProcess->ClientProcCount = 0;
    FullProcess->ClientProcCapacity = 0;
}

/* The procedure of a window or class as a caller of the given character set sees it */
ULONG_PTR
W32kClientProcFor(
    _Inout_opt_ PW32K_FULL_PROCESS FullProcess,
    _Inout_ PW32K_CLASS Class,
    _In_ LONG ProcIndex,
    _In_ ULONG_PTR Proc,
    _In_ BOOLEAN ProcAnsi,
    _In_ BOOLEAN Ansi)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(ProcIndex == W32K_NO_CLIENT_PROC || (ULONG)ProcIndex < W32kProcCount);

    if (FullProcess == NULL)
        return Proc;
    if (ProcIndex != W32K_NO_CLIENT_PROC)
    {
        if (!FullProcess->Pfns.Initialized)
            return Proc;
        return Ansi ? FullProcess->Pfns.ProcsA[ProcIndex] : FullProcess->Pfns.ProcsW[ProcIndex];
    }
    if (ProcAnsi == Ansi || Proc == 0 || !W32kAddCallProc(FullProcess, Class, Proc, ProcAnsi))
        return Proc;
    return W32kGetClientProcHandle(FullProcess, Proc, ProcAnsi);
}

ULONG_PTR
W32kWindowProcFor(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Ansi)
{
    PW32K_FULL_PROCESS FullProcess = (Window->Thread != NULL) ? W32kFullProcess(Window->Thread->Process) : NULL;
    BOOLEAN ProcAnsi = !(Window->Flags & W32K_WINDOW_UNICODE);
    LONG ProcIndex = Window->ProcIndex;
    ULONG_PTR Proc = Window->WindowProc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* An edit control keeps the character set of its text whoever subclasses it */
    if (ProcIndex == W32kProcEdit && ProcAnsi != Ansi && FullProcess != NULL && FullProcess->Pfns.Initialized)
    {
        Proc = ProcAnsi ? FullProcess->Pfns.ProcsA[ProcIndex] : FullProcess->Pfns.ProcsW[ProcIndex];
        ProcIndex = W32K_NO_CLIENT_PROC;
    }
    return W32kClientProcFor(FullProcess, Window->Class, ProcIndex, Proc, ProcAnsi, Ansi);
}

/* A new procedure of a window or class: one of user32's own, one behind a handle, or an address of the caller's character set */
VOID
W32kTakeClientProc(
    _In_opt_ PW32K_FULL_PROCESS FullProcess,
    _In_ ULONG_PTR Value,
    _In_ BOOLEAN Ansi,
    _Out_ PLONG ProcIndex,
    _Out_ PULONG_PTR Proc,
    _Out_ PBOOLEAN ProcAnsi)
{
    const W32K_PROC_ENTRY *Entry;
    LONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    *ProcIndex = W32K_NO_CLIENT_PROC;
    *Proc = Value;
    *ProcAnsi = Ansi;
    if ((Value >> 16) == W32K_WINPROC_HANDLE && (Value & 0xFFFF) < W32kProcCount)
    {
        *ProcIndex = (LONG)(Value & 0xFFFF);
        return;
    }
    if (FullProcess == NULL)
        return;
    Entry = W32kFindClientProc(FullProcess, Value);
    if (Entry != NULL)
    {
        *Proc = Entry->Proc;
        *ProcAnsi = Entry->Ansi;
    }
    for (Index = 0; Index < W32kProcCount && FullProcess->Pfns.Initialized; Index++)
    {
        if (*Proc == FullProcess->Pfns.ProcsA[Index] || *Proc == FullProcess->Pfns.ProcsW[Index])
        {
            *ProcIndex = Index;
            return;
        }
    }
}

/* FIXME: the values of the kinds are LiberNT's own; user32 is the only caller */
ULONG_PTR
APIENTRY
NtUserGetCPD(
    _In_ HWND Handle,
    _In_ DWORD Flags,
    _In_ ULONG_PTR Proc)
{
    BOOLEAN Ansi = (Flags & W32K_CPD_ANSI) != 0;
    const W32K_PROC_ENTRY *Entry;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Window;
    PW32K_CLASS Class;
    ULONG_PTR Result = 0;
    NTSTATUS Status;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return 0;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);

    switch (Flags & ~W32K_CPD_ANSI)
    {
        case W32K_CPD_WINDOW:
        case W32K_CPD_CLASS:
            Window = W32kValidateWindow(Handle);
            if (Window == NULL)
            {
                W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
                break;
            }
            if (Window->Thread == NULL || Window->Thread->Process != W32Thread->Process)
            {
                W32kSetLastError(ERROR_ACCESS_DENIED);
                break;
            }
            Class = Window->Class;
            if (Flags & W32K_CPD_WINDOW)
                Result = W32kWindowProcFor(Window, Ansi);
            else
                Result = W32kClientProcFor(FullProcess, Class, Class->ProcIndex, Class->WindowProc,
                                           (Class->Flags & W32K_CLASS_ANSI) != 0, Ansi);
            break;

        case W32K_CPD_ALLOCATE:
            Result = W32kGetClientProcHandle(FullProcess, Proc, Ansi);
            break;

        case W32K_CPD_RESOLVE:
            Entry = W32kFindClientProc(FullProcess, Proc);
            if (Entry != NULL && Entry->Ansi == Ansi)
                Result = Entry->Proc;
            break;

        default:
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            break;
    }
    W32kLeaveUser();
    return Result;
}
