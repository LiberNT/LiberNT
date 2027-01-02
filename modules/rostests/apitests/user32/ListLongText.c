/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests LB_GETTEXT and CB_GETLBTEXT for items of 1024 characters and more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FILL 0xCC
#define LONGEST 2000

static const UINT Lengths[] = { 1023, 1024, 1025, LONGEST };

typedef struct _LIST
{
    PCSTR Name;
    PCWSTR Class;
    DWORD Style;
    UINT Add, GetText, GetLength;
    BOOL Ansi;
    HWND Window;
    WNDPROC Proc;
} LIST;

static LIST Lists[] =
{
    { "list box", L"LISTBOX", LBS_HASSTRINGS, LB_ADDSTRING, LB_GETTEXT, LB_GETTEXTLEN, FALSE },
    { "combo box", L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_GETLBTEXT, CB_GETLBTEXTLEN, FALSE },
    { "ANSI list box", L"LISTBOX", LBS_HASSTRINGS, LB_ADDSTRING, LB_GETTEXT, LB_GETTEXTLEN, TRUE },
    { "ANSI combo box", L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_GETLBTEXT, CB_GETLBTEXTLEN, TRUE },
};

static const PCSTR MethodNames[] = { "SendMessageW", "SendMessageA", "SendMessageTimeoutW", "SendMessageTimeoutA" };

static BYTE Buffer[(LONGEST + 100) * sizeof(WCHAR)];
static LONG LengthsAsked;

static char Letter(UINT Item, UINT Place)
{
    return (char)('a' + (Item + Place) % 26);
}

static LRESULT CALLBACK ListProc(HWND Window, UINT Msg, WPARAM WParam, LPARAM LParam)
{
    UINT i;

    for (i = 0; i < _countof(Lists) && Lists[i].Window != Window; i++);
    if (i == _countof(Lists))
        return 0;
    if (Msg == Lists[i].GetLength)
        InterlockedIncrement(&LengthsAsked);
    return Lists[i].Ansi ? CallWindowProcA(Lists[i].Proc, Window, Msg, WParam, LParam) :
                           CallWindowProcW(Lists[i].Proc, Window, Msg, WParam, LParam);
}

static BOOL CreateLists(void)
{
    static WCHAR Text[LONGEST + 1];
    HWND Parent = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    UINT i, j, k;

    ok(Parent != NULL, "The parent window was not created: %lu\n", GetLastError());
    if (!Parent)
        return FALSE;
    for (i = 0; i < _countof(Lists); i++)
    {
        Lists[i].Window = CreateWindowExW(0, Lists[i].Class, NULL, WS_CHILD | Lists[i].Style, 0, 0, 50, 50, Parent,
                                          NULL, NULL, NULL);
        ok(Lists[i].Window != NULL, "The %s was not created: %lu\n", Lists[i].Name, GetLastError());
        if (!Lists[i].Window)
            return FALSE;
        for (j = 0; j < _countof(Lengths); j++)
        {
            for (k = 0; k < Lengths[j]; k++)
                Text[k] = Letter(j, k);
            Text[k] = UNICODE_NULL;
            ok(SendMessageW(Lists[i].Window, Lists[i].Add, 0, (LPARAM)Text) == j, "Item %u was not added\n", j);
        }
        Lists[i].Proc = Lists[i].Ansi ?
            (WNDPROC)SetWindowLongPtrA(Lists[i].Window, GWLP_WNDPROC, (LONG_PTR)ListProc) :
            (WNDPROC)SetWindowLongPtrW(Lists[i].Window, GWLP_WNDPROC, (LONG_PTR)ListProc);
        ok(IsWindowUnicode(Lists[i].Window) == !Lists[i].Ansi, "The %s has the wrong kind\n", Lists[i].Name);
    }
    return TRUE;
}

static LRESULT GetText(UINT Method, const LIST *List, WPARAM Item)
{
    DWORD_PTR Answer = 0;

    memset(Buffer, FILL, sizeof(Buffer));
    switch (Method)
    {
        case 0:
            return SendMessageW(List->Window, List->GetText, Item, (LPARAM)Buffer);
        case 1:
            return SendMessageA(List->Window, List->GetText, Item, (LPARAM)Buffer);
        case 2:
            ok(SendMessageTimeoutW(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer) != 0,
               "%s: not sent, error %lu\n", List->Name, GetLastError());
            return (LRESULT)Answer;
        default:
            ok(SendMessageTimeoutA(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer) != 0,
               "%s: not sent, error %lu\n", List->Name, GetLastError());
            return (LRESULT)Answer;
    }
}

static void TestLists(PCSTR Where, BOOL Direct)
{
    UINT i, j, Method;

    for (i = 0; i < _countof(Lists); i++)
    {
        for (Method = 0; Method < _countof(MethodNames); Method++)
        {
            SIZE_T Unit = (Method & 1) ? sizeof(CHAR) : sizeof(WCHAR);

            for (j = 0; j < _countof(Lengths); j++)
            {
                SIZE_T Size = sizeof(Buffer);
                UINT Same;
                LRESULT Result;

                LengthsAsked = 0;
                Result = GetText(Method, &Lists[i], j);
                ok(Result == Lengths[j], "%s, %s, %s, %u characters: result %Id\n",
                   Where, MethodNames[Method], Lists[i].Name, Lengths[j], (INT_PTR)Result);
                for (Same = 0; Same < Lengths[j]; Same++)
                {
                    if ((Unit == sizeof(CHAR) ? Buffer[Same] : ((PWSTR)Buffer)[Same]) != Letter(j, Same))
                        break;
                }
                ok(Same == Lengths[j], "%s, %s, %s, %u characters: only %u are right\n",
                   Where, MethodNames[Method], Lists[i].Name, Lengths[j], Same);
                while (Size && Buffer[Size - 1] == FILL)
                    Size--;
                ok(Size == (Lengths[j] + 1) * Unit, "%s, %s, %s, %u characters: %Iu bytes written\n",
                   Where, MethodNames[Method], Lists[i].Name, Lengths[j], (size_t)Size);
                ok(LengthsAsked == (Direct && (Method == 0 ? !Lists[i].Ansi : Method == 1 && Lists[i].Ansi) ? 0 : 1),
                   "%s, %s, %s: the length was asked for %ld times\n",
                   Where, MethodNames[Method], Lists[i].Name, LengthsAsked);
            }
        }
    }
}

static LRESULT CALLBACK HookProc(int Code, WPARAM WParam, LPARAM LParam)
{
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static void TestHook(int Id, PCSTR Where)
{
    HHOOK Hook = SetWindowsHookExW(Id, HookProc, NULL, GetCurrentThreadId());

    ok(Hook != NULL, "%s: no hook, error %lu\n", Where, GetLastError());
    if (!Hook)
        return;
    TestLists(Where, FALSE);
    UnhookWindowsHookEx(Hook);
}

static DWORD WINAPI OtherThread(PVOID Parameter)
{
    TestLists("other thread", FALSE);
    return 0;
}

START_TEST(ListLongText)
{
    HANDLE Thread;
    MSG Msg;

    if (!CreateLists())
        return;
    TestLists("same thread", TRUE);
    TestHook(WH_CALLWNDPROC, "same thread with a hook before the call");
    TestHook(WH_CALLWNDPROCRET, "same thread with a hook after the call");

    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    ok(Thread != NULL, "The thread was not created: %lu\n", GetLastError());
    if (Thread)
    {
        while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Msg);
        }
        CloseHandle(Thread);
    }
    DestroyWindow(GetParent(Lists[0].Window));
}
