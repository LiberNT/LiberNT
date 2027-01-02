/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder, an owner and a site around the menu band, which only exist in the test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "menuwindows.h"

#define HOST_REFERENCES \
    LONG References = 1; \
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; } \
    STDMETHODIMP_(ULONG) Release() override \
    { \
        LONG Left = --References; \
        if (!Left) \
            delete this; \
        return Left; \
    }

/* An object with one long interface, of which the test answers a few methods */
struct HOST_STUB
{
    void **Table;
    IUnknown *Owner;
    void *Methods[60];
};

static HRESULT HostStubQuery(HOST_STUB *Stub, REFIID Interface, void **Object)
{
    return Stub->Owner->QueryInterface(Interface, Object);
}
static ULONG HostStubAddRef(HOST_STUB *Stub) { return Stub->Owner->AddRef(); }
static ULONG HostStubRelease(HOST_STUB *Stub) { return Stub->Owner->Release(); }
static HRESULT HostStubMissing() { return E_NOTIMPL; }

template<class METHOD> static void HostSetMethod(HOST_STUB *Stub, METHOD Method, void *Function)
{
    ptrdiff_t Slot;

    /* A pointer to a virtual method is one more than its offset in the table */
    memcpy(&Slot, &Method, sizeof(Slot));
    Stub->Methods[(Slot - 1) / sizeof(void *)] = Function;
}

static void HostInitStub(HOST_STUB *Stub, IUnknown *Owner)
{
    Stub->Table = Stub->Methods;
    Stub->Owner = Owner;
    for (UINT i = 0; i < _countof(Stub->Methods); i++)
        Stub->Methods[i] = (void *)HostStubMissing;
    Stub->Methods[0] = (void *)HostStubQuery;
    Stub->Methods[1] = (void *)HostStubAddRef;
    Stub->Methods[2] = (void *)HostStubRelease;
}

static DWORD HostError;
EXTERN_C DWORD WINAPI GetLastError() { return HostError; }
EXTERN_C VOID WINAPI SetLastError(DWORD Error) { HostError = Error; }

/* Keys: how often each one was closed */
static UINT HostClosed[8];
#define HOST_KEY(Number) ((HKEY)(ULONG_PTR)(0x900 + (Number)))
EXTERN_C LONG WINAPI RegCloseKey(HKEY Key)
{
    UINT Index = (UINT)((ULONG_PTR)Key - 0x900);

    HOST_CHECK(Index < _countof(HostClosed));
    if (Index < _countof(HostClosed))
        HostClosed[Index]++;
    return ERROR_SUCCESS;
}

/* Item lists and texts. An item holds the number of its entry */
static int HostAllocated;
static BOOL HostNoMemory;

static LPITEMIDLIST HostItem(UINT Number)
{
    WORD *List = (WORD *)calloc(3, sizeof(WORD));

    HostAllocated++;
    List[0] = 2 * sizeof(WORD);
    List[1] = (WORD)Number;
    return (LPITEMIDLIST)List;
}
static UINT HostNumber(LPCVOID Item) { return Item ? ((const WORD *)Item)[1] : ~0U; }

/* The number of the item behind a button */
static UINT HostItemOf(const HOST_BUTTON &Button)
{
    SMDATA About = {};

    reinterpret_cast<const CMenuEntry *>(Button.Info.dwData)->Describe(&About);
    return HostNumber(About.pidlItem);
}

/* Places below one another are digits side by side */
EXTERN_C LPITEMIDLIST WINAPI ILCombine(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    return HostItem(HostNumber(First) * 10 + HostNumber(Second));
}

EXTERN_C BOOL WINAPI ILRemoveLastID(LPITEMIDLIST Item)
{
    ((WORD *)Item)[1] /= 10;
    return TRUE;
}
EXTERN_C LPITEMIDLIST WINAPI ILFindLastID(LPCITEMIDLIST Item)
{
    static WORD Last[3] = { 2 * sizeof(WORD) };

    Last[1] = (WORD)(HostNumber(Item) % 10);
    return (LPITEMIDLIST)Last;
}
EXTERN_C LPITEMIDLIST WINAPI ILClone(LPCITEMIDLIST Item)
{
    return Item && !HostNoMemory ? HostItem(HostNumber(Item)) : NULL;
}
EXTERN_C LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    HostAllocated++;
    return memset(malloc(Size), 0xCD, Size);
}
EXTERN_C VOID WINAPI CoTaskMemFree(LPVOID Memory)
{
    HostAllocated -= Memory != NULL;
    free(Memory);
}
EXTERN_C VOID WINAPI ILFree(LPITEMIDLIST Item) { CoTaskMemFree(Item); }

static BOOL HostNoText;
EXTERN_C HRESULT WINAPI StrRetToStrW(LPSTRRET Value, LPCITEMIDLIST, LPWSTR *Text)
{
    HOST_CHECK(Value->uType == STRRET_WSTR);
    if (HostNoText)
    {
        CoTaskMemFree(Value->pOleStr);
        *Text = NULL;
        return E_OUTOFMEMORY;
    }
    *Text = Value->pOleStr;
    return S_OK;
}

/* What the context menu hears while it is open */
static UINT HostForwarded;
static HRESULT HostForwardResult = S_OK;
EXTERN_C HRESULT WINAPI SHForwardContextMenuMsg(IUnknown *Menu, UINT Message, WPARAM, LPARAM, LRESULT *Result, BOOL Old)
{
    HOST_CHECK(Menu && Old);
    HostForwarded = Message;
    *Result = 55;
    return HostForwardResult;
}

/* The folder. The number of an item is that of its entry, plus one */
struct HOST_ENTRY
{
    PCWSTR Name;
    BOOL Folder;
};

static HOST_ENTRY HostEntries[8];
static UINT HostEntryCount;
static UINT HostHidden, HostNoName, HostNoCompare;
static HRESULT HostHiddenAnswer = S_OK;
static HRESULT HostEnumResult = S_OK, HostAttributes = S_OK, HostBind = S_OK, HostContextResult = S_OK;
static int HostFolders, HostEnumerators, HostContexts;
static UINT HostInvoked;
static DWORD HostInvokeMask;
static HRESULT HostQueryResult = S_OK;

class HostEnumerator : public IEnumIDList
{
    UINT m_Next = 0;

public:
    HostEnumerator() { HostEnumerators++; }
    virtual ~HostEnumerator() { HostEnumerators--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP Next(ULONG Count, LPITEMIDLIST *Item, ULONG *) override
    {
        HOST_CHECK(Count == 1);
        *Item = m_Next < HostEntryCount ? HostItem(m_Next + 1) : NULL;
        return m_Next++ < HostEntryCount ? S_OK : S_FALSE;
    }
    STDMETHODIMP Skip(ULONG) override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IEnumIDList **) override { return E_NOTIMPL; }
};

class HostContext : public IContextMenu
{
public:
    HostContext() { HostContexts++; }
    virtual ~HostContext() { HostContexts--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP QueryContextMenu(HMENU Menu, UINT Place, UINT First, UINT Last, UINT Flags) override
    {
        HOST_CHECK(GetMenuItemCount(Menu) == 0 && !Place && First == 2 && Last == 0x7FFF && Flags == CMF_NORMAL);
        return HostQueryResult;
    }
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override
    {
        HOST_CHECK(Info->cbSize == sizeof(*Info) && Info->nShow == SW_SHOWNORMAL && !Info->lpParameters && !Info->lpDirectory);
        HOST_CHECK(HostWindow(Info->hwnd) && HostWindow(Info->hwnd)->Class == HostButtons);
        HostInvoked = LOWORD(Info->lpVerb) + 1;
        HostInvokeMask = Info->fMask;
        return S_OK;
    }
    STDMETHODIMP GetCommandString(UINT_PTR, UINT, UINT *, LPSTR, UINT) override { return E_NOTIMPL; }
};

class HostFolder : public IShellFolder
{
public:
    UINT Number;

    HostFolder(UINT Id = 0) : Number(Id) { HostFolders++; }
    virtual ~HostFolder() { HostFolders--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualIID(Interface, IID_IShellFolder) && !IsEqualIID(Interface, IID_IUnknown))
            return E_NOINTERFACE;
        *Object = static_cast<IShellFolder *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP ParseDisplayName(HWND, IBindCtx *, LPWSTR, ULONG *, LPITEMIDLIST *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumObjects(HWND, DWORD Flags, IEnumIDList **Result) override
    {
        HOST_CHECK(Flags == (SHCONTF_FOLDERS | SHCONTF_NONFOLDERS));
        *Result = HostEnumResult == S_OK ? new HostEnumerator : NULL;
        return HostEnumResult;
    }
    STDMETHODIMP BindToObject(LPCITEMIDLIST Item, IBindCtx *, REFIID Interface, void **Object) override
    {
        CComPtr<HostFolder> Child;

        *Object = NULL;
        if (FAILED(HostBind))
            return HostBind;
        Child.Attach(new HostFolder(Number * 10 + HostNumber(Item)));
        return Child->QueryInterface(Interface, Object);
    }
    STDMETHODIMP BindToStorage(LPCITEMIDLIST, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, LPCITEMIDLIST First, LPCITEMIDLIST Second) override
    {
        if (HostNoCompare)
            return E_FAIL;
        return MAKE_HRESULT(0, 0, (USHORT)(SHORT)wcscmp(HostEntries[HostNumber(First) - 1].Name, HostEntries[HostNumber(Second) - 1].Name));
    }
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Flags) override
    {
        HOST_CHECK(Count == 1 && *Flags == SFGAO_FOLDER);
        if (SUCCEEDED(HostAttributes))
            *Flags = HostEntries[HostNumber(*Items) - 1].Folder ? SFGAO_FOLDER : 0;
        return HostAttributes;
    }
    STDMETHODIMP GetUIObjectOf(HWND, UINT Count, PCUITEMID_CHILD_ARRAY, REFIID Interface, UINT *, void **Object) override
    {
        HOST_CHECK(Count == 1 && IsEqualIID(Interface, IID_IContextMenu));
        *Object = SUCCEEDED(HostContextResult) ? static_cast<IContextMenu *>(new HostContext) : NULL;
        return HostContextResult;
    }
    STDMETHODIMP GetDisplayNameOf(LPCITEMIDLIST Item, DWORD Form, LPSTRRET Name) override
    {
        HOST_CHECK(Form == SHGDN_NORMAL || Form == SHGDN_FORPARSING);
        if (HostNumber(Item) == HostNoName)
            return E_FAIL;
        Name->uType = STRRET_WSTR;
        Name->pOleStr = (LPWSTR)CoTaskMemAlloc(MAX_PATH * sizeof(WCHAR));
        StringCchCopyW(Name->pOleStr, MAX_PATH, Form == SHGDN_FORPARSING ? L"C:\\" : L"");
        StringCchCatW(Name->pOleStr, MAX_PATH, HostEntries[HostNumber(Item) - 1].Name);
        return S_OK;
    }
    STDMETHODIMP SetNameOf(HWND, LPCITEMIDLIST, LPCWSTR, DWORD, LPITEMIDLIST *) override { return E_NOTIMPL; }
};

/* The folder around a place has the number without the last digit */
static BOOL HostNoParent;
EXTERN_C HRESULT WINAPI SHBindToParent(LPCITEMIDLIST Item, REFIID Interface, void **Object, LPCITEMIDLIST *)
{
    CComPtr<HostFolder> Folder;

    *Object = NULL;
    if (HostNoParent)
        return E_FAIL;
    Folder.Attach(new HostFolder(HostNumber(Item) / 10));
    return Folder->QueryInterface(Interface, Object);
}

/* The item that runs without its owner */
static UINT HostRan, HostRanIn;
EXTERN_C HRESULT WINAPI SHInvokeCommandWithFlagsAndSite(HWND, IUnknown *, IShellFolder *Folder, LPCITEMIDLIST Item, UINT Flags, LPCSTR Command)
{
    HOST_CHECK(!Flags && !Command);
    HostRan = HostNumber(Item);
    HostRanIn = static_cast<HostFolder *>(Folder)->Number;
    return S_OK;
}

/* Which icon an item has says its number */
EXTERN_C INT WINAPI SHMapPIDLToSystemImageListIndex(IShellFolder *, LPCITEMIDLIST Item, INT *) { return 50 + HostNumber(Item); }

/* Without a length the caller gets the place of the text, which has no end */
EXTERN_C int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Text, INT Length)
{
    static const WCHAR Resources[] = L"(Empty)Another";

    HOST_CHECK(Module == HOST_MODULE && Id == IDS_MENU_EMPTY && !Length);
    *(LPCWSTR *)Text = Resources;
    return 7;
}

/* The two image lists of the system. Each user of one holds a reference */
struct HOST_IMAGES : public IUnknown
{
    LONG References = 1;
    HOST_STUB List;

    HOST_IMAGES()
    {
        HostInitStub(&List, this);
        HostSetMethod(&List, &IImageList::GetIconSize, (void *)GetIconSize);
    }
    static HRESULT GetIconSize(HOST_STUB *Stub, int *Width, int *Height);
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override { return --References; }
};
static HOST_IMAGES HostImageLists[2];
static HRESULT HostImagesResult = S_OK;

HRESULT HOST_IMAGES::GetIconSize(HOST_STUB *Stub, int *Width, int *Height)
{
    *Width = *Height = Stub == &HostImageLists[SHIL_SMALL].List ? 16 : 32;
    return S_OK;
}

EXTERN_C HRESULT WINAPI SHGetImageList(int Size, REFIID, void **Object)
{
    HOST_CHECK(Size == SHIL_LARGE || Size == SHIL_SMALL);
    *Object = NULL;
    if (FAILED(HostImagesResult))
        return HostImagesResult;
    HostImageLists[Size].AddRef();
    *Object = &HostImageLists[Size].List;
    return S_OK;
}

/* The owner of the menu */
struct HOST_CALL
{
    UINT Message, Id, Item, Folder, Place;
    DWORD Mask;
};
static HOST_CALL HostCalls[512];
static UINT HostCallCount;
static DWORD HostItemFlags;
static HRESULT HostInfoResult = S_OK, HostObjectResult = S_OK, HostMenuResult = S_FALSE, HostBarResult = S_OK;
static UINT HostStrangers;

/* What the owner says about the items of a folder, and whether it runs them itself */
static DWORD HostItemAdded, HostItemRemoved;
static INT HostItemImage = -1;
static HRESULT HostRunResult = S_OK;

/* The owner says something else about one entry */
static UINT HostOddItem;
static DWORD HostOddFlags;

static BOOL HostIsCall(UINT Index, const HOST_CALL &Expected)
{
    return Index < HostCallCount && !memcmp(&HostCalls[Index], &Expected, sizeof(Expected));
}

static UINT HostCallsOf(UINT Message, UINT *Id = NULL, UINT *Item = NULL)
{
    UINT Count = 0;

    for (UINT i = 0; i < HostCallCount; i++)
    {
        if (HostCalls[i].Message != Message)
            continue;
        Count++;
        if (Id)
            *Id = HostCalls[i].Id;
        if (Item)
            *Item = HostCalls[i].Item;
    }
    return Count;
}

class HostOwner : public IShellMenuCallback
{
public:
    CComPtr<IShellMenu> Child;

    virtual ~HostOwner() {}
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP CallbackSM(LPSMDATA Data, UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        SMINFO *Info = (SMINFO *)lParam;

        assert(HostCallCount < _countof(HostCalls));
        HOST_CHECK(Data->punk && !Data->dwFlags);
        HostCalls[HostCallCount++] = { Message, Data->uId, HostNumber(Data->pidlItem), Data->psf ? static_cast<HostFolder *>(Data->psf)->Number : ~0U,
                                       HostNumber(Data->pidlFolder), Data->dwMask };
        if (Message != SMC_CREATE && Data->pvUserData != this)
            HostStrangers++;
        switch (Message)
        {
            case SMC_CREATE:
                *(void **)lParam = this;
                return S_OK;
            case SMC_INITMENU:
            case SMC_EXITMENU:
            case SMC_REFRESH:
                return HostMenuResult;
            case SMC_GETINFO:
                HOST_CHECK(Data->dwMask == SMDM_HMENU && Info->dwMask == (SMIM_TYPE | SMIM_FLAGS | SMIM_ICON) && !Info->iIcon);
                HOST_CHECK(Info->dwType == SMIT_STRING || (Info->dwType == SMIT_SEPARATOR && (Info->dwFlags & SMIF_DISABLED)));
                Info->iIcon = 100 + Data->uId;
                Info->dwFlags |= Data->uId == HostOddItem ? HostOddFlags : HostItemFlags;
                return HostInfoResult;
            case SMC_GETOBJECT:
            case SMC_GETSFOBJECT:
                if (FAILED(HostObjectResult))
                    return HostObjectResult;
                if (IsEqualIID(*(const IID *)wParam, IID_IShellMenu) && Child)
                    return Child->QueryInterface(IID_IShellMenu, (void **)lParam);
                if (!IsEqualIID(*(const IID *)wParam, IID_IContextMenu))
                    return S_FALSE;
                *(IContextMenu **)lParam = new HostContext;
                return S_OK;
            case SMC_SFEXEC:
                return HostRunResult;
            case SMC_GETSFINFO:
                HOST_CHECK(Info->dwMask == (SMIM_TYPE | SMIM_FLAGS) && Info->dwType == SMIT_STRING && Info->iIcon == -1);
                HOST_CHECK((Info->dwFlags & ~SMIF_SUBMENU) == (SMIF_ICON | SMIF_DROPTARGET));
                Info->dwFlags = (Info->dwFlags | HostItemAdded) & ~HostItemRemoved;
                Info->iIcon = HostItemImage;
                return HostInfoResult;
            case 0x10000000:
                return HostHidden >> HostNumber(Data->pidlItem) & 1 ? HostHiddenAnswer : S_FALSE;
        }
        return S_FALSE;
    }
};

/* The menu in which a band opens its next menu */
static UINT HostPopups, HostPopupFlags, HostSelects;
static int HostBars;
static POINTL HostPopupPoint;
static RECTL HostPopupExclude;
static CComPtr<IUnknown> HostPopupBand;

/* The window of a menu opens and closes */
static void (*HostWhileShown)(BOOL Show);

class HostPopup : public IUnknown
{
public:
    HOST_STUB Menu;

    HostPopup()
    {
        HostBars++;
        HostInitStub(&Menu, this);
        HostSetMethod(&Menu, &IMenuPopup::Popup, (void *)Popup);
        HostSetMethod(&Menu, &IMenuPopup::OnSelect, (void *)OnSelect);
    }
    virtual ~HostPopup() { HostBars--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override
    {
        *Object = &Menu;
        AddRef();
        return S_OK;
    }
    static HRESULT Popup(HOST_STUB *, POINTL *Point, RECTL *Exclude, DWORD Flags)
    {
        HostPopups++;
        HostPopupPoint = *Point;
        HostPopupExclude = *Exclude;
        HostPopupFlags = Flags;
        if (HostWhileShown)
            HostWhileShown(TRUE);
        return S_OK;
    }
    static HRESULT OnSelect(HOST_STUB *, DWORD Type)
    {
        HOST_CHECK(Type == MPOS_CANCELLEVEL);
        HostSelects++;
        if (HostWhileShown)
            HostWhileShown(FALSE);
        return S_OK;
    }
};

HRESULT PutMenuIntoWindow(IUnknown *Menu, IMenuPopup **Window)
{
    CComPtr<HostPopup> Popup;

    *Window = NULL;
    if (FAILED(HostBarResult))
        return HostBarResult;
    HostPopupBand = Menu;
    Popup.Attach(new HostPopup);
    return Popup->QueryInterface(IID_PPV_ARGS(Window));
}

/* The menu that shows the band. It can close when an item is chosen */
static IDockingWindow *HostClosing;
static DWORD HostParentSelect;
static UINT HostParentSelects;
static BOOL HostHasParent, HostLetsGo;

class HostParent : public IUnknown
{
public:
    HOST_STUB Menu;

    HostParent()
    {
        HostInitStub(&Menu, this);
        HostSetMethod(&Menu, &IMenuPopup::OnSelect, (void *)OnSelect);
    }
    virtual ~HostParent() {}
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = &Menu; AddRef(); return S_OK; }
    static HRESULT OnSelect(HOST_STUB *, DWORD Type)
    {
        HostParentSelects++;
        HostParentSelect = Type;
        if (HostClosing && (Type == MPOS_EXECUTE || Type == MPOS_FULLCANCEL || Type == MPOS_CANCELLEVEL))
        {
            HostClosing->CloseDW(0);
            if (HostLetsGo)
                HostClosing->Release();
        }
        return S_OK;
    }
};

/* What the window around a menu hears from it */
static UINT HostFrames, HostSizes, HostShows;

class HostListener : public IOleCommandTarget
{
public:
    virtual ~HostListener() {}
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP QueryStatus(const GUID *, ULONG, OLECMD *, OLECMDTEXT *) override { return E_NOTIMPL; }
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *, VARIANT *) override
    {
        HOST_CHECK(IsEqualGUID(*Group, CGID_MenuDeskBar) && Command >= 2 && Command <= 4);
        HOST_CHECK(Command != 4 || !Option || HostFlat);
        HostSizes += Command == 2;
        HostShows += Command == 3;
        HostFrames += Command == 4 && Option;
        return S_OK;
    }
};

EXTERN_C HRESULT WINAPI IUnknown_QueryService(IUnknown *, REFGUID Service, REFIID Interface, void **Object)
{
    CComPtr<HostParent> Parent;

    *Object = NULL;
    if (!IsEqualGUID(Service, SID_SMenuPopup))
        return E_NOINTERFACE;
    if (IsEqualIID(Interface, IID_IOleCommandTarget))
    {
        *Object = static_cast<IOleCommandTarget *>(new HostListener);
        return S_OK;
    }
    if (!HostHasParent || !IsEqualIID(Interface, IID_IMenuPopup))
        return E_NOINTERFACE;
    Parent.Attach(new HostParent);
    return Parent->QueryInterface(Interface, Object);
}
/* A menu bar tells its site that it needs another place, and every menu begins with the old frame */
EXTERN_C HRESULT WINAPI IUnknown_Exec(IUnknown *, REFGUID Group, DWORD Command, DWORD Option, VARIANT *, VARIANT *)
{
    HOST_CHECK(!Option && (IsEqualGUID(Group, CGID_DeskBand) ? Command == DBID_BANDINFOCHANGED : IsEqualGUID(Group, CGID_MenuDeskBar) && Command == 4));
    HostSizes += Command == DBID_BANDINFOCHANGED;
    return S_OK;
}
EXTERN_C HRESULT WINAPI IUnknown_SetSite(IUnknown *, IUnknown *) { return S_OK; }

/* Where the next menu opens */
static POINT HostSitePlace = { 1000, 500 };

class HostSite : public IOleWindow
{
public:
    HWND Window;
    BOOL Lost = FALSE;

    HostSite() { Window = HostCreate(HostPlain, NULL, WS_VISIBLE, 0, HostSitePlace.x, HostSitePlace.y, 300, 200); }
    virtual ~HostSite() { DestroyWindow(Window); }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (!IsEqualIID(Interface, IID_IOleWindow) && !IsEqualIID(Interface, IID_IUnknown))
            return E_NOINTERFACE;
        *Object = static_cast<IOleWindow *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP GetWindow(HWND *Result) override { *Result = Window; return Lost ? E_FAIL : S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
};

#define MENU_BAR (SMINIT_TOPLEVEL | SMINIT_HORIZONTAL)

/* A menu band and what it lives in */
struct HOST_BAND
{
    CComPtr<HostSite> Site;
    CComPtr<HostOwner> Owner;
    CComObject<CShellMenuBand> *Band = NULL;
    HMENU Menu = NULL;

    HOST_BAND(DWORD Flags = SMINIT_VERTICAL, UINT Ancestor = 8)
    {
        Owner.Attach(new HostOwner);
        CComObject<CShellMenuBand>::CreateInstance(&Band);
        Band->AddRef();
        HOST_CHECK(Band->Initialize(Owner, 7, Ancestor, Flags) == S_OK);
    }

    HRESULT SetFolder(UINT Number = 0, HKEY Key = NULL, DWORD Flags = SMSET_TOP, UINT Item = 0)
    {
        CComPtr<HostFolder> Folder;
        CComHeapPtr<ITEMIDLIST> List;

        Folder.Attach(new HostFolder(Number));
        if (Item)
            List.Attach(HostItem(Item));
        return Band->SetShellFolder(Folder, List, Key, Flags);
    }

    void Open()
    {
        RECT Room = { 0, 0, 300, 200 };

        Site.Attach(new HostSite);
        HostForeground = Site->Window;
        HOST_CHECK(Band->SetSite(Site) == S_OK);
        HOST_CHECK(SUCCEEDED(Band->ShowDW(TRUE)));
        HOST_CHECK(Band->OnPosRectChangeDB(&Room) == S_OK);
    }

    /* The window with the buttons: the first one, or the one after it */
    HWND Bar(UINT Index = 0)
    {
        for (UINT i = 0; i < HostWindowCount; i++)
        {
            if (HostWindows[i].Alive && HostWindows[i].Class == HostButtons && !Index--)
                return HostHandle(i);
        }
        return NULL;
    }
    HOST_WINDOW *Buttons(UINT Index = 0) { return HostWindow(Bar(Index)); }

    LRESULT Notify(HWND From, NMHDR *Header, UINT Code, HRESULT *Result = NULL)
    {
        LRESULT Answer = 0;
        HRESULT hr;

        Header->hwndFrom = From;
        Header->code = Code;
        hr = Band->OnWinEvent(From, WM_NOTIFY, 0, (LPARAM)Header, &Answer);
        if (Result)
            *Result = hr;
        return Answer;
    }

    /* Lets go of everything. Nothing may be left */
    void Finish(BOOL Close = TRUE)
    {
        LONG Left;

        if (Close)
            Band->CloseDW(0);
        Left = HostLetsGo ? 0 : Band->Release();
        HOST_CHECK_MSG(!Left, "%d references", Left);
        Band = NULL;
        Owner.Release();
        Site.Release();
        HostPopupBand.Release();
        HOST_CHECK(!HostAliveWindows(HostButtons) && !HostAliveWindows(HostPager) && !HostAliveWindows(HostPlain));
        HOST_CHECK_MSG(!HostFolders && !HostEnumerators && !HostContexts && !HostBars, "%d folders, %d enumerators, %d context menus, %d bars",
                       HostFolders, HostEnumerators, HostContexts, HostBars);
        HOST_CHECK_MSG(!HostAllocated && !HostBlocks, "%d items, %u blocks", HostAllocated, HostBlocks);
        HOST_CHECK(!HostFonts && !HostMenus);
        HOST_CHECK(!HostHooks[0].Procedure && !HostHooks[1].Procedure && !HostCapture);
    }
};

static HWND HostSiteOf(HWND Window)
{
    while (GetParent(Window))
        Window = GetParent(Window);
    return Window;
}

/* The site hands a message to the band whose window it is */
static HOST_BAND *HostCurrent;
static LRESULT HostNotifySite(HWND From, UINT Message, WPARAM wParam, LPARAM lParam)
{
    LRESULT Result = 0;

    if (HostCurrent && HostCurrent->Band)
        HostCurrent->Band->OnWinEvent(From, Message, wParam, lParam, &Result);
    return Result;
}
