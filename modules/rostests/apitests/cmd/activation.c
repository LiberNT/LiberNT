/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the CMD exit status when a running application opens a document
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ddeml.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

static HSZ Service, Topic;
static LONG Executions;
static WCHAR Directory[MAX_PATH];

static HDDEDATA CALLBACK
Handler(UINT Type, UINT Format, HCONV Conversation, HSZ First, HSZ Second, HDDEDATA Data,
        ULONG_PTR Param1, ULONG_PTR Param2)
{
    if (Type == XTYP_CONNECT && !DdeCmpStringHandles(First, Topic) && !DdeCmpStringHandles(Second, Service))
        return (HDDEDATA)TRUE;
    if (Type == XTYP_EXECUTE)
    {
        InterlockedIncrement(&Executions);
        return (HDDEDATA)DDE_FACK;
    }
    return NULL;
}

static LONG
CreatePrivateKey(HKEY Parent, PCWSTR Name, HKEY *Key)
{
    DWORD Disposition;
    HKEY NewKey;
    LONG Error;

    Error = RegCreateKeyExW(Parent, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_WRITE, NULL, &NewKey, &Disposition);
    if (Error)
        return Error;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(NewKey);
        return ERROR_ALREADY_EXISTS;
    }
    *Key = NewKey;
    return ERROR_SUCCESS;
}

static LONG
SetDefault(HKEY Key, PCWSTR Name, PCWSTR Value)
{
    HKEY Subkey;
    LONG Error;

    Error = RegCreateKeyExW(Key, Name, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &Subkey, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(Subkey, NULL, 0, REG_SZ, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
        RegCloseKey(Subkey);
    }
    return Error;
}

static DWORD WINAPI
OpenDocument(void *Parameter)
{
    PCWSTR Document = Parameter;
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 32];
    DWORD Code = ~0u;
    BOOL Success;

    Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NO_CONSOLE | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    Info.lpFile = Document;
    Info.nShow = SW_SHOWNORMAL;
    Success = ShellExecuteExW(&Info);
    ok(Success, "ShellExecuteExW failed with %lu\n", GetLastError());
    ok(!Info.hProcess, "Expected no process, got %p\n", Info.hProcess);
    if (Info.hProcess)
        CloseHandle(Info.hProcess);
    ok(InterlockedCompareExchange(&Executions, 0, 0) == 1, "Expected the first DDE activation\n");

    StringCchPrintfW(Command, _countof(Command), L"cmd.exe /d /c .\\%s", PathFindFileNameW(Document));
    Success = CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, Directory, &Startup, &Process);
    ok(Success, "CreateProcessW failed with %lu\n", GetLastError());
    if (!Success)
        return 1;
    CloseHandle(Process.hThread);
    Success = WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
              GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hProcess);
    ok(InterlockedCompareExchange(&Executions, 0, 0) == 2, "Expected the second DDE activation\n");
    ok(Success && Code == 0, "CMD returned %lu, expected 0\n", Code);
    return 0;
}

START_TEST(activation)
{
    WCHAR Name[48], Extension[52], Path[MAX_PATH], System[MAX_PATH], Command[MAX_PATH + 32];
    HKEY Classes = NULL, Type = NULL, Suffix = NULL;
    DWORD Result, Instance = 0;
    LONG Error;
    HANDLE File = INVALID_HANDLE_VALUE, Thread;
    MSG Message;

    Service = Topic = NULL;
    Executions = 0;
    StringCchPrintfW(Name, _countof(Name), L"CmdApi%lx_%lx", GetCurrentProcessId(), GetTickCount());
    StringCchPrintfW(Extension, _countof(Extension), L".%s", Name);
    Result = GetTempPathW(_countof(Directory), Directory);
    if (!Result || Result >= _countof(Directory) ||
        FAILED(StringCchPrintfW(Path, _countof(Path), L"%sdocument%s", Directory, Extension)))
        goto failed;
    Result = GetSystemDirectoryW(System, _countof(System));
    if (!Result || Result >= _countof(System))
        goto failed;
    StringCchPrintfW(Command, _countof(Command), L"\"%s\\cmd.exe\" /d /c exit 71", System);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (File == INVALID_HANDLE_VALUE)
        goto failed;
    CloseHandle(File);
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes", 0, KEY_CREATE_SUB_KEY, &Classes);
    if (!Error)
        Error = CreatePrivateKey(Classes, Name, &Type);
    if (!Error)
        Error = CreatePrivateKey(Classes, Extension, &Suffix);
    if (!Error)
        Error = SetDefault(Type, L"shell\\open\\command", Command);
    if (!Error)
        Error = SetDefault(Type, L"shell\\open\\ddeexec", L"[open(\"%1\")]");
    if (!Error)
        Error = SetDefault(Type, L"shell\\open\\ddeexec\\application", Name);
    if (!Error)
        Error = SetDefault(Type, L"shell\\open\\ddeexec\\topic", L"System");
    if (!Error)
        Error = RegSetValueExW(Suffix, NULL, 0, REG_SZ, (const BYTE *)Name, (lstrlenW(Name) + 1) * sizeof(WCHAR));
    if (Error)
    {
        ok(0, "Failed to register the private extension, error %ld\n", Error);
        goto cleanup;
    }

    if (DdeInitializeW(&Instance, Handler, CBF_SKIP_ALLNOTIFICATIONS | CBF_FAIL_ADVISES |
                       CBF_FAIL_POKES | CBF_FAIL_REQUESTS, 0) != DMLERR_NO_ERROR)
        goto failed;
    Service = DdeCreateStringHandleW(Instance, Name, CP_WINUNICODE);
    Topic = DdeCreateStringHandleW(Instance, L"System", CP_WINUNICODE);
    if (!Service || !Topic || !DdeNameService(Instance, Service, 0, DNS_REGISTER))
        goto failed;

    Thread = CreateThread(NULL, 0, OpenDocument, Path, 0, NULL);
    if (!Thread)
        goto failed;
    while ((Result = MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (Result != WAIT_OBJECT_0)
        WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    if (Result == WAIT_OBJECT_0)
        goto cleanup;

failed:
    ok(0, "Could not exercise the private document handler, last error %lu\n", GetLastError());
cleanup:
    if (Instance)
    {
        if (Service)
            DdeFreeStringHandle(Instance, Service);
        if (Topic)
            DdeFreeStringHandle(Instance, Topic);
        DdeUninitialize(Instance);
    }
    if (Suffix)
    {
        RegCloseKey(Suffix);
        ok(RegDeleteKeyW(Classes, Extension) == ERROR_SUCCESS, "Failed to remove the test extension\n");
    }
    if (Type)
    {
        RegCloseKey(Type);
        ok(SHDeleteKeyW(Classes, Name) == ERROR_SUCCESS, "Failed to remove the test class\n");
    }
    if (Classes)
        RegCloseKey(Classes);
    if (File != INVALID_HANDLE_VALUE)
        ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
}
