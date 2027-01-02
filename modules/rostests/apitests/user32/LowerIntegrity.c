/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for what a process of low integrity may change of the window of another process
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include <pseh/pseh2.h>

#define CLASS_NAME L"LowerIntegrityClass"
#define CASE_LIMIT 96

typedef struct _LOW_RESULT
{
    BOOL Success;
    DWORD LastError;
} LOW_RESULT;

typedef struct _LOW_SHARED
{
    HWND Window;
    HWND Child;
    HMENU Menu;
    DWORD ThreadId;
    DWORD Count;
    LOW_RESULT Results[CASE_LIMIT];
    BOOL Filtered;
    DWORD Phase;
    DWORD Default[32];
    DWORD Posted[1024];
    DWORD Thread[1024];
    DWORD Arrived[32];
    UINT Sending;
} LOW_SHARED;

#define PHASE_CALLS 0
#define PHASE_POST 1
#define PHASE_SEND 2
#define PHASE_DEFAULT 3

static const UINT Passing[] =
{
    WM_NULL, WM_MOVE, WM_SIZE, WM_GETTEXT, WM_GETTEXTLENGTH, WM_GETHOTKEY, WM_GETICON, 0x02CD, WM_RENDERFORMAT, WM_DRAWCLIPBOARD,
    WM_CHANGECBCHAIN, 0x0313, WM_THEMECHANGED, 0x031B, 0x031F
};

/* The default window procedure answers each of these with an error for a window of higher integrity */
static const ULONG DefaultDenied[32] =
{
    0x81119800, 0x082408c1, 0x00032040, 0x08000000, 0x0000096b, 0x0000c03f, 0x00000000, 0x00000000,
    0x00040072, 0x00000100, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000020, 0x00000800, 0x0000c000, 0x00000000, 0x000300c2, 0x00000000, 0x00000000, 0x00000040,
    0x02800000,
};

static LOW_SHARED *State;

/* What gets through is only counted */
static LRESULT CALLBACK
LowWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (State != NULL && State->Phase != PHASE_CALLS)
    {
        /* A theme changes the frame of the window while it handles WM_THEMECHANGED */
        if (State->Phase == PHASE_SEND && InSendMessage() && Message < 1024 &&
            (State->Filtered || Message == State->Sending))
            State->Arrived[Message / 32] |= 1u << (Message % 32);
        if (Message == WM_PAINT)
            ValidateRect(Window, NULL);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK
HookProc(INT Code, WPARAM WParam, LPARAM LParam)
{
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

#define CASES(Case) \
    Case(SetWindowLongPtrW(Window, GWLP_USERDATA, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongPtrW(Window, GWLP_ID, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongPtrW(Window, GWLP_HINSTANCE, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)DefWindowProcW), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongPtrW(Window, 0, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongPtrW(Window, 500, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongW(Window, GWL_STYLE, WS_POPUP), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowLongW(Window, GWL_EXSTYLE, WS_EX_TOOLWINDOW), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowWord(Window, 0, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowWord(Window, GWLP_USERDATA, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetClassLongPtrW(Window, 0, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetClassLongW(Window, GCL_STYLE, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowTextW(Window, L"Changed"), TRUE, ERROR_ACCESS_DENIED) \
    Case(DefWindowProcW(Window, WM_SETTEXT, 0, (LPARAM)L"Changed"), FALSE, ERROR_ACCESS_DENIED) \
    Case(DefWindowProcW(Window, WM_SETREDRAW, FALSE, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetPropW(Window, L"LowerIntegrity", (HANDLE)77), FALSE, ERROR_ACCESS_DENIED) \
    Case(RemovePropW(Window, L"LowerIntegrityOwn") != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowPos(Window, NULL, 5, 6, 70, 80, SWP_NOZORDER | SWP_NOACTIVATE), FALSE, ERROR_ACCESS_DENIED) \
    Case(ShowWindow(Window, SW_HIDE), FALSE, ERROR_ACCESS_DENIED) \
    Case(EnableWindow(Window, FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowRgn(Window, CreateRectRgn(0, 0, 5, 5), FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetParent(Child, NULL) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetMenu(Window, NULL), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetScrollRange(Window, SB_VERT, 1, 7, FALSE), TRUE, ERROR_ACCESS_DENIED) \
    Case(SetLayeredWindowAttributes(Window, 0, 10, LWA_ALPHA), FALSE, ERROR_ACCESS_DENIED) \
    Case(UpdateLayeredWindow(Window, NULL, NULL, NULL, NULL, NULL, 0, NULL, ULW_OPAQUE), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowContextHelpId(Window, 77), FALSE, ERROR_ACCESS_DENIED) \
    Case(InvalidateRect(Window, NULL, FALSE), TRUE, ERROR_ACCESS_DENIED) \
    Case(DestroyWindow(Window), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowsHookExW(WH_GETMESSAGE, HookProc, GetModuleHandleW(NULL), ThreadId) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowsHookExW(WH_KEYBOARD, HookProc, GetModuleHandleW(NULL), ThreadId) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowsHookExW(WH_GETMESSAGE, HookProc, NULL, ThreadId) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(PostMessageW(Window, WM_APP, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(PostThreadMessageW(ThreadId, WM_APP, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(AttachThreadInput(GetCurrentThreadId(), ThreadId, TRUE), FALSE, ERROR_ACCESS_DENIED) \
    Case(MoveWindow(Window, 5, 6, 70, 80, TRUE), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetWindowPlacement(Window, &Placement), FALSE, ERROR_ACCESS_DENIED) \
    Case(ShowWindowAsync(Window, SW_HIDE), FALSE, ERROR_ACCESS_DENIED) \
    Case(ShowOwnedPopups(Window, FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(CloseWindow(Window), TRUE, ERROR_ACCESS_DENIED) \
    Case(OpenIcon(Window), TRUE, 0xdead) \
    Case(AnimateWindow(Window, 1, AW_HIDE | AW_BLEND), FALSE, ERROR_ACCESS_DENIED) \
    Case(BringWindowToTop(Window), FALSE, ERROR_ACCESS_DENIED) \
    Case(EnableScrollBar(Window, SB_VERT, ESB_DISABLE_BOTH), FALSE, ERROR_ACCESS_DENIED) \
    Case(ShowScrollBar(Window, SB_VERT, FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetScrollPos(Window, SB_VERT, 5, FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(FlashWindow(Window, TRUE), FALSE, ERROR_INVALID_PARAMETER) \
    Case(SetWindowDisplayAffinity(Window, 1), FALSE, ERROR_ACCESS_DENIED) \
    Case(ScrollWindow(Window, 1, 1, NULL, NULL), FALSE, ERROR_ACCESS_DENIED) \
    Case(DrawMenuBar(Window), FALSE, ERROR_ACCESS_DENIED) \
    Case(HiliteMenuItem(Window, GetMenu(Window), 0, MF_BYPOSITION | MF_HILITE), FALSE, ERROR_ACCESS_DENIED) \
    Case(ValidateRect(Window, NULL), FALSE, ERROR_ACCESS_DENIED) \
    Case(InvalidateRgn(Window, NULL, FALSE), FALSE, ERROR_ACCESS_DENIED) \
    Case(RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE), FALSE, ERROR_ACCESS_DENIED) \
    Case(UpdateWindow(Window), FALSE, ERROR_ACCESS_DENIED) \
    Case(SetCapture(Window) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetActiveWindow(Window) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(SetFocus(Window) != NULL, FALSE, ERROR_ACCESS_DENIED) \
    Case(AppendMenuW(Menu, MF_STRING, 1, L"Item"), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(InsertMenuW(Menu, 0, MF_BYPOSITION | MF_STRING, 1, L"Item"), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(ModifyMenuW(Menu, 0, MF_BYPOSITION | MF_STRING, 2, L"Two"), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(SetMenuItemInfoW(Menu, 0, TRUE, &Info), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(SetMenuInfo(Menu, &Whole), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(EnableMenuItem(Menu, 0, MF_BYPOSITION | MF_GRAYED) != -1, FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(CheckMenuItem(Menu, 0, MF_BYPOSITION | MF_CHECKED) != (DWORD)-1, FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(CheckMenuRadioItem(Menu, 0, 0, 0, MF_BYPOSITION), TRUE, ERROR_INVALID_MENU_HANDLE) \
    Case(SetMenuDefaultItem(Menu, 0, TRUE), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(SetMenuContextHelpId(Menu, 5), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(RemoveMenu(Menu, 0, MF_BYPOSITION), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(DeleteMenu(Menu, 0, MF_BYPOSITION), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(DestroyMenu(Menu), FALSE, ERROR_INVALID_MENU_HANDLE) \
    Case(GetMenuItemCount(Menu) == 1, TRUE, 0xdead) \
    Case(GetMenuItemInfoW(Menu, 0, TRUE, &Info), TRUE, 0xdead) \
    Case(SendMessageW(Window, WM_APP, 0, 0) != 0, FALSE, ERROR_ACCESS_DENIED) \
    Case(SendNotifyMessageW(Window, WM_APP, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(SendMessageW(Window, WM_SETTEXT, 0, (LPARAM)L"Changed") != 0, FALSE, ERROR_ACCESS_DENIED) \
    Case(PostMessageW(Window, WM_KEYDOWN, VK_TAB, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(PostMessageW(Window, WM_NULL, 0, 0), TRUE, 0xdead) \
    Case(PostMessageW(Window, WM_PAINT, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(PostMessageW(Window, WM_MOUSEMOVE, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(PostMessageW(Window, WM_CLOSE, 0, 0), FALSE, ERROR_ACCESS_DENIED) \
    Case(GetDC(Window) != NULL, TRUE, 0xdead) \
    Case(IsWindow(Window), TRUE, 0xdead)

#define CASE_ENTRY(Call, Result, Error) { #Call, Result, Error },

static const struct
{
    const char *Name;
    BOOL Result;
    DWORD Error;
} Cases[] = { CASES(CASE_ENTRY) };

C_ASSERT(ARRAYSIZE(Cases) <= CASE_LIMIT);

static void
RunLow(LOW_SHARED *Shared)
{
    HWND Window = Shared->Window;
    HWND Child = Shared->Child;
    HMENU Menu = Shared->Menu;
    DWORD ThreadId = Shared->ThreadId;
    MENUITEMINFOW Info = { sizeof(Info), MIIM_ID };
    MENUINFO Whole = { sizeof(Whole), MIM_MAXHEIGHT };
    WINDOWPLACEMENT Placement = { sizeof(Placement), 0, SW_SHOWNORMAL, { 0, 0 }, { 0, 0 }, { 5, 6, 70, 80 } };
    static ULONG_PTR Data[256];
    DWORD_PTR Reply;
    UINT Message;

#define CASE_RUN(Call, Result, Error) \
    SetLastError(0xdead); \
    Shared->Results[Shared->Count].Success = (Call) != 0; \
    Shared->Results[Shared->Count].LastError = GetLastError(); \
    Shared->Count++;
    CASES(CASE_RUN)
    Shared->Phase = PHASE_POST;
    for (Message = 0; Message < 1024; Message++)
    {
        SetLastError(0xdead);
        PostMessageW(Window, Message, 0, 0);
        Shared->Posted[Message] = GetLastError();
        SetLastError(0xdead);
        PostThreadMessageW(ThreadId, Message, 0, 0);
        Shared->Thread[Message] = GetLastError();
    }
    /* The window handles everything posted before the first message sent is counted */
    SendMessageW(Window, WM_NULL, 0, 0);
    Shared->Phase = PHASE_SEND;
    for (Message = 0; Message < 1024; Message++)
    {
        Shared->Sending = Message;
        SendMessageTimeoutW(Window, Message, 0, (LPARAM)Data, SMTO_NORMAL, 5000, &Reply);
    }
    Shared->Phase = PHASE_DEFAULT;
    for (Message = 0; Message < 1024; Message++)
    {
        SetLastError(0xdead);
        _SEH2_TRY
        {
            DefWindowProcW(Window, Message, 0, (LPARAM)Data);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            SetLastError(0xbad);
        }
        _SEH2_END;
        if (GetLastError() == ERROR_ACCESS_DENIED)
            Shared->Default[Message / 32] |= 1u << (Message % 32);
    }
    Shared->Phase = PHASE_CALLS;
}

static const struct
{
    UINT Message;
    BOOL ForWindow;
    BOOL ForProcess;
} Filters[] =
{
    { WM_KEYDOWN, TRUE, FALSE },
    { WM_CHAR, FALSE, TRUE },
    { WM_KEYUP, FALSE, FALSE },
    { WM_NULL, FALSE, FALSE },
    { WM_DROPFILES, TRUE, FALSE },
    { WM_APP, TRUE, FALSE },
};

static void
RunFiltered(LOW_SHARED *Shared)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Filters); Index++)
    {
        SetLastError(0xdead);
        Shared->Results[Index].Success = SendNotifyMessageW(Shared->Window, Filters[Index].Message, 0, 0);
        Shared->Results[Index].LastError = GetLastError();
        SetLastError(0xdead);
        PostThreadMessageW(Shared->ThreadId, Filters[Index].Message, 0, 0);
        Shared->Thread[Index] = GetLastError();
    }
}

static BOOL
IsPassing(UINT Message)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Passing); Index++)
    {
        if (Passing[Index] == Message)
            return TRUE;
    }
    return FALSE;
}

static void
CheckMessages(LOW_SHARED *Shared)
{
    BOOL Touch, Arrived;
    DWORD Expected;
    UINT Message;

    for (Message = 0; Message < 1024; Message++)
    {
        Touch = Message == 0x0119 || Message == 0x0240;
        Expected = ERROR_ACCESS_DENIED;
        if (IsPassing(Message))
            Expected = (Message == WM_GETTEXT || Message == WM_GETTEXTLENGTH) ? ERROR_MESSAGE_SYNC_ONLY : 0xdead;
        ok(Shared->Thread[Message] == (Touch ? ERROR_INVALID_MESSAGE : Expected), "0x%x to the thread: error %lu\n", Message, Shared->Thread[Message]);
        if (Touch)
            Expected = ERROR_INVALID_PARAMETER;
        else if (Message == 0x011B || (Message > 0x0240 && Message <= 0x0257 && Message != 0x024D))
            Expected = ERROR_INVALID_MESSAGE;
        ok(Shared->Posted[Message] == Expected || (Message == WM_DROPFILES && Shared->Posted[Message] == ERROR_INVALID_HANDLE),
           "0x%x to the window: error %lu\n", Message, Shared->Posted[Message]);
        Arrived = (Shared->Arrived[Message / 32] >> (Message % 32)) & 1;
        if (Message != 0x02CD)
            ok(Arrived == IsPassing(Message), "0x%x sent: %d\n", Message, Arrived);
        /* What a system key does depends on the keys that are down */
        if (Message == WM_SYSKEYDOWN)
            continue;
        ok(((Shared->Default[Message / 32] ^ DefaultDenied[Message / 32]) & (1u << (Message % 32))) == 0,
           "0x%x to the default procedure: %s\n", Message, (DefaultDenied[Message / 32] >> (Message % 32)) & 1 ? "not denied" : "denied");
    }
}

static HANDLE
CreateLowToken(void)
{
    TOKEN_MANDATORY_LABEL Label = { { 0 } };
    HANDLE Token, Low = NULL;
    PSID Sid;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ASSIGN_PRIMARY, &Token),
       "No token, error %lu\n", GetLastError());
    ok(DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Low),
       "No copy of the token, error %lu\n", GetLastError());
    ok(ConvertStringSidToSidW(L"S-1-16-4096", &Sid), "No SID, error %lu\n", GetLastError());
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    Label.Label.Sid = Sid;
    ok(SetTokenInformation(Low, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(Sid)),
       "The level stays, error %lu\n", GetLastError());
    LocalFree(Sid);
    CloseHandle(Token);
    return Low;
}

static void
RunChild(HANDLE Token, HANDLE Map)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 40];
    PROCESS_INFORMATION Process;
    DWORD Exit = 1;
    MSG Message;
    BOOL Done;

    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    wsprintfW(Command, L"\"%s\" LowerIntegrity %lx", Self, HandleToUlong(Map));
    Done = CreateProcessAsUserW(Token, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Done, "No process, error %lu\n", GetLastError());
    if (!Done)
        return;
    while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    GetExitCodeProcess(Process.hProcess, &Exit);
    ok(Exit == 0, "The process ended with %lx\n", Exit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

/* Every step builds on the ones before it */
static const struct
{
    UINT Message;
    DWORD Action;
    BOOL Process;
    BOOL Result;
    DWORD Status;
} Steps[] =
{
    { WM_APP + 1, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYDISALLOWED_FORWND },
    { WM_APP + 1, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_APP + 1, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYALLOWED_FORWND },
    { WM_APP + 1, MSGFLT_ADD, TRUE, TRUE, 77 },
    { WM_APP + 1, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYALLOWED_FORWND },
    { WM_APP + 1, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALLOWED_HIGHER },
    { WM_APP + 1, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALLOWED_HIGHER },
    { WM_APP + 1, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_APP + 1, MSGFLT_REMOVE, TRUE, TRUE, 77 },
    { WM_APP + 1, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_APP + 1, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYDISALLOWED_FORWND },
    { WM_APP + 1, MSGFLT_RESET, FALSE, FALSE, 77 },
    { WM_APP + 1, 3, FALSE, FALSE, 77 },
    { WM_APP + 1, 0, TRUE, FALSE, 77 },
    { WM_APP + 1, 3, TRUE, FALSE, 77 },
    { 0x20000, MSGFLT_ALLOW, FALSE, FALSE, 77 },
    { 0x20000, MSGFLT_ADD, TRUE, FALSE, 77 },
    { 0x1FFFF, MSGFLT_ALLOW, FALSE, FALSE, 77 },
    { WM_KEYUP, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYDISALLOWED_FORWND },
    { WM_KEYUP, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_KEYUP, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYALLOWED_FORWND },
    { WM_KEYUP, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_NULL, MSGFLT_ALLOW, FALSE, FALSE, 77 },
    { WM_NULL, MSGFLT_DISALLOW, FALSE, FALSE, 77 },
    { WM_NULL, MSGFLT_ADD, TRUE, TRUE, 77 },
    { WM_NULL, MSGFLT_REMOVE, TRUE, TRUE, 77 },
    { WM_MOVE, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { WM_MOVE, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_ALREADYALLOWED_FORWND },
    { WM_MOVE, MSGFLT_DISALLOW, FALSE, TRUE, MSGFLTINFO_ALLOWED_HIGHER },
    { WM_MOVE, MSGFLT_RESET, FALSE, FALSE, 77 },
    { WM_MOVE, MSGFLT_REMOVE, TRUE, FALSE, 77 },
    { WM_APP + 2, MSGFLT_REMOVE, TRUE, FALSE, 77 },
    { WM_APP + 2, MSGFLT_ADD, TRUE, TRUE, 77 },
    { WM_APP + 2, MSGFLT_ADD, TRUE, TRUE, 77 },
    { WM_APP + 2, MSGFLT_REMOVE, TRUE, TRUE, 77 },
    { WM_APP + 2, MSGFLT_REMOVE, TRUE, FALSE, 77 },
    { 0xFFFF, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
    { 0xFFFF, MSGFLT_ADD, TRUE, TRUE, 77 },
    { 0xFFFF, MSGFLT_REMOVE, TRUE, TRUE, 77 },
    { 0x10000, MSGFLT_ALLOW, FALSE, FALSE, 77 },
    { 0x10000, MSGFLT_DISALLOW, FALSE, FALSE, 77 },
    { 0x10000, MSGFLT_ADD, TRUE, FALSE, 77 },
    { 0x1FFFF, MSGFLT_ADD, TRUE, FALSE, 77 },
    { WM_NULL, MSGFLT_RESET, FALSE, TRUE, MSGFLTINFO_NONE },
    { 0xFFFF, MSGFLT_ALLOW, FALSE, TRUE, MSGFLTINFO_NONE },
};

static void
TestFilters(LOW_SHARED *Shared, HANDLE Token, HANDLE Map)
{
    CHANGEFILTERSTRUCT Change;
    UINT Index;
    BOOL Done;

    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        Change.cbSize = sizeof(Change);
        Change.ExtStatus = 77;
        SetLastError(0xdead);
        Done = Steps[Index].Process ? ChangeWindowMessageFilter(Steps[Index].Message, Steps[Index].Action)
                                    : ChangeWindowMessageFilterEx(Shared->Window, Steps[Index].Message, Steps[Index].Action, &Change);
        ok(Done == Steps[Index].Result && GetLastError() == (Done ? 0xdead : ERROR_INVALID_PARAMETER), "Step %u: %d, error %lu\n", Index, Done, GetLastError());
        ok(Change.ExtStatus == Steps[Index].Status, "Step %u: status %lu\n", Index, Change.ExtStatus);
    }
    for (Index = 0; Index < ARRAYSIZE(Filters); Index++)
    {
        if (Filters[Index].ForProcess)
            ok(ChangeWindowMessageFilter(Filters[Index].Message, MSGFLT_ADD), "0x%x: error %lu\n", Filters[Index].Message, GetLastError());
        if (!Filters[Index].ForWindow)
            continue;
        Change.cbSize = sizeof(Change);
        Done = ChangeWindowMessageFilterEx(Shared->Window, Filters[Index].Message, MSGFLT_ALLOW, &Change);
        ok(Done && Change.ExtStatus == MSGFLTINFO_NONE, "0x%x: %d, status %lu\n", Filters[Index].Message, Done, Change.ExtStatus);
    }
    Shared->Filtered = TRUE;
    Shared->Phase = PHASE_SEND;
    ZeroMemory(Shared->Arrived, sizeof(Shared->Arrived));
    RunChild(Token, Map);
    Shared->Phase = PHASE_CALLS;
    for (Index = 0; Index < ARRAYSIZE(Filters); Index++)
    {
        Done = Filters[Index].ForWindow || Filters[Index].ForProcess || Filters[Index].Message == WM_NULL;
        ok(Shared->Results[Index].Success == Done && Shared->Results[Index].LastError == (Done ? 0xdead : ERROR_ACCESS_DENIED),
           "0x%x with a filter: %d, error %lu\n", Filters[Index].Message, Shared->Results[Index].Success, Shared->Results[Index].LastError);
        if (Filters[Index].Message < 1024)
            ok(((Shared->Arrived[Filters[Index].Message / 32] >> (Filters[Index].Message % 32)) & 1) == (UINT)Done,
               "0x%x with a filter: arrived %d\n", Filters[Index].Message, !Done);
        Done = Filters[Index].ForProcess || Filters[Index].Message == WM_NULL;
        ok(Shared->Thread[Index] == (Done ? 0xdead : ERROR_ACCESS_DENIED), "0x%x with a filter, to the thread: error %lu\n",
           Filters[Index].Message, Shared->Thread[Index]);
    }
}

START_TEST(LowerIntegrity)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Text[32];
    WNDCLASSW Class = { 0 };
    LOW_SHARED *Shared;
    HANDLE Map, Token;
    char **Arguments;
    DWORD Index;
    RECT Rect;
    HMENU Menu;
    RECT Before;
    LONG Style;
    LONG ExStyle;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Shared = MapViewOfFile((HANDLE)(ULONG_PTR)strtoul(Arguments[2], NULL, 16), FILE_MAP_WRITE, 0, 0, 0);
        ok(Shared != NULL, "No shared state, error %lu\n", GetLastError());
        if (Shared != NULL && Shared->Filtered)
            RunFiltered(Shared);
        else if (Shared != NULL)
            RunLow(Shared);
        return;
    }

    Map = CreateFileMappingW(INVALID_HANDLE_VALUE, &Inherit, PAGE_READWRITE, 0, sizeof(*Shared), NULL);
    Shared = MapViewOfFile(Map, FILE_MAP_WRITE, 0, 0, 0);
    ok(Shared != NULL, "No shared state, error %lu\n", GetLastError());
    State = Shared;
    Class.lpfnWndProc = LowWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASS_NAME;
    Class.cbWndExtra = Class.cbClsExtra = 2 * sizeof(LONG_PTR);
    RegisterClassW(&Class);
    Shared->Window = CreateWindowExW(0, CLASS_NAME, L"Kept", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_VSCROLL, 40, 50, 300, 200,
                                     NULL, Menu = CreateMenu(), Class.hInstance, NULL);
    Shared->Child = CreateWindowExW(0, CLASS_NAME, L"Child", WS_CHILD, 1, 2, 30, 20, Shared->Window, NULL, Class.hInstance, NULL);
    Shared->Menu = CreatePopupMenu();
    AppendMenuW(Shared->Menu, MF_STRING, 9, L"First");
    Shared->ThreadId = GetCurrentThreadId();
    ok(Shared->Window != NULL && Shared->Child != NULL, "No windows, error %lu\n", GetLastError());
    SetWindowLongPtrW(Shared->Window, GWLP_USERDATA, 11);
    SetWindowLongPtrW(Shared->Window, 0, 12);
    SetClassLongPtrW(Shared->Window, 0, 13);
    SetPropW(Shared->Window, L"LowerIntegrityOwn", (HANDLE)14);

    Style = GetWindowLongW(Shared->Window, GWL_STYLE);
    ExStyle = GetWindowLongW(Shared->Window, GWL_EXSTYLE);
    GetWindowRect(Shared->Window, &Before);

    Token = CreateLowToken();
    RunChild(Token, Map);
    ok(Shared->Count == ARRAYSIZE(Cases), "Only %lu calls\n", Shared->Count);
    CheckMessages(Shared);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        ok(Shared->Results[Index].Success == Cases[Index].Result && Shared->Results[Index].LastError == Cases[Index].Error,
           "%s: %d, error %lu\n", Cases[Index].Name, Shared->Results[Index].Success, Shared->Results[Index].LastError);
    }
    ok(GetWindowLongPtrW(Shared->Window, GWLP_USERDATA) == 11, "User data %Id\n",
       (INT_PTR)GetWindowLongPtrW(Shared->Window, GWLP_USERDATA));
    ok(GetWindowLongPtrW(Shared->Window, GWLP_ID) != 77, "The menu changed\n");
    ok(GetWindowLongPtrW(Shared->Window, GWLP_HINSTANCE) == (LONG_PTR)Class.hInstance, "The instance changed\n");
    ok(GetWindowLongPtrW(Shared->Window, GWLP_WNDPROC) == (LONG_PTR)LowWindowProc, "The procedure changed\n");
    ok(GetWindowLongPtrW(Shared->Window, 0) == 12, "Window data %Id\n", (INT_PTR)GetWindowLongPtrW(Shared->Window, 0));
    ok(GetClassLongPtrW(Shared->Window, 0) == 13, "Class data %Id\n", (INT_PTR)GetClassLongPtrW(Shared->Window, 0));
    ok(GetWindowLongW(Shared->Window, GWL_STYLE) == Style, "Style %lx, was %lx\n", GetWindowLongW(Shared->Window, GWL_STYLE), Style);
    ok(GetWindowLongW(Shared->Window, GWL_EXSTYLE) == ExStyle, "Extended style %lx, was %lx\n",
       GetWindowLongW(Shared->Window, GWL_EXSTYLE), ExStyle);
    ok(GetPropW(Shared->Window, L"LowerIntegrityOwn") == (HANDLE)14, "The property is gone\n");
    ok(GetPropW(Shared->Window, L"LowerIntegrity") == NULL, "A property was set\n");
    ok(GetMenu(Shared->Window) == Menu, "The menu changed\n");
    ok(GetMenuState(Shared->Menu, 0, MF_BYPOSITION) == 0 && GetMenuItemID(Shared->Menu, 0) == 9, "The items changed\n");
    ok(GetParent(Shared->Child) == Shared->Window, "The parent changed\n");
    ok(GetWindowContextHelpId(Shared->Window) == 0, "The help changed\n");
    GetWindowTextW(Shared->Window, Text, ARRAYSIZE(Text));
    ok(wcscmp(Text, L"Kept") == 0, "The text is %ls\n", Text);
    GetWindowRect(Shared->Window, &Rect);
    ok(EqualRect(&Rect, &Before), "The window is at %s, was at %s\n", wine_dbgstr_rect(&Rect), wine_dbgstr_rect(&Before));
    TestFilters(Shared, Token, Map);
    DestroyMenu(Shared->Menu);
    DestroyWindow(Shared->Window);
    UnregisterClassW(CLASS_NAME, Class.hInstance);
    CloseHandle(Token);
    UnmapViewOfFile(Shared);
    CloseHandle(Map);
}
