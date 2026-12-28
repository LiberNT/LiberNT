/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.Management.Deployment.PackageManager activation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#include <windows.management.deployment.h>

static const WCHAR ListClass[] = L"Windows.Foundation.Collections.IVector`1<Windows.ApplicationModel.Package>";
static const WCHAR IteratorClass[] = L"Windows.Foundation.Collections.IIterator`1<Windows.ApplicationModel.Package>";

static BOOL
IsAdministrator(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    BOOL Member = FALSE;
    PSID Admins;

    if (!AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins))
        return FALSE;
    if (!CheckTokenMembership(NULL, Admins, &Member))
        Member = FALSE;
    FreeSid(Admins);
    return Member;
}

static void
CheckClassName(
    _In_ void *Object,
    _In_ const WCHAR *Expected)
{
    HSTRING Name = NULL;
    HRESULT hr;

    hr = IInspectable_GetRuntimeClassName((IInspectable *)Object, &Name);
    ok(hr == S_OK, "GetRuntimeClassName returned %#lx, expected the name %ls\n", hr, Expected);
    if (FAILED(hr))
        return;
    ok(wcscmp(WindowsGetStringRawBuffer(Name, NULL), Expected) == 0, "The class is %ls, expected %ls\n",
       WindowsGetStringRawBuffer(Name, NULL), Expected);
    WindowsDeleteString(Name);
}

static void
TestFindPackages(IPackageManager *Manager)
{
    IIterable_Package *Packages = NULL;
    IIterator_Package *Iterator = NULL;
    BOOL Admin = IsAdministrator();
    boolean HasCurrent;
    HRESULT hr;

    hr = IPackageManager_FindPackages(Manager, &Packages);
    ok(hr == (Admin ? S_OK : E_ACCESSDENIED), "FindPackages returned %#lx for %s\n", hr,
       Admin ? "an administrator" : "a caller that is not an administrator");
    if (hr != S_OK)
        return;

    ok(Packages != NULL, "FindPackages returned no list\n");
    if (!Packages)
        return;
    CheckClassName(Packages, ListClass);
    hr = IIterable_Package_First(Packages, &Iterator);
    ok(hr == S_OK, "First returned %#lx\n", hr);
    if (SUCCEEDED(hr) && Iterator)
    {
        CheckClassName(Iterator, IteratorClass);
        hr = IIterator_Package_get_HasCurrent(Iterator, &HasCurrent);
        ok(hr == S_OK, "get_HasCurrent returned %#lx\n", hr);
        IIterator_Package_Release(Iterator);
    }
    IIterable_Package_Release(Packages);
}

static void
CheckNoPackages(
    _In_ UINT Index,
    _In_ HRESULT hr,
    _In_ HRESULT Expected,
    _In_ IIterable_Package *Packages)
{
    IIterator_Package *Iterator = NULL;
    boolean HasCurrent = TRUE;

    ok(hr == Expected, "Lookup %u returned %#lx, expected %#lx\n", Index, hr, Expected);
    if (FAILED(hr))
    {
        ok(Packages == (IIterable_Package *)0xdeadbeef, "Lookup %u failed and set the list to %p\n", Index, Packages);
        return;
    }
    ok(Packages != NULL && Packages != (IIterable_Package *)0xdeadbeef, "Lookup %u returned the list %p\n", Index, Packages);
    if (!Packages || Packages == (IIterable_Package *)0xdeadbeef)
        return;
    CheckClassName(Packages, ListClass);
    hr = IIterable_Package_First(Packages, &Iterator);
    ok(hr == S_OK, "First of lookup %u returned %#lx\n", Index, hr);
    if (SUCCEEDED(hr) && Iterator)
    {
        CheckClassName(Iterator, IteratorClass);
        hr = IIterator_Package_get_HasCurrent(Iterator, &HasCurrent);
        ok(hr == S_OK && !HasCurrent, "Lookup %u found a package, hr %#lx\n", Index, hr);
        IIterator_Package_Release(Iterator);
    }
    IIterable_Package_Release(Packages);
}

static void
TestFindPackagesForUser(
    _In_ IPackageManager *Manager,
    _In_ IPackageManager2 *Manager2)
{
    static const WCHAR Missing[] = L"LiberNT.MissingPackage_ya2fgkz3nks94";
    const HRESULT OtherUser = IsAdministrator() ? S_OK : E_ACCESSDENIED;
    const struct
    {
        const WCHAR *Sid;
        const WCHAR *Family;
        PackageTypes Types;
        HRESULT Expected;
    } Lookups[] =
    {
        { L"", Missing, PackageTypes_Main, S_OK },
        { L"", Missing, PackageTypes_None, S_OK },
        { L"", Missing, PackageTypes_All, S_OK },
        { L"", L"NoPublisherHash", PackageTypes_Main, S_OK },
        { L"", L"", PackageTypes_Main, E_INVALIDARG },
        { L"S-1-5-21-1-2-3-1000", Missing, PackageTypes_Main, OtherUser },
        { L"NotASid", Missing, PackageTypes_Main, HRESULT_FROM_WIN32(ERROR_INVALID_SID) },
    };
    IIterable_Package *Packages;
    HSTRING Sid, Family;
    HRESULT hr;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Lookups); Index++)
    {
        Sid = CreateHString(Lookups[Index].Sid);
        Family = CreateHString(Lookups[Index].Family);
        Packages = (IIterable_Package *)0xdeadbeef;
        hr = IPackageManager_FindPackagesByUserSecurityIdPackageFamilyName(Manager, Sid, Family, &Packages);
        CheckNoPackages(Index, hr, Lookups[Index].Expected, Packages);
        Packages = (IIterable_Package *)0xdeadbeef;
        hr = IPackageManager2_FindPackagesByUserSecurityIdPackageFamilyNameWithPackageTypes(Manager2, Sid, Family,
                                                                                            Lookups[Index].Types, &Packages);
        CheckNoPackages(Index, hr, Lookups[Index].Expected, Packages);
        WindowsDeleteString(Family);
        WindowsDeleteString(Sid);
    }
}

struct deploy_handler
{
    IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress IHandler_iface;
    LONG Refcount;
    HANDLE Event;
    AsyncStatus Status;
    LONG Calls;
};

static inline struct deploy_handler *
DeployHandlerFromIface(IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Iface)
{
    return CONTAINING_RECORD(Iface, struct deploy_handler, IHandler_iface);
}

static HRESULT WINAPI
DeployHandler_QueryInterface(IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Iface,
                             REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject) ||
        IsEqualGUID(Iid, &IID_IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress))
    {
        *Out = Iface;
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_AddRef(Iface);
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
DeployHandler_AddRef(IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Iface)
{
    return InterlockedIncrement(&DeployHandlerFromIface(Iface)->Refcount);
}

static ULONG WINAPI
DeployHandler_Release(IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Iface)
{
    struct deploy_handler *Handler = DeployHandlerFromIface(Iface);
    LONG Refcount = InterlockedDecrement(&Handler->Refcount);

    ok(Refcount >= 0, "Completed handler released %ld times too often\n", -Refcount);
    if (!Refcount)
    {
        CloseHandle(Handler->Event);
        free(Handler);
    }
    return Refcount;
}

static HRESULT WINAPI
DeployHandler_Invoke(IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Iface,
                     IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation, AsyncStatus Status)
{
    struct deploy_handler *Handler = DeployHandlerFromIface(Iface);

    Handler->Status = Status;
    InterlockedIncrement(&Handler->Calls);
    SetEvent(Handler->Event);
    return S_OK;
}

static IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgressVtbl DeployHandlerVtbl =
{
    DeployHandler_QueryInterface,
    DeployHandler_AddRef,
    DeployHandler_Release,
    DeployHandler_Invoke,
};

static struct deploy_handler *
CreateDeployHandler(VOID)
{
    struct deploy_handler *Handler = calloc(1, sizeof(*Handler));

    ok(Handler != NULL, "No memory for the completed handler\n");
    if (!Handler)
        return NULL;
    Handler->IHandler_iface.lpVtbl = &DeployHandlerVtbl;
    Handler->Refcount = 1;
    Handler->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    return Handler;
}

static IUriRuntimeClass *
MakeFileUri(
    _In_ const WCHAR *Name)
{
    IUriRuntimeClassFactory *Factory = NULL;
    IUriRuntimeClass *Uri = NULL;
    WCHAR Text[MAX_PATH + 16], Path[MAX_PATH];
    HSTRING String;
    HRESULT hr;

    GetTempPathW(ARRAYSIZE(Path), Path);
    swprintf(Text, ARRAYSIZE(Text), L"file:///%ls%ls", Path, Name);
    hr = GetFactory(L"Windows.Foundation.Uri", &IID_IUriRuntimeClassFactory, (void **)&Factory);
    ok(hr == S_OK, "Uri factory returned %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    String = CreateHString(Text);
    hr = IUriRuntimeClassFactory_CreateUri(Factory, String, &Uri);
    ok(hr == S_OK, "CreateUri returned %#lx\n", hr);
    WindowsDeleteString(String);
    IUriRuntimeClassFactory_Release(Factory);
    return Uri;
}

static IAddPackageOptions *
TestAddPackageOptions(
    _In_opt_ IUriRuntimeClass *Location)
{
    IAddPackageOptions *Options = NULL;
    IVector_Uri *Uris = NULL;
    IVector_HSTRING *Names = NULL;
    IUriRuntimeClass *Uri = NULL;
    IPackageVolume *Volume = (IPackageVolume *)0xdeadbeef;
    StubPackageOption Stub = StubPackageOption_UsePreference;
    IInspectable *Instance = NULL;
    HSTRING Name, Text = NULL, Expected = NULL;
    boolean Value = TRUE;
    UINT32 Size = 1;
    INT32 Order = 1;
    HRESULT hr;

    Name = CreateHString(RuntimeClass_Windows_Management_Deployment_AddPackageOptions);
    hr = RoActivateInstance(Name, &Instance);
    WindowsDeleteString(Name);
    ok(hr == S_OK, "AddPackageOptions activation returned %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = IInspectable_QueryInterface(Instance, &IID_IAddPackageOptions, (void **)&Options);
    ok(hr == S_OK, "IAddPackageOptions query returned %#lx\n", hr);
    IInspectable_Release(Instance);
    if (FAILED(hr))
        return NULL;

    hr = IAddPackageOptions_get_ExternalLocationUri(Options, &Uri);
    ok(hr == S_OK, "get_ExternalLocationUri returned %#lx\n", hr);
    ok(Uri == NULL, "default ExternalLocationUri is %p\n", Uri);
    hr = IAddPackageOptions_get_TargetVolume(Options, &Volume);
    ok(hr == S_OK, "get_TargetVolume returned %#lx\n", hr);
    ok(Volume == NULL, "default TargetVolume is %p\n", Volume);
    hr = IAddPackageOptions_get_StubPackageOption(Options, &Stub);
    ok(hr == S_OK, "get_StubPackageOption returned %#lx\n", hr);
    ok(Stub == StubPackageOption_Default, "default StubPackageOption is %d\n", Stub);
    hr = IAddPackageOptions_get_AllowUnsigned(Options, &Value);
    ok(hr == S_OK, "get_AllowUnsigned returned %#lx\n", hr);
    ok(Value == FALSE, "default AllowUnsigned is %d\n", Value);
    hr = IAddPackageOptions_put_AllowUnsigned(Options, TRUE);
    ok(hr == S_OK, "put_AllowUnsigned returned %#lx\n", hr);
    hr = IAddPackageOptions_get_AllowUnsigned(Options, &Value);
    ok(hr == S_OK && Value == TRUE, "AllowUnsigned is %d after put, hr %#lx\n", Value, hr);
    hr = IAddPackageOptions_put_AllowUnsigned(Options, FALSE);
    ok(hr == S_OK, "put_AllowUnsigned returned %#lx\n", hr);
    hr = IAddPackageOptions_get_DependencyPackageUris(Options, &Uris);
    ok(hr == S_OK, "get_DependencyPackageUris returned %#lx\n", hr);
    ok(Uris != NULL, "no DependencyPackageUris vector\n");
    if (Uris)
    {
        hr = IVector_Uri_get_Size(Uris, &Size);
        ok(hr == S_OK && Size == 0, "DependencyPackageUris size %u, hr %#lx\n", Size, hr);
        IVector_Uri_Release(Uris);
    }
    hr = IAddPackageOptions_get_OptionalPackageFamilyNames(Options, &Names);
    ok(hr == S_OK, "get_OptionalPackageFamilyNames returned %#lx\n", hr);
    ok(Names != NULL, "no OptionalPackageFamilyNames vector\n");
    if (Names)
    {
        Size = 1;
        hr = IVector_HSTRING_get_Size(Names, &Size);
        ok(hr == S_OK && Size == 0, "OptionalPackageFamilyNames size %u, hr %#lx\n", Size, hr);
        IVector_HSTRING_Release(Names);
    }

    if (Location)
    {
        hr = IAddPackageOptions_put_ExternalLocationUri(Options, Location);
        ok(hr == S_OK, "put_ExternalLocationUri returned %#lx\n", hr);
        hr = IAddPackageOptions_get_ExternalLocationUri(Options, &Uri);
        ok(hr == S_OK, "get_ExternalLocationUri returned %#lx\n", hr);
        ok(Uri != NULL, "ExternalLocationUri is NULL after put\n");
        if (Uri)
        {
            IUriRuntimeClass_get_AbsoluteUri(Uri, &Text);
            IUriRuntimeClass_get_AbsoluteUri(Location, &Expected);
            WindowsCompareStringOrdinal(Text, Expected, &Order);
            ok(Order == 0, "ExternalLocationUri is %ls\n", WindowsGetStringRawBuffer(Text, NULL));
            WindowsDeleteString(Text);
            WindowsDeleteString(Expected);
            IUriRuntimeClass_Release(Uri);
        }
    }
    return Options;
}

static void
TestAddPackageByUri(
    _In_ IInspectable *Instance)
{
    struct deploy_handler *Handler = CreateDeployHandler();
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation = NULL;
    IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *Completed = NULL;
    IDeploymentResult *Result = NULL;
    IAddPackageOptions *Options;
    IPackageManager9 *Manager9;
    IUriRuntimeClass *Package, *Location;
    IAsyncInfo *Info = NULL;
    AsyncStatus Status = Started;
    HRESULT hr, ErrorCode = S_OK, Extended = S_OK;
    HSTRING Text = NULL;

    Package = MakeFileUri(L"libernt-missing-package.msix");
    Location = MakeFileUri(L"");
    Options = TestAddPackageOptions(Location);
    hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager9, (void **)&Manager9);
    ok(hr == S_OK, "IPackageManager9 query failed, hr %#lx\n", hr);
    if (FAILED(hr))
        Manager9 = NULL;
    if (Manager9 && Package && Options)
    {
        hr = IPackageManager9_AddPackageByUriAsync(Manager9, Package, Options, &Operation);
        ok(hr == S_OK, "AddPackageByUriAsync returned %#lx\n", hr);
        ok(Operation != NULL, "AddPackageByUriAsync returned no operation\n");
    }
    if (Operation)
    {
        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_put_Completed(Operation, &Handler->IHandler_iface);
        ok(hr == S_OK, "put_Completed returned %#lx\n", hr);
        ok(WaitForSingleObject(Handler->Event, 30000) == WAIT_OBJECT_0, "the deployment never completed\n");
        ok(Handler->Calls == 1, "Completed handler called %ld times\n", Handler->Calls);
        ok(Handler->Status == Error, "Completed handler status %d\n", Handler->Status);
        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_put_Completed(Operation, &Handler->IHandler_iface);
        ok(hr == E_ILLEGAL_DELEGATE_ASSIGNMENT, "second put_Completed returned %#lx\n", hr);
        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_get_Completed(Operation, &Completed);
        ok(hr == S_OK, "get_Completed returned %#lx\n", hr);
        if (Completed)
            IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_Release(Completed);

        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_QueryInterface(Operation, &IID_IAsyncInfo, (void **)&Info);
        ok(hr == S_OK, "IAsyncInfo query returned %#lx\n", hr);
        if (Info)
        {
            hr = IAsyncInfo_get_Status(Info, &Status);
            ok(hr == S_OK && Status == Error, "operation status %d, hr %#lx\n", Status, hr);
            hr = IAsyncInfo_get_ErrorCode(Info, &ErrorCode);
            ok(hr == S_OK && FAILED(ErrorCode), "operation error code %#lx, hr %#lx\n", ErrorCode, hr);
        }

        hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_GetResults(Operation, &Result);
        ok(hr == S_OK, "GetResults of a failed deployment returned %#lx\n", hr);
        ok(Result != NULL, "GetResults of a failed deployment returned no result\n");
        if (Result)
        {
            hr = IDeploymentResult_get_ExtendedErrorCode(Result, &Extended);
            ok(hr == S_OK, "get_ExtendedErrorCode returned %#lx\n", hr);
            ok(Extended == ErrorCode, "ExtendedErrorCode %#lx, operation error code %#lx\n", Extended, ErrorCode);
            hr = IDeploymentResult_get_ErrorText(Result, &Text);
            ok(hr == S_OK, "get_ErrorText returned %#lx\n", hr);
            WindowsDeleteString(Text);
            IDeploymentResult_Release(Result);
        }
        if (Info)
        {
            hr = IAsyncInfo_Close(Info);
            ok(hr == S_OK, "Close returned %#lx\n", hr);
            IAsyncInfo_Release(Info);
        }
        IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release(Operation);
    }
    if (Options)
        IAddPackageOptions_Release(Options);
    if (Location)
        IUriRuntimeClass_Release(Location);
    if (Package)
        IUriRuntimeClass_Release(Package);
    DeployHandler_Release(&Handler->IHandler_iface);
    if (Manager9)
        IPackageManager9_Release(Manager9);
}

static void
TestAsStandardUser(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 40];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Token, Limited;
    BOOL Ret;

    Ret = OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token);
    ok(Ret, "OpenProcessToken failed, error %lu\n", GetLastError());
    if (!Ret)
        return;
    Ret = CreateRestrictedToken(Token, LUA_TOKEN, 0, NULL, 0, NULL, 0, NULL, &Limited);
    ok(Ret, "CreateRestrictedToken failed, error %lu\n", GetLastError());
    CloseHandle(Token);
    if (!Ret)
        return;
    Ret = AllocateAndInitializeSid(&Authority, 1, SECURITY_MANDATORY_MEDIUM_RID, 0, 0, 0, 0, 0, 0, 0, &Label.Label.Sid);
    ok(Ret, "AllocateAndInitializeSid failed, error %lu\n", GetLastError());
    if (Ret)
    {
        Ret = SetTokenInformation(Limited, TokenIntegrityLevel, &Label, sizeof(Label));
        ok(Ret, "Setting the integrity level failed, error %lu\n", GetLastError());
        FreeSid(Label.Label.Sid);
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(CommandLine, L"\"%s\" PackageManager user", Path);
    Ret = CreateProcessAsUserW(Limited, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessAsUserW failed, error %lu\n", GetLastError());
    CloseHandle(Limited);
    if (!Ret)
        return;
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(PackageManager)
{
    IActivationFactory *Factory;
    IInspectable *Instance;
    IPackageManager *Manager;
    IPackageManager2 *Manager2;
    IAgileObject *Agile;
    BOOL StandardUser;
    char **Arguments;
    HRESULT hr;

    StandardUser = winetest_get_mainargs(&Arguments) > 2 && !strcmp(Arguments[2], "user");
    if (StandardUser)
        ok(!IsAdministrator(), "The child is still an administrator\n");

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize failed, hr %#lx\n", hr);

    TraceActivatableClass(RuntimeClass_Windows_Management_Deployment_PackageManager);
    hr = GetFactory(RuntimeClass_Windows_Management_Deployment_PackageManager, &IID_IActivationFactory, (void **)&Factory);
    ok(hr == S_OK, "RoGetActivationFactory failed, hr %#lx\n", hr);
    if (FAILED(hr))
    {
        RoUninitialize();
        return;
    }

    Instance = NULL;
    hr = IActivationFactory_ActivateInstance(Factory, &Instance);
    ok(hr == S_OK, "ActivateInstance returned hr %#lx\n", hr);
    ok(Instance != NULL, "ActivateInstance returned no instance\n");
    if (SUCCEEDED(hr) && Instance)
    {
        hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
        ok(hr == S_OK, "IPackageManager query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            TestFindPackages(Manager);
            IPackageManager_Release(Manager);
        }

        hr = IInspectable_QueryInterface(Instance, &IID_IPackageManager2, (void **)&Manager2);
        ok(hr == S_OK, "IPackageManager2 query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            if (SUCCEEDED(IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager)))
            {
                TestFindPackagesForUser(Manager, Manager2);
                IPackageManager_Release(Manager);
            }
            IPackageManager2_Release(Manager2);
        }

        if (!StandardUser)
            TestAddPackageByUri(Instance);

        hr = IInspectable_QueryInterface(Instance, &IID_IAgileObject, (void **)&Agile);
        ok(hr == S_OK, "IAgileObject query failed, hr %#lx\n", hr);
        if (SUCCEEDED(hr))
            IAgileObject_Release(Agile);

        IInspectable_Release(Instance);
    }

    IActivationFactory_Release(Factory);
    RoUninitialize();

    if (!StandardUser && IsAdministrator())
        TestAsStandardUser();
}
