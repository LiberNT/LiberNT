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
static UINT HostNumberOf(DWORD_PTR Item) { return HostNumber((LPCVOID)Item); }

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

/* A sorted list. The headers read the count from its start */
struct _DPA
{
    int Count;
    void *Items[40];
};
static UINT HostLists;
EXTERN_C HDPA WINAPI DPA_Create(INT)
{
    HostLists++;
    return (HDPA)calloc(1, sizeof(_DPA));
}
EXTERN_C BOOL WINAPI DPA_Destroy(HDPA List)
{
    HostLists--;
    free(List);
    return TRUE;
}
EXTERN_C PVOID WINAPI DPA_GetPtr(HDPA List, INT_PTR Index)
{
    return Index >= 0 && Index < List->Count ? List->Items[Index] : NULL;
}
EXTERN_C BOOL WINAPI DPA_SetPtr(HDPA List, INT Index, PVOID Item)
{
    HOST_CHECK(Index >= 0 && Index < List->Count);
    List->Items[Index] = Item;
    return TRUE;
}
EXTERN_C INT WINAPI DPA_InsertPtr(HDPA List, INT, PVOID Item)
{
    List->Items[List->Count] = Item;
    return List->Count++;
}
EXTERN_C BOOL WINAPI DPA_Sort(HDPA List, PFNDPACOMPARE Compare, LPARAM Parameter)
{
    for (int i = 1; i < List->Count; i++)
    {
        for (int k = i; k > 0 && Compare(List->Items[k - 1], List->Items[k], Parameter) > 0; k--)
        {
            void *Item = List->Items[k];

            List->Items[k] = List->Items[k - 1];
            List->Items[k - 1] = Item;
        }
    }
    return TRUE;
}
EXTERN_C VOID WINAPI DPA_DestroyCallback(HDPA List, PFNDPAENUMCALLBACK Function, PVOID Parameter)
{
    for (int i = 0; i < List->Count; i++)
        Function(List->Items[i], Parameter);
    DPA_Destroy(List);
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
static HRESULT HostEnumResult = S_OK, HostAttributes = S_OK, HostBind = S_OK, HostContextResult = S_OK;
static int HostFolders, HostEnumerators, HostContexts;
static UINT HostInvoked;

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
    STDMETHODIMP QueryContextMenu(HMENU, UINT, UINT, UINT, UINT) override { return S_OK; }
    STDMETHODIMP InvokeCommand(LPCMINVOKECOMMANDINFO Info) override { HostInvoked = LOWORD(Info->lpVerb) + 1; return S_OK; }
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
    STDMETHODIMP GetDisplayNameOf(LPCITEMIDLIST Item, DWORD, LPSTRRET Name) override
    {
        PCWSTR Text = HostEntries[HostNumber(Item) - 1].Name;
        const size_t Size = (wcslen(Text) + 1) * sizeof(WCHAR);

        if (HostNumber(Item) == HostNoName)
            return E_FAIL;
        HostAllocated++;
        Name->uType = STRRET_WSTR;
        Name->pOleStr = (LPWSTR)memcpy(malloc(Size), Text, Size);
        return S_OK;
    }
    STDMETHODIMP SetNameOf(HWND, LPCITEMIDLIST, LPCWSTR, DWORD, LPITEMIDLIST *) override { return E_NOTIMPL; }
};

/* Which icon an item has says its number */
EXTERN_C INT WINAPI SHMapPIDLToSystemImageListIndex(IShellFolder *, LPCITEMIDLIST Item, INT *) { return 50 + HostNumber(Item); }

/* The programs folder can hide the administrative tools */
static BOOL HostAdminTools = TRUE;
static UINT HostPrograms;
EXTERN_C BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST Item, LPWSTR Path)
{
    if (!Item)
        return FALSE;
    StringCchPrintfW(Path, MAX_PATH, L"C:\\folder%c", L'0' + HostNumber(Item));
    return TRUE;
}
EXTERN_C BOOL WINAPI SHGetSpecialFolderPathW(HWND, LPWSTR Path, int Id, BOOL)
{
    HOST_CHECK(Id == CSIDL_COMMON_PROGRAMS || Id == CSIDL_PROGRAMS);
    StringCchPrintfW(Path, MAX_PATH, L"C:\\Folder%c", Id == CSIDL_PROGRAMS ? L'0' + HostPrograms : L'x');
    return TRUE;
}
EXTERN_C BOOL WINAPI SHRegGetBoolUSValueW(LPCWSTR, LPCWSTR Value, BOOL, BOOL Default)
{
    HOST_CHECK(!wcscmp(Value, L"StartMenuAdminTools") && Default);
    return HostAdminTools;
}
EXTERN_C int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Text, INT Length)
{
    HOST_CHECK(Module == (HINSTANCE)2);
    StringCchCopyW(Text, Length, Id == IDS_ADMINISTRATIVETOOLS ? L"tools" : L"(Empty)");
    return lstrlenW(Text);
}

/* The two image lists of the system. Each user of one holds a reference */
struct HOST_IMAGES : public IUnknown
{
    LONG References = 1;
    HOST_STUB List;

    HOST_IMAGES() { HostInitStub(&List, this); }
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++References; }
    STDMETHODIMP_(ULONG) Release() override { return --References; }
};
static HOST_IMAGES HostImageLists[2];
static HRESULT HostImagesResult = S_OK;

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
    UINT Message, Id, Item;
};
static HOST_CALL HostCalls[64];
static UINT HostCallCount;
static DWORD HostItemFlags;
static HRESULT HostInfoResult = S_OK, HostObjectResult = S_OK, HostMenuResult = S_FALSE, HostBarResult = S_OK;
static UINT HostStrangers;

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
        HostCalls[HostCallCount++] = { Message, Data->uId, HostNumber(Data->pidlItem) };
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
                HOST_CHECK(Data->dwMask == SMDM_HMENU && Info->dwMask == (SMIM_ICON | SMIM_FLAGS));
                Info->iIcon = 100 + Data->uId;
                Info->dwFlags = HostItemFlags;
                return HostInfoResult;
            case SMC_GETOBJECT:
                if (FAILED(HostObjectResult))
                    return HostObjectResult;
                if (IsEqualIID(*(const IID *)wParam, IID_IShellMenu) && Child)
                    return Child->QueryInterface(IID_IShellMenu, (void **)lParam);
                if (!IsEqualIID(*(const IID *)wParam, IID_IContextMenu))
                    return S_FALSE;
                *(IContextMenu **)lParam = new HostContext;
                return S_OK;
            case 0x10000000:
                return HostHidden >> HostNumber(Data->pidlItem) & 1 ? S_OK : S_FALSE;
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

class HostPopup : public IUnknown
{
public:
    HOST_STUB Menu, Site;

    HostPopup()
    {
        HostBars++;
        HostInitStub(&Menu, this);
        HostInitStub(&Site, this);
        HostSetMethod(&Menu, &IDeskBar::SetClient, (void *)SetClient);
        HostSetMethod(&Menu, &IMenuPopup::Popup, (void *)Popup);
        HostSetMethod(&Menu, &IMenuPopup::OnSelect, (void *)OnSelect);
        HostSetMethod(&Site, &IBandSite::AddBand, (void *)AddBand);
    }
    virtual ~HostPopup() { HostBars--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = IsEqualIID(Interface, IID_IBandSite) ? &Site : &Menu;
        AddRef();
        return S_OK;
    }
    static HRESULT SetClient(HOST_STUB *, IUnknown *) { return S_OK; }
    static HRESULT AddBand(HOST_STUB *, IUnknown *Band)
    {
        HostPopupBand = Band;
        return S_OK;
    }
    static HRESULT Popup(HOST_STUB *, POINTL *Point, RECTL *Exclude, DWORD Flags)
    {
        HostPopups++;
        HostPopupPoint = *Point;
        HostPopupExclude = *Exclude;
        HostPopupFlags = Flags;
        return S_OK;
    }
    static HRESULT OnSelect(HOST_STUB *, DWORD Type)
    {
        HOST_CHECK(Type == MPOS_CANCELLEVEL);
        HostSelects++;
        return S_OK;
    }
};

HRESULT WINAPI RSHELL_CMenuDeskBar_CreateInstance(REFIID Interface, LPVOID *Object)
{
    CComPtr<HostPopup> Bar;

    if (FAILED(HostBarResult))
        return HostBarResult;
    Bar.Attach(new HostPopup);
    return Bar->QueryInterface(Interface, Object);
}
HRESULT WINAPI RSHELL_CMenuSite_CreateInstance(REFIID Interface, LPVOID *Object)
{
    return RSHELL_CMenuDeskBar_CreateInstance(Interface, Object);
}

/* The menu that shows the band. It can close when an item is chosen */
static IDockingWindow *HostClosing;
static DWORD HostParentSelect;
static UINT HostParentSelects, HostThemes;
static BOOL HostHasParent;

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
        if (HostClosing && Type == MPOS_EXECUTE)
            HostClosing->CloseDW(0);
        return S_OK;
    }
};

EXTERN_C HRESULT WINAPI IUnknown_QueryService(IUnknown *, REFGUID Service, REFIID Interface, void **Object)
{
    CComPtr<HostParent> Parent;

    *Object = NULL;
    if (!HostHasParent || !IsEqualGUID(Service, SID_SMenuPopup) || !IsEqualIID(Interface, IID_IMenuPopup))
        return E_NOINTERFACE;
    Parent.Attach(new HostParent);
    return Parent->QueryInterface(Interface, Object);
}
EXTERN_C HRESULT WINAPI IUnknown_QueryServiceExec(IUnknown *, REFGUID, const GUID *, DWORD Id, DWORD Flat, VARIANT *, VARIANT *)
{
    HOST_CHECK(Id == 4 && (BOOL)Flat == HostFlat);
    HostThemes++;
    return S_OK;
}
EXTERN_C HRESULT WINAPI IUnknown_SetSite(IUnknown *, IUnknown *) { return S_OK; }

/* The hooks of the menus are not part of these tests */
CMenuFocusManager *CMenuFocusManager::AcquireManager() { return NULL; }
void CMenuFocusManager::ReleaseManager(CMenuFocusManager *) {}
HRESULT CMenuFocusManager::PushMenuBar(CMenuBand *) { return S_OK; }
HRESULT CMenuFocusManager::PopMenuBar(CMenuBand *) { return S_OK; }
HRESULT CMenuFocusManager::PushMenuPopup(CMenuBand *) { return S_OK; }
HRESULT CMenuFocusManager::PopMenuPopup(CMenuBand *) { return S_OK; }
HRESULT CMenuFocusManager::PushTrackedPopup(HMENU) { return S_OK; }
HRESULT CMenuFocusManager::PopTrackedPopup(HMENU) { return S_OK; }

class HostSite : public IOleWindow
{
public:
    HWND Window;
    BOOL Lost = FALSE;

    HostSite() { Window = HostCreate(HostPlain, NULL, WS_VISIBLE, 0, 1000, 500, 300, 200); }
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

class HostModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};
static HostModule HostAtlModule;

#define MENU_BAR (SMINIT_TOPLEVEL | SMINIT_HORIZONTAL)

/* A menu band and what it lives in */
struct HOST_BAND
{
    CComPtr<HostSite> Site;
    CComPtr<HostOwner> Owner;
    CComObject<CMenuBand> *Band = NULL;
    HMENU Menu = NULL;

    HOST_BAND(DWORD Flags = SMINIT_VERTICAL, UINT Ancestor = 8)
    {
        Owner.Attach(new HostOwner);
        CComObject<CMenuBand>::CreateInstance(&Band);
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
        Site.Attach(new HostSite);
        HostForeground = Site->Window;
        HOST_CHECK(Band->SetSite(Site) == S_OK);
        HOST_CHECK(SUCCEEDED(Band->ShowDW(TRUE)));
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
        Left = Band->Release();
        HOST_CHECK_MSG(!Left, "%d references", Left);
        Band = NULL;
        Owner.Release();
        Site.Release();
        HostPopupBand.Release();
        HOST_CHECK(!HostAliveWindows(HostButtons) && !HostAliveWindows(HostPager) && !HostAliveWindows(HostPlain));
        HOST_CHECK_MSG(!HostFolders && !HostEnumerators && !HostContexts && !HostBars, "%d folders, %d enumerators, %d context menus, %d bars",
                       HostFolders, HostEnumerators, HostContexts, HostBars);
        HOST_CHECK_MSG(!HostAllocated && !HostBlocks && !HostLists, "%d items, %u blocks, %u lists", HostAllocated, HostBlocks, HostLists);
        HOST_CHECK(!HostFonts && !HostMenus);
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

/* Each case has a process of its own: one that dies is one failure */
static void HostRun(PCSTR Name, void (*Case)())
{
    static UINT *Shared = (UINT *)mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int Status = 0;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Shared[0] = Shared[1] = Shared[2] = 0;
    Child = fork();
    if (!Child)
    {
        prctl(PR_SET_DUMPABLE, 0);
        HostChecks = HostCheckFailures = 0;
        Case();
        HOST_CHECK_MSG(!HostObjects, "%d objects", HostObjects);
        Shared[0] = HostChecks;
        Shared[1] = HostCheckFailures;
        Shared[2] = 1;
        fflush(stderr);
        _exit(0);
    }
    waitpid(Child, &Status, 0);
    HostChecks += Shared[0];
    HostCheckFailures += Shared[1];
    HOST_CHECK_MSG(Shared[2] == 1, "%s ended with status %x", Name, Status);
}
#define HOST_RUN(Case) HostRun(#Case, Case)
