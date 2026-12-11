/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that DwmFlush waits for the present of a change that publishes no paint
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

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define FADE_BACK  RGB(30, 60, 160)
#define FADE_FRONT RGB(230, 200, 20)
#define FADE_ALPHA 128

static PFN_DWM_FLUSH g_FadeFlush;

static LRESULT CALLBACK
FadeWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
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
FadeFlushThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return (DWORD)g_FadeFlush();
}

static DWORD
FadeFindCompositor(VOID)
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
FadeThreadWaitsForPresent(PVOID Buffer, ULONG Size, DWORD ThreadId)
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
FadeCreateWindow(DWORD ExStyle, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | ExStyle, L"DwmFlushAlpha", L"", WS_POPUP, 300, 300,
                                  100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window != NULL)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    return Window;
}

static BYTE
FadeChannel(BYTE Front, BYTE Back)
{
    return (BYTE)((Front * FADE_ALPHA + Back * (255 - FADE_ALPHA) + 127) / 255);
}

START_TEST(flush_alpha)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    ULONG Size = 4 * 1024 * 1024;
    PVOID Buffer;
    HANDLE Compositor = NULL, Thread = NULL;
    HWND Back = NULL, Front = NULL;
    BOOL Enabled = FALSE, Returned = FALSE;
    DWORD ThreadId = 0, Result = (DWORD)E_FAIL, Pid;
    COLORREF Pixel, Want;
    HDC Screen;

    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    g_FadeFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_FadeFlush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    Pid = FadeFindCompositor();
    Compositor = Pid ? OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Pid) : NULL;
    Buffer = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Compositor != NULL && Buffer != NULL, "The compositor (pid %lu) could not be opened: %lu\n", Pid,
       GetLastError());
    if (Compositor == NULL || Buffer == NULL)
        goto Cleanup;

    Class.lpfnWndProc = FadeWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmFlushAlpha";
    RegisterClassW(&Class);
    Back = FadeCreateWindow(0, FADE_BACK);
    Front = FadeCreateWindow(WS_EX_LAYERED, FADE_FRONT);
    ok(Back != NULL && Front != NULL, "Creating the windows failed\n");
    if (Back == NULL || Front == NULL)
        goto Cleanup;
    SetLayeredWindowAttributes(Front, 0, 255, LWA_ALPHA);
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    ShowWindow(Front, SW_SHOWNOACTIVATE);
    UpdateWindow(Front);
    ok(g_FadeFlush() == S_OK, "The first DwmFlush failed\n");
    Screen = GetDC(NULL);
    Pixel = GetPixel(Screen, 350, 350);
    ReleaseDC(NULL, Screen);
    ok(Pixel == FADE_FRONT, "The opaque layered window shows 0x%06lx instead of 0x%06lx\n", Pixel,
       (COLORREF)FADE_FRONT);

    ok(NT_SUCCESS(NtSuspendProcess(Compositor)), "Suspending the compositor failed\n");
    ok(SetLayeredWindowAttributes(Front, 0, FADE_ALPHA, LWA_ALPHA), "Fading the window failed\n");
    Thread = CreateThread(NULL, 0, FadeFlushThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "Creating the flushing thread failed\n");
    while (Thread != NULL)
    {
        if (WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0)
        {
            Returned = TRUE;
            break;
        }
        if (FadeThreadWaitsForPresent(Buffer, Size, ThreadId))
            break;
        SwitchToThread();
    }
    if (Returned)
        GetExitCodeThread(Thread, &Result);
    ok(!Returned, "DwmFlush returned 0x%08lx while the compositor could not present the new window alpha\n", Result);
    ok(NT_SUCCESS(NtResumeProcess(Compositor)), "Resuming the compositor failed\n");
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        ok(Result == S_OK, "DwmFlush returned 0x%08lx once the compositor ran again\n", Result);
        if (!Returned)
        {
            Want = RGB(FadeChannel(GetRValue(FADE_FRONT), GetRValue(FADE_BACK)),
                       FadeChannel(GetGValue(FADE_FRONT), GetGValue(FADE_BACK)),
                       FadeChannel(GetBValue(FADE_FRONT), GetBValue(FADE_BACK)));
            Screen = GetDC(NULL);
            Pixel = GetPixel(Screen, 350, 350);
            ReleaseDC(NULL, Screen);
            ok(abs((INT)GetRValue(Pixel) - GetRValue(Want)) <= 1 && abs((INT)GetGValue(Pixel) - GetGValue(Want)) <= 1 &&
                   abs((INT)GetBValue(Pixel) - GetBValue(Want)) <= 1,
               "After DwmFlush the window at alpha %u shows 0x%06lx instead of 0x%06lx\n", FADE_ALPHA, Pixel, Want);
        }
    }

Cleanup:
    if (Thread)
        CloseHandle(Thread);
    if (Front)
        DestroyWindow(Front);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmFlushAlpha", GetModuleHandleW(NULL));
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (Compositor)
        CloseHandle(Compositor);
}
