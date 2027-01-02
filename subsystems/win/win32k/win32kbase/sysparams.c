/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     System parameters, system metrics and system colours
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <ntstrsafe.h>
#include <ntddkbd.h>
#include <ndk/inbvfuncs.h>
#include <libernt/lntspi.h>

/* More pairs than this only repeat colors */
#define W32K_MAX_COLOR_CHANGES 0x10000
#define W32K_MIN_BORDER 1
#define W32K_MAX_BORDER 50
#define W32K_MIN_MOUSE_SPEED 1
#define W32K_MAX_MOUSE_SPEED 20
#define W32K_SPI_GETCURSORSIZE 0x2028
#define W32K_TAG_SPI 'yK3W'
#define W32K_SPI_VALUE_BUFFER 1024
#define W32K_MAX_LOW_LEVEL_HOOK_TIMEOUT 1000
#define W32K_DEFAULT_DPI 96
#define W32K_MAX_SYSTEM_DPI 480
#define W32K_FIRMWARE_TABLE_SMBIOS 'RSMB'
#define W32K_SMBIOS_HEADER 8
#define W32K_SMBIOS_MAX_SIZE (1024 * 1024)
#define W32K_SMBIOS_CHASSIS 3
#define W32K_SMBIOS_CHASSIS_TYPE 5
#define W32K_SMBIOS_END 127
#define W32K_MIN_SCALED_WIDTH 1280
#define W32K_MIN_SCALED_HEIGHT 1000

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
    W32kSpiKeyStickyKeys,
    W32kSpiKeyToggleKeys,
    W32kSpiKeyKeyboardResponse,
    W32kSpiKeyMouseKeys,
    W32kSpiKeyTimeOut,
    W32kSpiKeySoundSentry,
    W32kSpiKeyHighContrast,
    W32kSpiKeyLayoutToggle,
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
    L"Control Panel\\Accessibility\\StickyKeys",
    L"Control Panel\\Accessibility\\ToggleKeys",
    L"Control Panel\\Accessibility\\Keyboard Response",
    L"Control Panel\\Accessibility\\MouseKeys",
    L"Control Panel\\Accessibility\\TimeOut",
    L"Control Panel\\Accessibility\\SoundSentry",
    L"Control Panel\\Accessibility\\HighContrast",
    L"Keyboard Layout\\Toggle",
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

static const COLORREF W32kDefaultLightColors[W32K_SYSTEM_COLOR_COUNT] =
{
    RGB(200, 200, 200), RGB(0, 0, 0), RGB(153, 180, 209), RGB(191, 205, 219), RGB(240, 240, 240),
    RGB(255, 255, 255), RGB(100, 100, 100), RGB(0, 0, 0), RGB(0, 0, 0), RGB(0, 0, 0),
    RGB(180, 180, 180), RGB(244, 247, 252), RGB(171, 171, 171), RGB(0, 120, 215), RGB(255, 255, 255),
    RGB(240, 240, 240), RGB(160, 160, 160), RGB(109, 109, 109), RGB(0, 0, 0), RGB(0, 0, 0),
    RGB(255, 255, 255), RGB(105, 105, 105), RGB(227, 227, 227), RGB(0, 0, 0), RGB(255, 255, 225),
    RGB(0, 0, 0), RGB(0, 102, 204), RGB(185, 209, 234), RGB(215, 228, 242), RGB(0, 120, 215),
    RGB(240, 240, 240)
};

C_ASSERT(LNT_SYSTEM_COLORS == W32K_SYSTEM_COLOR_COUNT);

static const PCWSTR W32kColorNames[W32K_SYSTEM_COLOR_COUNT] =
{
    L"Scrollbar", L"Background", L"ActiveTitle", L"InactiveTitle", L"Menu", L"Window", L"WindowFrame",
    L"MenuText", L"WindowText", L"TitleText", L"ActiveBorder", L"InactiveBorder", L"AppWorkSpace", L"Hilight",
    L"HilightText", L"ButtonFace", L"ButtonShadow", L"GrayText", L"ButtonText", L"InactiveTitleText",
    L"ButtonHilight", L"ButtonDkShadow", L"ButtonLight", L"InfoText", L"InfoWindow", L"ButtonAlternateFace",
    L"HotTrackingColor", L"GradientActiveTitle", L"GradientInactiveTitle", L"MenuHilight", L"MenuBar"
};

#define W32K_MOUSE_CURVE_POINTS 5

/* The gain of the pointer over the speed of the mouse, with the state that carries over from one move to the next */
typedef struct _W32K_MOUSE_CURVES
{
    LONGLONG Speed[W32K_MOUSE_CURVE_POINTS];
    LONGLONG Gain[W32K_MOUSE_CURVE_POINTS];
    ULONG Segment;
    LONGLONG RemainderX;
    LONGLONG RemainderY;
} W32K_MOUSE_CURVES, *PW32K_MOUSE_CURVES;

typedef struct _W32K_SYSPARAMS
{
    BOOLEAN Loaded;
    LONG Values[RTL_NUMBER_OF(W32kSpiValues)];
    UCHAR UserPreferences[8];
    LOGFONTW Fonts[W32kSpiFontCount];
    /* The DPI each font height was set for */
    ULONG FontDpi[W32kSpiFontCount];
    WCHAR Wallpaper[MAX_PATH];
    LONG WallpaperStyle;
    LONG TileWallpaper;
    LONG LowLevelHooksTimeout;
    LONG LanguageHotkey;
    LONG LayoutHotkey;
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
    ULONG FilterKeysWait;
    W32K_MOUSE_CURVES MouseCurves;
    ULONG FilterKeysDelay;
    ULONG FilterKeysRepeat;
    ULONG FilterKeysBounce;
    ULONG MouseKeysMaxSpeed;
    ULONG MouseKeysTimeToMaxSpeed;
    ULONG SoundSentryFullScreenText;
    ULONG SoundSentryWindows;
    LONG MinAnimate;
} W32K_SYSPARAMS, *PW32K_SYSPARAMS;

#define W32K_FONT_SIZE_COUNT 16

typedef struct _W32K_FONT_SIZE
{
    LOGFONTW Font;
    LONG Height;
    LONG Width;
} W32K_FONT_SIZE, *PW32K_FONT_SIZE;

typedef struct _W32K_SYSPARAM_SESSION
{
    W32K_SYSPARAMS W32kSysParams;
    ULONG_PTR W32kFontSizeLock;
    W32K_FONT_SIZE W32kFontSizes[W32K_FONT_SIZE_COUNT];
    ULONG W32kNextFontSize;
    HBRUSH W32kColorBrushes[W32K_SYSTEM_COLOR_COUNT];
    HPEN W32kColorPens[W32K_SYSTEM_COLOR_COUNT];
    COLORREF W32kLightColors[W32K_SYSTEM_COLOR_COUNT];
    HBRUSH W32kLightColorBrushes[W32K_SYSTEM_COLOR_COUNT];
    BOOLEAN W32kLightColorsSet;
    BOOLEAN W32kThemeActive;
    ULONG W32kSystemDpi;
    ULONG W32kVirtualDpi;
} W32K_SYSPARAM_SESSION, *PW32K_SYSPARAM_SESSION;

W32K_DEFINE_SESSION_PART(W32kSysParamSession, W32K_SYSPARAM_SESSION, NULL);

#define W32kSysParamSessionOf() W32K_BASE_SESSION(W32kSysParamSession, W32K_SYSPARAM_SESSION)
#define W32kSysParams (W32kSysParamSessionOf()->W32kSysParams)
#define W32kColorBrushes (W32kSysParamSessionOf()->W32kColorBrushes)
#define W32kColorPens (W32kSysParamSessionOf()->W32kColorPens)
#define W32kLightColors (W32kSysParamSessionOf()->W32kLightColors)
#define W32kLightColorBrushes (W32kSysParamSessionOf()->W32kLightColorBrushes)
#define W32kLightColorsSet (W32kSysParamSessionOf()->W32kLightColorsSet)
#define W32kThemeActive (W32kSysParamSessionOf()->W32kThemeActive)

/* The system DPI is chosen when the display of the session starts and stays the same until it ends */
#define W32kSystemDpi (W32kSysParamSessionOf()->W32kSystemDpi)

ULONG
W32kGetSystemDpi(VOID)
{
    ULONG Dpi = W32kSystemDpi;

    ASSERT(Dpi == 0 || (Dpi >= W32K_DEFAULT_DPI && Dpi <= W32K_MAX_SYSTEM_DPI));
    return Dpi != 0 ? Dpi : W32K_DEFAULT_DPI;
}

/* The windows of DPI unaware threads are scaled by the compositor, so only while there is one */
VOID
NTAPI
W32kSetDpiVirtualization(
    _In_ BOOLEAN Enable)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();
    ULONG Dpi = W32kGetSystemDpi();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!Enable || Dpi == W32K_DEFAULT_DPI)
        Dpi = 0;
    W32kSysParamSessionOf()->W32kVirtualDpi = Dpi;
    if (System != NULL)
        WriteULongNoFence(&System->VirtualDpi, Dpi);
}

ULONG
NTAPI
W32kGetVirtualDpi(VOID)
{
    ULONG Dpi = ReadULongNoFence(&W32kSysParamSessionOf()->W32kVirtualDpi);

    ASSERT(Dpi == 0 || (Dpi > W32K_DEFAULT_DPI && Dpi <= W32K_MAX_SYSTEM_DPI));
    return Dpi;
}

UINT
NTAPI
W32kGetDoubleClickTime(VOID)
{
    ASSERT(W32kIsUserLocked());

    /* A stored time of 0 stands for the default */
    return W32kSysParams.Values[W32kSpiDoubleClickTime] != 0 ? (UINT)W32kSysParams.Values[W32kSpiDoubleClickTime] : 500;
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

/* Images older than Windows Vista see the padded border folded into the sizing frame */
static
BOOLEAN
W32kIsLegacyImage(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    return W32Thread != NULL && (ReadULongNoFence(&W32Thread->Process->Flags) & W32K_PROCESS_LEGACY_IMAGE);
}

static
LONG
W32kReadSystemMetric(
    _In_ INT Index,
    _In_ BOOLEAN Logical)
{
    PW32K_USER_SYSTEM_INFO System;
    const LONG *Metrics;

    ASSERT(W32kIsUserLocked());
    System = W32kGetSharedSystemInfo();
    if (System == NULL || Index < 0 || Index >= W32K_SYSTEM_METRIC_COUNT)
        return 0;
    Metrics = Logical ? System->LogicalMetrics : System->Metrics;
    if ((Index == SM_CXFRAME || Index == SM_CYFRAME || Index == SM_CXPADDEDBORDER) && W32kIsLegacyImage())
        return (Index == SM_CXPADDEDBORDER) ? 0 : Metrics[Index] + Metrics[SM_CXPADDEDBORDER];
    return Metrics[Index];
}

LONG
NTAPI
W32kGetSystemMetric(
    _In_ INT Index)
{
    return W32kReadSystemMetric(Index, FALSE);
}

/* What a DPI unaware program sees */
LONG
NTAPI
W32kGetLogicalSystemMetric(
    _In_ INT Index)
{
    return W32kReadSystemMetric(Index, TRUE);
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
W32kOpenMonitorScaleKey(
    _In_ HANDLE Root,
    _In_ PCWSTR Monitor,
    _In_ BOOLEAN Create,
    _Out_ PHANDLE Handle)
{
    static UNICODE_STRING Settings = RTL_CONSTANT_STRING(L"Control Panel\\Desktop\\PerMonitorSettings");
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    HANDLE Parent;
    NTSTATUS Status;

    PAGED_CODE();

    *Handle = NULL;
    InitializeObjectAttributes(&Attributes, &Settings, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    if (Create)
        Status = ZwCreateKey(&Parent, KEY_CREATE_SUB_KEY, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    else
        Status = ZwOpenKey(&Parent, KEY_ENUMERATE_SUB_KEYS, &Attributes);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Name, Monitor);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    if (Create)
        Status = ZwCreateKey(Handle, KEY_SET_VALUE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    else
        Status = ZwOpenKey(Handle, KEY_QUERY_VALUE, &Attributes);
    ZwClose(Parent);
    return Status;
}

LONG
W32kLoadMonitorScale(
    _In_ BOOLEAN DefaultUser,
    _In_ PCWSTR Monitor)
{
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"DpiValue");
    struct
    {
        KEY_VALUE_PARTIAL_INFORMATION Info;
        UCHAR Data[sizeof(LONG)];
    } Value;
    HANDLE Root;
    HANDLE Key;
    ULONG Length;
    LONG Step = 0;

    PAGED_CODE();

    if (!NT_SUCCESS(W32kOpenUserRoot(DefaultUser, KEY_READ, &Root)))
        return 0;
    if (NT_SUCCESS(W32kOpenMonitorScaleKey(Root, Monitor, FALSE, &Key)))
    {
        if (NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Value, sizeof(Value), &Length)) &&
            Value.Info.Type == REG_DWORD && Value.Info.DataLength == sizeof(LONG))
        {
            RtlCopyMemory(&Step, Value.Info.Data, sizeof(Step));
        }
        ZwClose(Key);
    }
    ZwClose(Root);
    return Step;
}

BOOLEAN
W32kSaveMonitorScale(
    _In_ PCWSTR Monitor,
    _In_ LONG Step)
{
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"DpiValue");
    HANDLE Root;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();

    Status = W32kOpenUserRoot(FALSE, KEY_CREATE_SUB_KEY, &Root);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = W32kOpenMonitorScaleKey(Root, Monitor, TRUE, &Key);
    ZwClose(Root);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Status = ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Step, sizeof(Step));
    ZwClose(Key);
    return NT_SUCCESS(Status);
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
    ULONG Result = 0;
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
    /* A value past MAXLONG, such as 2147483648, keeps its 32 bits */
    *Value = (LONG)(Negative ? 0UL - Result : Result);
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

/* The chassis types of the SMBIOS specification that have a built-in screen close to the user */
static
BOOLEAN
W32kIsPortableChassis(
    _In_ UCHAR Type)
{
    switch (Type)
    {
        case 0x08: /* Portable */
        case 0x09: /* Laptop */
        case 0x0A: /* Notebook */
        case 0x0B: /* Hand held */
        case 0x0E: /* Sub notebook */
        case 0x1E: /* Tablet */
        case 0x1F: /* Convertible */
        case 0x20: /* Detachable */
            return TRUE;
        default:
            return FALSE;
    }
}

/* The first chassis of the raw SMBIOS structures: each is a formatted area followed by strings that end with two NULs */
static
BOOLEAN
W32kFindPortableChassis(
    _In_reads_bytes_(Length) const UCHAR *Table,
    _In_ ULONG Length)
{
    ULONG Offset = 0;
    ULONG Size;

    while (Length - Offset >= 4)
    {
        Size = Table[Offset + 1];
        if (Size < 4 || Size > Length - Offset || Table[Offset] == W32K_SMBIOS_END)
            return FALSE;
        if (Table[Offset] == W32K_SMBIOS_CHASSIS)
            return Size > W32K_SMBIOS_CHASSIS_TYPE && W32kIsPortableChassis(Table[Offset + W32K_SMBIOS_CHASSIS_TYPE] & 0x7F);
        Offset += Size;
        while (Length - Offset >= 2 && (Table[Offset] != 0 || Table[Offset + 1] != 0))
            Offset++;
        if (Length - Offset < 2)
            return FALSE;
        Offset += 2;
        ASSERT(Offset <= Length);
    }
    return FALSE;
}

static
BOOLEAN
W32kIsPortableComputer(VOID)
{
    SYSTEM_FIRMWARE_TABLE_INFORMATION Query;
    PSYSTEM_FIRMWARE_TABLE_INFORMATION Info;
    ULONG Header = FIELD_OFFSET(SYSTEM_FIRMWARE_TABLE_INFORMATION, TableBuffer);
    ULONG Length = 0;
    BOOLEAN Portable = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Query, sizeof(Query));
    Query.ProviderSignature = W32K_FIRMWARE_TABLE_SMBIOS;
    Query.Action = SystemFirmwareTable_Get;
    Status = ZwQuerySystemInformation(SystemFirmwareTableInformation, &Query, sizeof(Query), &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL || Length <= Header + W32K_SMBIOS_HEADER || Length > W32K_SMBIOS_MAX_SIZE)
        return FALSE;
    Info = ExAllocatePoolZero(PagedPool, Length, W32K_TAG_SPI);
    if (Info == NULL)
        return FALSE;
    Info->ProviderSignature = W32K_FIRMWARE_TABLE_SMBIOS;
    Info->Action = SystemFirmwareTable_Get;
    Status = ZwQuerySystemInformation(SystemFirmwareTableInformation, Info, Length, NULL);
    if (NT_SUCCESS(Status) && Info->TableBufferLength > W32K_SMBIOS_HEADER && Info->TableBufferLength <= Length - Header)
    {
        Portable = W32kFindPortableChassis(Info->TableBuffer + W32K_SMBIOS_HEADER,
                                           Info->TableBufferLength - W32K_SMBIOS_HEADER);
    }
    ExFreePoolWithTag(Info, W32K_TAG_SPI);
    return Portable;
}

/* The built-in screen of a portable computer gets the largest scale that leaves it 1280 by 1000 scaled pixels */
static
ULONG
W32kRecommendedDpi(
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    static const ULONG Dpis[] = { 96, 120, 144, 168, 192, 216, 240, 288, 336, 384, 432, 480 };
    ULONG Index = 0;

    while (Index + 1 < RTL_NUMBER_OF(Dpis) &&
           (ULONGLONG)Width * W32K_DEFAULT_DPI / Dpis[Index + 1] >= W32K_MIN_SCALED_WIDTH &&
           (ULONGLONG)Height * W32K_DEFAULT_DPI / Dpis[Index + 1] >= W32K_MIN_SCALED_HEIGHT)
        Index++;
    return Dpis[Index];
}

/* USERProcessHandleQuota: how many user objects a process may own */
ULONG
W32kReadUserObjectQuota(
    _In_ ULONG Default,
    _In_ ULONG Minimum,
    _In_ ULONG Maximum)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Windows");
    OBJECT_ATTRIBUTES Attributes;
    LONG Quota = (LONG)Default;
    PVOID Buffer;
    HANDLE Key;

    PAGED_CODE();
    ASSERT(Minimum <= Default);
    ASSERT(Default <= Maximum);
    ASSERT(Maximum <= MAXLONG);

    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer == NULL)
        return Default;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&Key, KEY_READ, &Attributes)))
    {
        if (!W32kQueryNumber(Key, L"USERProcessHandleQuota", Buffer, &Quota) || Quota < (LONG)Minimum || Quota > (LONG)Maximum)
            Quota = (LONG)Default;
        ZwClose(Key);
    }
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
    return (ULONG)Quota;
}

VOID
W32kLoadSystemDpi(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontDPI");
    OBJECT_ATTRIBUTES Attributes;
    ULONG Width = 0;
    ULONG Height = 0;
    PVOID Buffer;
    HANDLE Key;
    LONG Dpi = W32K_DEFAULT_DPI;

    PAGED_CODE();

    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer != NULL)
    {
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        if (NT_SUCCESS(ZwOpenKey(&Key, KEY_READ, &Attributes)))
        {
            if (!W32kQueryNumber(Key, L"LogPixels", Buffer, &Dpi) || Dpi < W32K_DEFAULT_DPI || Dpi > W32K_MAX_SYSTEM_DPI)
                Dpi = W32K_DEFAULT_DPI;
            ZwClose(Key);
        }
        ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
    }
    if (Dpi == W32K_DEFAULT_DPI && InbvQueryBootScreen(NULL, 0, &Width, &Height) == STATUS_BUFFER_TOO_SMALL &&
        W32kIsPortableComputer())
    {
        Dpi = W32kRecommendedDpi(Width, Height);
    }
    ASSERT(Dpi >= W32K_DEFAULT_DPI);
    ASSERT(Dpi <= W32K_MAX_SYSTEM_DPI);
    W32kSystemDpi = Dpi;
}

static
VOID
W32kLoadLayoutToggle(
    _In_opt_ HANDLE Key,
    _In_ PVOID Buffer)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kQueryNumber(Key, L"Language Hotkey", Buffer, &W32kSysParams.LanguageHotkey))
        W32kSysParams.LanguageHotkey = W32K_TOGGLE_LEFT_ALT;
    if (!W32kQueryNumber(Key, L"Layout Hotkey", Buffer, &W32kSysParams.LayoutHotkey))
        W32kSysParams.LayoutHotkey = W32K_TOGGLE_CONTROL;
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

    W32kSysParams.FontDpi[Font] = W32K_DEFAULT_DPI;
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
    LONG Raw = W32kSysParams.Values[Index];

    ASSERT(W32kSpiValues[Index].Kind == W32kSpiTwips);
    /* Only the system DPI gets the exact size, the others scale the whole pixels of 96 DPI */
    if (Dpi == W32kGetSystemDpi())
        return W32kTwipsToPixels(Raw, Dpi);
    return W32kMapToDpi(W32kTwipsToPixels(Raw, W32K_DEFAULT_DPI), Dpi);
}

static
LONG
W32kFontHeight(
    _In_ W32K_SPI_FONT Font,
    _In_ ULONG Dpi)
{
    ASSERT(W32kSysParams.FontDpi[Font] != 0);
    return W32kMulDiv(W32kSysParams.Fonts[Font].lfHeight, (LONG)Dpi, (LONG)W32kSysParams.FontDpi[Font]);
}

static
VOID
W32kFontTextSize(
    _In_ const LOGFONTW *Font,
    _Out_ PLONG Height,
    _Out_ PLONG AverageWidth)
{
    PW32K_SYSPARAM_SESSION Session = W32kSysParamSessionOf();
    LONG Em = Font->lfHeight < 0 ? -Font->lfHeight : Font->lfHeight;
    PW32K_FONT_SIZE Size;
    BOOLEAN Found = FALSE;
    ULONG Index;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&Session->W32kFontSizeLock);
    for (Index = 0; Index < W32K_FONT_SIZE_COUNT && !Found; Index++)
    {
        Size = &Session->W32kFontSizes[Index];
        if (Size->Width > 0 && RtlEqualMemory(&Size->Font, Font, sizeof(*Font)))
        {
            *Height = Size->Height;
            *AverageWidth = Size->Width;
            Found = TRUE;
        }
    }
    ExReleasePushLockShared(&Session->W32kFontSizeLock);
    KeLeaveCriticalRegion();
    if (Found)
        return;

    if (W32kFullCallbacks.MeasureFont != NULL && W32kFullCallbacks.MeasureFont(Font, Height, AverageWidth))
    {
        ASSERT(*Height > 0);
        ASSERT(*AverageWidth > 0);
        KeEnterCriticalRegion();
        ExAcquirePushLockExclusive(&Session->W32kFontSizeLock);
        Size = &Session->W32kFontSizes[Session->W32kNextFontSize];
        Session->W32kNextFontSize = (Session->W32kNextFontSize + 1) % W32K_FONT_SIZE_COUNT;
        Size->Font = *Font;
        Size->Height = *Height;
        Size->Width = *AverageWidth;
        ExReleasePushLockExclusive(&Session->W32kFontSizeLock);
        KeLeaveCriticalRegion();
        return;
    }

    /* Before the font engine runs, the em height is scaled by the Segoe UI cell ratio */
    if (Font->lfHeight < 0)
        *Height = W32kMulDiv(Em, 4, 3);
    else
        *Height = Em;
    *AverageWidth = Em != 0 ? W32kMulDiv(Em, 7, 12) : 10;
}

/* The classic theme has no padded border */
static
LONG
W32kPaddedBorderWidth(
    _In_ ULONG Dpi)
{
    return ReadBooleanNoFence(&W32kThemeActive) ? W32kSpiPixels(W32kSpiPaddedBorderWidth, Dpi) : 0;
}

/* The width of a caption button follows the caption height; the stored width only counts for SM_CXMIN */
static
LONG
W32kCaptionButtonWidth(
    _In_ LONG CaptionHeight)
{
    return max(W32kMulDiv(CaptionHeight, 28, 17), 8);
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
    Metrics->iBorderWidth = W32kMapToDpi(W32kSpiPixels(W32kSpiBorder, W32K_DEFAULT_DPI), Dpi);
    Metrics->iScrollWidth = W32kSpiPixels(W32kSpiScrollWidth, Dpi);
    Metrics->iScrollHeight = W32kSpiPixels(W32kSpiScrollHeight, Dpi);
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
    Metrics->iPaddedBorderWidth = W32kPaddedBorderWidth(Dpi);

    for (Font = W32kSpiFontCaption; Font <= W32kSpiFontMessage; Font++)
    {
        PLOGFONTW LogFont = Font == W32kSpiFontCaption ? &Metrics->lfCaptionFont :
                            Font == W32kSpiFontSmCaption ? &Metrics->lfSmCaptionFont :
                            Font == W32kSpiFontMenu ? &Metrics->lfMenuFont :
                            Font == W32kSpiFontStatus ? &Metrics->lfStatusFont : &Metrics->lfMessageFont;
        LogFont->lfHeight = W32kFontHeight((W32K_SPI_FONT)Font, Dpi);
    }

    Metrics->iBorderWidth = max(Metrics->iBorderWidth, 1);
    Metrics->iCaptionWidth = W32kCaptionButtonWidth(Metrics->iCaptionHeight);
    Metrics->iScrollWidth = max(Metrics->iScrollWidth, 8);
    Metrics->iScrollHeight = max(Metrics->iScrollHeight, 8);
    W32kFontTextSize(&Metrics->lfMenuFont, &Height, &Width);
    Metrics->iMenuHeight = max(Metrics->iMenuHeight, 2 + Height);
    W32kFontTextSize(&Metrics->lfCaptionFont, &Height, &Width);
    Metrics->iCaptionHeight = max(Metrics->iCaptionHeight, 2 + Height);
    W32kFontTextSize(&Metrics->lfSmCaptionFont, &Height, &Width);
    Metrics->iSmCaptionHeight = max(Metrics->iSmCaptionHeight, 2 + Height);
}

/* The cursor comes in three sizes only */
static
LONG
W32kCursorSizeForDpi(
    _In_ ULONG Dpi)
{
    LONG Size = W32kMapToDpi(32, Dpi);

    return Size >= 96 ? 96 : Size >= 64 ? 64 : Size >= 48 ? 48 : 32;
}

static
VOID
W32kComputeMetrics(
    _Out_writes_(W32K_SYSTEM_METRIC_COUNT) PLONG Metrics,
    _In_ const RECT *Primary,
    _In_ const RECT *Work,
    _In_ const RECT *Virtual,
    _In_ ULONG MonitorCount,
    _In_ ULONG Dpi)
{
    NONCLIENTMETRICSW Nc;
    LONG Height, Width;
    LONG Frame, Border, Padded, Sizing, Line;

    PAGED_CODE();

    RtlZeroMemory(Metrics, W32K_SYSTEM_METRIC_COUNT * sizeof(LONG));
    W32kGetNonClientMetrics(&Nc, Dpi);
    /* The lines of a frame get thicker with the DPI only without a theme */
    Line = ReadBooleanNoFence(&W32kThemeActive) ? 1 : max(W32kMapToDpi(1, Dpi), 1);
    Border = max(W32kSpiPixels(W32kSpiBorder, Dpi), 1);
    Frame = 3 * Line + Border;
    Padded = W32kPaddedBorderWidth(Dpi);
    Sizing = Frame + Padded;

    Metrics[SM_CXSCREEN] = Primary->right - Primary->left;
    Metrics[SM_CYSCREEN] = Primary->bottom - Primary->top;
    Metrics[SM_CXVSCROLL] = max(W32kSpiPixels(W32kSpiScrollWidth, Dpi), 8);
    Metrics[SM_CYHSCROLL] = Metrics[SM_CXVSCROLL];
    Metrics[SM_CYCAPTION] = Nc.iCaptionHeight + 1;
    Metrics[SM_CXBORDER] = Line;
    Metrics[SM_CYBORDER] = Line;
    Metrics[SM_CXDLGFRAME] = 3 * Line;
    Metrics[SM_CYDLGFRAME] = 3 * Line;
    Metrics[SM_CYVTHUMB] = max(W32kSpiPixels(W32kSpiScrollHeight, Dpi), 8);
    Metrics[SM_CXHTHUMB] = Metrics[SM_CYVTHUMB];
    Metrics[SM_CXICON] = W32kMapToDpi(32, Dpi);
    Metrics[SM_CYICON] = Metrics[SM_CXICON];
    Metrics[SM_CXCURSOR] = W32kCursorSizeForDpi(Dpi);
    Metrics[SM_CYCURSOR] = Metrics[SM_CXCURSOR];
    Metrics[SM_CYMENU] = Nc.iMenuHeight + 1;
    Metrics[SM_CXFRAME] = Frame;
    Metrics[SM_CYFRAME] = Frame;
    Metrics[SM_CYKANJIWINDOW] = 0;
    Metrics[SM_MOUSEPRESENT] = W32kSessionHasDisplayDevices();
    Metrics[SM_CYVSCROLL] = Metrics[SM_CYVTHUMB];
    Metrics[SM_CXHSCROLL] = Metrics[SM_CYVTHUMB];
    Metrics[SM_DEBUG] = 0;
    Metrics[SM_SWAPBUTTON] = W32kSysParams.Values[W32kSpiMouseButtonSwap];
    W32kFontTextSize(&Nc.lfCaptionFont, &Height, &Width);
    Metrics[SM_CXMIN] = 3 * max(W32kSpiPixels(W32kSpiCaptionWidth, Dpi), 8) + Nc.iCaptionHeight + 4 * Width +
                         2 * Sizing + 4;
    Metrics[SM_CYMIN] = Metrics[SM_CYCAPTION] + 2 * Sizing;
    Metrics[SM_CXSIZE] = Nc.iCaptionWidth;
    Metrics[SM_CYSIZE] = Nc.iCaptionHeight;
    Metrics[SM_CXMINTRACK] = Metrics[SM_CXMIN];
    Metrics[SM_CYMINTRACK] = Metrics[SM_CYMIN];
    Metrics[SM_CXDOUBLECLK] = W32kSysParams.Values[W32kSpiDoubleClickWidth];
    Metrics[SM_CYDOUBLECLK] = W32kSysParams.Values[W32kSpiDoubleClickHeight];
    Metrics[SM_CXICONSPACING] = W32kSpiPixels(W32kSpiIconHorizontalSpacing, Dpi);
    Metrics[SM_CYICONSPACING] = W32kSpiPixels(W32kSpiIconVerticalSpacing, Dpi);
    Metrics[SM_MENUDROPALIGNMENT] = W32kSysParams.Values[W32kSpiMenuDropAlignment];
    Metrics[SM_PENWINDOWS] = 0;
    /* User32 handles double-byte characters when the system ANSI code page is a DBCS one */
    Metrics[SM_DBCSENABLED] = NLS_MB_CODE_PAGE_TAG ? TRUE : FALSE;
    Metrics[SM_CMOUSEBUTTONS] = W32kSessionHasDisplayDevices() ? 3 : 0;
    Metrics[SM_SECURE] = 0;
    Metrics[SM_CXEDGE] = 2 * Line;
    Metrics[SM_CYEDGE] = 2 * Line;
    Metrics[SM_CXMINIMIZED] = W32kSysParams.Values[W32kSpiMinWidth] + 6;
    Metrics[SM_CYMINIMIZED] = Nc.iCaptionHeight + 6;
    Metrics[SM_CXMINSPACING] = Metrics[SM_CXMINIMIZED] + W32kSysParams.Values[W32kSpiMinHorzGap];
    Metrics[SM_CYMINSPACING] = Metrics[SM_CYMINIMIZED] + W32kSysParams.Values[W32kSpiMinVertGap];
    Metrics[SM_CXSMICON] = W32kMapToDpi(16, Dpi);
    Metrics[SM_CYSMICON] = Metrics[SM_CXSMICON];
    Metrics[SM_CYSMCAPTION] = Nc.iSmCaptionHeight + 1;
    Metrics[SM_CXSMSIZE] = W32kSpiPixels(W32kSpiSmCaptionWidth, Dpi);
    Metrics[SM_CYSMSIZE] = Nc.iSmCaptionHeight;
    Metrics[SM_CXMENUSIZE] = W32kSpiPixels(W32kSpiMenuWidth, Dpi);
    Metrics[SM_CYMENUSIZE] = Nc.iMenuHeight;
    Metrics[SM_ARRANGE] = W32kSysParams.Values[W32kSpiMinArrange];
    Metrics[SM_CXMAXTRACK] = Virtual->right - Virtual->left + 4 + 2 * Sizing;
    Metrics[SM_CYMAXTRACK] = Virtual->bottom - Virtual->top + 4 + 2 * Sizing;
    Metrics[SM_CXMAXIMIZED] = Work->right - Work->left + 2 * Sizing;
    Metrics[SM_CYMAXIMIZED] = Work->bottom - Work->top + 2 * Sizing;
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
    Metrics[SM_MOUSEWHEELPRESENT] = W32kSessionHasDisplayDevices();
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
    Metrics[SM_CXPADDEDBORDER] = Padded;
    Metrics[SM_DIGITIZER] = 0;
    Metrics[SM_MAXIMUMTOUCHES] = 0;
    Metrics[SM_CMETRICS] = SM_CMETRICS;
}

/* A metric computed for one DPI from the current settings and displays; nothing is cached */
LONG
NTAPI
W32kGetSystemMetricForDpi(
    _In_ INT Index,
    _In_ ULONG Dpi)
{
    LONG Metrics[W32K_SYSTEM_METRIC_COUNT];
    RECT Primary, Work, Virtual;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Dpi == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Index < 0 || Index >= W32K_SYSTEM_METRIC_COUNT)
        return 0;
    if (!W32kSysParams.Loaded)
        return W32kGetSystemMetric(Index);
    switch (Index)
    {
        /* The same for every DPI, as the caller sees them */
        case SM_CXSCREEN:
        case SM_CYSCREEN:
        case SM_CXFULLSCREEN:
        case SM_CYFULLSCREEN:
        case SM_CXMINIMIZED:
        case SM_CYMINIMIZED:
        case SM_CXMINSPACING:
        case SM_CYMINSPACING:
        case SM_CXMAXTRACK:
        case SM_CYMAXTRACK:
        case SM_CXMAXIMIZED:
        case SM_CYMAXIMIZED:
        case SM_XVIRTUALSCREEN:
        case SM_YVIRTUALSCREEN:
        case SM_CXVIRTUALSCREEN:
        case SM_CYVIRTUALSCREEN:
            return W32kReadSystemMetric(Index, W32kFullCallbacks.CallerVirtualDpi != NULL &&
                                               W32kFullCallbacks.CallerVirtualDpi() != 0);
    }
    W32kGetPrimaryMonitorLocked(&Primary, &Work);
    W32kGetVirtualScreenLocked(&Virtual);
    W32kComputeMetrics(Metrics, &Primary, &Work, &Virtual, W32kGetMonitorCountLocked(), Dpi);
    return Metrics[Index];
}

static
VOID
W32kPublishSystemInfoLocked(VOID)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();
    LONG Metrics[W32K_SYSTEM_METRIC_COUNT];
    RECT Primary, Work, Virtual;
    ULONG SystemDpi = W32kGetSystemDpi();
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    if (System == NULL)
        return;

    W32kGetPrimaryMonitorLocked(&Primary, &Work);
    W32kGetVirtualScreenLocked(&Virtual);
    W32kComputeMetrics(Metrics, &Primary, &Work, &Virtual, W32kGetMonitorCountLocked(), SystemDpi);

    for (Index = 0; Index < W32K_SYSTEM_METRIC_COUNT; Index++)
        WriteNoFence(&System->Metrics[Index], Metrics[Index]);
    if (SystemDpi != W32K_DEFAULT_DPI)
    {
        W32kDpiRectToLogical(&Primary, SystemDpi);
        W32kDpiRectToLogical(&Work, SystemDpi);
        W32kDpiRectToLogical(&Virtual, SystemDpi);
        W32kComputeMetrics(Metrics, &Primary, &Work, &Virtual, W32kGetMonitorCountLocked(), W32K_DEFAULT_DPI);
        /* Minimized windows are not scaled */
        Metrics[SM_CXMINIMIZED] = System->Metrics[SM_CXMINIMIZED];
        Metrics[SM_CYMINIMIZED] = System->Metrics[SM_CYMINIMIZED];
        Metrics[SM_CXMINSPACING] = System->Metrics[SM_CXMINSPACING];
        Metrics[SM_CYMINSPACING] = System->Metrics[SM_CYMINSPACING];
    }
    for (Index = 0; Index < W32K_SYSTEM_METRIC_COUNT; Index++)
        WriteNoFence(&System->LogicalMetrics[Index], Metrics[Index]);
    for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
    {
        WriteULongNoFence(&System->Colors[Index], W32kSysParams.Colors[Index]);
        WriteULong64NoFence(&System->ColorBrushes[Index], (ULONG64)(ULONG_PTR)W32kColorBrushes[Index]);
        WriteULong64NoFence(&System->ColorPens[Index], (ULONG64)(ULONG_PTR)W32kColorPens[Index]);
        WriteULongNoFence(&System->LightColors[Index], W32kLightColors[Index]);
        WriteULong64NoFence(&System->LightColorBrushes[Index], (ULONG64)(ULONG_PTR)W32kLightColorBrushes[Index]);
    }
    WriteNoFence(&System->ThemeActive, W32kThemeActive);
    WriteULongNoFence(&System->SystemDpi, SystemDpi);
    WriteULongNoFence(&System->VirtualDpi, W32kGetVirtualDpi());
    W32kPublishMonitorsLocked(System);
    WriteNoFence(&System->CaretBlinkingEnabled, 1);
    MemoryBarrier();
}

static ULONG W32kFindValue(_In_ UINT Action, _In_ BOOLEAN Set);

static
VOID
W32kLoadWallpaperStyle(
    _In_opt_ HANDLE Key,
    _In_ PVOID Buffer)
{
    PAGED_CODE();

    /* TODO: WallpaperOriginX and WallpaperOriginY */
    if (!W32kQueryNumber(Key, L"WallpaperStyle", Buffer, &W32kSysParams.WallpaperStyle))
        W32kSysParams.WallpaperStyle = 0;
    if (!W32kQueryNumber(Key, L"TileWallpaper", Buffer, &W32kSysParams.TileWallpaper))
        W32kSysParams.TileWallpaper = 0;
}

/* The shell writes the style values and then sets the wallpaper, so they are read again with it */
static
VOID
W32kReloadWallpaperStyleLocked(
    _In_ BOOLEAN ReloadPath)
{
    HANDLE Root, Key;
    PVOID Buffer;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer == NULL)
        return;
    if (NT_SUCCESS(W32kOpenUserRoot(FALSE, KEY_READ, &Root)))
    {
        if (NT_SUCCESS(W32kOpenSpiKey(Root, W32kSpiKeyDesktop, FALSE, &Key)))
        {
            /* SETWALLPAPER_DEFAULT and a NULL path take the wallpaper of the registry again */
            if (ReloadPath)
                W32kLoadString(Key, L"Wallpaper", Buffer, W32kSysParams.Wallpaper);
            W32kLoadWallpaperStyle(Key, Buffer);
            ZwClose(Key);
        }
        ZwClose(Root);
    }
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
}

/* SPI_SETLANGTOGGLE: the hot keys of the input languages are read from the registry again */
static
VOID
W32kReloadLayoutToggleLocked(VOID)
{
    HANDLE Root, Key;
    PVOID Buffer;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer == NULL)
        return;
    if (NT_SUCCESS(W32kOpenUserRoot(FALSE, KEY_READ, &Root)))
    {
        if (!NT_SUCCESS(W32kOpenSpiKey(Root, W32kSpiKeyLayoutToggle, FALSE, &Key)))
            Key = NULL;
        W32kLoadLayoutToggle(Key, Buffer);
        if (Key != NULL)
            ZwClose(Key);
        ZwClose(Root);
    }
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
}

/* The files of the cursor scheme in Control Panel\Cursors, an empty path for each role the scheme leaves out */
VOID
NTAPI
W32kQueryCursorScheme(
    _In_ BOOLEAN DefaultUser,
    _In_ ULONG Count,
    _In_reads_(Count) const PCWSTR *Names,
    _Out_writes_(Count * MAX_PATH) PWCHAR Paths)
{
    static UNICODE_STRING CursorsName = RTL_CONSTANT_STRING(L"Control Panel\\Cursors");
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Root, Key;
    PVOID Buffer;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Names != NULL);
    ASSERT(Paths != NULL);

    RtlZeroMemory(Paths, (SIZE_T)Count * MAX_PATH * sizeof(WCHAR));
    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer == NULL)
        return;
    if (!NT_SUCCESS(W32kOpenUserRoot(DefaultUser, KEY_READ, &Root)))
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
        return;
    }
    InitializeObjectAttributes(&Attributes, &CursorsName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    ZwClose(Root);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
        return;
    }
    for (Index = 0; Index < Count; Index++)
    {
        ASSERT(Names[Index] != NULL);
        Info = W32kQueryValue(Key, Names[Index], Buffer);
        if (Info == NULL || (Info->Type != REG_SZ && Info->Type != REG_EXPAND_SZ))
            continue;
        RtlStringCchCopyW(&Paths[(SIZE_T)Index * MAX_PATH], MAX_PATH, (PCWSTR)Info->Data);
    }
    ZwClose(Key);
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
}

/* The hot keys below Control Panel\Input Method\Hot Keys; each subkey is named after the hexadecimal identifier */
ULONG
NTAPI
W32kQueryImeHotKeys(
    _In_ BOOLEAN DefaultUser,
    _In_ ULONG Count,
    _Out_writes_to_(Count, return) PW32K_IME_HOTKEY_SETTING Settings)
{
    static UNICODE_STRING HotKeysName = RTL_CONSTANT_STRING(L"Control Panel\\Input Method\\Hot Keys");
    static const PCWSTR ValueNames[] = { L"Key Modifiers", L"Virtual Key", L"Target IME" };
    PKEY_BASIC_INFORMATION Basic;
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    ULONG Values[RTL_NUMBER_OF(ValueNames)];
    HANDLE Root, Key, SubKey;
    ULONG Found = 0, Index, Length, Value;
    PVOID Buffer;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Settings != NULL);

    Buffer = ExAllocatePoolZero(PagedPool, W32K_SPI_VALUE_BUFFER, W32K_TAG_SPI);
    if (Buffer == NULL)
        return 0;
    Status = W32kOpenUserRoot(DefaultUser, KEY_READ, &Root);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &HotKeysName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
        Status = ZwOpenKey(&Key, KEY_ENUMERATE_SUB_KEYS, &Attributes);
        ZwClose(Root);
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
        return 0;
    }
    Basic = Buffer;
    for (Index = 0; Found < Count; Index++)
    {
        Status = ZwEnumerateKey(Key, Index, KeyBasicInformation, Basic, W32K_SPI_VALUE_BUFFER, &Length);
        if (Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL)
            continue;
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + Basic->NameLength <= W32K_SPI_VALUE_BUFFER);
        Name.Buffer = Basic->Name;
        Name.Length = Name.MaximumLength = (USHORT)Basic->NameLength;
        if (!NT_SUCCESS(RtlUnicodeStringToInteger(&Name, 16, &Settings[Found].Id)))
            continue;
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Key, NULL);
        if (!NT_SUCCESS(ZwOpenKey(&SubKey, KEY_QUERY_VALUE, &Attributes)))
            continue;
        for (Value = 0; Value < RTL_NUMBER_OF(ValueNames); Value++)
        {
            Info = W32kQueryValue(SubKey, ValueNames[Value], Buffer);
            if (Info == NULL || Info->Type != REG_BINARY || Info->DataLength != sizeof(ULONG))
                break;
            Values[Value] = *(UNALIGNED ULONG *)Info->Data;
        }
        ZwClose(SubKey);
        if (Value != RTL_NUMBER_OF(ValueNames))
            continue;
        Settings[Found].Modifiers = Values[0];
        Settings[Found].VirtualKey = Values[1];
        Settings[Found].Layout = (HKL)(LONG_PTR)(LONG)Values[2];
        Found++;
    }
    ZwClose(Key);
    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
    ASSERT(Found <= Count);
    return Found;
}

static
VOID
W32kNotifyCursorSchemeLocked(
    _In_ BOOLEAN DefaultUser)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kFullCallbacks.CursorSchemeChanged != NULL)
        W32kFullCallbacks.CursorSchemeChanged(DefaultUser);
}

static
VOID
W32kNotifyWallpaperLocked(
    _In_ BOOLEAN Load,
    _In_ UINT Flags)
{
    W32K_WALLPAPER_SETTINGS Settings;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    if (W32kFullCallbacks.WallpaperChanged == NULL)
        return;
    RtlZeroMemory(&Settings, sizeof(Settings));
    RtlStringCchCopyW(Settings.Path, MAX_PATH, W32kSysParams.Wallpaper);
    Settings.Style = W32kSysParams.WallpaperStyle;
    Settings.Tile = W32kSysParams.TileWallpaper;
    W32kFullCallbacks.WallpaperChanged(&Settings, Load, Flags);
}

static
VOID
W32kNotifyFontSmoothingLocked(VOID)
{
    ULONG Smoothing, Type, Orientation, Contrast;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    if (W32kFullCallbacks.FontSmoothingChanged == NULL)
        return;
    Smoothing = W32kFindValue(SPI_GETFONTSMOOTHING, FALSE);
    Type = W32kFindValue(SPI_GETFONTSMOOTHINGTYPE, FALSE);
    Orientation = W32kFindValue(SPI_GETFONTSMOOTHINGORIENTATION, FALSE);
    Contrast = W32kFindValue(SPI_GETFONTSMOOTHINGCONTRAST, FALSE);
    ASSERT(Smoothing != MAXULONG);
    ASSERT(Type != MAXULONG);
    ASSERT(Orientation != MAXULONG);
    ASSERT(Contrast != MAXULONG);
    W32kFullCallbacks.FontSmoothingChanged((ULONG)W32kSysParams.Values[Smoothing],
                                           (ULONG)W32kSysParams.Values[Type],
                                           (ULONG)W32kSysParams.Values[Orientation],
                                           (ULONG)W32kSysParams.Values[Contrast]);
}

/* InitialKeyboardIndicators of Control Panel\Keyboard: the lock key lights the user's session starts with */
static
VOID
W32kLoadKeyboardIndicators(
    _In_opt_ HANDLE Key,
    _In_ PVOID Buffer)
{
    LONG Initial;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kQueryNumber(Key, L"InitialKeyboardIndicators", Buffer, &Initial))
        return;
    /* TODO: bit 31 keeps the lights the keyboard already shows; they are kept as the session has them */
    if ((ULONG)Initial & 0x80000000UL)
        return;
    /* FIXME: the low bits are read as the KEYBOARD_*_LOCK_ON lights; only 2, Num Lock, is the same in every reading */
    W32kSetKeyboardIndicators((USHORT)((ULONG)Initial & (KEYBOARD_CAPS_LOCK_ON | KEYBOARD_NUM_LOCK_ON |
                                                         KEYBOARD_SCROLL_LOCK_ON)));
}

static
VOID
W32kLoadMouseCurves(
    _In_opt_ HANDLE Key,
    _Out_writes_bytes_opt_(W32K_SPI_VALUE_BUFFER) PVOID Buffer)
{
    static const LONGLONG DefaultSpeed[W32K_MOUSE_CURVE_POINTS] = { 0, 0x6E15, 0x14000, 0x3DC29, 0x280000 };
    static const LONGLONG DefaultGain[W32K_MOUSE_CURVE_POINTS] = { 0, 0x111FD, 0x42400, 0x12FC00, 0x1BBC000 };
    PW32K_MOUSE_CURVES Curves = &W32kSysParams.MouseCurves;
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    BOOLEAN Loaded = FALSE;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Curves, sizeof(*Curves));
    if (Buffer != NULL)
    {
        Info = W32kQueryValue(Key, L"SmoothMouseXCurve", Buffer);
        if (Info != NULL && Info->Type == REG_BINARY && Info->DataLength == sizeof(Curves->Speed))
        {
            RtlCopyMemory(Curves->Speed, Info->Data, sizeof(Curves->Speed));
            Info = W32kQueryValue(Key, L"SmoothMouseYCurve", Buffer);
            if (Info != NULL && Info->Type == REG_BINARY && Info->DataLength == sizeof(Curves->Gain))
            {
                RtlCopyMemory(Curves->Gain, Info->Data, sizeof(Curves->Gain));
                Loaded = TRUE;
            }
        }
    }
    if (!Loaded)
    {
        RtlCopyMemory(Curves->Speed, DefaultSpeed, sizeof(DefaultSpeed));
        RtlCopyMemory(Curves->Gain, DefaultGain, sizeof(DefaultGain));
    }
}

static
LONG
W32kApplyMouseGain(
    _In_ LONG Delta,
    _In_ LONGLONG Gain,
    _Inout_ PLONGLONG Remainder)
{
    LONGLONG Value = (LONGLONG)Delta * Gain + *Remainder;
    LONGLONG Whole = Value / 0x10000;

    *Remainder = Value - Whole * 0x10000;
    ASSERT(*Remainder > -0x10000);
    ASSERT(*Remainder < 0x10000);
    return (LONG)Whole;
}

/* Enhanced pointer precision: a relative move is scaled along the curves, all numbers in 16.16 */
VOID
NTAPI
W32kAccelerateMouseMove(
    _Inout_ PLONG DeltaX,
    _Inout_ PLONG DeltaY)
{
    PW32K_MOUSE_CURVES Curves = &W32kSysParams.MouseCurves;
    LONGLONG Points[W32K_MOUSE_CURVE_POINTS], Gains[W32K_MOUSE_CURVE_POINTS];
    LONGLONG Slope[W32K_MOUSE_CURVE_POINTS - 1], Intercept[W32K_MOUSE_CURVE_POINTS - 1];
    LONGLONG X, Y, Speed, Run, Gain, DpiScale, SensitivityScale;
    LONG Sensitivity;
    ULONG Index, Segment;

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: scale by the mouse sensitivity when acceleration is off */
    if (W32kSysParams.Values[W32kSpiMouseAcceleration] == 0)
        return;

    X = (*DeltaX < 0 ? -(LONGLONG)*DeltaX : (LONGLONG)*DeltaX) * 0x10000;
    Y = (*DeltaY < 0 ? -(LONGLONG)*DeltaY : (LONGLONG)*DeltaY) * 0x10000;
    Speed = max(X, Y) + min(X, Y) / 2;
    if (Speed == 0)
        return;

    /* FIXME: the DPI of the monitor under the pointer is not used, only the system DPI */
    DpiScale = ((LONGLONG)max(W32kGetSystemDpi(), 96) * 0x10000) / 120;
    Sensitivity = (LONG)W32kGetSystemParameterLocked(SPI_GETMOUSESPEED);
    if (Sensitivity < W32K_MIN_MOUSE_SPEED || Sensitivity > W32K_MAX_MOUSE_SPEED)
        Sensitivity = 10;
    SensitivityScale = ((LONGLONG)Sensitivity * 0x10000) / 10;

    for (Index = 0; Index < W32K_MOUSE_CURVE_POINTS; Index++)
    {
        Points[Index] = Curves->Speed[Index] * 7 / 2;
        Gains[Index] = (DpiScale * Curves->Gain[Index] / 0x10000) * SensitivityScale / 0x10000;
    }
    for (Index = 0; Index < W32K_MOUSE_CURVE_POINTS - 1; Index++)
    {
        Run = Points[Index + 1] - Points[Index];
        Slope[Index] = Run != 0 ? (Gains[Index + 1] - Gains[Index]) * 0x10000 / Run : 0;
        Intercept[Index] = Run != 0 ? Gains[Index] - Slope[Index] * Points[Index] / 0x10000 : 0;
    }

    for (Index = 0; Index < W32K_MOUSE_CURVE_POINTS - 1 && Speed > Points[Index]; Index++)
        NOTHING;
    Segment = Index != 0 ? Index - 1 : 0;
    ASSERT(Segment < W32K_MOUSE_CURVE_POINTS - 1);
    ASSERT(Curves->Segment < W32K_MOUSE_CURVE_POINTS - 1);

    Gain = Intercept[Segment] * 0x10000 / Speed + Slope[Segment];
    /* A mouse that speeds up into a later segment gets the average of both gains once */
    if (Curves->Segment < Segment)
        Gain = (Gain + Intercept[Curves->Segment] * 0x10000 / Speed + Slope[Curves->Segment]) / 2;
    Curves->Segment = Segment;

    *DeltaX = W32kApplyMouseGain(*DeltaX, Gain, &Curves->RemainderX);
    *DeltaY = W32kApplyMouseGain(*DeltaY, Gain, &Curves->RemainderY);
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
            /* A shorter value leaves the later preferences at their defaults */
            RtlCopyMemory(W32kSysParams.UserPreferences, Info->Data,
                          min(Info->DataLength, (ULONG)sizeof(W32kSysParams.UserPreferences)));
        }
    }

    W32kLoadMouseCurves(Keys[W32kSpiKeyMouse], Buffer);
    for (Index = 0; Index < W32kSpiFontCount; Index++)
    {
        if (Buffer != NULL)
            W32kLoadFont((W32K_SPI_FONT)Index, Keys[W32kSpiKeyMetrics], Buffer);
        else
        {
            W32kDefaultFont((W32K_SPI_FONT)Index, &W32kSysParams.Fonts[Index]);
            W32kSysParams.FontDpi[Index] = W32K_DEFAULT_DPI;
        }
    }

    W32kSysParams.Wallpaper[0] = UNICODE_NULL;
    W32kSysParams.Pattern[0] = UNICODE_NULL;
    if (Buffer != NULL)
    {
        W32kLoadString(Keys[W32kSpiKeyDesktop], L"Wallpaper", Buffer, W32kSysParams.Wallpaper);
        W32kLoadWallpaperStyle(Keys[W32kSpiKeyDesktop], Buffer);
        W32kLoadString(Keys[W32kSpiKeyDesktop], L"Pattern", Buffer, W32kSysParams.Pattern);
        W32kLoadColors(Keys[W32kSpiKeyColors], Buffer);
        if (!W32kQueryNumber(Keys[W32kSpiKeyDesktop], L"LowLevelHooksTimeout", Buffer, &W32kSysParams.LowLevelHooksTimeout))
            W32kSysParams.LowLevelHooksTimeout = W32K_MAX_LOW_LEVEL_HOOK_TIMEOUT;
        W32kLoadKeyboardIndicators(Keys[W32kSpiKeyKeyboard], Buffer);
        W32kLoadLayoutToggle(Keys[W32kSpiKeyLayoutToggle], Buffer);
        /* FIXME: the animation an absent MinAnimate gives is not measured; it is on as in the default visual effects */
        if (!W32kQueryNumber(Keys[W32kSpiKeyMetrics], L"MinAnimate", Buffer, &W32kSysParams.MinAnimate))
            W32kSysParams.MinAnimate = 1;
    }
    else
    {
        W32kSysParams.MinAnimate = 1;
        W32kSysParams.WallpaperStyle = 0;
        W32kSysParams.TileWallpaper = 0;
        W32kSysParams.LowLevelHooksTimeout = W32K_MAX_LOW_LEVEL_HOOK_TIMEOUT;
        W32kSysParams.LanguageHotkey = W32K_TOGGLE_LEFT_ALT;
        W32kSysParams.LayoutHotkey = W32K_TOGGLE_CONTROL;
        RtlCopyMemory(W32kSysParams.Colors, W32kDefaultColors, sizeof(W32kSysParams.Colors));
    }

    if (Root != NULL)
    {
        W32kSysParams.StickyKeys = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyStickyKeys], L"Flags", Buffer);
        W32kSysParams.ToggleKeys = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyToggleKeys], L"Flags", Buffer);
        W32kSysParams.FilterKeys = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyKeyboardResponse], L"Flags", Buffer);
        W32kSysParams.FilterKeysWait = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyKeyboardResponse], L"DelayBeforeAcceptance", Buffer);
        W32kSysParams.FilterKeysDelay = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyKeyboardResponse], L"AutoRepeatDelay", Buffer);
        W32kSysParams.FilterKeysRepeat = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyKeyboardResponse], L"AutoRepeatRate", Buffer);
        W32kSysParams.FilterKeysBounce = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyKeyboardResponse], L"BounceTime", Buffer);
        W32kSysParams.MouseKeys = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyMouseKeys], L"Flags", Buffer);
        W32kSysParams.MouseKeysMaxSpeed = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyMouseKeys], L"MaximumSpeed", Buffer);
        W32kSysParams.MouseKeysTimeToMaxSpeed = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyMouseKeys], L"TimeToMaximumSpeed", Buffer);
        W32kSysParams.AccessTimeout = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyTimeOut], L"Flags", Buffer);
        W32kSysParams.AccessTimeoutWait = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyTimeOut], L"TimeToWait", Buffer);
        W32kSysParams.SoundSentry = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeySoundSentry], L"Flags", Buffer);
        W32kSysParams.SoundSentryFullScreenText = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeySoundSentry], L"FSTextEffect", Buffer);
        W32kSysParams.SoundSentryWindows = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeySoundSentry], L"WindowsEffect", Buffer);
        W32kSysParams.HighContrast = W32kLoadFlags(Root, W32kSpiKeyNames[W32kSpiKeyHighContrast], L"Flags", Buffer);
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

    if (!W32kLightColorsSet)
    {
        RtlCopyMemory(W32kLightColors, W32kDefaultLightColors, sizeof(W32kLightColors));
        W32kLightColorsSet = TRUE;
    }
    W32kSysParams.Loaded = TRUE;
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32kLightColors, W32K_SYSTEM_COLOR_COUNT);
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

ULONG
NTAPI
W32kGetLayoutToggleKey(
    _In_ BOOLEAN Language)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureSystemParametersLocked();
    return (ULONG)(Language ? W32kSysParams.LanguageHotkey : W32kSysParams.LayoutHotkey);
}

/* The time a low-level hook has to answer: LowLevelHooksTimeout, which Windows 10 1709 and later cap at 1000 ms */
ULONG
NTAPI
W32kGetLowLevelHooksTimeout(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureSystemParametersLocked();
    if (W32kSysParams.LowLevelHooksTimeout <= 0 || W32kSysParams.LowLevelHooksTimeout > W32K_MAX_LOW_LEVEL_HOOK_TIMEOUT)
        return W32K_MAX_LOW_LEVEL_HOOK_TIMEOUT;
    return (ULONG)W32kSysParams.LowLevelHooksTimeout;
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
W32kSaveNumber(
    _In_ W32K_SPI_KEY Key,
    _In_ PCWSTR Name,
    _In_ ULONG Value)
{
    WCHAR Text[16];

    RtlStringCbPrintfW(Text, sizeof(Text), L"%lu", Value);
    return W32kSaveString(Key, Name, Text);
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

/* A metric is kept in twips, so that every DPI gets it at its size */
static
BOOLEAN
W32kSetPixels(
    _In_ W32K_SPI_INDEX Index,
    _In_ LONG Pixels,
    _In_ ULONG Dpi,
    _In_ UINT Flags)
{
    PAGED_CODE();
    ASSERT(W32kSpiValues[Index].Kind == W32kSpiTwips);
    ASSERT(Dpi != 0);

    if (Pixels > 0)
        Pixels = -W32kMulDiv(Pixels, 1440, (LONG)Dpi);
    return W32kSetValue(Index, Pixels, Flags);
}

static
BOOLEAN
W32kSetFont(
    _In_ W32K_SPI_FONT Font,
    _In_ const LOGFONTW *LogFont,
    _In_ ULONG Dpi,
    _In_ UINT Flags)
{
    LOGFONTW Copy = *LogFont;
    SIZE_T Length = 0;

    PAGED_CODE();

    while (Length < LF_FACESIZE && Copy.lfFaceName[Length] != UNICODE_NULL)
        Length++;
    if (Length < LF_FACESIZE)
        RtlZeroMemory(&Copy.lfFaceName[Length], (LF_FACESIZE - Length) * sizeof(WCHAR));
    if (Flags & SPIF_UPDATEINIFILE)
    {
        /* FIXME: the profile holds the height for the DPI in AppliedDPI */
        Copy.lfHeight = W32kMulDiv(LogFont->lfHeight, W32K_DEFAULT_DPI, (LONG)Dpi);
        if (!W32kSaveValue(W32kSpiKeyMetrics, W32kSpiFontNames[Font], REG_BINARY, &Copy, sizeof(Copy)))
            return FALSE;
        Copy.lfHeight = LogFont->lfHeight;
    }
    W32kSysParams.Fonts[Font] = Copy;
    W32kSysParams.FontDpi[Font] = Dpi;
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

/* The area WM_SETTINGCHANGE names: the leaf of the registry key that keeps the setting */
static
PCWSTR
W32kSpiArea(
    _In_ UINT Action)
{
    PCWSTR Name;
    PCWSTR Leaf;
    ULONG Index;

    switch (Action)
    {
        case SPI_SETNONCLIENTMETRICS:
        case SPI_SETICONMETRICS:
        case SPI_SETMINIMIZEDMETRICS:
        case SPI_SETICONTITLELOGFONT:
            Name = W32kSpiKeyNames[W32kSpiKeyMetrics];
            break;
        case SPI_SETDESKWALLPAPER:
        case SPI_SETDESKPATTERN:
            Name = W32kSpiKeyNames[W32kSpiKeyDesktop];
            break;
        case SPI_SETCURSORS:
            Name = L"Control Panel\\Cursors";
            break;
        default:
            Index = W32kFindValue(Action, TRUE);
            if (Index == MAXULONG || W32kSpiValues[Index].Key >= W32kSpiKeyCount)
            {
                /* FIXME: the area of a setting kept outside the registry stands in until measured */
                return L"";
            }
            Name = W32kSpiKeyNames[W32kSpiValues[Index].Key];
            break;
    }
    Leaf = wcsrchr(Name, L'\\');
    return (Leaf != NULL) ? Leaf + 1 : Name;
}

static
BOOLEAN
W32kGetValueAsUlong(
    _In_ ULONG Index,
    _In_ ULONG Dpi,
    _Out_ PULONG Value)
{
    const W32K_SPI_VALUE *Entry = &W32kSpiValues[Index];

    if (Entry->Kind == W32kSpiPref)
        *Value = (W32kSysParams.UserPreferences[Entry->PrefOffset] & Entry->PrefMask) != 0;
    else if (Entry->Kind == W32kSpiTwips)
        *Value = (ULONG)W32kSpiPixels((W32K_SPI_INDEX)Index, Dpi);
    else
        *Value = (ULONG)W32kSysParams.Values[Index];
    if (Index == W32kSpiBorder)
        *Value = max(*Value, W32K_MIN_BORDER);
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
    struct
    {
        HIGHCONTRASTW HighContrast;
        WCHAR Scheme[MAX_PATH];
    } HighContrastSet;
    AUDIODESCRIPTION AudioDescription;
    HKL Layout;
    WCHAR Path[MAX_PATH];
} W32K_SPI_BUFFER, *PW32K_SPI_BUFFER;

/* Numbers the SDK never gave to a setting */
static
BOOLEAN
W32kSpiIsReserved(
    _In_ UINT Action)
{
    return Action == 0x0000 || Action == 0x0009 || Action == 0x0012 || Action == 0x0013 || Action == 0x004E ||
           Action == 0x00A4;
}

/* The DPI the caller is scaled from, 0 for one that sees display pixels */
static
ULONG
W32kSpiVirtualDpi(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kFullCallbacks.CallerVirtualDpi != NULL ? W32kFullCallbacks.CallerVirtualDpi() : 0;
}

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
    ULONG VirtualDpi = W32kSpiVirtualDpi();
    ULONG Index;
    LONG Value;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kSysParams.Loaded);

    *OutSize = 0;

    switch (Action)
    {
        case SPI_SETLANGTOGGLE:
            W32kReloadLayoutToggleLocked();
            return TRUE;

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
            if (W32kIsLegacyImage())
            {
                Buffer->NonClient.iBorderWidth += Buffer->NonClient.iPaddedBorderWidth;
                Buffer->NonClient.iPaddedBorderWidth = 0;
            }
            *OutSize = Size;
            return TRUE;
        }

        case SPI_SETNONCLIENTMETRICS:
        {
            const NONCLIENTMETRICSW *Nc = &Buffer->NonClient;
            LONG Border, Padded;

            if (!HasBuffer || (Nc->cbSize != sizeof(NONCLIENTMETRICSW) &&
                               Nc->cbSize != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth)))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            Border = max(Nc->iBorderWidth, W32K_MIN_BORDER);
            Padded = (Nc->cbSize == sizeof(NONCLIENTMETRICSW)) ? Nc->iPaddedBorderWidth : 0;
            if (W32kIsLegacyImage())
            {
                Border = (LONG)((ULONG)Border + (ULONG)Padded);
                Padded = 0;
            }
            else if (Nc->cbSize != sizeof(NONCLIENTMETRICSW))
            {
                /* The short structure has both in one width */
                Padded = min(max(W32kPaddedBorderWidth(Dpi), 0), Border - W32K_MIN_BORDER);
                Border -= Padded;
            }
            return W32kSetPixels(W32kSpiPaddedBorderWidth, Padded, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiBorder, Border, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiScrollWidth, Nc->iScrollWidth, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiScrollHeight, Nc->iScrollHeight, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiCaptionWidth, Nc->iCaptionWidth, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiCaptionHeight, Nc->iCaptionHeight, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiSmCaptionWidth, Nc->iSmCaptionWidth, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiSmCaptionHeight, Nc->iSmCaptionHeight, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiMenuWidth, Nc->iMenuWidth, Dpi, Flags) &&
                   W32kSetPixels(W32kSpiMenuHeight, Nc->iMenuHeight, Dpi, Flags) &&
                   W32kSetFont(W32kSpiFontMenu, &Nc->lfMenuFont, Dpi, Flags) &&
                   W32kSetFont(W32kSpiFontCaption, &Nc->lfCaptionFont, Dpi, Flags) &&
                   W32kSetFont(W32kSpiFontSmCaption, &Nc->lfSmCaptionFont, Dpi, Flags) &&
                   W32kSetFont(W32kSpiFontStatus, &Nc->lfStatusFont, Dpi, Flags) &&
                   W32kSetFont(W32kSpiFontMessage, &Nc->lfMessageFont, Dpi, Flags);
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
            Buffer->Icon.lfFont.lfHeight = W32kFontHeight(W32kSpiFontIconTitle, Dpi);
            *OutSize = sizeof(ICONMETRICSW);
            return TRUE;

        case SPI_SETICONMETRICS:
            if (!HasBuffer || Buffer->Icon.cbSize != sizeof(ICONMETRICSW))
            {
                W32kSetLastError(ERROR_INVALID_PARAMETER);
                return FALSE;
            }
            return W32kSetPixels(W32kSpiIconVerticalSpacing, max(32, Buffer->Icon.iVertSpacing), Dpi, Flags) &&
                   W32kSetPixels(W32kSpiIconHorizontalSpacing, max(32, Buffer->Icon.iHorzSpacing), Dpi, Flags) &&
                   W32kSetValue(W32kSpiIconTitleWrap, Buffer->Icon.iTitleWrap, Flags) &&
                   W32kSetFont(W32kSpiFontIconTitle, &Buffer->Icon.lfFont, Dpi, Flags);

        case W32K_SPI_GETCURSORSIZE:
            if (!HasBuffer)
                return FALSE;
            Buffer->Value = (ULONG)W32kGetSystemMetric(SM_CXCURSOR);
            *OutSize = sizeof(ULONG);
            return TRUE;

        case SPI_GETICONTITLELOGFONT:
            if (!HasBuffer)
                return FALSE;
            Buffer->Font = W32kSysParams.Fonts[W32kSpiFontIconTitle];
            Buffer->Font.lfHeight = W32kFontHeight(W32kSpiFontIconTitle, Dpi);
            *OutSize = sizeof(LOGFONTW);
            return TRUE;

        case SPI_SETICONTITLELOGFONT:
            if (!HasBuffer)
                return FALSE;
            return W32kSetFont(W32kSpiFontIconTitle, &Buffer->Font, Dpi, Flags);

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
            return W32kSetPixels((W32K_SPI_INDEX)Index, max((LONG)Param, 32), Dpi, Flags);

        case SPI_GETWORKAREA:
        {
            RECT Monitor;

            if (!HasBuffer)
                return FALSE;
            W32kGetPrimaryMonitorLocked(&Monitor, &Buffer->Rect);
            if (VirtualDpi != 0)
                W32kDpiRectToLogical(&Buffer->Rect, VirtualDpi);
            *OutSize = sizeof(RECT);
            return TRUE;
        }

        case SPI_SETWORKAREA:
            if (!HasBuffer)
            {
                W32kSetLastError(ERROR_NOACCESS);
                return FALSE;
            }
            if (VirtualDpi != 0)
                W32kDpiRectToPhysical(&Buffer->Rect, VirtualDpi);
            return W32kSetMonitorWorkAreaLocked(&Buffer->Rect);

        case SPI_GETDESKWALLPAPER:
            if (!HasBuffer || Param == 0)
                return FALSE;
            RtlStringCchCopyW(Buffer->Path, min(Param, (UINT)MAX_PATH), W32kSysParams.Wallpaper);
            *OutSize = min(Param, (UINT)MAX_PATH) * sizeof(WCHAR);
            return TRUE;

        case SPI_SETDESKWALLPAPER:
        case SPI_SETDESKPATTERN:
        {
            PWCHAR Target = Action == SPI_SETDESKWALLPAPER ? W32kSysParams.Wallpaper : W32kSysParams.Pattern;
            PCWSTR Name = Action == SPI_SETDESKWALLPAPER ? L"Wallpaper" : L"Pattern";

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
            Buffer->FilterKeys.dwFlags = W32kSysParams.FilterKeys;
            Buffer->FilterKeys.iWaitMSec = W32kSysParams.FilterKeysWait;
            Buffer->FilterKeys.iDelayMSec = W32kSysParams.FilterKeysDelay;
            Buffer->FilterKeys.iRepeatMSec = W32kSysParams.FilterKeysRepeat;
            Buffer->FilterKeys.iBounceMSec = W32kSysParams.FilterKeysBounce;
            *OutSize = sizeof(FILTERKEYS);
            return TRUE;

        case SPI_SETFILTERKEYS:
            if (!HasBuffer || Buffer->FilterKeys.cbSize != sizeof(FILTERKEYS))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                (!W32kSaveNumber(W32kSpiKeyKeyboardResponse, L"Flags", Buffer->FilterKeys.dwFlags) ||
                 !W32kSaveNumber(W32kSpiKeyKeyboardResponse, L"DelayBeforeAcceptance", Buffer->FilterKeys.iWaitMSec) ||
                 !W32kSaveNumber(W32kSpiKeyKeyboardResponse, L"AutoRepeatDelay", Buffer->FilterKeys.iDelayMSec) ||
                 !W32kSaveNumber(W32kSpiKeyKeyboardResponse, L"AutoRepeatRate", Buffer->FilterKeys.iRepeatMSec) ||
                 !W32kSaveNumber(W32kSpiKeyKeyboardResponse, L"BounceTime", Buffer->FilterKeys.iBounceMSec)))
            {
                return FALSE;
            }
            W32kSysParams.FilterKeys = Buffer->FilterKeys.dwFlags;
            W32kSysParams.FilterKeysWait = Buffer->FilterKeys.iWaitMSec;
            W32kSysParams.FilterKeysDelay = Buffer->FilterKeys.iDelayMSec;
            W32kSysParams.FilterKeysRepeat = Buffer->FilterKeys.iRepeatMSec;
            W32kSysParams.FilterKeysBounce = Buffer->FilterKeys.iBounceMSec;
            return TRUE;

        case SPI_GETTOGGLEKEYS:
            if (!HasBuffer || Buffer->ToggleKeys.cbSize != sizeof(TOGGLEKEYS))
                return FALSE;
            Buffer->ToggleKeys.dwFlags = W32kSysParams.ToggleKeys;
            *OutSize = sizeof(TOGGLEKEYS);
            return TRUE;

        case SPI_SETTOGGLEKEYS:
            if (!HasBuffer || Buffer->ToggleKeys.cbSize != sizeof(TOGGLEKEYS))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) && !W32kSaveNumber(W32kSpiKeyToggleKeys, L"Flags", Buffer->ToggleKeys.dwFlags))
                return FALSE;
            W32kSysParams.ToggleKeys = Buffer->ToggleKeys.dwFlags;
            return TRUE;

        case SPI_GETMOUSEKEYS:
            if (!HasBuffer || Buffer->MouseKeys.cbSize != sizeof(MOUSEKEYS))
                return FALSE;
            RtlZeroMemory(&Buffer->MouseKeys.dwFlags, sizeof(MOUSEKEYS) - sizeof(UINT));
            Buffer->MouseKeys.dwFlags = W32kSysParams.MouseKeys;
            Buffer->MouseKeys.iMaxSpeed = W32kSysParams.MouseKeysMaxSpeed;
            Buffer->MouseKeys.iTimeToMaxSpeed = W32kSysParams.MouseKeysTimeToMaxSpeed;
            /* TODO: iCtrlSpeed, which no profile value holds */
            *OutSize = sizeof(MOUSEKEYS);
            return TRUE;

        case SPI_SETMOUSEKEYS:
            if (!HasBuffer || Buffer->MouseKeys.cbSize != sizeof(MOUSEKEYS))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                (!W32kSaveNumber(W32kSpiKeyMouseKeys, L"Flags", Buffer->MouseKeys.dwFlags) ||
                 !W32kSaveNumber(W32kSpiKeyMouseKeys, L"MaximumSpeed", Buffer->MouseKeys.iMaxSpeed) ||
                 !W32kSaveNumber(W32kSpiKeyMouseKeys, L"TimeToMaximumSpeed", Buffer->MouseKeys.iTimeToMaxSpeed)))
            {
                return FALSE;
            }
            W32kSysParams.MouseKeys = Buffer->MouseKeys.dwFlags;
            W32kSysParams.MouseKeysMaxSpeed = Buffer->MouseKeys.iMaxSpeed;
            W32kSysParams.MouseKeysTimeToMaxSpeed = Buffer->MouseKeys.iTimeToMaxSpeed;
            return TRUE;

        case SPI_GETSTICKYKEYS:
            if (!HasBuffer || Buffer->StickyKeys.cbSize != sizeof(STICKYKEYS))
                return FALSE;
            Buffer->StickyKeys.dwFlags = W32kSysParams.StickyKeys;
            *OutSize = sizeof(STICKYKEYS);
            return TRUE;

        case SPI_SETSTICKYKEYS:
            if (!HasBuffer || Buffer->StickyKeys.cbSize != sizeof(STICKYKEYS))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) && !W32kSaveNumber(W32kSpiKeyStickyKeys, L"Flags", Buffer->StickyKeys.dwFlags))
                return FALSE;
            W32kSysParams.StickyKeys = Buffer->StickyKeys.dwFlags;
            return TRUE;

        case SPI_GETACCESSTIMEOUT:
            if (!HasBuffer || Buffer->AccessTimeout.cbSize != sizeof(ACCESSTIMEOUT))
                return FALSE;
            Buffer->AccessTimeout.dwFlags = W32kSysParams.AccessTimeout;
            Buffer->AccessTimeout.iTimeOutMSec = W32kSysParams.AccessTimeoutWait;
            *OutSize = sizeof(ACCESSTIMEOUT);
            return TRUE;

        case SPI_SETACCESSTIMEOUT:
            if (!HasBuffer || Buffer->AccessTimeout.cbSize != sizeof(ACCESSTIMEOUT))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                (!W32kSaveNumber(W32kSpiKeyTimeOut, L"Flags", Buffer->AccessTimeout.dwFlags) ||
                 !W32kSaveNumber(W32kSpiKeyTimeOut, L"TimeToWait", Buffer->AccessTimeout.iTimeOutMSec)))
            {
                return FALSE;
            }
            W32kSysParams.AccessTimeout = Buffer->AccessTimeout.dwFlags;
            W32kSysParams.AccessTimeoutWait = Buffer->AccessTimeout.iTimeOutMSec;
            return TRUE;

        case SPI_GETSOUNDSENTRY:
            if (!HasBuffer || Buffer->SoundSentry.cbSize != sizeof(SOUNDSENTRYW))
                return FALSE;
            RtlZeroMemory(&Buffer->SoundSentry.dwFlags, sizeof(SOUNDSENTRYW) - sizeof(UINT));
            Buffer->SoundSentry.dwFlags = W32kSysParams.SoundSentry;
            Buffer->SoundSentry.iFSTextEffect = W32kSysParams.SoundSentryFullScreenText;
            Buffer->SoundSentry.iWindowsEffect = W32kSysParams.SoundSentryWindows;
            *OutSize = sizeof(SOUNDSENTRYW);
            return TRUE;

        case SPI_SETSOUNDSENTRY:
            if (!HasBuffer || Buffer->SoundSentry.cbSize != sizeof(SOUNDSENTRYW))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                (!W32kSaveNumber(W32kSpiKeySoundSentry, L"Flags", Buffer->SoundSentry.dwFlags) ||
                 !W32kSaveNumber(W32kSpiKeySoundSentry, L"FSTextEffect", Buffer->SoundSentry.iFSTextEffect) ||
                 !W32kSaveNumber(W32kSpiKeySoundSentry, L"WindowsEffect", Buffer->SoundSentry.iWindowsEffect)))
            {
                return FALSE;
            }
            W32kSysParams.SoundSentry = Buffer->SoundSentry.dwFlags;
            W32kSysParams.SoundSentryFullScreenText = Buffer->SoundSentry.iFSTextEffect;
            W32kSysParams.SoundSentryWindows = Buffer->SoundSentry.iWindowsEffect;
            return TRUE;

        case SPI_GETHIGHCONTRAST:
            if (!HasBuffer || Buffer->HighContrast.cbSize != sizeof(HIGHCONTRASTW))
                return FALSE;
            Buffer->HighContrast.dwFlags = W32kSysParams.HighContrast;
            /* TODO: the name of the high contrast scheme */
            Buffer->HighContrast.lpszDefaultScheme = NULL;
            *OutSize = sizeof(HIGHCONTRASTW);
            return TRUE;

        case SPI_SETHIGHCONTRAST:
            if (!HasBuffer || Buffer->HighContrastSet.HighContrast.cbSize != sizeof(HIGHCONTRASTW))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                (!W32kSaveNumber(W32kSpiKeyHighContrast, L"Flags", Buffer->HighContrastSet.HighContrast.dwFlags) ||
                 (Buffer->HighContrastSet.HighContrast.lpszDefaultScheme != NULL &&
                  !W32kSaveString(W32kSpiKeyHighContrast, L"High Contrast Scheme", Buffer->HighContrastSet.Scheme))))
            {
                return FALSE;
            }
            W32kSysParams.HighContrast = Buffer->HighContrastSet.HighContrast.dwFlags;
            /* TODO: switch the colors to the scheme while HCF_HIGHCONTRASTON is set */
            return TRUE;

        case SPI_GETDEFAULTINPUTLANG:
            if (!HasBuffer)
                return FALSE;
            Buffer->Layout = W32kDefaultLayoutHandleLocked();
            if (Buffer->Layout == NULL)
            {
                W32kSetLastError(ERROR_NOT_READY);
                return FALSE;
            }
            *OutSize = sizeof(HKL);
            return TRUE;

        case SPI_SETDEFAULTINPUTLANG:
            return HasBuffer && W32kSetDefaultLayoutLocked(Buffer->Layout);

        case SPI_GETANIMATION:
            if (!HasBuffer || Buffer->Animation.cbSize != sizeof(ANIMATIONINFO))
                return FALSE;
            Buffer->Animation.iMinAnimate = W32kSysParams.MinAnimate;
            *OutSize = sizeof(ANIMATIONINFO);
            return TRUE;

        case SPI_SETANIMATION:
            if (!HasBuffer || Buffer->Animation.cbSize != sizeof(ANIMATIONINFO))
                return FALSE;
            if ((Flags & SPIF_UPDATEINIFILE) &&
                !W32kSaveString(W32kSpiKeyMetrics, L"MinAnimate", Buffer->Animation.iMinAnimate != 0 ? L"1" : L"0"))
            {
                return FALSE;
            }
            W32kSysParams.MinAnimate = Buffer->Animation.iMinAnimate != 0;
            return TRUE;

        case SPI_GETAUDIODESCRIPTION:
            if (!HasBuffer || Buffer->AudioDescription.cbSize != sizeof(AUDIODESCRIPTION))
                return FALSE;
            Buffer->AudioDescription.Enabled = W32kSysParams.Values[W32kSpiAudioDescriptionOn];
            Buffer->AudioDescription.Locale = (LCID)W32kSysParams.Values[W32kSpiAudioDescriptionLocale];
            *OutSize = sizeof(AUDIODESCRIPTION);
            return TRUE;

        case SPI_SETAUDIODESCRIPTION:
            if (!HasBuffer || Buffer->AudioDescription.cbSize != sizeof(AUDIODESCRIPTION))
                return FALSE;
            return W32kSetValue(W32kSpiAudioDescriptionOn, Buffer->AudioDescription.Enabled, Flags) &&
                   W32kSetValue(W32kSpiAudioDescriptionLocale, (LONG)Buffer->AudioDescription.Locale, Flags);

        case SPI_GETFASTTASKSWITCH:
            if (!HasBuffer)
                return FALSE;
            Buffer->Value = TRUE;
            *OutSize = sizeof(ULONG);
            return TRUE;

        case SPI_SETCURSORS:
            return TRUE;

        default:
            break;
    }

    Index = W32kFindValue(Action, FALSE);
    if (Index != MAXULONG)
    {
        if (!HasBuffer)
            return FALSE;
        W32kGetValueAsUlong(Index, Dpi, &Buffer->Value);
        *OutSize = sizeof(ULONG);
        return TRUE;
    }

    Index = W32kFindValue(Action, TRUE);
    if (Index != MAXULONG)
    {
        Value = W32kSpiSetsFromPointer(Index) ? (LONG)PointerValue : (LONG)Param;
        if ((Action == SPI_SETFONTSMOOTHINGTYPE &&
             (ULONG)Value > (FE_FONTSMOOTHINGSTANDARD | FE_FONTSMOOTHINGCLEARTYPE)) ||
            (Action == SPI_SETFONTSMOOTHINGORIENTATION && (ULONG)Value > FE_FONTSMOOTHINGORIENTATIONRGB))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (Action == SPI_SETMOUSESPEED && (Value < W32K_MIN_MOUSE_SPEED || Value > W32K_MAX_MOUSE_SPEED))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        /* The registry holds 2 for smoothing that is on */
        if (Action == SPI_SETFONTSMOOTHING)
            Value = (Value != 0) ? 2 : 0;
        if (Action == SPI_SETBORDER)
            Value = min(max(Value, W32K_MIN_BORDER), W32K_MAX_BORDER);
        if (W32kSpiValues[Index].Kind == W32kSpiTwips)
            return W32kSetPixels((W32K_SPI_INDEX)Index, Value, Dpi, Flags);
        return W32kSetValue(Index, Value, Flags);
    }

    /* TODO: the remaining actions, among them the pen, touch and gesture settings and the hung application and shutdown timeouts */
    W32kSetLastError(W32kSpiIsReserved(Action) ? ERROR_INVALID_SPI_VALUE : ERROR_INVALID_PARAMETER);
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
        case SPI_SETDEFAULTINPUTLANG:
            return sizeof(HKL);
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
        case SPI_SETFILTERKEYS:
            return sizeof(FILTERKEYS);
        case SPI_GETTOGGLEKEYS:
        case SPI_SETTOGGLEKEYS:
            return sizeof(TOGGLEKEYS);
        case SPI_GETMOUSEKEYS:
        case SPI_SETMOUSEKEYS:
            return sizeof(MOUSEKEYS);
        case SPI_GETSTICKYKEYS:
        case SPI_SETSTICKYKEYS:
            return sizeof(STICKYKEYS);
        case SPI_GETACCESSTIMEOUT:
        case SPI_SETACCESSTIMEOUT:
            return sizeof(ACCESSTIMEOUT);
        case SPI_GETSOUNDSENTRY:
        case SPI_SETSOUNDSENTRY:
            return sizeof(SOUNDSENTRYW);
        case SPI_GETHIGHCONTRAST:
        case SPI_SETHIGHCONTRAST:
            return sizeof(HIGHCONTRASTW);
        case SPI_GETANIMATION:
        case SPI_SETANIMATION:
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
            return TRUE;
        default:
            return FALSE;
    }
}

/* The actions JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS refuses: those that change a setting */
static
BOOLEAN
W32kSpiChangesSetting(
    _In_ UINT Action,
    _In_opt_ PVOID UserBuffer)
{
    if (W32kFindValue(Action, TRUE) != MAXULONG)
        return TRUE;
    switch (Action)
    {
        case SPI_ICONHORIZONTALSPACING:
        case SPI_ICONVERTICALSPACING:
            return UserBuffer == NULL;
        case SPI_SETLANGTOGGLE:
        case SPI_SETACCESSTIMEOUT:
        case SPI_SETANIMATION:
        case SPI_SETAUDIODESCRIPTION:
        case SPI_SETCURSORS:
        case SPI_SETDEFAULTINPUTLANG:
        case SPI_SETDESKPATTERN:
        case SPI_SETDESKWALLPAPER:
        case SPI_SETDOCKMOVING:
        case SPI_SETDRAGFROMMAXIMIZE:
        case SPI_SETFILTERKEYS:
        case SPI_SETHIGHCONTRAST:
        case SPI_SETICONMETRICS:
        case SPI_SETICONTITLELOGFONT:
        case SPI_SETMINIMIZEDMETRICS:
        case SPI_SETMOUSE:
        case SPI_SETMOUSEKEYS:
        case SPI_SETMOUSESPEED:
        case SPI_SETNONCLIENTMETRICS:
        case SPI_SETSNAPSIZING:
        case SPI_SETSOUNDSENTRY:
        case SPI_SETSTICKYKEYS:
        case SPI_SETTOGGLEKEYS:
        case SPI_SETWINARRANGING:
        case SPI_SETWORKAREA:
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
        case SPI_SETDEFAULTINPUTLANG:
        case SPI_GETNONCLIENTMETRICS:
        case SPI_GETICONMETRICS:
        case SPI_GETMINIMIZEDMETRICS:
        case SPI_GETFILTERKEYS:
        case SPI_GETTOGGLEKEYS:
        case SPI_GETMOUSEKEYS:
        case SPI_GETSTICKYKEYS:
        case SPI_GETACCESSTIMEOUT:
        case SPI_GETSOUNDSENTRY:
        case SPI_GETHIGHCONTRAST:
        case SPI_GETANIMATION:
        case SPI_GETAUDIODESCRIPTION:
        case SPI_SETFILTERKEYS:
        case SPI_SETTOGGLEKEYS:
        case SPI_SETMOUSEKEYS:
        case SPI_SETSTICKYKEYS:
        case SPI_SETACCESSTIMEOUT:
        case SPI_SETSOUNDSENTRY:
        case SPI_SETHIGHCONTRAST:
        case SPI_SETANIMATION:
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

static
ULONG
W32kPrivateSpiSize(
    _In_ UINT Action,
    _Out_ PBOOLEAN Set)
{
    *Set = FALSE;
    switch (Action)
    {
        case SPI_LNTREGISTERPOWERNOTIFY:
        case SPI_LNTUNREGISTERPOWERNOTIFY:
            return sizeof(LNTPOWERNOTIFY);
        case SPI_SETLNTMENUMETRICS:
            *Set = TRUE;
            return sizeof(LNTMENUMETRICS);
        case SPI_GETLNTMENUMETRICS:
            return sizeof(LNTMENUMETRICS);
        case SPI_SETLNTSCROLLMETRICS:
            *Set = TRUE;
            return sizeof(LNTSCROLLMETRICS);
        case SPI_GETLNTSCROLLMETRICS:
            return sizeof(LNTSCROLLMETRICS);
        case SPI_SETLNTWINDOWSHADOW:
            *Set = TRUE;
            return sizeof(LNTWINDOWSHADOW);
        case SPI_GETLNTWINDOWSHADOW:
            return sizeof(LNTWINDOWSHADOW);
        case SPI_SETLNTMENUGLASS:
            *Set = TRUE;
            return sizeof(LNTMENUGLASS);
        case SPI_GETLNTMENUGLASS:
            return sizeof(LNTMENUGLASS);
        case SPI_SETLNTMENUARROW:
            *Set = TRUE;
            return sizeof(LNTMENUARROW);
        case SPI_GETLNTMENUARROW:
            return sizeof(LNTMENUARROW);
        case SPI_SETLNTTHEMEACTIVE:
        case SPI_SETLNTUSESLIGHTCOLORS:
            *Set = TRUE;
            return sizeof(LNTSWITCH);
        case SPI_GETLNTTHEMEACTIVE:
        case SPI_GETLNTUSESLIGHTCOLORS:
            return sizeof(LNTSWITCH);
        case SPI_SETLNTLIGHTCOLORS:
            *Set = TRUE;
            return sizeof(LNTSYSTEMCOLORS);
        case SPI_GETLNTLIGHTCOLORS:
        case SPI_GETLNTSYSTEMCOLORS:
            return sizeof(LNTSYSTEMCOLORS);
        default:
            return 0;
    }
}

static
BOOLEAN
W32kColorSystemParameter(
    _In_ UINT Action,
    _Inout_ PVOID Buffer)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PLNTSYSTEMCOLORS Table = Buffer;
    PLNTSWITCH Switch = Buffer;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kEnsureSystemParametersLocked();
    switch (Action)
    {
        case SPI_GETLNTTHEMEACTIVE:
            Switch->cbSize = sizeof(*Switch);
            Switch->fOn = W32kThemeActive;
            return TRUE;

        case SPI_SETLNTTHEMEACTIVE:
            if (Switch->cbSize != sizeof(*Switch))
                return FALSE;
            WriteBooleanNoFence(&W32kThemeActive, Switch->fOn != FALSE);
            W32kPublishSystemInfoLocked();
            return TRUE;

        case SPI_GETLNTUSESLIGHTCOLORS:
            Switch->cbSize = sizeof(*Switch);
            Switch->fOn = W32Process != NULL && (W32Process->Flags & W32K_PROCESS_LIGHT_COLORS);
            return TRUE;

        case SPI_SETLNTUSESLIGHTCOLORS:
            if (Switch->cbSize != sizeof(*Switch) || W32Process == NULL)
                return FALSE;
            if (Switch->fOn)
                W32Process->Flags |= W32K_PROCESS_LIGHT_COLORS;
            else
                W32Process->Flags &= ~W32K_PROCESS_LIGHT_COLORS;
            return TRUE;

        case SPI_GETLNTLIGHTCOLORS:
        case SPI_GETLNTSYSTEMCOLORS:
            Table->cbSize = sizeof(*Table);
            Table->uMask = (1u << W32K_SYSTEM_COLOR_COUNT) - 1;
            for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
            {
                Table->crColors[Index] = Action == SPI_GETLNTSYSTEMCOLORS || (W32K_FRAME_COLORS & (1u << Index)) ?
                                         W32kSysParams.Colors[Index] : W32kLightColors[Index];
            }
            return TRUE;

        case SPI_SETLNTLIGHTCOLORS:
            if (Table->cbSize != sizeof(*Table) || (Table->uMask >> W32K_SYSTEM_COLOR_COUNT) != 0)
                return FALSE;
            for (Index = 0; Index < W32K_SYSTEM_COLOR_COUNT; Index++)
            {
                if (Table->uMask & (1u << Index))
                    W32kLightColors[Index] = Table->crColors[Index] & 0x00FFFFFF;
            }
            W32kPublishSystemInfoLocked();
            if (W32kFullCallbacks.SysColorsChanged != NULL)
                W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32kLightColors, W32K_SYSTEM_COLOR_COUNT);
            return TRUE;

        default:
            ASSERT(FALSE);
            return FALSE;
    }
}

/* The LiberNT range carries what the theme engine publishes; win32kfull keeps and checks all but the colors */
static
BOOL
W32kPrivateSystemParametersInfo(
    _In_ UINT Action,
    _Inout_opt_ PVOID UserBuffer)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    BOOLEAN Colors = Action >= SPI_GETLNTTHEMEACTIVE && Action <= SPI_SETLNTUSESLIGHTCOLORS;
    BOOLEAN Result = FALSE;
    BOOLEAN Set;
    PVOID Buffer;
    ULONG Size;

    PAGED_CODE();

    Size = W32kPrivateSpiSize(Action, &Set);
    if (Size == 0 || (!Colors && W32kFullCallbacks.PrivateSystemParameter == NULL))
    {
        W32kSetLastError(ERROR_INVALID_SPI_VALUE);
        return FALSE;
    }
    if (UserBuffer == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Set && Action != SPI_SETLNTUSESLIGHTCOLORS && W32kIsJobRestricted(JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Buffer = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_SPI);
    if (Buffer == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    _SEH2_TRY
    {
        if (Set || Action == SPI_LNTREGISTERPOWERNOTIFY || Action == SPI_LNTUNREGISTERPOWERNOTIFY)
        {
            if (PreviousMode != KernelMode)
                ProbeForRead(UserBuffer, Size, sizeof(UINT));
            RtlCopyMemory(Buffer, UserBuffer, Size);
        }
        Result = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(ERROR_NOACCESS);
    }
    _SEH2_END;

    if (Result)
    {
        W32kEnterUserExclusive();
        Result = Colors ? W32kColorSystemParameter(Action, Buffer)
                        : W32kFullCallbacks.PrivateSystemParameter(Action, Buffer, Size);
        if (Colors && !Result)
            W32kSetLastError(ERROR_INVALID_PARAMETER);
        W32kLeaveUser();
    }

    if (Result && !Set)
    {
        _SEH2_TRY
        {
            if (PreviousMode != KernelMode)
                ProbeForWrite(UserBuffer, Size, sizeof(UINT));
            RtlCopyMemory(UserBuffer, Buffer, Size);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastError(ERROR_NOACCESS);
            Result = FALSE;
        }
        _SEH2_END;
    }

    ExFreePoolWithTag(Buffer, W32K_TAG_SPI);
    return Result;
}

/* The accessibility settings take a zero size or the size of their structure, the animation setting only the size */
static
BOOLEAN
W32kSpiAcceptsSize(
    _In_ UINT Action,
    _In_ UINT Param)
{
    switch (Action)
    {
        case SPI_GETFILTERKEYS:
        case SPI_SETFILTERKEYS:
        case SPI_GETTOGGLEKEYS:
        case SPI_SETTOGGLEKEYS:
        case SPI_GETMOUSEKEYS:
        case SPI_SETMOUSEKEYS:
        case SPI_GETSTICKYKEYS:
        case SPI_SETSTICKYKEYS:
        case SPI_GETACCESSTIMEOUT:
        case SPI_SETACCESSTIMEOUT:
        case SPI_GETSOUNDSENTRY:
        case SPI_SETSOUNDSENTRY:
        case SPI_GETAUDIODESCRIPTION:
        case SPI_SETAUDIODESCRIPTION:
            return Param == 0 || Param == W32kSpiInputSize(Action, Param);
        case SPI_GETANIMATION:
            return Param == sizeof(ANIMATIONINFO);
        default:
            return TRUE;
    }
}

/* A setting is read with the read access of the window station and changed only in an interactive one */
static
BOOLEAN
W32kSpiCheckWindowStation(
    _In_ BOOLEAN Changes)
{
    ULONG Error = ERROR_SUCCESS;
    PW32K_PROCESS W32Process;

    PAGED_CODE();

    W32kEnterUserShared();
    W32Process = W32kGetCurrentProcess();
    if (Changes && W32Process != NULL && !(W32Process->Flags & W32K_PROCESS_CSRSS) &&
        W32Process->WindowStation != NULL && !(W32Process->WindowStation->Flags & W32K_WINSTA_INTERACTIVE))
    {
        Error = ERROR_REQUIRES_INTERACTIVE_WINDOWSTATION;
    }
    else if (!W32kHasWindowStationAccess(Changes ? WINSTA_WRITEATTRIBUTES : WINSTA_READATTRIBUTES))
    {
        Error = ERROR_ACCESS_DENIED;
    }
    W32kLeaveUser();

    if (Error != ERROR_SUCCESS)
        W32kSetLastError(Error);
    return Error == ERROR_SUCCESS;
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
    PW32K_DESKTOP *Desktops = NULL;
    PW32K_DESKTOP Fallback = NULL;
    PW32K_SPI_BUFFER Buffer;
    ULONG InputSize, OutSize = 0;
    ULONG Count = 0;
    ULONG Index;
    INT Caption, Menu, Border;
    BOOLEAN Broadcast;
    BOOLEAN Reframe;
    BOOLEAN HasBuffer;
    BOOLEAN Result;

    PAGED_CODE();

    if (Action >= SPI_LNT_FIRST && Action <= SPI_LNT_LAST)
        return W32kPrivateSystemParametersInfo(Action, UserBuffer);
    /* The mouse speed is set with the access that reads the attributes */
    if (PreviousMode != KernelMode &&
        !W32kSpiCheckWindowStation(Action != SPI_SETMOUSESPEED && W32kSpiChangesSetting(Action, UserBuffer)))
        return FALSE;
    if (!W32kSpiAcceptsSize(Action, Param))
        return FALSE;
    if (W32kSpiChangesSetting(Action, UserBuffer) && W32kIsJobRestricted(JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS))
    {
        /* FIXME: the last error of a call the job restricts stands in until measured */
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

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
                if (Action == SPI_SETHIGHCONTRAST && Buffer->HighContrastSet.HighContrast.lpszDefaultScheme != NULL)
                {
                    if (PreviousMode != KernelMode)
                        ProbeForRead(Buffer->HighContrastSet.HighContrast.lpszDefaultScheme, sizeof(WCHAR), sizeof(WCHAR));
                    W32kCaptureString(Buffer->HighContrastSet.HighContrast.lpszDefaultScheme, Buffer->HighContrastSet.Scheme);
                }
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
    Caption = W32kGetSystemMetric(SM_CYCAPTION);
    Menu = W32kGetSystemMetric(SM_CYMENU);
    Border = W32kGetSystemMetric(SM_CXSIZEFRAME) + W32kGetSystemMetric(SM_CXPADDEDBORDER);
    Result = W32kSystemParametersLocked(Action, Param, Buffer, HasBuffer, (ULONG_PTR)UserBuffer, Flags, Dpi, &OutSize);
    if (Result && OutSize == 0)
    {
        W32kPublishSystemInfoLocked();
        /* SPIF_SENDCHANGE broadcasts WM_SETTINGCHANGE after the user profile is updated */
        Broadcast = (Flags & SPIF_SENDCHANGE) != 0 &&
                    W32kFullCallbacks.SettingChanged != NULL;
        Reframe = Action == SPI_SETNONCLIENTMETRICS && W32kFullCallbacks.FrameMetricsChanged != NULL;
        if (Broadcast || Reframe)
            Count = W32kSnapshotDisplayDesktopsLocked(&Desktops, &Fallback);
        if (Action == SPI_SETFONTSMOOTHING || Action == SPI_SETFONTSMOOTHINGTYPE ||
            Action == SPI_SETFONTSMOOTHINGORIENTATION || Action == SPI_SETFONTSMOOTHINGCONTRAST)
        {
            W32kNotifyFontSmoothingLocked();
        }
        if (Action == SPI_SETDESKWALLPAPER)
        {
            W32kReloadWallpaperStyleLocked(!HasBuffer);
            W32kNotifyWallpaperLocked(PreviousMode != KernelMode, Flags);
        }
        if (Action == SPI_SETCURSORS)
            W32kNotifyCursorSchemeLocked(FALSE);
        Caption = W32kGetSystemMetric(SM_CYCAPTION) - Caption;
        Menu = W32kGetSystemMetric(SM_CYMENU) - Menu;
        Border = W32kGetSystemMetric(SM_CXSIZEFRAME) + W32kGetSystemMetric(SM_CXPADDEDBORDER) - Border;
        for (Index = 0; Reframe && Index < Count; Index++)
            W32kFullCallbacks.FrameMetricsChanged(Desktops[Index], Caption, Menu, Border);
        for (Index = 0; Broadcast && Index < Count; Index++)
            W32kFullCallbacks.SettingChanged(Desktops[Index], Action, W32kSpiArea(Action));
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, Count, &Fallback);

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
    ULONG Dpi;

    PAGED_CODE();

    W32kEnterUserShared();
    Dpi = W32kSpiVirtualDpi() != 0 ? W32K_DEFAULT_DPI : W32kGetSystemDpi();
    W32kLeaveUser();
    return W32kSystemParametersInfo(Action, Param, Buffer, Flags, Dpi);
}

VOID
NTAPI
W32kReloadSystemParameters(
    _In_ BOOLEAN DefaultUser)
{
    PAGED_CODE();

    W32kLoadMonitorScales(DefaultUser);
    W32kEnterUserExclusive();
    W32kLoadSystemParametersLocked(DefaultUser);
    W32kNotifyWallpaperLocked(FALSE, 0);
    W32kNotifyCursorSchemeLocked(DefaultUser);
    if (W32kFullCallbacks.ImeHotKeysChanged != NULL)
        W32kFullCallbacks.ImeHotKeysChanged(DefaultUser);
    W32kLeaveUser();
}

VOID
NTAPI
W32kSetSystemColorObjects(
    _In_reads_(Count) const HBRUSH *Brushes,
    _In_reads_(Count) const HPEN *Pens,
    _In_reads_(Count) const HBRUSH *LightBrushes,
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
        W32kLightColorBrushes[Index] = LightBrushes[Index];
    }
    W32kEnsureSystemParametersLocked();
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32kLightColors, W32K_SYSTEM_COLOR_COUNT);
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
W32kPublishWindowProcHook(
    _In_ BOOLEAN Added)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();
    LONG Count;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(System != NULL);

    Count = Added ? InterlockedIncrement(&System->WindowProcHooks) : InterlockedDecrement(&System->WindowProcHooks);
    ASSERT(Count >= (Added ? 1 : 0));
    DBG_UNREFERENCED_LOCAL_VARIABLE(Count);
}

/* A thread that cached key states has to ask again */
VOID
NTAPI
W32kKeyStateChanged(VOID)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();

    ASSERT(W32kIsUserLockedExclusive());

    if (System == NULL)
        return;
    if (InterlockedIncrement(&System->KeyStateGeneration) == 0)
        InterlockedIncrement(&System->KeyStateGeneration);
}

/* 0 before the first change, when nothing may be cached */
LONG
NTAPI
W32kGetKeyStateGeneration(VOID)
{
    PW32K_USER_SYSTEM_INFO System = W32kGetSharedSystemInfo();

    ASSERT(W32kIsUserLocked());

    return System != NULL ? ReadNoFence(&System->KeyStateGeneration) : 0;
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
    W32kGetNonClientMetrics(Metrics, Dpi != 0 ? Dpi : W32kGetSystemDpi());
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
    if (Action == SPI_GETANIMATION)
        return W32kSysParams.MinAnimate != 0;
    Index = W32kFindValue(Action, FALSE);
    if (Index == MAXULONG)
        return 0;
    W32kGetValueAsUlong(Index, W32kGetSystemDpi(), &Value);
    return Value;
}

BOOLEAN
NTAPI
W32kIsThemeActive(VOID)
{
    return ReadBooleanNoFence(&W32kThemeActive);
}

/* A program that knows nothing of the dark mode keeps the light colors while a visual style is on */
BOOLEAN
NTAPI
W32kUsesLightColor(
    _In_ ULONG Index)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    if (Index >= W32K_SYSTEM_COLOR_COUNT || (W32K_FRAME_COLORS & (1u << Index)))
        return FALSE;
    return W32kIsThemeActive() && W32Process != NULL &&
           (ReadULongNoFence(&W32Process->Flags) & W32K_PROCESS_LIGHT_COLORS);
}

COLORREF
NTAPI
W32kGetSysColor(
    _In_ INT Index)
{
    ASSERT(W32kIsUserLocked());

    if (Index < 0 || Index >= W32K_SYSTEM_COLOR_COUNT)
        return 0;
    return W32kUsesLightColor(Index) ? W32kLightColors[Index] : W32kSysParams.Colors[Index];
}

HBRUSH
NTAPI
W32kGetSysColorBrush(
    _In_ INT Index)
{
    ASSERT(W32kIsUserLocked());

    if (Index < 0 || Index >= W32K_SYSTEM_COLOR_COUNT)
        return NULL;
    if (W32kUsesLightColor(Index) && W32kLightColorBrushes[Index] != NULL)
        return W32kLightColorBrushes[Index];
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
    _In_reads_(Count) const COLORREF *Colors,
    _In_ ULONG_PTR Argument4)
{
    PINT Captured;
    COLORREF *Values;
    SIZE_T Bytes;
    PW32K_DESKTOP *Desktops = NULL;
    PW32K_DESKTOP Fallback = NULL;
    ULONG DesktopCount = 0;
    ULONG DesktopIndex;
    INT Index;

    PAGED_CODE();
    /* FIXME: the fourth argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument4);

    if (Count == 0)
        return TRUE;
    if (Count < 0 || Count > W32K_MAX_COLOR_CHANGES)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Bytes = Count * sizeof(INT);
    C_ASSERT(sizeof(INT) == sizeof(COLORREF));
    Captured = ExAllocatePoolWithTag(PagedPool, 2 * Bytes, W32K_TAG_SPI);
    if (Captured == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Values = (COLORREF *)(Captured + Count);

    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
        {
            ProbeForRead(Indices, Bytes, sizeof(INT));
            ProbeForRead(Colors, Bytes, sizeof(COLORREF));
        }
        RtlCopyMemory(Captured, Indices, Bytes);
        RtlCopyMemory(Values, Colors, Bytes);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ExFreePoolWithTag(Captured, W32K_TAG_SPI);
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
    ExFreePoolWithTag(Captured, W32K_TAG_SPI);
    W32kPublishSystemInfoLocked();
    if (W32kFullCallbacks.SysColorsChanged != NULL)
        W32kFullCallbacks.SysColorsChanged(W32kSysParams.Colors, W32kLightColors, W32K_SYSTEM_COLOR_COUNT);
    if (W32kFullCallbacks.SysColorsSet != NULL && W32kGetCurrentThread() != NULL)
    {
        DesktopCount = W32kSnapshotDisplayDesktopsLocked(&Desktops, &Fallback);
        for (DesktopIndex = 0; DesktopIndex < DesktopCount; DesktopIndex++)
            W32kFullCallbacks.SysColorsSet(Desktops[DesktopIndex]);
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, DesktopCount, &Fallback);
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
