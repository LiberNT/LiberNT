/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video files with short headers, missing streams, foreign chunks or long names are read within bounds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/avifil32/avifile.c"
#include <hostcheck.h>
#include "modules/rostests/apitests/avifil32/avicases.h"
#include "memmio.h"

HMODULE AVIFILE_hModule;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)Source; (void)Function; (void)Line; (void)Format;
    return 0;
}

static VOID CopyText(WCHAR *Target, const char *Source, UINT Limit)
{
    UINT i;

    for (i = 0; i + 1 < Limit && Source[i]; i++)
        Target[i] = (BYTE)Source[i];
    Target[i] = 0;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Size)
{
    (void)Instance;
    CopyText(Buffer, Id == IDS_VIDEO ? "Video" : Id == IDS_AUDIO ? "Audio" : "File", Size);
    return lstrlenW(Buffer);
}

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, INT Size)
{
    INT i;

    for (i = 0; i + 1 < Size && Source[i]; i++)
        Target[i] = Source[i];
    Target[i] = 0;
    return Target;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Text, INT Size, LPWSTR Buffer, INT BufferSize)
{
    INT Length = strlen(Text) + 1;
    INT i;

    (void)CodePage; (void)Flags;
    HOST_CHECK(Size == -1);
    for (i = 0; i < Length && i < BufferSize; i++)
        Buffer[i] = (BYTE)Text[i];
    return Length <= BufferSize ? Length : 0;
}

INT WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    WCHAR *Target = Buffer;
    const WCHAR *Text;
    va_list Arguments;

    va_start(Arguments, Format);
    for (; *Format; Format++)
    {
        if (*Format != '%')
            *Target++ = *Format;
        else if (*++Format == 's')
            for (Text = va_arg(Arguments, const WCHAR *); *Text; Text++)
                *Target++ = *Text;
        else if (*Format == 'd')
            *Target++ = '0' + va_arg(Arguments, UINT);
        else
            break;
    }
    va_end(Arguments);
    *Target = 0;
    return Target - Buffer;
}

LPCWSTR AVIFILE_BasenameW(LPCWSTR FileName)
{
    return FileName;
}

BOOL WINAPI IsRectEmpty(const RECT *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    *Rect = (RECT){ Left, Top, Right, Bottom };
    return TRUE;
}

BOOL WINAPI SetRectEmpty(LPRECT Rect)
{
    memset(Rect, 0, sizeof(*Rect));
    return TRUE;
}

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    return Denominator ? (INT)((LONGLONG)Number * Numerator / Denominator) : -1;
}

INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWSTR Text, INT Size, LPSTR Buffer, INT BufferSize,
                               LPCSTR Default, LPBOOL Used)
{
    INT Length = lstrlenW(Text) + 1;
    INT i;

    (void)CodePage; (void)Flags; (void)Default; (void)Used;
    HOST_CHECK(Size == -1);
    for (i = 0; i < Length && i < BufferSize; i++)
        Buffer[i] = (CHAR)Text[i];
    return Length;
}

static IAVIFileImpl *CreateFileObject(UINT NameLength)
{
    IAVIFileImpl *This = calloc(1, sizeof(*This));
    UINT i;

    This->IUnknown_inner.lpVtbl = &unk_vtbl;
    This->IAVIFile_iface.lpVtbl = &avif_vt;
    This->outer_unk = &This->IUnknown_inner;
    This->ref = 1;
    This->hmmio = TEST_FILE;
    This->szFileName = calloc(NameLength + 1, sizeof(WCHAR));
    for (i = 0; i < NameLength; i++)
        This->szFileName[i] = 'a' + i % 26;
    Position = 0;
    return This;
}

static HRESULT OpenImage(IAVIFile **File, UINT NameLength)
{
    IAVIFileImpl *This = CreateFileObject(NameLength);

    memcpy(FileData, Image, ImageSize);
    FileSize = ImageSize;
    *File = &This->IAVIFile_iface;
    return AVIFILE_LoadFile(This);
}

static VOID CheckRead(const AVI_CASE *Case, IAVIStream *Stream)
{
    const LONG Frames = Case->Read == AVIERR_OK;
    LONG Bytes = -1, Samples = -1, Found;
    BYTE Data[FRAME_SIZE];
    HRESULT Result;

    Result = IAVIStream_Read(Stream, Case->Position, 1, Data, sizeof(Data), &Bytes, &Samples);
    HOST_CHECK_MSG(Result == Case->Read, "%s: read returned %#x", Case->Name, (unsigned)Result);
    HOST_CHECK_MSG(Bytes == Frames * (Case->StreamType == streamtypeAUDIO ? 4 : FRAME_SIZE), "%s: %d bytes", Case->Name, (int)Bytes);
    HOST_CHECK_MSG(Samples == Frames, "%s: %d samples", Case->Name, (int)Samples);
    Found = IAVIStream_FindSample(Stream, Case->Position, FIND_LENGTH);
    HOST_CHECK_MSG(Found == (Frames ? FRAME_SIZE : -1), "%s: length %d", Case->Name, (int)Found);
    Found = IAVIStream_FindSample(Stream, Case->Position, FIND_OFFSET);
    HOST_CHECK_MSG(Frames ? Found > 0 : Found == -1, "%s: offset %d", Case->Name, (int)Found);
    Found = IAVIStream_FindSample(Stream, Case->Position, FIND_NEXT | FIND_KEY);
    HOST_CHECK_MSG(Found == (Frames ? 0 : -1), "%s: next key %d", Case->Name, (int)Found);
    Found = IAVIStream_FindSample(Stream, Case->Position, FIND_PREV | FIND_KEY);
    HOST_CHECK_MSG(Found == (Frames ? 0 : -1), "%s: previous key %d", Case->Name, (int)Found);
    Found = IAVIStream_FindSample(Stream, Case->Position, FIND_PREV | FIND_FORMAT);
    HOST_CHECK_MSG(Found == (Frames ? 0 : -1), "%s: previous format %d", Case->Name, (int)Found);
}

static VOID CheckName(const AVI_CASE *Case, const AVISTREAMINFOW *Info, UINT NameLength, ULONG Number)
{
    const UINT Limit = ARRAYSIZE(Info->szName) - 1;
    WCHAR Expected[256];
    char Tail[16];
    UINT i;

    if (Case->StreamName)
        CopyText(Expected, Case->StreamName, Case->StreamNameSize + 1);
    else
    {
        for (i = 0; i < NameLength; i++)
            Expected[i] = 'a' + i % 26;
        snprintf(Tail, sizeof(Tail), " %s #%u", Case->StreamType == streamtypeAUDIO ? "Audio" : "Video", (unsigned)Number);
        CopyText(Expected + NameLength, Tail, sizeof(Tail));
    }
    Expected[Limit] = 0;
    for (i = 0; i < Limit && Expected[i] && Info->szName[i] == Expected[i]; i++)
        continue;
    HOST_CHECK_MSG(Info->szName[i] == Expected[i], "%s: %u characters: name differs at %u", Case->Name, NameLength, i);
}

static VOID CheckCase(const AVI_CASE *Case, UINT NameLength)
{
    const ULONG Number = Case->Lists ? Case->Lists : 1;
    IAVIStream *Stream = NULL;
    AVISTREAMINFOW Info;
    IAVIFile *File;
    HRESULT Result;

    BuildFile(Case);
    Result = OpenImage(&File, NameLength);
    HOST_CHECK_MSG(Result == Case->Open, "%s: open returned %#x", Case->Name, (unsigned)Result);
    if (SUCCEEDED(Result))
    {
        Result = IAVIFile_GetStream(File, &Stream, Case->StreamType, Number - 1);
        HOST_CHECK_MSG(Result == AVIERR_OK, "%s: no stream: %#x", Case->Name, (unsigned)Result);
    }
    if (SUCCEEDED(Result))
    {
        Result = IAVIStream_Info(Stream, &Info, sizeof(Info));
        HOST_CHECK_MSG(Result == AVIERR_OK, "%s: info returned %#x", Case->Name, (unsigned)Result);
        if (Case->Rate != ANY)
        {
            HOST_CHECK_MSG(Info.dwRate == Case->Rate, "%s: rate %u", Case->Name, (unsigned)Info.dwRate);
            HOST_CHECK_MSG(Info.dwLength == GetLength(Case), "%s: length %u", Case->Name, (unsigned)Info.dwLength);
        }
        HOST_CHECK_MSG(Info.dwFormatChangeCount == 0, "%s: %u format changes", Case->Name, (unsigned)Info.dwFormatChangeCount);
        HOST_CHECK_MSG(Info.dwFlags == (Case->PaletteChanges ? AVISF_VIDEO_PALCHANGES : 0), "%s: flags %#x", Case->Name,
                       (unsigned)Info.dwFlags);
        if (Case->StreamType != streamtypeTEXT)
            CheckName(Case, &Info, NameLength, Number);
        if (Case->Rate != ANY && !Case->PaletteChanges)
            CheckRead(Case, Stream);
        IAVIStream_Release(Stream);
    }
    IAVIFile_Release(File);
}

static VOID CheckChanges(IAVIFileImpl *Loaded)
{
    static const struct { LONG Position, Flags, Found; } Searches[] =
    {
        { 0, FIND_NEXT, 2 },
        { 1, FIND_PREV, -1 },
        { 2, FIND_PREV, 2 },
        { 3, FIND_PREV, 2 },
        { 3, FIND_NEXT, -1 },
    };
    const DWORD *Entry = NULL;
    IAVIStream *Stream;
    LONG Found, i;

    HOST_CHECK(IAVIFile_GetStream(&Loaded->IAVIFile_iface, &Stream, streamtypeVIDEO, 0) == AVIERR_OK);
    for (i = 0; i < (LONG)ARRAYSIZE(Searches); i++)
    {
        Found = IAVIStream_FindSample(Stream, Searches[i].Position, Searches[i].Flags | FIND_FORMAT);
        HOST_CHECK_MSG(Found == Searches[i].Found, "written file: flags %#x at %d: change at %d", (unsigned)Searches[i].Flags,
                       (int)Searches[i].Position, (int)Found);
    }
    IAVIStream_Release(Stream);

    for (i = 0; i + 8 <= FileSize && !Entry; i += 2)
        if (!memcmp(FileData + i, "idx1", 4))
            Entry = (const DWORD *)(FileData + i + 8);
    HOST_CHECK(Entry != NULL);
    for (i = 0; Entry && i < 5; i++, Entry += 4)
    {
        const BYTE *Chunk = FileData + Loaded->dwMoviChunkPos + Entry[2];

        HOST_CHECK_MSG(!memcmp(Entry, i == 2 ? "00pc" : "00db", 4), "written file: entry %d is %.4s", (int)i, (const char *)Entry);
        HOST_CHECK_MSG(Entry[2] < (DWORD)FileSize && !memcmp(Chunk, Entry, 4) && !memcmp(Chunk + 4, &Entry[3], 4),
                       "written file: entry %d: offset %u, size %u", (int)i, (unsigned)Entry[2], (unsigned)Entry[3]);
    }
}

static VOID CheckWrittenFile(VOID)
{
    struct { BITMAPINFOHEADER Header; RGBQUAD Colors[256]; } Format =
        { { sizeof(BITMAPINFOHEADER), 8, 8, 1, 8, BI_RGB, FRAME_SIZE, 0, 0, 256 } };
    AVISTREAMINFOW Info = { .fccType = streamtypeVIDEO, .dwScale = 1, .dwRate = 10, .dwFormatChangeCount = 5 };
    IAVIFileImpl *File = CreateFileObject(8);
    BYTE Frame[FRAME_SIZE] = { 1 };
    IAVIStream *Stream;
    HRESULT Result;
    LONG i;

    memset(FileData, 0, sizeof(FileData));
    FileSize = 0;
    File->uMode = OF_READWRITE | OF_CREATE;
    Result = IAVIFile_CreateStream(&File->IAVIFile_iface, &Stream, &Info);
    HOST_CHECK_MSG(Result == AVIERR_OK, "written file: create returned %#x", (unsigned)Result);
    for (i = 0; i < 4; i++)
    {
        if (i == 0 || i == 2)
        {
            Format.Colors[1].rgbRed = 1 + i;
            Result = IAVIStream_SetFormat(Stream, i, &Format, sizeof(Format));
            HOST_CHECK_MSG(Result == AVIERR_OK, "written file: format %d returned %#x", (int)i, (unsigned)Result);
        }
        Result = IAVIStream_Write(Stream, i, 1, Frame, sizeof(Frame), AVIIF_KEYFRAME, NULL, NULL);
        HOST_CHECK_MSG(Result == AVIERR_OK, "written file: frame %d returned %#x", (int)i, (unsigned)Result);
    }
    HOST_CHECK(IAVIStream_Info(Stream, &Info, sizeof(Info)) == AVIERR_OK);
    HOST_CHECK_MSG(Info.dwLength == 4, "written file: length %u", (unsigned)Info.dwLength);
    HOST_CHECK_MSG(Info.dwFormatChangeCount == 5, "written file: %u format changes", (unsigned)Info.dwFormatChangeCount);
    HOST_CHECK_MSG(Info.dwFlags == AVISF_VIDEO_PALCHANGES, "written file: flags %#x", (unsigned)Info.dwFlags);
    IAVIStream_Release(Stream);
    IAVIFile_Release(&File->IAVIFile_iface);

    File = CreateFileObject(8);
    Result = AVIFILE_LoadFile(File);
    HOST_CHECK_MSG(Result == AVIERR_OK, "written file: load returned %#x", (unsigned)Result);
    if (SUCCEEDED(Result))
        CheckChanges(File);
    IAVIFile_Release(&File->IAVIFile_iface);
}

int main(void)
{
    AVI_CASE Palettes = { "palette changes", streamtypeVIDEO, 56, 40, AVIERR_OK, 10, "00db", .BitCount = 8, .ExtraFormat = 1024 };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
        CheckCase(&Cases[i], 8);
    for (i = 40; i <= 120; i += 8)
        CheckCase(&Cases[0], i);
    for (i = 1; i <= 40; i += 3)
    {
        Palettes.PaletteChanges = i;
        CheckCase(&Palettes, 8);
    }
    CheckWrittenFile();
    return HOST_CHECK_DONE();
}
