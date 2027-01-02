/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test messages to the user interface window of the text services while the keyboard layout changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <imm.h>
#include <apitest.h>
#include <pseh/pseh2.h>

#define WM_IME_INTERNAL 0x287
#define IME_INTERNAL_HKL_ACTIVATE 0x19

typedef struct _CASE
{
    const char *Name;
    UINT Message;
    WPARAM WParam;
} CASE;

static const CASE *s_Case;
static HWND s_UiWindow;
static WNDPROC s_ImeProc, s_UiProc;
static UINT s_Sent, s_Destroyed;
static LONG s_Exception;
static void *s_Blocks[256];

/* Memory that the window procedure has freed gets a pattern that is no valid address */
static void
ReuseFreedMemory(void)
{
    static const SIZE_T Sizes[] = { 3 * sizeof(void *), 4 * sizeof(void *) };
    UINT i;

    for (i = 0; i < _countof(s_Blocks); i++)
    {
        s_Blocks[i] = LocalAlloc(LMEM_FIXED, Sizes[i % _countof(Sizes)]);
        if (s_Blocks[i])
            FillMemory(s_Blocks[i], Sizes[i % _countof(Sizes)], 0xFE);
    }
}

static LRESULT CALLBACK
UiProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LRESULT Result = CallWindowProcW(s_UiProc, Window, Message, WParam, LParam);

    if (Message == WM_DESTROY)
    {
        s_Destroyed++;
        ReuseFreedMemory();
    }
    return Result;
}

static LRESULT CALLBACK
ImeProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_IME_INTERNAL && WParam == IME_INTERNAL_HKL_ACTIVATE && IsWindow(s_UiWindow) && !s_Sent)
    {
        s_Sent++;
        _SEH2_TRY
        {
            CallWindowProcW(UiProc, s_UiWindow, s_Case->Message, s_Case->WParam, 0);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            s_Exception = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    return CallWindowProcW(s_ImeProc, Window, Message, WParam, LParam);
}

static BOOL CALLBACK
FindUiWindow(HWND Window, LPARAM LParam)
{
    WCHAR Class[32];

    if (!GetClassNameW(Window, Class, _countof(Class)) || lstrcmpW(Class, L"MSCTFIME UI"))
        return TRUE;
    *(HWND *)LParam = Window;
    return FALSE;
}

static void
TestMessage(const CASE *Case, HWND ImeWindow, HKL Layout)
{
    UINT i;

    s_Case = Case;
    s_Sent = s_Destroyed = 0;
    s_Exception = 0;
    s_UiWindow = NULL;
    SendMessageW(ImeWindow, WM_IME_NOTIFY, IMN_PRIVATE, 0);
    EnumThreadWindows(GetCurrentThreadId(), FindUiWindow, (LPARAM)&s_UiWindow);
    ok(s_UiWindow != NULL, "%s: no window of the text services\n", Case->Name);
    if (s_UiWindow)
        s_UiProc = (WNDPROC)SetWindowLongPtrW(s_UiWindow, GWLP_WNDPROC, (LONG_PTR)UiProc);

    ActivateKeyboardLayout(Layout, 0);
    ok(GetKeyboardLayout(0) == Layout, "%s: the layout is %p, expected %p\n", Case->Name, GetKeyboardLayout(0), Layout);
    ok(s_Exception == 0, "%s: exception 0x%08lx\n", Case->Name, s_Exception);
    trace("%s: %u sent, %u windows destroyed\n", Case->Name, s_Sent, s_Destroyed);

    if (s_UiWindow && IsWindow(s_UiWindow))
        SetWindowLongPtrW(s_UiWindow, GWLP_WNDPROC, (LONG_PTR)s_UiProc);
    for (i = 0; i < _countof(s_Blocks); i++)
    {
        LocalFree(s_Blocks[i]);
        s_Blocks[i] = NULL;
    }
}

START_TEST(UiWindowLayoutChange)
{
    static const CASE Cases[] =
    {
        { "timer after a focus change", WM_TIMER, 1 },
        { "timer of a composition", WM_TIMER, 0 },
        { "end of a composition", WM_IME_ENDCOMPOSITION, 0 },
    };
    HKL Original = GetKeyboardLayout(0), Layouts[2];
    HWND Window, ImeWindow;
    MSG Message;
    UINT i;

    Layouts[0] = LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
    Layouts[1] = LoadKeyboardLayoutW(L"00000409", KLF_NOTELLSHELL);
    ok(Layouts[0] && Layouts[1] && Layouts[0] != Layouts[1], "the layouts are %p and %p\n", Layouts[0], Layouts[1]);

    Window = CreateWindowExW(0, L"EDIT", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed with error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    SetFocus(Window);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ActivateKeyboardLayout(Layouts[1], 0);

    ImeWindow = ImmGetDefaultIMEWnd(Window);
    ok(ImeWindow != NULL, "no default IME window\n");
    s_ImeProc = (WNDPROC)SetWindowLongPtrW(ImeWindow, GWLP_WNDPROC, (LONG_PTR)ImeProc);
    for (i = 0; i < 2 * _countof(Cases); i++)
        TestMessage(&Cases[i / 2], ImeWindow, Layouts[i % 2]);
    SetWindowLongPtrW(ImeWindow, GWLP_WNDPROC, (LONG_PTR)s_ImeProc);

    ActivateKeyboardLayout(Original, 0);
    DestroyWindow(Window);
}
