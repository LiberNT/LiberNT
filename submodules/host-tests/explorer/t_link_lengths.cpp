/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the lengths a shortcut file states stay inside the buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <vector>
#include "hostshell.h"
/* Gives sizeof the width it has on a 32-bit target */
#define sizeof(x) ((DWORD)sizeof(x))
#include "dll/win32/windows.storage/CShellLink.cpp"
#undef sizeof

extern "C" const CLSID CLSID_ShellLink = { 0x00021401, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

struct CMemoryStream : IStream
{
    std::vector<BYTE> Data;
    size_t Position;

    CMemoryStream() : Position(0) { }
    void Add(const void *Source, size_t Size) { Data.insert(Data.end(), (const BYTE *)Source, (const BYTE *)Source + Size); }

    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP Read(void *Target, ULONG Size, ULONG *Done) override
    {
        size_t Left = Data.size() - Position;
        ULONG Count = Size < Left ? Size : (ULONG)Left;

        if (Count)
            memcpy(Target, &Data[Position], Count);
        Position += Count;
        *Done = Count;
        return Count == Size ? S_OK : S_FALSE;
    }
    STDMETHODIMP Write(const void *, ULONG, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Revert() override { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) override { return E_NOTIMPL; }
};

static LPCWSTR Existing;
static EXP_SZ_LINK Blocks[3];

static bool Same(LPCWSTR First, LPCWSTR Second) { return First && !lstrcmpW(First, Second); }

extern "C"
{
DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    return Existing && Same(Path, Existing) ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES;
}

DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Size, LPWSTR Target, LPWSTR *Name)
{
    int Count = lstrlenW(Path), Index;

    if ((DWORD)Count >= Size)
        return Count + 1;
    lstrcpyW(Target, Path);
    for (Index = Count; Index && Target[Index - 1] != '\\'; Index--)
        ;
    *Name = Target[Index] ? Target + Index : NULL;
    return Count;
}

LPWSTR WINAPI PathAddBackslashW(LPWSTR Path)
{
    int Count = lstrlenW(Path);

    if (Count >= MAX_PATH)
        return NULL;
    if (Count && Path[Count - 1] != '\\')
    {
        Path[Count++] = '\\';
        Path[Count] = 0;
    }
    return Path + Count;
}

DATABLOCK_HEADER *WINAPI SHFindDataBlock(LPDBLIST List, DWORD Signature)
{
    UINT Index;

    for (Index = 0; List && Index < _countof(Blocks); Index++)
    {
        if (Blocks[Index].dwSignature == Signature)
            return (DATABLOCK_HEADER *)&Blocks[Index];
    }
    return NULL;
}

HRESULT WINAPI SHReadDataBlockList(IStream *, LPDBLIST *List) { *List = NULL; return S_OK; }
VOID WINAPI SHFreeDataBlockList(LPDBLIST) { }
VOID WINAPI ILFree(LPITEMIDLIST) { }
void pdump(LPCITEMIDLIST) { }
}

static std::vector<WCHAR> LongName(size_t Count)
{
    std::vector<WCHAR> Name(Count + 1, (WCHAR)'a');

    Name[Count] = 0;
    return Name;
}

static void CheckRelative()
{
    static const size_t Counts[] = { 519, 520, 521, 600, 5000, 65535 };
    LPWSTR Path;
    size_t i;

    for (i = 0; i < _countof(Counts); i++)
    {
        std::vector<WCHAR> Name = LongName(Counts[i]);

        Path = NULL;
        HOST_CHECK(ShellLink_UpdatePath(&Name[0], L"C:\\links\\test.lnk", NULL, &Path) == S_OK);
        HOST_CHECK(Counts[i] < 2 * MAX_PATH ? Same(Path, &Name[0]) : !Path);
        free(Path);
    }
}

static void CheckFolder()
{
    static const size_t Counts[] = { 258, 259, 260, 300, 519, 520, 5000 };
    LPWSTR Path;
    size_t i;

    for (i = 0; i < _countof(Counts); i++)
    {
        std::vector<WCHAR> Folder = LongName(Counts[i]), Name = LongName(300);

        Path = NULL;
        HOST_CHECK(ShellLink_UpdatePath(&Name[0], L"C:\\links\\test.lnk", &Folder[0], &Path) == S_OK);
        HOST_CHECK(Same(Path, &Name[0]));
        free(Path);
        Path = NULL;
        HOST_CHECK(ShellLink_UpdatePath(L"app.exe", &Folder[0], NULL, &Path) == S_OK);
        HOST_CHECK(Same(Path, L"app.exe"));
        free(Path);
    }
}

static void CheckString()
{
    static const USHORT Counts[] = { 0, 1, 0x7fff, 0x8000, 0xffff };
    static const USHORT Next = 0x1234;
    size_t i;

    for (i = 0; i < _countof(Counts); i++)
    {
        std::vector<WCHAR> Text = LongName(Counts[i]);
        CMemoryStream Stream, Short;
        LPWSTR String = NULL;
        USHORT After = 0;
        ULONG Done;

        Stream.Add(&Counts[i], sizeof(USHORT));
        Stream.Add(&Text[0], Counts[i] * 2);
        Stream.Add(&Next, sizeof(Next));
        HOST_CHECK(Stream_LoadString(&Stream, TRUE, &String) == S_OK);
        HOST_CHECK(Same(String, &Text[0]));
        HOST_CHECK(Stream.Read(&After, sizeof(After), &Done) == S_OK && After == Next);
        free(String);

        if (!Counts[i])
            continue;
        String = NULL;
        Short.Add(&Counts[i], sizeof(USHORT));
        Short.Add(&Text[0], Counts[i] * 2 - 1);
        HOST_CHECK(FAILED(Stream_LoadString(&Short, TRUE, &String)));
        HOST_CHECK(!String);
    }
}

static void MakeLocation(CMemoryStream *Stream, DWORD VolumeOffset, DWORD PathOffset, LPCSTR Label, size_t LabelSize, LPCSTR Path, size_t PathSize)
{
    LOCAL_VOLUME_INFO Volume = { (DWORD)(sizeof(Volume) + LabelSize), 3, 0x11223344, sizeof(Volume) };
    LOCATION_INFO Location = { (DWORD)(sizeof(Location) + sizeof(Volume) + LabelSize + PathSize), sizeof(Location), 1, VolumeOffset, PathOffset, 0, 0 };

    Stream->Add(&Location, sizeof(Location));
    Stream->Add(&Volume, sizeof(Volume));
    Stream->Add(Label, LabelSize);
    Stream->Add(Path, PathSize);
}

static void CheckLabel()
{
    static const char Label[] = "a label that is far too long";
    static const size_t Counts[] = { 11, 12, 13, 28 };
    CShellLink::volume_info Volume;
    LPWSTR Path;
    size_t i, j;

    for (i = 0; i < _countof(Counts); i++)
    {
        CMemoryStream Stream;

        memset(&Volume, 0xff, sizeof(Volume));
        Path = NULL;
        MakeLocation(&Stream, sizeof(LOCATION_INFO), 0, Label, Counts[i], "", 0);
        HOST_CHECK(Stream_LoadLocation(&Stream, &Volume, &Path) == S_OK);
        for (j = 0; j < _countof(Volume.label) && Volume.label[j]; j++)
            ;
        HOST_CHECK(j == _countof(Volume.label) - 1);
        HOST_CHECK(Volume.serial == 0x11223344);
        HOST_CHECK(!Path);
    }
}

static void CheckVolume()
{
    static const DWORD Offsets[] = { 0xfffffff0, 0xfffffff8, 0xffffffff, 0x80000000, 45, 1000 };
    CShellLink::volume_info Volume;
    LPWSTR Path;
    size_t i;

    for (i = 0; i < _countof(Offsets); i++)
    {
        CMemoryStream Stream;

        memset(&Volume, 0, sizeof(Volume));
        Path = NULL;
        MakeLocation(&Stream, Offsets[i], Offsets[i], "", 1, "C:\\a.exe", 8);
        HOST_CHECK(Stream_LoadLocation(&Stream, &Volume, &Path) == S_OK);
        HOST_CHECK(!Volume.serial);
        HOST_CHECK(Offsets[i] == 45 ? Same(Path, L"C:\\a.exe") : !Path);
        free(Path);
    }
}

static void CheckBlocks()
{
    static const DWORD Signatures[] = { EXP_SZ_LINK_SIG, EXP_SZ_ICON_SIG, EXP_DARWIN_ID_SIG };
    size_t i;

    memset(Blocks, 0x41, sizeof(Blocks));
    for (i = 0; i < 3; i++)
    {
        Blocks[i].cbSize = i == 1 ? sizeof(Blocks[i]) - 1 : sizeof(Blocks[i]);
        Blocks[i].dwSignature = Signatures[i];
    }
    ShellLink_TerminateStrings((LPDBLIST)Blocks);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK((Blocks[i].szTarget[MAX_PATH - 1] == 0) == (i != 1));
        HOST_CHECK((Blocks[i].szwTarget[MAX_PATH - 1] == 0) == (i != 1));
        HOST_CHECK(Blocks[i].szTarget[MAX_PATH - 2] == 0x41);
        HOST_CHECK(Blocks[i].szwTarget[MAX_PATH - 2] == 0x4141);
    }
    ShellLink_TerminateStrings((LPDBLIST)NULL);
}

static void CheckValid()
{
    CShellLink::volume_info Volume;
    CMemoryStream Stream, Tiny;
    LPWSTR Path = NULL;
    DWORD Size = 8;

    MakeLocation(&Stream, sizeof(LOCATION_INFO), sizeof(LOCATION_INFO) + sizeof(LOCAL_VOLUME_INFO) + 5, "DISK", 5, "C:\\a.exe", 9);
    HOST_CHECK(Stream_LoadLocation(&Stream, &Volume, &Path) == S_OK);
    HOST_CHECK(Same(Volume.label, L"DISK"));
    HOST_CHECK(Volume.type == 3 && Volume.serial == 0x11223344);
    HOST_CHECK(Same(Path, L"C:\\a.exe"));
    free(Path);

    Path = NULL;
    Tiny.Add(&Size, sizeof(Size));
    Tiny.Add(&Size, sizeof(Size));
    HOST_CHECK(FAILED(Stream_LoadLocation(&Tiny, &Volume, &Path)));
    HOST_CHECK(!Path);

    Existing = L"C:\\links\\sub\\app.exe";
    HOST_CHECK(ShellLink_UpdatePath(L"sub\\app.exe", L"C:\\links\\test.lnk", NULL, &Path) == S_OK);
    HOST_CHECK(Same(Path, Existing));
    HOST_CHECK(ShellLink_UpdatePath(L"other.exe", L"C:\\links\\test.lnk", NULL, &Path) == S_OK);
    HOST_CHECK(Same(Path, Existing));
    free(Path);
    Path = NULL;
    Existing = L"D:\\work\\app.exe";
    HOST_CHECK(ShellLink_UpdatePath(L"app.exe", L"C:\\links\\test.lnk", L"D:\\work", &Path) == S_OK);
    HOST_CHECK(Same(Path, Existing));
    free(Path);
}

/* A whole shortcut file with a location and a relative path, cut at every length */
static void CheckLoad()
{
    static const WCHAR Relative[] = L"sub\\app.exe";
    SHELL_LINK_HEADER Header = { };
    CMemoryStream Full;
    USHORT Length = _countof(Relative) - 1;
    size_t Size, Location;

    Header.dwSize = sizeof(Header);
    Header.clsid = CLSID_ShellLink;
    Header.dwFlags = SLDF_HAS_LINK_INFO | SLDF_HAS_RELPATH | SLDF_UNICODE;
    Full.Add(&Header, sizeof(Header));
    MakeLocation(&Full, sizeof(LOCATION_INFO), sizeof(LOCATION_INFO) + sizeof(LOCAL_VOLUME_INFO) + 5, "DISK", 5, "C:\\a.exe", 9);
    Location = Full.Data.size();
    Full.Add(&Length, sizeof(Length));
    Full.Add(Relative, Length * sizeof(WCHAR));

    for (Size = 0; Size <= Full.Data.size(); Size++)
    {
        CComObjectNoLock<CShellLink> Link;
        CMemoryStream Stream;
        BOOL Whole = Size == Full.Data.size();

        Stream.Add(Full.Data.data(), Size);
        HOST_CHECK(Link.Load(&Stream) == (Whole ? S_OK : E_FAIL));
        HOST_CHECK(Size >= Location ? Same(Link.m_sPath, L"C:\\a.exe") : !Link.m_sPath);
        HOST_CHECK(Whole ? Same(Link.m_sPathRel, Relative) : !Link.m_sPathRel);
        HOST_CHECK(Size < Location || Same(Link.volume.label, L"DISK"));
    }
}

int main(int argc, char **argv)
{
    static const struct { const char *Name; void (*Check)(); } Cases[] =
    {
        { "relative", CheckRelative }, { "folder", CheckFolder }, { "string", CheckString }, { "label", CheckLabel },
        { "volume", CheckVolume }, { "blocks", CheckBlocks }, { "valid", CheckValid }, { "load", CheckLoad },
    };
    size_t i;

    for (i = 0; i < _countof(Cases); i++)
    {
        if (argc < 2 || !strcmp(argv[1], Cases[i].Name))
            Cases[i].Check();
    }
    return HOST_CHECK_DONE();
}
