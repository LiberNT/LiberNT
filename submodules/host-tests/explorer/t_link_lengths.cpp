/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the lengths a shortcut file states stay inside the buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../shelllink/shelllinkworld.h"

static WCHAR Text[0x10001], Name[0x10001];

static PCWSTR LongName(size_t Count)
{
    for (size_t i = 0; i < Count; i++)
        Name[i] = L'a';
    Name[Count] = UNICODE_NULL;
    return Name;
}

/* Loads a shortcut with these strings from its file and looks for the target. The folder is that many characters long */
static void CheckLink(PCWSTR Relative, size_t FolderCount, PCWSTR Expected)
{
    HostStream *Stream = new HostStream;
    HOST_LINK Link;

    HostPutHeader(Stream, SLDF_UNICODE | SLDF_HAS_RELPATH | (FolderCount ? SLDF_HAS_WORKINGDIR : 0));
    HostPutString(Stream, Relative);
    if (FolderCount)
        HostPutString(Stream, LongName(FolderCount));
    Stream->PutLong(0);
    HostPutFile(L"C:\\links\\test.lnk", Stream);
    Stream->Release();
    HOST_CHECK(Link.File->Load(L"C:\\links\\test.lnk", STGM_READ) == S_OK);
    HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
    HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, NULL, 0) == (*Expected ? S_OK : S_FALSE));
    HOST_CHECK(!wcscmp(Text, Expected));
}

static void CheckRelative()
{
    static const size_t Counts[] = { 519, 520, 521, 600, 5000, 65535 };

    for (size_t i = 0; i < _countof(Counts); i++)
        CheckLink(LongName(Counts[i]), 0, L"");
}

static void CheckFolder()
{
    static const size_t Counts[] = { 258, 259, 260, 300, 519, 520, 5000 };

    HostAdd(L"C:\\links\\app.exe");
    for (size_t i = 0; i < _countof(Counts); i++)
    {
        HOST_LINK Link;

        CheckLink(LongName(300), Counts[i], L"");
        CheckLink(L"app.exe", Counts[i], L"C:\\links\\app.exe");

        /* The name of the shortcut itself is that long */
        Link.Link->SetRelativePath(LongName(Counts[i]), 0);
        HOST_CHECK(Link.Link->Resolve(NULL, SLR_NO_UI) == S_OK);
        HOST_CHECK(Link.Link->GetPath(Text, MAX_PATH, NULL, 0) == S_FALSE && !Text[0]);
    }
}

static void CheckString()
{
    static const USHORT Counts[] = { 0, 1, 0x7fff, 0x8000, 0xffff };
    static const USHORT Next = 0x1234;

    for (size_t i = 0; i < _countof(Counts); i++)
    {
        HostStream *Stream = new HostStream, *Short = new HostStream;
        PWSTR String = NULL;
        USHORT After = 0;

        HostPutString(Stream, LongName(Counts[i]));
        Stream->PutWord(Next);
        Stream->Position = 0;
        HOST_CHECK(LinkReadString(Stream, TRUE, 0, &String) == S_OK);
        HOST_CHECK(String && !wcscmp(String, Name));
        HOST_CHECK(Stream->Read(&After, sizeof(After), NULL) == S_OK && After == Next);
        CoTaskMemFree(String);

        /* With a limit the rest of the string is passed over */
        Stream->Position = 0;
        HOST_CHECK(LinkReadString(Stream, TRUE, MAX_PATH, &String) == S_OK);
        HOST_CHECK(String && wcslen(String) == min(Counts[i], MAX_PATH));
        HOST_CHECK(Stream->Read(&After, sizeof(After), NULL) == S_OK && After == Next);
        CoTaskMemFree(String);

        /* A string that the end of the file cuts is read as far as it goes */
        if (Counts[i])
        {
            Short->PutWord(Counts[i]);
            Short->Put(Name, (Counts[i] - 1) * sizeof(WCHAR));
            Short->Position = 0;
            HOST_CHECK(SUCCEEDED(LinkReadString(Short, TRUE, 0, &String)));
            HOST_CHECK(String && wcslen(String) == Counts[i] - 1u);
            CoTaskMemFree(String);
        }
        Stream->Release();
        Short->Release();
    }
}

static void PutLocation(HostStream *Stream, DWORD VolumeOffset, DWORD PathOffset, PCSTR Label, size_t LabelSize,
                        PCSTR Path, size_t PathSize)
{
    SHELL_LINK_INFO_VOLUME_IDA Volume = {};
    SHELL_LINK_INFOA Info = {};

    Volume.cbSize = (DWORD)(sizeof(Volume) + LabelSize);
    Volume.dwDriveType = DRIVE_FIXED;
    Volume.nDriveSerialNumber = 0x11223344;
    Volume.cbVolumeLabelOffset = sizeof(Volume);
    Info.cbSize = (DWORD)(sizeof(Info) + sizeof(Volume) + LabelSize + PathSize);
    Info.cbHeaderSize = sizeof(Info);
    Info.dwFlags = SLI_VALID_LOCAL;
    Info.cbVolumeIDOffset = VolumeOffset;
    Info.cbLocalBasePathOffset = PathOffset;
    Stream->Put(&Info, sizeof(Info));
    Stream->Put(&Volume, sizeof(Volume));
    Stream->Put(Label, (ULONG)LabelSize);
    Stream->Put(Path, (ULONG)PathSize);
}

static HRESULT ReadLocation(LINK_LOCATION *Place, DWORD VolumeOffset, DWORD PathOffset, PCSTR Label, size_t LabelSize,
                            PCSTR Path, size_t PathSize)
{
    HostStream *Stream = new HostStream;
    HRESULT hr;

    PutLocation(Stream, VolumeOffset, PathOffset, Label, LabelSize, Path, PathSize);
    Stream->Position = 0;
    hr = LinkReadLocation(Stream, Place);
    Stream->Release();
    return hr;
}

static BOOL HasPath(const LINK_LOCATION *Place, PCWSTR Expected)
{
    return Expected ? Place->Path && !wcscmp(Place->Path, Expected) : !Place->Path;
}

/* A label has no terminator here, and one that does not fit is none */
static void CheckLabel()
{
    static const size_t Counts[] = { 11, 12, 13, 28, MAX_PATH - 1, MAX_PATH, MAX_PATH + 1, 5000 };
    static CHAR Label[5000];

    memset(Label, 'l', sizeof(Label));
    for (size_t i = 0; i < _countof(Counts); i++)
    {
        LINK_LOCATION Place;

        HOST_CHECK(ReadLocation(&Place, sizeof(SHELL_LINK_INFOA), 0, Label, Counts[i], "", 0) == S_OK);
        HOST_CHECK(wcslen(Place.Label) == (Counts[i] < _countof(Place.Label) ? Counts[i] : 0));
        HOST_CHECK(Place.SerialNumber == 0x11223344);
        HOST_CHECK(HasPath(&Place, NULL));
    }
}

static void CheckVolume()
{
    static const DWORD Offsets[] = { 0xfffffff0, 0xfffffff8, 0xffffffff, 0x80000000, 45, 1000 };

    for (size_t i = 0; i < _countof(Offsets); i++)
    {
        LINK_LOCATION Place;

        HOST_CHECK(ReadLocation(&Place, Offsets[i], Offsets[i], "", 1, "C:\\a.exe", 8) == S_OK);
        HOST_CHECK(!Place.SerialNumber);
        HOST_CHECK(HasPath(&Place, Offsets[i] == 45 ? L"C:\\a.exe" : NULL));
    }
}

/* The strings of a block have no terminator, and a block that is too small is not used */
static void CheckBlocks()
{
    static const struct { DWORD Signature, Flag; } Kinds[] =
    {
        { EXP_SZ_LINK_SIG, SLDF_HAS_EXP_SZ }, { EXP_SZ_ICON_SIG, SLDF_HAS_EXP_ICON_SZ }, { EXP_DARWIN_ID_SIG, SLDF_HAS_DARWINID },
    };

    for (UINT Case = 0; Case < 3 * _countof(Kinds); Case++)
    {
        const UINT Kind = Case / 3, Shape = Case % 3;
        HostStream *Stream = new HostStream;
        WCHAR Path[MAX_PATH] = L"";
        EXP_SZ_LINK Block;
        HOST_LINK Link;

        memset(&Block, 0x41, sizeof(Block));
        Block.cbSize = sizeof(Block) - (Shape == 1);
        Block.dwSignature = Kinds[Kind].Signature;
        if (Shape == 2)
            Block.szwTarget[0] = UNICODE_NULL;
        HostPutHeader(Stream, SLDF_UNICODE | Kinds[Kind].Flag);
        Stream->Put(&Block, Block.cbSize);
        Stream->PutLong(0);
        Stream->Position = 0;
        HOST_CHECK(Link.Stream->Load(Stream) == S_OK);
        Stream->Release();
        HOST_CHECK(static_cast<CShellLink *>((IShellLinkW *)Link.Link)->GetPathBlock(Kinds[Kind].Signature, Kinds[Kind].Flag,
                                                                                     FALSE, Path) == (Shape != 1));
        HOST_CHECK(wcslen(Path) == (Shape == 1 ? 0 : MAX_PATH - 1));
        HOST_CHECK(Path[0] == (Shape == 0 ? 0x4141 : Shape == 1 ? 0 : 0x41));
    }
}

static void CheckValid()
{
    HostStream *Tiny = new HostStream;
    LINK_LOCATION Place;

    HOST_CHECK(ReadLocation(&Place, sizeof(SHELL_LINK_INFOA), sizeof(SHELL_LINK_INFOA) + sizeof(SHELL_LINK_INFO_VOLUME_IDA) + 5,
                            "DISK", 5, "C:\\a.exe", 9) == S_OK);
    HOST_CHECK(!wcscmp(Place.Label, L"DISK"));
    HOST_CHECK(Place.DriveType == DRIVE_FIXED && Place.SerialNumber == 0x11223344);
    HOST_CHECK(HasPath(&Place, L"C:\\a.exe"));

    /* A size that does not hold the header is no information */
    Tiny->PutLong(8);
    Tiny->PutLong(8);
    Tiny->Position = 0;
    HOST_CHECK(LinkReadLocation(Tiny, &Place) == S_OK);
    HOST_CHECK(HasPath(&Place, NULL) && !Place.SerialNumber && !Place.Label[0]);
    Tiny->Release();

    HostAdd(L"C:\\links\\sub", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\links\\sub\\app.exe");
    CheckLink(L"sub\\app.exe", 0, L"C:\\links\\sub\\app.exe");
    CheckLink(L"sub\\app.exe", 7, L"C:\\links\\sub\\app.exe");
}

/* A whole shortcut file with a location and a relative path, cut at every length. Only the string may be cut */
static void CheckLoad()
{
    static const WCHAR Relative[] = L"sub\\app.exe";
    HostStream *Full = new HostStream;
    ULONG Location, Kept;

    HostPutHeader(Full, SLDF_HAS_LINK_INFO | SLDF_HAS_RELPATH | SLDF_UNICODE);
    PutLocation(Full, sizeof(SHELL_LINK_INFOA), sizeof(SHELL_LINK_INFOA) + sizeof(SHELL_LINK_INFO_VOLUME_IDA) + 5, "DISK", 5,
                "C:\\a.exe", 9);
    Location = Full->Size;
    HostPutString(Full, Relative);

    for (ULONG Size = 0; Size <= Full->Size; Size++)
    {
        HostStream *Stream = new HostStream;
        HOST_LINK Link;
        const CShellLink *Object = static_cast<CShellLink *>((IShellLinkW *)Link.Link);
        PCWSTR Read;

        Stream->Put(Full->Data, Size);
        Stream->Position = 0;
        /* A file without contents is an empty link */
        HOST_CHECK(Link.Stream->Load(Stream) == (Size >= Location ? S_OK : Size ? E_FAIL : S_FALSE));
        Stream->Release();
        HOST_CHECK(HasPath(&Object->m_Location, Size >= Location ? L"C:\\a.exe" : NULL));
        HOST_CHECK(!wcscmp(Object->m_Location.Label, Size >= Location ? L"DISK" : L""));
        Read = Object->m_RelativePath;
        /* The low byte of a character of this path is the whole character */
        Kept = Size < Location + sizeof(USHORT) ? 0 : (Size - Location - sizeof(USHORT) + 1) / sizeof(WCHAR);
        HOST_CHECK(Size < Location ? !Read : Read && wcslen(Read) == Kept && !wcsncmp(Read, Relative, Kept));
    }
    Full->Release();
}

int main(int argc, char **argv)
{
    static const struct { PCSTR Name; void (*Check)(); } Cases[] =
    {
        { "relative", CheckRelative }, { "folder", CheckFolder }, { "string", CheckString }, { "label", CheckLabel },
        { "volume", CheckVolume }, { "blocks", CheckBlocks }, { "valid", CheckValid }, { "load", CheckLoad },
    };

    for (size_t i = 0; i < _countof(Cases); i++)
    {
        if (argc < 2 || !strcmp(argv[1], Cases[i].Name))
        {
            HostReset();
            Cases[i].Check();
        }
    }
    HOST_CHECK(!HostStreams);
    return HOST_CHECK_DONE();
}
