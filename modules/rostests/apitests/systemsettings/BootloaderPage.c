/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Bootloader page leaves the default system to the page of each system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <ntstatus.h>

#define ROW_PREFIX     "SETROWS: "
#define STARTUP_CHOICE ROW_PREFIX "Startup | Choice | Default system |"
#define SYSTEM_ROW     ROW_PREFIX "Systems in the boot menu | Navigate |"

typedef struct _PAGE_ROWS
{
    ULONG Rows;
    ULONG Systems;
    BOOL DefaultChoice;
    BOOL Done;
} PAGE_ROWS;

static VOID
CountRow(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, PAGE_ROWS *Page)
{
    CHAR Text[512];
    SIZE_T Length = min((SIZE_T)Info->nDebugStringLength, sizeof(Text) - 1), Read = 0;

    /* The system hands debug strings over in the ANSI code page. */
    if (Info->fUnicode || !ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length, &Read))
        return;
    Text[Read] = ANSI_NULL;
    if (strncmp(Text, ROW_PREFIX, sizeof(ROW_PREFIX) - 1))
        return;

    if (!strncmp(Text, ROW_PREFIX "DONE", sizeof(ROW_PREFIX "DONE") - 1))
        Page->Done = TRUE;
    else
        Page->Rows++;
    if (!strncmp(Text, SYSTEM_ROW, sizeof(SYSTEM_ROW) - 1))
        Page->Systems++;
    if (!strncmp(Text, STARTUP_CHOICE, sizeof(STARTUP_CHOICE) - 1))
        Page->DefaultChoice = TRUE;
}

static VOID
ReadPage(const PROCESS_INFORMATION *Info, PAGE_ROWS *Page)
{
    DEBUG_EVENT Event;
    DWORD Status;

    do
    {
        if (!WaitForDebugEvent(&Event, INFINITE))
            return;

        Status = DBG_CONTINUE;
        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT)
            CountRow(Info->hProcess, &Event.u.DebugString, Page);
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
            Status = DBG_EXCEPTION_NOT_HANDLED;
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    } while (Event.dwDebugEventCode != EXIT_PROCESS_DEBUG_EVENT);
}

START_TEST(BootloaderPage)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    PAGE_ROWS Page = { 0 };

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-rows bootloader", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start, error %lu\n", GetLastError());
        return;
    }
    ReadPage(&Info, &Page);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);

    if (!Page.Systems)
    {
        skip("the page lists no system (%lu rows) or is in another language\n", Page.Rows);
        return;
    }
    ok(Page.Done, "the page was cut short after %lu rows\n", Page.Rows);
    ok(!Page.DefaultChoice, "the page has its own list for the default system\n");
}
