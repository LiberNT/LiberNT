/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A folder object is set up, opens its items and hands out the objects around them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define KNOWN_TEXT L"{11111111-2222-3333-4444-555555555555}"
#define OTHER_TEXT L"{99999999-2222-3333-4444-555555555555}"
#define VIEW_SECTION L"{BE098140-A513-11D0-A3A4-00C04FD706EC}"

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

static BOOL StandsFor(IShellFolder *Folder, const WCHAR *Path)
{
    return ShownAs(Folder, NULL, SHGDN_FORPARSING, Path);
}

static void Setup(void)
{
    LPITEMIDLIST List = MakeList(L"C:\\dir"), Other = MakeList(L"C:\\other"), Copy = NULL;
    PERSIST_FOLDER_TARGET_INFO Info = {}, Known;
    CComPtr<CFSFolder> Folder;
    CLSID Class;

    HOST_CHECK(ShellObjectCreator(Folder) == S_OK);
    HOST_CHECK(Folder->GetClassID(&Class) == S_OK && IsEqualCLSID(Class, CLSID_ShellFSFolder));
    HOST_CHECK(Folder->GetClassID(NULL) == E_POINTER);
    HOST_CHECK(Folder->GetCurFolder(NULL) == E_POINTER);
    HOST_CHECK(Folder->GetCurFolder(&Copy) == S_OK && !Copy);
    HOST_CHECK(Folder->Initialize(List) == S_OK && StandsFor(Folder, L"C:\\dir"));
    HOST_CHECK(Folder->GetCurFolder(&Copy) == S_OK && ILIsEqual(Copy, List));
    ILFree(Copy);
    HOST_CHECK(Folder->GetFolderTargetInfo(&Known) == E_FAIL);
    HOST_CHECK(Folder->GetFolderTargetInfo(NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->Initialize((PCIDLIST_ABSOLUTE)NULL) == S_OK);
    HOST_CHECK(Folder->InitializeEx(NULL, NULL, NULL) == E_INVALIDARG);

    HOST_CHECK(Folder->InitializeEx(NULL, List, NULL) == S_OK);
    HOST_CHECK(StandsFor(Folder, NULL));
    Info.csidl = -1;
    Info.pidlTargetFolder = Other;
    HOST_CHECK(Folder->InitializeEx(NULL, List, &Info) == S_OK && StandsFor(Folder, L"C:\\other"));
    HOST_CHECK(Folder->GetFolderTargetInfo(&Known) == S_OK && Known.pidlTargetFolder != Other && ILIsEqual(Known.pidlTargetFolder, Other));
    ILFree(Known.pidlTargetFolder);
    wcscpy(Info.szTargetParsingName, L"C:\\named");
    HOST_CHECK(Folder->InitializeEx(NULL, List, &Info) == S_OK && StandsFor(Folder, L"C:\\named"));
    Info.csidl = CSIDL_PERSONAL;
    HOST_CHECK(Folder->InitializeEx(NULL, List, &Info) == S_OK && StandsFor(Folder, L"C:\\Users\\Me\\Documents"));
    Info.csidl = CSIDL_FONTS;
    HOST_CHECK(Folder->InitializeEx(NULL, List, &Info) == S_OK && StandsFor(Folder, NULL));
    ILFree(List);
    ILFree(Other);
    Folder.Release();
    Forget();
}

/* Without memory the call fails and the folder stays what it was */
static void SetupWithoutMemory(void)
{
    LPITEMIDLIST List = MakeList(L"C:\\dir"), Other = MakeList(L"C:\\other"), Copy = NULL;
    PERSIST_FOLDER_TARGET_INFO Info = {}, Known;
    CComPtr<CFSFolder> Folder;

    HOST_CHECK(ShellObjectCreator(Folder) == S_OK && Folder->Initialize(List) == S_OK);
    for (int Allocations = 0; Allocations < 2; Allocations++)
    {
        FailAllocationAfter = Allocations;
        HOST_CHECK_MSG(Folder->Initialize(Other) == E_OUTOFMEMORY, "allocation %d", Allocations);
        FailAllocationAfter = -1;
        HOST_CHECK(StandsFor(Folder, L"C:\\dir"));
    }
    FailAllocationAfter = 0;
    HOST_CHECK(Folder->GetCurFolder(&Copy) == E_OUTOFMEMORY && !Copy);
    HOST_CHECK(Folder->InitializeEx(NULL, Other, NULL) == E_OUTOFMEMORY);
    FailAllocationAfter = -1;
    Info.csidl = -1;
    Info.pidlTargetFolder = Other;
    HOST_CHECK(Folder->InitializeEx(NULL, List, &Info) == S_OK);
    FailAllocationAfter = 0;
    HOST_CHECK(Folder->GetFolderTargetInfo(&Known) == E_OUTOFMEMORY);
    FailAllocationAfter = -1;
    ILFree(List);
    ILFree(Other);
    Folder.Release();
    Forget();
}

static void Bags(void)
{
    LPITEMIDLIST List = MakeList(L"C:\\dir");
    CBag Path(L"Target", L"D:\\bag"), Known(L"TargetKnownFolder", KNOWN_TEXT), Special(L"TargetSpecialFolder", L"5"),
         Nothing(L"Other", L""), Bad(L"TargetKnownFolder", L"no guid"), Long(L"Target", L"%long%\\x"), LongKnown(L"TargetKnownFolder", KNOWN_TEXT);
    CComPtr<CFSFolder> Folder;
    GUID Id;

    CLSIDFromString(KNOWN_TEXT, &Id);
    AddKnownFolder(&Id, L"C:\\known");
    HOST_CHECK(ShellObjectCreator(Folder) == S_OK);
    HOST_CHECK(Folder->InitNew() == S_OK && Folder->Load(NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->Save(&Path, FALSE, FALSE) == E_UNEXPECTED);
    HOST_CHECK(Folder->Load(&Nothing, NULL) == S_OK);
    HOST_CHECK(Folder->Load(&Path, NULL) == S_OK && StandsFor(Folder, L"D:\\bag"));
    HOST_CHECK(Folder->Save(&Path, FALSE, FALSE) == S_OK && !wcscmp(Path.Written, L"D:\\bag"));
    HOST_CHECK(Folder->Initialize(List) == S_OK && StandsFor(Folder, L"D:\\bag"));
    HOST_CHECK(FAILED(Folder->Load(&Bad, NULL)) && StandsFor(Folder, L"D:\\bag"));
    HOST_CHECK(FAILED(Folder->Load(&Long, NULL)) && StandsFor(Folder, L"D:\\bag"));
    HOST_CHECK(Folder->Load(&Known, NULL) == S_OK && StandsFor(Folder, L"C:\\known"));
    HOST_CHECK(Folder->Load(&Special, NULL) == S_OK && StandsFor(Folder, L"C:\\Users\\Me\\Documents"));
    ILFree(List);
    Folder.Release();
    Forget();
}

static HRESULT Bind(CFSFolder *Folder, LPITEMIDLIST Item, REFIID Id, CComPtr<IUnknown> &Object)
{
    Object.Release();
    HRESULT Result = Folder->BindToObject(Item, NULL, Id, (void **)&Object);
    HOST_CHECK(SUCCEEDED(Result) == (Object != NULL));
    ILFree(Item);
    return Result;
}

static void Binding(void)
{
    const DWORD Own = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM;
    CComPtr<CFSFolder> Folder, Empty;
    CComPtr<IShellFolder> Child;
    CComPtr<IUnknown> Object;
    LPITEMIDLIST Item, Longer;
    NAME Path;

    CLSIDFromString(KNOWN_TEXT, &KnownClass);
    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    Item = MakeItem(L"sub", FILE_ATTRIBUTE_DIRECTORY);
    HOST_CHECK(Folder->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Child)) == S_OK && StandsFor(Child, L"C:\\dir\\sub"));
    Child.Release();
    HOST_CHECK(Folder->BindToObject(Item, NULL, IID_IShellFolder, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->BindToStorage(Item, NULL, IID_IStream, (void **)&Object) == E_NOTIMPL && !Object);
    HOST_CHECK(ShellObjectCreator(Empty) == S_OK);
    HOST_CHECK(Empty->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Child)) == E_INVALIDARG && !Child);
    Longer = ILCombine(Item, Item);
    HOST_CHECK(Folder->BindToObject(Longer, NULL, IID_PPV_ARG(IShellFolder, &Child)) == S_OK && StandsFor(Child, L"C:\\dir\\sub\\sub"));
    Child.Release();
    ILFree(Longer);
    HOST_CHECK(Bind(Folder, Item, IID_IPropertyBag, Object) == S_OK && !wcscmp(Asked.StreamPath, L"C:\\dir\\sub\\desktop.ini"));
    HOST_CHECK(Bind(Folder, NULL, IID_IShellFolder, Object) == E_INVALIDARG);
    HOST_CHECK(Bind(Folder, _ILCreateDrive(L"C:\\"), IID_IShellFolder, Object) == E_INVALIDARG);
    HOST_CHECK(Bind(Folder, MakeItem(L"a.txt", 0), IID_IPropertyStore, Object) == S_OK && !wcscmp(Asked.StreamPath, L"C:\\dir\\a.txt"));

    /* A folder with a class of its own, and one whose class cannot be made */
    AddIni(L"C:\\dir\\own\\desktop.ini", L".ShellClassInfo", L"CLSID", KNOWN_TEXT);
    AddIni(L"C:\\dir\\odd\\desktop.ini", L".ShellClassInfo", L"CLSID", OTHER_TEXT);
    Asked.Handlers = 0;
    HOST_CHECK(Bind(Folder, MakeItem(L"own", FILE_ATTRIBUTE_DIRECTORY), IID_IShellFolder, Object) == S_OK && !Asked.Handlers);
    HOST_CHECK(Bind(Folder, MakeItem(L"own", Own), IID_IShellFolder, Object) == S_OK && Asked.Handlers == 1);
    HOST_CHECK(Bind(Folder, MakeItem(L"odd", Own), IID_IShellFolder, Object) == S_OK && Asked.Handlers == 1);

    /* Files open when their type is a folder or a document that can be browsed in place */
    RegistryValue(L"HKCR\\.zip\\CLSID", NULL, KNOWN_TEXT);
    RegistryNumber(L"HKCR\\CLSID\\" KNOWN_TEXT L"\\ShellFolder", L"Attributes", SFGAO_FOLDER);
    RegistryValue(L"HKCR\\.htm\\CLSID", NULL, OTHER_TEXT);
    RegistryValue(L"HKCR\\CLSID\\" OTHER_TEXT L"\\BrowseInPlace", NULL, L"1");
    RegistryValue(L"HKCR\\.doc\\CLSID", NULL, L"{88888888-2222-3333-4444-555555555555}");
    HOST_CHECK(Bind(Folder, MakeItem(L"a.txt", 0), IID_IShellFolder, Object) == E_FAIL);
    HOST_CHECK(Bind(Folder, MakeItem(L"a.txt", 0), IID_IUnknown, Object) == E_NOTIMPL);
    HOST_CHECK(Bind(Folder, MakeItem(L"a.doc", 0), IID_IShellFolder, Object) == E_FAIL);
    HOST_CHECK(Bind(Folder, MakeItem(L"a.zip", 0), IID_IShellFolder, Object) == S_OK && Asked.Handlers == 2);
    HOST_CHECK(Bind(Folder, MakeItem(L"a.htm", 0), IID_IShellFolder, Object) == S_OK && IsEqualCLSID(DocumentClass, CLSID_ShellDocObjView));
    Object.Release();
    Folder.Release();

    /* A path that is too long is an error, not a folder without a place */
    Repeat(Path.Text, L"C:\\d", 'd', 240);
    HOST_CHECK(NewFolder(Path.Text, Folder) == S_OK);
    HOST_CHECK(Bind(Folder, MakeItem(Repeat(Path.Text, L"n", 'n', 100), FILE_ATTRIBUTE_DIRECTORY), IID_IShellFolder, Object) ==
               HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE));
    Folder.Release();
    Empty.Release();
    Forget();
}

static HRESULT Ask(CFSFolder *Folder, const WCHAR *Name, DWORD Attributes, UINT Count, REFIID Id, CComPtr<IUnknown> &Object)
{
    LPITEMIDLIST Item = MakeItem(Name, Attributes);
    PCUITEMID_CHILD Children[2] = { Item, Item };
    HRESULT Result;

    Object.Release();
    Result = Folder->GetUIObjectOf(NULL, Count, Children, Id, NULL, (void **)&Object);
    HOST_CHECK_MSG(SUCCEEDED(Result) == (Object != NULL), "result %x", (unsigned)Result);
    ILFree(Item);
    return Result;
}

static void ItemObjects(void)
{
    CComPtr<CFSFolder> Folder;
    CComPtr<IUnknown> Object;
    CComPtr<IExtractIconW> Icon;
    WCHAR File[MAX_PATH];
    LPITEMIDLIST Item;
    PCUITEMID_CHILD Child;
    int Index;
    UINT Flags;

    CLSIDFromString(KNOWN_TEXT, &KnownClass);
    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    RegistryValue(L"HKCR\\.abc\\shellex\\DropHandler", NULL, KNOWN_TEXT);
    RegistryValue(L"HKCR\\.abc\\shellex\\IconHandler", NULL, KNOWN_TEXT);
    RegistryValue(L"HKCR\\.abc\\DefaultIcon", NULL, L"C:\\type.dll,2");
    RegistryValue(L"HKCR\\.gone\\shellex\\DropHandler", NULL, OTHER_TEXT);
    RegistryValue(L"HKCR\\.ext\\ShellEx\\{000214FA-0000-0000-C000-000000000046}", NULL, KNOWN_TEXT);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);

    HOST_CHECK(Ask(Folder, L"a.txt", 0, 1, IID_IDataObject, Object) == S_OK && Asked.DataObjects == 1);
    HOST_CHECK(Ask(Folder, L"a.txt", 0, 0, IID_IDataObject, Object) == E_INVALIDARG);
    HOST_CHECK(Ask(Folder, L"a.txt", 0, 2, IID_IContextMenu, Object) == S_OK && Asked.MenuItems == 2);
    HOST_CHECK(Ask(Folder, L"a.txt", 0, 1, IID_IPersist, Object) == E_NOINTERFACE);
    HOST_CHECK(Folder->GetUIObjectOf(NULL, 0, NULL, IID_IDataObject, NULL, NULL) == E_INVALIDARG);

    /* Drop targets: a folder takes what is dropped on it, a file only through a handler */
    HOST_CHECK(Ask(Folder, L"sub", FILE_ATTRIBUTE_DIRECTORY, 1, IID_IDropTarget, Object) == S_OK);
    HOST_CHECK(!wcscmp(Asked.DropPath, L"C:\\dir\\sub"));
    HOST_CHECK(Ask(Folder, L"a.txt", 0, 2, IID_IDropTarget, Object) == S_OK && !wcscmp(Asked.DropPath, L"C:\\dir"));
    HOST_CHECK(Ask(Folder, L"a.abc", 0, 1, IID_IDropTarget, Object) == S_OK && !wcscmp(Asked.LoadPath, L"C:\\dir\\a.abc"));
    Asked.Drops = 0;
    HOST_CHECK(Ask(Folder, L"a.txt", 0, 1, IID_IDropTarget, Object) == E_NOTIMPL && !Asked.Drops);
    HOST_CHECK(Ask(Folder, L"a.gone", 0, 1, IID_IDropTarget, Object) == REGDB_E_CLASSNOTREG && !Asked.Drops);
    LoadResult = STG_E_ACCESSDENIED;
    HOST_CHECK(Ask(Folder, L"a.abc", 0, 1, IID_IDropTarget, Object) == STG_E_ACCESSDENIED && !Asked.Drops);
    LoadResult = S_OK;

    /* Icon handlers: the type's own icon is there when the handler is not */
    Item = MakeItem(L"a.abc", 0);
    Child = Item;
    HOST_CHECK(Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)) == S_OK);
    HOST_CHECK(Icon->GetIconLocation(0, File, _countof(File), &Index, &Flags) == S_OK && !wcscmp(File, L"C:\\handler.dll"));
    Icon.Release();
    LoadResult = E_FAIL;
    HOST_CHECK(Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)) == S_OK);
    HOST_CHECK(Icon && !wcscmp(Asked.CacheIcon, L"C:\\type.dll") && Asked.CacheIndex == 2);
    Icon.Release();
    LoadResult = S_OK;
    ILFree(Item);

    /* Any other handler is found by the identifier of its interface */
    Asked.Handlers = 0;
    HOST_CHECK(Ask(Folder, L"a.ext", 0, 1, IID_IExtractIconW, Object) == S_OK && Asked.Handlers == 1);
    Object.Release();
    Folder.Release();
    Forget();
}

static void Views(void)
{
    CComPtr<CFSFolder> Folder, Empty;
    CComPtr<IUnknown> Object;

    CLSIDFromString(KNOWN_TEXT, &KnownClass);
    HOST_CHECK(ShellObjectCreator(Empty) == S_OK);
    HOST_CHECK(Empty->CreateViewObject(NULL, IID_IShellView, (void **)&Object) == S_OK && Asked.Views == 1);
    Object.Release();
    HOST_CHECK(Empty->CreateViewObject(NULL, IID_IDropTarget, (void **)&Object) == S_OK && !wcscmp(Asked.DropPath, L"(none)"));
    Object.Release();
    HOST_CHECK(Empty->CreateViewObject(NULL, IID_IContextMenu, (void **)&Object) == S_OK && Asked.Menus == 1);
    Object.Release();
    HOST_CHECK(Empty->CreateViewObject(NULL, IID_IPersist, (void **)&Object) == E_INVALIDARG && !Object);
    HOST_CHECK(Empty->CreateViewObject(NULL, IID_IShellView, NULL) == E_INVALIDARG);

    AddFile(L"C:\\own", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM, 0);
    AddIni(L"C:\\own\\desktop.ini", L".ShellClassInfo", L"UICLSID", KNOWN_TEXT);
    HOST_CHECK(NewFolder(L"C:\\own", Folder) == S_OK);
    Asked.Views = 0;
    HOST_CHECK(Folder->CreateViewObject(NULL, IID_IShellView, (void **)&Object) == S_OK);
    HOST_CHECK(Asked.Handlers == 1 && Asked.Views == 1);
    Object.Release();
    Folder.Release();
    Empty.Release();
    Forget();
}

static void ViewSettings(void)
{
    SFVM_CUSTOMVIEWINFO_DATA Data = { sizeof(Data) };
    CComPtr<CFSFolder> Folder, Named;
    FOLDERTYPEID Type;
    WCHAR Text[MAX_PATH];

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddKnownFolder(&FOLDERID_Music, L"C:\\dir");
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GET_CUSTOMVIEWINFO, 0, (LPARAM)&Data) == E_FAIL);
    AddIni(L"C:\\dir\\desktop.ini", VIEW_SECTION, L"IconArea_Text", L" 0x123456 ");
    AddIni(L"C:\\dir\\desktop.ini", VIEW_SECTION, L"IconArea_TextBackground", L"red");
    AddIni(L"C:\\dir\\desktop.ini", VIEW_SECTION, L"IconArea_Image", L"back.bmp");
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GET_CUSTOMVIEWINFO, 0, (LPARAM)&Data) == S_OK);
    HOST_CHECK(Data.clrText == 0x123456 && Data.clrTextBack == CLR_INVALID && !Data.hbmBack);
    HOST_CHECK(!wcscmp(Asked.StreamPath, L"C:\\dir\\back.bmp"));
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GET_CUSTOMVIEWINFO, 0, 0) == E_POINTER);
    Data.cbSize = 4;
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GET_CUSTOMVIEWINFO, 0, (LPARAM)&Data) == E_INVALIDARG);
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GETCOMMANDDIR, _countof(Text), (LPARAM)Text) == S_OK && !wcscmp(Text, L"C:\\dir"));
    HOST_CHECK(Folder->MessageSFVCB(SFVM_GETCOMMANDDIR, 3, (LPARAM)Text) == STRSAFE_E_INSUFFICIENT_BUFFER);
    HOST_CHECK(Folder->MessageSFVCB(SFVM_FSNOTIFY, 0, 0) == E_NOTIMPL);

    HOST_CHECK(Folder->GetFolderType(NULL) == E_POINTER);
    HOST_CHECK(Folder->GetFolderType(&Type) == S_OK && IsEqualGUID(Type, FOLDERTYPEID_Music));
    AddIni(L"C:\\dir\\desktop.ini", L"ViewState", L"FolderType", L"pictures");
    HOST_CHECK(Folder->GetFolderType(&Type) == S_OK && IsEqualGUID(Type, FOLDERTYPEID_Pictures));
    HOST_CHECK(NewFolder(L"C:\\else", Named) == S_OK);
    HOST_CHECK(Named->GetFolderType(&Type) == S_OK && IsEqualGUID(Type, FOLDERTYPEID_Generic));
    Named.Release();
    Folder.Release();
    Forget();
}

static void SmallInterfaces(void)
{
    CComPtr<CFSFolder> Folder;
    CComPtr<IShellFolder> Parent;
    LPITEMIDLIST List = NULL, Child = NULL;
    WCHAR Name[MAX_PATH];
    QCMINFO Info = {};
    OLECMD Command = { 1, 7 };
    IDataObject *Data = (IDataObject *)0x1000;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub", FILE_ATTRIBUTE_DIRECTORY, 0);
    HOST_CHECK(NewFolder(L"C:\\dir\\sub", Folder) == S_OK);
    HOST_CHECK(Folder->QueryStatus(NULL, 1, &Command, NULL) == OLECMDERR_E_NOTSUPPORTED && !Command.cmdf);
    HOST_CHECK(Folder->QueryStatus(NULL, 1, NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->Exec(NULL, 0, 0, NULL, NULL) == OLECMDERR_E_NOTSUPPORTED);
    HOST_CHECK(Folder->GetDefaultSearchGUID(NULL) == E_NOTIMPL && Folder->EnumSearches(NULL) == E_NOTIMPL);
    HOST_CHECK(Folder->ReleaseBackReference() == S_OK && !Folder->m_cBackReferences);
    HOST_CHECK(Folder->AddRefBackReference() == S_OK && Folder->m_cBackReferences == 1);
    HOST_CHECK(Folder->ReleaseBackReference() == S_OK && !Folder->m_cBackReferences);
    HOST_CHECK(Folder->SetParentAndItem(NULL, NULL, NULL) == E_NOTIMPL);
    HOST_CHECK(Folder->GetParentAndItem(&List, &Parent, &Child) == S_OK && StandsFor(Parent, L"C:\\dir"));
    HOST_CHECK(_ILSimpleGetTextW(Child, Name, _countof(Name)) && !wcscmp(Name, L"sub"));
    ILFree(List);
    ILFree(Child);
    HOST_CHECK(Folder->Initialize(L"\\\\machine", FALSE) == S_OK && Folder->Initialize((LPCWSTR)NULL, FALSE) == S_OK);

    Info.idCmdFirst = 5;
    HOST_CHECK(Folder->CallBack(Folder, NULL, NULL, DFM_MERGECONTEXTMENU, 0, (LPARAM)&Info) == S_OK && Info.idCmdFirst == 6);
    HOST_CHECK(Folder->CallBack(Folder, NULL, NULL, DFM_INVOKECOMMAND, 0, 0) == S_OK && Asked.Operations == 1);
    HOST_CHECK(Folder->CallBack(Folder, NULL, NULL, DFM_INVOKECOMMAND, 1, 0) == S_FALSE);
    HOST_CHECK(Folder->CallBack(Folder, NULL, Data, DFM_MERGECONTEXTMENU, 0, (LPARAM)&Info) == S_OK && Info.idCmdFirst == 6);
    Parent.Release();
    Folder.Release();
    Forget();
}

/* An item count without items */
static void NoItems(void)
{
    CComPtr<CFSFolder> Folder;
    CComPtr<IUnknown> Object;

    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(Folder->GetUIObjectOf(NULL, 1, NULL, IID_IDataObject, NULL, (void **)&Object) == E_INVALIDARG && !Object);
    Folder.Release();
    Forget();
}

int main(void)
{
    Setup();
    Bags();
    Binding();
    ItemObjects();
    Views();
    ViewSettings();
    SmallInterfaces();
    SetupWithoutMemory();
    NoItems();
    return HOST_CHECK_DONE();
}
