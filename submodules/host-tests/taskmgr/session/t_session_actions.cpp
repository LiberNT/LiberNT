/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep session actions on the user selected before a menu or confirmation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <wchar.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int BOOL;
typedef uint32_t ULONG, UINT, DWORD;
typedef int32_t LONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef wchar_t WCHAR;
typedef void *HWND, *HICON;
typedef intptr_t LPARAM;
typedef uintptr_t DWORD_PTR;
struct POINT { LONG x, y; };
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define lstrcmpW wcscmp

#include "types.inc"

enum Change { Stable, Reorder, Leave, Reuse };
static Change InMenu, InDialog;
static UINT Command, Action;
static DWORD Session, Expanded;
static int Calls, Dialogs, Changes, Rebuilds;
static BOOL Confirm, PromptedForSelection;

template<class T> struct Vec
{
    T rows[2];
    int n;
    T& operator[](int i) { return rows[i]; }
};

static Vec<UserRow> Rows;

struct Data
{
    static Vec<UserRow>& Users() { return Rows; }
    static BOOL UserDisconnect(DWORD id) { ++Calls; Action = 2; Session = id; return TRUE; }
    static BOOL UserLogoff(DWORD id) { ++Calls; Action = 3; Session = id; return TRUE; }
    static ProcRow* FindProc(ULONG) { abort(); }
};

static void Reset()
{
    Rows = {};
    Rows.n = 2;
    Rows[0].sessionId = 10;
    Rows[1].sessionId = 20;
    Rows[0].user[0] = L'A';
    Rows[1].user[0] = L'B';
    InMenu = InDialog = Stable;
    Action = Session = Expanded = Calls = Dialogs = 0;
    Changes = Rebuilds = 0;
    Confirm = TRUE;
    PromptedForSelection = FALSE;
}

static void Refresh(Change change)
{
    if (change == Reorder)
    {
        UserRow first = Rows[0];
        Rows[0] = Rows[1];
        Rows[1] = first;
    }
    else if (change == Leave)
    {
        Rows[0] = Rows[1];
        Rows.n = 1;
    }
    else if (change == Reuse)
        Rows[0].user[1] = L'2';
}

static UINT Menu_Show(HWND, POINT, const MItem*, int)
{
    Refresh(InMenu);
    return Command;
}

static BOOL Dlg_Confirm(HWND, const ConfirmOpts&)
{
    ++Dialogs;
    Refresh(InDialog);
    return Confirm;
}

static void StringCchPrintfW(WCHAR*, size_t, const WCHAR*, const WCHAR* name)
{
    PromptedForSelection = wcscmp(name, L"A") == 0;
}

#include "actions.inc"
void Action_EndTask(HWND, ProcRow*, BOOL) { abort(); }
static void Frame_UpdateCommandStates() {}
static void Frame_SwitchToDetails(ULONG) { abort(); }

struct UsersPage
{
    HWND hwnd;
    BOOL IsExpanded(DWORD id) { return Expanded == id; }
    void SetExpanded(DWORD id, BOOL expand) { ++Changes; Expanded = expand ? id : 0; }
    void Rebuild() { ++Rebuilds; }
#include "users.inc"
};

int main()
{
    UsersPage page = {};
    const LPARAM selected = page.UserData(0);
    const Change changes[] = { Stable, Reorder, Leave, Reuse };
    for (Command = 2; Command <= 3; ++Command)
    {
        for (Change change : changes)
        {
            const bool present = change == Stable || change == Reorder;
            Reset();
            InMenu = change;
            page.TLOnContext(selected, {});
            HOST_CHECK(Dialogs == present);
            HOST_CHECK(PromptedForSelection == present);
            HOST_CHECK(Calls == present);
            HOST_CHECK(Action == (present ? Command : 0));
            HOST_CHECK(Session == (present ? 10u : 0u));

            Reset();
            InDialog = change;
            if (Command == 2) page.DoDisconnect(&Rows[0]);
            else page.DoLogoff(&Rows[0]);
            HOST_CHECK(Dialogs == 1);
            HOST_CHECK(PromptedForSelection);
            HOST_CHECK(Calls == present);
            HOST_CHECK(Action == (present ? Command : 0));
            HOST_CHECK(Session == (present ? 10u : 0u));
        }

        Reset();
        Confirm = FALSE;
        InDialog = Reorder;
        page.TLOnContext(selected, {});
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(!Calls);
    }

    Command = 1;
    const DWORD initial[] = { 0, 10 };
    for (Change change : changes)
    {
        const bool present = change == Stable || change == Reorder;
        for (DWORD before : initial)
        {
            Reset();
            InMenu = change;
            Expanded = before;
            page.TLOnContext(selected, {});
            const DWORD toggled = before ? 0u : 10u;
            HOST_CHECK(Expanded == (present ? toggled : before));
            HOST_CHECK(Changes == present);
            HOST_CHECK(Rebuilds == present);
            HOST_CHECK(!Calls && !Dialogs);
        }
    }
    return HOST_CHECK_DONE();
}
