/*
 * PROJECT:     LiberNT Windows Storage
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Quick access folder, its pins and the command that pins a folder to it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "CQuickAccessFolder.h"
#include <libernt/netfolder.h>

#define QUICKACCESS_APPID     L"Microsoft.Windows.Explorer"
#define QUICKACCESS_FOLDER    L"AutomaticDestinations"
#define QUICKACCESS_EXTENSION L"pinnedDestinations-ms"
#define QUICKACCESS_MAGIC     0x4E49504C
#define QUICKACCESS_VERSION   1
#define QUICKACCESS_MAXPINS   256
#define QUICKACCESS_ITEM_TAG  0x51414C50
#define QUICKACCESS_HEADER    12

static const KNOWNFOLDERID *const QuickAccessDefaults[] =
{
    &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Documents, &FOLDERID_Pictures, &FOLDERID_Music,
    &FOLDERID_Videos
};

static PCIDLIST_ABSOLUTE
QuickAccessTarget(PCUIDLIST_RELATIVE pidl, DWORD *Order)
{
    const BYTE *Item = (const BYTE *)pidl;
    USHORT Size, Part;
    DWORD Tag;
    UINT Offset;

    if (!pidl)
        return NULL;
    Size = pidl->mkid.cb;
    if (Size < QUICKACCESS_HEADER + sizeof(USHORT))
        return NULL;
    CopyMemory(&Tag, Item + 4, sizeof(Tag));
    if (Tag != QUICKACCESS_ITEM_TAG)
        return NULL;
    for (Offset = QUICKACCESS_HEADER; ; Offset += Part)
    {
        if (Offset + sizeof(USHORT) > Size)
            return NULL;
        CopyMemory(&Part, Item + Offset, sizeof(Part));
        if (!Part)
            break;
        if (Part < sizeof(USHORT) || Offset + Part + sizeof(USHORT) > Size)
            return NULL;
    }
    if (Offset + sizeof(USHORT) != Size)
        return NULL;
    if (Order)
        CopyMemory(Order, Item + 8, sizeof(*Order));
    return (PCIDLIST_ABSOLUTE)(Item + QUICKACCESS_HEADER);
}

static PITEMID_CHILD
QuickAccessCreateItem(PCIDLIST_ABSOLUTE Target, DWORD Order)
{
    UINT TargetSize = ILGetSize(Target);
    UINT Size = QUICKACCESS_HEADER + TargetSize;
    DWORD Tag = QUICKACCESS_ITEM_TAG;
    BYTE *Item;

    if (Size + sizeof(USHORT) > MAXUSHORT)
        return NULL;
    Item = (BYTE *)SHAlloc(Size + sizeof(USHORT));
    if (!Item)
        return NULL;
    ZeroMemory(Item, Size + sizeof(USHORT));
    *(USHORT *)Item = (USHORT)Size;
    CopyMemory(Item + 4, &Tag, sizeof(Tag));
    CopyMemory(Item + 8, &Order, sizeof(Order));
    CopyMemory(Item + QUICKACCESS_HEADER, Target, TargetSize);
    ASSERT(QuickAccessTarget((PCUIDLIST_RELATIVE)Item, NULL) == (PCIDLIST_ABSOLUTE)(Item + QUICKACCESS_HEADER));
    return (PITEMID_CHILD)Item;
}

static PIDLIST_ABSOLUTE
QuickAccessFullTarget(PCUIDLIST_RELATIVE pidl)
{
    PCIDLIST_ABSOLUTE Target = QuickAccessTarget(pidl, NULL);

    if (!Target)
        return NULL;
    return ILCombine(Target, ILGetNext(pidl));
}

class CQuickAccessPins
{
public:
    CSimpleArray<PIDLIST_ABSOLUTE> m_Pins;

    ~CQuickAccessPins()
    {
        Clear();
    }

    void Clear()
    {
        for (int i = 0; i < m_Pins.GetSize(); i++)
            ILFree(m_Pins[i]);
        m_Pins.RemoveAll();
    }

    HRESULT Add(PIDLIST_ABSOLUTE Pidl)
    {
        if (!Pidl)
            return E_OUTOFMEMORY;
        if (m_Pins.GetSize() >= QUICKACCESS_MAXPINS || !m_Pins.Add(Pidl))
        {
            ILFree(Pidl);
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    void AddDefaults()
    {
        for (UINT i = 0; i < _countof(QuickAccessDefaults); i++)
        {
            PIDLIST_ABSOLUTE Pidl = NULL;
            PWSTR Path = NULL;

            if (SUCCEEDED(SHGetKnownFolderPath(*QuickAccessDefaults[i], KF_FLAG_DEFAULT, NULL, &Path)) &&
                SUCCEEDED(SHParseDisplayName(Path, NULL, &Pidl, 0, NULL)))
                Add(Pidl);
            CoTaskMemFree(Path);
        }
    }

    BOOL Load(IStream *Stream)
    {
        DWORD Header[3];
        ULONG Read = 0;

        Clear();
        if (FAILED(Stream->Read(Header, sizeof(Header), &Read)) || Read != sizeof(Header) ||
            Header[0] != QUICKACCESS_MAGIC || Header[1] != QUICKACCESS_VERSION || Header[2] > QUICKACCESS_MAXPINS)
        {
            return FALSE;
        }
        for (DWORD i = 0; i < Header[2]; i++)
        {
            LPITEMIDLIST Pidl = NULL;

            if (FAILED(ILLoadFromStream(Stream, &Pidl)) || !Pidl || FAILED(Add((PIDLIST_ABSOLUTE)Pidl)))
            {
                ILFree(Pidl);
                Clear();
                return FALSE;
            }
        }
        return TRUE;
    }

    HRESULT Save(IStream *Stream)
    {
        LARGE_INTEGER Zero = { { 0, 0 } };
        ULARGE_INTEGER End;
        DWORD Header[3] = { QUICKACCESS_MAGIC, QUICKACCESS_VERSION, (DWORD)m_Pins.GetSize() };
        ULONG Written = 0;
        HRESULT hr;

        hr = Stream->Seek(Zero, STREAM_SEEK_SET, NULL);
        if (SUCCEEDED(hr))
            hr = Stream->Write(Header, sizeof(Header), &Written);
        if (SUCCEEDED(hr) && Written != sizeof(Header))
            hr = STG_E_MEDIUMFULL;
        for (int i = 0; SUCCEEDED(hr) && i < m_Pins.GetSize(); i++)
            hr = ILSaveToStream(Stream, m_Pins[i]);
        if (SUCCEEDED(hr))
            hr = Stream->Seek(Zero, STREAM_SEEK_CUR, &End);
        if (SUCCEEDED(hr))
            hr = Stream->SetSize(End);
        if (SUCCEEDED(hr))
            hr = Stream->Commit(STGC_DEFAULT);
        return hr;
    }

    int Find(PCIDLIST_ABSOLUTE Pidl)
    {
        CComPtr<IShellFolder> Desktop;
        WCHAR Path[MAX_PATH], PinPath[MAX_PATH];
        BOOL HasPath = SHGetPathFromIDListW(Pidl, Path);

        SHGetDesktopFolder(&Desktop);
        for (int i = 0; i < m_Pins.GetSize(); i++)
        {
            if (ILIsEqual(m_Pins[i], Pidl))
                return i;
            if (Desktop && Desktop->CompareIDs(SHCIDS_CANONICALONLY, m_Pins[i], Pidl) == S_OK)
                return i;
            if (HasPath && SHGetPathFromIDListW(m_Pins[i], PinPath) && !_wcsicmp(PinPath, Path))
                return i;
        }
        return -1;
    }
};

static HRESULT
QuickAccessStorePath(BOOL Create, CStringW &Path)
{
    return JumpListPath(QUICKACCESS_APPID, QUICKACCESS_FOLDER, QUICKACCESS_EXTENSION, Create, Path);
}

static HRESULT
QuickAccessLoadPins(CQuickAccessPins &Pins)
{
    CComPtr<IStream> Stream;
    CStringW Path;
    HRESULT hr;

    Pins.Clear();
    hr = QuickAccessStorePath(FALSE, Path);
    if (SUCCEEDED(hr))
        hr = OpenStore(Path, FALSE, FALSE, &Stream);
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
    {
        Pins.AddDefaults();
        return S_OK;
    }
    if (FAILED(hr))
        return hr;
    if (!Pins.Load(Stream))
        Pins.AddDefaults();
    return S_OK;
}

static void
QuickAccessNotify()
{
    PIDLIST_ABSOLUTE Folder = NULL;

    if (SUCCEEDED(SHParseDisplayName(L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}", NULL, &Folder, 0, NULL)))
    {
        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, Folder, NULL);
        ILFree(Folder);
    }
}

static HRESULT
QuickAccessTogglePin(PCIDLIST_ABSOLUTE Pidl, BOOL UnpinOnly)
{
    CComPtr<IStream> Stream;
    CQuickAccessPins Pins;
    CStringW Path;
    int Index;
    HRESULT hr;

    hr = QuickAccessStorePath(TRUE, Path);
    if (SUCCEEDED(hr))
        hr = OpenStore(Path, TRUE, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    if (!Pins.Load(Stream))
        Pins.AddDefaults();
    Index = Pins.Find(Pidl);
    if (Index >= 0)
    {
        ILFree(Pins.m_Pins[Index]);
        Pins.m_Pins.RemoveAt(Index);
    }
    else if (UnpinOnly)
    {
        return S_OK;
    }
    else
    {
        hr = Pins.Add(ILClone(Pidl));
        if (FAILED(hr))
            return hr;
    }
    hr = Pins.Save(Stream);
    Stream.Release();
    if (SUCCEEDED(hr))
        QuickAccessNotify();
    return hr;
}

static BOOL
IsQuickAccessFolderItem(IShellItem *Item)
{
    PWSTR Name = NULL;
    BOOL Result;

    if (FAILED(Item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &Name)))
        return FALSE;
    Result = !_wcsicmp(Name, L"::{679F85CB-0220-4080-B29B-5540CC05AAB6}") ||
             !_wcsicmp(Name, L"::{F874310E-B6B7-47DC-BC84-B9E6B38F5903}");
    CoTaskMemFree(Name);
    return Result;
}

static BOOL
IsInQuickAccess(IShellItem *Item)
{
    CComPtr<IShellItem> Parent;

    return SUCCEEDED(Item->GetParent(&Parent)) && IsQuickAccessFolderItem(Parent);
}

static HRESULT
ParsePinName(PCWSTR Name, PIDLIST_ABSOLUTE *Pidl)
{
    if (!LntIsSlowPath(Name))
        return SHParseDisplayName(Name, NULL, Pidl, 0, NULL);
    *Pidl = SHELL32_CreateSimpleIDListFromPath(Name, FILE_ATTRIBUTE_DIRECTORY);
    return *Pidl ? S_OK : E_OUTOFMEMORY;
}

static HRESULT
ResolvePinTarget(IShellItem *Item, PIDLIST_ABSOLUTE *Pidl)
{
    PWSTR Name = NULL;
    HRESULT hr;

    *Pidl = NULL;
    if (SUCCEEDED(Item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &Name)))
    {
        hr = ParsePinName(Name, Pidl);
        CoTaskMemFree(Name);
        if (SUCCEEDED(hr))
            return hr;
    }
    return SHGetIDListFromObject(Item, Pidl);
}

static HRESULT
QuickAccessInsertPins(IShellItemArray *Items, PCWSTR AnchorName, bool After, bool Move)
{
    CComHeapPtr<ITEMIDLIST> Anchor;
    HRESULT hr = ParsePinName(AnchorName, &Anchor);
    if (FAILED(hr))
        return hr;

    CComPtr<IStream> Stream;
    CQuickAccessPins Pins;
    CStringW Path;
    hr = QuickAccessStorePath(TRUE, Path);
    if (SUCCEEDED(hr))
        hr = OpenStore(Path, TRUE, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    if (!Pins.Load(Stream))
        Pins.AddDefaults();
    int Index = Pins.Find(Anchor);
    if (Index < 0)
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    if (After)
        ++Index;

    DWORD Count;
    hr = Items->GetCount(&Count);
    if (FAILED(hr))
        return hr;
    if (Move && Count != 1)
        return E_INVALIDARG;
    bool Changed = false;
    for (DWORD i = 0; i < Count; ++i)
    {
        CComPtr<IShellItem> Item;
        SFGAOF Attributes;
        hr = Items->GetItemAt(i, &Item);
        if (SUCCEEDED(hr))
            hr = Item->GetAttributes(SFGAO_FOLDER | SFGAO_FILESYSTEM, &Attributes);
        if (FAILED(hr))
            return hr;
        if ((Attributes & (SFGAO_FOLDER | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
            return HRESULT_FROM_WIN32(ERROR_DIRECTORY);

        CComHeapPtr<ITEMIDLIST> Pidl;
        hr = ResolvePinTarget(Item, &Pidl);
        if (FAILED(hr))
            return hr;
        int From = Pins.Find(Pidl);
        if (Move)
        {
            /* Resolve both ends in the same store snapshot. A stale drag must never repin a folder. */
            if (From < 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            if (From < Index)
                --Index;
            if (From == Index)
                return S_FALSE;
        }
        else
        {
            if (From >= 0)
                continue;
            hr = Pins.Add(Pidl.Detach());
            if (FAILED(hr))
                return hr;
            From = Pins.m_Pins.GetSize() - 1;
        }

        PIDLIST_ABSOLUTE Pin = Pins.m_Pins[From];
        int Step = From < Index ? 1 : -1;
        for (; From != Index; From += Step)
            Pins.m_Pins[From] = Pins.m_Pins[From + Step];
        Pins.m_Pins[Index++] = Pin;
        Changed = true;
    }

    if (!Changed)
        return S_FALSE;
    hr = Pins.Save(Stream);
    Stream.Release();
    if (SUCCEEDED(hr))
        QuickAccessNotify();
    return hr;
}

class CQuickAccessEnum :
    public CEnumIDListBase
{
public:
    HRESULT WINAPI Initialize(DWORD dwFlags)
    {
        CQuickAccessPins Pins;
        HRESULT hr;

        if (!(dwFlags & SHCONTF_FOLDERS))
            return S_OK;
        hr = QuickAccessLoadPins(Pins);
        if (FAILED(hr))
            return hr;
        for (int i = 0; i < Pins.m_Pins.GetSize(); i++)
        {
            PITEMID_CHILD Item = QuickAccessCreateItem(Pins.m_Pins[i], (DWORD)i);

            if (!Item)
                return E_OUTOFMEMORY;
            if (!AddToEnumList(Item))
            {
                ILFree(Item);
                return E_OUTOFMEMORY;
            }
        }
        return S_OK;
    }

    BEGIN_COM_MAP(CQuickAccessEnum)
        COM_INTERFACE_ENTRY_IID(IID_IEnumIDList, IEnumIDList)
    END_COM_MAP()
};

static HRESULT
BindToTargetParent(PCUIDLIST_RELATIVE pidl, IShellFolder **Parent, PCUITEMID_CHILD *Child, PIDLIST_ABSOLUTE *Full)
{
    *Full = QuickAccessFullTarget(pidl);
    if (!*Full)
        return E_INVALIDARG;
    return SHBindToParent(*Full, IID_PPV_ARG(IShellFolder, Parent), Child);
}

STDMETHODIMP CQuickAccessFolder::ParseDisplayName(HWND hwndOwner, LPBC pbc, LPOLESTR lpszDisplayName, DWORD *pchEaten,
                                                  PIDLIST_RELATIVE *ppidl, DWORD *pdwAttributes)
{
    if (ppidl)
        *ppidl = NULL;
    return E_NOTIMPL;
}

STDMETHODIMP CQuickAccessFolder::EnumObjects(HWND hwndOwner, DWORD dwFlags, LPENUMIDLIST *ppEnumIDList)
{
    if (!ppEnumIDList)
        return E_POINTER;
    return ShellObjectCreatorInit<CQuickAccessEnum>(dwFlags, IID_PPV_ARG(IEnumIDList, ppEnumIDList));
}

STDMETHODIMP CQuickAccessFolder::BindToObject(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut)
{
    CComHeapPtr<ITEMIDLIST> Full(QuickAccessFullTarget(pidl));
    CComPtr<IShellFolder> Desktop;
    HRESULT hr;

    if (!ppvOut)
        return E_POINTER;
    *ppvOut = NULL;
    if (!Full)
        return E_INVALIDARG;
    hr = SHGetDesktopFolder(&Desktop);
    if (FAILED(hr))
        return hr;
    return Desktop->BindToObject(Full, pbcReserved, riid, ppvOut);
}

STDMETHODIMP CQuickAccessFolder::BindToStorage(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut)
{
    CComHeapPtr<ITEMIDLIST> Full;
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    if (!ppvOut)
        return E_POINTER;
    *ppvOut = NULL;
    hr = BindToTargetParent(pidl, &Parent, &Child, &Full);
    if (FAILED(hr))
        return hr;
    return Parent->BindToStorage(Child, pbcReserved, riid, ppvOut);
}

STDMETHODIMP CQuickAccessFolder::CompareIDs(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2)
{
    DWORD Order1, Order2;
    PCIDLIST_ABSOLUTE Target1 = QuickAccessTarget(pidl1, &Order1), Target2 = QuickAccessTarget(pidl2, &Order2);
    CComHeapPtr<ITEMIDLIST> Full1, Full2;
    CComPtr<IShellFolder> Desktop;
    HRESULT hr;

    if (!Target1 || !Target2)
        return E_INVALIDARG;
    hr = SHGetDesktopFolder(&Desktop);
    if (FAILED(hr))
        return hr;
    hr = Desktop->CompareIDs(SHCIDS_CANONICALONLY, Target1, Target2);
    if (FAILED(hr))
        return hr;
    if (HRESULT_CODE(hr))
    {
        if (lParam & SHCIDS_CANONICALONLY)
            return hr;
        return MAKE_COMPARE_HRESULT(Order1 == Order2 ? (int)(short)HRESULT_CODE(hr) : Order1 < Order2 ? -1 : 1);
    }
    Full1.Attach(ILCombine(Target1, ILGetNext(pidl1)));
    Full2.Attach(ILCombine(Target2, ILGetNext(pidl2)));
    if (!Full1 || !Full2)
        return E_OUTOFMEMORY;
    return Desktop->CompareIDs(lParam, Full1, Full2);
}

STDMETHODIMP CQuickAccessFolder::CreateViewObject(HWND hwndOwner, REFIID riid, LPVOID *ppvOut)
{
    if (!ppvOut)
        return E_POINTER;
    *ppvOut = NULL;
    if (IsEqualIID(riid, IID_IShellView))
    {
        SFV_CREATE Create = { sizeof(Create), this, NULL, NULL };
        return SHCreateShellFolderView(&Create, (IShellView **)ppvOut);
    }
    if (IsEqualIID(riid, IID_IContextMenu))
    {
        DEFCONTEXTMENU Menu = { hwndOwner, NULL, m_pidlRoot, this };
        return SHCreateDefaultContextMenu(&Menu, riid, ppvOut);
    }
    return E_NOINTERFACE;
}

STDMETHODIMP CQuickAccessFolder::GetAttributesOf(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, DWORD *rgfInOut)
{
    DWORD Common = ~0u;

    if (!rgfInOut || (cidl && !apidl))
        return E_INVALIDARG;
    if (!cidl)
    {
        *rgfInOut &= SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_NONENUMERATED;
        return S_OK;
    }
    for (UINT i = 0; i < cidl; i++)
    {
        CComHeapPtr<ITEMIDLIST> Full;
        CComPtr<IShellFolder> Parent;
        PCUITEMID_CHILD Child;
        DWORD Attributes = *rgfInOut;

        if (FAILED(BindToTargetParent(apidl[i], &Parent, &Child, &Full)))
            return E_INVALIDARG;
        if (FAILED(Parent->GetAttributesOf(1, &Child, &Attributes)))
            Attributes = 0;
        Common &= Attributes;
    }
    *rgfInOut &= Common & ~(SFGAO_CANMOVE | SFGAO_CANDELETE | SFGAO_CANRENAME);
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::GetUIObjectOf(HWND hwndOwner, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, REFIID riid,
                                               UINT *prgfInOut, LPVOID *ppvOut)
{
    CComHeapPtr<ITEMIDLIST> Full;
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    if (!ppvOut)
        return E_POINTER;
    *ppvOut = NULL;
    if (!cidl || !apidl)
        return E_INVALIDARG;
    for (UINT i = 0; i < cidl; i++)
    {
        if (!QuickAccessTarget(apidl[i], NULL))
            return E_INVALIDARG;
    }
    if (IsEqualIID(riid, IID_IContextMenu))
    {
        CRegKeyHandleArray Keys;
        PCUITEMID_CHILD Last;
        const CLSID *Class;

        hr = BindToTargetParent(apidl[0], &Parent, &Child, &Full);
        if (FAILED(hr))
            return hr;
        AddClassKeyToArray(L"PinnedFrequentPlace", Keys, Keys);
        Last = ILFindLastID(Full);
        Class = _ILGetGUIDPointer(Last);
        if (Class && !_ILIsFolder(Last) && !_ILIsValue(Last) && !_ILIsDrive(Last))
        {
            AddClsidKeyToArray(*Class, Keys, Keys);
            AddClassKeyToArray(L"Folder", Keys, Keys);
        }
        else
        {
            AddFSClassKeysToArray(1, &Last, Keys, Keys);
        }
        DEFCONTEXTMENU Menu = { hwndOwner, NULL, m_pidlRoot, this, cidl, apidl, NULL, Keys, Keys };
        return SHCreateDefaultContextMenu(&Menu, riid, ppvOut);
    }
    if (IsEqualIID(riid, IID_IDataObject))
    {
        CComPtr<IDataObject> Data;

        hr = IDataObject_Constructor(hwndOwner, m_pidlRoot, apidl, cidl, TRUE, &Data);
        if (FAILED(hr))
            return hr;
        return Data->QueryInterface(riid, ppvOut);
    }
    if (cidl != 1)
        return E_NOINTERFACE;
    hr = BindToTargetParent(apidl[0], &Parent, &Child, &Full);
    if (FAILED(hr))
        return hr;
    return Parent->GetUIObjectOf(hwndOwner, 1, &Child, riid, prgfInOut, ppvOut);
}

STDMETHODIMP CQuickAccessFolder::GetDisplayNameOf(PCUITEMID_CHILD pidl, DWORD dwFlags, LPSTRRET strRet)
{
    CComHeapPtr<ITEMIDLIST> Full;
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    STRRET Name;
    PWSTR Text = NULL;
    HRESULT hr;

    if (!strRet)
        return E_INVALIDARG;
    hr = BindToTargetParent(pidl, &Parent, &Child, &Full);
    if (FAILED(hr))
        return hr;
    hr = Parent->GetDisplayNameOf(Child, dwFlags, &Name);
    if (SUCCEEDED(hr))
        hr = StrRetToStrW(&Name, Child, &Text);
    if (FAILED(hr))
        return hr;
    hr = SHSetStrRet(strRet, Text);
    CoTaskMemFree(Text);
    return hr;
}

STDMETHODIMP CQuickAccessFolder::SetNameOf(HWND hwndOwner, PCUITEMID_CHILD pidl, LPCOLESTR lpName, DWORD dwFlags,
                                           PITEMID_CHILD *pPidlOut)
{
    if (pPidlOut)
        *pPidlOut = NULL;
    return E_NOTIMPL;
}

STDMETHODIMP CQuickAccessFolder::GetDefaultSearchGUID(GUID *pguid)
{
    return E_NOTIMPL;
}

STDMETHODIMP CQuickAccessFolder::EnumSearches(IEnumExtraSearch **ppenum)
{
    return E_NOTIMPL;
}

STDMETHODIMP CQuickAccessFolder::GetDefaultColumn(DWORD dwRes, ULONG *pSort, ULONG *pDisplay)
{
    if (pSort)
        *pSort = 0;
    if (pDisplay)
        *pDisplay = 0;
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::GetDefaultColumnState(UINT iColumn, DWORD *pcsFlags)
{
    if (!pcsFlags || iColumn)
        return E_INVALIDARG;
    *pcsFlags = SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT;
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::GetDetailsEx(PCUITEMID_CHILD pidl, const SHCOLUMNID *pscid, VARIANT *pv)
{
    CComHeapPtr<ITEMIDLIST> Full;
    CComPtr<IShellFolder> Parent;
    CComPtr<IShellFolder2> Parent2;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    if (!pscid || !pv)
        return E_INVALIDARG;
    hr = BindToTargetParent(pidl, &Parent, &Child, &Full);
    if (FAILED(hr))
        return hr;
    hr = Parent->QueryInterface(IID_PPV_ARG(IShellFolder2, &Parent2));
    if (FAILED(hr))
        return hr;
    return Parent2->GetDetailsEx(Child, pscid, pv);
}

STDMETHODIMP CQuickAccessFolder::GetDetailsOf(PCUITEMID_CHILD pidl, UINT iColumn, SHELLDETAILS *psd)
{
    if (!psd || iColumn)
        return E_INVALIDARG;
    psd->fmt = LVCFMT_LEFT;
    psd->cxChar = 30;
    if (!pidl)
        return SHSetStrRet(&psd->str, IDS_SHV_COLUMN_NAME);
    return GetDisplayNameOf(pidl, SHGDN_NORMAL | SHGDN_INFOLDER, &psd->str);
}

STDMETHODIMP CQuickAccessFolder::MapColumnToSCID(UINT column, SHCOLUMNID *pscid)
{
    if (!pscid || column)
        return E_INVALIDARG;
    pscid->fmtid = FMTID_Storage;
    pscid->pid = PID_STG_NAME;
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::GetClassID(CLSID *lpClassId)
{
    if (!lpClassId)
        return E_POINTER;
    *lpClassId = CLSID_QuickAccessFolder;
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::Initialize(PCIDLIST_ABSOLUTE pidl)
{
    LPITEMIDLIST pidlRoot = ILClone(pidl);

    if (!pidlRoot)
        return E_OUTOFMEMORY;
    m_pidlRoot.Free();
    m_pidlRoot.Attach(pidlRoot);
    return S_OK;
}

STDMETHODIMP CQuickAccessFolder::GetCurFolder(PIDLIST_ABSOLUTE *pidl)
{
    if (!pidl)
        return E_POINTER;
    *pidl = NULL;
    if (!m_pidlRoot)
        return E_UNEXPECTED;
    *pidl = ILClone(m_pidlRoot);
    return *pidl ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CFrequentCommand::SetKeyState(DWORD grfKeyState)
{
    return S_OK;
}

STDMETHODIMP CFrequentCommand::SetParameters(LPCWSTR pszParameters)
{
    static const struct { PCWSTR Prefix; bool Move; bool After; } Actions[] =
    {
        { L"/insert-before ", false, false },
        { L"/insert-after ", false, true },
        { L"/move-before ", true, false },
        { L"/move-after ", true, true }
    };

    m_PinAnchor.Free();
    if (m_UnpinOnly || !pszParameters)
        return S_OK;
    for (const auto &Action : Actions)
    {
        size_t Length = wcslen(Action.Prefix);
        if (!wcsncmp(pszParameters, Action.Prefix, Length))
        {
            m_MovePin = Action.Move;
            m_AfterPin = Action.After;
            return pszParameters[Length] ? SHStrDupW(pszParameters + Length, &m_PinAnchor) : E_INVALIDARG;
        }
    }
    return S_OK;
}

STDMETHODIMP CFrequentCommand::SetPosition(POINT pt)
{
    return S_OK;
}

STDMETHODIMP CFrequentCommand::SetShowWindow(int nShow)
{
    return S_OK;
}

STDMETHODIMP CFrequentCommand::SetNoShowUI(BOOL fNoShowUI)
{
    return S_OK;
}

STDMETHODIMP CFrequentCommand::SetDirectory(LPCWSTR pszDirectory)
{
    return S_OK;
}

STDMETHODIMP CFrequentCommand::Execute()
{
    DWORD Count = 0;
    HRESULT hr;

    if (!m_Selection)
        return E_UNEXPECTED;
    if (m_PinAnchor)
        return QuickAccessInsertPins(m_Selection, m_PinAnchor, m_AfterPin, m_MovePin);
    hr = m_Selection->GetCount(&Count);
    for (DWORD i = 0; SUCCEEDED(hr) && i < Count; i++)
    {
        CComPtr<IShellItem> Item;
        CComHeapPtr<ITEMIDLIST> Target;

        hr = m_Selection->GetItemAt(i, &Item);
        if (FAILED(hr))
            break;
        if (IsQuickAccessFolderItem(Item))
            continue;
        hr = ResolvePinTarget(Item, &Target);
        if (SUCCEEDED(hr))
            hr = QuickAccessTogglePin(Target, m_UnpinOnly);
    }
    return hr;
}

STDMETHODIMP CFrequentCommand::SetSelection(IShellItemArray *psia)
{
    m_Selection = psia;
    return S_OK;
}

STDMETHODIMP CFrequentCommand::GetSelection(REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (!m_Selection)
        return E_FAIL;
    return m_Selection->QueryInterface(riid, ppv);
}

STDMETHODIMP CFrequentCommand::Initialize(LPCWSTR pszCommandName, IPropertyBag *ppb)
{
    return S_OK;
}

STDMETHODIMP CPinToFrequentCommand::GetState(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState)
{
    DWORD Count = 0;

    if (!pCmdState)
        return E_POINTER;
    *pCmdState = ECS_HIDDEN;
    if (!psiItemArray || FAILED(psiItemArray->GetCount(&Count)) || !Count)
        return S_OK;
    for (DWORD i = 0; i < Count; i++)
    {
        CComPtr<IShellItem> Item;
        SFGAOF Attributes = 0;

        if (FAILED(psiItemArray->GetItemAt(i, &Item)) ||
            FAILED(Item->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM, &Attributes)) ||
            (Attributes & (SFGAO_FOLDER | SFGAO_STREAM)) != SFGAO_FOLDER || IsQuickAccessFolderItem(Item) ||
            IsInQuickAccess(Item))
        {
            return S_OK;
        }
    }
    *pCmdState = ECS_ENABLED;
    return S_OK;
}
