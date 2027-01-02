/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A hook in a module is not called in a process of the other bitness, and mouse and keyboard hooks run on their own thread
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/hook.c"
#include <hostrt.h>

#define TEST_DESKTOP ((PW32K_DESKTOP)(ULONG_PTR)0x10010)

enum { Wide, OtherWide, Narrow, ProcessCount };

static W32K_PROCESS Processes[ProcessCount];
static W32K_THREAD Threads[ProcessCount];

PEPROCESS NTAPI PsGetThreadProcess(PETHREAD Thread) { return (PEPROCESS)Thread; }
PVOID NTAPI PsGetProcessWow64Process(PEPROCESS Process) { return (PVOID)Process == (PVOID)&Threads[Narrow] ? &Processes[Narrow] : NULL; }
BOOLEAN NTAPI W32kIsLowerIntegrity(PW32K_THREAD Subject, PW32K_THREAD Object) { (VOID)Subject; (VOID)Object; return FALSE; }
BOOLEAN W32kRawKeyboardReceiver(PW32K_PROCESS Process) { (VOID)Process; return FALSE; }

int main(void)
{
    static WCHAR Path[] = L"hook.dll";
    W32K_HOOK Hook = { 0 };
    INT Id;
    ULONG Owner, Runner, Module, Index;

    for (Index = 0; Index < ProcessCount; Index++)
    {
        Threads[Index].Process = &Processes[Index];
        Threads[Index].Thread = (PETHREAD)&Threads[Index];
        Threads[Index].Desktop = TEST_DESKTOP;
    }
    Hook.Global = TRUE;
    Hook.Desktop = TEST_DESKTOP;
    for (Id = WH_MIN; Id <= WH_MAX; Id++)
        for (Owner = 0; Owner < ProcessCount; Owner++)
            for (Runner = 0; Runner < ProcessCount; Runner++)
                for (Module = 0; Module < 2; Module++)
                {
                    BOOLEAN Other = Module && (Owner == Narrow) != (Runner == Narrow);
                    BOOLEAN Input = Id == WH_KEYBOARD || Id == WH_MOUSE;
                    BOOLEAN LowLevel = Id == WH_KEYBOARD_LL || Id == WH_MOUSE_LL;

                    Hook.Id = Id;
                    Hook.Thread = &Threads[Owner];
                    Hook.Module.Buffer = Module ? Path : NULL;
                    Hook.Module.Length = Hook.Module.MaximumLength = Module ? sizeof(Path) - sizeof(WCHAR) : 0;
                    HOST_CHECK_MSG(W32kHookApplies(&Hook, &Threads[Runner], TRUE) == (!Other || Input),
                                   "hook %d of process %u in process %u, module %u: called or not", Id, Owner, Runner, Module);
                    HOST_CHECK_MSG(W32kRunsOnHookThread(&Hook, &Threads[Runner]) == (LowLevel || Other),
                                   "hook %d of process %u in process %u, module %u: another thread", Id, Owner, Runner, Module);
                }
    return HOST_CHECK_DONE();
}
