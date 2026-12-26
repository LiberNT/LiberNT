/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What cacls prints, returns and stores
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winbase.h>
#include <sddl.h>
#include <strsafe.h>

#define ROOT "C:\\caclstst"

typedef struct _CACLS_CASE
{
    PCSTR File;
    PCSTR Folder;
    PCSTR Arguments;
    PCSTR Input;
    DWORD ExitCode;
    PCSTR Output;
    PCSTR FileAfter;
    PCSTR FolderAfter;
} CACLS_CASE;

static const CACLS_CASE s_Cases[] =
{
#include "OutputCases.h"
};

static BOOL SetDacl(PCSTR Path, PCSTR Sddl)
{
    PSECURITY_DESCRIPTOR Descriptor;
    BOOL Ret;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(Sddl, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    Ret = SetFileSecurityA(Path, DACL_SECURITY_INFORMATION, Descriptor);
    LocalFree(Descriptor);
    return Ret;
}

static void GetDacl(PCSTR Path, PSTR Text, SIZE_T Size)
{
    BYTE Descriptor[4096];
    DWORD Needed;
    PSTR Sddl;

    StringCchCopyA(Text, Size, "?");
    if (!GetFileSecurityA(Path, DACL_SECURITY_INFORMATION, Descriptor, sizeof(Descriptor), &Needed) ||
        !ConvertSecurityDescriptorToStringSecurityDescriptorA(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Sddl, NULL))
        return;
    StringCchCopyA(Text, Size, Sddl);
    LocalFree(Sddl);
}

static BOOL MakeFile(PCSTR Path)
{
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

#define LIMIT 300000  /* only a test that fails waits this long */

static VOID CALLBACK EndProgram(PVOID Process, BOOLEAN TimedOut)
{
    if (TimedOut)
        TerminateProcess(Process, WAIT_TIMEOUT);
}

static DWORD RunCacls(PCSTR Arguments, PCSTR Input, PSTR Output, DWORD Size)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    CHAR Command[1024], System[MAX_PATH], Rest[256];
    HANDLE InRead, InWrite, OutRead, OutWrite, Watch = NULL;
    DWORD Exit = MAXDWORD, Done, Total = 0, i, Used = 0;

    GetModuleFileNameA(NULL, System, _countof(System));
    *strrchr(System, '\\') = ANSI_NULL;
    StringCchPrintfA(Command, _countof(Command), "%s\\cacls.exe", System);
    if (GetFileAttributesA(Command) == INVALID_FILE_ATTRIBUTES)
        GetSystemDirectoryA(System, _countof(System));
    StringCchPrintfA(Command, _countof(Command), "\"%s\\cacls.exe\" %s", System, Arguments);
    Output[0] = ANSI_NULL;
    if (!CreatePipe(&InRead, &InWrite, &Inherit, 0))
    {
        ok(0, "no pipe, error %lu\n", GetLastError());
        return Exit;
    }
    if (!CreatePipe(&OutRead, &OutWrite, &Inherit, 0))
    {
        ok(0, "no pipe, error %lu\n", GetLastError());
        CloseHandle(InRead);
        CloseHandle(InWrite);
        return Exit;
    }
    SetHandleInformation(InWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(OutRead, HANDLE_FLAG_INHERIT, 0);
    if (Input)
        WriteFile(InWrite, Input, (DWORD)strlen(Input), &Done, NULL);
    CloseHandle(InWrite);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InRead;
    Startup.hStdOutput = Startup.hStdError = OutWrite;
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, ROOT, &Startup, &Process))
    {
        ok(0, "%s: error %lu\n", Command, GetLastError());
        CloseHandle(OutWrite);
    }
    else
    {
        CloseHandle(OutWrite);
        ok(RegisterWaitForSingleObject(&Watch, Process.hProcess, EndProgram, Process.hProcess, LIMIT, WT_EXECUTEONLYONCE),
           "the program is not watched, error %lu\n", GetLastError());
        if (!Watch)
            TerminateProcess(Process.hProcess, WAIT_TIMEOUT);
        while (Total < Size - 1 && ReadFile(OutRead, Output + Total, Size - 1 - Total, &Done, NULL) && Done)
            Total += Done;
        /* the program can only end when somebody reads all it prints */
        while (Total == Size - 1 && ReadFile(OutRead, Rest, sizeof(Rest), &Done, NULL) && Done)
            ok(0, "%lu bytes more than there is room for\n", Done);
        ok(WaitForSingleObject(Process.hProcess, LIMIT) == WAIT_OBJECT_0, "the program does not end\n");
        if (Watch)
            UnregisterWaitEx(Watch, INVALID_HANDLE_VALUE);
        ok(GetExitCodeProcess(Process.hProcess, &Exit), "no exit code, error %lu\n", GetLastError());
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    for (i = 0; i < Total; i++)
    {
        if (Output[i] != '\r')
            Output[Used++] = Output[i];
    }
    Output[Used] = ANSI_NULL;
    CloseHandle(InRead);
    CloseHandle(OutRead);
    return Exit;
}

static void Dump(PCSTR What, PCSTR Text)
{
    CHAR Line[512];
    SIZE_T Used = 0;

    for (;; Text++)
    {
        if (*Text == '\n' || !*Text || Used >= sizeof(Line) - 2)
        {
            Line[Used] = ANSI_NULL;
            printf("%s|%s|%s\n", What, Line, *Text == '\n' ? "n" : "");
            Used = 0;
            if (!*Text)
                break;
            if (*Text == '\n')
                continue;
        }
        Line[Used++] = *Text;
    }
}

START_TEST(Output)
{
    static CHAR Output[16384];
    CHAR File[1024], Folder[1024];
    DWORD Flags, Exit, i;

    if (!GetVolumeInformationA("C:\\", NULL, 0, NULL, NULL, &Flags, NULL, 0) || !(Flags & FILE_PERSISTENT_ACLS))
    {
        skip("The volume keeps no access lists\n");
        return;
    }
    if (!CreateDirectoryA(ROOT, NULL))
    {
        ok(0, "error %lu\n", GetLastError());
        return;
    }
    ok(SetDacl(ROOT, "D:(A;OICIID;FA;;;BA)(A;OICIID;FA;;;SY)(A;OICIID;0x1200a9;;;BU)(A;ID;0x1301bf;;;AU)(A;OICIIOID;SDGXGWGR;;;AU)"),
       "error %lu\n", GetLastError());
    ok(CreateDirectoryA(ROOT "\\d", NULL), "error %lu\n", GetLastError());
    ok(CreateDirectoryA(ROOT "\\d\\sub", NULL), "error %lu\n", GetLastError());
    ok(CreateDirectoryA(ROOT "\\empty", NULL), "error %lu\n", GetLastError());
    ok(MakeFile(ROOT "\\f.txt"), "error %lu\n", GetLastError());
    ok(MakeFile(ROOT "\\d\\g.txt"), "error %lu\n", GetLastError());
    ok(MakeFile(ROOT "\\d\\sub\\h.txt"), "error %lu\n", GetLastError());
    ok(SetDacl(ROOT "\\empty", "D:P(A;;FA;;;WD)"), "error %lu\n", GetLastError());

    for (i = 0; i < _countof(s_Cases); i++)
    {
        const CACLS_CASE *Case = &s_Cases[i];

        ok(SetDacl(ROOT "\\f.txt", Case->File), "%lu: error %lu\n", i, GetLastError());
        ok(SetDacl(ROOT "\\d", Case->Folder), "%lu: error %lu\n", i, GetLastError());
        ok(SetDacl(ROOT "\\d\\g.txt", "D:P(A;;FA;;;WD)"), "%lu: error %lu\n", i, GetLastError());
        ok(SetDacl(ROOT "\\d\\sub", "D:P(A;;FA;;;WD)"), "%lu: error %lu\n", i, GetLastError());
        ok(SetDacl(ROOT "\\d\\sub\\h.txt", "D:P(A;;FA;;;WD)"), "%lu: error %lu\n", i, GetLastError());
        Exit = RunCacls(Case->Arguments, Case->Input, Output, sizeof(Output));
        GetDacl(ROOT "\\f.txt", File, _countof(File));
        GetDacl(ROOT "\\d", Folder, _countof(Folder));
        ok(Exit == Case->ExitCode, "%lu: \"%s\" returned %lu\n", i, Case->Arguments, Exit);
        if (Case->Output ? strcmp(Output, Case->Output) != 0
                         : !strstr(Output, "CACLS filename") || !strstr(Output, "Invalid arguments.") != (Exit != 8023))
        {
            ok(0, "%lu: \"%s\" printed\n", i, Case->Arguments);
            Dump("OUT", Output);
        }
        ok(!strcmp(File, Case->FileAfter), "%lu: \"%s\" left the file with |%s|\n", i, Case->Arguments, File);
        ok(!strcmp(Folder, Case->FolderAfter), "%lu: \"%s\" left the folder with |%s|\n", i, Case->Arguments, Folder);
    }

    SetDacl(ROOT "\\f.txt", "D:P(A;;FA;;;WD)");
    SetDacl(ROOT "\\d", "D:P(A;;FA;;;WD)");
    ok(DeleteFileA(ROOT "\\d\\sub\\h.txt"), "error %lu\n", GetLastError());
    ok(DeleteFileA(ROOT "\\d\\g.txt"), "error %lu\n", GetLastError());
    ok(DeleteFileA(ROOT "\\f.txt"), "error %lu\n", GetLastError());
    ok(RemoveDirectoryA(ROOT "\\empty"), "error %lu\n", GetLastError());
    ok(RemoveDirectoryA(ROOT "\\d\\sub"), "error %lu\n", GetLastError());
    ok(RemoveDirectoryA(ROOT "\\d"), "error %lu\n", GetLastError());
    ok(RemoveDirectoryA(ROOT), "error %lu\n", GetLastError());
}
