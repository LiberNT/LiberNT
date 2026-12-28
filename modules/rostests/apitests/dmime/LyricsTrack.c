/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load lyrics tracks whose texts and event headers have other sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <objbase.h>
#include <dmusici.h>
#include <dmusicf.h>

#define HEADER_SIZE sizeof(DMUS_IO_LYRICSTRACK_EVENTHEADER)

static const struct
{
    ULONG Header;
    ULONG Text;
} Cases[] = {
    { HEADER_SIZE, 2 }, { HEADER_SIZE, 22 }, { HEADER_SIZE, 510 }, { HEADER_SIZE, 512 }, { HEADER_SIZE, 514 },
    { HEADER_SIZE, 4096 }, { HEADER_SIZE, 60000 }, { HEADER_SIZE + 2, 22 }, { 4096, 22 },
};

static void Write(IStream *Stream, const void *Data, ULONG Size)
{
    HRESULT Result = IStream_Write(Stream, Data, Size, NULL);

    ok(Result == S_OK, "IStream_Write returned 0x%08lx\n", Result);
}

static void WriteChunk(IStream *Stream, PCSTR Id, ULONG Size, PCSTR Type)
{
    Write(Stream, Id, 4);
    Write(Stream, &Size, sizeof(Size));
    if (Type)
        Write(Stream, Type, 4);
}

static void LoadTrack(ULONG HeaderSize, ULONG TextSize)
{
    static BYTE Header[4096];
    static WCHAR Text[30000];
    ULONG Event = 4 + 8 + HeaderSize + 8 + TextSize, Index;
    LARGE_INTEGER Start = {{0}};
    IPersistStream *Persist;
    IStream *Stream;
    HRESULT Result;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_DirectMusicLyricsTrack, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistStream, (void **)&Persist);
    if (Result != S_OK)
    {
        skip("No lyrics track, 0x%08lx\n", Result);
        return;
    }
    for (Index = 0; Index < TextSize / sizeof(WCHAR) - 1; Index++)
        Text[Index] = L'a';
    Result = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok(Result == S_OK, "CreateStreamOnHGlobal returned 0x%08lx\n", Result);
    WriteChunk(Stream, "LIST", 4 + 8 + 4 + 8 + Event, "lyrt");
    WriteChunk(Stream, "LIST", 4 + 8 + Event, "lyrl");
    WriteChunk(Stream, "LIST", Event, "lyre");
    WriteChunk(Stream, "lyrh", HeaderSize, NULL);
    Write(Stream, Header, HeaderSize);
    WriteChunk(Stream, "lyrn", TextSize, NULL);
    Write(Stream, Text, TextSize);
    IStream_Seek(Stream, Start, STREAM_SEEK_SET, NULL);

    Result = IPersistStream_Load(Persist, Stream);
    trace("Header %lu, text %lu: 0x%08lx\n", HeaderSize, TextSize, Result);
    ok(Result == S_OK, "Header of %lu bytes, text of %lu bytes: 0x%08lx\n", HeaderSize, TextSize, Result);
    IPersistStream_Release(Persist);
    IStream_Release(Stream);
    CoUninitialize();
}

START_TEST(LyricsTrack)
{
    char Path[MAX_PATH], CommandLine[MAX_PATH + 64], **Arguments;
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    UINT Index;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        Index = atoi(Arguments[2]);
        LoadTrack(Cases[Index].Header, Cases[Index].Text);
        return;
    }
    GetModuleFileNameA(NULL, Path, _countof(Path));
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        sprintf(CommandLine, "\"%s\" LyricsTrack %u", Path, Index);
        ok(CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process),
           "Case %u: CreateProcessA failed with %lu\n", Index, GetLastError());
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
