/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file format of a link: what is written, what is read and what is refused
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

static WCHAR Text[0x10001], Long[0x10001];

static HRESULT LoadBytes(IPersistStream *Link, const void *Data, ULONG Size)
{
    HostStream *Stream = new HostStream;
    HRESULT hr;

    Stream->Put(Data, Size);
    Stream->Position = 0;
    hr = Link->Load(Stream);
    Stream->Release();
    return hr;
}

static HRESULT LoadStream(IPersistStream *Link, HostStream *Stream)
{
    HRESULT hr;

    Stream->Position = 0;
    hr = Link->Load(Stream);
    Stream->Release();
    return hr;
}

static void FillLink(HOST_LINK &Link)
{
    HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
    HOST_CHECK(Link.Link->SetDescription(L"A file") == S_OK);
    HOST_CHECK(Link.Link->SetWorkingDirectory(L"C:\\data") == S_OK);
    HOST_CHECK(Link.Link->SetArguments(L"-x \"two words\"") == S_OK);
    HOST_CHECK(Link.Link->SetIconLocation(L"D:\\some.ico", 3) == S_OK);
    HOST_CHECK(Link.Link->SetHotkey(0x0641) == S_OK);
    HOST_CHECK(Link.Link->SetShowCmd(SW_SHOWMAXIMIZED) == S_OK);
}

static void CheckLink(HOST_LINK &Link)
{
    WORD Hotkey;
    INT Number;

    HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, NULL, 0) == S_OK && !wcscmp(Text, L"C:\\data\\a.txt"));
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"A file"));
    HOST_CHECK(Link.Link->GetWorkingDirectory(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"C:\\data"));
    HOST_CHECK(Link.Link->GetArguments(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"-x \"two words\""));
    HOST_CHECK(Link.Link->GetIconLocation(Text, MAX_PATH, &Number) == S_OK && !wcscmp(Text, L"D:\\some.ico") && Number == 3);
    HOST_CHECK(Link.Link->GetHotkey(&Hotkey) == S_OK && Hotkey == 0x0641);
    HOST_CHECK(Link.Link->GetShowCmd(&Number) == S_OK && Number == SW_SHOWMAXIMIZED);
}

/* Skips the header, the list and the link information. The strings follow */
static ULONG StringsOffset(const HostStream *Stream)
{
    const SHELL_LINK_HEADER *Header = (const SHELL_LINK_HEADER *)Stream->Data;
    ULONG Offset = sizeof(*Header);

    if (Header->dwFlags & SLDF_HAS_ID_LIST)
        Offset += sizeof(USHORT) + *(const USHORT *)(Stream->Data + Offset);
    if (Header->dwFlags & SLDF_HAS_LINK_INFO)
        Offset += *(const DWORD *)(Stream->Data + Offset);
    return Offset;
}

static void CheckString(const HostStream *Stream, ULONG *Offset, PCWSTR Expected)
{
    const USHORT Count = *(const USHORT *)(Stream->Data + *Offset);

    HOST_CHECK(Count == wcslen(Expected));
    HOST_CHECK(!memcmp(Stream->Data + *Offset + sizeof(Count), Expected, wcslen(Expected) * sizeof(WCHAR)));
    *Offset += sizeof(Count) + Count * sizeof(WCHAR);
}

static void TestRoundTrip()
{
    HostStream *Stream = new HostStream;
    const SHELL_LINK_HEADER *Header;
    HOST_LINK First, Second;
    ULARGE_INTEGER Size;
    ULONG Offset;

    FillLink(First);
    CheckLink(First);
    HOST_CHECK(First.Stream->IsDirty() == S_OK);
    HOST_CHECK(First.Stream->GetSizeMax(&Size) == S_OK);
    HOST_CHECK(First.Stream->Save(Stream, TRUE) == S_OK);
    HOST_CHECK(First.Stream->IsDirty() == S_FALSE);
    HOST_CHECK(Size.QuadPart >= Stream->Size);

    Header = (const SHELL_LINK_HEADER *)Stream->Data;
    HOST_CHECK(Header->dwSize == 0x4c && IsEqualCLSID(Header->clsid, CLSID_ShellLink));
    HOST_CHECK(Header->dwFlags == (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO | SLDF_HAS_NAME | SLDF_HAS_WORKINGDIR | SLDF_HAS_ARGS |
                                   SLDF_HAS_ICONLOCATION | SLDF_UNICODE));
    HOST_CHECK(Header->dwFileAttributes == FILE_ATTRIBUTE_ARCHIVE && Header->nFileSizeLow == 0x55);

    /* The count of a string is the number of its characters, there is no terminator */
    Offset = StringsOffset(Stream);
    CheckString(Stream, &Offset, L"A file");
    CheckString(Stream, &Offset, L"C:\\data");
    CheckString(Stream, &Offset, L"-x \"two words\"");
    CheckString(Stream, &Offset, L"D:\\some.ico");
    HOST_CHECK(Offset + sizeof(DWORD) == Stream->Size && !*(const DWORD *)(Stream->Data + Offset));

    HOST_CHECK(LoadBytes(Second.Stream, Stream->Data, Stream->Size) == S_OK);
    HOST_CHECK(Second.Stream->IsDirty() == S_FALSE);
    CheckLink(Second);
    Stream->Release();
}

/* A file that ends early or has a wrong byte is refused or read as far as it goes, and nothing outside it is touched */
static void TestDamage()
{
    static const BYTE Values[] = { 0x00, 0x01, 0x7f, 0x80, 0xff };
    HostStream *Stream = new HostStream;
    HOST_LINK Link;

    wcscpy(HostDrivers, L"Disk \x4e2d");
    FillLink(Link);
    Link.Link->SetPath(L"C:\\data\\\x6587.txt");
    HOST_CHECK(Link.Stream->Save(Stream, TRUE) == S_OK);
    wcscpy(HostDrivers, L"System disk");
    for (ULONG Size = 0; Size < Stream->Size; Size++)
    {
        const HRESULT hr = LoadBytes(Link.Stream, Stream->Data, Size);

        HOST_CHECK(Size ? Size >= 0x4c || FAILED(hr) : hr == S_FALSE);
        Link.Link->GetPath(Text, MAX_PATH, NULL, 0);
        Link.Link->Resolve(NULL, SLR_NO_UI);
    }
    for (ULONG Offset = 0; Offset < Stream->Size; Offset++)
    {
        const BYTE Old = Stream->Data[Offset];

        for (UINT i = 0; i < _countof(Values); i++)
        {
            Stream->Data[Offset] = Values[i];
            /* The numbers of an item list are looked at by the code that reads lists */
            if (Offset < 0x4c || Offset >= 0x4c + sizeof(USHORT) + *(USHORT *)(Stream->Data + 0x4c))
                LoadBytes(Link.Stream, Stream->Data, Stream->Size);
            Link.Link->Resolve(NULL, SLR_NO_UI);
        }
        Stream->Data[Offset] = Old;
    }
    HOST_CHECK(LoadBytes(Link.Stream, Stream->Data, Stream->Size) == S_OK);
    Stream->Release();
}

static void TestHeader()
{
    static const struct { UINT Stored, Shown; } Commands[] =
    {
        { SW_SHOWNORMAL, SW_SHOWNORMAL }, { SW_SHOWMAXIMIZED, SW_SHOWMAXIMIZED }, { SW_SHOWMINNOACTIVE, SW_SHOWMINNOACTIVE },
        { SW_HIDE, SW_SHOWNORMAL }, { SW_SHOWMINIMIZED, SW_SHOWNORMAL }, { SW_SHOW, SW_SHOWNORMAL }, { 0x12345, SW_SHOWNORMAL },
    };
    HostStream *Stream;
    HOST_LINK Link;
    BYTE Bytes[0x50] = { 0x4c };
    INT Command;

    HOST_CHECK(Link.Stream->Load((IStream *)NULL) == STG_E_INVALIDPOINTER);
    HOST_CHECK(LoadBytes(Link.Stream, Bytes, 0) == S_FALSE);
    Stream = new HostStream;
    HostPutFile(L"C:\\links\\empty.lnk", Stream);
    Stream->Release();
    HOST_CHECK(Link.File->Load(L"C:\\links\\empty.lnk", STGM_READ) == S_OK);
    HOST_CHECK(Link.Stream->IsDirty() == S_FALSE);
    HOST_CHECK(FAILED(LoadBytes(Link.Stream, Bytes, 3)));
    HOST_CHECK(FAILED(LoadBytes(Link.Stream, Bytes, sizeof(Bytes))));
    Bytes[0] = 0x50;
    CopyMemory(Bytes + 4, &CLSID_ShellLink, sizeof(CLSID));
    HOST_CHECK(FAILED(LoadBytes(Link.Stream, Bytes, sizeof(Bytes))));
    Bytes[0] = 0x4c;
    HOST_CHECK(LoadBytes(Link.Stream, Bytes, sizeof(Bytes)) == S_OK);

    for (UINT i = 0; i < _countof(Commands); i++)
    {
        Stream = new HostStream;
        HostPutHeader(Stream, SLDF_UNICODE, Commands[i].Stored);
        Stream->PutLong(0);
        HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
        HOST_CHECK(Link.Link->GetShowCmd(&Command) == S_OK && Command == (INT)Commands[i].Shown);
    }

    /* A failure leaves nothing of the link before */
    HOST_CHECK(Link.Link->SetDescription(L"old") == S_OK);
    Stream = new HostStream;
    HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_NAME | SLDF_HAS_ARGS);
    HostPutString(Stream, L"new");
    HostPutString(Stream, L"args");
    Stream->Position = 0;
    Stream->ReadBudget = Stream->Size - 4;
    HOST_CHECK(FAILED(Link.Stream->Load(Stream)));
    Stream->Release();
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !Text[0]);
}

static void TestStrings()
{
    HostStream *Stream = new HostStream;
    HOST_LINK Link;
    INT Index;

    /* The strings but the arguments end after 260 characters, and the next one starts where the file has it */
    HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_NAME | SLDF_HAS_WORKINGDIR | SLDF_HAS_ARGS | SLDF_HAS_ICONLOCATION);
    HostPutString(Stream, Long, 1000);
    HostPutString(Stream, L"C:\\data");
    HostPutString(Stream, Long, 40000);
    HostPutString(Stream, L"icon");
    Stream->PutLong(0);
    HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
    HOST_CHECK(Link.Link->GetDescription(Text, _countof(Text)) == S_OK && wcslen(Text) == MAX_PATH);
    HOST_CHECK(Link.Link->GetWorkingDirectory(Text, _countof(Text)) == S_OK && !wcscmp(Text, L"C:\\data"));
    HOST_CHECK(Link.Link->GetArguments(Text, _countof(Text)) == S_OK && wcslen(Text) == 40000);
    HOST_CHECK(Link.Link->GetIconLocation(Text, _countof(Text), &Index) == S_OK && !wcscmp(Text, L"icon"));

    /* Without the flag the strings have one byte for a character. A terminator in the count does no harm */
    Stream = new HostStream;
    HostPutHeader(Stream, SLDF_HAS_NAME | SLDF_HAS_ARGS);
    Stream->PutWord(4);
    Stream->Put("Name", 4);
    Stream->PutWord(5);
    Stream->Put("args", 5);
    Stream->PutLong(0);
    HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"Name"));
    HOST_CHECK(Link.Link->GetArguments(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"args"));

    /* A string that does not fit into its count is not saved cut off */
    Stream = new HostStream;
    HOST_CHECK(Link.Link->SetArguments(Long) == S_OK);
    HOST_CHECK(FAILED(Link.Stream->Save(Stream, TRUE)));
    Stream->Release();
    Stream = new HostStream;
    HOST_CHECK(Link.Link->SetArguments(Long + 1) == S_OK);
    HOST_CHECK(Link.Stream->Save(Stream, TRUE) == S_OK);
    HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
    HOST_CHECK(Link.Link->GetArguments(Text, _countof(Text)) == S_OK && !wcscmp(Text, Long + 1));
}

/* The link information names the target when there is no item list */
static void CheckLocation(const void *Data, ULONG Size, PCWSTR Expected)
{
    HostStream *Stream = new HostStream;
    HOST_LINK Link;

    HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_LINK_INFO | SLDF_HAS_NAME);
    Stream->Put(Data, Size);
    HostPutString(Stream, L"behind");
    Stream->PutLong(0);
    HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
    HOST_CHECK(Link.Link->GetDescription(Text, MAX_PATH) == S_OK && !wcscmp(Text, L"behind"));
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
    Link.Link->GetPath(Text, MAX_PATH, NULL, 0);
    HOST_CHECK(!wcscmp(Text, Expected));
}

static void TestLocation()
{
    struct
    {
        SHELL_LINK_INFOA Info;
        SHELL_LINK_INFO_VOLUME_IDA Volume;
        CHAR Label[4], Base[20], Suffix[8];
    } Local = {};
    struct
    {
        SHELL_LINK_INFOW Info;
        CHAR Base[4];
        WCHAR WideBase[12], WideSuffix[8];
    } Wide = {};
    struct
    {
        SHELL_LINK_INFOA Info;
        SHELL_LINK_INFO_CNR_LINKA Link;
        CHAR Share[16], Suffix[8];
    } Network = {};
    DWORD Nothing = 0;

    Local.Info.cbSize = sizeof(Local);
    Local.Info.cbHeaderSize = sizeof(Local.Info);
    Local.Info.dwFlags = SLI_VALID_LOCAL;
    Local.Info.cbVolumeIDOffset = (DWORD)offsetof(decltype(Local), Volume);
    Local.Info.cbLocalBasePathOffset = (DWORD)offsetof(decltype(Local), Base);
    Local.Info.cbCommonPathSuffixOffset = (DWORD)offsetof(decltype(Local), Suffix);
    Local.Volume.cbSize = sizeof(Local.Volume) + sizeof(Local.Label);
    Local.Volume.cbVolumeLabelOffset = sizeof(Local.Volume);
    strcpy(Local.Base, "C:\\data\\a.txt");
    CheckLocation(&Local, sizeof(Local), L"C:\\data\\a.txt");

    /* The two parts make the path */
    strcpy(Local.Base, "C:\\data");
    strcpy(Local.Suffix, "b.txt");
    CheckLocation(&Local, sizeof(Local), L"C:\\data\\b.txt");

    Wide.Info.cbSize = sizeof(Wide);
    Wide.Info.cbHeaderSize = sizeof(Wide.Info);
    Wide.Info.dwFlags = SLI_VALID_LOCAL;
    Wide.Info.cbLocalBasePathOffset = (DWORD)offsetof(decltype(Wide), Base);
    Wide.Info.cbLocalBasePathUnicodeOffset = (DWORD)offsetof(decltype(Wide), WideBase);
    Wide.Info.cbCommonPathSuffixUnicodeOffset = (DWORD)offsetof(decltype(Wide), WideSuffix);
    strcpy(Wide.Base, "?");
    wcscpy(Wide.WideBase, L"C:\\data\\");
    wcscpy(Wide.WideSuffix, L"a.txt");
    CheckLocation(&Wide, sizeof(Wide), L"C:\\data\\a.txt");

    HostAdd(L"\\\\server\\share\\c.txt");
    Network.Info.cbSize = sizeof(Network);
    Network.Info.cbHeaderSize = sizeof(Network.Info);
    Network.Info.dwFlags = SLI_VALID_NETWORK;
    Network.Info.cbCommonNetworkRelativeLinkOffset = (DWORD)offsetof(decltype(Network), Link);
    Network.Info.cbCommonPathSuffixOffset = (DWORD)offsetof(decltype(Network), Suffix);
    Network.Link.cbSize = sizeof(Network.Link) + sizeof(Network.Share);
    Network.Link.cbNetNameOffset = sizeof(Network.Link);
    strcpy(Network.Share, "\\\\server\\share");
    strcpy(Network.Suffix, "c.txt");
    CheckLocation(&Network, sizeof(Network), L"\\\\server\\share\\c.txt");

    /* A size that does not hold the header, or none at all, is no information and no failure */
    CheckLocation(&Nothing, sizeof(Nothing), L"");
    Local.Info.cbLocalBasePathOffset = 0x7fffffff;
    CheckLocation(&Local, sizeof(Local), L"");
}

/* What is written for a target can be read again, whatever its characters are */
static void CheckWrittenLocation(PCWSTR Path)
{
    HostStream *Stream = new HostStream;
    HOST_LINK First, Second;
    SHELL_LINK_HEADER *Header;
    ULONG ListSize;

    HostAdd(Path);
    HOST_CHECK(First.Link->SetPath(Path) == S_OK);
    HOST_CHECK(First.Stream->Save(Stream, TRUE) == S_OK);

    /* Without its list the link has only the information */
    Header = (SHELL_LINK_HEADER *)Stream->Data;
    HOST_CHECK((Header->dwFlags & (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO)) == (SLDF_HAS_ID_LIST | SLDF_HAS_LINK_INFO));
    ListSize = sizeof(USHORT) + *(USHORT *)(Header + 1);
    Header->dwFlags &= ~SLDF_HAS_ID_LIST;
    memmove(Header + 1, (BYTE *)(Header + 1) + ListSize, Stream->Size - sizeof(*Header) - ListSize);
    Stream->Size -= ListSize;
    HOST_CHECK(LoadStream(Second.Stream, Stream) == S_OK);
    HOST_CHECK(Second.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
    HOST_CHECK(Second.Link->GetPath(Text, MAX_PATH, NULL, 0) == S_OK && !wcscmp(Text, Path));
}

/* The list is moved to where the folder is now, and the block with the offset into the old list is gone then */
static void TestSpecialFolder()
{
    EXP_SPECIAL_FOLDER Block = { sizeof(Block), EXP_SPECIAL_FOLDER_SIG, CSIDL_PERSONAL };
    PIDLIST_ABSOLUTE Folder = HostList(L"D:\\old");
    void *Copy = NULL;

    for (UINT Wrong = 0; Wrong < 2; Wrong++)
    {
        HostStream *Stream = new HostStream;
        HOST_LINK Link;

        Block.cbOffset = HostListSize(Folder) - sizeof(USHORT) + Wrong;
        HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_ID_LIST);
        HostPutList(Stream, L"D:\\old\\a.txt");
        Stream->Put(&Block, sizeof(Block));
        Stream->PutLong(0);
        HOST_CHECK(LoadStream(Link.Stream, Stream) == S_OK);
        HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, NULL, 0) == S_OK);
        HOST_CHECK(!wcscmp(Text, Wrong ? L"D:\\old\\a.txt" : L"C:\\data\\a.txt"));

        /* A new target has nothing to do with the folder */
        HOST_CHECK(Link.Link->SetPath(L"C:\\Windows\\System32\\cmd.exe") == S_OK);
        HOST_CHECK(FAILED(Link.Data->CopyDataBlock(EXP_SPECIAL_FOLDER_SIG, &Copy)));
        LocalFree(Copy);
    }
    ILFree(Folder);
}

static void TestFullDisk()
{
    HOST_LINK Link;
    ULARGE_INTEGER Size;

    FillLink(Link);
    HOST_CHECK(Link.Stream->GetSizeMax(&Size) == S_OK);
    for (ULONG Budget = 0; Budget < 250; Budget += 7)
    {
        HostStream *Stream = new HostStream;

        Stream->WriteBudget = Budget;
        HOST_CHECK(FAILED(Link.Stream->Save(Stream, TRUE)));
        HOST_CHECK(Link.Stream->IsDirty() == S_OK);
        Stream->Release();
    }
}

int main()
{
    WCHAR Path[MAX_PATH] = L"C:\\";

    HostReset();
    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'a' + i % 26;
    TestRoundTrip();
    TestHeader();
    TestStrings();
    TestLocation();
    CheckWrittenLocation(L"C:\\data\\a.txt");
    CheckWrittenLocation(L"C:\\data\\\x6587.txt");
    CheckWrittenLocation(L"\\\\server\\share\\folder\\c.txt");
    CheckWrittenLocation(L"\\\\server\\share\\\x6587.txt");
    wcsncpy(Path + 3, Long, MAX_PATH - 4);
    CheckWrittenLocation(Path);
    wcscpy(HostDrivers, L"A label that is longer than twelve");
    CheckWrittenLocation(L"C:\\data\\b.txt");
    TestSpecialFolder();
    TestFullDisk();
    HostReset();
    TestDamage();
    HOST_CHECK(!HostStreams);
    return HOST_CHECK_DONE();
}
