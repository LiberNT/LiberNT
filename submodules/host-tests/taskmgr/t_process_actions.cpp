/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep Task Manager commands on the process selected before a modal refresh
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pages.h"

static ULONG Ended, Restarted, Efficiency, Priority, Queried, Affinity;
static DWORD_PTR AppliedMask;
static BOOL Tree, CanQuery;

#define SHELL 100
#define CHILD 300

static void
Refresh(Change change)
{
    Vec<ProcRow>& rows = Data::g.procs;

    if (change == Reorder)
    {
        ProcRow first = rows[0];
        rows[0] = rows[1];
        rows[1] = first;
    }
    else if (change == Leave)
        rows.RemoveAt(0);
    else if (change == Reuse)
        ++rows[0].createTime;
}

extern "C" {

HANDLE WINAPI OpenProcess(DWORD, BOOL, DWORD Pid) { return (HANDLE)(ULONG_PTR)Pid; }
BOOL WINAPI CloseHandle(HANDLE) { return TRUE; }
DWORD WINAPI GetPriorityClass(HANDLE) { return NORMAL_PRIORITY_CLASS; }
NTSTATUS NTAPI NtSetInformationProcess(HANDLE, PROCESSINFOCLASS, PVOID, ULONG) { return STATUS_SUCCESS; }

BOOL WINAPI
TerminateProcess(HANDLE Process, UINT ExitCode)
{
    ++Calls;
    /* Winlogon starts the shell again after this exit code */
    if (!ExitCode)
        Restarted = (ULONG)(ULONG_PTR)Process;
    else if ((ULONG_PTR)Process == CHILD)
        Tree = TRUE;
    else
        Ended = (ULONG)(ULONG_PTR)Process;
    return TRUE;
}

DWORD WINAPI
GetWindowThreadProcessId(HWND, LPDWORD Pid)
{
    *Pid = SHELL;
    return 1;
}

BOOL WINAPI
SetPriorityClass(HANDLE Process, DWORD Class)
{
    ++Calls;
    (Class == IDLE_PRIORITY_CLASS ? Efficiency : Priority) = (ULONG)(ULONG_PTR)Process;
    return TRUE;
}

BOOL WINAPI
GetProcessAffinityMask(HANDLE Process, PDWORD_PTR Mask, PDWORD_PTR SystemMask)
{
    Queried = (ULONG)(ULONG_PTR)Process;
    if (!CanQuery)
        return FALSE;
    *Mask = *SystemMask = 3;
    return TRUE;
}

BOOL WINAPI
SetProcessAffinityMask(HANDLE Process, DWORD_PTR Mask)
{
    ++Calls;
    Affinity = (ULONG)(ULONG_PTR)Process;
    AppliedMask = Mask;
    return TRUE;
}

}

static ProcRow*
Reset()
{
    Vec<ProcRow>& rows = Data::g.procs;

    rows.Clear();
    for (int i = 1; i <= 3; ++i)
    {
        ProcRow* row = rows.Add();
        row->pid = i * 100;
        row->createTime = i * 10;
        row->category = CAT_APP;
    }
    rows[2].ppid = 100;
    InMenu = InDialog = Stable;
    Ended = Efficiency = Priority = Calls = Dialogs = 0;
    Queried = Affinity = Restarted = FirstItem = 0;
    Explorer = EfficiencyEnabled = FALSE;
    ChosenMask = 2;
    AppliedMask = 0;
    CanQuery = TRUE;
    Command = 1;
    Tree = FALSE;
    Confirm = TRUE;
    return &rows[0];
}

int
main(void)
{
    ProcessesPage processes;
    DetailsPage details;
    UsersPage users;
    const Change changes[] = { Stable, Reorder, Leave, Reuse };
    for (Change change : changes)
    {
        const int expected = change == Stable || change == Reorder;
        const auto pid = expected ? 100u : 0u;
        ITreeListOwner* menus[] = { &processes, &details, &users };
        for (ITreeListOwner* menu : menus)
        {
            ProcRow* row = Reset();
            InMenu = change;
            menu->TLOnContext(reinterpret_cast<LPARAM>(row), {});
            HOST_CHECK(Calls == expected);
            HOST_CHECK(Ended == pid && !Tree);
            HOST_CHECK(Dialogs == (expected && menu == &details));
        }

        ProcRow* row = Reset();
        InMenu = change;
        Explorer = TRUE;
        Command = 7;
        processes.TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(FirstItem == 7 && !EfficiencyEnabled);
        HOST_CHECK(Calls == expected && !Dialogs);
        HOST_CHECK(Restarted == pid);

        row = Reset();
        InDialog = change;
        Action_EndTask(NULL, row, TRUE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Ended == pid && !Tree);

        row = Reset();
        InDialog = change;
        row->flags = PF_CRITICAL;
        Action_EndTask(NULL, row, FALSE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Ended == pid && !Tree);

        row = Reset();
        InDialog = change;
        Action_ToggleEfficiency(NULL, row);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Efficiency == pid);

        row = Reset();
        InDialog = change;
        Command = 2;
        details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == 2 * expected);
        HOST_CHECK(Ended == pid && Tree == expected);

        row = Reset();
        InDialog = change;
        Command = 21;
        details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Priority == pid);

        row = Reset();
        Command = 4;
        InMenu = change;
        details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Queried == pid);
        HOST_CHECK(Dialogs == expected);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Affinity == pid && AppliedMask == (expected ? ChosenMask : 0));

        row = Reset();
        Command = 4;
        InDialog = change;
        details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
        HOST_CHECK(Queried == 100 && Dialogs == 1);
        HOST_CHECK(Calls == expected);
        HOST_CHECK(Affinity == pid && AppliedMask == (expected ? ChosenMask : 0));

        row = Reset();
        InDialog = change;
        Confirm = FALSE;
        Action_EndTask(NULL, row, TRUE);
        HOST_CHECK(Dialogs == 1);
        HOST_CHECK(!Calls);
    }

    ProcRow* row = Reset();
    processes.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(FirstItem == 1 && EfficiencyEnabled);
    row = Reset();
    details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(FirstItem == 1 && EfficiencyEnabled);
    row = Reset();
    Explorer = TRUE;
    details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(FirstItem == 1 && !EfficiencyEnabled);

    row = Reset();
    Command = 4;
    Confirm = FALSE;
    details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(Dialogs == 1 && !Calls);

    row = Reset();
    Command = 4;
    ChosenMask = 0;
    details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(Dialogs == 1 && !Calls);

    row = Reset();
    Command = 4;
    CanQuery = FALSE;
    details.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(Queried == 100 && !Dialogs && !Calls);

    row = Reset();
    row->category = CAT_WINDOWS;
    InMenu = InDialog = Reorder;
    processes.TLOnContext(reinterpret_cast<LPARAM>(row), {});
    HOST_CHECK(Dialogs == 1);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(Ended == 100);

    row = Reset();
    Action_EndTask(NULL, row, FALSE);
    HOST_CHECK(!Dialogs && Calls == 1 && Ended == 100);
    row = Reset();
    row->pid = 4;
    Action_EndTask(NULL, row, TRUE);
    HOST_CHECK(!Calls && !Dialogs);
    return HOST_CHECK_DONE();
}
