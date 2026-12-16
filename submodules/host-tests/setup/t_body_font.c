/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup draws its body text in Tahoma and keeps the system message font for titles and other languages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* The host C library has its own timeval */
#define timeval setup_timeval
#include "base/setup/libernt/frame.c"
#undef timeval

static unsigned Checks, Failures;
static LANGID Language = 0x0409;
static LOGFONTW Created;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("check failed: %s\n", What); } } while (0)

LANGID WINAPI GetThreadUILanguage(VOID) { return Language; }
BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Param, PVOID Data, UINT Flags)
{
    NONCLIENTMETRICSW *Metrics = Data;
    memset(&Metrics->lfMessageFont, 0, sizeof(Metrics->lfMessageFont));
    Metrics->lfMessageFont.lfHeight = -12;
    Metrics->lfMessageFont.lfWeight = FW_NORMAL;
    wcscpy(Metrics->lfMessageFont.lfFaceName, L"Segoe UI");
    return Action == SPI_GETNONCLIENTMETRICS && Param == sizeof(*Metrics) && !Flags;
}
HDC WINAPI GetDC(HWND Window) { return (HDC)1; }
int WINAPI ReleaseDC(HWND Window, HDC Dc) { return 1; }
int WINAPI GetDeviceCaps(HDC Dc, int Index) { return 96; }
int WINAPI MulDiv(int a, int b, int c) { return (int)(((long long)a * b + c / 2) / c); }
HFONT WINAPI CreateFontIndirectW(CONST LOGFONTW *Font) { Created = *Font; return (HFONT)1; }

int main(void)
{
    CreateFrameFont(8, FW_NORMAL);
    CHECK(!wcscmp(Created.lfFaceName, L"Tahoma"), "English body text uses the hinted Tahoma");
    CHECK(Created.lfQuality == ANTIALIASED_QUALITY, "English body text keeps grayscale quality");
    CHECK(Created.lfHeight == -11, "body text stays at 8 points");
    CreateFrameFont(12, FW_BOLD);
    CHECK(!wcscmp(Created.lfFaceName, L"Segoe UI"), "the title keeps the system message font");
    CreateFrameFont(0, FW_BOLD);
    CHECK(!wcscmp(Created.lfFaceName, L"Segoe UI"), "the bold label keeps the system message font");
    Language = 0x0411;
    CreateFrameFont(8, FW_NORMAL);
    CHECK(!wcscmp(Created.lfFaceName, L"Yu Gothic UI"), "Japanese body text keeps its own face");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
