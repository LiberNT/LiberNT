/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CallNextHookEx after hook procedures changed the chain they run in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HOOK_COUNT 4
#define LAST_RESULT 7
#define MESSAGE_WPARAM 11
#define MESSAGE_LPARAM 22
#define MESSAGE_RESULT 33

typedef struct
{
    const char *Name;
    /* 'a'-'d' remove that hook, 'I' installs the fourth one, 'R' calls the filter again, '>' calls the next hook */
    const char *Script[HOOK_COUNT];
    const char *FilterOrder;
    LRESULT FilterResult;
    const char *MessageOrder;
} CHAIN_TEST;

static const CHAIN_TEST *Current;
static HHOOK Hooks[HOOK_COUNT];
static char Order[64];
static BOOL Again;
static int HookType;
static HWND Window;
static char Texts[2][16];
static BOOL TextHookUnicode[2];
static int TextHookType;

static LRESULT RunHook(int Index, int Code, WPARAM WParam, LPARAM LParam);

static LRESULT CALLBACK HookA(int Code, WPARAM WParam, LPARAM LParam) { return RunHook(0, Code, WParam, LParam); }
static LRESULT CALLBACK HookB(int Code, WPARAM WParam, LPARAM LParam) { return RunHook(1, Code, WParam, LParam); }
static LRESULT CALLBACK HookC(int Code, WPARAM WParam, LPARAM LParam) { return RunHook(2, Code, WParam, LParam); }
static LRESULT CALLBACK HookD(int Code, WPARAM WParam, LPARAM LParam) { return RunHook(3, Code, WParam, LParam); }

static const HOOKPROC Procs[HOOK_COUNT] = {HookA, HookB, HookC, HookD};

static void
Trigger(LRESULT *Result)
{
    MSG Message = {0};

    if (HookType == WH_MSGFILTER)
        *Result = CallMsgFilterA(&Message, MSGF_USER);
    else
        SendMessageA(Window, WM_USER, MESSAGE_WPARAM, MESSAGE_LPARAM);
}

static LRESULT
RunHook(int Index, int Code, WPARAM WParam, LPARAM LParam)
{
    const char *Step;
    LRESULT Result = LAST_RESULT, Ignored;
    size_t Length = strlen(Order);

    if (HookType == WH_CALLWNDPROC)
    {
        const CWPSTRUCT *Call = (const CWPSTRUCT *)LParam;

        if (Call->message != WM_USER)
            return CallNextHookEx(Hooks[Index], Code, WParam, LParam);
        ok(Call->hwnd == Window && Call->wParam == MESSAGE_WPARAM && Call->lParam == MESSAGE_LPARAM,
           "%s: hook %d got %p %Ix %Ix\n", Current->Name, Index, Call->hwnd, (size_t)Call->wParam, (size_t)Call->lParam);
    }
    if (HookType == WH_CALLWNDPROCRET)
    {
        const CWPRETSTRUCT *Return = (const CWPRETSTRUCT *)LParam;

        if (Return->message != WM_USER)
            return CallNextHookEx(Hooks[Index], Code, WParam, LParam);
        ok(Return->hwnd == Window && Return->wParam == MESSAGE_WPARAM && Return->lParam == MESSAGE_LPARAM &&
           Return->lResult == MESSAGE_RESULT, "%s: hook %d got %p %Ix %Ix, result %Id\n", Current->Name, Index,
           Return->hwnd, (size_t)Return->wParam, (size_t)Return->lParam, (ptrdiff_t)Return->lResult);
    }
    if (Length + 1 < sizeof(Order))
    {
        Order[Length] = (char)('A' + Index);
        Order[Length + 1] = 0;
    }
    for (Step = Current->Script[Index]; *Step; Step++)
    {
        if (*Step == '>')
        {
            Result = CallNextHookEx(Hooks[Index], Code, WParam, LParam);
        }
        else if (*Step == 'I')
        {
            Hooks[3] = SetWindowsHookExA(HookType, HookD, NULL, GetCurrentThreadId());
            ok(Hooks[3] != NULL, "%s: installing failed\n", Current->Name);
        }
        else if (*Step == 'R')
        {
            if (!Again)
            {
                Again = TRUE;
                Trigger(&Ignored);
            }
        }
        else
        {
            ok(UnhookWindowsHookEx(Hooks[*Step - 'a']), "%s: removing %c failed\n", Current->Name, *Step);
            Hooks[*Step - 'a'] = NULL;
        }
    }
    return Result;
}

static void
RunChain(const CHAIN_TEST *Test, int Type)
{
    const char *Expected = Type == WH_MSGFILTER ? Test->FilterOrder : Test->MessageOrder;
    const char *Kind = Type == WH_MSGFILTER ? "filter" : Type == WH_CALLWNDPROC ? "message" : "message return";
    LRESULT Result = -1;
    int Index;

    Current = Test;
    HookType = Type;
    Again = FALSE;
    Order[0] = 0;
    for (Index = 2; Index >= 0; Index--)
    {
        Hooks[Index] = SetWindowsHookExA(Type, Procs[Index], NULL, GetCurrentThreadId());
        ok(Hooks[Index] != NULL, "%s: installing %d failed\n", Test->Name, Index);
    }
    Hooks[3] = NULL;
    Trigger(&Result);
    ok(strcmp(Order, Expected) == 0, "%s, %s: ran %s, expected %s\n", Test->Name, Kind, Order, Expected);
    if (Type == WH_MSGFILTER)
        ok(Result == Test->FilterResult, "%s: result %Id, expected %Id\n", Test->Name, (ptrdiff_t)Result, (ptrdiff_t)Test->FilterResult);
    for (Index = 0; Index < HOOK_COUNT; Index++)
    {
        if (Hooks[Index])
            ok(UnhookWindowsHookEx(Hooks[Index]), "%s: hook %d is gone\n", Test->Name, Index);
        Hooks[Index] = NULL;
    }
    Order[0] = 0;
    Trigger(&Result);
    ok(Order[0] == 0, "%s, %s: %s ran after its removal\n", Test->Name, Kind, Order);
}

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_USER)
        return MESSAGE_RESULT;
    return DefWindowProcA(hWnd, Message, WParam, LParam);
}

static LRESULT
RecordText(int Index, int Code, WPARAM WParam, LPARAM LParam)
{
    HWND hWnd = TextHookType == WH_CALLWNDPROC ? ((const CWPSTRUCT *)LParam)->hwnd : ((const CWPRETSTRUCT *)LParam)->hwnd;
    UINT Message = TextHookType == WH_CALLWNDPROC ? ((const CWPSTRUCT *)LParam)->message
                                                  : ((const CWPRETSTRUCT *)LParam)->message;
    LPARAM Text = TextHookType == WH_CALLWNDPROC ? ((const CWPSTRUCT *)LParam)->lParam
                                                 : ((const CWPRETSTRUCT *)LParam)->lParam;

    if (Message == WM_SETTEXT && hWnd == Window)
        memcpy(Texts[Index], (const void *)Text, TextHookUnicode[Index] ? sizeof(L"hooked") : sizeof("hooked"));
    return CallNextHookEx(Hooks[Index], Code, WParam, LParam);
}

static LRESULT CALLBACK TextHookA(int Code, WPARAM WParam, LPARAM LParam) { return RecordText(0, Code, WParam, LParam); }
static LRESULT CALLBACK TextHookB(int Code, WPARAM WParam, LPARAM LParam) { return RecordText(1, Code, WParam, LParam); }

static void
TestText(int HookType)
{
    static const HOOKPROC Procs[2] = {TextHookA, TextHookB};
    unsigned int Case;
    int Index;

    TextHookType = HookType;
    for (Case = 0; Case < 8; Case++)
    {
        memset(Texts, 0, sizeof(Texts));
        for (Index = 1; Index >= 0; Index--)
        {
            TextHookUnicode[Index] = (Case >> Index) & 1;
            Hooks[Index] = TextHookUnicode[Index] ? SetWindowsHookExW(HookType, Procs[Index], NULL, GetCurrentThreadId())
                                                  : SetWindowsHookExA(HookType, Procs[Index], NULL, GetCurrentThreadId());
        }
        if (Case & 4)
            SendMessageW(Window, WM_SETTEXT, 0, (LPARAM)L"hooked");
        else
            SendMessageA(Window, WM_SETTEXT, 0, (LPARAM)"hooked");
        for (Index = 0; Index < 2; Index++)
        {
            ok(TextHookUnicode[Index] ? memcmp(Texts[Index], L"hooked", sizeof(L"hooked")) == 0
                                      : memcmp(Texts[Index], "hooked", sizeof("hooked")) == 0,
               "Type %d, case %u: hook %d saw %02x %02x %02x %02x\n", HookType, Case, Index, (BYTE)Texts[Index][0],
               (BYTE)Texts[Index][1], (BYTE)Texts[Index][2], (BYTE)Texts[Index][3]);
            UnhookWindowsHookEx(Hooks[Index]);
        }
    }
}

START_TEST(HookChain)
{
    WNDCLASSA Class = {0};
    static const CHAIN_TEST Tests[] =
    {
        {"untouched chain", {">", ">", "", ""}, "ABC", LAST_RESULT, "ABC"},
        {"next hook removed", {"b>", ">", "", ""}, "AC", LAST_RESULT, "AC"},
        {"all later hooks removed", {"bc>", ">", "", ""}, "A", 0, "A"},
        {"own hook removed", {"a>", ">", "", ""}, "ABC", LAST_RESULT, "ABC"},
        {"own and next hook removed", {"ab>", ">", "", ""}, "AC", LAST_RESULT, "AC"},
        {"next and own hook removed", {"ba>", ">", "", ""}, "AC", LAST_RESULT, "AC"},
        {"whole chain removed", {"abc>", ">", "", ""}, "A", 0, "A"},
        {"next hook called twice", {">>", ">", "", ""}, "ABCBC", LAST_RESULT, "ABCBC"},
        {"earlier hook removed", {">", "a>", "", ""}, "ABC", LAST_RESULT, "ABC"},
        {"second hook removes itself", {">", "b>", "", ""}, "ABC", LAST_RESULT, "ABC"},
        {"second hook removes the last", {">", "c>", "", ""}, "AB", 0, "AB"},
        {"hook installed meanwhile", {"I>", ">", "", ""}, "ABC", LAST_RESULT, "ABC"},
        {"chain run again inside", {"R>", ">", "", ""}, "AABCBC", LAST_RESULT, "AABCBC"},
        {"last hook removes the others", {">", ">", "ab", ""}, "ABC", LAST_RESULT, "ABC"},
    };
    unsigned int Index;

    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = "HookChain";
    RegisterClassA(&Class);
    Window = CreateWindowA("HookChain", "HookChain", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    for (Index = 0; Index < sizeof(Tests) / sizeof(Tests[0]); Index++)
    {
        RunChain(&Tests[Index], WH_MSGFILTER);
        RunChain(&Tests[Index], WH_CALLWNDPROC);
        RunChain(&Tests[Index], WH_CALLWNDPROCRET);
    }
    TestText(WH_CALLWNDPROC);
    TestText(WH_CALLWNDPROCRET);
    DestroyWindow(Window);
    UnregisterClassA("HookChain", NULL);
}
