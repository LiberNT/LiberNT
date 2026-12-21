/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     System parameters, system metrics and system colours
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <ntstrsafe.h>

#define W32K_TAG_SPI 'yK3W'
#define W32K_SPI_VALUE_BUFFER 1024
#define W32K_DEFAULT_DPI 96

typedef enum _W32K_SPI_KEY
{
    W32kSpiKeyDesktop,
    W32kSpiKeyMetrics,
    W32kSpiKeyMouse,
    W32kSpiKeyKeyboard,
    W32kSpiKeySound,
    W32kSpiKeyKeyboardPref,
    W32kSpiKeyScreenReader,
    W32kSpiKeyShowSounds,
    W32kSpiKeyAudioDescription,
    W32kSpiKeyColors,
    W32kSpiKeyCount
} W32K_SPI_KEY;

static const PCWSTR W32kSpiKeyNames[W32kSpiKeyCount] =
{
    L"Control Panel\\Desktop",
    L"Control Panel\\Desktop\\WindowMetrics",
    L"Control Panel\\Mouse",
    L"Control Panel\\Keyboard",
    L"Control Panel\\Sound",
    L"Control Panel\\Accessibility\\Keyboard Preference",
    L"Control Panel\\Accessibility\\Blind Access",
    L"Control Panel\\Accessibility\\ShowSounds",
    L"Control Panel\\Accessibility\\AudioDescription",
    L"Control Panel\\Colors",
};

typedef enum _W32K_SPI_KIND
{
    W32kSpiUint,
    W32kSpiInt,
    W32kSpiBool,
    W32kSpiYesNo,
    W32kSpiTwips,
    W32kSpiDword,
    W32kSpiPref
} W32K_SPI_KIND;

typedef enum _W32K_SPI_INDEX
{
    W32kSpiBorder,
    W32kSpiCaptionHeight,
    W32kSpiCaptionWidth,
    W32kSpiIconHorizontalSpacing,
    W32kSpiIconVerticalSpacing,
    W32kSpiMenuHeight,
    W32kSpiMenuWidth,
    W32kSpiPaddedBorderWidth,
    W32kSpiScrollHeight,
    W32kSpiScrollWidth,
    W32kSpiSmCaptionHeight,
    W32kSpiSmCaptionWidth,
    W32kSpiMinWidth,
    W32kSpiMinHorzGap,
    W32kSpiMinVertGap,
    W32kSpiMinArrange,
    W32kSpiIconTitleWrap,
    W32kSpiMenuDropAlignment,
    W32kSpiDoubleClickWidth,
    W32kSpiDoubleClickHeight,
    W32kSpiDoubleClickTime,
    W32kSpiMouseButtonSwap,
    W32kSpiDragWidth,
    W32kSpiDragHeight,
    W32kSpiShowSounds,
    W32kSpiMouseThreshold1,
    W32kSpiMouseThreshold2,
    W32kSpiMouseAcceleration,
    W32kSpiAudioDescriptionOn,
    W32kSpiAudioDescriptionLocale,
    W32kSpiCaretBlinkTime,
    W32kSpiTableCount
} W32K_SPI_INDEX;

typedef struct _W32K_SPI_VALUE
{
    USHORT Get;
    USHORT Set;
    UCHAR Kind;
    UCHAR Key;
    UCHAR PrefOffset;
    UCHAR PrefMask;
    PCWSTR Name;
    LONG Default;
} W32K_SPI_VALUE, *PW32K_SPI_VALUE;

#define W32K_SPI(Get, Set, Kind, Key, Name, Default) { Get, Set, Kind, Key, 0, 0, Name, Default }
#define W32K_SPI_PREF(Get, Set, Offset, Mask) { Get, Set, W32kSpiPref, W32kSpiKeyDesktop, Offset, Mask, NULL, 0 }

static const W32K_SPI_VALUE W32kSpiValues[] =
{
    /* The values the structured actions read by index */
    W32K_SPI(SPI_GETBORDER, SPI_SETBORDER, W32kSpiTwips, W32kSpiKeyMetrics, L"BorderWidth", -15),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"CaptionHeight", -270),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"CaptionWidth", -270),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"IconSpacing", -1125),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"IconVerticalSpacing", -1125),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"MenuHeight", -270),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"MenuWidth", -270),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"PaddedBorderWidth", 0),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"ScrollHeight", -240),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"ScrollWidth", -240),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"SmCaptionHeight", -225),
    W32K_SPI(0, 0, W32kSpiTwips, W32kSpiKeyMetrics, L"SmCaptionWidth", -225),
    W32K_SPI(0, 0, W32kSpiUint, W32kSpiKeyMetrics, L"MinWidth", 154),
    W32K_SPI(0, 0, W32kSpiUint, W32kSpiKeyMetrics, L"MinHorzGap", 0),
    W32K_SPI(0, 0, W32kSpiUint, W32kSpiKeyMetrics, L"MinVertGap", 0),
    W32K_SPI(0, 0, W32kSpiUint, W32kSpiKeyMetrics, L"MinArrange", ARW_HIDE),
    W32K_SPI(SPI_GETICONTITLEWRAP, SPI_SETICONTITLEWRAP, W32kSpiBool, W32kSpiKeyDesktop, L"IconTitleWrap", TRUE),
    W32K_SPI(SPI_GETMENUDROPALIGNMENT, SPI_SETMENUDROPALIGNMENT, W32kSpiUint, W32kSpiKeyDesktop, L"MenuDropAlignment", 0),
    W32K_SPI(0, SPI_SETDOUBLECLKWIDTH, W32kSpiUint, W32kSpiKeyMouse, L"DoubleClickWidth", 4),
    W32K_SPI(0, SPI_SETDOUBLECLKHEIGHT, W32kSpiUint, W32kSpiKeyMouse, L"DoubleClickHeight", 4),
    W32K_SPI(0, SPI_SETDOUBLECLICKTIME, W32kSpiUint, W32kSpiKeyMouse, L"DoubleClickSpeed", 500),
    W32K_SPI(0, SPI_SETMOUSEBUTTONSWAP, W32kSpiBool, W32kSpiKeyMouse, L"SwapMouseButtons", FALSE),
    W32K_SPI(0, SPI_SETDRAGWIDTH, W32kSpiUint, W32kSpiKeyDesktop, L"DragWidth", 4),
    W32K_SPI(0, SPI_SETDRAGHEIGHT, W32kSpiUint, W32kSpiKeyDesktop, L"DragHeight", 4),
    W32K_SPI(SPI_GETSHOWSOUNDS, SPI_SETSHOWSOUNDS, W32kSpiBool, W32kSpiKeyShowSounds, L"On", FALSE),
    W32K_SPI(0, 0, W32kSpiInt, W32kSpiKeyMouse, L"MouseThreshold1", 6),
    W32K_SPI(0, 0, W32kSpiInt, W32kSpiKeyMouse, L"MouseThreshold2", 10),
    W32K_SPI(0, 0, W32kSpiInt, W32kSpiKeyMouse, L"MouseSpeed", 1),
    W32K_SPI(0, 0, W32kSpiBool, W32kSpiKeyAudioDescription, L"On", FALSE),
    W32K_SPI(0, 0, W32kSpiDword, W32kSpiKeyAudioDescription, L"Locale", 0),
    W32K_SPI(0, 0, W32kSpiInt, W32kSpiKeyDesktop, L"CursorBlinkRate", 530),

    /* The plain get and set pairs */
    W32K_SPI(SPI_GETBEEP, SPI_SETBEEP, W32kSpiYesNo, W32kSpiKeySound, L"Beep", TRUE),
    W32K_SPI(SPI_GETKEYBOARDSPEED, SPI_SETKEYBOARDSPEED, W32kSpiUint, W32kSpiKeyKeyboard, L"KeyboardSpeed", 31),
    W32K_SPI(SPI_GETSCREENSAVETIMEOUT, SPI_SETSCREENSAVETIMEOUT, W32kSpiUint, W32kSpiKeyDesktop, L"ScreenSaveTimeOut", 300),
    W32K_SPI(SPI_GETSCREENSAVEACTIVE, SPI_SETSCREENSAVEACTIVE, W32kSpiBool, W32kSpiKeyDesktop, L"ScreenSaveActive", TRUE),
    W32K_SPI(SPI_GETGRIDGRANULARITY, SPI_SETGRIDGRANULARITY, W32kSpiUint, W32kSpiKeyDesktop, L"GridGranularity", 0),
    W32K_SPI(SPI_GETKEYBOARDDELAY, SPI_SETKEYBOARDDELAY, W32kSpiUint, W32kSpiKeyKeyboard, L"KeyboardDelay", 1),
    W32K_SPI(SPI_GETDRAGFULLWINDOWS, SPI_SETDRAGFULLWINDOWS, W32kSpiBool, W32kSpiKeyDesktop, L"DragFullWindows", FALSE),
    W32K_SPI(SPI_GETKEYBOARDPREF, SPI_SETKEYBOARDPREF, W32kSpiBool, W32kSpiKeyKeyboardPref, L"On", TRUE),
    W32K_SPI(SPI_GETSCREENREADER, SPI_SETSCREENREADER, W32kSpiBool, W32kSpiKeyScreenReader, L"On", FALSE),
    W32K_SPI(SPI_GETFONTSMOOTHING, SPI_SETFONTSMOOTHING, W32kSpiUint, W32kSpiKeyDesktop, L"FontSmoothing", 2),
    W32K_SPI(SPI_GETLOWPOWERACTIVE, SPI_SETLOWPOWERACTIVE, W32kSpiBool, W32kSpiKeyDesktop, L"LowPowerActive", FALSE),
    W32K_SPI(SPI_GETPOWEROFFACTIVE, SPI_SETPOWEROFFACTIVE, W32kSpiBool, W32kSpiKeyDesktop, L"PowerOffActive", FALSE),
    W32K_SPI(SPI_GETMOUSETRAILS, SPI_SETMOUSETRAILS, W32kSpiUint, W32kSpiKeyMouse, L"MouseTrails", 0),
    W32K_SPI(SPI_GETSNAPTODEFBUTTON, SPI_SETSNAPTODEFBUTTON, W32kSpiBool, W32kSpiKeyMouse, L"SnapToDefaultButton", FALSE),
    W32K_SPI(SPI_GETSCREENSAVERRUNNING, SPI_SETSCREENSAVERRUNNING, W32kSpiBool, W32kSpiKeyCount, NULL, FALSE),
    W32K_SPI(SPI_GETMOUSEHOVERWIDTH, SPI_SETMOUSEHOVERWIDTH, W32kSpiUint, W32kSpiKeyMouse, L"MouseHoverWidth", 4),
    W32K_SPI(SPI_GETMOUSEHOVERHEIGHT, SPI_SETMOUSEHOVERHEIGHT, W32kSpiUint, W32kSpiKeyMouse, L"MouseHoverHeight", 4),
    W32K_SPI(SPI_GETMOUSEHOVERTIME, SPI_SETMOUSEHOVERTIME, W32kSpiUint, W32kSpiKeyMouse, L"MouseHoverTime", 400),
    W32K_SPI(SPI_GETWHEELSCROLLLINES, SPI_SETWHEELSCROLLLINES, W32kSpiUint, W32kSpiKeyDesktop, L"WheelScrollLines", 3),
    W32K_SPI(SPI_GETMENUSHOWDELAY, SPI_SETMENUSHOWDELAY, W32kSpiUint, W32kSpiKeyDesktop, L"MenuShowDelay", 400),
    W32K_SPI(SPI_GETWHEELSCROLLCHARS, SPI_SETWHEELSCROLLCHARS, W32kSpiUint, W32kSpiKeyDesktop, L"WheelScrollChars", 3),
    W32K_SPI(SPI_GETMOUSESPEED, SPI_SETMOUSESPEED, W32kSpiUint, W32kSpiKeyMouse, L"MouseSensitivity", 10),
    W32K_SPI(SPI_GETBLOCKSENDINPUTRESETS, SPI_SETBLOCKSENDINPUTRESETS, W32kSpiBool, W32kSpiKeyDesktop, L"BlockSendInputResets", FALSE),
    W32K_SPI(SPI_GETWINARRANGING, SPI_SETWINARRANGING, W32kSpiBool, W32kSpiKeyDesktop, L"WindowArrangementActive", TRUE),
    W32K_SPI(SPI_GETSNAPSIZING, SPI_SETSNAPSIZING, W32kSpiBool, W32kSpiKeyDesktop, L"SnapSizing", TRUE),
    W32K_SPI(SPI_GETDOCKMOVING, SPI_SETDOCKMOVING, W32kSpiBool, W32kSpiKeyDesktop, L"DockMoving", TRUE),
    W32K_SPI(SPI_GETDRAGFROMMAXIMIZE, SPI_SETDRAGFROMMAXIMIZE, W32kSpiBool, W32kSpiKeyDesktop, L"DragFromMaximize", TRUE),
    W32K_SPI(SPI_GETACTIVEWINDOWTRACKING, SPI_SETACTIVEWINDOWTRACKING, W32kSpiDword, W32kSpiKeyMouse, L"ActiveWindowTracking", 0),
    W32K_SPI(SPI_GETFOREGROUNDLOCKTIMEOUT, SPI_SETFOREGROUNDLOCKTIMEOUT, W32kSpiDword, W32kSpiKeyDesktop, L"ForegroundLockTimeout", 0),
    W32K_SPI(SPI_GETACTIVEWNDTRKTIMEOUT, SPI_SETACTIVEWNDTRKTIMEOUT, W32kSpiDword, W32kSpiKeyDesktop, L"ActiveWndTrackTimeout", 0),
    W32K_SPI(SPI_GETFOREGROUNDFLASHCOUNT, SPI_SETFOREGROUNDFLASHCOUNT, W32kSpiDword, W32kSpiKeyDesktop, L"ForegroundFlashCount", 3),
    W32K_SPI(SPI_GETCARETWIDTH, SPI_SETCARETWIDTH, W32kSpiDword, W32kSpiKeyDesktop, L"CaretWidth", 1),
    W32K_SPI(SPI_GETMOUSECLICKLOCKTIME, SPI_SETMOUSECLICKLOCKTIME, W32kSpiDword, W32kSpiKeyDesktop, L"ClickLockTime", 1200),
    W32K_SPI(SPI_GETFONTSMOOTHINGTYPE, SPI_SETFONTSMOOTHINGTYPE, W32kSpiDword, W32kSpiKeyDesktop, L"FontSmoothingType", FE_FONTSMOOTHINGSTANDARD),
    W32K_SPI(SPI_GETFONTSMOOTHINGCONTRAST, SPI_SETFONTSMOOTHINGCONTRAST, W32kSpiDword, W32kSpiKeyDesktop, L"FontSmoothingGamma", 0),
    W32K_SPI(SPI_GETFOCUSBORDERWIDTH, SPI_SETFOCUSBORDERWIDTH, W32kSpiDword, W32kSpiKeyDesktop, L"FocusBorderWidth", 1),
    W32K_SPI(SPI_GETFOCUSBORDERHEIGHT, SPI_SETFOCUSBORDERHEIGHT, W32kSpiDword, W32kSpiKeyDesktop, L"FocusBorderHeight", 1),
    W32K_SPI(SPI_GETFONTSMOOTHINGORIENTATION, SPI_SETFONTSMOOTHINGORIENTATION, W32kSpiDword, W32kSpiKeyDesktop, L"FontSmoothingOrientation", FE_FONTSMOOTHINGORIENTATIONRGB),
    W32K_SPI(SPI_GETMESSAGEDURATION, SPI_SETMESSAGEDURATION, W32kSpiDword, W32kSpiKeyDesktop, L"MessageDuration", 5),
    W32K_SPI(SPI_GETCARETTIMEOUT, SPI_SETCARETTIMEOUT, W32kSpiDword, W32kSpiKeyDesktop, L"CaretTimeout", 5000),

    /* The bits of UserPreferencesMask */
    W32K_SPI_PREF(SPI_GETMENUANIMATION, SPI_SETMENUANIMATION, 0, 0x02),
    W32K_SPI_PREF(SPI_GETCOMBOBOXANIMATION, SPI_SETCOMBOBOXANIMATION, 0, 0x04),
    W32K_SPI_PREF(SPI_GETLISTBOXSMOOTHSCROLLING, SPI_SETLISTBOXSMOOTHSCROLLING, 0, 0x08),
    W32K_SPI_PREF(SPI_GETGRADIENTCAPTIONS, SPI_SETGRADIENTCAPTIONS, 0, 0x10),
    W32K_SPI_PREF(SPI_GETKEYBOARDCUES, SPI_SETKEYBOARDCUES, 0, 0x20),
    W32K_SPI_PREF(SPI_GETACTIVEWNDTRKZORDER, SPI_SETACTIVEWNDTRKZORDER, 0, 0x40),
    W32K_SPI_PREF(SPI_GETHOTTRACKING, SPI_SETHOTTRACKING, 0, 0x80),
    W32K_SPI_PREF(SPI_GETMENUFADE, SPI_SETMENUFADE, 1, 0x02),
    W32K_SPI_PREF(SPI_GETSELECTIONFADE, SPI_SETSELECTIONFADE, 1, 0x04),
    W32K_SPI_PREF(SPI_GETTOOLTIPANIMATION, SPI_SETTOOLTIPANIMATION, 1, 0x08),
    W32K_SPI_PREF(SPI_GETTOOLTIPFADE, SPI_SETTOOLTIPFADE, 1, 0x10),
    W32K_SPI_PREF(SPI_GETCURSORSHADOW, SPI_SETCURSORSHADOW, 1, 0x20),
    W32K_SPI_PREF(SPI_GETMOUSESONAR, SPI_SETMOUSESONAR, 1, 0x40),
    W32K_SPI_PREF(SPI_GETMOUSECLICKLOCK, SPI_SETMOUSECLICKLOCK, 1, 0x80),
    W32K_SPI_PREF(SPI_GETMOUSEVANISH, SPI_SETMOUSEVANISH, 2, 0x01),
    W32K_SPI_PREF(SPI_GETFLATMENU, SPI_SETFLATMENU, 2, 0x02),
    W32K_SPI_PREF(SPI_GETDROPSHADOW, SPI_SETDROPSHADOW, 2, 0x04),
    W32K_SPI_PREF(SPI_GETUIEFFECTS, SPI_SETUIEFFECTS, 3, 0x80),
    W32K_SPI_PREF(SPI_GETDISABLEOVERLAPPEDCONTENT, SPI_SETDISABLEOVERLAPPEDCONTENT, 4, 0x01),
    W32K_SPI_PREF(SPI_GETCLIENTAREAANIMATION, SPI_SETCLIENTAREAANIMATION, 4, 0x02),
    W32K_SPI_PREF(SPI_GETCLEARTYPE, SPI_SETCLEARTYPE, 4, 0x10),
    W32K_SPI_PREF(SPI_GETSPEECHRECOGNITION, SPI_SETSPEECHRECOGNITION, 4, 0x20),
};

C_ASSERT(RTL_NUMBER_OF(W32kSpiValues) >= W32kSpiTableCount);

typedef enum _W32K_SPI_FONT
{
    W32kSpiFontCaption,
    W32kSpiFontSmCaption,
    W32kSpiFontMenu,
    W32kSpiFontStatus,
    W32kSpiFontMessage,
    W32kSpiFontIconTitle,
    W32kSpiFontCount
} W32K_SPI_FONT;

static const PCWSTR W32kSpiFontNames[W32kSpiFontCount] =
{
    L"CaptionFont", L"SmCaptionFont", L"MenuFont", L"StatusFont", L"MessageFont", L"IconFont"
};

static const COLORREF W32kDefaultColors[W32K_SYSTEM_COLOR_COUNT] =
{
    RGB(212, 208, 200), RGB(58, 110, 165), RGB(10, 36, 106), RGB(128, 128, 128), RGB(212, 208, 200),
    RGB(255, 255, 255), RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0), RGB(255, 255, 255),
    RGB(212, 208, 200), RGB(212, 208, 200), RGB(128, 128, 128), RGB(10, 36, 106), RGB(255, 255, 255),
    RGB(212, 208, 200), RGB(128, 128, 128), RGB(128, 128, 128), RGB(0, 0, 0), RGB(212, 208, 200),
    RGB(255, 255, 255), RGB(64, 64, 64), RGB(212, 208, 200), RGB(0, 0, 0), RGB(255, 255, 225),
    RGB(181, 181, 181), RGB(0, 0, 200), RGB(166, 202, 240), RGB(192, 192, 192), RGB(10, 36, 106),
    RGB(212, 208, 200)
};

static const PCWSTR W32kColorNames[W32K_SYSTEM_COLOR_COUNT] =
{
    L"Scrollbar", L"Background", L"ActiveTitle", L"InactiveTitle", L"Menu", L"Window", L"WindowFrame",
    L"MenuText", L"WindowText", L"TitleText", L"ActiveBorder", L"InactiveBorder", L"AppWorkSpace", L"Hilight",
    L"HilightText", L"ButtonFace", L"ButtonShadow", L"GrayText", L"ButtonText", L"InactiveTitleText",
    L"ButtonHilight", L"ButtonDkShadow", L"ButtonLight", L"InfoText", L"InfoWindow", L"ButtonAlternateFace",
    L"HotTrackingColor", L"GradientActiveTitle", L"GradientInactiveTitle", L"MenuHilight", L"MenuBar"
};

typedef struct _W32K_SYSPARAMS
{
    BOOLEAN Loaded;
    LONG Values[RTL_NUMBER_OF(W32kSpiValues)];
    UCHAR UserPreferences[8];
    LOGFONTW Fonts[W32kSpiFontCount];
    WCHAR Wallpaper[MAX_PATH];
    WCHAR Pattern[MAX_PATH];
    COLORREF Colors[W32K_SYSTEM_COLOR_COUNT];
    ULONG StickyKeys;
    ULONG ToggleKeys;
    ULONG FilterKeys;
    ULONG MouseKeys;
    ULONG AccessTimeout;
    ULONG AccessTimeoutWait;
    ULONG SoundSentry;
    ULONG HighContrast;
} W32K_SYSPARAMS, *PW32K_SYSPARAMS;

static W32K_SYSPARAMS W32kSysParams;
static HBRUSH W32kColorBrushes[W32K_SYSTEM_COLOR_COUNT];
static HPEN W32kColorPens[W32K_SYSTEM_COLOR_COUNT];

ULONG
W32kGetSystemDpi(VOID)
{
    /* TODO: the LogPixels value of the display configuration; 100% scaling is assumed */
    return W32K_DEFAULT_DPI;
}

UINT
NTAPI
W32kGetDoubleClickTime(VOID)
{
    ASSERT(W32kIsUserLocked());

    return (UINT)W32kSysParams.Values[W32kSpiDoubleClickTime];
}

UINT
NTAPI
W32kGetCaretBlinkTime(VOID)
{
    ASSERT(W32kIsUserLocked());

    return (UINT)W32kSysParams.Values[W32kSpiCaretBlinkTime];
}

VOID
NTAPI
W32kSetCaretBlinkTime(
    _In_ UINT Time)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kSysParams.Values[W32kSpiCaretBlinkTime] = (LONG)Time;
}

UINT
APIENTRY
NtUserGetDoubleClickTime(VOID)
{
    UINT Time;

    PAGED_CODE();

    W32kEnterUserShared();
    Time = W32kGetDoubleClickTime();
    W32kLeaveUser();
    return Time;
}

LONG
NTAPI
W32kGetSystemMetric(
    _In_ INT Index)
{
    PW32K_USER_SYSTEM_INFO System;

    ASSERT(W32kIsUserLocked());
    System = W32kGetSharedSystemInfo();
    if (System == NULL || Index < 0 || Index >= W32K_SYSTEM_METRIC_COUNT)
        return 0;
    return System->Metrics[Index];
}

static
LONG
W32kMulDiv(
    _In_ LONG Value,
    _In_ LONG Numerator,
    _In_ LONG Denominator)
{
    LONGLONG Product = (LONGLONG)Value * Numerator;

    ASSERT(Denominator > 0);
    if (Product >= 0)
        return (LONG)((Product + Denominator / 2) / Denominator);
    return (LONG)((Product - Denominator / 2) / Denominator);
}

static
LONG
W32kMapToDpi(
    _In_ LONG Value,
    _In_ ULONG Dpi)
{
    if (Dpi == 0 || Dpi == W32K_DEFAULT_DPI)
        return Value;
    return W32kMulDiv(Value, (LONG)Dpi, W32K_DEFAULT_DPI);
}

static
LONG
W32kTwipsToPixels(
    _In_ LONG Raw,
    _In_ ULONG Dpi)
{
    if (Raw < 0)
        return W32kMulDiv(-Raw, Dpi != 0 ? (LONG)Dpi : W32K_DEFAULT_DPI, 1440);
    return W32kMapToDpi(Raw, Dpi);
}

static
NTSTATUS
W32kOpenUserRoot(
    _In_ BOOLEAN DefaultUser,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Root)
{
    static UNICODE_STRING DefaultPath = RTL_CONSTANT_STRING(L"\\Registry\\User\\.DEFAULT");
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Path;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    PAGED_CODE();

    *Root = NULL;
    if (!DefaultUser && NT_SUCCESS(RtlFormatCurrentUserKeyPath(&Path)))
    {
        InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwOpenKey(Root, Access, &Attributes);
        RtlFreeUnicodeString(&Path);
    }
    if (!NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &DefaultPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwOpenKey(Root, Access, &Attributes);
    }
    return Status;
}

static
NTSTATUS
W32kOpenSpiKey(
    _In_ HANDLE Root,
    _In_ W32K_SPI_KEY Key,
    _In_ BOOLEAN Create,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    PAGED_CODE();
    ASSERT(Key < W32kSpiKeyCount);

    RtlInitUnicodeString(&Name, W32kSpiKeyNames[Key]);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    if (Create)
        return ZwCreateKey(Handle, KEY_SET_VALUE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    return ZwOpenKey(Handle, KEY_QUERY_VALUE, &Attributes);
}

static
PKEY_VALUE_PARTIAL_INFORMATION
W32kQueryValue(
    _In_opt_ HANDLE Key,
    _In_ PCWSTR Name,
    _Out_writes_bytes_(W32K_SPI_VALUE_BUFFER) PVOID Buffer)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = Buffer;
    UNICODE_STRING ValueName;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    if (Key == NULL)
        return NULL;
    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, W32K_SPI_VALUE_BUFFER - sizeof(WCHAR),
                             &Length);
    if (!NT_SUCCESS(Status))
        return NULL;
    ASSERT(Info->DataLength <= W32K_SPI_VALUE_BUFFER - sizeof(WCHAR) - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data));
    ((PUCHAR)Info->Data)[Info->DataLength] = 0;
    ((PUCHAR)Info->Data)[Info->DataLength + 1] = 0;
    return Info;
}

static
BOOLEAN
W32kParseNumber(
    _In_ PCWSTR Text,
    _Out_ PLONG Value)
{
    LONG Result = 0;
    BOOLEAN Negative = FALSE;
    BOOLEAN Digits = FALSE;

    while (*Text == L' ')
        Text++;
    if (*Text == L'-' || *Text == L'+')
    {
        Negative = *Text == L'-';
        Text++;
    }
    while (*Text >= L'0' && *Text <= L'9')
    {
        Result = Result * 10 + (*Text - L'0');
        Digits = TRUE;
        Text++;
    }
    if (!Digits)
        return FALSE;
    *Value = Negative ? -Result : Result;
    return TRUE;
}

static
BOOLEAN
W32kQueryNumber(
    _In_opt_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ PVOID Buffer,
    _Out_ PLONG Value)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = W32kQueryValue(Key, Name, Buffer);

    if (Info == NULL)
        return FALSE;
    if (Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
    {
        *Value = *(PLONG)Info->Data;
        return TRUE;
    }
    if (Info->Type == REG_SZ || Info->Type == REG_EXPAND_SZ)
        return W32kParseNumber((PCWSTR)Info->Data, Value);
    return FALSE;
}

static
VOID
W32kLoadValue(
    _In_ ULONG Index,
    _In_reads_(W32kSpiKeyCount) const HANDLE *Keys,
    _In_ PVOID Buffer)
{
    const W32K_SPI_VALUE *Entry = &W32kSpiValues[Index];
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    LONG Value;

    PAGED_CODE();

    W32kSysParams.Values[Index] = Entry->Default;
    if (Entry->Kind == W32kSpiPref || Entry->Key >= W32kSpiKeyCount)
        return;

    if (Entry->Kind == W32kSpiYesNo)
    {
        Info = W32kQueryValue(Keys[Entry->Key], Entry->Name, Buffer);
        if (Info != NULL && Info->Type == REG_SZ)
            W32kSysParams.Values[Index] = _wcsicmp((PCWSTR)Info->Data, L"Yes") == 0;
        return;
    }
    if (Entry->Kind == W32kSpiDword)
    {
        Info = W32kQueryValue(Keys[Entry->Key], Entry->Name, Buffer);
        if (Info != NULL && Info->DataLength == sizeof(ULONG))
            W32kSysParams.Values[Index] = *(PLONG)Info->Data;
        return;
    }
    if (W32kQueryNumber(Keys[Entry->Key], Entry->Name, Buffer, &Value))
        W32kSysParams.Values[Index] = Entry->Kind == W32kSpiBool ? (Value != 0) : Value;
}

static
VOID
W32kDefaultFont(
    _In_ W32K_SPI_FONT Font,
    _Out_ PLOGFONTW LogFont)
{
    RtlZeroMemory(LogFont, sizeof(*LogFont));
    LogFont->lfHeight = -11;
    LogFont->lfWeight = Font == W32kSpiFontCaption ? FW_BOLD : FW_NORMAL;
    LogFont->lfCharSet = DEFAULT_CHARSET;
    RtlStringCbCopyW(LogFont->lfFaceName, sizeof(LogFont->lfFaceName), L"MS Shell Dlg");
}

static
VOID
W32kLoadFont(
    _In_ W32K_SPI_FONT Font,
    _In_opt_ HANDLE Key,
    _In_ PVOID Buffer)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    PLOGFONTW LogFont = &W32kSysParams.Fonts[Font];

    PAGED_CODE();

    Info = W32kQueryValue(Key, W32kSpiFontNames[Font], Buffer);
    if (Info == NULL || Info->Type != REG_BINARY || Info->DataLength != sizeof(LOGFONTW))
    {
        /* TODO: the LOGFONT16 layout older profiles store */
        W32kDefaultFont(Font, LogFont);
        return;
    }
    RtlCopyMemory(LogFont, Info->Data, sizeof(*LogFont));
    LogFont->lfFaceName[LF_FACESIZE - 1] = UNICODE_NULL;
    LogFont->lfCharSet = DEFAULT_CHARSET;
    if (LogFont->lfHeight > 0)
        LogFont->lfHeight = -W32kMulDiv(LogFont->lfHeight, W32K_DEFAULT_DPI, 72);
}

static
VOID
W32kLoadString(
    _In_opt_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ PVOID Buffer,
    _Out_writes_(MAX_PATH) PWCHAR Target)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = W32kQueryValue(Key, Name, Buffer);

    PAGED_CODE();

    Target[0] = UNICODE_NULL;
    if (Info != NULL && (Info->Type == REG_SZ || Info->Type == REG_EXPAND_SZ))
        RtlStringCchCopyW(Target, MAX_PATH, (PCWSTR)Info->Data);
}

static
ULONG
W32kLoadFlags(
    _In_ HANDLE Root,
    _In_ PCWSTR SubKey,
    _In_ PCWSTR Name,
    _In_ PVOID Buffer)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING KeyName;
    HANDLE Key;
    LONG Value = 0;

    PAGED_CODE();

    RtlInitUnicodeString(&KeyName, SubKey);
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return 0;
    if (!W32kQueryNumber(Key, Name, Buffer, &Value))
        Value = 0;
    ZwClose(Key);
    return (ULONG)Value;
}

static
VOID
W32kLoadColors(
    _In_opt_ HANDLE Key,
    _In_ PVOID Buffer)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    LONG Red, Green, Blue;
    PCWSTR Text;
    ULONG Index;

    PAGED_CODE();

    for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        W32kSysParams.Colors[Index] = W32kDefaultColors[Index];
        Info = W32kQueryValue(Key, W32kColorNames[Index], Buffer);
        if (Info == NULL || Info->Type != REG_SZ)
            continue;
        Text = (PCWSTR)Info->Data;
        if (!W32kParseNumber(Text, &Red))
            continue;
        Text = wcschr(Text, L' ');
        if (Text == NULL || !W32kParseNumber(Text, &Green))
            continue;
        Text = wcschr(Text + 1, L' ');
        if (Text == NULL || !W32kParseNumber(Text, &Blue))
            continue;
        W32kSysParams.Colors[Index] = RGB(Red & 0xFF, Green & 0xFF, Blue & 0xFF);
    }
}

static
LONG
W32kSpiPixels(
    _In_ W32K_SPI_INDEX Index,
    _In_ ULONG Dpi)
{
    ASSERT(W32kSpiValues[Index].Kind == W32kSpiTwips);
    return W32kTwipsToPixels(W32kSysParams.Values[Index], Dpi);
}

static
VOID
W32kFontTextSize(
    _In_ const LOGFONTW *Font,
    _Out_ PLONG Height,
    _Out_ PLONG AverageWidth)
{
    LONG Em = Font->lfHeight < 0 ? -Font->lfHeight : Font->lfHeight;

    /* FIXME: the text metrics come from the font engine; this scales the em height by the Segoe UI cell ratio */
    if (Font->lfHeight < 0)
        *Height = W32kMulDiv(Em, 4, 3);
    else
        *Height = Em;
    *AverageWidth = Em != 0 ? W32kMulDiv(Em, 7, 12) : 10;
}

static
VOID
W32kGetNonClientMetrics(
    _Out_ PNONCLIENTMETRICSW Metrics,
    _In_ ULONG Dpi)
{
    LONG Height, Width;
    ULONG Font;

    PAGED_CODE();

    RtlZeroMemory(Metrics, sizeof(*Metrics));
    Metrics->cbSize = sizeof(*Metrics);
    Metrics->iBorderWidth = W32kSpiPixels(W32kSpiBorder, Dpi);
    Metrics->iScrollWidth = W32kSpiPixels(W32kSpiScrollWidth, Dpi);
    Metrics->iScrollHeight = W32kSpiPixels(W32kSpiScrollHeight, Dpi);
    Metrics->iCaptionWidth = W32kSpiPixels(W32kSpiCaptionWidth, Dpi);
    Metrics->iCaptionHeight = W32kSpiPixels(W32kSpiCaptionHeight, Dpi);
    Metrics->lfCaptionFont = W32kSysParams.Fonts[W32kSpiFontCaption];
    Metrics->iSmCaptionWidth = W32kSpiPixels(W32kSpiSmCaptionWidth, Dpi);
    Metrics->iSmCaptionHeight = W32kSpiPixels(W32kSpiSmCaptionHeight, Dpi);
    Metrics->lfSmCaptionFont = W32kSysParams.Fonts[W32kSpiFontSmCaption];
    Metrics->iMenuWidth = W32kSpiPixels(W32kSpiMenuWidth, Dpi);
    Metrics->iMenuHeight = W32kSpiPixels(W32kSpiMenuHeight, Dpi);
    Metrics->lfMenuFont = W32kSysParams.Fonts[W32kSpiFontMenu];
    Metrics->lfStatusFont = W32kSysParams.Fonts[W32kSpiFontStatus];
    Metrics->lfMessageFont = W32kSysParams.Fonts[W32kSpiFontMessage];
    /* TODO: the padded border Windows reports to images built for subsystem versions before 6.0 */
    Metrics->iPaddedBorderWidth = W32kSpiPixels(W32kSpiPaddedBorderWidth, Dpi);

    for (Font = W32kSpiFontCaption; Font <= W32kSpiFontMessage; Font++)
    {
        PLOGFONTW LogFont = Font == W32kSpiFontCaption ? &Metrics->lfCaptionFont :
                            Font == W32kSpiFontSmCaption ? &Metrics->lfSmCaptionFont :
                            Font == W32kSpiFontMenu ? &Metrics->lfMenuFont :
                            Font == W32kSpiFontStatus ? &Metrics->lfStatusFont : &Metrics->lfMessageFont;
        LogFont->lfHeight = W32kMapToDpi(LogFont->lfHeight, Dpi);
    }

    Metrics->iBorderWidth = max(Metrics->iBorderWidth, 1);
    Metrics->iCaptionWidth = max(Metrics->iCaptionWidth, 8);
    Metrics->iScrollWidth = max(Metrics->iScrollWidth, 8);
    Metrics->iScrollHeight = max(Metrics->iScrollHeight, 8);
    W32kFontTextSize(&Metrics->lfMenuFont, &Height, &Width);
    Metrics->iMenuHeight = max(Metrics->iMenuHeight, 2 + Height);
    W32kFontTextSize(&Metrics->lfCaptionFont, &Height, &Width);
    Metrics->iCaptionHeight = max(Metrics->iCaptionHeight, 2 + Height);
    W32kFontTextSize(&Metrics->lfSmCaptionFont, &Height, &Width);
    Metrics->iSmCaptionHeight = max(Metrics->iSmCaptionHeight, 2 + Height);
}

static
VOID
W32kComputeMetrics(
    _Out_writes_(W32K_SYSTEM_METRIC_COUNT) PLONG Metrics,
    _In_ const RECT *Primary,
    _In_ const RECT *Work,
    _In_ const RECT *Virtual,
    _In_ ULONG MonitorCount)
{
    NONCLIENTMETRICSW Nc;
    LONG Height, Width;
    LONG Frame, Border;

    PAGED_CODE();

    RtlZeroMemory(Metrics, W32K_SYSTEM_METRIC_COUNT * sizeof(LONG));
    W32kGetNonClientMetrics(&Nc, W32K_DEFAULT_DPI);
    Border = max(W32kSpiPixels(W32kSpiBorder, W32K_DEFAULT_DPI), 1);
    Frame = 3 + Border;

    Metrics[SM_CXSCREEN] = Primary->right - Primary->left;
    Metrics[SM_CYSCREEN] = Primary->bottom - Primary->top;
    Metrics[SM_CXVSCROLL] = max(W32kSpiPixels(W32kSpiScrollWidth, W32K_DEFAULT_DPI), 8);
    Metrics[SM_CYHSCROLL] = Metrics[SM_CXVSCROLL];
    Metrics[SM_CYCAPTION] = Nc.iCaptionHeight + 1;
    Metrics[SM_CXBORDER] = 1;
    Metrics[SM_CYBORDER] = 1;
    Metrics[SM_CXDLGFRAME] = 3;
    Metrics[SM_CYDLGFRAME] = 3;
    Metrics[SM_CYVTHUMB] = max(W32kSpiPixels(W32kSpiScrollHeight, W32K_DEFAULT_DPI), 8);
    Metrics[SM_CXHTHUMB] = Metrics[SM_CYVTHUMB];
    Metrics[SM_CXICON] = 32;
    Metrics[SM_CYICON] = 32;
    Metrics[SM_CXCURSOR] = 32;
    Metrics[SM_CYCURSOR] = 32;
    Metrics[SM_CYMENU] = Nc.iMenuHeight + 1;
    Metrics[SM_CXFRAME] = Frame;
    Metrics[SM_CYFRAME] = Frame;
    Metrics[SM_CYKANJIWINDOW] = 0;
    Metrics[SM_MOUSEPRESENT] = 1;
    Metrics[SM_CYVSCROLL] = Metrics[SM_CYVTHUMB];
    Metrics[SM_CXHSCROLL] = Metrics[SM_CYVTHUMB];
    Metrics[SM_DEBUG] = 0;
    Metrics[SM_SWAPBUTTON] = W32kSysParams.Values[W32kSpiMouseButtonSwap];
    W32kFontTextSize(&Nc.lfCaptionFont, &Height, &Width);
    Metrics[SM_CXMIN] = 3 * Nc.iCaptionWidth + Nc.iCaptionHeight + 4 * Width + 2 * Frame + 4;
    Metrics[SM_CYMIN] = Metrics[SM_CYCAPTION] + 2 * Frame;
    Metrics[SM_CXSIZE] = max(W32kSpiPixels(W32kSpiCaptionWidth, W32K_DEFAULT_DPI), 8);
    Metrics[SM_CYSIZE] = Nc.iCaptionHeight;
    Metrics[SM_CXMINTRACK] = Metrics[SM_CXMIN];
    Metrics[SM_CYMINTRACK] = Metrics[SM_CYMIN];
    Metrics[SM_CXDOUBLECLK] = W32kSysParams.Values[W32kSpiDoubleClickWidth];
    Metrics[SM_CYDOUBLECLK] = W32kSysParams.Values[W32kSpiDoubleClickHeight];
    Metrics[SM_CXICONSPACING] = W32kSpiPixels(W32kSpiIconHorizontalSpacing, W32K_DEFAULT_DPI);
    Metrics[SM_CYICONSPACING] = W32kSpiPixels(W32kSpiIconVerticalSpacing, W32K_DEFAULT_DPI);
    Metrics[SM_MENUDROPALIGNMENT] = W32kSysParams.Values[W32kSpiMenuDropAlignment];
    Metrics[SM_PENWINDOWS] = 0;
    /* TODO: SM_DBCSENABLED from the ANSI code page of the system */
    Metrics[SM_DBCSENABLED] = 0;
    Metrics[SM_CMOUSEBUTTONS] = 3;
    Metrics[SM_SECURE] = 0;
    Metrics[SM_CXEDGE] = 2;
    Metrics[SM_CYEDGE] = 2;
    Metrics[SM_CXMINIMIZED] = W32kSysParams.Values[W32kSpiMinWidth] + 6;
    Metrics[SM_CYMINIMIZED] = Nc.iCaptionHeight + 6;
    Metrics[SM_CXMINSPACING] = Metrics[SM_CXMINIMIZED] + W32kSysParams.Values[W32kSpiMinHorzGap];
    Metrics[SM_CYMINSPACING] = Metrics[SM_CYMINIMIZED] + W32kSysParams.Values[W32kSpiMinVertGap];
    Metrics[SM_CXSMICON] = 16;
    Metrics[SM_CYSMICON] = 16;
    Metrics[SM_CYSMCAPTION] = Nc.iSmCaptionHeight + 1;
    Metrics[SM_CXSMSIZE] = W32kSpiPixels(W32kSpiSmCaptionWidth, W32K_DEFAULT_DPI);
    Metrics[SM_CYSMSIZE] = Nc.iSmCaptionHeight;
    Metrics[SM_CXMENUSIZE] = W32kSpiPixels(W32kSpiMenuWidth, W32K_DEFAULT_DPI);
    Metrics[SM_CYMENUSIZE] = Nc.iMenuHeight;
    Metrics[SM_ARRANGE] = W32kSysParams.Values[W32kSpiMinArrange];
    Metrics[SM_CXMAXTRACK] = Metrics[SM_CXSCREEN] + 4 + 2 * Frame;
    Metrics[SM_CYMAXTRACK] = Metrics[SM_CYSCREEN] + 4 + 2 * Frame;
    Metrics[SM_CXMAXIMIZED] = Metrics[SM_CXSCREEN] + 2 * Frame;
    Metrics[SM_CYMAXIMIZED] = Metrics[SM_CYSCREEN] + 2 * Metrics[SM_CYCAPTION];
    Metrics[SM_CXFULLSCREEN] = Work->right - Work->left;
    Metrics[SM_CYFULLSCREEN] = Work->bottom - Work->top - Metrics[SM_CYCAPTION];
    Metrics[SM_NETWORK] = 3;
    Metrics[SM_CLEANBOOT] = 0;
    Metrics[SM_CXDRAG] = W32kSysParams.Values[W32kSpiDragWidth];
    Metrics[SM_CYDRAG] = W32kSysParams.Values[W32kSpiDragHeight];
    Metrics[SM_SHOWSOUNDS] = W32kSysParams.Values[W32kSpiShowSounds];
    W32kFontTextSize(&Nc.lfMenuFont, &Height, &Width);
    Metrics[SM_CXMENUCHECK] = Height <= 0 ? 13 : ((Height + 1) / 2) * 2 - 1;
    Metrics[SM_CYMENUCHECK] = Metrics[SM_CXMENUCHECK];
    Metrics[SM_SLOWMACHINE] = 0;
    Metrics[SM_MIDEASTENABLED] = 0;
    Metrics[SM_MOUSEWHEELPRESENT] = 1;
    Metrics[SM_XVIRTUALSCREEN] = Virtual->left;
    Metrics[SM_YVIRTUALSCREEN] = Virtual->top;
    Metrics[SM_CXVIRTUALSCREEN] = Virtual->right - Virtual->left;
    Metrics[SM_CYVIRTUALSCREEN] = Virtual->bottom - Virtual->top;
    Metrics[SM_CMONITORS] = (LONG)MonitorCount;
    /* FIXME: every display is taken to have the format of the primary display */
    Metrics[SM_SAMEDISPLAYFORMAT] = 1;
    Metrics[SM_IMMENABLED] = 0;
    Metrics[SM_CXFOCUSBORDER] = 1;
    Metrics[SM_CYFOCUSBORDER] = 1;
    Metrics[SM_TABLETPC] = 0;
    Metrics[SM_MEDIACENTER] = 0;
    Metrics[SM_STARTER] = 0;
    Metrics[SM_SERVERR2] = 0;
    Metrics[SM_MOUSEHORIZONTALWHEELPRESENT] = 0;
    Metrics[SM_CXPADDEDBORDER] = W32kSpiPixels(W32kSpiPaddedBorderWidth, W32K_DEFAULT_DPI);
    Metrics[SM_DIGITIZER] = 0;
    Metrics[SM_MAXIMUMTOUCHES] = 0;
    Metrics[SM_CMETRICS] = SM_CMETRICS;
}

static
VOID
W32kPublishSystemInfoLocked(VOID)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();
    LONG Metrics[W32K_SYSTEM_METRIC_COUNT];
    RECT Primary, Work, Virtual;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    if (System == NULL)
        return;

    W32kGetPrimaryMonitorLocked(&Primary, &Work);
    W32kGetVirtualScreenLocked(&Virtual);
    W32kComputeMetrics(Metrics, &Primary, &Work, &Virtual, W32kGetMonitorCountLocked());

    for (Index = 0; Index < W32K_SYSTEM_METRIC_COUNT; Index++)
        WriteNoFence(&System->Metrics[Index], Metrics[Index]);
    for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        WriteULongNoFence(&System->Colors[Index], W32kSysParams.Colors[Index]);
        WriteULong64NoFence(&System->ColorBrushes[Index], (ULONG64)(ULONG_PTR)W32kColorBrushes[Index]);
        WriteULong64NoFence(&System->ColorPens[Index], (ULONG64)(ULONG_PTR)W32kColorPens[Index]);
    }
    WriteULongNoFence(&System->SystemDpi, W32kGetSystemDpi());
    W32kPublishMonitorsLocked(System);
    WriteNoFence(&System->CaretBlinkingEnabled, 1);
    MemoryBarrier();
}

static ULONG W32kFindValue(_In_ UINT Action, _In_ BOOLEAN Set);

static
VOID
W32kNotifyFontSmoothingLocked(VOID)
{
    ULONG Smoothing, Type, Orientation;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    if (W32kFullCallbacks.FontSmoothingChanged == NULL)
        return;
    Smoothing = W32kFindValue(SPI_GETFONTSMOOTHING, FALSE);
    Type = W32kFindValue(SPI_GETFONTSMOOTHINGTYPE, FALSE);
    Orientation = W32kFindValue(SPI_GETFONTSMOOTHINGORIENTATION, FALSE);
    ASSERT(Smoothing != MAXULONG);
    ASSERT(Type != MAXULONG);
    ASSERT(Orientation != MAXULONG);
    W32kFullCallbacks.FontSmoothingChanged((ULONG)W32kSysParams.Values[Smoothing],
                                           (ULONG)W32kSysParams.Values[Type],
                                           (ULONG)W32kSysParams.Values[Orientation]);
}

static
VOID
W32kLoadSystemParametersLocked(
    _In_ BOOLEAN DefaultUser)
{
    HANDLE Keys[W32kSpiKeyCount];
    HANDLE Root;
    PVOID Buffer;
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Keys, sizeof(Keys));
    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer != NULL && NT_SUCCESS(W32kOpenUserRoot(DefaultUser, KEY_READ, &Root)))
    {
        for (Index = 0; Index < W32kSpiKeyCount; Index++)
        {
            if (!NT_SUCCESS(W32kOpenSpiKey(Root, (W32K_SPI_KEY)Index, FALSE, &Keys[Index])))
                Keys[Index] = NULL;
        }
    }
    else
    {
        Root = NULL;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(W32kSpiValues); Index++)
    {
        if (Buffer != NULL)
            W32kLoadValue(Index, Keys, Buffer);
        else
            W32kSysParams.Values[Index] = W32kSpiValues[Index].Default;
    }

    W32kSysParams.UserPreferences[0] = 0x9E;
    W32kSysParams.UserPreferences[1] = 0x3E;
    W32kSysParams.UserPreferences[2] = 0x03;
    W32kSysParams.UserPreferences[3] = 0x80;
    W32kSysParams.UserPreferences[4] = 0x12;
    W32kSysParams.UserPreferences[5] = 0x01;
    W32kSysParams.UserPreferences[6] = 0x00;
    W32kSysParams.UserPreferences[7] = 0x00;
    if (Buffer != NULL)
    {
        Info = W32kQueryValue(Keys[W32kSpiKeyDesktop], L"UserPreferencesMask", Buffer);
        if (Info != NULL && Info->Type == REG_BINARY)
        {
            RtlZeroMemory(W32kSysParams.UserPreferences, sizeof(W32kSysParams.UserPreferences));
            RtlCopyMemory(W32kSysParams.UserPreferences, Info->Data,
                          min(Info->DataLength, (ULONG)sizeof(W32kSysParams.UserPreferences)));
        }
    }

    for (Index = 0; Index < W32kSpiFontCount; Index++)
    {
        if (Buffer != NULL)
            W32kLoadFont((W32K_SPI_FONT)Index, Keys[W32kSpiKeyMetrics], Buffer);
        else
            W32kDefaultFont((W32K_SPI_FONT)Index, &W32kSysParams.Fonts[Index]);
    }

    W32kSysParams.Wallpaper[0] = UNICODE_NULL;
    W32kSysParams.Pattern[0] = UNICODE_NULL;
    if (Buffer != NULL)
    {
        W32kLoadString(Keys[W32kSpiKeyDesktop], L"Wallpaper", Buffer, W32kSysParams.Wallpaper);
        W32kLoadString(Keys[W32kSpiKeyDesktop], L"Pattern", Buffer, W32kSysParams.Pattern);
        W32kLoadColors(Keys[W32kSpiKeyColors], Buffer);
    }
    else
    {
        RtlCopyMemory(W32kSysParams.Colors, W32kDefaultColors, sizeof(W32kSysParams.Colors));
    }

    if (Root != NULL)
    {
        W32kSysParams.StickyKeys = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\StickyKeys", L"Flags", Buffer);
        W32kSysParams.ToggleKeys = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\ToggleKeys", L"Flags", Buffer);
        W32kSysParams.FilterKeys = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\Keyboard Response", L"Flags", Buffer);
        W32kSysParams.MouseKeys = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\MouseKeys", L"Flags", Buffer);
        W32kSysParams.AccessTimeout = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\TimeOut", L"Flags", Buffer);
        W32kSysParams.AccessTimeoutWait = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\TimeOut", L"TimeToWait", Buffer);
        W32kSysParams.SoundSentry = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\SoundSentry", L"Flags", Buffer);
        W32kSysParams.HighContrast = W32kLoadFlags(Root, L"Control Panel\\Accessibility\\HighContrast", L"Flags", Buffer);
    }

    for (Index = 0; Index < W32kSpiKeyCount; Index++)
    {
        if (Keys[Index] != NULL)
            ZwClose(Keys[Index]);
    }
    if (Root != NULL)
        ZwClose(Root);
    if (Buffer != NULL)
        ExFreePoolWithTag(Buffer, W32K_TAG_SPI);

    W32kSysParams.Loaded = TRUE;
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32K_SYSTEM_COLOR_COUNT);
    W32kNotifyFontSmoothingLocked();
}

static
VOID
W32kEnsureSystemParametersLocked(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kSysParams.Loaded)
        W32kLoadSystemParametersLocked(TRUE);
}

static
BOOLEAN
W32kSaveValue(
    _In_ W32K_SPI_KEY Key,
    _In_ PCWSTR Name,
    _In_ ULONG Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    UNICODE_STRING ValueName;
    HANDLE Root, Handle;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kOpenUserRoot(FALSE, KEY_CREATE_SUB_KEY | KEY_SET_VALUE, &Root);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = W32kOpenSpiKey(Root, Key, TRUE, &Handle);
    ZwClose(Root);
    if (!NT_SUCCESS(Status))
        return FALSE;
    RtlInitUnicodeString(&ValueName, Name);
    Status = ZwSetValueKey(Handle, &ValueName, 0, Type, (PVOID)Data, Size);
    ZwClose(Handle);
    return NT_SUCCESS(Status);
}

static
BOOLEAN
W32kSaveString(
    _In_ W32K_SPI_KEY Key,
    _In_ PCWSTR Name,
    _In_ PCWSTR Text)
{
    return W32kSaveValue(Key, Name, REG_SZ, Text, (ULONG)(wcslen(Text) + 1) * sizeof(WCHAR));
}

static
BOOLEAN
W32kSetValue(
    _In_ ULONG Index,
    _In_ LONG Value,
    _In_ UINT Flags)
{
    const W32K_SPI_VALUE *Entry = &W32kSpiValues[Index];
    WCHAR Text[16];
    ULONG Dword = (ULONG)Value;
    UCHAR Preferences[8];

    PAGED_CODE();
    ASSERT(Index < RTL_NUMBER_OF(W32kSpiValues));

    if (Entry->Kind == W32kSpiPref)
    {
        RtlCopyMemory(Preferences, W32kSysParams.UserPreferences, sizeof(Preferences));
        if (Value != 0)
            Preferences[Entry->PrefOffset] |= Entry->PrefMask;
        else
            Preferences[Entry->PrefOffset] &= (UCHAR)~Entry->PrefMask;
        if ((Flags & SPIF_UPDATEINIFILE) &&
            !W32kSaveValue(W32kSpiKeyDesktop, L"UserPreferencesMask", REG_BINARY, Preferences, sizeof(Preferences)))
        {
            return FALSE;
        }
        RtlCopyMemory(W32kSysParams.UserPreferences, Preferences, sizeof(Preferences));
        return TRUE;
    }

    if (Entry->Kind == W32kSpiBool || Entry->Kind == W32kSpiYesNo)
        Value = Value != 0;

    if ((Flags & SPIF_UPDATEINIFILE) && Entry->Name != NULL && Entry->Key < W32kSpiKeyCount)
    {
        BOOLEAN Saved;

        if (Entry->Kind == W32kSpiDword)
        {
            Saved = W32kSaveValue((W32K_SPI_KEY)Entry->Key, Entry->Name, REG_DWORD, &Dword, sizeof(Dword));
        }
        else if (Entry->Kind == W32kSpiYesNo)
        {
            Saved = W32kSaveString((W32K_SPI_KEY)Entry->Key, Entry->Name, Value ? L"Yes" : L"No");
        }
        else
        {
            RtlStringCbPrintfW(Text, sizeof(Text), Entry->Kind == W32kSpiUint ? L"%lu" : L"%ld", Value);
            Saved = W32kSaveString((W32K_SPI_KEY)Entry->Key, Entry->Name, Text);
        }
        if (!Saved)
            return FALSE;
    }
    W32kSysParams.Values[Index] = Value;
    return TRUE;
}

static
BOOLEAN
W32kSetFont(
    _In_ W32K_SPI_FONT Font,
    _In_ const LOGFONTW *LogFont,
    _In_ UINT Flags)
{
    LOGFONTW Copy = *LogFont;
    SIZE_T Length = 0;

    PAGED_CODE();

    while (Length < LF_FACESIZE && Copy.lfFaceName[Length] != UNICODE_NULL)
        Length++;
    if (Length < LF_FACESIZE)
        RtlZeroMemory(&Copy.lfFaceName[Length], (LF_FACESIZE - Length) * sizeof(WCHAR));
    if ((Flags & SPIF_UPDATEINIFILE) &&
        !W32kSaveValue(W32kSpiKeyMetrics, W32kSpiFontNames[Font], REG_BINARY, &Copy, sizeof(Copy)))
    {
        return FALSE;
    }
    W32kSysParams.Fonts[Font] = Copy;
    return TRUE;
}

static
ULONG
W32kFindValue(
    _In_ UINT Action,
    _In_ BOOLEAN Set)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(W32kSpiValues); Index++)
    {
        if ((Set ? W32kSpiValues[Index].Set : W32kSpiValues[Index].Get) == Action)
            return Index;
    }
    return MAXULONG;
}

static
BOOLEAN
W32kGetValueAsUlong(
    _In_ ULONG Index,
    _Out_ PULONG Value)
{
    const W32K_SPI_VALUE *Entry = &W32kSpiValues[Index];

    if (Entry->Kind == W32kSpiPref)
        *Value = (W32kSysParams.UserPreferences[Entry->PrefOffset] & Entry->PrefMask) != 0;
    else if (Entry->Kind == W32kSpiTwips)
        *Value = (ULONG)W32kSpiPixels((W32K_SPI_INDEX)Index, W32K_DEFAULT_DPI);
    else
        *Value = (ULONG)W32kSysParams.Values[Index];
    return TRUE;
}

static BOOLEAN W32kSpiSetsFromPointer(_In_ ULONG Index);

typedef union _W32K_SPI_BUFFER
{
    ULONG Value;
    INT Mouse[3];
    RECT Rect;
    LOGFONTW Font;
    NONCLIENTMETRICSW NonClient;
    ICONMETRICSW Icon;
    MINIMIZEDMETRICS Minimized;
    ANIMATIONINFO Animation;
    FILTERKEYS FilterKeys;
    TOGGLEKEYS ToggleKeys;
    MOUSEKEYS MouseKeys;
    STICKYKEYS StickyKeys;
    ACCESSTIMEOUT AccessTimeout;
    SOUNDSENTRYW SoundSentry;
    HIGHCONTRASTW HighContrast;
    SERIALKEYSW SerialKeys;
    AUDIODESCRIPTION AudioDescription;
    HKL Layout;
    WCHAR Path[MAX_PATH];
} W32K_SPI_BUFFER, *PW32K_SPI_BUFFER;

static
BOOLEAN
W32kSystemParametersLocked(
    _In_ UINT Action,
    _In_ UINT Param,
    _Inout_ PW32K_SPI_BUFFER Buffer,
    _In_ BOOLEAN HasBuffer,
    _In_ ULONG_PTR PointerValue,
    _In_ UINT Flags,
    _In_ ULONG Dpi,
    _Out_ PULONG OutSize)
{
    ULONG Index;
    LONG Value;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    *OutSize = 0;

    switch (Action)
    {
        case SPI_GETNONCLIENTMETRICS:
        {
            UINT Size = Buffer->NonClient.cbSize;

            if (!HasBuffer || (Size != sizeof(NONCLIENTMETRICSW) &&
                               Size != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth)))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            W32kGetNonClientMetrics(&Buffer->NonClient, Dpi);
            Buffer->NonClient.cbSize = Size;
            *OutSize = Size;
            return TRUE;
        }

        case SPI_SETNONCLIENTMETRICS:
        {
            const NONCLIENTMETRICSW *Nc = &Buffer->NonClient;

            if (!HasBuffer || (Nc->cbSize != sizeof(NONCLIENTMETRICSW) &&
                               Nc->cbSize != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth)))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            if (Nc->cbSize == sizeof(NONCLIENTMETRICSW) &&
                !W32kSetValue(W32kSpiPaddedBorderWidth, Nc->iPaddedBorderWidth, Flags))
            {
                return FALSE;
            }
            return W32kSetValue(W32kSpiBorder, Nc->iBorderWidth, Flags) &&
                   W32kSetValue(W32kSpiScrollWidth, Nc->iScrollWidth, Flags) &&
                   W32kSetValue(W32kSpiScrollHeight, Nc->iScrollHeight, Flags) &&
                   W32kSetValue(W32kSpiCaptionWidth, Nc->iCaptionWidth, Flags) &&
                   W32kSetValue(W32kSpiCaptionHeight, Nc->iCaptionHeight, Flags) &&
                   W32kSetValue(W32kSpiSmCaptionWidth, Nc->iSmCaptionWidth, Flags) &&
                   W32kSetValue(W32kSpiSmCaptionHeight, Nc->iSmCaptionHeight, Flags) &&
                   W32kSetValue(W32kSpiMenuWidth, Nc->iMenuWidth, Flags) &&
                   W32kSetValue(W32kSpiMenuHeight, Nc->iMenuHeight, Flags) &&
                   W32kSetFont(W32kSpiFontMenu, &Nc->lfMenuFont, Flags) &&
                   W32kSetFont(W32kSpiFontCaption, &Nc->lfCaptionFont, Flags) &&
                   W32kSetFont(W32kSpiFontSmCaption, &Nc->lfSmCaptionFont, Flags) &&
                   W32kSetFont(W32kSpiFontStatus, &Nc->lfStatusFont, Flags) &&
                   W32kSetFont(W32kSpiFontMessage, &Nc->lfMessageFont, Flags);
        }

        case SPI_GETICONMETRICS:
            if (!HasBuffer || Buffer->Icon.cbSize != sizeof(ICONMETRICSW))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            Buffer->Icon.iHorzSpacing = W32kSpiPixels(W32kSpiIconHorizontalSpacing, Dpi);
            Buffer->Icon.iVertSpacing = W32kSpiPixels(W32kSpiIconVerticalSpacing, Dpi);
            Buffer->Icon.iTitleWrap = W32kSysParams.Values[W32kSpiIconTitleWrap];
            Buffer->Icon.lfFont = W32kSysParams.Fonts[W32kSpiFontIconTitle];
            Buffer->Icon.lfFont.lfHeight = W32kMapToDpi(Buffer->Icon.lfFont.lfHeight, Dpi);
            *OutSize = sizeof(ICONMETRICSW);
            return TRUE;

        case SPI_SETICONMETRICS:
            if (!HasBuffer || Buffer->Icon.cbSize != sizeof(ICONMETRICSW))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            return W32kSetValue(W32kSpiIconVerticalSpacing, max(32, Buffer->Icon.iVertSpacing), Flags) &&
                   W32kSetValue(W32kSpiIconHorizontalSpacing, max(32, Buffer->Icon.iHorzSpacing), Flags) &&
                   W32kSetValue(W32kSpiIconTitleWrap, Buffer->Icon.iTitleWrap, Flags) &&
                   W32kSetFont(W32kSpiFontIconTitle, &Buffer->Icon.lfFont, Flags);

        case SPI_GETICONTITLELOGFONT:
            if (!HasBuffer)
                return FALSE;
            Buffer->Font = W32kSysParams.Fonts[W32kSpiFontIconTitle];
            Buffer->Font.lfHeight = W32kMapToDpi(Buffer->Font.lfHeight, Dpi);
            *OutSize = sizeof(LOGFONTW);
            return TRUE;

        case SPI_SETICONTITLELOGFONT:
            if (!HasBuffer)
                return FALSE;
            return W32kSetFont(W32kSpiFontIconTitle, &Buffer->Font, Flags);

        case SPI_GETMINIMIZEDMETRICS:
            if (!HasBuffer || Buffer->Minimized.cbSize != sizeof(MINIMIZEDMETRICS))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            Buffer->Minimized.iWidth = W32kSysParams.Values[W32kSpiMinWidth];
            Buffer->Minimized.iHorzGap = W32kSysParams.Values[W32kSpiMinHorzGap];
            Buffer->Minimized.iVertGap = W32kSysParams.Values[W32kSpiMinVertGap];
            Buffer->Minimized.iArrange = W32kSysParams.Values[W32kSpiMinArrange];
            *OutSize = sizeof(MINIMIZEDMETRICS);
            return TRUE;

        case SPI_SETMINIMIZEDMETRICS:
            if (!HasBuffer || Buffer->Minimized.cbSize != sizeof(MINIMIZEDMETRICS))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            return W32kSetValue(W32kSpiMinWidth, max(0, Buffer->Minimized.iWidth), Flags) &&
                   W32kSetValue(W32kSpiMinHorzGap, max(0, Buffer->Minimized.iHorzGap), Flags) &&
                   W32kSetValue(W32kSpiMinVertGap, max(0, Buffer->Minimized.iVertGap), Flags) &&
                   W32kSetValue(W32kSpiMinArrange, Buffer->Minimized.iArrange & 0x0F, Flags);

        case SPI_GETMOUSE:
            if (!HasBuffer)
                return FALSE;
            Buffer->Mouse[0] = W32kSysParams.Values[W32kSpiMouseThreshold1];
            Buffer->Mouse[1] = W32kSysParams.Values[W32kSpiMouseThreshold2];
            Buffer->Mouse[2] = W32kSysParams.Values[W32kSpiMouseAcceleration];
            *OutSize = sizeof(Buffer->Mouse);
            return TRUE;

        case SPI_SETMOUSE:
            if (!HasBuffer)
                return FALSE;
            return W32kSetValue(W32kSpiMouseThreshold1, Buffer->Mouse[0], Flags) &&
                   W32kSetValue(W32kSpiMouseThreshold2, Buffer->Mouse[1], Flags) &&
                   W32kSetValue(W32kSpiMouseAcceleration, Buffer->Mouse[2], Flags);

        case SPI_ICONHORIZONTALSPACING:
        case SPI_ICONVERTICALSPACING:
            Index = Action == SPI_ICONHORIZONTALSPACING ? W32kSpiIconHorizontalSpacing : W32kSpiIconVerticalSpacing;
            if (HasBuffer)
            {
                Buffer->Value = (ULONG)W32kSpiPixels((W32K_SPI_INDEX)Index, Dpi);
                *OutSize = sizeof(ULONG);
                return TRUE;
            }
            return W32kSetValue(Index, max((LONG)Param, 32), Flags);

        case SPI_GETWORKAREA:
        {
            RECT Monitor;

            if (!HasBuffer)
                return FALSE;
            W32kGetPrimaryMonitorLocked(&Monitor, &Buffer->Rect);
            *OutSize = sizeof(RECT);
            return TRUE;
        }

        case SPI_SETWORKAREA:
            if (!HasBuffer)
                return FALSE;
            return W32kSetMonitorWorkAreaLocked(&Buffer->Rect);

        case SPI_GETDESKWALLPAPER:
            if (!HasBuffer)
                return FALSE;
            RtlStringCchCopyW(Buffer->Path, min(Param, (UINT)MAX_PATH) != 0 ? min(Param, (UINT)MAX_PATH) : 1,
                              W32kSysParams.Wallpaper);
            *OutSize = min(Param, (UINT)MAX_PATH) * sizeof(WCHAR);
            return TRUE;

        case SPI_SETDESKWALLPAPER:
        case SPI_SETDESKPATTERN:
        {
            PWCHAR Target = Action == SPI_SETDESKWALLPAPER ? W32kSysParams.Wallpaper : W32kSysParams.Pattern;
            PCWSTR Name = Action == SPI_SETDESKWALLPAPER ? L"Wallpaper" : L"Pattern";

            /* TODO: SETWALLPAPER_DEFAULT and a NULL path reload the value of the registry */
            if (!HasBuffer)
                return TRUE;
            Buffer->Path[MAX_PATH - 1] = UNICODE_NULL;
            if ((Flags & SPIF_UPDATEINIFILE) && !W32kSaveString(W32kSpiKeyDesktop, Name, Buffer->Path))
                return FALSE;
            RtlStringCchCopyW(Target, MAX_PATH, Buffer->Path);
            return TRUE;
        }

        case SPI_GETFILTERKEYS:
            if (!HasBuffer || Buffer->FilterKeys.cbSize != sizeof(FILTERKEYS))
                return FALSE;
            RtlZeroMemory(&Buffer->FilterKeys.dwFlags, sizeof(FILTERKEYS) - sizeof(UINT));
            Buffer->FilterKeys.dwFlags = W32kSysParams.FilterKeys;
            *OutSize = sizeof(FILTERKEYS);
            return TRUE;

        case SPI_GETTOGGLEKEYS:
            if (!HasBuffer || Buffer->ToggleKeys.cbSize != sizeof(TOGGLEKEYS))
                return FALSE;
            Buffer->ToggleKeys.dwFlags = W32kSysParams.ToggleKeys;
            *OutSize = sizeof(TOGGLEKEYS);
            return TRUE;

        case SPI_GETMOUSEKEYS:
            if (!HasBuffer || Buffer->MouseKeys.cbSize != sizeof(MOUSEKEYS))
                return FALSE;
            RtlZeroMemory(&Buffer->MouseKeys.dwFlags, sizeof(MOUSEKEYS) - sizeof(UINT));
            Buffer->MouseKeys.dwFlags = W32kSysParams.MouseKeys;
            Buffer->MouseKeys.iMaxSpeed = 360;
            Buffer->MouseKeys.iTimeToMaxSpeed = 1000;
            *OutSize = sizeof(MOUSEKEYS);
            return TRUE;

        case SPI_GETSTICKYKEYS:
            if (!HasBuffer || Buffer->StickyKeys.cbSize != sizeof(STICKYKEYS))
                return FALSE;
            Buffer->StickyKeys.dwFlags = W32kSysParams.StickyKeys;
            *OutSize = sizeof(STICKYKEYS);
            return TRUE;

        case SPI_GETACCESSTIMEOUT:
            if (!HasBuffer || Buffer->AccessTimeout.cbSize != sizeof(ACCESSTIMEOUT))
                return FALSE;
            Buffer->AccessTimeout.dwFlags = W32kSysParams.AccessTimeout;
            Buffer->AccessTimeout.iTimeOutMSec = W32kSysParams.AccessTimeoutWait;
            *OutSize = sizeof(ACCESSTIMEOUT);
            return TRUE;

        case SPI_GETSERIALKEYS:
            if (!HasBuffer || Buffer->SerialKeys.cbSize != sizeof(SERIALKEYSW))
                return FALSE;
            RtlZeroMemory(&Buffer->SerialKeys.dwFlags, sizeof(SERIALKEYSW) - sizeof(UINT));
            *OutSize = sizeof(SERIALKEYSW);
            return TRUE;

        case SPI_GETSOUNDSENTRY:
            if (!HasBuffer || Buffer->SoundSentry.cbSize != sizeof(SOUNDSENTRYW))
                return FALSE;
            RtlZeroMemory(&Buffer->SoundSentry.dwFlags, sizeof(SOUNDSENTRYW) - sizeof(UINT));
            Buffer->SoundSentry.dwFlags = W32kSysParams.SoundSentry;
            *OutSize = sizeof(SOUNDSENTRYW);
            return TRUE;

        case SPI_GETHIGHCONTRAST:
            if (!HasBuffer || Buffer->HighContrast.cbSize != sizeof(HIGHCONTRASTW))
                return FALSE;
            Buffer->HighContrast.dwFlags = W32kSysParams.HighContrast;
            /* TODO: the name of the high contrast scheme */
            Buffer->HighContrast.lpszDefaultScheme = NULL;
            *OutSize = sizeof(HIGHCONTRASTW);
            return TRUE;

        case SPI_GETDEFAULTINPUTLANG:
            if (!HasBuffer)
                return FALSE;
            Buffer->Layout = W32kDefaultLayoutHandleLocked();
            if (Buffer->Layout == NULL)
                return FALSE;
            *OutSize = sizeof(HKL);
            return TRUE;

        case SPI_GETANIMATION:
            if (!HasBuffer || Buffer->Animation.cbSize != sizeof(ANIMATIONINFO))
                return FALSE;
            Buffer->Animation.iMinAnimate = 0;
            *OutSize = sizeof(ANIMATIONINFO);
            return TRUE;

        case SPI_GETAUDIODESCRIPTION:
            if (!HasBuffer || Buffer->AudioDescription.cbSize != sizeof(AUDIODESCRIPTION) ||
                Param != sizeof(AUDIODESCRIPTION))
            {
                return FALSE;
            }
            Buffer->AudioDescription.Enabled = W32kSysParams.Values[W32kSpiAudioDescriptionOn];
            Buffer->AudioDescription.Locale = (LCID)W32kSysParams.Values[W32kSpiAudioDescriptionLocale];
            *OutSize = sizeof(AUDIODESCRIPTION);
            return TRUE;

        case SPI_SETAUDIODESCRIPTION:
            if (!HasBuffer || Buffer->AudioDescription.cbSize != sizeof(AUDIODESCRIPTION) ||
                Param != sizeof(AUDIODESCRIPTION))
            {
                return FALSE;
            }
            return W32kSetValue(W32kSpiAudioDescriptionOn, Buffer->AudioDescription.Enabled, Flags) &&
                   W32kSetValue(W32kSpiAudioDescriptionLocale, (LONG)Buffer->AudioDescription.Locale, Flags);

        case SPI_GETFASTTASKSWITCH:
            if (!HasBuffer)
                return FALSE;
            Buffer->Value = TRUE;
            *OutSize = sizeof(ULONG);
            return TRUE;

        default:
            break;
    }

    Index = W32kFindValue(Action, FALSE);
    if (Index != MAXULONG)
    {
        if (!HasBuffer)
            return FALSE;
        W32kGetValueAsUlong(Index, &Buffer->Value);
        *OutSize = sizeof(ULONG);
        return TRUE;
    }

    Index = W32kFindValue(Action, TRUE);
    if (Index != MAXULONG)
    {
        Value = W32kSpiSetsFromPointer(Index) ? (LONG)PointerValue : (LONG)Param;
        return W32kSetValue(Index, Value, Flags);
    }

    /* TODO: the remaining actions, among them the accessibility setters */
    W32kSetLastError(ERROR_INVALID_SPI_VALUE);
    return FALSE;
}

static
ULONG
W32kSpiInputSize(
    _In_ UINT Action,
    _In_ UINT Param)
{
    switch (Action)
    {
        case SPI_GETNONCLIENTMETRICS:
        case SPI_SETNONCLIENTMETRICS:
            return sizeof(NONCLIENTMETRICSW);
        case SPI_GETICONMETRICS:
        case SPI_SETICONMETRICS:
            return sizeof(ICONMETRICSW);
        case SPI_GETICONTITLELOGFONT:
        case SPI_SETICONTITLELOGFONT:
            return sizeof(LOGFONTW);
        case SPI_GETMINIMIZEDMETRICS:
        case SPI_SETMINIMIZEDMETRICS:
            return sizeof(MINIMIZEDMETRICS);
        case SPI_GETMOUSE:
        case SPI_SETMOUSE:
            return 3 * sizeof(INT);
        case SPI_GETWORKAREA:
        case SPI_SETWORKAREA:
            return sizeof(RECT);
        case SPI_GETDESKWALLPAPER:
            return min(Param, (UINT)MAX_PATH) * sizeof(WCHAR);
        case SPI_SETDESKWALLPAPER:
        case SPI_SETDESKPATTERN:
            return MAX_PATH * sizeof(WCHAR);
        case SPI_GETFILTERKEYS:
            return sizeof(FILTERKEYS);
        case SPI_GETTOGGLEKEYS:
            return sizeof(TOGGLEKEYS);
        case SPI_GETMOUSEKEYS:
            return sizeof(MOUSEKEYS);
        case SPI_GETSTICKYKEYS:
            return sizeof(STICKYKEYS);
        case SPI_GETACCESSTIMEOUT:
            return sizeof(ACCESSTIMEOUT);
        case SPI_GETSERIALKEYS:
            return sizeof(SERIALKEYSW);
        case SPI_GETSOUNDSENTRY:
            return sizeof(SOUNDSENTRYW);
        case SPI_GETHIGHCONTRAST:
            return sizeof(HIGHCONTRASTW);
        case SPI_GETANIMATION:
            return sizeof(ANIMATIONINFO);
        case SPI_GETAUDIODESCRIPTION:
        case SPI_SETAUDIODESCRIPTION:
            return sizeof(AUDIODESCRIPTION);
        default:
            return sizeof(ULONG);
    }
}

static
BOOLEAN
W32kSpiTakesPointerValue(
    _In_ UINT Action)
{
    return W32kFindValue(Action, TRUE) != MAXULONG;
}

static
BOOLEAN
W32kSpiSetsFromPointer(
    _In_ ULONG Index)
{
    const W32K_SPI_VALUE *Entry = &W32kSpiValues[Index];

    if (Entry->Kind == W32kSpiDword || Entry->Kind == W32kSpiPref)
        return TRUE;
    switch (Entry->Set)
    {
        case SPI_SETMOUSESPEED:
        case SPI_SETWINARRANGING:
        case SPI_SETSNAPSIZING:
        case SPI_SETDOCKMOVING:
        case SPI_SETDRAGFROMMAXIMIZE:
            return TRUE;
        default:
            return FALSE;
    }
}

static
BOOLEAN
W32kSpiReadsBuffer(
    _In_ UINT Action)
{
    switch (Action)
    {
        case SPI_SETNONCLIENTMETRICS:
        case SPI_SETICONMETRICS:
        case SPI_SETICONTITLELOGFONT:
        case SPI_SETMINIMIZEDMETRICS:
        case SPI_SETMOUSE:
        case SPI_SETWORKAREA:
        case SPI_SETAUDIODESCRIPTION:
        case SPI_GETNONCLIENTMETRICS:
        case SPI_GETICONMETRICS:
        case SPI_GETMINIMIZEDMETRICS:
        case SPI_GETFILTERKEYS:
        case SPI_GETTOGGLEKEYS:
        case SPI_GETMOUSEKEYS:
        case SPI_GETSTICKYKEYS:
        case SPI_GETACCESSTIMEOUT:
        case SPI_GETSERIALKEYS:
        case SPI_GETSOUNDSENTRY:
        case SPI_GETHIGHCONTRAST:
        case SPI_GETANIMATION:
        case SPI_GETAUDIODESCRIPTION:
            return TRUE;
        default:
            return FALSE;
    }
}

static
BOOLEAN
W32kCaptureString(
    _In_ PCWSTR User,
    _Out_writes_(MAX_PATH) PWCHAR Target)
{
    ULONG Index;

    for (Index = 0; Index < MAX_PATH - 1; Index++)
    {
        Target[Index] = User[Index];
        if (Target[Index] == UNICODE_NULL)
            return TRUE;
    }
    Target[MAX_PATH - 1] = UNICODE_NULL;
    return TRUE;
}

BOOL
NTAPI
W32kSystemParametersInfo(
    _In_ UINT Action,
    _In_ UINT Param,
    _Inout_opt_ PVOID UserBuffer,
    _In_ UINT Flags,
    _In_ ULONG Dpi)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PW32K_SPI_BUFFER Buffer;
    ULONG InputSize, OutSize = 0;
    BOOLEAN HasBuffer;
    BOOLEAN Result;

    PAGED_CODE();

    Buffer = ExAllocatePoolZero(PagedPool, sizeof(*Buffer), W32K_TAG_SPI);
    if (Buffer == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    InputSize = W32kSpiInputSize(Action, Param);
    ASSERT(InputSize <= sizeof(*Buffer));
    HasBuffer = UserBuffer != NULL && !W32kSpiTakesPointerValue(Action);
    if (Action == SPI_SETDESKWALLPAPER && UserBuffer == (PVOID)SETWALLPAPER_DEFAULT)
        HasBuffer = FALSE;

    if (HasBuffer && (W32kSpiReadsBuffer(Action) || Action == SPI_SETDESKWALLPAPER || Action == SPI_SETDESKPATTERN))
    {
        _SEH2_TRY
        {
            if (Action == SPI_SETDESKWALLPAPER || Action == SPI_SETDESKPATTERN)
            {
                if (PreviousMode != KernelMode)
                    ProbeForRead(UserBuffer, sizeof(WCHAR), sizeof(WCHAR));
                W32kCaptureString(UserBuffer, Buffer->Path);
            }
            else
            {
                if (PreviousMode != KernelMode)
                    ProbeForRead(UserBuffer, InputSize, sizeof(UINT));
                RtlCopyMemory(Buffer, UserBuffer, InputSize);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
            W32kSetLastError(ERROR_NOACCESS);
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }

    W32kEnterUserExclusive();
    W32kEnsureSystemParametersLocked();
    Result = W32kSystemParametersLocked(Action, Param, Buffer, HasBuffer, (ULONG_PTR)UserBuffer, Flags, Dpi, &OutSize);
    if (Result && OutSize == 0)
    {
        W32kPublishSystemInfoLocked();
        if (Action == SPI_SETFONTSMOOTHING || Action == SPI_SETFONTSMOOTHINGTYPE ||
            Action == SPI_SETFONTSMOOTHINGORIENTATION)
        {
            W32kNotifyFontSmoothingLocked();
        }
    }
    W32kLeaveUser();

    if (Result && OutSize != 0)
    {
        ASSERT(HasBuffer);
        ASSERT(OutSize <= sizeof(*Buffer));
        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
                ProbeForWrite(UserBuffer, OutSize, sizeof(UCHAR));
            RtlCopyMemory(UserBuffer, Buffer, OutSize);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastError(ERROR_NOACCESS);
            Result = FALSE;
        }
        _SEH2_END;
    }

    /* TODO: broadcast WM_SETTINGCHANGE for SPIF_SENDCHANGE once a cross-process string can travel with it */
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
    return Result;
}

BOOL
APIENTRY
NtUserSystemParametersInfo(
    _In_ UINT Action,
    _In_ UINT Param,
    _Inout_opt_ PVOID Buffer,
    _In_ UINT Flags)
{
    PAGED_CODE();
    return W32kSystemParametersInfo(Action, Param, Buffer, Flags, W32K_DEFAULT_DPI);
}

VOID
NTAPI
W32kReloadSystemParameters(
    _In_ BOOLEAN DefaultUser)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    W32kLoadSystemParametersLocked(DefaultUser);
    W32kLeaveUser();
}

VOID
NTAPI
W32kSetSystemColorObjects(
    _In_reads_(Count) const HBRUSH *Brushes,
    _In_reads_(Count) const HPEN *Pens,
    _In_ ULONG Count)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(Count == W32K_SYSTEM_COLOR_COUNT);

    W32kEnterUserExclusive();
    for (Index = 0; Index < Count && Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        W32kColorBrushes[Index] = Brushes[Index];
        W32kColorPens[Index] = Pens[Index];
    }
    W32kEnsureSystemParametersLocked();
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32K_SYSTEM_COLOR_COUNT);
    W32kLeaveUser();
}

VOID
NTAPI
W32kSetDialogBaseUnits(
    _In_ ULONG Units)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();

    PAGED_CODE();
    ASSERT(LOWORD(Units) != 0);
    ASSERT(HIWORD(Units) != 0);

    if (System != NULL)
        WriteULongRelease(&System->DialogBaseUnits, Units);
}

VOID
NTAPI
W32kGetNonClientMetricsLocked(
    _Out_ PNONCLIENTMETRICSW Metrics,
    _In_ ULONG Dpi)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureSystemParametersLocked();
    W32kGetNonClientMetrics(Metrics, Dpi != 0 ? Dpi : W32K_DEFAULT_DPI);
}

ULONG
NTAPI
W32kGetSystemParameterLocked(
    _In_ UINT Action)
{
    ULONG Index;
    ULONG Value = 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureSystemParametersLocked();
    Index = W32kFindValue(Action, FALSE);
    if (Index == MAXULONG)
        return 0;
    W32kGetValueAsUlong(Index, &Value);
    return Value;
}

COLORREF
NTAPI
W32kGetSysColor(
    _In_ INT Index)
{
    ASSERT(W32kIsUserLocked());

    if (Index < 0 || Index >= W32K_SYSTEM_COLOR_COUNT)
        return 0;
    return W32kSysParams.Colors[Index];
}

HBRUSH
NTAPI
W32kGetSysColorBrush(
    _In_ INT Index)
{
    ASSERT(W32kIsUserLocked());

    if (Index < 0 || Index >= W32K_SYSTEM_COLOR_COUNT)
        return NULL;
    return W32kColorBrushes[Index];
}

HPEN
NTAPI
W32kGetSysColorPen(
    _In_ INT Index)
{
    ASSERT(W32kIsUserLocked());

    if (Index < 0 || Index >= W32K_SYSTEM_COLOR_COUNT)
        return NULL;
    return W32kColorPens[Index];
}

BOOL
APIENTRY
NtUserSetSysColors(
    _In_ INT Count,
    _In_reads_(Count) const INT *Indices,
    _In_reads_(Count) const COLORREF *Colors)
{
    INT Captured[W32K_SYSTEM_COLOR_COUNT];
    COLORREF Values[W32K_SYSTEM_COLOR_COUNT];
    INT Index;

    PAGED_CODE();

    if (Count <= 0 || Count > W32K_SYSTEM_COLOR_COUNT)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
        {
            ProbeForRead(Indices, Count * sizeof(INT), sizeof(INT));
            ProbeForRead(Colors, Count * sizeof(COLORREF), sizeof(COLORREF));
        }
        RtlCopyMemory(Captured, Indices, Count * sizeof(INT));
        RtlCopyMemory(Values, Colors, Count * sizeof(COLORREF));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    W32kEnterUserExclusive();
    W32kEnsureSystemParametersLocked();
    for (Index = 0; Index < Count; Index++)
    {
        if (Captured[Index] >= 0 && Captured[Index] < W32K_SYSTEM_COLOR_COUNT)
            W32kSysParams.Colors[Captured[Index]] = Values[Index] & 0x00FFFFFF;
    }
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32K_SYSTEM_COLOR_COUNT);
    W32kLeaveUser();

    /* TODO: send WM_SYSCOLORCHANGE to every top-level window and repaint them */
    return TRUE;
}

VOID
W32kPublishSystemInfo(VOID)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    W32kEnsureSystemParametersLocked();
    W32kPublishSystemInfoLocked();
    W32kLeaveUser();
}
