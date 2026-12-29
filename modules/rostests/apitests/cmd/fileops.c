/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what cmd.exe reports for copy, move and mklink
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define FILEOPS_OUTPUT_SIZE 4096

static CHAR WorkDir[MAX_PATH];
static CHAR LogDir[MAX_PATH];
static BOOL ChildPending;

typedef struct _CMD_RESULT
{
    CHAR Out[FILEOPS_OUTPUT_SIZE];
    CHAR Err[FILEOPS_OUTPUT_SIZE];
    DWORD Exit;
} CMD_RESULT, *PCMD_RESULT;

static VOID
WriteText(PCSTR Name, PCSTR Text)
{
    CHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;

    StringCbPrintfA(Path, sizeof(Path), "%s\\%s", WorkDir, Name);
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(File, Text, lstrlenA(Text), &Written, NULL), "WriteFile(%s) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static VOID
MakeDir(PCSTR Name)
{
    CHAR Path[MAX_PATH];

    StringCbPrintfA(Path, sizeof(Path), "%s\\%s", WorkDir, Name);
    ok(CreateDirectoryA(Path, NULL), "CreateDirectoryA(%s) failed with %lu\n", Path, GetLastError());
}

static DWORD
Attributes(PCSTR Name)
{
    CHAR Path[MAX_PATH];

    StringCbPrintfA(Path, sizeof(Path), "%s\\%s", WorkDir, Name);
    return GetFileAttributesA(Path);
}

static BOOL
Exists(PCSTR Name)
{
    return Attributes(Name) != INVALID_FILE_ATTRIBUTES;
}

static VOID
ReadText(PCSTR Path, PSTR Buffer, DWORD Size)
{
    HANDLE File;
    DWORD Got = 0;

    Buffer[0] = ANSI_NULL;
    File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    if (ReadFile(File, Buffer, Size - 1, &Got, NULL))
        Buffer[Got] = ANSI_NULL;
    CloseHandle(File);
}

static VOID
RemoveTree(PCSTR Path)
{
    CHAR Pattern[MAX_PATH], Child[MAX_PATH];
    WIN32_FIND_DATAA Data;
    HANDLE Find;

    StringCbPrintfA(Pattern, sizeof(Pattern), "%s\\*", Path);
    Find = FindFirstFileA(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!strcmp(Data.cFileName, ".") || !strcmp(Data.cFileName, ".."))
                continue;
            if (FAILED(StringCbPrintfA(Child, sizeof(Child), "%s\\%s", Path, Data.cFileName)))
            {
                ok(FALSE, "Cannot construct a cleanup path in %s\n", Path);
                continue;
            }
            if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                SetFileAttributesA(Child, FILE_ATTRIBUTE_NORMAL);
            if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                DeleteFileA(Child);
            else if (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                RemoveDirectoryA(Child);
            else
                RemoveTree(Child);
        } while (FindNextFileA(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryA(Path);
}

static BOOL
RunCmd(PCSTR Command, PCSTR Input, PCMD_RESULT Result)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR System[MAX_PATH], CommandLine[MAX_PATH * 4], InPath[MAX_PATH], OutPath[MAX_PATH], ErrPath[MAX_PATH];
    HANDLE In, Out, Err;
    DWORD Written = 0;
    BOOL Created;
    DWORD Wait;

    Result->Out[0] = Result->Err[0] = ANSI_NULL;
    Result->Exit = 0xdeadbeef;
    StringCbPrintfA(InPath, sizeof(InPath), "%s\\in.txt", LogDir);
    StringCbPrintfA(OutPath, sizeof(OutPath), "%s\\out.txt", LogDir);
    StringCbPrintfA(ErrPath, sizeof(ErrPath), "%s\\err.txt", LogDir);

    In = CreateFileA(InPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, &Inherit, CREATE_ALWAYS, 0, NULL);
    Out = CreateFileA(OutPath, GENERIC_WRITE, FILE_SHARE_READ, &Inherit, CREATE_ALWAYS, 0, NULL);
    Err = CreateFileA(ErrPath, GENERIC_WRITE, FILE_SHARE_READ, &Inherit, CREATE_ALWAYS, 0, NULL);
    ok(In != INVALID_HANDLE_VALUE && Out != INVALID_HANDLE_VALUE && Err != INVALID_HANDLE_VALUE,
       "Cannot create the redirection files: %lu\n", GetLastError());
    if (In == INVALID_HANDLE_VALUE || Out == INVALID_HANDLE_VALUE || Err == INVALID_HANDLE_VALUE)
    {
        if (In != INVALID_HANDLE_VALUE)
            CloseHandle(In);
        if (Out != INVALID_HANDLE_VALUE)
            CloseHandle(Out);
        if (Err != INVALID_HANDLE_VALUE)
            CloseHandle(Err);
        return FALSE;
    }
    if (Input)
        WriteFile(In, Input, lstrlenA(Input), &Written, NULL);
    SetFilePointer(In, 0, NULL, FILE_BEGIN);

    GetSystemDirectoryA(System, sizeof(System));
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "\"%s\\cmd.exe\" /d /c %s", System, Command);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = In;
    Startup.hStdOutput = Out;
    Startup.hStdError = Err;
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, WorkDir, &Startup, &Process);
    ok(Created, "CreateProcessA(%s) failed with %lu\n", CommandLine, GetLastError());
    CloseHandle(In);
    CloseHandle(Out);
    CloseHandle(Err);
    if (!Created)
        return FALSE;

    Wait = WaitForSingleObject(Process.hProcess, 4000);
    ok(Wait == WAIT_OBJECT_0, "%s wait returned %lu\n", Command, Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        if (!TerminateProcess(Process.hProcess, MAXDWORD))
            ok(FALSE, "Cannot terminate %s: %lu\n", Command, GetLastError());
        ChildPending = WaitForSingleObject(Process.hProcess, 4000) != WAIT_OBJECT_0;
        ok(!ChildPending, "%s may still be using %s\n", Command, LogDir);
    }
    else
    {
        GetExitCodeProcess(Process.hProcess, &Result->Exit);
    }
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;

    ReadText(OutPath, Result->Out, sizeof(Result->Out));
    ReadText(ErrPath, Result->Err, sizeof(Result->Err));
    return TRUE;
}

#define CheckCmd(c, i, o, e, x) \
    do { if (!CheckCmd_(__LINE__, c, i, o, e, x)) { CleanupDirs(); return; } } while (0)
static BOOL
CheckCmd_(INT Line, PCSTR Command, PCSTR Input, PCSTR Out, PCSTR Err, DWORD Exit)
{
    CMD_RESULT Result;

    if (!RunCmd(Command, Input, &Result))
        return FALSE;
    ok_(__FILE__, Line)(!strcmp(Result.Out, Out), "%s: stdout %s, expected %s\n",
                        Command, wine_dbgstr_a(Result.Out), wine_dbgstr_a(Out));
    ok_(__FILE__, Line)(!strcmp(Result.Err, Err), "%s: stderr %s, expected %s\n",
                        Command, wine_dbgstr_a(Result.Err), wine_dbgstr_a(Err));
    ok_(__FILE__, Line)(Result.Exit == Exit, "%s: exit code %lu, expected %lu\n", Command, Result.Exit, Exit);
    return TRUE;
}

static BOOL
SetupDirs(PCSTR Name)
{
    CHAR Temp[MAX_PATH];
    DWORD Length, Attempt, Error;

    Length = GetTempPathA(sizeof(Temp), Temp);
    ok(Length != 0 && Length < sizeof(Temp), "GetTempPathA returned %lu\n", Length);
    if (Length == 0 || Length >= sizeof(Temp))
        return FALSE;
    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        if (FAILED(StringCbPrintfA(LogDir, sizeof(LogDir), "%scmdfo%lx%s-%lu", Temp, GetCurrentProcessId(), Name, Attempt)) ||
            FAILED(StringCbPrintfA(WorkDir, sizeof(WorkDir), "%s\\work", LogDir)) ||
            lstrlenA(WorkDir) + sizeof("\\ten\\t0.dat") > MAX_PATH)
        {
            ok(FALSE, "The temporary path is too long\n");
            return FALSE;
        }
        if (CreateDirectoryA(LogDir, NULL))
        {
            if (CreateDirectoryA(WorkDir, NULL))
            {
                ChildPending = FALSE;
                return TRUE;
            }
            ok(FALSE, "CreateDirectoryA(%s) failed with %lu\n", WorkDir, GetLastError());
            RemoveDirectoryA(LogDir);
            return FALSE;
        }
        Error = GetLastError();
        if (Error != ERROR_ALREADY_EXISTS)
            break;
    }
    ok(FALSE, "Cannot reserve %s: %lu\n", LogDir, Error);
    return FALSE;
}

static VOID
CleanupDirs(VOID)
{
    if (!ChildPending)
        RemoveTree(LogDir);
}

START_TEST(copy)
{
    CHAR Expected[(MAX_PATH + 16) * 11];
    ULONG Index;

    if (!SetupDirs("c"))
        return;

    WriteText("a.txt", "a\r\n");
    CheckCmd("copy a.txt b.txt", NULL, "        1 file(s) copied.\r\n", "", 0);
    ok(Exists("a.txt") && Exists("b.txt"), "copy a.txt b.txt did not copy\n");

    WriteText("x.log", "x\r\n");
    WriteText("y.log", "y\r\n");
    MakeDir("sub");
    CheckCmd("copy *.log sub", NULL, "x.log\r\ny.log\r\n        2 file(s) copied.\r\n", "", 0);
    ok(Exists("sub\\x.log") && Exists("sub\\y.log"), "copy *.log sub did not copy\n");

    MakeDir("dst");
    CheckCmd("copy sub\\*.log dst", NULL, "sub\\x.log\r\nsub\\y.log\r\n        2 file(s) copied.\r\n", "", 0);

    CheckCmd("copy a.txt+b.txt cat.txt", NULL, "a.txt\r\nb.txt\r\n        1 file(s) copied.\r\n", "", 0);

    CheckCmd("copy missing.txt z.txt", NULL, "The system cannot find the file specified.\r\n", "", 1);
    ok(!Exists("z.txt"), "copy of a missing file created z.txt\n");

    CheckCmd("copy a.txt a.txt", NULL, "The file cannot be copied onto itself.\r\n        0 file(s) copied.\r\n", "", 1);

    CheckCmd("copy a.txt nodir\\x.txt", NULL, "        0 file(s) copied.\r\n", "The system cannot find the path specified.\r\n", 1);

    CheckCmd("copy /-Y a.txt b.txt", "n\r\n", "Overwrite b.txt? (Yes/No/All): n\r\n        0 file(s) copied.\r\n", "", 0);
    CheckCmd("copy /-Y a.txt b.txt", "y\r\n", "Overwrite b.txt? (Yes/No/All): y\r\n        1 file(s) copied.\r\n", "", 0);
    CheckCmd("copy /-Y a.txt b.txt", "x\r\nn\r\n",
             "Overwrite b.txt? (Yes/No/All): x\r\nOverwrite b.txt? (Yes/No/All): n\r\n        0 file(s) copied.\r\n", "", 0);
    CheckCmd("copy /-Y a.txt b.txt", NULL, "Overwrite b.txt? (Yes/No/All): \r\n        0 file(s) copied.\r\n", "", 0);
    CheckCmd("copy a.txt b.txt", "n\r\n", "        1 file(s) copied.\r\n", "", 0);
    CheckCmd("copy /-Y *.log sub", "a\r\n", "x.log\r\nOverwrite sub\\x.log? (Yes/No/All): a\r\ny.log\r\n        2 file(s) copied.\r\n", "", 0);

    CheckCmd("copy /Y a.txt b.txt", NULL, "        1 file(s) copied.\r\n", "", 0);

    MakeDir("ten");
    for (Index = 0; Index < 10; Index++)
    {
        CHAR Name[16];

        StringCbPrintfA(Name, sizeof(Name), "t%lu.dat", Index);
        WriteText(Name, "t\r\n");
    }
    Expected[0] = ANSI_NULL;
    for (Index = 0; Index < 10; Index++)
    {
        CHAR Line[32];

        StringCbPrintfA(Line, sizeof(Line), "t%lu.dat\r\n", Index);
        StringCbCatA(Expected, sizeof(Expected), Line);
    }
    StringCbCatA(Expected, sizeof(Expected), "       10 file(s) copied.\r\n");
    CheckCmd("copy t*.dat ten", NULL, Expected, "", 0);

    CheckCmd("copy /-Y a.txt b.txt", "yes\r\n", "Overwrite b.txt? (Yes/No/All): yes\r\n        1 file(s) copied.\r\n", "", 0);
    CheckCmd("copy /-Y a.txt b.txt", "nope\r\n", "Overwrite b.txt? (Yes/No/All): nope\r\n        0 file(s) copied.\r\n", "", 0);
    CheckCmd("copy x.log", NULL, "The file cannot be copied onto itself.\r\n        0 file(s) copied.\r\n", "", 1);
    CheckCmd("copy *.log", NULL, "x.log\r\nThe file cannot be copied onto itself.\r\n        0 file(s) copied.\r\n", "", 1);
    CheckCmd("copy sub dst", NULL, "sub\\x.log\r\nsub\\y.log\r\n        2 file(s) copied.\r\n", "", 0);
    CheckCmd("copy sub one.txt", NULL, "sub\\x.log\r\nsub\\y.log\r\n        1 file(s) copied.\r\n", "", 0);
    StringCbPrintfA(Expected, sizeof(Expected), "Overwrite %s\\x.log? (Yes/No/All): n\r\n        0 file(s) copied.\r\n", WorkDir);
    CheckCmd("copy /-Y sub\\x.log", "n\r\n", Expected, "", 0);
    CheckCmd("copy /-Y sub\\x.log dst\\", "n\r\n", "Overwrite dst\\x.log? (Yes/No/All): n\r\n        0 file(s) copied.\r\n", "", 0);
    CheckCmd("copy missing*.txt z.txt", NULL, "missing*.txt \r\n        0 file(s) copied.\r\n", "The system cannot find the file specified.\r\n", 1);
    CheckCmd("copy missing*.txt sub", NULL, "missing*.txt \r\n        0 file(s) copied.\r\n", "The system cannot find the file specified.\r\n", 1);
    CheckCmd("copy missing*.txt", NULL, "missing*.txt \r\n        0 file(s) copied.\r\n", "The system cannot find the file specified.\r\n", 1);
    CheckCmd("copy /-Y *.log sub", "n\r\ny\r\n",
             "x.log\r\nOverwrite sub\\x.log? (Yes/No/All): n\r\ny.log\r\nOverwrite sub\\y.log? (Yes/No/All): y\r\n        1 file(s) copied.\r\n", "", 0);
    CheckCmd("copy a.txt+missing.txt cat2.txt", NULL, "a.txt\r\n        1 file(s) copied.\r\n", "", 0);
    CheckCmd("copy missing.txt+a.txt cat3.txt", NULL, "The system cannot find the file specified.\r\n", "", 1);
    ok(!Exists("cat3.txt"), "copy missing.txt+a.txt created cat3.txt\n");

    CleanupDirs();
}

START_TEST(move)
{
    CHAR Expected[(MAX_PATH + 16) * 11];
    ULONG Index;

    if (!SetupDirs("m"))
        return;

    WriteText("a.txt", "a\r\n");
    CheckCmd("move a.txt b.txt", NULL, "        1 file(s) moved.\r\n", "", 0);
    ok(!Exists("a.txt") && Exists("b.txt"), "move a.txt b.txt did not rename\n");

    MakeDir("sub");
    CheckCmd("move b.txt sub", NULL, "        1 file(s) moved.\r\n", "", 0);
    ok(!Exists("b.txt") && Exists("sub\\b.txt"), "move b.txt sub did not move\n");

    WriteText("x.log", "x\r\n");
    WriteText("y.log", "y\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "%s\\x.log\r\n%s\\y.log\r\n        2 file(s) moved.\r\n", WorkDir, WorkDir);
    CheckCmd("move *.log sub", NULL, Expected, "", 0);
    ok(!Exists("x.log") && Exists("sub\\x.log") && Exists("sub\\y.log"), "move *.log sub did not move\n");

    MakeDir("mvd");
    WriteText("mvd\\p.txt", "p\r\n");
    WriteText("mvd\\q.txt", "q\r\n");
    WriteText("p.txt", "p\r\n");
    WriteText("q.txt", "q\r\n");
    StringCbPrintfA(Expected, sizeof(Expected),
                    "Overwrite %s\\p.txt? (Yes/No/All): a\r\n%s\\mvd\\p.txt\r\n%s\\mvd\\q.txt\r\n        2 file(s) moved.\r\n",
                    WorkDir, WorkDir, WorkDir);
    CheckCmd("move /-Y mvd\\*.txt .", "a\r\n", Expected, "", 0);
    ok(!Exists("mvd\\p.txt") && !Exists("mvd\\q.txt"), "move /-Y answered all left files behind\n");
    WriteText("mvd\\p.txt", "p\r\n");
    WriteText("mvd\\q.txt", "q\r\n");
    StringCbPrintfA(Expected, sizeof(Expected),
                    "Overwrite %s\\p.txt? (Yes/No/All): n\r\nOverwrite %s\\q.txt? (Yes/No/All): y\r\n%s\\mvd\\q.txt\r\n        1 file(s) moved.\r\n",
                    WorkDir, WorkDir, WorkDir);
    CheckCmd("move /-Y mvd\\*.txt .", "n\r\ny\r\n", Expected, "", 0);
    ok(Exists("mvd\\p.txt") && !Exists("mvd\\q.txt"), "move /-Y answered no then yes moved the wrong files\n");

    MakeDir("d1");
    CheckCmd("move d1 d2", NULL, "        1 dir(s) moved.\r\n", "", 0);
    ok(!Exists("d1") && Exists("d2"), "move d1 d2 did not rename\n");

    CheckCmd("move missing.txt z.txt", NULL, "", "The system cannot find the file specified.\r\n", 1);
    CheckCmd("move *.none sub", NULL, "", "A duplicate file name exists, or the file\r\ncannot be found.\r\n", 1);

    WriteText("c.txt", "c\r\n");
    WriteText("e.txt", "e\r\n");
    CheckCmd("move /Y c.txt e.txt", NULL, "        1 file(s) moved.\r\n", "", 0);
    ok(!Exists("c.txt") && Exists("e.txt"), "move /Y c.txt e.txt did not replace\n");

    WriteText("c.txt", "c\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "Overwrite %s\\e.txt? (Yes/No/All): n\r\n        0 file(s) moved.\r\n", WorkDir);
    CheckCmd("move /-Y c.txt e.txt", "n\r\n", Expected, "", 0);
    ok(Exists("c.txt"), "move /-Y answered no moved c.txt\n");
    CheckCmd("move c.txt e.txt", "n\r\n", "        1 file(s) moved.\r\n", "", 0);
    ok(!Exists("c.txt") && Exists("e.txt"), "move c.txt e.txt did not replace\n");
    WriteText("c.txt", "c\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "Overwrite %s\\e.txt? (Yes/No/All): y\r\n        1 file(s) moved.\r\n", WorkDir);
    CheckCmd("move /-Y c.txt e.txt", "y\r\n", Expected, "", 0);
    ok(!Exists("c.txt") && Exists("e.txt"), "move /-Y answered yes did not move c.txt\n");
    WriteText("c.txt", "c\r\n");

    CheckCmd("move c.txt c.txt", NULL, "        1 file(s) moved.\r\n", "", 0);
    ok(Exists("c.txt"), "move c.txt c.txt lost the file\n");

    CheckCmd("move", NULL, "", "The syntax of the command is incorrect.\r\n", 1);

    WriteText("z1.txt", "z\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "%s\\z1.txt\r\n        1 file(s) moved.\r\n", WorkDir);
    CheckCmd("move z*.txt sub", NULL, Expected, "", 0);
    ok(!Exists("z1.txt") && Exists("sub\\z1.txt"), "move z*.txt sub did not move\n");

    MakeDir("d3");
    CheckCmd("move d3 sub", NULL, "        1 dir(s) moved.\r\n", "", 0);
    ok(!Exists("d3") && Exists("sub\\d3"), "move d3 sub did not move\n");

    MakeDir("dst");
    MakeDir("md");
    WriteText("mf.txt", "m\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "%s\\mf.txt\r\n        1 file(s) moved.\r\n", WorkDir);
    CheckCmd("move m* dst", NULL, Expected, "", 0);
    ok(Exists("md") && !Exists("mf.txt") && !Exists("dst\\md") && Exists("dst\\mf.txt"), "move m* dst moved the wrong entries\n");
    CheckCmd("move md* dst", NULL, "", "The filename, directory name, or volume label syntax is incorrect.\r\n", 1);
    ok(Exists("md") && !Exists("dst\\md"), "move md* dst moved a directory\n");

    WriteText("q1.q", "q\r\n");
    WriteText("q2.q", "q\r\n");
    CheckCmd("move *.q single.txt", NULL, "", "Cannot move multiple files to a single file.\r\n", 1);
    ok(Exists("q1.q") && Exists("q2.q") && !Exists("single.txt"), "move *.q single.txt moved files\n");

    CheckCmd("move c.txt nodir\\x.txt", NULL, "        0 file(s) moved.\r\n", "The system cannot find the path specified.\r\n", 1);
    ok(Exists("c.txt"), "the failed move lost c.txt\n");
    MakeDir("d5");
    CheckCmd("move d5 nodir\\d6", NULL, "        0 dir(s) moved.\r\n", "The system cannot find the path specified.\r\n", 1);
    ok(Exists("d5"), "the failed move lost d5\n");

    MakeDir("ten");
    for (Index = 0; Index < 10; Index++)
    {
        CHAR Name[16];

        StringCbPrintfA(Name, sizeof(Name), "t%lu.dat", Index);
        WriteText(Name, "t\r\n");
    }
    Expected[0] = ANSI_NULL;
    for (Index = 0; Index < 10; Index++)
    {
        CHAR Line[MAX_PATH + 16];

        StringCbPrintfA(Line, sizeof(Line), "%s\\t%lu.dat\r\n", WorkDir, Index);
        StringCbCatA(Expected, sizeof(Expected), Line);
    }
    StringCbCatA(Expected, sizeof(Expected), "       10 file(s) moved.\r\n");
    CheckCmd("move t*.dat ten", NULL, Expected, "", 0);

    CleanupDirs();
}

static BOOL
CheckMklinkUsage(PCSTR Command, BOOL SyntaxError)
{
    static const CHAR Syntax[] = "The syntax of the command is incorrect.\r\n";
    static const CHAR Usage[] = "MKLINK [[/D] | [/H] | [/J]] Link Target\r\n";
    CMD_RESULT Result;
    BOOL Directory = FALSE, HardLink = FALSE, Junction = FALSE;
    PSTR Line;

    if (!RunCmd(Command, NULL, &Result))
        return FALSE;
    ok(Result.Exit == 1, "%s: exit code %lu\n", Command, Result.Exit);
    ok(!Result.Out[0], "%s: unexpected stdout %s\n", Command, wine_dbgstr_a(Result.Out));
    ok((strncmp(Result.Err, Syntax, sizeof(Syntax) - 1) == 0) == SyntaxError,
       "%s: unexpected error prefix %s\n", Command, wine_dbgstr_a(Result.Err));
    ok(strstr(Result.Err, Usage) != NULL, "%s: missing usage in stderr %s\n", Command, wine_dbgstr_a(Result.Err));

    for (Line = strtok(Result.Err, "\r\n"); Line; Line = strtok(NULL, "\r\n"))
    {
        Line += strspn(Line, " \t");
        if (*Line != '/' || !Line[1] || (Line[2] != ' ' && Line[2] != '\t'))
            continue;
        _strlwr(Line);
        if (Line[1] == 'd')
            Directory = strstr(Line, "directory symbolic link") != NULL;
        else if (Line[1] == 'h')
            HardLink = strstr(Line, "hard link") != NULL;
        else if (Line[1] == 'j')
            Junction = strstr(Line, "directory junction") != NULL;
    }
    ok(Directory, "%s: missing /D description on stderr\n", Command);
    ok(HardLink, "%s: missing /H description on stderr\n", Command);
    ok(Junction, "%s: missing /J description on stderr\n", Command);
    return TRUE;
}

START_TEST(mklink)
{
    if (!SetupDirs("k"))
        return;

    WriteText("a.txt", "a\r\n");
    MakeDir("src");
    CheckCmd("mklink /h hl.txt a.txt", NULL, "Hardlink created for hl.txt <<===>> a.txt\r\n", "", 0);
    ok(Exists("hl.txt"), "mklink /h created no link\n");
    CheckCmd("mklink /j src elsewhere", NULL, "", "Cannot create a file when that file already exists.\r\n", 1);
    ok(Attributes("src") != INVALID_FILE_ATTRIBUTES && (Attributes("src") & FILE_ATTRIBUTE_DIRECTORY) &&
       !(Attributes("src") & FILE_ATTRIBUTE_REPARSE_POINT), "mklink /j replaced the existing directory\n");
    CheckCmd("mklink /j absent\\new src", NULL, "", "The system cannot find the path specified.\r\n", 1);
    ok(!Exists("absent"), "mklink /j created the missing parent\n");
    CheckCmd("mklink /j jdir src", NULL, "Junction created for jdir <<===>> src\r\n", "", 0);
    ok(Attributes("jdir") != INVALID_FILE_ATTRIBUTES && (Attributes("jdir") & FILE_ATTRIBUTE_REPARSE_POINT),
       "mklink /j created no junction\n");
    CheckCmd("mklink sl.txt a.txt", NULL, "symbolic link created for sl.txt <<===>> a.txt\r\n", "", 0);
    ok(Attributes("sl.txt") != INVALID_FILE_ATTRIBUTES && (Attributes("sl.txt") & FILE_ATTRIBUTE_REPARSE_POINT),
       "mklink created no symbolic link\n");
    CheckCmd("mklink /d sd src", NULL, "symbolic link created for sd <<===>> src\r\n", "", 0);
    ok(Attributes("sd") != INVALID_FILE_ATTRIBUTES && (Attributes("sd") & FILE_ATTRIBUTE_DIRECTORY),
       "mklink /d created no directory link\n");

    CheckCmd("mklink /h hl.txt a.txt", NULL, "", "Cannot create a file when that file already exists.\r\n", 1);
    CheckCmd("mklink /h h2.txt missing.txt", NULL, "", "The system cannot find the file specified.\r\n", 1);
    if (!CheckMklinkUsage("mklink", FALSE) || !CheckMklinkUsage("mklink one.txt", TRUE))
    {
        CleanupDirs();
        return;
    }
    CheckCmd("mklink \"s p.txt\" a.txt", NULL, "symbolic link created for s p.txt <<===>> a.txt\r\n", "", 0);
    CheckCmd("mklink /j jx nowhere", NULL, "Junction created for jx <<===>> nowhere\r\n", "", 0);
    CheckCmd("mklink /H /D hd.txt a.txt", NULL, "Hardlink created for hd.txt <<===>> a.txt\r\n", "", 0);
    CheckCmd("mklink one.txt two.txt three.txt", NULL, "", "The syntax of the command is incorrect.\r\n", 1);
    CheckCmd("mklink /z x.txt a.txt", NULL, "", "Invalid switch - \"z\".\r\n", 1);

    CleanupDirs();
}

START_TEST(setp)
{
    if (!SetupDirs("p"))
        return;

    CheckCmd("set /p LAP=", NULL, "", "", 1);
    CheckCmd("set /p LAP=Prompt", "", "Prompt", "", 1);
    CheckCmd("set /p LAP=Prompt", "\r\n", "Prompt", "", 1);
    CheckCmd("set /p \"LAP=Prompt \"", "\r\n", "Prompt ", "", 1);
    CheckCmd("set /p LAP=Prompt<nul", "ignored\r\n", "Prompt", "", 1);
    CheckCmd("set /p LAP=Prompt", "answer\r\n", "Prompt", "", 0);
    CheckCmd("set /p LAP=Prompt", "answer", "Prompt", "", 0);
    CheckCmd("set /p LAP=Prompt", "  \r\n", "Prompt", "", 0);
    CheckCmd("set /p LAP=  \"ABC\"", "answer\r\n", "ABC", "", 0);
    CheckCmd("set /p LAP=  \"ABC\"", "\r\n", "ABC", "", 1);
    CheckCmd("set /p LAP=\"ABC\"", "answer\r\n", "ABC", "", 0);
    CheckCmd("set /p LAP=\t\"ABC\"", "answer\r\n", "ABC", "", 0);
    CheckCmd("set /p LAP=\" ABC\"", "answer\r\n", "ABC", "", 0);
    CheckCmd("set /p =Prompt", "answer\r\n", "Prompt", "", 1);
    CheckCmd("set /p =", "answer\r\n", "", "", 1);
    CheckCmd("set LAP=seed&set /p LAP=Prompt&set LAP", "\r\n", "PromptLAP=seed\r\n", "", 0);
    CheckCmd("set LAP=seed&set /p LAP=Prompt&set LAP", NULL, "PromptLAP=seed\r\n", "", 0);
    CheckCmd("set LAP=seed&set /p LAP=Prompt&set LAP", "answer\r\n", "PromptLAP=answer\r\n", "", 0);
    CheckCmd("set LAP=seed&set /p LAP=Prompt&set LAP", "  \r\n", "PromptLAP=  \r\n", "", 0);
    CleanupDirs();
}

START_TEST(movevolume)
{
    static const CHAR Contents[] = "moved across volumes\r\n";
    CHAR Root[4], SourceRoot[4], Target[MAX_PATH], File[MAX_PATH], Command[MAX_PATH], Buffer[64];
    DWORD SourceSerial, TargetSerial, Length;

    Length = GetEnvironmentVariableA("CMD_APITEST_MOVE_DRIVE", Root, sizeof(Root));
    if (!Length)
    {
        skip("Set CMD_APITEST_MOVE_DRIVE to a disposable second drive such as X:\\\n");
        return;
    }
    if (Length != 3 || Root[0] < 'A' || Root[0] > 'Z' || Root[1] != ':' || Root[2] != '\\')
    {
        ok(FALSE, "Expected an absolute drive root\n");
        return;
    }
    if (!SetupDirs("v"))
        return;

    StringCbCopyNA(SourceRoot, sizeof(SourceRoot), WorkDir, 3);
    if (!GetVolumeInformationA(SourceRoot, NULL, 0, &SourceSerial, NULL, NULL, NULL, 0) ||
        !GetVolumeInformationA(Root, NULL, 0, &TargetSerial, NULL, NULL, NULL, 0) ||
        SourceSerial == TargetSerial)
    {
        ok(FALSE, "The fixture needs two distinct volumes\n");
        CleanupDirs();
        return;
    }
    StringCbPrintfA(Target, sizeof(Target), "%scmdmv%lx", Root, GetCurrentProcessId());
    if (!CreateDirectoryA(Target, NULL))
    {
        ok(FALSE, "Cannot reserve %s: %lu\n", Target, GetLastError());
        CleanupDirs();
        return;
    }
    StringCbPrintfA(File, sizeof(File), "%s\\new.txt", Target);
    StringCbPrintfA(Command, sizeof(Command), "move old.txt %s", File);
    WriteText("old.txt", Contents);
    if (CheckCmd_(__LINE__, Command, NULL, "        1 file(s) moved.\r\n", "", 0))
    {
        ok(!Exists("old.txt"), "Source still exists\n");
        ReadText(File, Buffer, sizeof(Buffer));
        ok(!strcmp(Buffer, Contents), "Unexpected destination contents %s\n", wine_dbgstr_a(Buffer));
    }
    if (!ChildPending)
    {
        if (!DeleteFileA(File))
            ok(GetLastError() == ERROR_FILE_NOT_FOUND, "Cannot remove %s: %lu\n", File, GetLastError());
        ok(RemoveDirectoryA(Target), "Cannot remove %s: %lu\n", Target, GetLastError());
    }
    CleanupDirs();
}

START_TEST(typecmd)
{
    static const PCSTR HelpRequests[] =
    {
        "type /?", "type/?", "type /?x", "type / ?", "type x /?", "type a/?"
    };
    static const CHAR EnglishTypeHelp[] =
        "Displays the contents of a text file or files.\r\n\r\nTYPE [drive:][path]filename\r\n";
    static const CHAR EnglishSyntax[] = "The syntax of the command is incorrect.\r\n";
    static const CHAR NotFound[] = "The system cannot find the file specified.\r\n";
    static const struct
    {
        PCSTR Command;
        PCSTR Out;
        PCSTR Err;
        DWORD Exit;
    } BatchCases[] =
    {
        { "type /?", EnglishTypeHelp, "", 7 },
        { "type x /?", EnglishTypeHelp, "", 7 },
        { "type /x", "", EnglishSyntax, 0 },
        { "type /\"x/?\"", "", EnglishSyntax, 0 },
        { "type /\"x\" /?", EnglishTypeHelp, "", 7 },
        { "type \"/?\"", "", EnglishSyntax, 0 },
        { "type", "", EnglishSyntax, 0 },
        { "type missing.txt", "", NotFound, 0 },
        { "type a.txt", "alpha\r\n", "", 0 },
        { "type z*.txt", "", NotFound, 0 }
    };
    CHAR Batch[512];
    SIZE_T Index;
    CMD_RESULT TypeHelpControl, SyntaxControl;
    PCSTR ExpectedOut, ExpectedErr;

    if (!SetupDirs("ty"))
        return;

    WriteText("a.txt", "alpha\r\n");
    WriteText("b.txt", "beta\r\n");
    WriteText("a b.txt", "spaced\r\n");
    WriteText("empty.txt", "\r\n");
    MakeDir("sub");
    WriteText("sub\\c.txt", "gamma\r\n");
    WriteText("sub\\d.dat", "delta\r\n");

    if (!RunCmd("type /?", NULL, &TypeHelpControl) ||
        !RunCmd("type /x", NULL, &SyntaxControl))
    {
        CleanupDirs();
        return;
    }
    ok(*TypeHelpControl.Out, "type /? printed no help\n");
    ok(!*TypeHelpControl.Err, "type /? wrote %s to stderr\n", TypeHelpControl.Err);
    ok(TypeHelpControl.Exit == 1, "type /? returned %lu\n", TypeHelpControl.Exit);
    ok(!*SyntaxControl.Out, "type /x printed %s\n", SyntaxControl.Out);
    ok(*SyntaxControl.Err, "type /x wrote no error\n");
    ok(SyntaxControl.Exit == 1, "type /x returned %lu\n", SyntaxControl.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strcmp(TypeHelpControl.Out, EnglishTypeHelp), "type /? printed %s\n", TypeHelpControl.Out);
        ok(!strcmp(SyntaxControl.Err, EnglishSyntax), "type /x printed %s\n", SyntaxControl.Err);
    }

    CheckCmd("type", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type missing.txt", NULL, "", NotFound, 1);
    CheckCmd("type .", NULL, "", "Access is denied.\r\n", 1);
    CheckCmd("type sub", NULL, "", "Access is denied.\r\n", 1);

    CheckCmd("type a.txt", NULL, "alpha\r\n", "", 0);
    CheckCmd("type \"a b.txt\"", NULL, "spaced\r\n", "", 0);
    CheckCmd("type a.txt b.txt", NULL, "alpha\r\nbeta\r\n",
             "\r\na.txt\r\n\r\n\r\n\r\nb.txt\r\n\r\n\r\n", 0);
    CheckCmd("type b.txt a.txt", NULL, "beta\r\nalpha\r\n",
             "\r\nb.txt\r\n\r\n\r\n\r\na.txt\r\n\r\n\r\n", 0);
    CheckCmd("type *.txt", NULL, "spaced\r\nalpha\r\nbeta\r\n\r\n",
             "\r\na b.txt\r\n\r\n\r\n\r\na.txt\r\n\r\n\r\n\r\nb.txt\r\n\r\n\r\n\r\nempty.txt\r\n\r\n\r\n", 0);
    CheckCmd("type a*.txt", NULL, "spaced\r\nalpha\r\n",
             "\r\na b.txt\r\n\r\n\r\n\r\na.txt\r\n\r\n\r\n", 0);
    CheckCmd("type missing.txt a.txt", NULL, "alpha\r\n", "The system cannot find the file specified.\r\nError occurred while processing: missing.txt.\r\n\r\na.txt\r\n\r\n\r\n", 1);
    CheckCmd("type a.txt missing.txt", NULL, "alpha\r\n", "\r\na.txt\r\n\r\n\r\nThe system cannot find the file specified.\r\nError occurred while processing: missing.txt.\r\n", 1);
    CheckCmd("type /x a.txt", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type a.txt /x", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type /? a.txt", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type a.txt /?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type / /?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type ,/?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type ;/?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type =/?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type \"x\" /?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type /\"x/?\"", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type /\"x\" /?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type a/??", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type /q?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type /??", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type //??", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type \"a/?\"", NULL, "", "The system cannot find the path specified.\r\n", 1);
    CheckCmd("type \"x/?\"", NULL, "", "The system cannot find the path specified.\r\n", 1);
    CheckCmd("type \"\"", NULL, "", "The system cannot find the path specified.\r\n", 1);
    CheckCmd("type a.txt / ?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type a.txt//?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type a.txt/?x", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type sub\\c.txt/?", NULL, TypeHelpControl.Out, "", 1);
    CheckCmd("type z*.txt", NULL, "", NotFound, 1);
    CheckCmd("type sub\\*.txt", NULL, "gamma\r\n", "\r\nsub\\c.txt\r\n\r\n\r\n", 0);
    CheckCmd("type sub\\*.dat", NULL, "delta\r\n", "\r\nsub\\d.dat\r\n\r\n\r\n", 0);
    CheckCmd("type sub\\z*.txt", NULL, "", NotFound, 1);

    CheckCmd("type /x", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type /", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type //?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("type \"/?\"", NULL, "", SyntaxControl.Err, 1);

    for (Index = 0; Index < ARRAYSIZE(HelpRequests); ++Index)
        CheckCmd(HelpRequests[Index], NULL, TypeHelpControl.Out, "", 1);

    for (Index = 0; Index < ARRAYSIZE(BatchCases); ++Index)
    {
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n",
                        BatchCases[Index].Command);
        WriteText("typestat.cmd", Batch);
        ExpectedOut = BatchCases[Index].Out == EnglishTypeHelp ? TypeHelpControl.Out : BatchCases[Index].Out;
        ExpectedErr = BatchCases[Index].Err == EnglishSyntax ? SyntaxControl.Err : BatchCases[Index].Err;
        CheckCmd("typestat.cmd", NULL, ExpectedOut, ExpectedErr, BatchCases[Index].Exit);
    }
    CleanupDirs();
}
