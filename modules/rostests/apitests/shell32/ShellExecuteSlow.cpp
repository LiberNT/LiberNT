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
#include "../include/waitlimit.h"

static void TestSlow(PCSTR What, SHELLEXECUTEINFOW *Info)
{
    HELD_SERVER Server;
    BOOL Done;

    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    Done = ShellExecuteExW(Info);
    ok(Done, "%s: ShellExecuteExW failed with error %lu\n", What, GetLastError());
    ok(WaitForSingleObject(Server.Left, 0) == WAIT_TIMEOUT, "%s: The call waited until the client gave up on the server\n", What);
    ok(Info->hInstApp > (HINSTANCE)UlongToHandle(32), "%s: hInstApp is %p\n", What, Info->hInstApp);
    ok(!Info->hProcess, "%s: hProcess is %p\n", What, Info->hProcess);
    ok(Done && WaitForSingleObject(Server.Asked, HELD_LIMIT) == WAIT_OBJECT_0, "%s: The server was not asked\n", What);
    EndHeldServer(&Server);
}

/* what a folder window does for a double click or for "Open" of the menu */
static void TestSlowMenu(PCSTR What, PCWSTR Link, PCWSTR Parameters)
{
    CMINVOKECOMMANDINFOEX Info = { sizeof(Info), CMIC_MASK_ASYNCOK | CMIC_MASK_FLAG_NO_UI | CMIC_MASK_UNICODE };
    CComPtr<IPersistFile> File;
    CComPtr<IContextMenu> Menu;
    HELD_SERVER Server;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IPersistFile, &File));
    if (SUCCEEDED(hr))
        hr = File->QueryInterface(IID_PPV_ARG(IContextMenu, &Menu));
    ok(hr == S_OK, "%s: There is no menu, 0x%lx\n", What, hr);
    if (FAILED(hr))
        return;
    if (!StartHeldServer(&Server))
    {
        skip("Port 445 of this computer is taken: error %d\n", WSAGetLastError());
        return;
    }
    hr = File->Load(Link, STGM_READ);
    ok(hr == S_OK, "%s: Load gave 0x%lx\n", What, hr);
    Info.lpVerb = "open";
    Info.lpVerbW = L"open";
    Info.lpParametersW = Parameters;
    Info.nShow = SW_SHOWNORMAL;
    hr = Menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&Info);
    ok(hr == S_OK, "%s: InvokeCommand gave 0x%lx\n", What, hr);
    ok(WaitForSingleObject(Server.Asked, hr == S_OK ? HELD_LIMIT : 0) == WAIT_OBJECT_0, "%s: The server was not asked\n", What);
    ok(!EndHeldServer(&Server), "%s: The menu waited until the client gave up on the server\n", What);
}

static void TestProcessHandle(void)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_ASYNCOK | SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI };
    DWORD Code = 0;

    Info.lpFile = L"cmd.exe";
    Info.lpParameters = L"/c exit 7";
    ok(ShellExecuteExW(&Info), "ShellExecuteExW failed with error %lu\n", GetLastError());
    /* Windows 11 gives none */
    if (!Info.hProcess)
        return;
    ok(WaitForSingleObject(Info.hProcess, WAIT_LIMIT) == WAIT_OBJECT_0, "The program does not end\n");
    ok(GetExitCodeProcess(Info.hProcess, &Code) && Code == 7, "The exit code is %lu\n", Code);
    CloseHandle(Info.hProcess);
}

/* a file that nobody has to ask the server for */
class CUnaskedFile : public IFileSystemBindData
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = riid == IID_IUnknown || riid == IID_IFileSystemBindData ? static_cast<IFileSystemBindData *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP SetFindData(const WIN32_FIND_DATAW *) override { return S_OK; }
    STDMETHODIMP GetFindData(WIN32_FIND_DATAW *Data) override
    {
        ZeroMemory(Data, sizeof(*Data));
        Data->dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
        return S_OK;
    }
};

/* written by hand ([MS-SHLLINK] 2.1 and 2.2), because IShellLinkW asks the server when it gets a target */
static BOOL CreateLink(PCWSTR Path, PCWSTR Target)
{
    struct
    {
        DWORD Size;
        CLSID Class;
        DWORD Flags;
        BYTE Rest[52];
        WORD ListSize;
    } Header = { 0x4C, CLSID_ShellLink, SLDF_HAS_ID_LIST | SLDF_UNICODE };
    CComPtr<IBindCtx> Context;
    CComHeapPtr<ITEMIDLIST> Item;
    CUnaskedFile Data;
    DWORD Written;
    HANDLE File;
    BOOL Done;

    C_ASSERT(FIELD_OFFSET(decltype(Header), ListSize) == 0x4C);
    if (FAILED(CreateBindCtx(0, &Context)) || FAILED(Context->RegisterObjectParam((LPOLESTR)STR_FILE_SYS_BIND_DATA, &Data)) ||
        FAILED(SHParseDisplayName(Target, Context, &Item, 0, NULL)))
        return FALSE;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    *(int *)&Header.Rest[36] = SW_SHOWNORMAL;
    Header.ListSize = (WORD)ILGetSize(Item);
    Done = WriteFile(File, &Header, FIELD_OFFSET(decltype(Header), ListSize) + sizeof(WORD), &Written, NULL) &&
           WriteFile(File, Item, Header.ListSize, &Written, NULL);
    CloseHandle(File);
    return Done;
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
    if (!CreateLink(Link, File))
    {
        ok(FALSE, "The shortcut could not be created, error %lu\n", GetLastError());
        DeleteFileW(Link);
        WSACleanup();
        return;
    }
    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    Info.fMask = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
    Info.lpFile = Link;
    TestSlow("A shortcut", &Info);

    HeldServerPath(15, L"\\lntheld\\file.txt", File, _countof(File));
    ok(CreateLink(Link, File), "The shortcut could not be created, error %lu\n", GetLastError());
    TestSlowMenu("The menu of a shortcut", Link, NULL);
    HeldServerPath(16, L"\\lntheld\\file.txt", File, _countof(File));
    ok(CreateLink(Link, File), "The shortcut could not be created, error %lu\n", GetLastError());
    TestSlowMenu("The menu of a shortcut, with parameters", Link, L"parameter");
    DeleteFileW(Link);
    WSACleanup();
}
