/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Palette changes and records of new video files, and streams edited out of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>
#include <windows.h>
#include <ole2.h>
#include <vfw.h>
#include "dll/win32/avifil32/avifile_private.h"
#include "wine/debug.h"
#include "memmio.h"

#define CHECK HOST_CHECK_MSG
#include "modules/rostests/apitests/avifil32/palcases.h"

const IID IID_IUnknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IPersistFile = { 0x0000010B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IAVIFile = { 0x00020020, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IAVIStream = { 0x00020021, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IGetFrame = { 0x00020023, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IAVIEditStream = { 0x00020024, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const CLSID CLSID_AVIFile = { 0x00020000, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

HMODULE AVIFILE_hModule;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)Source; (void)Function; (void)Line; (void)Format;
    return 0;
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

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    return lstrcpynW(Target, Source, lstrlenW(Source) + 1);
}

LPWSTR WINAPI lstrcatW(LPWSTR Target, LPCWSTR Source)
{
    lstrcpyW(Target + lstrlenW(Target), Source);
    return Target;
}

LPCWSTR AVIFILE_BasenameW(LPCWSTR FileName)
{
    return FileName;
}

INT WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, INT Size)
{
    (void)Instance; (void)Id;
    HOST_CHECK(Size > 1);
    Buffer[0] = 'V';
    Buffer[1] = 0;
    return 1;
}

INT WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    (void)Format;
    Buffer[0] = 'N';
    Buffer[1] = 0;
    return 1;
}

INT WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWSTR Text, INT Size, LPSTR Buffer, INT BufferSize,
                               LPCSTR Default, LPBOOL Used)
{
    INT i;

    (void)CodePage; (void)Flags; (void)Size; (void)Default; (void)Used;
    for (i = 0; i <= lstrlenW(Text) && i < BufferSize; i++)
        Buffer[i] = (CHAR)Text[i];
    return i;
}

INT WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, LPCSTR Text, INT Size, LPWSTR Buffer, INT BufferSize)
{
    INT i;

    (void)CodePage; (void)Flags; (void)Size;
    for (i = 0; i <= (INT)strlen(Text) && i < BufferSize; i++)
        Buffer[i] = (BYTE)Text[i];
    return i;
}

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    return Denominator ? (INT)((LONGLONG)Number * Numerator / Denominator) : -1;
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

LRESULT VFWAPI ICSendMessage(HIC Compressor, UINT Message, DWORD_PTR First, DWORD_PTR Second)
{
    (void)Message; (void)First; (void)Second;
    HOST_CHECK(Compressor == NULL);
    return ICERR_BADHANDLE;
}

HMMIO WINAPI mmioOpenW(LPWSTR Name, LPMMIOINFO Info, DWORD Flags)
{
    (void)Name; (void)Info;
    if (Flags & OF_CREATE)
    {
        memset(FileData, 0, sizeof(FileData));
        FileSize = 0;
    }
    Position = 0;
    return TEST_FILE;
}

static void OnAbort(int Signal)
{
    (void)Signal;
    HOST_CHECK_MSG(FALSE, "assertion failed");
    exit(HOST_CHECK_DONE());
}

static const HEADER_CASE *Header;

static PAVIFILE OpenFileMode(UINT Mode)
{
    static const WCHAR Name[] = { 'a', '.', 'a', 'v', 'i', 0 };
    IPersistFile *Persist = NULL;
    PAVIFILE File = NULL;
    HRESULT Result;

    Result = AVIFILE_CreateAVIFile(NULL, &IID_IAVIFile, (void **)&File);
    HOST_CHECK_MSG(Result == S_OK, "no file object: %#x", (unsigned)Result);
    Result = IAVIFile_QueryInterface(File, &IID_IPersistFile, (void **)&Persist);
    HOST_CHECK_MSG(Result == S_OK, "no persistent file: %#x", (unsigned)Result);
    Result = IPersistFile_Load(Persist, Name, Mode);
    HOST_CHECK_MSG(Result == (Header ? Header->Open : AVIERR_OK), "load returned %#x", (unsigned)Result);
    IPersistFile_Release(Persist);
    if (SUCCEEDED(Result))
        return File;
    AVIFileRelease(File);
    return NULL;
}

static void CheckReadBack(UINT Mode, DWORD Type, VOID (*Check)(PAVISTREAM))
{
    PAVIFILE File = OpenFileMode(Mode);
    PAVISTREAM Stream = NULL;
    HRESULT Result;

    if (!File)
        return;
    Result = AVIFileGetStream(File, &Stream, Type, 0);
    HOST_CHECK_MSG(Result == AVIERR_OK, "no stream: %#x", (unsigned)Result);
    if (SUCCEEDED(Result))
    {
        Check(Stream);
        AVIStreamRelease(Stream);
    }
    AVIFileRelease(File);
}

static void CheckAppendedFrames(PAVISTREAM Stream)
{
    UpdateVideo(Stream);
    CheckFormat("open updated file", Stream, 0, 0x10, AVIERR_OK);
    CheckFormat("open updated file", Stream, 5, 0xD0, AVIERR_OK);
    CheckFormat("open updated file", Stream, 4, 0xA0, AVIERR_OK);
}

static void AppendNextChange(PAVISTREAM Stream)
{
    WritePalette(Stream, 6, 0x30);
    WriteFrame(Stream, 6, 'g', AVIIF_KEYFRAME);
}

static void CheckNextChange(PAVISTREAM Stream)
{
    CheckFormat("changes in a row", Stream, 5, 0xD0, AVIERR_OK);
    CheckFormat("changes in a row", Stream, 6, 0x30, AVIERR_OK);
}

static void CheckSoundEnd(PAVISTREAM Stream)
{
    HOST_CHECK(AVIStreamFindSample(Stream, RECORDS * SOUND_SAMPLES, FIND_NEXT | FIND_KEY) == -1);
}

static void CheckEditedParts(PAVISTREAM Source)
{
    static const EDIT_STEP Steps[] =
    {
        { 'k', 1, 3, 0, "abcd", "bcd", 0, 0 },
        { 'p', 0, 2, 1, "cdabcd", NULL, 1, 1 },
        { 'k', 1, 4, 0, "cdabcd", "dabc", 1, 1 },
        { 'p', 3, 2, 1, "cdaabbcd", NULL, 2, 1 },
        { 0 }
    };
    static const char Doubled[] = "aabcdbcd";
    PAVISTREAM Stream = NULL, Part = NULL;
    LONG Start = 1, Length = -1;

    CheckEdits("parts", Source, Steps);

    HOST_CHECK(CreateEditableStream(&Stream, Source) == AVIERR_OK);
    HOST_CHECK(EditStreamPaste(Stream, &Start, &Length, Stream, 0, -1) == AVIERR_OK);
    HOST_CHECK_MSG(Length == 4, "pasted %d frames", (int)Length);
    CheckFrames("pasted into itself", Stream, Doubled);

    Start = 0;
    Length = 8;
    HOST_CHECK(EditStreamCut(Stream, &Start, &Length, &Part) == AVIERR_OK);
    HOST_CHECK(AVIStreamLength(Stream) == 0);
    HOST_CHECK(EditStreamPaste(Stream, &Start, &Length, Part, 0, -1) == AVIERR_OK);
    CheckFrames("pasted into nothing", Stream, Doubled);
    AVIStreamRelease(Part);
    AVIStreamRelease(Stream);
}

static void CheckManyParts(PAVISTREAM Source)
{
    PAVISTREAM Stream = NULL;
    LONG Start, Length, i;
    BYTE Frame[FRAME_BYTES];

    HOST_CHECK(CreateEditableStream(&Stream, Source) == AVIERR_OK);
    for (i = 0; i < 400; i++)
    {
        Start = 1;
        Length = 1;
        HOST_CHECK(EditStreamPaste(Stream, &Start, &Length, Source, i & 1 ? 3 : 1, 1) == AVIERR_OK);
    }
    HOST_CHECK_MSG(AVIStreamLength(Stream) == 404, "%d frames", (int)AVIStreamLength(Stream));
    for (i = 0; i < 404; i++)
    {
        HOST_CHECK(AVIStreamRead(Stream, i, 1, Frame, sizeof(Frame), NULL, NULL) == AVIERR_OK);
        HOST_CHECK_MSG(Frame[0] == (i == 0 ? 'a' : i > 400 ? 'a' + i - 400 : i & 1 ? 'd' : 'b'), "frame %d is %c", (int)i, Frame[0]);
    }
    AVIStreamRelease(Stream);
}

static void CheckChangedHeader(PAVISTREAM Stream)
{
    CheckHeader(Stream, Header);
}

int main(void)
{
    static const PARTIAL_CHANGE *Change;
    PAVISTREAM Stream;
    PAVIFILE File;
    UINT i;

    signal(SIGABRT, OnAbort);

    File = OpenFileMode(OF_CREATE | OF_READWRITE);
    WriteVideo(File, TRUE);
    AVIFileRelease(File);
    CheckIndex("palette changes", FileData, FileSize, VIDEO_INDEX);
    CheckReadBack(OF_READ, streamtypeVIDEO, CheckReadVideo);
    CheckReadBack(OF_READ, streamtypeVIDEO, CheckDeltaFrame);
    CheckReadBack(OF_READWRITE, streamtypeVIDEO, CheckAppendedFrames);
    CheckIndex("updated file", FileData, FileSize, UPDATED_INDEX);
    CheckReadBack(OF_READ, streamtypeVIDEO, CheckUpdatedVideo);
    CheckReadBack(OF_READWRITE, streamtypeVIDEO, AppendNextChange);
    CheckReadBack(OF_READ, streamtypeVIDEO, CheckNextChange);

    File = OpenFileMode(OF_CREATE | OF_READWRITE);
    WriteVideo(File, FALSE);
    AVIFileRelease(File);
    for (i = 0; i < ARRAYSIZE(PartialChanges); i++)
    {
        Change = &PartialChanges[i];
        SetPartialChange(FileData, FileSize, Change);
        File = OpenFileMode(OF_READ);
        if (File && SUCCEEDED(AVIFileGetStream(File, &Stream, streamtypeVIDEO, 0)))
        {
            CheckPartialChange(Stream, Change);
            AVIStreamRelease(Stream);
        }
        if (File)
            AVIFileRelease(File);
    }
    for (i = 0; i < ARRAYSIZE(HeaderCases); i++)
    {
        SetHeader(FileData, FileSize, &HeaderCases[i]);
        Header = &HeaderCases[i];
        CheckReadBack(OF_READ, streamtypeVIDEO, CheckChangedHeader);
    }
    Header = NULL;

    for (i = 0; i < 2; i++)
    {
        File = OpenFileMode(OF_CREATE | OF_READWRITE);
        WriteRecords(File, i == 0);
        AVIFileRelease(File);
        CheckIndex(i ? "open record" : "records", FileData, FileSize, RECORD_INDEX);
        CheckReadBack(OF_READ, streamtypeAUDIO, CheckReadSound);
        CheckReadBack(OF_READ, streamtypeAUDIO, CheckSoundEnd);
    }

    for (i = 0; i < 2; i++)
    {
        Plain = i;
        File = OpenFileMode(OF_CREATE | OF_READWRITE);
        WriteVideo(File, FALSE);
        AVIFileRelease(File);
        CheckReadBack(OF_READ, streamtypeVIDEO, CheckEditedStreams);
        CheckReadBack(OF_READ, streamtypeVIDEO, CheckEditedParts);
        CheckReadBack(OF_READ, streamtypeVIDEO, CheckManyParts);
    }
    return HOST_CHECK_DONE();
}
