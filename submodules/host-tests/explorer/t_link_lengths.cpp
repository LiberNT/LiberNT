/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the lengths a shortcut file states stay inside the buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

namespace
{
typedef int32_t HRESULT, INT, BOOL;
typedef uint32_t DWORD, UINT, ULONG;
typedef uint16_t USHORT;
typedef uint8_t BYTE;
typedef char CHAR, *LPSTR;
typedef const char *LPCSTR;
typedef wchar_t WCHAR, *LPWSTR, *PWSTR;
typedef const wchar_t *LPCWSTR;
typedef void *LPVOID, *LPDBLIST;

static_assert(sizeof(WCHAR) == 2, "the test needs a 16-bit WCHAR");

#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define TRUE 1
#define FALSE 0
#define CP_ACP 0
#define MAX_PATH 260
#define UNICODE_NULL ((WCHAR)0)
#define ANSI_NULL ((CHAR)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define C_ASSERT(e) static_assert(e, #e)
#define FIELD_OFFSET(type, field) offsetof(type, field)
#define TRACE(...) do { } while (0)
#define GetProcessHeap() 0
#define HeapAlloc(heap, flags, size) malloc(size)
#define HeapFree(heap, flags, ptr) free(ptr)

#define EXP_SZ_LINK_SIG 0xa0000001
#define EXP_DARWIN_ID_SIG 0xa0000006
#define EXP_SZ_ICON_SIG 0xa0000007

struct DATABLOCK_HEADER { DWORD cbSize, dwSignature; };
typedef struct { DWORD cbSize, dwSignature; CHAR szTarget[MAX_PATH]; WCHAR szwTarget[MAX_PATH]; } EXP_SZ_LINK, *LPEXP_SZ_LINK;
typedef struct { DATABLOCK_HEADER dbh; CHAR szDarwinID[MAX_PATH]; WCHAR szwDarwinID[MAX_PATH]; } EXP_DARWIN_LINK;

struct LOCATION_INFO
{
    DWORD dwTotalSize, dwHeaderSize, dwFlags, dwVolTableOfs, dwLocalPathOfs, dwNetworkVolTableOfs, dwFinalPathOfs;
};

struct LOCAL_VOLUME_INFO
{
    DWORD dwSize, dwType, dwVolSerial, dwVolLabelOfs;
};

struct CShellLink
{
    struct volume_info { DWORD type, serial; WCHAR label[12]; };
};

struct IStream
{
    std::vector<BYTE> Data;
    size_t Position;

    IStream() : Position(0) { }
    void Add(const void *Source, size_t Size) { Data.insert(Data.end(), (const BYTE *)Source, (const BYTE *)Source + Size); }
    HRESULT Read(void *Target, ULONG Size, ULONG *Done)
    {
        size_t Left = Data.size() - Position;
        ULONG Count = Size < Left ? Size : (ULONG)Left;

        if (Count)
            memcpy(Target, &Data[Position], Count);
        Position += Count;
        *Done = Count;
        return Count == Size ? S_OK : S_FALSE;
    }
};

static size_t Length(LPCWSTR String)
{
    size_t Count = 0;

    while (String[Count])
        Count++;
    return Count;
}

static bool Same(LPCWSTR First, LPCWSTR Second)
{
    return First && Length(First) == Length(Second) && !memcmp(First, Second, Length(First) * 2);
}

static LPWSTR wcscpy(LPWSTR Target, LPCWSTR Source)
{
    size_t i = 0;

    do
        Target[i] = Source[i];
    while (Source[i++]);
    return Target;
}

static HRESULT StringCchCopyW(LPWSTR Target, size_t Size, LPCWSTR Source)
{
    size_t i;

    if (!Size)
        return E_INVALIDARG;
    for (i = 0; i < Size - 1 && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Source[i] ? (HRESULT)0x8007007a : S_OK;
}

static HRESULT StringCchCatW(LPWSTR Target, size_t Size, LPCWSTR Source)
{
    size_t Used = Length(Target);

    return Used < Size ? StringCchCopyW(Target + Used, Size - Used, Source) : E_INVALIDARG;
}

static LPWSTR strdupW(LPCWSTR Source)
{
    return Source ? wcscpy((LPWSTR)malloc((Length(Source) + 1) * 2), Source) : NULL;
}

static INT MultiByteToWideChar(UINT, DWORD, LPCSTR Source, INT Count, LPWSTR Target, INT Size)
{
    INT i;

    for (i = 0; Size && i < Count; i++)
    {
        volatile BYTE Value = Source[i];
        if (i == Size)
            return 0;
        Target[i] = Value;
    }
    return Count;
}

static DWORD GetFullPathNameW(LPCWSTR Path, DWORD Size, LPWSTR Target, LPWSTR *Name)
{
    size_t Count = Length(Path), i;

    if (Count >= Size)
        return (DWORD)Count + 1;
    wcscpy(Target, Path);
    for (i = Count; i && Target[i - 1] != '\\'; i--)
        ;
    *Name = Target[i] ? Target + i : NULL;
    return (DWORD)Count;
}

static LPWSTR PathAddBackslashW(LPWSTR Path)
{
    size_t Count = Length(Path);

    if (Count >= MAX_PATH)
        return NULL;
    if (Count && Path[Count - 1] != '\\')
    {
        Path[Count++] = '\\';
        Path[Count] = 0;
    }
    return Path + Count;
}

static LPCWSTR Existing;

static BOOL SHELL_ExistsFileW(LPCWSTR Path)
{
    return Existing && Same(Path, Existing);
}

static EXP_SZ_LINK Blocks[3];

static DATABLOCK_HEADER *SHFindDataBlock(LPDBLIST List, DWORD Signature)
{
    UINT i;

    for (i = 0; List && i < 3; i++)
    {
        if (Blocks[i].dwSignature == Signature)
            return (DATABLOCK_HEADER *)&Blocks[i];
    }
    return NULL;
}

template<class T> static void ShellLink_TerminateStrings(T *) { }

/* Gives sizeof the width it has on a 32-bit target */
#define sizeof(x) ((DWORD)sizeof(x))
#include "link_lengths.inc"
#undef sizeof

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
        IStream Stream, Short;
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

static void MakeLocation(IStream *Stream, DWORD VolumeOffset, DWORD PathOffset, LPCSTR Label, size_t LabelSize, LPCSTR Path, size_t PathSize)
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
        IStream Stream;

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
        IStream Stream;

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
    IStream Stream, Tiny;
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
}

int main(int argc, char **argv)
{
    static const struct { const char *Name; void (*Check)(); } Cases[] =
    {
        { "relative", CheckRelative }, { "folder", CheckFolder }, { "string", CheckString }, { "label", CheckLabel },
        { "volume", CheckVolume }, { "blocks", CheckBlocks }, { "valid", CheckValid },
    };
    size_t i;

    for (i = 0; i < _countof(Cases); i++)
    {
        if (argc < 2 || !strcmp(argv[1], Cases[i].Name))
            Cases[i].Check();
    }
    return HOST_CHECK_DONE();
}
