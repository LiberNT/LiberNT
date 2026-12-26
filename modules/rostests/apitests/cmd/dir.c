/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the volume header, totals and no-match message of DIR against Windows 11
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <strsafe.h>
#include <stdio.h>

static DWORD LastExit;

static char *
RunCmd(PCWSTR Cmd, PCWSTR Arguments, BOOL Stderr)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Line[1024];
    HANDLE Read, Write, Null;
    static char Output[16384];
    DWORD Total = 0, Got, Wait;
    BOOL Queried;

    Output[0] = 0;
    LastExit = 0;
    if (!CreatePipe(&Read, &Write, &Inherit, 0))
        return Output;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Null = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = NULL;
    Startup.hStdOutput = Stderr ? Null : Write;
    Startup.hStdError = Stderr ? Write : Null;
    StringCchPrintfW(Line, ARRAYSIZE(Line), L"\"%s\" /c %s", Cmd, Arguments);
    if (CreateProcessW(Cmd, Line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Write);
        Write = NULL;
        while (Total < sizeof(Output) - 1 && ReadFile(Read, Output + Total, sizeof(Output) - 1 - Total, &Got, NULL) && Got)
            Total += Got;
        Wait = WaitForSingleObject(Process.hProcess, 10000);
        ok(Wait == WAIT_OBJECT_0, "cmd.exe did not exit within 10 s, wait result %lu\n", Wait);
        Queried = GetExitCodeProcess(Process.hProcess, &LastExit);
        ok(Queried, "GetExitCodeProcess failed, error %lu\n", GetLastError());
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
    }
    Output[Total] = 0;
    if (Write)
        CloseHandle(Write);
    CloseHandle(Read);
    CloseHandle(Null);
    return Output;
}

static const char *
FindLine(const char *Text, const char *Prefix)
{
    const char *Line = Text;

    while (Line && *Line)
    {
        if (!strncmp(Line, Prefix, strlen(Prefix)))
            return Line;
        Line = strchr(Line, '\n');
        if (Line)
            Line++;
    }
    return NULL;
}

static size_t
LineLength(const char *Line)
{
    return strcspn(Line, "\r\n");
}

static void
CheckTotal(int Caller, const char *Output, const char *Label, size_t Gap, const char *Unit)
{
    const char *Line = FindLine(Output, Label), *Number;
    size_t Spaces, Digits, Expected;

    ok(Line != NULL, "Line %d: no \"%s\" line in:\n%s\n", Caller, Label, Output);
    if (Line == NULL)
        return;
    Spaces = strspn(Line + strlen(Label), " ");
    Number = Line + strlen(Label) + Spaces;
    Digits = strspn(Number, "0123456789,");
    Expected = Gap + (Digits < 14 ? 14 - Digits : 0);
    ok(Digits > 0 && Spaces == Expected && !strncmp(Number + Digits, Unit, strlen(Unit)) &&
       Number + Digits + strlen(Unit) == Line + LineLength(Line),
       "Line %d: \"%.*s\" has %lu spaces before a %lu-character number, expected %lu\n", Caller,
       (int)LineLength(Line), Line, (unsigned long)Spaces, (unsigned long)Digits, (unsigned long)Expected);
}

static BOOL
CreateTestDirectory(PCWSTR Root, PWSTR Dir)
{
    DWORD ProcessId = GetCurrentProcessId(), Index;

    for (Index = 0; Index < 16; Index++)
    {
        if (FAILED(StringCchPrintfW(Dir, MAX_PATH, L"%sdirtest919-%lu-%lu", Root, ProcessId, Index)))
            return FALSE;
        if (CreateDirectoryW(Dir, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    return FALSE;
}

static BOOL
CreateSparseFile(PCWSTR File)
{
    FILE_END_OF_FILE_INFO End;
    DWORD Returned;
    HANDLE Handle;
    BOOL Done;

    Handle = CreateFileW(File, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = DeviceIoControl(Handle, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Returned, NULL);
    End.EndOfFile.QuadPart = 200000000000LL;
    if (Done)
        Done = SetFileInformationByHandle(Handle, FileEndOfFileInfo, &End, sizeof(End));
    CloseHandle(Handle);
    if (!Done)
        ok(DeleteFileW(File), "Cannot delete %ls, error %lu\n", File, GetLastError());
    return Done;
}

static void
TestLargeTotal(PCWSTR Cmd, PCWSTR Dir)
{
    WCHAR Arguments[MAX_PATH + 32];
    const char *Word, *Line;
    char *Output, Label[64];

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir \"%s\"", Dir);
    Output = RunCmd(Cmd, Arguments, FALSE);
    CheckTotal(__LINE__, Output, "               1 File(s)", 1, " bytes");
    ok(strstr(Output, " 200,000,000,000 bytes\r\n") != NULL, "no 200 GB total in:\n%s\n", Output);
    Word = strstr(Output, " Dir(s)");
    ok(Word != NULL, "no directory total in:\n%s\n", Output);
    if (Word == NULL)
        return;
    Line = Word;
    while (Line > Output && Line[-1] != '\n')
        Line--;
    StringCchPrintfA(Label, ARRAYSIZE(Label), "%.*s", (int)(Word - Line + 7), Line);
    trace("%ls: %.*s\n", Dir, (int)LineLength(Line), Line);
    CheckTotal(__LINE__, Output, Label, 2, " bytes free");
}

static void
CheckRecursiveTotals(PCWSTR Cmd, PCWSTR Dir)
{
    static const char FileTotal[] = "               1 File(s)              3 bytes\r\n";
    WCHAR Arguments[MAX_PATH + 32];
    const char *Header, *Line;
    char *Output;
    size_t Length;
    BOOL Matches;

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir /s \"%s\"", Dir);
    Output = RunCmd(Cmd, Arguments, FALSE);
    Header = strstr(Output, "\r\n\r\n     Total Files Listed:\r\n");
    ok(Header != NULL, "no \"Total Files Listed:\" header after a blank line in:\n%s\n", Output);
    if (Header == NULL)
        return;
    Line = Header + 4 + strlen("     Total Files Listed:\r\n");
    Matches = !strncmp(Line, FileTotal, sizeof(FileTotal) - 1);
    ok(Matches, "file total: \"%.*s\"\n", (int)LineLength(Line), Line);
    if (!Matches)
        return;
    CheckTotal(__LINE__, Line, "               1 File(s)", 1, " bytes");
    Line += sizeof(FileTotal) - 1;
    CheckTotal(__LINE__, Line, "               5 Dir(s)", 2, " bytes free");
    Length = LineLength(Line);
    ok(!strcmp(Line + Length, "\r\n"), "after the totals: \"%s\"\n", Line + Length);
}

static void
TestRecursiveTotals(PCWSTR Cmd, PCWSTR Dir)
{
    WCHAR Sub[MAX_PATH], File[MAX_PATH];
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Created, Done;

    StringCchPrintfW(Sub, ARRAYSIZE(Sub), L"%s\\sub", Dir);
    StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\abc.txt", Sub);
    Created = CreateDirectoryW(Sub, NULL);
    ok(Created, "Cannot create %ls, error %lu\n", Sub, GetLastError());
    if (!Created)
        return;
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Cannot create %ls, error %lu\n", File, GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        Done = WriteFile(Handle, "abc", 3, &Written, NULL);
        ok(Done && Written == 3, "WriteFile wrote %lu of 3 bytes, error %lu\n", Written, GetLastError());
        CloseHandle(Handle);
        if (Done && Written == 3)
            CheckRecursiveTotals(Cmd, Dir);
        ok(DeleteFileW(File), "Cannot delete %ls, error %lu\n", File, GetLastError());
    }
    ok(RemoveDirectoryW(Sub), "Cannot remove %ls, error %lu\n", Sub, GetLastError());
}

static void
TestLargeTotals(PCWSTR Cmd)
{
    WCHAR Root[] = L"A:\\", Dir[MAX_PATH], File[MAX_PATH];
    DWORD Drives = GetLogicalDrives();
    int Volumes = 0;

    for (; Root[0] <= L'Z'; Root[0]++)
    {
        if (!(Drives & (1 << (Root[0] - L'A'))) || GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        if (!CreateTestDirectory(Root, Dir))
            continue;
        StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\sparse.bin", Dir);
        if (CreateSparseFile(File))
        {
            BOOL Created = CreateSparseFile(File);
            DWORD Error = GetLastError();

            ok(!Created && Error == ERROR_FILE_EXISTS, "Recreating %ls returned %d, error %lu\n", File, Created, Error);
            TestLargeTotal(Cmd, Dir);
            ok(DeleteFileW(File), "Cannot delete %ls, error %lu\n", File, GetLastError());
            Volumes++;
        }
        ok(RemoveDirectoryW(Dir), "Cannot remove %ls, error %lu\n", Dir, GetLastError());
    }
    if (Volumes == 0)
        skip("No volume takes a 200 GB sparse file\n");
}

static void
TestMissingVolume(PCWSTR Cmd, PCWSTR WorkingDir)
{
    WCHAR Root[] = L"Z:\\", Arguments[MAX_PATH + 32];
    char Expected[1024], DirA[MAX_PATH], *Output;
    DWORD Error = 0, Length = 0;
    BOOL Found = FALSE;

    for (Root[0] = L'Z'; Root[0] >= L'L'; Root[0]--)
    {
        if (GetDriveTypeW(Root) != DRIVE_NO_ROOT_DIR)
            continue;
        if (GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NULL, 0))
            continue;
        Error = GetLastError();
        Found = TRUE;
        break;
    }
    if (!Found)
    {
        skip("No drive letter without a mounted volume\n");
        return;
    }

    /* Windows 11 measures on this host: dir on such a letter writes nothing
     * on stdout, returns 1, and its stderr is the system message of the error
     * a volume query reports, in the OEM encoding the console uses. Compute
     * the message at runtime so the check holds in any locale. */
    Length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM, NULL, Error, 0,
                            Expected, ARRAYSIZE(Expected) - 1, NULL);
    ok(Length > 0, "FormatMessageA for error %lu returned %lu\n", Error, Length);
    Expected[Length] = 0;
    CharToOemBuffA(Expected, Expected, Length);

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir %c:", Root[0]);
    Output = RunCmd(Cmd, Arguments, FALSE);
    ok(Output[0] == 0, "dir on the missing volume %lc wrote on stdout: \"%s\"\n", Root[0], Output);
    ok(LastExit == 1, "dir on the missing volume %lc returned %lu, expected 1\n", Root[0], LastExit);
    Output = RunCmd(Cmd, Arguments, TRUE);
    ok(!strcmp(Output, Expected), "stderr mismatch: expected \"%s\", got \"%s\"\n", Expected, Output);

    /* The shared printer's second call site: vol on the same letter fails a
     * volume query too. Windows 11 measures: which system message its vol
     * prints depends on the inherited std handles, so pin the shape of the
     * shared output instead: one message line with a single trailing newline,
     * never the doubled newline nor an empty line of its own. */
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"vol %c:", Root[0]);
    Output = RunCmd(Cmd, Arguments, TRUE);
    Length = (DWORD)strlen(Output);
    ok(Length > 2 && strncmp(Output, "\r\n", 2) &&
       !strncmp(Output + Length - 2, "\r\n", 2) &&
       (Length < 4 || strncmp(Output + Length - 4, "\r\n\r\n", 4)),
       "vol stderr is not one message line ending in a single newline: \"%s\"\n", Output);

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir \"%s\"", WorkingDir);
    Output = RunCmd(Cmd, Arguments, FALSE);
    CharToOemBuffW(WorkingDir, DirA, lstrlenW(WorkingDir) + 1);
    ok(strstr(Output, DirA) != NULL, "dir on a live volume did not list '%s':\n%s\n", DirA, Output);
    ok(LastExit == 0, "dir on a live volume returned %lu, expected 0\n", LastExit);
}

START_TEST(dir)
{
    WCHAR Cmd[MAX_PATH], Dir[MAX_PATH], Arguments[MAX_PATH + 32];
    WCHAR Public[] = L"C:\\Users\\Public\\";
    char Expected[MAX_PATH + 32], *Output;
    DWORD Length;

    Length = GetSystemDirectoryW(Cmd, ARRAYSIZE(Cmd));
    if (!Length || Length >= ARRAYSIZE(Cmd) || FAILED(StringCchCatW(Cmd, ARRAYSIZE(Cmd), L"\\cmd.exe")))
    {
        ok(0, "Cannot build the path to cmd.exe\n");
        return;
    }
    Public[0] = Cmd[0];
    if (!CreateTestDirectory(Public, Dir))
    {
        ok(0, "Cannot create a test directory in %ls, error %lu\n", Public, GetLastError());
        return;
    }

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir \"%s\"", Dir);
    Output = RunCmd(Cmd, Arguments, FALSE);
    ok(FindLine(Output, " Volume in drive ") != NULL, "no \" Volume in drive\" line in:\n%s\n", Output);
    ok(FindLine(Output, " Volume Serial Number is ") != NULL, "no \" Volume Serial Number is\" line\n");
    StringCchPrintfA(Expected, ARRAYSIZE(Expected), " Directory of %ls", Dir);
    ok(FindLine(Output, Expected) != NULL, "no \"%s\" line\n", Expected);
    CheckTotal(__LINE__, Output, "               0 File(s)", 1, " bytes");
    CheckTotal(__LINE__, Output, "               2 Dir(s)", 2, " bytes free");

    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"dir \"%s\\*.xyz\"", Dir);
    Output = RunCmd(Cmd, Arguments, TRUE);
    ok(!strcmp(Output, "File Not Found\r\n"), "no match, stderr: \"%s\"\n", Output);
    Output = RunCmd(Cmd, Arguments, FALSE);
    ok(FindLine(Output, Expected) != NULL, "no match, stdout has no \"%s\" line:\n%s\n", Expected, Output);
    ok(strstr(Output, "File(s)") == NULL, "no match, stdout has totals:\n%s\n", Output);

    TestMissingVolume(Cmd, Dir);
    TestRecursiveTotals(Cmd, Dir);
    TestLargeTotals(Cmd);

    ok(RemoveDirectoryW(Dir), "Cannot remove %ls, error %lu\n", Dir, GetLastError());
}
