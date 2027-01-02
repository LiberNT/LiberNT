/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     The Internet folder, whose items are web addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "objects.h"

#include <intshcut.h>
#include <urlmon.h>

static const BYTE URL_ITEM_TYPE = 0x61;
static const BYTE URL_ITEM_UNICODE = 0x80;

/* The options of a frame that shows a web page */
static const BROWSERFRAMEOPTIONS WEB_FRAME_OPTIONS = 0x3FFAF;

/* The ID of an address. The text ends with a NUL; it is ANSI unless Flags has URL_ITEM_UNICODE. */
struct UrlItem
{
    WORD Size;
    BYTE Type;
    BYTE Flags;
    DWORD Unknown;
    WCHAR Text[ANYSIZE_ARRAY];
};
C_ASSERT(FIELD_OFFSET(UrlItem, Text) == 8);

/* The address of an item, or no string at all when the item is of another kind */
class ItemUrl
{
    CComHeapPtr<WCHAR> m_Copy;
    PCWSTR m_Text = NULL;

public:
    explicit ItemUrl(LPCITEMIDLIST Pidl)
    {
        const UrlItem *Item = reinterpret_cast<const UrlItem *>(Pidl);

        if (!Item || Item->Size <= FIELD_OFFSET(UrlItem, Text) || Item->Type != URL_ITEM_TYPE)
            return;

        if (Item->Flags & URL_ITEM_UNICODE)
            m_Text = Item->Text;
        else if (SUCCEEDED(SHStrDupA(reinterpret_cast<PCSTR>(Item->Text), &m_Copy)))
            m_Text = m_Copy;
    }

    operator PCWSTR() const { return m_Text; }
};

static bool IsLetter(WCHAR Char)
{
    return (Char | 0x20) >= L'a' && (Char | 0x20) <= L'z';
}

/* The length of "scheme:" at the start of a name, or 0 */
static SIZE_T SchemeLength(PCWSTR Name)
{
    PCWSTR End = Name;

    if (!IsLetter(*End))
        return 0;
    while (IsLetter(*End) || (*End >= L'0' && *End <= L'9') || *End == L'+' || *End == L'-' || *End == L'.')
        End++;
    return *End == L':' ? End - Name + 1 : 0;
}

static HRESULT MakeUrlItem(PCWSTR Text, SIZE_T Length, LPITEMIDLIST *Pidl)
{
    const SIZE_T Size = FIELD_OFFSET(UrlItem, Text) + (Length + 1) * sizeof(WCHAR);
    UrlItem *Item;

    if (Size > MAXWORD)
        return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);

    /* The zeroed memory also ends the text and the list */
    Item = static_cast<UrlItem *>(SHAlloc(Size + sizeof(WORD)));
    if (!Item)
        return E_OUTOFMEMORY;

    ZeroMemory(Item, Size + sizeof(WORD));
    Item->Size = static_cast<WORD>(Size);
    Item->Type = URL_ITEM_TYPE;
    Item->Flags = URL_ITEM_UNICODE;
    CopyMemory(Item->Text, Text, Length * sizeof(WCHAR));
    *Pidl = reinterpret_cast<LPITEMIDLIST>(Item);
    return S_OK;
}

/* The item of an address in its canonical form and without its fragment, the part from the # on */
static HRESULT ParseUrl(PCWSTR Name, LPITEMIDLIST *Pidl)
{
    CComPtr<IUri> Uri;
    CComBSTR Text, Fragment;
    UINT Length, Tail;
    HRESULT hr;

    hr = CreateUri(Name,
                   Uri_CREATE_CANONICALIZE | Uri_CREATE_CRACK_UNKNOWN_SCHEMES | Uri_CREATE_IE_SETTINGS |
                   Uri_CREATE_NO_DECODE_EXTRA_INFO | Uri_CREATE_PRE_PROCESS_HTML_URI,
                   0, &Uri);
    if (FAILED(hr))
        return hr;

    hr = Uri->GetAbsoluteUri(&Text);
    if (hr == S_FALSE)
    {
        CComBSTR Raw;
        hr = Uri->GetRawUri(&Raw);
        Text = Raw;
    }
    if (FAILED(hr) || FAILED(hr = Uri->GetFragment(&Fragment)))
        return hr;

    Length = Text.Length();
    Tail = Fragment.Length();
    if (Tail && Tail <= Length && !wcscmp(Text + (Length - Tail), Fragment))
        Length -= Tail;
    return MakeUrlItem(Text, Length, Pidl);
}

class CNoItems
    : public CComObjectRootEx<CComMultiThreadModelNoCS>
    , public IEnumIDList
{
public:
    DECLARE_NOT_AGGREGATABLE(CNoItems)
    BEGIN_COM_MAP(CNoItems)
        COM_INTERFACE_ENTRY_IID(IID_IEnumIDList, IEnumIDList)
    END_COM_MAP()

    static HRESULT Create(IEnumIDList **Items)
    {
        CComObject<CNoItems> *Object;
        HRESULT hr = CComObject<CNoItems>::CreateInstance(&Object);

        *Items = NULL;
        if (SUCCEEDED(hr))
        {
            Object->AddRef();
            *Items = Object;
        }
        return hr;
    }

    STDMETHOD(Next)(ULONG, PITEMID_CHILD *, ULONG *Fetched) override
    {
        if (Fetched)
            *Fetched = 0;
        return S_FALSE;
    }
    STDMETHOD(Skip)(ULONG) override { return S_FALSE; }
    STDMETHOD(Reset)() override { return S_OK; }
    STDMETHOD(Clone)(IEnumIDList **Items) override { return Create(Items); }
};

class CInternetFolder
    : public CComObjectRootEx<CComMultiThreadModelNoCS>
    , public IShellFolder2
    , public IPersistFolder2
    , public IBrowserFrameOptions
    , public IObjectWithBackReferences
{
    CComHeapPtr<ITEMIDLIST_ABSOLUTE> m_Root;

    /* CLSID_Internet for the folder itself, CLSID_ShellDocObjView for an address that is opened as a folder */
    CLSID m_Class = CLSID_Internet;

public:
    DECLARE_NOT_AGGREGATABLE(CInternetFolder)
    BEGIN_COM_MAP(CInternetFolder)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder2, IShellFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IShellFolder, IShellFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder2, IPersistFolder2)
        COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder)
        COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersist)
        COM_INTERFACE_ENTRY_IID(IID_IBrowserFrameOptions, IBrowserFrameOptions)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithBackReferences, IObjectWithBackReferences)
    END_COM_MAP()

    // IShellFolder
    STDMETHOD(ParseDisplayName)(HWND, IBindCtx *, LPWSTR Name, ULONG *, PIDLIST_RELATIVE *Pidl,
                                ULONG *Attributes) override;
    STDMETHOD(EnumObjects)(HWND, SHCONTF, IEnumIDList **Items) override { return CNoItems::Create(Items); }
    STDMETHOD(BindToObject)(PCUIDLIST_RELATIVE Pidl, IBindCtx *, REFIID riid, void **Object) override;
    STDMETHOD(BindToStorage)(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **Object) override
    {
        *Object = NULL;
        return E_NOTIMPL;
    }
    STDMETHOD(CompareIDs)(LPARAM, PCUIDLIST_RELATIVE Pidl1, PCUIDLIST_RELATIVE Pidl2) override;
    STDMETHOD(CreateViewObject)(HWND Owner, REFIID, void **Object) override
    {
        *Object = NULL;
        return Owner ? E_NOTIMPL : E_INVALIDARG;
    }
    STDMETHOD(GetAttributesOf)(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override;
    STDMETHOD(GetUIObjectOf)(HWND, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID riid, UINT *,
                             void **Object) override;
    STDMETHOD(GetDisplayNameOf)(PCUITEMID_CHILD Item, SHGDNF, STRRET *Name) override;
    STDMETHOD(SetNameOf)(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *NewItem) override
    {
        if (NewItem)
            *NewItem = NULL;
        return E_NOTIMPL;
    }

    // IShellFolder2: there are no columns and no searches
    STDMETHOD(GetDefaultSearchGUID)(GUID *) override { return E_NOTIMPL; }
    STDMETHOD(EnumSearches)(IEnumExtraSearch **Searches) override
    {
        *Searches = NULL;
        return E_NOTIMPL;
    }
    STDMETHOD(GetDefaultColumn)(DWORD, ULONG *, ULONG *) override { return E_NOTIMPL; }
    STDMETHOD(GetDefaultColumnState)(UINT, SHCOLSTATEF *) override { return E_NOTIMPL; }
    STDMETHOD(GetDetailsEx)(PCUITEMID_CHILD, const SHCOLUMNID *, VARIANT *) override { return E_FAIL; }
    STDMETHOD(GetDetailsOf)(PCUITEMID_CHILD, UINT, SHELLDETAILS *) override { return E_NOTIMPL; }
    STDMETHOD(MapColumnToSCID)(UINT, SHCOLUMNID *) override { return E_NOTIMPL; }

    // IPersistFolder2
    STDMETHOD(GetClassID)(CLSID *Class) override
    {
        *Class = m_Class;
        return S_OK;
    }
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE Pidl) override;
    STDMETHOD(GetCurFolder)(PIDLIST_ABSOLUTE *Pidl) override;

    // IBrowserFrameOptions
    STDMETHOD(GetFrameOptions)(BROWSERFRAMEOPTIONS Mask, BROWSERFRAMEOPTIONS *Options) override
    {
        if (!Options)
            return E_POINTER;
        *Options = WEB_FRAME_OPTIONS & Mask;
        return S_OK;
    }

    // IObjectWithBackReferences
    STDMETHOD(RemoveBackReferences)() override { return S_OK; }
};

STDMETHODIMP CInternetFolder::ParseDisplayName(HWND, IBindCtx *, LPWSTR Name, ULONG *, PIDLIST_RELATIVE *Pidl,
                                               ULONG *Attributes)
{
    const SIZE_T Scheme = SchemeLength(Name);
    HRESULT hr;

    *Pidl = NULL;

    /* The desktop handles shell: names itself */
    if (!Scheme || (Scheme == _countof(L"shell:") - 1 && !StrCmpNIW(Name, L"shell:", (int)Scheme)))
        return E_FAIL;

    hr = ParseUrl(Name, Pidl);
    if (SUCCEEDED(hr) && Attributes)
        GetAttributesOf(1, (PCUITEMID_CHILD_ARRAY)Pidl, Attributes);
    return hr;
}

STDMETHODIMP CInternetFolder::BindToObject(PCUIDLIST_RELATIVE Pidl, IBindCtx *, REFIID riid, void **Object)
{
    CComObject<CInternetFolder> *Child;
    HRESULT hr;

    *Object = NULL;
    if (!ItemUrl(Pidl) || !ILIsEmpty(ILGetNext(Pidl)))
        return E_NOTIMPL;

    hr = CComObject<CInternetFolder>::CreateInstance(&Child);
    if (FAILED(hr))
        return hr;

    Child->AddRef();
    Child->m_Class = CLSID_ShellDocObjView;
    Child->m_Root.Attach(ILCombine(m_Root, Pidl));
    hr = Child->m_Root ? Child->QueryInterface(riid, Object) : E_OUTOFMEMORY;
    Child->Release();
    return hr;
}

STDMETHODIMP CInternetFolder::CompareIDs(LPARAM, PCUIDLIST_RELATIVE Pidl1, PCUIDLIST_RELATIVE Pidl2)
{
    const ItemUrl Url1(Pidl1), Url2(Pidl2);

    if (!Url1 || !Url2)
        return E_FAIL;

    const int Order = lstrcmpiW(Url1, Url2);
    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, (USHORT)((Order > 0) - (Order < 0)));
}

STDMETHODIMP CInternetFolder::GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes)
{
    if (!Count)
    {
        *Attributes &= SFGAO_FOLDER | SFGAO_CANLINK;
        return S_OK;
    }

    while (Count--)
    {
        if (!ItemUrl(Items[Count]))
            return E_FAIL;
    }

    *Attributes &= SFGAO_BROWSABLE | SFGAO_CANLINK | SFGAO_STREAM;
    return S_OK;
}

/* An address looks and behaves like a shortcut to it */
STDMETHODIMP CInternetFolder::GetUIObjectOf(HWND, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID riid, UINT *,
                                            void **Object)
{
    static const IID *const Served[] =
    {
        &IID_IExtractIconW, &IID_IExtractIconA, &IID_IContextMenu, &IID_IDataObject, &IID_IQueryInfo
    };
    CComPtr<IUniformResourceLocatorW> Shortcut;
    UINT i;
    HRESULT hr;

    *Object = NULL;
    for (i = 0; i < _countof(Served) && !IsEqualIID(riid, *Served[i]); i++)
        ;
    if (i == _countof(Served) || Count != 1)
        return E_NOINTERFACE;

    const ItemUrl Url(Items[0]);
    if (!Url)
        return E_NOINTERFACE;

    hr = CoCreateInstance(CLSID_InternetShortcut, NULL, CLSCTX_INPROC_SERVER, IID_IUniformResourceLocatorW,
                          (void **)&Shortcut);
    if (SUCCEEDED(hr))
        hr = Shortcut->SetURL(Url, 0);
    return SUCCEEDED(hr) ? Shortcut->QueryInterface(riid, Object) : hr;
}

STDMETHODIMP CInternetFolder::GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF, STRRET *Name)
{
    const ItemUrl Url(Item);

    if (!Url)
        return E_FAIL;

    Name->uType = STRRET_WSTR;
    return SHStrDupW(Url, &Name->pOleStr);
}

STDMETHODIMP CInternetFolder::Initialize(PCIDLIST_ABSOLUTE Pidl)
{
    PIDLIST_ABSOLUTE Copy = Pidl ? ILClone(Pidl) : NULL;

    if (Pidl && !Copy)
        return E_OUTOFMEMORY;

    m_Root.Free();
    m_Root.Attach(Copy);
    return S_OK;
}

STDMETHODIMP CInternetFolder::GetCurFolder(PIDLIST_ABSOLUTE *Pidl)
{
    *Pidl = NULL;
    if (!m_Root)
        return E_INVALIDARG;

    *Pidl = ILClone(m_Root);
    return *Pidl ? S_OK : E_OUTOFMEMORY;
}

HRESULT CreateInternetFolder(IUnknown *Outer, REFIID riid, void **Object)
{
    CComObject<CInternetFolder> *Folder;
    HRESULT hr;

    if (Outer)
        return CLASS_E_NOAGGREGATION;

    hr = CComObject<CInternetFolder>::CreateInstance(&Folder);
    if (FAILED(hr))
        return hr;

    Folder->AddRef();
    hr = Folder->QueryInterface(riid, Object);
    Folder->Release();
    return hr;
}
