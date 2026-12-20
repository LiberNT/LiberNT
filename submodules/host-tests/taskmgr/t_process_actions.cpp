/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep Task Manager commands on the process selected before a modal refresh
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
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
struct POINT { LONG x, y; };
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

#include "types.inc"
#include "priority.inc"

enum Change { Stable, Reorder, Exit, Reuse };
static Change InMenu, InDialog;
static ULONG Ended, Efficiency, Priority;
static UINT Command;
static int Calls, Dialogs;
static BOOL Confirm, Tree;
static HWND hwnd;
static struct { struct { BOOL noEffPrompt; } st; HWND hFrame; } g_app;

namespace Data
{
    static struct
    {
        struct
        {
            ProcRow rows[2];
            int n;
            ProcRow& operator[](int i) { return rows[i]; }
        } procs;
    } g;

#include "lookup.inc"

    static BOOL KillProcess(ULONG pid, BOOL tree)
    {
        ++Calls;
        Ended = pid;
        Tree = tree;
        return TRUE;
    }

    static void SetEfficiency(ULONG pid, BOOL) { ++Calls; Efficiency = pid; }
    static DWORD GetPriClass(ULONG) { return NORMAL_PRIORITY_CLASS; }
    static BOOL SetPriClass(ULONG pid, DWORD) { ++Calls; Priority = pid; return TRUE; }
    static void OpenFileLocation(const ProcRow&) { abort(); }
    static void ShowFileProperties(const ProcRow&) { abort(); }
    static void SearchOnline(const WCHAR*) { abort(); }
}

static ProcRow* Reset()
{
    auto& rows = Data::g.procs;
    rows.n = 2;
    rows[0] = rows[1] = {};
    rows[0].pid = 100;
    rows[0].createTime = 10;
    rows[1].pid = 200;
    rows[1].createTime = 20;
    InMenu = InDialog = Stable;
    Ended = Efficiency = Priority = Calls = Dialogs = 0;
    Command = 1;
    Tree = FALSE;
    Confirm = TRUE;
    return &rows[0];
}

static void Refresh(Change change)
{
    auto& rows = Data::g.procs;
    if (change == Reorder)
    {
        ProcRow first = rows[0];
        rows[0] = rows[1];
        rows[1] = first;
    }
    else if (change == Exit)
    {
        rows[0] = rows[1];
        rows.n = 1;
    }
    else if (change == Reuse)
        ++rows[0].createTime;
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

static void StringCchPrintfW(WCHAR*, size_t, const WCHAR*, ...) {}
static void Settings_Save() { abort(); }
static void Frame_UpdateCommandStates() {}
static void Frame_SwitchToDetails(ULONG) { abort(); }
static void DisplayName(const ProcRow&, WCHAR*, int) { abort(); }
static ProcRow* RowProc(LPARAM data) { return reinterpret_cast<ProcRow*>(data); }
static ProcRow* PR(LPARAM data) { return RowProc(data); }
static BOOL Dlg_Affinity(HWND, ULONG) { abort(); }

#include "target.inc"
#include "actions.inc"
namespace Processes
{
#include "processes.inc"
}
namespace Details
{
#include "details.inc"
}
namespace Users
{
    static UserRow* User(LPARAM) { return NULL; }
    static BOOL IsExpanded(DWORD) { abort(); }
    static void SetExpanded(DWORD, BOOL) { abort(); }
    static void Rebuild() { abort(); }
    static void DoDisconnect(UserRow*) { abort(); }
    static void DoLogoff(UserRow*) { abort(); }
#include "users.inc"
}

int main()
{
    const Change changes[] = { Stable, Reorder, Exit, Reuse };
    for (Change change : changes)
    {
        const int expected = change == Stable || change == Reorder;
        const auto pid = expected ? 100u : 0u;
        void (*menus[])(LPARAM, POINT) = {Processes::TLOnContext, Details::TLOnContext, Users::TLOnContext};
        for (auto menu : menus)
        {
            ProcRow* row = Reset();
            InMenu = change;
            menu(reinterpret_cast<LPARAM>(row), {});
            HOST_CHECK(Calls == expected);
            HOST_CHECK(Ended == pid && !Tree);
            HOST_CHECK(Dialogs == (expected && menu == Details::TLOnContext));
        }

        ProcRow* row = Reset();
        InDialog = change;
        Action_EndTask(hwnd, row, TRUE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Ended == pid && !Tree);

        row = Reset();
        InDialog = change;
        row->flags = PF_CRITICAL;
        Action_EndTask(hwnd, row, FALSE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Ended == pid && !Tree);

        row = Reset();
        InDialog = change;
        Action_ToggleEfficiency(hwnd, row);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Efficiency == pid);

        row = Reset();
        InDialog = change;
        Command = 2;
        Details::TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Ended == pid && Tree == expected);

        row = Reset();
        InDialog = change;
        Command = 21;
        Details::TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Priority == pid);

        row = Reset();
        InDialog = change;
        Confirm = FALSE;
        Action_EndTask(hwnd, row, TRUE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(!Calls);
    }

    ProcRow* row = Reset();
    row->category = CAT_WINDOWS;
    InMenu = InDialog = Reorder;
    Processes::TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(Dialogs == 1);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(Ended == 100);

    row = Reset();
    Action_EndTask(hwnd, row, FALSE);
    HOST_CHECK(!Dialogs && Calls == 1 && Ended == 100);
    row = Reset();
    row->pid = 4;
    Action_EndTask(hwnd, row, TRUE);
    HOST_CHECK(!Calls && !Dialogs);
    return HOST_CHECK_DONE();
}
