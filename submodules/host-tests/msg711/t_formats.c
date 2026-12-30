/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The G.711 codec opens a stream only for formats that do not contradict themselves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msg711.acm/msg711.c"
#include "modules/rostests/apitests/msacm32/g711cases.h"
#include <hostcheck.h>

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return malloc(Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }

static LRESULT Send(ACMDRVSTREAMINSTANCE *Stream, UINT Message, void *Parameter)
{
    return G711_DriverProc(1, NULL, Message, (LPARAM)Stream, (LPARAM)Parameter);
}

static void CheckConvert(ACMDRVSTREAMINSTANCE *Stream, const char *Name)
{
    ACMDRVSTREAMSIZE Size = { sizeof(Size), ACM_STREAMSIZEF_SOURCE, 480 };
    ACMDRVSTREAMHEADER Header = { sizeof(Header) };

    HOST_CHECK(Send(Stream, ACMDM_STREAM_SIZE, &Size) == MMSYSERR_NOERROR);
    Header.cbSrcLength = Size.cbSrcLength;
    Header.pbSrc = calloc(1, Size.cbSrcLength);
    Header.cbDstLength = Size.cbDstLength;
    Header.pbDst = calloc(1, Size.cbDstLength);
    HOST_CHECK(Send(Stream, ACMDM_STREAM_CONVERT, &Header) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Header.cbSrcLengthUsed == Size.cbSrcLength && Header.cbDstLengthUsed == Size.cbDstLength,
                   "%s: %u of %u bytes read, %u of %u written", Name, Header.cbSrcLengthUsed, Size.cbSrcLength,
                   Header.cbDstLengthUsed, Size.cbDstLength);
    free(Header.pbSrc);
    free(Header.pbDst);
}

static void CheckOpen(const G711_CASE *Case, BOOL AsTarget, BOOL Other)
{
    WAVEFORMATEX Format = Case->Format, Partner = G711Partner(&Case->Format, Other);
    PCMWAVEFORMAT *Short = malloc(sizeof(*Short));
    WAVEFORMATEX *Tested = &Format;
    ACMDRVSTREAMINSTANCE Stream = { sizeof(Stream) };
    LRESULT Expected = Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    LRESULT Result;

    /* A PCM format may end before cbSize */
    if (Format.wFormatTag == WAVE_FORMAT_PCM)
        Tested = memcpy(Short, &Format, sizeof(*Short));
    Stream.pwfxSrc = AsTarget ? &Partner : Tested;
    Stream.pwfxDst = AsTarget ? Tested : &Partner;
    Result = Send(&Stream, ACMDM_STREAM_OPEN, NULL);
    HOST_CHECK_MSG(Result == Expected, "%s, target %d, tag %u: returned %u, expected %u", Case->Name, AsTarget,
                   Partner.wFormatTag, (unsigned)Result, (unsigned)Expected);
    if (Result == MMSYSERR_NOERROR)
    {
        CheckConvert(&Stream, Case->Name);
        HOST_CHECK(Send(&Stream, ACMDM_STREAM_CLOSE, NULL) == MMSYSERR_NOERROR);
    }
    free(Short);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(G711Cases); Index++)
    {
        CheckOpen(&G711Cases[Index], FALSE, FALSE);
        CheckOpen(&G711Cases[Index], TRUE, FALSE);
        if (G711Cases[Index].Format.wFormatTag == WAVE_FORMAT_PCM)
            continue;
        CheckOpen(&G711Cases[Index], FALSE, TRUE);
        CheckOpen(&G711Cases[Index], TRUE, TRUE);
    }
    return HOST_CHECK_DONE();
}
