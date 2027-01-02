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

START_TEST(clscmd)
{
    static const PCSTR Requests[] =
    {
        "cls /?", "cls/?", "cls /?x", "cls / ?",
        "cls /q /?", "cls x /?", "cls /,?", "cls /;?",
        "cls /=?", "cls\t/?", "cls /? /?", "cls a/?",
        "cls /\"x\" /?"
    };
    static const PCSTR Invalid[] =
    {
        "cls /x", "cls /", "cls \"/?\"", "cls //?",
        "cls / /?", "cls a/b", "cls /\"x/?\""
    };
    static const PCSTR BatchInvalid[] =
    {
        "cls /x", "cls /\"x/?\""
    };
    static const PCSTR Ordinary[] =
    {
        "cls", "cls x", "cls \"?\"", "cls hello world",
        "cls ;", "cls ,", "cls =", "cls \"\"",
        "cls  test  ", "cls a\"/?\"", "cls \"a b\""
    };
    static const CHAR EnglishSyntax[] = "The syntax of the command is incorrect.\r\n";
    CMD_RESULT Result, SyntaxControl, HelpControl;
    CHAR Batch[256];
    SIZE_T Index;

    if (!SetupDirs("c"))
        return;

    if (!RunCmd("cls /x", NULL, &SyntaxControl) ||
        !RunCmd("cls /?", NULL, &HelpControl))
    {
        CleanupDirs();
        return;
    }
    ok(!*SyntaxControl.Out, "cls /x printed %s\n", SyntaxControl.Out);
    ok(*SyntaxControl.Err, "cls /x wrote no error\n");
    ok(SyntaxControl.Exit == 1, "cls /x returned %lu\n", SyntaxControl.Exit);
    ok(*HelpControl.Out, "cls /? printed no help\n");
    ok(!*HelpControl.Err, "cls /? wrote %s to stderr\n", HelpControl.Err);
    ok(HelpControl.Exit == 1, "cls /? returned %lu\n", HelpControl.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strcmp(SyntaxControl.Err, EnglishSyntax), "cls /x printed %s\n", SyntaxControl.Err);
        ok(strstr(HelpControl.Out, "Clears the screen.") || strstr(HelpControl.Out, "CLS clears the console screen."),
           "cls /? printed %s\n", HelpControl.Out);
    }

    for (Index = 0; Index < ARRAYSIZE(Ordinary); ++Index)
        CheckCmd(Ordinary[Index], NULL, "\f", "", 0);
    for (Index = 0; Index < ARRAYSIZE(Invalid); ++Index)
        CheckCmd(Invalid[Index], NULL, "", SyntaxControl.Err, 1);

    WriteText("clear.cmd", "@echo off\r\ncmd /d /c exit 7\r\ncls\r\n"
              "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n");
    CheckCmd("clear.cmd", NULL, "\f", "", 7);
    for (Index = 0; Index < ARRAYSIZE(BatchInvalid); ++Index)
    {
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 1 if not errorlevel 2 exit /b 1\r\nexit /b 0\r\n", BatchInvalid[Index]);
        WriteText("clear.cmd", Batch);
        CheckCmd("clear.cmd", NULL, "", SyntaxControl.Err, 1);
    }

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        if (RunCmd(Requests[Index], NULL, &Result))
        {
            ok(*HelpControl.Out && strstr(Result.Out, HelpControl.Out) != NULL,
               "%s printed %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 1, "%s returned %lu\n", Requests[Index], Result.Exit);
        }
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n", Requests[Index]);
        WriteText("clear.cmd", Batch);
        if (RunCmd("clear.cmd", NULL, &Result))
        {
            ok(*HelpControl.Out && strstr(Result.Out, HelpControl.Out) != NULL,
               "%s in batch printed %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "%s in batch wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 7, "%s changed the previous status: %lu\n", Requests[Index], Result.Exit);
        }
    }
    CleanupDirs();
}

static BOOL
ReadConsoleColors(WORD *Colors)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Console;
    BOOL Result;

    Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (Console == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = GetConsoleScreenBufferInfo(Console, &Info);
    CloseHandle(Console);
    if (Result)
        *Colors = Info.wAttributes;
    return Result;
}

static VOID
WriteConsoleEnter(HANDLE ConsoleInput)
{
    INPUT_RECORD Records[2];
    DWORD Written = 0;

    memset(Records, 0, sizeof(Records));
    Records[0].EventType = KEY_EVENT;
    Records[0].Event.KeyEvent.bKeyDown = TRUE;
    Records[0].Event.KeyEvent.wRepeatCount = 1;
    Records[0].Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
    Records[0].Event.KeyEvent.wVirtualScanCode = 0x1c;
    Records[0].Event.KeyEvent.uChar.UnicodeChar = L'\r';
    Records[1] = Records[0];
    Records[1].Event.KeyEvent.bKeyDown = FALSE;
    WriteConsoleInputW(ConsoleInput, Records, ARRAYSIZE(Records), &Written);
}

static BOOL
RunCmdConsoleOut(PCSTR Command, PDWORD Exit)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR System[MAX_PATH], CommandLine[MAX_PATH * 4], InPath[MAX_PATH], Keys[256];
    HANDLE Input, Console, ConsoleInput;
    DWORD Wait, Written = 0, Elapsed;
    BOOL Created;

    *Exit = 0xdeadbeef;
    StringCbPrintfA(InPath, sizeof(InPath), "%s\\in-console.txt", LogDir);
    Input = CreateFileA(InPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, &Inherit, CREATE_ALWAYS, 0, NULL);
    if (Input != INVALID_HANDLE_VALUE)
    {
        memset(Keys, '\r', sizeof(Keys));
        WriteFile(Input, Keys, sizeof(Keys), &Written, NULL);
        SetFilePointer(Input, 0, NULL, FILE_BEGIN);
    }
    Console = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          &Inherit, OPEN_EXISTING, 0, NULL);
    ConsoleInput = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, 0, NULL);
    ok(Input != INVALID_HANDLE_VALUE && Console != INVALID_HANDLE_VALUE && ConsoleInput != INVALID_HANDLE_VALUE,
       "Cannot create console attribute handles: %lu\n", GetLastError());
    if (Input == INVALID_HANDLE_VALUE || Console == INVALID_HANDLE_VALUE || ConsoleInput == INVALID_HANDLE_VALUE)
    {
        if (Input != INVALID_HANDLE_VALUE)
            CloseHandle(Input);
        if (Console != INVALID_HANDLE_VALUE)
            CloseHandle(Console);
        if (ConsoleInput != INVALID_HANDLE_VALUE)
            CloseHandle(ConsoleInput);
        return FALSE;
    }

    GetSystemDirectoryA(System, sizeof(System));
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "\"%s\\cmd.exe\" /d /c %s", System, Command);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Input;
    Startup.hStdOutput = Console;
    Startup.hStdError = Console;
    Created = CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, WorkDir, &Startup, &Process);
    ok(Created, "CreateProcessA(%s) failed with %lu\n", CommandLine, GetLastError());
    CloseHandle(Input);
    CloseHandle(Console);
    if (!Created)
    {
        CloseHandle(ConsoleInput);
        return FALSE;
    }

    Wait = WAIT_TIMEOUT;
    for (Elapsed = 0; Wait == WAIT_TIMEOUT && Elapsed < 4000; Elapsed += 100)
    {
        WriteConsoleEnter(ConsoleInput);
        Wait = WaitForSingleObject(Process.hProcess, 100);
    }
    ok(Wait == WAIT_OBJECT_0, "%s console wait returned %lu\n", Command, Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, MAXDWORD);
        WaitForSingleObject(Process.hProcess, 4000);
    }
    else
    {
        GetExitCodeProcess(Process.hProcess, Exit);
    }
    FlushConsoleInputBuffer(ConsoleInput);
    CloseHandle(ConsoleInput);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return Wait == WAIT_OBJECT_0;
}

static VOID
CheckColorConsoleAttributes(PCSTR Command, DWORD ExpectedExit)
{
    WORD Before = 0, After = 0;
    DWORD Exit = 0xdeadbeef;
    BOOL HaveBefore, HaveAfter;

    HaveBefore = ReadConsoleColors(&Before);
    ok(HaveBefore, "Cannot read console attributes before %s: %lu\n", Command, GetLastError());
    if (!HaveBefore)
        return;
    if (RunCmdConsoleOut(Command, &Exit))
        ok(Exit == ExpectedExit, "%s returned %lu, expected %lu\n", Command, Exit, ExpectedExit);
    HaveAfter = ReadConsoleColors(&After);
    ok(HaveAfter, "Cannot read console attributes after %s: %lu\n", Command, GetLastError());
    if (HaveAfter)
        ok(After == Before, "%s changed console attributes from %x to %x\n", Command, Before, After);
}

static VOID
CheckColorUsage(PCSTR Command, DWORD Exit, PCSTR Usage)
{
    CMD_RESULT Result;
    CHAR Batch[256];

    if (RunCmd(Command, NULL, &Result))
    {
        ok(strstr(Result.Out, Usage) != NULL, "%s printed %s\n", Command, Result.Out);
        ok(!*Result.Err, "%s wrote %s to stderr\n", Command, Result.Err);
        ok(Result.Exit == Exit, "%s returned %lu\n", Command, Result.Exit);
    }
    StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\nif errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n",
                    Command);
    WriteText("color.cmd", Batch);
    if (RunCmd("color.cmd", NULL, &Result))
    {
        ok(strstr(Result.Out, Usage) != NULL, "%s in batch printed %s\n", Command, Result.Out);
        ok(Result.Exit == 7, "%s changed the previous status: %lu\n", Command, Result.Exit);
        ok(!*Result.Err, "%s in batch wrote %s to stderr\n", Command, Result.Err);
    }
}

START_TEST(colorcmd)
{
    CMD_RESULT Result, UsageControl;
    CHAR ColorCommand[16];
    WORD OriginalColors = 0, ChangedColors = 0, RestoredColors = 0, WantedColors;
    BOOL HaveOriginal;

    if (!SetupDirs("c"))
        return;

    if (!RunCmd("color /?", NULL, &UsageControl))
    {
        CleanupDirs();
        return;
    }
    ok(*UsageControl.Out, "color /? printed no usage\n");
    ok(!*UsageControl.Err, "color /? wrote %s to stderr\n", UsageControl.Err);
    ok(UsageControl.Exit == 1, "color /? returned %lu\n", UsageControl.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
        ok(strstr(UsageControl.Out, "COLOR [attr]") != NULL, "color /? printed %s\n", UsageControl.Out);

    HaveOriginal = ReadConsoleColors(&OriginalColors);
    ok(HaveOriginal, "Cannot read console attributes: %lu\n", GetLastError());
    if (HaveOriginal)
    {
        WantedColors = (OriginalColors & 0xff) == 0x1e ? 0x07 : 0x1e;
        StringCbPrintfA(ColorCommand, sizeof(ColorCommand), "color %02X", WantedColors);
        if (RunCmdConsoleOut(ColorCommand, &Result.Exit))
        {
            ok(Result.Exit == 0, "%s returned %lu\n", ColorCommand, Result.Exit);
            ok(ReadConsoleColors(&ChangedColors), "Cannot read the COLOR control result: %lu\n", GetLastError());
            ok((ChangedColors & 0xff) == WantedColors, "%s left attributes %x, expected %x\n",
               ColorCommand, ChangedColors, WantedColors);
        }
        StringCbPrintfA(ColorCommand, sizeof(ColorCommand), "color %02X", OriginalColors & 0xff);
        if (RunCmdConsoleOut(ColorCommand, &Result.Exit))
        {
            ok(Result.Exit == 0, "%s returned %lu\n", ColorCommand, Result.Exit);
            ok(ReadConsoleColors(&RestoredColors), "Cannot read the restored console attributes: %lu\n", GetLastError());
            ok((RestoredColors & 0xff) == (OriginalColors & 0xff), "%s left attributes %x, expected %x\n",
               ColorCommand, RestoredColors, OriginalColors);
        }
    }

    CheckCmd("color", NULL, "", "", 1);
    CheckCmd("color 0", NULL, "", "", 1);
    CheckCmd("color f", NULL, "", "", 1);
    CheckCmd("color 0A", NULL, "", "", 1);
    CheckCmd("color 1E", NULL, "", "", 1);
    CheckCmd("color 11", NULL, "", "", 1);
    CheckCmd("color ff", NULL, "", "", 1);
    CheckCmd("color 0f  ", NULL, "", "", 1);

    CheckColorUsage("color /?", 1, UsageControl.Out);
    CheckColorUsage("color/?", 1, UsageControl.Out);
    CheckColorUsage("color /?x", 1, UsageControl.Out);
    CheckColorUsage("color / ?", 1, UsageControl.Out);
    CheckColorUsage("color 0F /?", 1, UsageControl.Out);
    CheckColorUsage("color /q /?", 1, UsageControl.Out);
    CheckColorUsage("color / /?", 0, UsageControl.Out);
    CheckColorUsage("color //?", 0, UsageControl.Out);
    CheckColorUsage("color 1/?", 1, UsageControl.Out);
    CheckColorUsage("color /,?", 1, UsageControl.Out);
    CheckColorUsage("color /;?", 1, UsageControl.Out);
    CheckColorUsage("color /=?", 1, UsageControl.Out);
    CheckColorUsage("color /x", 0, UsageControl.Out);
    CheckColorUsage("color /\"x/?\"", 0, UsageControl.Out);
    CheckColorConsoleAttributes("color /\"x/?\"", 0);
    CheckColorUsage("color /\"x\" /?", 1, UsageControl.Out);
    CheckColorConsoleAttributes("color /\"x\" /?", 1);
    CheckColorUsage("color G", 0, UsageControl.Out);
    CheckColorUsage("color 1g", 0, UsageControl.Out);
    CheckColorUsage("color 0x", 0, UsageControl.Out);
    CheckColorUsage("color 0x1", 0, UsageControl.Out);
    CheckColorUsage("color 123", 0, UsageControl.Out);
    CheckColorUsage("color -1", 0, UsageControl.Out);
    CheckColorUsage("color +1", 0, UsageControl.Out);
    CheckColorUsage("color 1 2", 0, UsageControl.Out);
    CheckColorUsage("color 1,2", 0, UsageControl.Out);
    CheckColorUsage("color 1;2", 0, UsageControl.Out);
    CheckColorUsage("color 0F extra", 0, UsageControl.Out);
    CheckColorUsage("color \"07\"", 0, UsageControl.Out);
    CheckColorUsage("color \"\"", 0, UsageControl.Out);
    CheckColorUsage("color \"/?\"", 0, UsageControl.Out);
    CheckColorUsage("color ;", 0, UsageControl.Out);
    CheckColorUsage("color ,", 0, UsageControl.Out);
    CheckColorUsage("color =", 0, UsageControl.Out);
    CleanupDirs();
}

START_TEST(echocmd)
{
    static const PCSTR Requests[] = { "echo /?", "echo/?", "echo /?x", "echo / ?" };
    CMD_RESULT EchoOn, EchoOff, HelpControl, OtherHelp, Result;
    CHAR Batch[256];
    PCSTR Scan;
    SIZE_T Index, HelpLines = 0;
    BOOL English;

    if (!SetupDirs("e"))
        return;

    if (!RunCmd("echo", NULL, &EchoOn) || !RunCmd("echo off&echo", NULL, &EchoOff) ||
        !RunCmd("echo /?", NULL, &HelpControl) || !RunCmd("ver /?", NULL, &OtherHelp))
    {
        CleanupDirs();
        return;
    }

    ok(!*EchoOn.Err && EchoOn.Exit == 0, "echo control returned %lu, stderr %s\n", EchoOn.Exit, EchoOn.Err);
    ok(!*EchoOff.Err && EchoOff.Exit == 0, "echo off control returned %lu, stderr %s\n", EchoOff.Exit, EchoOff.Err);
    ok(*EchoOn.Out != ANSI_NULL && *EchoOff.Out != ANSI_NULL, "echo state controls are empty\n");
    ok(strcmp(EchoOn.Out, EchoOff.Out) != 0, "echo on and off state controls are identical: %s\n", EchoOn.Out);
    ok(!*HelpControl.Err && HelpControl.Exit == 1, "echo /? control returned %lu, stderr %s\n",
       HelpControl.Exit, HelpControl.Err);
    for (Scan = HelpControl.Out; *Scan; ++Scan)
    {
        if (*Scan == '\n')
            ++HelpLines;
    }
    ok(HelpLines >= 2, "echo /? control is not command help: %s\n", HelpControl.Out);
    ok(strcmp(HelpControl.Out, OtherHelp.Out) != 0, "echo and ver printed the same help: %s\n", HelpControl.Out);

    English = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    if (English)
    {
        ok(!strcmp(EchoOn.Out, "ECHO is on.\r\n"), "echo control printed %s\n", EchoOn.Out);
        ok(!strcmp(EchoOff.Out, "ECHO is off.\r\n"), "echo off control printed %s\n", EchoOff.Out);
        ok(strstr(HelpControl.Out, "ECHO [ON | OFF]") || strstr(HelpControl.Out, "ECHO <string> displays"),
           "echo /? control printed %s\n", HelpControl.Out);
    }

    CheckCmd("echo", NULL, EchoOn.Out, "", 0);
    CheckCmd("echo  ", NULL, EchoOn.Out, "", 0);
    CheckCmd("echo off&echo", NULL, EchoOff.Out, "", 0);
    CheckCmd("echo off&echo on&echo", NULL, EchoOn.Out, "", 0);
    CheckCmd("echo  text  ", NULL, " text  \r\n", "", 0);
    CheckCmd("echo \"off\"", NULL, "\"off\"\r\n", "", 0);
    CheckCmd("echo abc /?", NULL, "abc /?\r\n", "", 0);
    CheckCmd("echo \"/?\"", NULL, "\"/?\"\r\n", "", 0);
    CheckCmd("echo /x", NULL, "/x\r\n", "", 0);
    CheckCmd("echo.", NULL, "\r\n", "", 0);
    CheckCmd("echo:word", NULL, "word\r\n", "", 0);
    CheckCmd("echo(on", NULL, "on\r\n", "", 0);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        if (RunCmd(Requests[Index], NULL, &Result))
        {
            ok(!strcmp(Result.Out, HelpControl.Out), "%s printed %s, expected %s\n", Requests[Index],
               wine_dbgstr_a(Result.Out), wine_dbgstr_a(HelpControl.Out));
            ok(!*Result.Err, "%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 1, "%s returned %lu\n", Requests[Index], Result.Exit);
        }
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n", Requests[Index]);
        WriteText("echo.cmd", Batch);
        if (RunCmd("echo.cmd", NULL, &Result))
        {
            ok(!strcmp(Result.Out, HelpControl.Out), "%s in batch printed %s, expected %s\n", Requests[Index],
               wine_dbgstr_a(Result.Out), wine_dbgstr_a(HelpControl.Out));
            ok(!*Result.Err, "%s in batch wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 7, "%s changed the previous status: %lu\n", Requests[Index], Result.Exit);
        }
    }

    CheckCmd("echo,", NULL, "\r\n", "", 0);
    CheckCmd("echo,off", NULL, "off\r\n", "", 0);
    CheckCmd("echo=on", NULL, "on\r\n", "", 0);
    CheckCmd("echo= x", NULL, " x\r\n", "", 0);
    CheckCmd("echo+word", NULL, "word\r\n", "", 0);
    CheckCmd("echo+", NULL, "\r\n", "", 0);
    CheckCmd("echo[", NULL, "\r\n", "", 0);
    CheckCmd("echo]word", NULL, "word\r\n", "", 0);
    CheckCmd("echo[off", NULL, "off\r\n", "", 0);
    CheckCmd("echo]on", NULL, "on\r\n", "", 0);
    CleanupDirs();
}

START_TEST(exitcode)
{
    CMD_RESULT Result, Help;
    static const PCSTR Requests[] = { " /?", " /b /?", " /b 1 /?", " /?x" };
    CHAR Text[512];
    SIZE_T Index;
    static const struct
    {
        PCSTR Operand;
        DWORD Batch;
        DWORD Direct;
    } Cases[] =
    {
        { "", 7, 7 },
        { " /b", 0, 7 },
        { " /B 0", 0, 0 },
        { " /b 3", 3, 3 },
        { " /b -7", (DWORD)-7, (DWORD)-7 },
        { " /B7", 7, 7 },
        { " /B-1", MAXDWORD, MAXDWORD },
        { " /b 012", 12, 12 },
        { " /b 0x12", 0, 0 },
        { " /b 42x", 42, 42 },
        { " /b \"12\"", 0, 7 },
        { " /b /b 6", 0, 7 },
        { " /b /q 7", 0, 7 },
        { " /b;4", 0, 7 },
        { " /b 3 4", 3, 3 },
        { " 2147483648", 0x80000000, 0x80000000 },
        { " 4294967295", MAXDWORD, MAXDWORD },
        { " /b 2147483648", 0x80000000, 0x80000000 },
        { " /b 4294967295", MAXDWORD, MAXDWORD },
        { " /b 99999999999", 1215752191, 1215752191 },
        { " -2147483649", 2147483647, 2147483647 },
        { " 4294967296", 0, 0 },
    };
    if (!SetupDirs("e"))
        return;

    if (!RunCmd("exit /?", NULL, &Help))
    {
        CleanupDirs();
        return;
    }
    ok(*Help.Out, "exit /? printed no help\n");
    ok(!*Help.Err, "exit /? wrote %s to stderr\n", Help.Err);
    ok(Help.Exit == 1, "exit /? returned %lu\n", Help.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
        ok(strstr(Help.Out, "EXIT [/B] [exitCode]") || strstr(Help.Out, "EXIT terminates the current command session"),
           "exit /? printed %s\n", Help.Out);

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        StringCbPrintfA(Text, sizeof(Text), "@echo off\r\ncmd /d /c exit 7\r\nexit%s\r\necho continued\r\n",
                        Cases[Index].Operand);
        WriteText("quit.cmd", Text);
        CheckCmd("quit.cmd", NULL, "", "", Cases[Index].Batch);
        StringCbPrintfA(Text, sizeof(Text), "cmd /d /c exit 7 & exit%s", Cases[Index].Operand);
        CheckCmd(Text, NULL, "", "", Cases[Index].Direct);
    }
    WriteText("quit.cmd", "@echo off\r\ncall :sub\r\necho after=%errorlevel%\r\nexit /b 0\r\n"
              ":sub\r\nexit /B23\r\necho unreachable\r\n");
    CheckCmd("quit.cmd", NULL, "after=23\r\n", "", 0);
    CheckCmd("cmd /d /c exit 3 & exit /B7", NULL, "", "", 7);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        StringCbPrintfA(Text, sizeof(Text), "@echo off\r\ncmd /d /c exit 7\r\nexit%s\r\n"
                        "echo after=%%errorlevel%%\r\nexit /b 0\r\n", Requests[Index]);
        WriteText("quit.cmd", Text);
        if (RunCmd("quit.cmd", NULL, &Result))
        {
            ok(strstr(Result.Out, Help.Out) != NULL, "exit%s printed %s\n", Requests[Index], Result.Out);
            ok(strstr(Result.Out, "after=7\r\n") != NULL, "exit%s changed the status: %s\n",
               Requests[Index], Result.Out);
            ok(!*Result.Err, "exit%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 0, "exit%s returned %lu\n", Requests[Index], Result.Exit);
        }
    }
    CleanupDirs();
}

#define MISSING_HELP_TOPIC "zzNoSuchCmd123"

static VOID
CheckHelpTopic(PCSTR Command, PCSTR Expected, DWORD Exit)
{
    CMD_RESULT Result;

    if (!RunCmd(Command, NULL, &Result))
        return;
    ok(!strcmp(Result.Out, Expected), "%s printed %s\n", Command, Result.Out);
    ok(!*Result.Err, "%s wrote %s to stderr\n", Command, Result.Err);
    ok(Result.Exit == Exit, "%s returned %lu\n", Command, Result.Exit);
}

static VOID
CheckMissingHelpTopic(PCSTR Command, PCSTR Control, PCSTR Topic)
{
    CHAR Expected[FILEOPS_OUTPUT_SIZE];
    PCSTR Marker;
    SIZE_T Prefix, TopicLength, TailLength;

    Marker = strstr(Control, MISSING_HELP_TOPIC);
    if (Marker)
    {
        Prefix = Marker - Control;
        TopicLength = strlen(Topic);
        TailLength = strlen(Marker + strlen(MISSING_HELP_TOPIC));
        if (Prefix + TopicLength + TailLength + 1 <= sizeof(Expected))
        {
            memcpy(Expected, Control, Prefix);
            memcpy(Expected + Prefix, Topic, TopicLength);
            memcpy(Expected + Prefix + TopicLength, Marker + strlen(MISSING_HELP_TOPIC), TailLength + 1);
        }
        else
        {
            Expected[0] = ANSI_NULL;
        }
    }
    else
    {
        StringCbCopyA(Expected, sizeof(Expected), Control);
    }
    CheckHelpTopic(Command, Expected, 0);
}

START_TEST(helpcmd)
{
    CMD_RESULT AllHelp, UsageHelp, EchoHelp, MissingHelp;
    CHAR Command[MAX_PATH];

    if (!SetupDirs("h"))
        return;

    StringCbPrintfA(Command, sizeof(Command), "help %s", MISSING_HELP_TOPIC);
    if (!RunCmd("help", NULL, &AllHelp) ||
        !RunCmd("help /?", NULL, &UsageHelp) ||
        !RunCmd("help echo", NULL, &EchoHelp) ||
        !RunCmd(Command, NULL, &MissingHelp))
    {
        CleanupDirs();
        return;
    }
    ok(*AllHelp.Out, "help printed no output\n");
    ok(*UsageHelp.Out, "help /? printed no output\n");
    ok(*EchoHelp.Out, "help echo printed no output\n");
    ok(*MissingHelp.Out, "help %s printed no output\n", MISSING_HELP_TOPIC);
    ok(!*AllHelp.Err, "help wrote %s to stderr\n", AllHelp.Err);
    ok(!*UsageHelp.Err, "help /? wrote %s to stderr\n", UsageHelp.Err);
    ok(!*EchoHelp.Err, "help echo wrote %s to stderr\n", EchoHelp.Err);
    ok(!*MissingHelp.Err, "help %s wrote %s to stderr\n", MISSING_HELP_TOPIC, MissingHelp.Err);
    ok(AllHelp.Exit == 1, "help returned %lu\n", AllHelp.Exit);
    ok(UsageHelp.Exit == 1, "help /? returned %lu\n", UsageHelp.Exit);
    ok(EchoHelp.Exit == 1, "help echo returned %lu\n", EchoHelp.Exit);
    ok(MissingHelp.Exit == 0, "help %s returned %lu\n", MISSING_HELP_TOPIC, MissingHelp.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(strstr(AllHelp.Out, "For more information on a specific command") || strstr(AllHelp.Out, "CMD built-in commands are"),
           "help printed %s\n", AllHelp.Out);
        ok(strstr(UsageHelp.Out, "HELP [command]") || strstr(UsageHelp.Out, "HELP <command> shows brief help"),
           "help /? printed %s\n", UsageHelp.Out);
        ok(strstr(EchoHelp.Out, "ECHO [ON | OFF]") || strstr(EchoHelp.Out, "ECHO <string> displays"),
           "help echo printed %s\n", EchoHelp.Out);
        ok(strstr(MissingHelp.Out, "not supported by the help utility") || strstr(MissingHelp.Out, "No help available for"),
           "help %s printed %s\n", MISSING_HELP_TOPIC, MissingHelp.Out);
    }

    CheckHelpTopic("help", AllHelp.Out, 1);
    CheckHelpTopic("help /?", UsageHelp.Out, 1);
    CheckHelpTopic("help help", UsageHelp.Out, 1);
    CheckHelpTopic("help echo", EchoHelp.Out, 1);
    CheckHelpTopic("help \"echo\"", EchoHelp.Out, 1);
    CheckMissingHelpTopic("help nope", MissingHelp.Out, "nope");
    CheckMissingHelpTopic("help /?x", MissingHelp.Out, "/?x");
    CheckMissingHelpTopic("help /?foo", MissingHelp.Out, "/?foo");

    CheckHelpTopic("help echo extra", UsageHelp.Out, 1);
    CheckHelpTopic("help echo /?", UsageHelp.Out, 1);
    CheckHelpTopic("help \"echo\" extra", UsageHelp.Out, 1);
    CheckHelpTopic("help nope extra", UsageHelp.Out, 1);
    CheckHelpTopic("help / ?", UsageHelp.Out, 1);
    CheckHelpTopic("help /? /?", UsageHelp.Out, 1);

    CheckMissingHelpTopic("help echo,extra", MissingHelp.Out, "echo,extra");
    CheckMissingHelpTopic("help echo=extra", MissingHelp.Out, "echo=extra");
    CheckMissingHelpTopic("help ;echo", MissingHelp.Out, ";echo");
    CheckMissingHelpTopic("help ,echo", MissingHelp.Out, ",echo");
    CheckMissingHelpTopic("help =echo", MissingHelp.Out, "=echo");
    CheckMissingHelpTopic("help \"\"", MissingHelp.Out, "");
    CheckMissingHelpTopic("help \"echo extra\"", MissingHelp.Out, "echo extra");
    CleanupDirs();
}

static VOID
CheckSettingHelp(PCSTR Usage, PCSTR Heading, PCSTR Control, PCSTR Other, PCSTR Help, PCSTR WithValue, PCSTR Setting)
{
    CMD_RESULT ControlResult, OtherResult, First, Second;
    CHAR Expected[FILEOPS_OUTPUT_SIZE];

    if (!RunCmd(Control, NULL, &ControlResult) || !RunCmd(Other, NULL, &OtherResult) ||
        !RunCmd(Help, NULL, &First) || !RunCmd(WithValue, NULL, &Second))
        return;
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(strstr(ControlResult.Out, Usage) || !strncmp(ControlResult.Out, Heading, strlen(Heading)),
           "%s did not show its help: %s\n", Control, ControlResult.Out);
    }
    else
    {
        ok(*ControlResult.Out != ANSI_NULL, "%s printed no localized help\n", Control);
    }
    ok(!*ControlResult.Err && ControlResult.Exit == 1, "%s returned %lu, stderr %s\n",
       Control, ControlResult.Exit, ControlResult.Err);
    ok(strcmp(ControlResult.Out, OtherResult.Out) != 0, "%s and %s printed the same help\n", Control, Other);
    ok(!strcmp(First.Out, ControlResult.Out), "%s: stdout %s, expected %s\n", Help,
       wine_dbgstr_a(First.Out), wine_dbgstr_a(ControlResult.Out));
    ok(!*First.Err && First.Exit == 1, "%s returned %lu, stderr %s\n", Help, First.Exit, First.Err);
    if (FAILED(StringCbPrintfA(Expected, sizeof(Expected), "%s%s", ControlResult.Out, Setting)))
    {
        ok(FALSE, "The %s help output was too long\n", Control);
        return;
    }
    ok(!strcmp(Second.Out, Expected), "%s: stdout %s, expected %s\n", WithValue,
       wine_dbgstr_a(Second.Out), wine_dbgstr_a(Expected));
    ok(!*Second.Err && !Second.Exit, "%s returned %lu, stderr %s\n", WithValue, Second.Exit, Second.Err);
}

START_TEST(prompt)
{
    if (!SetupDirs("prompt"))
        return;

    CheckCmd("prompt $P$G&set PROMPT", NULL, "PROMPT=$P$G\r\n", "", 0);
    CheckCmd("prompt $p$g $s&set PROMPT", NULL, "PROMPT=$p$g $s\r\n", "", 0);
    CheckCmd("prompt A  B  C&set PROMPT", NULL, "PROMPT=A  B  C\r\n", "", 0);
    CheckCmd("prompt X\tY&set PROMPT", NULL, "PROMPT=X\tY\r\n", "", 0);
    CheckCmd("prompt one,two&set PROMPT", NULL, "PROMPT=one,two\r\n", "", 0);
    CheckCmd("prompt one=two&set PROMPT", NULL, "PROMPT=one=two\r\n", "", 0);
    CheckCmd("prompt \"a b\"&set PROMPT", NULL, "PROMPT=\"a b\"\r\n", "", 0);
    CheckCmd("prompt \"text\" suffix&set PROMPT", NULL, "PROMPT=\"text\" suffix\r\n", "", 0);
    CheckCmd("prompt \"\"&set PROMPT", NULL, "PROMPT=\"\"\r\n", "", 0);
    CheckCmd("prompt=abc&set PROMPT", NULL, "PROMPT=abc\r\n", "", 0);
    CheckCmd("prompt ==abc&set PROMPT", NULL, "PROMPT=abc\r\n", "", 0);
    CheckCmd("prompt =  spaces here &set PROMPT", NULL, "PROMPT=spaces here \r\n", "", 0);
    CheckCmd("prompt /q&set PROMPT", NULL, "PROMPT=/q\r\n", "", 0);
    CheckCmd("prompt /a /b&set PROMPT", NULL, "PROMPT=/a /b\r\n", "", 0);
    CheckCmd("prompt C:/place&set PROMPT", NULL, "PROMPT=C:/place\r\n", "", 0);
    CheckCmd("prompt initial&prompt&if defined PROMPT echo present", NULL, "", "", 0);
    CheckCmd("prompt initial&prompt ;&if defined PROMPT echo present", NULL, "", "", 0);
    CheckCmd("prompt initial&prompt =&if defined PROMPT echo present", NULL, "", "", 0);
    CheckCmd("prompt ;,= A B&set PROMPT", NULL, "PROMPT=A B\r\n", "", 0);
    CheckCmd("prompt \"x /?\"&set PROMPT", NULL, "PROMPT=\"x /?\"\r\n", "", 0);
    CheckSettingHelp("PROMPT [text]", "PROMPT sets the command-line prompt.", "prompt /?", "path /?",
                     "prompt /?", "prompt initial&prompt x /?&set PROMPT", "PROMPT=initial\r\n");
    CheckSettingHelp("PROMPT [text]", "PROMPT sets the command-line prompt.", "prompt /?", "path /?",
                     "prompt / ?", "prompt initial&prompt x / ?&set PROMPT", "PROMPT=initial\r\n");
    CleanupDirs();
}

START_TEST(path)
{
    if (!SetupDirs("path"))
        return;

    CheckCmd("path C:\\one;D:\\two&path", NULL, "PATH=C:\\one;D:\\two\r\n", "", 0);
    CheckCmd("path C:\\one;&path", NULL, "PATH=C:\\one;\r\n", "", 0);
    CheckCmd("path ;D:\\two&path", NULL, "PATH=;D:\\two\r\n", "", 0);
    CheckCmd("path C:\\a b&path", NULL, "PATH=C:\\a b\r\n", "", 0);
    CheckCmd("path \"C:\\a b\";D:\\two&path", NULL, "PATH=\"C:\\a b\";D:\\two\r\n", "", 0);
    CheckCmd("path initial&path ;&path", NULL, "PATH=(null)\r\n", "", 0);
    CheckCmd("path initial&path ;;&path", NULL, "PATH=(null)\r\n", "", 0);
    CheckCmd("path initial&path ;;;&path", NULL, "PATH=(null)\r\n", "", 0);
    CheckCmd("path initial&path =&path", NULL, "PATH=initial\r\nPATH=initial\r\n", "", 0);
    CheckCmd("path ==abc&path", NULL, "PATH=abc\r\n", "", 0);
    CheckCmd("path =  spaces here &path", NULL, "PATH=spaces here \r\n", "", 0);
    CheckCmd("path /&path", NULL, "PATH=/\r\n", "", 0);
    CheckCmd("path /q&path", NULL, "PATH=/q\r\n", "", 0);
    CheckCmd("path /a /b&path", NULL, "PATH=/a /b\r\n", "", 0);
    CheckCmd("path C:/place&path", NULL, "PATH=C:/place\r\n", "", 0);
    CheckCmd("path X, Y&path", NULL, "PATH=X, Y\r\n", "", 0);
    CheckCmd("path X=Y&path", NULL, "PATH=X=Y\r\n", "", 0);
    CheckCmd("path initial&path ; , =;&path", NULL, "PATH=(null)\r\n", "", 0);
    CheckCmd("path ,;x&path", NULL, "PATH=;x\r\n", "", 0);
    CheckCmd("path \"x /?\"&path", NULL, "PATH=\"x /?\"\r\n", "", 0);
    CheckSettingHelp("PATH [[drive:]path", "PATH displays or changes the cmd search path.", "path /?", "prompt /?",
                     "path /?", "path initial&path x /?&path", "PATH=initial\r\n");
    CheckSettingHelp("PATH [[drive:]path", "PATH displays or changes the cmd search path.", "path /?", "prompt /?",
                     "path / ?", "path initial&path x / ?&path", "PATH=initial\r\n");
    CleanupDirs();
}

START_TEST(pausecmd)
{
    static const CHAR EnglishPrompt[] = "Press any key to continue . . . \r\n";
    static const PCSTR Requests[] = { "pause /?", "pause/?", "pause /?x", "pause / ?",
                                      "pause x /?", "pause /q /?", "pause /,?", "pause /;?", "pause /=?",
                                      "pause /\"x\" /?" };
    static const PCSTR Waiting[] = { "pause more", "pause /x", "pause \"/?\"", "pause / /?", "pause //?",
                                     "pause /\"x/?\"" };
    CMD_RESULT Result, PromptControl, HelpControl;
    CHAR Batch[512], Expected[FILEOPS_OUTPUT_SIZE];
    SIZE_T Index;

    if (!SetupDirs("p"))
        return;

    if (!RunCmd("pause", "A", &PromptControl) ||
        !RunCmd("pause /?", "A", &HelpControl))
    {
        CleanupDirs();
        return;
    }
    ok(*PromptControl.Out, "pause printed no prompt\n");
    ok(!*PromptControl.Err, "pause wrote %s to stderr\n", PromptControl.Err);
    ok(PromptControl.Exit == 0, "pause returned %lu\n", PromptControl.Exit);
    ok(*HelpControl.Out, "pause /? printed no help\n");
    ok(!*HelpControl.Err, "pause /? wrote %s to stderr\n", HelpControl.Err);
    ok(HelpControl.Exit == 1, "pause /? returned %lu\n", HelpControl.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strcmp(PromptControl.Out, EnglishPrompt), "pause printed %s\n", PromptControl.Out);
        ok(strstr(HelpControl.Out, "Suspends processing of a batch program") ||
           strstr(HelpControl.Out, "PAUSE displays a message"), "pause /? printed %s\n", HelpControl.Out);
    }

    CheckCmd("pause", "A", PromptControl.Out, "", 0);
    CheckCmd("pause", "", PromptControl.Out, "", 0);
    for (Index = 0; Index < ARRAYSIZE(Waiting); ++Index)
        CheckCmd(Waiting[Index], "A", PromptControl.Out, "", 0);
    StringCbPrintfA(Expected, sizeof(Expected), "%sPAUSE_TEXT=BCD\r\n", PromptControl.Out);
    CheckCmd("pause&set /p PAUSE_TEXT=&set PAUSE_TEXT", "ABCD\r\n", Expected, "", 0);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        if (RunCmd(Requests[Index], "A", &Result))
        {
            ok(strstr(Result.Out, HelpControl.Out) != NULL, "%s printed %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 1, "%s returned %lu\n", Requests[Index], Result.Exit);
        }
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n", Requests[Index]);
        WriteText("wait.cmd", Batch);
        if (RunCmd("wait.cmd", "A", &Result))
        {
            ok(strstr(Result.Out, HelpControl.Out) != NULL, "%s in batch printed %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "%s in batch wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 7, "%s changed the previous status: %lu\n", Requests[Index], Result.Exit);
        }
    }

    WriteText("pausein.cmd", "@echo off\r\npause /\"x/?\"\r\nset /p PAUSE_TEXT=\r\nset PAUSE_TEXT\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "%sPAUSE_TEXT=BCD\r\n", PromptControl.Out);
    CheckCmd("pausein.cmd", "ABCD\r\n", Expected, "", 0);
    WriteText("pausein.cmd", "@echo off\r\npause /\"x\" /?\r\nset /p PAUSE_TEXT=\r\nset PAUSE_TEXT\r\n");
    StringCbPrintfA(Expected, sizeof(Expected), "%sPAUSE_TEXT=ABCD\r\n", HelpControl.Out);
    CheckCmd("pausein.cmd", "ABCD\r\n", Expected, "", 0);

    WriteText("wait.cmd", "@echo off\r\ncmd /d /c exit 7\r\npause /\"x/?\"\r\n"
              "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n");
    CheckCmd("wait.cmd", "A", PromptControl.Out, "", 7);
    WriteText("wait.cmd", "@echo off\r\ncmd /d /c exit 7\r\npause\r\n"
              "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n");
    CheckCmd("wait.cmd", "", PromptControl.Out, "", 7);
    CleanupDirs();
}

START_TEST(setlocal)
{
    static const CHAR EnglishInvalid[] = "Invalid parameter to SETLOCAL command\r\n";
    static const CHAR Script[] =
        "@echo off\r\nset LA_VAL=outer\r\ncmd /d /c exit 7\r\n"
        "setlocal%s\r\necho %%errorlevel%%:!LA_VAL!\r\n"
        "set LA_VAL=inner\r\nendlocal\r\necho %%LA_VAL%%\r\nexit /b 0\r\n";
    static const struct
    {
        PCSTR Operand;
        PCSTR Out;
        PCSTR Err;
    } Cases[] =
    {
        { "", "0:!LA_VAL!\r\nouter\r\n", "" },
        { " enabledelayedexpansion", "0:outer\r\nouter\r\n", "" },
        { " disabledelayedexpansion", "0:!LA_VAL!\r\nouter\r\n", "" },
        { " enableextensions,enabledelayedexpansion", "0:outer\r\nouter\r\n", "" },
        { " enabledelayedexpansion disabledelayedexpansion", "0:!LA_VAL!\r\nouter\r\n", "" },
        { " no", "1:!LA_VAL!\r\nouter\r\n", EnglishInvalid },
        { " /q", "1:!LA_VAL!\r\nouter\r\n", EnglishInvalid },
        { " enabledelayedexpansion invalid", "1:outer\r\nouter\r\n", EnglishInvalid },
        { " \"enabledelayedexpansion\"", "1:!LA_VAL!\r\nouter\r\n", EnglishInvalid },
        { " \"\"", "1:!LA_VAL!\r\nouter\r\n", EnglishInvalid },
        { " \"/?\"", "1:!LA_VAL!\r\nouter\r\n", EnglishInvalid },
    };
    CHAR Text[512];
    SIZE_T Index;
    static const PCSTR Requests[] = { " /?", " enabledelayedexpansion /?", " / ?", " invalid /?" };
    CMD_RESULT Result, Invalid, SetlocalHelp, EndlocalHelp;
    BOOL HaveSetlocalHelp, HaveEndlocalHelp;

    if (!SetupDirs("l"))
        return;

    HaveSetlocalHelp = RunCmd("setlocal /?", NULL, &SetlocalHelp);
    HaveEndlocalHelp = RunCmd("endlocal /?", NULL, &EndlocalHelp);
    if (HaveSetlocalHelp && HaveEndlocalHelp)
    {
        ok(*SetlocalHelp.Out, "setlocal /? printed no help\n");
        ok(*EndlocalHelp.Out, "endlocal /? printed no help\n");
        ok(strcmp(SetlocalHelp.Out, EndlocalHelp.Out) != 0,
           "SETLOCAL and ENDLOCAL help are not distinguished: %s\n", SetlocalHelp.Out);
    }
    WriteText("scope.cmd", "@setlocal no\r\n");
    if (!RunCmd("scope.cmd", NULL, &Invalid))
    {
        CleanupDirs();
        return;
    }
    ok(!*Invalid.Out, "setlocal no printed %s\n", Invalid.Out);
    ok(*Invalid.Err, "setlocal no wrote no error\n");
    ok(Invalid.Exit == 1, "setlocal no returned %lu\n", Invalid.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
        ok(!strcmp(Invalid.Err, EnglishInvalid), "setlocal no wrote %s\n", Invalid.Err);
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        StringCbPrintfA(Text, sizeof(Text), Script, Cases[Index].Operand);
        WriteText("scope.cmd", Text);
        CheckCmd("scope.cmd", NULL, Cases[Index].Out, *Cases[Index].Err ? Invalid.Err : "", 0);
    }

    WriteText("scope.cmd", "@echo off\r\nsetlocal disableextensions\r\n"
              "setlocal enableextensions invalid\r\necho inner=[%errorlevel%]\r\n"
              "endlocal\r\necho outer=[%errorlevel%]\r\nendlocal\r\nexit /b 0\r\n");
    CheckCmd("scope.cmd", NULL, "inner=[1]\r\nouter=[]\r\n", Invalid.Err, 0);
    WriteText("scope.cmd", "@echo off\r\nsetlocal enableextensions\r\n"
              "setlocal disableextensions invalid\r\necho inner=[%errorlevel%]\r\n"
              "endlocal\r\necho outer=[%errorlevel%]\r\nendlocal\r\nexit /b 0\r\n");
    CheckCmd("scope.cmd", NULL, "inner=[]\r\nouter=[1]\r\n", Invalid.Err, 0);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        StringCbPrintfA(Text, sizeof(Text), Script, Requests[Index]);
        WriteText("scope.cmd", Text);
        if (RunCmd("scope.cmd", NULL, &Result))
        {
            if (HaveSetlocalHelp && HaveEndlocalHelp)
            {
                ok(strstr(Result.Out, SetlocalHelp.Out) != NULL,
                   "setlocal%s did not print the direct SETLOCAL help: %s\n", Requests[Index], Result.Out);
                ok(strstr(Result.Out, EndlocalHelp.Out) == NULL,
                   "setlocal%s printed ENDLOCAL help: %s\n", Requests[Index], Result.Out);
            }
            ok(strstr(Result.Out, "7:!LA_VAL!\r\ninner\r\n") != NULL,
               "setlocal%s changed the status or opened a scope: %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "setlocal%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 0, "setlocal%s exited with %lu\n", Requests[Index], Result.Exit);
        }
    }

    WriteText("scope.cmd", "@echo off\r\nset LA_VAL=outer\r\nsetlocal\r\nset LA_VAL=inner\r\n"
              "cmd /d /c exit 7\r\nendlocal /?\r\necho %errorlevel%:%LA_VAL%\r\n"
              "endlocal\r\necho %LA_VAL%\r\nexit /b 0\r\n");
    if (RunCmd("scope.cmd", NULL, &Result))
    {
        if (HaveSetlocalHelp && HaveEndlocalHelp)
        {
            ok(strstr(Result.Out, EndlocalHelp.Out) != NULL,
               "endlocal /? did not print the direct ENDLOCAL help: %s\n", Result.Out);
            ok(strstr(Result.Out, SetlocalHelp.Out) == NULL,
               "endlocal /? printed SETLOCAL help: %s\n", Result.Out);
        }
        ok(strstr(Result.Out, "7:inner\r\nouter\r\n") != NULL, "endlocal /? changed the scope: %s\n", Result.Out);
        ok(!*Result.Err, "endlocal /? wrote %s to stderr\n", Result.Err);
        ok(Result.Exit == 0, "endlocal /? exited with %lu\n", Result.Exit);
    }
    WriteText("scope.cmd", "@echo off\r\nset LA_VAL=outer\r\nsetlocal\r\nset LA_VAL=inner\r\n"
              "cmd /d /c exit 7\r\nendlocal extra\r\necho %errorlevel%:%LA_VAL%\r\nexit /b 0\r\n");
    CheckCmd("scope.cmd", NULL, "7:outer\r\n", "", 0);
    CleanupDirs();
}

START_TEST(shift)
{
    static const CHAR EnglishInvalid[] = "Invalid parameter to SHIFT command\r\n";
    static const CHAR Unchanged[] = "1:abcdefghi:a b c d e f g h i j k\r\n";
    static const CHAR Shifted[] = "7:bcdefghij:a b c d e f g h i j k\r\n";
    static const CHAR Script[] =
        "@echo off\r\n"
        "cmd /d /c exit 7\r\n"
        "shift%s\r\n"
        "echo %%errorlevel%%:%%1%%2%%3%%4%%5%%6%%7%%8%%9:%%*\r\n"
        "if \"%%0\"==\"a\" echo first\r\n"
        "exit /b 0\r\n";
    static const struct
    {
        PCSTR Operand;
        PCSTR Out;
        PCSTR Err;
    } Cases[] =
    {
        { "", "7:bcdefghij:a b c d e f g h i j k\r\nfirst\r\n", "" },
        { " /0", "7:bcdefghij:a b c d e f g h i j k\r\nfirst\r\n", "" },
        { " /1", Shifted, "" },
        { " /2", "7:acdefghij:a b c d e f g h i j k\r\n", "" },
        { " /8", "7:abcdefgij:a b c d e f g h i j k\r\n", "" },
        { " /10", Shifted, "" },
        { " /1 /9", Shifted, "" },
        { " ;=, /2", "7:acdefghij:a b c d e f g h i j k\r\n", "" },
        { " /9", Unchanged, EnglishInvalid },
        { " /", Unchanged, EnglishInvalid },
        { " /q", Unchanged, EnglishInvalid },
        { " x", Unchanged, EnglishInvalid },
        { " x /1", Unchanged, EnglishInvalid },
        { " \"/1\"", Unchanged, EnglishInvalid },
        { " \"/?\"", Unchanged, EnglishInvalid },
    };
    CHAR Text[512];
    SIZE_T Index;
    static const PCSTR Help[] = { " /?", " /1 /?", " /9/?", " / ?", " /?x" };
    CMD_RESULT Result, InvalidControl, ShiftHelp, HelpHelp;

    if (!SetupDirs("s"))
        return;

    StringCbPrintfA(Text, sizeof(Text), Script, " /9");
    WriteText("shift.cmd", Text);
    if (!RunCmd("shift.cmd a b c d e f g h i j k", NULL, &InvalidControl) ||
        !RunCmd("shift /?", NULL, &ShiftHelp) ||
        !RunCmd("help /?", NULL, &HelpHelp))
    {
        CleanupDirs();
        return;
    }
    ok(!strcmp(InvalidControl.Out, Unchanged), "invalid SHIFT control printed %s\n", InvalidControl.Out);
    ok(*InvalidControl.Err, "invalid SHIFT control wrote no error\n");
    ok(InvalidControl.Exit == 0, "invalid SHIFT control returned %lu\n", InvalidControl.Exit);
    ok(*ShiftHelp.Out, "shift /? printed no help\n");
    ok(!*ShiftHelp.Err, "shift /? wrote %s to stderr\n", ShiftHelp.Err);
    ok(ShiftHelp.Exit == 1, "shift /? returned %lu\n", ShiftHelp.Exit);
    ok(*HelpHelp.Out, "help /? printed no help\n");
    ok(!*HelpHelp.Err, "help /? wrote %s to stderr\n", HelpHelp.Err);
    ok(strcmp(ShiftHelp.Out, HelpHelp.Out) != 0, "shift /? printed the command list help\n");
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strcmp(InvalidControl.Err, EnglishInvalid), "invalid SHIFT printed %s\n", InvalidControl.Err);
        ok(strstr(ShiftHelp.Out, "SHIFT [/n]") || strstr(ShiftHelp.Out, "SHIFT is used in a batch file"),
           "shift /? printed %s\n", ShiftHelp.Out);
        ok(strstr(HelpHelp.Out, "HELP [command]") || strstr(HelpHelp.Out, "HELP <command>"),
           "help /? printed %s\n", HelpHelp.Out);
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        PCSTR ExpectedErr = Cases[Index].Err == EnglishInvalid ? InvalidControl.Err : Cases[Index].Err;

        StringCbPrintfA(Text, sizeof(Text), Script, Cases[Index].Operand);
        WriteText("shift.cmd", Text);
        CheckCmd("shift.cmd a b c d e f g h i j k", NULL, Cases[Index].Out, ExpectedErr, 0);
    }
    CheckCmd("shift /9", NULL, "", "", 0);

    for (Index = 0; Index < ARRAYSIZE(Help); ++Index)
    {
        StringCbPrintfA(Text, sizeof(Text), Script, Help[Index]);
        WriteText("shift.cmd", Text);
        if (RunCmd("shift.cmd a b c d e f g h i j k", NULL, &Result))
        {
            ok(strstr(Result.Out, ShiftHelp.Out) != NULL, "shift%s printed %s\n", Help[Index], Result.Out);
            ok(strstr(Result.Out, "7:abcdefghi:a b c d e f g h i j k\r\n") != NULL,
               "shift%s changed status or arguments: %s\n", Help[Index], Result.Out);
            ok(!*Result.Err, "shift%s wrote %s to stderr\n", Help[Index], Result.Err);
            ok(Result.Exit == 0, "shift%s exited with %lu\n", Help[Index], Result.Exit);
        }
    }

    WriteText("shift.cmd", "@echo off\r\nsetlocal disableextensions\r\nshift /2\r\n"
              "echo %0:%1:%2:%3\r\nshift /9\r\necho %0:%1:%2:%3\r\nendlocal\r\nexit /b 0\r\n");
    CheckCmd("shift.cmd a b c d e", NULL, "a:b:c:d\r\nb:c:d:e\r\n", "", 0);
    CleanupDirs();
}

START_TEST(titlecmd)
{
    static const PCSTR Requests[] =
    {
        "title /?", "title/?", "title /?x", "title \t/?", "title /? /?",
        "title / ?", "title /q /?", "title x /?", "title /,?", "title /;?", "title /=?", "title a/?",
        "title /\"x\" /?"
    };
    static const PCSTR Ordinary[] =
    {
        "title", "title /x", "title /", "title x", "title \"?\"", "title \"/?\"", "title hello world",
        "title ;", "title ,", "title =", "title //?", "title / /?", "title \"\"", "title  test  ",
        "title a/b", "title a\"/?\"", "title \"a b\"", "title /\"x/?\""
    };
    CMD_RESULT Result, Help;
    CHAR Batch[256];
    SIZE_T Index;
    BOOL HaveHelp;

    if (!SetupDirs("t"))
        return;

    HaveHelp = RunCmd("title /?", NULL, &Help);
    if (HaveHelp)
    {
        ok(*Help.Out, "title /? printed no help\n");
        ok(!*Help.Err, "title /? wrote %s to stderr\n", Help.Err);
        ok(Help.Exit == 1, "title /? returned %lu\n", Help.Exit);
        if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
            ok(strstr(Help.Out, "TITLE [string]") || strstr(Help.Out, "TITLE <string>"),
               "title /? printed %s\n", Help.Out);
    }

    for (Index = 0; Index < ARRAYSIZE(Ordinary); ++Index)
        CheckCmd(Ordinary[Index], NULL, "", "", 0);

    WriteText("caption.cmd", "@echo off\r\ncmd /d /c exit 7\r\ntitle new caption\r\n"
              "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n");
    CheckCmd("caption.cmd", NULL, "", "", 7);
    WriteText("caption.cmd", "@echo off\r\ncmd /d /c exit 7\r\ntitle /\"x/?\"\r\n"
              "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n");
    CheckCmd("caption.cmd", NULL, "", "", 7);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        if (RunCmd(Requests[Index], NULL, &Result))
        {
            if (HaveHelp)
                ok(!strcmp(Result.Out, Help.Out), "%s printed %s, expected the title /? help\n",
                   Requests[Index], Result.Out);
            ok(!*Result.Err, "%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 1, "%s returned %lu\n", Requests[Index], Result.Exit);
        }
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\n"
                        "if errorlevel 7 if not errorlevel 8 exit /b 7\r\nexit /b 0\r\n", Requests[Index]);
        WriteText("caption.cmd", Batch);
        if (RunCmd("caption.cmd", NULL, &Result))
        {
            if (HaveHelp)
                ok(!strcmp(Result.Out, Help.Out), "%s in batch printed %s, expected the title /? help\n",
                   Requests[Index], Result.Out);
            ok(!*Result.Err, "%s in batch wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 7, "%s changed the previous status: %lu\n", Requests[Index], Result.Exit);
        }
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

START_TEST(vercmd)
{
    static const CHAR EnglishSyntax[] = "The syntax of the command is incorrect.\r\n";
    static const PCSTR Requests[] = { "ver /?", "ver /?x", "ver /x /?", "ver / ?", "ver x/?",
                                      "ver /,?", "ver /;?", "ver /=?", "ver ///?", "ver / /? /?" };
    static const struct
    {
        PCSTR Command;
        BOOL Help;
        PCSTR After;
    } BatchCases[] =
    {
        { "ver /?", TRUE, "7" },
        { "ver /\"x/?\"", FALSE, "1" },
        { "ver /\"x\" /?", TRUE, "7" }
    };
    CMD_RESULT Result, Version, HelpControl, SyntaxControl;
    CHAR Batch[512], Expected[FILEOPS_OUTPUT_SIZE];
    SIZE_T Index;

    if (!SetupDirs("v"))
        return;

    if (!RunCmd("ver", NULL, &Version) ||
        !RunCmd("ver /?", NULL, &HelpControl) ||
        !RunCmd("ver /x", NULL, &SyntaxControl))
    {
        CleanupDirs();
        return;
    }
    ok(Version.Exit == 0, "ver returned %lu\n", Version.Exit);
    ok(!*Version.Err, "ver wrote %s to stderr\n", Version.Err);
    ok(!strncmp(Version.Out, "\r\nMicrosoft Windows [", 21) && strstr(Version.Out, "]\r\n"),
       "Unexpected version format: %s\n", Version.Out);
    ok(*HelpControl.Out, "ver /? printed no help\n");
    ok(!*HelpControl.Err, "ver /? wrote %s to stderr\n", HelpControl.Err);
    ok(HelpControl.Exit == 1, "ver /? returned %lu\n", HelpControl.Exit);
    ok(!*SyntaxControl.Out, "ver /x printed %s\n", SyntaxControl.Out);
    ok(*SyntaxControl.Err, "ver /x wrote no error\n");
    ok(SyntaxControl.Exit == 1, "ver /x returned %lu\n", SyntaxControl.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strncmp(Version.Out, "\r\nMicrosoft Windows [Version ", 29), "ver printed %s\n", Version.Out);
        ok(strstr(HelpControl.Out, "\r\nVER\r\n") || strstr(HelpControl.Out, "VER displays the version"),
           "ver /? printed %s\n", HelpControl.Out);
        ok(!strcmp(SyntaxControl.Err, EnglishSyntax), "ver /x printed %s\n", SyntaxControl.Err);
    }

    CheckCmd("ver ignored", NULL, Version.Out, "", 0);
    CheckCmd("ver \"x /?\"", NULL, Version.Out, "", 0);
    CheckCmd("ver ;", NULL, Version.Out, "", 0);
    CheckCmd("ver /x", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver /", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver /q /x", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver x/q", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver x /q", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver / /?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver //?", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver \"/q\"", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver \"/?\"", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver /\"x/?\"", NULL, "", SyntaxControl.Err, 1);
    CheckCmd("ver /\"x\" /?", NULL, HelpControl.Out, "", 1);
    CheckCmd("ver \" /?\" /q", NULL, Version.Out, "", 0);
    CheckCmd("ver \"x\" /q", NULL, Version.Out, "", 0);
    CheckCmd("ver x \"/q\"", NULL, "", SyntaxControl.Err, 1);

    for (Index = 0; Index < ARRAYSIZE(Requests); ++Index)
    {
        if (RunCmd(Requests[Index], NULL, &Result))
        {
            ok(strstr(Result.Out, HelpControl.Out) != NULL, "%s printed %s\n", Requests[Index], Result.Out);
            ok(!*Result.Err, "%s wrote %s to stderr\n", Requests[Index], Result.Err);
            ok(Result.Exit == 1, "%s returned %lu\n", Requests[Index], Result.Exit);
        }
    }
    for (Index = 0; Index < ARRAYSIZE(BatchCases); ++Index)
    {
        StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\necho after=%%errorlevel%%\r\nexit /b 0\r\n",
                        BatchCases[Index].Command);
        WriteText("ver.cmd", Batch);
        if (BatchCases[Index].Help)
            StringCbPrintfA(Expected, sizeof(Expected), "%safter=%s\r\n", HelpControl.Out, BatchCases[Index].After);
        else
            StringCbPrintfA(Expected, sizeof(Expected), "after=%s\r\n", BatchCases[Index].After);
        CheckCmd("ver.cmd", NULL, Expected, BatchCases[Index].Help ? "" : SyntaxControl.Err, 0);
    }
    CleanupDirs();
}

START_TEST(verify)
{
    static const CHAR EnglishOn[] = "VERIFY is on.\r\n";
    static const CHAR EnglishOff[] = "VERIFY is off.\r\n";
    static const CHAR EnglishInvalid[] = "An incorrect parameter was\r\nentered for the command.\r\n";
    static const CHAR EnglishSyntax[] = "The syntax of the command is incorrect.\r\n";
    CMD_RESULT Result, On, Off, Invalid, Syntax, Other;
    PCSTR InvalidText, SyntaxText;
    CHAR Both[512];

    if (!SetupDirs("verify"))
        return;

    if (!RunCmd("verify on&verify", NULL, &On) ||
        !RunCmd("verify off&verify", NULL, &Off) ||
        !RunCmd("verify \"on\"", NULL, &Invalid) ||
        !RunCmd("verify /q", NULL, &Syntax))
    {
        CleanupDirs();
        return;
    }
    ok(*On.Out, "verify on printed no state\n");
    ok(*Off.Out, "verify off printed no state\n");
    ok(strcmp(On.Out, Off.Out) != 0, "verify on and off printed the same state: %s\n", On.Out);
    ok(!*On.Err, "verify on wrote %s to stderr\n", On.Err);
    ok(!*Off.Err, "verify off wrote %s to stderr\n", Off.Err);
    ok(On.Exit == 0, "verify on returned %lu\n", On.Exit);
    ok(Off.Exit == 0, "verify off returned %lu\n", Off.Exit);
    ok(*Invalid.Err, "verify quoted parameter printed no error\n");
    ok(*Syntax.Err, "verify invalid switch printed no error\n");
    ok(Invalid.Exit == 1, "verify quoted parameter returned %lu\n", Invalid.Exit);
    ok(Syntax.Exit == 1, "verify invalid switch returned %lu\n", Syntax.Exit);
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH)
    {
        ok(!strcmp(On.Out, EnglishOn), "verify on printed %s\n", On.Out);
        ok(!strcmp(Off.Out, EnglishOff), "verify off printed %s\n", Off.Out);
        ok(!strcmp(Invalid.Err, EnglishInvalid), "verify quoted parameter printed %s\n", Invalid.Err);
        ok(!strcmp(Syntax.Err, EnglishSyntax), "verify invalid switch printed %s\n", Syntax.Err);
    }
    InvalidText = Invalid.Err;
    SyntaxText = Syntax.Err;
    StringCbPrintfA(Both, sizeof(Both), "%s%s", On.Out, Off.Out);

    CheckCmd("verify", NULL, Off.Out, "", 0);
    CheckCmd("verify on", NULL, "", "", 0);
    CheckCmd("verify OFF", NULL, "", "", 0);
    CheckCmd("verify On &verify", NULL, On.Out, "", 0);
    CheckCmd("verify on&verify oFf\t&verify", NULL, Off.Out, "", 0);
    CheckCmd("verify on&verify&verify off&verify", NULL, Both, "", 0);
    CheckCmd("verify on&verify\t", NULL, On.Out, "", 0);
    CheckCmd("verify off&verify on extra", NULL, "", "", 1);
    CheckCmd("verify on&verify off off", NULL, "", "", 1);
    CheckCmd("verify on&verify off\textra&verify", NULL, On.Out, "", 0);
    CheckCmd("verify off&verify on extra&verify", NULL, Off.Out, "", 0);
    CheckCmd("verify \"on\"", NULL, "", InvalidText, 1);
    CheckCmd("verify \"\"", NULL, "", InvalidText, 1);
    CheckCmd("verify on,off", NULL, "", InvalidText, 1);
    CheckCmd("verify on=", NULL, "", InvalidText, 1);
    CheckCmd("verify on;off", NULL, "", InvalidText, 1);
    CheckCmd("verify 1", NULL, "", InvalidText, 1);
    CheckCmd("verify off&verify \"on\"&verify", NULL, Off.Out, InvalidText, 0);
    CheckCmd("verify on /q", NULL, "", SyntaxText, 1);
    CheckCmd("verify /on", NULL, "", SyntaxText, 1);
    CheckCmd("verify off&verify on/x&verify", NULL, Off.Out, SyntaxText, 0);
    CheckCmd("verify on&verify /x&verify", NULL, On.Out, SyntaxText, 0);

    if (RunCmd("verify /?", NULL, &Result))
    {
        ok(*Result.Out, "VERIFY /? did not show its help\n");
        ok(!*Result.Err, "VERIFY /? wrote to stderr: %s\n", Result.Err);
        ok(Result.Exit == 1, "VERIFY /? returned %lu\n", Result.Exit);
        if (RunCmd("verify on /?", NULL, &Other))
        {
            ok(!strcmp(Other.Out, Result.Out), "VERIFY on /? did not show the same help\n");
            ok(!*Other.Err, "VERIFY on /? wrote to stderr: %s\n", Other.Err);
            ok(Other.Exit == 1, "VERIFY on /? returned %lu\n", Other.Exit);
        }
    }
    CleanupDirs();
}

START_TEST(helpswitch)
{
    static const PCSTR Commands[] =
    {
        "break", "cls", "color", "endlocal", "exit", "path", "pause", "prompt", "setlocal", "shift", "title", "type",
        "ver", "verify", "vol"
    };
    static const struct
    {
        PCSTR Operands;
        BOOL Help;
        BOOL EchoHelp;
    } Cases[] =
    {
        { "/x /?", TRUE, TRUE }, { "x /?", TRUE, FALSE }, { "/ ?", TRUE, TRUE }, { "/,?", TRUE, TRUE },
        { "/;?", TRUE, TRUE }, { "/=?", TRUE, TRUE }, { "/\t?", TRUE, TRUE }, { "/\"x\" /?", TRUE, TRUE },
        { "/\"x\"/?", TRUE, TRUE }, { "\"x\" /?", TRUE, FALSE }, { "\"x\"/?", TRUE, FALSE }, { "//x/?", TRUE, FALSE },
        { "/x/?", TRUE, TRUE }, { "///?", TRUE, TRUE }, { "/?x", TRUE, TRUE }, { "x/?y", TRUE, FALSE },
        { "//?", FALSE, FALSE }, { "/ /?", FALSE, FALSE }, { "/;/?", FALSE, FALSE }, { "\"/?\"", FALSE, FALSE },
        { "/\"x/?\"", FALSE, FALSE }, { "\"x /?\"", FALSE, FALSE }
    };
    static const struct
    {
        PCSTR Operands;
        BOOL Help;
    } EchoCases[] =
    {
        { "/x y /?", FALSE }, { "/xy /?", TRUE }, { "/x /y /?", TRUE }, { "// /?", TRUE }, { "// x /?", FALSE },
        { "////?", FALSE }, { "/x//?", FALSE }, { "/x ///?", TRUE }, { "/\"x y\" /?", TRUE }, { "/x \"/?\"", FALSE },
        { "/,x /?", TRUE }, { "/ x/?", TRUE }, { ". /?", FALSE }
    };
    static const PCSTR HelpOnly[] =
    {
        "assoc", "call", "cd", "chdir", "copy", "date", "del", "dir", "erase", "ftype", "goto", "md", "mkdir", "mklink",
        "move", "popd", "pushd", "rd", "ren", "rename", "rmdir", "set", "time"
    };
    static const PCSTR Switches[] =
    {
        "/x", "x/y", "x,/y", "\"/x\"", "x \"/x\"", "x,\"/y\"", "\"/?\" x", "\"/\"x", "\"/"
    };
    static const PCSTR NoSwitches[] = { "x\"/x\"", "\"x/y\"", "\"\"/x\"", "\"x\"/y\"", "\" /x\"", "\"x y /z\"" };
    static CHAR Topics[ARRAYSIZE(Commands)][FILEOPS_OUTPUT_SIZE];
    CMD_RESULT Help, EchoHelp, Syntax, Result;
    CHAR Command[128];
    SIZE_T i, j;

    if (!SetupDirs("h"))
        return;

    if (!RunCmd("echo /?", NULL, &EchoHelp) || !RunCmd("ver /x", NULL, &Syntax))
    {
        CleanupDirs();
        return;
    }
    ok(*EchoHelp.Out && *Syntax.Err, "echo /? printed %s, ver /x printed %s\n", EchoHelp.Out, Syntax.Err);

    for (i = 0; i < ARRAYSIZE(Commands); ++i)
    {
        StringCbPrintfA(Command, sizeof(Command), "%s /?", Commands[i]);
        if (!RunCmd(Command, NULL, &Help))
            continue;
        ok(*Help.Out && !*Help.Err && Help.Exit == 1, "%s printed %s, %s and returned %lu\n", Command, Help.Out, Help.Err,
           Help.Exit);
        ok(strcmp(Help.Out, EchoHelp.Out) != 0, "%s printed the ECHO help\n", Command);
        StringCbCopyA(Topics[i], sizeof(Topics[i]), Help.Out);
        for (j = 0; j < i; ++j)
            ok(strcmp(Topics[i], Topics[j]) != 0, "%s printed the %s help\n", Command, Commands[j]);
        for (j = 0; j < ARRAYSIZE(Cases); ++j)
        {
            StringCbPrintfA(Command, sizeof(Command), "%s %s", Commands[i], Cases[j].Operands);
            if (!RunCmd(Command, NULL, &Result))
                continue;
            if (Cases[j].Help)
                ok(!strcmp(Result.Out, Help.Out) && !*Result.Err && Result.Exit == 1, "%s printed %s, %s and returned %lu\n",
                   Command, Result.Out, Result.Err, Result.Exit);
            else if (strcmp(Commands[i], "color"))
                ok(strcmp(Result.Out, Help.Out) != 0, "%s printed its help\n", Command);
            else
                ok(Result.Exit == 0, "%s returned %lu\n", Command, Result.Exit);
        }
    }

    for (i = 0; i < ARRAYSIZE(HelpOnly); ++i)
    {
        StringCbPrintfA(Command, sizeof(Command), "%s /?", HelpOnly[i]);
        if (!RunCmd(Command, NULL, &Help))
            continue;
        ok(*Help.Out && !*Help.Err && Help.Exit == 1, "%s printed %s, %s and returned %lu\n", Command, Help.Out, Help.Err,
           Help.Exit);
        for (j = 0; j < ARRAYSIZE(Cases); ++j)
        {
            if (!Cases[j].Help || (!strcmp(HelpOnly[i], "set") && Cases[j].Operands[0] != '/'))
                continue;
            StringCbPrintfA(Command, sizeof(Command), "cmd /d /c exit 7&%s %s&call exit %%^errorlevel%%", HelpOnly[i],
                            Cases[j].Operands);
            if (RunCmd(Command, NULL, &Result))
                ok(!strcmp(Result.Out, Help.Out) && !*Result.Err && Result.Exit == 7, "%s printed %s, %s and returned %lu\n",
                   Command, Result.Out, Result.Err, Result.Exit);
        }
    }

    for (j = 0; j < ARRAYSIZE(Cases) + ARRAYSIZE(EchoCases); ++j)
    {
        BOOL Extra = j >= ARRAYSIZE(Cases);
        BOOL Expected = Extra ? EchoCases[j - ARRAYSIZE(Cases)].Help : Cases[j].EchoHelp;

        StringCbPrintfA(Command, sizeof(Command), "echo %s", Extra ? EchoCases[j - ARRAYSIZE(Cases)].Operands : Cases[j].Operands);
        if (RunCmd(Command, NULL, &Result))
            ok((strcmp(Result.Out, EchoHelp.Out) == 0) == Expected && Result.Exit == (Expected ? 1 : 0),
               "%s printed %s and returned %lu\n", Command, Result.Out, Result.Exit);
    }

    for (i = 0; i < ARRAYSIZE(Commands); ++i)
    {
        if (strcmp(Commands[i], "cls") && strcmp(Commands[i], "type") && strncmp(Commands[i], "ver", 3) &&
            strcmp(Commands[i], "vol"))
            continue;
        for (j = 0; j < ARRAYSIZE(Switches) + ARRAYSIZE(NoSwitches); ++j)
        {
            BOOL Switch = j < ARRAYSIZE(Switches);

            StringCbPrintfA(Command, sizeof(Command), "%s %s", Commands[i],
                            Switch ? Switches[j] : NoSwitches[j - ARRAYSIZE(Switches)]);
            if (RunCmd(Command, NULL, &Result))
                ok((strcmp(Result.Err, Syntax.Err) == 0) == Switch, "%s printed %s\n", Command, Result.Err);
        }
    }
    CleanupDirs();
}

START_TEST(helpkeyword)
{
    static const struct
    {
        PCSTR Topic;
        DWORD Exit;
        PCSTR Forms[8];
        DWORD OtherExit;
        PCSTR Others[6];
    } Keywords[] =
    {
        { "if /?", 0, { "if/?", "@if /?", "(if /?)", "if /? " }, 1, { "if / ?", "if /x /?", "if \"/?\"", "if /?x", "if /? x" } },
        { "for /?", 0, { "for/?", "for /?x", "(for /?)", "for /? " }, 1,
          { "for / ?", "for /x /?", "for \"/?\"", "for /f /?", "for /? x" } },
        { "rem /?", 0, { "rem/?", "rem x/?", "rem /x/?", "rem /?x", "rem ,/?", "rem ///?" }, 0,
          { "rem / ?", "rem /x /?", "rem x /?", "rem \"/?\"", "rem //?" } },
        { "start /?", 1, { "start/?", "start /b /?", "start /b/?", "start \"t\" /?", "start \"t\" /b /?", "start /?x" } },
    };
    static CHAR Topics[ARRAYSIZE(Keywords)][FILEOPS_OUTPUT_SIZE];
    CMD_RESULT Help, Result;
    CHAR Batch[256];
    SIZE_T i, j;

    if (!SetupDirs("k"))
        return;

    for (i = 0; i < ARRAYSIZE(Keywords); ++i)
    {
        if (!RunCmd(Keywords[i].Topic, NULL, &Help))
            continue;
        ok(*Help.Out && !*Help.Err && Help.Exit == Keywords[i].Exit, "%s printed %s, %s and returned %lu\n",
           Keywords[i].Topic, Help.Out, Help.Err, Help.Exit);
        StringCbCopyA(Topics[i], sizeof(Topics[i]), Help.Out);
        for (j = 0; j < i; ++j)
            ok(strcmp(Topics[i], Topics[j]) != 0, "%s printed the same as %s\n", Keywords[i].Topic, Keywords[j].Topic);

        for (j = 0; j < ARRAYSIZE(Keywords[i].Forms) && Keywords[i].Forms[j]; ++j)
        {
            CheckCmd(Keywords[i].Forms[j], NULL, Help.Out, "", Keywords[i].Exit);
            StringCbPrintfA(Batch, sizeof(Batch), "@echo off\r\ncmd /d /c exit 7\r\n%s\r\nexit /b %%errorlevel%%\r\n",
                            Keywords[i].Forms[j]);
            WriteText("keyword.cmd", Batch);
            CheckCmd("keyword.cmd", NULL, Help.Out, "", 7);
        }
        for (j = 0; j < ARRAYSIZE(Keywords[i].Others) && Keywords[i].Others[j]; ++j)
        {
            if (RunCmd(Keywords[i].Others[j], NULL, &Result))
                ok(!*Result.Out && Result.Exit == Keywords[i].OtherExit, "%s printed %s and returned %lu\n",
                   Keywords[i].Others[j], Result.Out, Result.Exit);
        }
    }
    CleanupDirs();
}
