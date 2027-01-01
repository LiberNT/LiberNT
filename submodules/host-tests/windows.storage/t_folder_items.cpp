/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a folder says about its items: which there are, their attributes and their icons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

#define KNOWN_TEXT L"{11111111-2222-3333-4444-555555555555}"
#define HIDDEN FILE_ATTRIBUTE_HIDDEN
#define SUPER (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

/* The first letters of the items a folder lists, in the order they come */
static void Lists(IShellFolder *Folder, DWORD Flags, const WCHAR *Expected)
{
    CComPtr<IEnumIDList> Items;
    WCHAR Seen[64], Name[MAX_PATH];
    LPITEMIDLIST Item;
    ULONG Fetched;

    HOST_CHECK(Folder->EnumObjects(NULL, Flags, &Items) == S_OK);
    for (int Round = 0; Round < 2; Round++)
    {
        unsigned Count = 0;

        while (Items->Next(1, &Item, &Fetched) == S_OK && Count < _countof(Seen) - 1)
        {
            HOST_CHECK(Fetched == 1);
            _ILSimpleGetTextW(Item, Name, _countof(Name));
            Seen[Count++] = Name[0];
            ILFree(Item);
        }
        Seen[Count] = 0;
        HOST_CHECK_MSG(!wcscmp(Seen, Expected), "flags %x, round %d, %u items", (unsigned)Flags, Round, Count);
        HOST_CHECK(Items->Next(1, &Item, &Fetched) == S_FALSE && !Fetched);
        HOST_CHECK(Items->Reset() == S_OK);
    }
}

static void Enumeration(void)
{
    CComPtr<CFSFolder> Folder, None;
    CComPtr<IEnumIDList> Items;
    LPITEMIDLIST Two[4];
    ULONG Fetched = 9;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\a.txt", FILE_ATTRIBUTE_ARCHIVE, 1);
    AddFile(L"C:\\dir\\b", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\c.txt", HIDDEN, 1);
    AddFile(L"C:\\dir\\d", SUPER | FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\e.zip", FILE_ATTRIBUTE_ARCHIVE, 1);
    RegistryValue(L"HKCR\\.zip\\CLSID", NULL, KNOWN_TEXT);
    RegistryNumber(L"HKCR\\CLSID\\" KNOWN_TEXT L"\\ShellFolder", L"Attributes", SFGAO_FOLDER);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    Lists(Folder, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, L"abe");
    Lists(Folder, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN, L"abce");
    Lists(Folder, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN | SHCONTF_INCLUDESUPERHIDDEN, L"abcde");
    Lists(Folder, SHCONTF_FOLDERS, L"be");
    Lists(Folder, SHCONTF_NONFOLDERS, L"a");

    /* One item is looked for at a time, and what is not asked for is not looked for */
    HOST_CHECK(Folder->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Items) == S_OK);
    FindCalls = 0;
    HOST_CHECK(Items->Next(1, Two, NULL) == S_OK);
    HOST_CHECK(FindCalls == 3);
    ILFree(Two[0]);
    HOST_CHECK(Items->Skip(1) == S_OK);
    HOST_CHECK(Items->Next(4, Two, &Fetched) == S_OK && Fetched == 1);
    ILFree(Two[0]);
    HOST_CHECK(Items->Skip(1) == S_FALSE);
    HOST_CHECK(Items->Next(2, Two, NULL) == E_INVALIDARG);
    Items.Release();

    /* A search that is given up is closed, and lack of memory ends it */
    HOST_CHECK(Folder->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Items) == S_OK);
    HOST_CHECK(Items->Next(1, Two, NULL) == S_OK);
    ILFree(Two[0]);
    Items.Release();
    for (int Allocations = 0; Allocations < 3; Allocations++)
    {
        HOST_CHECK(Folder->EnumObjects(NULL, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &Items) == S_OK);
        FailAllocationAfter = Allocations;
        HOST_CHECK(Items->Next(1, Two, &Fetched) == E_OUTOFMEMORY && !Fetched);
        FailAllocationAfter = -1;
        Items.Release();
    }
    HOST_CHECK(Folder->EnumObjects(NULL, 0, NULL) == E_INVALIDARG);
    Folder.Release();

    HOST_CHECK(ShellObjectCreator(None) == S_OK);
    HOST_CHECK(None->EnumObjects(NULL, SHCONTF_FOLDERS, &Items) == S_OK);
    HOST_CHECK(Items->Next(1, Two, &Fetched) == S_FALSE);
    None.Release();
    Items.Release();
    HOST_CHECK(NewFolder(L"C:\\gone", Folder) == S_OK);
    HOST_CHECK(Folder->EnumObjects(NULL, SHCONTF_FOLDERS, &Items) == S_OK);
    HOST_CHECK(Items->Next(1, Two, &Fetched) == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
    Items.Release();
    Folder.Release();
    Forget();
}

static DWORD AttributesOf(IShellFolder *Folder, const WCHAR *Name, DWORD File, DWORD Asked)
{
    LPITEMIDLIST Item = MakeItem(Name, File);
    PCUITEMID_CHILD Child = Item;

    HOST_CHECK(Folder->GetAttributesOf(1, &Child, &Asked) == S_OK);
    ILFree(Item);
    return Asked;
}

static void Attributes(void)
{
    const DWORD All = 0xffffffff & ~(SFGAO_VALIDATE | SFGAO_HASSUBFOLDER);
    CComPtr<CFSFolder> Folder;
    LPITEMIDLIST File = MakeItem(L"a.txt", FILE_ATTRIBUTE_ARCHIVE), Gone = MakeItem(L"gone", FILE_ATTRIBUTE_ARCHIVE),
                 Drive = _ILCreateDrive(L"C:\\");
    PCUITEMID_CHILD Items[3] = { File, Gone, NULL };
    DWORD Value;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\a.txt", FILE_ATTRIBUTE_ARCHIVE, 1);
    AddFile(L"C:\\dir\\b", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\b\\deep", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\flat", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\flat\\x.txt", FILE_ATTRIBUTE_ARCHIVE, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);

    HOST_CHECK(AttributesOf(Folder, L"a.txt", FILE_ATTRIBUTE_ARCHIVE, All) == 0x40400177);
    HOST_CHECK(AttributesOf(Folder, L"b", FILE_ATTRIBUTE_DIRECTORY, All) == 0x7080017f);
    HOST_CHECK(AttributesOf(Folder, L"a.txt", FILE_ATTRIBUTE_READONLY, SFGAO_READONLY) & SFGAO_READONLY);
    HOST_CHECK(AttributesOf(Folder, L"a.lnk", FILE_ATTRIBUTE_ARCHIVE, SFGAO_LINK) & SFGAO_LINK);
    HOST_CHECK(!(AttributesOf(Folder, L"a.txt", FILE_ATTRIBUTE_ARCHIVE, SFGAO_LINK) & SFGAO_LINK));
    HOST_CHECK(AttributesOf(Folder, L"~a", HIDDEN, SFGAO_SYSTEM) & SFGAO_SYSTEM);
    HOST_CHECK(!(AttributesOf(Folder, L"a", HIDDEN, SFGAO_SYSTEM) & SFGAO_SYSTEM));
    HOST_CHECK(AttributesOf(Folder, L"a", HIDDEN, SFGAO_NONENUMERATED) & SFGAO_NONENUMERATED);
    HOST_CHECK((AttributesOf(Folder, L"a", HIDDEN, SFGAO_GHOSTED | SFGAO_HIDDEN) & (SFGAO_GHOSTED | SFGAO_HIDDEN)) ==
               (SFGAO_GHOSTED | SFGAO_HIDDEN));
    HOST_CHECK(AttributesOf(Folder, L"b", FILE_ATTRIBUTE_DIRECTORY, SFGAO_HASSUBFOLDER) & SFGAO_HASSUBFOLDER);
    HOST_CHECK(!(AttributesOf(Folder, L"flat", FILE_ATTRIBUTE_DIRECTORY, SFGAO_HASSUBFOLDER) & SFGAO_HASSUBFOLDER));
    HOST_CHECK(AttributesOf(Folder, L"a.txt", FILE_ATTRIBUTE_ARCHIVE, 0) == 0);

    RegistryValue(L"HKCR\\.zip\\CLSID", NULL, KNOWN_TEXT);
    RegistryNumber(L"HKCR\\CLSID\\" KNOWN_TEXT L"\\ShellFolder", L"Attributes", SFGAO_FOLDER | SFGAO_BROWSABLE);
    Value = AttributesOf(Folder, L"a.zip", FILE_ATTRIBUTE_ARCHIVE, All);
    HOST_CHECK((Value & (SFGAO_FOLDER | SFGAO_STREAM | SFGAO_STORAGE | SFGAO_BROWSABLE | SFGAO_FILESYSANCESTOR)) ==
               (SFGAO_FOLDER | SFGAO_STREAM | SFGAO_STORAGE | SFGAO_BROWSABLE));

    /* SFGAO_VALIDATE asks whether the item is there; the answer itself never has the bit */
    Value = SFGAO_VALIDATE | SFGAO_FILESYSTEM;
    HOST_CHECK(Folder->GetAttributesOf(1, &Items[0], &Value) == S_OK);
    HOST_CHECK((Value & SFGAO_FILESYSTEM) && !(Value & SFGAO_VALIDATE));
    Value = SFGAO_VALIDATE | SFGAO_FILESYSTEM;
    HOST_CHECK(Folder->GetAttributesOf(1, &Items[1], &Value) == E_FAIL);

    /* Everything but a single item gets what several files have in common */
    Value = SFGAO_CANCOPY;
    HOST_CHECK(Folder->GetAttributesOf(2, Items, &Value) == S_OK && Value == 0x40000145);
    Value = SFGAO_CANDELETE;
    HOST_CHECK(Folder->GetAttributesOf(2, Items, &Value) == S_OK && Value == 0x40000177);
    Value = SFGAO_CANCOPY;
    HOST_CHECK(Folder->GetAttributesOf(0, NULL, &Value) == S_OK && Value == 0x40000145);
    Items[0] = Drive;
    Value = SFGAO_CANCOPY;
    HOST_CHECK(Folder->GetAttributesOf(1, Items, &Value) == S_OK && Value == 0x40000145);
    Value = SFGAO_CANCOPY;
    HOST_CHECK(Folder->GetAttributesOf(1, &Items[2], &Value) == S_OK && Value == 0x40000145);
    HOST_CHECK(Folder->GetAttributesOf(1, Items, NULL) == E_INVALIDARG);
    HOST_CHECK(Folder->GetAttributesOf(1, NULL, &Value) == E_INVALIDARG);
    Folder.Release();

    HOST_CHECK(NewFolder(L"C:\\", Folder) == S_OK);
    Value = SFGAO_CANCOPY;
    HOST_CHECK(Folder->GetAttributesOf(0, NULL, &Value) == S_OK && Value == 0x40000145);
    Folder.Release();
    ILFree(File);
    ILFree(Gone);
    ILFree(Drive);
    Forget();
}

static void AskForIcon(IShellFolder *Folder, const WCHAR *Name, DWORD Attributes)
{
    LPITEMIDLIST Item = MakeItem(Name, Attributes);
    PCUITEMID_CHILD Child = Item;
    CComPtr<IExtractIconW> Icon;

    memset(&Asked, 0, sizeof(Asked));
    HOST_CHECK(Folder->GetUIObjectOf(NULL, 1, &Child, IID_NULL_PPV_ARG(IExtractIconW, &Icon)) == S_OK);
    ILFree(Item);
}

static void FileIcon(const WCHAR *Value, const WCHAR *Name, const WCHAR *File, int Index)
{
    CComPtr<CFSFolder> Folder;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    RegistryValue(L"HKCR\\.abc\\DefaultIcon", NULL, Value);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    AskForIcon(Folder, Name, FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK_MSG(!wcscmp(Asked.CacheIcon, File) && Asked.CacheIndex == Index, "index %d", Asked.CacheIndex);
    HOST_CHECK(!wcscmp(Asked.NormalIcon, L"*") && Asked.NormalIndex == 42);
    HOST_CHECK(Asked.IconFlags == (GIL_NOTFILENAME | GIL_PERCLASS));
    Folder.Release();
    Forget();
}

static void FileIcons(void)
{
    CComPtr<CFSFolder> Folder;

    FileIcon(L"C:\\x.dll,3", L"a.abc", L"C:\\x.dll", 3);
    FileIcon(L"C:\\x.dll,-101", L"a.abc", L"C:\\x.dll", -101);
    FileIcon(L"C:\\x.dll,-1234", L"a.abc", L"C:\\x.dll", -1234);
    FileIcon(L"C:\\x.dll,-31234", L"a.abc", L"C:\\x.dll", -31234);
    FileIcon(L"C:\\x.dll", L"a.abc", L"C:\\x.dll", 0);
    FileIcon(L"\"C:\\with space\\x.dll\",2", L"a.abc", L"C:\\with space\\x.dll", 2);
    FileIcon(L"C:\\x.dll,3", L"a.other", swShell32Name, 0);
    FileIcon(L"C:\\x.dll,3", L"none", swShell32Name, 0);

    RegistryValue(L"HKCR\\.exe\\DefaultIcon", NULL, L"%1");
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    AskForIcon(Folder, L"a.exe", FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK(!wcscmp(Asked.NormalIcon, L"C:\\dir\\a.exe") && !Asked.NormalIndex);
    HOST_CHECK(Asked.IconFlags == (GIL_NOTFILENAME | GIL_PERINSTANCE));
    Folder.Release();
    Forget();
}

typedef struct
{
    const WCHAR *Key, *Value;
} INI_ENTRY;

/* A folder with this desktop.ini; NULL for a file name means the ordinary folder icon */
static void FolderIcon(DWORD Attributes, const INI_ENTRY *Entries, unsigned Count, const WCHAR *File, int Index)
{
    CComPtr<CFSFolder> Folder;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\own", FILE_ATTRIBUTE_DIRECTORY | Attributes, 0);
    RegistryValue(L"HKCR\\CLSID\\" KNOWN_TEXT L"\\DefaultIcon", NULL, L"C:\\class.dll,-9");
    for (unsigned Entry = 0; Entry < Count; Entry++)
        AddIni(L"C:\\dir\\own\\desktop.ini", L".ShellClassInfo", Entries[Entry].Key, Entries[Entry].Value);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    AskForIcon(Folder, L"own", FILE_ATTRIBUTE_DIRECTORY | Attributes);
    HOST_CHECK_MSG(!wcscmp(Asked.NormalIcon, File ? File : swShell32Name) && Asked.NormalIndex == (File ? Index : -IDI_SHELL_FOLDER),
                   "entry %u, index %d", Count ? Entries[0].Key[0] : 0, Asked.NormalIndex);
    HOST_CHECK(!wcscmp(Asked.OpenIcon, File ? File : swShell32Name) && Asked.OpenIndex == (File ? Index : -IDI_SHELL_FOLDER - 1));
    HOST_CHECK(!wcscmp(Asked.DefaultIcon, swShell32Name) && Asked.DefaultIndex == -IDI_SHELL_FOLDER);
    Folder.Release();
    Forget();
}

static void FolderIcons(void)
{
    static const INI_ENTRY File[] = { { L"IconFile", L"own.ico" }, { L"IconIndex", L"4" } };
    static const INI_ENTRY Absolute[] = { { L"IconFile", L"D:\\own.ico" } };
    static const INI_ENTRY Resource[] = { { L"IconResource", L"C:\\res.dll,-1234" } };
    static const INI_ENTRY Both[] = { { L"IconFile", L"own.ico" }, { L"IconResource", L"C:\\res.dll,-5" } };
    static const INI_ENTRY Class[] = { { L"CLSID", KNOWN_TEXT } };
    static const INI_ENTRY Second[] = { { L"CLSID", L"{0}" }, { L"CLSID2", KNOWN_TEXT } };
    static const INI_ENTRY TooLong[] = { { L"IconFile", L"%long%\\own.ico" } };
    static NAME Long;
    INI_ENTRY LongClass[] = { { L"CLSID", Repeat(Long.Text, L"c", 'c', 255) } };
    CComPtr<CFSFolder> Folder;

    FolderIcon(0, NULL, 0, NULL, 0);
    FolderIcon(0, File, _countof(File), NULL, 0);
    FolderIcon(FILE_ATTRIBUTE_READONLY, NULL, 0, NULL, 0);
    FolderIcon(FILE_ATTRIBUTE_READONLY, File, _countof(File), L"C:\\dir\\own\\own.ico", 4);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, Absolute, _countof(Absolute), L"D:\\own.ico", 0);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, Resource, _countof(Resource), L"C:\\res.dll", -1234);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, Both, _countof(Both), L"C:\\res.dll", -5);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, Class, _countof(Class), L"C:\\class.dll", -9);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, Second, _countof(Second), L"C:\\class.dll", -9);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, TooLong, _countof(TooLong), NULL, 0);
    FolderIcon(FILE_ATTRIBUTE_SYSTEM, LongClass, _countof(LongClass), NULL, 0);

    AddKnownFolder(&FOLDERID_Music, L"C:\\dir\\Music\\");
    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\Music", FILE_ATTRIBUTE_DIRECTORY, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    AskForIcon(Folder, L"Music", FILE_ATTRIBUTE_DIRECTORY);
    HOST_CHECK(!wcscmp(Asked.NormalIcon, swShell32Name) && Asked.NormalIndex == -IDI_SHELL_MY_MUSIC);
    HOST_CHECK(Asked.OpenIndex == -IDI_SHELL_MY_MUSIC);
    Folder.Release();
    Forget();
}

static void IconIndexes(void)
{
    LPITEMIDLIST Item = MakeItem(L"a.abc", FILE_ATTRIBUTE_ARCHIVE), Program = MakeItem(L"a.exe", FILE_ATTRIBUTE_ARCHIVE);
    CComPtr<CFSFolder> Folder;
    int Index = 0;

    RegistryValue(L"HKCR\\.abc\\DefaultIcon", NULL, L"C:\\x.dll,3");
    RegistryValue(L"HKCR\\.exe\\DefaultIcon", NULL, L"%1");
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(Folder->GetIconOf(Item, 0, &Index) == S_OK && Index == 42);
    HOST_CHECK(Folder->GetIconOf(Program, 0, &Index) == S_FALSE);
    HOST_CHECK(Folder->GetIconOf(NULL, 0, &Index) == E_INVALIDARG);
    HOST_CHECK(Folder->GetOverlayIndex(Item, &Index) == S_OK && Index == 10);
    HOST_CHECK(Folder->GetOverlayIconIndex(Item, &Index) == S_OK && Index == 11);
    Folder.Release();
    ILFree(Item);
    ILFree(Program);
    Forget();
}

int main(void)
{
    Enumeration();
    Attributes();
    FileIcons();
    IconIndexes();
    FolderIcons();
    return HOST_CHECK_DONE();
}
