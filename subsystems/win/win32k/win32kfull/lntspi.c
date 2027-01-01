/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The settings the LiberNT theme engine publishes through its private SystemParametersInfo range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_LNT_SETTINGS_SESSION
{
    LNTMENUMETRICS Menu;
    LNTSCROLLMETRICS Scroll;
    LNTWINDOWSHADOW Shadow;
    LNTMENUGLASS Glass;
    LNTMENUARROW Arrow;
} W32K_LNT_SETTINGS_SESSION, *PW32K_LNT_SETTINGS_SESSION;

W32K_DEFINE_SESSION_PART(W32kLntSettingsSession, W32K_LNT_SETTINGS_SESSION, NULL);

#define W32kLntSettingsSessionOf() W32K_FULL_SESSION(W32kLntSettingsSession, W32K_LNT_SETTINGS_SESSION)

static
PW32K_LNT_SETTINGS_SESSION
W32kLntSettings(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kLntSettingsSessionOf();
}

const LNTMENUMETRICS *
W32kLntMenuMetrics(VOID)
{
    return &W32kLntSettings()->Menu;
}

const LNTMENUGLASS *
W32kLntMenuGlass(VOID)
{
    return &W32kLntSettings()->Glass;
}

const LNTMENUARROW *
W32kLntMenuArrow(VOID)
{
    return &W32kLntSettings()->Arrow;
}

const LNTSCROLLMETRICS *
W32kLntScrollMetrics(VOID)
{
    return &W32kLntSettings()->Scroll;
}

const LNTWINDOWSHADOW *
W32kLntWindowShadow(VOID)
{
    return &W32kLntSettings()->Shadow;
}

static
BOOLEAN
W32kSetLntMenuMetrics(
    _Inout_ PW32K_LNT_SETTINGS_SESSION Settings,
    _In_ const LNTMENUMETRICS *Metrics)
{
    const INT Values[] =
    {
        Metrics->iItemHeight, Metrics->iItemPadding, Metrics->iIconGap, Metrics->iPadding,
        Metrics->iSeparatorHeight, Metrics->iMinWidth, Metrics->iRadius, Metrics->iItemRadius,
    };
    ULONG Index;

    C_ASSERT(sizeof(Values) == sizeof(LNTMENUMETRICS) - FIELD_OFFSET(LNTMENUMETRICS, iItemHeight));

    if (Metrics->cbSize != sizeof(*Metrics))
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        if (Values[Index] < 0 || Values[Index] > LNT_MENU_METRIC_MAX)
            return FALSE;
    }
    if (Metrics->iItemHeight == 0)
        RtlZeroMemory(&Settings->Menu, sizeof(Settings->Menu));
    else
        Settings->Menu = *Metrics;
    Settings->Menu.cbSize = sizeof(Settings->Menu);
    return TRUE;
}

static
BOOLEAN
W32kSetLntScrollMetrics(
    _Inout_ PW32K_LNT_SETTINGS_SESSION Settings,
    _In_ const LNTSCROLLMETRICS *Metrics)
{
    if (Metrics->cbSize != sizeof(*Metrics) || (Metrics->bNoArrows != FALSE && Metrics->bNoArrows != TRUE) ||
        Metrics->iMinThumb < 0 || Metrics->iMinThumb > LNT_SCROLL_THUMB_MAX)
    {
        return FALSE;
    }
    Settings->Scroll = *Metrics;
    return TRUE;
}

static
BOOLEAN
W32kValidShadowLayer(
    _In_ const LNTSHADOWLAYER *Layer)
{
    return Layer->iOffsetY >= -LNT_SHADOW_OFFSET_MAX && Layer->iOffsetY <= LNT_SHADOW_OFFSET_MAX &&
           Layer->uBlur <= LNT_SHADOW_BLUR_MAX && Layer->uAlpha <= 255;
}

static
BOOLEAN
W32kSystemShadowLayer(
    _In_ const LNTSHADOWLAYER *Layer)
{
    return Layer->iOffsetY == 0 && Layer->uBlur == 0 && Layer->uAlpha == 0;
}

static
BOOLEAN
W32kSetLntWindowShadow(
    _Inout_ PW32K_LNT_SETTINGS_SESSION Settings,
    _In_ const LNTWINDOWSHADOW *Shadow)
{
    LNTWINDOWSHADOW Stored;
    BOOLEAN System = TRUE;
    ULONG Index;

    if (Shadow->cbSize != sizeof(*Shadow))
        return FALSE;
    for (Index = 0; Index < LNT_SHADOW_LAYERS; Index++)
    {
        if (!W32kValidShadowLayer(&Shadow->Active[Index]) || !W32kValidShadowLayer(&Shadow->Inactive[Index]))
            return FALSE;
        System = System && W32kSystemShadowLayer(&Shadow->Active[Index]) && W32kSystemShadowLayer(&Shadow->Inactive[Index]);
    }
    if (System)
        RtlZeroMemory(&Stored, sizeof(Stored));
    else
        Stored = *Shadow;
    Stored.cbSize = sizeof(Stored);
    if (!RtlEqualMemory(&Settings->Shadow, &Stored, sizeof(Stored)))
    {
        Settings->Shadow = Stored;
        W32kCompositionDesktopChanged();
    }
    return TRUE;
}

static
BOOLEAN
W32kSetLntMenuGlass(
    _Inout_ PW32K_LNT_SETTINGS_SESSION Settings,
    _In_ const LNTMENUGLASS *Glass)
{
    ULONG Column;
    ULONG Row;

    if (Glass->cbSize != sizeof(*Glass) || Glass->ulWindowLuma > LNT_GLASS_LUMA_MAX)
        return FALSE;
    if (Glass->ulGlass != 0 && (Glass->rcGrid.right <= Glass->rcGrid.left || Glass->rcGrid.bottom <= Glass->rcGrid.top))
        return FALSE;
    for (Row = 0; Row < LNT_GLASS_GRID_ROWS; Row++)
    {
        for (Column = 0; Column < LNT_GLASS_GRID_COLUMNS; Column++)
        {
            if (Glass->bLuma[Row][Column] > LNT_GLASS_LUMA_MAX / 4)
                return FALSE;
        }
    }
    if (Glass->ulGlass == 0)
        RtlZeroMemory(&Settings->Glass, sizeof(Settings->Glass));
    else
        Settings->Glass = *Glass;
    Settings->Glass.cbSize = sizeof(Settings->Glass);
    return TRUE;
}

static
BOOLEAN
W32kSetLntMenuArrow(
    _Inout_ PW32K_LNT_SETTINGS_SESSION Settings,
    _In_ const LNTMENUARROW *Arrow)
{
    if (Arrow->cbSize != sizeof(*Arrow) || Arrow->iSize < 0 || Arrow->iSize > LNT_MENU_ARROW_MAX)
        return FALSE;
    if (Arrow->iSize == 0)
        RtlZeroMemory(&Settings->Arrow, sizeof(Settings->Arrow));
    else
        Settings->Arrow = *Arrow;
    Settings->Arrow.cbSize = sizeof(Settings->Arrow);
    return TRUE;
}

static
VOID
W32kGetLntSetting(
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ const VOID *Setting,
    _In_ ULONG Size)
{
    ASSERT(Size >= sizeof(UINT));

    RtlCopyMemory(Buffer, Setting, Size);
    *(PUINT)Buffer = Size;
}

/* win32kbase captures the caller's structure and calls this with the user lock held exclusively */
BOOLEAN
NTAPI
W32kPrivateSystemParameter(
    _In_ UINT Action,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    PW32K_LNT_SETTINGS_SESSION Settings;
    BOOLEAN Valid;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Action >= SPI_LNT_FIRST);
    ASSERT(Action <= SPI_LNT_LAST);

    Settings = W32kLntSettings();
    switch (Action)
    {
        case SPI_LNTREGISTERPOWERNOTIFY:
            ASSERT(Size == sizeof(LNTPOWERNOTIFY));
            return W32kRegisterPowerNotify(Buffer);
        case SPI_LNTUNREGISTERPOWERNOTIFY:
            ASSERT(Size == sizeof(LNTPOWERNOTIFY));
            return W32kUnregisterPowerNotify(Buffer);
        case SPI_GETLNTMENUMETRICS:
            ASSERT(Size == sizeof(Settings->Menu));
            W32kGetLntSetting(Buffer, &Settings->Menu, Size);
            return TRUE;
        case SPI_GETLNTSCROLLMETRICS:
            ASSERT(Size == sizeof(Settings->Scroll));
            W32kGetLntSetting(Buffer, &Settings->Scroll, Size);
            return TRUE;
        case SPI_GETLNTWINDOWSHADOW:
            ASSERT(Size == sizeof(Settings->Shadow));
            W32kGetLntSetting(Buffer, &Settings->Shadow, Size);
            return TRUE;
        case SPI_GETLNTMENUGLASS:
            ASSERT(Size == sizeof(Settings->Glass));
            W32kGetLntSetting(Buffer, &Settings->Glass, Size);
            return TRUE;
        case SPI_GETLNTMENUARROW:
            ASSERT(Size == sizeof(Settings->Arrow));
            W32kGetLntSetting(Buffer, &Settings->Arrow, Size);
            return TRUE;
        case SPI_SETLNTMENUMETRICS:
            ASSERT(Size == sizeof(LNTMENUMETRICS));
            Valid = W32kSetLntMenuMetrics(Settings, Buffer);
            break;
        case SPI_SETLNTSCROLLMETRICS:
            ASSERT(Size == sizeof(LNTSCROLLMETRICS));
            Valid = W32kSetLntScrollMetrics(Settings, Buffer);
            break;
        case SPI_SETLNTWINDOWSHADOW:
            ASSERT(Size == sizeof(LNTWINDOWSHADOW));
            Valid = W32kSetLntWindowShadow(Settings, Buffer);
            break;
        case SPI_SETLNTMENUGLASS:
            ASSERT(Size == sizeof(LNTMENUGLASS));
            Valid = W32kSetLntMenuGlass(Settings, Buffer);
            break;
        case SPI_SETLNTMENUARROW:
            ASSERT(Size == sizeof(LNTMENUARROW));
            Valid = W32kSetLntMenuArrow(Settings, Buffer);
            break;
        default:
            W32kSetLastError(ERROR_INVALID_SPI_VALUE);
            return FALSE;
    }
    if (!Valid)
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    return Valid;
}
