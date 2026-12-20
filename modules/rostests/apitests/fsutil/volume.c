/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the output of fsutil volume list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>

#define OUTPUT_SIZE 0x10000

static CHAR Output[OUTPUT_SIZE];
static CHAR Expected[OUTPUT_SIZE];

static BOOL RunFsutil(PCSTR Args, PDWORD ExitCode)
{
    CHAR Command[MAX_PATH * 2];
    CHAR SystemDir[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    HANDLE ReadPipe, WritePipe;
    DWORD Length = 0, Read;
    PSTR Source, Target;

    GetSystemDirectoryA(SystemDir, ARRAYSIZE(SystemDir));
    StringCchPrintfA(Command, ARRAYSIZE(Command), "\"%s\\fsutil.exe\" %s", SystemDir, Args);
    if (!CreatePipe(&ReadPipe, &WritePipe, &Attributes, 0))
        return FALSE;
    SetHandleInformation(ReadPipe, HANDLE_FLAG_INHERIT, 0);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    StartupInfo.hStdOutput = WritePipe;
    StartupInfo.hStdError = WritePipe;
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        CloseHandle(ReadPipe);
        CloseHandle(WritePipe);
        return FALSE;
    }
    CloseHandle(WritePipe);
    while (Length < OUTPUT_SIZE - 1 && ReadFile(ReadPipe, Output + Length, OUTPUT_SIZE - 1 - Length, &Read, NULL) && Read != 0)
        Length += Read;
    Output[Length] = ANSI_NULL;
    CloseHandle(ReadPipe);
    WaitForSingleObject(ProcessInfo.hProcess, 5000);
    GetExitCodeProcess(ProcessInfo.hProcess, ExitCode);
    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(ProcessInfo.hThread);

    for (Source = Target = Output; *Source != ANSI_NULL; Source++)
    {
        if (*Source != '\r')
            *Target++ = *Source;
    }
    *Target = ANSI_NULL;
    return TRUE;
}

static BOOL BuildExpected(void)
{
    CHAR VolumeName[MAX_PATH];
    CHAR MountPoints[4096];
    DWORD Length;
    HANDLE FindHandle;
    PSTR MountPoint;

    StringCchCopyA(Expected, ARRAYSIZE(Expected), "Possible volumes and current mount points are:\n\n");
    FindHandle = FindFirstVolumeA(VolumeName, ARRAYSIZE(VolumeName));
    if (FindHandle == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        StringCchCatA(Expected, ARRAYSIZE(Expected), VolumeName);
        StringCchCatA(Expected, ARRAYSIZE(Expected), "\n");
        if (!GetVolumePathNamesForVolumeNameA(VolumeName, MountPoints, ARRAYSIZE(MountPoints), &Length))
        {
            FindVolumeClose(FindHandle);
            return FALSE;
        }
        for (MountPoint = MountPoints; *MountPoint != ANSI_NULL; MountPoint += strlen(MountPoint) + 1)
        {
            StringCchCatA(Expected, ARRAYSIZE(Expected), MountPoint);
            StringCchCatA(Expected, ARRAYSIZE(Expected), "\n");
        }
        StringCchCatA(Expected, ARRAYSIZE(Expected), "\n");
    } while (FindNextVolumeA(FindHandle, VolumeName, ARRAYSIZE(VolumeName)));
    ok_dec(GetLastError(), ERROR_NO_MORE_FILES);
    FindVolumeClose(FindHandle);
    return TRUE;
}

START_TEST(volume)
{
    DWORD ExitCode = 0xFFFFFFFF;

    ok(BuildExpected(), "volume enumeration failed with %lu\n", GetLastError());
    ok(RunFsutil("volume list", &ExitCode), "fsutil did not start, error %lu\n", GetLastError());
    ok_dec(ExitCode, 0);
    ok(!strcmp(Output, Expected), "fsutil volume list printed\n%s\nexpected\n%s\n", Output, Expected);
}
