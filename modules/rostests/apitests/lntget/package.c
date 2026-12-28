/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers an unpacked application package for the lntget tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>
#include <strsafe.h>

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#include <windows.management.deployment.h>

#include "package.h"

typedef IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress DEPLOYMENT;
typedef IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress DEPLOYMENT_HANDLER;

static HANDLE CompletedEvent;

static HRESULT WINAPI
Handler_QueryInterface(DEPLOYMENT_HANDLER *Handler, REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress))
    {
        *Object = Handler;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Handler_AddRef(DEPLOYMENT_HANDLER *Handler)
{
    return 2;
}

static ULONG WINAPI
Handler_Release(DEPLOYMENT_HANDLER *Handler)
{
    return 1;
}

static HRESULT WINAPI
Handler_Invoke(DEPLOYMENT_HANDLER *Handler, DEPLOYMENT *Operation, AsyncStatus Status)
{
    SetEvent(CompletedEvent);
    return S_OK;
}

static IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgressVtbl HandlerVtbl =
{
    Handler_QueryInterface,
    Handler_AddRef,
    Handler_Release,
    Handler_Invoke,
};

static DEPLOYMENT_HANDLER CompletedHandler = { &HandlerVtbl };

static HRESULT
FinishDeployment(DEPLOYMENT *Operation)
{
    HRESULT hr, ErrorCode = E_UNEXPECTED;
    IAsyncInfo *Info;

    CompletedEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = CompletedEvent ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    if (SUCCEEDED(hr))
        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_put_Completed(Operation, &CompletedHandler);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(CompletedEvent, INFINITE);
        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_QueryInterface(Operation, &IID_IAsyncInfo, (void **)&Info);
    }
    if (SUCCEEDED(hr))
    {
        hr = IAsyncInfo_get_ErrorCode(Info, &ErrorCode);
        IAsyncInfo_Release(Info);
    }
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release(Operation);
    if (CompletedEvent)
        CloseHandle(CompletedEvent);
    return FAILED(hr) ? hr : ErrorCode;
}

static HRESULT
CreateManager(IPackageManager **Manager)
{
    static const WCHAR ClassName[] = L"Windows.Management.Deployment.PackageManager";
    IInspectable *Instance;
    HSTRING Name;
    HRESULT hr;

    hr = WindowsCreateString(ClassName, _countof(ClassName) - 1, &Name);
    if (FAILED(hr))
        return hr;
    hr = RoActivateInstance(Name, &Instance);
    WindowsDeleteString(Name);
    if (FAILED(hr))
        return hr;
    hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)Manager);
    IInspectable_Release(Instance);
    return hr;
}

static HRESULT
CreateFileUri(PCWSTR Path, IUriRuntimeClass **Uri)
{
    static const WCHAR ClassName[] = L"Windows.Foundation.Uri";
    IUriRuntimeClassFactory *Factory;
    WCHAR Text[MAX_PATH + 16];
    HSTRING String;
    HRESULT hr;

    hr = WindowsCreateString(ClassName, _countof(ClassName) - 1, &String);
    if (FAILED(hr))
        return hr;
    hr = RoGetActivationFactory(String, &IID_IUriRuntimeClassFactory, (void **)&Factory);
    WindowsDeleteString(String);
    if (FAILED(hr))
        return hr;
    StringCchPrintfW(Text, _countof(Text), L"file:///%s", Path);
    hr = WindowsCreateString(Text, lstrlenW(Text), &String);
    if (SUCCEEDED(hr))
    {
        hr = IUriRuntimeClassFactory_CreateUri(Factory, String, Uri);
        WindowsDeleteString(String);
    }
    IUriRuntimeClassFactory_Release(Factory);
    return hr;
}

static HRESULT
RegisterUnpackedPackage(PCWSTR ManifestPath)
{
    IPackageManager *Manager;
    IUriRuntimeClass *Uri;
    DEPLOYMENT *Operation;
    HRESULT hr;

    hr = CreateManager(&Manager);
    if (FAILED(hr))
        return hr;
    hr = CreateFileUri(ManifestPath, &Uri);
    if (SUCCEEDED(hr))
    {
        hr = IPackageManager_RegisterPackageAsync(Manager, Uri, NULL, DeploymentOptions_DevelopmentMode, &Operation);
        if (SUCCEEDED(hr))
            hr = FinishDeployment(Operation);
        IUriRuntimeClass_Release(Uri);
    }
    IPackageManager_Release(Manager);
    return hr;
}

HRESULT
RemoveRegisteredPackage(PCWSTR FullName)
{
    IPackageManager *Manager;
    DEPLOYMENT *Operation;
    HSTRING Name;
    HRESULT hr;

    hr = CreateManager(&Manager);
    if (FAILED(hr))
        return hr;
    hr = WindowsCreateString(FullName, lstrlenW(FullName), &Name);
    if (SUCCEEDED(hr))
    {
        hr = IPackageManager_RemovePackageAsync(Manager, Name, &Operation);
        if (SUCCEEDED(hr))
            hr = FinishDeployment(Operation);
        WindowsDeleteString(Name);
    }
    IPackageManager_Release(Manager);
    return hr;
}

HRESULT
QueryRegisteredPackage(PCWSTR FullName, BOOL *Registered)
{
    IPackageManager *Manager;
    IPackage *Package = NULL;
    HSTRING Name;
    HRESULT hr;

    *Registered = FALSE;
    hr = CreateManager(&Manager);
    if (FAILED(hr))
        return hr;
    hr = WindowsCreateString(FullName, lstrlenW(FullName), &Name);
    if (SUCCEEDED(hr))
    {
        hr = IPackageManager_FindPackageByUserSecurityIdPackageFullName(Manager, NULL, Name, &Package);
        WindowsDeleteString(Name);
    }
    if (SUCCEEDED(hr) && Package)
    {
        *Registered = TRUE;
        IPackage_Release(Package);
    }
    IPackageManager_Release(Manager);
    return hr;
}

static const char MsixManifest[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
    "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\""
    " xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\""
    " xmlns:rescap=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities\""
    " IgnorableNamespaces=\"uap rescap\">\r\n"
    "<Identity Name=\"%s\" Publisher=\"CN=LiberNT Test\" Version=\"%s\" ProcessorArchitecture=\"neutral\"/>\r\n"
    "<Properties><DisplayName>%s</DisplayName><PublisherDisplayName>LiberNT</PublisherDisplayName>"
    "<Logo>logo.png</Logo></Properties>\r\n"
    "<Dependencies><TargetDeviceFamily Name=\"Windows.Desktop\" MinVersion=\"10.0.17763.0\""
    " MaxVersionTested=\"10.0.26100.0\"/></Dependencies>\r\n"
    "<Resources><Resource Language=\"en-us\"/></Resources>\r\n"
    "<Applications><Application Id=\"App\" Executable=\"app.exe\" EntryPoint=\"Windows.FullTrustApplication\">"
    "<uap:VisualElements DisplayName=\"App\" Description=\"App\" BackgroundColor=\"transparent\""
    " Square150x150Logo=\"logo.png\" Square44x44Logo=\"logo.png\"/></Application></Applications>\r\n"
    "<Capabilities><rescap:Capability Name=\"runFullTrust\"/></Capabilities>\r\n"
    "</Package>";

static BOOL
WriteTestFile(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;
    BOOL Ret;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Ret;
}

HRESULT
RegisterTestPackage(PCWSTR Directory, PCSTR Name, PCSTR Version, PCSTR DisplayName)
{
    static const BYTE Logo[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    WCHAR Path[MAX_PATH];
    char Manifest[2048];

    CreateDirectoryW(Directory, NULL);
    StringCchPrintfW(Path, _countof(Path), L"%s\\logo.png", Directory);
    if (!WriteTestFile(Path, Logo, sizeof(Logo)))
        return E_FAIL;
    StringCchPrintfA(Manifest, _countof(Manifest), MsixManifest, Name, Version, DisplayName);
    StringCchPrintfW(Path, _countof(Path), L"%s\\AppxManifest.xml", Directory);
    if (!WriteTestFile(Path, Manifest, (DWORD)strlen(Manifest)))
        return E_FAIL;
    return RegisterUnpackedPackage(Path);
}

void
DeleteTestPackage(PCWSTR Directory)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), L"%s\\AppxManifest.xml", Directory);
    DeleteFileW(Path);
    StringCchPrintfW(Path, _countof(Path), L"%s\\logo.png", Directory);
    DeleteFileW(Path);
    StringCchPrintfW(Path, _countof(Path), L"%s\\microsoft.system.package.metadata", Directory);
    RemoveDirectoryW(Path);
    RemoveDirectoryW(Directory);
}

LONG
SetDeveloperMode(DWORD Value, DWORD *Previous)
{
    static const WCHAR Name[] = L"AllowDevelopmentWithoutDevLicense";
    DWORD Size = sizeof(*Previous);
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock", 0, NULL, 0,
                            KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Error)
        return Error;
    if (Previous && RegQueryValueExW(Key, Name, NULL, NULL, (BYTE *)Previous, &Size))
        *Previous = ~0u;
    Error = Value == ~0u ? RegDeleteValueW(Key, Name) : RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}
