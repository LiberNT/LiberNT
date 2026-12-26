/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A profile file that cannot be opened yet does not hold up the other profile files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <windows.h>
#include <winioctl.h>
#include <strsafe.h>
#include <heldserver.h>

#define FILES 12
#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

typedef struct
{
    WCHAR File[MAX_PATH];
    BOOL Write;
    BOOL Written;
    WCHAR Value[32];
} REMOTE_CALL;

typedef struct
{
    WCHAR Known[MAX_PATH];
    WCHAR New[MAX_PATH];
    WCHAR Value[32];
    WCHAR Section[64];
    WCHAR Names[64];
    UINT Number;
    BOOL Written;
    WCHAR Again[32];
    UINT Right;
} LOCAL_CALLS;

static DWORD WINAPI RemoteThread(PVOID Parameter)
{
    REMOTE_CALL *Call = Parameter;

    if (Call->Write)
        Call->Written = WritePrivateProfileStringW(L"one", L"key", L"value", Call->File);
    else
        GetPrivateProfileStringW(L"one", L"key", L"default", Call->Value, ARRAYSIZE(Call->Value), Call->File);
    return 0;
}

static DWORD WINAPI LocalThread(PVOID Parameter)
{
    LOCAL_CALLS *Calls = Parameter;
    WCHAR File[MAX_PATH];
    UINT i, Round;

    GetPrivateProfileStringW(L"one", L"key", L"default", Calls->Value, ARRAYSIZE(Calls->Value), Calls->Known);
    GetPrivateProfileSectionW(L"one", Calls->Section, ARRAYSIZE(Calls->Section), Calls->Known);
    GetPrivateProfileSectionNamesW(Calls->Names, ARRAYSIZE(Calls->Names), Calls->Known);
    Calls->Number = GetPrivateProfileIntW(L"two", L"number", 0, Calls->Known);
    Calls->Written = WritePrivateProfileStringW(L"three", L"key", L"new", Calls->New);
    GetPrivateProfileStringW(L"three", L"key", L"default", Calls->Again, ARRAYSIZE(Calls->Again), Calls->New);
    for (Round = 0; Round < 2; Round++)
    {
        for (i = 1; i <= FILES; i++)
        {
            StringCchPrintfW(File, ARRAYSIZE(File), L"%s%u", Calls->New, i);
            if (Round == 0)
                WritePrivateProfileStringW(L"one", L"number", File + lstrlenW(Calls->New), File);
            else if (GetPrivateProfileIntW(L"one", L"number", 0, File) == i && DeleteFileW(File))
                Calls->Right++;
        }
    }
    return 0;
}

/* The file is on a silent server or, where the port of the server is taken, on this computer with an oplock: whoever
 * opens it then waits until the owner of the oplock closes it. */
typedef struct
{
    BOOL Remote;
    HELD_SERVER Server;
    HANDLE File;
    OVERLAPPED Overlapped;
    HANDLE Asked;
} HELD_FILE;

static BOOL HoldFile(HELD_FILE *Held, UCHAR Number, PCWSTR Temp, PWSTR Path, UINT Chars)
{
    static const char Text[] = "[one]\r\nkey=held\r\n";
    DWORD Written;

    ZeroMemory(Held, sizeof(*Held));
    Held->Remote = StartHeldServer(&Held->Server);
    if (Held->Remote)
    {
        HeldServerPath(Number, L"\\lntheld\\file.ini", Path, Chars);
        Held->Asked = Held->Server.Asked;
        return TRUE;
    }
    StringCchPrintfW(Path, Chars, L"%slnt-held.ini", Temp);
    Held->File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Held->File != INVALID_HANDLE_VALUE && WriteFile(Held->File, Text, sizeof(Text) - 1, &Written, NULL),
       "The held file was not written: error %lu\n", GetLastError());
    CloseHandle(Held->File);
    Held->File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_OVERLAPPED, NULL);
    ok(Held->File != INVALID_HANDLE_VALUE, "The held file does not open: error %lu\n", GetLastError());
    Held->Asked = Held->Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!DeviceIoControl(Held->File, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, NULL, &Held->Overlapped) &&
        GetLastError() == ERROR_IO_PENDING)
        return TRUE;
    skip("No server and no oplock: error %lu\n", GetLastError());
    CloseHandle(Held->File);
    CloseHandle(Held->Asked);
    DeleteFileW(Path);
    return FALSE;
}

static void LetFileGo(HELD_FILE *Held)
{
    if (Held->Remote)
        EndHeldServer(&Held->Server);
    else
        CloseHandle(Held->File);
}

static void TestHeld(PCSTR What, BOOL Write, UCHAR Number, PCWSTR Temp, PCWSTR Known, PCWSTR New)
{
    LOCAL_CALLS Local;
    REMOTE_CALL Remote;
    HELD_FILE Held;
    HANDLE Waits[2], RemoteCall;
    DWORD Result;

    ZeroMemory(&Remote, sizeof(Remote));
    Remote.Write = Write;
    if (!HoldFile(&Held, Number, Temp, Remote.File, ARRAYSIZE(Remote.File)))
        return;
    ZeroMemory(&Local, sizeof(Local));
    StringCchCopyW(Local.Known, ARRAYSIZE(Local.Known), Known);
    StringCchCopyW(Local.New, ARRAYSIZE(Local.New), New);

    RemoteCall = CreateThread(NULL, 0, RemoteThread, &Remote, 0, NULL);
    Waits[0] = Held.Asked;
    Waits[1] = RemoteCall;
    Result = WaitForMultipleObjects(2, Waits, FALSE, WAIT_LIMIT);
    ok(Result == WAIT_OBJECT_0, "%s: The held file was not opened, %lu\n", What, Result);

    Waits[0] = CreateThread(NULL, 0, LocalThread, &Local, 0, NULL);
    Waits[1] = Held.Server.Left;
    Result = WaitForMultipleObjects(Held.Remote ? 2 : 1, Waits, FALSE, HELD_LIMIT);
    ok(Result == WAIT_OBJECT_0, "%s: The other files waited for the held one, %lu\n", What, Result);
    ok(WaitForSingleObject(RemoteCall, 0) == WAIT_TIMEOUT, "%s: The call for the held file is over\n", What);
    LetFileGo(&Held);
    AwaitThread(Waits[0]);
    AwaitThread(RemoteCall);
    CloseHandle(Waits[0]);
    CloseHandle(RemoteCall);
    if (!Held.Remote)
    {
        if (Write)
            GetPrivateProfileStringW(L"one", L"key", L"default", Remote.Value, ARRAYSIZE(Remote.Value), Remote.File);
        CloseHandle(Held.Asked);
        DeleteFileW(Remote.File);
    }

    ok(!wcscmp(Remote.Value, Held.Remote ? (Write ? L"" : L"default") : (Write ? L"value" : L"held")),
       "%s: The value of the held file is %S\n", What, Remote.Value);
    ok(Remote.Written == (Write && !Held.Remote), "%s: Written: %d\n", What, Remote.Written);
    ok(!wcscmp(Local.Value, L"value"), "%s: The value is %S\n", What, Local.Value);
    ok(!wcscmp(Local.Section, L"key=value"), "%s: The section is %S\n", What, Local.Section);
    ok(!memcmp(Local.Names, L"one\0two\0", sizeof(L"one\0two\0")), "%s: The first name is %S\n", What, Local.Names);
    ok(Local.Number == 12, "%s: The number is %u\n", What, Local.Number);
    ok(Local.Written, "%s: The new file was not written\n", What);
    ok(!wcscmp(Local.Again, L"new"), "%s: The new value is %S\n", What, Local.Again);
    ok(Local.Right == FILES, "%s: %u of %u files have their number\n", What, Local.Right, FILES);
}

START_TEST(ProfileWait)
{
    static const char Text[] = "[one]\r\nkey=value\r\n[two]\r\nnumber=12\r\n";
    WCHAR Temp[MAX_PATH], Known[MAX_PATH], New[MAX_PATH];
    DWORD Written = 0;
    WSADATA Data;
    HANDLE File;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Known, ARRAYSIZE(Known), L"%slnt-known.ini", Temp);
    StringCchPrintfW(New, ARRAYSIZE(New), L"%slnt-new.ini", Temp);
    File = CreateFileW(Known, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Text, sizeof(Text) - 1, &Written, NULL) && Written == sizeof(Text) - 1,
       "The file was not written: error %lu\n", GetLastError());
    CloseHandle(File);

    DeleteFileW(New);
    TestHeld("read", FALSE, 111, Temp, Known, New);
    DeleteFileW(New);
    TestHeld("write", TRUE, 112, Temp, Known, New);

    DeleteFileW(New);
    DeleteFileW(Known);
    WSACleanup();
}
