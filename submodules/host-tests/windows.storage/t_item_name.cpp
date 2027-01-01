/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names become items, items become names, and neither is ever cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fsfolder.h"

typedef struct
{
    WCHAR Text[TEXT_ROOM];
} NAME;

#define TOO_LONG(Result) ((Result) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) || (Result) == STRSAFE_E_INSUFFICIENT_BUFFER)

/* The items of a list, joined; a folder is marked by its backslash */
static const WCHAR *ListText(LPCITEMIDLIST List)
{
    static NAME Joined;
    WCHAR Name[MAX_PATH];

    Joined.Text[0] = 0;
    for (; List && List->mkid.cb; List = ILGetNext(List))
    {
        _ILSimpleGetTextW(List, Name, _countof(Name));
        wcscat(Joined.Text, Name);
        if (_ILIsFolder(List))
            wcscat(Joined.Text, L"\\");
    }
    return Joined.Text;
}

static HRESULT Parse(IShellFolder *Folder, IBindCtx *Context, const WCHAR *Name, const WCHAR *Expected, DWORD *Attributes = NULL)
{
    NAME Copy;
    LPITEMIDLIST List = (LPITEMIDLIST)0x1234;
    HRESULT Result;

    wcscpy(Copy.Text, Name);
    Result = Folder->ParseDisplayName(NULL, Context, Copy.Text, NULL, &List, Attributes);
    HOST_CHECK(!wcscmp(Copy.Text, Name));
    if (Expected)
        HOST_CHECK(Result == S_OK && !wcscmp(ListText(List), Expected));
    else
        HOST_CHECK_MSG(FAILED(Result) && !List, "result %x, list %p", (unsigned)Result, List);
    if (SUCCEEDED(Result))
        ILFree(List);
    return Result;
}

static void ParseExisting(void)
{
    CComPtr<CFSFolder> Folder;
    LPITEMIDLIST List;
    DWORD Attributes;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\sub\\a.txt", FILE_ATTRIBUTE_ARCHIVE, 5);
    HOST_CHECK(NewFolder(L"C:\\", Folder) == S_OK);

    Parse(Folder, NULL, L"dir", L"dir\\");
    Parse(Folder, NULL, L"dir\\", L"dir\\");
    Parse(Folder, NULL, L"dir\\sub", L"dir\\sub\\");
    Parse(Folder, NULL, L"dir\\sub\\a.txt", L"dir\\sub\\a.txt");
    Attributes = SFGAO_FOLDER | SFGAO_STREAM;
    Parse(Folder, NULL, L"dir\\sub\\a.txt", L"dir\\sub\\a.txt", &Attributes);
    HOST_CHECK((Attributes & (SFGAO_FOLDER | SFGAO_STREAM)) == SFGAO_STREAM);
    Attributes = SFGAO_FOLDER | SFGAO_STREAM;
    Parse(Folder, NULL, L"dir", L"dir\\", &Attributes);
    HOST_CHECK((Attributes & (SFGAO_FOLDER | SFGAO_STREAM)) == SFGAO_FOLDER);

    HOST_CHECK(Folder->ParseDisplayName(NULL, NULL, NULL, NULL, &List, NULL) == E_INVALIDARG && !List);
    HOST_CHECK(Folder->ParseDisplayName(NULL, NULL, (LPOLESTR)L"dir", NULL, NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Parse(Folder, NULL, L"", NULL) == E_INVALIDARG);
    HOST_CHECK(Parse(Folder, NULL, L"\\dir", NULL) == E_INVALIDARG);
    HOST_CHECK(Parse(Folder, NULL, L"a?b", NULL) == E_INVALIDARG);
    HOST_CHECK(Parse(Folder, NULL, L"none", NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    HOST_CHECK(Parse(Folder, NULL, L"none\\a.txt", NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    HOST_CHECK(Parse(Folder, NULL, L"dir\\none", NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    HOST_CHECK(Parse(Folder, NULL, L"NUL", NULL) == HRESULT_FROM_WIN32(ERROR_BAD_DEVICE));
    HOST_CHECK(Parse(Folder, CreateContext, L"NUL", NULL) == HRESULT_FROM_WIN32(ERROR_BAD_DEVICE));
    Parse(Folder, CreateContext, L"new.txt", L"new.txt");
    Parse(Folder, CreateContext, L"dir\\new.txt", L"dir\\new.txt");
    Parse(Folder, CreateContext, L"none\\new.txt", NULL);
    Folder.Release();
    Forget();
}

/* The caller says what the last element is; nobody looks for it */
static void ParseDescribed(void)
{
    CComPtr<CFSFolder> Folder;
    LPITEMIDLIST List = NULL;
    NAME Name;

    HOST_CHECK(NewFolder(L"C:\\", Folder) == S_OK);
    memset(&ExistingData, 0, sizeof(ExistingData));
    ExistingData.dwFileAttributes = FILE_ATTRIBUTE_ARCHIVE;
    ExistingData.nFileSizeLow = 77;
    wcscpy(ExistingData.cAlternateFileName, L"SHORT~1.TXT");
    Parse(Folder, ExistingContext, L"a.txt", L"a.txt");
    Parse(Folder, ExistingContext, L"x\\y\\a.txt", L"x\\y\\a.txt");
    HOST_CHECK(Folder->ParseDisplayName(NULL, ExistingContext, (LPOLESTR)L"x\\a.txt", NULL, &List, NULL) == S_OK);
    HOST_CHECK(_ILGetFileSize(ILFindLastID(List), NULL, 0) == 77);
    HOST_CHECK(_ILGetFileAttributes(List, NULL, 0) == FILE_ATTRIBUTE_DIRECTORY);
    ILFree(List);

    ExistingData.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
    Parse(Folder, ExistingContext, L"x\\y", L"x\\y\\");
    Parse(Folder, ExistingContext, L"x\\y\\", L"x\\y\\");
    HOST_CHECK(Parse(Folder, ExistingContext, L"x\\\\y", NULL) == E_INVALIDARG);

    Parse(Folder, ExistingContext, Repeat(Name.Text, L"n", 'n', 255), wcscat(Repeat(NAME().Text, L"n", 'n', 255), L"\\"));
    HOST_CHECK(TOO_LONG(Parse(Folder, ExistingContext, Repeat(Name.Text, L"n", 'n', 260), NULL)));
    HOST_CHECK(TOO_LONG(Parse(Folder, ExistingContext, Repeat(Name.Text, L"x\\", 'n', 300), NULL)));
    Folder.Release();
    Forget();
}

/* A name that does not fit is an error, never another file whose name is the start of this one */
static void ParseLong(void)
{
    CComPtr<CFSFolder> Folder;
    NAME Directory, Path, Name;

    Repeat(Directory.Text, L"C:\\d", 'd', 240);
    AddFile(Directory.Text, FILE_ATTRIBUTE_DIRECTORY, 0);
    wcscpy(Path.Text, Directory.Text);
    wcscat(Path.Text, L"\\file");
    AddFile(Path.Text, FILE_ATTRIBUTE_ARCHIVE, 1);
    HOST_CHECK(NewFolder(Directory.Text, Folder) == S_OK);
    Parse(Folder, NULL, L"file", L"file");
    for (size_t Length = 17; Length < 600; Length += 97)
    {
        Parse(Folder, NULL, Repeat(Name.Text, L"n", 'n', Length), NULL);
        Parse(Folder, NULL, Repeat(Name.Text, L"dir\\n", 'n', Length), NULL);
    }
    HOST_CHECK(Parse(Folder, NULL, Repeat(Name.Text, L"n", 'n', 300), NULL) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
    HOST_CHECK(Parse(Folder, CreateContext, Repeat(Name.Text, L"n", 'n', 300), NULL) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME));
    Folder.Release();
    Forget();
}

static void DisplayNames(void)
{
    CComPtr<CFSFolder> Folder, Empty;
    LPITEMIDLIST File = MakeItem(L"a.txt", FILE_ATTRIBUTE_ARCHIVE), Directory = MakeItem(L"d.txt", FILE_ATTRIBUTE_DIRECTORY),
                 Custom = MakeItem(L"own", FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY), Drive = _ILCreateDrive(L"C:\\"),
                 Long;
    ITEMIDLIST None = {};
    NAME Path, Name, Whole;
    STRRET Value;

    AddIni(L"C:\\dir\\own\\desktop.ini", L".ShellClassInfo", L"LocalizedResourceName", L"@own.dll,-1");
    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    HOST_CHECK(ShownAs(Folder, File, SHGDN_FORPARSING, L"C:\\dir\\a.txt"));
    HOST_CHECK(ShownAs(Folder, File, SHGDN_FORPARSING | SHGDN_INFOLDER, L"a.txt"));
    HOST_CHECK(ShownAs(Folder, File, SHGDN_NORMAL, L"a.txt"));
    HOST_CHECK(ShownAs(Folder, &None, SHGDN_FORPARSING, L"C:\\dir"));
    HOST_CHECK(ShownAs(Folder, &None, SHGDN_NORMAL, NULL));
    HOST_CHECK(ShownAs(Folder, NULL, SHGDN_INFOLDER | SHGDN_FORPARSING, NULL));
    HOST_CHECK(ShownAs(Folder, Drive, SHGDN_NORMAL, NULL));
    HOST_CHECK(ShownAs(Folder, Custom, SHGDN_NORMAL, L"Localized own.dll,-1"));
    HOST_CHECK(ShownAs(Folder, Custom, SHGDN_FORPARSING, L"C:\\dir\\own"));
    HOST_CHECK(ShownAs(Folder, Custom, SHGDN_FORPARSING | SHGDN_INFOLDER, L"own"));
    HOST_CHECK(Folder->GetDisplayNameOf(File, SHGDN_NORMAL, NULL) == E_INVALIDARG);
    HideAllExtensions = TRUE;
    HOST_CHECK(ShownAs(Folder, File, SHGDN_INFOLDER, L"a"));
    HOST_CHECK(ShownAs(Folder, File, SHGDN_FORPARSING | SHGDN_INFOLDER, L"a.txt"));
    HOST_CHECK(ShownAs(Folder, Directory, SHGDN_INFOLDER, L"d.txt"));

    HOST_CHECK(ShellObjectCreator(Empty) == S_OK);
    HOST_CHECK(ShownAs(Empty, NULL, SHGDN_FORPARSING, L"C:\\Users\\Me\\Desktop"));
    HOST_CHECK(ShownAs(Empty, File, SHGDN_FORPARSING, L"a.txt"));
    FailAllocationAfter = 0;
    HOST_CHECK(Folder->GetDisplayNameOf(File, SHGDN_FORPARSING, &Value) == E_OUTOFMEMORY);
    FailAllocationAfter = -1;
    Folder.Release();
    Empty.Release();

    /* The whole path comes back, and one that is longer than MAX_PATH with the prefix for it */
    Repeat(Path.Text, L"C:\\d", 'd', 200);
    HOST_CHECK(NewFolder(Path.Text, Folder) == S_OK);
    for (size_t Length = 40; Length < 255; Length += 9)
    {
        Long = MakeItem(Repeat(Name.Text, L"n", 'n', Length), FILE_ATTRIBUTE_ARCHIVE);
        wcscpy(Whole.Text, 201 + Length >= MAX_PATH ? L"\\\\?\\" : L"");
        wcscat(Whole.Text, Path.Text);
        wcscat(Whole.Text, L"\\");
        wcscat(Whole.Text, Name.Text);
        HOST_CHECK_MSG(ShownAs(Folder, Long, SHGDN_FORPARSING, Whole.Text), "name of %zu characters", Length);
        ILFree(Long);
    }
    Folder.Release();
    Long = MakeItem(Repeat(Name.Text, L"n", 'n', 250), FILE_ATTRIBUTE_ARCHIVE);
    HOST_CHECK(NewFolder(L"\\\\server\\share", Folder) == S_OK);
    wcscpy(Whole.Text, L"\\\\?\\UNC\\server\\share\\");
    wcscat(Whole.Text, Name.Text);
    HOST_CHECK(ShownAs(Folder, Long, SHGDN_FORPARSING, Whole.Text));
    Folder.Release();
    ILFree(Long);
    ILFree(File);
    ILFree(Directory);
    ILFree(Custom);
    ILFree(Drive);
    Forget();
}

/* Where the long name of a file does not fit behind its folder, the short one stands for it */
static void ShortNames(void)
{
    CComPtr<CFSFolder> Folder;
    CComPtr<IUnknown> Store;
    NAME Path, Name, Short;
    LPITEMIDLIST Item = MakeItem(Repeat(Name.Text, L"n", 'n', 60), FILE_ATTRIBUTE_ARCHIVE, 5, L"NNNNNN~1.TXT"), Renamed = NULL;

    Repeat(Path.Text, L"C:\\d", 'd', 230);
    wcscpy(Short.Text, Path.Text);
    wcscat(Short.Text, L"\\NNNNNN~1.TXT");
    AddFile(Path.Text, FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(Short.Text, FILE_ATTRIBUTE_ARCHIVE, 0x100000005ull);
    HOST_CHECK(NewFolder(Path.Text, Folder) == S_OK);
    HOST_CHECK(ShownAs(Folder, Item, SHGDN_FORPARSING, Short.Text));
    HOST_CHECK(ShownAs(Folder, Item, SHGDN_NORMAL, Name.Text));
    HOST_CHECK(Folder->_GetItemSize(Item) == 0x100000005ull);
    HOST_CHECK(Folder->BindToObject(Item, NULL, IID_IPropertyStore, (void **)&Store) == S_OK && !wcscmp(Asked.StreamPath, Short.Text));
    Store.Release();
    HOST_CHECK(Folder->SetNameOf(NULL, Item, L"b.txt", SHGDN_NORMAL, &Renamed) == S_OK && !wcscmp(Asked.Source, Short.Text));
    ILFree(Renamed);
    Folder.Release();
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    wcscpy(Short.Text, L"C:\\dir\\");
    wcscat(Short.Text, Name.Text);
    HOST_CHECK(ShownAs(Folder, Item, SHGDN_FORPARSING, Short.Text));
    Folder.Release();
    ILFree(Item);
    Forget();
}

static HRESULT Rename(IShellFolder *Folder, const WCHAR *Old, const WCHAR *New, DWORD Flags, const WCHAR *Target)
{
    LPITEMIDLIST Item = MakeItem(Old, FILE_ATTRIBUTE_ARCHIVE), Renamed = (LPITEMIDLIST)0x1234;
    WCHAR Name[MAX_PATH] = L"";
    HRESULT Result;

    Asked.Operations = 0;
    Result = Folder->SetNameOf(NULL, Item, New, Flags, &Renamed);
    if (Target)
    {
        HOST_CHECK_MSG(Result == S_OK && Asked.Operations == 1, "result %x", (unsigned)Result);
        HOST_CHECK(!wcscmp(Asked.Target, Target));
        HOST_CHECK(Renamed && _ILSimpleGetTextW(Renamed, Name, _countof(Name)) && !wcscmp(Name, PathFindFileNameW(Target)));
        ILFree(Renamed);
    }
    else if (FAILED(Result))
    {
        HOST_CHECK(!Renamed && !Asked.Operations);
    }
    else
    {
        HOST_CHECK(!Asked.Operations && ILIsEqual(Renamed, Item));
        ILFree(Renamed);
    }
    ILFree(Item);
    return Result;
}

static void Renames(void)
{
    CComPtr<CFSFolder> Folder;
    LPITEMIDLIST Item = MakeItem(L"a.txt", FILE_ATTRIBUTE_ARCHIVE), Drive = _ILCreateDrive(L"C:\\");
    NAME Name, Path;

    AddFile(L"C:\\dir", FILE_ATTRIBUTE_DIRECTORY, 0);
    AddFile(L"C:\\dir\\a.txt", FILE_ATTRIBUTE_ARCHIVE, 1);
    HOST_CHECK(NewFolder(L"C:\\dir", Folder) == S_OK);
    Rename(Folder, L"a.txt", L"b.txt", SHGDN_NORMAL, L"C:\\dir\\b.txt");
    Rename(Folder, L"b.txt", L"C:\\dir\\c.txt", SHGDN_FORPARSING, L"C:\\dir\\c.txt");
    HOST_CHECK(Rename(Folder, L"c.txt", L"c.txt", SHGDN_NORMAL, NULL) == S_OK);
    HOST_CHECK(Rename(Folder, L"c.txt", L"C:\\other\\c.txt", SHGDN_FORPARSING, NULL) == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    HOST_CHECK(Folder->SetNameOf(NULL, Drive, L"x", SHGDN_NORMAL, NULL) == E_INVALIDARG);

    HideAllExtensions = TRUE;
    Rename(Folder, L"c.txt", L"d", SHGDN_NORMAL, L"C:\\dir\\d.txt");
    Rename(Folder, L"d.txt", L"e.doc", SHGDN_FORPARSING, L"C:\\dir\\e.doc");
    HideAllExtensions = FALSE;

    Rename(Folder, L"e.doc", L"  f.txt ", SHGDN_NORMAL, L"C:\\dir\\f.txt");
    HOST_CHECK(Rename(Folder, L"f.txt", L"", SHGDN_NORMAL, NULL) == E_INVALIDARG);
    HOST_CHECK(Rename(Folder, L"f.txt", L"   ", SHGDN_NORMAL, NULL) == E_INVALIDARG);
    HOST_CHECK(TOO_LONG(Rename(Folder, L"f.txt", Repeat(Name.Text, L"n", 'n', 256), SHGDN_NORMAL, NULL)));
    HOST_CHECK(TOO_LONG(Rename(Folder, L"f.txt", Repeat(Name.Text, L"n", 'n', 400), SHGDN_NORMAL, NULL)));
    HOST_CHECK(TOO_LONG(Rename(Folder, L"f.txt", Repeat(Name.Text, L"C:\\dir\\n", 'n', 400), SHGDN_FORPARSING, NULL)));
    HideAllExtensions = TRUE;
    HOST_CHECK(TOO_LONG(Rename(Folder, L"f.txt", Repeat(Name.Text, L"n", 'n', 250), SHGDN_NORMAL, NULL)));
    HideAllExtensions = FALSE;
    Folder.Release();

    Repeat(Path.Text, L"C:\\d", 'd', 240);
    HOST_CHECK(NewFolder(Path.Text, Folder) == S_OK);
    HOST_CHECK(TOO_LONG(Rename(Folder, Repeat(Name.Text, L"o", 'o', 100), L"n", SHGDN_NORMAL, NULL)));
    HOST_CHECK(Folder->SetNameOf(NULL, Item, NULL, SHGDN_NORMAL, NULL) == E_INVALIDARG);
    Folder.Release();
    ILFree(Item);
    ILFree(Drive);
    Forget();
}

int main(void)
{
    ParseExisting();
    ParseDescribed();
    ParseLong();
    DisplayNames();
    ShortNames();
    Renames();
    return HOST_CHECK_DONE();
}
