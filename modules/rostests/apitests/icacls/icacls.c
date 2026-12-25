/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pins the output, exit codes and access control lists of icacls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winbase.h>
#include <aclapi.h>
#include <sddl.h>
#include <strsafe.h>

#define DONE(Good, Bad) "Successfully processed " #Good " files; Failed processing " #Bad " files\n"
#define FILE_DONE "processed file: m.txt\n" DONE(1, 0)
#define DIR_DONE "processed file: d\n" DONE(1, 0)
#define NOT_MAPPED "No mapping between account names and security IDs was done.\n"
#define BAD_SID "The security ID structure is invalid.\n"
#define NO_SID "No files with a matching SID was found\n"
#define NOT_FOUND "The system cannot find the file specified.\n"

typedef struct _COMMAND
{
    PCSTR Arguments;
    DWORD ExitCode;
    PCSTR Output;
    PCSTR Error;
    PCSTR File;
    PCSTR Dacl;
} COMMAND;

static CHAR Directory[MAX_PATH];

static void ReadOutput(HANDLE File, PSTR Buffer, DWORD Size)
{
    DWORD Read = 0, i, Used = 0;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ReadFile(File, Buffer, Size - 1, &Read, NULL);
    for (i = 0; i < Read; i++)
    {
        if (Buffer[i] != '\r')
            Buffer[Used++] = Buffer[i];
    }
    Buffer[Used] = 0;
}

static HANDLE CreateOutput(PCSTR Name)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    HANDLE File = CreateFileA(Name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes,
                              CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Name, GetLastError());
    return File;
}

static BOOL RunIcacls(PCSTR Arguments, PDWORD ExitCode, PSTR Output, DWORD OutputSize, PSTR Error, DWORD ErrorSize)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Path[MAX_PATH], Command[1024];
    BOOL Started;

    StringCchPrintfA(Command, _countof(Command), "icacls %s", Arguments);
    StringCchPrintfA(Path, _countof(Path), "%s.out", Directory);
    Startup.hStdOutput = CreateOutput(Path);
    StringCchPrintfA(Path, _countof(Path), "%s.err", Directory);
    Startup.hStdError = CreateOutput(Path);
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Started = CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, Directory, &Startup, &Process);
    if (Started)
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, ExitCode);
        CloseHandle(Process.hProcess);
        CloseHandle(Process.hThread);
        ReadOutput(Startup.hStdOutput, Output, OutputSize);
        ReadOutput(Startup.hStdError, Error, ErrorSize);
    }
    CloseHandle(Startup.hStdOutput);
    CloseHandle(Startup.hStdError);
    return Started;
}

static void GetDacl(PCSTR Name, PSTR Buffer, SIZE_T Size)
{
    CHAR Path[MAX_PATH];
    PSECURITY_DESCRIPTOR Descriptor;
    PSTR Text;

    StringCchCopyA(Buffer, Size, "?");
    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Name);
    if (GetNamedSecurityInfoA(Path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &Descriptor))
        return;
    if (ConvertSecurityDescriptorToStringSecurityDescriptorA(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION,
                                                             &Text, NULL))
    {
        StringCchCopyA(Buffer, Size, Text);
        LocalFree(Text);
    }
    LocalFree(Descriptor);
}

static void CreateItem(PCSTR Name, BOOL IsDirectory)
{
    CHAR Path[MAX_PATH];
    HANDLE File;
    BOOL Ret;

    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Name);
    if (IsDirectory)
    {
        Ret = CreateDirectoryA(Path, NULL);
        ok(Ret, "%s: error %lu\n", Path, GetLastError());
        return;
    }
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static void SetFileText(PCSTR Name, PCSTR Text)
{
    PSECURITY_DESCRIPTOR Descriptor;
    CHAR Path[MAX_PATH];
    BOOL Ret;

    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Name);
    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorA(Text, SDDL_REVISION_1, &Descriptor, NULL);
    ok(Ret, "%s: error %lu\n", Text, GetLastError());
    if (!Ret)
        return;
    Ret = SetFileSecurityA(Path, DACL_SECURITY_INFORMATION, Descriptor);
    ok(Ret, "%s: error %lu\n", Path, GetLastError());
    LocalFree(Descriptor);
}

static void RunCommands(const COMMAND *Commands, ULONG Count)
{
    static CHAR Output[16384], Error[4096], Dacl[4096];
    DWORD ExitCode;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (!RunIcacls(Commands[i].Arguments, &ExitCode, Output, sizeof(Output), Error, sizeof(Error)))
        {
            ok(FALSE, "icacls %s: error %lu\n", Commands[i].Arguments, GetLastError());
            continue;
        }
        ok(ExitCode == Commands[i].ExitCode, "icacls %s: exit code %lu\n", Commands[i].Arguments, ExitCode);
        if (Commands[i].Output)
            ok(!strcmp(Output, Commands[i].Output), "icacls %s: output \"%s\"\n", Commands[i].Arguments, Output);
        ok(!strcmp(Error, Commands[i].Error), "icacls %s: error output \"%s\"\n", Commands[i].Arguments, Error);
        if (Commands[i].File)
        {
            GetDacl(Commands[i].File, Dacl, _countof(Dacl));
            ok(!strcmp(Dacl, Commands[i].Dacl), "icacls %s: DACL %s\n", Commands[i].Arguments, Dacl);
        }
    }
}

static void Test_Parameters(void)
{
#define BAD(Arguments, Parameter) { "m.txt " Arguments, 87, "", "Invalid parameter \"" Parameter "\"\n" }
    static const COMMAND Commands[] =
    {
        { "", ERROR_BAD_ARGUMENTS, NULL, "" },
        { "/?", 0, NULL, "" },
        { "/T", 87, NULL, "First parameter must be a file name pattern or \"/?\"\n" },
        BAD("/bogus", "/bogus"),
        BAD("d", "d"),
        BAD("/grant", "/grant"),
        BAD("/grant *S-1-1-0", "*S-1-1-0"),
        BAD("/grant *S-1-1-0:", "*S-1-1-0:"),
        BAD("/grant *S-1-1-0:Q", "*S-1-1-0:Q"),
        BAD("/grant *S-1-1-0:X", "*S-1-1-0:X"),
        BAD("/grant *S-1-1-0:(R", "*S-1-1-0:(R"),
        BAD("/grant *S-1-1-0:(R,)", "*S-1-1-0:(R,)"),
        BAD("/grant *S-1-1-0:(F))", "*S-1-1-0:(F))"),
        BAD("/grant *S-1-1-0:()", "*S-1-1-0:()"),
        BAD("/grant *S-1-1-0:(I)R", "*S-1-1-0:(I)R"),
        BAD("/grant *S-1-1-0:(RX)(W)", "*S-1-1-0:(RX)(W)"),
        BAD("/deny *S-1-1-0:N", "*S-1-1-0:N"),
        BAD("/remove", "/remove"),
        BAD("/save", "/save"),
        BAD("/restore", "/restore"),
        BAD("/findsid", "/findsid"),
        BAD("/setowner", "/setowner"),
        BAD("/setintegritylevel", "/setintegritylevel"),
        BAD("/inheritance:x", "/inheritance:x"),
        BAD("/verify /grant *S-1-1-0:R", "/grant"),
        BAD("/grant *S-1-1-0:R /verify", "/verify"),
        BAD("/remove *S-1-1-0 /reset", "/reset"),
        BAD("/verify /verify", "/verify"),
        { "m.txt /grant nosuch1:R nosuch2:R", 1332, DONE(0, 1), "nosuch1: " NOT_MAPPED },
        { "m.txt /grant S-1-1-0:R", 1332, DONE(0, 1), "S-1-1-0: " NOT_MAPPED },
        { "m.txt /grant *S-1-5-21-1-2-3-4:R", 1332, DONE(0, 1), "*S-1-5-21-1-2-3-4: " NOT_MAPPED },
        { "m.txt /remove nosuch1", 1332, DONE(0, 0), "" },
        { "m.txt /setowner nosuch1", 1332, DONE(0, 0), NOT_MAPPED },
        { "m.txt /findsid *S-1-5-21-1-2-3-4", 1332, NO_SID DONE(0, 0), "" },
        { "d /findsid nosuch1 /T", 1332, NO_SID DONE(0, 0), "" },
        { "m.txt /findsid *bogus", 1337, NO_SID DONE(0, 0), "" },
        { "m.txt /grant *bogus:R", 1337, DONE(0, 1), "*bogus: " BAD_SID },
        { "m.txt /remove *bogus", 1337, DONE(0, 0), "" },
        { "m.txt /setowner *bogus", 1337, DONE(0, 0), BAD_SID },
        { "m.txt /setintegritylevel M X", 87, DONE(0, 1), "X: The parameter is incorrect.\n" },
        { "m.txt /save nodir\\a", 87, DONE(0, 0), "No such file or directory\n" },
        { "nosuch", 2, DONE(0, 1), "nosuch: " NOT_FOUND },
        { "nosuch /reset /C", 0, DONE(0, 1), "nosuch: " NOT_FOUND },
        { "nodir\\x", 3, DONE(0, 1), "nodir\\x: The system cannot find the path specified.\n" },
        { "d\\*.zzz /verify", 2, DONE(0, 1), "d\\*.zzz: " NOT_FOUND },
    };
#undef BAD

    RunCommands(Commands, _countof(Commands));
}

static void Test_FileEdits(void)
{
#define EDIT(Arguments, Dacl) { "m.txt " Arguments, 0, FILE_DONE, "", "m.txt", Dacl }
    static const COMMAND Commands[] =
    {
        EDIT("/inheritance:r", "D:PAI"),
        { "m.txt", 0, "m.txt \n" DONE(1, 0), "" },
        EDIT("/grant:r *S-1-5-32-545:F", "D:PAI(A;;FA;;;BU)"),
        EDIT("/grant *S-1-1-0:R *S-1-5-11:RX *S-1-5-7:(X)",
             "D:PAI(A;;WP;;;AN)(A;;0x1200a9;;;AU)(A;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/GRANT *s-1-5-11:(de)", "D:PAI(A;;WP;;;AN)(A;;0x1300a9;;;AU)(A;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant:r *S-1-1-0:W", "D:PAI(A;;WP;;;AN)(A;;0x1300a9;;;AU)(A;;0x100116;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant:r *S-1-5-11:R *S-1-5-11:(X)", "D:PAI(A;;WP;;;AN)(A;;WP;;;AU)(A;;0x100116;;;WD)(A;;FA;;;BU)"),
        EDIT("/deny *S-1-1-0:R", "D:PAI(D;;FR;;;WD)(A;;WP;;;AN)(A;;WP;;;AU)(A;;0x100116;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant *S-1-1-0:F", "D:PAI(A;;WP;;;AN)(A;;WP;;;AU)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/deny *S-1-1-0:W", "D:PAI(D;;0x100116;;;WD)(A;;WP;;;AN)(A;;WP;;;AU)(A;;0x1f00e9;;;WD)(A;;FA;;;BU)"),
        { "m.txt", 0,
          "m.txt Everyone:(DENY)(W)\n"
          "      NT AUTHORITY\\ANONYMOUS LOGON:(X)\n"
          "      NT AUTHORITY\\Authenticated Users:(X)\n"
          "      Everyone:(RX,D,WDAC,WO,DC)\n"
          "      BUILTIN\\Users:(F)\n"
          "\n" DONE(1, 0), "" },
        EDIT("/deny *S-1-5-11:F", "D:PAI(D;;FA;;;AU)(D;;0x100116;;;WD)(A;;WP;;;AN)(A;;0x1f00e9;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant *S-1-5-11:F", "D:PAI(D;;0x100116;;;WD)(A;;FA;;;AU)(A;;WP;;;AN)(A;;0x1f00e9;;;WD)(A;;FA;;;BU)"),
        EDIT("/remove:d *S-1-5-11 *S-1-1-0", "D:PAI(A;;FA;;;AU)(A;;WP;;;AN)(A;;0x1f00e9;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant *S-1-5-7:R /deny *S-1-5-7:R",
             "D:PAI(D;;FR;;;AN)(A;;FA;;;AU)(A;;0x100020;;;AN)(A;;0x1f00e9;;;WD)(A;;FA;;;BU)"),
        EDIT("/remove:g *S-1-5-7 /remove *S-1-5-11 *S-1-1-0", "D:PAI(D;;FR;;;AN)(A;;FA;;;BU)"),
        EDIT("/remove *S-1-5-7 /grant *S-1-1-0:R", "D:PAI(A;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/deny *S-1-1-0:F", "D:PAI(D;;FA;;;WD)(A;;FA;;;BU)"),
        { "m.txt", 0, "m.txt Everyone:(N)\n      BUILTIN\\Users:(F)\n\n" DONE(1, 0), "" },
        EDIT("/grant *S-1-1-0:R", "D:PAI(D;;0x1d0176;;;WD)(A;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant *S-1-1-0:(X)", "D:PAI(D;;0x1d0156;;;WD)(A;;0x1200a9;;;WD)(A;;FA;;;BU)"),
        EDIT("/remove *S-1-1-0 /deny *S-1-1-0:R *S-1-1-0:R", "D:PAI(D;;FR;;;WD)(D;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/remove *S-1-1-0 /grant *S-1-1-0:(OI)R", "D:PAI(A;;FA;;;BU)"),
        EDIT("/grant:r *S-1-1-0:(GR)", "D:PAI(A;;FR;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant:r *S-1-1-0:(GW)", "D:PAI(A;;FW;;;WD)(A;;FA;;;BU)"),
        { "m.txt /Q", 0, "m.txt Everyone:(W,Rc)\n      BUILTIN\\Users:(F)\n\n" DONE(1, 0), "" },
        EDIT("/grant:r *S-1-1-0:(GE)", "D:PAI(A;;FX;;;WD)(A;;FA;;;BU)"),
        { "m.txt", 0, "m.txt Everyone:(Rc,S,X,RA)\n      BUILTIN\\Users:(F)\n\n" DONE(1, 0), "" },
        EDIT("/grant:r *S-1-1-0:RXW", "D:PAI(A;;0x1201bf;;;WD)(A;;FA;;;BU)"),
        EDIT("/grant:r *S-1-1-0:RWD", "D:PAI(A;;0x13019f;;;WD)(A;;FA;;;BU)"),
        { "m.txt", 0, "m.txt Everyone:(R,W,D)\n      BUILTIN\\Users:(F)\n\n" DONE(1, 0), "" },
        EDIT("/grant:r *S-1-1-0:(AS,MA,S,WO,RC,DE)", "D:PAI(A;;0x1b0000;;;WD)(A;;FA;;;BU)"),
        { "m.txt", 0, "m.txt Everyone:(D,Rc,WO)\n      BUILTIN\\Users:(F)\n\n" DONE(1, 0), "" },
        EDIT("/grant:r *S-1-1-0:(MA)", "D:PAI(A;;FA;;;BU)"),
        EDIT("/grant:r Everyone:M", "D:PAI(A;;0x1301bf;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/grant *S-1-5-32-545:F *S-1-5-11:R /inheritance:d", "D:PAI(A;;FR;;;AU)(A;;FA;;;BU)(A;;FA;;;WD)"),
        EDIT("/inheritance:e", "D:AI(A;;FR;;;AU)(A;;FA;;;BU)(A;;FA;;;WD)(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d", "D:PAI(A;;FR;;;AU)(A;;FA;;;BU)(A;;FA;;;WD)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /remove *S-1-1-0", "D:PAI(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /deny *S-1-1-0:W", "D:PAI(D;;0x100116;;;WD)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /grant:r *S-1-1-0:R", "D:PAI(A;;FR;;;WD)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /grant *S-1-1-0:R", "D:PAI(A;;FR;;;WD)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /deny *S-1-5-7:W", "D:PAI(D;;0x100116;;;AN)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
        EDIT("/inheritance:d /remove:g *S-1-1-0 /grant *S-1-5-7:R", "D:PAI(A;;FR;;;AN)(A;;FA;;;WD)(A;;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)"),
    };
#undef EDIT

    RunCommands(Commands, _countof(Commands));
}

static void Test_DirectoryEdits(void)
{
#define EDIT(Arguments, Dacl) { "d " Arguments, 0, DIR_DONE, "", "d", Dacl }
    static const COMMAND Commands[] =
    {
        EDIT("/inheritance:r /grant:r *S-1-5-32-545:(OI)(CI)F /grant *S-1-1-0:F",
             "D:PAI(A;;FA;;;WD)(A;OICI;FA;;;BU)"),
        { "d\\a.txt", 0, "d\\a.txt BUILTIN\\Users:(I)(F)\n\n" DONE(1, 0), "", "d\\a.txt", "D:AI(A;ID;FA;;;BU)" },
        EDIT("/grant *S-1-5-11:(CI)W *S-1-5-11:(OI)(OI)R *S-1-5-11:(X)",
             "D:PAI(A;;WP;;;AU)(A;;FA;;;WD)(A;OI;FR;;;AU)(A;CI;0x100116;;;AU)(A;OICI;FA;;;BU)"),
        EDIT("/grant:r *S-1-5-11:(CI)RX",
             "D:PAI(A;;WP;;;AU)(A;;FA;;;WD)(A;OI;FR;;;AU)(A;CI;0x1200a9;;;AU)(A;OICI;FA;;;BU)"),
        EDIT("/deny *S-1-5-7:(OI)(CI)R *S-1-5-11:(OI)R",
             "D:PAI(D;OI;FR;;;AU)(D;OICI;FR;;;AN)(A;;WP;;;AU)(A;;FA;;;WD)(A;CI;0x1200a9;;;AU)(A;OICI;FA;;;BU)"),
        { "d", 0,
          "d NT AUTHORITY\\Authenticated Users:(OI)(DENY)(R)\n"
          "  NT AUTHORITY\\ANONYMOUS LOGON:(OI)(CI)(DENY)(R)\n"
          "  NT AUTHORITY\\Authenticated Users:(X)\n"
          "  Everyone:(F)\n"
          "  NT AUTHORITY\\Authenticated Users:(CI)(RX)\n"
          "  BUILTIN\\Users:(OI)(CI)(F)\n"
          "\n" DONE(1, 0), "" },
        EDIT("/remove *S-1-5-11 *S-1-5-7 /grant *S-1-5-11:(OI)(CI)(GR,GE)",
             "D:PAI(A;;FA;;;WD)(A;;0x1200a9;;;AU)(A;OICIIO;GXGR;;;AU)(A;OICI;FA;;;BU)"),
        EDIT("/reset", "D:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)"),
        EDIT("/grant *S-1-5-11:(OI)(CI)(NP)R",
             "D:AI(A;OICINP;FR;;;AU)(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)"),
        { "d\\s", 0,
          "d\\s NT AUTHORITY\\Authenticated Users:(I)(R)\n"
          "    Everyone:(I)(OI)(CI)(F)\n"
          "    BUILTIN\\Users:(I)(OI)(CI)(F)\n"
          "\n" DONE(1, 0), "", "d\\s\\c.txt", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)" },
        EDIT("/reset", "D:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)"),
    };
#undef EDIT

    RunCommands(Commands, _countof(Commands));
}

static void Test_Patterns(void)
{
    static const COMMAND Commands[] =
    {
        { "d /verify", 0, DIR_DONE, "" },
        { "d\\* /verify", 0,
          "processed file: d\\a.txt\nprocessed file: d\\m.txt\nprocessed file: d\\s\n" DONE(3, 0), "" },
        { "d /verify /T", 0,
          "processed file: d\nprocessed file: d\\a.txt\nprocessed file: d\\m.txt\nprocessed file: d\\s\n"
          "processed file: d\\s\\c.txt\nprocessed file: d\\s\\u\nprocessed file: d\\s\\u\\z.txt\n" DONE(7, 0), "" },
        { "d\\*.txt /verify /T", 0,
          "processed file: d\\a.txt\nprocessed file: d\\m.txt\nprocessed file: d\\s\\c.txt\n"
          "processed file: d\\s\\u\\z.txt\n" DONE(4, 0), "" },
        { "m.txt /verify /T", 0, "processed file: m.txt\nprocessed file: d\\m.txt\n" DONE(2, 0), "" },
        { "d\\u /verify /T", 0, "processed file: d\\s\\u\nprocessed file: d\\s\\u\\z.txt\n" DONE(2, 0), "" },
        { "d\\u* /verify /T", 0, "processed file: d\\s\\u\n" DONE(1, 0), "" },
        { ". /verify", 0, "processed file: .\n" DONE(1, 0), "" },
        { "d\\ /verify", 0, "processed file: d\\\n" DONE(1, 0), "" },
        { "d /verify /T /Q", 0, DONE(0, 0), "" },
        { "d /reset /T /Q", 0, DONE(7, 0), "" },
        { "d /findsid *S-1-1-0", 0, "SID Found: d.\n" DONE(1, 0), "" },
        { "d /findsid *S-1-5-7 /T", 0, "No files with a matching SID was found\n" DONE(7, 0), "" },
    };
    static const COMMAND BadOrder[] =
    {
        { "m.txt /verify", 0, "m.txt: Ace entries not in canonical order.\n" DONE(0, 0), "" },
        { "m.txt /reset", 0, FILE_DONE, "" },
    };

    RunCommands(Commands, _countof(Commands));
    SetFileText("m.txt", "D:P(A;;FA;;;WD)(D;;FR;;;AN)");
    RunCommands(BadOrder, _countof(BadOrder));
}

static BOOL HasRestorePrivilege(void)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    BOOL Ret = FALSE;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    if (LookupPrivilegeValueA(NULL, "SeRestorePrivilege", &Privileges.Privileges[0].Luid))
        Ret = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Ret;
}

static void Test_SaveRestore(void)
{
    static const WCHAR Expected[] =
        L"d\r\nD:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)\r\n"
        L"d\\a.txt\r\nD:PAI(A;;FR;;;AN)(A;;FA;;;WD)(A;;FA;;;BU)\r\n"
        L"d\\m.txt\r\nD:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)\r\n"
        L"d\\s\r\nD:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)\r\n"
        L"d\\s\\c.txt\r\nD:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)\r\n"
        L"d\\s\\u\r\nD:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)\r\n"
        L"d\\s\\u\\z.txt\r\nD:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)\r\n";
    static const COMMAND Save[] =
    {
        { "d\\a.txt /inheritance:d /grant *S-1-5-7:R", 0, "processed file: d\\a.txt\n" DONE(1, 0), "" },
        { "d /save saved /T", 0,
          "processed file: d\nprocessed file: d\\a.txt\nprocessed file: d\\m.txt\nprocessed file: d\\s\n"
          "processed file: d\\s\\c.txt\nprocessed file: d\\s\\u\nprocessed file: d\\s\\u\\z.txt\n" DONE(7, 0), "" },
        { "d\\a.txt /reset", 0, "processed file: d\\a.txt\n" DONE(1, 0), "",
          "d\\a.txt", "D:AI(A;ID;FA;;;WD)(A;ID;FA;;;BU)" },
        { "d\\s /save short /Q", 0, DONE(0, 0), "" },
    };
    static const COMMAND Denied[] =
    {
        { ". /restore saved", 1300, DONE(0, 0), "Not all privileges or groups referenced are assigned to the caller.\n" },
    };
    static const COMMAND Restore[] =
    {
        { ". /restore saved /Q", 0, DONE(7, 0), "", "d\\a.txt", "D:PAI(A;;FR;;;AN)(A;;FA;;;WD)(A;;FA;;;BU)" },
        { ". /substitute *S-1-5-7 *S-1-5-11 /restore saved /Q", 0, DONE(7, 0), "",
          "d\\a.txt", "D:PAI(A;;FR;;;AU)(A;;FA;;;WD)(A;;FA;;;BU)" },
        { ". /restore nosuch1", 2, DONE(0, 0), "No such file or directory\n" },
        { ". /restore nosuch1\\saved /C", 2, DONE(0, 0), "No such file or directory\n" },
        { ". /restore d", 2, DONE(0, 0), "Permission denied\n" },
    };
    static const WCHAR Short[] = L"s\r\nD:AI(A;OICIID;FA;;;WD)(A;OICIID;FA;;;BU)\r\n";
    WCHAR Saved[1024];
    CHAR Path[MAX_PATH];
    DWORD Read, Pass;
    HANDLE File;

    RunCommands(Save, _countof(Save));
    for (Pass = 0; Pass < 2; Pass++)
    {
        StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Pass ? "short" : "saved");
        File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", Path, GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            continue;
        ZeroMemory(Saved, sizeof(Saved));
        ReadFile(File, Saved, sizeof(Saved) - sizeof(WCHAR), &Read, NULL);
        CloseHandle(File);
        ok(!wcscmp(Saved, Pass ? Short : Expected), "%s: %ls\n", Path, Saved);
    }

    if (HasRestorePrivilege())
        RunCommands(Restore, _countof(Restore));
    else
        RunCommands(Denied, _countof(Denied));
}

static void CheckOwner(PCSTR Name, PCSTR Expected)
{
    PSECURITY_DESCRIPTOR Descriptor;
    CHAR Path[MAX_PATH];
    LPSTR Owner = NULL;
    PSID Sid;
    DWORD Error;

    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Name);
    Error = GetNamedSecurityInfoA(Path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &Sid, NULL, NULL, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "%s: error %lu\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(ConvertSidToStringSidA(Sid, &Owner), "%s: error %lu\n", Name, GetLastError());
    ok(Owner && !strcmp(Owner, Expected), "%s: owner %s, expected %s\n", Name, Owner ? Owner : "(none)", Expected);
    LocalFree(Owner);
    LocalFree(Descriptor);
}

static void Test_SetOwner(void)
{
    static const COMMAND Allowed[] =
    {
        { "m.txt /setowner *S-1-5-18", 0, "processed file: m.txt\n" DONE(1, 0), "" },
        { "d /setowner *S-1-5-7 /T", 0,
          "processed file: d\nprocessed file: d\\a.txt\nprocessed file: d\\m.txt\nprocessed file: d\\s\n"
          "processed file: d\\s\\c.txt\nprocessed file: d\\s\\u\nprocessed file: d\\s\\u\\z.txt\n" DONE(7, 0), "" },
        { "d\\s /setowner *S-1-5-18 /Q", 0, DONE(1, 0), "" },
    };
    static const COMMAND Denied[] =
    {
        { "m.txt /setowner *S-1-5-18", 1307, DONE(0, 1), "m.txt: This security ID may not be assigned as the owner of this object.\n" },
    };

    if (!HasRestorePrivilege())
    {
        RunCommands(Denied, _countof(Denied));
        return;
    }
    RunCommands(Allowed, _countof(Allowed));
    CheckOwner("m.txt", "S-1-5-18");
    CheckOwner("d", "S-1-5-7");
    CheckOwner("d\\s", "S-1-5-18");
    CheckOwner("d\\s\\c.txt", "S-1-5-7");
    CheckOwner("d\\s\\u\\z.txt", "S-1-5-7");
}

static void DeleteTree(void)
{
    static const PCSTR Names[] =
    {
        "m.txt", "saved", "short", "d\\a.txt", "d\\m.txt", "d\\s\\c.txt", "d\\s\\u\\z.txt",
        "d\\s\\u", "d\\s", "d"
    };
    CHAR Path[MAX_PATH];
    ULONG i;

    for (i = 0; i < _countof(Names); i++)
    {
        StringCchPrintfA(Path, _countof(Path), "%s\\%s", Directory, Names[i]);
        if (!DeleteFileA(Path))
            RemoveDirectoryA(Path);
    }
    RemoveDirectoryA(Directory);
}

START_TEST(icacls)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    CHAR Temp[MAX_PATH];
    BOOL Ret;

    GetTempPathA(_countof(Temp), Temp);
    StringCchPrintfA(Directory, _countof(Directory), "%sicacls%lu", Temp, GetCurrentProcessId());
    Ret = ConvertStringSecurityDescriptorToSecurityDescriptorA("D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;BU)", SDDL_REVISION_1,
                                                               &Attributes.lpSecurityDescriptor, NULL);
    ok(Ret, "error %lu\n", GetLastError());
    Ret = CreateDirectoryA(Directory, &Attributes);
    ok(Ret, "%s: error %lu\n", Directory, GetLastError());
    LocalFree(Attributes.lpSecurityDescriptor);
    if (!Ret)
        return;

    CreateItem("d", TRUE);
    CreateItem("d\\s", TRUE);
    CreateItem("d\\s\\u", TRUE);
    CreateItem("m.txt", FALSE);
    CreateItem("d\\a.txt", FALSE);
    CreateItem("d\\m.txt", FALSE);
    CreateItem("d\\s\\c.txt", FALSE);
    CreateItem("d\\s\\u\\z.txt", FALSE);

    Test_Parameters();
    Test_FileEdits();
    Test_DirectoryEdits();
    Test_Patterns();
    Test_SaveRestore();
    Test_SetOwner();
    DeleteTree();
}
