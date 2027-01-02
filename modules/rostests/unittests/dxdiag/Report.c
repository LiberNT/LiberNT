/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the text and XML files that the DirectX Diagnostic Tool saves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <strsafe.h>

static CHAR Data[1024 * 1024];

static BOOL RunDxDiag(PCWSTR Arguments, PCWSTR Directory, PCWSTR File)
{
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 64], Path[MAX_PATH];
    DWORD Code = 0xdeadbeef, Length = 0;
    HANDLE hFile;
    BOOL Exited;

    if (FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, File)) ||
        FAILED(StringCchPrintfW(Command, ARRAYSIZE(Command), L"dxdiag.exe %s", Arguments)))
    {
        ok(FALSE, "%S: the path is too long\n", Arguments);
        return FALSE;
    }
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, Directory, &StartupInfo, &Process))
    {
        ok(FALSE, "%S: CreateProcessW failed with error %lu\n", Arguments, GetLastError());
        return FALSE;
    }
    Exited = WaitForSingleObject(Process.hProcess, 120000) == WAIT_OBJECT_0;
    ok(Exited, "%S: dxdiag does not end\n", Arguments);
    if (!Exited)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, &Code);
    ok(Code == 0, "%S: exit code %lu\n", Arguments, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    hFile = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "%S: no file %S\n", Arguments, File);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    ok(ReadFile(hFile, Data, sizeof(Data) - 1, &Length, NULL), "%S: ReadFile failed\n", Arguments);
    Data[Length] = 0;
    CloseHandle(hFile);
    ok(DeleteFileW(Path), "%S: DeleteFileW failed with error %lu\n", Arguments, GetLastError());
    return TRUE;
}

static void CheckValue(PCSTR Start, PCSTR End, PCSTR Expected)
{
    PCSTR Found = strstr(Data, Start), Stop = Found ? strstr(Found + strlen(Start), End) : NULL;
    CHAR Value[256] = "";

    ok(Stop != NULL, "no value for '%s'\n", Start);
    if (!Stop)
        return;
    Found += strlen(Start);
    StringCchCopyNA(Value, ARRAYSIZE(Value), Found, Stop - Found);
    ok(Value[0] != 0, "'%s' is empty\n", Start);
    if (Expected)
        ok(!strcmp(Value, Expected), "'%s' is '%s', expected '%s'\n", Start, Value, Expected);
}

static void CheckArchitecture(void)
{
    PCSTR Name = strstr(Data, "Operating System: "), Expected;
    SYSTEM_INFO Info;

    if (!Name)
        Name = strstr(Data, "<OperatingSystem>");
    GetNativeSystemInfo(&Info);
    Expected = " 64-bit (10.0, Build ";
    if (Info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL)
        Expected = " 32-bit (10.0, Build ";
    ok(Name && strstr(Name, Expected) != NULL, "no '%s'\n", Expected);
}

static void CheckText(PCSTR Computer)
{
    static const CHAR Head[] = "------------------\r\nSystem Information\r\n------------------\r\n"
                                "      Time of this report: ";

    ok(!strncmp(Data, Head, sizeof(Head) - 1), "the text starts with '%.80s'\n", Data);
    CheckValue("\r\n             Machine name: ", "\r\n", Computer);
    CheckValue("\r\n         Operating System: ", "\r\n", NULL);
    CheckArchitecture();
    CheckValue("\r\n                   Memory: ", "\r\n", NULL);
    CheckValue("\r\n          DirectX Version: ", "\r\n", "DirectX 12");
    CheckValue("\r\n           DxDiag Version: ", "\r\n", NULL);
    ok(strstr(Data, "\r\n---------------\r\nDisplay Devices\r\n---------------\r\n") != NULL, "no display devices\n");
    CheckValue("\r\n           Card name: ", "\r\n", NULL);
    CheckValue("\r\n        Current Mode: ", "\r\n", NULL);
    CheckValue("\r\n        Driver Model: ", "\r\n", NULL);
    ok(strstr(Data, "\r\n-------------\r\nSound Devices\r\n-------------\r\n") != NULL, "no sound devices\n");
}

static void CheckXml(PCSTR Computer)
{
    static const CHAR Head[] = "<?xml version=\"1.0\"?>\r\n<DxDiag><SystemInformation><Time>";

    ok(!strncmp(Data, Head, sizeof(Head) - 1), "the XML starts with '%.80s'\n", Data);
    CheckValue("<MachineName>", "</MachineName>", Computer);
    CheckValue("<OperatingSystem>", "</OperatingSystem>", NULL);
    CheckArchitecture();
    CheckValue("<DirectXVersion>", "</DirectXVersion>", "DirectX 12");
    CheckValue("<DxDiagUnicode>", "</DxDiagUnicode>", "1");
    CheckValue("<DisplayDevices><DisplayDevice><CardName>", "</CardName>", NULL);
    CheckValue("<CurrentMode>", "</CurrentMode>", NULL);
    ok(strstr(Data, "<SoundDevices>") != NULL, "no sound devices\n");
    ok(strstr(Data, "</DxDiag>") != NULL, "the XML does not end\n");
}

static BOOL CreateTestDirectory(PWSTR Directory, UINT Size)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAYSIZE(Temp), Temp);

    if (!Length || Length >= ARRAYSIZE(Temp) ||
        FAILED(StringCchPrintfW(Directory, Size, L"%slnt dxdiag %lx %lx", Temp, GetCurrentProcessId(),
                                GetTickCount())))
    {
        ok(FALSE, "no path for the test directory\n");
        return FALSE;
    }
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed with error %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

START_TEST(Report)
{
    WCHAR Directory[MAX_PATH], Arguments[MAX_PATH + 32];
    CHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = ARRAYSIZE(Computer);

    GetComputerNameA(Computer, &Size);
    if (!CreateTestDirectory(Directory, ARRAYSIZE(Directory)))
        return;
    StringCchPrintfW(Arguments, ARRAYSIZE(Arguments), L"/t \"%s\\report.txt\"", Directory);
    if (RunDxDiag(Arguments, Directory, L"report.txt"))
    {
        CheckText(Computer);
        if (RunDxDiag(L"/whql:off /t report", Directory, L"report.txt"))
            CheckText(Computer);
        if (RunDxDiag(L"/x report.xml", Directory, L"report.xml"))
            CheckXml(Computer);
    }
    ok(RemoveDirectoryW(Directory), "RemoveDirectoryW failed with error %lu\n", GetLastError());
}
