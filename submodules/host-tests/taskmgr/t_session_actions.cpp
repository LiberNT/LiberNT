/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep session actions on the user selected before a menu or confirmation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pages.h"

static UINT Action;
static DWORD Session;
static int Rebuilds;

static void
Refresh(Change change)
{
    Vec<UserRow>& rows = Data::Users();

    if (change == Reorder)
    {
        UserRow first = rows[0];
        rows[0] = rows[1];
        rows[1] = first;
    }
    else if (change == Leave)
        rows.RemoveAt(0);
    else if (change == Reuse)
        rows[0].user[1] = L'2';
}

void TL_SetRows(HWND, const TLRow*, int) { ++Rebuilds; }

static BOOL
End(UINT Kind, DWORD Id)
{
    ++Calls;
    Action = Kind;
    Session = Id;
    return TRUE;
}

static BOOL WINAPI LogoffSession(HANDLE, DWORD Id, BOOL) { return End(3, Id); }

extern "C" {

BOOL WINAPI WTSDisconnectSession(HANDLE, DWORD Id, BOOL) { return End(2, Id); }
HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { HOST_CHECK(!wcscmp(Name, L"wtsapi32.dll")); return (HMODULE)(ULONG_PTR)1; }
FARPROC WINAPI GetProcAddress(HMODULE, LPCSTR Name) { HOST_CHECK(!strcmp(Name, "WTSLogoffSession")); return (FARPROC)LogoffSession; }

}

static void
Reset()
{
    Vec<UserRow>& rows = Data::Users();

    rows.Clear();
    for (int i = 1; i <= 2; ++i)
    {
        UserRow* row = rows.Add();
        row->sessionId = i * 10;
        row->user[0] = L'@' + i;
    }
    InMenu = InDialog = Stable;
    Action = Session = Calls = Dialogs = Rebuilds = 0;
    Confirm = TRUE;
    Prompt[0] = 0;
}

int
main(void)
{
    UsersPage page;
    Vec<UserRow>& rows = Data::Users();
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
            HOST_CHECK(!wcsncmp(Prompt, L"A's ", 4) == present);
            HOST_CHECK(Calls == present);
            HOST_CHECK(Action == (present ? Command : 0));
            HOST_CHECK(Session == (present ? 10u : 0u));

            Reset();
            InDialog = change;
            if (Command == 2) page.DoDisconnect(&rows[0]);
            else page.DoLogoff(&rows[0]);
            HOST_CHECK(Dialogs == 1);
            HOST_CHECK(!wcsncmp(Prompt, L"A's ", 4));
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
            page.SetExpanded(10, before);
            Rebuilds = 0;
            page.TLOnContext(selected, {});
            const DWORD toggled = before ? 0u : 10u;
            HOST_CHECK(page.IsExpanded(10) == ((present ? toggled : before) != 0));
            HOST_CHECK(Rebuilds == present);
            HOST_CHECK(!Calls && !Dialogs);
        }
    }
    return HOST_CHECK_DONE();
}
