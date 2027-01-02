/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The target of a link, its fields, and the file it is kept in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

static WCHAR Text[0x10000], Long[0x10000];

static BOOL HasPath(IShellLinkW *Link, DWORD Flags, PCWSTR Expected)
{
    HRESULT hr;

    wcscpy(Text, L"untouched");
    hr = Link->GetPath(Text, _countof(Text), NULL, Flags);
    return hr == (*Expected ? S_OK : S_FALSE) && !wcscmp(Text, Expected);
}

static DWORD Flags(HOST_LINK &Link)
{
    DWORD Value = 0;

    HOST_CHECK(Link.Data->GetFlags(&Value) == S_OK);
    return Value;
}

static void TestSetPath()
{
    HOST_LINK Link;

    HOST_CHECK(HasPath(Link.Link, 0, L""));
    HOST_CHECK(Link.Link->SetPath(NULL) == E_INVALIDARG);
    HOST_CHECK(Link.LinkA->SetPath(NULL) == E_INVALIDARG);
    HOST_CHECK(Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\a.txt"));
    HOST_CHECK(HasPath(Link.Link, SLGP_RAWPATH, L"C:\\data\\a.txt"));
    HOST_CHECK(Link.LinkA->SetPath("C:\\data\\b.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\b.txt"));

    /* Variables are kept next to the path they stand for */
    HOST_CHECK(Link.Link->SetPath(L"%Data%\\a.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\a.txt"));
    HOST_CHECK(HasPath(Link.Link, SLGP_RAWPATH, L"%Data%\\a.txt"));
    HOST_CHECK(Flags(Link) & SLDF_HAS_EXP_SZ);
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\b.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, SLGP_RAWPATH, L"C:\\data\\b.txt"));
    HOST_CHECK(!(Flags(Link) & SLDF_HAS_EXP_SZ));

    /* A path that does not fit changes nothing */
    HOST_CHECK(Link.Link->SetPath(Long) == E_FAIL);
    HOST_CHECK(Link.Link->SetPath(L"%Long%\\a.txt") == E_FAIL);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\b.txt"));

    /* Quotes around a path are taken off, missing files are allowed, a program is found by its name */
    HOST_CHECK(Link.Link->SetPath(L"\"C:\\data\\a.txt\"") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\a.txt"));
    HOST_CHECK(Link.Link->SetPath(L"C:\\nowhere\\none.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\nowhere\\none.txt"));
    HOST_CHECK(Link.Link->SetPath(L"cmd") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\Windows\\System32\\cmd.exe"));
    HOST_CHECK(Link.Link->SetPath(L"unknown.txt") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\desktop\\unknown.txt"));
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\C:\\x") == E_INVALIDARG);
    HOST_CHECK(Link.Link->SetPath(L"%Unknown%%Data%\\a.txt") == E_INVALIDARG);
    HOST_CHECK(HasPath(Link.Link, 0, L"") && HasPath(Link.Link, SLGP_RAWPATH, L"%Unknown%%Data%\\a.txt"));
    HOST_CHECK(Link.Link->SetPath(L"") == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L""));
}

static void TestGetPath()
{
    WIN32_FIND_DATAW Data;
    WIN32_FIND_DATAA DataA;
    WCHAR Small[8];
    CHAR SmallA[8];
    HOST_LINK Link;

    memset(&Data, 0xff, sizeof(Data));
    HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, &Data, 0) == S_FALSE);
    HOST_CHECK(!Data.dwFileAttributes && !Data.cFileName[0]);
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
    HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, &Data, 0) == S_OK);
    HOST_CHECK(Data.dwFileAttributes == FILE_ATTRIBUTE_ARCHIVE && Data.ftLastWriteTime.dwLowDateTime == 0x1234);
    HOST_CHECK(Data.nFileSizeLow == 0x55 && !wcscmp(Data.cFileName, L"a.txt"));
    HOST_CHECK(Link.LinkA->GetPath(SmallA, 0, &DataA, 0) == S_OK && !strcmp(DataA.cFileName, "a.txt"));
    HOST_CHECK(Link.Link->GetPath(NULL, 0, NULL, 0) == S_OK);

    /* A small buffer gets the beginning, and the caller is told */
    memset(Small, 0xff, sizeof(Small));
    HOST_CHECK(Link.Link->GetPath(Small, _countof(Small), NULL, 0) == STRSAFE_E_INSUFFICIENT_BUFFER);
    HOST_CHECK(!wcscmp(Small, L"C:\\data"));
    memset(SmallA, 0xff, sizeof(SmallA));
    Link.LinkA->GetPath(SmallA, _countof(SmallA), NULL, 0);
    HOST_CHECK(!SmallA[7]);

    /* A large one is no reason to write more than the path */
    HOST_CHECK(Link.Link->SetPath(L"%Data%\\a.txt") == S_OK);
    memset(Text, 0xff, sizeof(Text));
    HOST_CHECK(Link.Link->GetPath(Text, 0x7fff, NULL, SLGP_RAWPATH) == S_OK && !wcscmp(Text, L"%Data%\\a.txt"));
    HOST_CHECK(Text[MAX_PATH] == 0xffff);
}

static void TestList()
{
    PIDLIST_ABSOLUTE List = HostList(L"C:\\data\\a.txt"), Copy = NULL;
    HOST_LINK Link;

    HOST_CHECK(Link.Link->GetIDList(&Copy) == S_FALSE && !Copy);
    HOST_CHECK(Link.Link->SetIDList(List) == S_OK);
    HOST_CHECK(Link.Link->GetIDList(&Copy) == S_OK && ILIsEqual(List, Copy));
    ILFree(Copy);
    HOST_CHECK(HasPath(Link.Link, 0, L"C:\\data\\a.txt"));
    HOST_CHECK(Link.File->Save(L"C:\\links\\list.lnk", TRUE) == S_OK);
    HOST_CHECK(Link.File->IsDirty() == S_FALSE);
    /* The same target is no change */
    HOST_CHECK(Link.Link->SetIDList(List) == S_OK);
    HOST_CHECK(Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->SetIDList(NULL) == S_OK);
    HOST_CHECK(Link.File->IsDirty() == S_OK);
    HOST_CHECK(HasPath(Link.Link, 0, L""));
    ILFree(List);
}

static void TestFields()
{
    CHAR SmallA[4];
    HOST_LINK Link;
    INT Index;

    /* A field that was not set is empty, setting the same again is no change */
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !Text[0]);
    HOST_CHECK(Link.Link->GetArguments(Text, MAX_PATH) == S_OK && !Text[0]);
    HOST_CHECK(Link.Link->SetDescription(NULL) == S_OK && Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->SetShowCmd(SW_SHOWNORMAL) == S_OK && Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->SetHotkey(0) == S_OK && Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Data->SetFlags(Flags(Link)) == S_FALSE && Link.File->IsDirty() == S_FALSE);
    HOST_CHECK(Link.Link->SetDescription(L"text") == S_OK && Link.File->IsDirty() == S_OK);
    HOST_CHECK(Link.LinkA->SetDescription("other") == S_OK);
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"other"));
    HOST_CHECK(Link.LinkA->SetArguments("one") == S_OK && Link.LinkA->SetWorkingDirectory("two") == S_OK);
    HOST_CHECK(Link.Link->GetArguments(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"one"));
    HOST_CHECK(Link.Link->GetWorkingDirectory(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"two"));

    /* Every getter ends the string inside the buffer */
    memset(SmallA, 'x', sizeof(SmallA));
    Link.LinkA->GetDescription(SmallA, _countof(SmallA));
    HOST_CHECK(!strcmp(SmallA, "oth"));
    Link.LinkA->SetArguments("arguments");
    memset(SmallA, 'x', sizeof(SmallA));
    Link.LinkA->GetArguments(SmallA, _countof(SmallA));
    HOST_CHECK(!strcmp(SmallA, "arg"));
    Link.LinkA->SetWorkingDirectory("folder");
    memset(SmallA, 'x', sizeof(SmallA));
    Link.LinkA->GetWorkingDirectory(SmallA, _countof(SmallA));
    HOST_CHECK(!strcmp(SmallA, "fol"));
    Link.LinkA->SetIconLocation("C:\\icon.ico", 2);
    memset(SmallA, 'x', sizeof(SmallA));
    Link.LinkA->GetIconLocation(SmallA, _countof(SmallA), &Index);
    HOST_CHECK(!strcmp(SmallA, "C:\\") && Index == 2);
}

static void TestBlocks()
{
    struct { DATABLOCK_HEADER Header; DWORD Value; } Block = { { sizeof(Block), 0xa1234567 }, 77 }, *Copy;
    HOST_LINK Link;

    HOST_CHECK(FAILED(Link.Data->CopyDataBlock(Block.Header.dwSignature, (void **)&Copy)) && !Copy);
    HOST_CHECK(SUCCEEDED(Link.Data->AddDataBlock(&Block)) && Link.File->IsDirty() == S_OK);
    HOST_CHECK(Link.Data->CopyDataBlock(Block.Header.dwSignature, (void **)&Copy) == S_OK && Copy->Value == 77);
    LocalFree(Copy);
    HOST_CHECK(SUCCEEDED(Link.Data->RemoveDataBlock(Block.Header.dwSignature)));
    HOST_CHECK(FAILED(Link.Data->CopyDataBlock(Block.Header.dwSignature, (void **)&Copy)) && !Copy);
}

static void TestFile()
{
    LPOLESTR Name = NULL;
    HOST_LINK Link, Other;

    HOST_CHECK(Link.File->GetCurFile(&Name) == S_FALSE && !Name);
    HOST_CHECK(Link.File->Load(L"C:\\links\\none.lnk", STGM_READ) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    HOST_CHECK(Link.File->GetCurFile(&Name) == S_FALSE && !Name);
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
    HOST_CHECK(Link.File->Save(L"relative.lnk", TRUE) == E_INVALIDARG);
    HostNotifies = 0;
    HOST_CHECK(Link.File->Save(L"C:\\links\\file.lnk", FALSE) == S_OK);
    HOST_CHECK(HostNotifies && HostNotifyEvent == SHCNE_CREATE && !wcscmp(HostNotified, L"C:\\links\\file.lnk"));
    HOST_CHECK(Link.File->GetCurFile(&Name) == S_FALSE);
    HOST_CHECK(Link.File->Save(L"C:\\links\\file.lnk", TRUE) == S_OK && HostNotifyEvent == SHCNE_UPDATEITEM);
    HOST_CHECK(Link.File->GetCurFile(&Name) == S_OK && !wcscmp(Name, L"C:\\links\\file.lnk"));
    CoTaskMemFree(Name);
    HOST_CHECK(Link.Link->SetDescription(L"saved again") == S_OK);
    HOST_CHECK(Link.File->Save((LPCOLESTR)NULL, TRUE) == S_OK);
    HOST_CHECK(Other.File->Load(L"C:\\links\\file.lnk", 0) == S_OK);
    HOST_CHECK(Other.Link->GetDescription(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"saved again"));
    HOST_CHECK(HasPath(Other.Link, 0, L"C:\\data\\a.txt"));

    /* A disk that is full leaves no broken file behind */
    HostMissingError = ERROR_DISK_FULL;
    HOST_CHECK(FAILED(Link.File->Save(L"C:\\links\\full.lnk", TRUE)) && !HostFind(L"C:\\links\\full.lnk"));
    HostMissingError = ERROR_FILE_NOT_FOUND;
    HOST_CHECK(Link.File->GetCurFile(&Name) == S_OK && !wcscmp(Name, L"C:\\links\\file.lnk"));
    CoTaskMemFree(Name);
}

/* A link says how its target is reached from its own folder, or from the file it was given */
static void TestRelativePath()
{
    HOST_LINK Link, Moved;
    HOST_FILE *File;

    HOST_CHECK(Link.Link->SetRelativePath(L"C:\\links\\x.lnk", 1) == E_INVALIDARG);
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
    HOST_CHECK(Link.File->Save(L"C:\\links\\relative.lnk", TRUE) == S_OK);
    File = HostFind(L"C:\\links\\relative.lnk");
    HOST_CHECK(File && ((SHELL_LINK_HEADER *)File->Data)->dwFlags & SLDF_HAS_RELPATH);

    /* Both folders went to another place, the link finds the file there */
    HostAdd(L"C:\\new\\links\\relative.lnk")->Data = File->Data;
    HostFind(L"C:\\new\\links\\relative.lnk")->Size = File->Size;
    File->Data = NULL;
    File->Size = 0;
    HostAdd(L"C:\\new\\data\\a.txt");
    HostRemove(L"C:\\data\\a.txt");
    HOST_CHECK(Moved.File->Load(L"C:\\new\\links\\relative.lnk", STGM_READ) == S_OK);
    HOST_CHECK(Moved.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
    HOST_CHECK(HasPath(Moved.Link, 0, L"C:\\new\\data\\a.txt"));
    HostAdd(L"C:\\data\\a.txt");
}

/* No link leads to another one, unless it says that it wants to. A folder may have any name */
static void TestLinkToLink()
{
    static const struct { PCWSTR Target; BOOL Allowed; HRESULT Result; } Cases[] =
    {
        { L"C:\\links\\chain.lnk", FALSE, E_FAIL },
        { L"C:\\links\\other.lnk", FALSE, E_FAIL },
        { L"C:\\links\\OTHER.LNK", FALSE, E_FAIL },
        { L"C:\\links\\gone.lnk", FALSE, E_FAIL },
        { L"C:\\links\\chain.lnk", TRUE, S_OK },
        { L"C:\\links\\other.lnk", TRUE, S_OK },
        { L"C:\\links\\folder.lnk", FALSE, S_OK },
        { L"C:\\data\\a.txt", FALSE, S_OK },
    };

    HostAdd(L"C:\\links\\chain.lnk");
    HostAdd(L"C:\\links\\other.lnk");
    HostAdd(L"C:\\links\\folder.lnk", FILE_ATTRIBUTE_DIRECTORY);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const PCWSTR Expected = Cases[i].Result == S_OK ? Cases[i].Target : L"";
        CComPtr<IStream> Saved, Stream;
        LPOLESTR Name = NULL;
        HOST_LINK Link, File, Streamed;
        HRESULT hr;

        HOST_CHECK(Link.Link->SetPath(Cases[i].Target) == S_OK);
        if (Cases[i].Allowed)
            HOST_CHECK(Link.Data->SetFlags(Flags(Link) | SLDF_ALLOW_LINK_TO_LINK) == S_OK);
        HOST_CHECK(HasPath(Link.Link, 0, Cases[i].Target));
        HOST_CHECK(SHCreateStreamOnFileW(L"C:\\links\\chain.lnk", STGM_CREATE | STGM_WRITE, &Saved) == S_OK);
        HOST_CHECK(Link.Stream->Save(Saved, TRUE) == S_OK);
        Saved.Release();

        hr = File.File->Load(L"C:\\links\\chain.lnk", STGM_READ);
        HOST_CHECK_MSG(hr == Cases[i].Result, "case %u: file %x", i, (unsigned)hr);
        HOST_CHECK_MSG(HasPath(File.Link, 0, Expected), "case %u: file has a target", i);
        HOST_CHECK(File.File->GetCurFile(&Name) == (Cases[i].Result == S_OK ? S_OK : S_FALSE));
        CoTaskMemFree(Name);
        HOST_CHECK(SHCreateStreamOnFileW(L"C:\\links\\chain.lnk", STGM_READ, &Stream) == S_OK);
        hr = Streamed.Stream->Load(Stream);
        HOST_CHECK_MSG(hr == Cases[i].Result, "case %u: stream %x", i, (unsigned)hr);
        HOST_CHECK_MSG(HasPath(Streamed.Link, 0, Expected), "case %u: stream has a target", i);
    }
}

class TestBag : public HostObject<IPropertyBag>
{
public:
    INT Folder = -1;
    PCWSTR KnownFolder = NULL, Target = NULL;

    STDMETHODIMP Read(LPCOLESTR Name, VARIANT *Value, IErrorLog *Log) override
    {
        const BOOL IsKnown = !wcscmp(Name, L"TargetKnownFolder");
        const PCWSTR String = IsKnown ? KnownFolder : Target;
        PROPVARIANT *Result = (PROPVARIANT *)Value;

        if (!wcscmp(Name, L"TargetSpecialFolder"))
        {
            Result->vt = VT_I4;
            Result->lVal = Folder;
            return Folder >= 0 ? S_OK : E_INVALIDARG;
        }
        Result->vt = VT_BSTR;
        Result->pwszVal = const_cast<PWSTR>(String);
        return String ? S_OK : E_INVALIDARG;
    }
    STDMETHODIMP Write(LPCOLESTR Name, VARIANT *Value) override { return E_NOTIMPL; }
};

static void TestPropertyBag()
{
    CComPtr<IPersistPropertyBag> Persist;
    TestBag Bag;
    HOST_LINK Link;

    HOST_CHECK(Link.Link->QueryInterface(IID_PPV_ARG(IPersistPropertyBag, &Persist)) == S_OK);
    HOST_CHECK(Persist->InitNew() == S_OK);
    HOST_CHECK(Persist->Load(NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Persist->Load(&Bag, NULL) == E_FAIL);
    Bag.Target = L"%Data%\\a.txt";
    HOST_CHECK(Persist->Load(&Bag, NULL) == S_OK && HasPath(Link.Link, 0, L"C:\\data\\a.txt"));
    Bag.Folder = CSIDL_PERSONAL;
    Bag.Target = L"b.txt";
    HOST_CHECK(Persist->Load(&Bag, NULL) == S_OK && HasPath(Link.Link, 0, L"C:\\data\\b.txt"));
    Bag.Folder = -1;
    Bag.KnownFolder = L"{FDD39AD0-238F-46AF-ADB4-6C85480369C7}";
    HOST_CHECK(Persist->Load(&Bag, NULL) == S_OK && HasPath(Link.Link, 0, L"C:\\data\\b.txt"));
    Bag.Target = NULL;
    HOST_CHECK(Persist->Load(&Bag, NULL) == S_OK && HasPath(Link.Link, 0, L"C:\\data"));

    /* The beginning of a path that is too long is not the target, even if there is such a file */
    WCHAR Cut[MAX_PATH] = L"C:\\data\\";
    wcsncpy(Cut + 8, Long, MAX_PATH - 9);
    HostAdd(Cut);
    Bag.Target = Long;
    HOST_CHECK(FAILED(Persist->Load(&Bag, NULL)) && HasPath(Link.Link, 0, L""));
    Bag.KnownFolder = NULL;
    Bag.Target = L"%Long%\\a.txt";
    HOST_CHECK(FAILED(Persist->Load(&Bag, NULL)) && HasPath(Link.Link, 0, L""));
}

/* The link is passed on by value */
static void TestMarshal()
{
    HostStream *Stream = new HostStream;
    CComPtr<IMarshal> Marshal, Unmarshal;
    CComPtr<IShellLinkW> Result;
    LARGE_INTEGER Start = {};
    HOST_LINK Link, Other;
    DWORD Size;
    CLSID ClassId;

    Link.Link->SetPath(L"C:\\data\\a.txt");
    Link.Link->SetArguments(Long + 40000);
    HOST_CHECK(Link.Link->QueryInterface(IID_PPV_ARG(IMarshal, &Marshal)) == S_OK);
    HOST_CHECK(Marshal->GetUnmarshalClass(IID_IShellLinkW, NULL, 0, NULL, 0, &ClassId) == S_OK && ClassId == CLSID_ShellLink);
    HOST_CHECK(Marshal->GetMarshalSizeMax(IID_IShellLinkW, NULL, 0, NULL, 0, &Size) == S_OK);
    HOST_CHECK(Marshal->MarshalInterface(Stream, IID_IShellLinkW, NULL, 0, NULL, 0) == S_OK && Stream->Size <= Size);
    HOST_CHECK(Link.File->IsDirty() == S_OK);
    Stream->Seek(Start, STREAM_SEEK_SET, NULL);
    HOST_CHECK(Other.Link->QueryInterface(IID_PPV_ARG(IMarshal, &Unmarshal)) == S_OK);
    HOST_CHECK(Unmarshal->UnmarshalInterface(Stream, IID_IShellLinkW, (void **)&Result) == S_OK);
    HOST_CHECK(Result && HasPath(Result, 0, L"C:\\data\\a.txt"));
    HOST_CHECK(Result->GetArguments(Text, _countof(Text)) == S_OK && !wcscmp(Text, Long + 40000));
    HOST_CHECK(Marshal->ReleaseMarshalData(Stream) == S_OK);
    Stream->Release();
}

static void TestInstallerPath()
{
    static const PCWSTR Good = L"::{9db1186e-40df-11d1-aa8c-00c04fb67863}:abc123>::";
    static const PCWSTR Bad[] = { L"::{9db1186e-40df-11d1-aa8c-00c04fb67863}", L"::{9db1186e-40df-11d1-aa8c-00c04fb67863}:x", L"::{}:x:" };
    EXP_DARWIN_LINK *Block = NULL;
    HOST_LINK Link;

    for (UINT i = 0; i < _countof(Bad); i++)
    {
        Link.Link->SetPath(Bad[i]);
        HOST_CHECK(!(Flags(Link) & SLDF_HAS_DARWINID));
    }
    HOST_CHECK(Link.Link->SetPath(Good) == S_OK);
    HOST_CHECK(Flags(Link) & SLDF_HAS_DARWINID);
    HOST_CHECK(Link.Data->CopyDataBlock(EXP_DARWIN_ID_SIG, (void **)&Block) == S_OK);
    HOST_CHECK(Block && !wcscmp(Block->szwDarwinID, L"abc123>"));
    LocalFree(Block);
}

int main()
{
    HostReset();
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'a' + i % 26;
    TestSetPath();
    TestGetPath();
    TestList();
    TestFields();
    TestBlocks();
    TestFile();
    TestRelativePath();
    TestLinkToLink();
    TestPropertyBag();
    TestMarshal();
    TestInstallerPath();
    HOST_CHECK(!HostStreams && !HostObjects);
    return HOST_CHECK_DONE();
}
