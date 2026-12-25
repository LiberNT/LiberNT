/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that LB_GETTEXT and CB_GETLBTEXT give the whole text of a long item
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define FILL 0xCC
#define GUARD 64

static const UINT Lengths[] = { 1022, 1023, 1024, 1025, 5000, 20000 };

typedef struct _LIST
{
    PCSTR Name;
    PCWSTR Class;
    DWORD Style;
    UINT Add, GetText;
    BOOL AnsiProc;
    HWND Window;
    WNDPROC Proc;
} LIST;

static LIST Lists[] =
{
    { "list box", L"LISTBOX", LBS_HASSTRINGS, LB_ADDSTRING, LB_GETTEXT, FALSE },
    { "combo box", L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_GETLBTEXT, FALSE },
    { "ANSI list box", L"LISTBOX", LBS_HASSTRINGS, LB_ADDSTRING, LB_GETTEXT, TRUE },
    { "ANSI combo box", L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_GETLBTEXT, TRUE },
};

static const PCSTR MethodNames[] = { "SendMessageW", "SendMessageA", "SendMessageTimeoutW", "SendMessageTimeoutA" };

static HWND TopLists[2], BusyList;
static WNDPROC TopListProc;
static UINT TopTexts[2];

static WCHAR Letter(UINT Index)
{
    return L'a' + Index % 23;
}

static LRESULT CALLBACK AnsiProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    UINT i;

    for (i = 0; i < _countof(Lists) && Lists[i].Window != Window; i++);
    return CallWindowProcA(Lists[i].Proc, Window, Message, WParam, LParam);
}

static BOOL CreateLists(void)
{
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
            PWSTR Text = malloc((Lengths[j] + 1) * sizeof(WCHAR));
            LRESULT Index;

            for (k = 0; k < Lengths[j]; k++)
                Text[k] = Letter(k);
            Text[k] = UNICODE_NULL;
            Index = SendMessageW(Lists[i].Window, Lists[i].Add, 0, (LPARAM)Text);
            ok(Index == j, "Item %u of the %s got index %Id\n", j, Lists[i].Name, (INT_PTR)Index);
            free(Text);
        }
        if (Lists[i].AnsiProc)
            Lists[i].Proc = (WNDPROC)SetWindowLongPtrA(Lists[i].Window, GWLP_WNDPROC, (LONG_PTR)AnsiProc);
    }
    return TRUE;
}

static void TestItem(PCSTR Where, UINT Method, const LIST *List, UINT Item)
{
    BOOL Ansi = Method & 1, Sent = TRUE;
    UINT Length = Lengths[Item], i;
    SIZE_T Unit = Ansi ? sizeof(CHAR) : sizeof(WCHAR), Size = (Length + 1) * Unit;
    DWORD_PTR Answer = 0;
    PBYTE Buffer = malloc(Size + GUARD);

    memset(Buffer, FILL, Size + GUARD);
    switch (Method)
    {
        case 0:
            Answer = SendMessageW(List->Window, List->GetText, Item, (LPARAM)Buffer);
            break;
        case 1:
            Answer = SendMessageA(List->Window, List->GetText, Item, (LPARAM)Buffer);
            break;
        case 2:
            Sent = !!SendMessageTimeoutW(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer);
            break;
        default:
            Sent = !!SendMessageTimeoutA(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer);
            break;
    }
    ok(Sent, "%s, %s, %s, %u characters: not sent, error %lu\n",
       Where, MethodNames[Method], List->Name, Length, GetLastError());
    ok(Answer == Length, "%s, %s, %s, %u characters: result %Id\n",
       Where, MethodNames[Method], List->Name, Length, (INT_PTR)Answer);
    for (i = 0; i < Length && (Ansi ? (WCHAR)Buffer[i] : ((PWSTR)Buffer)[i]) == Letter(i); i++);
    ok(i == Length, "%s, %s, %s, %u characters: wrong text from character %u\n",
       Where, MethodNames[Method], List->Name, Length, i);
    ok(Ansi ? !Buffer[Length] : !((PWSTR)Buffer)[Length], "%s, %s, %s, %u characters: no null at the end\n",
       Where, MethodNames[Method], List->Name, Length);
    for (i = 0; i < GUARD && Buffer[Size + i] == FILL; i++);
    ok(i == GUARD, "%s, %s, %s, %u characters: byte %u behind the text was changed\n",
       Where, MethodNames[Method], List->Name, Length, i);
    free(Buffer);
}

static void TestLists(PCSTR Where)
{
    UINT i, Method, Item;

    for (i = 0; i < _countof(Lists); i++)
    {
        for (Method = 0; Method < _countof(MethodNames); Method++)
        {
            for (Item = 0; Item < _countof(Lengths); Item++)
            {
                /* Windows 11 fails to give the longest texts of an ANSI combo box as Unicode */
                if (Lists[i].AnsiProc && Lists[i].GetText == CB_GETLBTEXT && !(Method & 1) && Lengths[Item] > 1025)
                    continue;
                TestItem(Where, Method, &Lists[i], Item);
            }
        }
    }
}

static LRESULT CALLBACK TopProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == LB_GETTEXT)
        TopTexts[Window == TopLists[1]]++;
    return CallWindowProcW(TopListProc, Window, Message, WParam, LParam);
}

static void TestBroadcast(UINT Length)
{
    static BYTE Buffer[8192];
    PWSTR Text = malloc((Length + 1) * sizeof(WCHAR));
    DWORD Recipients = BSM_APPLICATIONS;
    DWORD_PTR Answer;
    LRESULT Sent;
    UINT i, j;

    for (i = 0; i < Length; i++)
        Text[i] = Letter(i);
    Text[i] = UNICODE_NULL;
    for (i = 0; i < _countof(TopLists); i++)
    {
        TopLists[i] = CreateWindowExW(0, L"LISTBOX", NULL, WS_POPUP | LBS_HASSTRINGS, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
        ok(TopLists[i] != NULL, "Top-level list %u was not created: %lu\n", i, GetLastError());
        SendMessageW(TopLists[i], LB_ADDSTRING, 0, (LPARAM)Text);
        TopListProc = (WNDPROC)SetWindowLongPtrW(TopLists[i], GWLP_WNDPROC, (LONG_PTR)TopProc);
    }
    for (i = 0; i < 3; i++)
    {
        TopTexts[0] = TopTexts[1] = 0;
        memset(Buffer, FILL, sizeof(Buffer));
        if (i == 2)
            Sent = BroadcastSystemMessageW(BSF_FORCEIFHUNG, &Recipients, LB_GETTEXT, 0, (LPARAM)Buffer);
        else if (i == 1)
            Sent = SendMessageTimeoutA(HWND_BROADCAST, LB_GETTEXT, 0, (LPARAM)Buffer, SMTO_ABORTIFHUNG, 1000, &Answer);
        else
            Sent = SendMessageTimeoutW(HWND_BROADCAST, LB_GETTEXT, 0, (LPARAM)Buffer, SMTO_ABORTIFHUNG, 1000, &Answer);
        ok(Sent != 0, "Broadcast %u, %u characters: not sent, error %lu\n", i, Length, GetLastError());
        ok(TopTexts[0] && TopTexts[1], "Broadcast %u, %u characters: the lists were asked %u and %u times\n",
           i, Length, TopTexts[0], TopTexts[1]);
        for (j = 1024 * sizeof(WCHAR); j < sizeof(Buffer) && Buffer[j] == FILL; j++);
        ok(j == sizeof(Buffer), "Broadcast %u, %u characters: byte %u was changed\n", i, Length, j);
    }
    for (i = 0; i < _countof(TopLists); i++)
        DestroyWindow(TopLists[i]);
    free(Text);
}

static DWORD WINAPI BusyThread(PVOID Parameter)
{
    HANDLE *Events = Parameter;

    BusyList = CreateWindowExW(0, L"LISTBOX", NULL, WS_POPUP | LBS_HASSTRINGS, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    SendMessageW(BusyList, LB_ADDSTRING, 0, (LPARAM)L"text");
    SetEvent(Events[0]);
    WaitForSingleObject(Events[1], INFINITE);
    DestroyWindow(BusyList);
    return 0;
}

static void TestBusyList(void)
{
    HANDLE Events[2] = { CreateEventW(NULL, FALSE, FALSE, NULL), CreateEventW(NULL, FALSE, FALSE, NULL) };
    HANDLE Thread = CreateThread(NULL, 0, BusyThread, Events, 0, NULL);
    CHAR Buffer[16];
    DWORD_PTR Answer = 1;
    LRESULT Sent;

    ok(Thread != NULL, "The busy thread was not created: %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Events[0], INFINITE);
    Sent = SendMessageTimeoutA(BusyList, LB_GETTEXT, 0, (LPARAM)Buffer, SMTO_NORMAL, 50, &Answer);
    ok(Sent == 0, "The busy list answered: %Id\n", (INT_PTR)Sent);
    ok(Answer == 0, "The busy list gave the result %Id\n", (INT_PTR)Answer);
    SetEvent(Events[1]);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Events[0]);
    CloseHandle(Events[1]);
}

static LRESULT CALLBACK HookProc(int Code, WPARAM WParam, LPARAM LParam)
{
    return CallNextHookEx(NULL, Code, WParam, LParam);
}

static DWORD WINAPI OtherThread(PVOID Parameter)
{
    TestLists("other thread");
    return 0;
}

START_TEST(ListTextLength)
{
    static const int Hooks[] = { WH_CALLWNDPROC, WH_CALLWNDPROCRET };
    HANDLE Thread;
    HHOOK Hook;
    MSG Msg;
    UINT i;

    if (!CreateLists())
        return;
    TestLists("same thread");

    for (i = 0; i < _countof(Hooks); i++)
    {
        Hook = SetWindowsHookExW(Hooks[i], HookProc, NULL, GetCurrentThreadId());
        ok(Hook != NULL, "Hook %d was not set: %lu\n", Hooks[i], GetLastError());
        TestLists(Hooks[i] == WH_CALLWNDPROC ? "same thread, call hook" : "same thread, return hook");
        UnhookWindowsHookEx(Hook);
    }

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

    TestBusyList();
    TestBroadcast(100);
    /* The receiving process crashes on Windows 11 */
    if (is_reactos())
        TestBroadcast(5000);
    else
        skip("Broadcast for a long text\n");
}
