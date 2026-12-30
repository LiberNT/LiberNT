/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A text extent uses one value of the break count, which the program can change at any time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>
#include <hostrt.h>
#include <setjmp.h>

static DC Dc;
static DC_ATTR Attributes;
static jmp_buf Measured;
static int Changes;

int _wtoi(const WCHAR *String);

#undef FLOATOBJ_MulLong
#define FLOATOBJ_MulLong(Float, Value) (Attributes.cBreak = 0, Changes++)
#include "subsystems/win/win32k/gdi/ntgdi/freetype.c"

SPIVALUES gspv;
static SERVERINFO ServerInfo;
PSERVERINFO gpsi = &ServerInfo;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID)
{
    static PROCESSINFO Process;

    return &Process;
}

INT IntNormalizeAngle(INT nTenthsOfDegrees)
{
    return nTenthsOfDegrees;
}

VOID NTAPI ExEnterCriticalRegionAndAcquireFastMutexUnsafe(PFAST_MUTEX Mutex)
{
    longjmp(Measured, 1);
}

int main(void)
{
    static TEXTOBJ Text;
    static FONTGDI Font;
    static SHARED_FACE Face;
    static FT_FaceRec FaceRecord;
    static FAST_MUTEX Mutex;
    SIZE Size;
    INT Fit;

    g_FreeTypeLock = &Mutex;
    Face.Face = &FaceRecord;
    Font.SharedFace = &Face;
    Text.Font = &Font.FontObj;
    Dc.pdcattr = &Attributes;
    Attributes.iGraphicsMode = GM_COMPATIBLE;
    Attributes.cBreak = 3;
    Attributes.lBreakExtra = 30;
    if (!setjmp(Measured))
        TextIntGetTextExtentPoint(&Dc, &Text, L"a b", 3, 0, &Fit, NULL, &Size, 0);
    HOST_CHECK_MSG(Changes != 0, "the break count did not change while the text was measured");
    return HOST_CHECK_DONE();
}
