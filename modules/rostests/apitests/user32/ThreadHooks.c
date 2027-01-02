/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the calls of the thread hooks: CBT, GETMESSAGE, CALLWNDPROC(RET), KEYBOARD, MOUSE and MSGFILTER
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"ThreadHooksTest"
#define MSG_SENT (WM_USER + 10)
#define MSG_POSTED (WM_USER + 11)
#define MSG_DONE (WM_APP + 1)
#define EXTRA_INFO 0x5a5a4321
#define WNDPROC_EVENT (-100)

typedef struct _HOOK_EVENT
{
    int Source;
    int Code;
    WPARAM WParam;
    LPARAM LParam;
    UINT Message;
    HWND Window;
    WPARAM MsgWParam;
    LPARAM MsgLParam;
    LRESULT Result;
    POINT Point;
    UINT HitTest;
    ULONG_PTR ExtraInfo;
    RECT Rect;
    HWND Other;
    BOOL Flag;
    DWORD ThreadId;
} HOOK_EVENT;

static HOOK_EVENT s_Events[64];
static LONG s_Count;
static HHOOK s_Hook;
static HHOOK s_Hook2;
static int s_BlockCode = -1000;
static BOOL s_Block;
static BOOL s_Modify;
static LRESULT s_FilterResult;
static BOOL s_LogWndProc = TRUE;

static HOOK_EVENT *AddEvent(int Source, int Code, WPARAM WParam, LPARAM LParam)
{
    HOOK_EVENT *Event;

    if (s_Count >= (LONG)_countof(s_Events))
        return NULL;
    Event = &s_Events[s_Count++];
    ZeroMemory(Event, sizeof(*Event));
    Event->Source = Source;
    Event->Code = Code;
    Event->WParam = WParam;
    Event->LParam = LParam;
    Event->ThreadId = GetCurrentThreadId();
    return Event;
}

static const HOOK_EVENT *FindEvent(int Source, int Code, LONG Start)
{
    LONG Index;

    for (Index = Start; Index < s_Count; Index++)
    {
        if (s_Events[Index].Source == Source && (Code == -1 || s_Events[Index].Code == Code))
            return &s_Events[Index];
    }
    return NULL;
}

static LONG CountEvents(int Source, int Code)
{
    LONG Index;
    LONG Count = 0;

    for (Index = 0; Index < s_Count; Index++)
    {
        if (s_Events[Index].Source == Source && (Code == -1 || s_Events[Index].Code == Code))
            Count++;
    }
    return Count;
}

static LONG CountCreations(HWND Window)
{
    LONG Index;
    LONG Count = 0;

    for (Index = 0; Index < s_Count; Index++)
    {
        if (s_Events[Index].Source == WH_CBT && s_Events[Index].Code == HCBT_CREATEWND && s_Events[Index].WParam == (WPARAM)Window)
            Count++;
    }
    return Count;
}

static LONG IndexOf(const HOOK_EVENT *Event)
{
    return Event != NULL ? (LONG)(Event - s_Events) : -1;
}

static const HOOK_EVENT *FindMessage(UINT Message)
{
    LONG Index;

    for (Index = 0; Index < s_Count; Index++)
    {
        if (s_Events[Index].Source == WNDPROC_EVENT && s_Events[Index].Message == Message)
            return &s_Events[Index];
    }
    return NULL;
}

static LRESULT CALLBACK WndProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    HOOK_EVENT *Event;

    switch (Message)
    {
        case WM_NCCREATE:
        case WM_CREATE:
        case WM_DESTROY:
        case WM_ACTIVATE:
        case WM_SETFOCUS:
        case MSG_SENT:
        case MSG_POSTED:
            if (!s_LogWndProc)
                break;
            Event = AddEvent(WNDPROC_EVENT, 0, 0, 0);
            if (Event != NULL)
            {
                Event->Message = Message;
                Event->Window = Window;
                Event->MsgWParam = WParam;
                Event->MsgLParam = LParam;
            }
            if (Message == MSG_SENT)
                return 1234;
            break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void Flush(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static HWND CreateTestWindow(LPCWSTR Name, DWORD Style, int X, int Y, int Width, int Height, HWND Parent)
{
    return CreateWindowExW(0, CLASSNAME, Name, Style, X, Y, Width, Height, Parent, NULL, GetModuleHandleW(NULL), NULL);
}

static LRESULT CALLBACK CbtProc(int Code, WPARAM WParam, LPARAM LParam)
{
    HOOK_EVENT *Event = AddEvent(WH_CBT, Code, WParam, LParam);
    CBT_CREATEWNDW *Create;
    CBTACTIVATESTRUCT *Activate;

    if (Event != NULL)
    {
        switch (Code)
        {
            case HCBT_CREATEWND:
                Create = (CBT_CREATEWNDW *)LParam;
                Event->Rect.left = Create->lpcs->x;
                Event->Rect.top = Create->lpcs->y;
                Event->Rect.right = Create->lpcs->cx;
                Event->Rect.bottom = Create->lpcs->cy;
                Event->Other = Create->hwndInsertAfter;
                Event->Flag = Create->lpcs->lpszName != NULL && lstrcmpW(Create->lpcs->lpszName, L"cbt") == 0;
                if (s_Modify)
                    Create->lpcs->cx = 250;
                break;
            case HCBT_ACTIVATE:
                Activate = (CBTACTIVATESTRUCT *)LParam;
                Event->Flag = Activate->fMouse;
                Event->Other = Activate->hWndActive;
                break;
            case HCBT_SETFOCUS:
                Event->Other = (HWND)LParam;
                break;
        }
    }
    if (Code == s_BlockCode)
        return 1;
    return CallNextHookEx(s_Hook, Code, WParam, LParam);
}

static void Test_CbtCreate(void)
{
    const HOOK_EVENT *Event;
    HWND Window;
    RECT Rect;
    DWORD Error;

    s_Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_CBT) failed with %lu\n", GetLastError());
    if (s_Hook == NULL)
        return;

    s_Count = 0;
    Window = CreateTestWindow(L"cbt", WS_OVERLAPPEDWINDOW, 10, 20, 300, 200, NULL);
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    ok(s_Count > 0 && s_Events[0].Source == WH_CBT && s_Events[0].Code == HCBT_CREATEWND,
       "the first event is %d/%d, expected HCBT_CREATEWND\n", s_Count ? s_Events[0].Source : 0, s_Count ? s_Events[0].Code : 0);
    ok(CountCreations(Window) == 1, "HCBT_CREATEWND came %ld times for the window\n", CountCreations(Window));
    Event = FindEvent(WH_CBT, HCBT_CREATEWND, 0);
    if (Event != NULL)
    {
        ok(Event->WParam == (WPARAM)Window, "HCBT_CREATEWND wParam %p, expected %p\n", (PVOID)Event->WParam, Window);
        ok(Event->Rect.left == 10 && Event->Rect.top == 20 && Event->Rect.right == 300 && Event->Rect.bottom == 200,
           "HCBT_CREATEWND position %ld,%ld size %ld,%ld\n", Event->Rect.left, Event->Rect.top, Event->Rect.right, Event->Rect.bottom);
        ok(Event->Other == HWND_TOP, "hwndInsertAfter %p\n", Event->Other);
        ok(Event->Flag, "lpszName is not the window name\n");
        ok(IndexOf(Event) < IndexOf(FindMessage(WM_NCCREATE)), "HCBT_CREATEWND at %ld, WM_NCCREATE at %ld\n",
           IndexOf(Event), IndexOf(FindMessage(WM_NCCREATE)));
    }
    ok(FindEvent(WH_CBT, HCBT_ACTIVATE, 0) == NULL, "a hidden window was activated\n");
    DestroyWindow(Window);

    s_Modify = TRUE;
    Window = CreateTestWindow(L"cbt", WS_OVERLAPPEDWINDOW, 10, 20, 300, 200, NULL);
    s_Modify = FALSE;
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    GetWindowRect(Window, &Rect);
    ok(Rect.right - Rect.left == 250, "the window is %ld wide after the hook set 250\n", Rect.right - Rect.left);
    DestroyWindow(Window);

    s_Count = 0;
    s_BlockCode = HCBT_CREATEWND;
    SetLastError(0xdeadbeef);
    Window = CreateTestWindow(L"cbt", WS_OVERLAPPEDWINDOW, 10, 20, 300, 200, NULL);
    Error = GetLastError();
    s_BlockCode = -1000;
    ok(Window == NULL, "CreateWindow succeeded although the hook refused it\n");
    ok(Error == 0xdeadbeef, "CreateWindow refused by the hook set error %lu\n", Error);
    ok(FindMessage(WM_NCCREATE) == NULL, "a window refused by the hook got WM_NCCREATE\n");
    Event = FindEvent(WH_CBT, HCBT_CREATEWND, 0);
    ok(Event != NULL && !IsWindow((HWND)Event->WParam), "the refused window still exists\n");
    if (Window != NULL)
        DestroyWindow(Window);

    ok(UnhookWindowsHookEx(s_Hook), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    s_Hook = NULL;
}

static void Test_CbtActivateFocus(void)
{
    const HOOK_EVENT *Event;
    HWND First;
    HWND Second;
    HWND Child;
    HWND Result;

    First = CreateTestWindow(L"first", WS_POPUP | WS_VISIBLE, 0, 0, 200, 200, NULL);
    Second = CreateTestWindow(L"second", WS_POPUP | WS_VISIBLE, 200, 0, 200, 200, NULL);
    Child = CreateTestWindow(L"child", WS_CHILD | WS_VISIBLE, 10, 10, 50, 50, Second);
    ok(First != NULL && Second != NULL && Child != NULL, "CreateWindow failed with %lu\n", GetLastError());
    SetForegroundWindow(First);
    SetActiveWindow(First);
    SetFocus(First);
    Flush();
    ok(GetActiveWindow() == First, "the active window is %p, expected %p\n", GetActiveWindow(), First);

    s_Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_CBT) failed with %lu\n", GetLastError());

    s_Count = 0;
    Result = SetActiveWindow(Second);
    ok(Result == First, "SetActiveWindow returned %p, expected %p\n", Result, First);
    Event = FindEvent(WH_CBT, HCBT_ACTIVATE, 0);
    ok(Event != NULL, "no HCBT_ACTIVATE\n");
    if (Event != NULL)
    {
        ok(Event->WParam == (WPARAM)Second, "HCBT_ACTIVATE wParam %p, expected %p\n", (PVOID)Event->WParam, Second);
        ok(!Event->Flag, "fMouse is set for SetActiveWindow\n");
        ok(Event->Other == Second, "hWndActive %p, expected the window being activated %p\n", Event->Other, Second);
        ok(IndexOf(Event) == 0, "HCBT_ACTIVATE is event %ld\n", IndexOf(Event));
    }
    Event = FindEvent(WH_CBT, HCBT_SETFOCUS, 0);
    ok(Event != NULL, "no HCBT_SETFOCUS\n");
    if (Event != NULL)
    {
        ok(Event->WParam == (WPARAM)Second, "HCBT_SETFOCUS wParam %p, expected %p\n", (PVOID)Event->WParam, Second);
        ok(Event->Other == First, "HCBT_SETFOCUS lParam %p, expected %p\n", Event->Other, First);
    }
    ok(GetFocus() == Second, "the focus is %p, expected %p\n", GetFocus(), Second);

    s_Count = 0;
    s_BlockCode = HCBT_ACTIVATE;
    Result = SetActiveWindow(First);
    s_BlockCode = -1000;
    ok(Result == Second, "SetActiveWindow refused by the hook returned %p, expected the active window %p\n", Result, Second);
    ok(GetForegroundWindow() == Second, "the foreground window is %p after a refused activation\n", GetForegroundWindow());
    ok(GetActiveWindow() == Second, "the active window is %p after a refused activation\n", GetActiveWindow());
    ok(FindMessage(WM_ACTIVATE) == NULL, "a refused activation sent WM_ACTIVATE\n");

    s_Count = 0;
    Result = SetFocus(Child);
    ok(Result == Second, "SetFocus returned %p, expected %p\n", Result, Second);
    Event = FindEvent(WH_CBT, HCBT_SETFOCUS, 0);
    ok(Event != NULL && Event->WParam == (WPARAM)Child && Event->Other == Second, "HCBT_SETFOCUS %p/%p\n",
       Event ? (PVOID)Event->WParam : NULL, Event ? Event->Other : NULL);

    s_Count = 0;
    s_BlockCode = HCBT_SETFOCUS;
    Result = SetFocus(Second);
    s_BlockCode = -1000;
    ok(Result == NULL, "SetFocus refused by the hook returned %p\n", Result);
    ok(GetFocus() == Child, "the focus is %p after a refused SetFocus\n", GetFocus());
    ok(FindMessage(WM_SETFOCUS) == NULL, "a refused SetFocus sent WM_SETFOCUS\n");

    s_Count = 0;
    s_BlockCode = HCBT_MINMAX;
    ShowWindow(First, SW_MINIMIZE);
    s_BlockCode = -1000;
    Event = FindEvent(WH_CBT, HCBT_MINMAX, 0);
    ok(Event != NULL && Event->WParam == (WPARAM)First && Event->LParam == SW_MINIMIZE, "HCBT_MINMAX %p/%Id\n",
       Event ? (PVOID)Event->WParam : NULL, (INT_PTR)(Event ? Event->LParam : 0));
    ok(!IsIconic(First), "a minimize refused by the hook took place\n");

    s_Count = 0;
    s_BlockCode = HCBT_DESTROYWND;
    SetLastError(0xdeadbeef);
    ok(!DestroyWindow(Child), "DestroyWindow refused by the hook succeeded\n");
    ok(GetLastError() == 0xdeadbeef, "DestroyWindow refused by the hook set error %lu\n", GetLastError());
    s_BlockCode = -1000;
    ok(IsWindow(Child), "the window refused destruction is gone\n");
    ok(FindMessage(WM_DESTROY) == NULL, "a refused DestroyWindow sent WM_DESTROY\n");

    s_Count = 0;
    ok(DestroyWindow(Child), "DestroyWindow failed with %lu\n", GetLastError());
    Event = FindEvent(WH_CBT, HCBT_DESTROYWND, 0);
    ok(Event != NULL && Event->WParam == (WPARAM)Child, "HCBT_DESTROYWND %p\n", Event ? (PVOID)Event->WParam : NULL);
    ok(Event != NULL && IndexOf(Event) < IndexOf(FindMessage(WM_DESTROY)), "HCBT_DESTROYWND at %ld, WM_DESTROY at %ld\n",
       IndexOf(Event), IndexOf(FindMessage(WM_DESTROY)));

    UnhookWindowsHookEx(s_Hook);
    s_Hook = NULL;
    DestroyWindow(Second);
    DestroyWindow(First);
    Flush();
}

static LRESULT CALLBACK GetMsgProc(int Code, WPARAM WParam, LPARAM LParam)
{
    MSG *Msg = (MSG *)LParam;
    HOOK_EVENT *Event = AddEvent(WH_GETMESSAGE, Code, WParam, LParam);

    if (Event != NULL)
    {
        Event->Message = Msg->message;
        Event->Window = Msg->hwnd;
        Event->MsgWParam = Msg->wParam;
        Event->MsgLParam = Msg->lParam;
    }
    if (s_Modify && Msg->message == MSG_POSTED)
        Msg->wParam = 77;
    return CallNextHookEx(s_Hook, Code, WParam, LParam);
}

static LRESULT CALLBACK SecondGetMsgProc(int Code, WPARAM WParam, LPARAM LParam)
{
    AddEvent(WH_GETMESSAGE + 100, Code, WParam, LParam);
    return CallNextHookEx(s_Hook2, Code, WParam, LParam);
}

static void Test_GetMessage(HWND Window)
{
    MSG Msg;

    Flush();
    s_Hook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_GETMESSAGE) failed with %lu\n", GetLastError());

    s_Count = 0;
    ok(!PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE), "PeekMessage found a message in an empty queue\n");
    ok(s_Count == 0, "the hook ran %ld times for an empty queue\n", s_Count);

    PostMessageW(Window, MSG_POSTED, 5, 6);
    ok(s_Count == 0, "the hook ran %ld times for PostMessage\n", s_Count);
    ok(PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE), "PeekMessage found nothing\n");
    ok(s_Count == 1, "the hook ran %ld times for PeekMessage(PM_NOREMOVE)\n", s_Count);
    ok(s_Events[0].Code == HC_ACTION && s_Events[0].WParam == PM_NOREMOVE, "code %d wParam %Iu\n", s_Events[0].Code, s_Events[0].WParam);
    ok(s_Events[0].Message == MSG_POSTED && s_Events[0].Window == Window && s_Events[0].MsgWParam == 5 && s_Events[0].MsgLParam == 6,
       "the hook got message %#x %p %Iu %Id\n", s_Events[0].Message, s_Events[0].Window, s_Events[0].MsgWParam,
       (INT_PTR)s_Events[0].MsgLParam);
    ok(PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE), "PeekMessage found nothing\n");
    ok(s_Count == 2 && s_Events[1].WParam == PM_REMOVE, "count %ld, wParam %Iu\n", s_Count, s_Events[1].WParam);

    s_Count = 0;
    s_Modify = TRUE;
    PostMessageW(Window, MSG_POSTED, 5, 6);
    ok(GetMessageW(&Msg, NULL, 0, 0) > 0, "GetMessage failed\n");
    s_Modify = FALSE;
    ok(Msg.message == MSG_POSTED && Msg.wParam == 77, "GetMessage returned %#x with wParam %Iu after the hook changed it\n",
       Msg.message, Msg.wParam);
    ok(s_Count == 1 && s_Events[0].WParam == PM_REMOVE, "count %ld, wParam %Iu for GetMessage\n", s_Count, s_Events[0].WParam);

    s_Hook2 = SetWindowsHookExW(WH_GETMESSAGE, SecondGetMsgProc, NULL, GetCurrentThreadId());
    ok(s_Hook2 != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    s_Count = 0;
    PostMessageW(Window, MSG_POSTED, 5, 6);
    ok(PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE), "PeekMessage found nothing\n");
    ok(s_Count == 2 && s_Events[0].Source == WH_GETMESSAGE + 100 && s_Events[1].Source == WH_GETMESSAGE,
       "the chain ran %ld hooks, first %d\n", s_Count, s_Count ? s_Events[0].Source : 0);
    UnhookWindowsHookEx(s_Hook2);
    s_Hook2 = NULL;

    UnhookWindowsHookEx(s_Hook);
    s_Hook = NULL;
}

static LRESULT CALLBACK CallWndProcHook(int Code, WPARAM WParam, LPARAM LParam)
{
    CWPSTRUCT *Cwp = (CWPSTRUCT *)LParam;
    HOOK_EVENT *Event;

    if (Cwp->message == MSG_SENT || Cwp->message == MSG_POSTED)
    {
        Event = AddEvent(WH_CALLWNDPROC, Code, WParam, LParam);
        if (Event != NULL)
        {
            Event->Message = Cwp->message;
            Event->Window = Cwp->hwnd;
            Event->MsgWParam = Cwp->wParam;
            Event->MsgLParam = Cwp->lParam;
        }
    }
    return CallNextHookEx(s_Hook, Code, WParam, LParam);
}

static LRESULT CALLBACK CallWndRetProcHook(int Code, WPARAM WParam, LPARAM LParam)
{
    CWPRETSTRUCT *Ret = (CWPRETSTRUCT *)LParam;
    HOOK_EVENT *Event;

    if (Ret->message == MSG_SENT || Ret->message == MSG_POSTED)
    {
        Event = AddEvent(WH_CALLWNDPROCRET, Code, WParam, LParam);
        if (Event != NULL)
        {
            Event->Message = Ret->message;
            Event->Window = Ret->hwnd;
            Event->MsgWParam = Ret->wParam;
            Event->MsgLParam = Ret->lParam;
            Event->Result = Ret->lResult;
        }
    }
    return CallNextHookEx(s_Hook2, Code, WParam, LParam);
}

static HWND s_Target;

static DWORD WINAPI SendingThread(LPVOID Parameter)
{
    DWORD MainThread = (DWORD)(ULONG_PTR)Parameter;

    SendMessageW(s_Target, MSG_SENT, 3, 4);
    PostThreadMessageW(MainThread, MSG_DONE, 0, 0);
    return 0;
}

static void Test_CallWndProc(HWND Window)
{
    const HOOK_EVENT *Event;
    HANDLE Thread;
    LRESULT Result;
    MSG Msg;

    Flush();
    s_Hook = SetWindowsHookExW(WH_CALLWNDPROC, CallWndProcHook, NULL, GetCurrentThreadId());
    s_Hook2 = SetWindowsHookExW(WH_CALLWNDPROCRET, CallWndRetProcHook, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL && s_Hook2 != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());

    s_Count = 0;
    Result = SendMessageW(Window, MSG_SENT, 1, 2);
    ok(Result == 1234, "SendMessage returned %Id\n", (INT_PTR)Result);
    ok(s_Count == 3, "%ld events for SendMessage\n", s_Count);
    if (s_Count == 3)
    {
        ok(s_Events[0].Source == WH_CALLWNDPROC && s_Events[1].Source == WNDPROC_EVENT && s_Events[2].Source == WH_CALLWNDPROCRET,
           "order %d %d %d\n", s_Events[0].Source, s_Events[1].Source, s_Events[2].Source);
        ok(s_Events[0].Code == HC_ACTION && s_Events[0].WParam == 0, "WH_CALLWNDPROC code %d wParam %Iu\n", s_Events[0].Code,
           s_Events[0].WParam);
        ok(s_Events[0].Window == Window && s_Events[0].MsgWParam == 1 && s_Events[0].MsgLParam == 2, "CWPSTRUCT %p %Iu %Id\n",
           s_Events[0].Window, s_Events[0].MsgWParam, (INT_PTR)s_Events[0].MsgLParam);
        ok(s_Events[2].Code == HC_ACTION && s_Events[2].WParam == 0, "WH_CALLWNDPROCRET code %d wParam %Iu\n", s_Events[2].Code,
           s_Events[2].WParam);
        ok(s_Events[2].Result == 1234 && s_Events[2].MsgWParam == 1 && s_Events[2].MsgLParam == 2, "CWPRETSTRUCT %Id %Iu %Id\n",
           (INT_PTR)s_Events[2].Result, s_Events[2].MsgWParam, (INT_PTR)s_Events[2].MsgLParam);
    }

    s_Count = 0;
    PostMessageW(Window, MSG_POSTED, 7, 8);
    Flush();
    ok(s_Count == 1 && s_Events[0].Source == WNDPROC_EVENT, "%ld events for a dispatched message, first %d\n", s_Count,
       s_Count ? s_Events[0].Source : 0);

    s_Count = 0;
    s_Target = Window;
    Thread = CreateThread(NULL, 0, SendingThread, (LPVOID)(ULONG_PTR)GetCurrentThreadId(), 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    while (Thread != NULL && GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        if (Msg.message == MSG_DONE && Msg.hwnd == NULL)
            break;
        DispatchMessageW(&Msg);
    }
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    Event = FindEvent(WH_CALLWNDPROC, -1, 0);
    ok(Event != NULL && Event->WParam == 1 && Event->MsgWParam == 3, "WH_CALLWNDPROC for another thread's message: wParam %Iu\n",
       Event ? Event->WParam : 99);
    Event = FindEvent(WH_CALLWNDPROCRET, -1, 0);
    ok(Event != NULL && Event->WParam == 1 && Event->Result == 1234, "WH_CALLWNDPROCRET for another thread's message: wParam %Iu\n",
       Event ? Event->WParam : 99);

    UnhookWindowsHookEx(s_Hook2);
    UnhookWindowsHookEx(s_Hook);
    s_Hook = s_Hook2 = NULL;
}

static LRESULT CALLBACK KeyboardProc(int Code, WPARAM WParam, LPARAM LParam)
{
    AddEvent(WH_KEYBOARD, Code, WParam, LParam);
    if (s_Block)
        return 1;
    return CallNextHookEx(s_Hook, Code, WParam, LParam);
}

static UINT SendKey(WORD Vk, BOOL Up)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.dwFlags = Up ? KEYEVENTF_KEYUP : 0;
    return SendInput(1, &Input, sizeof(Input));
}

static void Test_Keyboard(HWND Window)
{
    MSG Msg;

    SetForegroundWindow(Window);
    SetFocus(Window);
    Flush();
    s_Hook = SetWindowsHookExW(WH_KEYBOARD, KeyboardProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_KEYBOARD) failed with %lu\n", GetLastError());

    s_Count = 0;
    ok(SendKey(VK_F8, FALSE) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_Count == 0, "the keyboard hook ran %ld times during SendInput\n", s_Count);
    ok(PeekMessageW(&Msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE), "no key message\n");
    ok(s_Count == 1 && s_Events[0].Code == HC_NOREMOVE && s_Events[0].WParam == VK_F8 && s_Events[0].LParam == Msg.lParam,
       "PM_NOREMOVE: %ld calls, code %d, wParam %Iu, lParam %#Ix (message %#Ix)\n", s_Count, s_Count ? s_Events[0].Code : 0,
       s_Count ? s_Events[0].WParam : 0, (size_t)(s_Count ? s_Events[0].LParam : 0), (size_t)Msg.lParam);
    ok(PeekMessageW(&Msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE), "no key message\n");
    ok(Msg.message == WM_KEYDOWN && Msg.wParam == VK_F8, "message %#x wParam %Iu\n", Msg.message, Msg.wParam);
    ok(s_Count == 2 && s_Events[1].Code == HC_ACTION && s_Events[1].WParam == VK_F8, "PM_REMOVE: %ld calls, code %d\n",
       s_Count, s_Count > 1 ? s_Events[1].Code : 0);

    s_Count = 0;
    s_Block = TRUE;
    ok(SendKey(VK_F8, TRUE) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(!PeekMessageW(&Msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE), "a key message the hook refused was returned\n");
    s_Block = FALSE;
    ok(s_Count == 1 && s_Events[0].Code == HC_ACTION, "%ld calls for a refused key\n", s_Count);
    ok(!PeekMessageW(&Msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE), "the refused key message is still queued\n");

    UnhookWindowsHookEx(s_Hook);
    s_Hook = NULL;
    Flush();
}

static LRESULT CALLBACK MouseProc(int Code, WPARAM WParam, LPARAM LParam)
{
    MOUSEHOOKSTRUCT *Mouse = (MOUSEHOOKSTRUCT *)LParam;
    HOOK_EVENT *Event = AddEvent(WH_MOUSE, Code, WParam, LParam);

    if (Event != NULL)
    {
        Event->Point = Mouse->pt;
        Event->Window = Mouse->hwnd;
        Event->HitTest = Mouse->wHitTestCode;
        Event->ExtraInfo = Mouse->dwExtraInfo;
    }
    if (s_Block)
        return 1;
    return CallNextHookEx(s_Hook, Code, WParam, LParam);
}

static UINT MoveTo(LONG X, LONG Y)
{
    INPUT Input = { 0 };
    LONG Width = GetSystemMetrics(SM_CXSCREEN);
    LONG Height = GetSystemMetrics(SM_CYSCREEN);

    Input.type = INPUT_MOUSE;
    Input.mi.dx = (X * 65536 + Width - 1) / Width;
    Input.mi.dy = (Y * 65536 + Height - 1) / Height;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dwExtraInfo = EXTRA_INFO;
    return SendInput(1, &Input, sizeof(Input));
}

static void Test_Mouse(HWND Window)
{
    const HOOK_EVENT *Event;
    MSG Msg;

    SetForegroundWindow(Window);
    MoveTo(50, 50);
    Flush();
    s_Hook = SetWindowsHookExW(WH_MOUSE, MouseProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_MOUSE) failed with %lu\n", GetLastError());

    s_Count = 0;
    ok(MoveTo(60, 70) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(s_Count == 0, "the mouse hook ran %ld times during SendInput\n", s_Count);
    ok(PeekMessageW(&Msg, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE), "no mouse move\n");
    Event = FindEvent(WH_MOUSE, -1, 0);
    ok(CountEvents(WH_MOUSE, -1) == 1, "the mouse hook ran %ld times\n", CountEvents(WH_MOUSE, -1));
    if (Event != NULL)
    {
        ok(Event->Code == HC_ACTION && Event->WParam == WM_MOUSEMOVE, "code %d wParam %#Ix\n", Event->Code, Event->WParam);
        ok(Event->Point.x == 60 && Event->Point.y == 70, "pt %ld,%ld\n", Event->Point.x, Event->Point.y);
        ok(Event->Window == Window, "hwnd %p, expected %p\n", Event->Window, Window);
        ok(Event->HitTest == HTCLIENT, "wHitTestCode %u\n", Event->HitTest);
        ok(Event->ExtraInfo == EXTRA_INFO, "dwExtraInfo %#Ix\n", (size_t)Event->ExtraInfo);
    }

    s_Count = 0;
    s_Block = TRUE;
    ok(MoveTo(80, 90) == 1, "SendInput failed with %lu\n", GetLastError());
    ok(!PeekMessageW(&Msg, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE), "a mouse move the hook refused was returned\n");
    s_Block = FALSE;
    ok(CountEvents(WH_MOUSE, -1) == 1, "the mouse hook ran %ld times for a refused move\n", CountEvents(WH_MOUSE, -1));
    ok(!PeekMessageW(&Msg, NULL, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE), "the refused move is still queued\n");

    UnhookWindowsHookEx(s_Hook);
    s_Hook = NULL;
    Flush();
}

static LRESULT CALLBACK MsgFilterProc(int Code, WPARAM WParam, LPARAM LParam)
{
    MSG *Msg = (MSG *)LParam;
    HOOK_EVENT *Event = AddEvent(WH_MSGFILTER, Code, WParam, LParam);

    if (Event != NULL)
    {
        Event->Message = Msg->message;
        Event->MsgWParam = Msg->wParam;
    }
    return s_FilterResult;
}

static void Test_MsgFilter(void)
{
    MSG Msg = { 0 };

    Msg.message = MSG_POSTED;
    Msg.wParam = 9;
    ok(!CallMsgFilterW(&Msg, 1234), "CallMsgFilter without a hook returned TRUE\n");

    s_Hook = SetWindowsHookExW(WH_MSGFILTER, MsgFilterProc, NULL, GetCurrentThreadId());
    ok(s_Hook != NULL, "SetWindowsHookEx(WH_MSGFILTER) failed with %lu\n", GetLastError());
    s_Count = 0;
    s_FilterResult = 0;
    ok(!CallMsgFilterW(&Msg, 1234), "CallMsgFilter returned TRUE for a hook returning 0\n");
    ok(s_Count == 1 && s_Events[0].Code == 1234 && s_Events[0].WParam == 0, "%ld calls, code %d, wParam %Iu\n", s_Count,
       s_Count ? s_Events[0].Code : 0, s_Count ? s_Events[0].WParam : 0);
    ok(s_Count == 1 && s_Events[0].Message == MSG_POSTED && s_Events[0].MsgWParam == 9, "the hook got message %#x/%Iu\n",
       s_Count ? s_Events[0].Message : 0, s_Count ? s_Events[0].MsgWParam : 0);
    s_FilterResult = 1;
    ok(CallMsgFilterW(&Msg, 1234), "CallMsgFilter returned FALSE for a hook returning 1\n");
    UnhookWindowsHookEx(s_Hook);
    s_Hook = NULL;
}

static HANDLE s_Ready;
static HANDLE s_Go;

static DWORD WINAPI HookedThread(LPVOID Parameter)
{
    MSG Msg;

    UNREFERENCED_PARAMETER(Parameter);
    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(s_Ready);
    WaitForSingleObject(s_Go, INFINITE);
    PostThreadMessageW(GetCurrentThreadId(), MSG_POSTED, 1, 2);
    PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE);
    return 0;
}

static void Test_OtherThread(void)
{
    HANDLE Thread;
    DWORD ThreadId;

    s_Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    s_Go = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, HookedThread, NULL, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
        return;
    WaitForSingleObject(s_Ready, INFINITE);
    s_Hook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgProc, NULL, ThreadId);
    ok(s_Hook != NULL, "SetWindowsHookEx for another thread of the process failed with %lu\n", GetLastError());
    s_Count = 0;
    SetEvent(s_Go);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(s_Count == 1, "the hook ran %ld times\n", s_Count);
    ok(s_Count == 1 && s_Events[0].ThreadId == ThreadId, "the hook ran on thread %lu, expected %lu\n",
       s_Count ? s_Events[0].ThreadId : 0, ThreadId);
    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHookEx(s_Hook), "a hook for a thread that ended could still be removed\n");
    ok(GetLastError() == 0xdeadbeef, "UnhookWindowsHookEx of a hook for a thread that ended set error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHookEx(s_Hook), "a hook for a thread that ended could be removed the second time\n");
    ok(GetLastError() == 0xdeadbeef, "the second UnhookWindowsHookEx set error %lu\n", GetLastError());
    s_Hook = NULL;
    CloseHandle(s_Ready);
    CloseHandle(s_Go);
}

static void Test_UnhookWindowsHook(void)
{
    HHOOK Hook;

    Hook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHook(WH_CBT, GetMsgProc), "UnhookWindowsHook removed a hook of another type\n");
    ok(GetLastError() == ERROR_HOOK_NOT_INSTALLED, "UnhookWindowsHook of another type set error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(UnhookWindowsHook(WH_GETMESSAGE, GetMsgProc), "UnhookWindowsHook failed with %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "UnhookWindowsHook set error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHookEx(Hook), "the hook UnhookWindowsHook removed is still there\n");
    ok(GetLastError() == ERROR_INVALID_HOOK_HANDLE, "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!UnhookWindowsHook(WH_GETMESSAGE, GetMsgProc), "UnhookWindowsHook removed a hook twice\n");
    ok(GetLastError() == ERROR_HOOK_NOT_INSTALLED, "the second UnhookWindowsHook set error %lu\n", GetLastError());
}

START_TEST(ThreadHooks)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = WndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASSNAME;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&Class);

    Test_CbtCreate();
    Test_CbtActivateFocus();

    s_LogWndProc = FALSE;
    Window = CreateTestWindow(L"hooks", WS_POPUP | WS_VISIBLE, 0, 0, 400, 300, NULL);
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    SetForegroundWindow(Window);
    SetFocus(Window);
    Flush();
    s_LogWndProc = TRUE;

    Test_GetMessage(Window);
    Test_CallWndProc(Window);
    Test_Keyboard(Window);
    Test_Mouse(Window);
    Test_MsgFilter();
    Test_OtherThread();
    Test_UnhookWindowsHook();

    DestroyWindow(Window);
    UnregisterClassW(CLASSNAME, Class.hInstance);
}
