/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a new process maps no file of its private assembly dependencies before its imports are bound
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/mmfuncs.h>

#if defined(_M_AMD64) || defined(_M_IX86)
static const char DependencyName[] = "kernel32_actctxdep";

typedef struct _MAP_WATCH
{
    HANDLE Process;
    PUCHAR Address;
    UCHAR Original;
    BOOL Armed;
    BOOL Stepping;
    DWORD StepThread;
    BOOL LoaderBreak;
    ULONG DataViews;
    ULONG DependencyViews;
} MAP_WATCH, *PMAP_WATCH;

static BOOL SetCodeByte(HANDLE Process, PUCHAR Address, UCHAR Value, PUCHAR Old)
{
    DWORD Protect;
    SIZE_T Done;
    BOOL Ok;

    if (!VirtualProtectEx(Process, Address, 1, PAGE_EXECUTE_READWRITE, &Protect))
        return FALSE;
    Ok = TRUE;
    if (Old)
        Ok = ReadProcessMemory(Process, Address, Old, 1, &Done) && Done == 1;
    if (Ok)
        Ok = WriteProcessMemory(Process, Address, &Value, 1, &Done) && Done == 1;
    VirtualProtectEx(Process, Address, 1, Protect, &Protect);
    FlushInstructionCache(Process, Address, 1);
    return Ok;
}

static BOOL ViewHoldsDependency(const UCHAR *View, SIZE_T Size)
{
    SIZE_T Length = sizeof(DependencyName) - 1;
    SIZE_T i;

    for (i = 0; i + Length <= Size; i++)
    {
        if (!memcmp(View + i, DependencyName, Length))
            return TRUE;
    }
    return FALSE;
}

static void InspectSection(PMAP_WATCH Watch, HANDLE ChildSection)
{
    SECTION_BASIC_INFORMATION Info;
    HANDLE Section;
    NTSTATUS Status;
    PVOID View;

    if (!DuplicateHandle(Watch->Process, ChildSection, GetCurrentProcess(), &Section,
                         SECTION_QUERY | SECTION_MAP_READ, FALSE, 0))
    {
        trace("Section handle %p of the child does not duplicate (%lu)\n", ChildSection, GetLastError());
        return;
    }

    Status = NtQuerySection(Section, SectionBasicInformation, &Info, sizeof(Info), NULL);
    if (NT_SUCCESS(Status) && !(Info.Attributes & SEC_IMAGE))
    {
        Watch->DataViews++;
        View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, 0);
        if (View)
        {
            if (ViewHoldsDependency(View, (SIZE_T)Info.Size.QuadPart))
                Watch->DependencyViews++;
            UnmapViewOfFile(View);
        }
    }
    CloseHandle(Section);
}

static void OnBreakpoint(PMAP_WATCH Watch, const DEBUG_EVENT *Event, DWORD *Continue)
{
    PUCHAR At = Event->u.Exception.ExceptionRecord.ExceptionAddress;
    HANDLE Thread;
    CONTEXT Context;
    HANDLE ChildSection = NULL;

    if (!Watch->Armed || At != Watch->Address)
    {
        if (Watch->LoaderBreak)
        {
            *Continue = DBG_EXCEPTION_NOT_HANDLED;
            return;
        }
        Watch->LoaderBreak = TRUE;
        if (Watch->Armed)
            SetCodeByte(Watch->Process, Watch->Address, Watch->Original, NULL);
        Watch->Armed = FALSE;
        return;
    }

    Thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, Event->dwThreadId);
    ok(Thread != NULL, "OpenThread failed: %lu\n", GetLastError());
    if (!Thread)
        return;

    ZeroMemory(&Context, sizeof(Context));
    Context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    ok(GetThreadContext(Thread, &Context), "GetThreadContext failed: %lu\n", GetLastError());
#if defined(_M_AMD64)
    ChildSection = (HANDLE)Context.Rcx;
    Context.Rip = (ULONG_PTR)Watch->Address;
#elif defined(_M_IX86)
    ReadProcessMemory(Watch->Process, (PVOID)(Context.Esp + sizeof(ULONG)), &ChildSection, sizeof(ChildSection), NULL);
    Context.Eip = (ULONG_PTR)Watch->Address;
#endif
    Context.EFlags |= 0x100;
    ok(SetThreadContext(Thread, &Context), "SetThreadContext failed: %lu\n", GetLastError());
    CloseHandle(Thread);

    InspectSection(Watch, ChildSection);

    SetCodeByte(Watch->Process, Watch->Address, Watch->Original, NULL);
    Watch->Stepping = TRUE;
    Watch->StepThread = Event->dwThreadId;
}
#endif

START_TEST(ProcessActCtxDependency)
{
#if !defined(_M_AMD64) && !defined(_M_IX86)
    /* TODO: break on the system service entry on the other architectures */
    skip("No breakpoint support for this architecture\n");
#else
    WCHAR Path[MAX_PATH];
    WCHAR *Slash;
    STARTUPINFOW Startup;
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    MAP_WATCH Watch;
    DWORD Continue, ExitCode = STILL_ACTIVE;
    BOOL Running = TRUE;

    ok(GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) != 0, "GetModuleFileNameW failed: %lu\n", GetLastError());
    Slash = wcsrchr(Path, L'\\');
    ok(Slash != NULL, "No directory in %ls\n", Path);
    if (!Slash)
        return;
    wcscpy(Slash + 1, L"kernel32_actctxchild.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is missing\n", Path);
        return;
    }

    ZeroMemory(&Watch, sizeof(Watch));
    Watch.Address = (PUCHAR)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtMapViewOfSection");
    ok(Watch.Address != NULL, "NtMapViewOfSection is not exported\n");
    if (!Watch.Address)
        return;

    ZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        ok(0, "CreateProcessW failed: %lu\n", GetLastError());
        return;
    }
    Watch.Process = Info.hProcess;

    while (Running && WaitForDebugEvent(&Event, INFINITE))
    {
        Continue = DBG_CONTINUE;
        switch (Event.dwDebugEventCode)
        {
        case CREATE_PROCESS_DEBUG_EVENT:
            if (Event.u.CreateProcessInfo.hFile)
                CloseHandle(Event.u.CreateProcessInfo.hFile);
            Watch.Armed = SetCodeByte(Watch.Process, Watch.Address, 0xCC, &Watch.Original);
            ok(Watch.Armed, "The breakpoint on NtMapViewOfSection is not set: %lu\n", GetLastError());
            break;
        case LOAD_DLL_DEBUG_EVENT:
            if (Event.u.LoadDll.hFile)
                CloseHandle(Event.u.LoadDll.hFile);
            break;
        case EXCEPTION_DEBUG_EVENT:
            if (Event.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_BREAKPOINT)
            {
                OnBreakpoint(&Watch, &Event, &Continue);
            }
            else if (Event.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_SINGLE_STEP &&
                     Watch.Stepping && Event.dwThreadId == Watch.StepThread)
            {
                Watch.Stepping = FALSE;
                if (Watch.Armed)
                    SetCodeByte(Watch.Process, Watch.Address, 0xCC, NULL);
            }
            else
            {
                Continue = DBG_EXCEPTION_NOT_HANDLED;
            }
            break;
        case EXIT_PROCESS_DEBUG_EVENT:
            ExitCode = Event.u.ExitProcess.dwExitCode;
            Running = FALSE;
            break;
        default:
            break;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Continue);
    }

    ok(Watch.LoaderBreak, "The loader breakpoint was not reached\n");
    ok(ExitCode == 0, "The child exited with %lu, expected 0 (dependency in the process activation context)\n", ExitCode);
    ok(Watch.DependencyViews == 0, "%lu views of the dependency's files were mapped before the imports were bound\n",
       Watch.DependencyViews);
    trace("%lu data views were mapped before the imports were bound\n", Watch.DataViews);

    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
#endif
}
