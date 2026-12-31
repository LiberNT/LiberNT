/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for SHCreateDataObject
 * COPYRIGHT:   Copyright 2019 Mark Jansen <mark.jansen@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <stdio.h>
#include <strsafe.h>
#include <shellutils.h>
#include <undocshell.h>

#define MANY 40
#define DVASPECT_SHORTNAME 2
#define DESCRIPTOR_FLAGS (FD_ATTRIBUTES | FD_CREATETIME | FD_WRITESTIME | FD_FILESIZE | FD_UNICODE)

enum { ITEM_LIST, DROP, NAME_A, CONTENTS, NAME_W, DESCRIPTOR, EFFECT, FORMAT_COUNT };

typedef HRESULT (WINAPI *CREATE_FILE_DATA)(PCIDLIST_ABSOLUTE, UINT, PCUITEMID_CHILD_ARRAY, IDataObject *, IDataObject **);
typedef CComHeapPtr<ITEMIDLIST_ABSOLUTE> FULL_LIST;

static CREATE_FILE_DATA CreateFileData;
static CLIPFORMAT Formats[FORMAT_COUNT];
static WCHAR Root[MAX_PATH];

/* One object in every case: what it is made of, the formats it lists, and the answers for those with files */
struct ITEM_CASE
{
    PCSTR What;
    BOOL FileObject;
    PCWSTR Folder;
    UINT Count;
    PCWSTR Items[3];
    HRESULT Result;
    PCSTR Listed;
    HRESULT Drop, Name, HasDescriptor, Descriptor, HasContents, Contents;
};

#define NO_FORMAT S_FALSE, DV_E_FORMATETC
#define PLAIN DV_E_FORMATETC, DV_E_FORMATETC, NO_FORMAT, NO_FORMAT
#define ALL_FILES S_OK, S_OK, S_OK, S_OK, S_OK, S_OK
#define WITH_FOLDER S_OK, S_OK, S_FALSE, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), S_FALSE
#define NO_ITEM S_OK, E_UNEXPECTED, E_INVALIDARG, E_INVALIDARG, E_INVALIDARG, DV_E_LINDEX
#define NO_LIST DV_E_FORMATETC, DV_E_FORMATETC, DV_E_FORMATETC, DV_E_FORMATETC, DV_E_FORMATETC, DV_E_FORMATETC
#define DESKTOP_ITEM DV_E_CLIPFORMAT, DV_E_CLIPFORMAT, S_FALSE, HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), S_FALSE, E_INVALIDARG

/* The digits are the formats in their order. A folder without a name is the desktop, "." is the directory of the test */
static const ITEM_CASE Cases[] =
{
    { "nothing", FALSE, NULL, 0, {}, S_OK, "", PLAIN },
    { "nothing on the desktop", FALSE, L"", 0, {}, S_OK, "0", PLAIN },
    { "nothing in a folder", FALSE, L".", 0, {}, S_OK, "0", PLAIN },
    { "nothing in a file", FALSE, L"a.txt", 0, {}, S_OK, "0", PLAIN },
    { "file object, nothing", TRUE, NULL, 0, {}, S_OK, "124", NO_LIST },
    { "file object, nothing on the desktop", TRUE, L"", 0, {}, S_OK, "0124", NO_ITEM },
    { "file object, nothing in a folder", TRUE, L".", 0, {}, S_OK, "0124", NO_ITEM },
    { "one file", FALSE, L".", 1, { L"a.txt" }, S_OK, "012345", ALL_FILES },
    { "file object, one file", TRUE, L".", 1, { L"a.txt" }, S_OK, "012345", ALL_FILES },
    { "one folder", FALSE, L".", 1, { L"sub" }, S_OK, "0124", WITH_FOLDER, E_FAIL },
    { "file object, one folder", TRUE, L".", 1, { L"sub" }, S_OK, "0124", WITH_FOLDER, E_FAIL },
    { "two files", FALSE, L".", 2, { L"b.txt", L"a.txt" }, S_OK, "012345", ALL_FILES },
    { "file object, two files", TRUE, L".", 2, { L"b.txt", L"a.txt" }, S_OK, "012345", ALL_FILES },
    { "files and a folder", FALSE, L".", 3, { L"a.txt", L"sub", L"b.txt" }, S_OK, "0124", WITH_FOLDER, S_OK },
    { "full lists on the desktop", FALSE, L"", 2, { L"a.txt", L"b.txt" }, S_OK, "012345", ALL_FILES },
    { "full lists without a folder", FALSE, NULL, 2, { L"a.txt", L"b.txt" }, S_OK, "", PLAIN },
    { "file object, full lists without a folder", TRUE, NULL, 2, { L"a.txt", L"b.txt" }, S_OK, "124", NO_LIST },
    { "the desktop", FALSE, L"", 1, { L"" }, S_OK, "0124", DESKTOP_ITEM },
    { "file object, the desktop and a file", TRUE, L"", 2, { L"", L"a.txt" }, S_OK, "0124", DESKTOP_ITEM },
    { "a file in a file", FALSE, L"a.txt", 1, { L"b.txt" }, E_FAIL },
};

static FORMATETC MakeFormat(CLIPFORMAT Number, DWORD Kind = TYMED_HGLOBAL, LONG Index = -1)
{
    FORMATETC Format = { Number, NULL, DVASPECT_CONTENT, Index, Kind };

    return Format;
}

static FORMATETC MakeFormat(PCWSTR Name, DWORD Kind = TYMED_HGLOBAL)
{
    return MakeFormat((CLIPFORMAT)RegisterClipboardFormatW(Name), Kind);
}

static PWSTR MakePath(PCWSTR Name, PWSTR Path)
{
    if (*Name && *Name != L'.')
        PathCombineW(Path, Root, Name);
    else
        StringCchCopyW(Path, MAX_PATH, *Name ? Root : L"");
    return Path;
}

static void MakeList(PCWSTR Name, FULL_LIST &List)
{
    static const ITEMIDLIST Desktop = {};
    WCHAR Path[MAX_PATH];

    if (*MakePath(Name, Path))
        List.Attach(ILCreateFromPathW(Path));
    else
        List.Attach((PIDLIST_ABSOLUTE)ILClone(&Desktop));
    ok(List != NULL, "no item list for %S\n", Path);
}

static HRESULT Create(BOOL FileObject, PCIDLIST_ABSOLUTE Folder, UINT Count, PCUITEMID_CHILD_ARRAY Items, IDataObject **Object)
{
    *Object = (IDataObject *)1;
    return FileObject ? CreateFileData(Folder, Count, Items, NULL, Object)
                      : SHCreateDataObject(Folder, Count, Items, NULL, IID_IDataObject, (void **)Object);
}

/* The formats as digits, an S for the list of short names and a question mark for one that is not known */
static void ListFormats(IDataObject *Object, DWORD Direction, PSTR Text, UINT Size)
{
    CComPtr<IEnumFORMATETC> Enumerator;
    FORMATETC Format;
    UINT Count = 0;

    ok_hr(Object->EnumFormatEtc(Direction, &Enumerator), S_OK);
    while (Enumerator && Count + 1 < Size && Enumerator->Next(1, &Format, NULL) == S_OK)
    {
        UINT Known = 0;

        while (Known < FORMAT_COUNT && Formats[Known] != Format.cfFormat)
            Known++;
        Text[Count] = Known < FORMAT_COUNT ? (CHAR)('0' + Known) : '?';
        if (Known == DROP && Format.dwAspect == DVASPECT_SHORTNAME)
            Text[Count] = 'S';
        Count++;
        ok(!Format.ptd && (Format.dwAspect == DVASPECT_CONTENT || Text[Count - 1] == 'S') && Format.lindex == -1, "format %c: %p, %lu, %ld\n",
           Text[Count - 1], Format.ptd, Format.dwAspect, Format.lindex);
        ok(Format.tymed == (Known == CONTENTS ? TYMED_ISTREAM : TYMED_HGLOBAL), "format %c: %lx\n", Text[Count - 1], Format.tymed);
    }
    Text[Count] = ANSI_NULL;
}

/* A block that the caller gets for itself or shares with the object, at its address */
static const BYTE *GetBlock(IDataObject *Object, UINT Number, HRESULT Expected, STGMEDIUM *Medium, PCSTR What)
{
    FORMATETC Format = MakeFormat(Formats[Number]);
    HRESULT hr;

    memset(Medium, 0x55, sizeof(*Medium));
    hr = Object->GetData(&Format, Medium);
    ok(hr == Expected, "%s, format %u: %lx\n", What, Number, hr);
    if (FAILED(hr))
    {
        ok(!Medium->hGlobal && !Medium->pUnkForRelease, "%s, format %u: %p, %p\n", What, Number, Medium->hGlobal, Medium->pUnkForRelease);
        return NULL;
    }
    ok(Medium->tymed == TYMED_HGLOBAL && GlobalLock(Medium->hGlobal) == Medium->hGlobal, "%s, format %u: %lx, %p\n", What, Number,
       Medium->tymed, Medium->hGlobal);
    ok(!Medium->pUnkForRelease == (GlobalSize(Medium->hGlobal) < 0x400 || Number == DROP), "%s, format %u: %u bytes, %p\n", What, Number,
       (UINT)GlobalSize(Medium->hGlobal), Medium->pUnkForRelease);
    return (const BYTE *)Medium->hGlobal;
}

static void CheckPath(PCWSTR Found, PCWSTR Expected, PCSTR What, UINT Item)
{
    ok(!_wcsicmp(Found, Expected), "%s, item %u: %S instead of %S\n", What, Item, Found, Expected);
}

/* The paths of a list of items, and of the folder in front of them */
static void CheckItemList(IDataObject *Object, PCSTR What, PCWSTR Folder, UINT Count, const PCWSTR *Paths, UINT FolderSize)
{
    WCHAR Path[MAX_PATH];
    STGMEDIUM Medium;
    const CIDA *Array = (const CIDA *)GetBlock(Object, ITEM_LIST, S_OK, &Medium, What);

    if (!Array)
        return;
    ok(Array->cidl == Count, "%s: %u items\n", What, Array->cidl);
    if (!Array->cidl)
    {
        /* Without items there is only the room for the folder */
        ok(GlobalSize(Medium.hGlobal) == 2 * sizeof(UINT) + FolderSize && !Array->aoffset[0], "%s: %u bytes, %u\n", What,
           (UINT)GlobalSize(Medium.hGlobal), Array->aoffset[0]);
    }
    else if (*Folder)
    {
        ok(SHGetPathFromIDListW(HIDA_GetPIDLFolder(Array), Path), "%s: no folder\n", What);
        CheckPath(Path, Folder, What, 0);
    }
    else
    {
        ok(ILIsEmpty(HIDA_GetPIDLFolder(Array)), "%s: not the desktop\n", What);
    }
    for (UINT i = 0; i < Array->cidl && i < Count; i++)
    {
        FULL_LIST List(ILCombine(HIDA_GetPIDLFolder(Array), HIDA_GetPIDLItem(Array, i)));

        if (!*Paths[i])
        {
            ok(ILIsEmpty(List), "%s: item %u is not the desktop\n", What, i);
            continue;
        }
        ok(SHGetPathFromIDListW(List, Path), "%s: no path of item %u\n", What, i);
        CheckPath(Path, Paths[i], What, i);
    }
    ReleaseStgMedium(&Medium);
}

static void CheckDrop(IDataObject *Object, PCSTR What, UINT Count, const PCWSTR *Paths)
{
    STGMEDIUM Medium;
    const DROPFILES *Drop = (const DROPFILES *)GetBlock(Object, DROP, S_OK, &Medium, What);
    const WCHAR *Next;
    UINT Found = 0;

    if (!Drop)
        return;
    ok(Drop->pFiles == sizeof(*Drop) && !Drop->pt.x && !Drop->pt.y && !Drop->fNC && Drop->fWide == TRUE, "%s: %lu, %ld, %ld, %d, %d\n",
       What, Drop->pFiles, Drop->pt.x, Drop->pt.y, Drop->fNC, Drop->fWide);
    for (Next = (const WCHAR *)((const BYTE *)Drop + Drop->pFiles); *Next; Next += wcslen(Next) + 1, Found++)
    {
        if (Found < Count)
            CheckPath(Next, Paths[Found], What, Found);
    }
    ok(Found == Count, "%s: %u names\n", What, Found);
    ok((SIZE_T)((const BYTE *)(Next + 1) - (const BYTE *)Drop) == GlobalSize(Medium.hGlobal), "%s: %u bytes\n", What, (UINT)GlobalSize(Medium.hGlobal));
    ReleaseStgMedium(&Medium);
}

static void CheckNames(IDataObject *Object, PCSTR What, HRESULT Expected, PCWSTR First)
{
    WCHAR Short[MAX_PATH], Wide[MAX_PATH];
    FORMATETC Format = MakeFormat(CF_HDROP);
    STGMEDIUM Medium;
    const BYTE *Block = GetBlock(Object, NAME_A, Expected, &Medium, What);

    if (Block)
    {
        if (!GetShortPathNameW(First, Short, _countof(Short)))
            StringCchCopyW(Short, _countof(Short), First);
        MultiByteToWideChar(CP_ACP, 0, (PCSTR)Block, -1, Wide, _countof(Wide));
        CheckPath(Wide, Short, What, 0);
        ok(GlobalSize(Medium.hGlobal) == strlen((PCSTR)Block) + 1, "%s: %u bytes\n", What, (UINT)GlobalSize(Medium.hGlobal));
        ReleaseStgMedium(&Medium);
        Format.dwAspect = DVASPECT_SHORTNAME;
        ok_hr(Object->GetData(&Format, &Medium), S_OK);
        ok(DragQueryFileW((HDROP)Medium.hGlobal, 0, Wide, _countof(Wide)), "%s: no short name\n", What);
        CheckPath(Wide, Short, What, 0);
        ReleaseStgMedium(&Medium);
    }
    Block = GetBlock(Object, NAME_W, Expected, &Medium, What);
    if (Block)
    {
        CheckPath((PCWSTR)Block, First, What, 0);
        ok(GlobalSize(Medium.hGlobal) == (wcslen(First) + 1) * sizeof(WCHAR), "%s: %u bytes\n", What, (UINT)GlobalSize(Medium.hGlobal));
        ReleaseStgMedium(&Medium);
    }
}

static void CheckDescriptor(IDataObject *Object, PCSTR What, HRESULT Expected, UINT Count, const PCWSTR *Paths)
{
    STGMEDIUM Medium;
    const FILEGROUPDESCRIPTORW *Group = (const FILEGROUPDESCRIPTORW *)GetBlock(Object, DESCRIPTOR, Expected, &Medium, What);

    if (!Group)
        return;
    ok(Group->cItems == Count, "%s: %u files\n", What, Group->cItems);
    ok(GlobalSize(Medium.hGlobal) == FIELD_OFFSET(FILEGROUPDESCRIPTORW, fgd) + Count * sizeof(FILEDESCRIPTORW), "%s: %u bytes\n", What,
       (UINT)GlobalSize(Medium.hGlobal));
    for (UINT i = 0; i < Count && i < Group->cItems; i++)
    {
        const FILEDESCRIPTORW &File = Group->fgd[i];

        ok((File.dwFlags & DESCRIPTOR_FLAGS) == DESCRIPTOR_FLAGS, "%s, file %u: %lx\n", What, i, File.dwFlags);
        ok(!(File.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY), "%s, file %u: %lx\n", What, i, File.dwFileAttributes);
        ok(File.nFileSizeLow == wcslen(PathFindFileNameW(Paths[i])) && !File.nFileSizeHigh, "%s, file %u: %lu bytes\n", What, i, File.nFileSizeLow);
        CheckPath(File.cFileName, PathFindFileNameW(Paths[i]), What, i);
    }
    ReleaseStgMedium(&Medium);
}

/* Every file of the test holds its own name */
static void CheckContents(IDataObject *Object, PCSTR What, LONG Index, HRESULT Expected, PCWSTR Path)
{
    FORMATETC Format = MakeFormat(Formats[CONTENTS], TYMED_ISTREAM, Index);
    CHAR Text[MAX_PATH] = "", Name[MAX_PATH];
    STGMEDIUM Medium = {};
    ULONG Done = 0;
    const HRESULT hr = Object->GetData(&Format, &Medium);

    ok(hr == Expected, "%s, contents %ld: %lx\n", What, Index, hr);
    if (FAILED(hr))
        return;
    ok(Medium.tymed == TYMED_ISTREAM, "%s, contents %ld: %lx\n", What, Index, Medium.tymed);
    Medium.pstm->Read(Text, sizeof(Text) - 1, &Done);
    StringCchPrintfA(Name, _countof(Name), "%S", PathFindFileNameW(Path));
    ok(!strcmp(Text, Name), "%s, contents %ld: %s\n", What, Index, Text);
    ReleaseStgMedium(&Medium);
}

static void TestCase(const ITEM_CASE &Case, BOOL Late)
{
    WCHAR Folder[MAX_PATH] = L"", Buffers[3][MAX_PATH];
    FULL_LIST FolderList, Lists[3];
    PCUITEMID_CHILD Items[3];
    PCWSTR Paths[3];
    CComPtr<IDataObject> Object;
    const BOOL Inside = Case.Folder && *Case.Folder;
    CHAR Listed[20];
    HRESULT hr;

    if (Case.Folder)
    {
        MakePath(Case.Folder, Folder);
        MakeList(Case.Folder, FolderList);
    }
    for (UINT i = 0; i < Case.Count; i++)
    {
        MakeList(Case.Items[i], Lists[i]);
        Items[i] = Inside ? ILFindLastID(Lists[i]) : (PCUITEMID_CHILD)(PCIDLIST_ABSOLUTE)Lists[i];
        Paths[i] = MakePath(Case.Items[i], Buffers[i]);
    }
    hr = Create(Case.FileObject, FolderList, Case.Count, Case.Count ? Items : NULL, &Object);
    ok(hr == Case.Result, "%s: %lx\n", Case.What, hr);
    ok(!Object == FAILED(Case.Result), "%s: %p\n", Case.What, Object.p);
    if (!Object)
        return;
    if (!Late)
    {
        ListFormats(Object, DATADIR_GET, Listed, _countof(Listed));
        ok(!strcmp(Listed, Case.Listed), "%s: formats %s\n", Case.What, Listed);
        ListFormats(Object, DATADIR_SET, Listed, _countof(Listed));
        ok(!strcmp(Listed, Case.Listed), "%s: formats to set %s\n", Case.What, Listed);
    }
    /* What is asked for twice is made once */
    for (UINT Time = 0; Time < 2; Time++)
    {
        for (UINT i = 0; i < FORMAT_COUNT; i++)
        {
            FORMATETC Format = MakeFormat(Formats[i], i == CONTENTS ? TYMED_ISTREAM : TYMED_HGLOBAL);
            const HRESULT Expected = i == CONTENTS ? Case.HasContents : i == DESCRIPTOR ? Case.HasDescriptor
                                     : strchr(Case.Listed, '0' + i) ? S_OK : S_FALSE;

            hr = Object->QueryGetData(&Format);
            ok(hr == Expected, "%s: query of format %u: %lx\n", Case.What, i, hr);
        }
        if (*Case.Listed == '0')
        {
            CheckItemList(Object, Case.What, Folder, Case.Count, Paths, Case.Count ? 0 : ILGetSize(FolderList));
        }
        else
        {
            STGMEDIUM Medium;

            GetBlock(Object, ITEM_LIST, DV_E_FORMATETC, &Medium, Case.What);
        }
        if (Case.Drop == S_OK)
        {
            CheckDrop(Object, Case.What, Case.Count, Paths);
        }
        else
        {
            STGMEDIUM Medium;

            GetBlock(Object, DROP, Case.Drop, &Medium, Case.What);
        }
        CheckNames(Object, Case.What, Case.Name, Case.Count ? Paths[0] : NULL);
        CheckDescriptor(Object, Case.What, Case.Descriptor, Case.Count, Paths);
        CheckContents(Object, Case.What, 0, Case.Contents, Case.Count ? Paths[0] : NULL);
        if (Case.Contents == S_OK)
        {
            CheckContents(Object, Case.What, Case.Count - 1, S_OK, Paths[Case.Count - 1]);
            CheckContents(Object, Case.What, Case.Count, DV_E_LINDEX, NULL);
            CheckContents(Object, Case.What, -1, DV_E_LINDEX, NULL);
        }
        {
            STGMEDIUM Medium;

            GetBlock(Object, EFFECT, DV_E_FORMATETC, &Medium, Case.What);
        }
    }
    if (Late)
    {
        /* What was made on request stands before the rest, also the short names behind the first name */
        PCSTR Expected = Case.Drop != S_OK ? Case.Listed : !strcmp(Case.Listed, "012345") ? "01S5234" : "01S24";

        ListFormats(Object, DATADIR_GET, Listed, _countof(Listed));
        ok(!strcmp(Listed, Expected), "%s: formats after the data %s\n", Case.What, Listed);
    }
}

/* The list of many items is one block for everyone, and it stays when the object goes */
static void TestMany(BOOL FileObject)
{
    FULL_LIST Folder, Lists[MANY];
    PCUITEMID_CHILD Items[MANY];
    CComPtr<IDataObject> Object;
    WCHAR Path[MAX_PATH], Expected[MAX_PATH];
    STGMEDIUM One, Two;
    const BYTE *First, *Second;

    MakeList(L".", Folder);
    for (UINT i = 0; i < MANY; i++)
    {
        MakeList(i == MANY - 1 ? L"b.txt" : L"a.txt", Lists[i]);
        Items[i] = ILFindLastID(Lists[i]);
    }
    ok_hr(Create(FileObject, Folder, MANY, Items, &Object), S_OK);
    if (!Object)
        return;
    First = GetBlock(Object, ITEM_LIST, S_OK, &One, "many");
    Second = GetBlock(Object, ITEM_LIST, S_OK, &Two, "many");
    ok(First == Second && One.pUnkForRelease == Two.pUnkForRelease, "%p and %p\n", First, Second);
    ReleaseStgMedium(&Two);
    /* The names are never shared */
    First = GetBlock(Object, DROP, S_OK, &Two, "many");
    ok(First && GlobalSize(Two.hGlobal) > 0x400 && DragQueryFileW((HDROP)Two.hGlobal, MAXDWORD, NULL, 0) == MANY, "%u bytes\n",
       (UINT)GlobalSize(Two.hGlobal));
    ReleaseStgMedium(&Two);
    CheckContents(Object, "many", MANY - 1, S_OK, L"b.txt");
    Object.Release();
    if (Second)
    {
        const CIDA *Array = (const CIDA *)Second;
        FULL_LIST Last(ILCombine(HIDA_GetPIDLFolder(Array), HIDA_GetPIDLItem(Array, MANY - 1)));

        ok_int(Array->cidl, MANY);
        ok(SHGetPathFromIDListW(Last, Path), "no path\n");
        CheckPath(Path, MakePath(L"b.txt", Expected), "many", MANY - 1);
        ReleaseStgMedium(&One);
    }
}

/* Two folders of the system, in the way a view gives them */
static void TestSystemFolders(void)
{
    static const INT Known[] = { CSIDL_WINDOWS, CSIDL_SYSTEM, CSIDL_RESOURCES };
    WCHAR Paths[3][MAX_PATH];
    PCWSTR Names[] = { Paths[1], Paths[2] };
    FULL_LIST Lists[3];
    PCUITEMID_CHILD Items[2];
    CComPtr<IDataObject> Object;
    STGMEDIUM Medium;
    CHAR Listed[20];

    for (UINT i = 0; i < _countof(Known); i++)
    {
        ok_hr(SHGetFolderPathW(NULL, Known[i], NULL, 0, Paths[i]), S_OK);
        ok_hr(SHGetFolderLocation(NULL, Known[i], NULL, 0, &Lists[i]), S_OK);
        if (!Lists[i])
            return;
    }
    Items[0] = ILFindLastID(Lists[1]);
    Items[1] = ILFindLastID(Lists[2]);
    ok_hr(Create(FALSE, Lists[0], 2, Items, &Object), S_OK);
    if (!Object)
        return;
    ListFormats(Object, DATADIR_GET, Listed, _countof(Listed));
    ok(!strcmp(Listed, "0124"), "formats %s\n", Listed);
    CheckItemList(Object, "system folders", Paths[0], 2, Names, 0);
    CheckDrop(Object, "system folders", 2, Names);
    CheckNames(Object, "system folders", S_OK, Paths[1]);
    GetBlock(Object, EFFECT, DV_E_FORMATETC, &Medium, "system folders");
    for (UINT i = 0; i < FORMAT_COUNT; i++)
    {
        FORMATETC Format = MakeFormat(Formats[i]);
        const HRESULT hr = Object->QueryGetData(&Format);

        ok(hr == (strchr(Listed, '0' + i) ? S_OK : S_FALSE), "query of format %u: %lx\n", i, hr);
    }
}

/* A virtual item has no name for others, and its folder says that it can only be linked to */
static void TestVirtualItem(void)
{
    CComPtr<IShellFolder> Desktop;
    CComPtr<IDataObject> Object, FromFolder;
    FULL_LIST Computer, Folder;
    PCUITEMID_CHILD Item;
    STGMEDIUM Medium;
    CHAR Listed[20];
    const BYTE *Block;

    ok_hr(SHGetFolderLocation(NULL, CSIDL_DRIVES, NULL, 0, &Computer), S_OK);
    ok_hr(SHGetDesktopFolder(&Desktop), S_OK);
    MakeList(L"", Folder);
    if (!Computer || !Desktop)
        return;
    Item = (PCUITEMID_CHILD)(PCIDLIST_ABSOLUTE)Computer;
    ok_hr(Create(FALSE, Folder, 1, &Item, &Object), S_OK);
    if (Object)
    {
        ListFormats(Object, DATADIR_GET, Listed, _countof(Listed));
        ok(!strcmp(Listed, "0"), "formats %s\n", Listed);
        GetBlock(Object, EFFECT, DV_E_FORMATETC, &Medium, "computer");
        GetBlock(Object, DROP, DV_E_FORMATETC, &Medium, "computer");
    }
    Object.Release();
    ok_hr(Create(TRUE, Folder, 1, &Item, &Object), S_OK);
    if (Object)
    {
        ListFormats(Object, DATADIR_GET, Listed, _countof(Listed));
        ok(!strcmp(Listed, "0124"), "formats %s\n", Listed);
        GetBlock(Object, DROP, E_FAIL, &Medium, "computer as a file");
        CheckNames(Object, "computer as a file", E_FAIL, NULL);
        CheckContents(Object, "computer as a file", 0, E_NOINTERFACE, NULL);
    }
    ok_hr(Desktop->GetUIObjectOf(NULL, 1, &Item, IID_IDataObject, NULL, (void **)&FromFolder), S_OK);
    if (FromFolder)
    {
        ListFormats(FromFolder, DATADIR_GET, Listed, _countof(Listed));
        ok(!strcmp(Listed, "06"), "formats %s\n", Listed);
        Block = GetBlock(FromFolder, EFFECT, S_OK, &Medium, "computer from its folder");
        if (Block)
        {
            ok(*(const DWORD *)Block == DROPEFFECT_LINK, "effect %lu\n", *(const DWORD *)Block);
            ReleaseStgMedium(&Medium);
        }
    }
}

static void TestInterfaces(void)
{
    static const IID *const Known[] = { &IID_IUnknown, &IID_IDataObject, &IID_IAsyncOperation }, *const Others[] = { &IID_IPersist, &IID_IShellItemArray };
    FULL_LIST Folder;

    MakeList(L".", Folder);
    for (UINT i = 0; i < _countof(Known); i++)
    {
        CComPtr<IUnknown> Object;

        ok_hr(SHCreateDataObject(Folder, 0, NULL, NULL, *Known[i], (void **)&Object), S_OK);
        ok(Object != NULL, "no object\n");
    }
    for (UINT i = 0; i < _countof(Others); i++)
    {
        IUnknown *Object = (IUnknown *)1;

        ok_hr(SHCreateDataObject(Folder, 0, NULL, NULL, *Others[i], (void **)&Object), E_NOINTERFACE);
        ok(!Object, "%p\n", Object);
    }
}

static void TestAsync(IDataObject *Object)
{
    CComPtr<IAsyncOperation> Async;
    BOOL Value = 9;

    ok_hr(Object->QueryInterface(IID_IAsyncOperation, (void **)&Async), S_OK);
    if (!Async)
        return;
    ok_hr(Async->GetAsyncMode(&Value), S_OK);
    ok_int(Value, FALSE);
    ok_hr(Async->InOperation(&Value), S_OK);
    ok_int(Value, FALSE);
    ok_hr(Async->StartOperation(NULL), S_OK);
    ok_hr(Async->InOperation(&Value), S_OK);
    ok_int(Value, TRUE);
    ok_hr(Async->EndOperation(S_OK, NULL, 0), S_OK);
    ok_hr(Async->InOperation(&Value), S_OK);
    ok_int(Value, FALSE);
}

static HRESULT Store(IDataObject *Object, FORMATETC Format, SIZE_T Size, BYTE Value, HGLOBAL *Handle = NULL)
{
    STGMEDIUM Medium = { TYMED_HGLOBAL };
    HRESULT hr;

    Medium.hGlobal = GlobalAlloc(GHND, Size);
    memset(GlobalLock(Medium.hGlobal), Value, Size);
    GlobalUnlock(Medium.hGlobal);
    if (Handle)
        *Handle = Medium.hGlobal;
    hr = Object->SetData(&Format, &Medium, TRUE);
    if (FAILED(hr))
        ReleaseStgMedium(&Medium);
    return hr;
}

/* The first byte of the data and its size, or nothing */
static void CheckStored(IDataObject *Object, FORMATETC Format, HRESULT Expected, SIZE_T Size = 0, BYTE Value = 0)
{
    STGMEDIUM Medium = {};
    const HRESULT Query = Object->QueryGetData(&Format), hr = Object->GetData(&Format, &Medium);

    ok(hr == Expected, "%lx instead of %lx\n", hr, Expected);
    ok(Query == (FAILED(Expected) ? S_FALSE : S_OK), "query: %lx\n", Query);
    if (FAILED(hr))
        return;
    ok(Medium.tymed == TYMED_HGLOBAL && GlobalSize(Medium.hGlobal) == Size, "%lx, %u bytes\n", Medium.tymed, (UINT)GlobalSize(Medium.hGlobal));
    ok(GlobalLock(Medium.hGlobal) == Medium.hGlobal, "the handle %p is not the address\n", Medium.hGlobal);
    ok(!Medium.pUnkForRelease, "%p\n", Medium.pUnkForRelease);
    ok(*(const BYTE *)Medium.hGlobal == Value, "%x\n", *(const BYTE *)Medium.hGlobal);
    ReleaseStgMedium(&Medium);
}

static void TestStoredData(BOOL FileObject)
{
    const FORMATETC Small = MakeFormat(CFSTR_INDRAGLOOPW), Large = MakeFormat(L"LiberNT large data");
    const LARGE_INTEGER Start = {};
    CComPtr<IDataObject> Object;
    CComPtr<IStream> Stream;
    FULL_LIST Folder, File;
    PCUITEMID_CHILD Item;
    FORMATETC Other = Small, Canonical;
    STGMEDIUM One = { TYMED_HGLOBAL }, Two = {};
    HGLOBAL Own;
    CHAR Text[10] = "";
    ULONG Done;

    MakeList(L".", Folder);
    MakeList(L"a.txt", File);
    Item = ILFindLastID(File);
    ok_hr(Create(FileObject, Folder, 1, &Item, &Object), S_OK);
    if (!Object)
        return;

    ok_hr(Object->DAdvise(NULL, 0, NULL, NULL), OLE_E_ADVISENOTSUPPORTED);
    ok_hr(Object->DUnadvise(0), OLE_E_ADVISENOTSUPPORTED);
    ok_hr(Object->EnumDAdvise(NULL), OLE_E_ADVISENOTSUPPORTED);
    ok_hr(Object->GetDataHere(&Other, &Two), E_NOTIMPL);
    Other = { 1, (DVTARGETDEVICE *)2, 3, 4, 5 };
    Canonical = { 6, (DVTARGETDEVICE *)7, 8, 9, 10 };
    ok_hr(Object->GetCanonicalFormatEtc(&Other, &Canonical), DATA_S_SAMEFORMATETC);
    ok(Canonical.cfFormat == 1 && !Canonical.ptd && Canonical.dwAspect == 3 && Canonical.lindex == 4 && Canonical.tymed == 5,
       "%u, %p, %lu, %ld, %lu\n", Canonical.cfFormat, Canonical.ptd, Canonical.dwAspect, Canonical.lindex, Canonical.tymed);

    /* The object takes no copy, it takes the block */
    CheckStored(Object, Small, DV_E_FORMATETC);
    One.hGlobal = GlobalAlloc(GHND, sizeof(DWORD));
    Other = Small;
    ok_hr(Object->SetData(&Other, &One, FALSE), E_NOTIMPL);
    GlobalFree(One.hGlobal);
    ok_hr(Store(Object, Small, sizeof(DWORD), 1, &Own), S_OK);
    ok(GlobalFlags(Own) == 0 && GlobalSize(Own) == sizeof(DWORD), "%x, %u bytes\n", GlobalFlags(Own), (UINT)GlobalSize(Own));
    CheckStored(Object, Small, S_OK, sizeof(DWORD), 1);
    ok(GlobalFlags(Own) == 0 && GlobalSize(Own) == sizeof(DWORD), "%x, %u bytes\n", GlobalFlags(Own), (UINT)GlobalSize(Own));
    /* The aspect and one of the kinds have to fit, the index does not */
    Other.dwAspect = DVASPECT_DOCPRINT;
    CheckStored(Object, Other, DV_E_FORMATETC);
    Other = MakeFormat(Small.cfFormat, TYMED_NULL);
    CheckStored(Object, Other, DV_E_FORMATETC);
    Other = MakeFormat(Small.cfFormat, TYMED_ISTREAM);
    CheckStored(Object, Other, DV_E_FORMATETC);
    Other = MakeFormat(Small.cfFormat, TYMED_ISTREAM | TYMED_HGLOBAL, 5);
    CheckStored(Object, Other, S_OK, sizeof(DWORD), 1);
    /* A second block takes the place of the first */
    ok_hr(Store(Object, Small, 0x3ff, 2), S_OK);
    ok(GlobalFlags(Own) == GMEM_INVALID_HANDLE, "%x\n", GlobalFlags(Own));
    CheckStored(Object, Small, S_OK, 0x3ff, 2);

    /* A large block is one for everyone */
    ok_hr(Store(Object, Large, 0x400, 3), S_OK);
    Other = Large;
    ok_hr(Object->GetData(&Other, &One), S_OK);
    ok_hr(Object->GetData(&Other, &Two), S_OK);
    ok(One.hGlobal == Two.hGlobal && One.pUnkForRelease && One.pUnkForRelease == Two.pUnkForRelease, "%p and %p, %p and %p\n", One.hGlobal,
       Two.hGlobal, One.pUnkForRelease, Two.pUnkForRelease);
    ReleaseStgMedium(&One);

    /* A stream is copied from its start */
    Other = MakeFormat(L"LiberNT stream", TYMED_ISTREAM);
    ok_hr(CreateStreamOnHGlobal(NULL, TRUE, &Stream), S_OK);
    Stream->Write("stream", 6, NULL);
    One.tymed = TYMED_ISTREAM;
    One.pUnkForRelease = NULL;
    (One.pstm = Stream)->AddRef();
    ok_hr(Object->SetData(&Other, &One, TRUE), S_OK);
    for (UINT i = 0; i < 2; i++)
    {
        ok_hr(Object->GetData(&Other, &One), S_OK);
        ok(One.tymed == TYMED_ISTREAM && One.pstm != Stream, "%lx, %p\n", One.tymed, One.pstm);
        memset(Text, 0, sizeof(Text));
        One.pstm->Read(Text, sizeof(Text), &Done);
        ok(!strcmp(Text, "stream"), "%s\n", Text);
        One.pstm->Seek(Start, STREAM_SEEK_SET, NULL);
        ReleaseStgMedium(&One);
    }

    /* A file is no data for the object */
    Other = MakeFormat(L"LiberNT file", TYMED_FILE);
    One = { TYMED_FILE };
    ok_hr(Object->SetData(&Other, &One, TRUE), E_OUTOFMEMORY);
    ok_hr(Object->QueryGetData(&Other), S_FALSE);

    /* The list of the items and three others are there: 36 places in all */
    Done = 0;
    for (UINT i = 0; i < 40; i++)
        Done += Store(Object, MakeFormat((CLIPFORMAT)(0x200 + i)), 8, 4) == S_OK;
    ok(Done == 32, "%lu places\n", Done);
    ok_hr(Store(Object, Small, 8, 5), S_OK);
    CheckStored(Object, Small, S_OK, 8, 5);

    TestAsync(Object);
    ok_hr(Store(Object, Small, 8, 6, &Own), S_OK);
    Object.Release();
    ok(GlobalFlags(Own) == GMEM_INVALID_HANDLE && !GlobalSize(Own), "%x\n", GlobalFlags(Own));
    /* The large block lives as long as someone has it */
    ok(*(const BYTE *)GlobalLock(Two.hGlobal) == 3, "the shared block is gone\n");
    GlobalUnlock(Two.hGlobal);
    ReleaseStgMedium(&Two);
}

START_TEST(SHCreateDataObject)
{
    static const PCWSTR Names[] = { L"a.txt", L"b.txt" };
    WCHAR Path[MAX_PATH];

    CreateFileData = (CREATE_FILE_DATA)GetProcAddress(GetModuleHandleW(L"shell32.dll"), MAKEINTRESOURCEA(740));
    ok(CreateFileData != NULL, "SHCreateFileDataObject is missing\n");
    if (!CreateFileData)
        return;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Formats[ITEM_LIST] = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_SHELLIDLISTW);
    Formats[DROP] = CF_HDROP;
    Formats[NAME_A] = (CLIPFORMAT)RegisterClipboardFormatA(CFSTR_FILENAMEA);
    Formats[CONTENTS] = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILECONTENTSW);
    Formats[NAME_W] = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILENAMEW);
    Formats[DESCRIPTOR] = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    Formats[EFFECT] = (CLIPFORMAT)RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECTW);

    GetTempPathW(_countof(Path), Path);
    GetLongPathNameW(Path, Path, _countof(Path));
    StringCchPrintfW(Root, _countof(Root), L"%sLiberNT data object %lu", Path, GetCurrentProcessId());
    ok(CreateDirectoryW(Root, NULL), "error %lu\n", GetLastError());
    ok(CreateDirectoryW(MakePath(L"sub", Path), NULL), "error %lu\n", GetLastError());
    for (UINT i = 0; i < _countof(Names); i++)
    {
        const HANDLE File = CreateFileW(MakePath(Names[i], Path), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        CHAR Text[20];
        DWORD Done;

        ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
        StringCchPrintfA(Text, _countof(Text), "%S", Names[i]);
        WriteFile(File, Text, (DWORD)strlen(Text), &Done, NULL);
        CloseHandle(File);
    }

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        TestCase(Cases[i], FALSE);
        TestCase(Cases[i], TRUE);
    }
    TestMany(FALSE);
    TestMany(TRUE);
    TestSystemFolders();
    TestVirtualItem();
    TestInterfaces();
    TestStoredData(FALSE);
    TestStoredData(TRUE);

    for (UINT i = 0; i < _countof(Names); i++)
        DeleteFileW(MakePath(Names[i], Path));
    RemoveDirectoryW(MakePath(L"sub", Path));
    RemoveDirectoryW(Root);
    CoUninitialize();
}
