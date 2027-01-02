/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the folder that shows the items of several folders as one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "shelltest.h"
#include <atlstr.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <strsafe.h>
#include <shellutils.h>

namespace
{
const GUID FirstId = { 0x11111111 };
const GUID SecondId = { 0x22222222 };

/* Two folders with some names in common, and the merged folder over both */
struct CMergedWorld
{
    WCHAR Root[MAX_PATH];
    CComPtr<IShellFolder> First, Second;
    CComHeapPtr<ITEMIDLIST> FirstPlace, SecondPlace;
    CComPtr<IAugmentedShellFolder> Merged;
    CComPtr<IShellFolder2> View;

    CMergedWorld()
    {
        static const PCWSTR Folders[] = { L"a", L"b", L"a\\Both", L"b\\both", L"a\\Left", L"b\\Right", L"a\\Mixed", L"a\\Both\\Deep", L"b\\both\\Deep" };
        static const PCWSTR Files[] = { L"a\\one.txt", L"b\\two.txt", L"a\\same.txt", L"b\\same.txt", L"b\\Mixed", L"b\\front.txt", L"a\\back.txt", L"a\\Both\\x.txt", L"b\\both\\y.txt", L"b\\both\\Deep\\z.txt" };
        static const PCWSTR Hidden[] = { L"a\\front.txt", L"b\\back.txt", L"a\\gone.txt" };
        static UINT Number;
        WCHAR Temp[MAX_PATH];

        GetTempPathW(_countof(Temp), Temp);
        StringCchPrintfW(Root, _countof(Root), L"%smerged%lu_%u", Temp, GetCurrentProcessId(), ++Number);
        ok(CreateDirectoryW(Root, NULL), "error %lu\n", GetLastError());
        for (UINT i = 0; i < _countof(Folders); i++)
            CreateDirectoryW(CStringW(Root) + L"\\" + Folders[i], NULL);
        for (UINT i = 0; i < _countof(Files); i++)
            MakeFile(Files[i], FILE_ATTRIBUTE_NORMAL);
        for (UINT i = 0; i < _countof(Hidden); i++)
            MakeFile(Hidden[i], FILE_ATTRIBUTE_HIDDEN);
        Bind(L"\\a", &First, FirstPlace);
        Bind(L"\\b", &Second, SecondPlace);
        Renew();
    }

    void Renew()
    {
        View.Release();
        Merged.Release();
        ok_hex(CoCreateInstance(CLSID_MergedFolder, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IAugmentedShellFolder, &Merged)), S_OK);
        ok_hex(Merged->QueryInterface(IID_PPV_ARG(IShellFolder2, &View)), S_OK);
    }

    ~CMergedWorld()
    {
        View.Release();
        Merged.Release();
        First.Release();
        Second.Release();
        RemoveFolder(Root);
    }

    static void RemoveFolder(const CStringW &Folder)
    {
        WIN32_FIND_DATAW Data;
        const HANDLE Search = FindFirstFileW(Folder + L"\\*", &Data);

        while (Search != INVALID_HANDLE_VALUE && FindNextFileW(Search, &Data))
        {
            const CStringW Path = Folder + L"\\" + Data.cFileName;

            if (!wcscmp(Data.cFileName, L".."))
                continue;
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveFolder(Path);
            else
                DeleteFileW(Path);
        }
        FindClose(Search);
        RemoveDirectoryW(Folder);
    }

    void AddBoth(ULONG FirstFlags = 0xFF00, ULONG SecondFlags = 0)
    {
        ok_hex(Merged->AddNameSpace(&FirstId, First, FirstPlace, FirstFlags, 0), S_OK);
        ok_hex(Merged->AddNameSpace(&SecondId, Second, SecondPlace, SecondFlags, 0), S_OK);
    }

    void Bind(PCWSTR Name, IShellFolder **Folder, CComHeapPtr<ITEMIDLIST> &Place)
    {
        Place.Attach(ILCreateFromPathW(CStringW(Root) + Name));
        ok_hex(SHBindToObject(NULL, Place, NULL, IID_PPV_ARG(IShellFolder, Folder)), S_OK);
    }

    void MakeFile(PCWSTR Name, DWORD Attributes)
    {
        CloseHandle(CreateFileW(CStringW(Root) + L"\\" + Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, Attributes, NULL));
    }

    BOOL Exists(PCWSTR Name) { return GetFileAttributesW(CStringW(Root) + L"\\" + Name) != INVALID_FILE_ATTRIBUTES; }
};

CStringW NameOf(IShellFolder *Folder, PCUITEMID_CHILD Item)
{
    WCHAR Name[MAX_PATH] = L"?";
    STRRET Text;

    if (SUCCEEDED(Folder->GetDisplayNameOf(Item, SHGDN_INFOLDER | SHGDN_FORPARSING, &Text)))
        StrRetToBufW(&Text, Item, Name, _countof(Name));
    return Name;
}

PITEMID_CHILD FindItem(IShellFolder *Folder, PCWSTR Name)
{
    WCHAR Copy[MAX_PATH];
    PIDLIST_RELATIVE Item = NULL;

    StringCchCopyW(Copy, _countof(Copy), Name);
    ok_hex(Folder->ParseDisplayName(NULL, NULL, Copy, NULL, &Item, NULL), S_OK);
    return reinterpret_cast<PITEMID_CHILD>(Item);
}

#define CHECK_NAME(Folder, Item, Expected) \
    do { \
        const CStringW Name = NameOf(Folder, Item); \
        ok(Name == Expected, "name '%S', expected '%S'\n", static_cast<PCWSTR>(Name), Expected); \
    } while (0)

#define CHECK_LIST(Folder, Flags, Expected) \
    do { \
        const CStringW Names = ListOf(Folder, Flags); \
        ok(Names == Expected, "flags 0x%x: '%S', expected '%S'\n", static_cast<UINT>(Flags), static_cast<PCWSTR>(Names), Expected); \
    } while (0)

CStringW ListOf(IShellFolder *Folder, SHCONTF Flags)
{
    CComPtr<IEnumIDList> Items;
    PITEMID_CHILD Item;
    CStringW Names;

    ok_hex(Folder->EnumObjects(NULL, Flags, &Items), S_OK);
    while (Items && Items->Next(1, &Item, NULL) == S_OK)
    {
        Names += NameOf(Folder, Item) + L" ";
        CoTaskMemFree(Item);
    }
    return Names;
}

/* What the object is, before and after it has folders */
void TestSources()
{
    static const IID *const Known[] =
    {
        &IID_IAugmentedShellFolder, &IID_IShellFolder2, &IID_IPersistFolder2, &IID_IStorage, &IID_IShellService, &IID_IFolderType, &IID_IObjectWithBackReferences
    };
    static const IID *const Unknown[] =
    {
        &IID_IPersistPropertyBag, &IID_IShellIconOverlay, &IID_IItemNameLimits, &IID_IPersistIDList, &IID_IShellIcon, &IID_IObjectWithSite, &IID_IShellItem,
        &IID_IAugmentedShellFolder2
    };
    CMergedWorld World;
    CComPtr<IPersistFolder2> Place;
    CComPtr<IEnumIDList> Items;
    CComHeapPtr<ITEMIDLIST> Where, Again;
    CComPtr<IFolderType> Kind;
    CComPtr<IShellService> Service;
    FOLDERTYPEID Type = {};
    CLSID Class = {};
    ULONG Id = 77;
    GUID Guid = {};

    for (UINT i = 0; i < _countof(Known); i++)
    {
        CComPtr<IUnknown> Object;

        winetest_push_context("known %u", i);
        ok_hex(World.Merged->QueryInterface(*Known[i], reinterpret_cast<void **>(&Object)), S_OK);
        winetest_pop_context();
    }
    for (UINT i = 0; i < _countof(Unknown); i++)
    {
        CComPtr<IUnknown> Object;

        winetest_push_context("unknown %u", i);
        ok_hex(World.Merged->QueryInterface(*Unknown[i], reinterpret_cast<void **>(&Object)), E_NOINTERFACE);
        winetest_pop_context();
    }

    ok_hex(World.View->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Items), E_FAIL);
    ok_hex(World.Merged->EnumNameSpace(0, &Id), HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));
    World.AddBoth();
    ok_hex(World.Merged->EnumNameSpace(0, &Id), S_OK);
    ok_int(Id, 0);
    ok_hex(World.Merged->QueryNameSpace(0, &Guid, NULL), S_OK);
    ok(IsEqualGUID(Guid, FirstId), "first source\n");
    ok_hex(World.Merged->EnumNameSpace(1, &Id), S_OK);
    ok_int(Id, 1);
    ok_hex(World.Merged->QueryNameSpace(1, &Guid, NULL), S_OK);
    ok(IsEqualGUID(Guid, SecondId), "second source\n");
    ok_hex(World.Merged->EnumNameSpace(2, &Id), HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));
    ok_hex(World.Merged->QueryNameSpace(2, &Guid, NULL), E_INVALIDARG);

    /* The same place again takes the place of the first */
    ok_hex(World.Merged->AddNameSpace(&SecondId, World.First, World.FirstPlace, 0, 0), S_OK);
    ok_hex(World.Merged->QueryNameSpace(0, &Guid, NULL), S_OK);
    ok(IsEqualGUID(Guid, SecondId), "first source after the change\n");
    ok_hex(World.Merged->EnumNameSpace(2, &Id), HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS));

    ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Place)), S_OK);
    ok_hex(Place->GetClassID(&Class), S_OK);
    ok(IsEqualCLSID(Class, CLSID_MergedFolder), "class\n");
    ok_hex(Place->GetCurFolder(&Where), S_FALSE);
    ok_ptr(static_cast<PVOID>(Where), NULL);
    ok_hex(Place->Initialize(World.FirstPlace), S_OK);
    ok_hex(Place->GetCurFolder(&Where), S_OK);
    ok(Where && Where != World.FirstPlace && ILIsEqual(Where, World.FirstPlace), "place\n");
    ok_hex(Place->Initialize(World.SecondPlace), S_OK);
    ok_hex(Place->GetCurFolder(&Again), S_OK);
    ok(Again && ILIsEqual(Again, World.SecondPlace), "second place\n");

    ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IFolderType, &Kind)), S_OK);
    ok_hex(Kind->GetFolderType(&Type), S_OK);
    ok(IsEqualGUID(Type, FOLDERTYPEID_Generic), "type\n");
    ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IShellService, &Service)), S_OK);
    ok_hex(Service->SetOwner(NULL), S_OK);
}

/* Files before folders, each by name */
void TestList()
{
    const SHCONTF All = SHCONTF_FOLDERS | SHCONTF_NONFOLDERS;
    CMergedWorld World;
    CComPtr<IEnumIDList> Items, Copy;
    PITEMID_CHILD Item[3] = {};
    ULONG Count = 77;

    World.AddBoth();
    CHECK_LIST(World.View, All, L"back.txt Mixed one.txt same.txt two.txt Both Left Mixed Right ");
    CHECK_LIST(World.View, All | SHCONTF_INCLUDEHIDDEN, L"back.txt front.txt gone.txt Mixed one.txt same.txt two.txt Both Left Mixed Right ");
    CHECK_LIST(World.View, SHCONTF_FOLDERS, L"Both Left Mixed Right ");
    CHECK_LIST(World.View, SHCONTF_NONFOLDERS, L"back.txt Mixed one.txt same.txt two.txt ");
    World.MakeFile(L"b\\new.txt", FILE_ATTRIBUTE_NORMAL);
    CHECK_LIST(World.View, SHCONTF_NONFOLDERS, L"back.txt Mixed new.txt one.txt same.txt two.txt ");

    ok_hex(World.View->EnumObjects(NULL, SHCONTF_NONFOLDERS, &Items), S_OK);
    ok_hex(Items->Next(0, Item, &Count), E_INVALIDARG);
    ok_hex(Items->Next(2, Item, NULL), E_INVALIDARG);
    ok_hex(Items->Next(1, Item, &Count), S_OK);
    ok_int(Count, 1);
    CHECK_NAME(World.View, Item[0], L"back.txt");
    CoTaskMemFree(Item[0]);
    ok_hex(Items->Clone(&Copy), S_OK);
    ok_hex(Copy->Reset(), S_OK);
    ok_hex(Copy->Next(1, Item, &Count), S_OK);
    CHECK_NAME(World.View, Item[0], L"back.txt");
    CoTaskMemFree(Item[0]);
    Copy.Release();
    /* The hidden front.txt and gone.txt count as well */
    ok_hex(Items->Skip(2), S_OK);
    ok_hex(Items->Clone(&Copy), S_OK);
    ok_hex(Items->Next(1, Item, &Count), S_OK);
    CHECK_NAME(World.View, Item[0], L"Mixed");
    CoTaskMemFree(Item[0]);
    ok_hex(Copy->Next(1, Item, &Count), S_OK);
    CHECK_NAME(World.View, Item[0], L"Mixed");
    CoTaskMemFree(Item[0]);
    ok_hex(Items->Skip(50), S_OK);
    Count = 77;
    ok_hex(Items->Next(1, Item, &Count), S_FALSE);
    ok_int(Count, 0);
    ok_hex(Items->Reset(), S_OK);
    /* The two hidden ones count here too, up to the next entry that is shown */
    ok_hex(Items->Next(3, Item, &Count), S_FALSE);
    ok_int(Count, 2);
    for (UINT i = 0; i < Count && i < _countof(Item); i++)
        CoTaskMemFree(Item[i]);
}

/* An item that two folders have, one that only the second has, and one that does not come from here */
void TestItems()
{
    CMergedWorld World;
    CComHeapPtr<ITEMID_CHILD> Same, Two, Both, Plain;
    WCHAR Missing[] = L"none.txt", Name[] = L"same.txt";
    PIDLIST_RELATIVE List = NULL;
    SFGAOF Attributes = SFGAO_FOLDER | SFGAO_STREAM;
    ULONG Eaten = 77;
    DWORD Flags = 77;
    UINT Group = 77;
    LONG Found = 77;
    IShellFolder *Folders[4] = {};
    PIDLIST_ABSOLUTE Places[4] = {};
    PIDLIST_ABSOLUTE Parts[4] = {};
    PCUITEMID_CHILD Foreign;
    CComPtr<IUnknown> Object;
    STRRET Text;
    GUID Guid = {};

    World.AddBoth();
    ok_hex(World.View->ParseDisplayName(NULL, NULL, Name, &Eaten, &List, &Attributes), S_OK);
    Same.Attach(reinterpret_cast<PITEMID_CHILD>(List));
    ok_int(Eaten, 77);
    ok_hex(Attributes, SFGAO_STREAM);
    Attributes = SFGAO_FOLDER;
    ok_hex(World.View->ParseDisplayName(NULL, NULL, Missing, NULL, &List, &Attributes), HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    ok_hex(Attributes, SFGAO_FOLDER);
    Two.Attach(FindItem(World.View, L"two.txt"));
    Both.Attach(FindItem(World.View, L"BOTH"));
    Plain.Attach(FindItem(World.First, L"one.txt"));
    Foreign = Plain;

    CHECK_NAME(World.View, Same, L"same.txt");
    CHECK_NAME(World.View, Both, L"Both");
    ok_hex(World.Merged->GetNameSpaceID(Same, &Guid), S_OK);
    ok(IsEqualGUID(Guid, FirstId), "same.txt\n");
    ok_hex(World.Merged->GetNameSpaceID(Two, &Guid), S_OK);
    ok(IsEqualGUID(Guid, SecondId), "two.txt\n");

    ok_hex(World.Merged->UnWrapIDList(Same, 0, Folders, Places, Parts, &Found), E_INVALIDARG);
    ok_hex(World.Merged->UnWrapIDList(Same, 4, Folders, Places, Parts, &Found), S_FALSE);
    ok_int(Found, 2);
    ok_ptr(Folders[0], static_cast<IShellFolder *>(World.First));
    ok_ptr(Folders[1], static_cast<IShellFolder *>(World.Second));
    ok(ILIsEqual(Places[0], World.FirstPlace), "first place\n");
    ok(ILIsEqual(Places[1], World.SecondPlace), "second place\n");
    CHECK_NAME(World.Second, reinterpret_cast<PCUITEMID_CHILD>(Parts[1]), L"same.txt");
    for (LONG i = 0; i < Found; i++)
    {
        Folders[i]->Release();
        ILFree(Places[i]);
        ILFree(Parts[i]);
    }
    ok_hex(World.Merged->UnWrapIDList(Same, 1, Folders, Places, Parts, &Found), S_OK);
    ok_int(Found, 1);
    Folders[0]->Release();
    ILFree(Places[0]);
    ILFree(Parts[0]);
    ok_hex(World.Merged->GetNameSpaceGroupID(Same, &Group), S_OK);
    ok_int(Group, 0);
    ok_hex(World.Merged->GetFlagsForChild(Same, FirstId, &Flags), S_OK);
    ok_int(Flags, 0);
    Flags = 77;
    ok_hex(World.Merged->GetFlagsForChild(Two, FirstId, &Flags), E_INVALIDARG);

    Attributes = SFGAO_FOLDER | SFGAO_STREAM;
    ok_hex(World.View->GetAttributesOf(1, &Foreign, &Attributes), E_INVALIDARG);
    ok_hex(World.View->GetDisplayNameOf(Foreign, SHGDN_NORMAL, &Text), E_INVALIDARG);
    ok_hex(World.View->BindToObject(Foreign, NULL, IID_IShellFolder, reinterpret_cast<void **>(&Object)), E_INVALIDARG);
    ok_hex(World.View->CompareIDs(0, Foreign, Same), E_INVALIDARG);
    ok_hex(World.View->SetNameOf(NULL, Foreign, L"new", SHGDN_INFOLDER, NULL), E_INVALIDARG);
    ok_hex(World.View->GetUIObjectOf(NULL, 1, &Foreign, IID_IContextMenu, NULL, reinterpret_cast<void **>(&Object)), E_FAIL);
    ok_hex(World.Merged->GetNameSpaceID(Foreign, &Guid), E_INVALIDARG);
    ok_hex(World.Merged->UnWrapIDList(Foreign, 1, Folders, Places, Parts, &Found), S_FALSE);
}

/* A folder before a file, and from different folders by name */
void TestOrder()
{
    static const struct
    {
        PCWSTR First, Second;
        SHORT Result;
    } Cases[] =
    {
        { L"same.txt", L"same.txt", 0 },
        { L"one.txt", L"same.txt", -1 },
        { L"same.txt", L"one.txt", 1 },
        { L"one.txt", L"two.txt", -1 },
        { L"two.txt", L"one.txt", 1 },
        { L"Right", L"one.txt", -1 },
        { L"one.txt", L"Right", 1 },
        { L"Left", L"Right", -1 },
    };
    CMergedWorld World;

    World.AddBoth();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        CComHeapPtr<ITEMID_CHILD> First, Second;
        HRESULT hr;
        SHORT Order;

        First.Attach(FindItem(World.View, Cases[i].First));
        Second.Attach(FindItem(World.View, Cases[i].Second));
        hr = World.View->CompareIDs(0, First, Second);
        Order = static_cast<SHORT>(HRESULT_CODE(hr));
        ok(SUCCEEDED(hr) && (Order > 0) - (Order < 0) == Cases[i].Result, "case %u: 0x%lx\n", i, hr);
    }
}

/* The flags tell which of two folders answers for an item that both have */
void TestFlags()
{
    static const struct
    {
        ULONG First, Second;
        PCWSTR Name;
        BOOL IsHidden;
        HRESULT Menu;
        BOOL IsFirst;
    } Cases[] =
    {
        { 0, 0, L"Both", TRUE, E_FAIL, TRUE },
        { 0xFF00, 0, L"Both", TRUE, S_OK, TRUE },
        { 0xFF00, 0xFF00, L"Both", TRUE, S_OK, TRUE },
        { 0, 0xFF00, L"both", FALSE, S_OK, FALSE },
        { 0, 0x0100, L"Both", TRUE, E_FAIL, FALSE },
        { 0, 0x0200, L"Both", TRUE, E_FAIL, TRUE },
        { 0, 0x0400, L"Both", TRUE, S_OK, TRUE },
        { 0, 0x0800, L"Both", TRUE, E_FAIL, TRUE },
        { 0, 0x1000, L"both", TRUE, E_FAIL, TRUE },
        { 0, 0x1800, L"both", FALSE, E_FAIL, TRUE },
        { 0, 0x2000, L"Both", TRUE, E_FAIL, TRUE },
        { 0, 0x4000, L"Both", TRUE, E_FAIL, TRUE },
        { 0, 0x8000, L"Both", TRUE, E_FAIL, TRUE },
    };

    CMergedWorld World;

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        CComHeapPtr<ITEMID_CHILD> Both, Front;
        CComPtr<IUnknown> Menu;
        CComPtr<IStorage> Storage;
        CComPtr<IStream> Stream;
        PCUITEMID_CHILD Item;
        SFGAOF Attributes = SFGAO_HIDDEN;
        GUID Id = {};

        winetest_push_context("flags 0x%lx 0x%lx", Cases[i].First, Cases[i].Second);
        World.AddBoth(Cases[i].First, Cases[i].Second);
        Both.Attach(FindItem(World.View, L"both"));
        Front.Attach(FindItem(World.View, L"front.txt"));
        Item = Front;
        CHECK_NAME(World.View, Both, Cases[i].Name);
        ok_hex(World.View->GetAttributesOf(1, &Item, &Attributes), S_OK);
        ok_hex(Attributes & SFGAO_HIDDEN, Cases[i].IsHidden ? SFGAO_HIDDEN : 0);
        ok(!StrStrW(ListOf(World.View, SHCONTF_NONFOLDERS), L"front.txt"), "front.txt in the list\n");
        ok_hex(World.View->CreateViewObject(NULL, IID_IContextMenu, reinterpret_cast<void **>(&Menu)), Cases[i].Menu);
        ok_hex(World.Merged->GetNameSpaceID(Both, &Id), S_OK);
        ok(IsEqualGUID(Id, FirstId), "source\n");
        ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IStorage, &Storage)), S_OK);
        ok_hex(Storage->CreateStream(L"made.txt", STGM_CREATE | STGM_WRITE, 0, 0, &Stream), S_OK);
        Stream.Release();
        ok_int(World.Exists(L"a\\made.txt"), Cases[i].IsFirst);
        ok_int(World.Exists(L"b\\made.txt"), !Cases[i].IsFirst);
        ok_hex(Storage->DestroyElement(L"same.txt"), S_OK);
        ok_int(World.Exists(L"a\\same.txt"), !Cases[i].IsFirst);
        ok_int(World.Exists(L"b\\same.txt"), Cases[i].IsFirst);
        Storage->DestroyElement(L"made.txt");
        World.MakeFile(Cases[i].IsFirst ? L"a\\same.txt" : L"b\\same.txt", FILE_ATTRIBUTE_NORMAL);
        World.Renew();
        winetest_pop_context();
    }
}

/* A folder below a merged one is a merged one again. Both folders take part, even one that has to make it first */
void TestBelow()
{
    static const struct
    {
        PCWSTR Name, List;
        ULONG Sources;
    } Cases[] =
    {
        { L"Both", L"x.txt y.txt Deep ", 2 },
        { L"Left", L"", 2 },
        { L"Right", L"", 2 },
        { L"Mixed", L"", 1 },
    };
    CMergedWorld World;
    CComPtr<IPersistFolder2> Root;

    World.AddBoth();
    for (UINT i = 0; i < _countof(Cases) * 2; i++)
    {
        CComHeapPtr<ITEMID_CHILD> Item;
        CComHeapPtr<ITEMIDLIST> Where, Expected;
        CComPtr<IShellFolder> Child;
        CComPtr<IAugmentedShellFolder> Merged;
        CComPtr<IPersistFolder2> Place;
        const UINT Number = i % _countof(Cases);
        const BOOL Placed = i >= _countof(Cases);
        ULONG Id, Sources = 0;

        winetest_push_context("%S %d", Cases[Number].Name, Placed);
        if (i == _countof(Cases))
        {
            ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Root)), S_OK);
            ok_hex(Root->Initialize(World.SecondPlace), S_OK);
        }
        Item.Attach(FindItem(World.View, Cases[Number].Name));
        ok_hex(World.View->BindToObject(Item, NULL, IID_PPV_ARG(IShellFolder, &Child)), S_OK);
        CHECK_LIST(Child, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, Cases[Number].List);
        ok_hex(Child->QueryInterface(IID_PPV_ARG(IAugmentedShellFolder, &Merged)), S_OK);
        while (Merged->EnumNameSpace(Sources, &Id) == S_OK)
            Sources++;
        ok_int(Sources, Cases[Number].Sources);
        ok_hex(Merged->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Place)), S_OK);
        ok_hex(Place->GetCurFolder(&Where), Placed ? S_OK : S_FALSE);
        if (Placed)
        {
            Expected.Attach(ILCombine(World.SecondPlace, Item));
            ok(Where && ILIsEqual(Where, Expected), "place\n");
        }
        if (!Number)
        {
            CComHeapPtr<ITEMID_CHILD> Deep;
            CComPtr<IShellFolder> Under;

            Deep.Attach(FindItem(Child, L"Deep"));
            ok_hex(Child->BindToStorage(Deep, NULL, IID_PPV_ARG(IShellFolder, &Under)), S_OK);
            CHECK_LIST(Under, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, L"z.txt ");
        }
        if (Number == 1 && Placed)
        {
            CreateDirectoryW(CStringW(World.Root) + L"\\b\\Left", NULL);
            World.MakeFile(L"b\\Left\\late.txt", FILE_ATTRIBUTE_NORMAL);
            CHECK_LIST(Child, SHCONTF_NONFOLDERS, L"late.txt ");
        }
        winetest_pop_context();
    }
}

/* The view, the menus and the data of the items */
void TestObjects()
{
    static const IID *const Kinds[] = { &IID_IContextMenu, &IID_IDataObject, &IID_IExtractIconW };
    CMergedWorld World;
    CComPtr<IPersistFolder2> Place;
    CComHeapPtr<ITEMID_CHILD> Same, Two, Both;
    CComPtr<IDataObject> Data;
    FORMATETC Format = { static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_SHELLIDLISTW)), NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};

    World.AddBoth();
    for (UINT i = 0; i < 2; i++)
    {
        static const struct
        {
            const IID *Kind;
            HRESULT Result[2];
        } Views[] =
        {
            { &IID_IShellView, { HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), S_OK } },
            { &IID_IContextMenu, { S_OK, S_OK } },
            { &IID_IDropTarget, { S_OK, S_OK } },
        };

        for (UINT k = 0; k < _countof(Views); k++)
        {
            CComPtr<IUnknown> Object;

            winetest_push_context("view %u, place %u", k, i);
            ok_hex(World.View->CreateViewObject(NULL, *Views[k].Kind, reinterpret_cast<void **>(&Object)), Views[k].Result[i]);
            winetest_pop_context();
        }
        ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IPersistFolder2, &Place)), S_OK);
        ok_hex(Place->Initialize(World.FirstPlace), S_OK);
        Place.Release();
    }

    Same.Attach(FindItem(World.View, L"same.txt"));
    Two.Attach(FindItem(World.View, L"two.txt"));
    Both.Attach(FindItem(World.View, L"Both"));
    for (UINT i = 0; i < 4; i++)
    {
        PCUITEMID_CHILD Items[] = { i == 1 ? Two : i == 2 ? Both : Same, Two };
        CComPtr<IUnknown> Object;

        for (UINT k = 0; k < _countof(Kinds); k++)
        {
            winetest_push_context("items %u, object %u", i, k);
            ok_hex(World.View->GetUIObjectOf(NULL, i == 3 ? 2 : 1, Items, *Kinds[k], NULL, reinterpret_cast<void **>(&Object)), S_OK);
            Object.Release();
            winetest_pop_context();
        }
        ok_hex(World.View->GetUIObjectOf(NULL, 1, Items, IID_IDropTarget, NULL, reinterpret_cast<void **>(&Object)), i == 2 ? S_OK : E_NOTIMPL);
    }

    PCUITEMID_CHILD Items[] = { Same, Two };
    ok_hex(World.View->GetUIObjectOf(NULL, 2, Items, IID_IDataObject, NULL, reinterpret_cast<void **>(&Data)), S_OK);
    ok_hex(Data->GetData(&Format, &Medium), S_OK);
    if (Medium.hGlobal)
    {
        const CIDA *List = static_cast<const CIDA *>(GlobalLock(Medium.hGlobal));

        ok_int(List->cidl, 2);
        ok(ILIsEqual(HIDA_GetPIDLFolder(List), World.FirstPlace), "folder of the data\n");
        ok(ILIsEqual(reinterpret_cast<PCIDLIST_ABSOLUTE>(HIDA_GetPIDLItem(List, 1)), reinterpret_cast<PCIDLIST_ABSOLUTE>(Items[1])), "second item of the data\n");
        GlobalUnlock(Medium.hGlobal);
        ReleaseStgMedium(&Medium);
    }
}

/* The headers have only the name of the structure. The caller names the parts that it wants */
struct NAMESPACEINFO
{
    DWORD Size;
    DWORD Mask;
    DWORD Flags;
    IShellFolder *Folder;
    GUID Id;
    PIDLIST_ABSOLUTE Location;
    UINT Group;
};

void TestNameSpaceInfo()
{
    static const struct { DWORD SizeChange, Mask; ULONG Number; HRESULT Result; } Rows[] =
    {
        { 0, 0, 1, S_OK }, { 0, 0x01, 1, S_OK }, { 0, 0x02, 1, S_OK }, { 0, 0x04, 1, S_OK }, { 0, 0x08, 1, S_OK }, { 0, 0x10, 1, S_OK },
        { 0, 0x1F, 0, S_OK }, { 0, 0x1F, 1, S_OK }, { 0, 0x1F, 2, E_INVALIDARG }, { 0, 0x20, 1, E_INVALIDARG }, { 0, 0x3F, 1, E_INVALIDARG },
        { 0, 0x80000001, 1, E_INVALIDARG }, { 4, 0, 1, E_INVALIDARG }, { static_cast<DWORD>(-4), 0, 1, E_INVALIDARG }
    };
    CMergedWorld World;

    ok_hex(World.Merged->AddNameSpace(&FirstId, World.First, World.FirstPlace, 0xFF00, 5), S_OK);
    ok_hex(World.Merged->AddNameSpace(&SecondId, World.Second, World.SecondPlace, 0x34, 7), S_OK);
    for (UINT i = 0; i < _countof(Rows); i++)
    {
        const DWORD Given = SUCCEEDED(Rows[i].Result) ? Rows[i].Mask : 0;
        const BOOL Second = Rows[i].Number == 1;
        NAMESPACEINFO Info = {};

        winetest_push_context("row %u", i);
        Info.Size = sizeof(Info) + Rows[i].SizeChange;
        Info.Mask = Rows[i].Mask;
        ok_hex(World.Merged->QueryNameSpace2(Rows[i].Number, reinterpret_cast<QUERYNAMESPACEINFO *>(&Info)), Rows[i].Result);
        ok_hex(Info.Size, sizeof(Info) + Rows[i].SizeChange);
        ok_hex(Info.Mask, Rows[i].Mask);
        ok_hex(Info.Flags, Given & 0x01 ? (Second ? 0x34 : 0xFF00) : 0);
        ok_ptr(Info.Folder, Given & 0x02 ? (Second ? World.Second.p : World.First.p) : NULL);
        ok(IsEqualGUID(Info.Id, Given & 0x04 ? (Second ? SecondId : FirstId) : GUID_NULL), "another source\n");
        ok(!Info.Location == !(Given & 0x08), "location %p\n", Info.Location);
        ok(!Info.Location || ILIsEqual(Info.Location, Second ? World.SecondPlace : World.FirstPlace), "another location\n");
        ok_int(Info.Group, Given & 0x10 ? (Second ? 7 : 5) : 0);
        ILFree(Info.Location);
        if (Info.Folder)
            Info.Folder->Release();
        winetest_pop_context();
    }
}

/* The columns are those of the folder that has the names */
void TestColumns()
{
    CMergedWorld World;
    SHCOLUMNID Column = {}, Expected = {};
    SHCOLSTATEF State = 0, ExpectedState = 0;
    CComPtr<IShellFolder2> First;
    ULONG Sort = 77, Display = 77;
    GUID Search = FirstId;
    IEnumExtraSearch *Searches = reinterpret_cast<IEnumExtraSearch *>(1);

    World.AddBoth();
    ok_hex(World.First->QueryInterface(IID_PPV_ARG(IShellFolder2, &First)), S_OK);
    ok_hex(World.View->GetDefaultColumn(0, &Sort, &Display), E_NOTIMPL);
    ok_int(Sort, 77);
    ok_int(Display, 77);
    ok_hex(World.View->GetDefaultSearchGUID(&Search), E_NOTIMPL);
    ok(IsEqualGUID(Search, FirstId), "search\n");
    ok_hex(World.View->EnumSearches(&Searches), E_NOTIMPL);
    ok_ptr(Searches, NULL);
    for (UINT i = 0; i < 4; i++)
    {
        ok_hex(World.View->GetDefaultColumnState(i, &State), First->GetDefaultColumnState(i, &ExpectedState));
        ok_hex(State, ExpectedState);
        ok_hex(World.View->MapColumnToSCID(i, &Column), First->MapColumnToSCID(i, &Expected));
        ok(!memcmp(&Column, &Expected, sizeof(Column)), "column %u\n", i);
    }
}

/* New elements go to one folder. Old ones are found in every folder */
void TestStorage()
{
    const ULONG Write = STGM_CREATE | STGM_WRITE;
    CMergedWorld World;
    CComPtr<IStorage> Storage, Below;
    CComPtr<IStream> Stream;
    CComPtr<IEnumSTATSTG> Elements;
    CStringW Names;
    STATSTG Element = {};

    World.AddBoth();
    ok_hex(World.Merged->QueryInterface(IID_PPV_ARG(IStorage, &Storage)), S_OK);
    ok_hex(Storage->EnumElements(0, NULL, 0, &Elements), S_OK);
    while (Elements && Elements->Next(1, &Element, NULL) == S_OK)
    {
        Names += CStringW(Element.pwcsName) + (Element.type == STGTY_STORAGE ? L"/ " : L" ");
        CoTaskMemFree(Element.pwcsName);
    }
    ok(Names == L"back.txt front.txt gone.txt Mixed one.txt same.txt two.txt Both/ Left/ Mixed/ Right/ ", "'%S'\n", static_cast<PCWSTR>(Names));
    ok_hex(Storage->CreateStream(L"made.txt", Write, 0, 0, &Stream), S_OK);
    Stream.Release();
    ok_int(World.Exists(L"a\\made.txt"), TRUE);
    ok_int(World.Exists(L"b\\made.txt"), FALSE);
    ok_hex(Storage->CreateStream(L"two.txt", Write, 0, 0, &Stream), S_OK);
    Stream.Release();
    ok_int(World.Exists(L"a\\two.txt"), TRUE);
    ok_hex(Storage->CreateStorage(L"Folder", STGM_CREATE | STGM_READWRITE, 0, 0, &Below), S_OK);
    Below.Release();
    ok_int(World.Exists(L"a\\Folder"), TRUE);
    ok_int(World.Exists(L"b\\Folder"), FALSE);
    ok_hex(Storage->OpenStream(L"same.txt", NULL, STGM_READ, 0, &Stream), S_OK);
    Stream.Release();
    ok_hex(Storage->OpenStream(L"none.txt", NULL, STGM_READ, 0, &Stream), STG_E_FILENOTFOUND);
    ok_hex(Storage->OpenStorage(L"Right", NULL, STGM_READ, NULL, 0, &Below), S_OK);
    Below.Release();

    /* Only one at a time goes away */
    ok_hex(Storage->DestroyElement(L"same.txt"), S_OK);
    ok_int(World.Exists(L"a\\same.txt"), FALSE);
    ok_int(World.Exists(L"b\\same.txt"), TRUE);
    ok_hex(Storage->DestroyElement(L"same.txt"), S_OK);
    ok_int(World.Exists(L"b\\same.txt"), FALSE);

    ok_hex(Storage->Commit(STGC_DEFAULT), S_OK);
    ok_hex(Storage->Revert(), E_NOTIMPL);
    ok_hex(Storage->SetClass(CLSID_NULL), E_NOTIMPL);
    ok_hex(Storage->SetStateBits(0, 0), E_NOTIMPL);
    ok_hex(Storage->SetElementTimes(L"one.txt", NULL, NULL, NULL), E_NOTIMPL);
    ok_hex(Storage->CopyTo(0, NULL, NULL, Storage), E_NOTIMPL);
    ok_hex(Storage->Stat(&Element, STATFLAG_NONAME), E_NOINTERFACE);
}
}

START_TEST(MergedFolder)
{
    CoInitialize(NULL);
    TestSources();
    TestList();
    TestItems();
    TestOrder();
    TestFlags();
    TestBelow();
    TestObjects();
    TestColumns();
    TestNameSpaceInfo();
    TestStorage();
    CoUninitialize();
}
