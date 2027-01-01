/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which formats a data object of the shell has for which items, what is in them, and how it keeps the data of others
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dataobjectworld.h"

#define LIST L"Shell IDList Array"
#define EFFECT L"Preferred DropEffect"
#define DESCRIPTOR L"FileGroupDescriptorW"
#define CONTENTS L"FileContents"
#define NAMES L"HDROP FileName FileNameW"
#define FILES L"HDROP FileName FileContents/4 FileNameW FileGroupDescriptorW"
#define FOLDER L"C:\\Windows"

enum CREATOR { SHELL, FILE_OBJECT, ID_ARRAY, EXTENDED, PLAIN };

/* All that an object took is given back at the end */
struct BALANCE
{
    const int Objects = HostObjects, Memory = HostMemory;
    const size_t Blocks = HostBlocks.size();
    PCWSTR What;

    BALANCE(PCWSTR Text) : What(Text) {}
    ~BALANCE()
    {
        HOST_CHECK_MSG(HostObjects == Objects && HostMemory == Memory && HostBlocks.size() == Blocks, "%s: %d objects, %d lists and %d blocks left",
                       (PCSTR)CStringA(What), HostObjects - Objects, HostMemory - Memory, (int)(HostBlocks.size() - Blocks));
    }
};

static FORMATETC Format(PCWSTR Name, DWORD Kind = TYMED_HGLOBAL, LONG Index = -1)
{
    const CLIPFORMAT Number = CStringW(Name) == L"HDROP" ? CF_HDROP : HostFormat(Name);
    const FORMATETC Result = { Number, NULL, DVASPECT_CONTENT, Index, Kind };

    return Result;
}

static HRESULT Create(CREATOR Creator, PCWSTR Folder, UINT Count, const PCWSTR *Names, IDataObject *Inner, IDataObject **Object)
{
    LPITEMIDLIST Parent = Folder ? HostList(Folder) : NULL, Lists[40];
    LPCITEMIDLIST *Items = Count ? (LPCITEMIDLIST *)Lists : NULL;
    HRESULT hr;

    for (UINT i = 0; i < Count; i++)
        Lists[i] = HostList(Names[i]);
    *Object = NULL;
    if (Creator == SHELL)
        hr = SHCreateDataObject(Parent, Count, Items, Inner, IID_IDataObject, (void **)Object);
    else if (Creator == FILE_OBJECT)
        hr = SHCreateFileDataObject(Parent, Count, Items, Inner, Object);
    else if (Creator == ID_ARRAY)
        hr = CIDLData_CreateFromIDArray(Parent, Count, Items, Object);
    else
        hr = IDataObject_Constructor(NULL, Parent, Items, Count, Creator == EXTENDED, Object);
    for (UINT i = 0; i < Count; i++)
        CoTaskMemFree(Lists[i]);
    CoTaskMemFree(Parent);
    return hr;
}

static CStringW Formats(IDataObject *Object)
{
    CComPtr<IEnumFORMATETC> Enumerator;
    CStringW Text, One;
    FORMATETC Next;

    HOST_CHECK(Object->EnumFormatEtc(DATADIR_GET, &Enumerator) == S_OK);
    while (Enumerator && Enumerator->Next(1, &Next, NULL) == S_OK)
    {
        HOST_CHECK(!Next.ptd && Next.lindex == -1);
        One.Format(Next.tymed == TYMED_HGLOBAL ? L"%s" : L"%s/%u", (PCWSTR)HostFormatName(Next.cfFormat), Next.tymed);
        if (Next.dwAspect == DVASPECT_SHORTNAME)
            One += L"(short)";
        else
            HOST_CHECK(Next.dwAspect == DVASPECT_CONTENT);
        Text += (Text.IsEmpty() ? L"" : L" ") + One;
    }
    return Text;
}

/* The data of a format as a text */
static CStringW Data(IDataObject *Object, PCWSTR Name, LONG Index = -1, DWORD Aspect = DVASPECT_CONTENT)
{
    const BOOL Stream = CStringW(Name) == CONTENTS;
    FORMATETC Wanted = Format(Name, Stream ? TYMED_ISTREAM : TYMED_HGLOBAL, Index);
    const HRESULT Query = Object->QueryGetData(&Wanted);
    STGMEDIUM Medium;
    CStringW Text, One;
    HRESULT hr;

    Wanted.dwAspect = Aspect;
    memset(&Medium, 0x55, sizeof(Medium));
    hr = Object->GetData(&Wanted, &Medium);
    if (FAILED(hr))
    {
        HOST_CHECK_MSG(!Medium.hGlobal && !Medium.pUnkForRelease, "%s: %p and %p", (PCSTR)CStringA(Name), Medium.hGlobal, Medium.pUnkForRelease);
        Text.Format(L"%x/%x", Query, hr);
        return Text;
    }
    HOST_CHECK_MSG(Query == S_OK || Stream, "%s: %x", (PCSTR)CStringA(Name), Query);
    HOST_CHECK(Medium.tymed == Wanted.tymed);
    if (Stream)
    {
        CHAR Buffer[MAX_PATH] = "";

        Medium.pstm->Read(Buffer, sizeof(Buffer) - 1, NULL);
        ReleaseStgMedium(&Medium);
        return CStringW(Query == S_OK ? L"" : L"no: ") + CStringW(Buffer);
    }

    const SIZE_T Size = GlobalSize(Medium.hGlobal);
    const BYTE *Block = (const BYTE *)Medium.hGlobal;
    SIZE_T Used = 0;

    HOST_CHECK_MSG(HostIsFixed(Medium.hGlobal), "%s can move", (PCSTR)CStringA(Name));
    HOST_CHECK_MSG(!Medium.pUnkForRelease == (Size < 0x400 || Wanted.cfFormat == CF_HDROP), "%s: %u bytes", (PCSTR)CStringA(Name), (UINT)Size);
    if (!HostIsFixed(Medium.hGlobal))
        Text = L"?";
    else if (CStringW(Name) == LIST)
    {
        const CIDA *Array = (const CIDA *)Block;

        /* Without items there is only the room for the folder */
        for (; !Array->cidl && Used < Size; Used++)
            HOST_CHECK_MSG(!Block[Used], "byte %u: %x", (UINT)Used, Block[Used]);
        for (UINT i = 0; i <= Array->cidl && Array->cidl; i++)
        {
            LPCITEMIDLIST List = (LPCITEMIDLIST)(Block + Array->aoffset[i]);

            Text += (i ? L"|" : L"") + HostPath(List);
            Used = Array->aoffset[i] + ILGetSize(List);
        }
    }
    else if (CStringW(Name) == L"HDROP")
    {
        const DROPFILES *Drop = (const DROPFILES *)Block;
        PCWSTR Next = (PCWSTR)(Block + Drop->pFiles);

        HOST_CHECK(Drop->pFiles == sizeof(*Drop) && !Drop->pt.x && !Drop->pt.y && !Drop->fNC && Drop->fWide == TRUE);
        for (; *Next; Next += wcslen(Next) + 1)
            Text += CStringW(Next) + L"|";
        Used = (const BYTE *)(Next + 1) - Block;
    }
    else if (CStringW(Name) == DESCRIPTOR)
    {
        const FILEGROUPDESCRIPTORW *Group = (const FILEGROUPDESCRIPTORW *)Block;

        for (UINT i = 0; i < Group->cItems; i++)
        {
            const FILEDESCRIPTORW &File = Group->fgd[i];

            HOST_CHECK(File.dwFlags == 0x8000006c);
            HOST_CHECK(File.dwFileAttributes == 0 || (File.ftCreationTime.dwHighDateTime == 2 && File.ftLastWriteTime.dwHighDateTime == 6));
            One.Format(L"%s:%x:%u.%u|", File.cFileName, File.dwFileAttributes, File.nFileSizeHigh, File.nFileSizeLow);
            Text += One;
        }
        Used = 4 + Group->cItems * 592;
    }
    else if (CStringW(Name) == EFFECT)
    {
        Text.Format(L"%u", *(const DWORD *)Block);
        Used = sizeof(DWORD);
    }
    else if (CStringW(Name) == L"FileName")
    {
        Text = CStringW((PCSTR)Block);
        Used = Text.GetLength() + 1;
    }
    else
    {
        Text = (PCWSTR)Block;
        Used = (Text.GetLength() + 1) * sizeof(WCHAR);
    }
    HOST_CHECK_MSG(Used == Size, "%s: %u of %u bytes", (PCSTR)CStringA(Name), (UINT)Used, (UINT)Size);
    ReleaseStgMedium(&Medium);
    return Text;
}

struct ITEM_CASE
{
    CREATOR Creator;
    PCWSTR Folder;
    UINT Count;
    PCWSTR Items[3];
    HRESULT Result;
    PCWSTR Formats, List, Drop, Name, NameW, Descriptor, Contents, Effect;
};

#define NONE L"1/80040064"
#define NO_LIST NONE
#define NO_FILES NONE, NONE, NONE, NONE, NONE
#define FAILS(Text) Text, Text, Text
#define ONE_FILE L"C:\\Windows\\a.txt|", L"C:\\Windows\\a.txt~", L"C:\\Windows\\a.txt", L"a.txt:20:7.16|", L"C:\\Windows\\a.txt"
#define ONE_FOLDER(Name) L"C:\\Windows\\" Name L"|", L"C:\\Windows\\" Name L"~", L"C:\\Windows\\" Name, L"1/80070032"

static const ITEM_CASE ItemCases[] =
{
    /* No item */
    { SHELL, NULL, 0, {}, S_OK, L"", NO_LIST, NO_FILES, NONE },
    { SHELL, L"", 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { SHELL, FOLDER, 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { SHELL, L"junk", 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { SHELL, L"C:\\a.txt", 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { ID_ARRAY, FOLDER, 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { EXTENDED, FOLDER, 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { PLAIN, FOLDER, 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { PLAIN, NULL, 0, {}, S_OK, LIST, L"", NO_FILES, NONE },
    { FILE_OBJECT, FOLDER, 0, {}, S_OK, LIST L" " NAMES, L"", L"", L"0/8000ffff", L"0/8000ffff", L"80070057/80070057", L"80070057/80040068", NONE },
    { FILE_OBJECT, NULL, 0, {}, S_OK, NAMES, NO_LIST, FAILS(L"0/80040064"), L"80040064/80040064", L"80040064/80040064", NONE },
    /* Files and folders */
    { SHELL, FOLDER, 1, { L"a.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|a.txt", ONE_FILE, NONE },
    { ID_ARRAY, FOLDER, 1, { L"a.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|a.txt", ONE_FILE, NONE },
    { EXTENDED, FOLDER, 1, { L"a.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|a.txt", ONE_FILE, NONE },
    { EXTENDED, NULL, 1, { L"C:\\Windows\\a.txt" }, S_OK, LIST L" " FILES, L"|C:\\Windows\\a.txt", ONE_FILE, NONE },
    { FILE_OBJECT, FOLDER, 1, { L"a.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|a.txt", ONE_FILE, NONE },
    { PLAIN, FOLDER, 1, { L"a.txt" }, S_OK, LIST, L"C:\\Windows|a.txt", NO_FILES, NONE },
    { SHELL, FOLDER, 1, { L"System32" }, S_OK, LIST L" " NAMES, L"C:\\Windows|System32", ONE_FOLDER(L"System32"), L"1/80004005", NONE },
    { SHELL, FOLDER, 3, { L"a.txt", L"System32", L"b.txt" }, S_OK, LIST L" " NAMES, L"C:\\Windows|a.txt|System32|b.txt",
      L"C:\\Windows\\a.txt|C:\\Windows\\System32|C:\\Windows\\b.txt|", L"C:\\Windows\\a.txt~", L"C:\\Windows\\a.txt", L"1/80070032",
      L"no: C:\\Windows\\a.txt", NONE },
    { SHELL, FOLDER, 2, { L"a.txt", L"lost.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|a.txt|lost.txt",
      L"C:\\Windows\\a.txt|C:\\Windows\\lost.txt|", L"C:\\Windows\\a.txt~", L"C:\\Windows\\a.txt", L"a.txt:20:7.16|lost.txt:0:0.0|",
      L"C:\\Windows\\a.txt", NONE },
    { SHELL, FOLDER, 1, { L"lost.txt" }, S_OK, LIST L" " FILES, L"C:\\Windows|lost.txt", L"C:\\Windows\\lost.txt|", L"C:\\Windows\\lost.txt",
      L"C:\\Windows\\lost.txt", L"lost.txt:0:0.0|", L"0/80070002", NONE },
    { SHELL, FOLDER, 1, { L"" }, S_OK, LIST L" " NAMES, L"C:\\Windows|", L"C:\\Windows|", L"C:\\Windows~", L"C:\\Windows", L"1/80070032",
      L"1/80070057", NONE },
    /* The desktop itself has no name for others */
    { SHELL, L"", 1, { L"" }, S_OK, LIST L" " NAMES, L"|", FAILS(L"0/8004006a"), L"1/80070032", L"1/80070057", NONE },
    { EXTENDED, NULL, 2, { L"", L"C:\\a.txt" }, S_OK, LIST L" " NAMES, L"||C:\\a.txt", FAILS(L"0/8004006a"), L"1/80070032", L"1/80070057", NONE },
    /* Virtual items */
    { SHELL, L"", 1, { L"::computer" }, S_OK, LIST, L"|::computer", NO_FILES, NONE },
    { SHELL, FOLDER, 2, { L"a.txt", L"::computer" }, S_OK, LIST, L"C:\\Windows|a.txt|::computer", NO_FILES, NONE },
    { EXTENDED, L"", 1, { L"::computer" }, S_OK, LIST L" " EFFECT, L"|::computer", NO_FILES, L"4" },
    { PLAIN, L"", 1, { L"::computer" }, S_OK, LIST, L"|::computer", NO_FILES, NONE },
    { FILE_OBJECT, L"", 1, { L"::computer" }, S_OK, LIST L" " NAMES, L"|::computer", FAILS(L"0/80004005"), L"1/80070032", L"1/80004002", NONE },
    /* Without a folder the items are not looked at */
    { SHELL, NULL, 1, { L"C:\\Windows\\a.txt" }, S_OK, L"", NO_LIST, NO_FILES, NONE },
    /* Folders and items that cannot be reached */
    { SHELL, L"junk", 1, { L"a.txt" }, S_OK, LIST, L"junk|a.txt", NO_FILES, NONE },
    { SHELL, L"C:\\a.txt", 1, { L"b.txt" }, E_FAIL },
    { SHELL, FOLDER, 1, { L"broken.txt" }, E_ACCESSDENIED },
    { ID_ARRAY, FOLDER, 1, { L"broken.txt" }, E_ACCESSDENIED },
    { EXTENDED, FOLDER, 1, { L"broken.txt" }, S_OK, LIST L" " EFFECT, L"C:\\Windows|broken.txt", NO_FILES, L"4" },
};

static void CheckText(const CStringW &Found, PCWSTR Expected, UINT Case, const char *What)
{
    HOST_CHECK_MSG(Found == Expected, "case %u, %s: <%s> instead of <%s>", Case, What, (PCSTR)CStringA(Found), (PCSTR)CStringA(Expected));
}

static void TestItems(void)
{
    for (UINT i = 0; i < _countof(ItemCases); i++)
    {
        const ITEM_CASE &Case = ItemCases[i];

        /* The formats are asked for before the data and after it */
        for (UINT Late = 0; Late < 2; Late++)
        {
            BALANCE Balance(L"items");
            CComPtr<IDataObject> Object;
            const HRESULT hr = Create(Case.Creator, Case.Folder, Case.Count, Case.Items, NULL, &Object);
            CStringW Short;

            HOST_CHECK_MSG(hr == Case.Result, "case %u: %x", i, hr);
            HOST_CHECK_MSG(!Object == FAILED(Case.Result), "case %u: %p", i, Object.p);
            if (!Object || FAILED(Case.Result))
                continue;
            if (!Late)
                CheckText(Formats(Object), Case.Formats, i, "formats");
            /* The second time the data comes out of the object */
            for (UINT Time = 0; Time < 2; Time++)
            {
                CheckText(Data(Object, LIST), Case.List, i, "list");
                CheckText(Data(Object, L"FileName"), Case.Name, i, "name");
                CheckText(Data(Object, L"HDROP"), Case.Drop, i, "drop");
                CheckText(Data(Object, L"FileNameW"), Case.NameW, i, "wide name");
                Short = Data(Object, L"HDROP", -1, DVASPECT_SHORTNAME);
                CheckText(Short.Find(L'|') < 0 ? Short : Short.Left(Short.Find(L'|')), *Case.Drop ? Case.Name : L"", i, "short drop");
                CheckText(Data(Object, DESCRIPTOR), Case.Descriptor, i, "descriptor");
                CheckText(Data(Object, CONTENTS, 0), Case.Contents, i, "contents");
                CheckText(Data(Object, EFFECT), Case.Effect, i, "effect");
            }
            if (Late)
            {
                CStringW Expected(Case.Formats);

                /* What the object has made comes first, also the short names behind the first name */
                Expected.Replace(FILES, L"HDROP(short) HDROP FileGroupDescriptorW FileName FileContents/4 FileNameW");
                if (!wcsstr(Case.Drop, L"/8"))
                    Expected.Replace(L"HDROP FileName", L"HDROP(short) HDROP FileName");
                CheckText(Formats(Object), Expected, i, "formats after the data");
            }
        }
    }
}

/* Data of others: which one an object keeps, what it gives back, and who owns it afterwards */
static HGLOBAL Block(BYTE Value, SIZE_T Size)
{
    const HGLOBAL Result = GlobalAlloc(GHND, Size);

    memset(GlobalLock(Result), Value, Size);
    GlobalUnlock(Result);
    return Result;
}

static HRESULT Store(IDataObject *Object, const FORMATETC &Wanted, STGMEDIUM Medium, BOOL Give = TRUE)
{
    FORMATETC Copy = Wanted;
    const HRESULT hr = Object->SetData(&Copy, &Medium, Give);

    if (FAILED(hr))
        ReleaseStgMedium(&Medium);
    return hr;
}

static HRESULT StoreBlock(IDataObject *Object, const FORMATETC &Wanted, BYTE Value, SIZE_T Size)
{
    return Store(Object, Wanted, { TYMED_HGLOBAL, { (HBITMAP)Block(Value, Size) } });
}

/* The first byte of the data, or the failure */
static LONG First(IDataObject *Object, FORMATETC Wanted, SIZE_T Size = 0)
{
    STGMEDIUM Medium = {};
    HRESULT hr = Object->GetData(&Wanted, &Medium);

    if (FAILED(hr))
        return hr;
    hr = *(const BYTE *)GlobalLock(Medium.hGlobal);
    GlobalUnlock(Medium.hGlobal);
    HOST_CHECK_MSG(!Size || GlobalSize(Medium.hGlobal) == Size, "%u bytes", (UINT)GlobalSize(Medium.hGlobal));
    ReleaseStgMedium(&Medium);
    return hr;
}

static void TestStore(CREATOR Creator)
{
    BALANCE Balance(L"stored data");
    const FORMATETC Small = Format(L"small"), Large = Format(L"large"), Stream = Format(L"stream", TYMED_ISTREAM);
    const PCWSTR Name = L"a.txt";
    CComPtr<IDataObject> Object;
    STGMEDIUM One = {}, Two = {};
    FORMATETC Other = Small;
    HOST_STREAM *Source;
    HOST_FOLDER *Owner;
    HGLOBAL Same;
    CHAR Text[10] = "";
    UINT Places = 0;

    HOST_CHECK(Create(Creator, FOLDER, 1, &Name, NULL, &Object) == S_OK);
    HOST_CHECK(Object->QueryGetData(&Other) == S_FALSE);
    HOST_CHECK(First(Object, Small) == DV_E_FORMATETC);
    /* A small block is copied for everyone */
    HOST_CHECK(StoreBlock(Object, Small, 1, 0x3ff) == S_OK);
    HOST_CHECK(First(Object, Small, 0x3ff) == 1);
    HOST_CHECK(Object->GetData(&Other, &One) == S_OK && Object->GetData(&Other, &Two) == S_OK);
    HOST_CHECK(One.hGlobal != Two.hGlobal && HostIsFixed(One.hGlobal) && !One.pUnkForRelease && One.tymed == TYMED_HGLOBAL);
    ReleaseStgMedium(&One);
    ReleaseStgMedium(&Two);
    /* Aspect and kind have to fit, the index does not matter */
    Other.tymed = TYMED_HGLOBAL | TYMED_ISTREAM;
    HOST_CHECK(Object->QueryGetData(&Other) == S_OK && First(Object, Other) == 1);
    Other.tymed = TYMED_ISTREAM;
    HOST_CHECK(Object->QueryGetData(&Other) == S_FALSE && First(Object, Other) == DV_E_FORMATETC);
    Other = Small;
    Other.dwAspect = DVASPECT_ICON;
    HOST_CHECK(Object->QueryGetData(&Other) == S_FALSE && First(Object, Other) == DV_E_FORMATETC);
    Other = Small;
    Other.lindex = 5;
    HOST_CHECK(Object->QueryGetData(&Other) == S_OK && First(Object, Other) == 1);
    /* A second block takes the place of the first, no block leaves it */
    HOST_CHECK(StoreBlock(Object, Small, 2, 8) == S_OK && First(Object, Small, 8) == 2);
    HOST_CHECK(Store(Object, Small, { TYMED_HGLOBAL }) == S_OK && First(Object, Small, 8) == 2);
    /* The same block again is still the block of the object */
    Same = Block(8, 8);
    HOST_CHECK(Store(Object, Small, { TYMED_HGLOBAL, { (HBITMAP)Same } }) == S_OK);
    HOST_CHECK(Store(Object, Small, { TYMED_HGLOBAL, { (HBITMAP)Same } }) == S_OK && First(Object, Small, 8) == 8);
    HOST_CHECK(StoreBlock(Object, Small, 2, 8) == S_OK);
    /* Another set of kinds is another format */
    Other = Small;
    Other.tymed = TYMED_HGLOBAL | TYMED_ISTREAM;
    HOST_CHECK(StoreBlock(Object, Other, 9, 8) == S_OK && First(Object, Small) == 2);
    /* A place without data */
    Other = Format(L"empty");
    HOST_CHECK(Store(Object, Other, { TYMED_HGLOBAL }) == S_OK && Object->QueryGetData(&Other) == S_OK && First(Object, Other) == DV_E_FORMATETC);
    /* A large block is one for all, and lives as long as anyone has it */
    HOST_CHECK(StoreBlock(Object, Large, 3, 0x400) == S_OK);
    Other = Large;
    HOST_CHECK(Object->GetData(&Other, &One) == S_OK && Object->GetData(&Other, &Two) == S_OK);
    HOST_CHECK(One.hGlobal == Two.hGlobal && One.pUnkForRelease && One.pUnkForRelease == Two.pUnkForRelease);
    ReleaseStgMedium(&One);
    HOST_CHECK(StoreBlock(Object, Large, 4, 0x400) == S_OK && First(Object, Large) == 4);
    HOST_CHECK(*(const BYTE *)GlobalLock(Two.hGlobal) == 3 && GlobalUnlock(Two.hGlobal));
    ReleaseStgMedium(&Two);
    /* A stream is copied from its start */
    Source = new HOST_STREAM();
    Source->Data = "stream";
    Source->Position = 3;
    HOST_CHECK(Store(Object, Stream, { TYMED_ISTREAM, { (HBITMAP)(IStream *)Source } }) == S_OK);
    Other = Stream;
    for (UINT i = 0; i < 2; i++)
    {
        HOST_CHECK(Object->GetData(&Other, &One) == S_OK && One.tymed == TYMED_ISTREAM && One.pstm != Source);
        memset(Text, 0, sizeof(Text));
        One.pstm->Read(Text, sizeof(Text), NULL);
        HOST_CHECK(!strcmp(Text, "stream"));
        ReleaseStgMedium(&One);
    }
    /* An owner of the data is one of the copy as well */
    Owner = new HOST_FOLDER(L"owner");
    Other = Format(L"owned", TYMED_ISTREAM);
    HOST_CHECK(Store(Object, Other, { TYMED_ISTREAM, { (HBITMAP)(IStream *)new HOST_STREAM() }, Owner }) == S_OK);
    HOST_CHECK(Object->GetData(&Other, &One) == S_OK && One.pUnkForRelease == Owner && Owner->References == 2);
    ReleaseStgMedium(&One);
    HOST_CHECK(Owner->References == 1);
    Other = Stream;
    Source->StatResult = E_FAIL;
    HOST_CHECK(Object->GetData(&Other, &One) == E_OUTOFMEMORY && !One.pstm);
    /* What the caller keeps, and what an object does not take */
    Same = Block(5, 8);
    One = { TYMED_HGLOBAL, { (HBITMAP)Same } };
    Other = Small;
    HOST_CHECK(Object->SetData(&Other, &One, FALSE) == E_NOTIMPL && First(Object, Small) == 2);
    GlobalFree(Same);
    Other = Format(L"file", TYMED_FILE);
    One = { TYMED_FILE };
    HOST_CHECK(Object->SetData(&Other, &One, TRUE) == E_OUTOFMEMORY && Object->QueryGetData(&Other) == S_FALSE);
    /* 36 places in all */
    for (UINT i = 0; i < 40; i++)
    {
        Other = Small;
        Other.cfFormat = (CLIPFORMAT)(0x200 + i);
        Places += StoreBlock(Object, Other, 6, 8) == S_OK;
    }
    HOST_CHECK_MSG(Places == 29, "%u places", Places);
    HOST_CHECK(StoreBlock(Object, Small, 7, 8) == S_OK && First(Object, Small) == 7);
    /* What the object does not do */
    One = {};
    Other = Small;
    HOST_CHECK(Object->GetDataHere(&Other, &One) == E_NOTIMPL);
    HOST_CHECK(Object->DAdvise(&Other, 0, NULL, NULL) == OLE_E_ADVISENOTSUPPORTED && Object->DUnadvise(1) == OLE_E_ADVISENOTSUPPORTED);
    HOST_CHECK(Object->EnumDAdvise(NULL) == OLE_E_ADVISENOTSUPPORTED);
    Other.ptd = (DVTARGETDEVICE *)&Other;
    {
        FORMATETC Canonical = {};

        HOST_CHECK(Object->GetCanonicalFormatEtc(&Other, &Canonical) == DATA_S_SAMEFORMATETC);
        HOST_CHECK(!Canonical.ptd && Canonical.cfFormat == Small.cfFormat && Canonical.tymed == TYMED_HGLOBAL && Canonical.lindex == -1);
    }
}

/* Many items: their list is large enough to be shared */
static void TestMany(void)
{
    BALANCE Balance(L"many items");
    PCWSTR Names[40];
    CComPtr<IDataObject> Object;
    FORMATETC Wanted = Format(LIST), Drop = Format(L"HDROP");
    STGMEDIUM One = {}, Two = {};

    for (UINT i = 0; i < _countof(Names); i++)
        Names[i] = i == 39 ? L"last.txt" : L"many.txt";
    HOST_CHECK(Create(SHELL, FOLDER, _countof(Names), Names, NULL, &Object) == S_OK);
    HOST_CHECK(Object->GetData(&Wanted, &One) == S_OK && Object->GetData(&Wanted, &Two) == S_OK);
    HOST_CHECK(One.hGlobal == Two.hGlobal && One.pUnkForRelease && HostIsFixed(One.hGlobal));
    HOST_CHECK(((const CIDA *)One.hGlobal)->cidl == _countof(Names));
    HOST_CHECK(HostPath(HIDA_GetPIDLItem((const CIDA *)One.hGlobal, 39)) == L"last.txt");
    ReleaseStgMedium(&Two);
    HOST_CHECK(Data(Object, CONTENTS, 39) == L"C:\\Windows\\last.txt");
    HOST_CHECK(Data(Object, CONTENTS, 40) == L"0/80040068" && Data(Object, CONTENTS, -1) == L"0/80040068");
    HOST_CHECK(Data(Object, DESCRIPTOR).GetLength() > 40 * 10);
    /* The names are never shared */
    HOST_CHECK(Object->GetData(&Drop, &Two) == S_OK && GlobalSize(Two.hGlobal) > 0x400 && !Two.pUnkForRelease);
    ReleaseStgMedium(&Two);
    /* The list stays when the object goes */
    Object.Release();
    HOST_CHECK(((const CIDA *)One.hGlobal)->cidl == _countof(Names));
    ReleaseStgMedium(&One);
}

/* Another object behind the object of the shell */
class HOST_INNER : public HOST_OBJECT<IDataObject, &IID_IDataObject>
{
public:
    BOOL Takes = FALSE;
    UINT Taken = 0, Asked = 0;

    STDMETHODIMP GetData(FORMATETC *Wanted, STGMEDIUM *Medium) override
    {
        if (Wanted->cfFormat != HostFormat(L"inner"))
            return DV_E_TYMED;
        *Medium = { TYMED_HGLOBAL, { (HBITMAP)Block(9, 8) } };
        return S_OK;
    }
    STDMETHODIMP GetDataHere(FORMATETC *, STGMEDIUM *) override { return DV_E_DVASPECT; }
    STDMETHODIMP QueryGetData(FORMATETC *Wanted) override { return Wanted->cfFormat == HostFormat(L"inner") ? S_OK : DV_E_TYMED; }
    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *, FORMATETC *) override { return E_NOTIMPL; }
    STDMETHODIMP SetData(FORMATETC *, STGMEDIUM *Medium, BOOL Release) override
    {
        Asked++;
        if (!Release)
            return DV_E_LINDEX;
        if (!Takes)
            return E_FAIL;
        Taken++;
        ReleaseStgMedium(Medium);
        return S_OK;
    }
    STDMETHODIMP EnumFormatEtc(DWORD, IEnumFORMATETC **Enumerator) override
    {
        FORMATETC Own[] = { Format(L"inner"), Format(L"FileName") };

        /* The device belongs to the one who gets the format */
        Own[0].ptd = (DVTARGETDEVICE *)CoTaskMemAlloc(sizeof(DVTARGETDEVICE));
        return SHCreateStdEnumFmtEtc(_countof(Own), Own, Enumerator);
    }
    STDMETHODIMP DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return S_OK; }
    STDMETHODIMP DUnadvise(DWORD) override { return S_OK; }
    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **) override { return S_OK; }
};

static void TestInner(void)
{
    BALANCE Balance(L"inner object");
    const PCWSTR Name = L"a.txt";
    HOST_INNER *Inner = new HOST_INNER();
    CComPtr<IDataObject> Object;
    FORMATETC Wanted = Format(L"inner");
    STGMEDIUM Medium = {};

    HOST_CHECK(Create(SHELL, FOLDER, 1, &Name, Inner, &Object) == S_OK);
    HOST_CHECK(Inner->Asked == 1 && Inner->References == 2);
    HOST_CHECK(Formats(Object) == L"inner FileName " LIST L" HDROP FileContents/4 FileNameW FileGroupDescriptorW");
    /* It hears once of the formats that are made on request */
    HOST_CHECK(Inner->Asked == 6 && !Formats(Object).IsEmpty() && Inner->Asked == 6);
    HOST_CHECK(Data(Object, LIST) == L"C:\\Windows|a.txt" && Data(Object, L"FileNameW") == L"C:\\Windows\\a.txt");
    HOST_CHECK(Object->QueryGetData(&Wanted) == S_OK && First(Object, Wanted, 8) == 9);
    Wanted = Format(L"other");
    HOST_CHECK(Object->QueryGetData(&Wanted) == DV_E_TYMED && First(Object, Wanted) == DV_E_TYMED);
    HOST_CHECK(Object->GetDataHere(&Wanted, &Medium) == DV_E_DVASPECT);
    HOST_CHECK(Object->SetData(&Wanted, &Medium, FALSE) == DV_E_LINDEX);
    HOST_CHECK(Object->DAdvise(&Wanted, 0, NULL, NULL) == OLE_E_ADVISENOTSUPPORTED);
    /* It is asked first for data that is new */
    Inner->Takes = TRUE;
    HOST_CHECK(StoreBlock(Object, Wanted, 1, 8) == S_OK && Inner->Taken == 1 && First(Object, Wanted) == DV_E_TYMED);
    Object.Release();
    HOST_CHECK(Inner->References == 1);
    Inner->Release();
}

static void TestEnumerator(void)
{
    BALANCE Balance(L"enumerator");
    const FORMATETC Own[] = { Format(L"one"), Format(L"two"), Format(L"three") };
    CComPtr<IEnumFORMATETC> Enumerator, Copy, Empty;
    FORMATETC Next[4] = {};
    ULONG Found = 9;

    HOST_CHECK(SHCreateStdEnumFmtEtc(_countof(Own), Own, &Enumerator) == S_OK);
    HOST_CHECK(Enumerator->Next(0, Next, &Found) == S_OK && !Found);
    HOST_CHECK(Enumerator->Next(2, Next, &Found) == S_OK && Found == 2 && Next[1].cfFormat == Own[1].cfFormat);
    HOST_CHECK(Enumerator->Clone(&Copy) == S_OK);
    HOST_CHECK(Enumerator->Next(2, Next, &Found) == S_FALSE && Found == 1 && Next[0].cfFormat == Own[2].cfFormat);
    HOST_CHECK(Enumerator->Next(1, Next, NULL) == S_FALSE);
    HOST_CHECK(Copy->Next(4, Next, &Found) == S_FALSE && Found == 3 && Next[0].cfFormat == Own[0].cfFormat);
    HOST_CHECK(Enumerator->Reset() == S_OK && Enumerator->Skip(0) == S_OK && Enumerator->Skip(2) == S_OK);
    HOST_CHECK(Enumerator->Next(1, Next, NULL) == S_OK && Next[0].cfFormat == Own[2].cfFormat);
    HOST_CHECK(Enumerator->Reset() == S_OK && Enumerator->Skip(4) == S_FALSE && Enumerator->Next(1, Next, NULL) == S_FALSE);
    HOST_CHECK(SHCreateStdEnumFmtEtc(0, NULL, &Empty) == S_OK && Empty->Next(1, Next, &Found) == S_FALSE && !Found);
    HOST_CHECK(Empty->Skip(1) == S_FALSE && Empty->Skip(0) == S_OK);
}

static void TestAsync(void)
{
    BALANCE Balance(L"asynchronous");
    const PCWSTR Name = L"a.txt";
    HOST_FOLDER *Thread = new HOST_FOLDER(L"thread");

    for (UINT i = 0; i < 2; i++)
    {
        CComPtr<IDataObject> Object;
        CComPtr<IAsyncOperation> Async;
        BOOL Value = 9;

        HostThread = i ? Thread : NULL;
        HOST_CHECK(Create(SHELL, FOLDER, 1, &Name, NULL, &Object) == S_OK);
        HOST_CHECK(Object->QueryInterface(IID_IAsyncOperation, (void **)&Async) == S_OK);
        HOST_CHECK(Thread->References == 1 + (LONG)i);
        HOST_CHECK(Async->GetAsyncMode(&Value) == S_OK && Value == (BOOL)i);
        HOST_CHECK(Async->SetAsyncMode(TRUE) == S_OK && Async->GetAsyncMode(&Value) == S_OK && Value == TRUE);
        HOST_CHECK(Async->SetAsyncMode(FALSE) == S_OK && Async->GetAsyncMode(&Value) == S_OK && !Value);
        HOST_CHECK(Async->InOperation(&Value) == S_OK && !Value);
        HOST_CHECK(Async->StartOperation(NULL) == S_OK && Async->InOperation(&Value) == S_OK && Value);
        HOST_CHECK(Async->EndOperation(S_OK, NULL, 0) == S_OK && Async->InOperation(&Value) == S_OK && !Value);
    }
    HostThread = NULL;
    HOST_CHECK(Thread->References == 1);
    Thread->Release();
}

static void TestCreation(void)
{
    BALANCE Balance(L"creation");
    static const IID *const Known[] = { &IID_IDataObject, &IID_IAsyncOperation };
    LPITEMIDLIST Folder = HostList(FOLDER), Item = HostList(L"a.txt");
    LPCITEMIDLIST Items = Item;

    for (UINT i = 0; i < _countof(Known); i++)
    {
        CComPtr<IUnknown> Object;

        const HRESULT hr = SHCreateDataObject(Folder, 1, &Items, NULL, *Known[i], (void **)&Object);

        HOST_CHECK_MSG(hr == S_OK && Object, "%u: %x", i, hr);
    }
    for (UINT Count = 0; Count < 2; Count++)
    {
        IDataObject *Object = (IDataObject *)1;

        HOST_CHECK(SHCreateDataObject(Folder, Count, &Items, NULL, IID_IPersist, (void **)&Object) == E_NOINTERFACE && !Object);
        HostNoMemory = TRUE;
        HOST_CHECK(SHCreateFileDataObject(Folder, Count, &Items, NULL, &Object) == E_OUTOFMEMORY && !Object);
        HOST_CHECK(CIDLData_CreateFromIDArray(Folder, Count, &Items, &Object) == E_OUTOFMEMORY && !Object);
        HostNoMemory = FALSE;
    }
    HOST_CHECK(IDataObject_Constructor(NULL, Folder, &Items, 1, TRUE, NULL) == E_INVALIDARG);
    CoTaskMemFree(Item);
    CoTaskMemFree(Folder);
}

int main()
{
    TestItems();
    TestStore(SHELL);
    TestStore(PLAIN);
    TestMany();
    TestInner();
    TestEnumerator();
    TestAsync();
    TestCreation();
    return HOST_CHECK_DONE();
}
