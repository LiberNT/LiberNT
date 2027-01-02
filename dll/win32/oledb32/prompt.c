/*
 * PROJECT:     LiberNT OLE DB core components
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data link dialogs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winreg.h"
#include "winuser.h"
#include "ole2.h"
#include "msdasc.h"
#include "oledberr.h"
#include "commctrl.h"
#include "commdlg.h"
#include "prsht.h"

#include "oledb_private.h"
#include "resource.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oledb);

#define DEFAULT_PROVIDER L"SQLOLEDB"
#define SECOND_PROVIDER L"MSDASQL"
#define PASSWORD_CHARACTER '*'

typedef struct
{
    CLSID Clsid;
    WCHAR *Name;
} PROVIDER_ENTRY;

typedef struct
{
    const DBPROPINFO *Info;
    GUID Set;
    VARIANT Value;
    VARIANT Original;
} LINK_PROPERTY;

typedef struct
{
    IPropertyPage *Page;
    IPersistPropertyBag *Persist;
    HWND Window;
    SIZE Size;
    BOOL Active;
    BOOL Failed;
} CUSTOM_PAGE;

typedef struct PAGE_HOST PAGE_HOST;

typedef struct
{
    HWND Parent;
    DWORD Options;
    const DBSOURCETYPE *Types;
    ULONG TypeCount;
    const WCHAR *Filter;

    PROVIDER_ENTRY *Providers;
    ULONG ProviderCount;

    IUnknown *Outer;
    IID Iid;
    IUnknown *Created;
    HRESULT Status;
    BOOL Applied;

    IUnknown *Existing;
    CLSID ExistingClsid;
    BOOL Loaded;
    CLSID Clsid;
    ULONG InfoCount;
    DBPROPINFOSET *InfoSets;
    WCHAR *Descriptions;
    LINK_PROPERTY *Properties;
    ULONG PropertyCount;
    BOOL BlankPassword;
    CUSTOM_PAGE Pages[2];
    PAGE_HOST *Host;
    BOOL Updating;
} DATA_LINK;

struct PAGE_HOST
{
    IPropertyPageSite IPropertyPageSite_iface;
    IPropertyBag IPropertyBag_iface;
    LONG References;
    DATA_LINK *Link;
};

typedef struct
{
    DBSTATUS Status;
    WCHAR Name[256];
} CATALOG_ROW;

static const GUID SchemaCatalogs = { 0xc8b52211, 0x5cf3, 0x11ce, { 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d } };

static const GUID ServicePropertyPages =
    { 0x51740c02, 0x7e8e, 0x11d2, { 0xa0, 0x2d, 0x00, 0xc0, 0x4f, 0xa3, 0x73, 0x48 } };

static const LONG AccessModes[] =
{
    DB_MODE_READ, DB_MODE_READWRITE, DB_MODE_SHARE_DENY_NONE, DB_MODE_SHARE_DENY_READ, DB_MODE_SHARE_DENY_WRITE,
    DB_MODE_SHARE_EXCLUSIVE, DB_MODE_WRITE
};

static const UINT AccessNames[] =
{
    IDS_PERM_READ, IDS_PERM_READWRITE, IDS_PERM_SHAREDENYNONE, IDS_PERM_SHAREDENYREAD, IDS_PERM_SHAREDENYWRITE,
    IDS_PERM_SHAREEXCLUSIVE, IDS_PERM_WRITE
};

static INT ShowMessage(HWND Window, UINT Id, HRESULT Status, UINT Type)
{
    WCHAR Title[128], Text[1024], *Position;
    IErrorInfo *Info;
    BSTR Description;

    LoadStringW(instance, (Type & MB_ICONMASK) == MB_ICONINFORMATION ? IDS_PROPSHEET_TITLE : IDS_PROVIDER_TITLE,
                Title, ARRAY_SIZE(Title));
    LoadStringW(instance, Id, Text, 256);
    if (FAILED(Status))
    {
        Description = NULL;
        if (GetErrorInfo(0, &Info) == S_OK)
        {
            IErrorInfo_GetDescription(Info, &Description);
            IErrorInfo_Release(Info);
        }
        Position = Text + wcslen(Text);
        if (Description && *Description)
            _snwprintf(Position, ARRAY_SIZE(Text) - (Position - Text) - 1, L"\n\n%s", Description);
        else
            _snwprintf(Position, ARRAY_SIZE(Text) - (Position - Text) - 1, L"\n\n0x%08lx", Status);
        Text[ARRAY_SIZE(Text) - 1] = UNICODE_NULL;
        SysFreeString(Description);
    }
    return MessageBoxW(Window, Text, Title, Type);
}

static WCHAR *GetWindowString(HWND Window)
{
    INT Length = GetWindowTextLengthW(Window);
    WCHAR *Text = calloc(Length + 1, sizeof(WCHAR));

    if (Text)
        GetWindowTextW(Window, Text, Length + 1);
    return Text;
}

static BOOL IsWanted(const DATA_LINK *Link, const WCHAR *ProgId, HKEY Key)
{
    const WCHAR *Filter;
    WCHAR Independent[256];
    LONG Size;
    ULONG i;

    for (i = 0; i < Link->TypeCount; i++)
    {
        if (Link->Types[i] == DBSOURCETYPE_DATASOURCE_TDP || Link->Types[i] == DBSOURCETYPE_DATASOURCE_MDP)
            break;
    }
    if (Link->TypeCount && i == Link->TypeCount)
        return FALSE;
    if (!Link->Filter)
        return TRUE;

    Size = sizeof(Independent);
    if (RegQueryValueW(Key, L"VersionIndependentProgID", Independent, &Size))
        *Independent = UNICODE_NULL;
    for (Filter = Link->Filter; *Filter; Filter += wcslen(Filter) + 1)
    {
        if (!_wcsicmp(Filter, ProgId) || !_wcsicmp(Filter, Independent))
            return TRUE;
    }
    return FALSE;
}

static HRESULT LoadProviders(DATA_LINK *Link)
{
    WCHAR Name[64], Description[256], ProgId[256];
    PROVIDER_ENTRY *Entry;
    HRESULT Status = S_OK;
    HKEY Classes, Key;
    DWORD Index;
    LONG Size;

    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, L"CLSID", 0, KEY_READ, &Classes))
        return DB_E_NOPROVIDERSREGISTERED;
    for (Index = 0; SUCCEEDED(Status); Index++)
    {
        DWORD Length = ARRAY_SIZE(Name);
        LONG Error = RegEnumKeyExW(Classes, Index, Name, &Length, NULL, NULL, NULL, NULL);

        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error)
            break;
        if (RegOpenKeyExW(Classes, Name, 0, KEY_READ, &Key))
            continue;
        Size = sizeof(Description);
        if (!RegQueryValueW(Key, L"OLE DB Provider", Description, &Size) && *Description)
        {
            Size = sizeof(ProgId);
            if (RegQueryValueW(Key, L"ProgID", ProgId, &Size))
                *ProgId = UNICODE_NULL;
            if (IsWanted(Link, ProgId, Key))
            {
                Entry = realloc(Link->Providers, (Link->ProviderCount + 1) * sizeof(*Entry));
                if (Entry)
                {
                    Link->Providers = Entry;
                    Entry += Link->ProviderCount;
                    Entry->Name = _wcsdup(Description);
                    if (Entry->Name && SUCCEEDED(CLSIDFromString(Name, &Entry->Clsid)))
                        Link->ProviderCount++;
                    else
                        free(Entry->Name);
                }
                else
                {
                    Status = E_OUTOFMEMORY;
                }
            }
        }
        RegCloseKey(Key);
    }
    RegCloseKey(Classes);
    if (SUCCEEDED(Status) && !Link->ProviderCount)
        Status = DB_E_NOPROVIDERSREGISTERED;
    return Status;
}

static void ReleaseCustomPages(DATA_LINK *Link);
static void LoadCustomPages(DATA_LINK *Link, IUnknown *Source);

static void UnloadProperties(DATA_LINK *Link)
{
    ULONG i;

    ReleaseCustomPages(Link);
    for (i = 0; i < Link->PropertyCount; i++)
    {
        VariantClear(&Link->Properties[i].Value);
        VariantClear(&Link->Properties[i].Original);
    }
    free(Link->Properties);
    Link->Properties = NULL;
    Link->PropertyCount = 0;
    free_property_info(Link->InfoCount, Link->InfoSets, Link->Descriptions);
    Link->InfoCount = 0;
    Link->InfoSets = NULL;
    Link->Descriptions = NULL;
    Link->BlankPassword = FALSE;
    Link->Loaded = FALSE;
}

static HRESULT LoadProperties(DATA_LINK *Link, REFCLSID Clsid)
{
    ULONG Count = 0, Total = 0, i, j;
    IDBProperties *Properties = NULL;
    DBPROPSET *Sets = NULL;
    const VARIANT *Value;
    HRESULT Status;

    if (Link->Loaded && IsEqualCLSID(&Link->Clsid, Clsid))
        return S_OK;
    UnloadProperties(Link);

    if (Link->Existing && IsEqualCLSID(&Link->ExistingClsid, Clsid))
        Status = IUnknown_QueryInterface(Link->Existing, &IID_IDBProperties, (void **)&Properties);
    else
        Status = create_db_instance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDBProperties, (IUnknown **)&Properties);
    if (FAILED(Status))
        return Status;

    Status = get_init_property_info(Properties, &Link->InfoCount, &Link->InfoSets, &Link->Descriptions);
    if (SUCCEEDED(Status))
        Status = get_property_values(Properties, Link->InfoCount, Link->InfoSets, &Count, &Sets);
    for (i = 0; SUCCEEDED(Status) && i < Link->InfoCount; i++)
        Total += Link->InfoSets[i].cPropertyInfos;
    if (SUCCEEDED(Status))
    {
        Link->Properties = calloc(Total + 1, sizeof(*Link->Properties));
        if (!Link->Properties)
            Status = E_OUTOFMEMORY;
    }
    for (i = 0; SUCCEEDED(Status) && i < Link->InfoCount; i++)
    {
        for (j = 0; j < Link->InfoSets[i].cPropertyInfos; j++)
        {
            const DBPROPINFO *Info = &Link->InfoSets[i].rgPropertyInfos[j];
            LINK_PROPERTY *Property;

            if (Info->dwFlags == DBPROPFLAGS_NOTSUPPORTED || !Info->pwszDescription)
                continue;
            Property = &Link->Properties[Link->PropertyCount++];
            Property->Info = Info;
            Property->Set = Link->InfoSets[i].guidPropertySet;
            Value = find_property_value(Count, Sets, &Property->Set, Info->dwPropertyID);
            if (!Value)
                continue;
            Status = VariantCopy(&Property->Value, (VARIANT *)Value);
            if (SUCCEEDED(Status))
                Status = VariantCopy(&Property->Original, (VARIANT *)Value);
            if (FAILED(Status))
                break;
        }
    }
    free_property_sets(Count, Sets);
    if (SUCCEEDED(Status))
        LoadCustomPages(Link, (IUnknown *)Properties);
    IDBProperties_Release(Properties);
    if (FAILED(Status))
    {
        UnloadProperties(Link);
        return Status;
    }
    Link->Clsid = *Clsid;
    Link->Loaded = TRUE;
    return S_OK;
}

static LINK_PROPERTY *FindProperty(const DATA_LINK *Link, DBPROPID Id)
{
    ULONG i;

    for (i = 0; i < Link->PropertyCount; i++)
    {
        if (Link->Properties[i].Info->dwPropertyID == Id && IsEqualGUID(&Link->Properties[i].Set, &DBPROPSET_DBINIT))
            return &Link->Properties[i];
    }
    return NULL;
}

static LINK_PROPERTY *FindDescription(const DATA_LINK *Link, const WCHAR *Name)
{
    ULONG i;

    for (i = 0; i < Link->PropertyCount; i++)
    {
        if (!_wcsicmp(Link->Properties[i].Info->pwszDescription, Name))
            return &Link->Properties[i];
    }
    return NULL;
}

static PAGE_HOST *HostFromSite(IPropertyPageSite *iface)
{
    return CONTAINING_RECORD(iface, PAGE_HOST, IPropertyPageSite_iface);
}

static PAGE_HOST *HostFromBag(IPropertyBag *iface)
{
    return CONTAINING_RECORD(iface, PAGE_HOST, IPropertyBag_iface);
}

static ULONG AddRefHost(PAGE_HOST *Host)
{
    return InterlockedIncrement(&Host->References);
}

static ULONG ReleaseHost(PAGE_HOST *Host)
{
    ULONG Count = InterlockedDecrement(&Host->References);

    if (!Count)
        free(Host);
    return Count;
}

static HRESULT WINAPI Site_QueryInterface(IPropertyPageSite *iface, REFIID riid, void **obj)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IPropertyPageSite))
    {
        *obj = NULL;
        return E_NOINTERFACE;
    }
    IPropertyPageSite_AddRef(iface);
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI Site_AddRef(IPropertyPageSite *iface)
{
    return AddRefHost(HostFromSite(iface));
}

static ULONG WINAPI Site_Release(IPropertyPageSite *iface)
{
    return ReleaseHost(HostFromSite(iface));
}

static HRESULT WINAPI Site_OnStatusChange(IPropertyPageSite *iface, DWORD flags)
{
    return E_FAIL;
}

static HRESULT WINAPI Site_GetLocaleID(IPropertyPageSite *iface, LCID *lcid)
{
    if (!lcid)
        return E_INVALIDARG;
    *lcid = GetUserDefaultLCID();
    return S_OK;
}

static HRESULT WINAPI Site_GetPageContainer(IPropertyPageSite *iface, IUnknown **container)
{
    if (container)
        *container = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Site_TranslateAccelerator(IPropertyPageSite *iface, MSG *message)
{
    return E_NOTIMPL;
}

static const IPropertyPageSiteVtbl SiteVtbl =
{
    Site_QueryInterface,
    Site_AddRef,
    Site_Release,
    Site_OnStatusChange,
    Site_GetLocaleID,
    Site_GetPageContainer,
    Site_TranslateAccelerator
};

static HRESULT WINAPI Bag_QueryInterface(IPropertyBag *iface, REFIID riid, void **obj)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IPropertyBag))
    {
        *obj = NULL;
        return E_NOINTERFACE;
    }
    IPropertyBag_AddRef(iface);
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI Bag_AddRef(IPropertyBag *iface)
{
    return AddRefHost(HostFromBag(iface));
}

static ULONG WINAPI Bag_Release(IPropertyBag *iface)
{
    return ReleaseHost(HostFromBag(iface));
}

static HRESULT WINAPI Bag_Read(IPropertyBag *iface, const WCHAR *name, VARIANT *value, IErrorLog *log)
{
    const DATA_LINK *Link = HostFromBag(iface)->Link;
    LINK_PROPERTY *Property;
    VARIANT Converted;
    HRESULT Status;

    if (!name || !value)
        return E_INVALIDARG;
    if (!Link)
        return E_UNEXPECTED;
    Property = FindDescription(Link, name);
    if (!Property)
        return E_INVALIDARG;
    VariantInit(&Converted);
    if (V_VT(value) == VT_EMPTY)
        Status = VariantCopy(&Converted, &Property->Value);
    else
        Status = VariantChangeType(&Converted, &Property->Value, 0, V_VT(value));
    if (SUCCEEDED(Status))
        *value = Converted;
    return Status;
}

static HRESULT WINAPI Bag_Write(IPropertyBag *iface, const WCHAR *name, VARIANT *value)
{
    const DATA_LINK *Link = HostFromBag(iface)->Link;
    LINK_PROPERTY *Property;
    VARIANT Converted;
    HRESULT Status;

    if (!name || !value)
        return E_INVALIDARG;
    if (!Link)
        return E_UNEXPECTED;
    Property = FindDescription(Link, name);
    if (!Property)
        return E_INVALIDARG;
    VariantInit(&Converted);
    Status = VariantChangeType(&Converted, value, 0, Property->Info->vtType);
    if (FAILED(Status))
        return Status;
    VariantClear(&Property->Value);
    Property->Value = Converted;
    return S_OK;
}

static const IPropertyBagVtbl BagVtbl =
{
    Bag_QueryInterface,
    Bag_AddRef,
    Bag_Release,
    Bag_Read,
    Bag_Write
};

static void LeaveCustomPage(CUSTOM_PAGE *Custom)
{
    if (Custom->Active)
        IPropertyPage_Deactivate(Custom->Page);
    Custom->Active = FALSE;
}

static void ReleaseCustomPages(DATA_LINK *Link)
{
    ULONG i;

    for (i = ARRAY_SIZE(Link->Pages); i-- > 0;)
    {
        CUSTOM_PAGE *Custom = &Link->Pages[i];

        if (Custom->Page)
        {
            LeaveCustomPage(Custom);
            IPropertyPage_SetPageSite(Custom->Page, NULL);
        }
        if (Custom->Persist)
            IPersistPropertyBag_Release(Custom->Persist);
        if (Custom->Page)
            IPropertyPage_Release(Custom->Page);
    }
    memset(Link->Pages, 0, sizeof(Link->Pages));
    if (Link->Host)
    {
        Link->Host->Link = NULL;
        ReleaseHost(Link->Host);
        Link->Host = NULL;
    }
}

static HRESULT CreateCustomPage(DATA_LINK *Link, REFCLSID Clsid, CUSTOM_PAGE *Custom)
{
    PROPPAGEINFO Info;
    HRESULT Status;

    Status = CoCreateInstance(Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IPropertyPage, (void **)&Custom->Page);
    if (FAILED(Status))
        return Status;
    Status = IPropertyPage_QueryInterface(Custom->Page, &IID_IPersistPropertyBag, (void **)&Custom->Persist);
    if (FAILED(Status))
        return Status;
    Status = IPropertyPage_SetPageSite(Custom->Page, &Link->Host->IPropertyPageSite_iface);
    if (FAILED(Status))
        return Status;
    memset(&Info, 0, sizeof(Info));
    Info.cb = sizeof(Info);
    if (SUCCEEDED(IPropertyPage_GetPageInfo(Custom->Page, &Info)))
    {
        Custom->Size = Info.size;
        CoTaskMemFree(Info.pszTitle);
        CoTaskMemFree(Info.pszDocString);
        CoTaskMemFree(Info.pszHelpFile);
    }
    return S_OK;
}

static void LoadCustomPages(DATA_LINK *Link, IUnknown *Source)
{
    ISpecifyPropertyPages *Specify = NULL;
    IServiceProvider *Services;
    CAUUID Classes = { 0, NULL };
    HRESULT Status;
    ULONG i;

    if (FAILED(IUnknown_QueryInterface(Source, &IID_IServiceProvider, (void **)&Services)))
        return;
    Status = IServiceProvider_QueryService(Services, &ServicePropertyPages, &IID_ISpecifyPropertyPages,
                                           (void **)&Specify);
    IServiceProvider_Release(Services);
    if (FAILED(Status) || !Specify)
        return;
    Status = ISpecifyPropertyPages_GetPages(Specify, &Classes);
    ISpecifyPropertyPages_Release(Specify);
    if (FAILED(Status))
        return;
    if (Classes.cElems == ARRAY_SIZE(Link->Pages))
    {
        Link->Host = calloc(1, sizeof(*Link->Host));
        if (Link->Host)
        {
            Link->Host->IPropertyPageSite_iface.lpVtbl = &SiteVtbl;
            Link->Host->IPropertyBag_iface.lpVtbl = &BagVtbl;
            Link->Host->References = 1;
            Link->Host->Link = Link;
        }
        else
        {
            Status = E_OUTOFMEMORY;
        }
        for (i = 0; SUCCEEDED(Status) && i < ARRAY_SIZE(Link->Pages); i++)
        {
            if (!IsEqualGUID(&Classes.pElems[i], &GUID_NULL))
                Status = CreateCustomPage(Link, &Classes.pElems[i], &Link->Pages[i]);
        }
        if (FAILED(Status))
        {
            WARN("cannot create the pages of the provider, hr %#lx\n", Status);
            ReleaseCustomPages(Link);
        }
    }
    CoTaskMemFree(Classes.pElems);
}

static void ShowControls(HWND Page, INT Command)
{
    HWND Control;

    for (Control = GetWindow(Page, GW_CHILD); Control; Control = GetWindow(Control, GW_HWNDNEXT))
        ShowWindow(Control, Command);
}

static BOOL ShowCustomPage(DATA_LINK *Link, HWND Page, CUSTOM_PAGE *Custom)
{
    HRESULT Status;
    RECT Area;

    if (Custom->Active)
        return TRUE;
    if (Custom->Page && !Custom->Failed)
    {
        Custom->Window = Page;
        ShowControls(Page, SW_HIDE);
        GetClientRect(Page, &Area);
        Status = IPropertyPage_Activate(Custom->Page, Page, &Area, FALSE);
        if (SUCCEEDED(Status))
        {
            Custom->Active = TRUE;
            Status = IPersistPropertyBag_Load(Custom->Persist, &Link->Host->IPropertyBag_iface, NULL);
        }
        if (SUCCEEDED(Status))
        {
            IPropertyPage_Show(Custom->Page, SW_SHOW);
            return TRUE;
        }
        WARN("cannot show the page of the provider, hr %#lx\n", Status);
        LeaveCustomPage(Custom);
        Custom->Failed = TRUE;
    }
    ShowControls(Page, SW_SHOWNA);
    return FALSE;
}

static BOOL ReadCustomPage(DATA_LINK *Link, CUSTOM_PAGE *Custom)
{
    HRESULT Status;

    if (!Custom->Page || Custom->Failed)
        return FALSE;
    if (Custom->Active && IPropertyPage_IsPageDirty(Custom->Page) == S_OK)
    {
        Status = IPersistPropertyBag_Save(Custom->Persist, &Link->Host->IPropertyBag_iface, FALSE, FALSE);
        if (FAILED(Status))
            WARN("the page of the provider was not saved, hr %#lx\n", Status);
    }
    LeaveCustomPage(Custom);
    return TRUE;
}

static BOOL IsInitProperty(const LINK_PROPERTY *Property, DBPROPID Id)
{
    return Property->Info->dwPropertyID == Id && IsEqualGUID(&Property->Set, &DBPROPSET_DBINIT);
}

static BOOL IsListed(const LINK_PROPERTY *Property)
{
    return !IsInitProperty(Property, DBPROP_INIT_HWND) && !IsInitProperty(Property, DBPROP_INIT_PROMPT) &&
           !IsInitProperty(Property, DBPROP_INIT_OLEDBSERVICES) && !IsInitProperty(Property, DBPROP_INIT_ASYNCH);
}

static BOOL SetText(DATA_LINK *Link, DBPROPID Id, const WCHAR *Text, BOOL KeepEmpty)
{
    LINK_PROPERTY *Property = FindProperty(Link, Id);

    if (!Property || Property->Info->vtType != VT_BSTR)
        return FALSE;
    VariantClear(&Property->Value);
    if (Text && (*Text || KeepEmpty))
    {
        V_BSTR(&Property->Value) = SysAllocString(Text);
        if (!V_BSTR(&Property->Value))
            return FALSE;
        V_VT(&Property->Value) = VT_BSTR;
    }
    return TRUE;
}

static void SetTextFromControl(DATA_LINK *Link, HWND Page, INT Control, DBPROPID Id)
{
    WCHAR *Text = GetWindowString(GetDlgItem(Page, Control));

    SetText(Link, Id, Text, FALSE);
    free(Text);
}

static const WCHAR *GetText(const DATA_LINK *Link, DBPROPID Id)
{
    const LINK_PROPERTY *Property = FindProperty(Link, Id);

    if (!Property || V_VT(&Property->Value) != VT_BSTR || !V_BSTR(&Property->Value))
        return L"";
    return V_BSTR(&Property->Value);
}

static void SetPersist(DATA_LINK *Link, BOOL Persist)
{
    LINK_PROPERTY *Property = FindProperty(Link, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO);

    if (!Property || Property->Info->vtType != VT_BOOL)
        return;
    V_VT(&Property->Value) = VT_BOOL;
    V_BOOL(&Property->Value) = Persist ? VARIANT_TRUE : VARIANT_FALSE;
}

static BOOL GetPersist(const DATA_LINK *Link)
{
    const LINK_PROPERTY *Property = FindProperty(Link, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO);

    return Property && V_VT(&Property->Value) == VT_BOOL && V_BOOL(&Property->Value);
}

static BOOL AcceptRejected(const DATA_LINK *Link, HWND Window, ULONG Count, const DBPROPSET *Sets, BOOL All, BOOL Test)
{
    WCHAR Title[128], Format[256], Names[1024] = L"", *Text;
    SIZE_T Used = 0, Length;
    ULONG i, j, k;
    INT Result;

    for (i = 0; i < Count; i++)
    {
        for (j = 0; j < Sets[i].cProperties; j++)
        {
            const DBPROP *Rejected = &Sets[i].rgProperties[j];

            if (Rejected->dwStatus == DBPROPSTATUS_OK)
                continue;
            for (k = 0; k < Link->PropertyCount; k++)
            {
                const LINK_PROPERTY *Property = &Link->Properties[k];

                if (Property->Info->dwPropertyID != Rejected->dwPropertyID ||
                    !IsEqualGUID(&Property->Set, &Sets[i].guidPropertySet) ||
                    (All && same_property_value(&Property->Value, &Property->Original)))
                {
                    continue;
                }
                Length = wcslen(Property->Info->pwszDescription);
                if (Used + Length + 3 > ARRAY_SIZE(Names))
                    break;
                wcscpy(Names + Used, L"\n\t");
                wcscpy(Names + Used + 2, Property->Info->pwszDescription);
                Used += Length + 2;
                break;
            }
        }
    }
    if (!Used)
        return TRUE;

    LoadStringW(instance, IDS_PROVIDER_TITLE, Title, ARRAY_SIZE(Title));
    LoadStringW(instance, Test ? IDS_LINK_REJECTED_TEST : IDS_LINK_REJECTED, Format, ARRAY_SIZE(Format));
    Length = wcslen(Format) + Used + 1;
    Text = malloc(Length * sizeof(WCHAR));
    if (!Text)
        return FALSE;
    _snwprintf(Text, Length, Format, Names);
    Result = MessageBoxW(Window, Text, Title, (Test ? MB_YESNO : MB_OKCANCEL) | MB_ICONEXCLAMATION);
    free(Text);
    return Result == IDOK || Result == IDYES;
}

static HRESULT StoreProperties(const DATA_LINK *Link, IUnknown *Source, HWND Window, BOOL All, BOOL Test)
{
    IDBProperties *Properties;
    HRESULT Status;
    DBPROPSET *Sets;
    ULONG Count, i;

    Status = IUnknown_QueryInterface(Source, &IID_IDBProperties, (void **)&Properties);
    if (FAILED(Status))
        return Status;
    Sets = CoTaskMemAlloc((Link->PropertyCount + 1) * sizeof(*Sets));
    if (!Sets)
        Status = E_OUTOFMEMORY;

    for (i = 0, Count = 0; SUCCEEDED(Status) && i < Link->PropertyCount; i++)
    {
        const LINK_PROPERTY *Property = &Link->Properties[i];
        DBPROPSET *Set;

        if (All ? V_VT(&Property->Value) == VT_EMPTY :
                  (same_property_value(&Property->Value, &Property->Original) &&
                   !IsInitProperty(Property, DBPROP_AUTH_PASSWORD)))
        {
            continue;
        }
        if (!(Property->Info->dwFlags & DBPROPFLAGS_WRITE))
            continue;
        if (!Count || !IsEqualGUID(&Sets[Count - 1].guidPropertySet, &Property->Set))
        {
            Set = &Sets[Count];
            Set->guidPropertySet = Property->Set;
            Set->cProperties = 0;
            Set->rgProperties = CoTaskMemAlloc(Link->PropertyCount * sizeof(DBPROP));
            if (!Set->rgProperties)
            {
                Status = E_OUTOFMEMORY;
                break;
            }
            Count++;
        }
        Set = &Sets[Count - 1];
        memset(&Set->rgProperties[Set->cProperties], 0, sizeof(DBPROP));
        Set->rgProperties[Set->cProperties].dwPropertyID = Property->Info->dwPropertyID;
        Status = VariantCopy(&Set->rgProperties[Set->cProperties++].vValue, (VARIANT *)&Property->Value);
    }
    if (SUCCEEDED(Status) && Count)
    {
        Status = IDBProperties_SetProperties(Properties, Count, Sets);
        if (Status == DB_S_ERRORSOCCURRED || Status == DB_E_ERRORSOCCURRED)
            Status = AcceptRejected(Link, Window, Count, Sets, All, Test) ? S_OK : DB_E_CANCELED;
    }
    free_property_sets(Sets ? Count : 0, Sets);
    IDBProperties_Release(Properties);
    return FAILED(Status) ? Status : S_OK;
}

static HRESULT ConnectLink(const DATA_LINK *Link, HWND Window, IDBInitialize **Source)
{
    HRESULT Status;
    HCURSOR Cursor;

    SetErrorInfo(0, NULL);
    Status = create_db_instance(&Link->Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDBInitialize, (IUnknown **)Source);
    if (FAILED(Status))
        return Status;
    Cursor = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
    Status = StoreProperties(Link, (IUnknown *)*Source, Window, TRUE, TRUE);
    if (SUCCEEDED(Status))
        Status = IDBInitialize_Initialize(*Source);
    SetCursor(Cursor);
    if (FAILED(Status))
    {
        IDBInitialize_Release(*Source);
        *Source = NULL;
    }
    return Status;
}

static DATA_LINK *GetLink(HWND Page)
{
    return (DATA_LINK *)GetWindowLongPtrW(Page, DWLP_USER);
}

static BOOL ApplyLink(DATA_LINK *Link, HWND Window)
{
    IUnknown *Created = NULL;
    HRESULT Status;
    ULONG i;

    if (Link->Applied)
        return TRUE;
    for (i = 0; i < ARRAY_SIZE(Link->Pages); i++)
    {
        const CUSTOM_PAGE *Custom = &Link->Pages[i];

        if (Custom->Window && !Custom->Failed && FAILED(IPropertyPage_Apply(Custom->Page)))
            return FALSE;
    }
    if (Link->Existing && IsEqualCLSID(&Link->Clsid, &Link->ExistingClsid))
    {
        Status = StoreProperties(Link, Link->Existing, Window, FALSE, FALSE);
    }
    else
    {
        Status = create_db_instance(&Link->Clsid, Link->Outer, CLSCTX_INPROC_SERVER, &Link->Iid, &Created);
        if (SUCCEEDED(Status))
            Status = StoreProperties(Link, Created, Window, TRUE, FALSE);
        if (FAILED(Status) && Created)
        {
            IUnknown_Release(Created);
            Created = NULL;
        }
    }
    if (Status == DB_E_CANCELED)
        return FALSE;
    Link->Created = Created;
    Link->Status = Status;
    Link->Applied = TRUE;
    return TRUE;
}

static void ShowConnection(HWND Page);
static void ShowAdvanced(HWND Page);

static INT_PTR ApplyPage(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    BOOL Applied = ApplyLink(Link, GetParent(Page));
    ULONG i;

    for (i = 0; !Applied && i < ARRAY_SIZE(Link->Pages); i++)
    {
        HWND Window = Link->Pages[i].Window;

        if (!Window || !IsWindowVisible(Window) || ShowCustomPage(Link, Window, &Link->Pages[i]))
            continue;
        if (i)
            ShowAdvanced(Window);
        else
            ShowConnection(Window);
    }
    SetWindowLongPtrW(Page, DWLP_MSGRESULT, Applied ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
    return TRUE;
}

static void SetPageLink(HWND Page, LPARAM Parameter)
{
    SetWindowLongPtrW(Page, DWLP_USER, ((const PROPSHEETPAGEW *)Parameter)->lParam);
}

static void AddColumn(HWND List, INT Index, UINT Id, INT Width)
{
    LVCOLUMNW Column;
    WCHAR Text[128];

    LoadStringW(instance, Id, Text, ARRAY_SIZE(Text));
    Column.mask = LVCF_WIDTH | LVCF_TEXT;
    Column.cx = Width;
    Column.pszText = Text;
    SendMessageW(List, LVM_INSERTCOLUMNW, Index, (LPARAM)&Column);
}

static INT AddListItem(HWND List, const WCHAR *Text, LPARAM Parameter)
{
    LVITEMW Item;

    memset(&Item, 0, sizeof(Item));
    Item.mask = LVIF_TEXT | LVIF_PARAM;
    Item.pszText = (WCHAR *)Text;
    Item.lParam = Parameter;
    return (INT)SendMessageW(List, LVM_INSERTITEMW, 0, (LPARAM)&Item);
}

static BOOL GetSelectedParameter(HWND List, LPARAM *Parameter)
{
    LVITEMW Item;

    memset(&Item, 0, sizeof(Item));
    Item.iItem = (INT)SendMessageW(List, LVM_GETNEXTITEM, -1, LVNI_SELECTED);
    Item.mask = LVIF_PARAM;
    if (Item.iItem < 0 || !SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item))
        return FALSE;
    *Parameter = Item.lParam;
    return TRUE;
}

static void SelectParameter(HWND List, LPARAM Parameter)
{
    LVFINDINFOW Find;
    LVITEMW Item;
    LRESULT Index;

    memset(&Find, 0, sizeof(Find));
    Find.flags = LVFI_PARAM;
    Find.lParam = Parameter;
    Index = SendMessageW(List, LVM_FINDITEMW, -1, (LPARAM)&Find);
    if (Index < 0)
        return;
    memset(&Item, 0, sizeof(Item));
    Item.state = Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    SendMessageW(List, LVM_SETITEMSTATE, Index, (LPARAM)&Item);
    SendMessageW(List, LVM_ENSUREVISIBLE, Index, FALSE);
}

static BOOL FindProvider(const DATA_LINK *Link, REFCLSID Clsid, ULONG *Index)
{
    for (*Index = 0; *Index < Link->ProviderCount; (*Index)++)
    {
        if (IsEqualCLSID(&Link->Providers[*Index].Clsid, Clsid))
            return TRUE;
    }
    return FALSE;
}

static BOOL FindDefaultProvider(const DATA_LINK *Link, ULONG *Index)
{
    CLSID Clsid;

    return (SUCCEEDED(CLSIDFromProgID(DEFAULT_PROVIDER, &Clsid)) && FindProvider(Link, &Clsid, Index)) ||
           (SUCCEEDED(CLSIDFromProgID(SECOND_PROVIDER, &Clsid)) && FindProvider(Link, &Clsid, Index));
}

static BOOL LeaveProviderPage(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    LPARAM Index;
    HRESULT Status;
    HWND Window = GetParent(Page);

    if (!GetSelectedParameter(GetDlgItem(Page, IDC_LINK_PROVIDERS), &Index))
    {
        ShowMessage(Window, IDS_PROVIDER_ERROR, S_OK, MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }
    Status = LoadProperties(Link, &Link->Providers[Index].Clsid);
    if (FAILED(Status))
    {
        WARN("cannot load the provider, hr %#lx\n", Status);
        ShowMessage(Window, IDS_PROVIDER_NOT_AVAIL, S_OK, MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }
    return TRUE;
}

static INT_PTR CALLBACK ProviderPageProc(HWND Page, UINT Message, WPARAM WParam, LPARAM LParam)
{
    DATA_LINK *Link;
    ULONG Index;
    HWND List;
    RECT Area;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetPageLink(Page, LParam);
            Link = GetLink(Page);
            List = GetDlgItem(Page, IDC_LINK_PROVIDERS);
            SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);
            GetClientRect(List, &Area);
            AddColumn(List, 0, IDS_COL_PROVIDER, Area.right - GetSystemMetrics(SM_CXVSCROLL));
            for (Index = 0; Index < Link->ProviderCount; Index++)
                AddListItem(List, Link->Providers[Index].Name, Index);
            if (Link->Loaded ? FindProvider(Link, &Link->Clsid, &Index) : FindDefaultProvider(Link, &Index))
                SelectParameter(List, Index);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDC_LINK_NEXT)
                PostMessageW(GetParent(Page), PSM_SETCURSEL, 1, 0);
            break;

        case WM_NOTIFY:
            switch (((const NMHDR *)LParam)->code)
            {
                case NM_DBLCLK:
                    PostMessageW(GetParent(Page), PSM_SETCURSEL, 1, 0);
                    break;
                case PSN_APPLY:
                    return ApplyPage(Page);
                case PSN_KILLACTIVE:
                    SetWindowLongPtrW(Page, DWLP_MSGRESULT, !LeaveProviderPage(Page));
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static void EnableControl(HWND Page, INT Control, BOOL Enable)
{
    EnableWindow(GetDlgItem(Page, Control), Enable);
}

static void UpdateConnectionControls(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    BOOL Integrated = IsDlgButtonChecked(Page, IDC_LINK_INTEGRATED) == BST_CHECKED;
    BOOL Blank = IsDlgButtonChecked(Page, IDC_LINK_BLANK) == BST_CHECKED;
    BOOL Password = FindProperty(Link, DBPROP_AUTH_PASSWORD) != NULL;
    BOOL User = FindProperty(Link, DBPROP_AUTH_USERID) != NULL;

    EnableControl(Page, IDC_LINK_SOURCE_LABEL, FindProperty(Link, DBPROP_INIT_DATASOURCE) != NULL);
    EnableControl(Page, IDC_LINK_SOURCE, FindProperty(Link, DBPROP_INIT_DATASOURCE) != NULL);
    EnableControl(Page, IDC_LINK_LOCATION_LABEL, FindProperty(Link, DBPROP_INIT_LOCATION) != NULL);
    EnableControl(Page, IDC_LINK_LOCATION, FindProperty(Link, DBPROP_INIT_LOCATION) != NULL);
    EnableControl(Page, IDC_LINK_INTEGRATED, FindProperty(Link, DBPROP_AUTH_INTEGRATED) != NULL);
    EnableControl(Page, IDC_LINK_SPECIFIC, User || Password);
    EnableControl(Page, IDC_LINK_USER_LABEL, !Integrated && User);
    EnableControl(Page, IDC_LINK_USER, !Integrated && User);
    EnableControl(Page, IDC_LINK_PASSWORD_LABEL, !Integrated && !Blank && Password);
    EnableControl(Page, IDC_LINK_PASSWORD, !Integrated && !Blank && Password);
    EnableControl(Page, IDC_LINK_BLANK, !Integrated && Password);
    EnableControl(Page, IDC_LINK_SAVE, !Integrated && Password &&
                  !(Link->Options & DBPROMPTOPTIONS_DISABLESAVEPASSWORD) &&
                  FindProperty(Link, DBPROP_AUTH_PERSIST_SENSITIVE_AUTHINFO) != NULL);
    EnableControl(Page, IDC_LINK_CATALOG_LABEL, FindProperty(Link, DBPROP_INIT_CATALOG) != NULL);
    EnableControl(Page, IDC_LINK_CATALOG, FindProperty(Link, DBPROP_INIT_CATALOG) != NULL);
}

static void ShowConnection(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    BOOL Integrated = *GetText(Link, DBPROP_AUTH_INTEGRATED) != UNICODE_NULL;

    Link->Updating = TRUE;
    SetDlgItemTextW(Page, IDC_LINK_SOURCE, GetText(Link, DBPROP_INIT_DATASOURCE));
    SetDlgItemTextW(Page, IDC_LINK_LOCATION, GetText(Link, DBPROP_INIT_LOCATION));
    SetDlgItemTextW(Page, IDC_LINK_USER, GetText(Link, DBPROP_AUTH_USERID));
    SetDlgItemTextW(Page, IDC_LINK_PASSWORD, GetText(Link, DBPROP_AUTH_PASSWORD));
    SetDlgItemTextW(Page, IDC_LINK_CATALOG, GetText(Link, DBPROP_INIT_CATALOG));
    CheckRadioButton(Page, IDC_LINK_SPECIFIC, IDC_LINK_INTEGRATED,
                     Integrated ? IDC_LINK_INTEGRATED : IDC_LINK_SPECIFIC);
    CheckDlgButton(Page, IDC_LINK_BLANK, Link->BlankPassword ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Page, IDC_LINK_SAVE, GetPersist(Link) ? BST_CHECKED : BST_UNCHECKED);
    UpdateConnectionControls(Page);
    Link->Updating = FALSE;
}

static void ReadConnection(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    BOOL Integrated = IsDlgButtonChecked(Page, IDC_LINK_INTEGRATED) == BST_CHECKED;

    Link->BlankPassword = IsDlgButtonChecked(Page, IDC_LINK_BLANK) == BST_CHECKED;
    SetTextFromControl(Link, Page, IDC_LINK_SOURCE, DBPROP_INIT_DATASOURCE);
    SetTextFromControl(Link, Page, IDC_LINK_LOCATION, DBPROP_INIT_LOCATION);
    SetTextFromControl(Link, Page, IDC_LINK_USER, DBPROP_AUTH_USERID);
    if (Link->BlankPassword)
        SetText(Link, DBPROP_AUTH_PASSWORD, L"", TRUE);
    else
        SetTextFromControl(Link, Page, IDC_LINK_PASSWORD, DBPROP_AUTH_PASSWORD);
    SetTextFromControl(Link, Page, IDC_LINK_CATALOG, DBPROP_INIT_CATALOG);
    if (Integrated != (*GetText(Link, DBPROP_AUTH_INTEGRATED) != UNICODE_NULL))
        SetText(Link, DBPROP_AUTH_INTEGRATED, Integrated ? L"SSPI" : NULL, FALSE);
    SetPersist(Link, IsDlgButtonChecked(Page, IDC_LINK_SAVE) == BST_CHECKED);
}

static HRESULT CheckSession(IDBInitialize *Source)
{
    IDBCreateSession *Create;
    IUnknown *Session = NULL;
    HRESULT Status;

    Status = IDBInitialize_QueryInterface(Source, &IID_IDBCreateSession, (void **)&Create);
    if (FAILED(Status))
        return Status;
    Status = IDBCreateSession_CreateSession(Create, NULL, &IID_IUnknown, &Session);
    if (SUCCEEDED(Status) && Session)
        IUnknown_Release(Session);
    IDBCreateSession_Release(Create);
    return Status;
}

static void TestConnection(HWND Page)
{
    HWND Window = GetParent(Page);
    IDBInitialize *Source = NULL;
    IErrorInfo *Error = NULL;
    HRESULT Status;

    ReadConnection(Page);
    Status = ConnectLink(GetLink(Page), Window, &Source);
    if (Status == DB_E_CANCELED)
        return;
    if (SUCCEEDED(Status))
    {
        Status = CheckSession(Source);
        GetErrorInfo(0, &Error);
        IDBInitialize_Uninitialize(Source);
        IDBInitialize_Release(Source);
        SetErrorInfo(0, Error);
        if (Error)
            IErrorInfo_Release(Error);
    }
    if (FAILED(Status))
        ShowMessage(Window, IDS_LINK_TEST_FAILED, Status, MB_OK | MB_ICONEXCLAMATION);
    else
        ShowMessage(Window, IDS_LINK_TEST_SUCCEEDED, S_OK, MB_OK | MB_ICONINFORMATION);
}

static HRESULT AddCatalogs(HWND Combo, IRowset *Rowset)
{
    DBBINDING Binding;
    IAccessor *Accessor;
    HACCESSOR Handle;
    HROW Row, *Rows = &Row;
    DBCOUNTITEM Count;
    HRESULT Status;
    CATALOG_ROW Data;

    memset(&Binding, 0, sizeof(Binding));
    Binding.iOrdinal = 1;
    Binding.obValue = FIELD_OFFSET(CATALOG_ROW, Name);
    Binding.obStatus = FIELD_OFFSET(CATALOG_ROW, Status);
    Binding.dwPart = DBPART_VALUE | DBPART_STATUS;
    Binding.cbMaxLen = sizeof(Data.Name);
    Binding.wType = DBTYPE_WSTR;

    Status = IRowset_QueryInterface(Rowset, &IID_IAccessor, (void **)&Accessor);
    if (FAILED(Status))
        return Status;
    Status = IAccessor_CreateAccessor(Accessor, DBACCESSOR_ROWDATA, 1, &Binding, 0, &Handle, NULL);
    if (SUCCEEDED(Status))
    {
        while ((Status = IRowset_GetNextRows(Rowset, DB_NULL_HCHAPTER, 0, 1, &Count, &Rows)) == S_OK && Count)
        {
            if (SUCCEEDED(IRowset_GetData(Rowset, Row, Handle, &Data)) && Data.Status == DBSTATUS_S_OK)
                SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Data.Name);
            IRowset_ReleaseRows(Rowset, 1, &Row, NULL, NULL, NULL);
        }
        IAccessor_ReleaseAccessor(Accessor, Handle, NULL);
    }
    IAccessor_Release(Accessor);
    return Status;
}

static HRESULT ListCatalogs(HWND Combo, IDBInitialize *Source)
{
    IDBSchemaRowset *Schema = NULL;
    IDBCreateSession *Create;
    IRowset *Rowset = NULL;
    HRESULT Status;

    Status = IDBInitialize_QueryInterface(Source, &IID_IDBCreateSession, (void **)&Create);
    if (FAILED(Status))
        return Status;
    Status = IDBCreateSession_CreateSession(Create, NULL, &IID_IDBSchemaRowset, (IUnknown **)&Schema);
    IDBCreateSession_Release(Create);
    if (FAILED(Status))
        return Status;
    Status = IDBSchemaRowset_GetRowset(Schema, NULL, &SchemaCatalogs, 0, NULL, &IID_IRowset, 0, NULL,
                                       (IUnknown **)&Rowset);
    IDBSchemaRowset_Release(Schema);
    if (SUCCEEDED(Status) && Rowset)
    {
        Status = AddCatalogs(Combo, Rowset);
        IRowset_Release(Rowset);
    }
    return Status;
}

static void FillCatalogs(HWND Page)
{
    HWND Combo = GetDlgItem(Page, IDC_LINK_CATALOG);
    WCHAR *Current = GetWindowString(Combo);
    IDBInitialize *Source = NULL;
    HRESULT Status;

    ReadConnection(Page);
    SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
    SetText(GetLink(Page), DBPROP_INIT_CATALOG, NULL, FALSE);
    Status = ConnectLink(GetLink(Page), GetParent(Page), &Source);
    if (SUCCEEDED(Status))
    {
        IErrorInfo *Error = NULL;

        Status = ListCatalogs(Combo, Source);
        GetErrorInfo(0, &Error);
        IDBInitialize_Uninitialize(Source);
        IDBInitialize_Release(Source);
        SetErrorInfo(0, Error);
        if (Error)
            IErrorInfo_Release(Error);
    }
    SetWindowTextW(Combo, Current ? Current : L"");
    SetText(GetLink(Page), DBPROP_INIT_CATALOG, Current, FALSE);
    free(Current);
    if (FAILED(Status) && Status != DB_E_CANCELED)
        ShowMessage(GetParent(Page), IDS_LINK_CATALOGS_FAILED, Status, MB_OK | MB_ICONEXCLAMATION);
}

static INT_PTR CALLBACK ConnectionPageProc(HWND Page, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_INITDIALOG:
            SetPageLink(Page, LParam);
            SendDlgItemMessageW(Page, IDC_LINK_CATALOG, CB_SETEXTENDEDUI, TRUE, 0);
            ShowConnection(Page);
            return TRUE;

        case WM_DESTROY:
            if (GetLink(Page))
                LeaveCustomPage(&GetLink(Page)->Pages[0]);
            break;

        case WM_COMMAND:
            if (!GetLink(Page) || GetLink(Page)->Updating)
                break;
            switch (LOWORD(WParam))
            {
                case IDC_LINK_INTEGRATED:
                case IDC_LINK_SPECIFIC:
                case IDC_LINK_BLANK:
                    if (HIWORD(WParam) == BN_CLICKED)
                        UpdateConnectionControls(Page);
                    break;
                case IDC_LINK_TEST:
                    TestConnection(Page);
                    break;
                case IDC_LINK_CATALOG:
                    if (HIWORD(WParam) == CBN_DROPDOWN)
                        FillCatalogs(Page);
                    break;
            }
            break;

        case WM_NOTIFY:
            switch (((const NMHDR *)LParam)->code)
            {
                case PSN_SETACTIVE:
                    if (!ShowCustomPage(GetLink(Page), Page, &GetLink(Page)->Pages[0]))
                        ShowConnection(Page);
                    break;
                case PSN_APPLY:
                    return ApplyPage(Page);
                case PSN_KILLACTIVE:
                    if (!ReadCustomPage(GetLink(Page), &GetLink(Page)->Pages[0]))
                        ReadConnection(Page);
                    SetWindowLongPtrW(Page, DWLP_MSGRESULT, FALSE);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static void FillNamedCombo(DATA_LINK *Link, HWND Page, INT Control, INT Label, DBPROPID Id)
{
    const LINK_PROPERTY *Property = FindProperty(Link, Id);
    HWND Combo = GetDlgItem(Page, Control);
    const WCHAR *Name, *Selected = NULL;
    LRESULT Item;
    ULONG i;
    LONG Value;

    SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
    EnableWindow(Combo, Property != NULL);
    EnableControl(Page, Label, Property != NULL);
    if (!Property)
        return;
    for (i = 0; get_property_value_name(Id, i, &Name, &Value); i++)
    {
        Item = SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Name);
        SendMessageW(Combo, CB_SETITEMDATA, Item, Value);
        if (V_VT(&Property->Value) == VT_I4 && V_I4(&Property->Value) == Value)
            Selected = Name;
    }
    if (Selected)
        SendMessageW(Combo, CB_SETCURSEL, SendMessageW(Combo, CB_FINDSTRINGEXACT, -1, (LPARAM)Selected), 0);
}

static void ReadNamedCombo(DATA_LINK *Link, HWND Page, INT Control, DBPROPID Id)
{
    LINK_PROPERTY *Property = FindProperty(Link, Id);
    HWND Combo = GetDlgItem(Page, Control);
    LRESULT Item = SendMessageW(Combo, CB_GETCURSEL, 0, 0);

    if (!Property || Item == CB_ERR)
        return;
    VariantClear(&Property->Value);
    V_VT(&Property->Value) = VT_I4;
    V_I4(&Property->Value) = (LONG)SendMessageW(Combo, CB_GETITEMDATA, Item, 0);
}

static void FillAccessList(HWND List, const LINK_PROPERTY *Property)
{
    LONG Value = Property && V_VT(&Property->Value) == VT_I4 ? V_I4(&Property->Value) : 0;
    WCHAR Text[128];
    RECT Area;
    ULONG i;

    if (!SendMessageW(List, LVM_GETITEMCOUNT, 0, 0))
    {
        SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_CHECKBOXES);
        GetClientRect(List, &Area);
        AddColumn(List, 0, IDS_COL_NAME, Area.right - GetSystemMetrics(SM_CXVSCROLL));
    }
    SendMessageW(List, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < ARRAY_SIZE(AccessModes); i++)
    {
        BOOL Checked = (Value & AccessModes[i]) == AccessModes[i];
        LVITEMW Item;
        INT Index;

        if (AccessModes[i] == DB_MODE_SHARE_EXCLUSIVE ||
            ((AccessModes[i] == DB_MODE_READ || AccessModes[i] == DB_MODE_WRITE) &&
             (Value & DB_MODE_READWRITE) == DB_MODE_READWRITE))
        {
            Checked = FALSE;
        }
        LoadStringW(instance, AccessNames[i], Text, ARRAY_SIZE(Text));
        Index = AddListItem(List, Text, AccessModes[i]);
        Item.stateMask = LVIS_STATEIMAGEMASK;
        Item.state = INDEXTOSTATEIMAGEMASK(Checked ? 2 : 1);
        SendMessageW(List, LVM_SETITEMSTATE, Index, (LPARAM)&Item);
    }
}

static void ReadAccessList(HWND List, LINK_PROPERTY *Property)
{
    INT Count = (INT)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), i;
    LONG Value = 0, Known = 0;

    for (i = 0; i < Count; i++)
    {
        LVITEMW Item;

        memset(&Item, 0, sizeof(Item));
        Item.mask = LVIF_PARAM | LVIF_STATE;
        Item.iItem = i;
        Item.stateMask = LVIS_STATEIMAGEMASK;
        if (!SendMessageW(List, LVM_GETITEMW, 0, (LPARAM)&Item))
            continue;
        Known |= (LONG)Item.lParam;
        if (Item.state == INDEXTOSTATEIMAGEMASK(2))
            Value |= (LONG)Item.lParam;
    }
    if (Value == (V_VT(&Property->Value) == VT_I4 ? V_I4(&Property->Value) & Known : 0))
        return;
    VariantClear(&Property->Value);
    if (Value)
    {
        V_VT(&Property->Value) = VT_I4;
        V_I4(&Property->Value) = Value;
    }
}

static void ShowAdvanced(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    const LINK_PROPERTY *Timeout = FindProperty(Link, DBPROP_INIT_TIMEOUT);
    const LINK_PROPERTY *Mode = FindProperty(Link, DBPROP_INIT_MODE);
    HWND List = GetDlgItem(Page, IDC_LINK_ACCESS);

    FillNamedCombo(Link, Page, IDC_LINK_LEVEL, IDC_LINK_LEVEL_LABEL, DBPROP_INIT_IMPERSONATION_LEVEL);
    FillNamedCombo(Link, Page, IDC_LINK_PROTECTION, IDC_LINK_PROTECTION_LABEL, DBPROP_INIT_PROTECTION_LEVEL);

    EnableControl(Page, IDC_LINK_TIMEOUT, Timeout != NULL);
    if (Timeout && V_VT(&Timeout->Value) == VT_I4)
        SetDlgItemInt(Page, IDC_LINK_TIMEOUT, V_I4(&Timeout->Value), FALSE);
    else
        SetDlgItemTextW(Page, IDC_LINK_TIMEOUT, L"");

    EnableWindow(List, Mode != NULL);
    FillAccessList(List, Mode);
}

static void ReadAdvanced(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    LINK_PROPERTY *Timeout = FindProperty(Link, DBPROP_INIT_TIMEOUT);
    LINK_PROPERTY *Mode = FindProperty(Link, DBPROP_INIT_MODE);
    BOOL Valid;
    UINT Seconds;

    ReadNamedCombo(Link, Page, IDC_LINK_LEVEL, DBPROP_INIT_IMPERSONATION_LEVEL);
    ReadNamedCombo(Link, Page, IDC_LINK_PROTECTION, DBPROP_INIT_PROTECTION_LEVEL);

    if (Timeout)
    {
        Seconds = GetDlgItemInt(Page, IDC_LINK_TIMEOUT, &Valid, FALSE);
        VariantClear(&Timeout->Value);
        if (Valid)
        {
            V_VT(&Timeout->Value) = VT_I4;
            V_I4(&Timeout->Value) = (LONG)Seconds;
        }
    }

    if (Mode)
        ReadAccessList(GetDlgItem(Page, IDC_LINK_ACCESS), Mode);
}

static INT_PTR CALLBACK AdvancedPageProc(HWND Page, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_INITDIALOG:
            SetPageLink(Page, LParam);
            SendDlgItemMessageW(Page, IDC_LINK_TIMEOUT, EM_LIMITTEXT, 9, 0);
            ShowAdvanced(Page);
            return TRUE;

        case WM_DESTROY:
            if (GetLink(Page))
                LeaveCustomPage(&GetLink(Page)->Pages[1]);
            break;

        case WM_NOTIFY:
            switch (((const NMHDR *)LParam)->code)
            {
                case PSN_SETACTIVE:
                    if (!ShowCustomPage(GetLink(Page), Page, &GetLink(Page)->Pages[1]))
                        ShowAdvanced(Page);
                    break;
                case PSN_APPLY:
                    return ApplyPage(Page);
                case PSN_KILLACTIVE:
                    if (!ReadCustomPage(GetLink(Page), &GetLink(Page)->Pages[1]))
                        ReadAdvanced(Page);
                    SetWindowLongPtrW(Page, DWLP_MSGRESULT, FALSE);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static WCHAR *FormatProperty(const LINK_PROPERTY *Property)
{
    WCHAR *Text = NULL, *Position;

    if (V_VT(&Property->Value) == VT_EMPTY)
        return NULL;
    if (FAILED(format_property_value(IsEqualGUID(&Property->Set, &DBPROPSET_DBINIT), Property->Info->dwPropertyID,
                                     &Property->Value, &Text)))
    {
        return NULL;
    }
    if (IsInitProperty(Property, DBPROP_AUTH_PASSWORD))
    {
        for (Position = Text; *Position; Position++)
            *Position = PASSWORD_CHARACTER;
    }
    return Text;
}

static void ShowAll(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    HWND List = GetDlgItem(Page, IDC_LINK_PROPERTIES);
    LPARAM Selected;
    ULONG i;

    if (!GetSelectedParameter(List, &Selected))
        Selected = -1;
    SendMessageW(List, WM_SETREDRAW, FALSE, 0);
    SendMessageW(List, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < Link->PropertyCount; i++)
    {
        LVITEMW Item;
        WCHAR *Text;
        INT Index;

        if (!IsListed(&Link->Properties[i]))
            continue;
        Index = AddListItem(List, Link->Properties[i].Info->pwszDescription, i);
        Text = FormatProperty(&Link->Properties[i]);
        Item.iSubItem = 1;
        Item.pszText = Text ? Text : L"";
        SendMessageW(List, LVM_SETITEMTEXTW, Index, (LPARAM)&Item);
        CoTaskMemFree(Text);
    }
    if (Selected == -1)
    {
        LVITEMW Item;

        Item.state = Item.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(List, LVM_SETITEMSTATE, 0, (LPARAM)&Item);
    }
    else
    {
        SelectParameter(List, Selected);
    }
    SendMessageW(List, WM_SETREDRAW, TRUE, 0);
    EnableControl(Page, IDC_LINK_EDIT, SendMessageW(List, LVM_GETITEMCOUNT, 0, 0) != 0);
}

static UINT GetValueTemplate(const LINK_PROPERTY *Property)
{
    const WCHAR *Name;
    LONG Value;

    if (IsInitProperty(Property, DBPROP_INIT_MODE))
        return IDD_LINK_VALUE_ACCESS;
    if (Property->Info->vtType == VT_BOOL ||
        (IsEqualGUID(&Property->Set, &DBPROPSET_DBINIT) &&
         get_property_value_name(Property->Info->dwPropertyID, 0, &Name, &Value)))
    {
        return IDD_LINK_VALUE_LIST;
    }
    return IDD_LINK_VALUE_TEXT;
}

static void InitializeValueDialog(HWND Dialog, const LINK_PROPERTY *Property)
{
    HWND Control = GetDlgItem(Dialog, IDC_VALUE);
    WCHAR *Text = NULL;
    const WCHAR *Name;
    LONG Value;
    ULONG i;

    SetDlgItemTextW(Dialog, IDC_VALUE_NAME, Property->Info->pwszDescription);
    if (V_VT(&Property->Value) != VT_EMPTY)
    {
        format_property_value(IsEqualGUID(&Property->Set, &DBPROPSET_DBINIT), Property->Info->dwPropertyID,
                              &Property->Value, &Text);
    }
    switch (GetValueTemplate(Property))
    {
        case IDD_LINK_VALUE_ACCESS:
            FillAccessList(Control, Property);
            break;

        case IDD_LINK_VALUE_LIST:
            if (Property->Info->vtType == VT_BOOL)
            {
                SendMessageW(Control, CB_ADDSTRING, 0, (LPARAM)L"True");
                SendMessageW(Control, CB_ADDSTRING, 0, (LPARAM)L"False");
            }
            else
            {
                for (i = 0; get_property_value_name(Property->Info->dwPropertyID, i, &Name, &Value); i++)
                    SendMessageW(Control, CB_ADDSTRING, 0, (LPARAM)Name);
            }
            if (Text)
                SendMessageW(Control, CB_SETCURSEL, SendMessageW(Control, CB_FINDSTRINGEXACT, -1, (LPARAM)Text), 0);
            break;

        default:
            if (IsInitProperty(Property, DBPROP_AUTH_PASSWORD))
                SendMessageW(Control, EM_SETPASSWORDCHAR, PASSWORD_CHARACTER, 0);
            SetWindowTextW(Control, Text ? Text : L"");
            SendMessageW(Control, EM_SETSEL, 0, -1);
            break;
    }
    SetFocus(Control);
    CoTaskMemFree(Text);
}

static void ResetValueDialog(HWND Dialog, const LINK_PROPERTY *Property)
{
    HWND Control = GetDlgItem(Dialog, IDC_VALUE);

    switch (GetValueTemplate(Property))
    {
        case IDD_LINK_VALUE_ACCESS:
            FillAccessList(Control, NULL);
            break;
        case IDD_LINK_VALUE_LIST:
            SendMessageW(Control, CB_SETCURSEL, -1, 0);
            break;
        default:
            SetWindowTextW(Control, L"");
            break;
    }
}

static BOOL ReadValueDialog(HWND Dialog, LINK_PROPERTY *Property)
{
    HWND Control = GetDlgItem(Dialog, IDC_VALUE);
    HRESULT Status;
    VARIANT Value;
    WCHAR *Text;

    if (GetValueTemplate(Property) == IDD_LINK_VALUE_ACCESS)
    {
        ReadAccessList(Control, Property);
        return TRUE;
    }
    Text = GetWindowString(Control);
    if (!Text)
        return FALSE;
    Status = parse_property_value(Property->Info, IsEqualGUID(&Property->Set, &DBPROPSET_DBINIT), Text, &Value);
    free(Text);
    if (FAILED(Status))
    {
        ShowMessage(Dialog, IDS_LINK_BAD_VALUE, S_OK, MB_OK | MB_ICONEXCLAMATION);
        return FALSE;
    }
    VariantClear(&Property->Value);
    Property->Value = Value;
    return TRUE;
}

static INT_PTR CALLBACK ValueDialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LINK_PROPERTY *Property;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, LParam);
            InitializeValueDialog(Dialog, (LINK_PROPERTY *)LParam);
            return FALSE;

        case WM_COMMAND:
            Property = (LINK_PROPERTY *)GetWindowLongPtrW(Dialog, DWLP_USER);
            switch (LOWORD(WParam))
            {
                case IDC_VALUE_RESET:
                    ResetValueDialog(Dialog, Property);
                    return TRUE;
                case IDOK:
                    if (ReadValueDialog(Dialog, Property))
                        EndDialog(Dialog, IDOK);
                    return TRUE;
                case IDCANCEL:
                    EndDialog(Dialog, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static void EditSelectedValue(HWND Page)
{
    DATA_LINK *Link = GetLink(Page);
    LPARAM Selected;

    if (!GetSelectedParameter(GetDlgItem(Page, IDC_LINK_PROPERTIES), &Selected))
        return;
    if (DialogBoxParamW(instance, MAKEINTRESOURCEW(GetValueTemplate(&Link->Properties[Selected])),
                        GetParent(Page), ValueDialogProc, (LPARAM)&Link->Properties[Selected]) != IDOK)
    {
        return;
    }
    if (IsInitProperty(&Link->Properties[Selected], DBPROP_AUTH_PASSWORD))
        Link->BlankPassword = FALSE;
    ShowAll(Page);
}

static INT_PTR CALLBACK AllPageProc(HWND Page, UINT Message, WPARAM WParam, LPARAM LParam)
{
    HWND List;
    RECT Area;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetPageLink(Page, LParam);
            List = GetDlgItem(Page, IDC_LINK_PROPERTIES);
            SendMessageW(List, LVM_SETEXTENDEDLISTVIEWSTYLE, 0, LVS_EX_FULLROWSELECT);
            GetClientRect(List, &Area);
            Area.right -= GetSystemMetrics(SM_CXVSCROLL);
            AddColumn(List, 0, IDS_COL_NAME, Area.right / 2);
            AddColumn(List, 1, IDS_COL_VALUE, Area.right - Area.right / 2);
            ShowAll(Page);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDC_LINK_EDIT)
                EditSelectedValue(Page);
            break;

        case WM_NOTIFY:
            switch (((const NMHDR *)LParam)->code)
            {
                case NM_DBLCLK:
                    EditSelectedValue(Page);
                    break;
                case PSN_SETACTIVE:
                    ShowAll(Page);
                    break;
                case PSN_APPLY:
                    return ApplyPage(Page);
            }
            break;
    }
    return FALSE;
}

static DLGTEMPLATE *EnlargeTemplate(const DATA_LINK *Link, UINT Id)
{
    HRSRC Resource = FindResourceW(instance, MAKEINTRESOURCEW(Id), (LPCWSTR)RT_DIALOG);
    const void *Source = Resource ? LockResource(LoadResource(instance, Resource)) : NULL;
    DLGTEMPLATE *Template;
    RECT Units = { 0, 0, 1000, 1000 };
    HWND Dialog;
    ULONG i;

    if (!Source || !(Template = malloc(SizeofResource(instance, Resource))))
        return NULL;
    memcpy(Template, Source, SizeofResource(instance, Resource));
    Dialog = CreateDialogParamW(instance, MAKEINTRESOURCEW(IDD_LINK_VALUE_TEXT), NULL, NULL, 0);
    if (Dialog)
    {
        MapDialogRect(Dialog, &Units);
        DestroyWindow(Dialog);
        for (i = 0; i < ARRAY_SIZE(Link->Pages); i++)
        {
            INT Width = MulDiv(Link->Pages[i].Size.cx, 1000, Units.right) + 1;
            INT Height = MulDiv(Link->Pages[i].Size.cy, 1000, Units.bottom) + 1;

            Template->cx = max(Template->cx, min(Width, MAXSHORT));
            Template->cy = max(Template->cy, min(Height, MAXSHORT));
        }
    }
    return Template;
}

static HRESULT ShowLink(DATA_LINK *Link)
{
    static const struct
    {
        UINT Template;
        DLGPROC Procedure;
    } Definitions[] =
    {
        { IDD_LINK_PROVIDER, ProviderPageProc },
        { IDD_LINK_CONNECTION, ConnectionPageProc },
        { IDD_LINK_ADVANCED, AdvancedPageProc },
        { IDD_LINK_ALL, AllPageProc },
    };
    PROPSHEETPAGEW Pages[ARRAY_SIZE(Definitions)];
    PROPSHEETHEADERW Header;
    DLGTEMPLATE *Template = NULL;
    BOOL SkipProvider;
    INT_PTR Result;
    DWORD Error;
    ULONG i;

    SkipProvider = Link->Loaded && (Link->Options & DBPROMPTOPTIONS_DISABLE_PROVIDER_SELECTION);
    memset(Pages, 0, sizeof(Pages));
    for (i = 0; i < ARRAY_SIZE(Pages); i++)
    {
        Pages[i].dwSize = sizeof(Pages[i]);
        Pages[i].hInstance = instance;
        Pages[i].pszTemplate = MAKEINTRESOURCEW(Definitions[i].Template);
        Pages[i].pfnDlgProc = Definitions[i].Procedure;
        Pages[i].lParam = (LPARAM)Link;
    }
    if (Link->Pages[0].Page || Link->Pages[1].Page)
        Template = EnlargeTemplate(Link, IDD_LINK_CONNECTION);
    if (Template)
    {
        Pages[1].dwFlags |= PSP_DLGINDIRECT;
        Pages[1].pResource = Template;
    }
    memset(&Header, 0, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_NOAPPLYNOW | PSH_PROPSHEETPAGE | PSH_NOCONTEXTHELP;
    Header.hwndParent = Link->Parent;
    Header.hInstance = instance;
    Header.pszCaption = MAKEINTRESOURCEW(IDS_PROPSHEET_TITLE);
    Header.nPages = SkipProvider ? ARRAY_SIZE(Pages) - 1 : ARRAY_SIZE(Pages);
    Header.nStartPage = Link->Loaded && !SkipProvider ? 1 : 0;
    Header.ppsp = SkipProvider ? Pages + 1 : Pages;
    SetLastError(ERROR_SUCCESS);
    Result = PropertySheetW(&Header);
    Error = GetLastError();
    free(Template);
    if (Result < 0)
        return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
    return Result ? S_OK : DB_E_CANCELED;
}

static void FreeLink(DATA_LINK *Link)
{
    ULONG i;

    UnloadProperties(Link);
    for (i = 0; i < Link->ProviderCount; i++)
        free(Link->Providers[i].Name);
    free(Link->Providers);
}

HRESULT prompt_data_source(IUnknown *outer, HWND parent, DWORD options, ULONG type_count, const DBSOURCETYPE *types,
                           const WCHAR *filter, REFIID riid, IUnknown **datasource)
{
    DATA_LINK Link;
    HRESULT Status;
    IPersist *Persist;

    if (!datasource || (type_count && !types))
        return E_INVALIDARG;
    if (outer && !IsEqualIID(riid, &IID_IUnknown))
        return DB_E_NOAGGREGATION;
    if (!(options & (DBPROMPTOPTIONS_WIZARDSHEET | DBPROMPTOPTIONS_PROPERTYSHEET)) ||
        (options & DBPROMPTOPTIONS_BROWSEONLY))
    {
        return E_INVALIDARG;
    }

    memset(&Link, 0, sizeof(Link));
    Link.Parent = parent;
    Link.Options = options;
    Link.Types = types;
    Link.TypeCount = type_count;
    Link.Filter = filter;
    Link.Existing = *datasource;
    Link.Outer = outer;
    Link.Iid = *riid;

    Status = LoadProviders(&Link);
    if (SUCCEEDED(Status) && Link.Existing)
    {
        Status = IUnknown_QueryInterface(Link.Existing, &IID_IPersist, (void **)&Persist);
        if (SUCCEEDED(Status))
        {
            Status = IPersist_GetClassID(Persist, &Link.ExistingClsid);
            IPersist_Release(Persist);
        }
        if (SUCCEEDED(Status))
            Status = LoadProperties(&Link, &Link.ExistingClsid);
    }
    if (SUCCEEDED(Status))
        Status = ShowLink(&Link);

    if (SUCCEEDED(Status))
        Status = Link.Applied ? Link.Status : E_FAIL;
    if (Link.Created)
    {
        if (Link.Existing)
            IUnknown_Release(Link.Existing);
        *datasource = Link.Created;
    }
    FreeLink(&Link);
    return Status;
}

HRESULT prompt_file_name(HWND parent, DWORD options, const WCHAR *directory, const WCHAR *file, WCHAR **selected)
{
    WCHAR Path[MAX_PATH] = L"", Filter[256], Title[128], *Position;
    OPENFILENAMEW Request;

    if (!selected)
        return E_INVALIDARG;

    LoadStringW(instance, options & DBPROMPTOPTIONS_BROWSEONLY ? IDS_FILE_FILTER_LINKS : IDS_FILE_FILTER, Filter,
                ARRAY_SIZE(Filter));
    for (Position = Filter; *Position; Position++)
    {
        if (*Position == '|')
            *Position = UNICODE_NULL;
    }
    LoadStringW(instance, options & DBPROMPTOPTIONS_BROWSEONLY ? IDS_FILE_TITLE_BROWSE : IDS_FILE_TITLE, Title,
                ARRAY_SIZE(Title));
    if (file)
        lstrcpynW(Path, file, ARRAY_SIZE(Path));

    memset(&Request, 0, sizeof(Request));
    Request.lStructSize = sizeof(Request);
    Request.hwndOwner = parent;
    Request.hInstance = instance;
    Request.lpstrFilter = Filter;
    Request.lpstrFile = Path;
    Request.nMaxFile = ARRAY_SIZE(Path);
    Request.lpstrInitialDir = directory;
    Request.lpstrTitle = Title;
    Request.lpstrDefExt = L"udl";
    Request.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&Request))
        return CommDlgExtendedError() ? E_FAIL : DB_E_CANCELED;

    *selected = CoTaskMemAlloc((wcslen(Path) + 1) * sizeof(WCHAR));
    if (!*selected)
        return E_OUTOFMEMORY;
    wcscpy(*selected, Path);
    return S_OK;
}

static HRESULT AccessConnectionString(IDispatch *Connection, WORD Flags, VARIANT *Value)
{
    DISPID Property = DISPID_PROPERTYPUT, Id;
    LPOLESTR Name = (LPOLESTR)L"ConnectionString";
    DISPPARAMS Parameters = { 0 };
    HRESULT Status;

    Status = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_NEUTRAL, &Id);
    if (FAILED(Status))
        return Status;
    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Parameters.rgvarg = Value;
        Parameters.rgdispidNamedArgs = &Property;
        Parameters.cArgs = Parameters.cNamedArgs = 1;
    }
    return IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_NEUTRAL, Flags, &Parameters,
                            Flags == DISPATCH_PROPERTYPUT ? NULL : Value, NULL, NULL);
}

static HRESULT StoreConnectionString(IDispatch *Connection, IUnknown *Source)
{
    HRESULT Status;
    VARIANT Value;
    WCHAR *Text;

    Status = get_initialization_string(Source, TRUE, &Text);
    if (FAILED(Status))
        return Status;
    V_BSTR(&Value) = SysAllocString(Text);
    CoTaskMemFree(Text);
    if (!V_BSTR(&Value))
        return E_OUTOFMEMORY;
    V_VT(&Value) = VT_BSTR;
    Status = AccessConnectionString(Connection, DISPATCH_PROPERTYPUT, &Value);
    VariantClear(&Value);
    return Status;
}

HRESULT prompt_new_connection(HWND parent, IDispatch **connection)
{
    IDispatch *Created = NULL;
    IUnknown *Source = NULL;
    HRESULT Status;
    CLSID Clsid;

    if (!connection)
        return E_INVALIDARG;
    *connection = NULL;

    Status = prompt_data_source(NULL, parent, DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL, &IID_IUnknown, &Source);
    if (Status == DB_E_CANCELED)
        return S_FALSE;
    if (SUCCEEDED(Status))
        Status = CLSIDFromProgID(L"ADODB.Connection", &Clsid);
    if (SUCCEEDED(Status))
        Status = CoCreateInstance(&Clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Created);
    if (SUCCEEDED(Status))
        Status = StoreConnectionString(Created, Source);
    if (SUCCEEDED(Status))
        *connection = Created;
    else if (Created)
        IDispatch_Release(Created);
    if (Source)
        IUnknown_Release(Source);
    return FAILED(Status) ? Status : S_OK;
}

HRESULT prompt_edit_connection(HWND parent, IDispatch **connection, VARIANT_BOOL *success)
{
    IUnknown *Source = NULL;
    HRESULT Status;
    VARIANT Value;

    if (!connection || !*connection || !success)
        return E_INVALIDARG;

    VariantInit(&Value);
    Status = AccessConnectionString(*connection, DISPATCH_PROPERTYGET, &Value);
    if (FAILED(Status))
        return Status;
    *success = VARIANT_FALSE;
    if (V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && *V_BSTR(&Value))
        Status = get_data_source(NULL, CLSCTX_INPROC_SERVER, V_BSTR(&Value), &IID_IUnknown, &Source);
    VariantClear(&Value);
    if (SUCCEEDED(Status))
    {
        Status = prompt_data_source(NULL, parent, DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL, &IID_IUnknown,
                                    &Source);
    }
    if (SUCCEEDED(Status))
        Status = StoreConnectionString(*connection, Source);
    if (Source)
        IUnknown_Release(Source);
    if (Status == DB_E_CANCELED)
        return S_FALSE;
    if (FAILED(Status))
        return Status;
    *success = VARIANT_TRUE;
    return S_OK;
}
