/*
 * PROJECT:     LiberNT package manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     C interface to Windows.Management.Deployment.PackageManager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <roapi.h>
#include <winstring.h>
#include <stdlib.h>

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#include <windows.management.deployment.h>

#include "packagemanager.h"

typedef IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress DEPLOYMENT;
typedef IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress DEPLOYMENT_HANDLER;

typedef struct _COMPLETION
{
    DEPLOYMENT_HANDLER Handler;
    LONG References;
    HANDLE Event;
} COMPLETION;

static HRESULT WINAPI
Completion_QueryInterface(DEPLOYMENT_HANDLER *Handler, REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress))
    {
        *Object = Handler;
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_AddRef(Handler);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Completion_AddRef(DEPLOYMENT_HANDLER *Handler)
{
    return InterlockedIncrement(&CONTAINING_RECORD(Handler, COMPLETION, Handler)->References);
}

static ULONG WINAPI
Completion_Release(DEPLOYMENT_HANDLER *Handler)
{
    COMPLETION *Completion = CONTAINING_RECORD(Handler, COMPLETION, Handler);
    LONG References = InterlockedDecrement(&Completion->References);

    if (!References)
    {
        CloseHandle(Completion->Event);
        free(Completion);
    }
    return References;
}

static HRESULT WINAPI
Completion_Invoke(DEPLOYMENT_HANDLER *Handler, DEPLOYMENT *Operation, AsyncStatus Status)
{
    SetEvent(CONTAINING_RECORD(Handler, COMPLETION, Handler)->Event);
    return S_OK;
}

static IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgressVtbl CompletionVtbl =
{
    Completion_QueryInterface,
    Completion_AddRef,
    Completion_Release,
    Completion_Invoke,
};

static HRESULT
WaitForDeployment(DEPLOYMENT *Operation)
{
    COMPLETION *Completion = malloc(sizeof(*Completion));
    HRESULT hr;

    if (!Completion)
        return E_OUTOFMEMORY;
    Completion->Handler.lpVtbl = &CompletionVtbl;
    Completion->References = 1;
    Completion->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Completion->Event)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        free(Completion);
        return hr;
    }
    hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_put_Completed(Operation, &Completion->Handler);
    if (SUCCEEDED(hr) && WaitForSingleObject(Completion->Event, INFINITE) != WAIT_OBJECT_0)
        hr = HRESULT_FROM_WIN32(GetLastError());
    Completion_Release(&Completion->Handler);
    return hr;
}

static HRESULT
CreatePackageManager(REFIID Iid, void **Manager)
{
    static const WCHAR ClassName[] = L"Windows.Management.Deployment.PackageManager";
    IInspectable *Instance;
    HSTRING_HEADER Header;
    HSTRING Name;
    HRESULT hr;

    hr = WindowsCreateStringReference(ClassName, ARRAYSIZE(ClassName) - 1, &Header, &Name);
    if (FAILED(hr))
        return hr;
    hr = RoActivateInstance(Name, &Instance);
    if (FAILED(hr))
        return hr;
    hr = IInspectable_QueryInterface(Instance, Iid, Manager);
    IInspectable_Release(Instance);
    return hr;
}

/* A thread that already has a single-threaded apartment keeps it, PackageManager is agile */
static HRESULT
EnterApartment(BOOL *Entered)
{
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);

    *Entered = SUCCEEDED(hr);
    return hr == RPC_E_CHANGED_MODE ? S_OK : hr;
}

static BOOL
IsSystemPackage(IPackage *Package)
{
    PackageSignatureKind Kind = PackageSignatureKind_None;
    IPackage4 *Package4;

    if (FAILED(IPackage_QueryInterface(Package, &IID_IPackage4, (void **)&Package4)))
        return FALSE;
    if (FAILED(IPackage4_get_SignatureKind(Package4, &Kind)))
        Kind = PackageSignatureKind_None;
    IPackage4_Release(Package4);
    return Kind == PackageSignatureKind_System;
}

static void
ReleasePackageStrings(DEPLOYED_PACKAGE *Entry)
{
    WindowsDeleteString(Entry->Name);
    WindowsDeleteString(Entry->FamilyName);
    WindowsDeleteString(Entry->FullName);
    WindowsDeleteString(Entry->DisplayName);
    WindowsDeleteString(Entry->Publisher);
}

static HRESULT
ReadPackage(IPackage *Package, DEPLOYED_PACKAGE *Entry)
{
    PackageVersion Version;
    IPackage2 *Package2;
    IPackageId *Id;
    HRESULT hr;

    ZeroMemory(Entry, sizeof(*Entry));
    hr = IPackage_get_Id(Package, &Id);
    if (FAILED(hr))
        return hr;
    hr = IPackageId_get_Name(Id, &Entry->Name);
    if (SUCCEEDED(hr))
        hr = IPackageId_get_FamilyName(Id, &Entry->FamilyName);
    if (SUCCEEDED(hr))
        hr = IPackageId_get_FullName(Id, &Entry->FullName);
    if (SUCCEEDED(hr))
        hr = IPackageId_get_Version(Id, &Version);
    IPackageId_Release(Id);
    if (FAILED(hr))
    {
        ReleasePackageStrings(Entry);
        return hr;
    }
    Entry->Version[0] = Version.Major;
    Entry->Version[1] = Version.Minor;
    Entry->Version[2] = Version.Build;
    Entry->Version[3] = Version.Revision;

    if (SUCCEEDED(IPackage_QueryInterface(Package, &IID_IPackage2, (void **)&Package2)))
    {
        if (FAILED(IPackage2_get_DisplayName(Package2, &Entry->DisplayName)))
            Entry->DisplayName = NULL;
        if (FAILED(IPackage2_get_PublisherDisplayName(Package2, &Entry->Publisher)))
            Entry->Publisher = NULL;
        IPackage2_Release(Package2);
    }
    return S_OK;
}

static HRESULT
ReadPackages(IIterator_Package *Iterator, DEPLOYED_PACKAGE **Packages, UINT32 *Count)
{
    DEPLOYED_PACKAGE *Grown;
    UINT32 Capacity = 0;
    IPackage *Package;
    boolean Current;
    HRESULT hr;

    hr = IIterator_Package_get_HasCurrent(Iterator, &Current);
    while (SUCCEEDED(hr) && Current)
    {
        if (*Count == Capacity)
        {
            Capacity = Capacity ? Capacity * 2 : 16;
            Grown = realloc(*Packages, Capacity * sizeof(**Packages));
            if (!Grown)
                return E_OUTOFMEMORY;
            *Packages = Grown;
        }
        hr = IIterator_Package_get_Current(Iterator, &Package);
        if (FAILED(hr))
            break;
        if (!IsSystemPackage(Package))
        {
            hr = ReadPackage(Package, &(*Packages)[*Count]);
            if (SUCCEEDED(hr))
                ++*Count;
        }
        IPackage_Release(Package);
        if (SUCCEEDED(hr))
            hr = IIterator_Package_MoveNext(Iterator, &Current);
    }
    return hr;
}

void
FreeDeployedPackages(DEPLOYED_PACKAGE *Packages, UINT32 Count)
{
    UINT32 Index;

    for (Index = 0; Index < Count; Index++)
        ReleasePackageStrings(&Packages[Index]);
    free(Packages);
}

HRESULT
ListDeployedPackages(DEPLOYED_PACKAGE **Packages, UINT32 *Count)
{
    IIterable_Package *Collection;
    IIterator_Package *Iterator;
    IPackageManager2 *Manager;
    BOOL Entered;
    HRESULT hr;

    *Packages = NULL;
    *Count = 0;
    hr = EnterApartment(&Entered);
    if (FAILED(hr))
        return hr;
    hr = CreatePackageManager(&IID_IPackageManager2, (void **)&Manager);
    if (SUCCEEDED(hr))
    {
        hr = IPackageManager2_FindPackagesByUserSecurityIdWithPackageTypes(Manager, NULL, PackageTypes_Main | PackageTypes_Framework,
                                                                           &Collection);
        if (SUCCEEDED(hr))
        {
            hr = IIterable_Package_First(Collection, &Iterator);
            if (SUCCEEDED(hr))
            {
                hr = ReadPackages(Iterator, Packages, Count);
                IIterator_Package_Release(Iterator);
            }
            IIterable_Package_Release(Collection);
        }
        IPackageManager2_Release(Manager);
    }
    if (Entered)
        RoUninitialize();
    if (FAILED(hr))
    {
        FreeDeployedPackages(*Packages, *Count);
        *Packages = NULL;
        *Count = 0;
    }
    return hr;
}

static HRESULT
GetDeploymentError(DEPLOYMENT *Operation, HSTRING *ErrorText)
{
    IDeploymentResult *Result;
    IAsyncInfo *Info;
    HRESULT hr, Error;

    hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_QueryInterface(Operation, &IID_IAsyncInfo, (void **)&Info);
    if (FAILED(hr))
        return hr;
    hr = IAsyncInfo_get_ErrorCode(Info, &Error);
    IAsyncInfo_Release(Info);
    if (FAILED(hr) || SUCCEEDED(Error))
        return hr;
    if (SUCCEEDED(IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_GetResults(Operation, &Result)) && Result)
    {
        if (FAILED(IDeploymentResult_get_ErrorText(Result, ErrorText)))
            *ErrorText = NULL;
        IDeploymentResult_Release(Result);
    }
    return Error;
}

HRESULT
RemoveDeployedPackage(PCWSTR FullName, HSTRING *ErrorText)
{
    IPackageManager *Manager;
    DEPLOYMENT *Operation;
    HSTRING_HEADER Header;
    HSTRING Name;
    BOOL Entered;
    HRESULT hr;

    *ErrorText = NULL;
    hr = WindowsCreateStringReference(FullName, lstrlenW(FullName), &Header, &Name);
    if (FAILED(hr))
        return hr;
    hr = EnterApartment(&Entered);
    if (FAILED(hr))
        return hr;
    hr = CreatePackageManager(&IID_IPackageManager, (void **)&Manager);
    if (SUCCEEDED(hr))
    {
        hr = IPackageManager_RemovePackageAsync(Manager, Name, &Operation);
        if (SUCCEEDED(hr))
        {
            hr = WaitForDeployment(Operation);
            if (SUCCEEDED(hr))
                hr = GetDeploymentError(Operation, ErrorText);
            IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release(Operation);
        }
        IPackageManager_Release(Manager);
    }
    if (Entered)
        RoUninitialize();
    return hr;
}
