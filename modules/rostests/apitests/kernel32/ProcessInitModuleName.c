/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the console setup of a new process does not call the exported GetModuleFileNameW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if defined(_M_ARM64)
static const ULONG BreakInstruction = 0xD43E0000;
#else
static const UCHAR BreakInstruction = 0xCC;
#endif

static
PVOID
GetCaller(
    _In_ HANDLE Process,
    _In_ DWORD ThreadId)
{
    CONTEXT Context = { 0 };
    PVOID Caller = NULL;
    HANDLE Thread;
    BOOL Success;

    Thread = OpenThread(THREAD_GET_CONTEXT, FALSE, ThreadId);
    ok(Thread != NULL, "OpenThread failed, error %lu\n", GetLastError());
    if (!Thread)
        return NULL;
    Context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    Success = GetThreadContext(Thread, &Context);
    ok(Success, "GetThreadContext failed, error %lu\n", GetLastError());
    CloseHandle(Thread);
    if (!Success)
        return NULL;
#if defined(_M_ARM64)
    Caller = (PVOID)Context.Lr;
#else
#if defined(_M_AMD64)
    Success = ReadProcessMemory(Process, (PVOID)Context.Rsp, &Caller, sizeof(Caller), NULL);
#else
    Success = ReadProcessMemory(Process, (PVOID)Context.Esp, &Caller, sizeof(Caller), NULL);
#endif
    ok(Success, "Reading the return address failed, error %lu\n", GetLastError());
#endif
    return Caller;
}

static
BOOL
SetBreakpoint(
    _In_ HANDLE Process,
    _In_ PVOID Address)
{
    return WriteProcessMemory(Process, Address, &BreakInstruction, sizeof(BreakInstruction), NULL) &&
           FlushInstructionCache(Process, Address, sizeof(BreakInstruction));
}

START_TEST(ProcessInitModuleName)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    MEMORY_BASIC_INFORMATION Memory = { 0 };
    PVOID Functions[2], Caller = NULL;
    BOOL Set[2] = { FALSE, FALSE }, Called = FALSE, Ended = FALSE;
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    DWORD Status;
    char **Arguments;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
        return;
    }

    Functions[0] = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetModuleFileNameW");
    Functions[1] = GetProcAddress(KernelBase, "GetModuleFileNameW");
    ok(Functions[0] && Functions[1], "GetModuleFileNameW is not exported\n");
    if (!Functions[0] || !Functions[1])
        return;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ProcessInitModuleName child", Path);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "CreateProcessW failed, error %lu\n", GetLastError());
        return;
    }

    while (!Ended && WaitForDebugEvent(&Event, INFINITE))
    {
        Status = DBG_CONTINUE;
        switch (Event.dwDebugEventCode)
        {
            case CREATE_PROCESS_DEBUG_EVENT:
                CloseHandle(Event.u.CreateProcessInfo.hFile);
                break;
            case LOAD_DLL_DEBUG_EVENT:
                CloseHandle(Event.u.LoadDll.hFile);
                for (i = 0; i < ARRAYSIZE(Functions); i++)
                {
                    if (!Set[i])
                        Set[i] = SetBreakpoint(Info.hProcess, Functions[i]);
                }
                break;
            case EXCEPTION_DEBUG_EVENT:
                if (Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                {
                    Status = DBG_EXCEPTION_NOT_HANDLED;
                }
                else if (!Called && (Event.u.Exception.ExceptionRecord.ExceptionAddress == Functions[0] ||
                                     Event.u.Exception.ExceptionRecord.ExceptionAddress == Functions[1]))
                {
                    Called = TRUE;
                    Caller = GetCaller(Info.hProcess, Event.dwThreadId);
                    VirtualQueryEx(Info.hProcess, Caller, &Memory, sizeof(Memory));
                    ok(TerminateProcess(Info.hProcess, 0), "TerminateProcess failed, error %lu\n", GetLastError());
                }
                break;
            case EXIT_PROCESS_DEBUG_EVENT:
                Ended = TRUE;
                break;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }

    ok(Set[0] && Set[1], "The breakpoints were not set\n");
    ok(Called, "The child process never called GetModuleFileNameW\n");
    ok(Memory.AllocationBase != NULL, "The caller %p is not known\n", Caller);
    ok(Memory.AllocationBase != KernelBase, "kernelbase calls GetModuleFileNameW while the process starts\n");

    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}
