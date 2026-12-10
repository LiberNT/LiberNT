/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests fsutil file createNew
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>

#define USAGE "Usage: fsutil file createNew <filename> <length>\n" \
              "   Eg: fsutil file createNew C:\\testfile.txt 1000\n"

static CHAR Output[0x1000];
static CHAR Directory[MAX_PATH];

static DWORD RunCreateNew(PCSTR Args)
{
    CHAR Command[MAX_PATH * 3], SystemDir[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    HANDLE ReadPipe, WritePipe;
    DWORD Length = 0, Read, ExitCode = 0xFFFFFFFF;
    PSTR Source, Target;

    Output[0] = ANSI_NULL;
    GetSystemDirectoryA(SystemDir, ARRAYSIZE(SystemDir));
    StringCchPrintfA(Command, ARRAYSIZE(Command), "\"%s\\fsutil.exe\" file createNew %s", SystemDir, Args);
    if (!CreatePipe(&ReadPipe, &WritePipe, &Attributes, 0))
        return ExitCode;
    SetHandleInformation(ReadPipe, HANDLE_FLAG_INHERIT, 0);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdOutput = WritePipe;
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, Directory, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "fsutil did not start, error %lu\n", GetLastError());
        CloseHandle(ReadPipe);
        CloseHandle(WritePipe);
        return ExitCode;
    }
    CloseHandle(WritePipe);
    while (Length < sizeof(Output) - 1 && ReadFile(ReadPipe, Output + Length, sizeof(Output) - 1 - Length, &Read, NULL) && Read != 0)
        Length += Read;
    Output[Length] = ANSI_NULL;
    CloseHandle(ReadPipe);
    ok_dec(WaitForSingleObject(ProcessInfo.hProcess, 5000), WAIT_OBJECT_0);
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(ProcessInfo.hThread);

    for (Source = Target = Output; *Source != ANSI_NULL; Source++)
    {
        if (*Source != '\r')
            *Target++ = *Source;
    }
    *Target = ANSI_NULL;
    return ExitCode;
}

static void TestCreated(PCSTR Name, PCSTR Length, ULONG ExpectedSize)
{
    CHAR Path[MAX_PATH], Args[MAX_PATH * 2], Expected[MAX_PATH * 2];
    BYTE Data[64];
    WIN32_FILE_ATTRIBUTE_DATA Attributes;
    HANDLE File;
    DWORD Read = 0, i;

    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\%s", Directory, Name);
    DeleteFileA(Path);
    StringCchPrintfA(Args, ARRAYSIZE(Args), "%s %s", Name, Length);
    ok_dec(RunCreateNew(Args), 0);
    StringCchPrintfA(Expected, ARRAYSIZE(Expected), "File %s is created\n", Path);
    ok(!strcmp(Output, Expected), "createNew %s printed \"%s\", expected \"%s\"\n", Args, Output, Expected);

    ok(GetFileAttributesExA(Path, GetFileExInfoStandard, &Attributes), "%s was not created: %lu\n", Path, GetLastError());
    ok_hex(Attributes.dwFileAttributes, FILE_ATTRIBUTE_ARCHIVE);
    ok_dec(Attributes.nFileSizeHigh, 0);
    ok_dec(Attributes.nFileSizeLow, ExpectedSize);

    File = CreateFileA(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "opening %s failed: %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        memset(Data, 0xA5, sizeof(Data));
        ok(ReadFile(File, Data, sizeof(Data), &Read, NULL), "reading %s failed: %lu\n", Path, GetLastError());
        ok_dec(Read, min(ExpectedSize, sizeof(Data)));
        for (i = 0; i < Read && Data[i] == 0; i++);
        ok_dec(i, Read);
        CloseHandle(File);
    }
}

static void TestRejected(PCSTR Name, PCSTR Length)
{
    CHAR Path[MAX_PATH], Args[MAX_PATH * 2];

    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\%s", Directory, Name);
    StringCchPrintfA(Args, ARRAYSIZE(Args), "%s %s", Name, Length);
    ok_dec(RunCreateNew(Args), 1);
    ok(!strcmp(Output, USAGE), "createNew %s printed \"%s\"\n", Args, Output);
    ok_hex(GetFileAttributesA(Path), INVALID_FILE_ATTRIBUTES);
}

START_TEST(file)
{
    CHAR Path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Attributes;

    GetTempPathA(ARRAYSIZE(Path), Path);
    StringCchPrintfA(Directory, ARRAYSIZE(Directory), "%sfsutil_file", Path);
    CreateDirectoryA(Directory, NULL);

    ok_dec(RunCreateNew(""), 0);
    ok(!strcmp(Output, USAGE), "createNew without arguments printed \"%s\"\n", Output);
    ok_dec(RunCreateNew("only_name.bin"), 1);
    ok(!strcmp(Output, USAGE), "createNew without a length printed \"%s\"\n", Output);

    TestCreated("decimal.bin", "100000", 100000);
    TestCreated("empty.bin", "0", 0);
    TestCreated("hex.bin", "0x10", 16);
    TestCreated("octal.bin", "010", 8);

    TestRejected("letters.bin", "abc");
    TestRejected("negative.bin", "-1");
    TestRejected("suffix.bin", "12abc");
    TestRejected("overflow.bin", "99999999999999999999");

    ok_dec(RunCreateNew("decimal.bin 5"), 1);
    ok(!strcmp(Output, "Error 80: The file exists.\n"), "createNew on an existing file printed \"%s\"\n", Output);
    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\decimal.bin", Directory);
    ok(GetFileAttributesExA(Path, GetFileExInfoStandard, &Attributes), "%s is gone: %lu\n", Path, GetLastError());
    ok_dec(Attributes.nFileSizeLow, 100000);
    ok_dec(RunCreateNew("decimal.bin 5 extra"), 1);
    ok(!strcmp(Output, USAGE), "createNew with an extra argument printed \"%s\"\n", Output);

    ok_dec(RunCreateNew("nodir\\x.bin 5"), 1);
    ok(!strcmp(Output, "Error 3: The system cannot find the path specified.\n"),
       "createNew in a missing directory printed \"%s\"\n", Output);

    DeleteFileA(Path);
    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\empty.bin", Directory);
    DeleteFileA(Path);
    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\hex.bin", Directory);
    DeleteFileA(Path);
    StringCchPrintfA(Path, ARRAYSIZE(Path), "%s\\octal.bin", Directory);
    DeleteFileA(Path);
    RemoveDirectoryA(Directory);
}
