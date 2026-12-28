/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Windows.Management.Deployment.PackageManager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#define WIDL_using_Windows_ApplicationModel
#define WIDL_using_Windows_Management_Deployment
#define WIDL_using_Windows_Storage
#define WIDL_using_Windows_System
#include <windows.management.deployment.h>
#include <appmodel.h>
#include <lm.h>
#include <sddl.h>
#include <shlobj.h>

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
            ok(FAILED(Extended), "ExtendedErrorCode %#lx, operation error code %#lx\n", Extended, ErrorCode);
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

#define LOOSE_NAME L"LiberNT.LoosePackageTest"
#define LOOSE_PUBLISHER L"CN=LiberNT Test"
#define LOOSE_FAMILY LOOSE_NAME L"_3m4fkjhr2ab88"
#define LOOSE_V1 LOOSE_NAME L"_1.0.0.0_neutral__3m4fkjhr2ab88"
#define LOOSE_V2 LOOSE_NAME L"_2.0.0.0_neutral__3m4fkjhr2ab88"
#define UNLOCK_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock"
#define UNLOCK_VALUE L"AllowDevelopmentWithoutDevLicense"

static const char ManifestFormat[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n"
    "<Package xmlns=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10\""
    " xmlns:uap=\"http://schemas.microsoft.com/appx/manifest/uap/windows10\""
    " xmlns:rescap=\"http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities\""
    " IgnorableNamespaces=\"uap rescap\">\r\n"
    "<Identity Name=\"%ls\"%ls Version=\"%ls\" ProcessorArchitecture=\"%ls\"/>\r\n"
    "<Properties>%ls<DisplayName>%ls</DisplayName><PublisherDisplayName>LiberNT</PublisherDisplayName>"
    "<Logo>logo.png</Logo></Properties>\r\n"
    "<Dependencies><TargetDeviceFamily Name=\"Windows.Desktop\" MinVersion=\"%ls\""
    " MaxVersionTested=\"%ls\"/>%ls</Dependencies>\r\n"
    "<Resources><Resource Language=\"en-us\"/></Resources>\r\n"
    "<Applications><Application Id=\"App\" Executable=\"app.exe\" EntryPoint=\"Windows.FullTrustApplication\">"
    "<uap:VisualElements DisplayName=\"Loose\" Description=\"Loose\" BackgroundColor=\"transparent\""
    " Square150x150Logo=\"logo.png\" Square44x44Logo=\"logo.png\"/></Application>%ls</Applications>\r\n"
    "<Capabilities>%ls</Capabilities>\r\n"
    "%s";

typedef LONG (WINAPI *PFN_FINDPACKAGES)(PCWSTR, UINT32, UINT32 *, PWSTR *, UINT32 *, WCHAR *, UINT32 *);
typedef LONG (WINAPI *PFN_GETPACKAGES)(PCWSTR, UINT32 *, PWSTR *, UINT32 *, WCHAR *);
typedef LONG (WINAPI *PFN_GETPATH)(PCWSTR, UINT32 *, PWSTR);

static WCHAR LooseRoot[MAX_PATH];

static BOOL
WriteBytes(
    _In_ const WCHAR *Path,
    _In_reads_bytes_(Size) const void *Data,
    _In_ DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;
    BOOL Ret;

    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    ok(Ret, "Writing %ls failed, error %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Ret;
}

typedef struct _LOOSE_MANIFEST
{
    const WCHAR *Folder;
    const WCHAR *Version;
    const WCHAR *DisplayName;
    const WCHAR *Name;
    const WCHAR *Publisher;
    const WCHAR *Architecture;
    const WCHAR *Properties;
    const WCHAR *MinVersion;
    const WCHAR *MaxVersion;
    const WCHAR *Dependency;
    const WCHAR *Applications;
    const WCHAR *Capability;
    const char *Tail;
} LOOSE_MANIFEST;

#define APPLICATION(Id, Attributes) \
    L"<Application Id=\"" Id L"\" " Attributes L"><uap:VisualElements DisplayName=\"Loose\" Description=\"Loose\"" \
    L" BackgroundColor=\"transparent\" Square150x150Logo=\"logo.png\" Square44x44Logo=\"logo.png\"/></Application>"
#define FULL_TRUST L"EntryPoint=\"Windows.FullTrustApplication\""

static const LOOSE_MANIFEST LooseManifests[] =
{
    { L"a", L"1.0.0.0", L"First" },
    { L"b", L"1.0.0.0", L"Second" },
    { L"longfoldername", L"1.0.0.0", L"Long" },
    { L"c", L"2.0.0.0", L"Third" },
    { L"cut", L"1.0.0.0", L"Cut", .Tail = "" },
    { L"tag", L"1.0.0.0", L"Tag", .Tail = "</Packages>" },
    { L"short", L"3.0", L"Short" },
    { L"name", L"1.0.0.0", L"Name", .Name = L"Liber_NT" },
    { L"publisher", L"1.0.0.0", L"Publisher", .Publisher = L"" },
    { L"element", L"1.0.0.0", L"Element", .Properties = L"<Unknown/>" },
    { L"machine", L"1.0.0.0", L"Machine", .Architecture = L"mips" },
    { L"order", L"1.0.0.0", L"Order", .MinVersion = L"10.0.65000.0" },
    { L"future", L"1.0.0.0", L"Future", .MinVersion = L"10.0.65000.0", .MaxVersion = L"10.0.65000.0" },
    { L"oid", L"1.0.0.0", L"Oid",
      .Publisher = L" Publisher=\"CN=LiberNT Test, OID.2.25.311729368913984317654407730594956997722=1\"" },
    { L"framework", L"1.0.0.0", L"Framework", .Properties = L"<Framework>true</Framework>" },
    { L"needs", L"1.0.0.0", L"Needs",
      .Dependency = L"<PackageDependency Name=\"LiberNT.MissingPackage\" MinVersion=\"1.0.0.0\""
                    L" Publisher=\"" LOOSE_PUBLISHER L"\"/>" },
    { L"launch", L"1.0.0.0", L"Launch",
      .Applications = APPLICATION(L"Second.App", L"Executable=\"sub\\second.exe\" " FULL_TRUST)
                      APPLICATION(L"Gone", L"Executable=\"gone.exe\" " FULL_TRUST) },
    { L"distrust", L"1.0.0.0", L"Distrust", .Capability = L"<Capability Name=\"internetClient\"/>" },
    { L"outside", L"1.0.0.0", L"Outside", .Applications = APPLICATION(L"B", L"Executable=\"..\\b.exe\" " FULL_TRUST) },
    { L"library", L"1.0.0.0", L"Library", .Applications = APPLICATION(L"B", L"Executable=\"b.dll\" " FULL_TRUST) },
    { L"badid", L"1.0.0.0", L"Bad Id", .Applications = APPLICATION(L"B-1", L"Executable=\"b.exe\" " FULL_TRUST) },
    { L"reserved", L"1.0.0.0", L"Reserved Id", .Applications = APPLICATION(L"B.Nul", L"Executable=\"b.exe\" " FULL_TRUST) },
    { L"sameid", L"1.0.0.0", L"Same Id", .Applications = APPLICATION(L"App", L"Executable=\"b.exe\" " FULL_TRUST) },
    { L"noprogram", L"1.0.0.0", L"No program", .Applications = APPLICATION(L"B", FULL_TRUST) },
    { L"noentry", L"1.0.0.0", L"No entry point", .Applications = APPLICATION(L"B", L"Executable=\"b.exe\"") },
};

static void
MakeLooseFolder(
    _In_ const LOOSE_MANIFEST *Loose)
{
    static const BYTE Logo[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    WCHAR Path[MAX_PATH];
    char Manifest[4096];
    int Length;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Loose->Folder);
    CreateDirectoryW(Path, NULL);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\logo.png", LooseRoot, Loose->Folder);
    WriteBytes(Path, Logo, sizeof(Logo));
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\AppxManifest.xml", LooseRoot, Loose->Folder);
    Length = _snprintf(Manifest, sizeof(Manifest), ManifestFormat,
                       Loose->Name ? Loose->Name : LOOSE_NAME,
                       Loose->Publisher ? Loose->Publisher : L" Publisher=\"" LOOSE_PUBLISHER L"\"",
                       Loose->Version,
                       Loose->Architecture ? Loose->Architecture : L"neutral",
                       Loose->Properties ? Loose->Properties : L"",
                       Loose->DisplayName,
                       Loose->MinVersion ? Loose->MinVersion : L"10.0.17763.0",
                       Loose->MaxVersion ? Loose->MaxVersion : L"10.0.26100.0",
                       Loose->Dependency ? Loose->Dependency : L"",
                       Loose->Applications ? Loose->Applications : L"",
                       Loose->Capability ? Loose->Capability : L"<rescap:Capability Name=\"runFullTrust\"/>",
                       Loose->Tail ? Loose->Tail : "</Package>");
    ok(Length > 0 && Length < (int)sizeof(Manifest), "The manifest has %d bytes\n", Length);
    if (Length > 0 && Length < (int)sizeof(Manifest))
        WriteBytes(Path, Manifest, Length);
}

static void
RemoveLooseFolder(
    _In_ const WCHAR *Folder)
{
    WCHAR Path[MAX_PATH];

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\AppxManifest.xml", LooseRoot, Folder);
    DeleteFileW(Path);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\logo.png", LooseRoot, Folder);
    DeleteFileW(Path);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls\\microsoft.system.package.metadata", LooseRoot, Folder);
    RemoveDirectoryW(Path);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Folder);
    RemoveDirectoryW(Path);
}

static HRESULT
FinishDeployment(
    _In_ IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation,
    _In_ const char *What,
    _Out_ HRESULT *Detail)
{
    struct deploy_handler *Handler = CreateDeployHandler();
    IDeploymentResult *Result = NULL;
    IAsyncInfo *Info = NULL;
    AsyncStatus Status = Started;
    HRESULT hr, ErrorCode = E_UNEXPECTED, Extended = E_UNEXPECTED;
    HSTRING Text = NULL;

    hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_put_Completed(Operation, &Handler->IHandler_iface);
    ok(hr == S_OK, "%s: put_Completed returned %#lx\n", What, hr);
    if (SUCCEEDED(hr))
        WaitForSingleObject(Handler->Event, INFINITE);
    ok(Handler->Calls == 1, "%s: completed %ld times\n", What, Handler->Calls);

    hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_QueryInterface(Operation, &IID_IAsyncInfo, (void **)&Info);
    ok(hr == S_OK, "%s: IAsyncInfo query returned %#lx\n", What, hr);
    if (Info)
    {
        IAsyncInfo_get_Status(Info, &Status);
        IAsyncInfo_get_ErrorCode(Info, &ErrorCode);
        ok(Status == Handler->Status, "%s: status %d, handler status %d\n", What, Status, Handler->Status);
        IAsyncInfo_Release(Info);
    }
    hr = IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_GetResults(Operation, &Result);
    ok(hr == S_OK && Result, "%s: GetResults returned %#lx\n", What, hr);
    if (Result)
    {
        IDeploymentResult_get_ExtendedErrorCode(Result, &Extended);
        IDeploymentResult_get_ErrorText(Result, &Text);
        if (FAILED(Extended))
            trace("%s: %#lx, %#lx %ls\n", What, ErrorCode, Extended, WindowsGetStringRawBuffer(Text, NULL));
        ok(SUCCEEDED(Extended) == (WindowsGetStringLen(Text) == 0), "%s: error text %ls for %#lx\n", What,
           WindowsGetStringRawBuffer(Text, NULL), Extended);
        WindowsDeleteString(Text);
        IDeploymentResult_Release(Result);
    }
    ok(Status == (SUCCEEDED(Extended) ? Completed : Error), "%s: status %d for %#lx\n", What, Status, Extended);
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release(Operation);
    DeployHandler_Release(&Handler->IHandler_iface);
    *Detail = Extended;
    return ErrorCode;
}

static HRESULT
RegisterLoose(
    _In_ IPackageManager *Manager,
    _In_ const WCHAR *Folder,
    _In_ DeploymentOptions Options,
    _In_ const char *What,
    _Out_ HRESULT *Detail)
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation = NULL;
    IUriRuntimeClassFactory *Factory = NULL;
    IUriRuntimeClass *Uri = NULL;
    WCHAR Text[MAX_PATH + 16];
    HSTRING String;
    HRESULT hr;

    *Detail = E_UNEXPECTED;
    swprintf(Text, ARRAYSIZE(Text), L"file:///%ls\\%ls\\AppxManifest.xml", LooseRoot, Folder);
    hr = GetFactory(L"Windows.Foundation.Uri", &IID_IUriRuntimeClassFactory, (void **)&Factory);
    if (FAILED(hr))
        return hr;
    String = CreateHString(Text);
    hr = IUriRuntimeClassFactory_CreateUri(Factory, String, &Uri);
    ok(hr == S_OK, "%s: CreateUri returned %#lx\n", What, hr);
    WindowsDeleteString(String);
    IUriRuntimeClassFactory_Release(Factory);
    if (FAILED(hr))
        return hr;
    hr = IPackageManager_RegisterPackageAsync(Manager, Uri, NULL, Options, &Operation);
    IUriRuntimeClass_Release(Uri);
    ok(hr == S_OK && Operation, "%s: RegisterPackageAsync returned %#lx\n", What, hr);
    return Operation && SUCCEEDED(hr) ? FinishDeployment(Operation, What, Detail) : hr;
}

static HRESULT
RemoveLoose(
    _In_ IPackageManager *Manager,
    _In_ const WCHAR *FullName,
    _In_ const char *What,
    _Out_ HRESULT *Detail)
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation = NULL;
    HSTRING Name = CreateHString(FullName);
    HRESULT hr;

    *Detail = E_UNEXPECTED;
    hr = IPackageManager_RemovePackageAsync(Manager, Name, &Operation);
    WindowsDeleteString(Name);
    ok(hr == S_OK && Operation, "%s: RemovePackageAsync returned %#lx\n", What, hr);
    return Operation && SUCCEEDED(hr) ? FinishDeployment(Operation, What, Detail) : hr;
}

static void
CheckLoosePackage(
    _In_ IPackage *Package,
    _In_ const WCHAR *FullName,
    _In_ UINT16 Major,
    _In_ const WCHAR *Folder,
    _In_ const WCHAR *DisplayName)
{
    PackageSignatureKind Kind = PackageSignatureKind_System;
    ProcessorArchitecture Architecture = ProcessorArchitecture_Unknown;
    IStorageFolder *Location = NULL;
    PackageVersion Version = { 9, 9, 9, 9 };
    IPackageStatus *Status = NULL;
    IStorageItem *Item = NULL;
    IPackageId *Id = NULL;
    IPackage2 *Package2 = NULL;
    IPackage3 *Package3 = NULL;
    IPackage4 *Package4 = NULL;
    WCHAR Path[MAX_PATH];
    boolean Value;
    HSTRING Text;
    HRESULT hr;

    CheckClassName(Package, L"Windows.ApplicationModel.Package");
    hr = IPackage_get_Id(Package, &Id);
    ok(hr == S_OK && Id, "get_Id returned %#lx\n", hr);
    if (SUCCEEDED(hr) && Id)
    {
        Text = NULL;
        ok(IPackageId_get_Name(Id, &Text) == S_OK, "get_Name failed\n");
        ok_hstring(Text, LOOSE_NAME);
        Text = NULL;
        ok(IPackageId_get_Publisher(Id, &Text) == S_OK, "get_Publisher failed\n");
        ok_hstring(Text, LOOSE_PUBLISHER);
        Text = NULL;
        ok(IPackageId_get_PublisherId(Id, &Text) == S_OK, "get_PublisherId failed\n");
        ok_hstring(Text, L"3m4fkjhr2ab88");
        Text = NULL;
        ok(IPackageId_get_ResourceId(Id, &Text) == S_OK, "get_ResourceId failed\n");
        ok_hstring(Text, L"");
        Text = NULL;
        ok(IPackageId_get_FullName(Id, &Text) == S_OK, "get_FullName failed\n");
        ok_hstring(Text, FullName);
        Text = NULL;
        ok(IPackageId_get_FamilyName(Id, &Text) == S_OK, "get_FamilyName failed\n");
        ok_hstring(Text, LOOSE_FAMILY);
        ok(IPackageId_get_Version(Id, &Version) == S_OK, "get_Version failed\n");
        ok(Version.Major == Major && !Version.Minor && !Version.Build && !Version.Revision, "version %u.%u.%u.%u\n",
           Version.Major, Version.Minor, Version.Build, Version.Revision);
        ok(IPackageId_get_Architecture(Id, &Architecture) == S_OK, "get_Architecture failed\n");
        ok(Architecture == ProcessorArchitecture_Neutral, "architecture %d\n", Architecture);
        IPackageId_Release(Id);
    }

    hr = IPackage_get_InstalledLocation(Package, &Location);
    ok(hr == S_OK && Location, "get_InstalledLocation returned %#lx\n", hr);
    if (SUCCEEDED(hr) && Location)
    {
        hr = IStorageFolder_QueryInterface(Location, &IID_IStorageItem, (void **)&Item);
        ok(hr == S_OK, "IStorageItem query returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Folder);
            Text = NULL;
            ok(IStorageItem_get_Path(Item, &Text) == S_OK, "get_Path failed\n");
            ok_hstring(Text, Path);
            Text = NULL;
            ok(IStorageItem_get_Name(Item, &Text) == S_OK, "get_Name of the folder failed\n");
            ok_hstring(Text, Folder);
            IStorageItem_Release(Item);
        }
        IStorageFolder_Release(Location);
    }
    Value = TRUE;
    hr = IPackage_get_IsFramework(Package, &Value);
    ok(hr == S_OK && !Value, "IsFramework %d, hr %#lx\n", Value, hr);

    hr = IPackage_QueryInterface(Package, &IID_IPackage2, (void **)&Package2);
    ok(hr == S_OK, "IPackage2 query returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Text = NULL;
        ok(IPackage2_get_DisplayName(Package2, &Text) == S_OK, "get_DisplayName failed\n");
        ok_hstring(Text, DisplayName);
        Text = NULL;
        ok(IPackage2_get_PublisherDisplayName(Package2, &Text) == S_OK, "get_PublisherDisplayName failed\n");
        ok_hstring(Text, L"LiberNT");
        Value = FALSE;
        hr = IPackage2_get_IsDevelopmentMode(Package2, &Value);
        ok(hr == S_OK && Value, "IsDevelopmentMode %d, hr %#lx\n", Value, hr);
        Value = TRUE;
        hr = IPackage2_get_IsBundle(Package2, &Value);
        ok(hr == S_OK && !Value, "IsBundle %d, hr %#lx\n", Value, hr);
        Value = TRUE;
        hr = IPackage2_get_IsResourcePackage(Package2, &Value);
        ok(hr == S_OK && !Value, "IsResourcePackage %d, hr %#lx\n", Value, hr);
        IPackage2_Release(Package2);
    }
    hr = IPackage_QueryInterface(Package, &IID_IPackage3, (void **)&Package3);
    ok(hr == S_OK, "IPackage3 query returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IPackage3_get_Status(Package3, &Status);
        ok(hr == S_OK && Status, "get_Status returned %#lx\n", hr);
        if (SUCCEEDED(hr) && Status)
        {
            Value = FALSE;
            hr = IPackageStatus_VerifyIsOK(Status, &Value);
            ok(hr == S_OK && Value, "VerifyIsOK %d, hr %#lx\n", Value, hr);
            IPackageStatus_Release(Status);
        }
        IPackage3_Release(Package3);
    }
    hr = IPackage_QueryInterface(Package, &IID_IPackage4, (void **)&Package4);
    ok(hr == S_OK, "IPackage4 query returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IPackage4_get_SignatureKind(Package4, &Kind);
        ok(hr == S_OK && Kind == PackageSignatureKind_None, "SignatureKind %d, hr %#lx\n", Kind, hr);
        IPackage4_Release(Package4);
    }
}

/* Counts the test package in a list and checks it when it is there; other packages are left alone */
static UINT
CountLoose(
    _In_ IIterable_Package *Packages,
    _In_opt_ const WCHAR *FullName,
    _In_ UINT16 Major,
    _In_opt_ const WCHAR *Folder,
    _In_opt_ const WCHAR *DisplayName)
{
    IIterator_Package *Iterator = NULL;
    boolean HasCurrent = FALSE;
    IPackage *Package;
    IPackageId *Id;
    HSTRING Family;
    UINT Count = 0;
    HRESULT hr;

    hr = IIterable_Package_First(Packages, &Iterator);
    ok(hr == S_OK, "First returned %#lx\n", hr);
    if (FAILED(hr))
        return 0;
    for (IIterator_Package_get_HasCurrent(Iterator, &HasCurrent); HasCurrent;)
    {
        Package = NULL;
        hr = IIterator_Package_get_Current(Iterator, &Package);
        ok(hr == S_OK && Package, "get_Current returned %#lx\n", hr);
        if (FAILED(hr) || !Package)
            break;
        Family = NULL;
        if (SUCCEEDED(IPackage_get_Id(Package, &Id)))
        {
            IPackageId_get_FamilyName(Id, &Family);
            IPackageId_Release(Id);
        }
        if (!wcscmp(WindowsGetStringRawBuffer(Family, NULL), LOOSE_FAMILY))
        {
            Count++;
            if (FullName)
                CheckLoosePackage(Package, FullName, Major, Folder, DisplayName);
        }
        WindowsDeleteString(Family);
        IPackage_Release(Package);
        hr = IIterator_Package_MoveNext(Iterator, &HasCurrent);
        ok(hr == S_OK, "MoveNext returned %#lx\n", hr);
        if (FAILED(hr))
            break;
    }
    IIterator_Package_Release(Iterator);
    return Count;
}

#define CHECK_LIST(Call, Expected, Found) \
    do \
    { \
        Packages = NULL; \
        hr = Call; \
        ok(hr == (Expected), #Call " returned %#lx, expected %#lx\n", hr, (HRESULT)(Expected)); \
        if (SUCCEEDED(hr) && Packages) \
        { \
            Count = CountLoose(Packages, NULL, 0, NULL, NULL); \
            ok(Count == (Found), #Call " found %u, expected %u\n", Count, (UINT)(Found)); \
            IIterable_Package_Release(Packages); \
        } \
    } while (0)

static HSTRING
CurrentUserSid(VOID)
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    HANDLE Token;
    WCHAR *Text = NULL;
    HSTRING String = NULL;
    DWORD Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return NULL;
    if (GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size) &&
        ConvertSidToStringSidW(((TOKEN_USER *)Buffer)->User.Sid, &Text))
    {
        String = CreateHString(Text);
        LocalFree(Text);
    }
    CloseHandle(Token);
    return String;
}

static void
CheckFindCalls(
    _In_ IPackageManager *Manager,
    _In_ IPackageManager2 *Manager2,
    _In_opt_ const WCHAR *FullName,
    _In_ UINT16 Major,
    _In_opt_ const WCHAR *Folder,
    _In_opt_ const WCHAR *DisplayName)
{
    const HRESULT Admin = IsAdministrator() ? S_OK : E_ACCESSDENIED;
    const UINT Here = FullName ? 1 : 0;
    HSTRING Name = CreateHString(LOOSE_NAME), Publisher = CreateHString(LOOSE_PUBLISHER);
    HSTRING Family = CreateHString(LOOSE_FAMILY), Full = CreateHString(FullName ? FullName : LOOSE_V1);
    HSTRING OtherPublisher = CreateHString(L"CN=LiberNT Other"), Sid = CurrentUserSid();
    HSTRING OtherSid = CreateHString(L"S-1-5-21-1-2-3-1000");
    IIterable_Package *Packages;
    IPackage *Package;
    UINT Count;
    HRESULT hr;

    CHECK_LIST(IPackageManager_FindPackages(Manager, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, NULL, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, Sid, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, OtherSid, &Packages), Admin, 0);
    CHECK_LIST(IPackageManager_FindPackagesByNamePublisher(Manager, Name, Publisher, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager_FindPackagesByNamePublisher(Manager, Name, OtherPublisher, &Packages), Admin, 0);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityIdNamePublisher(Manager, NULL, Name, Publisher, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityIdNamePublisher(Manager, NULL, Name, OtherPublisher, &Packages), S_OK, 0);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityIdNamePublisher(Manager, OtherSid, Name, Publisher, &Packages), Admin, 0);
    CHECK_LIST(IPackageManager_FindPackagesByPackageFamilyName(Manager, Family, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityIdPackageFamilyName(Manager, Sid, Family, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager_FindPackagesByUserSecurityIdPackageFamilyName(Manager, OtherSid, Family, &Packages), Admin, 0);
    CHECK_LIST(IPackageManager2_FindPackagesWithPackageTypes(Manager2, PackageTypes_Main, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager2_FindPackagesWithPackageTypes(Manager2, PackageTypes_Framework, &Packages), Admin, 0);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdWithPackageTypes(Manager2, NULL, PackageTypes_Main, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdWithPackageTypes(Manager2, NULL, PackageTypes_None, &Packages), S_OK, 0);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdWithPackageTypes(Manager2, NULL, PackageTypes_Resource, &Packages), S_OK, 0);
    CHECK_LIST(IPackageManager2_FindPackagesByNamePublisherWithPackageTypes(Manager2, Name, Publisher, PackageTypes_Main, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdNamePublisherWithPackageTypes(Manager2, NULL, Name, Publisher, PackageTypes_Main, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager2_FindPackagesByPackageFamilyNameWithPackageTypes(Manager2, Family, PackageTypes_Main, &Packages), Admin, Here);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdPackageFamilyNameWithPackageTypes(Manager2, NULL, Family, PackageTypes_Main, &Packages), S_OK, Here);
    CHECK_LIST(IPackageManager2_FindPackagesByUserSecurityIdPackageFamilyNameWithPackageTypes(Manager2, NULL, Family, PackageTypes_Framework, &Packages), S_OK, 0);

    Packages = NULL;
    hr = IPackageManager_FindPackagesByUserSecurityIdPackageFamilyName(Manager, NULL, Family, &Packages);
    if (SUCCEEDED(hr) && Packages)
    {
        CountLoose(Packages, FullName, Major, Folder, DisplayName);
        IIterable_Package_Release(Packages);
    }

    Package = (IPackage *)0xdeadbeef;
    hr = IPackageManager_FindPackageByPackageFullName(Manager, Full, &Package);
    ok(hr == Admin, "FindPackageByPackageFullName returned %#lx\n", hr);
    if (SUCCEEDED(hr))
        ok((Package != NULL) == Here, "FindPackageByPackageFullName found %p\n", Package);
    if (SUCCEEDED(hr) && Package)
        IPackage_Release(Package);
    Package = (IPackage *)0xdeadbeef;
    hr = IPackageManager_FindPackageByUserSecurityIdPackageFullName(Manager, NULL, Full, &Package);
    ok(hr == S_OK, "FindPackageByUserSecurityIdPackageFullName returned %#lx\n", hr);
    if (SUCCEEDED(hr))
        ok((Package != NULL) == Here, "FindPackageByUserSecurityIdPackageFullName found %p\n", Package);
    if (SUCCEEDED(hr) && Package)
    {
        if (FullName)
            CheckLoosePackage(Package, FullName, Major, Folder, DisplayName);
        IPackage_Release(Package);
    }

    WindowsDeleteString(OtherSid);
    WindowsDeleteString(Sid);
    WindowsDeleteString(OtherPublisher);
    WindowsDeleteString(Full);
    WindowsDeleteString(Family);
    WindowsDeleteString(Publisher);
    WindowsDeleteString(Name);
}

static void
CheckKernelQueries(
    _In_ const char *Module,
    _In_opt_ const WCHAR *FullName,
    _In_opt_ const WCHAR *Folder)
{
    HMODULE Library = GetModuleHandleA(Module);
    PFN_FINDPACKAGES Find = (PFN_FINDPACKAGES)GetProcAddress(Library, "FindPackagesByPackageFamily");
    PFN_GETPACKAGES GetPackages = (PFN_GETPACKAGES)GetProcAddress(Library, "GetPackagesByPackageFamily");
    PFN_GETPATH GetPath = (PFN_GETPATH)GetProcAddress(Library, "GetPackagePathByFullName");
    const UINT32 FullLength = FullName ? (UINT32)wcslen(FullName) + 1 : 0;
    UINT32 Count, Length, Properties = 0xdeadbeef, PathLength;
    WCHAR Buffer[MAX_PATH], Path[MAX_PATH];
    PWSTR Names[4] = { NULL };
    LONG Error;

    ok(Find && GetPackages && GetPath, "%s lacks a package export\n", Module);
    if (!Find || !GetPackages || !GetPath)
        return;

    Count = Length = 0;
    Error = Find(LOOSE_FAMILY, PACKAGE_FILTER_HEAD, &Count, NULL, &Length, NULL, NULL);
    ok(Error == (FullName ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS), "%s: Find size query returned %ld\n", Module, Error);
    ok(Count == (FullName ? 1 : 0) && Length == FullLength, "%s: Find wants %u names, %u characters\n", Module, Count, Length);
    Count = Length = 0;
    Error = GetPackages(LOOSE_FAMILY, &Count, NULL, &Length, NULL);
    ok(Error == (FullName ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS), "%s: GetPackages size query returned %ld\n", Module, Error);
    ok(Count == (FullName ? 1 : 0) && Length == FullLength, "%s: GetPackages wants %u names, %u characters\n", Module, Count, Length);

    PathLength = 0;
    Error = GetPath(FullName ? FullName : LOOSE_V1, &PathLength, NULL);
    ok(Error == (FullName ? ERROR_INSUFFICIENT_BUFFER : ERROR_NOT_FOUND), "%s: GetPath size query returned %ld\n", Module, Error);
    if (!FullName)
    {
        ok(PathLength == 0, "%s: GetPath wants %u characters\n", Module, PathLength);
        return;
    }

    Count = ARRAYSIZE(Names);
    Length = ARRAYSIZE(Buffer);
    Error = Find(LOOSE_FAMILY, PACKAGE_FILTER_HEAD, &Count, Names, &Length, Buffer, &Properties);
    ok(Error == ERROR_SUCCESS && Count == 1 && Length == FullLength, "%s: Find returned %ld, %u names, %u characters\n",
       Module, Error, Count, Length);
    if (Error == ERROR_SUCCESS && Count == 1)
        ok(!wcscmp(Names[0], FullName), "%s: Find found %ls\n", Module, Names[0]);
    trace("%s: Find properties %#x\n", Module, Properties);

    Count = ARRAYSIZE(Names);
    Length = FullLength - 1;
    Error = GetPackages(LOOSE_FAMILY, &Count, Names, &Length, Buffer);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && Count == 1 && Length == FullLength,
       "%s: GetPackages with a short buffer returned %ld, %u names, %u characters\n", Module, Error, Count, Length);
    Count = ARRAYSIZE(Names);
    Length = ARRAYSIZE(Buffer);
    Names[0] = NULL;
    Error = GetPackages(LOOSE_FAMILY, &Count, Names, &Length, Buffer);
    ok(Error == ERROR_SUCCESS && Count == 1 && Length == FullLength, "%s: GetPackages returned %ld, %u names, %u characters\n",
       Module, Error, Count, Length);
    if (Error == ERROR_SUCCESS && Count == 1)
        ok(!wcscmp(Names[0], FullName), "%s: GetPackages found %ls\n", Module, Names[0]);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Folder);
    ok(PathLength == wcslen(Path) + 1, "%s: GetPath wants %u characters\n", Module, PathLength);
    PathLength--;
    Error = GetPath(FullName, &PathLength, Buffer);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && PathLength == wcslen(Path) + 1, "%s: GetPath with a short buffer returned %ld, %u\n",
       Module, Error, PathLength);
    PathLength = ARRAYSIZE(Buffer);
    Error = GetPath(FullName, &PathLength, Buffer);
    ok(Error == ERROR_SUCCESS && PathLength == wcslen(Path) + 1, "%s: GetPath returned %ld, %u\n", Module, Error, PathLength);
    if (Error == ERROR_SUCCESS)
        ok(!wcscmp(Buffer, Path), "%s: GetPath found %ls\n", Module, Buffer);
}

static BOOL
DataFolderExists(VOID)
{
    WCHAR Path[MAX_PATH];
    DWORD Attributes;

    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, Path)))
        return FALSE;
    wcscat(Path, L"\\Packages\\" LOOSE_FAMILY);
    Attributes = GetFileAttributesW(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

/* InstalledLocation has the real path of the folder, GetPackagePathByFullName the path it was registered with */
static void
CheckLooseStateNamed(
    _In_ IPackageManager *Manager,
    _In_ IPackageManager2 *Manager2,
    _In_opt_ const WCHAR *FullName,
    _In_ UINT16 Major,
    _In_opt_ const WCHAR *Folder,
    _In_opt_ const WCHAR *RegisteredFolder,
    _In_opt_ const WCHAR *DisplayName)
{
    CheckFindCalls(Manager, Manager2, FullName, Major, Folder, DisplayName);
    CheckKernelQueries("kernel32.dll", FullName, RegisteredFolder);
    CheckKernelQueries("kernelbase.dll", FullName, RegisteredFolder);
    ok(DataFolderExists() == (FullName != NULL), "The data folder %s\n", FullName ? "is missing" : "is still there");
}

static void
CheckLooseState(
    _In_ IPackageManager *Manager,
    _In_ IPackageManager2 *Manager2,
    _In_opt_ const WCHAR *FullName,
    _In_ UINT16 Major,
    _In_opt_ const WCHAR *Folder,
    _In_opt_ const WCHAR *DisplayName)
{
    CheckLooseStateNamed(Manager, Manager2, FullName, Major, Folder, Folder, DisplayName);
}

static LONG
SetDeveloperMode(
    _In_ DWORD Value,
    _Out_ DWORD *OldValue)
{
    DWORD Size = sizeof(*OldValue);
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, UNLOCK_KEY, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                            NULL, &Key, NULL);
    if (Error)
        return Error;
    if (RegQueryValueExW(Key, UNLOCK_VALUE, NULL, NULL, (BYTE *)OldValue, &Size))
        *OldValue = ~0u;
    if (Value == ~0u)
        Error = RegDeleteValueW(Key, UNLOCK_VALUE);
    else
        Error = RegSetValueExW(Key, UNLOCK_VALUE, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
    RegCloseKey(Key);
    return Error;
}

#define CHECK_DEPLOYMENT(Call, Expected, ExpectedDetail) \
    do \
    { \
        Detail = E_UNEXPECTED; \
        hr = Call; \
        ok(hr == (Expected), #Call " failed with %#lx, expected %#lx\n", hr, (HRESULT)(Expected)); \
        ok(Detail == (ExpectedDetail), #Call " has the detail %#lx, expected %#lx\n", Detail, (HRESULT)(ExpectedDetail)); \
    } while (0)

#define REGISTER(Folder, What) RegisterLoose(Manager, Folder, DeploymentOptions_DevelopmentMode, What, &Detail)
#define REMOVE(FullName, What) RemoveLoose(Manager, FullName, What, &Detail)
#define WIN32_HR(Error) HRESULT_FROM_WIN32(Error)
#define XML_INPUT_END ((HRESULT)0xC00CEE01)
#define XML_END_TAG ((HRESULT)0xC00CEE3B)
#define XML_PATTERN ((HRESULT)0xC00CE169)
#define XML_MISSING_ATTRIBUTE ((HRESULT)0xC00CE020)
#define XML_UNEXPECTED_ELEMENT ((HRESULT)0xC00CE014)
#define XML_DUPLICATE ((HRESULT)0xC00CE1A1)

static BOOL
MakeLooseRoot(VOID)
{
    WCHAR Base[MAX_PATH];
    UINT Index;

    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, Base)))
        return FALSE;
    swprintf(LooseRoot, ARRAYSIZE(LooseRoot), L"%ls\\libernt-loose-%lu", Base, GetCurrentProcessId());
    ok(CreateDirectoryW(LooseRoot, NULL), "Creating %ls failed, error %lu\n", LooseRoot, GetLastError());
    for (Index = 0; Index < ARRAYSIZE(LooseManifests); Index++)
        MakeLooseFolder(&LooseManifests[Index]);
    return TRUE;
}

static void
RemoveLooseRoot(VOID)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(LooseManifests); Index++)
        RemoveLooseFolder(LooseManifests[Index].Folder);
    RemoveDirectoryW(LooseRoot);
}

static void
TestLoosePackages(
    _In_ IInspectable *Instance,
    _In_ BOOL StandardUser)
{
    static const LOOSE_MANIFEST Changed = { L"a", L"1.0.0.0", L"Changed" };
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *Operation;
    IPackageManager2 *Manager2 = NULL;
    IPackageManager *Manager = NULL;
    WCHAR Path[MAX_PATH];
    HRESULT hr, Detail;
    DWORD Ignored;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    IInspectable_QueryInterface(Instance, &IID_IPackageManager2, (void **)&Manager2);
    if (!Manager || !Manager2 || !MakeLooseRoot())
        goto Done;

    if (!StandardUser)
    {
        SetDeveloperMode(0, &Ignored);
        CHECK_DEPLOYMENT(REGISTER(L"a", "developer mode off"), WIN32_HR(ERROR_INSTALL_POLICY_FAILURE),
                         WIN32_HR(ERROR_INSTALL_POLICY_FAILURE));
        SetDeveloperMode(1, &Ignored);
    }

    Operation = (void *)0xdeadbeef;
    hr = IPackageManager_RegisterPackageAsync(Manager, NULL, NULL, DeploymentOptions_DevelopmentMode, &Operation);
    ok(hr == E_INVALIDARG, "RegisterPackageAsync without a URI returned %#lx\n", hr);
    ok(Operation == (void *)0xdeadbeef, "RegisterPackageAsync without a URI set the operation to %p\n", Operation);
    CHECK_DEPLOYMENT(REGISTER(L"none", "no manifest file"), WIN32_HR(ERROR_INSTALL_OPEN_PACKAGE_FAILED),
                     WIN32_HR(ERROR_PATH_NOT_FOUND));
    CHECK_DEPLOYMENT(REGISTER(L"cut", "cut manifest"), APPX_E_INVALID_MANIFEST, XML_INPUT_END);
    CHECK_DEPLOYMENT(REGISTER(L"tag", "wrong end tag"), APPX_E_INVALID_MANIFEST, XML_END_TAG);
    CHECK_DEPLOYMENT(REGISTER(L"short", "version 3.0"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"name", "bad name"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"publisher", "no publisher"), APPX_E_INVALID_MANIFEST, XML_MISSING_ATTRIBUTE);
    CHECK_DEPLOYMENT(REGISTER(L"element", "unknown element"), APPX_E_INVALID_MANIFEST, XML_UNEXPECTED_ELEMENT);
    CHECK_DEPLOYMENT(REGISTER(L"machine", "unknown architecture"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"outside", "program outside the package"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"library", "program that is not an .exe"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"badid", "bad application id"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"reserved", "application id with a reserved name"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"sameid", "application id used twice"), APPX_E_INVALID_MANIFEST, XML_DUPLICATE);
    CHECK_DEPLOYMENT(REGISTER(L"noprogram", "application without a program"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"noentry", "application without an entry point"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"distrust", "full trust without the capability"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"order", "versions out of order"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"oid", "publisher of an unsigned package"),
                     WIN32_HR(ERROR_SIGNED_PACKAGE_INVALID_PUBLISHER_NAMESPACE),
                     WIN32_HR(ERROR_SIGNED_PACKAGE_INVALID_PUBLISHER_NAMESPACE));
    CHECK_DEPLOYMENT(REGISTER(L"needs", "missing dependency"), WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED),
                     WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED));
    CHECK_DEPLOYMENT(REGISTER(L"future", "newer system needed"), WIN32_HR(ERROR_INSTALL_PREREQUISITE_FAILED),
                     WIN32_HR(ERROR_INSTALL_PREREQUISITE_FAILED));
    CHECK_DEPLOYMENT(RegisterLoose(Manager, L"a", DeploymentOptions_None, "no options", &Detail),
                     WIN32_HR(ERROR_INSTALL_FAILED), E_INVALIDARG);
    CheckLooseState(Manager, Manager2, NULL, 0, NULL, NULL);
    CHECK_DEPLOYMENT(REGISTER(L"framework", "framework with capabilities"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);

    CHECK_DEPLOYMENT(REGISTER(L"a", "first"), S_OK, S_OK);
    CheckLooseState(Manager, Manager2, LOOSE_V1, 1, L"a", L"First");
    CHECK_DEPLOYMENT(REGISTER(L"a", "again"), S_OK, S_OK);
    CheckLooseState(Manager, Manager2, LOOSE_V1, 1, L"a", L"First");
    CHECK_DEPLOYMENT(REGISTER(L"b", "other folder"), S_OK, S_OK);
    CheckLooseState(Manager, Manager2, LOOSE_V1, 1, L"a", L"First");
    MakeLooseFolder(&Changed);
    CHECK_DEPLOYMENT(REGISTER(L"a", "changed manifest"), WIN32_HR(ERROR_PACKAGE_ALREADY_EXISTS),
                     WIN32_HR(ERROR_PACKAGE_ALREADY_EXISTS));
    CheckLooseState(Manager, Manager2, LOOSE_V1, 1, L"a", L"First");
    CHECK_DEPLOYMENT(REGISTER(L"c", "higher version"), S_OK, S_OK);
    CheckLooseState(Manager, Manager2, LOOSE_V2, 2, L"c", L"Third");
    CHECK_DEPLOYMENT(REGISTER(L"a", "lower version"), WIN32_HR(ERROR_INSTALL_PACKAGE_DOWNGRADE),
                     WIN32_HR(ERROR_INSTALL_PACKAGE_DOWNGRADE));
    CheckLooseState(Manager, Manager2, LOOSE_V2, 2, L"c", L"Third");

    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the old version"), WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND),
                     WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND));
    CheckLooseState(Manager, Manager2, LOOSE_V2, 2, L"c", L"Third");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove"), S_OK, S_OK);
    CheckLooseState(Manager, Manager2, NULL, 0, NULL, NULL);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\c\\AppxManifest.xml", LooseRoot);
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "Removing the package deleted %ls\n", Path);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove again"), WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND),
                     WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND));
    CHECK_DEPLOYMENT(REMOVE(L"nonsense", "remove a malformed name"), WIN32_HR(ERROR_REMOVE_FAILED), E_INVALIDARG);

    CHECK_DEPLOYMENT(REGISTER(L"B", "folder in another case"), S_OK, S_OK);
    CheckLooseStateNamed(Manager, Manager2, LOOSE_V1, 1, L"b", L"B", L"Second");
    CHECK_DEPLOYMENT(REGISTER(L"b", "same folder in its own case"), S_OK, S_OK);
    CheckLooseStateNamed(Manager, Manager2, LOOSE_V1, 1, L"b", L"B", L"Second");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the folder in another case"), S_OK, S_OK);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\longfoldername", LooseRoot);
    ok(GetShortPathNameW(Path, Path, ARRAYSIZE(Path)) != 0, "GetShortPathNameW failed, error %lu\n", GetLastError());
    trace("Registering %ls\n", Path);
    CHECK_DEPLOYMENT(REGISTER(wcsrchr(Path, L'\\') + 1, "short folder name"), S_OK, S_OK);
    CheckLooseStateNamed(Manager, Manager2, LOOSE_V1, 1, L"longfoldername", wcsrchr(Path, L'\\') + 1, L"Long");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the short folder name"), S_OK, S_OK);

    wcscpy(Path, LooseRoot);
    ok(GetShortPathNameW(Path, LooseRoot, ARRAYSIZE(LooseRoot)) != 0, "GetShortPathNameW failed, error %lu\n", GetLastError());
    trace("Registering below %ls\n", LooseRoot);
    CHECK_DEPLOYMENT(REGISTER(L"B", "short parent folder name"), S_OK, S_OK);
    CheckKernelQueries("kernel32.dll", LOOSE_V1, L"B");
    CheckKernelQueries("kernelbase.dll", LOOSE_V1, L"B");
    wcscpy(LooseRoot, Path);
    CheckFindCalls(Manager, Manager2, LOOSE_V1, 1, L"b", L"Second");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove below the short parent folder name"), S_OK, S_OK);
    RemoveLooseRoot();

Done:
    if (Manager2)
        IPackageManager2_Release(Manager2);
    if (Manager)
        IPackageManager_Release(Manager);
}

#define OTHER_ACCOUNT L"LntLooseTest"
#define OTHER_PASSWORD L"Loose-Pack4ge!"

/* Runs as another account while the first one has version 1 registered from the folder a */
static void
TestOtherAccount(
    _In_ IInspectable *Instance,
    _In_ const char *Root,
    _In_ const char *OwnerSid)
{
    PFN_GETPATH GetPath = (PFN_GETPATH)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetPackagePathByFullName");
    PFN_GETPACKAGES GetPackages = (PFN_GETPACKAGES)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                                  "GetPackagesByPackageFamily");
    IIterable_Package *Packages;
    IPackageManager *Manager = NULL;
    UINT32 Count, Length;
    char LogPath[MAX_PATH];
    WCHAR Sid[128];
    HSTRING Owner;
    HRESULT hr, Detail;
    LONG Error;

    snprintf(LogPath, sizeof(LogPath), "%s\\other.txt", Root);
    ok(freopen(LogPath, "w", stdout) != NULL, "Redirecting the output to %s failed\n", LogPath);
    MultiByteToWideChar(CP_ACP, 0, Root, -1, LooseRoot, ARRAYSIZE(LooseRoot));
    MultiByteToWideChar(CP_ACP, 0, OwnerSid, -1, Sid, ARRAYSIZE(Sid));
    Owner = CreateHString(Sid);
    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (Manager)
    {
        CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, NULL, &Packages), S_OK, 0);
        CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, Owner, &Packages), E_ACCESSDENIED, 0);
        hr = REGISTER(L"b", "same version of another account");
        ok(FAILED(hr), "same version of another account: %#lx\n", hr);
        ok(Detail == WIN32_HR(ERROR_PACKAGE_ALREADY_EXISTS), "same version of another account: detail %#lx\n", Detail);
        hr = REGISTER(L"c", "higher version of another account");
        ok(FAILED(hr), "higher version of another account: %#lx\n", hr);
        ok(Detail == WIN32_HR(ERROR_PACKAGE_ALREADY_EXISTS), "higher version of another account: detail %#lx\n", Detail);
        hr = REMOVE(LOOSE_V1, "remove the package of another account");
        ok(FAILED(hr), "remove the package of another account: %#lx\n", hr);
        ok(Detail == WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND), "remove the package of another account: detail %#lx\n", Detail);
        CHECK_LIST(IPackageManager_FindPackagesByUserSecurityId(Manager, NULL, &Packages), S_OK, 0);
        IPackageManager_Release(Manager);
    }
    Count = Length = 0;
    Error = GetPackages ? GetPackages(LOOSE_FAMILY, &Count, NULL, &Length, NULL) : -1;
    ok(Error == ERROR_SUCCESS && !Count && !Length, "GetPackages returned %ld, %u names\n", Error, Count);
    Length = 0;
    Error = GetPath ? GetPath(LOOSE_V1, &Length, NULL) : -1;
    ok(Error == ERROR_NOT_FOUND && !Length, "GetPath returned %ld, %u characters\n", Error, Length);
    WindowsDeleteString(Owner);
}

static void
TestTwoAccounts(
    _In_ IInspectable *Instance)
{
    USER_INFO_1 User = { (WCHAR *)OTHER_ACCOUNT, (WCHAR *)OTHER_PASSWORD, 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL };
    WCHAR Path[MAX_PATH], CommandLine[3 * MAX_PATH], LogPath[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    IPackageManager *Manager = NULL;
    PROCESS_INFORMATION Process;
    HRESULT hr, Detail;
    char Line[1024];
    FILE *Log;
    HSTRING Sid;
    DWORD Error;
    BOOL Ret;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        return;
    Error = NetUserAdd(NULL, 1, (BYTE *)&User, NULL);
    ok(Error == NERR_Success, "NetUserAdd returned %lu\n", Error);
    CHECK_DEPLOYMENT(REGISTER(L"a", "first account"), S_OK, S_OK);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(LogPath, ARRAYSIZE(LogPath), L"%ls\\test.exe", LooseRoot);
    ok(CopyFileW(Path, LogPath, FALSE), "Copying the test failed, error %lu\n", GetLastError());
    Sid = CurrentUserSid();
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager other \"%ls\" %ls", LogPath, LooseRoot,
             WindowsGetStringRawBuffer(Sid, NULL));
    WindowsDeleteString(Sid);
    Ret = Error == NERR_Success &&
          CreateProcessWithLogonW(OTHER_ACCOUNT, L".", OTHER_PASSWORD, LOGON_WITH_PROFILE, NULL, CommandLine, 0, NULL,
                                  LooseRoot, &Startup, &Process);
    ok(Ret, "CreateProcessWithLogonW failed, error %lu\n", GetLastError());
    if (Ret)
    {
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    DeleteFileW(LogPath);
    swprintf(LogPath, ARRAYSIZE(LogPath), L"%ls\\other.txt", LooseRoot);
    Log = _wfopen(LogPath, L"r");
    ok(Log != NULL, "The other account left no output\n");
    if (Log)
    {
        while (fgets(Line, sizeof(Line), Log))
            printf("other account: %s", Line);
        fclose(Log);
    }
    DeleteFileW(LogPath);

    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "first account removes"), S_OK, S_OK);
    NetUserDel(NULL, OTHER_ACCOUNT);
    RemoveLooseRoot();
    IPackageManager_Release(Manager);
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
    BOOL StandardUser, OtherAccount;
    int Count;
    DWORD OldMode = ~0u, Ignored;
    char **Arguments;
    HRESULT hr;

    Count = winetest_get_mainargs(&Arguments);
    OtherAccount = Count > 4 && !strcmp(Arguments[2], "other");
    StandardUser = OtherAccount || (Count > 2 && !strcmp(Arguments[2], "user"));
    if (StandardUser)
        ok(!IsAdministrator(), "The child is still an administrator\n");

    if (!StandardUser)
        SetDeveloperMode(1, &OldMode);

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
    if (SUCCEEDED(hr) && Instance && OtherAccount)
    {
        TestOtherAccount(Instance, Arguments[3], Arguments[4]);
        IInspectable_Release(Instance);
    }
    else if (SUCCEEDED(hr) && Instance)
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
        TestLoosePackages(Instance, StandardUser);
        if (!StandardUser && IsAdministrator())
            TestTwoAccounts(Instance);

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
    if (!StandardUser)
        SetDeveloperMode(OldMode, &Ignored);
}
