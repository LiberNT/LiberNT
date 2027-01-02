/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Several folders shown as one: which of them is asked, and what becomes of damaged items
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define HOST_MERGED_FOLDER
#include "menuhost.h"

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

#define ALL_ITEMS (SHCONTF_FOLDERS | SHCONTF_NONFOLDERS)

EXTERN_C VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *) {}
EXTERN_C BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return FALSE; }

/* ---------------------------------------------------------------- memory and item lists */

static int HostAllocated, HostAllowed = -1;

EXTERN_C LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    if (!HostAllowed)
        return NULL;
    HostAllowed--;
    HostAllocated++;
    return memset(malloc(Size), 0xCD, Size);
}
EXTERN_C VOID WINAPI CoTaskMemFree(LPVOID Memory)
{
    HostAllocated -= Memory != NULL;
    free(Memory);
}
EXTERN_C VOID WINAPI ILFree(LPITEMIDLIST List) { CoTaskMemFree(List); }
EXTERN_C LPITEMIDLIST WINAPI ILGetNext(LPCITEMIDLIST List) { return (LPITEMIDLIST)((BYTE *)List + List->mkid.cb); }

static UINT HostSize(LPCITEMIDLIST List)
{
    UINT Size = 0;

    while (((const ITEMIDLIST *)((const BYTE *)List + Size))->mkid.cb)
        Size += ((const ITEMIDLIST *)((const BYTE *)List + Size))->mkid.cb;
    return Size;
}
static LPITEMIDLIST HostJoin(LPCITEMIDLIST First, UINT FirstSize, LPCITEMIDLIST Second, UINT SecondSize)
{
    BYTE *List = (BYTE *)CoTaskMemAlloc(FirstSize + SecondSize + sizeof(USHORT));

    if (!List)
        return NULL;
    memcpy(List, First, FirstSize);
    memcpy(List + FirstSize, Second, SecondSize);
    memset(List + FirstSize + SecondSize, 0, sizeof(USHORT));
    return (LPITEMIDLIST)List;
}
EXTERN_C LPITEMIDLIST WINAPI ILClone(LPCITEMIDLIST List) { return List ? HostJoin(List, HostSize(List), List, 0) : NULL; }
EXTERN_C LPITEMIDLIST WINAPI ILCloneFirst(LPCITEMIDLIST List) { return HostJoin(List, List->mkid.cb, List, 0); }
EXTERN_C LPITEMIDLIST WINAPI ILCombine(LPCITEMIDLIST First, LPCITEMIDLIST Second) { return HostJoin(First, HostSize(First), Second, HostSize(Second)); }
EXTERN_C BOOL WINAPI ILIsEqual(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    return HostSize(First) == HostSize(Second) && !memcmp(First, Second, HostSize(First));
}

/* ---------------------------------------------------------------- texts and paths */

static LPWSTR HostCopyText(PCWSTR Text)
{
    const size_t Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    PVOID Copy = CoTaskMemAlloc(Size);

    return Copy ? (LPWSTR)memcpy(Copy, Text, Size) : NULL;
}
static int HostCompare(PCWSTR First, PCWSTR Second)
{
    while (*First && towlower(*First) == towlower(*Second))
    {
        First++;
        Second++;
    }
    return (int)towlower(*First) - (int)towlower(*Second);
}
EXTERN_C HRESULT WINAPI SHStrDupW(LPCWSTR Text, LPWSTR *Copy)
{
    *Copy = HostCopyText(Text);
    return *Copy ? S_OK : E_OUTOFMEMORY;
}
EXTERN_C HRESULT WINAPI StrRetToStrW(LPSTRRET Value, LPCITEMIDLIST, LPWSTR *Text)
{
    *Text = Value->uType == STRRET_WSTR ? Value->pOleStr : HostCopyText(L"offset");
    return *Text ? S_OK : E_OUTOFMEMORY;
}
EXTERN_C int WINAPI CompareStringOrdinal(LPCWSTR First, INT, LPCWSTR Second, INT, BOOL)
{
    const int Order = HostCompare(First, Second);

    return Order < 0 ? CSTR_LESS_THAN : Order ? CSTR_GREATER_THAN : CSTR_EQUAL;
}
EXTERN_C INT WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return HostCompare(First, Second); }
EXTERN_C LPWSTR WINAPI StrChrW(LPCWSTR Text, WCHAR Character) { return (LPWSTR)wcschr(Text, Character); }
EXTERN_C LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path) { return (LPWSTR)wcsrchr(Path, '\\') + 1; }
EXTERN_C BOOL WINAPI PathAppendW(LPWSTR Path, LPCWSTR Name) { wcscat(wcscat(Path, L"\\"), Name); return TRUE; }

/* ---------------------------------------------------------------- the sources */

struct HOST_ENTRY
{
    PCWSTR Name;
    SFGAOF Attributes;
};

static const HOST_ENTRY HostFirst[] =
{
    { L"Both", SFGAO_FOLDER }, { L"same.txt", SFGAO_HIDDEN }, { L"one.txt", 0 }, { L"Mixed", SFGAO_FOLDER }, { L"Left", SFGAO_FOLDER },
    { L"pack.zip", SFGAO_FOLDER | SFGAO_STREAM }
};
static const HOST_ENTRY HostSecond[] =
{
    { L"zed.txt", 0 }, { L"both", SFGAO_FOLDER }, { L"same.txt", 0 }, { L"mixed", 0 }, { L"Nowhere", SFGAO_FOLDER }
};
static const HOST_ENTRY HostBelow[] = { { L"deep.txt", 0 } };

static int HostFolders;
static CHAR HostAsked[200];
static BOOL HostOnDisk, HostPathIsFile;
static WCHAR HostParsed[40];
static DWORD HostDescribed(IBindCtx *);

static void HostAsk(CHAR Who, PCSTR What)
{
    const size_t Used = strlen(HostAsked);

    snprintf(HostAsked + Used, sizeof(HostAsked) - Used, "%c.%s ", Who, What);
}
#define HOST_ASKED(Expected) \
    do { \
        HOST_CHECK_MSG(!strcmp(HostAsked, Expected), "asked '%s', expected '%s'", HostAsked, Expected); \
        HostAsked[0] = 0; \
    } while (0)

/* Two bytes say whose item it is and which one */
static LPITEMIDLIST HostItem(CHAR Who, UINT Index)
{
    BYTE *List = (BYTE *)CoTaskMemAlloc(6);

    if (!List)
        return NULL;
    memset(List, 0, 6);
    List[0] = 4;
    List[2] = Who;
    List[3] = Index;
    return (LPITEMIDLIST)List;
}

class HostFolder : public IShellFolder2, public IPersistFolder2, public IStorage
{
public:
    CHAR Who;
    const HOST_ENTRY *Entries;
    UINT Count;

    HostFolder(CHAR Name, const HOST_ENTRY *List, UINT Size) : Who(Name), Entries(List), Count(Size) { HostFolders++; }
    virtual ~HostFolder() { HostFolders--; }
    HOST_REFERENCES

    UINT Find(LPCITEMIDLIST Item)
    {
        HOST_CHECK(Item->mkid.cb == 4 && ((const BYTE *)Item)[2] == Who && ((const BYTE *)Item)[3] < 100);
        return ((const BYTE *)Item)[3];
    }
    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        if (IsEqualIID(Interface, IID_IShellFolder) || IsEqualIID(Interface, IID_IShellFolder2) || IsEqualIID(Interface, IID_IUnknown))
            *Object = static_cast<IShellFolder2 *>(this);
        else if (IsEqualIID(Interface, IID_IPersistFolder2))
            *Object = static_cast<IPersistFolder2 *>(this);
        else if (IsEqualIID(Interface, IID_IStorage))
            *Object = static_cast<IStorage *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    class CItems : public IEnumIDList
    {
    public:
        CComPtr<HostFolder> Folder;
        UINT Next_ = 0;

        HOST_REFERENCES
        virtual ~CItems() {}
        STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
        STDMETHODIMP Next(ULONG Number, LPITEMIDLIST *Item, ULONG *) override
        {
            HOST_CHECK(Number == 1);
            if (Next_ == Folder->Count)
                return S_FALSE;
            *Item = HostItem(Folder->Who, Next_++);
            return *Item ? S_OK : E_OUTOFMEMORY;
        }
        STDMETHODIMP Skip(ULONG) override { return E_NOTIMPL; }
        STDMETHODIMP Reset() override { return E_NOTIMPL; }
        STDMETHODIMP Clone(IEnumIDList **) override { return E_NOTIMPL; }
    };

    STDMETHODIMP EnumObjects(HWND, SHCONTF Flags, IEnumIDList **Result) override
    {
        CItems *Items = new CItems;

        HOST_CHECK((Flags & (ALL_ITEMS | SHCONTF_INCLUDEHIDDEN)) == (ALL_ITEMS | SHCONTF_INCLUDEHIDDEN));
        Items->Folder = this;
        *Result = Items;
        return S_OK;
    }
    STDMETHODIMP ParseDisplayName(HWND, IBindCtx *Context, LPWSTR Name, ULONG *, LPITEMIDLIST *Item, ULONG *) override
    {
        *Item = NULL;
        if (Context)
        {
            HOST_CHECK(HostDescribed(Context) == FILE_ATTRIBUTE_DIRECTORY);
            wcscpy(HostParsed, Name);
            *Item = HostItem(Who, 50);
            return S_OK;
        }
        for (UINT i = 0; i < Count; i++)
        {
            if (!HostCompare(Name, Entries[i].Name))
                return (*Item = HostItem(Who, i)) ? S_OK : E_OUTOFMEMORY;
        }
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }
    STDMETHODIMP BindToObject(LPCITEMIDLIST Item, IBindCtx *, REFIID Interface, void **Object) override
    {
        CComPtr<HostFolder> Child;
        const UINT Index = Find(Item);

        HostAsk(Who, "bind");
        *Object = NULL;
        if (Index < Count && !(Entries[Index].Attributes & SFGAO_FOLDER))
            return E_NOTIMPL;
        Child.Attach(new HostFolder(Index < Count && Entries[Index].Name[0] == 'N' ? '?' : (CHAR)tolower(Who), HostBelow, Index < Count));
        return Child->QueryInterface(Interface, Object);
    }
    STDMETHODIMP BindToStorage(LPCITEMIDLIST, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, LPCITEMIDLIST First, LPCITEMIDLIST Second) override
    {
        HostAsk(Who, "compare");
        return MAKE_HRESULT(0, 0, (USHORT)(SHORT)((int)Find(First) - (int)Find(Second)));
    }
    STDMETHODIMP CreateViewObject(HWND, REFIID Interface, void **) override
    {
        HostAsk(Who, IsEqualIID(Interface, IID_IDropTarget) ? "drop" : "view");
        return S_OK;
    }
    STDMETHODIMP GetAttributesOf(UINT Number, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Flags) override
    {
        HOST_CHECK(Number == 1);
        *Flags &= Entries[Find(Items[0])].Attributes;
        return S_OK;
    }
    STDMETHODIMP GetUIObjectOf(HWND, UINT Number, PCUITEMID_CHILD_ARRAY Items, REFIID, UINT *, void **) override
    {
        HostAsk(Who, Number == 1 ? "object" : "objects");
        for (UINT i = 0; i < Number; i++)
            Find(Items[i]);
        return S_OK;
    }
    STDMETHODIMP GetDisplayNameOf(LPCITEMIDLIST Item, DWORD Kind, LPSTRRET Name) override
    {
        if (Kind == SHGDN_FORPARSING)
        {
            Name->uType = STRRET_OFFSET;
            Name->uOffset = 2;
            return S_OK;
        }
        Name->uType = STRRET_WSTR;
        Name->pOleStr = HostCopyText(Entries[Find(Item)].Name);
        return Name->pOleStr ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP SetNameOf(HWND, LPCITEMIDLIST Item, LPCWSTR, DWORD, LPITEMIDLIST *NewItem) override
    {
        HOST_CHECK(!NewItem);
        HostAsk(Who, "rename");
        Find(Item);
        return S_OK;
    }
    STDMETHODIMP GetDefaultSearchGUID(GUID *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumSearches(IEnumExtraSearch **) override { return E_NOTIMPL; }
    STDMETHODIMP GetDefaultColumn(DWORD, ULONG *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP GetDefaultColumnState(UINT, SHCOLSTATEF *) override { HostAsk(Who, "state"); return S_OK; }
    STDMETHODIMP GetDetailsEx(LPCITEMIDLIST Item, const SHCOLUMNID *, VARIANT *) override { Find(Item); HostAsk(Who, "value"); return S_OK; }
    STDMETHODIMP GetDetailsOf(LPCITEMIDLIST Item, UINT, SHELLDETAILS *Details) override
    {
        HostAsk(Who, Item ? "details" : "heading");
        Details->str.uType = STRRET_OFFSET;
        return S_OK;
    }
    STDMETHODIMP MapColumnToSCID(UINT, SHCOLUMNID *) override { HostAsk(Who, "column"); return S_OK; }

    STDMETHODIMP GetClassID(CLSID *) override { return E_NOTIMPL; }
    STDMETHODIMP Initialize(LPCITEMIDLIST) override { return E_NOTIMPL; }
    STDMETHODIMP GetCurFolder(LPITEMIDLIST *List) override { *List = HostItem(Who, 200); return *List ? S_OK : E_OUTOFMEMORY; }

    HRESULT Element(PCWSTR Name, PCSTR What)
    {
        HostAsk(Who, What);
        for (UINT i = 0; i < Count; i++)
        {
            if (!HostCompare(Name, Entries[i].Name))
                return S_OK;
        }
        return Name[0] == '!' ? E_ACCESSDENIED : STG_E_FILENOTFOUND;
    }
    STDMETHODIMP CreateStream(LPCWSTR, DWORD, DWORD, DWORD, IStream **) override { HostAsk(Who, "create"); return S_OK; }
    STDMETHODIMP OpenStream(LPCWSTR Name, void *, DWORD, DWORD, IStream **) override { return Element(Name, "open"); }
    STDMETHODIMP CreateStorage(LPCWSTR, DWORD, DWORD, DWORD, IStorage **) override { HostAsk(Who, "folder"); return S_OK; }
    STDMETHODIMP OpenStorage(LPCWSTR Name, IStorage *, DWORD, SNB, DWORD, IStorage **) override { return Element(Name, "enter"); }
    STDMETHODIMP CopyTo(DWORD, const IID *, SNB, IStorage *) override { return E_NOTIMPL; }
    STDMETHODIMP MoveElementTo(LPCWSTR Name, IStorage *, LPCWSTR, DWORD) override { return Element(Name, "move"); }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP EnumElements(DWORD, void *, DWORD, IEnumSTATSTG **) override { return E_NOTIMPL; }
    STDMETHODIMP DestroyElement(LPCWSTR Name) override { return Element(Name, "delete"); }
    STDMETHODIMP RenameElement(LPCWSTR Name, LPCWSTR) override { return Element(Name, "rename"); }
    STDMETHODIMP SetElementTimes(LPCWSTR, const FILETIME *, const FILETIME *, const FILETIME *) override { return E_NOTIMPL; }
    STDMETHODIMP SetClass(REFCLSID) override { return E_NOTIMPL; }
    STDMETHODIMP SetStateBits(DWORD, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOTIMPL; }
};

/* ---------------------------------------------------------------- what the shell does for it */

/* A folder with this name does not know where it is */
EXTERN_C HRESULT WINAPI SHGetIDListFromObject(IUnknown *Object, LPITEMIDLIST *List)
{
    CComPtr<IPersistFolder2> Place;

    *List = NULL;
    Object->QueryInterface(IID_IPersistFolder2, (void **)&Place);
    return static_cast<HostFolder *>(Place.p)->Who == '?' ? E_NOINTERFACE : Place->GetCurFolder(List);
}
EXTERN_C BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST List, LPWSTR Path)
{
    wcscpy(Path, L"C:\\x");
    Path[3] = ((const BYTE *)List)[2];
    return HostOnDisk;
}
EXTERN_C BOOL WINAPI PathFileExistsW(LPCWSTR) { return HostPathIsFile; }
EXTERN_C BOOL WINAPI PathIsDirectoryW(LPCWSTR) { return FALSE; }

static int HostContexts;
class HostContext : public IBindCtx
{
    CComPtr<IUnknown> m_Object;

public:
    HostContext() { HostContexts++; }
    virtual ~HostContext() { HostContexts--; }
    HOST_REFERENCES
    STDMETHODIMP QueryInterface(REFIID, void **Object) override { *Object = NULL; return E_NOINTERFACE; }
    STDMETHODIMP RegisterObjectBound(IUnknown *) override { return E_NOTIMPL; }
    STDMETHODIMP RevokeObjectBound(IUnknown *) override { return E_NOTIMPL; }
    STDMETHODIMP ReleaseBoundObjects() override { return E_NOTIMPL; }
    STDMETHODIMP SetBindOptions(BIND_OPTS *) override { return E_NOTIMPL; }
    STDMETHODIMP GetBindOptions(BIND_OPTS *) override { return E_NOTIMPL; }
    STDMETHODIMP GetRunningObjectTable(IRunningObjectTable **) override { return E_NOTIMPL; }
    STDMETHODIMP RegisterObjectParam(LPOLESTR Name, IUnknown *Object) override
    {
        HOST_CHECK(!wcscmp(Name, STR_FILE_SYS_BIND_DATA));
        m_Object = Object;
        return S_OK;
    }
    STDMETHODIMP GetObjectParam(LPOLESTR, IUnknown **Object) override { return m_Object->QueryInterface(IID_IUnknown, (void **)Object); }
    STDMETHODIMP EnumObjectParam(IEnumString **) override { return E_NOTIMPL; }
    STDMETHODIMP RevokeObjectParam(LPOLESTR) override { return E_NOTIMPL; }
};
EXTERN_C HRESULT WINAPI CreateBindCtx(DWORD, IBindCtx **Context)
{
    *Context = new HostContext;
    return S_OK;
}

/* A parser that gets a description of the name believes it */
static DWORD HostDescribed(IBindCtx *Context)
{
    CComPtr<IFileSystemBindData> Description;
    CComPtr<IUnknown> Object;
    WIN32_FIND_DATAW Data;

    HOST_CHECK(Context->GetObjectParam(NULL, &Object) == S_OK);
    HOST_CHECK(Object->QueryInterface(IID_IFileSystemBindData, (void **)&Description) == S_OK);
    HOST_CHECK(Description->GetFindData(&Data) == S_OK);
    return Data.dwFileAttributes;
}

static UINT HostDataItems, HostMenuItems;
static LPCITEMIDLIST HostMenuPlace;
EXTERN_C HRESULT WINAPI SHCreateDataObject(LPCITEMIDLIST Folder, UINT Count, PCUITEMID_CHILD_ARRAY, IDataObject *, REFIID, void **)
{
    HOST_CHECK(Folder != NULL);
    HostDataItems = Count;
    return S_OK;
}
EXTERN_C HRESULT WINAPI SHCreateDefaultContextMenu(const DEFCONTEXTMENU *Menu, REFIID, void **)
{
    HostMenuItems = Menu->cidl;
    HostMenuPlace = Menu->pidlFolder;
    return S_OK;
}
EXTERN_C HRESULT WINAPI SHCreateShellFolderView(const SFV_CREATE *, IShellView **) { HostAsk('-', "view"); return S_OK; }

/* ---------------------------------------------------------------- the tests */

static const GUID HostIds[] = { { 1 }, { 2 } };

struct HOST_MERGED
{
    CComObject<CMergedShellFolder> *Folder = NULL;
    CComPtr<HostFolder> First, Second;

    HOST_MERGED(ULONG FirstFlags = 0, ULONG SecondFlags = 0)
    {
        First.Attach(new HostFolder('A', HostFirst, ARRAYSIZE(HostFirst)));
        Second.Attach(new HostFolder('B', HostSecond, ARRAYSIZE(HostSecond)));
        CComObject<CMergedShellFolder>::CreateInstance(&Folder);
        Folder->AddRef();
        Add(First, 0, FirstFlags);
        Add(Second, 1, SecondFlags);
    }
    ~HOST_MERGED()
    {
        HOST_CHECK(!Folder->Release());
        First.Release();
        Second.Release();
        HOST_CHECK_MSG(!HostFolders && !HostAllocated && !HostContexts, "left: %d folders, %d blocks, %d contexts", HostFolders, HostAllocated, HostContexts);
    }

    void Add(HostFolder *Source, UINT Number, ULONG Flags)
    {
        LPITEMIDLIST Place = HostItem(Source->Who, 200);

        HOST_CHECK(Folder->AddNameSpace(&HostIds[Number], static_cast<IShellFolder2 *>(Source), Place, Flags, Number + 7) == S_OK);
        ILFree(Place);
    }

    LPITEMIDLIST Find(PCWSTR Name, HRESULT Expected = S_OK)
    {
        WCHAR Copy[40];
        LPITEMIDLIST Item = (LPITEMIDLIST)1;
        HRESULT hr;

        wcscpy(Copy, Name);
        hr = Folder->ParseDisplayName(NULL, NULL, Copy, NULL, &Item, NULL);
        HOST_CHECK_MSG(hr == Expected && !Item == FAILED(hr), "%ls: %x", Name, (UINT)hr);
        return Item;
    }

    CComHeapPtr<WCHAR> Names;
    void List(SHCONTF Flags, PCWSTR Expected)
    {
        CComPtr<IEnumIDList> Items;
        LPITEMIDLIST Item;
        WCHAR All[200] = L"";
        STRRET Name;

        HOST_CHECK(Folder->EnumObjects(NULL, Flags, &Items) == S_OK);
        while (Items->Next(1, &Item, NULL) == S_OK)
        {
            HOST_CHECK(Folder->GetDisplayNameOf(Item, SHGDN_INFOLDER, &Name) == S_OK);
            wcscat(wcscat(All, Name.pOleStr), L" ");
            CoTaskMemFree(Name.pOleStr);
            ILFree(Item);
        }
        HOST_CHECK_MSG(!wcscmp(All, Expected), "'%ls', expected '%ls'", All, Expected);
    }
};

static void TestList()
{
    HOST_MERGED Merged;
    CComPtr<IEnumIDList> Items;
    CComPtr<IEnumSTATSTG> Elements;
    LPITEMIDLIST Item[8];
    STATSTG Element[3];
    ULONG Count;

    Merged.List(ALL_ITEMS, L"mixed one.txt zed.txt Both Left Mixed Nowhere pack.zip ");
    Merged.List(ALL_ITEMS | SHCONTF_INCLUDEHIDDEN, L"mixed one.txt same.txt zed.txt Both Left Mixed Nowhere pack.zip ");
    Merged.List(SHCONTF_NONFOLDERS, L"mixed one.txt zed.txt ");
    /* One of them is hidden. It counts, but the next one is still taken */
    HOST_CHECK(Merged.Folder->EnumObjects(NULL, SHCONTF_NONFOLDERS, &Items) == S_OK);
    HOST_CHECK(Items->Next(4, Item, &Count) == S_FALSE && Count == 3);
    HOST_CHECK(Items->Next(1, &Item[3], &Count) == S_FALSE && !Count);
    for (UINT i = 0; i < 3; i++)
        ILFree(Item[i]);
    HOST_CHECK(Items->Reset() == S_OK && Items->Skip(~0U) == S_OK && Items->Next(1, Item, NULL) == S_FALSE);
    HOST_CHECK(Items->Next(2, Item, NULL) == E_INVALIDARG && Items->Next(0, Item, &Count) == E_INVALIDARG);

    HOST_CHECK(Merged.Folder->EnumElements(0, NULL, 0, &Elements) == S_OK);
    HOST_CHECK(Elements->Skip(3) == S_OK && Elements->Next(3, Element, &Count) == S_OK && Count == 3);
    HOST_CHECK(Element[0].type == STGTY_STREAM && !wcscmp(Element[0].pwcsName, L"zed.txt"));
    HOST_CHECK(Element[1].type == STGTY_STORAGE && !wcscmp(Element[1].pwcsName, L"Both"));
    for (UINT i = 0; i < 3; i++)
        CoTaskMemFree(Element[i].pwcsName);
}

/* Without memory there are fewer items, and nothing is left behind */
static void TestNoMemory()
{
    for (int Allowed = 0; Allowed < 60; Allowed++)
    {
        HOST_MERGED Merged;
        CComPtr<IEnumIDList> Items;
        LPITEMIDLIST Item = NULL, Found = NULL;
        WCHAR Name[] = L"both";
        ULONG Count;

        HostAllowed = Allowed;
        if (SUCCEEDED(Merged.Folder->ParseDisplayName(NULL, NULL, Name, NULL, &Found, NULL)))
            HOST_CHECK(Found != NULL);
        else
            HOST_CHECK(!Found);
        HOST_CHECK(Merged.Folder->EnumObjects(NULL, ALL_ITEMS, &Items) == S_OK);
        while (Items->Next(1, &Item, &Count) == S_OK)
            ILFree(Item);
        HOST_CHECK(!Count);
        HostAllowed = -1;
        ILFree(Found);
    }
}

/* Who is asked for what, depending on the flags of the second source */
static void TestRoles()
{
    static const struct
    {
        ULONG Flags;
        PCSTR Asked;
    } Cases[] =
    {
        { 0, "A.compare A.value A.details A.heading A.state A.column A.rename A.object A.drop A.create A.folder A.open " },
        { 0x0100, "A.compare A.value A.details A.heading A.state A.column A.rename A.object B.drop B.create B.folder B.open " },
        { 0x0400, "A.compare A.value A.details A.heading A.state A.column A.rename A.object A.drop B.view A.create A.folder A.open " },
        { 0x1000, "B.compare B.value B.details B.heading B.state B.column B.rename A.object A.drop A.create A.folder A.open " },
        { 0x2000, "A.compare A.value A.details A.heading A.state A.column A.rename B.object A.drop A.create A.folder A.open " },
        { 0xC200, "A.compare A.value A.details A.heading A.state A.column A.rename A.object A.drop A.create A.folder A.open " },
        { 0xFF00, "B.compare B.value B.details B.heading B.state B.column B.rename B.object B.drop B.view B.create B.folder B.open " },
    };

    for (UINT i = 0; i < ARRAYSIZE(Cases); i++)
    {
        HOST_MERGED Merged(0, Cases[i].Flags);
        LPITEMIDLIST Item = Merged.Find(L"same.txt");
        PCUITEMID_CHILD Child = Item;
        SFGAOF Attributes = SFGAO_HIDDEN;
        SHELLDETAILS Details;
        PVOID Object = NULL;
        CComPtr<IStream> Stream;
        CComPtr<IStorage> Storage;

        HostAsked[0] = 0;
        HOST_CHECK(Merged.Folder->CompareIDs(0, Item, Item) == S_OK);
        HOST_CHECK(Merged.Folder->GetDetailsEx(Item, NULL, NULL) == S_OK);
        HOST_CHECK(Merged.Folder->GetDetailsOf(Item, 0, &Details) == S_OK && Details.str.uType == STRRET_WSTR);
        CoTaskMemFree(Details.str.pOleStr);
        HOST_CHECK(Merged.Folder->GetDetailsOf(NULL, 0, &Details) == S_OK);
        HOST_CHECK(Merged.Folder->GetDefaultColumnState(0, NULL) == S_OK && Merged.Folder->MapColumnToSCID(0, NULL) == S_OK);
        HOST_CHECK(Merged.Folder->SetNameOf(NULL, Item, L"new", 0, NULL) == S_OK);
        HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 1, &Child, IID_IQueryInfo, NULL, &Object) == S_OK);
        HOST_CHECK(Merged.Folder->CreateViewObject(NULL, IID_IDropTarget, &Object) == S_OK);
        HOST_CHECK(Merged.Folder->CreateViewObject(NULL, IID_IContextMenu, &Object) == (Cases[i].Flags & 0x0400 ? S_OK : E_FAIL));
        HOST_CHECK(Merged.Folder->CreateStream(L"new", 0, 0, 0, &Stream) == S_OK && Merged.Folder->CreateStorage(L"new", 0, 0, 0, &Storage) == S_OK);
        HOST_CHECK(Merged.Folder->OpenStream(L"same.txt", NULL, 0, 0, &Stream) == S_OK);
        HOST_ASKED(Cases[i].Asked);
        HOST_CHECK(Merged.Folder->GetAttributesOf(1, &Child, &Attributes) == S_OK && !Attributes == ((Cases[i].Flags & 0x1800) == 0x1800));
        ILFree(Item);
    }
}

/* Every source that has the element can do it. Another error than that it is missing ends the search */
static void TestElements()
{
    HOST_MERGED Merged;
    CComPtr<IStorage> Storage;

    HostAsked[0] = 0;
    HOST_CHECK(Merged.Folder->DestroyElement(L"zed.txt") == S_OK);
    HOST_ASKED("A.delete A.delete B.delete ");
    HOST_CHECK(Merged.Folder->RenameElement(L"!", L"x") == E_ACCESSDENIED);
    HOST_ASKED("A.rename ");
    HOST_CHECK(Merged.Folder->MoveElementTo(L"none", NULL, L"x", 0) == STG_E_FILENOTFOUND);
    HOST_CHECK(Merged.Folder->OpenStorage(L"Nowhere", NULL, 0, NULL, 0, &Storage) == S_OK);
}

/* What is below a folder in two sources, in one, in one on a disk, and where no folder can say its place */
static void TestBelow()
{
    static const struct
    {
        PCWSTR Name;
        BOOL OnDisk, IsFile;
        PCSTR Asked;
        PCWSTR Parsed;
        INT Sources;
    } Cases[] =
    {
        { L"Both", FALSE, FALSE, "A.bind B.bind ", L"", 2 },
        { L"Left", FALSE, FALSE, "A.bind ", L"", 1 },
        { L"Left", TRUE, FALSE, "A.bind B.bind ", L"Left", 2 },
        { L"Left", TRUE, TRUE, "A.bind ", L"", 1 },
        { L"Mixed", FALSE, FALSE, "A.bind B.bind ", L"", 1 },
        { L"Nowhere", FALSE, FALSE, "B.bind B.bind ", L"", 0 },
        { L"pack.zip", FALSE, FALSE, "A.bind ", L"", 0 },
    };

    for (UINT i = 0; i < ARRAYSIZE(Cases); i++)
    {
        HOST_MERGED Merged(3, 4);
        LPITEMIDLIST Item = Merged.Find(Cases[i].Name);
        CComPtr<IShellFolder> Child;
        CComPtr<IAugmentedShellFolder> Again;
        GUID Id;

        HostAsked[0] = HostParsed[0] = 0;
        HostOnDisk = Cases[i].OnDisk;
        HostPathIsFile = Cases[i].IsFile;
        HOST_CHECK(Merged.Folder->BindToObject(Item, NULL, IID_IShellFolder, (void **)&Child) == S_OK);
        HOST_ASKED(Cases[i].Asked);
        HOST_CHECK(!wcscmp(HostParsed, Cases[i].Parsed));
        HOST_CHECK(SUCCEEDED(Child->QueryInterface(IID_IAugmentedShellFolder, (void **)&Again)) == (Cases[i].Sources != 0));
        if (Again)
        {
            HOST_CHECK_MSG(static_cast<CMergedShellFolder *>(Again.p)->GetSourceCount() == Cases[i].Sources, "case %u", i);
            HOST_CHECK(static_cast<CMergedShellFolder *>(Again.p)->GetSource(0)->Flags == 3);
            HOST_CHECK(Again->QueryNameSpace(0, &Id, NULL) == S_OK && IsEqualGUID(Id, HostIds[0]));
        }
        ILFree(Item);
    }
    HostOnDisk = HostPathIsFile = FALSE;
}

/* A name with a backslash goes on in the folder, and so does a list with two items */
static void TestPath()
{
    HOST_MERGED Merged;
    CComPtr<IShellFolder> Folder;
    CComPtr<IPersistFolder2> Place;
    LPITEMIDLIST Item = Merged.Find(L"Both\\deep.txt"), Other = Merged.Find(L"Both\\"), Where = NULL, Own = HostItem('M', 1);
    SHORT Order;

    HOST_CHECK(ILGetNext(Item)->mkid.cb && !ILGetNext(ILGetNext(Item))->mkid.cb && !ILGetNext(Other)->mkid.cb);
    HOST_CHECK(Merged.Folder->CompareIDs(0, Item, Item) == S_OK);
    Order = (SHORT)HRESULT_CODE(Merged.Folder->CompareIDs(0, Item, Other));
    HOST_CHECK(Order > 0);
    HOST_CHECK(Merged.Folder->BindToObject(Item, NULL, IID_IShellFolder, (void **)&Folder) == E_NOTIMPL && !Folder);
    ILFree(Merged.Find(L"Both\\none", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)));
    ILFree(Merged.Find(L"none\\deep.txt", HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)));

    /* The place of the folder below follows from its own */
    HOST_CHECK(Merged.Folder->GetCurFolder(&Where) == S_FALSE && !Where);
    HOST_CHECK(Merged.Folder->Initialize(Own) == S_OK);
    HOST_CHECK(Merged.Folder->BindToStorage(Other, NULL, IID_IPersistFolder2, (void **)&Place) == S_OK);
    HOST_CHECK(Place->GetCurFolder(&Where) == S_OK && !memcmp(Where, Own, 4) && ILIsEqual(ILGetNext(Where), Other));
    Place.Release();
    ILFree(Where);
    ILFree(Own);
    ILFree(Item);
    ILFree(Other);
}

/* Several items: a source gets its own ones, and a mixture has the menu and the data of this folder */
static void TestSelection()
{
    HOST_MERGED Merged;
    LPITEMIDLIST One = Merged.Find(L"one.txt"), Same = Merged.Find(L"same.txt"), Zed = Merged.Find(L"zed.txt"), Own = HostItem('M', 1);
    PCUITEMID_CHILD Items[] = { One, Same, Zed };
    PVOID Object;

    HostAsked[0] = 0;
    HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 2, Items, IID_IContextMenu, NULL, &Object) == S_OK);
    HOST_ASKED("A.objects ");
    HOST_CHECK(Merged.Folder->Initialize(Own) == S_OK);
    HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 3, Items, IID_IContextMenu, NULL, &Object) == S_OK && HostMenuItems == 3);
    HOST_CHECK(HostMenuPlace && !memcmp(HostMenuPlace, Own, 4));
    HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 3, Items, IID_IDataObject, NULL, &Object) == S_OK && HostDataItems == 3);
    HOST_ASKED("");
    HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 3, Items, IID_IQueryInfo, NULL, &Object) == S_OK);
    HOST_ASKED("A.object ");
    HOST_CHECK(Merged.Folder->GetUIObjectOf(NULL, 0, Items, IID_IQueryInfo, NULL, &Object) == E_INVALIDARG);
    HOST_CHECK(Merged.Folder->CreateViewObject(NULL, IID_IShellView, &Object) == S_OK);
    HOST_ASKED("-.view ");
    ILFree(Own);
    ILFree(One);
    ILFree(Same);
    ILFree(Zed);
}

/* An item with a wrong size, source or count is not from here. Every byte of it lies in front of memory that cannot be read */
static void TestDamaged()
{
    const SIZE_T Page = 4096;
    BYTE *Pages = (BYTE *)mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_MERGED Merged;
    LPITEMIDLIST Good = Merged.Find(L"same.txt");
    const UINT Size = Good->mkid.cb + sizeof(USHORT);
    BYTE *Copy = Pages + Page - Size;
    UINT Refused = 0;

    mprotect(Pages + Page, Page, PROT_NONE);
    for (UINT Offset = 0; Offset < Size - sizeof(USHORT); Offset++)
    {
        static const BYTE Values[] = { 0, 1, 2, 3, 0x7F, 0xFF };

        for (UINT i = 0; i < ARRAYSIZE(Values); i++)
        {
            LONG Found = 77;
            IShellFolder *Folders[2];
            LPITEMIDLIST Places[2], Items[2];
            GUID Id;

            memcpy(Copy, Good, Size);
            /* A list is never longer than its memory. How long an item in it is, only its owner knows */
            if (Offset < sizeof(USHORT) && Values[i] >= Copy[Offset])
                continue;
            Copy[Offset] = Values[i];
            if (Merged.Folder->GetNameSpaceID((LPCITEMIDLIST)Copy, &Id) != S_OK)
                Refused++;
            Merged.Folder->UnWrapIDList((LPCITEMIDLIST)Copy, 2, Folders, Places, Items, &Found);
            HOST_CHECK(Found >= 0 && Found <= 2);
            for (LONG k = 0; k < Found; k++)
            {
                Folders[k]->Release();
                ILFree(Places[k]);
                ILFree(Items[k]);
            }
        }
    }
    HOST_CHECK_MSG(Refused > 40, "%u refused", Refused);
    HOST_CHECK(Merged.Folder->GetNameSpaceID(NULL, NULL) == E_INVALIDARG);
    ILFree(Good);
    munmap(Pages, 2 * Page);
}

/* A source that is added again keeps its number. Flags, name and group are those of the last time */
static void TestSources()
{
    HOST_MERGED Merged;
    LPITEMIDLIST Same = Merged.Find(L"same.txt"), Zed = Merged.Find(L"zed.txt");
    CComPtr<IShellFolder> Folder;
    ULONG Number = 77;
    DWORD Flags = 77;
    UINT Group;
    GUID Id;

    Merged.Add(Merged.First, 1, 0xFF00);
    HOST_CHECK(Merged.Folder->GetSourceCount() == 2 && Merged.Folder->GetSource(0)->Flags == 0xFF00);
    HOST_CHECK(Merged.Folder->EnumNameSpace(1, &Number) == S_OK && Number == 1);
    HOST_CHECK(Merged.Folder->EnumNameSpace(2, &Number) == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));
    HOST_CHECK(Merged.Folder->QueryNameSpace(0, &Id, &Folder) == S_OK && IsEqualGUID(Id, HostIds[1]));
    HOST_CHECK(Folder == static_cast<IShellFolder2 *>(Merged.First.p) && Merged.Folder->QueryNameSpace(2, &Id, NULL) == E_INVALIDARG);
    HOST_CHECK(Merged.Folder->GetNameSpaceGroupID(Same, &Group) == S_OK && Group == 8);
    HOST_CHECK(Merged.Folder->GetFlagsForChild(Same, HostIds[1], &Flags) == S_OK && !Flags);
    HOST_CHECK(Merged.Folder->GetFlagsForChild(Same, HostIds[0], &Flags) == E_INVALIDARG);
    HOST_CHECK(Merged.Folder->UnWrapIDList(Same, 0, NULL, NULL, NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Merged.Folder->UnWrapIDList(Same, 2, NULL, NULL, NULL, NULL) == S_OK);
    HOST_CHECK(Merged.Folder->UnWrapIDList(Zed, 2, NULL, NULL, NULL, NULL) == S_FALSE);
    Folder.Release();
    ILFree(Same);
    ILFree(Zed);
}

int main()
{
    HOST_RUN(TestList);
    HOST_RUN(TestNoMemory);
    HOST_RUN(TestRoles);
    HOST_RUN(TestElements);
    HOST_RUN(TestBelow);
    HOST_RUN(TestPath);
    HOST_RUN(TestSelection);
    HOST_RUN(TestDamaged);
    HOST_RUN(TestSources);
    return HOST_CHECK_DONE();
}
