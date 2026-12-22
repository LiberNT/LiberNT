/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the subst command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

static WCHAR Folder[MAX_PATH];
static CHAR FolderA[MAX_PATH];
static WCHAR Drive[3], Other[3];
static WCHAR DriveTarget[2 * MAX_PATH], OtherTarget[2 * MAX_PATH];
static WCHAR Arguments[2 * MAX_PATH];
static CHAR Expected[4 * MAX_PATH];

static BOOL
IsMapped(PCWSTR Name)
{
    WCHAR Target[2 * MAX_PATH];

    return QueryDosDeviceW(Name, Target, ARRAYSIZE(Target)) != 0;
}

static VOID
RecordTarget(PCWSTR Name, BOOL WasMapped, PWSTR Target, DWORD Count)
{
    if (!IsMapped(Name))
        Target[0] = UNICODE_NULL;
    else if (!WasMapped && !QueryDosDeviceW(Name, Target, Count))
        Target[0] = UNICODE_NULL;
}

static VOID
Check(int Line, DWORD Result, PCSTR Text)
{
    const BOOL DriveMapped = IsMapped(Drive), OtherMapped = IsMapped(Other);
    DWORD Actual = RunTool(L"subst", Arguments, NULL);

    RecordTarget(Drive, DriveMapped, DriveTarget, ARRAYSIZE(DriveTarget));
    RecordTarget(Other, OtherMapped, OtherTarget, ARRAYSIZE(OtherTarget));
    ok(Actual == Result, "line %d: subst %ls returned %ld\n", Line, Arguments, Actual);
    ok(!Errors[0], "line %d: subst %ls reported '%s'\n", Line, Arguments, Errors);
    if (IsEnglish())
        ok(!strcmp(Output, Text), "line %d: subst %ls wrote '%s'\n", Line, Arguments, Output);
}

#define CHECK(Result, Text, ...)                                    \
    do                                                              \
    {                                                               \
        _snwprintf(Arguments, ARRAYSIZE(Arguments), __VA_ARGS__);   \
        Check(__LINE__, Result, Text);                              \
    } while (0)

static PCSTR
Text(PCSTR Format, ...)
{
    va_list List;

    va_start(List, Format);
    _vsnprintf(Expected, sizeof(Expected), Format, List);
    va_end(List);
    return Expected;
}

static VOID
CheckTarget(int Line, PCWSTR Name, PCWSTR Path)
{
    WCHAR Target[MAX_PATH + 8], Wanted[MAX_PATH + 8];
    DWORD Length;

    Length = QueryDosDeviceW(Name, Target, ARRAYSIZE(Target));
    if (Path == NULL)
    {
        ok(Length == 0, "line %d: %ls is still %ls\n", Line, Name, Target);
        return;
    }
    _snwprintf(Wanted, ARRAYSIZE(Wanted), L"\\??\\%ls", Path);
    ok(Length != 0 && !wcscmp(Target, Wanted), "line %d: %ls is %ls\n", Line, Name, Length ? Target : L"missing");
}

static BOOL
FindDrives(VOID)
{
    const DWORD Used = GetLogicalDrives();
    WCHAR Letter;

    for (Letter = L'Z'; Letter > L'D' && !Other[0]; Letter--)
    {
        if (Used & (1 << (Letter - L'A')))
            continue;
        if (Drive[0])
            swprintf(Other, ARRAYSIZE(Other), L"%lc:", Letter);
        else
            swprintf(Drive, ARRAYSIZE(Drive), L"%lc:", Letter);
    }
    return Other[0] != UNICODE_NULL;
}

static VOID
TestErrors(VOID)
{
    WCHAR System[MAX_PATH], SystemDrive[3];

    GetWindowsDirectoryW(System, ARRAYSIZE(System));
    swprintf(SystemDrive, ARRAYSIZE(SystemDrive), L"%lc:", System[0]);

    CHECK(1, Text("Path not found - %s\\missing\r\n", FolderA), L"%ls \"%ls\\missing\"", Drive, Folder);
    CHECK(1, Text("Path not found - %s\\file.txt\r\n", FolderA), L"%ls \"%ls\\file.txt\"", Drive, Folder);
    CHECK(1, "Path not found - \r\n", L"%ls \"\"", Drive);
    CHECK(1, "Path not found - \\\\localhost\\C$\r\n", L"%ls \\\\localhost\\C$", Drive);
    CHECK(1, Text("Invalid parameter - %ls\r\n", SystemDrive), L"%ls \"%ls\"", SystemDrive, Folder);
    CHECK(1, Text("Invalid parameter - %lc\r\n", Drive[0]), L"%lc \"%ls\"", Drive[0], Folder);
    CHECK(1, Text("Invalid parameter - %ls\r\n", Drive), L"%ls", Drive);
    CHECK(1, Text("Invalid parameter - %ls\\\r\n", Drive), L"%ls\\ \"%ls\"", Drive, Folder);
    CHECK(1, Text("Invalid parameter - S%ls\r\n", Drive), L"S%ls \"%ls\"", Drive, Folder);
    CHECK(1, "Incorrect number of parameters - extra\r\n", L"%ls \"%ls\" extra", Drive, Folder);
    CHECK(1, "Incorrect number of parameters - /D\r\n", L"%ls /D extra", Drive);
    CHECK(1, "Incorrect number of parameters - /D\r\n", L"%ls /D \"%ls\"", Drive, Folder);
    CHECK(1, Text("Invalid parameter - %ls\r\n", Drive), L"%ls /D", Drive);
    CHECK(1, Text("Invalid parameter - %ls\r\n", SystemDrive), L"%ls /D", SystemDrive);
    CHECK(1, Text("Invalid parameter - %lc\r\n", Drive[0]), L"%lc /D", Drive[0]);
    CHECK(1, "Invalid parameter - /D\r\n", L"/D");
    CHECK(1, "Invalid parameter - /x\r\n", L"%ls /x", Drive);
    CHECK(1, Text("Invalid parameter - %ls\r\n", SystemDrive), L"%ls %ls", Drive, SystemDrive);
    CHECK(1, "Invalid parameter - -?\r\n", L"-?");
    CheckTarget(__LINE__, Drive, NULL);
}

static VOID
TestSubstitute(VOID)
{
    WCHAR Path[MAX_PATH];

    CHECK(0, "", L"%ls \"%ls\"", Drive, Folder);
    CheckTarget(__LINE__, Drive, Folder);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\file.txt", Drive);
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "The file is not on the new drive: %lu\n", GetLastError());
    CHECK(1, "Drive already SUBSTed\r\n", L"%ls \"%ls\"", Drive, Folder);
    CHECK(0, "", L"%ls %ls\\", Other, Drive);
    CheckTarget(__LINE__, Other, Drive);
    CHECK(0, Text("%ls\\: => %ls\\\r\n%ls\\: => %s\r\n", Other, Drive, Drive, FolderA), L"");

    CHECK(0, "", L"%ls /D", Other);
    CheckTarget(__LINE__, Other, NULL);
    CHECK(0, Text("%ls\\: => %s\r\n", Drive, FolderA), L"");
    CHECK(0, "", L"/d %ls", Drive);
    CheckTarget(__LINE__, Drive, NULL);

    CHECK(0, "", L"%ls \\\\.\\%ls", Drive, Folder);
    CheckTarget(__LINE__, Drive, Folder);
    CHECK(0, "", L"%ls /D", Drive);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\", Folder);
    CHECK(0, "", L"%ls %ls", Drive, Path);
    CheckTarget(__LINE__, Drive, Path);
    CHECK(0, "", L"%ls /D", Drive);

    EnterTestFolder(Folder);
    CHECK(0, "", L"%ls .", Drive);
    LeaveTestFolder();
    CheckTarget(__LINE__, Drive, Folder);
    CHECK(0, "", L"%ls /D", Drive);
    CHECK(0, "", L"");
}

static VOID
RemoveMapping(PCWSTR Name, PWSTR Target)
{
    ok(!Target[0] ||
       DefineDosDeviceW(DDD_RAW_TARGET_PATH | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, Name, Target),
       "%ls is still %ls: error %lu\n", Name, Target, GetLastError());
    Target[0] = UNICODE_NULL;
}

static VOID
TestCleanup(VOID)
{
    WCHAR Newer[MAX_PATH], Target[MAX_PATH + 8];

    swprintf(Newer, ARRAYSIZE(Newer), L"%ls\\newer", Folder);
    swprintf(Target, ARRAYSIZE(Target), L"\\??\\%ls", Newer);
    CHECK(0, "", L"%ls \"%ls\"", Drive, Folder);
    ok(DefineDosDeviceW(DDD_RAW_TARGET_PATH, Drive, Target), "error %lu\n", GetLastError());
    RemoveMapping(Drive, DriveTarget);
    CheckTarget(__LINE__, Drive, Newer);
    RemoveMapping(Drive, Target);
    CheckTarget(__LINE__, Drive, NULL);
}

START_TEST(subst)
{
    DWORD Result;

    if (!FindDrives())
    {
        skip("No two unused drive letters\n");
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"file.txt", "x");
    WideCharToMultiByte(CP_OEMCP, 0, Folder, -1, FolderA, sizeof(FolderA), NULL, NULL);

    TestErrors();
    TestSubstitute();
    TestCleanup();
    Result = RunTool(L"subst", L"/?", NULL);
    ok(Result == 0, "The help returned %ld\n", Result);
    ok(OutputLength != 0, "There is no help\n");

    RemoveMapping(Other, OtherTarget);
    RemoveMapping(Drive, DriveTarget);
    DeleteTestFolder(Folder);
}
