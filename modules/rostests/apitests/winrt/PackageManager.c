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
#include <appxsvc_c.h>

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
        /* Windows 11 waits about 30 seconds before it terminates a program */
        ok(WaitForSingleObject(Handler->Event, 120000) == WAIT_OBJECT_0, "the deployment never completed\n");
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
#define ALIAS_OTHER L"LiberNT.LooseAliasTest"
#define ALIAS_OTHER_FAMILY ALIAS_OTHER L"_3m4fkjhr2ab88"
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

#define UAP3 L"xmlns:uap3=\"http://schemas.microsoft.com/appx/manifest/uap/windows10/3\""
#define OPENING(Extensions) \
    L"<Application Id=\"Opening\" Executable=\"opening.exe\" " FULL_TRUST L"><uap:VisualElements DisplayName=\"Opening\"" \
    L" Description=\"Loose\" BackgroundColor=\"transparent\" Square150x150Logo=\"logo.png\" Square44x44Logo=\"logo.png\"/>" \
    L"<Extensions>" Extensions L"</Extensions></Application>"
#define FILE_TYPES(Name, Types) \
    L"<uap3:Extension " UAP3 L" Category=\"windows.fileTypeAssociation\"><uap3:FileTypeAssociation Name=\"" Name L"\"" \
    L" Parameters=\"PackageManager opened &quot;%1&quot;\"><uap:SupportedFileTypes>" Types \
    L"</uap:SupportedFileTypes></uap3:FileTypeAssociation></uap3:Extension>"
#define FILE_TYPE(Type) L"<uap:FileType>" Type L"</uap:FileType>"
#define UAP5 L"xmlns:uap5=\"http://schemas.microsoft.com/appx/manifest/uap/windows10/5\""
#define ALIASES(Names) \
    L"<uap5:Extension " UAP5 L" Category=\"windows.appExecutionAlias\"><uap5:AppExecutionAlias>" Names \
    L"</uap5:AppExecutionAlias></uap5:Extension>"
#define ALIAS(Name) L"<uap5:ExecutionAlias Alias=\"" Name L"\"/>"
#define PROTOCOL(Name) \
    L"<uap3:Extension " UAP3 L" Category=\"windows.protocol\"><uap3:Protocol Name=\"" Name L"\"" \
    L" Parameters=\"PackageManager opened /url &quot;%1&quot;\"/></uap3:Extension>"

static const LOOSE_MANIFEST LooseManifests[] =
{
    { L"a", L"1.0.0.0", L"First" },
    { L"b", L"1.0.0.0", L"Second" },
    { L"longfoldername", L"1.0.0.0", L"Long" },
    { L"c", L"2.0.0.0", L"Third" },
    { L"cut", L"1.0.0.0", L"Cut", .Tail = "" },
    { L"tag", L"1.0.0.0", L"Tag", .Tail = "</Packages>" },
    { L"short", L"3.0", L"Short" },
    { L"resource", L"1.0.0.0", L"Resource", .Architecture = L"neutral\" ResourceId=\"x" },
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
    { L"opening", L"1.0.0.0", L"Opening",
      .Applications = OPENING(FILE_TYPES(L"loose", FILE_TYPE(L".lntloose1") FILE_TYPE(L".lntloose2"))
                              PROTOCOL(L"lnt-loose1") PROTOCOL(L"lnt-loose2")) },
    { L"opening2", L"2.0.0.0", L"Opening again",
      .Applications = OPENING(FILE_TYPES(L"loose", FILE_TYPE(L".lntloose1")) PROTOCOL(L"lnt-loose1")) },
    { L"alias", L"1.0.0.0", L"Aliases", .Applications = OPENING(ALIASES(ALIAS(L"lntalias1.exe") ALIAS(L"LntAlias 2.EXE"))) },
    { L"alias2", L"2.0.0.0", L"Fewer aliases", .Applications = OPENING(ALIASES(ALIAS(L"lntalias1.exe"))) },
    { L"aliasother", L"1.0.0.0", L"Other aliases", .Name = ALIAS_OTHER, .Applications = OPENING(ALIASES(ALIAS(L"lntalias1.exe"))) },
    { L"aliasupper", L"1.0.0.0", L"Upper case", .Applications = OPENING(ALIASES(ALIAS(L"lntalias&#xC9;.exe"))) },
    { L"aliaslower", L"2.0.0.0", L"Lower case", .Applications = OPENING(ALIASES(ALIAS(L"lntalias&#xE9;.exe"))) },
    { L"noalias", L"3.0.0.0", L"No alias" },
    { L"badalias", L"1.0.0.0", L"Bad alias", .Applications = OPENING(ALIASES(ALIAS(L"..\\lntalias1.exe"))) },
    { L"samealias", L"1.0.0.0", L"Same alias", .Applications = OPENING(ALIASES(ALIAS(L"lntalias1.exe") ALIAS(L"lntalias1.exe"))) },
    { L"systemtype", L"1.0.0.0", L"Reserved type", .Applications = OPENING(FILE_TYPES(L"loose", FILE_TYPE(L".exe"))) },
    { L"systemscheme", L"1.0.0.0", L"Reserved protocol", .Applications = OPENING(PROTOCOL(L"file")) },
    { L"badtype", L"1.0.0.0", L"Bad type", .Applications = OPENING(FILE_TYPES(L"loose", FILE_TYPE(L"lntloose1"))) },
    { L"notype", L"1.0.0.0", L"No type", .Applications = OPENING(FILE_TYPES(L"loose", L"")) },
    { L"sametype", L"1.0.0.0", L"Same type",
      .Applications = OPENING(FILE_TYPES(L"loose", FILE_TYPE(L".lntloose1")) FILE_TYPES(L"other", FILE_TYPE(L".lntloose1"))) },
    { L"badscheme", L"1.0.0.0", L"Bad protocol", .Applications = OPENING(PROTOCOL(L"Lnt")) },
    { L"linked", L"1.0.0.0", L"Linked", .Applications = APPLICATION(L"Linked", L"Executable=\"link\\outside.exe\" " FULL_TRUST) },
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
    char Manifest[8192];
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

/* Windows 11 reports a successful removal as registered too */
static void
CheckIsRegistered(
    _In_ IDeploymentResult *Result,
    _In_ const char *What,
    _In_ HRESULT Extended)
{
    IDeploymentResult2 *Result2 = NULL;
    IDeploymentResult *Same = NULL;
    boolean Registered = 0x55;
    HRESULT hr;

    hr = IDeploymentResult_QueryInterface(Result, &IID_IDeploymentResult2, (void **)&Result2);
    ok(hr == S_OK && Result2, "%s: IDeploymentResult2 query returned %#lx\n", What, hr);
    if (FAILED(hr) || !Result2)
        return;
    hr = IDeploymentResult2_get_IsRegistered(Result2, &Registered);
    ok(hr == S_OK, "%s: get_IsRegistered returned %#lx\n", What, hr);
    ok(Registered == SUCCEEDED(Extended), "%s: IsRegistered %d for %#lx\n", What, Registered, Extended);
    hr = IDeploymentResult2_QueryInterface(Result2, &IID_IDeploymentResult, (void **)&Same);
    ok(hr == S_OK && Same == Result, "%s: IDeploymentResult query returned %#lx, %p for %p\n", What, hr, Same, Result);
    if (Same)
        IDeploymentResult_Release(Same);
    IDeploymentResult2_Release(Result2);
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
        CheckIsRegistered(Result, What, Extended);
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
#define XML_INCOMPLETE ((HRESULT)0xC00CE011)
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
    CHECK_DEPLOYMENT(REGISTER(L"resource", "same family, another resource"), WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED),
                     WIN32_HR(ERROR_INSTALL_RESOLVE_DEPENDENCY_FAILED));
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

typedef LONG (WINAPI *PFN_CURRENT_TEXT)(UINT32 *, PWSTR);
typedef LONG (WINAPI *PFN_CURRENT_ID)(UINT32 *, BYTE *);
typedef LONG (WINAPI *PFN_CURRENT_INFO)(const UINT32, UINT32 *, BYTE *, UINT32 *);
typedef LONG (WINAPI *PFN_PROCESS_TEXT)(HANDLE, UINT32 *, PWSTR);

#define CHILD_RAN 0x100
#define CHILD_HAS_PACKAGE 0x1
#define GRANDCHILD_HAS_PACKAGE 0x2
#define CHILD_KEEPS_TREE 0x4
#define GRANDCHILD_FAILED 0x8
#define GRANDCHILD_KEEPS_TREE 0x10
#define THIRD_CHILD_HAS_PACKAGE 0x20

typedef enum
{
    OutsidePath,
    InsidePath,
    InsideShortPath,
    InsideNtPath,
    PathCount
} CHILD_PATH;

static DWORD
RunChild(
    _In_ const WCHAR *Program,
    _In_ const WCHAR *Next,
    _In_ DWORD NextPolicy,
    _In_ DWORD Policy)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    BYTE List[128];
    SIZE_T Size = sizeof(List);
    WCHAR CommandLine[3 * MAX_PATH];
    DWORD Code = 0;
    BOOL Ret;

    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager child \"%ls\" %lu", Program, Next, NextPolicy);
    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)List;
    Ret = InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size);
    if (Ret && Policy)
    {
        Ret = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY, &Policy,
                                        sizeof(Policy), NULL, NULL);
    }
    Ret = Ret && CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                &Startup.StartupInfo, &Process);
    if (!Ret)
        return GetLastError() | 0x80000000;
    if (WaitForSingleObject(Process.hProcess, 60000) != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

typedef struct
{
    USHORT Length;
    USHORT MaximumLength;
    const WCHAR *Buffer;
} COUNTED_TEXT;

typedef struct
{
    COUNTED_TEXT Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    ULONGLONG *Values;
} TOKEN_ATTRIBUTE;

typedef struct
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    TOKEN_ATTRIBUTE *Attributes;
} TOKEN_ATTRIBUTES;

static ULONGLONG
ReadNumberAttribute(
    _In_ const WCHAR *Name)
{
    LONG (WINAPI *Query)(HANDLE, COUNTED_TEXT *, ULONG, void *, ULONG, ULONG *) =
        (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySecurityAttributesToken");
    ULONGLONG Buffer[32], Value = 0;
    TOKEN_ATTRIBUTES *Answer = (TOKEN_ATTRIBUTES *)Buffer;
    COUNTED_TEXT Text = { wcslen(Name) * sizeof(WCHAR), wcslen(Name) * sizeof(WCHAR), Name };
    HANDLE Token;
    ULONG Size;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return 0;
    if (Query(Token, &Text, 1, Buffer, sizeof(Buffer), &Size) >= 0 && Answer->AttributeCount == 1 &&
        Answer->Attributes->ValueType == 2 && Answer->Attributes->ValueCount == 1)
    {
        Value = *Answer->Attributes->Values;
    }
    CloseHandle(Token);
    return Value;
}

static DECLSPEC_NORETURN void
ReportChild(
    _In_ const char *Next,
    _In_ DWORD Policy)
{
    PFN_CURRENT_TEXT FullName = (PFN_CURRENT_TEXT)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentPackageFullName");
    WCHAR Text[128], Program[MAX_PATH];
    UINT32 Length = ARRAYSIZE(Text);
    DWORD Code = CHILD_RAN;

    if (FullName && FullName(&Length, Text) == ERROR_SUCCESS)
        Code |= CHILD_HAS_PACKAGE;
    if (ReadNumberAttribute(L"WIN://PKG") & 0x20)
        Code |= CHILD_KEEPS_TREE;
    MultiByteToWideChar(CP_ACP, 0, Next, -1, Program, ARRAYSIZE(Program));
    if (*Program)
    {
        DWORD Found = RunChild(Program, Policy ? Program : L"", 0, Policy);

        if (!(Found & CHILD_RAN) || (Found & 0x80000000))
            Code |= GRANDCHILD_FAILED;
        if (Found & CHILD_HAS_PACKAGE)
            Code |= GRANDCHILD_HAS_PACKAGE;
        if (Found & CHILD_KEEPS_TREE)
            Code |= GRANDCHILD_KEEPS_TREE;
        if (Found & GRANDCHILD_HAS_PACKAGE)
            Code |= THIRD_CHILD_HAS_PACKAGE;
    }
    ExitProcess(Code);
}

static void
CheckText(
    _In_ HMODULE Module,
    _In_ const char *Name,
    _In_ const WCHAR *Expected)
{
    PFN_CURRENT_TEXT Function = (PFN_CURRENT_TEXT)GetProcAddress(Module, Name);
    const UINT32 Needed = wcslen(Expected) + 1;
    WCHAR Text[MAX_PATH];
    UINT32 Length = 0;
    LONG Error;

    ok(Function != NULL, "%s is not exported\n", Name);
    if (!Function)
        return;
    SetLastError(0x33333333);
    Error = Function(&Length, NULL);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && Length == Needed, "%s(0) returned %ld, %u characters\n", Name, Error, Length);
    wcscpy(Text, L"unchanged");
    Length = Needed - 1;
    Error = Function(&Length, Text);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && Length == Needed, "%s(short) returned %ld, %u characters\n", Name, Error, Length);
    /* Windows 11 leaves a part of the application id in a short buffer */
    if (strcmp(Name, "GetCurrentApplicationUserModelId"))
        ok(!wcscmp(Text, L"unchanged"), "%s wrote \"%ls\"\n", Name, Text);
    Length = ARRAYSIZE(Text);
    Error = Function(&Length, Text);
    ok(Error == ERROR_SUCCESS && Length == Needed, "%s returned %ld, %u characters\n", Name, Error, Length);
    if (Error == ERROR_SUCCESS)
        ok(!wcscmp(Text, Expected), "%s gave \"%ls\", expected \"%ls\"\n", Name, Text, Expected);
    ok(Function(&Length, NULL) == ERROR_INVALID_PARAMETER, "%s took a length without a buffer\n", Name);
    ok(GetLastError() == 0x33333333, "%s set the last error to %lu\n", Name, GetLastError());
}

static void
CheckPackageId(
    _In_ const PACKAGE_ID *Id)
{
    ok(Id->processorArchitecture == PROCESSOR_ARCHITECTURE_NEUTRAL, "architecture %u\n", Id->processorArchitecture);
    ok(Id->version.Version == 0x0001000000000000ULL, "version %#I64x\n", Id->version.Version);
    ok(!wcscmp(Id->name, LOOSE_NAME), "name \"%ls\"\n", Id->name);
    ok(!wcscmp(Id->publisher, LOOSE_PUBLISHER), "publisher \"%ls\"\n", Id->publisher);
    ok(!wcscmp(Id->publisherId, L"3m4fkjhr2ab88"), "publisher id \"%ls\"\n", Id->publisherId);
    ok(!Id->resourceId, "resource \"%ls\"\n", Id->resourceId);
}

static void
CheckIdentity(
    _In_ HMODULE Module,
    _In_ const WCHAR *ApplicationId,
    _In_ const WCHAR *Folder)
{
    const UINT32 IdTexts = (wcslen(LOOSE_NAME) + wcslen(LOOSE_PUBLISHER) + wcslen(L"3m4fkjhr2ab88") + 3) * sizeof(WCHAR);
    const UINT32 InfoTexts = IdTexts + (wcslen(Folder) + wcslen(LOOSE_V1) + wcslen(LOOSE_FAMILY) + 3) * sizeof(WCHAR);
    PFN_CURRENT_ID GetId = (PFN_CURRENT_ID)GetProcAddress(Module, "GetCurrentPackageId");
    PFN_CURRENT_INFO GetInfo = (PFN_CURRENT_INFO)GetProcAddress(Module, "GetCurrentPackageInfo");
    ULONGLONG Buffer[256];
    PACKAGE_INFO *Info = (PACKAGE_INFO *)Buffer;
    WCHAR Aumid[128];
    UINT32 Length, Count;
    LONG Error;

    swprintf(Aumid, ARRAYSIZE(Aumid), LOOSE_FAMILY L"!%ls", ApplicationId);
    CheckText(Module, "GetCurrentPackageFullName", LOOSE_V1);
    CheckText(Module, "GetCurrentPackageFamilyName", LOOSE_FAMILY);
    CheckText(Module, "GetCurrentPackagePath", Folder);
    CheckText(Module, "GetCurrentApplicationUserModelId", Aumid);

    Length = 0;
    Error = GetId(&Length, NULL);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && Length == sizeof(PACKAGE_ID) + IdTexts, "GetCurrentPackageId(0) returned %ld, %u bytes\n",
       Error, Length);
    Length = sizeof(Buffer);
    Error = GetId(&Length, (BYTE *)Buffer);
    ok(Error == ERROR_SUCCESS && Length == sizeof(PACKAGE_ID) + IdTexts, "GetCurrentPackageId returned %ld, %u bytes\n", Error, Length);
    if (Error == ERROR_SUCCESS)
        CheckPackageId((const PACKAGE_ID *)Buffer);

    Length = 0;
    Count = 9;
    Error = GetInfo(PACKAGE_FILTER_HEAD, &Length, NULL, &Count);
    ok(Error == ERROR_INSUFFICIENT_BUFFER && Length == sizeof(PACKAGE_INFO) + InfoTexts && Count == 1,
       "GetCurrentPackageInfo(0) returned %ld, %u bytes, %u packages\n", Error, Length, Count);
    Length = sizeof(Buffer);
    Error = GetInfo(PACKAGE_FILTER_HEAD, &Length, (BYTE *)Buffer, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "GetCurrentPackageInfo(no count) returned %ld\n", Error);
    Error = GetInfo(PACKAGE_FILTER_HEAD, &Length, (BYTE *)Buffer, &Count);
    ok(Error == ERROR_SUCCESS && Length == sizeof(PACKAGE_INFO) + InfoTexts, "GetCurrentPackageInfo returned %ld, %u bytes\n", Error, Length);
    if (Error == ERROR_SUCCESS)
    {
        ok(Info->flags == (PACKAGE_FILTER_HEAD | PACKAGE_PROPERTY_DEVELOPMENT_MODE), "flags %#x\n", Info->flags);
        ok(!wcscmp(Info->path, Folder), "path \"%ls\"\n", Info->path);
        ok(!wcscmp(Info->packageFullName, LOOSE_V1), "full name \"%ls\"\n", Info->packageFullName);
        ok(!wcscmp(Info->packageFamilyName, LOOSE_FAMILY), "family \"%ls\"\n", Info->packageFamilyName);
        CheckPackageId(&Info->packageId);
    }
    Length = 0;
    Count = 9;
    Error = GetInfo(PACKAGE_FILTER_DIRECT, &Length, NULL, &Count);
    ok(Error == ERROR_SUCCESS && !Length && !Count, "GetCurrentPackageInfo(direct) returned %ld, %u bytes, %u packages\n", Error, Length, Count);
}

static void
TestLaunched(
    _In_ char **Arguments)
{
    static const struct
    {
        CHILD_PATH Path;
        DWORD Policy;
        DWORD NextPolicy;
        DWORD Found;
        CHILD_PATH NextPath;
    } Children[] =
    {
        { InsidePath, 0, 0, CHILD_HAS_PACKAGE },
        { InsideShortPath, 0, 0, CHILD_HAS_PACKAGE },
        { InsideNtPath, 0, 0, CHILD_HAS_PACKAGE },
        { InsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_ENABLE_PROCESS_TREE, 0, CHILD_HAS_PACKAGE },
        { OutsidePath, 0, 0, 0 },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_ENABLE_PROCESS_TREE, 0, 0 },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE, 0,
          CHILD_HAS_PACKAGE | CHILD_KEEPS_TREE | GRANDCHILD_HAS_PACKAGE | GRANDCHILD_KEEPS_TREE },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE,
          PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_ENABLE_PROCESS_TREE, CHILD_HAS_PACKAGE | CHILD_KEEPS_TREE },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE,
          PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE,
          CHILD_HAS_PACKAGE | CHILD_KEEPS_TREE | GRANDCHILD_HAS_PACKAGE | GRANDCHILD_KEEPS_TREE | THIRD_CHILD_HAS_PACKAGE },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_DISABLE_PROCESS_TREE,
          PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_ENABLE_PROCESS_TREE,
          CHILD_HAS_PACKAGE | CHILD_KEEPS_TREE | GRANDCHILD_HAS_PACKAGE | THIRD_CHILD_HAS_PACKAGE, InsidePath },
        { OutsidePath, PROCESS_CREATION_DESKTOP_APP_BREAKAWAY_OVERRIDE, 0, CHILD_HAS_PACKAGE },
    };
    WCHAR Paths[PathCount][MAX_PATH];
    WCHAR Folder[MAX_PATH], Text[MAX_PATH], Root[MAX_PATH], Id[64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    char LogPath[MAX_PATH];
    HANDLE Event;
    DWORD Found;
    UINT Index;

    snprintf(LogPath, sizeof(LogPath), "%s\\launched.txt", Arguments[4]);
    ok(freopen(LogPath, "w", stdout) != NULL, "Redirecting the output to %s failed\n", LogPath);
    MultiByteToWideChar(CP_ACP, 0, Arguments[3], -1, Id, ARRAYSIZE(Id));
    MultiByteToWideChar(CP_ACP, 0, Arguments[4], -1, Text, ARRAYSIZE(Text));
    MultiByteToWideChar(CP_ACP, 0, Arguments[5], -1, Paths[OutsidePath], MAX_PATH);
    swprintf(Folder, ARRAYSIZE(Folder), L"%ls\\launch", Text);
    swprintf(Paths[InsidePath], MAX_PATH, L"%ls\\sub\\second.exe", Folder);
    ok(GetShortPathNameW(Paths[InsidePath], Paths[InsideShortPath], MAX_PATH) != 0, "GetShortPathName failed, error %lu\n",
       GetLastError());
    swprintf(Paths[InsideNtPath], MAX_PATH, L"\\\\?\\%ls", Paths[InsidePath]);

    CheckIdentity(GetModuleHandleW(L"kernel32.dll"), Id, Folder);
    CheckIdentity(GetModuleHandleW(L"kernelbase.dll"), Id, Folder);

    ok(ReadNumberAttribute(L"WIN://PKG") == 0x400000005ULL, "WIN://PKG is %#I64x\n", ReadNumberAttribute(L"WIN://PKG"));
    /* The low part differs from one launch to another on Windows 11 */
    ok(ReadNumberAttribute(L"WIN://PKGHOSTID") >> 32 == 0x10000000, "WIN://PKGHOSTID is %#I64x\n",
       ReadNumberAttribute(L"WIN://PKGHOSTID"));

    GetCurrentDirectoryW(ARRAYSIZE(Text), Text);
    MultiByteToWideChar(CP_ACP, 0, Arguments[4], -1, Root, ARRAYSIZE(Root));
    ok(!_wcsicmp(Text, Root), "The current directory is %ls\n", Text);
    GetStartupInfoW(&Startup);
    ok(Startup.dwFlags == STARTF_USESHOWWINDOW && Startup.wShowWindow == SW_SHOW, "startup flags %#lx, show %u\n",
       Startup.dwFlags, Startup.wShowWindow);

    for (Index = 0; Index < ARRAYSIZE(Children); Index++)
    {
        Found = RunChild(Paths[Children[Index].Path], Paths[Children[Index].NextPath], Children[Index].NextPolicy, Children[Index].Policy);
        ok(Found == (CHILD_RAN | Children[Index].Found), "Child %u returned %#lx, expected %#lx\n", Index, Found,
           CHILD_RAN | Children[Index].Found);
    }
    printf("The launched program ran to its end\n");
    fflush(stdout);

    Event = OpenEventA(SYNCHRONIZE, FALSE, Arguments[6]);
    ok(Event != NULL, "OpenEvent failed, error %lu\n", GetLastError());
    if (Event)
    {
        ok(WaitForSingleObject(Event, 60000) == WAIT_OBJECT_0, "Nobody ended the program\n");
        CloseHandle(Event);
    }
}

static DWORD
CountPrivileges(
    _In_opt_ HANDLE Token)
{
    BYTE Buffer[1024];
    HANDLE Opened = NULL;
    DWORD Size, Count = ~0u;

    if (!Token && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Opened))
        Token = Opened;
    if (GetTokenInformation(Token, TokenPrivileges, Buffer, sizeof(Buffer), &Size))
        Count = ((TOKEN_PRIVILEGES *)Buffer)->PrivilegeCount;
    ok(Count != ~0u, "The privileges cannot be read, error %lu\n", GetLastError());
    if (Opened)
        CloseHandle(Opened);
    return Count;
}

static void
CheckProcessText(
    _In_ HANDLE Process,
    _In_ const char *Name,
    _In_ const WCHAR *Expected)
{
    PFN_PROCESS_TEXT Function = (PFN_PROCESS_TEXT)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), Name);
    WCHAR Text[128] = L"";
    UINT32 Length = ARRAYSIZE(Text);
    LONG Error = Function ? Function(Process, &Length, Text) : -1;

    ok(Error == ERROR_SUCCESS && !wcscmp(Text, Expected), "%s returned %ld, \"%ls\"\n", Name, Error, Text);
}

static void
LaunchApplication(
    _In_ IApplicationActivationManager *Activation,
    _In_ const WCHAR *ApplicationId,
    _In_ const WCHAR *Outside)
{
    WCHAR Aumid[128], Arguments[3 * MAX_PATH], EventName[64], LogPath[MAX_PATH];
    BOOL Finished = FALSE;
    HANDLE Event, Process, Token;
    DWORD ProcessId = 0;
    char Line[1024];
    FILE *Log;
    HRESULT hr;

    swprintf(EventName, ARRAYSIZE(EventName), L"libernt-launch-%lu", GetCurrentProcessId());
    Event = CreateEventW(NULL, TRUE, FALSE, EventName);
    ok(Event != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    swprintf(Aumid, ARRAYSIZE(Aumid), LOOSE_FAMILY L"!%ls", ApplicationId);
    swprintf(Arguments, ARRAYSIZE(Arguments), L"PackageManager launched %ls \"%ls\" \"%ls\" %ls", ApplicationId, LooseRoot, Outside,
             EventName);
    hr = IApplicationActivationManager_ActivateApplication(Activation, Aumid, Arguments, AO_NOERRORUI, &ProcessId);
    ok(hr == S_OK && ProcessId, "Activating %ls returned %#lx, process %lu\n", Aumid, hr, ProcessId);
    Process = SUCCEEDED(hr) ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, ProcessId) : NULL;
    if (SUCCEEDED(hr))
        ok(Process != NULL, "OpenProcess failed, error %lu\n", GetLastError());
    if (Process)
    {
        CheckProcessText(Process, "GetPackageFullName", LOOSE_V1);
        CheckProcessText(Process, "GetPackageFamilyName", LOOSE_FAMILY);
        CheckProcessText(Process, "GetApplicationUserModelId", Aumid);
        ok(OpenProcessToken(Process, TOKEN_QUERY, &Token), "OpenProcessToken failed, error %lu\n", GetLastError());
        ok(CountPrivileges(Token) == CountPrivileges(NULL), "The program has %lu privileges, expected %lu\n", CountPrivileges(Token),
           CountPrivileges(NULL));
        CloseHandle(Token);
    }
    SetEvent(Event);
    if (Process)
    {
        ok(WaitForSingleObject(Process, 120000) == WAIT_OBJECT_0, "%ls did not end\n", Aumid);
        CloseHandle(Process);
    }
    CloseHandle(Event);
    if (FAILED(hr))
        return;

    swprintf(LogPath, ARRAYSIZE(LogPath), L"%ls\\launched.txt", LooseRoot);
    Log = _wfopen(LogPath, L"r");
    ok(Log != NULL, "%ls left no output\n", Aumid);
    if (Log)
    {
        while (fgets(Line, sizeof(Line), Log))
        {
            Finished |= strstr(Line, "ran to its end") != NULL;
            ok(!strstr(Line, "Test failed"), "%ls: %s", ApplicationId, Line);
        }
        fclose(Log);
        ok(Finished, "%ls stopped before its end\n", Aumid);
    }
    DeleteFileW(LogPath);
}

/* The field is at the same place in 32-bit and 64-bit programs */
static void
MakeWindowsProgram(
    _In_ const WCHAR *Path)
{
    const WORD Subsystem = IMAGE_SUBSYSTEM_WINDOWS_GUI;
    IMAGE_DOS_HEADER Dos;
    DWORD Size;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Ret = ReadFile(File, &Dos, sizeof(Dos), &Size, NULL) && Size == sizeof(Dos) &&
          SetFilePointer(File, Dos.e_lfanew + FIELD_OFFSET(IMAGE_NT_HEADERS, OptionalHeader.Subsystem), NULL, FILE_BEGIN) !=
              INVALID_SET_FILE_POINTER &&
          WriteFile(File, &Subsystem, sizeof(Subsystem), &Size, NULL);
    ok(Ret, "Changing %ls failed, error %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static HANDLE
StartWaiting(
    _In_ IApplicationActivationManager *Activation,
    _In_ const WCHAR *Aumid)
{
    WCHAR EventName[64], Arguments[128];
    DWORD ProcessId = 0;
    HANDLE Event, Process;
    HRESULT hr;

    swprintf(EventName, ARRAYSIZE(EventName), L"libernt-waiting-%lu", GetCurrentProcessId());
    Event = CreateEventW(NULL, TRUE, FALSE, EventName);
    swprintf(Arguments, ARRAYSIZE(Arguments), L"PackageManager waiting %ls", EventName);
    hr = IApplicationActivationManager_ActivateApplication(Activation, Aumid, Arguments, AO_NOERRORUI, &ProcessId);
    ok(hr == S_OK, "Activating the program that waits returned %#lx\n", hr);
    Process = SUCCEEDED(hr) ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, ProcessId) : NULL;
    ok(Process != NULL, "OpenProcess failed, error %lu\n", GetLastError());
    if (Process)
        ok(WaitForSingleObject(Event, 30000) == WAIT_OBJECT_0, "The program did not start\n");
    CloseHandle(Event);
    return Process;
}

static void
CheckEnded(
    _In_opt_ HANDLE Process,
    _In_ DWORD Expected,
    _In_ const char *What)
{
    DWORD Code = 0;

    if (!Process)
        return;
    ok(WaitForSingleObject(Process, 0) == WAIT_OBJECT_0, "%s: the program still runs\n", What);
    GetExitCodeProcess(Process, &Code);
    ok(Code == Expected, "%s: the program ended with %#lx, expected %#lx\n", What, Code, Expected);
    CloseHandle(Process);
}

static void
TestRunning(
    _In_ IApplicationActivationManager *Activation,
    _In_ IPackageManager *Manager)
{
    /* The console window of an elevated program cannot be closed */
    const DWORD Closed = IsAdministrator() ? 1 : 0xC000013A;
    WCHAR Path[MAX_PATH];
    HRESULT hr, Detail;
    HANDLE Process;

    CHECK_DEPLOYMENT(REGISTER(L"launch", "package to change while it runs"), S_OK, S_OK);
    Process = StartWaiting(Activation, LOOSE_FAMILY L"!App");
    CHECK_DEPLOYMENT(REGISTER(L"launch", "again while it runs"), WIN32_HR(ERROR_PACKAGES_IN_USE), WIN32_HR(ERROR_PACKAGES_IN_USE));
    CHECK_DEPLOYMENT(REGISTER(L"c", "higher version while it runs"), WIN32_HR(ERROR_PACKAGES_IN_USE), WIN32_HR(ERROR_PACKAGES_IN_USE));
    ok(!Process || WaitForSingleObject(Process, 0) == WAIT_TIMEOUT, "The refused update ended the program\n");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove while it runs"), S_OK, S_OK);
    CheckEnded(Process, Closed, "removal");

    CHECK_DEPLOYMENT(REGISTER(L"launch", "package to close"), S_OK, S_OK);
    Process = StartWaiting(Activation, LOOSE_FAMILY L"!App");
    CHECK_DEPLOYMENT(RegisterLoose(Manager, L"c", DeploymentOptions_DevelopmentMode | DeploymentOptions_ForceApplicationShutdown,
                                   "higher version that closes it", &Detail), S_OK, S_OK);
    CheckEnded(Process, Closed, "update");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove the higher version"), S_OK, S_OK);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\launch\\sub\\second.exe", LooseRoot);
    MakeWindowsProgram(Path);
    CHECK_DEPLOYMENT(REGISTER(L"launch", "package without a window"), S_OK, S_OK);
    Process = StartWaiting(Activation, LOOSE_FAMILY L"!Second.App");
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove while a program without a window runs"), S_OK, S_OK);
    CheckEnded(Process, 1, "removal without a window");
}

static void
TestLowCaller(VOID)
{
    TOKEN_MANDATORY_LABEL Label = { { NULL, SE_GROUP_INTEGRITY } };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 40];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Token = NULL, Low = NULL;
    DWORD Code = 0;
    BOOL Ret;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Token))
    {
        /* The restricted token that TestAsStandardUser makes belongs to the administrators */
        ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenProcessToken failed, error %lu\n", GetLastError());
        skip("The own token cannot be copied\n");
        return;
    }
    Ret = DuplicateTokenEx(Token, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Low) &&
          ConvertStringSidToSidW(L"S-1-16-4096", &Label.Label.Sid) &&
          SetTokenInformation(Low, TokenIntegrityLevel, &Label, sizeof(Label));
    ok(Ret, "Making a token of low integrity failed, error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager activate", Path);
    Ret = Ret && CreateProcessAsUserW(Low, NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessAsUserW failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(WaitForSingleObject(Process.hProcess, 60000) == WAIT_OBJECT_0, "The caller of low integrity did not end\n");
        GetExitCodeProcess(Process.hProcess, &Code);
        ok(Code == (DWORD)E_ACCESSDENIED, "Activating from low integrity returned %#lx\n", Code);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    LocalFree(Label.Label.Sid);
    CloseHandle(Low);
    CloseHandle(Token);
}

static void
TestLinked(
    _In_ IApplicationActivationManager *Activation,
    _In_ IPackageManager *Manager)
{
    WCHAR Command[3 * MAX_PATH], Link[MAX_PATH];
    HRESULT hr, Detail;
    DWORD ProcessId = 0;

    swprintf(Link, ARRAYSIZE(Link), L"%ls\\linked\\link", LooseRoot);
    swprintf(Command, ARRAYSIZE(Command), L"cmd.exe /c mklink /J \"%ls\" \"%ls\"", Link, LooseRoot);
    ok(!_wsystem(Command), "Making the junction failed\n");
    CHECK_DEPLOYMENT(REGISTER(L"linked", "package with a link"), S_OK, S_OK);
    hr = IApplicationActivationManager_ActivateApplication(Activation, LOOSE_FAMILY L"!Linked", L"PackageManager child \"\"",
                                                           AO_NOERRORUI, &ProcessId);
    ok(hr == E_INVALIDARG && !ProcessId, "Activating through a link returned %#lx, process %lu\n", hr, ProcessId);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the package with a link"), S_OK, S_OK);
    ok(RemoveDirectoryW(Link), "Removing the junction failed, error %lu\n", GetLastError());
}

static void
TestRestrictedCaller(
    _In_ IApplicationActivationManager *Activation)
{
    static const WCHAR *const Sids[] = { L"S-1-1-0", L"S-1-5-32-545", L"S-1-5-4", L"S-1-2-0", L"S-1-5-11" };
    SID_AND_ATTRIBUTES Restricting[ARRAYSIZE(Sids)] = { 0 };
    HANDLE Token = NULL, Restricted = NULL;
    DWORD ProcessId = 0;
    HRESULT hr;
    UINT Index;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Token))
    {
        ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenProcessToken failed, error %lu\n", GetLastError());
        skip("The own token cannot be copied\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Sids); Index++)
        ConvertStringSidToSidW(Sids[Index], &Restricting[Index].Sid);
    ok(CreateRestrictedToken(Token, 0, 0, NULL, 0, NULL, ARRAYSIZE(Sids), Restricting, &Restricted),
       "CreateRestrictedToken failed, error %lu\n", GetLastError());
    ok(ImpersonateLoggedOnUser(Restricted), "ImpersonateLoggedOnUser failed, error %lu\n", GetLastError());
    hr = IApplicationActivationManager_ActivateApplication(Activation, LOOSE_FAMILY L"!App", L"PackageManager child \"\"",
                                                           AO_NOERRORUI, &ProcessId);
    RevertToSelf();
    ok(hr == E_ACCESSDENIED && !ProcessId, "Activating from a restricted token returned %#lx\n", hr);
    for (Index = 0; Index < ARRAYSIZE(Sids); Index++)
        LocalFree(Restricting[Index].Sid);
    CloseHandle(Restricted);
    CloseHandle(Token);
}

static DECLSPEC_NORETURN void
ActivateOnly(VOID)
{
    IApplicationActivationManager *Activation;
    DWORD ProcessId;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_ApplicationActivationManager, NULL, CLSCTX_INPROC_SERVER, &IID_IApplicationActivationManager,
                          (void **)&Activation);
    /* Windows 11 already refuses here */
    if (FAILED(hr))
        ExitProcess(hr);
    hr = IApplicationActivationManager_ActivateApplication(Activation, LOOSE_FAMILY L"!App", L"PackageManager child \"\"",
                                                           AO_NOERRORUI, &ProcessId);
    ExitProcess(hr);
}

static void
TestLaunch(
    _In_ IInspectable *Instance)
{
    static const struct
    {
        const WCHAR *Aumid;
        HRESULT Expected;
    } Refused[] =
    {
        { LOOSE_FAMILY L"!Missing", E_APPLICATION_NOT_REGISTERED },
        { LOOSE_FAMILY L"!Gone", WIN32_HR(ERROR_FILE_NOT_FOUND) },
        { L"LiberNT.Missing_3m4fkjhr2ab88!App", WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND) },
        { LOOSE_FAMILY, E_INVALIDARG },
        { L"notepad", E_INVALIDARG },
        { L"", E_INVALIDARG },
    };
    static const WCHAR *const Copies[] = { L"launch\\app.exe", L"launch\\sub\\second.exe", L"outside.exe" };
    IApplicationActivationManager *Activation = NULL;
    IPackageManager *Manager = NULL;
    WCHAR Test[MAX_PATH], Path[MAX_PATH], Outside[MAX_PATH], Directory[MAX_PATH];
    DWORD ProcessId, Found;
    HRESULT hr, Detail;
    UINT Index;

    hr = CoCreateInstance(&CLSID_ApplicationActivationManager, NULL, CLSCTX_INPROC_SERVER, &IID_IApplicationActivationManager,
                          (void **)&Activation);
    ok(hr == S_OK, "Creating the activation manager returned %#lx\n", hr);
    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Activation || !Manager || !MakeLooseRoot())
        goto Done;
    GetModuleFileNameW(NULL, Test, ARRAYSIZE(Test));
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\launch\\sub", LooseRoot);
    CreateDirectoryW(Path, NULL);
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(CopyFileW(Test, Path, FALSE), "Copying to %ls failed, error %lu\n", Path, GetLastError());
    }
    swprintf(Outside, ARRAYSIZE(Outside), L"%ls\\outside.exe", LooseRoot);

    hr = IApplicationActivationManager_ActivateApplication(Activation, LOOSE_FAMILY L"!App", NULL, AO_NOERRORUI, &ProcessId);
    ok(hr == WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND), "Activating before the registration returned %#lx\n", hr);
    CHECK_DEPLOYMENT(REGISTER(L"launch", "package to launch"), S_OK, S_OK);
    for (Index = 0; Index < ARRAYSIZE(Refused); Index++)
    {
        ProcessId = 0;
        hr = IApplicationActivationManager_ActivateApplication(Activation, Refused[Index].Aumid, NULL, AO_NOERRORUI, &ProcessId);
        ok(hr == Refused[Index].Expected, "Activating \"%ls\" returned %#lx, expected %#lx\n", Refused[Index].Aumid, hr,
           Refused[Index].Expected);
        ok(!ProcessId, "Activating \"%ls\" gave the process %lu\n", Refused[Index].Aumid, ProcessId);
    }

    GetCurrentDirectoryW(ARRAYSIZE(Directory), Directory);
    ok(SetCurrentDirectoryW(LooseRoot), "Going to %ls failed, error %lu\n", LooseRoot, GetLastError());
    LaunchApplication(Activation, L"App", Outside);
    LaunchApplication(Activation, L"Second.App", Outside);
    LaunchApplication(Activation, L"app", Outside);
    SetCurrentDirectoryW(Directory);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\launch\\app.exe", LooseRoot);
    Found = RunChild(Path, L"", 0, 0);
    ok(Found == CHILD_RAN, "The program returned %#lx when no package started it\n", Found);

    TestLowCaller();
    TestRestrictedCaller(Activation);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the package to launch"), S_OK, S_OK);
    hr = IApplicationActivationManager_ActivateApplication(Activation, LOOSE_FAMILY L"!App", NULL, AO_NOERRORUI, &ProcessId);
    ok(hr == WIN32_HR(ERROR_INSTALL_PACKAGE_NOT_FOUND), "Activating after the removal returned %#lx\n", hr);
    TestRunning(Activation, Manager);
    TestLinked(Activation, Manager);

    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(DeleteFileW(Path), "Deleting %ls failed, error %lu\n", Path, GetLastError());
    }
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\launch\\sub", LooseRoot);
    RemoveDirectoryW(Path);
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
    if (Activation)
        IApplicationActivationManager_Release(Activation);
}

#define CLASSES_KEY L"Software\\Classes\\"
#define OPENED_EVENT L"libernt-opened"
#define OPENED_END_EVENT L"libernt-opened-end"

static void
ReadUserText(
    _In_ const WCHAR *Key,
    _In_ const WCHAR *Value,
    _Out_writes_(MAX_PATH) WCHAR *Text)
{
    DWORD Size = MAX_PATH * sizeof(WCHAR);

    if (RegGetValueW(HKEY_CURRENT_USER, Key, Value, RRF_RT_REG_SZ, NULL, Text, &Size))
        *Text = UNICODE_NULL;
}

static UINT
FindTypeProgId(
    _In_ const WCHAR *Type,
    _Out_writes_(MAX_PATH) WCHAR *ProgId)
{
    WCHAR Path[MAX_PATH], Name[MAX_PATH];
    UINT Count = 0;
    DWORD Index, Size;
    HKEY Key;

    *ProgId = UNICODE_NULL;
    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls\\OpenWithProgids", Type);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_READ, &Key))
        return 0;
    for (Index = 0; Size = ARRAYSIZE(Name), !RegEnumValueW(Key, Index, Name, &Size, NULL, NULL, NULL, NULL); Index++)
    {
        if (!wcsncmp(Name, L"AppX", 4))
        {
            wcscpy(ProgId, Name);
            Count++;
        }
    }
    RegCloseKey(Key);
    return Count;
}

static UINT
FindProtocolProgId(
    _In_ const WCHAR *Protocol,
    _Out_writes_(MAX_PATH) WCHAR *ProgId)
{
    WCHAR Name[MAX_PATH], Path[MAX_PATH], Text[MAX_PATH];
    UINT Count = 0;
    DWORD Index, Size;
    HKEY Key;

    *ProgId = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0, KEY_READ, &Key))
        return 0;
    for (Index = 0; Size = ARRAYSIZE(Name), !RegEnumValueW(Key, Index, Name, &Size, NULL, NULL, NULL, NULL); Index++)
    {
        ReadUserText(L"Software\\RegisteredApplications", Name, Path);
        if (!wcsstr(Path, L"\\" LOOSE_NAME L"_") || wcslen(Path) + 20 > ARRAYSIZE(Path))
            continue;
        wcscat(Path, L"\\URLAssociations");
        ReadUserText(Path, Protocol, Text);
        if (*Text)
        {
            wcscpy(ProgId, Text);
            Count++;
        }
    }
    RegCloseKey(Key);
    return Count;
}

static void
CheckProgId(
    _In_ const WCHAR *ProgId,
    _In_ const WCHAR *FullName,
    _In_ BOOL IsProtocol)
{
    WCHAR Path[MAX_PATH], Text[MAX_PATH];

    ok(wcslen(ProgId) == 36, "The ProgID is \"%ls\"\n", ProgId);
    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls\\Shell\\open", ProgId);
    ReadUserText(Path, L"PackageId", Text);
    ok(!wcscmp(Text, FullName), "PackageId is \"%ls\", expected %ls\n", Text, FullName);
    ReadUserText(Path, L"AppUserModelID", Text);
    ok(!wcscmp(Text, LOOSE_FAMILY L"!Opening"), "AppUserModelID is \"%ls\"\n", Text);
    ReadUserText(Path, L"ContractId", Text);
    ok(!wcscmp(Text, IsProtocol ? L"Windows.Protocol" : L"Windows.File"), "ContractId is \"%ls\"\n", Text);
    ReadUserText(Path, L"Parameters", Text);
    ok(!wcscmp(Text, IsProtocol ? L"PackageManager opened /url \"%1\"" : L"PackageManager opened \"%1\""),
       "Parameters is \"%ls\"\n", Text);
    wcscat(Path, L"\\command");
    ReadUserText(Path, L"DelegateExecute", Text);
    ok(!_wcsicmp(Text, IsProtocol ? L"{A56A841F-E974-45C1-8001-7E3F8A085917}" : L"{BFEC0C93-0B7D-4F2C-B09C-AFFFC4BDAE78}"),
       "DelegateExecute is \"%ls\"\n", Text);
    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls\\Application", ProgId);
    ReadUserText(Path, L"ApplicationName", Text);
    ok(!wcscmp(Text, L"Opening"), "ApplicationName is \"%ls\"\n", Text);
}

static BOOL
ClassExists(
    _In_ const WCHAR *Name)
{
    WCHAR Path[MAX_PATH];
    HKEY Key;

    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls", Name);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_READ, &Key))
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static void
ReportOpened(VOID)
{
    WCHAR Path[MAX_PATH], Text[2 * MAX_PATH + 16];
    HANDLE Event, End;
    UINT Index;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    for (Index = 0; Index < 2; Index++)
        *wcsrchr(Path, L'\\') = UNICODE_NULL;
    wcscat(Path, L"\\opened.txt");
    swprintf(Text, ARRAYSIZE(Text), L"%lu %ls", GetCurrentProcessId(), GetCommandLineW());
    WriteBytes(Path, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
    Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, OPENED_EVENT);
    End = OpenEventW(SYNCHRONIZE, FALSE, OPENED_END_EVENT);
    SetEvent(Event);
    WaitForSingleObject(End, 60000);
}

static void
CheckOpens(
    _In_ const WCHAR *Folder,
    _In_ const WCHAR *Target,
    _In_ const WCHAR *Directory,
    _In_ const WCHAR *Arguments)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    WCHAR Path[MAX_PATH], Expected[2 * MAX_PATH], Text[2 * MAX_PATH] = L"";
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, OPENED_EVENT);
    HANDLE End = CreateEventW(NULL, TRUE, FALSE, OPENED_END_EVENT);
    HANDLE File, Process;
    WCHAR *CommandLine;
    DWORD Size;
    BOOL Ret;

    Info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    Info.lpFile = Target;
    Info.lpDirectory = Directory;
    Info.nShow = SW_SHOWNORMAL;
    Ret = ShellExecuteExW(&Info);
    ok(Ret, "Opening %ls failed, error %lu\n", Target, GetLastError());
    if (Ret)
        ok(WaitForSingleObject(Event, 60000) == WAIT_OBJECT_0, "%ls did not start the program\n", Target);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\opened.txt", LooseRoot);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        ReadFile(File, Text, sizeof(Text) - sizeof(WCHAR), &Size, NULL);
        CloseHandle(File);
    }
    DeleteFileW(Path);
    swprintf(Expected, ARRAYSIZE(Expected), L"\"%ls\\%ls\\opening.exe\" PackageManager opened %ls", LooseRoot, Folder, Arguments);
    Process = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(Text, &CommandLine, 10));
    CommandLine += *CommandLine == L' ';
    ok(!_wcsicmp(CommandLine, Expected), "%ls ran %ls, expected %ls\n", Target, CommandLine, Expected);
    SetEvent(End);
    if (*Text)
    {
        ok(Process != NULL && WaitForSingleObject(Process, 60000) == WAIT_OBJECT_0, "The program did not end\n");
        CloseHandle(Process);
    }
    CloseHandle(Event);
    CloseHandle(End);
}

#define PACKAGES_KEY CLASSES_KEY L"Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages"
#define LINKED_VERSION LOOSE_NAME L"_0.9.0.0_neutral__3m4fkjhr2ab88"

static BOOL
MakeKeyLoop(
    _In_ const WCHAR *Parent,
    _In_ const WCHAR *Name)
{
    LONG (WINAPI *QueryKey)(HANDLE, int, void *, ULONG, ULONG *) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryKey");
    struct { ULONG Length; WCHAR Name[512]; } Target;
    HKEY Key, Link;
    ULONG Size;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, Parent, 0, KEY_ALL_ACCESS, &Key);
    ok(Error == ERROR_SUCCESS, "Opening %ls failed, error %ld\n", Parent, Error);
    if (Error)
        return FALSE;
    Error = QueryKey(Key, 3, &Target, sizeof(Target), &Size);
    if (!Error)
    {
        Error = RegCreateKeyExW(Key, Name, 0, NULL, REG_OPTION_CREATE_LINK | REG_OPTION_VOLATILE, KEY_ALL_ACCESS | KEY_CREATE_LINK, NULL,
                                &Link, NULL);
    }
    RegCloseKey(Key);
    if (!Error)
    {
        Error = RegSetValueExW(Link, L"SymbolicLinkValue", 0, REG_LINK, (const BYTE *)Target.Name, Target.Length);
        RegCloseKey(Link);
    }
    ok(!Error, "Linking %ls\\%ls failed, error %#lx\n", Parent, Name, Error);
    return !Error;
}

static BOOL
DeleteLink(
    _In_ const WCHAR *Parent,
    _In_ const WCHAR *Name)
{
    LONG (WINAPI *DeleteKey)(HANDLE) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtDeleteKey");
    WCHAR Path[2 * MAX_PATH];
    LONG Error;
    HKEY Key;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Parent, Name);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path, REG_OPTION_OPEN_LINK, DELETE, &Key))
        return FALSE;
    Error = DeleteKey(Key);
    RegCloseKey(Key);
    return !Error;
}

static void
RemoveTestClasses(VOID)
{
    static const WCHAR *const Names[] = { L".lntloose1", L".lntloose2", L"lnt-loose1", L"lnt-loose2" };
    WCHAR Path[MAX_PATH];
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls", Names[Index]);
        RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    }
}

static void
CheckAlias(
    _In_ const WCHAR *Folder,
    _In_ const WCHAR *Name,
    _In_opt_ const WCHAR *Family,
    _In_opt_ const WCHAR *Package,
    _In_ int Line)
{
    static struct { ULONG Tag; USHORT Length; USHORT Reserved; ULONG Version; WCHAR Text[4096]; } Data;
    WCHAR Path[MAX_PATH], Expected[3 * MAX_PATH];
    const WCHAR *Text = Data.Text;
    HANDLE File;
    DWORD Size;
    UINT Index;
    BOOL Ret;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Name);
    File = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (!Family)
    {
        ok_(__FILE__, Line)(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "%ls exists, error %lu\n",
                            Path, GetLastError());
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
        return;
    }
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok_(__FILE__, Line)(!GetFileSize(File, NULL), "%ls has %lu bytes\n", Path, GetFileSize(File, NULL));
    ZeroMemory(&Data, sizeof(Data));
    Ret = DeviceIoControl(File, FSCTL_GET_REPARSE_POINT, NULL, 0, &Data, sizeof(Data) - sizeof(WCHAR), &Size, NULL);
    ok_(__FILE__, Line)(Ret, "%ls has no reparse point, error %lu\n", Path, GetLastError());
    CloseHandle(File);
    ok_(__FILE__, Line)(Data.Tag == 0x8000001B && Data.Version == 3 && Data.Length == Size - 8, "%ls has the tag %#lx, version %lu, %u bytes\n",
                        Path, Data.Tag, Data.Version, Data.Length);
    swprintf(Expected, ARRAYSIZE(Expected), L"%ls|%ls!Opening|%ls\\%ls\\opening.exe|0|", Family, Family, LooseRoot, Package);
    for (Index = 0; Index < (Data.Length - sizeof(Data.Version)) / sizeof(WCHAR) && Index < ARRAYSIZE(Data.Text) - 1; Index++)
    {
        if (!Data.Text[Index])
            Data.Text[Index] = L'|';
    }
    ok_(__FILE__, Line)(!_wcsicmp(Text, Expected), "%ls holds %ls, expected %ls\n", Path, Text, Expected);
}

static HANDLE
OpenAlias(
    _In_ const WCHAR *Path,
    _In_ DWORD Share)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, Share, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);

    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Path, GetLastError());
    return File;
}

static void
TestAliases(
    _In_ IInspectable *Instance)
{
    WCHAR Common[MAX_PATH], Own[MAX_PATH], Other[MAX_PATH], Path[MAX_PATH];
    HANDLE File, Dropped;
    IPackageManager *Manager = NULL;
    HRESULT hr, Detail;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        goto Done;
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WindowsApps", Common, ARRAYSIZE(Common));
    swprintf(Own, ARRAYSIZE(Own), L"%ls\\%ls", Common, LOOSE_FAMILY);
    swprintf(Other, ARRAYSIZE(Other), L"%ls\\%ls", Common, ALIAS_OTHER_FAMILY);

    CHECK_DEPLOYMENT(REGISTER(L"badalias", "alias with a path"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"samealias", "alias used twice"), APPX_E_INVALID_MANIFEST, XML_DUPLICATE);

    CreateDirectoryW(Common, NULL);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias 2.exe", Common);
    WriteBytes(Path, "file", 4);
    CHECK_DEPLOYMENT(REGISTER(L"alias", "package with aliases"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias", __LINE__);
    CheckAlias(Common, L"lntalias 2.exe", LOOSE_FAMILY, L"alias", __LINE__);
    CheckAlias(Own, L"lntalias1.exe", LOOSE_FAMILY, L"alias", __LINE__);
    CheckAlias(Own, L"lntalias 2.exe", LOOSE_FAMILY, L"alias", __LINE__);

    CHECK_DEPLOYMENT(REGISTER(L"aliasother", "alias of another package"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias", __LINE__);
    CheckAlias(Other, L"lntalias1.exe", ALIAS_OTHER_FAMILY, L"aliasother", __LINE__);
    CHECK_DEPLOYMENT(REMOVE(ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", "remove the other package"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias", __LINE__);
    ok(GetFileAttributesW(Other) == INVALID_FILE_ATTRIBUTES, "%ls was kept\n", Other);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias1.exe", Common);
    ok(DeleteFileW(Path), "Deleting %ls failed, error %lu\n", Path, GetLastError());
    CHECK_DEPLOYMENT(REGISTER(L"alias", "aliases again"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias", __LINE__);

    File = OpenAlias(Path, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
    CHECK_DEPLOYMENT(REGISTER(L"alias2", "fewer aliases while one is open"), S_OK, S_OK);
    CloseHandle(File);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias2", __LINE__);
    CheckAlias(Own, L"lntalias1.exe", LOOSE_FAMILY, L"alias2", __LINE__);
    CheckAlias(Common, L"lntalias 2.exe", NULL, NULL, __LINE__);
    CheckAlias(Own, L"lntalias 2.exe", NULL, NULL, __LINE__);

    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove the aliases"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", NULL, NULL, __LINE__);
    ok(GetFileAttributesW(Own) == INVALID_FILE_ATTRIBUTES, "%ls was kept\n", Own);

    CHECK_DEPLOYMENT(REGISTER(L"aliasupper", "alias in upper case"), S_OK, S_OK);
    CHECK_DEPLOYMENT(REGISTER(L"aliaslower", "alias in lower case"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias\x00E9.exe", LOOSE_FAMILY, L"aliaslower", __LINE__);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove the alias in lower case"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias\x00E9.exe", NULL, NULL, __LINE__);

    CHECK_DEPLOYMENT(REGISTER(L"alias", "aliases to keep open"), S_OK, S_OK);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias1.exe", Common);
    File = OpenAlias(Path, FILE_SHARE_READ);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias 2.exe", Common);
    Dropped = OpenAlias(Path, FILE_SHARE_READ);
    CHECK_DEPLOYMENT(REGISTER(L"alias2", "update while the aliases are open"), S_OK, S_OK);
    CloseHandle(Dropped);
    CloseHandle(File);
    CheckAlias(Common, L"lntalias 2.exe", LOOSE_FAMILY, L"alias", __LINE__);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove after the update"), S_OK, S_OK);
    ok(DeleteFileW(Path) || GetLastError() == ERROR_FILE_NOT_FOUND, "Deleting %ls failed, error %lu\n", Path, GetLastError());

    CHECK_DEPLOYMENT(REGISTER(L"alias2", "alias before none"), S_OK, S_OK);
    CHECK_DEPLOYMENT(REGISTER(L"noalias", "no alias left"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", NULL, NULL, __LINE__);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_NAME L"_3.0.0.0_neutral__3m4fkjhr2ab88", "remove the package without aliases"), S_OK, S_OK);

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias 2.exe", Common);
    WriteBytes(Path, "file", 4);
    ok(SetFileAttributesW(Path, FILE_ATTRIBUTE_READONLY), "SetFileAttributesW failed, error %lu\n", GetLastError());
    CHECK_DEPLOYMENT(REGISTER(L"alias", "read-only file in the way"), WIN32_HR(ERROR_INSTALL_REGISTRATION_FAILURE), E_ACCESSDENIED);
    CheckAlias(Common, L"lntalias1.exe", NULL, NULL, __LINE__);
    ok(GetFileAttributesW(Path) == FILE_ATTRIBUTE_READONLY, "%ls has the attributes %#lx\n", Path, GetFileAttributesW(Path));
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    ok(DeleteFileW(Path), "Deleting %ls failed, error %lu\n", Path, GetLastError());

    CHECK_DEPLOYMENT(REGISTER(L"alias2", "alias that is kept open"), S_OK, S_OK);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias1.exe", Common);
    File = OpenAlias(Path, FILE_SHARE_READ | FILE_SHARE_WRITE);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove while the alias is open"), S_OK, S_OK);
    CloseHandle(File);
    CheckAlias(Common, L"lntalias1.exe", LOOSE_FAMILY, L"alias2", __LINE__);
    CHECK_DEPLOYMENT(REGISTER(L"aliasother", "alias of a package that is gone"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", ALIAS_OTHER_FAMILY, L"aliasother", __LINE__);
    CHECK_DEPLOYMENT(REMOVE(ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", "remove the other package again"), S_OK, S_OK);
    CheckAlias(Common, L"lntalias1.exe", NULL, NULL, __LINE__);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias1.exe", Own);
    DeleteFileW(Path);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias 2.exe", Own);
    DeleteFileW(Path);
    RemoveDirectoryW(Own);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\lntalias 2.exe", Common);
    DeleteFileW(Path);
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
}

#define ALIASED_RAN 42
#define OTHER_ACCOUNT L"LntLooseTest"
#define OTHER_PASSWORD L"Loose-Pack4ge!"

static DECLSPEC_NORETURN void
ReportAliased(
    _In_ const char *Report,
    _In_opt_ const char *Next)
{
    static const char *const Names[] = { "GetCurrentPackageFullName", "GetCurrentApplicationUserModelId" };
    WCHAR Path[MAX_PATH], Program[MAX_PATH], Folder[MAX_PATH], Texts[2][160] = { L"", L"" }, Text[2048];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Code = ALIASED_RAN;
    UINT Index;

    MultiByteToWideChar(CP_ACP, 0, Report, -1, Path, ARRAYSIZE(Path));
    if (Next)
    {
        MultiByteToWideChar(CP_ACP, 0, Next, -1, Program, ARRAYSIZE(Program));
        swprintf(Text, ARRAYSIZE(Text), L"next PackageManager aliased \"%ls\"", Path);
        if (!CreateProcessW(Program, Text, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
            ExitProcess(GetLastError());
        WaitForSingleObject(Process.hProcess, 60000);
        GetExitCodeProcess(Process.hProcess, &Code);
        ExitProcess(Code);
    }
    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        PFN_CURRENT_TEXT Function = (PFN_CURRENT_TEXT)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), Names[Index]);
        UINT32 Length = ARRAYSIZE(Texts[Index]);

        if (Function)
            Function(&Length, Texts[Index]);
    }
    GetModuleFileNameW(NULL, Program, ARRAYSIZE(Program));
    GetCurrentDirectoryW(ARRAYSIZE(Folder), Folder);
    swprintf(Text, ARRAYSIZE(Text), L"%ls|%ls|%ls|%ls|%ls|%lu", GetCommandLineW(), Program, Folder, Texts[0], Texts[1],
             CountPrivileges(NULL));
    WriteBytes(Path, Text, (wcslen(Text) + 1) * sizeof(WCHAR));
    ExitProcess(Code);
}

static void
CheckReport(
    _In_ int Line,
    _In_ const WCHAR *Expected)
{
    WCHAR Report[MAX_PATH], Text[2048] = L"";
    HANDLE File;
    DWORD Size;

    swprintf(Report, ARRAYSIZE(Report), L"%ls\\aliased.txt", LooseRoot);
    File = CreateFileW(Report, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "No report, error %lu, expected %ls\n", GetLastError(), Expected);
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Text, sizeof(Text) - sizeof(WCHAR), &Size, NULL);
    CloseHandle(File);
    ok_(__FILE__, Line)(!_wcsicmp(Text, Expected), "The program saw %ls, expected %ls\n", Text, Expected);
}

/* Starts an alias and compares what the program saw; Error is what CreateProcess gives instead */
static void
CheckAliasRuns_(
    _In_ int Line,
    _In_opt_ HANDLE Token,
    _In_opt_ HANDLE Parent,
    _In_ DWORD Privileges,
    _In_opt_ const WCHAR *Application,
    _In_ const WCHAR *Start,
    _In_ const WCHAR *Next,
    _In_ const WCHAR *Package,
    _In_ const WCHAR *Folder,
    _In_ const WCHAR *Family,
    _In_ DWORD Error)
{
    WCHAR Report[MAX_PATH], CommandLine[1024], Typed[1024], Expected[2048];
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Process;
    BYTE List[128];
    SIZE_T ListSize = sizeof(List);
    /* On Windows 11, a program cannot always join the console of another parent */
    const DWORD Console = Parent ? CREATE_NO_WINDOW : 0;
    DWORD Code = 0;
    BOOL Ret;

    Startup.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)List;
    InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &ListSize);
    if (Parent)
    {
        Ret = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &Parent, sizeof(Parent),
                                        NULL, NULL);
        ok_(__FILE__, Line)(Ret, "Setting the parent failed, error %lu\n", GetLastError());
    }
    swprintf(Report, ARRAYSIZE(Report), L"%ls\\aliased.txt", LooseRoot);
    DeleteFileW(Report);
    swprintf(Typed, ARRAYSIZE(Typed), L"%ls PackageManager aliased \"%ls\"%ls%ls%ls", Start, Report, *Next ? L" \"" : L"", Next,
             *Next ? L"\"" : L"");
    wcscpy(CommandLine, Typed);
    SetLastError(0xdeadbeef);
    Ret = Token ? CreateProcessAsUserW(Token, Application, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT, NULL,
                                       LooseRoot, &Startup.StartupInfo, &Process)
                : CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT | Console, NULL,
                                 LooseRoot, &Startup.StartupInfo, &Process);
    if (Error)
    {
        ok_(__FILE__, Line)(!Ret && GetLastError() == Error, "Starting %ls returned %d, error %lu\n", Start, Ret, GetLastError());
        if (!Ret)
            return;
    }
    ok_(__FILE__, Line)(Ret, "Starting %ls failed, error %lu\n", Start, GetLastError());
    if (!Ret)
        return;
    if (WaitForSingleObject(Process.hProcess, 60000) != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    if (Error)
        return;
    ok_(__FILE__, Line)(Code == ALIASED_RAN, "%ls ended with %#lx\n", Start, Code);

    if (*Next)
        swprintf(Typed, ARRAYSIZE(Typed), L"next PackageManager aliased \"%ls\"", Report);
    swprintf(Expected, ARRAYSIZE(Expected), L"%ls|%ls\\%ls\\opening.exe|%ls|%ls|%ls!Opening|%lu", Typed, LooseRoot, Folder,
             LooseRoot, Package, Family, Privileges);
    CheckReport(Line, Expected);
}
#define RUNS_AS(Token, Parent, Privileges, Application, Start) \
    CheckAliasRuns_(__LINE__, Token, Parent, Privileges, Application, Start, L"", LOOSE_V1, L"alias", LOOSE_FAMILY, 0)
#define RUNS(Application, Start) RUNS_AS(NULL, NULL, CountPrivileges(NULL), Application, Start)
#define REFUSED(Application, Error) \
    CheckAliasRuns_(__LINE__, NULL, NULL, 0, Application, L"refused", L"", L"", L"", L"", Error)

static void
ForgeAlias(
    _In_ const WCHAR *Path,
    _In_ ULONG Version,
    _In_ const WCHAR *Family,
    _In_ const WCHAR *Id,
    _In_ const WCHAR *Program,
    _In_ USHORT Limit)
{
    struct { ULONG Tag; USHORT Length; USHORT Reserved; ULONG Version; WCHAR Text[1024]; } Data = { 0x8000001B, 0, 0, Version };
    const WCHAR *Texts[] = { Family, Id, Program, L"0" };
    WCHAR *Text = Data.Text;
    HANDLE File;
    DWORD Size;
    UINT Index;
    BOOL Ret;

    for (Index = 0; Index < ARRAYSIZE(Texts); Index++)
        Text += swprintf(Text, ARRAYSIZE(Data.Text) - (Text - Data.Text), L"%ls", Texts[Index]) + 1;
    Data.Length = min((USHORT)((BYTE *)Text - (BYTE *)&Data.Version), Limit);
    DeleteFileW(Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    Ret = DeviceIoControl(File, FSCTL_SET_REPARSE_POINT, &Data, Data.Length + 8, NULL, 0, &Size, NULL);
    ok(Ret, "Writing the alias %ls failed, error %lu\n", Path, GetLastError());
    CloseHandle(File);
}

static void
CheckCommandLine(
    _In_ const WCHAR *Alias)
{
    LONG (WINAPI *Query)(HANDLE, ULONG, void *, ULONG, ULONG *) =
        (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    ULONG_PTR Basic[6] = { 0 };
    ULONGLONG Buffer[256];
    COUNTED_TEXT *Text = (COUNTED_TEXT *)Buffer;
    WCHAR Expected[MAX_PATH + 2];
    LONG Status;
    BOOL Ret;

    Ret = CreateProcessW(Alias, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process);
    ok(Ret, "Starting %ls without a command line failed, error %lu\n", Alias, GetLastError());
    if (!Ret)
        return;
    Status = Query(Process.hProcess, 60 /* ProcessCommandLineInformation */, Buffer, sizeof(Buffer), NULL);
    swprintf(Expected, ARRAYSIZE(Expected), L"\"%ls\"", Alias);
    ok(Status == 0 && Text->Length == wcslen(Expected) * sizeof(WCHAR) && !_wcsnicmp(Text->Buffer, Expected, wcslen(Expected)),
       "The command line is %.*ls, status %#lx\n", Status ? 0 : (int)(Text->Length / sizeof(WCHAR)), Text->Buffer, Status);
    Status = Query(Process.hProcess, 0 /* ProcessBasicInformation */, Basic, sizeof(Basic), NULL);
    ok(Status == 0 && Basic[5] == GetCurrentProcessId(), "The parent is %lu, status %#lx\n", (ULONG)Basic[5], Status);
    TerminateProcess(Process.hProcess, 0);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
CheckOtherTokens(
    _In_ const WCHAR *Alias)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Parent;
    HANDLE Token, Filtered, Thread;
    WCHAR Path[MAX_PATH];
    BOOL Ret;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, &Token))
    {
        ok(GetLastError() == ERROR_ACCESS_DENIED, "OpenProcessToken failed, error %lu\n", GetLastError());
        skip("The own token cannot be copied\n");
        return;
    }
    Ret = CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Thread);
    ok(Ret, "CreateRestrictedToken failed, error %lu\n", GetLastError());
    CloseHandle(Token);
    if (!Ret)
        return;
    /* Windows 11 wants more than the three rights above */
    Ret = DuplicateTokenEx(Thread, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Filtered);
    ok(Ret, "DuplicateTokenEx failed, error %lu\n", GetLastError());
    CloseHandle(Thread);
    if (!Ret)
        return;
    ok(CountPrivileges(Filtered) == 1 && CountPrivileges(NULL) > 1, "%lu privileges are left of %lu\n", CountPrivileges(Filtered),
       CountPrivileges(NULL));

    RUNS_AS(Filtered, NULL, 1, Alias, L"token");
    ok(ImpersonateLoggedOnUser(Filtered), "ImpersonateLoggedOnUser failed, error %lu\n", GetLastError());
    RUNS(Alias, L"impersonating");
    ok(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Thread), "The thread lost its token, error %lu\n", GetLastError());
    ok(CountPrivileges(Thread) == 1, "The thread has another token\n");
    CloseHandle(Thread);
    RevertToSelf();

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Ret = CreateProcessAsUserW(Filtered, Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Parent);
    ok(Ret, "Starting the parent failed, error %lu\n", GetLastError());
    if (Ret)
    {
        RUNS_AS(NULL, Parent.hProcess, CountPrivileges(NULL), Alias, L"parent");
        TerminateProcess(Parent.hProcess, 0);
        CloseHandle(Parent.hThread);
        CloseHandle(Parent.hProcess);
    }
    CloseHandle(Filtered);
}

static void
CheckShellRuns(
    _In_ const WCHAR *Name,
    _In_ const WCHAR *Alias)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS };
    WCHAR Parameters[2 * MAX_PATH], Expected[2048];
    DWORD Code = 0;
    BOOL Ret;

    swprintf(Parameters, ARRAYSIZE(Parameters), L"PackageManager aliased \"%ls\\aliased.txt\"", LooseRoot);
    Info.lpFile = Name;
    Info.lpDirectory = LooseRoot;
    Info.lpParameters = Parameters;
    Info.nShow = SW_SHOWNORMAL;
    swprintf(Expected, ARRAYSIZE(Expected), L"%ls\\aliased.txt", LooseRoot);
    DeleteFileW(Expected);
    Ret = ShellExecuteExW(&Info);
    ok(Ret && Info.hProcess, "ShellExecuteEx of %ls returned %d, error %lu\n", Name, Ret, GetLastError());
    if (!Ret || !Info.hProcess)
        return;
    if (WaitForSingleObject(Info.hProcess, 60000) != WAIT_OBJECT_0)
        TerminateProcess(Info.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Info.hProcess, &Code);
    ok(Code == ALIASED_RAN, "%ls ended with %#lx\n", Name, Code);
    CloseHandle(Info.hProcess);
    swprintf(Expected, ARRAYSIZE(Expected), L"\"%ls\" %ls|%ls\\alias\\opening.exe|%ls|" LOOSE_V1 L"|" LOOSE_FAMILY L"!Opening|%lu",
             Alias, Parameters, LooseRoot, LooseRoot, CountPrivileges(NULL));
    CheckReport(__LINE__, Expected);
}

static void
CheckOtherUser(
    _In_ const WCHAR *Alias)
{
    USER_INFO_1 User = { (WCHAR *)OTHER_ACCOUNT, (WCHAR *)OTHER_PASSWORD, 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL };
    DWORD Error = NetUserAdd(NULL, 1, (BYTE *)&User, NULL);
    DWORD Privileges = CountPrivileges(NULL);
    HANDLE Token = NULL;
    BOOL Ret;

    ok(Error == NERR_Success, "NetUserAdd returned %lu\n", Error);
    Ret = LogonUserW(OTHER_ACCOUNT, L".", OTHER_PASSWORD, LOGON32_LOGON_INTERACTIVE, LOGON32_PROVIDER_DEFAULT, &Token);
    if (!Ret && GetLastError() == ERROR_NO_SUCH_PACKAGE)
    {
        skip("LogonUser does not work in this process\n");
        NetUserDel(NULL, OTHER_ACCOUNT);
        return;
    }
    Ret = Ret && ImpersonateLoggedOnUser(Token);
    ok(Ret, "Acting as the other user failed, error %lu\n", GetLastError());
    if (Ret)
    {
        RUNS_AS(NULL, NULL, Privileges, Alias, L"otheruser");
        RevertToSelf();
    }
    if (Token)
        CloseHandle(Token);
    NetUserDel(NULL, OTHER_ACCOUNT);
}

static void
TestAliasLaunch(
    _In_ IInspectable *Instance)
{
    static const WCHAR *const Copies[] = { L"alias\\opening.exe", L"aliasother\\opening.exe" };
    static const WCHAR Id[] = LOOSE_FAMILY L"!Opening";
    WCHAR Common[MAX_PATH], Alias[MAX_PATH], Own[MAX_PATH], Other[MAX_PATH], Forged[MAX_PATH], Program[MAX_PATH], Text[MAX_PATH];
    WCHAR *OldPath = NULL, *NewPath;
    IPackageManager *Manager = NULL;
    HRESULT hr, Detail;
    DWORD Length;
    UINT Index;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        goto Done;
    GetModuleFileNameW(NULL, Text, ARRAYSIZE(Text));
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Program, ARRAYSIZE(Program), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(CopyFileW(Text, Program, TRUE), "Copying %ls failed, error %lu\n", Program, GetLastError());
    }
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WindowsApps", Common, ARRAYSIZE(Common));
    swprintf(Alias, ARRAYSIZE(Alias), L"%ls\\lntalias1.exe", Common);
    swprintf(Own, ARRAYSIZE(Own), L"%ls\\" LOOSE_FAMILY L"\\lntalias1.exe", Common);
    swprintf(Other, ARRAYSIZE(Other), L"%ls\\" ALIAS_OTHER_FAMILY L"\\lntalias1.exe", Common);
    swprintf(Forged, ARRAYSIZE(Forged), L"%ls\\forged.exe", LooseRoot);
    swprintf(Program, ARRAYSIZE(Program), L"%ls\\alias\\opening.exe", LooseRoot);
    CHECK_DEPLOYMENT(REGISTER(L"alias", "aliases to start"), S_OK, S_OK);
    CHECK_DEPLOYMENT(REGISTER(L"aliasother", "another package to start"), S_OK, S_OK);

    Length = GetEnvironmentVariableW(L"PATH", NULL, 0);
    OldPath = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Length * sizeof(WCHAR));
    NewPath = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (Length + MAX_PATH) * sizeof(WCHAR));
    GetEnvironmentVariableW(L"PATH", OldPath, Length);
    swprintf(NewPath, Length + MAX_PATH, L"%ls;%ls", Common, OldPath);
    SetEnvironmentVariableW(L"PATH", NewPath);
    HeapFree(GetProcessHeap(), 0, NewPath);

    RUNS(NULL, L"lntalias1.exe");
    RUNS(NULL, L"lntalias1");
    RUNS(NULL, L"\"lntalias 2.exe\"");
    swprintf(Text, ARRAYSIZE(Text), L"\"%ls\"", Alias);
    RUNS(NULL, Text);
    RUNS(Alias, L"words");
    RUNS(Own, L"own");
    CheckCommandLine(Alias);
    CheckShellRuns(L"lntalias1.exe", Alias);
    CheckShellRuns(Alias, Alias);
    CheckAliasRuns_(__LINE__, NULL, NULL, CountPrivileges(NULL), Alias, L"first", Other, ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", L"aliasother",
                    ALIAS_OTHER_FAMILY, 0);
    CheckAliasRuns_(__LINE__, NULL, NULL, CountPrivileges(NULL), NULL, L"cmd.exe /c lntalias1.exe", Other, ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88",
                    L"aliasother", ALIAS_OTHER_FAMILY, 0);

    CheckOtherTokens(Alias);

    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Program, 0xFFFF);
    RUNS(Forged, L"copied");
    if (IsAdministrator())
        CheckOtherUser(Forged);
    GetSystemDirectoryW(Text, ARRAYSIZE(Text));
    wcscat(Text, L"\\cmd.exe");
    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Text, 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, L"", 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, LOOSE_FAMILY, LOOSE_FAMILY L"!Missing", Program, 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, ALIAS_OTHER_FAMILY, Id, Program, 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, LOOSE_FAMILY, L"LiberNT.MissingPackage_ya2fgkz3nks94!Opening", Program, 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 4, LOOSE_FAMILY, Id, Program, 0xFFFF);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);

    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Program, sizeof(ULONG));
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Program, sizeof(ULONG) + sizeof(LOOSE_FAMILY) + sizeof(Id));
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Program, 0);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);

    ForgeAlias(Forged, 3, LOOSE_FAMILY, Id, Program, 0xFFFF);
    ok(DeleteFileW(Program), "Deleting %ls failed, error %lu\n", Program, GetLastError());
    REFUSED(Alias, ERROR_FILE_NOT_FOUND);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the started package"), S_OK, S_OK);
    REFUSED(Forged, ERROR_CANT_ACCESS_FILE);
    CHECK_DEPLOYMENT(REMOVE(ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", "remove the other started package"), S_OK, S_OK);

    SetEnvironmentVariableW(L"PATH", OldPath);
    HeapFree(GetProcessHeap(), 0, OldPath);
    DeleteFileW(Forged);
    swprintf(Text, ARRAYSIZE(Text), L"%ls\\aliased.txt", LooseRoot);
    DeleteFileW(Text);
    swprintf(Text, ARRAYSIZE(Text), L"%ls\\%ls", LooseRoot, Copies[1]);
    DeleteFileW(Text);
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
}

#ifndef FSCTL_REQUEST_OPLOCK
#define FSCTL_REQUEST_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 144, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define OPLOCK_LEVEL_CACHE_READ 1
#define OPLOCK_LEVEL_CACHE_HANDLE 2
#define REQUEST_OPLOCK_INPUT_FLAG_REQUEST 1
#define REQUEST_OPLOCK_CURRENT_VERSION 1

typedef struct _REQUEST_OPLOCK_INPUT_BUFFER
{
    WORD StructureVersion;
    WORD StructureLength;
    DWORD RequestedOplockLevel;
    DWORD Flags;
} REQUEST_OPLOCK_INPUT_BUFFER;

typedef struct _REQUEST_OPLOCK_OUTPUT_BUFFER
{
    WORD StructureVersion;
    WORD StructureLength;
    DWORD OriginalOplockLevel;
    DWORD NewOplockLevel;
    DWORD Flags;
    ACCESS_MASK AccessMode;
    WORD ShareMode;
} REQUEST_OPLOCK_OUTPUT_BUFFER;
#endif

static DWORD WINAPI
RemoveInThread(
    _In_ void *Context)
{
    IPackageManager *Manager = Context;
    HRESULT hr, Detail;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove a package with a held file"), S_OK, S_OK);
    CoUninitialize();
    return 0;
}

static void
DeleteFolder(
    _In_ const WCHAR *Folder)
{
    WIN32_FIND_DATAW Data;
    WCHAR Path[MAX_PATH];
    HANDLE Find;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\*", Folder);
    Find = FindFirstFileW(Path, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Folder, Data.cFileName);
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
                continue;
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                DeleteFolder(Path);
            else
                DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Folder);
}

/* An update that cannot write a command name must not cost the user the data folder */
static void
TestLostData(
    _In_ IInspectable *Instance)
{
    WCHAR Common[MAX_PATH], Alias[MAX_PATH], Path[MAX_PATH];
    IPackageManager *Manager = NULL;
    HRESULT hr, Detail;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        goto Done;
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%", Common, ARRAYSIZE(Common));
    CHECK_DEPLOYMENT(REGISTER(L"alias", "package that loses its data folder"), S_OK, S_OK);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\Packages\\" LOOSE_FAMILY, Common);
    DeleteFolder(Path);
    ok(!DataFolderExists(), "The data folder is still there\n");

    swprintf(Alias, ARRAYSIZE(Alias), L"%ls\\Microsoft\\WindowsApps\\" LOOSE_FAMILY L"\\lntalias1.exe", Common);
    ok(DeleteFileW(Alias), "Deleting %ls failed, error %lu\n", Alias, GetLastError());
    ok(CreateDirectoryW(Alias, NULL), "Creating the folder %ls failed, error %lu\n", Alias, GetLastError());
    hr = REGISTER(L"alias2", "update without its command name");
    if (!is_reactos())
        skip("Windows 11 replaces the folder\n");
    else
        ok(FAILED(hr), "The update returned %#lx\n", hr);
    ok(DataFolderExists(), "The update left no data folder\n");
    RemoveDirectoryW(Alias);

    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove the update"), S_OK, S_OK);
    ok(!DataFolderExists(), "The data folder stayed\n");
    /* The removal finds the command names through the folder of the package, where this one was missing */
    swprintf(Alias, ARRAYSIZE(Alias), L"%ls\\Microsoft\\WindowsApps\\lntalias1.exe", Common);
    ok(DeleteFileW(Alias) || GetLastError() == ERROR_FILE_NOT_FOUND, "Deleting %ls failed, error %lu\n", Alias, GetLastError());
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
}

/* Another process, since calls to the service from one process can take turns */
static HANDLE
StartMeanwhile(VOID)
{
    WCHAR Path[MAX_PATH], CommandLine[3 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    BOOL Ret;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager meanwhile \"%ls\"", Path, LooseRoot);
    Ret = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "Starting the child failed, error %lu\n", GetLastError());
    if (!Ret)
        return NULL;
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

static void
RunMeanwhile(
    _In_ const char *Root)
{
    WCHAR Alias[MAX_PATH];

    MultiByteToWideChar(CP_ACP, 0, Root, -1, LooseRoot, ARRAYSIZE(LooseRoot));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WindowsApps\\" ALIAS_OTHER_FAMILY L"\\lntalias1.exe", Alias, ARRAYSIZE(Alias));
    CheckAliasRuns_(__LINE__, NULL, NULL, CountPrivileges(NULL), Alias, L"meanwhile", L"",
                    ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", L"aliasother", ALIAS_OTHER_FAMILY, 0);
}

/* The removal waits for a file while its user does not answer the break of an oplock. Other packages still start. */
static void
TestHeldFile(
    _In_ IInspectable *Instance)
{
    static const WCHAR *const Copies[] = { L"alias\\opening.exe", L"aliasother\\opening.exe" };
    REQUEST_OPLOCK_INPUT_BUFFER Input = { REQUEST_OPLOCK_CURRENT_VERSION, sizeof(Input),
                                          OPLOCK_LEVEL_CACHE_READ | OPLOCK_LEVEL_CACHE_HANDLE, REQUEST_OPLOCK_INPUT_FLAG_REQUEST };
    WCHAR Common[MAX_PATH], Data[MAX_PATH], Text[MAX_PATH], Program[MAX_PATH];
    REQUEST_OPLOCK_OUTPUT_BUFFER Output;
    IPackageManager *Manager = NULL;
    OVERLAPPED Broken = { 0 };
    HRESULT hr, Detail;
    HANDLE File, Thread, Child;
    DWORD Size;
    UINT Index;
    BOOL Ret;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        goto Done;
    GetModuleFileNameW(NULL, Text, ARRAYSIZE(Text));
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Program, ARRAYSIZE(Program), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(CopyFileW(Text, Program, TRUE), "Copying %ls failed, error %lu\n", Program, GetLastError());
    }
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%", Common, ARRAYSIZE(Common));
    swprintf(Data, ARRAYSIZE(Data), L"%ls\\Packages\\" LOOSE_FAMILY L"\\LocalState\\held.txt", Common);
    CHECK_DEPLOYMENT(REGISTER(L"alias", "package with a file to hold"), S_OK, S_OK);
    CHECK_DEPLOYMENT(REGISTER(L"aliasother", "package to start meanwhile"), S_OK, S_OK);

    Broken.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    File = CreateFileW(Data, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW,
                       FILE_FLAG_OVERLAPPED, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed, error %lu\n", Data, GetLastError());
    Ret = DeviceIoControl(File, FSCTL_REQUEST_OPLOCK, &Input, sizeof(Input), &Output, sizeof(Output), &Size, &Broken);
    ok(!Ret && GetLastError() == ERROR_IO_PENDING, "The oplock returned %d, error %lu\n", Ret, GetLastError());

    Thread = CreateThread(NULL, 0, RemoveInThread, Manager, 0, NULL);
    ok(WaitForSingleObject(Broken.hEvent, 60000) == WAIT_OBJECT_0, "The removal did not reach the file\n");
    Child = StartMeanwhile();
    ok(WaitForSingleObject(Child, 90000) == WAIT_OBJECT_0, "Another package did not start during the removal\n");
    ok(WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT, "The removal did not wait for the file\n");
    CloseHandle(File);
    Size = WaitForSingleObject(Thread, 60000);
    ok(Size == WAIT_OBJECT_0, "The removal did not end\n");
    /* The thread still uses the manager */
    if (Size != WAIT_OBJECT_0)
        return;
    winetest_wait_child_process(Child);
    CloseHandle(Child);
    CloseHandle(Thread);
    CloseHandle(Broken.hEvent);

    ok(!DataFolderExists(), "The data folder stayed\n");
    CHECK_DEPLOYMENT(REMOVE(ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", "remove the package started meanwhile"), S_OK, S_OK);
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Program, ARRAYSIZE(Program), L"%ls\\%ls", LooseRoot, Copies[Index]);
        DeleteFileW(Program);
    }
    swprintf(Text, ARRAYSIZE(Text), L"%ls\\aliased.txt", LooseRoot);
    DeleteFileW(Text);
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
}

static void
TestAssociations(
    _In_ IInspectable *Instance)
{
    static const WCHAR *const Copies[] = { L"opening\\opening.exe", L"opening2\\opening.exe" };
    WCHAR Test[MAX_PATH], Path[MAX_PATH], Document[MAX_PATH], Quoted[MAX_PATH + 2];
    WCHAR TypeId[MAX_PATH], ProtocolId[MAX_PATH], DroppedId[MAX_PATH], Text[MAX_PATH];
    IPackageManager *Manager = NULL;
    HRESULT hr, Detail;
    UINT Index, Count;

    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    if (!Manager || !MakeLooseRoot())
        goto Done;
    RemoveTestClasses();
    GetModuleFileNameW(NULL, Test, ARRAYSIZE(Test));
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(CopyFileW(Test, Path, FALSE), "Copying to %ls failed, error %lu\n", Path, GetLastError());
    }

    CHECK_DEPLOYMENT(REGISTER(L"systemtype", "reserved file type"), WIN32_HR(ERROR_INSTALL_REGISTRATION_FAILURE), APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"systemscheme", "reserved protocol"), WIN32_HR(ERROR_INSTALL_REGISTRATION_FAILURE), APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"badtype", "file type without a dot"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    CHECK_DEPLOYMENT(REGISTER(L"notype", "no file type"), APPX_E_INVALID_MANIFEST, XML_INCOMPLETE);
    CHECK_DEPLOYMENT(REGISTER(L"sametype", "file type used twice"), APPX_E_INVALID_MANIFEST, APPX_E_INVALID_MANIFEST);
    CHECK_DEPLOYMENT(REGISTER(L"badscheme", "protocol in upper case"), APPX_E_INVALID_MANIFEST, XML_PATTERN);
    ok(!FindTypeProgId(L".lntloose1", TypeId), "A refused package left %ls\n", TypeId);

    CHECK_DEPLOYMENT(REGISTER(L"opening", "package with associations"), S_OK, S_OK);
    Count = FindTypeProgId(L".lntloose1", TypeId);
    ok(Count == 1, "%u ProgIDs for the file type\n", Count);
    CheckProgId(TypeId, LOOSE_V1, FALSE);
    Count = FindTypeProgId(L".lntloose2", Text);
    ok(Count == 1 && !wcscmp(Text, TypeId), "%u ProgIDs for the other file type, %ls and %ls\n", Count, Text, TypeId);
    Count = FindProtocolProgId(L"lnt-loose1", ProtocolId);
    ok(Count == 1, "%u ProgIDs for the protocol\n", Count);
    CheckProgId(ProtocolId, LOOSE_V1, TRUE);
    Count = FindProtocolProgId(L"lnt-loose2", DroppedId);
    ok(Count == 1 && wcscmp(DroppedId, ProtocolId), "%u ProgIDs for the other protocol, %ls and %ls\n", Count, DroppedId, ProtocolId);
    ReadUserText(CLASSES_KEY L"lnt-loose1", NULL, Text);
    ok(!wcscmp(Text, L"URL:lnt-loose1"), "The protocol is named \"%ls\"\n", Text);

    swprintf(Document, ARRAYSIZE(Document), L"%ls\\a b.lntloose1", LooseRoot);
    WriteBytes(Document, "x", 1);
    swprintf(Quoted, ARRAYSIZE(Quoted), L"\"%ls\"", Document);
    CheckOpens(L"opening", Document, NULL, Quoted);
    CheckOpens(L"opening", L"a b.lntloose1", LooseRoot, Quoted);
    CheckOpens(L"opening", L"lnt-loose1:abc?d=%20e&f", NULL, L"/url \"lnt-loose1:abc?d=%20e&f\"");
    CheckOpens(L"opening", L"LNT-Loose1:Abc", NULL, L"/url \"lnt-loose1:Abc\"");
    CheckOpens(L"opening", L"lnt-loose1:a\" b", NULL, L"/url \"lnt-loose1:a\" b\"");

    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls", TypeId);
    RegDeleteTreeW(HKEY_CURRENT_USER, Path);
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLASSES_KEY L".lntloose1\\OpenWithProgids", TypeId);
    ok(!ClassExists(TypeId) && !FindTypeProgId(L".lntloose1", Text), "The class %ls could not be damaged\n", TypeId);
    swprintf(Path, ARRAYSIZE(Path), CLASSES_KEY L"%ls", ProtocolId);
    MakeKeyLoop(Path, L"Loop");
    MakeKeyLoop(PACKAGES_KEY, LINKED_VERSION);
    CHECK_DEPLOYMENT(REGISTER(L"opening", "associations again"), S_OK, S_OK);
    trace("Links left: %d in the class, %d among the packages\n", DeleteLink(Path, L"Loop"), DeleteLink(PACKAGES_KEY, LINKED_VERSION));
    Count = FindTypeProgId(L".lntloose1", Text);
    ok(Count == 1 && !wcscmp(Text, TypeId), "%u ProgIDs after registering again, %ls and %ls\n", Count, Text, TypeId);
    CheckProgId(TypeId, LOOSE_V1, FALSE);

    CHECK_DEPLOYMENT(REGISTER(L"opening2", "fewer associations"), S_OK, S_OK);
    Count = FindTypeProgId(L".lntloose1", Text);
    ok(Count == 1 && !wcscmp(Text, TypeId), "%u ProgIDs after the update, %ls and %ls\n", Count, Text, TypeId);
    CheckProgId(TypeId, LOOSE_V2, FALSE);
    Count = FindProtocolProgId(L"lnt-loose1", Text);
    ok(Count == 1 && !wcscmp(Text, ProtocolId), "%u ProgIDs after the update, %ls and %ls\n", Count, Text, ProtocolId);
    CheckProgId(ProtocolId, LOOSE_V2, TRUE);
    ok(!FindTypeProgId(L".lntloose2", Text), "The update kept %ls for the dropped file type\n", Text);
    ok(!FindProtocolProgId(L"lnt-loose2", Text), "The update kept %ls for the dropped protocol\n", Text);
    ok(!ClassExists(DroppedId), "The update kept the class %ls\n", DroppedId);
    CheckOpens(L"opening2", Document, NULL, Quoted);

    CHECK_DEPLOYMENT(REMOVE(LOOSE_V2, "remove the associations"), S_OK, S_OK);
    ok(!FindTypeProgId(L".lntloose1", Text), "The removal kept %ls for the file type\n", Text);
    ok(!FindProtocolProgId(L"lnt-loose1", Text), "The removal kept %ls for the protocol\n", Text);
    ok(!ClassExists(TypeId), "The removal kept the class %ls\n", TypeId);
    ok(!ClassExists(ProtocolId), "The removal kept the class %ls\n", ProtocolId);
    ok(ClassExists(L".lntloose1"), "The removal took the file type\n");
    ok(ClassExists(L"lnt-loose1"), "The removal took the protocol\n");

    DeleteFileW(Document);
    for (Index = 0; Index < ARRAYSIZE(Copies); Index++)
    {
        swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Copies[Index]);
        ok(DeleteFileW(Path), "Deleting %ls failed, error %lu\n", Path, GetLastError());
    }
    RemoveTestClasses();
    RemoveLooseRoot();

Done:
    if (Manager)
        IPackageManager_Release(Manager);
}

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

#define CROWD_SIZE 600
#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

typedef struct _CROWD
{
    const WCHAR *File;
    BOOL Launch;
    LONG Ended;
    LONG Refused;
    LONG Succeeded;
} CROWD;

void __RPC_FAR * __RPC_USER
midl_user_allocate(SIZE_T Length)
{
    return HeapAlloc(GetProcessHeap(), 0, Length);
}

void __RPC_USER
midl_user_free(void __RPC_FAR *Pointer)
{
    HeapFree(GetProcessHeap(), 0, Pointer);
}

/* Without the library of the system, whose calls take turns */
static DWORD WINAPI
CallInCrowd(
    _In_ PVOID Parameter)
{
    RPC_SECURITY_QOS Quality = { RPC_C_SECURITY_QOS_VERSION, RPC_C_QOS_CAPABILITIES_DEFAULT, RPC_C_QOS_IDENTITY_STATIC,
                                 RPC_C_IMP_LEVEL_IMPERSONATE };
    CROWD *Crowd = Parameter;
    handle_t Binding = NULL;
    volatile BOOL Answered = FALSE;
    WCHAR *Text = NULL;
    RPC_WSTR String;
    RPC_STATUS Status;
    LONG Detail;
    DWORD ProcessId;
    HRESULT hr;

    Status = RpcStringBindingComposeW(NULL, (RPC_WSTR)L"ncalrpc", NULL, (RPC_WSTR)L"AppXSvc", NULL, &String);
    if (Status == RPC_S_OK)
    {
        Status = RpcBindingFromStringBindingW(String, &Binding);
        RpcStringFreeW(&String);
    }
    if (Status == RPC_S_OK)
        Status = RpcBindingSetAuthInfoExW(Binding, NULL, RPC_C_AUTHN_LEVEL_NONE, RPC_C_AUTHN_NONE, NULL, RPC_C_AUTHZ_NONE, &Quality);
    hr = HRESULT_FROM_WIN32(Status);
    if (Status == RPC_S_OK)
    {
        RpcTryExcept
        {
            if (Crowd->Launch)
                hr = AppxRpcLaunch(Binding, LOOSE_FAMILY L"!App", NULL, L"", &ProcessId);
            else
                hr = AppxRpcAdd(Binding, Crowd->File, 0, &Detail, &Text);
            Answered = TRUE;
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            hr = HRESULT_FROM_WIN32(RpcExceptionCode());
        }
        RpcEndExcept
    }
    if (Text)
        midl_user_free(Text);
    if (Binding)
        RpcBindingFree(&Binding);
    /* RPC can give the same error without having reached the service, but as an exception */
    if (hr == WIN32_HR(RPC_S_SERVER_TOO_BUSY) && Answered)
        InterlockedIncrement(&Crowd->Refused);
    if (SUCCEEDED(hr))
        InterlockedIncrement(&Crowd->Succeeded);
    InterlockedIncrement(&Crowd->Ended);
    return 0;
}

static BOOL
WaitForFile(
    _In_ const WCHAR *Name,
    _In_ UINT Seconds)
{
    WCHAR Path[MAX_PATH];
    UINT Index;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Name);
    for (Index = 0; Index < Seconds * 10; Index++)
    {
        if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
            return TRUE;
        Sleep(100);
    }
    return FALSE;
}

static void
MakeSignalFile(
    _In_ const WCHAR *Name)
{
    WCHAR Path[MAX_PATH];

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", LooseRoot, Name);
    WriteBytes(Path, "", 0);
}

/* Runs as another account: holds the file that all its calls need until the first account is done */
static void
MakeCrowd(
    _In_ IInspectable *Instance,
    _In_ const char *Root,
    _In_ BOOL Launch)
{
    static HANDLE Threads[CROWD_SIZE];
    OVERLAPPED Broken = { 0 };
    CROWD Crowd = { NULL };
    HANDLE File;
    char LogPath[MAX_PATH];
    WCHAR Path[MAX_PATH];
    HRESULT hr, Detail;
    IPackageManager *Manager;
    DWORD Size;
    UINT Index;
    BOOL Ret;

    snprintf(LogPath, sizeof(LogPath), "%s\\other.txt", Root);
    ok(freopen(LogPath, "w", stdout) != NULL, "Redirecting the output to %s failed\n", LogPath);
    MultiByteToWideChar(CP_ACP, 0, Root, -1, LooseRoot, ARRAYSIZE(LooseRoot));
    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    swprintf(Path, ARRAYSIZE(Path), L"%ls\\launch\\app.exe", LooseRoot);
    Crowd.File = Path;
    Crowd.Launch = Launch;
    if (Launch)
        CHECK_DEPLOYMENT(REGISTER(L"launch", "package to start many times"), S_OK, S_OK);
    else /* Starts the service */
        ok(FAILED(REMOVE(LOOSE_V1, "remove a package that is not there")), "The removal succeeded\n");

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_OVERLAPPED, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Path, GetLastError());
    Broken.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Ret = DeviceIoControl(File, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &Size, &Broken);
    ok(!Ret && GetLastError() == ERROR_IO_PENDING, "The oplock returned %d, error %lu\n", Ret, GetLastError());

    for (Index = 0; Index < CROWD_SIZE; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, CallInCrowd, &Crowd, 0, NULL);
        ok(Threads[Index] != NULL, "Thread %u did not start, error %lu\n", Index, GetLastError());
    }
    ok(WaitForSingleObject(Broken.hEvent, 60000) == WAIT_OBJECT_0, "No call reached the file\n");
    /* Without a limit no call ends */
    for (Index = 0; Index < 900 && !InterlockedCompareExchange(&Crowd.Refused, 0, 0); Index++)
        Sleep(100);
    trace("%ld of %d calls ended before the file was released, %ld refused\n", Crowd.Ended, CROWD_SIZE, Crowd.Refused);
    MakeSignalFile(L"ready.txt");
    ok(WaitForFile(L"release.txt", 180), "The first account did not end\n");
    CloseHandle(File);

    for (Index = 0; Index < CROWD_SIZE; Index++)
    {
        ok(WaitForSingleObject(Threads[Index], 120000) == WAIT_OBJECT_0, "Call %u did not end\n", Index);
        CloseHandle(Threads[Index]);
    }
    ok(!Crowd.Succeeded, "%ld calls succeeded\n", Crowd.Succeeded);
    ok(Crowd.Refused > 0 && Crowd.Refused < CROWD_SIZE, "%ld calls were refused\n", Crowd.Refused);
    if (Launch)
        CHECK_DEPLOYMENT(REMOVE(LOOSE_V1, "remove the package started many times"), S_OK, S_OK);
    fflush(stdout);
}

static void
RunNeighbour(
    _In_ IInspectable *Instance,
    _In_ const char *Root)
{
    IPackageManager *Manager;
    HRESULT hr, Detail;

    MultiByteToWideChar(CP_ACP, 0, Root, -1, LooseRoot, ARRAYSIZE(LooseRoot));
    IInspectable_QueryInterface(Instance, &IID_IPackageManager, (void **)&Manager);
    CHECK_DEPLOYMENT(REGISTER(L"aliasother", "package beside many calls"), S_OK, S_OK);
    RunMeanwhile(Root);
    CHECK_DEPLOYMENT(REMOVE(ALIAS_OTHER L"_1.0.0.0_neutral__3m4fkjhr2ab88", "remove the package beside many calls"), S_OK, S_OK);
    IPackageManager_Release(Manager);
}

/* A user with many calls that wait must not keep other users from installing, starting and removing */
static void
TestCrowd(
    _In_ BOOL Launch)
{
    USER_INFO_1 User = { (WCHAR *)OTHER_ACCOUNT, (WCHAR *)OTHER_PASSWORD, 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL };
    static const WCHAR *const Files[] = { L"test.exe", L"launch\\app.exe", L"aliasother\\opening.exe", L"aliased.txt", L"ready.txt",
                                          L"release.txt", L"other.txt" };
    WCHAR Path[MAX_PATH], Copy[MAX_PATH], CommandLine[3 * MAX_PATH];
    PROCESS_INFORMATION Process, Neighbour;
    STARTUPINFOW Startup = { sizeof(Startup) };
    char Line[1024];
    DWORD Error, Start;
    UINT Index;
    FILE *Log;
    BOOL Ret;

    if (!MakeLooseRoot())
        return;
    Error = NetUserAdd(NULL, 1, (BYTE *)&User, NULL);
    ok(Error == NERR_Success, "NetUserAdd returned %lu\n", Error);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(Copy, ARRAYSIZE(Copy), L"%ls\\aliasother\\opening.exe", LooseRoot);
    ok(CopyFileW(Path, Copy, TRUE), "Copying %ls failed, error %lu\n", Copy, GetLastError());
    /* No program, so that no call succeeds in the end */
    swprintf(Copy, ARRAYSIZE(Copy), L"%ls\\launch\\app.exe", LooseRoot);
    WriteBytes(Copy, "nothing", 7);
    swprintf(Copy, ARRAYSIZE(Copy), L"%ls\\test.exe", LooseRoot);
    ok(CopyFileW(Path, Copy, FALSE), "Copying the test failed, error %lu\n", GetLastError());

    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager crowd \"%ls\" %d", Copy, LooseRoot, Launch);
    Ret = CreateProcessWithLogonW(OTHER_ACCOUNT, L".", OTHER_PASSWORD, LOGON_WITH_PROFILE, NULL, CommandLine, 0, NULL,
                                  LooseRoot, &Startup, &Process);
    ok(Ret, "CreateProcessWithLogonW failed, error %lu\n", GetLastError());
    if (Ret)
    {
        ok(WaitForFile(L"ready.txt", 180), "The other account is not ready\n");
        swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" PackageManager neighbour \"%ls\"", Path, LooseRoot);
        Start = GetTickCount();
        Ret = CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Neighbour);
        ok(Ret, "Starting the child failed, error %lu\n", GetLastError());
        if (Ret)
        {
            ok(WaitForSingleObject(Neighbour.hProcess, 60000) == WAIT_OBJECT_0, "The calls of another user keep this one waiting\n");
            trace("%s: this account waited %lu ms\n", Launch ? "launch" : "add", GetTickCount() - Start);
        }
        MakeSignalFile(L"release.txt");
        if (Ret)
        {
            winetest_wait_child_process(Neighbour.hProcess);
            CloseHandle(Neighbour.hThread);
            CloseHandle(Neighbour.hProcess);
        }
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    swprintf(Copy, ARRAYSIZE(Copy), L"%ls\\other.txt", LooseRoot);
    Log = _wfopen(Copy, L"r");
    ok(Log != NULL, "The other account left no output\n");
    if (Log)
    {
        while (fgets(Line, sizeof(Line), Log))
            printf("other account: %s", Line);
        fclose(Log);
    }
    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        swprintf(Copy, ARRAYSIZE(Copy), L"%ls\\%ls", LooseRoot, Files[Index]);
        DeleteFileW(Copy);
    }
    NetUserDel(NULL, OTHER_ACCOUNT);
    RemoveLooseRoot();
}

/* With UAC, the desktop runs with the token of the same user as a standard user */
static HANDLE
DesktopToken(VOID)
{
    TOKEN_ELEVATION_TYPE Type = TokenElevationTypeDefault;
    HANDLE Own, Process, Token, Copy = NULL;
    DWORD Size, ProcessId = 0;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Own))
    {
        GetTokenInformation(Own, TokenElevationType, &Type, sizeof(Type), &Size);
        CloseHandle(Own);
    }
    if (Type != TokenElevationTypeFull)
        return NULL;
    GetWindowThreadProcessId(GetShellWindow(), &ProcessId);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
    {
        trace("No desktop to take the token from, error %lu\n", GetLastError());
        return NULL;
    }
    if (OpenProcessToken(Process, TOKEN_DUPLICATE, &Token))
    {
        DuplicateTokenEx(Token, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
                         NULL, SecurityImpersonation, TokenPrimary, &Copy);
        CloseHandle(Token);
    }
    CloseHandle(Process);
    return Copy;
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

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(CommandLine, L"\"%s\" PackageManager user", Path);
    Limited = DesktopToken();
    if (Limited)
    {
        Startup.dwFlags = STARTF_USESTDHANDLES;
        Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        Ret = CreateProcessWithTokenW(Limited, 0, NULL, CommandLine, 0, NULL, NULL, &Startup, &Process);
        ok(Ret, "CreateProcessWithTokenW failed, error %lu\n", GetLastError());
        goto Started;
    }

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

    Ret = CreateProcessAsUserW(Limited, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessAsUserW failed, error %lu\n", GetLastError());

Started:
    CloseHandle(Limited);
    if (!Ret)
        return;
    ok(WaitForSingleObject(Process.hProcess, 600000) == WAIT_OBJECT_0, "The standard user did not end\n");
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
    if (Count > 3 && !strcmp(Arguments[2], "child"))
        ReportChild(Arguments[3], Count > 4 ? atoi(Arguments[4]) : 0);
    if (Count > 3 && !strcmp(Arguments[2], "aliased"))
        ReportAliased(Arguments[3], Count > 4 ? Arguments[4] : NULL);
    if (Count > 3 && !strcmp(Arguments[2], "meanwhile"))
    {
        RunMeanwhile(Arguments[3]);
        return;
    }
    if (Count > 2 && !strcmp(Arguments[2], "activate"))
        ActivateOnly();
    if (Count > 3 && !strcmp(Arguments[2], "waiting"))
    {
        HANDLE Never = CreateEventW(NULL, TRUE, FALSE, NULL);

        SetEvent(OpenEventA(EVENT_MODIFY_STATE, FALSE, Arguments[3]));
        WaitForSingleObject(Never, 60000);
        /* Not 1, which is what a terminated program returns */
        ExitProcess(2);
    }
    if (Count > 3 && !strcmp(Arguments[2], "opened"))
    {
        ReportOpened();
        return;
    }
    if (Count > 6 && !strcmp(Arguments[2], "launched"))
    {
        TestLaunched(Arguments);
        return;
    }
    OtherAccount = Count > 4 && (!strcmp(Arguments[2], "other") || !strcmp(Arguments[2], "crowd"));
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
        if (!strcmp(Arguments[2], "crowd"))
            MakeCrowd(Instance, Arguments[3], atoi(Arguments[4]));
        else
            TestOtherAccount(Instance, Arguments[3], Arguments[4]);
        IInspectable_Release(Instance);
    }
    else if (SUCCEEDED(hr) && Instance && Count > 3 && !strcmp(Arguments[2], "neighbour"))
    {
        RunNeighbour(Instance, Arguments[3]);
        IInspectable_Release(Instance);
        IActivationFactory_Release(Factory);
        RoUninitialize();
        return;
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
        TestLaunch(Instance);
        TestAssociations(Instance);
        TestAliases(Instance);
        TestAliasLaunch(Instance);
        TestHeldFile(Instance);
        TestLostData(Instance);
        if (!StandardUser && IsAdministrator())
        {
            TestTwoAccounts(Instance);
            /* Other systems do not have the interface of this service */
            if (is_reactos())
            {
                TestCrowd(FALSE);
                TestCrowd(TRUE);
            }
        }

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
