/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The objects around a file system folder, and how a test makes folders and items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

class CHostModule : public CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) { return S_OK; }
};
static CHostModule HostModule;

/* What a call of the folder asked the rest of the shell for */
static struct
{
    unsigned Views, Menus, Drops, DataObjects, Handlers, Loads, Streams, Operations;
    WCHAR DropPath[TEXT_ROOM], LoadPath[TEXT_ROOM], Source[TEXT_ROOM], Target[TEXT_ROOM], NormalIcon[TEXT_ROOM],
        DefaultIcon[TEXT_ROOM], OpenIcon[TEXT_ROOM], CacheIcon[TEXT_ROOM], StreamPath[TEXT_ROOM];
    int NormalIndex, DefaultIndex, OpenIndex, CacheIndex;
    UINT IconFlags, MenuItems;
} Asked;

static HRESULT LoadResult = S_OK, InitializeResult = S_OK;
static CLSID KnownClass, DocumentClass;
static LONG DummiesAlive, MenusOpen;
static BOOL MenusFail;
static const WCHAR *UserChoice;

class CDummy : public IUnknown
{
    LONG References;

public:
    CDummy() : References(1) { DummiesAlive++; }
    virtual ~CDummy() { DummiesAlive--; }
    STDMETHODIMP_(ULONG) AddRef() { return ++References; }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG Left = --References;
        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP QueryInterface(REFIID, void **Object)
    {
        AddRef();
        *Object = this;
        return S_OK;
    }
};

class CHandler : public IPersistFile, public IExtractIconW, public IDropTarget
{
    LONG References;

public:
    CHandler() : References(1) { DummiesAlive++; }
    virtual ~CHandler() { DummiesAlive--; }
    STDMETHODIMP_(ULONG) AddRef() { return ++References; }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG Left = --References;
        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        *Object = NULL;
        if (IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, IID_IPersistFile))
            *Object = static_cast<IPersistFile *>(this);
        else if (IsEqualIID(Id, IID_IExtractIconW))
            *Object = static_cast<IExtractIconW *>(this);
        else if (IsEqualIID(Id, IID_IDropTarget))
            *Object = static_cast<IDropTarget *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP GetClassID(CLSID *Class) { *Class = KnownClass; return S_OK; }
    STDMETHODIMP IsDirty() { return S_FALSE; }
    STDMETHODIMP Load(LPCOLESTR Path, DWORD)
    {
        Asked.Loads++;
        wcscpy(Asked.LoadPath, Path);
        return LoadResult;
    }
    STDMETHODIMP Save(LPCOLESTR, BOOL) { return E_NOTIMPL; }
    STDMETHODIMP SaveCompleted(LPCOLESTR) { return E_NOTIMPL; }
    STDMETHODIMP GetCurFile(LPOLESTR *) { return E_NOTIMPL; }
    STDMETHODIMP GetIconLocation(UINT, PWSTR File, UINT Count, int *Index, UINT *Flags)
    {
        *Index = 7;
        *Flags = 0;
        return StringCchCopyW(File, Count, L"C:\\handler.dll");
    }
    STDMETHODIMP Extract(PCWSTR, UINT, HICON *, HICON *, UINT) { return S_FALSE; }
    STDMETHODIMP DragEnter(IDataObject *, DWORD, POINTL, DWORD *) { return S_OK; }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD *) { return S_OK; }
    STDMETHODIMP DragLeave() { return S_OK; }
    STDMETHODIMP Drop(IDataObject *, DWORD, POINTL, DWORD *) { return S_OK; }
};

class CDefaultIcon : public IDefaultExtractIconInit, public IExtractIconW
{
    LONG References;

    static HRESULT Keep(WCHAR *Target, int *Known, LPCWSTR File, int Index)
    {
        wcscpy(Target, File);
        *Known = Index;
        return S_OK;
    }

public:
    CDefaultIcon() : References(1) { DummiesAlive++; }
    virtual ~CDefaultIcon() { DummiesAlive--; }
    STDMETHODIMP_(ULONG) AddRef() { return ++References; }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG Left = --References;
        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        *Object = NULL;
        if (IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, IID_IDefaultExtractIconInit))
            *Object = static_cast<IDefaultExtractIconInit *>(this);
        else if (IsEqualIID(Id, IID_IExtractIconW))
            *Object = static_cast<IExtractIconW *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP SetFlags(UINT Flags) { Asked.IconFlags = Flags; return S_OK; }
    STDMETHODIMP SetKey(HKEY) { return S_OK; }
    STDMETHODIMP SetNormalIcon(LPCWSTR File, int Index) { return Keep(Asked.NormalIcon, &Asked.NormalIndex, File, Index); }
    STDMETHODIMP SetOpenIcon(LPCWSTR File, int Index) { return Keep(Asked.OpenIcon, &Asked.OpenIndex, File, Index); }
    STDMETHODIMP SetShortcutIcon(LPCWSTR, int) { return S_OK; }
    STDMETHODIMP SetDefaultIcon(LPCWSTR File, int Index) { return Keep(Asked.DefaultIcon, &Asked.DefaultIndex, File, Index); }
    STDMETHODIMP GetIconLocation(UINT, PWSTR File, UINT Count, int *Index, UINT *Flags)
    {
        *Index = Asked.NormalIndex;
        *Flags = Asked.IconFlags;
        return StringCchCopyW(File, Count, Asked.NormalIcon);
    }
    STDMETHODIMP Extract(PCWSTR, UINT, HICON *, HICON *, UINT) { return S_FALSE; }
};

/* A stream that knows its file, so that a copy gives the target the size of its source */
class CHostStream : public IStream
{
    LONG References;
    HOST_FILE *File;

public:
    CHostStream(HOST_FILE *Opened) : References(1), File(Opened) { DummiesAlive++; }
    virtual ~CHostStream() { DummiesAlive--; }
    STDMETHODIMP_(ULONG) AddRef() { return ++References; }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG Left = --References;
        if (!Left)
            delete this;
        return Left;
    }
    STDMETHODIMP QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
    STDMETHODIMP Read(void *, ULONG, ULONG *) { return E_NOTIMPL; }
    STDMETHODIMP Write(const void *, ULONG, ULONG *) { return E_NOTIMPL; }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *Target, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *)
    {
        static_cast<CHostStream *>(Target)->File->Size = File->Size;
        return S_OK;
    }
    STDMETHODIMP Commit(DWORD) { return S_OK; }
    STDMETHODIMP Revert() { return S_OK; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) { return E_NOTIMPL; }
};

class CBag : public IPropertyBag
{
public:
    const WCHAR *Name, *Text;
    WCHAR Written[TEXT_ROOM];

    CBag(const WCHAR *Known, const WCHAR *Value) : Name(Known), Text(Value) { Written[0] = 0; }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
    STDMETHODIMP Read(LPCOLESTR, VARIANT *, IErrorLog *) { return E_NOTIMPL; }
    STDMETHODIMP Write(LPCOLESTR, VARIANT *) { return E_NOTIMPL; }
};

static LPITEMIDLIST MakeItem(const WCHAR *Name, DWORD Attributes, DWORD Size = 1, const WCHAR *Short = L"")
{
    WIN32_FIND_DATAW Data = {};

    lstrcpynW(Data.cFileName, Name, _countof(Data.cFileName));
    lstrcpynW(Data.cAlternateFileName, Short, _countof(Data.cAlternateFileName));
    Data.dwFileAttributes = Attributes;
    Data.nFileSizeLow = Size;
    Data.ftLastWriteTime.dwHighDateTime = 0x5a210000;
    return _ILCreateFromFindDataW(&Data);
}

static LPITEMIDLIST MakeList(const WCHAR *Path)
{
    WCHAR Part[TEXT_ROOM];
    LPITEMIDLIST List = _ILCreateDrive(Path), Item, Longer;
    const WCHAR *Slash = wcschr(Path, '\\');

    while (Slash && Slash[1])
    {
        const WCHAR *Name = Slash + 1;

        Slash = wcschr(Name, '\\');
        lstrcpynW(Part, Path, (int)(Slash ? Slash - Path + 1 : TEXT_ROOM));
        HOST_FILE *File = FindHostFile(Part);
        lstrcpynW(Part, Name, (int)(Slash ? Slash - Name + 1 : TEXT_ROOM));
        Item = MakeItem(Part, File ? File->Attributes : FILE_ATTRIBUTE_DIRECTORY);
        Longer = ILCombine(List, Item);
        ILFree(List);
        ILFree(Item);
        List = Longer;
    }
    return List;
}

static HRESULT NewFolder(const WCHAR *Path, CComPtr<CFSFolder> &Folder)
{
    PERSIST_FOLDER_TARGET_INFO Info = {};
    LPITEMIDLIST List = MakeList(Path);
    HRESULT Result = ShellObjectCreator(Folder);

    Info.csidl = -1;
    lstrcpynW(Info.szTargetParsingName, Path, _countof(Info.szTargetParsingName));
    if (SUCCEEDED(Result))
        Result = Folder->InitializeEx(NULL, List, &Info);
    ILFree(List);
    return Result;
}

/* A folder class of someone else, which can refuse the place it gets */
class CGuestFolder : public CFSFolder
{
public:
    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE List) override
    {
        return FAILED(InitializeResult) ? InitializeResult : CFSFolder::Initialize(List);
    }
    STDMETHODIMP InitializeEx(IBindCtx *Context, LPCITEMIDLIST List, const PERSIST_FOLDER_TARGET_INFO *Info) override
    {
        return FAILED(InitializeResult) ? InitializeResult : CFSFolder::InitializeEx(Context, List, Info);
    }
};

extern "C" {

BOOL (pcheck)(LPCITEMIDLIST) { return TRUE; }
void (pdump)(LPCITEMIDLIST) {}

BOOL WINAPI SHGetPathFromIDListW(PCIDLIST_ABSOLUTE List, LPWSTR Path)
{
    WCHAR Text[2 * TEXT_ROOM], Name[TEXT_ROOM];

    *Path = 0;
    if (!List || !_ILIsDrive(List))
        return FALSE;
    _ILSimpleGetTextW(List, Text, _countof(Text));
    for (List = ILGetNext(List); List && List->mkid.cb; List = ILGetNext(List))
    {
        if (Text[wcslen(Text) - 1] != '\\')
            wcscat(Text, L"\\");
        _ILSimpleGetTextW(List, Name, _countof(Name));
        wcscat(Text, Name);
        if (wcslen(Text) >= MAX_PATH)
            return FALSE;
    }
    wcscpy(Path, Text);
    return TRUE;
}

HRESULT WINAPI StrRetToStrW(LPSTRRET Value, LPCITEMIDLIST, LPWSTR *Text)
{
    HOST_CHECK(Value->uType == STRRET_WSTR);
    *Text = Value->pOleStr;
    return S_OK;
}

HRESULT WINAPI StrRetToBufW(LPSTRRET Value, LPCITEMIDLIST, LPWSTR Buffer, UINT Count)
{
    HOST_CHECK(Value->uType == STRRET_WSTR);
    HRESULT Result = StringCchCopyW(Buffer, Count, Value->pOleStr);
    CoTaskMemFree(Value->pOleStr);
    return Result;
}

BOOL ILGetDisplayNameExW(LPSHELLFOLDER Folder, LPCITEMIDLIST Item, LPWSTR Path, DWORD Type)
{
    STRRET Value;

    *Path = 0;
    return SUCCEEDED(Folder->GetDisplayNameOf(Item, Type == ILGDN_FORPARSING ? SHGDN_FORPARSING : SHGDN_NORMAL, &Value)) &&
           SUCCEEDED(StrRetToBufW(&Value, Item, Path, MAX_PATH));
}

HRESULT WINAPI SHBindToParent(PCIDLIST_ABSOLUTE List, REFIID Id, void **Object, PCUITEMID_CHILD *Last)
{
    WCHAR Path[MAX_PATH];
    CComPtr<CFSFolder> Folder;

    if (!SHGetPathFromIDListW(List, Path) || !PathRemoveFileSpecW(Path) || FAILED(NewFolder(Path, Folder)))
        return E_FAIL;
    if (Last)
        *Last = ILFindLastID(List);
    return Folder->QueryInterface(Id, Object);
}

HRESULT WINAPI SHCoCreateInstance(LPCWSTR Text, const CLSID *Class, IUnknown *Outer, REFIID Id, void **Object)
{
    *Object = NULL;
    if (IsEqualCLSID(*Class, CLSID_ShellFSFolder))
        return ShellObjectCreator<CFSFolder>(Id, Object);
    if (IsEqualCLSID(*Class, CLSID_ShellDocObjView))
    {
        DocumentClass = *Class;
        return ShellObjectCreator<CFSFolder>(Id, Object);
    }
    if (!IsEqualCLSID(*Class, KnownClass))
        return REGDB_E_CLASSNOTREG;
    Asked.Handlers++;
    if (IsEqualIID(Id, IID_IShellFolder) || IsEqualIID(Id, IID_IPersistFolder))
        return ShellObjectCreator<CGuestFolder>(Id, Object);
    CHandler *Handler = new CHandler;
    HRESULT Result = Handler->QueryInterface(Id, Object);
    Handler->Release();
    return Result;
}

HRESULT WINAPI SHCreateDefaultExtractIcon(REFIID Id, void **Object)
{
    CDefaultIcon *Icon = new CDefaultIcon;
    HRESULT Result = Icon->QueryInterface(Id, Object);
    Icon->Release();
    return Result;
}

INT SIC_GetIconIndex(LPCWSTR File, INT Index, DWORD)
{
    wcscpy(Asked.CacheIcon, File);
    Asked.CacheIndex = Index;
    return 42;
}

HRESULT CFSDropTarget_CreateInstance(LPWSTR Path, REFIID, LPVOID *Object)
{
    Asked.Drops++;
    wcscpy(Asked.DropPath, Path ? Path : L"(none)");
    *Object = new CDummy;
    return S_OK;
}

HRESULT WINAPI SHCreateShellFolderView(const SFV_CREATE *, IShellView **View)
{
    Asked.Views++;
    *(void **)View = new CDummy;
    return S_OK;
}

HRESULT WINAPI SHCreateDefaultContextMenu(const DEFCONTEXTMENU *Menu, REFIID, void **Object)
{
    Asked.Menus++;
    Asked.MenuItems = Menu->cidl;
    *Object = new CDummy;
    return S_OK;
}

HRESULT SHELL_SingleFileOperation(HWND, UINT, PCWSTR Source, PCWSTR Target, UINT, PWSTR *)
{
    Asked.Operations++;
    wcscpy(Asked.Source, Source);
    wcscpy(Asked.Target, Target);
    return MoveFileW(Source, Target) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT WINAPI SHCreateStreamOnFileEx(LPCWSTR Path, DWORD, DWORD Attributes, BOOL Create, IStream *, IStream **Stream)
{
    Asked.Streams++;
    wcscpy(Asked.StreamPath, Path);
    *Stream = NULL;
    if (!FindHostFile(Path))
    {
        if (!Create)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        AddFile(Path, Attributes, 0);
    }
    *Stream = new CHostStream(FindHostFile(Path));
    return S_OK;
}

HRESULT WINAPI SHPropertyBag_ReadStr(IPropertyBag *Bag, LPCWSTR Name, LPWSTR Text, int Count)
{
    CBag *Known = static_cast<CBag *>(Bag);

    return wcscmp(Known->Name, Name) ? E_INVALIDARG : StringCchCopyW(Text, Count, Known->Text);
}

HRESULT WINAPI SHPropertyBag_ReadDWORD(IPropertyBag *Bag, LPCWSTR Name, DWORD *Value)
{
    CBag *Known = static_cast<CBag *>(Bag);

    *Value = 0;
    if (wcscmp(Known->Name, Name))
        return E_INVALIDARG;
    *Value = _wtoi(Known->Text);
    return S_OK;
}

HRESULT WINAPI SHPropertyBag_WriteStr(IPropertyBag *Bag, LPCWSTR Name, LPCWSTR Text)
{
    HOST_CHECK(!wcscmp(Name, L"Target"));
    wcscpy(static_cast<CBag *>(Bag)->Written, Text);
    return S_OK;
}

HRESULT WINAPI SHCreatePropertyBagOnProfileSection(LPCWSTR File, LPCWSTR Section, DWORD, REFIID, void **Object)
{
    HOST_CHECK(!wcscmp(Section, L"ViewState"));
    wcscpy(Asked.StreamPath, File);
    *Object = new CDummy;
    return S_OK;
}

HRESULT WINAPI CFSPropertyStoreFactory_CreateInstance(PCIDLIST_ABSOLUTE, IShellFolder2 *, PCUITEMID_CHILD, PCWSTR Path, REFIID, void **Object)
{
    wcscpy(Asked.StreamPath, Path);
    *Object = new CDummy;
    return S_OK;
}

DWORD_PTR WINAPI SHGetFileInfoW(LPCWSTR Item, DWORD, SHFILEINFOW *Info, UINT, UINT Flags)
{
    WCHAR Name[TEXT_ROOM];

    HOST_CHECK(Flags == (SHGFI_PIDL | SHGFI_TYPENAME));
    _ILSimpleGetTextW((LPCITEMIDLIST)Item, Name, _countof(Name));
    SHELL32_AssocGetFileDescription(Name, Info->szTypeName, _countof(Info->szTypeName));
    return 1;
}

HRESULT SHELL32_GetItemOverlay(IShellFolder *, PCIDLIST_ABSOLUTE, PCUITEMID_CHILD, int *Index, BOOL IconIndex)
{
    *Index = IconIndex ? 11 : 10;
    return S_OK;
}

HRESULT WINAPI StrRetToBSTR(STRRET *Value, PCUITEMID_CHILD, BSTR *Text)
{
    HOST_CHECK(Value->uType == STRRET_WSTR);
    *Text = Value->pOleStr;
    return S_OK;
}

HRESULT WINAPI VariantChangeType(VARIANT *Target, const VARIANT *Source, USHORT, VARTYPE Type) { return E_FAIL; }

SAFEARRAY *WINAPI SafeArrayCreateVector(VARTYPE Type, LONG, ULONG Count)
{
    static SAFEARRAY Array;
    static ULONGLONG Data[8];

    HOST_CHECK(Type == VT_UI1 && Count <= sizeof(Data));
    Array.pvData = Data;
    return &Array;
}

HRESULT WINAPI SHCreateItemFromParsingName(PCWSTR, IBindCtx *, REFIID, void **) { return E_NOTIMPL; }
HRESULT WINAPI OleLoadPicture(LPSTREAM, LONG, BOOL, REFIID, LPVOID *Picture) { *Picture = NULL; return E_FAIL; }
HRESULT WINAPI SHELL_ShowItemIDListProperties(LPCITEMIDLIST) { return Asked.Operations++, S_OK; }

HRESULT SHELL32_AssocGetFSDirectoryDescription(PWSTR Buffer, UINT Count) { return StringCchCopyW(Buffer, Count, L"File folder"); }
HRESULT SHELL32_AssocGetFileDescription(PCWSTR Name, PWSTR Buffer, UINT Count)
{
    return StringCchPrintfW(Buffer, Count, L"%.60s type", PathFindExtensionW(Name));
}
HMENU WINAPI CreatePopupMenu(void)
{
    if (MenusFail)
        return NULL;
    MenusOpen++;
    return (HMENU)0x55;
}
BOOL WINAPI DestroyMenu(HMENU Menu)
{
    HOST_CHECK(Menu == (HMENU)0x55);
    MenusOpen--;
    return TRUE;
}
BOOL WINAPI _InsertMenuItemW(HMENU Menu, UINT, BOOL, UINT, UINT, LPCWSTR, UINT) { return Menu == (HMENU)0x55; }
UINT WINAPI Shell_MergeMenus(HMENU, HMENU Source, UINT, UINT First, UINT, ULONG) { return Source ? First + 1 : First; }
BOOL HCR_GetUserChoiceProgIdW(LPCWSTR, LPWSTR Class, DWORD Count)
{
    return UserChoice && SUCCEEDED(StringCchCopyW(Class, Count, UserChoice));
}
BOOL HCR_GetClassNameW(REFIID, LPWSTR Name, DWORD Count) { return SUCCEEDED(StringCchCopyW(Name, Count, L"Desktop")); }
BOOL HLM_GetIconW(int, LPWSTR, DWORD, int *) { return FALSE; }
BOOL HCR_GetIconW(LPCWSTR Class, LPWSTR File, LPCWSTR, DWORD Count, int *Index)
{
    WCHAR Text[TEXT_ROOM];
    DWORD Size = sizeof(Text);

    HOST_CHECK_MSG(wcslen(Class) + _countof(L"\\DefaultIcon") <= MAX_PATH, "class name of %zu characters", wcslen(Class));
    _snwprintf(Text, _countof(Text), L"%s\\DefaultIcon", Class);
    if (RegGetValueW(HKEY_CLASSES_ROOT, Text, NULL, RRF_RT_REG_SZ, NULL, Text, &Size))
        return FALSE;
    *Index = PathParseIconLocationW(Text);
    lstrcpynW(File, Text, Count);
    return TRUE;
}
}

HRESULT IDataObject_Constructor(HWND, LPCITEMIDLIST, PCUITEMID_CHILD_ARRAY, UINT, BOOL, IDataObject **Object)
{
    Asked.DataObjects++;
    *(void **)Object = new CDummy;
    return S_OK;
}

/* The bind context of these tests says what it is by its address */
static IBindCtx *const ExistingContext = (IBindCtx *)0x1000, *const CreateContext = (IBindCtx *)0x2000;
static WIN32_FIND_DATAW ExistingData;

HRESULT SHIsFileSysBindCtx(IBindCtx *Context, WIN32_FIND_DATAW *Data)
{
    if (Context != ExistingContext)
        return S_FALSE;
    *Data = ExistingData;
    return S_OK;
}

DWORD BindCtx_GetMode(IBindCtx *Context, DWORD Default) { return Context == CreateContext ? STGM_CREATE : Default; }

HRESULT CFSFolder::CompareSortFoldersFirst(LPCITEMIDLIST First, LPCITEMIDLIST Second)
{
    if (_ILIsFolder(First) != _ILIsFolder(Second))
        return MAKE_COMPARE_HRESULT(_ILIsFolder(First) ? -1 : 1);
    return MAKE_SCODE(SEVERITY_ERROR, FACILITY_SHELL, S_EQUAL);
}

HRESULT CFSFolder::FormatDateTime(const FILETIME &Time, LPWSTR Buffer, UINT Count)
{
    return StringCchPrintfW(Buffer, Count, L"date %x", Time.dwHighDateTime);
}

/* Nothing stays open or allocated between two cases */
static void Forget(void)
{
    HOST_CHECK_MSG(!KeysOpen, "%u keys left open", KeysOpen);
    HOST_CHECK_MSG(!FindsOpen, "%u searches left open", FindsOpen);
    HOST_CHECK_MSG(!HandlesOpen, "%d handles left open", (int)HandlesOpen);
    HOST_CHECK_MSG(!DummiesAlive, "%d objects left", DummiesAlive);
    HOST_CHECK_MSG(!MenusOpen, "%d menus left", MenusOpen);
    HOST_CHECK_MSG(!_pAtlModule->GetLockCount(), "%d folders left", _pAtlModule->GetLockCount());
    memset(Values, 0, sizeof(Values));
    memset(Files, 0, sizeof(Files));
    memset(Inis, 0, sizeof(Inis));
    memset(Keys, 0, sizeof(Keys));
    memset(Finds, 0, sizeof(Finds));
    memset(&Asked, 0, sizeof(Asked));
    ValueCount = FileCount = IniCount = KeysOpen = FindsOpen = FindCalls = KnownFolderCount = 0;
    FailAllocationAfter = -1;
    HideAllExtensions = FALSE;
    LoadResult = S_OK;
}

static BOOL ShownAs(IShellFolder *Folder, LPCITEMIDLIST Item, DWORD Flags, const WCHAR *Expected)
{
    STRRET Value;
    BOOL Equal;

    if (FAILED(Folder->GetDisplayNameOf(Item, Flags, &Value)))
        return !Expected;
    Equal = Expected && !wcscmp(Value.pOleStr, Expected);
    CoTaskMemFree(Value.pOleStr);
    return Equal;
}
