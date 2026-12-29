/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test a thread terminated while win32k is still creating its window
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define STATUS_GUARD_PAGE_VIOLATION 0x80000001L
#define TERMINATE_ROUNDS 5

typedef struct
{
    WCHAR ClassName[64];
    BOOL Created;
} CREATE_CONTEXT;

static struct
{
    DWORD CreatorThreadId;
    ULONG_PTR RsrcBase;
    ULONG_PTR RsrcEnd;
    ULONG OriginalProtect;
} Park;

static DWORD WINAPI
CreateThreadProc(PVOID Param)
{
    CREATE_CONTEXT *Context = Param;
    HWND Window;

    Window = CreateWindowExW(0, Context->ClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 10, 10,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    Context->Created = Window != NULL;
    if (Window)
        DestroyWindow(Window);
    return 0;
}

static DWORD WINAPI
EmptyThreadProc(PVOID Param)
{
    return 0;
}

static LRESULT CALLBACK
ExitInCreateProc(HWND Window, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_CREATE)
        ExitThread(0x2b);
    return DefWindowProcW(Window, Msg, wParam, lParam);
}

static LONG CALLBACK
GuardPageHandler(PEXCEPTION_POINTERS ExceptionInfo)
{
    ULONG_PTR Address;

    if (ExceptionInfo->ExceptionRecord->ExceptionCode != STATUS_GUARD_PAGE_VIOLATION ||
        ExceptionInfo->ExceptionRecord->NumberParameters < 2)
        return EXCEPTION_CONTINUE_SEARCH;

    Address = ExceptionInfo->ExceptionRecord->ExceptionInformation[1];
    if (Address < Park.RsrcBase || Address >= Park.RsrcEnd ||
        GetCurrentThreadId() != Park.CreatorThreadId)
        return EXCEPTION_CONTINUE_EXECUTION;

    /* The creating thread reached the COPYIMAGE callout: end it there, like the observed crash */
    ExitThread(0x2a);
}

static BOOL
GuardRsrc(DWORD Protect)
{
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS NtHeaders;
    PIMAGE_SECTION_HEADER Section;
    ULONG i;

    NtHeaders = (PIMAGE_NT_HEADERS)((ULONG_PTR)Dos + Dos->e_lfanew);
    Section = IMAGE_FIRST_SECTION(NtHeaders);
    for (i = 0; i < NtHeaders->FileHeader.NumberOfSections; i++, Section++)
    {
        if (memcmp(Section->Name, ".rsrc", 5) == 0)
        {
            Park.RsrcBase = (ULONG_PTR)Dos + Section->VirtualAddress;
            Park.RsrcEnd = Park.RsrcBase + Section->Misc.VirtualSize;
            return VirtualProtect((PVOID)Park.RsrcBase, Section->Misc.VirtualSize,
                                  Protect, &Park.OriginalProtect);
        }
    }
    return FALSE;
}

static BOOL
RestoreRsrc(VOID)
{
    ULONG OldProtect;

    return VirtualProtect((PVOID)Park.RsrcBase, Park.RsrcEnd - Park.RsrcBase,
                          Park.OriginalProtect, &OldProtect);
}

static BOOL
TerminateRound(HICON Icon, ULONG Round)
{
    WCHAR ClassName[64];
    WNDCLASSW Class = { 0 };
    CREATE_CONTEXT Context = { 0 };
    HANDLE Thread = NULL;
    DWORD ThreadId, ExitCode = 0;
    BOOL Parked = FALSE, Unregistered = FALSE;

    wsprintfW(ClassName, L"LntCreateTerminate%lu_%lu", GetCurrentProcessId(), Round);
    lstrcpynW(Context.ClassName, ClassName, ARRAYSIZE(Context.ClassName));

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = Icon;
    Class.lpszClassName = ClassName;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    if (!GuardRsrc(PAGE_READONLY | PAGE_GUARD))
    {
        skip("No guardable resource section\n");
        UnregisterClassW(ClassName, GetModuleHandleW(NULL));
        return FALSE;
    }

    Park.CreatorThreadId = 0;
    Thread = CreateThread(NULL, 0, CreateThreadProc, &Context, CREATE_SUSPENDED, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        goto cleanup;

    Park.CreatorThreadId = ThreadId;
    ResumeThread(Thread);

    if (WaitForSingleObject(Thread, 10000) != WAIT_OBJECT_0)
    {
        ok(0, "the creating thread did not finish\n");
        TerminateThread(Thread, 1);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        Thread = NULL;
        goto cleanup;
    }

    ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed: %lu\n", GetLastError());
    CloseHandle(Thread);
    Thread = NULL;

    if (ExitCode == 0x2a)
    {
        Parked = TRUE;
        ok(!Context.Created, "the window creation returned to the terminated thread\n");
        ok(UnregisterClassW(ClassName, GetModuleHandleW(NULL)),
           "the terminated creation left a window in its class: %lu\n", GetLastError());
        Unregistered = TRUE;
    }
    else
    {
        ok(ExitCode == 0 && Context.Created, "the creating thread ended with %lu without a window\n", ExitCode);
    }

cleanup:
    RestoreRsrc();
    Park.CreatorThreadId = 0;
    if (Thread)
    {
        TerminateThread(Thread, 1);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (!Unregistered)
        UnregisterClassW(ClassName, GetModuleHandleW(NULL));
    return Parked;
}

static BOOL
CreateExitRound(ULONG Round)
{
    WCHAR ClassName[64];
    WNDCLASSW Class = { 0 };
    CREATE_CONTEXT Context = { 0 };
    HANDLE Thread;
    DWORD ThreadId, ExitCode = 0;

    wsprintfW(ClassName, L"LntCreateExit%lu_%lu", GetCurrentProcessId(), Round);
    lstrcpynW(Context.ClassName, ClassName, ARRAYSIZE(Context.ClassName));

    Class.lpfnWndProc = ExitInCreateProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());

    Thread = CreateThread(NULL, 0, CreateThreadProc, &Context, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
    {
        UnregisterClassW(ClassName, GetModuleHandleW(NULL));
        return FALSE;
    }

    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "the creating thread did not exit\n");
    ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed: %lu\n", GetLastError());
    CloseHandle(Thread);

    ok(ExitCode == 0x2b, "the creating thread ended with %lu, not in WM_CREATE\n", ExitCode);
    ok(!Context.Created, "the window creation returned to the exited thread\n");
    ok(UnregisterClassW(ClassName, GetModuleHandleW(NULL)),
       "the exited creation left a window in its class: %lu\n", GetLastError());
    return ExitCode == 0x2b;
}

START_TEST(WindowCreateTerminate)
{
    PVOID Handler;
    HICON Icon;
    HANDLE Thread;
    ULONG Baseline, Round, CopyImageExits = 0, CreateExits = 0;
    HWND Window;

    /* Warm the per-thread setup objects (input context and friends) before the baseline */
    Thread = CreateThread(NULL, 0, EmptyThreadProc, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }

    /* Load the shared icon once before the baseline: its cursor cache entry stays for the process */
    Icon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 0, 0, LR_SHARED);
    ok(Icon != NULL, "LoadImageW failed: %lu\n", GetLastError());
    if (!Icon)
        return;

    Handler = AddVectoredExceptionHandler(1, GuardPageHandler);
    ok(Handler != NULL, "AddVectoredExceptionHandler failed: %lu\n", GetLastError());
    if (!Handler)
    {
        DestroyIcon(Icon);
        return;
    }

    Baseline = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

    for (Round = 0; Round < TERMINATE_ROUNDS; Round++)
    {
        if (TerminateRound(Icon, Round))
            CopyImageExits++;
    }

    for (Round = 0; Round < TERMINATE_ROUNDS; Round++)
    {
        if (CreateExitRound(Round))
            CreateExits++;
    }

    if (CopyImageExits == 0)
        skip("No round reached the COPYIMAGE callout\n");

    if (CopyImageExits || CreateExits)
    {
        ok(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) == Baseline,
           "user objects leaked: %lu to %lu\n", Baseline, GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));

        Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
        ok(Window != NULL, "a window cannot be created after the terminated creations: %lu\n", GetLastError());
        if (Window)
            DestroyWindow(Window);
    }

    RemoveVectoredExceptionHandler(Handler);
    DestroyIcon(Icon);
}
