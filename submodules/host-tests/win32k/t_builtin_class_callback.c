/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The builtin class callback is entered with the user lock its caller holds, which the callout drops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/class.c"
#include <hostrt.h>
#include <stdio.h>
#include <stdlib.h>

#include "session.h"

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kSystemClassSessionPart };
static PRTL_ATOM_TABLE HostAtomTable;

PRTL_ATOM_TABLE *W32kUserAtomTableOf(VOID)
{
    return &HostAtomTable;
}

static LONG LockDepth;
static ULONG Callbacks;
static LONG DepthAtCallback = -1;
static ULONG Registered;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastError(ULONG Error) { (VOID)Error; }
VOID W32kLoadSystemCursors(VOID) { }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { (VOID)Status; }

NTSTATUS NTAPI RtlAddAtomToAtomTable(PRTL_ATOM_TABLE AtomTable, PWSTR AtomName, PRTL_ATOM Atom)
{
    (VOID)AtomTable;
    (VOID)AtomName;
    HOST_CHECK_MSG(LockDepth == 1, "a builtin class is registered at lock depth %ld", (long)LockDepth);
    Registered++;
    *Atom = 0;
    return STATUS_NO_MEMORY;
}

NTSTATUS
W32kCallClient(
    _In_ W32K_CALLBACK Callback,
    _In_reads_bytes_(Length) PVOID Arguments,
    _In_ ULONG Length,
    _Out_opt_ PVOID *Result,
    _Out_opt_ PULONG ResultLength)
{
    (VOID)Arguments;
    (VOID)Length;
    HOST_CHECK_MSG(Callback == W32kCallbackInitBuiltinClasses, "callback %u instead of InitBuiltinClasses",
                   (unsigned)Callback);
    Callbacks++;
    DepthAtCallback = LockDepth;
    if (Result != NULL)
        *Result = NULL;
    if (ResultLength != NULL)
        *ResultLength = 0;
    return STATUS_SUCCESS;
}

VOID W32kLoadSystemIcons(VOID) { }

PVOID NTAPI W32kGetSystemCursor(W32K_SYSTEM_CURSOR Index)
{
    UNREFERENCED_PARAMETER(Index);
    return NULL;
}

int main(void)
{
    static W32K_FULL_PROCESS FullProcess;
    static W32K_PROCESS Process;
    static W32K_THREAD Thread;
    static W32K_CLASS Desktop;
    NTSTATUS Status;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    InitializeListHead(&W32kSystemClasses);
    InsertHeadList(&W32kSystemClasses, &Desktop.Link);
    InitializeListHead(&FullProcess.Classes);
    FullProcess.Pfns.Initialized = TRUE;
    FullProcess.Pfns.User32 = 0x7FF800000000ULL;
    Process.FullState = &FullProcess;
    Thread.Process = &Process;

    LockDepth = 1;
    Status = W32kEnsureBuiltinClasses(&Thread);

    HOST_CHECK_MSG(NT_SUCCESS(Status), "status %#lx", (unsigned long)Status);
    HOST_CHECK_MSG(Callbacks == 0, "registering the builtin classes prepares the process for windows");
    W32kPrepareFirstWindow(&Thread);
    HOST_CHECK_MSG(Callbacks == 1, "%u callbacks instead of one", (unsigned)Callbacks);
    HOST_CHECK_MSG(DepthAtCallback == 1, "the callout is entered at lock depth %ld instead of the caller's 1",
                   (long)DepthAtCallback);
    HOST_CHECK_MSG(LockDepth == 1, "the caller gets back lock depth %ld instead of 1", (long)LockDepth);
    HOST_CHECK_MSG(FullProcess.BuiltinsRegistered, "the builtins are not marked registered");
    HOST_CHECK_MSG(Registered == RTL_NUMBER_OF(W32kBuiltinClasses), "%u of %u builtin classes registered",
                   (unsigned)Registered, (unsigned)RTL_NUMBER_OF(W32kBuiltinClasses));

    Callbacks = 0;
    Status = W32kEnsureBuiltinClasses(&Thread);
    W32kPrepareFirstWindow(&Thread);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Callbacks == 0, "a second call registers the builtins again");
    return HOST_CHECK_DONE();
}
