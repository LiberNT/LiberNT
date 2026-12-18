/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default apps page of one application lists its types and makes it the default browser
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#include <windows.h>
#include <ntstatus.h>

#define APP_BROWSER L"LiberNTDefaultAppTest"
#define APP_VIEWER  L"LiberNTDefaultAppTest2"
#define CAPS_BROWSER L"Software\\LiberNTDefaultAppTest\\Capabilities"
#define CAPS_VIEWER  L"Software\\LiberNTDefaultAppTest2\\Capabilities"
#define REG_APPS  L"Software\\RegisteredApplications"
#define URL_CHOICE  L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\%s\\UserChoice"
#define FILE_CHOICE L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\%s\\UserChoice"

static const LPCWSTR ChoiceTypes[] = { L"http", L"https", L".htm", L".html", L"lntdefapp", L".lntdat" };

typedef struct _SAVED_CHOICE
{
    BOOL Present;
    WCHAR ProgId[256];
} SAVED_CHOICE;

static SAVED_CHOICE Saved[_countof(ChoiceTypes)];
static WCHAR Lines[64][512];
static UINT LineCount;
static BOOL DumpDone;

static void ChoiceKey(LPCWSTR Type, WCHAR *Key)
{
    wsprintfW(Key, Type[0] == L'.' ? FILE_CHOICE : URL_CHOICE, Type);
}

static BOOL ReadChoice(LPCWSTR Type, WCHAR *ProgId, DWORD Count)
{
    WCHAR Key[MAX_PATH];
    DWORD Size = Count * sizeof(WCHAR);

    ChoiceKey(Type, Key);
    return RegGetValueW(HKEY_CURRENT_USER, Key, L"ProgId", RRF_RT_REG_SZ, NULL, ProgId, &Size) == ERROR_SUCCESS;
}

static void SetValue(LPCWSTR Key, LPCWSTR Name, LPCWSTR Data)
{
    LSTATUS Status = RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_SZ, Data,
                                     (lstrlenW(Data) + 1) * sizeof(WCHAR));
    ok(Status == ERROR_SUCCESS, "RegSetKeyValueW(%ls, %ls) failed: %ld\n", Key, Name ? Name : L"", Status);
}

static void Cleanup(void)
{
    RegDeleteKeyValueW(HKEY_CURRENT_USER, REG_APPS, APP_BROWSER);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, REG_APPS, APP_VIEWER);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LiberNTDefaultAppTest");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LiberNTDefaultAppTest2");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntdat");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\lntdefapp");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\LiberNT.DefaultAppTest.File");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\LiberNT.DefaultAppTest.Url");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\LiberNT.DefaultAppTest.Htm");
}

static void SaveChoices(void)
{
    for (UINT i = 0; i < _countof(ChoiceTypes); i++)
        Saved[i].Present = ReadChoice(ChoiceTypes[i], Saved[i].ProgId, _countof(Saved[i].ProgId));
}

static void RestoreChoices(void)
{
    for (UINT i = 0; i < _countof(ChoiceTypes); i++)
    {
        WCHAR Key[MAX_PATH];

        ChoiceKey(ChoiceTypes[i], Key);
        RegDeleteKeyW(HKEY_CURRENT_USER, Key);
        if (Saved[i].Present)
            RegSetKeyValueW(HKEY_CURRENT_USER, Key, L"ProgId", REG_SZ, Saved[i].ProgId,
                            (lstrlenW(Saved[i].ProgId) + 1) * sizeof(WCHAR));
    }
}

static void Register(void)
{
    SetValue(REG_APPS, APP_BROWSER, CAPS_BROWSER);
    SetValue(CAPS_BROWSER, L"ApplicationName", L"Default App Test");
    SetValue(CAPS_BROWSER L"\\FileAssociations", L".lntdat", L"LiberNT.DefaultAppTest.File");
    SetValue(CAPS_BROWSER L"\\FileAssociations", L".htm", L"LiberNT.DefaultAppTest.Htm");
    SetValue(CAPS_BROWSER L"\\URLAssociations", L"https", L"LiberNT.DefaultAppTest.Url");
    SetValue(CAPS_BROWSER L"\\URLAssociations", L"lntdefapp", L"LiberNT.DefaultAppTest.Url");
    SetValue(CAPS_BROWSER L"\\URLAssociations", L"http", L"LiberNT.DefaultAppTest.Url");
    SetValue(REG_APPS, APP_VIEWER, CAPS_VIEWER);
    SetValue(CAPS_VIEWER, L"ApplicationName", L"Default App Viewer");
    SetValue(CAPS_VIEWER L"\\FileAssociations", L".lntdat", L"LiberNT.DefaultAppTest.File");
    SetValue(L"Software\\Classes\\.lntdat", NULL, L"LiberNT.DefaultAppTest.File");
    SetValue(L"Software\\Classes\\LiberNT.DefaultAppTest.File", NULL, L"LiberNT Test Document");
    SetValue(L"Software\\Classes\\lntdefapp", NULL, L"URL:LiberNT Test Protocol");
    SetValue(L"Software\\Classes\\lntdefapp", L"URL Protocol", L"");
    SetValue(L"Software\\Classes\\LiberNT.DefaultAppTest.Url", NULL, L"Default App Test URL");
    SetValue(L"Software\\Classes\\LiberNT.DefaultAppTest.Htm", NULL, L"Default App Test HTML");
}

static BOOL ReadDebugString(HANDLE Process, const OUTPUT_DEBUG_STRING_INFO *Info, WCHAR *Text, SIZE_T Count)
{
    SIZE_T Length = min((SIZE_T)Info->nDebugStringLength, Count - 1), Read = 0;

    if (Info->fUnicode)
    {
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Text, Length * sizeof(WCHAR), &Read))
            return FALSE;
        Text[Read / sizeof(WCHAR)] = UNICODE_NULL;
        return TRUE;
    }
    else
    {
        CHAR Ansi[512];
        Length = min(Length, sizeof(Ansi) - 1);
        if (!ReadProcessMemory(Process, Info->lpDebugStringData, Ansi, Length, &Read))
            return FALSE;
        Ansi[Read] = ANSI_NULL;
        return MultiByteToWideChar(CP_ACP, 0, Ansi, -1, Text, (int)Count) != 0;
    }
}

static BOOL RunPage(LPCWSTR App, BOOL Set)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 128], Text[512];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;
    DWORD ExitCode = 0;

    LineCount = 0;
    DumpDone = FALSE;
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest default-app %s%s", Path, App, Set ? L" set" : L"");
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
    {
        ok(0, "systemsettings.exe did not start: %lu\n", GetLastError());
        return FALSE;
    }
    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        DWORD Status = DBG_CONTINUE;
        if (Event.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && Event.dwProcessId == Info.dwProcessId &&
            ReadDebugString(Info.hProcess, &Event.u.DebugString, Text, _countof(Text)))
        {
            if (!wcsncmp(Text, L"SETDUMP: DONE", 13))
                DumpDone = TRUE;
            else if (!wcsncmp(Text, L"SETDUMP: defaultapp", 19) && LineCount < _countof(Lines))
            {
                SIZE_T Length = wcslen(Text);
                while (Length && (Text[Length - 1] == L'\r' || Text[Length - 1] == L'\n'))
                    Text[--Length] = UNICODE_NULL;
                lstrcpynW(Lines[LineCount++], Text, _countof(Lines[0]));
            }
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
        {
            Status = DBG_EXCEPTION_NOT_HANDLED;
        }
        else if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT && Event.u.CreateProcessInfo.hFile)
        {
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        }
        else if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && Event.u.LoadDll.hFile)
        {
            CloseHandle(Event.u.LoadDll.hFile);
        }
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && Event.dwProcessId == Info.dwProcessId)
        {
            Exited = TRUE;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    GetExitCodeProcess(Info.hProcess, &ExitCode);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    ok(DumpDone, "%ls: systemsettings.exe has no default app dump (%u lines, exit 0x%lx)\n", App, LineCount,
       ExitCode);
    return DumpDone;
}

static int FindTile(LPCWSTR Title)
{
    WCHAR Prefix[128];
    int Length = wsprintfW(Prefix, L"| %s | ", Title);

    for (UINT i = 0; i < LineCount; i++)
    {
        LPCWSTR Group = wcschr(Lines[i], L'|');
        LPCWSTR Row = Group ? wcschr(Group + 1, L'|') : NULL;
        if (Row && Group[2] != L'|' && !wcsncmp(Row, Prefix, Length))
            return (int)i;
    }
    return -1;
}

static BOOL HasButton(LPCWSTR AppName)
{
    for (UINT i = 0; i < LineCount; i++)
    {
        if (!wcsncmp(Lines[i], L"SETDUMP: defaultapp |  | ", 25) && wcsstr(Lines[i], AppName))
            return TRUE;
    }
    return FALSE;
}

static void ExpectChoice(LPCWSTR Type, LPCWSTR Expected)
{
    WCHAR ProgId[256];
    BOOL Present = ReadChoice(Type, ProgId, _countof(ProgId));

    if (Expected)
        ok(Present && !lstrcmpW(ProgId, Expected), "%ls: UserChoice is '%ls', expected '%ls'\n", Type,
           Present ? ProgId : L"(none)", Expected);
    else
        ok(!Present, "%ls: UserChoice '%ls' was written\n", Type, ProgId);
}

START_TEST(DefaultAppPage)
{
    WCHAR Title[128];
    int Htm, Dat, Http, Https, Custom;

    Cleanup();
    SaveChoices();
    for (UINT i = 0; i < _countof(ChoiceTypes); i++)
    {
        WCHAR Key[MAX_PATH];
        ChoiceKey(ChoiceTypes[i], Key);
        RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    }
    Register();

    if (RunPage(APP_BROWSER, FALSE))
    {
        wsprintfW(Title, L"SETDUMP: defaultapp title | %s", L"Default App Test");
        ok(LineCount && !lstrcmpW(Lines[LineCount - 1], Title), "title line '%ls'\n",
           LineCount ? Lines[LineCount - 1] : L"(none)");
        ok(HasButton(L"Default App Test"), "no default browser button\n");
        Htm = FindTile(L".htm");
        Dat = FindTile(L".lntdat");
        Http = FindTile(L"HTTP");
        Https = FindTile(L"HTTPS");
        Custom = FindTile(L"LNTDEFAPP");
        ok(Htm >= 0 && Dat > Htm && Http > Dat && Https > Http && Custom > Https,
           "tile order %d %d %d %d %d\n", Htm, Dat, Http, Https, Custom);
        ok(Dat >= 0 && wcsstr(Lines[Dat], L"| .lntdat | LiberNT Test Document | ") != NULL, "file tile '%ls'\n",
           Dat >= 0 ? Lines[Dat] : L"(none)");
        ok(Custom >= 0 && wcsstr(Lines[Custom], L"| LNTDEFAPP | URL:LiberNT Test Protocol | ") != NULL,
           "link tile '%ls'\n", Custom >= 0 ? Lines[Custom] : L"(none)");
        ExpectChoice(L"http", NULL);
    }

    if (RunPage(APP_BROWSER, TRUE))
    {
        ExpectChoice(L"http", L"LiberNT.DefaultAppTest.Url");
        ExpectChoice(L"https", L"LiberNT.DefaultAppTest.Url");
        ExpectChoice(L".htm", L"LiberNT.DefaultAppTest.Htm");
        ExpectChoice(L".html", NULL);
        ExpectChoice(L"lntdefapp", NULL);
        ExpectChoice(L".lntdat", NULL);
        Http = FindTile(L"HTTP");
        ok(Http >= 0 && wcsstr(Lines[Http], L"| HTTP | ") != NULL, "http tile '%ls'\n",
           Http >= 0 ? Lines[Http] : L"(none)");
    }

    if (RunPage(APP_VIEWER, FALSE))
    {
        ok(!HasButton(L"Default App Viewer"), "a viewer without http has a default browser button\n");
        ok(FindTile(L".lntdat") >= 0, "viewer has no .lntdat tile\n");
        ok(FindTile(L"HTTP") < 0, "viewer has an HTTP tile\n");
    }

    if (RunPage(L"LiberNTDefaultAppMissing", FALSE))
        ok(LineCount == 1 && !lstrcmpW(Lines[0], L"SETDUMP: defaultapp title | "), "missing app dumped %u lines\n",
           LineCount);

    RestoreChoices();
    Cleanup();
}
