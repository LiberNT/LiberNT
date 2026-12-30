/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the window the management console opens for its command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <strsafe.h>

#define START_LIMIT 30000
#define EXIT_LIMIT 30000

typedef struct _WATCH
{
    DWORD ProcessId;
    PCWSTR Class;
    PCWSTR Title;
    PCWSTR TitleSuffix;
    HWND Found;
} WATCH, *PWATCH;

static PWATCH Watch;

static const char ConsoleFile[] =
    "<?xml version=\"1.0\"?>\r\n"
    "<MMC_ConsoleFile ConsoleVersion=\"3.0\" ProgramMode=\"Author\">\r\n"
    "  <FrameState ShowStatusBar=\"true\">\r\n"
    "    <WindowPlacement ShowCommand=\"SW_SHOWNORMAL\">\r\n"
    "      <Point Name=\"MinPosition\" X=\"-1\" Y=\"-1\"/>\r\n"
    "      <Point Name=\"MaxPosition\" X=\"-1\" Y=\"-1\"/>\r\n"
    "      <Rectangle Name=\"NormalPosition\" Top=\"20\" Bottom=\"420\" Left=\"20\" Right=\"620\"/>\r\n"
    "    </WindowPlacement>\r\n"
    "  </FrameState>\r\n"
    "  <Views>\r\n"
    "    <View ID=\"1\" ScopePaneWidth=\"150\" ActionsPaneWidth=\"-1\">\r\n"
    "      <BookMark Name=\"RootNode\" NodeID=\"1\"/>\r\n"
    "      <BookMark Name=\"SelectedNode\" NodeID=\"1\"/>\r\n"
    "      <WindowPlacement ShowCommand=\"SW_SHOWMAXIMIZED\">\r\n"
    "        <Point Name=\"MinPosition\" X=\"-1\" Y=\"-1\"/>\r\n"
    "        <Point Name=\"MaxPosition\" X=\"-1\" Y=\"-1\"/>\r\n"
    "        <Rectangle Name=\"NormalPosition\" Top=\"0\" Bottom=\"200\" Left=\"0\" Right=\"400\"/>\r\n"
    "      </WindowPlacement>\r\n"
    "      <ViewOptions ViewMode=\"Report\" ScopePaneVisible=\"true\" ActionsPaneVisible=\"true\" DescriptionBarVisible=\"false\" DefaultColumn0Width=\"200\" DefaultColumn1Width=\"0\"/>\r\n"
    "    </View>\r\n"
    "  </Views>\r\n"
    "  <VisualAttributes/>\r\n"
    "  <Favorites>\r\n"
    "    <Favorite TYPE=\"Group\">\r\n"
    "      <String Name=\"Name\" ID=\"1\"/>\r\n"
    "      <Favorites/>\r\n"
    "    </Favorite>\r\n"
    "  </Favorites>\r\n"
    "  <ScopeTree>\r\n"
    "    <SnapinCache>\r\n"
    "      <Snapin CLSID=\"{C96401CC-0E17-11D3-885B-00C04F72C717}\" AllExtensionsEnabled=\"true\"/>\r\n"
    "    </SnapinCache>\r\n"
    "    <Nodes>\r\n"
    "      <Node ID=\"1\" ImageIdx=\"0\" CLSID=\"{C96401CC-0E17-11D3-885B-00C04F72C717}\" Preload=\"true\">\r\n"
    "        <Nodes/>\r\n"
    "        <String Name=\"Name\" ID=\"2\"/>\r\n"
    "        <ComponentDatas>\r\n"
    "          <ComponentData>\r\n"
    "            <GUID Name=\"Snapin\">{C96401CC-0E17-11D3-885B-00C04F72C717}</GUID>\r\n"
    "            <Stream BinaryRefIndex=\"0\"/>\r\n"
    "          </ComponentData>\r\n"
    "        </ComponentDatas>\r\n"
    "        <Components/>\r\n"
    "      </Node>\r\n"
    "    </Nodes>\r\n"
    "  </ScopeTree>\r\n"
    "  <ConsoleTaskpads/>\r\n"
    "  <ViewSettingsCache>\r\n"
    "    <TargetView ViewID=\"1\" NodeTypeGUID=\"{C96401CE-0E17-11D3-885B-00C04F72C717}\"/>\r\n"
    "    <ViewSettings Flag_TaskPadID=\"true\" Age=\"1\">\r\n"
    "      <GUID>{00000000-0000-0000-0000-000000000000}</GUID>\r\n"
    "    </ViewSettings>\r\n"
    "  </ViewSettingsCache>\r\n"
    "  <ColumnSettingsCache/>\r\n"
    "  <StringTables>\r\n"
    "    <IdentifierPool AbsoluteMin=\"1\" AbsoluteMax=\"65535\" NextAvailable=\"3\"/>\r\n"
    "    <StringTable>\r\n"
    "      <GUID>{71E5B33E-1064-11D2-808F-0000F875A9CE}</GUID>\r\n"
    "      <Strings>\r\n"
    "        <String ID=\"1\" Refs=\"1\">Favorites</String>\r\n"
    "        <String ID=\"2\" Refs=\"2\">Test Root</String>\r\n"
    "      </Strings>\r\n"
    "    </StringTable>\r\n"
    "  </StringTables>\r\n"
    "  <BinaryStorage>\r\n"
    "    <Binary>\r\n"
    "AQAAABQAAAAAAAAAAgAAAP////8=\r\n"
    "    </Binary>\r\n"
    "  </BinaryStorage>\r\n"
    "</MMC_ConsoleFile>\r\n";

static const char OtherFile[] =
    "<?xml version=\"1.0\"?>\r\n"
    "<Other/>\r\n";

static BOOL
Matches(HWND Window)
{
    WCHAR Text[256];
    DWORD Owner = 0;
    size_t Length;
    size_t SuffixLength;

    if (GetAncestor(Window, GA_PARENT) != GetDesktopWindow())
        return FALSE;
    GetWindowThreadProcessId(Window, &Owner);
    if (Watch->ProcessId != 0 && Owner != Watch->ProcessId)
        return FALSE;
    if (Watch->Class && (!GetClassNameW(Window, Text, _countof(Text)) || wcscmp(Text, Watch->Class) != 0))
        return FALSE;
    if (!Watch->Title && !Watch->TitleSuffix)
        return TRUE;
    Text[0] = UNICODE_NULL;
    GetWindowTextW(Window, Text, _countof(Text));
    if (Watch->Title)
        return wcscmp(Text, Watch->Title) == 0;
    Length = wcslen(Text);
    SuffixLength = wcslen(Watch->TitleSuffix);
    return Length >= SuffixLength && wcscmp(Text + Length - SuffixLength, Watch->TitleSuffix) == 0;
}

static VOID CALLBACK
OnWindowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Watch == NULL || Watch->Found != NULL || Window == NULL || Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (Matches(Window))
        Watch->Found = Window;
}

static BOOL CALLBACK
FindExisting(HWND Window, LPARAM Param)
{
    if (!Matches(Window))
        return TRUE;
    Watch->Found = Window;
    return FALSE;
}

static VOID
GetConsolePath(PWSTR Path, SIZE_T Count)
{
    UINT Length = GetSystemDirectoryW(Path, (UINT)Count);

    ok(Length != 0 && Length < Count, "GetSystemDirectory failed, error %lu\n", GetLastError());
    StringCchCatW(Path, Count, L"\\mmc.exe");
}

static BOOL
WriteTestFile(PCWSTR Name, const char *Contents, PWSTR Path, SIZE_T Count)
{
    HANDLE File;
    DWORD Written = 0;
    DWORD Size = (DWORD)strlen(Contents);
    DWORD Length = GetTempPathW((DWORD)Count, Path);

    ok(Length != 0 && Length < Count, "GetTempPath failed, error %lu\n", GetLastError());
    StringCchCatW(Path, Count, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%ls) failed, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ok(WriteFile(File, Contents, Size, &Written, NULL), "WriteFile failed, error %lu\n", GetLastError());
    ok_long(Written, Size);
    CloseHandle(File);
    return Written == Size;
}

static VOID
Stop(HANDLE Process)
{
    if (WaitForSingleObject(Process, 0) == WAIT_TIMEOUT)
        ok(TerminateProcess(Process, 1), "TerminateProcess failed, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Process, EXIT_LIMIT), WAIT_OBJECT_0);
}

static HWND
RunConsole(PCWSTR FileName, PWATCH Wanted, BOOL AnyProcess, PROCESS_INFORMATION *Process)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Console[MAX_PATH];
    WCHAR CommandLine[2 * MAX_PATH + 8];
    HWINEVENTHOOK Hook;
    HANDLE Waits[1];
    DWORD WaitCount;
    DWORD Start;
    MSG Message;

    GetConsolePath(Console, _countof(Console));
    if (FileName)
        StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" \"%ls\"", Console, FileName);
    else
        StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\"", Console);

    Wanted->Found = NULL;
    Watch = Wanted;
    Hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_NAMECHANGE, NULL, OnWindowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());
    if (Hook == NULL)
    {
        Watch = NULL;
        return NULL;
    }

    if (!CreateProcessW(Console, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, Process))
    {
        ok(FALSE, "CreateProcess(%ls) failed, error %lu\n", CommandLine, GetLastError());
        UnhookWinEvent(Hook);
        Watch = NULL;
        return NULL;
    }
    CloseHandle(Process->hThread);
    Process->hThread = NULL;
    if (!AnyProcess)
        Wanted->ProcessId = Process->dwProcessId;

    EnumWindows(FindExisting, 0);
    Waits[0] = Process->hProcess;
    WaitCount = AnyProcess ? 0 : 1;
    Start = GetTickCount();
    while (Wanted->Found == NULL)
    {
        DWORD Elapsed = GetTickCount() - Start;
        DWORD Result;

        if (Elapsed >= START_LIMIT)
            break;
        Result = MsgWaitForMultipleObjects(WaitCount, Waits, FALSE, START_LIMIT - Elapsed, QS_ALLINPUT);
        if (Result != WAIT_OBJECT_0 + WaitCount)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }

    ok(UnhookWinEvent(Hook), "UnhookWinEvent failed, error %lu\n", GetLastError());
    Watch = NULL;
    return Wanted->Found;
}

static VOID
CheckTitle(HWND Window, PCWSTR Expected)
{
    WCHAR Text[256] = L"";

    GetWindowTextW(Window, Text, _countof(Text));
    ok(wcscmp(Text, Expected) == 0, "the window is titled '%ls', expected '%ls'\n", Text, Expected);
}

START_TEST(newconsole)
{
    PROCESS_INFORMATION Process = { 0 };
    WATCH Wanted = { 0, L"MMCMainFrame", L"Console1 - [Console Root]", NULL, NULL };
    HWND Frame;

    Frame = RunConsole(NULL, &Wanted, FALSE, &Process);
    ok(Frame != NULL, "the console did not show 'Console1 - [Console Root]'\n");
    if (Frame)
        CheckTitle(Frame, L"Console1 - [Console Root]");
    if (Process.hProcess)
    {
        Stop(Process.hProcess);
        CloseHandle(Process.hProcess);
    }
}

START_TEST(consolefile)
{
    PROCESS_INFORMATION Process = { 0 };
    WATCH Wanted = { 0, L"MMCMainFrame", L"mmc_apitest - [Test Root]", NULL, NULL };
    WCHAR Path[MAX_PATH];
    HWND Frame;

    if (!WriteTestFile(L"mmc_apitest.msc", ConsoleFile, Path, _countof(Path)))
        return;
    Frame = RunConsole(Path, &Wanted, FALSE, &Process);
    ok(Frame != NULL, "the console did not show 'mmc_apitest - [Test Root]' for %ls\n", Path);
    if (Frame)
        CheckTitle(Frame, L"mmc_apitest - [Test Root]");
    if (Process.hProcess)
    {
        Stop(Process.hProcess);
        CloseHandle(Process.hProcess);
    }
    ok(DeleteFileW(Path), "DeleteFile(%ls) failed, error %lu\n", Path, GetLastError());
}

static VOID
CheckBadFile(PCWSTR Path)
{
    PROCESS_INFORMATION Process = { 0 };
    WATCH Wanted = { 0, L"#32770", NULL, NULL, NULL };
    HWND Box;

    Box = RunConsole(Path, &Wanted, FALSE, &Process);
    ok(Box != NULL, "the console showed no message box for %ls\n", Path);
    if (Process.hProcess)
    {
        ok(WaitForSingleObject(Process.hProcess, 0) == WAIT_TIMEOUT, "the console ended for %ls\n", Path);
        Stop(Process.hProcess);
        CloseHandle(Process.hProcess);
    }
}

START_TEST(badfile)
{
    WCHAR Path[MAX_PATH];
    DWORD Length;

    if (WriteTestFile(L"mmc_apitest_other.msc", OtherFile, Path, _countof(Path)))
    {
        CheckBadFile(Path);
        ok(DeleteFileW(Path), "DeleteFile(%ls) failed, error %lu\n", Path, GetLastError());
    }

    Length = GetTempPathW(_countof(Path), Path);
    ok(Length != 0 && Length < _countof(Path), "GetTempPath failed, error %lu\n", GetLastError());
    StringCchCatW(Path, _countof(Path), L"mmc_apitest_missing.msc");
    DeleteFileW(Path);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%ls exists\n", Path);
    CheckBadFile(Path);
}

START_TEST(toolconsole)
{
    PROCESS_INFORMATION Process = { 0 };
    WATCH Wanted = { 0, NULL, NULL, L"Device Manager", NULL };
    WCHAR Path[MAX_PATH];
    UINT Length;
    HWND Window;
    DWORD Owner = 0;
    HANDLE Tool;

    Watch = &Wanted;
    EnumWindows(FindExisting, 0);
    Watch = NULL;
    if (Wanted.Found)
    {
        skip("a Device Manager window is already open\n");
        return;
    }

    Length = GetSystemDirectoryW(Path, _countof(Path));
    ok(Length != 0 && Length < _countof(Path), "GetSystemDirectory failed, error %lu\n", GetLastError());
    StringCchCatW(Path, _countof(Path), L"\\devmgmt.msc");
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", Path);

    Window = RunConsole(Path, &Wanted, TRUE, &Process);
    ok(Window != NULL, "no Device Manager window opened for %ls\n", Path);
    if (Window)
    {
        GetWindowThreadProcessId(Window, &Owner);
        Tool = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, Owner);
        ok(Tool != NULL, "OpenProcess(%lu) failed, error %lu\n", Owner, GetLastError());
        if (Tool)
        {
            Stop(Tool);
            CloseHandle(Tool);
        }
    }
    if (Process.hProcess)
    {
        Stop(Process.hProcess);
        CloseHandle(Process.hProcess);
    }
}
