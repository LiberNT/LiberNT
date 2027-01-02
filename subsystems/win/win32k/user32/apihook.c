/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user API hook: the table the hook module takes over, its loading, and the calls through it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
/* undocuser.h spells WM_SYSTIMER differently from ntuser.h */
#undef WM_SYSTIMER
#include "libernt/undocuser.h"

typedef struct _USER_API_HOOK_RETIRED
{
    struct _USER_API_HOOK_RETIRED *Next;
    HMODULE Module;
    USERAPIHOOKPROC Init;
} USER_API_HOOK_RETIRED, *PUSER_API_HOOK_RETIRED;

static CRITICAL_SECTION gcsUserApiHook;
static CRITICAL_SECTION_DEBUG gcsUserApiHookDebug =
{
    0, 0, &gcsUserApiHook,
    { &gcsUserApiHookDebug.ProcessLocksList, &gcsUserApiHookDebug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": gcsUserApiHook") }
};
static CRITICAL_SECTION gcsUserApiHook = { &gcsUserApiHookDebug, -1, 0, 0, 0, 0 };

static USERAPIHOOK guah;
static HMODULE ghmodUserApiHook;
static USERAPIHOOKPROC gpfnUserApiHookInit;
static volatile LONG gfUserApiHook;
static volatile LONG gcCallUserApiHook;
static PUSER_API_HOOK_RETIRED gRetiredUserApiHooks;

static BOOL WINAPI ForceResetUserApiHook(HINSTANCE Module);

static
INT
WINAPI
RealSetScrollInfo(
    HWND Window,
    INT Bar,
    LPCSCROLLINFO Info,
    BOOL Redraw)
{
    return NtUserSetScrollInfo(Window, Bar, Info, Redraw);
}

static
BOOL
WINAPI
RealEnableScrollBar(
    HWND Window,
    UINT Bar,
    UINT Flags)
{
    return NtUserEnableScrollBar(Window, Bar, Flags);
}

static
INT
WINAPI
RealSetWindowRgn(
    HWND Window,
    HRGN Region,
    BOOL Redraw)
{
    return NtUserSetWindowRgn(Window, Region, Redraw);
}

static
BOOL
WINAPI
RealDrawCaption(
    HWND Window,
    HDC Dc,
    LPCRECT Rect,
    UINT Flags)
{
    return NtUserDrawCaption(Window, Dc, Rect, Flags);
}

static
BOOL
WINAPI
RealMDIRedrawFrame(
    HWND Frame,
    DWORD Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    /* TODO: mdi.c redraws its frame without going through the hook */
    return NtUserSetWindowPos(Frame, NULL, 0, 0, 0, 0,
                              SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static
DWORD
WINAPI
RealGetRealWindowOwner(
    HWND Window)
{
    return HandleToUlong(GetWindow(Window, GW_OWNER));
}

/* TODO: the GetSystemMetricsForDpi and SystemParametersInfoForDpi members of the table */
static
VOID
ResetUserApiHook(
    _Out_ PUSERAPIHOOK Hook)
{
    RtlZeroMemory(Hook, sizeof(*Hook));
    Hook->size = sizeof(*Hook);
    Hook->DefWindowProcA = RealDefWindowProcA;
    Hook->DefWindowProcW = RealDefWindowProcW;
    Hook->GetScrollInfo = RealGetScrollInfo;
    Hook->SetScrollInfo = RealSetScrollInfo;
    Hook->EnableScrollBar = RealEnableScrollBar;
    Hook->AdjustWindowRectEx = RealAdjustWindowRectEx;
    Hook->SetWindowRgn = RealSetWindowRgn;
    Hook->GetSystemMetrics = RealGetSystemMetrics;
    Hook->SystemParametersInfoA = RealSystemParametersInfoA;
    Hook->SystemParametersInfoW = RealSystemParametersInfoW;
    Hook->ForceResetUserApiHook = ForceResetUserApiHook;
    Hook->DrawFrameControl = RealDrawFrameControl;
    Hook->DrawCaption = RealDrawCaption;
    Hook->MDIRedrawFrame = RealMDIRedrawFrame;
    Hook->GetRealWindowOwner = RealGetRealWindowOwner;
}

static
PUSER_API_HOOK_RETIRED
TakeRetiredUserApiHooksLocked(VOID)
{
    PUSER_API_HOOK_RETIRED Retired;

    if (gcCallUserApiHook != 0)
        return NULL;
    Retired = gRetiredUserApiHooks;
    gRetiredUserApiHooks = NULL;
    return Retired;
}

static
VOID
FreeRetiredUserApiHooks(
    _In_opt_ PUSER_API_HOOK_RETIRED Retired)
{
    PUSER_API_HOOK_RETIRED Next;

    while (Retired != NULL)
    {
        Next = Retired->Next;
        Retired->Init(uahShutdown, NULL);
        FreeLibrary(Retired->Module);
        HeapFree(GetProcessHeap(), 0, Retired);
        Retired = Next;
    }
}

/* Calls into the hook stop at once; the module goes once no call into it is running */
static
VOID
StopUserApiHookLocked(VOID)
{
    PUSER_API_HOOK_RETIRED Retired;

    if (ghmodUserApiHook == NULL)
        return;

    InterlockedExchange(&gfUserApiHook, FALSE);
    ResetUserApiHook(&guah);
    Retired = HeapAlloc(GetProcessHeap(), 0, sizeof(*Retired));
    if (Retired != NULL)
    {
        Retired->Module = ghmodUserApiHook;
        Retired->Init = gpfnUserApiHookInit;
        Retired->Next = gRetiredUserApiHooks;
        gRetiredUserApiHooks = Retired;
    }
    /* FIXME: without memory for its entry the stopped module stays loaded */
    ghmodUserApiHook = NULL;
    gpfnUserApiHookInit = NULL;
}

static
BOOL
BeginIfHookedUserApiHook(VOID)
{
    if (!gfUserApiHook)
        return FALSE;
    InterlockedIncrement(&gcCallUserApiHook);
    if (gfUserApiHook)
        return TRUE;
    InterlockedDecrement(&gcCallUserApiHook);
    return FALSE;
}

static
VOID
EndUserApiHook(VOID)
{
    PUSER_API_HOOK_RETIRED Retired;
    LONG Calls;

    Calls = InterlockedDecrement(&gcCallUserApiHook);
    assert(Calls >= 0);
    if (Calls != 0 || gRetiredUserApiHooks == NULL)
        return;

    EnterCriticalSection(&gcsUserApiHook);
    Retired = TakeRetiredUserApiHooksLocked();
    LeaveCriticalSection(&gcsUserApiHook);
    FreeRetiredUserApiHooks(Retired);
}

static
BOOL
WINAPI
ForceResetUserApiHook(
    HINSTANCE Module)
{
    PUSER_API_HOOK_RETIRED Retired;
    BOOL Result = FALSE;

    EnterCriticalSection(&gcsUserApiHook);
    if (Module != NULL && Module == ghmodUserApiHook)
    {
        StopUserApiHookLocked();
        Result = TRUE;
    }
    Retired = TakeRetiredUserApiHooksLocked();
    LeaveCriticalSection(&gcsUserApiHook);
    FreeRetiredUserApiHooks(Retired);
    return Result;
}

static
HMODULE
LoadUserApiHookModule(
    _In_ const WCHAR *Module)
{
    if (wcschr(Module, L'\\') == NULL && wcschr(Module, L'/') == NULL)
        return LoadLibraryExW(Module, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return LoadLibraryExW(Module, NULL, 0);
}

/* The kernel brings the process in line with the hook registered in the session: a module to load, or none */
BOOL
UserApiHookLoadModule(
    _In_ const WCHAR *Module,
    _In_ const WCHAR *Function)
{
    PUSER_API_HOOK_RETIRED Retired;
    USERAPIHOOKPROC Init = NULL;
    HMODULE Instance = NULL;
    CHAR Name[MAX_PATH];
    BOOL Result = FALSE;

    if (Module[0] != UNICODE_NULL)
    {
        Instance = LoadUserApiHookModule(Module);
        if (Instance != NULL &&
            WideCharToMultiByte(CP_ACP, 0, Function, -1, Name, sizeof(Name), NULL, NULL) != 0)
        {
            Init = (USERAPIHOOKPROC)GetProcAddress(Instance, Name);
        }
        if (Init == NULL && Instance != NULL)
        {
            FreeLibrary(Instance);
            Instance = NULL;
        }
    }

    EnterCriticalSection(&gcsUserApiHook);
    if (Instance != NULL && Instance == ghmodUserApiHook && Init == gpfnUserApiHookInit)
    {
        FreeLibrary(Instance);
        Result = TRUE;
    }
    else
    {
        StopUserApiHookLocked();
        if (Instance != NULL)
        {
            ResetUserApiHook(&guah);
            if (Init(uahLoadInit, &guah))
            {
                ghmodUserApiHook = Instance;
                gpfnUserApiHookInit = Init;
                InterlockedExchange(&gfUserApiHook, TRUE);
                Result = TRUE;
            }
            else
            {
                ResetUserApiHook(&guah);
                FreeLibrary(Instance);
            }
        }
        else
        {
            Result = Module[0] == UNICODE_NULL;
        }
    }
    Retired = TakeRetiredUserApiHooksLocked();
    LeaveCriticalSection(&gcsUserApiHook);
    FreeRetiredUserApiHooks(Retired);
    return Result;
}

/***********************************************************************
 *              RegisterUserApiHook (USER32.@)
 */
BOOL
WINAPI
RegisterUserApiHook(
    PUSERAPIHOOKINFO Info)
{
    UNICODE_STRING Module, Function, WowModule, WowFunction;

    if (Info == NULL || Info->m_size < sizeof(*Info) || Info->m_dllname1 == NULL || Info->m_funname1 == NULL ||
        (Info->m_dllname2 == NULL) != (Info->m_funname2 == NULL))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlInitUnicodeString(&Module, Info->m_dllname1);
    RtlInitUnicodeString(&Function, Info->m_funname1);
    RtlInitUnicodeString(&WowModule, Info->m_dllname2);
    RtlInitUnicodeString(&WowFunction, Info->m_funname2);
    return NtUserRegisterUserApiHook(&Module, &Function,
                                     Info->m_dllname2 != NULL ? &WowModule : NULL,
                                     Info->m_funname2 != NULL ? &WowFunction : NULL);
}

/***********************************************************************
 *              UnregisterUserApiHook (USER32.@)
 */
BOOL
WINAPI
UnregisterUserApiHook(VOID)
{
    return NtUserUnregisterUserApiHook();
}

static
BOOL
IsUserApiHookMessage(
    _In_ const UAHOWP *Messages,
    _In_ UINT Message)
{
    return Messages->MsgBitArray != NULL && Message / 8 < Messages->Size &&
           (Messages->MsgBitArray[Message / 8] & (1 << (Message % 8))) != 0;
}

BOOL
UserApiHookDefWindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ BOOL Unicode,
    _Out_ LRESULT *Result)
{
    WNDPROC Proc;

    *Result = 0;
    if (!BeginIfHookedUserApiHook())
        return FALSE;
    if (!IsUserApiHookMessage(&guah.DefWndProcArray, Message))
    {
        EndUserApiHook();
        return FALSE;
    }
    Proc = Unicode ? guah.DefWindowProcW : guah.DefWindowProcA;
    *Result = Proc(Window, Message, wParam, lParam);
    EndUserApiHook();
    return TRUE;
}

/* The hook sees a message before the window or dialog procedure, and takes it over when it returns nonzero */
BOOL
UserApiHookBeginProc(
    _Out_ PUSER_API_HOOK_CALL Call,
    _In_ BOOL Dialog,
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _Inout_ LRESULT *Result)
{
    const UAHOWP *Messages;
    WNDPROC_OWP Pre;
    WNDPROC_OWP Post;

    Call->Post = NULL;
    Call->Data = 0;
    if (!BeginIfHookedUserApiHook())
        return FALSE;

    Messages = Dialog ? &guah.DlgProcArray : &guah.WndProcArray;
    Pre = Dialog ? guah.PreDefDlgProc : guah.PreWndProc;
    Post = Dialog ? guah.PostDefDlgProc : guah.PostWndProc;
    if (!IsUserApiHookMessage(Messages, Message))
    {
        EndUserApiHook();
        return FALSE;
    }
    if (Pre != NULL && Pre(Window, Message, wParam, lParam, (ULONG_PTR)Result, (PDWORD)&Call->Data) != 0)
    {
        EndUserApiHook();
        return TRUE;
    }
    if (Post == NULL)
    {
        EndUserApiHook();
        return FALSE;
    }
    Call->Post = Post;
    return FALSE;
}

VOID
UserApiHookEndProc(
    _Inout_ PUSER_API_HOOK_CALL Call,
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _Inout_ LRESULT *Result)
{
    WNDPROC_OWP Post = (WNDPROC_OWP)Call->Post;

    if (Post == NULL)
        return;
    Call->Post = NULL;
    Post(Window, Message, wParam, lParam, (ULONG_PTR)Result, (PDWORD)&Call->Data);
    EndUserApiHook();
}

/***********************************************************************
 *              GetScrollInfo (USER32.@)
 */
BOOL
WINAPI
DECLSPEC_HOTPATCH
GetScrollInfo(
    HWND Window,
    INT Bar,
    LPSCROLLINFO Info)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealGetScrollInfo(Window, Bar, Info);
    Result = guah.GetScrollInfo(Window, Bar, Info);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              SetScrollInfo (USER32.@)
 */
INT
WINAPI
SetScrollInfo(
    HWND Window,
    INT Bar,
    const SCROLLINFO *Info,
    BOOL Redraw)
{
    INT Result;

    if (!BeginIfHookedUserApiHook())
        return RealSetScrollInfo(Window, Bar, Info, Redraw);
    Result = guah.SetScrollInfo(Window, Bar, Info, Redraw);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              EnableScrollBar (USER32.@)
 */
BOOL
WINAPI
EnableScrollBar(
    HWND Window,
    UINT Bar,
    UINT Flags)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealEnableScrollBar(Window, Bar, Flags);
    Result = guah.EnableScrollBar(Window, Bar, Flags);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              AdjustWindowRectEx (USER32.@)
 */
BOOL
WINAPI
DECLSPEC_HOTPATCH
AdjustWindowRectEx(
    LPRECT Rect,
    DWORD Style,
    BOOL Menu,
    DWORD ExStyle)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealAdjustWindowRectEx(Rect, Style, Menu, ExStyle);
    Result = guah.AdjustWindowRectEx(Rect, Style, Menu, ExStyle);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              SetWindowRgn (USER32.@)
 */
INT
WINAPI
SetWindowRgn(
    HWND Window,
    HRGN Region,
    BOOL Redraw)
{
    INT Result;

    if (!BeginIfHookedUserApiHook())
        return RealSetWindowRgn(Window, Region, Redraw);
    Result = guah.SetWindowRgn(Window, Region, Redraw);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              GetSystemMetrics (USER32.@)
 */
INT
WINAPI
GetSystemMetrics(
    INT Index)
{
    INT Result;

    if (!BeginIfHookedUserApiHook())
        return RealGetSystemMetrics(Index);
    Result = guah.GetSystemMetrics(Index);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              SystemParametersInfoA (USER32.@)
 */
BOOL
WINAPI
SystemParametersInfoA(
    UINT Action,
    UINT Parameter,
    PVOID Buffer,
    UINT WinIni)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealSystemParametersInfoA(Action, Parameter, Buffer, WinIni);
    Result = guah.SystemParametersInfoA(Action, Parameter, Buffer, WinIni);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              SystemParametersInfoW (USER32.@)
 */
BOOL
WINAPI
SystemParametersInfoW(
    UINT Action,
    UINT Parameter,
    PVOID Buffer,
    UINT WinIni)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealSystemParametersInfoW(Action, Parameter, Buffer, WinIni);
    Result = guah.SystemParametersInfoW(Action, Parameter, Buffer, WinIni);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              DrawFrameControl (USER32.@)
 */
BOOL
WINAPI
DrawFrameControl(
    HDC Dc,
    LPRECT Rect,
    UINT Type,
    UINT State)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealDrawFrameControl(Dc, Rect, Type, State);
    Result = guah.DrawFrameControl(Dc, Rect, Type, State);
    EndUserApiHook();
    return Result;
}

/***********************************************************************
 *              DrawCaption (USER32.@)
 */
BOOL
WINAPI
DrawCaption(
    HWND Window,
    HDC Dc,
    const RECT *Rect,
    UINT Flags)
{
    BOOL Result;

    if (!BeginIfHookedUserApiHook())
        return RealDrawCaption(Window, Dc, Rect, Flags);
    Result = guah.DrawCaption(Window, Dc, Rect, Flags);
    EndUserApiHook();
    return Result;
}
