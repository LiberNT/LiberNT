/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The CD audio driver uses a table of contents only when its tracks are numbered in order and fit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/mcicda/mcicda.c"
#include <hostcheck.h>
#include <string.h>

#define DEVICE 1
#define TRACK_FRAMES (60 * CDFRAMES_PERSEC)

static WINE_MCICDAUDIO Driver;
static CDROM_TOC Disc;

DWORD_PTR WINAPI mciGetDriverData(MCIDEVICEID Device)
{
    return Device == DEVICE ? (DWORD_PTR)&Driver : 0;
}

BOOL WINAPI DeviceIoControl(HANDLE Device, DWORD Code, LPVOID Input, DWORD InputSize, LPVOID Output,
                            DWORD OutputSize, LPDWORD Returned, LPOVERLAPPED Overlapped)
{
    if (Code != IOCTL_CDROM_READ_TOC || OutputSize < sizeof(Disc))
        return FALSE;
    memcpy(Output, &Disc, sizeof(Disc));
    *Returned = sizeof(Disc);
    return TRUE;
}

static DWORD LastError;

DWORD WINAPI GetLastError(void)
{
    return LastError;
}

void WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *Format, ...)
{
    return "";
}

static void
FillDisc(UCHAR First, UCHAR Last)
{
    UINT Index;

    memset(&Disc, 0xff, sizeof(Disc));
    Disc.FirstTrack = First;
    Disc.LastTrack = Last;
    for (Index = 0; Index < MAXIMUM_NUMBER_TRACKS; Index++)
    {
        Disc.TrackData[Index].Control = 0;
        Disc.TrackData[Index].TrackNumber = First + Index > Last ? 0xaa : (UCHAR)(First + Index);
        Disc.TrackData[Index].Address[0] = 0;
        Disc.TrackData[Index].Address[1] = (UCHAR)Index;
        Disc.TrackData[Index].Address[2] = 2;
        Disc.TrackData[Index].Address[3] = 0;
    }
}

static DWORD
QueryStatus(DWORD Item, DWORD Flags, DWORD Track, DWORD_PTR *Value)
{
    MCI_STATUS_PARMS Request = { 0 };
    DWORD Result;

    LastError = 0;
    Request.dwItem = Item;
    Request.dwTrack = Track;
    Result = MCICDA_Status(DEVICE, MCI_STATUS_ITEM | Flags, &Request);
    *Value = Request.dwReturn;
    return LOWORD(Result);
}

static void
CheckTracks(const char *Name, DWORD ExpectedResult, DWORD ExpectedTracks)
{
    DWORD_PTR Value;
    DWORD Result;

    Result = QueryStatus(MCI_STATUS_NUMBER_OF_TRACKS, 0, 0, &Value);
    HOST_CHECK_MSG(Result == ExpectedResult, "%s: the track count returned %u, expected %u",
                   Name, (unsigned)Result, (unsigned)ExpectedResult);
    if (Result == 0)
        HOST_CHECK_MSG(Value == ExpectedTracks, "%s: %u tracks, expected %u",
                       Name, (unsigned)Value, (unsigned)ExpectedTracks);

    Result = QueryStatus(MCI_STATUS_LENGTH, 0, 0, &Value);
    HOST_CHECK_MSG(Result == ExpectedResult, "%s: the length returned %u, expected %u",
                   Name, (unsigned)Result, (unsigned)ExpectedResult);
    if (Result == 0)
        HOST_CHECK_MSG(MCI_MSF_MINUTE(Value) == ExpectedTracks - 1 && MCI_MSF_SECOND(Value) == 59 &&
                       MCI_MSF_FRAME(Value) == 74, "%s: the length is %02u:%02u:%02u", Name,
                       MCI_MSF_MINUTE(Value), MCI_MSF_SECOND(Value), MCI_MSF_FRAME(Value));
}

static void
CheckIdentity(const char *Name, DWORD Expected)
{
    MCI_INFO_PARMSW Request = { 0 };
    WCHAR Text[32];
    DWORD Result;

    LastError = 0;
    Request.lpstrReturn = Text;
    Request.dwRetSize = ARRAY_SIZE(Text);
    Result = MCICDA_Info(DEVICE, MCI_INFO_MEDIA_IDENTITY, &Request);
    HOST_CHECK_MSG(Result == Expected, "%s: the identity returned %u, expected %u",
                   Name, (unsigned)Result, (unsigned)Expected);
}

static void
CheckRefused(const char *Name)
{
    DWORD Frame, Result;

    CheckTracks(Name, MCIERR_HARDWARE, 0);
    CheckIdentity(Name, MCIERR_HARDWARE);

    Driver.dwTimeFormat = MCI_FORMAT_TMSF;
    Frame = MCICDA_CalcFrame(&Driver, MCI_MAKE_TMSF(100, 0, 1, 0));
    HOST_CHECK_MSG(Frame == 0, "%s: track 100 starts at frame %u", Name, (unsigned)Frame);
    Result = 0;
    Frame = MCICDA_CalcTime(&Driver, MCI_FORMAT_TMSF, TRACK_FRAMES, &Result);
    HOST_CHECK_MSG(Frame == 0 && Result == 0, "%s: a frame of the disc is at %08x", Name, (unsigned)Frame);
    Driver.dwTimeFormat = MCI_FORMAT_MSF;
}

int main(void)
{
    Driver.nUseCount = 1;
    Driver.dwTimeFormat = MCI_FORMAT_MSF;

    FillDisc(1, 3);
    CheckTracks("three tracks", 0, 3);
    FillDisc(5, 7);
    CheckTracks("tracks from five", 0, 3);
    FillDisc(1, 99);
    CheckTracks("a full disc", 0, 99);

    FillDisc(1, 255);
    CheckTracks("a last track of 255", 0, 99);
    FillDisc(1, 3);
    Disc.LastTrack = 255;
    CheckRefused("three tracks and a last track of 255");
    FillDisc(1, 3);
    Disc.LastTrack = 100;
    CheckRefused("three tracks and a last track of 100");
    FillDisc(1, 3);
    Disc.TrackData[1].TrackNumber = 7;
    CheckRefused("a track out of order");
    FillDisc(0, 3);
    CheckRefused("a first track of zero");
    FillDisc(5, 3);
    CheckRefused("a last track before the first");
    FillDisc(1, 0);
    CheckRefused("no track");
    return HOST_CHECK_DONE();
}
