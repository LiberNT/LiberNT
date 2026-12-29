/*
 * PROJECT:     LiberNT verification kit
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locks-layer positive control: wine-style statically initialized
 *              critical sections must stop the Locks layer on any NT10 verifier
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

/* lockscanary — positive control for the application-verifier Locks layer.
 *
 * The Winesync parts of LiberNT (kernelbase, comctl32, a hundred-plus dll/
 * files) initialize critical sections statically: the debug block is born
 * pre-linked and the section never passes RtlInitializeCriticalSection.
 * The verifier Locks layer tracks sections through initialization, so the
 * first enter of such a section raises stop 0x210 (LOCK_NOT_INITIALIZED).
 * Measured matrix, identical on genuine Windows 11 and on LiberNT:
 *
 *   verifier absent          -> every variant exits 0 (the pattern is benign
 *                               at runtime; Wine survives on it everywhere)
 *   verifier, Locks armed    -> "static" and "staticzero" die in a verifier
 *                               stop before exit; "dynamic" exits 0
 *   verifier, Locks bit off  -> "static" exits 0 at process scope (runtime
 *                               first-use stops in winesync dlls are
 *                               continuable noise, not process failures)
 *
 * A run of "static" that exits 0 under a Locks-armed verifier therefore
 * proves the Locks layer is not enforcing, and any clean verifier log from
 * the same arming is a false clean. "dynamic" is the negative control: it
 * must never stop, so a stop there means the probe itself is broken.
 *
 * Usage: lockscanary.exe [static|staticzero|dynamic]   (default: static)
 * Exit 0 = no verifier stop during the probe; a stop kills the process.
 *
 * The critical-section and debug-block layouts below are the public x64
 * SDK layouts (winnt.h RTL_CRITICAL_SECTION{,_DEBUG}); they are spelled
 * out here so the probe controls the exact initializer bytes the way the
 * winesync sources do, without depending on host header particulars.
 */
#include <stdio.h>
#include <string.h>

typedef long LONG;
typedef unsigned short USHORT;
typedef unsigned long ULONG;
typedef unsigned long long ULONG_PTR;
typedef void *PVOID;
typedef PVOID HANDLE;

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;

typedef struct _CS_DEBUG {
    USHORT Type;
    USHORT CreatorBackTraceIndex;
    struct _CS *CriticalSection;
    LIST_ENTRY ProcessLocksList;
    ULONG EntryCount;
    ULONG ContentionCount;
    ULONG_PTR SpareUnion;
} CS_DEBUG;

typedef struct _CS {
    CS_DEBUG *DebugInfo;
    LONG LockCount;
    LONG RecursionCount;
    HANDLE OwningThread;
    HANDLE LockSemaphore;
    ULONG_PTR SpinCount;
} CS;

__declspec(dllimport) void __stdcall ExitProcess(unsigned int);
__declspec(dllimport) long __stdcall RtlInitializeCriticalSection(CS *);
__declspec(dllimport) long __stdcall RtlEnterCriticalSection(CS *);
__declspec(dllimport) long __stdcall RtlLeaveCriticalSection(CS *);
__declspec(dllimport) long __stdcall RtlDeleteCriticalSection(CS *);

static CS cs_dynamic;

/* kernelbase locale/tzname pattern: a string pointer in the spare union */
static CS_DEBUG dbg_static = {
    0, 0, (struct _CS *)0,
    { 0, 0 },
    0, 0,
    (ULONG_PTR)"lockscanary: wine_static_string"
};
static CS cs_static = { &dbg_static, -1, 0, 0, 0, 0 };

/* same static pattern with the spare union zeroed: isolates the trigger to
 * the static initialization itself, not the garbage bytes in the union */
static CS_DEBUG dbg_staticzero = {
    0, 0, (struct _CS *)0,
    { 0, 0 },
    0, 0,
    0
};
static CS cs_staticzero = { &dbg_staticzero, -1, 0, 0, 0, 0 };

static void fixup(void)
{
    /* a real winesync block is born fully self-linked; the compiler cannot
     * emit the self-referential list pointers statically, so they are
     * completed here before any verifier hook can observe the section */
    dbg_static.CriticalSection = &cs_static;
    dbg_static.ProcessLocksList.Flink = &dbg_static.ProcessLocksList;
    dbg_static.ProcessLocksList.Blink = &dbg_static.ProcessLocksList;
    dbg_staticzero.CriticalSection = &cs_staticzero;
    dbg_staticzero.ProcessLocksList.Flink = &dbg_staticzero.ProcessLocksList;
    dbg_staticzero.ProcessLocksList.Blink = &dbg_staticzero.ProcessLocksList;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "static";
    fixup();

    if (strcmp(mode, "dynamic") == 0) {
        RtlInitializeCriticalSection(&cs_dynamic);
        RtlEnterCriticalSection(&cs_dynamic);
        RtlLeaveCriticalSection(&cs_dynamic);
        RtlDeleteCriticalSection(&cs_dynamic);
        printf("lockscanary: dynamic correct usage completed\n");
    } else if (strcmp(mode, "staticzero") == 0) {
        RtlEnterCriticalSection(&cs_staticzero);
        RtlLeaveCriticalSection(&cs_staticzero);
        printf("lockscanary: wine-static zeroed spare exited without a stop\n");
    } else {
        RtlEnterCriticalSection(&cs_static);
        RtlLeaveCriticalSection(&cs_static);
        printf("lockscanary: wine-static string spare exited without a stop\n");
    }
    return 0;
}
