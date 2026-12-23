/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test SEE_MASK_ASYNCOK with a file whose server does not answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <winsock2.h>
#include <shellutils.h>
#include <heldserver.h>

static void TestSlow(PCSTR What, SHELLEXECUTEINFOW *Info)
{
    HELD_SERVER Server;

    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    ok(ShellExecuteExW(Info), "%s: ShellExecuteExW failed with error %lu\n", What, GetLastError());
    ok(WaitForSingleObject(Server.Left, 0) == WAIT_TIMEOUT, "%s: The call waited until the client gave up on the server\n", What);
    ok(Info->hInstApp > (HINSTANCE)UlongToHandle(32), "%s: hInstApp is %p\n", What, Info->hInstApp);
    ok(!Info->hProcess, "%s: hProcess is %p\n", What, Info->hProcess);
    ok(WaitForSingleObject(Server.Asked, INFINITE) == WAIT_OBJECT_0, "%s: The server was not asked\n", What);
    EndHeldServer(&Server);
}

static void TestProcessHandle(void)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_ASYNCOK | SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI };
    DWORD Code = 0;

    Info.lpFile = L"cmd.exe";
    Info.lpParameters = L"/c exit 7";
    ok(ShellExecuteExW(&Info), "ShellExecuteExW failed with error %lu\n", GetLastError());
    ok(Info.hProcess != NULL, "There is no process handle\n");
    if (!Info.hProcess)
        return;
    WaitForSingleObject(Info.hProcess, INFINITE);
    ok(GetExitCodeProcess(Info.hProcess, &Code) && Code == 7, "The exit code is %lu\n", Code);
    CloseHandle(Info.hProcess);
}

static BOOL CreateLink(PCWSTR Path, PCWSTR Target)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;

    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) &&
           SUCCEEDED(Link->SetPath(Target)) && SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) &&
           SUCCEEDED(File->Save(Path, TRUE));
}

START_TEST(ShellExecuteSlow)
{
    CCoInit Init;
    SHELLEXECUTEINFOW Info;
    WCHAR Link[MAX_PATH], File[MAX_PATH];
    HKEY Class = NULL;
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    TestProcessHandle();

    HeldServerPath(12, L"\\lntheld\\file.txt", File, _countof(File));
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
    Info.lpFile = File;
    TestSlow("A file", &Info);

    HeldServerPath(13, L"\\lntheld\\file.txt", File, _countof(File));
    ok(!RegOpenKeyExW(HKEY_CLASSES_ROOT, L"txtfile", 0, KEY_READ, &Class), "There is no class for text files\n");
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI | SEE_MASK_CLASSKEY;
    Info.lpVerb = L"open";
    Info.lpFile = File;
    Info.hkeyClass = Class;
    TestSlow("A file with its class", &Info);
    RegCloseKey(Class);

    HeldServerPath(14, L"\\lntheld\\file.txt", File, _countof(File));
    GetTempPathW(_countof(Link), Link);
    PathAppendW(Link, L"lntslow.lnk");
    ok(CreateLink(Link, File), "The shortcut could not be created\n");
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
    Info.lpFile = Link;
    TestSlow("A shortcut", &Info);
    DeleteFileW(Link);
    WSACleanup();
}
