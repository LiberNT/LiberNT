/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that changing one composed window property alone recomposes the window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>
#include <ndk/umtypes.h>
#include <ndk/extypes.h>
#include <ndk/exfuncs.h>
#include <ndk/ketypes.h>
#include <ndk/psfuncs.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define DAMAGE_BACK RGB(30, 60, 160)
#define DAMAGE_TINT RGB(238, 245, 254)
#define DAMAGE_RED  RGB(220, 40, 40)

typedef struct _DAMAGE_CASE
{
    PCSTR Name;
    PCWSTR Prop;
    ULONG_PTR Before;
    ULONG_PTR After;
    INT ProbeX;
    INT ProbeY;
    BOOL Material;
} DAMAGE_CASE;

static const DAMAGE_CASE DamageCases[] =
{
    { "corner radius", DWM_PROP_CORNER_RADIUS, 0, 30, 302, 302, FALSE },
    { "backdrop type", DWM_PROP_SYSTEM_BACKDROP_TYPE, 0, DWM_BACKDROP_TRANSIENT, 350, 350, FALSE },
    { "backdrop region", DWM_PROP_BACKDROP_REGION, 0, DWM_BACKDROP_REGION_WINDOW, 350, 350, FALSE },
    { "backdrop opacity", DWM_PROP_BACKDROP_OPACITY, 80 + 1, 200 + 1, 350, 350, FALSE },
    { "backdrop colour", DWM_PROP_BACKDROP_COLOR, DAMAGE_TINT + 1, DAMAGE_RED + 1, 350, 350, FALSE },
    { "backdrop colorization", DWM_PROP_BACKDROP_COLORIZATION, DAMAGE_TINT + 1, DAMAGE_RED + 1, 350, 350, TRUE },
};

static PFN_DWM_FLUSH g_DamageFlush;

static LRESULT CALLBACK
DamageWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
DamageFlushThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return (DWORD)g_DamageFlush();
}

static DWORD
DamageFindCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Session = 0, ProcessSession, Found = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE || !ProcessIdToSessionId(GetCurrentProcessId(), &Session))
    {
        if (Snapshot != INVALID_HANDLE_VALUE)
            CloseHandle(Snapshot);
        return 0;
    }
    for (More = Process32FirstW(Snapshot, &Entry); More && Found == 0; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, L"dwm.exe") == 0 && ProcessIdToSessionId(Entry.th32ProcessID, &ProcessSession) &&
            ProcessSession == Session)
            Found = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Found;
}

static BOOL
DamageThreadWaitsForPresent(PVOID Buffer, ULONG Size, DWORD ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Process = Buffer;
    ULONG Index;

    if (!NT_SUCCESS(NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL)))
        return FALSE;
    for (;;)
    {
        if ((DWORD)(ULONG_PTR)Process->UniqueProcessId == GetCurrentProcessId())
        {
            PSYSTEM_THREAD_INFORMATION Threads = (PSYSTEM_THREAD_INFORMATION)(Process + 1);

            for (Index = 0; Index < Process->NumberOfThreads; Index++)
            {
                if ((DWORD)(ULONG_PTR)Threads[Index].ClientId.UniqueThread == ThreadId)
                    return Threads[Index].ThreadState == Waiting && Threads[Index].WaitReason == WrUserRequest;
            }
            return FALSE;
        }
        if (Process->NextEntryOffset == 0)
            return FALSE;
        Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset);
    }
}

static HWND
DamageCreateWindow(COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmPropDamage", L"", WS_POPUP, 300, 300, 100,
                                  100, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window != NULL)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    return Window;
}

static VOID
DamageSetGlass(HWND Window, const DAMAGE_CASE *Case)
{
    SetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    SetPropW(Window, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
    SetPropW(Window, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(DAMAGE_TINT + 1));
    SetPropW(Window, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(DAMAGE_TINT + 1));
    SetPropW(Window, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(128 + 1));
    if (Case->Material)
        RemovePropW(Window, DWM_PROP_BACKDROP_GLASS);
    else
        SetPropW(Window, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(0, 100));
    if (Case->Before)
        SetPropW(Window, Case->Prop, (HANDLE)Case->Before);
    else
        RemovePropW(Window, Case->Prop);
}

static VOID
DamageRunCase(const DAMAGE_CASE *Case, HANDLE Compositor, PVOID Buffer, ULONG Size)
{
    HWND Glass = DamageCreateWindow(DAMAGE_TINT);
    HANDLE Thread = NULL;
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL;
    BOOL Returned = FALSE;
    COLORREF Before, After;
    HDC Screen;

    ok(Glass != NULL, "Creating the %s window failed\n", Case->Name);
    if (Glass == NULL)
        return;
    DamageSetGlass(Glass, Case);
    ShowWindow(Glass, SW_SHOWNOACTIVATE);
    UpdateWindow(Glass);
    ok(g_DamageFlush() == S_OK, "The first DwmFlush for the %s failed\n", Case->Name);
    Screen = GetDC(NULL);
    Before = GetPixel(Screen, Case->ProbeX, Case->ProbeY);
    ReleaseDC(NULL, Screen);

    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    SetPropW(Glass, Case->Prop, (HANDLE)Case->After);
    Thread = CreateThread(NULL, 0, DamageFlushThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0)
        {
            Returned = TRUE;
            break;
        }
        if (DamageThreadWaitsForPresent(Buffer, Size, ThreadId))
            break;
        SwitchToThread();
    }
    if (Returned)
        GetExitCodeThread(Thread, &Result);
    ok(!Returned, "Changing the %s alone left nothing for the compositor to present (DwmFlush returned 0x%08lx)\n",
       Case->Name, Result);
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        if (!Returned)
        {
            Screen = GetDC(NULL);
            After = GetPixel(Screen, Case->ProbeX, Case->ProbeY);
            ReleaseDC(NULL, Screen);
            if (Case->Material)
                ok(Before == DAMAGE_TINT && After == DAMAGE_TINT, "The painted 0x%06lx shows as 0x%06lx, and as 0x%06lx "
                   "after the %s change\n", DAMAGE_TINT, Before, After, Case->Name);
            else
                ok(After != Before, "After the %s change the window still shows 0x%06lx\n", Case->Name, After);
        }
    }
    DestroyWindow(Glass);
    g_DamageFlush();
}

START_TEST(prop_damage)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer;
    HANDLE Compositor = NULL;
    HWND Back = NULL;
    BOOL Enabled = FALSE;
    DWORD Pid;

    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_DamageFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_DamageFlush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Pid = DamageFindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Compositor != NULL && Buffer != NULL, "The compositor (pid %lu) could not be opened: %lu\n", Pid,
       GetLastError());
    if (Compositor == NULL || Buffer == NULL)
        goto Cleanup;

    Class.lpfnWndProc = DamageWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmPropDamage";
    RegisterClassW(&Class);
    Back = DamageCreateWindow(DAMAGE_BACK);
    ok(Back != NULL, "Creating the backdrop window failed\n");
    if (Back == NULL)
        goto Cleanup;
    SetWindowPos(Back, NULL, 250, 250, 200, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    for (UINT i = 0; i < _countof(DamageCases); i++)
        DamageRunCase(&DamageCases[i], Compositor, Buffer, Size);

Cleanup:
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmPropDamage", GetModuleHandleW(NULL));
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
}
