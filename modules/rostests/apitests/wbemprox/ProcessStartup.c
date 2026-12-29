/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the startup information of Win32_Process.Create
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

#define VARIABLE L"LIBERNT_STARTUP"

typedef struct _CHILD_REPORT
{
    STARTUPINFOW Info;
    DWORD Priority;
    DWORD Consoles;
    WCHAR Title[64];
    WCHAR Variable[64];
    WCHAR Inherited[MAX_PATH];
    WCHAR Directory[MAX_PATH];
} CHILD_REPORT;

typedef struct _NUMBER
{
    const WCHAR *Name;
    LONG Value;
} NUMBER;

typedef struct _START_TEST
{
    const char *Name;
    NUMBER Numbers[2];
    DWORD Flags;
    DWORD Priority;
    LONG Result;
} START_TEST;

static const START_TEST Tests[] =
{
    { "defaults", { { NULL } }, 0, NORMAL_PRIORITY_CLASS, 0 },
    { "hidden window", { { L"ShowWindow", SW_HIDE } }, STARTF_USESHOWWINDOW, NORMAL_PRIORITY_CLASS, 0 },
    { "maximized window", { { L"ShowWindow", SW_MAXIMIZE } }, STARTF_USESHOWWINDOW, NORMAL_PRIORITY_CLASS, 0 },
    { "unknown show value", { { L"ShowWindow", 99 } }, STARTF_USESHOWWINDOW, NORMAL_PRIORITY_CLASS, 0 },
    { "position", { { L"X", 11 }, { L"Y", 22 } }, STARTF_USEPOSITION, NORMAL_PRIORITY_CLASS, 0 },
    { "X without Y", { { L"X", 11 } }, 0, 0, 21 },
    { "Y without X", { { L"Y", 11 } }, 0, 0, 21 },
    { "size", { { L"XSize", 333 }, { L"YSize", 222 } }, STARTF_USESIZE, NORMAL_PRIORITY_CLASS, 0 },
    { "XSize without YSize", { { L"XSize", 333 } }, 0, 0, 21 },
    { "characters", { { L"XCountChars", 90 }, { L"YCountChars", 40 } }, STARTF_USECOUNTCHARS, NORMAL_PRIORITY_CLASS,
      0 },
    { "YCountChars alone", { { L"YCountChars", 40 } }, 0, 0, 21 },
    { "colors", { { L"FillAttribute", 0x1f } }, STARTF_USEFILLATTRIBUTE, NORMAL_PRIORITY_CLASS, 0 },
    { "idle priority", { { L"PriorityClass", IDLE_PRIORITY_CLASS } }, 0, IDLE_PRIORITY_CLASS, 0 },
    { "low priority", { { L"PriorityClass", BELOW_NORMAL_PRIORITY_CLASS } }, 0, BELOW_NORMAL_PRIORITY_CLASS, 0 },
    { "unknown priority", { { L"PriorityClass", 5 } }, 0, 0, 21 },
    { "new console", { { L"CreateFlags", CREATE_NEW_CONSOLE } }, 0, NORMAL_PRIORITY_CLASS, 0 },
    { "detached", { { L"CreateFlags", DETACHED_PROCESS } }, 0, NORMAL_PRIORITY_CLASS, 0 },
    { "process group", { { L"CreateFlags", CREATE_NEW_PROCESS_GROUP } }, 0, NORMAL_PRIORITY_CLASS, 0 },
    { "refused flag", { { L"CreateFlags", CREATE_NO_WINDOW } }, 0, 0, 21 },
    { "priority as flag", { { L"CreateFlags", IDLE_PRIORITY_CLASS } }, 0, 0, 21 },
    { "error mode", { { L"ErrorMode", 1 } }, 0, NORMAL_PRIORITY_CLASS, 0 },
    { "flag and priority", { { L"PriorityClass", ABOVE_NORMAL_PRIORITY_CLASS }, { L"CreateFlags", CREATE_NEW_CONSOLE } },
      0, ABOVE_NORMAL_PRIORITY_CLASS, 0 },
};

static IWbemServices *Services;
static WCHAR ReportPath[MAX_PATH];

static
void
RunChild(const char *Path, const char *EventName)
{
    CHILD_REPORT Report = { { 0 } };
    HANDLE File, Event;
    DWORD Id, Done;

    GetStartupInfoW(&Report.Info);
    Report.Priority = GetPriorityClass(GetCurrentProcess());
    Report.Consoles = GetConsoleProcessList(&Id, 1);
    if (Report.Info.lpTitle)
        lstrcpynW(Report.Title, Report.Info.lpTitle, _countof(Report.Title));
    GetEnvironmentVariableW(VARIABLE, Report.Variable, _countof(Report.Variable));
    GetEnvironmentVariableW(L"SystemRoot", Report.Inherited, _countof(Report.Inherited));
    GetCurrentDirectoryW(_countof(Report.Directory), Report.Directory);
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(File, &Report, sizeof(Report), &Done, NULL);
    CloseHandle(File);
    Event = OpenEventA(EVENT_MODIFY_STATE, FALSE, EventName);
    SetEvent(Event);
    CloseHandle(Event);
}

static
IWbemClassObject *
NewObject(const WCHAR *Class)
{
    IWbemClassObject *Definition = NULL, *Object = NULL;
    HRESULT hr;

    hr = WmiGetObject(Services, Class, &Definition);
    ok(hr == S_OK, "%ls: GetObject returned 0x%08lx\n", Class, hr);
    if (!Definition)
        return NULL;
    hr = IWbemClassObject_SpawnInstance(Definition, 0, &Object);
    ok(hr == S_OK, "%ls: SpawnInstance returned 0x%08lx\n", Class, hr);
    IWbemClassObject_Release(Definition);
    return Object;
}

static
IWbemClassObject *
NewArguments(void)
{
    IWbemClassObject *Class = NULL, *Signature = NULL, *Arguments = NULL;

    ok_hex(WmiGetObject(Services, L"Win32_Process", &Class), S_OK);
    if (!Class)
        return NULL;
    ok_hex(IWbemClassObject_GetMethod(Class, L"Create", 0, &Signature, NULL), S_OK);
    if (Signature)
    {
        ok_hex(IWbemClassObject_SpawnInstance(Signature, 0, &Arguments), S_OK);
        IWbemClassObject_Release(Signature);
    }
    IWbemClassObject_Release(Class);
    return Arguments;
}

static
LONG
Start(IWbemClassObject *Info, const WCHAR *Directory, CHILD_REPORT *Report)
{
    static LONG Number;
    BSTR Path = SysAllocString(L"Win32_Process"), Method = SysAllocString(L"Create");
    IWbemClassObject *Arguments = NewArguments(), *Results = NULL;
    WCHAR Self[MAX_PATH], Command[1024], EventName[64];
    HANDLE Event, File;
    LONG Result = -1;
    VARIANT Value;
    DWORD Read;
    HRESULT hr;

    memset(Report, 0, sizeof(*Report));
    if (!Arguments)
        return -1;
    swprintf(EventName, _countof(EventName), L"Global\\LiberNTStartup%lu.%ld", GetCurrentProcessId(), ++Number);
    Event = CreateEventW(NULL, TRUE, FALSE, EventName);
    ok(Event != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Self, _countof(Self));
    swprintf(Command, _countof(Command), L"\"%ls\" ProcessStartup child \"%ls\" %ls", Self, ReportPath, EventName);
    ok_hex(WmiPutString(Arguments, L"CommandLine", Command), S_OK);
    if (Directory)
        ok_hex(WmiPutString(Arguments, L"CurrentDirectory", Directory), S_OK);
    V_VT(&Value) = VT_NULL;
    ok_hex(IWbemClassObject_Put(Arguments, L"ProcessStartupInformation", 0, &Value, 0), S_OK);
    if (Info)
    {
        V_VT(&Value) = VT_UNKNOWN;
        V_UNKNOWN(&Value) = (IUnknown *)Info;
        ok_hex(IWbemClassObject_Put(Arguments, L"ProcessStartupInformation", 0, &Value, 0), S_OK);
    }
    DeleteFileW(ReportPath);
    hr = IWbemServices_ExecMethod(Services, Path, Method, 0, NULL, Arguments, &Results, NULL);
    ok(hr == S_OK && Results != NULL, "ExecMethod returned 0x%08lx, results %p\n", hr, Results);
    if (Results)
    {
        Result = WmiGetLong(Results, L"ReturnValue", -1);
        if (Result == 0)
        {
            ok(WmiGetLong(Results, L"ProcessId", 0) != 0, "no process ID\n");
            WaitForSingleObject(Event, INFINITE);
            File = CreateFileW(ReportPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            ok(ReadFile(File, Report, sizeof(*Report), &Read, NULL) && Read == sizeof(*Report),
               "ReadFile failed, error %lu\n", GetLastError());
            CloseHandle(File);
        }
        else
        {
            WmiCheckEmpty(Results, L"ProcessId", CIM_UINT32);
        }
        IWbemClassObject_Release(Results);
    }
    IWbemClassObject_Release(Arguments);
    CloseHandle(Event);
    SysFreeString(Path);
    SysFreeString(Method);
    return Result;
}

static
void
CheckNumbers(const START_TEST *Test)
{
    const DWORD Mask = STARTF_USESHOWWINDOW | STARTF_USESIZE | STARTF_USEPOSITION | STARTF_USECOUNTCHARS |
                       STARTF_USEFILLATTRIBUTE;
    IWbemClassObject *Info = NewObject(L"Win32_ProcessStartup");
    CHILD_REPORT Report;
    LONG First, Second, Result;
    BOOL Detached = FALSE;
    ULONG i;

    if (!Info)
        return;
    winetest_push_context("%s", Test->Name);
    for (i = 0; i < _countof(Test->Numbers) && Test->Numbers[i].Name; i++)
    {
        ok_hex(WmiPutLong(Info, Test->Numbers[i].Name, Test->Numbers[i].Value), S_OK);
        if (!wcscmp(Test->Numbers[i].Name, L"CreateFlags") && Test->Numbers[i].Value == DETACHED_PROCESS)
            Detached = TRUE;
    }
    First = Test->Numbers[0].Value;
    Second = Test->Numbers[1].Value;
    Result = Start(Info, NULL, &Report);
    ok_long(Result, Test->Result);
    if (Result == 0)
    {
        ok_hex(Report.Info.dwFlags & Mask, Test->Flags);
        ok_hex(Report.Priority, Test->Priority);
        ok_long(Report.Consoles, Detached ? 0 : 1);
        if (Test->Flags & STARTF_USESHOWWINDOW)
            ok_long(Report.Info.wShowWindow, First);
        if (Test->Flags & STARTF_USEFILLATTRIBUTE)
            ok_long(Report.Info.dwFillAttribute, First);
        if (Test->Flags & STARTF_USEPOSITION)
            ok(Report.Info.dwX == First && Report.Info.dwY == Second, "position %lu, %lu\n", Report.Info.dwX,
               Report.Info.dwY);
        if (Test->Flags & STARTF_USESIZE)
            ok(Report.Info.dwXSize == First && Report.Info.dwYSize == Second, "size %lu, %lu\n", Report.Info.dwXSize,
               Report.Info.dwYSize);
        if (Test->Flags & STARTF_USECOUNTCHARS)
            ok(Report.Info.dwXCountChars == First && Report.Info.dwYCountChars == Second, "characters %lu, %lu\n",
               Report.Info.dwXCountChars, Report.Info.dwYCountChars);
        ok(Report.Inherited[0] != 0, "no SystemRoot\n");
    }
    IWbemClassObject_Release(Info);
    winetest_pop_context();
}

static
void
PutStrings(IWbemClassObject *Info, const WCHAR *First, const WCHAR *Second)
{
    SAFEARRAY *Array = SafeArrayCreateVector(VT_BSTR, 0, 2);
    BSTR Text[2] = { SysAllocString(First), SysAllocString(Second) };
    VARIANT Value;
    LONG i;

    for (i = 0; i < 2; i++)
    {
        SafeArrayPutElement(Array, &i, Text[i]);
        SysFreeString(Text[i]);
    }
    V_VT(&Value) = VT_BSTR | VT_ARRAY;
    V_ARRAY(&Value) = Array;
    ok_hex(IWbemClassObject_Put(Info, L"EnvironmentVariables", 0, &Value, 0), S_OK);
    VariantClear(&Value);
}

static
void
TestStrings(void)
{
    IWbemClassObject *Info = NewObject(L"Win32_ProcessStartup");
    CHILD_REPORT Report;

    if (!Info)
        return;
    ok_hex(WmiPutString(Info, L"Title", L"A title from WMI"), S_OK);
    ok_long(Start(Info, NULL, &Report), 0);
    ok_wstr(Report.Title, L"A title from WMI");
    PutStrings(Info, VARIABLE L"=yes", L"LIBERNT_OTHER=no");
    ok_long(Start(Info, NULL, &Report), 0);
    ok_wstr(Report.Variable, L"yes");
    ok_wstr(Report.Inherited, L"");
    PutStrings(Info, VARIABLE L"=yes", L"NOEQUALSSIGN");
    ok_long(Start(Info, NULL, &Report), 21);
    IWbemClassObject_Release(Info);
}

static
void
TestDirectory(void)
{
    WCHAR Windows[MAX_PATH];
    CHILD_REPORT Report;

    GetWindowsDirectoryW(Windows, _countof(Windows));
    ok_long(Start(NULL, Windows, &Report), 0);
    ok(!_wcsicmp(Report.Directory, Windows), "directory %ls, expected %ls\n", Report.Directory, Windows);
    ok_long(Report.Consoles, 1);
    ok_long(Start(NULL, L"C:\\LiberNT_NoSuchDirectory", &Report), 8);
}

START_TEST(ProcessStartup)
{
    char **Arguments;
    HRESULT hr;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 5 && !strcmp(Arguments[2], "child"))
    {
        RunChild(Arguments[3], Arguments[4]);
        return;
    }
    GetTempPathW(_countof(ReportPath), ReportPath);
    wcscat(ReportPath, L"LiberNTStartup.bin");
    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;
    for (i = 0; i < _countof(Tests); i++)
        CheckNumbers(&Tests[i]);
    TestStrings();
    TestDirectory();
    DeleteFileW(ReportPath);
    IWbemServices_Release(Services);
}
