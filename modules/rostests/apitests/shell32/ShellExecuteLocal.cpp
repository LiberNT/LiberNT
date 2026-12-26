/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for shortcuts, drop targets and DDE of this computer with ShellExecuteExW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <winsock2.h>
#include <shellutils.h>
#include <ddeml.h>

/* a shortcut of this computer to something of this computer has nothing to wait for */
static BOOL CreateLocalLink(PCWSTR Path, PCWSTR Target, PCWSTR Parameters)
{
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;

    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link))) &&
           SUCCEEDED(Link->SetPath(Target)) && SUCCEEDED(Link->SetArguments(Parameters)) &&
           SUCCEEDED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) && SUCCEEDED(File->Save(Path, TRUE));
}

static BOOL Execute(PCWSTR File, PCWSTR Verb, ULONG Mask, DWORD *Error)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), Mask | SEE_MASK_FLAG_NO_UI };
    BOOL Done;

    Info.lpFile = File;
    Info.lpVerb = Verb;
    SetLastError(0xdeadbeef);
    Done = ShellExecuteExW(&Info);
    *Error = Done ? ERROR_SUCCESS : GetLastError();
    return Done;
}

static void TestLocalLinks(void)
{
    static const struct { PCWSTR Target, Verb; BOOL Exists; } Cases[] =
    {
        { L"cmd.exe", NULL, TRUE },
        { L"cmd.exe", L"open", TRUE },
        { L"cmd.exe", L"runas", TRUE },
        { L"lntnowhere\\lntnothing.exe", NULL, FALSE },
        { L"lntnowhere\\lntnothing.exe", L"runas", FALSE },
        { L"cmd.exe", L"lntnoverb", FALSE },
    };
    WCHAR Link[MAX_PATH], Target[MAX_PATH];
    DWORD Direct, Error;
    BOOL Done;
    UINT i;

    GetTempPathW(_countof(Link), Link);
    PathAppendW(Link, L"lntlocal.lnk");
    for (i = 0; i < _countof(Cases); i++)
    {
        if (Cases[i].Verb && !wcscmp(Cases[i].Verb, L"runas") && !IsUserAnAdmin())
        {
            skip("%u: Windows would ask the user\n", i);
            continue;
        }
        GetSystemDirectoryW(Target, _countof(Target));
        PathAppendW(Target, Cases[i].Target);
        if (!CreateLocalLink(Link, Target, L"/c exit"))
        {
            ok(FALSE, "%u: The shortcut could not be created\n", i);
            continue;
        }
        Done = Execute(Link, Cases[i].Verb, SEE_MASK_NOASYNC, &Direct);
        ok(Done == Cases[i].Exists, "%u: ShellExecuteExW returned %d, error %lu\n", i, Done, Direct);
        Done = Execute(Link, Cases[i].Verb, SEE_MASK_ASYNCOK, &Error);
        ok(Done == Cases[i].Exists, "%u: With SEE_MASK_ASYNCOK ShellExecuteExW returned %d\n", i, Done);
        ok(Error == Direct, "%u: With SEE_MASK_ASYNCOK the error is %lu, not %lu\n", i, Error, Direct);
    }
    DeleteFileW(Link);
}

class CDropped : public IDropTarget, public IClassFactory
{
public:
    ULONG Drops = 0;

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IClassFactory)
            *ppv = static_cast<IClassFactory *>(this);
        else
            *ppv = riid == IID_IDropTarget ? static_cast<IDropTarget *>(this) : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown *Outer, REFIID riid, void **ppv) override { return QueryInterface(riid, ppv); }
    STDMETHODIMP LockServer(BOOL Lock) override { return S_OK; }
    STDMETHODIMP DragEnter(IDataObject *Data, DWORD Keys, POINTL Point, DWORD *Effect) override { return S_OK; }
    STDMETHODIMP DragOver(DWORD Keys, POINTL Point, DWORD *Effect) override { return S_OK; }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject *Data, DWORD Keys, POINTL Point, DWORD *Effect) override
    {
        Drops++;
        return S_OK;
    }
};

/* the program behind the drop target is this thread, which finds the file dropped when the call is back */
static void TestLocalDrop(void)
{
    static const CLSID Class = { 0x6e0f7c52, 0x3b1d, 0x4a86, { 0x9c, 0x47, 0x2d, 0x15, 0x8e, 0x60, 0xb3, 0xf4 } };
    static const WCHAR ClassText[] = L"{6E0F7C52-3B1D-4A86-9C47-2D158E60B3F4}";
    WCHAR Link[MAX_PATH], File[MAX_PATH];
    CDropped Target;
    DWORD Cookie = 0, Error;
    HANDLE Handle;
    PCWSTR Name;
    UINT i;

    GetTempPathW(_countof(File), File);
    wcscpy(Link, File);
    PathAppendW(File, L"lntlocal.lntdrop");
    PathAppendW(Link, L"lntdrop.lnk");
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "The file could not be created, error %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(CreateLocalLink(Link, File, L""), "The shortcut could not be created\n");
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntdrop", NULL, REG_SZ, L"lntdropfile", sizeof(L"lntdropfile"));
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Classes\\lntdropfile\\shell\\open\\DropTarget", L"Clsid", REG_SZ, ClassText,
                sizeof(ClassText));
    ok(CoRegisterClassObject(Class, static_cast<IClassFactory *>(&Target), CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE,
                             &Cookie) == S_OK, "CoRegisterClassObject failed\n");
    for (i = 0; i < 4; i++)
    {
        Name = i & 1 ? Link : File;
        Target.Drops = 0;
        ok(Execute(Name, NULL, i & 2 ? SEE_MASK_ASYNCOK : SEE_MASK_NOASYNC, &Error), "%u: Error %lu\n", i, Error);
        ok(Target.Drops == 1, "%u: The file was dropped %lu times when the call was back\n", i, Target.Drops);
    }
    CoRevokeClassObject(Cookie);
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntdrop");
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\lntdropfile");
    DeleteFileW(Link);
    DeleteFileW(File);
}

static ULONG Executes;
static HSZ DdeTopic;

static HDDEDATA CALLBACK OnDde(UINT Type, UINT Format, HCONV Conversation, HSZ First, HSZ Second, HDDEDATA Data,
                               ULONG_PTR Data1, ULONG_PTR Data2)
{
    if (Type == XTYP_CONNECT)
        return (HDDEDATA)(ULONG_PTR)!DdeCmpStringHandles(First, DdeTopic);
    if (Type != XTYP_EXECUTE)
        return NULL;
    Executes++;
    return (HDDEDATA)DDE_FACK;
}

/* a program that opens its files by DDE gets the command before ShellExecuteExW returns */
static void TestLocalDde(void)
{
    static const struct { PCWSTR Key, Text; } Values[] =
    {
        { L"Software\\Classes\\.lntdde", L"lntddefile" },
        { L"Software\\Classes\\lntddefile\\shell\\open\\command", L"cmd.exe /c exit" },
        { L"Software\\Classes\\lntddefile\\shell\\open\\ddeexec", L"[open(\"%1\")]" },
        { L"Software\\Classes\\lntddefile\\shell\\open\\ddeexec\\application", L"LntDdeTest" },
        { L"Software\\Classes\\lntddefile\\shell\\open\\ddeexec\\topic", L"LntDdeTopic" },
    };
    static const ULONG Masks[] = { SEE_MASK_NOASYNC, SEE_MASK_ASYNCOK };
    WCHAR Link[MAX_PATH], Target[MAX_PATH];
    DWORD Instance = 0, Error;
    HSZ Service;
    HANDLE File;
    BOOL Done;
    UINT i;

    GetTempPathW(_countof(Target), Target);
    wcscpy(Link, Target);
    PathAppendW(Target, L"lntlocal.lntdde");
    PathAppendW(Link, L"lntdde.lnk");
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Target, GetLastError());
    CloseHandle(File);
    for (i = 0; i < _countof(Values); i++)
        SHSetValueW(HKEY_CURRENT_USER, Values[i].Key, NULL, REG_SZ, Values[i].Text, (lstrlenW(Values[i].Text) + 1) * sizeof(WCHAR));
    ok(DdeInitializeW(&Instance, OnDde, CBF_SKIP_ALLNOTIFICATIONS, 0) == DMLERR_NO_ERROR, "DdeInitializeW failed\n");
    Service = DdeCreateStringHandleW(Instance, L"LntDdeTest", CP_WINUNICODE);
    DdeTopic = DdeCreateStringHandleW(Instance, L"LntDdeTopic", CP_WINUNICODE);
    ok(DdeNameService(Instance, Service, NULL, DNS_REGISTER) != NULL, "DdeNameService failed\n");
    if (CreateLocalLink(Link, Target, L""))
    {
        for (i = 0; i < _countof(Masks); i++)
        {
            Executes = 0;
            Done = Execute(Link, NULL, Masks[i], &Error);
            ok(Done, "%u: ShellExecuteExW failed with error %lu\n", i, Error);
            ok(Executes == 1, "%u: %lu commands\n", i, Executes);
        }
    }
    else
        ok(FALSE, "The shortcut could not be created\n");
    DdeNameService(Instance, Service, NULL, DNS_UNREGISTER);
    DdeFreeStringHandle(Instance, Service);
    DdeFreeStringHandle(Instance, DdeTopic);
    DdeUninitialize(Instance);
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.lntdde");
    SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\lntddefile");
    DeleteFileW(Link);
    DeleteFileW(Target);
}

START_TEST(ShellExecuteLocal)
{
    CCoInit Init;

    TestLocalLinks();
    TestLocalDrop();
    TestLocalDde();
}
