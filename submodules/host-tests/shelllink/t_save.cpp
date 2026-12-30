/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a saved link holds, how large it says it is, and what a save that fails leaves behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelllinkworld.h"

static const PROPERTYKEY ArgumentsKey =
    { { 0x436f2667, 0x14e2, 0x4feb, { 0xb3, 0x0a, 0x14, 0x6c, 0x53, 0xb5, 0xb6, 0x74 } }, 100 };
static WCHAR Long[140001];

/* The parts of a link in the order of the file. A string that is not there is NULL */
struct SAVED_LINK
{
    DWORD Flags = 0;
    const BYTE *Location = NULL;
    const BYTE *Strings[5] = {};
    ULONG Size = 0;

    SAVED_LINK(const BYTE *Data, ULONG DataSize)
    {
        static const DWORD Parts[] = { SLDF_HAS_NAME, SLDF_HAS_RELPATH, SLDF_HAS_WORKINGDIR, SLDF_HAS_ARGS, SLDF_HAS_ICONLOCATION };

        if (!Data || DataSize < sizeof(SHELL_LINK_HEADER))
            return;
        Flags = ((const SHELL_LINK_HEADER *)Data)->dwFlags;
        Size = sizeof(SHELL_LINK_HEADER);
        if (Flags & SLDF_HAS_ID_LIST)
            Size += sizeof(USHORT) + *(const USHORT *)(Data + Size);
        if (Flags & SLDF_HAS_LINK_INFO)
        {
            Location = Data + Size;
            Size += *(const DWORD *)Location;
        }
        for (UINT i = 0; i < _countof(Parts); i++)
        {
            if (!(Flags & Parts[i]))
                continue;
            Strings[i] = Data + Size;
            Size += sizeof(USHORT) + Count(i) * sizeof(WCHAR);
        }
    }
    UINT Count(UINT Index) const { return Strings[Index] ? *(const USHORT *)Strings[Index] : 0; }
    BOOL Is(UINT Index, PCWSTR Text) const
    {
        return Strings[Index] && Count(Index) == wcslen(Text) &&
               !memcmp(Strings[Index] + sizeof(USHORT), Text, Count(Index) * sizeof(WCHAR));
    }
};

#define RELATIVE_PATH 1
#define ARGUMENTS 3
#define ICON_LOCATION 4

static SAVED_LINK SavedFile(PCWSTR Path)
{
    const HOST_FILE *File = HostFind(Path);

    return SAVED_LINK(File ? File->Data : NULL, File ? File->Size : 0);
}

/* A link that knows its target by a relative path only does not lose it before another one is known */
static void TestRelativePath()
{
    static struct { PCWSTR Target; BYTE Virtual; PCWSTR Expected; } const Cases[] =
    {
        { NULL, FALSE, L"..\\data\\gone.txt" },
        { L"C:\\data\\a.txt", FALSE, L"..\\data\\a.txt" },
        { L"D:\\other.txt", FALSE, NULL },
        { NULL, TRUE, L"..\\data\\gone.txt" },
    };

    HostAdd(L"D:\\other.txt");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        for (UINT Copy = 0; Copy < 2; Copy++)
        {
            const PCWSTR Name = Copy ? L"C:\\links\\copy.lnk" : L"C:\\links\\r.lnk";
            HostStream *Stream = new HostStream;
            HOST_LINK Link;

            HostPutHeader(Stream, SLDF_HAS_RELPATH | SLDF_UNICODE);
            HostPutString(Stream, L"..\\data\\gone.txt");
            Stream->PutLong(0);
            HostPutFile(L"C:\\links\\r.lnk", Stream);
            Stream->Release();
            HOST_CHECK(Link.File->Load(L"C:\\links\\r.lnk", STGM_READWRITE) == S_OK);
            HOST_CHECK(Link.Link->SetDescription(L"changed") == S_OK);
            if (Cases[i].Target)
                HOST_CHECK(Link.Link->SetPath(Cases[i].Target) == S_OK);
            if (Cases[i].Virtual)
            {
                PIDLIST_ABSOLUTE List = HostAppend(NULL, HOST_VIRTUAL, L"computer", 8);

                HOST_CHECK(Link.Link->SetIDList(List) == S_OK);
                ILFree(List);
            }
            HOST_CHECK(Link.File->Save(Copy ? Name : NULL, !Copy) == S_OK);

            const SAVED_LINK Saved = SavedFile(Name);
            if (Cases[i].Expected)
                HOST_CHECK_MSG(Saved.Is(RELATIVE_PATH, Cases[i].Expected), "case %u, copy %u, flags %x", i, Copy, Saved.Flags);
            else
                HOST_CHECK_MSG(!(Saved.Flags & SLDF_HAS_RELPATH), "case %u, copy %u, flags %x", i, Copy, Saved.Flags);
        }
    }
}

/* What is written fits into the size that was promised, whether the relative path is new or not */
static void TestSizes()
{
    static const PCWSTR Sources[] = { NULL, L"C:\\links\\x.lnk", L"C:\\links\\deep\\deeper\\deepest\\x.lnk" };

    for (UINT i = 0; i < _countof(Sources); i++)
    {
        HostStream *Saved = new HostStream, *Marshaled = new HostStream;
        CComPtr<IMarshal> Marshal;
        ULARGE_INTEGER Maximum = {};
        DWORD MarshalMaximum = 0;
        HOST_LINK Link;

        HOST_CHECK(Link.Link->SetPath(L"C:\\data\\a.txt") == S_OK);
        HOST_CHECK(Link.Link->SetRelativePath(Sources[i], 0) == S_OK);
        HOST_CHECK(Link.Stream->GetSizeMax(&Maximum) == S_OK);
        HOST_CHECK(Link.Link->QueryInterface(IID_PPV_ARG(IMarshal, &Marshal)) == S_OK);
        HOST_CHECK(Marshal->GetMarshalSizeMax(IID_IShellLinkW, Link.Link, 0, NULL, 0, &MarshalMaximum) == S_OK);
        HOST_CHECK(Marshal->MarshalInterface(Marshaled, IID_IShellLinkW, Link.Link, 0, NULL, 0) == S_OK);
        HOST_CHECK(Link.Stream->Save(Saved, FALSE) == S_OK);
        HOST_CHECK_MSG(Saved->Size <= Maximum.QuadPart, "%u: saved %u of at most %u", i, Saved->Size, Maximum.LowPart);
        HOST_CHECK_MSG(Marshaled->Size <= MarshalMaximum, "%u: passed on %u of at most %u", i, Marshaled->Size, MarshalMaximum);
        Saved->Release();
        Marshaled->Release();
    }
}

/* The count of a string has 16 bits. Longer arguments lose characters, the link stays a good one */
static void TestLongArguments()
{
    static const UINT Counts[] = { 0xfffe, 0xffff, 0x10000, 0x10001, 70000, 0x20005 };

    for (UINT i = 0; i < _countof(Counts); i++)
    {
        PROPVARIANT Value;
        CComPtr<IPropertyStore> Store;
        HOST_LINK Link, Again;
        WCHAR Icon[MAX_PATH] = L"";
        INT Index = 0;

        HOST_CHECK(Link.Link->SetDescription(L"kept") == S_OK);
        HOST_CHECK(Link.File->Save(L"C:\\links\\long.lnk", TRUE) == S_OK);
        Long[Counts[i]] = 0;
        HOST_CHECK(Link.Link->SetArguments(Long) == S_OK);
        HOST_CHECK(Link.Link->SetIconLocation(L"C:\\some.ico", 3) == S_OK);
        const HRESULT hr = Link.File->Save((LPCOLESTR)NULL, TRUE);
        Long[Counts[i]] = L'x';
        HOST_CHECK_MSG(hr == S_OK, "%u characters: save %x", Counts[i], (unsigned)hr);
        HOST_CHECK_MSG(HostFind(L"C:\\links\\long.lnk") != NULL, "%u characters: the link file is gone", Counts[i]);

        const SAVED_LINK Saved = SavedFile(L"C:\\links\\long.lnk");
        HOST_CHECK(Saved.Count(ARGUMENTS) == (Counts[i] & 0xffff) && Saved.Is(ICON_LOCATION, L"C:\\some.ico"));
        if (FAILED(Again.File->Load(L"C:\\links\\long.lnk", STGM_READ)))
        {
            HOST_CHECK(!"the link does not load");
            continue;
        }
        HOST_CHECK(Again.Link->GetIconLocation(Icon, _countof(Icon), &Index) == S_OK && !wcscmp(Icon, L"C:\\some.ico"));
        HOST_CHECK(Again.Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store)) == S_OK);
        HOST_CHECK(Store->GetValue(ArgumentsKey, &Value) == S_OK);
        HOST_CHECK(Value.vt == VT_LPWSTR ? wcslen(Value.pwszVal) == (Counts[i] & 0xffff) : !(Counts[i] & 0xffff));
        PropVariantClear(&Value);
    }
}

/* No link leads to another one: it becomes a copy of that link, or it is not saved */
static void TestLinkToLink()
{
    static const struct { PCWSTR Target, Name; HRESULT Result; PCWSTR Written; } Cases[] =
    {
        { L"C:\\links\\program.lnk", L"C:\\links\\new.lnk", S_OK },
        { L"C:\\links\\PROGRAM.LNK", L"C:\\links\\old.lnk", S_OK },
        { L"C:\\links\\program.lnk", L"C:\\links\\new.txt", S_OK, L"C:\\links\\new.lnk" },
        { L"C:\\links\\program.lnk", L"C:\\links\\old.txt", S_OK, L"C:\\links\\old.lnk" },
        { L"C:\\links\\program.lnk", L"C:\\links\\new", S_OK, L"C:\\links\\new.lnk" },
        { L"C:\\links\\gone.lnk", L"C:\\links\\new.lnk", E_FAIL },
        { L"C:\\links\\gone.lnk", L"C:\\links\\old.lnk", E_FAIL },
        { L"C:\\links\\old.lnk", L"C:\\links\\old.lnk", E_FAIL },
        { L"C:\\links\\new.lnk", L"C:\\links\\new.lnk", E_FAIL },
    };

    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        const PCWSTR Name = Cases[i / 2].Written ? Cases[i / 2].Written : Cases[i / 2].Name;
        const HRESULT Result = Cases[i / 2].Result;
        const DWORD Allowed = i % 2 ? SLDF_ALLOW_LINK_TO_LINK : 0;
        HOST_LINK Program, Old, Link;
        const HOST_FILE *Expected, *File;
        LPOLESTR Current = NULL;
        BOOL Existed, Replaced;
        HRESULT hr;

        HostReset();
        HOST_CHECK(Program.Link->SetPath(L"C:\\data\\a.txt") == S_OK && Program.Link->SetArguments(L"program") == S_OK);
        HOST_CHECK(Program.File->Save(L"C:\\links\\program.lnk", TRUE) == S_OK);
        HOST_CHECK(Old.Link->SetPath(L"C:\\data\\b.txt") == S_OK && Old.File->Save(L"C:\\links\\old.lnk", TRUE) == S_OK);
        HOST_CHECK(Old.File->Save(L"C:\\links\\before.lnk", TRUE) == S_OK);
        Existed = HostFind(Name) != NULL;
        Replaced = HostFind(Cases[i / 2].Name) != NULL;

        HOST_CHECK(Link.Link->SetPath(Cases[i / 2].Target) == S_OK && Link.Link->SetArguments(L"own") == S_OK);
        HOST_CHECK(SUCCEEDED(Link.Data->SetFlags(Allowed)));
        HostNotifies = 0;
        hr = Link.File->Save(Cases[i / 2].Name, TRUE);
        HOST_CHECK_MSG(hr == Result, "case %u: %x", i, (unsigned)hr);
        HOST_CHECK_MSG(Link.File->IsDirty() == S_OK, "case %u: the link itself is not saved", i);
        HOST_CHECK(Link.File->GetCurFile(&Current) == (Result == S_OK ? S_OK : S_FALSE));
        HOST_CHECK_MSG(Result != S_OK || (Current && !wcscmp(Current, Name)), "case %u: other file", i);
        CoTaskMemFree(Current);
        HOST_CHECK(!Cases[i / 2].Written || !HostFind(Cases[i / 2].Name));
        HOST_CHECK_MSG(HostNotifies == (Result == S_OK), "case %u: %u notifications", i, HostNotifies);
        if (Result == S_OK)
            HOST_CHECK(HostNotifyEvent == (Replaced ? SHCNE_UPDATEITEM : SHCNE_CREATE) && !wcscmp(HostNotified, Name));

        File = HostFind(Name);
        Expected = HostFind(Result == S_OK ? L"C:\\links\\program.lnk" : L"C:\\links\\before.lnk");
        HOST_CHECK_MSG((File != NULL) == (Result == S_OK || Existed), "case %u: file %d", i, File != NULL);
        HOST_CHECK_MSG(!File || (File->Size == Expected->Size && !memcmp(File->Data, Expected->Data, File->Size)),
                       "case %u: contents", i);
    }
}

/* Without memory for the contents the file stays as it is. A disk that is full does not cost the link its file */
static void TestFailedSave()
{
    static const PROPERTYKEY Key = { { 0x1234, 0, 0, { 0 } }, 5 };
    CComPtr<IPropertyStore> Store;
    PROPVARIANT Value;
    LPOLESTR Name = NULL;
    HOST_LINK Link, Again, New;
    BYTE *Before;
    ULONG Size;

    HOST_CHECK(Link.Link->SetDescription(L"kept") == S_OK);
    HOST_CHECK(Link.File->Save(L"C:\\links\\k.lnk", TRUE) == S_OK);
    Size = HostFind(L"C:\\links\\k.lnk")->Size;
    Before = (BYTE *)malloc(Size);
    memcpy(Before, HostFind(L"C:\\links\\k.lnk")->Data, Size);

    PropVariantInit(&Value);
    Value.vt = VT_UI4;
    Value.ulVal = 7;
    HOST_CHECK(Again.File->Load(L"C:\\links\\k.lnk", STGM_READWRITE) == S_OK);
    HOST_CHECK(Again.Link->QueryInterface(IID_PPV_ARG(IPropertyStore, &Store)) == S_OK);
    HOST_CHECK(Store->SetValue(Key, Value) == S_OK);
    HostNotifies = 0;
    HostNoMemory = TRUE;
    HOST_CHECK(FAILED(Again.File->Save((LPCOLESTR)NULL, TRUE)) && Again.File->IsDirty() == S_OK);
    HOST_CHECK(FAILED(Again.File->Save(L"C:\\links\\second.lnk", TRUE)) && !HostFind(L"C:\\links\\second.lnk"));
    HostNoMemory = FALSE;
    HOST_CHECK(!HostNotifies);
    HOST_CHECK(Again.File->GetCurFile(&Name) == S_OK && !wcscmp(Name, L"C:\\links\\k.lnk"));
    CoTaskMemFree(Name);
    HOST_CHECK_MSG(HostFind(L"C:\\links\\k.lnk") != NULL, "the link file is gone");
    HOST_CHECK(HostFind(L"C:\\links\\k.lnk") && HostFind(L"C:\\links\\k.lnk")->Size == Size &&
               !memcmp(HostFind(L"C:\\links\\k.lnk")->Data, Before, Size));
    free(Before);

    HOST_CHECK(New.Link->SetDescription(Long + _countof(Long) - 200) == S_OK);
    HostMissingError = ERROR_DISK_FULL;
    HOST_CHECK(FAILED(New.File->Save(L"C:\\links\\k.lnk", TRUE)) && New.File->IsDirty() == S_OK);
    HOST_CHECK_MSG(HostFind(L"C:\\links\\k.lnk") != NULL, "a full disk costs the link its file");
    HOST_CHECK(FAILED(New.File->Save(L"C:\\links\\second.lnk", TRUE)) && !HostFind(L"C:\\links\\second.lnk"));
    HostMissingError = ERROR_FILE_NOT_FOUND;
}

static void CheckEven(PCWSTR What, const BYTE *Part, DWORD Offset, PCWSTR Expected)
{
    HOST_CHECK_MSG(!(Offset & 1), "%zu characters, odd offset %x", wcslen(What), Offset);
    HOST_CHECK(Offset && !memcmp(Part + Offset, Expected, (wcslen(Expected) + 1) * sizeof(WCHAR)));
}

/* The wide strings of the location start on even places, whatever length the ones before them have */
static void TestLocation()
{
    static struct { PCWSTR Folder, Label; } const Cases[] =
    {
        { L"C:\\data\\\x0434", L"System disk" },
        { L"C:\\data\\n", L"Disk \x0434" },
        { L"C:\\data\\\x0434", L"Disk \x0434" },
        { L"\\\\server\\share\\\x0434", L"" },
        { L"\\\\server\\\x0434", L"" },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const BOOL Network = Cases[i].Folder[0] == L'\\';
        WCHAR Path[64];

        wcscpy(Path, Cases[i].Folder);
        wcscpy(HostDrivers, Cases[i].Label);
        for (UINT Length = 0; Length < 4; Length++)
        {
            HostStream *Stream = new HostStream;
            SHELL_LINK_INFOW Info = {};
            HOST_LINK Link;

            wcscat(Path, L"x");
            HostAdd(Path);
            HOST_CHECK(Link.Link->SetPath(Path) == S_OK);
            HOST_CHECK(Link.Stream->Save(Stream, FALSE) == S_OK);
            const SAVED_LINK Saved(Stream->Data, Stream->Size);
            HOST_CHECK(Saved.Location && Saved.Size + sizeof(DWORD) == Stream->Size);
            memcpy(&Info, Saved.Location, sizeof(Info));
            HOST_CHECK(Info.cbHeaderSize == sizeof(Info));
            if (Network)
            {
                const BYTE *Part = Saved.Location + Info.cbCommonNetworkRelativeLinkOffset;
                PCWSTR Suffix = Path + min(HostRootLength(Path), wcslen(Path));
                SHELL_LINK_INFO_CNR_LINKW Share;
                WCHAR Name[64];

                memcpy(&Share, Part, sizeof(Share));
                wcscpy(Name, Path);
                Name[Suffix - Path] = 0;
                if (*Suffix)
                    Name[Suffix - Path - 1] = 0;
                CheckEven(Path, Part, Share.cbNetNameUnicodeOffset, Name);
                CheckEven(Path, Saved.Location, Info.cbCommonPathSuffixUnicodeOffset, Suffix);
            }
            else
            {
                const BYTE *Part = Saved.Location + Info.cbVolumeIDOffset;
                SHELL_LINK_INFO_VOLUME_IDW Volume;

                memcpy(&Volume, Part, sizeof(Volume));
                if (Volume.cbVolumeLabelOffset == sizeof(Volume))
                    CheckEven(Path, Part, Volume.cbVolumeLabelUnicodeOffset, HostDrivers);
                CheckEven(Path, Saved.Location, Info.cbLocalBasePathUnicodeOffset, Path);
                CheckEven(Path, Saved.Location, Info.cbCommonPathSuffixUnicodeOffset, L"");
            }
            Stream->Release();
        }
    }
    wcscpy(HostDrivers, L"System disk");
}

int main()
{
    static void (*const Tests[])() = { TestRelativePath, TestSizes, TestLongArguments, TestLinkToLink, TestFailedSave,
                                       TestLocation };

    for (UINT i = 0; i < _countof(Long) - 1; i++)
        Long[i] = L'a' + i % 26;
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        HostReset();
        Tests[i]();
    }
    HOST_CHECK(!HostStreams && !HostObjects);
    return HOST_CHECK_DONE();
}
