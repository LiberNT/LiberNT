/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video player converts frames and times of long and broken files without wrapping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/win32/mciavi32/info.c"
#include <hostcheck.h>

#define DIVIDED_BY_ZERO 0x0BADD1

typedef struct _TIME_CASE
{
    DWORD MicroSecPerFrame;
    DWORD Frame;
    DWORD Time;
    DWORD SeekTime;
    DWORD SeekFrame;
} TIME_CASE;

static const TIME_CASE Cases[] =
{
    { 40000, 3, 120, 80, 2 },
    { 33367, 3, 101, 67, 2 },
    { 33367, 3, 101, 66, 1 },
    { 40000, 200000, 8000000, 7200000, 180000 },
    { 33367, 200000, 6673400, 7200000, 215782 },
    { 1000, 5, 5, 5, 5 },
    { 300, 5, 1, 1, 4 },
    { 2000000000, 3, 6000000, 4500000, 2 },
    { 2000000000, 3, 6000000, 1999999, 0 },
    { 0, 3, 0, 80, 0x80000000 },
};

static sigjmp_buf DivideError;

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

static DWORD FrameOfTime(WINE_MCIAVI *Player, DWORD Time)
{
    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return MCIAVI_ConvertTimeFormatToFrame(Player, Time);
}

int main(void)
{
    static WINE_MCIAVI Player;
    DWORD Resource, Result;
    ULONG Index;

    signal(SIGFPE, OnDivideError);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const TIME_CASE *Case = &Cases[Index];

        Player.mah.dwMicroSecPerFrame = Case->MicroSecPerFrame;
        Player.dwMciTimeFormat = MCI_FORMAT_MILLISECONDS;
        Result = MCIAVI_ConvertFrameToTimeFormat(&Player, Case->Frame, &Resource);
        HOST_CHECK_MSG(Result == Case->Time, "%u us: frame %u is at %u ms, expected %u",
                       (unsigned int)Case->MicroSecPerFrame, (unsigned int)Case->Frame, (unsigned int)Result,
                       (unsigned int)Case->Time);
        Result = FrameOfTime(&Player, Case->SeekTime);
        HOST_CHECK_MSG(Result == Case->SeekFrame, "%u us: %u ms is frame %u, expected %u",
                       (unsigned int)Case->MicroSecPerFrame, (unsigned int)Case->SeekTime, (unsigned int)Result,
                       (unsigned int)Case->SeekFrame);

        Player.dwMciTimeFormat = MCI_FORMAT_FRAMES;
        HOST_CHECK(MCIAVI_ConvertFrameToTimeFormat(&Player, Case->Frame, &Resource) == Case->Frame);
        HOST_CHECK(FrameOfTime(&Player, Case->SeekTime) == Case->SeekTime);
    }
    return HOST_CHECK_DONE();
}
