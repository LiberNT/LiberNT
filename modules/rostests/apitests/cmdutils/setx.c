/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the setx command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#include <winreg.h>
#include <winuser.h>

#define HINT "Type \"SETX /?\" for usage.\r\n"
#define SAVED "SUCCESS: Specified value was saved.\r\n"
#define SYNTAX "ERROR: Invalid syntax.\r\n" HINT
#define MACHINE_ENVIRONMENT L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
#define TEST_KEY L"Software\\LiberNT setx test"
static WCHAR TestVariable[64];

static BOOL CreateFileBytes(PCWSTR Folder, PCWSTR Name, const BYTE *Data, DWORD Size);
static VOID CheckValue(HKEY Root, PCWSTR Path, PCWSTR Name, DWORD ExpectedType, PCWSTR Expected);
static DWORD RunVariableTool(PCWSTR Suffix);

static ULONG ChangeCount;

static LRESULT CALLBACK
WindowProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SETTINGCHANGE && LParam && !wcscmp((PCWSTR)LParam, L"Environment"))
        ++ChangeCount;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL
CheckAbsentValue(HKEY Root, PCWSTR Path, PCWSTR Name)
{
    LONG Error;
    HKEY Key;
    BOOL Absent = FALSE;

    Error = RegOpenKeyExW(Root, Path, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return TRUE;
    ok(Error == ERROR_SUCCESS, "cannot open '%ls': %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = RegQueryValueExW(Key, Name, NULL, NULL, NULL, NULL);
    Absent = Error == ERROR_FILE_NOT_FOUND;
    ok(Absent, "'%ls' already exists: %ld\n", Name, Error);
    RegCloseKey(Key);
    return Absent;
}

static BOOL
UseTestVariable(VOID)
{
    BOOL Unused;

    _snwprintf(TestVariable, ARRAYSIZE(TestVariable), L"lnt_setx_test_%lu_%lu",
               GetCurrentProcessId(), GetTickCount());
    TestVariable[ARRAYSIZE(TestVariable) - 1] = UNICODE_NULL;
    Unused = CheckAbsentValue(HKEY_CURRENT_USER, L"Environment", TestVariable) &&
             CheckAbsentValue(HKEY_LOCAL_MACHINE, MACHINE_ENVIRONMENT, TestVariable);
    ok(Unused, "the per-run test variable '%ls' is not unused\n", TestVariable);
    return Unused;
}

static VOID
DeleteValue(HKEY Root, PCWSTR Path, PCWSTR Name)
{
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(Root, Path, 0, KEY_SET_VALUE, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
        return;
    if (Error == ERROR_ACCESS_DENIED)
    {
        /* The unelevated Windows reference cannot even write this hive. */
        return;
    }
    if (Error != ERROR_SUCCESS)
    {
        ok(FALSE, "cannot open '%ls' for test cleanup: %ld\n", Path, Error);
        return;
    }
    Error = RegDeleteValueW(Key, Name);
    if (Error != ERROR_ACCESS_DENIED)
        ok(Error == ERROR_SUCCESS || Error == ERROR_FILE_NOT_FOUND,
           "cannot remove the fixture value '%ls': %ld\n", Name, Error);
    RegCloseKey(Key);
}

static VOID
CleanupTestVariable(VOID)
{
    DeleteValue(HKEY_CURRENT_USER, L"Environment", TestVariable);
    DeleteValue(HKEY_LOCAL_MACHINE, MACHINE_ENVIRONMENT, TestVariable);
}

static VOID
SetVariableSentinel(VOID)
{
    static const WCHAR Sentinel[] = L"sentinel";
    LONG Error;

    Error = RegSetKeyValueW(HKEY_CURRENT_USER, L"Environment", TestVariable,
                            REG_SZ, Sentinel, sizeof(Sentinel));
    ok(Error == ERROR_SUCCESS, "cannot write the sentinel value: %ld\n", Error);
}

static VOID
CheckFailureKeepsVariable(PCWSTR Suffix, DWORD ExpectedResult)
{
    DWORD Result;

    SetVariableSentinel();
    Result = RunVariableTool(Suffix);
    ok(Result == ExpectedResult, "setx %ls%ls returned %lu\n", TestVariable, Suffix, Result);
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"sentinel");
}

static VOID
CheckValue(HKEY Root, PCWSTR Path, PCWSTR Name, DWORD ExpectedType, PCWSTR Expected)
{
    WCHAR Value[2048] = L"";
    DWORD Size = sizeof(Value) - sizeof(WCHAR), Type = 0;
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(Root, Path, 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "got %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Value, &Size);
    ok(Error == ERROR_SUCCESS, "'%ls' is missing: %ld\n", Expected, Error);
    ok(Type == ExpectedType, "'%ls' has type %lu\n", Expected, Type);
    ok(!wcscmp(Value, Expected), "got '%ls', expected '%ls'\n", Value, Expected);
    RegCloseKey(Key);
}

static DWORD
RunVariableTool(PCWSTR Suffix)
{
    WCHAR Arguments[256];

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls%ls", TestVariable, Suffix);
    Arguments[ARRAYSIZE(Arguments) - 1] = UNICODE_NULL;
    return RunTool(L"setx", Arguments, NULL);
}

static VOID
CheckVariableTool(const TOOL_TEST *Tests, ULONG Count)
{
    WCHAR Arguments[256];
    DWORD Result;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), Tests[Index].Arguments, TestVariable);
        Arguments[ARRAYSIZE(Arguments) - 1] = UNICODE_NULL;
        Result = RunTool(L"setx", Arguments, NULL);
        ok(Result == Tests[Index].Result, "setx %ls returned %ld\n", Arguments, Result);
        if (!IsEnglish())
            continue;
        ok(!strcmp(Output, Tests[Index].Output), "setx %ls wrote '%s'\n", Arguments, Output);
        ok(!strcmp(Errors, Tests[Index].Errors), "setx %ls reported '%s'\n", Arguments, Errors);
    }
}

static DWORD
ReadBytes(PCWSTR Name, PCHAR Buffer, DWORD Size)
{
    DWORD Length = 0;
    HANDLE File;

    if (!Size)
        return 0;
    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Buffer[0] = 0;
        return 0;
    }
    if (ReadFile(File, Buffer, Size - 1, &Length, NULL))
        Buffer[Length] = 0;
    else
        Buffer[0] = 0;
    CloseHandle(File);
    return Length;
}

static BOOL
EnterFolderQuiet(PCWSTR Folder, PWSTR Previous, DWORD Count)
{
    return GetCurrentDirectoryW(Count, Previous) && SetCurrentDirectoryW(Folder);
}

static BOOL
EnterFolder(PCWSTR Folder, PWSTR Previous, DWORD Count)
{
    if (EnterFolderQuiet(Folder, Previous, Count))
        return TRUE;
    ok(FALSE, "cannot enter '%ls': %lu\n", Folder, GetLastError());
    return FALSE;
}

static VOID
LeaveFolder(PCWSTR Previous)
{
    ok(SetCurrentDirectoryW(Previous), "cannot restore '%ls': %lu\n", Previous, GetLastError());
}

static VOID
CheckCurrentFolder(PCWSTR Expected)
{
    WCHAR Current[MAX_PATH];

    if (GetCurrentDirectoryW(ARRAYSIZE(Current), Current))
        ok(!wcscmp(Current, Expected), "caller folder is '%ls', expected '%ls'\n", Current, Expected);
    else
        ok(FALSE, "cannot query the caller folder: %lu\n", GetLastError());
}

static VOID
CheckFailedFolderEntry(PCWSTR Folder, PCWSTR Original)
{
    WCHAR Missing[MAX_PATH], Previous[MAX_PATH];
    BOOL Entered;

    _snwprintf(Missing, ARRAYSIZE(Missing), L"%ls\\missing", Folder);
    Missing[ARRAYSIZE(Missing) - 1] = UNICODE_NULL;
    Entered = EnterFolderQuiet(Missing, Previous, ARRAYSIZE(Previous));
    ok(!Entered, "entered nonexistent '%ls'\n", Missing);
    if (Entered)
        LeaveFolder(Previous);
    CheckCurrentFolder(Original);
}

static VOID
TestSyntax(VOID)
{
    static const TOOL_TEST Tests[] =
    {
        { L"", 1, "", SYNTAX },
        { L"a", 1, "", SYNTAX },
        { L"/z", 1, "", SYNTAX },
        { L"a b c", 1, "", "ERROR: Invalid syntax. Default option is not allowed more than '2' time(s).\r\n" HINT },
        { L"a b /z", 1, "", "ERROR: Invalid syntax. Default option is not allowed more than '2' time(s).\r\n" HINT },
        { L"\"\" b", 1, "", "ERROR: The environmental variable name cannot be empty.\r\n" },
        { L"a=b c", 1, "", "ERROR: The name of an environment variable cannot include an equal sign (=).\r\n" },
        { L"a b /s", 1, "", "ERROR: Invalid syntax. Value expected for '/s'.\r\n" HINT },
        { L"a b /S \"\"", 1, "", "ERROR: Value for '/S' option cannot be empty.\r\n" HINT },
        { L"a b /u me", 1, "", "ERROR: Invalid syntax. Username specified without specifying system name.\r\n" },
        { L"a b /p x", 1, "", "ERROR: Invalid syntax. Password specified without specifying user name.\r\n" },
        { L"a b /m /m", 1, "", "ERROR: Invalid syntax. '/m' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"a b /k HKCU\\a\\b", 1, "", SYNTAX },
        { L"a /k HKCU\\a\\b /f in.txt /x", 1, "", SYNTAX },
        { L"a /f in.txt", 1, "", SYNTAX },
        { L"a /f in.txt /x", 1, "", SYNTAX },
        { L"/f in.txt /x /a 0,0", 1, "", SYNTAX },
        { L"a /f in.txt /a 0,0 x", 1, "", SYNTAX },
        { L"a /f in.txt /r 0,1", 1, "", SYNTAX },
        { L"a b /x", 1, "", SYNTAX },
        { L"a b /d ,", 1, "", SYNTAX },
        { L"/? x", 1, "", SYNTAX },
        { L"x /?", 1, "", SYNTAX },
    };
    DWORD Result;

    CheckTool(L"setx", Tests, ARRAYSIZE(Tests));
    Result = RunTool(L"setx", L"/?", NULL);
    ok(Result == 0, "got %ld\n", Result);
    ok(strstr(Output, "SETX [/S ") != NULL, "got '%.60s'\n", Output);
    ok(!Errors[0], "got '%s'\n", Errors);
}

static VOID
TestValues(VOID)
{
    static const struct
    {
        PCWSTR Argument;
        DWORD Type;
        PCWSTR Value;
    } Tests[] =
    {
        { L"hello", REG_SZ, L"hello" },
        { L"\"a b\"", REG_SZ, L"a b" },
        { L"\"\"", REG_SZ, L"" },
        { L"/z", REG_SZ, L"/z" },
        { L"5%", REG_SZ, L"5%" },
        { L"%%", REG_SZ, L"%%" },
        { L"%PATH%;x", REG_EXPAND_SZ, L"%PATH%;x" },
        { L"a%b%c", REG_EXPAND_SZ, L"a%b%c" },
        { L"~TEMP~", REG_EXPAND_SZ, L"%TEMP%" },
        { L"~a", REG_SZ, L"~a" },
    };
    WNDCLASSW Class = { 0 };
    WCHAR Arguments[1400], Long[1101];
    DWORD Result;
    ULONG Index;
    HWND Window;
    MSG Message;

    Class.lpfnWndProc = WindowProcedure;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"setx test";
    RegisterClassW(&Class);
    Window = CreateWindowW(Class.lpszClassName, NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "got %lu\n", GetLastError());
    if (Window)
    {
        PROCESS_INFORMATION Process;
        STARTUPINFOW Startup = { sizeof(Startup) };

        GetSystemDirectoryW(Arguments, MAX_PATH);
        wcscat(Arguments, L"\\setx.exe ");
        wcscat(Arguments, TestVariable);
        wcscat(Arguments, L" seen");
        Result = CreateProcessW(NULL, Arguments, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
        ok(Result, "got %lu\n", GetLastError());
        if (Result)
        {
            while (MsgWaitForMultipleObjects(1, &Process.hProcess, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            {
                while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                    DispatchMessageW(&Message);
            }
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
        ok(ChangeCount == 1, "windows were told %lu times\n", ChangeCount);
        DestroyWindow(Window);
        CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"seen");
    }

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls %ls", TestVariable, Tests[Index].Argument);
        Result = RunTool(L"setx", Arguments, NULL);
        ok(Result == 0, "%ls returned %ld\n", Tests[Index].Argument, Result);
        ok(!Errors[0], "%ls reported '%s'\n", Tests[Index].Argument, Errors);
        if (IsEnglish())
            ok(!strcmp(Output, "\r\n" SAVED), "%ls wrote '%s'\n", Tests[Index].Argument, Output);
        CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, Tests[Index].Type, Tests[Index].Value);
    }

    Result = RunVariableTool(L" everyone /m");
    ok(Result == 0, "got %ld\n", Result);
    CheckValue(HKEY_LOCAL_MACHINE, MACHINE_ENVIRONMENT, TestVariable, REG_SZ, L"everyone");

    for (Index = 0; Index < ARRAYSIZE(Long) - 1; ++Index)
        Long[Index] = L'x';
    Long[Index] = 0;
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls %ls", TestVariable, Long);
    Result = RunTool(L"setx", Arguments, NULL);
    ok(Result == 0, "got %ld\n", Result);
    if (IsEnglish())
    {
        ok(!strcmp(Output, "\r\n" SAVED), "got '%s'\n", Output);
        ok(!strcmp(Errors, "\r\nWARNING: The data being saved is truncated to 1024 characters.\r\n"), "got '%s'\n", Errors);
    }
    Long[1024] = 0;
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, Long);
}

static VOID
TestRegistry(VOID)
{
    static const TOOL_TEST Failures[] =
    {
        { L"%ls /k \"HKCU\\" TEST_KEY L"\\binary\"", 1, "", "ERROR: Only REG_DWORD, REG_EXPAND_SZ, REG_SZ, REG_MULTI_SZ are supported.\r\n" },
        { L"%ls /k \"HKCU\\" TEST_KEY L"\\none\"", 1, "", "ERROR: The system cannot find the path specified.\r\n" },
        { L"%ls /k \"HKCU\\" TEST_KEY L" none\\none\"", 1, "", "ERROR: The system cannot find the path specified.\r\n" },
        { L"%ls /k HKLM", 1, "", "ERROR: The system cannot find the path specified.\r\n" },
        { L"%ls /k bad\\a\\b", 1, "", "ERROR: Invalid Hive specified. Valid values are HKEY_LOCAL_MACHINE(or HKLM) or HKEY_CURRENT_USER(or HKCU).\r\n" },
        { L"%ls /k \"\"", 1, "", "ERROR: Value for '/k' option cannot be empty.\r\n" HINT },
    };
    static const struct
    {
        PCWSTR Name;
        DWORD Type;
        const VOID *Data;
        DWORD Size;
        PCWSTR Value;
        PCSTR Output;
        DWORD StoredType;
    } Tests[] =
    {
        { L"dword", REG_DWORD, "\xFA\xFF\xFF\xFF", 4, L"4294967290", "\r\nExtracted value: \"4294967290\".\r\n" SAVED, REG_SZ },
        { L"text", REG_SZ, L"plain text", sizeof(L"plain text"), L"plain text", "\r\nExtracted value: \"plain text\".\r\n" SAVED, REG_SZ },
        { L"expand", REG_EXPAND_SZ, L"%TEMP%\\x", sizeof(L"%TEMP%\\x"), L"%TEMP%\\x", "\r\nExtracted value: \"%TEMP%\\x\".\r\n" SAVED, REG_EXPAND_SZ },
        { L"list", REG_MULTI_SZ, L"one\0two\0", sizeof(L"one\0two\0"), L"one;two", "\r\nExtracted value: \"one;two\".\r\n" SAVED, REG_SZ },
    };
    static const PCWSTR Hives[] = { L"HKCU", L"HKEY_CURRENT_USER", L"hkcu" };
    WCHAR Arguments[256];
    DWORD Result;
    ULONG Index, Hive;
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "got %ld\n", Error);
    RegSetValueExW(Key, L"binary", 0, REG_BINARY, (const BYTE *)"\1\2", 2);
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
        RegSetValueExW(Key, Tests[Index].Name, 0, Tests[Index].Type, Tests[Index].Data, Tests[Index].Size);
    RegCloseKey(Key);

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        for (Hive = 0; Hive < ARRAYSIZE(Hives); ++Hive)
        {
            _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls /k \"%ls\\" TEST_KEY L"\\%ls\"", TestVariable, Hives[Hive], Tests[Index].Name);
            Result = RunTool(L"setx", Arguments, NULL);
            ok(Result == 0, "%ls returned %ld\n", Arguments, Result);
            if (IsEnglish())
                ok(!strcmp(Output, Tests[Index].Output), "%ls wrote '%s'\n", Arguments, Output);
            CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, Tests[Index].StoredType, Tests[Index].Value);
        }
    }
    CheckVariableTool(Failures, ARRAYSIZE(Failures));
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
}

static VOID
TestFile(VOID)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/f in.txt /x", 0, "\r\n(0,0 one,two;three)(0,1 four)\r\n\r\n(2,0 lead)(2,1 tab)\r\n(3,0 three)(3,1 last)\r\n", "" },
        { L"/f in.txt /x /d \",;\"", 0, "\r\n(0,0 one)(0,1 two)(0,2 three)(0,3 four)\r\n\r\n(2,0 lead)(2,1 tab)\r\n(3,0 three)(3,1 last)\r\n", "" },
        { L"/f in.txt /x /d abcdefghijk", 0, "\r\n(0,0 on)(0,1 ,two;t)(0,2 r)(0,3 our)\r\n\r\n(2,0 l)(2,1 t)\r\n(3,0 t)(3,1 r)(3,2 l)(3,3 st)\r\n", "" },
        { L"/f in.txt /x /d abcdefghijkl", 1, "", "ERROR: Too many delimiters specified (abcdefghijkl) ! - Maximum is 15.\r\n" },
        { L"/f empty.txt /x", 0, "\r\n", "" },
        { L"/f none.txt /x", 1, "", "ERROR: Cannot open text file \"none.txt\".\r\n" },
        { L"%ls /f in.txt /a 9,9", 1, "", "ERROR: Coordinates (9,9) do not exist.\r\n" },
        { L"%ls /f in.txt /a 1,0", 1, "", "ERROR: Coordinates (1,0) do not exist.\r\n" },
        { L"%ls /f in.txt /a 0", 1, "", "ERROR: Invalid Coordinates Specified.\r\n" },
        { L"%ls /f in.txt /a -1,0", 1, "", "ERROR: Absolute coordinates cannot be negative.\r\n" },
        { L"%ls /f in.txt /a x,y", 1, "", "ERROR: Invalid characters used as coordinates \"x,y\".\r\n" },
        { L"%ls /f in.txt /a \"0, 1\"", 1, "", "ERROR: Invalid characters used as coordinates \"0, 1\".\r\n" },
        { L"%ls /f in.txt /a 0,1,2", 1, "", "ERROR: Invalid characters used as coordinates \"0,1,2\".\r\n" },
        { L"%ls /f in.txt /r 0,1 thr", 1, "", "ERROR: Coordinates (0,1) do not exist or specified text not found.\r\n" },
        { L"%ls /f in.txt /r 0,-1 three", 1, "", "ERROR: Coordinates (0,-1) do not exist or specified text not found.\r\n" },
    };
    static const struct
    {
        PCWSTR Arguments;
        PCWSTR Value;
        PCSTR Output;
    } Values[] =
    {
        { L"/a 0,1", L"four", "\r\nExtracted value: four.\r\n\r\n" SAVED },
        { L"/a 0,1 /d ,", L"two;three", "\r\nExtracted value: two;three.\r\n\r\n" SAVED },
        { L"/r 0,1 three", L"last", "\r\nExtracted value: last.\r\n\r\n" SAVED },
        { L"/r 0,0 three", L"three", "\r\nExtracted value: three.\r\n\r\n" SAVED },
        { L"/r -1,0 three", L"lead", "\r\nExtracted value: lead.\r\n\r\n" SAVED },
        { L"/r 1,-1 tab", L"three", "\r\nExtracted value: three.\r\n\r\n" SAVED },
    };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Original[MAX_PATH], Arguments[256];
    DWORD Result;
    ULONG Index;

    if (!GetCurrentDirectoryW(ARRAYSIZE(Original), Original))
    {
        ok(FALSE, "cannot record the caller folder: %lu\n", GetLastError());
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"in.txt", "one,two;three four\r\n\r\n  lead\ttab\r\nthree last\r\n");
    CreateTestFile(Folder, L"empty.txt", "");
    CheckFailedFolderEntry(Folder, Original);
    if (!EnterFolder(Folder, Previous, ARRAYSIZE(Previous)))
    {
        DeleteTestFolder(Folder);
        return;
    }
    CheckVariableTool(Tests, ARRAYSIZE(Tests));
    for (Index = 0; Index < ARRAYSIZE(Values); ++Index)
    {
        _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls /f in.txt %ls", TestVariable, Values[Index].Arguments);
        Result = RunTool(L"setx", Arguments, NULL);
        ok(Result == 0, "%ls returned %ld\n", Arguments, Result);
        if (IsEnglish())
            ok(!strcmp(Output, Values[Index].Output), "%ls wrote '%s'\n", Arguments, Output);
        CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, Values[Index].Value);
    }
    LeaveFolder(Previous);
    CheckCurrentFolder(Original);
    DeleteTestFolder(Folder);
}

static VOID
TestLocalSystem(VOID)
{
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1], Arguments[128];
    DWORD Size = ARRAYSIZE(Name), Result;

    GetComputerNameW(Name, &Size);
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls here /s %ls /u me /p x", TestVariable, Name);
    Result = RunTool(L"setx", Arguments, NULL);
    ok(Result == 0, "got %ld\n", Result);
    if (IsEnglish())
    {
        ok(!strcmp(Output, "\r\n" SAVED), "got '%s'\n", Output);
        ok(!strcmp(Errors, "\r\nWARNING: User credentials cannot be used for local connections.\r\n"), "got '%s'\n", Errors);
    }
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"here");
}

static VOID
TestSetx(VOID)
{
    TestSyntax();
    TestValues();
    TestRegistry();
    TestFile();
    TestLocalSystem();
}

START_TEST(setx)
{
    if (!UseTestVariable())
        return;
    TestSetx();
    CleanupTestVariable();
}

static VOID
CheckFileCases(const TOOL_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const TOOL_TEST *Test = &Tests[Index];
        DWORD Result = RunTool(L"setx", Test->Arguments, NULL);
        size_t Length = strlen(Test->Output);

        ok(Result == Test->Result, "%lu: setx returned %lu, expected %lu\n", Index, Result, Test->Result);
        ok(OutputLength == Length, "%lu: output length %lu, expected %Iu\n", Index, OutputLength, Length);
        ok(OutputLength == Length && !memcmp(Output, Test->Output, Length), "%lu: output '%s'\n", Index, Output);
        if (IsEnglish())
            ok(!strcmp(Errors, Test->Errors), "%lu: errors '%s'\n", Index, Errors);
    }
}

static VOID
TestFileDelimiters(VOID)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/f items.txt /x", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /x /d \"\"", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /x /d:", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /d \"\" /x", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /x /d \" \"", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /x /d ,", 0, "\r\n(0,0 one)(0,1 two)(0,2 three)\r\n", "" },
        { L"/f items.txt /x /d ,,", 0, "\r\n(0,0 one)(0,1 two)(0,2 three)\r\n", "" },
        { L"/f items.txt /x /d", 1, "", "ERROR: Invalid syntax. Value expected for '/d'.\r\n" HINT },
        { L"/f items.txt /x /d aaaaaaaaaaa", 0, "\r\n(0,0 one,two)(0,1 three)\r\n", "" },
        { L"/f items.txt /x /d aaaaaaaaaaaa", 1, "", "ERROR: Too many delimiters specified (aaaaaaaaaaaa) ! - Maximum is 15.\r\n" },
    };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Original[MAX_PATH];
    CHAR Sentinel[16];
    DWORD Result;

    if (!GetCurrentDirectoryW(ARRAYSIZE(Original), Original))
    {
        ok(FALSE, "cannot record the caller folder: %lu\n", GetLastError());
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"items.txt", "one,two three\r\n");

    ok(GetFileAttributesW(L"items.txt") == INVALID_FILE_ATTRIBUTES,
       "items.txt already exists in the caller folder\n");
    if (GetFileAttributesW(L"items.txt") != INVALID_FILE_ATTRIBUTES)
    {
        DeleteTestFolder(Folder);
        return;
    }
    if (!CreateFileBytes(NULL, L"items.txt", (const BYTE *)"caller", 6))
    {
        DeleteTestFolder(Folder);
        return;
    }
    CheckFailedFolderEntry(Folder, Original);
    if (!EnterFolder(Folder, Previous, ARRAYSIZE(Previous)))
    {
        DeleteFileW(L"items.txt");
        DeleteTestFolder(Folder);
        return;
    }
    CheckFileCases(Tests, ARRAYSIZE(Tests));

    Result = RunVariableTool(L" /f items.txt /a 0,0 /d \"\"");
    ok(Result == 0, "empty delimiter extraction returned %lu\n", Result);
    if (IsEnglish())
    {
        ok(!strcmp(Output, "\r\nExtracted value: one,two.\r\n\r\n" SAVED), "output '%s'\n", Output);
        ok(!Errors[0], "errors '%s'\n", Errors);
    }
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"one,two");
    CheckFailureKeepsVariable(L" /f items.txt /a 9,9", 1);
    LeaveFolder(Previous);
    CheckCurrentFolder(Original);
    ok(ReadBytes(L"items.txt", Sentinel, sizeof(Sentinel)) == 6 && !memcmp(Sentinel, "caller", 6),
       "test writes changed caller items.txt to '%s'\n", Sentinel);
    DeleteFileW(L"items.txt");
    DeleteTestFolder(Folder);
}

START_TEST(setx_file_delimiters)
{
    if (!UseTestVariable())
        return;
    TestFileDelimiters();
    CleanupTestVariable();
}

static BOOL
CreateFileBytes(PCWSTR Folder, PCWSTR Name, const BYTE *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;
    BOOL Made;

    if (Folder)
        _snwprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Name);
    else
        _snwprintf(Path, ARRAYSIZE(Path), L"%ls", Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    Made = File != INVALID_HANDLE_VALUE && WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    if (File != INVALID_HANDLE_VALUE)
        Made = CloseHandle(File) && Made;
    ok(Made, "cannot write %ls: %lu\n", Name, GetLastError());
    return Made;
}

static VOID
TestFileEncoding(VOID)
{
    static const BYTE Utf8[] = { 0xef, 0xbb, 0xbf, 'a', ' ', 'b', '\r', '\n', 'c', ' ', 'd' };
    static const BYTE Utf16Le[] = { 0xff, 0xfe, 'a', 0, ' ', 0, 'b', 0, '\r', 0, '\n', 0, 'c', 0, ' ', 0, 'd', 0 };
    static const BYTE Utf16Be[] = { 0xfe, 0xff, 0, 'a', 0, ' ', 0, 'b', 0, '\r', 0, '\n', 0, 'c', 0, ' ', 0, 'd' };
    static const BYTE Utf16NoBom[] = { 'a', 0, ' ', 0, 'b', 0, '\r', 0, '\n', 0, 'c', 0, ' ', 0, 'd', 0 };
    static const TOOL_TEST Cases[] =
    {
        { L"/f plain.txt /x", 0, "\r\n(0,0 a)(0,1 b)\r\n(1,0 c)(1,1 d)\r\n", "" },
        { L"/f u16n.txt /x", 0, "\r\n(0,0 a)\r\n\r\n", "" },
    };
    static const TOOL_TEST Encoded[] =
    {
        { L"/f u8.txt /x", 0, "\r\n(0,0 \x8b\xaf\xa8" "a)(0,1 b)\r\n(1,0 c)(1,1 d)\r\n", "" },
        { L"/f u16le.txt /x", 0, "\r\n(0,0 \x98_a)\r\n\r\n", "" },
        { L"/f u16be.txt /x", 0, "\r\n(0,0 _\x98)\r\n\r\n", "" },
        { L"/f u8empty.txt /x", 0, "\r\n(0,0 \x8b\xaf\xa8)\r\n", "" },
        { L"/f u16empty.txt /x", 0, "\r\n(0,0 \x98_)\r\n", "" },
        { L"/f ansi.txt /x", 0, "\r\n(0,0 caf\x82)(0,1 na\x8b" "ve)\r\n", "" },
    };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Original[MAX_PATH];
    DWORD Result;

    if (!GetCurrentDirectoryW(ARRAYSIZE(Original), Original))
    {
        ok(FALSE, "cannot record the caller folder: %lu\n", GetLastError());
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"plain.txt", "a b\r\nc d");
    CreateTestFile(Folder, L"ansi.txt", "caf\xe9 na\xefve\r\n");
    if (!CreateFileBytes(Folder, L"u8.txt", Utf8, sizeof(Utf8)) ||
        !CreateFileBytes(Folder, L"u16le.txt", Utf16Le, sizeof(Utf16Le)) ||
        !CreateFileBytes(Folder, L"u16be.txt", Utf16Be, sizeof(Utf16Be)) ||
        !CreateFileBytes(Folder, L"u16n.txt", Utf16NoBom, sizeof(Utf16NoBom)) ||
        !CreateFileBytes(Folder, L"u8empty.txt", Utf8, 3) ||
        !CreateFileBytes(Folder, L"u16empty.txt", Utf16Le, 2))
    {
        DeleteTestFolder(Folder);
        return;
    }

    CheckFailedFolderEntry(Folder, Original);
    if (!EnterFolder(Folder, Previous, ARRAYSIZE(Previous)))
    {
        DeleteTestFolder(Folder);
        return;
    }
    CheckFileCases(Cases, ARRAYSIZE(Cases));
    if (GetACP() == 1252 && GetOEMCP() == 437)
    {
        CheckFileCases(Encoded, ARRAYSIZE(Encoded));
        Result = RunVariableTool(L" /f u8.txt /a 0,0");
        ok(Result == 0, "encoded extraction returned %lu\n", Result);
        if (IsEnglish())
        {
            ok(!strcmp(Output, "\r\nExtracted value: \x8b\xaf\xa8" "a.\r\n\r\n" SAVED), "output '%s'\n", Output);
            ok(!Errors[0], "errors '%s'\n", Errors);
        }
        CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"\x00ef\x00bb\x00bf" L"a");
    }
    else
        skip("encoded output fixtures require ANSI code page 1252 and OEM code page 437\n");

    CheckFailureKeepsVariable(L" /f missing.txt /a 0,0", 1);
    LeaveFolder(Previous);
    CheckCurrentFolder(Original);
    DeleteTestFolder(Folder);
}

START_TEST(setx_file_encoding)
{
    if (!UseTestVariable())
        return;
    TestFileEncoding();
    CleanupTestVariable();
}

static VOID
TestFileEof(VOID)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/f dosend.txt /x", 0, "\r\n(0,0 first)(0,1 row)\r\n", "" },
        { L"/f dosmid.txt /x", 0, "\r\n(0,0 one)\r\n", "" },
        { L"/f dosonly.txt /x", 0, "\r\n", "" },
        { L"/f dosfinal.txt /x", 0, "\r\n(0,0 one)(0,1 two)\r\n", "" },
        { L"/f plain.txt /x", 0, "\r\n(0,0 first)(0,1 row)\r\n(1,0 second)(1,1 row)\r\n", "" },
    };
    WCHAR Folder[MAX_PATH], Previous[MAX_PATH], Original[MAX_PATH];
    DWORD Result;

    if (!GetCurrentDirectoryW(ARRAYSIZE(Original), Original))
    {
        ok(FALSE, "cannot record the caller folder: %lu\n", GetLastError());
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"dosend.txt", "first row\r\n\x1a" "second row\r\n");
    CreateTestFile(Folder, L"dosmid.txt", "one\x1a" "two three\r\nlast row\r\n");
    CreateTestFile(Folder, L"dosonly.txt", "\x1a");
    CreateTestFile(Folder, L"dosfinal.txt", "one two\x1a");
    CreateTestFile(Folder, L"plain.txt", "first row\r\nsecond row\r\n");
    CheckFailedFolderEntry(Folder, Original);
    if (!EnterFolder(Folder, Previous, ARRAYSIZE(Previous)))
    {
        DeleteTestFolder(Folder);
        return;
    }
    CheckFileCases(Tests, ARRAYSIZE(Tests));

    Result = RunVariableTool(L" /f dosmid.txt /a 0,0");
    ok(Result == 0, "DOS EOF extraction returned %lu\n", Result);
    if (IsEnglish())
    {
        ok(!strcmp(Output, "\r\nExtracted value: one.\r\n\r\n" SAVED), "output '%s'\n", Output);
        ok(!Errors[0], "errors '%s'\n", Errors);
    }
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"one");

    SetVariableSentinel();
    Result = RunVariableTool(L" /f dosend.txt /a 1,0");
    ok(Result == 1, "row beyond DOS EOF returned %lu\n", Result);
    ok(!OutputLength, "output '%s'\n", Output);
    if (IsEnglish())
        ok(!strcmp(Errors, "ERROR: Coordinates (1,0) do not exist.\r\n"), "errors '%s'\n", Errors);
    CheckValue(HKEY_CURRENT_USER, L"Environment", TestVariable, REG_SZ, L"sentinel");

    LeaveFolder(Previous);
    CheckCurrentFolder(Original);
    DeleteTestFolder(Folder);
}

START_TEST(setx_file_eof)
{
    if (!UseTestVariable())
        return;
    TestFileEof();
    CleanupTestVariable();
}
