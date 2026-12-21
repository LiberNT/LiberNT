/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The theme engine's private settings: their checks, the system default they fall back to, the redraw
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/lntspi.c"
#include <hostrt.h>

#include "session.h"

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kLntSettingsSessionPart };
static LONG LockDepth;
static ULONG LastError;
static ULONG Redraws;
static LNTMENUGLASS Glass;
static LNTMENUARROW Arrow;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }

VOID W32kCompositionDesktopChanged(VOID)
{
    HOST_CHECK(LockDepth == 1);
    Redraws++;
}

static BOOLEAN Call(UINT Action, PVOID Buffer, ULONG Size)
{
    BOOLEAN Result;

    LastError = 0;
    LockDepth++;
    Result = W32kPrivateSystemParameter(Action, Buffer, Size);
    LockDepth--;
    return Result;
}

static BOOLEAN Refused(UINT Action, PVOID Buffer, ULONG Size)
{
    return !Call(Action, Buffer, Size) && LastError == ERROR_INVALID_PARAMETER;
}

static VOID TestMenuMetrics(VOID)
{
    LNTMENUMETRICS Metrics = { sizeof(Metrics), 32, 10, 12, 4, 9, 192, 8, 4 };
    LNTMENUMETRICS Read;

    RtlZeroMemory(&Read, sizeof(Read));
    HOST_CHECK(Call(SPI_GETLNTMENUMETRICS, &Read, sizeof(Read)));
    HOST_CHECK_MSG(Read.cbSize == sizeof(Read) && Read.iItemHeight == 0, "the session starts with theme menu metrics");
    HOST_CHECK(Call(SPI_SETLNTMENUMETRICS, &Metrics, sizeof(Metrics)));
    HOST_CHECK_MSG(Call(SPI_GETLNTMENUMETRICS, &Read, sizeof(Read)) && RtlEqualMemory(&Read, &Metrics, sizeof(Read)),
                   "the theme menu metrics do not read back");

    Metrics.iMinWidth = LNT_MENU_METRIC_MAX + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUMETRICS, &Metrics, sizeof(Metrics)), "a metric over the limit is taken");
    Metrics.iMinWidth = 192;
    Metrics.iIconGap = -1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUMETRICS, &Metrics, sizeof(Metrics)), "a negative metric is taken");
    Metrics.iIconGap = 12;
    Metrics.cbSize = sizeof(Metrics) - 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUMETRICS, &Metrics, sizeof(Metrics)), "a short structure is taken");
    HOST_CHECK(Call(SPI_GETLNTMENUMETRICS, &Read, sizeof(Read)) && Read.iMinWidth == 192 && Read.iIconGap == 12);

    Metrics.cbSize = sizeof(Metrics);
    Metrics.iItemHeight = 0;
    HOST_CHECK(Call(SPI_SETLNTMENUMETRICS, &Metrics, sizeof(Metrics)));
    HOST_CHECK(Call(SPI_GETLNTMENUMETRICS, &Read, sizeof(Read)));
    HOST_CHECK_MSG(Read.cbSize == sizeof(Read) && Read.iMinWidth == 0 && Read.iRadius == 0,
                   "metrics without an item height keep the theme's other values");
}

static VOID TestScrollMetrics(VOID)
{
    LNTSCROLLMETRICS Metrics = { sizeof(Metrics), TRUE, 36 };
    LNTSCROLLMETRICS Read;

    HOST_CHECK(Call(SPI_SETLNTSCROLLMETRICS, &Metrics, sizeof(Metrics)));
    HOST_CHECK(Call(SPI_GETLNTSCROLLMETRICS, &Read, sizeof(Read)) && Read.bNoArrows == TRUE && Read.iMinThumb == 36);
    Metrics.iMinThumb = LNT_SCROLL_THUMB_MAX + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTSCROLLMETRICS, &Metrics, sizeof(Metrics)), "a minimum thumb over the limit is taken");
    Metrics.iMinThumb = 36;
    Metrics.bNoArrows = 2;
    HOST_CHECK_MSG(Refused(SPI_SETLNTSCROLLMETRICS, &Metrics, sizeof(Metrics)), "an arrow switch other than TRUE or FALSE is taken");
    RtlZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    HOST_CHECK(Call(SPI_SETLNTSCROLLMETRICS, &Metrics, sizeof(Metrics)));
    LockDepth++;
    HOST_CHECK(!W32kLntScrollMetrics()->bNoArrows && W32kLntScrollMetrics()->iMinThumb == 0);
    LockDepth--;
}

static VOID TestWindowShadow(VOID)
{
    LNTWINDOWSHADOW Shadow = { sizeof(Shadow), { { 36, 90, 0x4D }, { 10, 26, 0x24 } }, { { 14, 36, 0x29 }, { 3, 8, 0x14 } } };
    LNTWINDOWSHADOW Read;

    Redraws = 0;
    HOST_CHECK(Call(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)));
    HOST_CHECK_MSG(Redraws == 1, "a new theme shadow does not redraw the screen");
    HOST_CHECK(Call(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)));
    HOST_CHECK_MSG(Redraws == 1, "the same theme shadow redraws the screen again");
    HOST_CHECK(Call(SPI_GETLNTWINDOWSHADOW, &Read, sizeof(Read)) && RtlEqualMemory(&Read, &Shadow, sizeof(Read)));

    Shadow.Active[0].uBlur = LNT_SHADOW_BLUR_MAX + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)), "a blur over the limit is taken");
    Shadow.Active[0].uBlur = 90;
    Shadow.Inactive[1].iOffsetY = -LNT_SHADOW_OFFSET_MAX - 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)), "an offset over the limit is taken");
    Shadow.Inactive[1].iOffsetY = 3;
    Shadow.Inactive[0].uAlpha = 256;
    HOST_CHECK_MSG(Refused(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)), "an alpha over 255 is taken");
    Shadow.Inactive[0].uAlpha = 0x29;
    Shadow.cbSize = sizeof(Shadow) - 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)), "a short structure is taken");
    HOST_CHECK_MSG(Redraws == 1, "a refused shadow redraws the screen");
    HOST_CHECK(Call(SPI_GETLNTWINDOWSHADOW, &Read, sizeof(Read)) && Read.Active[0].uBlur == 90 && Read.Inactive[1].iOffsetY == 3);

    RtlZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    HOST_CHECK(Call(SPI_SETLNTWINDOWSHADOW, &Shadow, sizeof(Shadow)));
    HOST_CHECK_MSG(Redraws == 2, "clearing the theme shadow does not redraw the screen");
    LockDepth++;
    HOST_CHECK(W32kLntWindowShadow()->Active[0].uBlur == 0 && W32kLntWindowShadow()->cbSize == sizeof(Shadow));
    LockDepth--;
}

static VOID TestMenuGlass(VOID)
{
    static LNTMENUGLASS Read;

    RtlZeroMemory(&Glass, sizeof(Glass));
    Glass.cbSize = sizeof(Glass);
    Glass.ulGlass = 0x12345678;
    Glass.crKey = RGB(1, 2, 3);
    Glass.ulWindowLuma = LNT_GLASS_LUMA_MAX;
    Glass.rcGrid.right = 64;
    Glass.rcGrid.bottom = 36;
    Glass.bLuma[35][63] = LNT_GLASS_LUMA_MAX / 4;
    HOST_CHECK(Call(SPI_SETLNTMENUGLASS, &Glass, sizeof(Glass)));
    HOST_CHECK(Call(SPI_GETLNTMENUGLASS, &Read, sizeof(Read)) && RtlEqualMemory(&Read, &Glass, sizeof(Read)));

    Glass.bLuma[35][63] = LNT_GLASS_LUMA_MAX / 4 + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUGLASS, &Glass, sizeof(Glass)), "a backdrop luminance over the limit is taken");
    Glass.bLuma[35][63] = 0;
    Glass.ulWindowLuma = LNT_GLASS_LUMA_MAX + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUGLASS, &Glass, sizeof(Glass)), "a window luminance over the limit is taken");
    Glass.ulWindowLuma = 0;
    Glass.rcGrid.right = 0;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUGLASS, &Glass, sizeof(Glass)), "glass over an empty grid is taken");

    Glass.ulGlass = 0;
    HOST_CHECK_MSG(Call(SPI_SETLNTMENUGLASS, &Glass, sizeof(Glass)), "turning the glass off needs a grid");
    HOST_CHECK(Call(SPI_GETLNTMENUGLASS, &Read, sizeof(Read)));
    HOST_CHECK_MSG(Read.cbSize == sizeof(Read) && Read.crKey == 0, "glass turned off keeps the theme's key");
}

static VOID TestMenuArrow(VOID)
{
    static LNTMENUARROW Read;

    RtlZeroMemory(&Arrow, sizeof(Arrow));
    Arrow.cbSize = sizeof(Arrow);
    Arrow.iSize = LNT_MENU_ARROW_MAX;
    Arrow.ulNormal[0] = 0xFF00C000;
    Arrow.ulDisabled[LNT_MENU_ARROW_MAX * LNT_MENU_ARROW_MAX - 1] = 0xFF808080;
    HOST_CHECK(Call(SPI_SETLNTMENUARROW, &Arrow, sizeof(Arrow)));
    HOST_CHECK(Call(SPI_GETLNTMENUARROW, &Read, sizeof(Read)) && RtlEqualMemory(&Read, &Arrow, sizeof(Read)));
    Arrow.iSize = LNT_MENU_ARROW_MAX + 1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUARROW, &Arrow, sizeof(Arrow)), "an arrow over the limit is taken");
    Arrow.iSize = -1;
    HOST_CHECK_MSG(Refused(SPI_SETLNTMENUARROW, &Arrow, sizeof(Arrow)), "a negative arrow size is taken");
    Arrow.iSize = 0;
    HOST_CHECK(Call(SPI_SETLNTMENUARROW, &Arrow, sizeof(Arrow)));
    HOST_CHECK(Call(SPI_GETLNTMENUARROW, &Read, sizeof(Read)));
    HOST_CHECK_MSG(Read.cbSize == sizeof(Read) && Read.iSize == 0 && Read.ulNormal[0] == 0,
                   "the system arrow keeps the theme's pixels");
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    TestMenuMetrics();
    TestScrollMetrics();
    TestWindowShadow();
    TestMenuGlass();
    TestMenuArrow();
    HOST_CHECK_MSG(!Call(SPI_LNT_LAST, &Arrow, sizeof(UINT)) && LastError == ERROR_INVALID_SPI_VALUE,
                   "an unknown private action is answered");
    HOST_CHECK(LockDepth == 0);
    return HOST_CHECK_DONE();
}
