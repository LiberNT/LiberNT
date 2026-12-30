/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how many bytes LB_GETTEXT and CB_GETLBTEXT write into the sender's buffer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <winnls.h>

#define FILL 0xCC

static const WCHAR Strings[][8] = { L"100%", L"", L"abcdefg" };
static const ULONG_PTR Data[] =
{
    0x12345678,
    0x00010000,
#ifdef _WIN64
    0x1122334455667788,
    0x0000000100000000,
#endif
};

typedef struct _LIST
{
    PCSTR Name;
    PCWSTR Class;
    DWORD Style;
    UINT Add, GetText;
    BOOL HasStrings;
    HWND Window;
} LIST;

static LIST Lists[] =
{
    { "list box", L"LISTBOX", LBS_HASSTRINGS, LB_ADDSTRING, LB_GETTEXT, TRUE },
    { "combo box", L"COMBOBOX", CBS_DROPDOWNLIST, CB_ADDSTRING, CB_GETLBTEXT, TRUE },
    { "list box of values", L"LISTBOX", LBS_OWNERDRAWFIXED, LB_ADDSTRING, LB_GETTEXT, FALSE },
    { "combo box of values", L"COMBOBOX", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED, CB_ADDSTRING, CB_GETLBTEXT, FALSE },
};

typedef enum _SEND
{
    SendW,
    SendA,
    SendTimeoutW,
    SendTimeoutA,
    SendMethods
} SEND;

static const PCSTR MethodNames[] = { "SendMessageW", "SendMessageA", "SendMessageTimeoutW", "SendMessageTimeoutA" };

static BYTE Buffer[4096];

static BOOL CreateLists(void)
{
    HWND Parent = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    UINT i, j;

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
        for (j = 0; j < (Lists[i].HasStrings ? _countof(Strings) : _countof(Data)); j++)
        {
            LRESULT Index = SendMessageW(Lists[i].Window, Lists[i].Add, 0,
                                         Lists[i].HasStrings ? (LPARAM)Strings[j] : (LPARAM)Data[j]);

            ok(Index == j, "Item %u of the %s got index %Id\n", j, Lists[i].Name, (INT_PTR)Index);
        }
    }
    return TRUE;
}

static BOOL GetText(SEND Method, const LIST *List, WPARAM Item, LRESULT *Result)
{
    DWORD_PTR Answer = 0;
    LRESULT Sent = TRUE;

    memset(Buffer, FILL, sizeof(Buffer));
    switch (Method)
    {
        case SendW:
            *Result = SendMessageW(List->Window, List->GetText, Item, (LPARAM)Buffer);
            break;
        case SendA:
            *Result = SendMessageA(List->Window, List->GetText, Item, (LPARAM)Buffer);
            break;
        case SendTimeoutW:
            Sent = SendMessageTimeoutW(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer);
            *Result = (LRESULT)Answer;
            break;
        default:
            Sent = SendMessageTimeoutA(List->Window, List->GetText, Item, (LPARAM)Buffer, SMTO_NORMAL, MAXLONG, &Answer);
            *Result = (LRESULT)Answer;
            break;
    }
    return Sent != 0;
}

static SIZE_T WrittenBytes(void)
{
    SIZE_T Size = sizeof(Buffer);

    while (Size && Buffer[Size - 1] == FILL)
        Size--;
    return Size;
}

/* Another thread gets the value of an item as if it were text: up to its first null, and with a null of its own */
static SIZE_T ValueAsText(ULONG_PTR Value, BOOL Ansi, BYTE *Text)
{
    SIZE_T Unit = Ansi ? sizeof(CHAR) : sizeof(WCHAR), Size;
    static const BYTE Null[sizeof(WCHAR)];

    memcpy(Text, &Value, sizeof(Value));
    for (Size = 0; Size < sizeof(Value) && memcmp(Text + Size, Null, Unit); Size += Unit);
    memset(Text + Size, 0, Unit);
    return Size + Unit;
}

static void TestLists(PCSTR Where, BOOL OtherThread)
{
    const BYTE *Expected;
    BYTE Text[sizeof(ULONG_PTR) + sizeof(WCHAR)];
    CHAR Ansi[8];
    BOOL IsAnsi;
    LRESULT Result, Length;
    SIZE_T Size;
    UINT i, j, Method, Count;

    for (i = 0; i < _countof(Lists); i++)
    {
        Count = Lists[i].HasStrings ? _countof(Strings) : _countof(Data);
        for (Method = SendW; Method < SendMethods; Method++)
        {
            IsAnsi = Method == SendA || Method == SendTimeoutA;
            for (j = 0; j < Count; j++)
            {
                if (!Lists[i].HasStrings)
                {
                    Expected = (const BYTE *)&Data[j];
                    Size = sizeof(Data[j]);
                    Length = sizeof(Data[j]);
                    if (OtherThread)
                    {
                        Expected = Text;
                        Size = ValueAsText(Data[j], IsAnsi, Text);
                        if (Method == SendW)
                            Length = sizeof(Data[j]) / sizeof(WCHAR);
                    }
                }
                else if (IsAnsi)
                {
                    Length = WideCharToMultiByte(CP_ACP, 0, Strings[j], -1, Ansi, sizeof(Ansi), NULL, NULL) - 1;
                    Expected = (const BYTE *)Ansi;
                    Size = Length + 1;
                }
                else
                {
                    Expected = (const BYTE *)Strings[j];
                    Length = lstrlenW(Strings[j]);
                    Size = (Length + 1) * sizeof(WCHAR);
                }
                ok(GetText(Method, &Lists[i], j, &Result), "%s, %s, %s, item %u: not sent, error %lu\n",
                   Where, MethodNames[Method], Lists[i].Name, j, GetLastError());
                ok(Result == Length, "%s, %s, %s, item %u: result %Id, expected %Id\n",
                   Where, MethodNames[Method], Lists[i].Name, j, (INT_PTR)Result, (INT_PTR)Length);
                ok(!memcmp(Buffer, Expected, Size), "%s, %s, %s, item %u: wrong contents\n",
                   Where, MethodNames[Method], Lists[i].Name, j);
                ok(WrittenBytes() == Size, "%s, %s, %s, item %u: %Iu bytes written, expected %Iu\n",
                   Where, MethodNames[Method], Lists[i].Name, j, (size_t)WrittenBytes(), (size_t)Size);
            }
            ok(GetText(Method, &Lists[i], Count, &Result), "%s, %s, %s, no item: not sent, error %lu\n",
               Where, MethodNames[Method], Lists[i].Name, GetLastError());
            ok(Result == LB_ERR, "%s, %s, %s, no item: result %Id\n",
               Where, MethodNames[Method], Lists[i].Name, (INT_PTR)Result);
            ok(WrittenBytes() == 0, "%s, %s, %s, no item: %Iu bytes written\n",
               Where, MethodNames[Method], Lists[i].Name, (size_t)WrittenBytes());
        }
    }
}

static void TestDefWindowProc(void)
{
    LRESULT Result;
    UINT i;

    for (i = 0; i < _countof(Lists); i++)
    {
        memset(Buffer, FILL, sizeof(Buffer));
        Result = DefWindowProcW(Lists[i].Window, Lists[i].GetText, 0, (LPARAM)Buffer);
        ok(Result == 0, "DefWindowProcW, %s: result %Id\n", Lists[i].Name, (INT_PTR)Result);
        ok(WrittenBytes() == 0, "DefWindowProcW, %s: %Iu bytes written\n", Lists[i].Name, (size_t)WrittenBytes());
    }
}

static DWORD WINAPI OtherThread(PVOID Parameter)
{
    TestLists("other thread", TRUE);
    return 0;
}

START_TEST(ListTextReply)
{
    HANDLE Thread;
    MSG Msg;

    C_ASSERT(LB_ERR == CB_ERR);

    if (!CreateLists())
        return;
    TestLists("same thread", FALSE);
    TestDefWindowProc();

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
