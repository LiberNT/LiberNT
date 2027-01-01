/*
 * COPYRIGHT:        GPL, see COPYING in the top level directory
 * PROJECT:          ReactOS win32 kernel mode subsystem server
 * PURPOSE:          System parameters functions
 * FILE:             win32ss/user/ntuser/sysparams.c
 * PROGRAMER:        Timo Kreuzer (timo.kreuzer@reactos.org)
 *                   Ahmed ARIF (arif.ing@outlook.com)
 */

// TODO:
// - Check all values that are in Winsta in ROS.
// - Does setting invalid fonts work?
// - Save appropriate text metrics.

#include <win32k.h>
#include <ndk/inbvfuncs.h>
DBG_DEFAULT_CHANNEL(UserSysparams);

SPIVALUES gspv;
BOOL gbSpiInitialized = FALSE;
BOOL g_PaintDesktopVersion = FALSE;
BOOL g_bWindowSnapEnabled = TRUE;

static const WCHAR* KEY_MOUSE = L"Control Panel\\Mouse";
static const WCHAR* VAL_MOUSE1 = L"MouseThreshold1";
static const WCHAR* VAL_MOUSE2 = L"MouseThreshold2";
static const WCHAR* VAL_MOUSE3 = L"MouseSpeed";
static const WCHAR* VAL_MOUSETRAILS = L"MouseTrails";
static const WCHAR* VAL_DBLCLKWIDTH = L"DoubleClickWidth";
static const WCHAR* VAL_DBLCLKHEIGHT = L"DoubleClickHeight";
static const WCHAR* VAL_DBLCLKTIME = L"DoubleClickSpeed";
static const WCHAR* VAL_SNAPDEFBTN = L"SnapToDefaultButton";
static const WCHAR* VAL_SWAP = L"SwapMouseButtons";
static const WCHAR* VAL_HOVERTIME = L"MouseHoverTime";
static const WCHAR* VAL_HOVERWIDTH = L"MouseHoverWidth";
static const WCHAR* VAL_HOVERHEIGHT = L"MouseHoverHeight";
static const WCHAR* VAL_SENSITIVITY = L"MouseSensitivity";

static const WCHAR* KEY_DESKTOP = L"Control Panel\\Desktop";
static const WCHAR* VAL_SCRTO = L"ScreenSaveTimeOut";
static const WCHAR* VAL_SCRNSV = L"SCRNSAVE.EXE";
static const WCHAR* VAL_SCRACT = L"ScreenSaveActive";
static const WCHAR* VAL_GRID = L"GridGranularity";
static const WCHAR* VAL_DRAG = L"DragFullWindows";
static const WCHAR* VAL_DRAGHEIGHT = L"DragHeight";
static const WCHAR* VAL_DRAGWIDTH = L"DragWidth";
static const WCHAR* VAL_FONTSMOOTHING = L"FontSmoothing";
static const WCHAR* VAL_FONTSMOOTHINGTYPE = L"FontSmoothingType";
static const WCHAR* VAL_FONTSMOOTHINGCONTRAST = L"FontSmoothingGamma";
static const WCHAR* VAL_FONTSMOOTHINGORIENTATION = L"FontSmoothingOrientation";
static const WCHAR* VAL_SCRLLLINES = L"WheelScrollLines";
static const WCHAR* VAL_CLICKLOCKTIME = L"ClickLockTime";
static const WCHAR* VAL_PAINTDESKVER = L"PaintDesktopVersion";
static const WCHAR* VAL_CARETRATE = L"CursorBlinkRate";
static const WCHAR* VAL_CARETWIDTH = L"CaretWidth";
static const WCHAR* VAL_SCRLLCHARS = L"WheelScrollChars";
static const WCHAR* VAL_USERPREFMASK = L"UserPreferencesMask";
static const WCHAR* VAL_SNAP_ENABLED = L"WindowArrangementActive";
static const WCHAR* VAL_SNAP_DOCKMOVING = L"DockMoving";

static const WCHAR* KEY_MDALIGN = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows";
static const WCHAR* VAL_MDALIGN = L"MenuDropAlignment";

static const WCHAR* KEY_SYSTEM_DPI =
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Hardware Profiles\\Current\\Software\\Fonts";
static const WCHAR* KEY_METRIC = L"Control Panel\\Desktop\\WindowMetrics";
static const WCHAR* VAL_BORDER = L"BorderWidth";
static const WCHAR* VAL_ICONSPC = L"IconSpacing";
static const WCHAR* VAL_ICONVSPC = L"IconVerticalspacing";
static const WCHAR* VAL_ITWRAP = L"IconTitleWrap";
static const WCHAR* VAL_MINANIMATE = L"MinAnimate";

static const WCHAR* KEY_SOUND = L"Control Panel\\Sound";
static const WCHAR* VAL_BEEP = L"Beep";

static const WCHAR* KEY_KBD = L"Control Panel\\Keyboard";
static const WCHAR* VAL_KBDSPD = L"KeyboardSpeed";
static const WCHAR* VAL_KBDDELAY = L"KeyboardDelay";

static const WCHAR* KEY_INPUT_METHOD = L"Control Panel\\Input Method";
// static const WCHAR* VAL_ENABLE_HEXNUMPAD = L"EnableHexNumpad";

static const WCHAR* KEY_SHOWSNDS = L"Control Panel\\Accessibility\\ShowSounds";
static const WCHAR* KEY_KDBPREF = L"Control Panel\\Accessibility\\Keyboard Preference";
static const WCHAR* KEY_SCRREAD = L"Control Panel\\Accessibility\\Blind Access";
static const WCHAR* VAL_ON = L"On";

static const WCHAR* KEY_MOUSEKEYS = L"Control Panel\\Accessibility\\MouseKeys";
static const WCHAR* KEY_STICKYKEYS = L"Control Panel\\Accessibility\\StickyKeys";
static const WCHAR* KEY_TOGGLEKEYS = L"Control Panel\\Accessibility\\ToggleKeys";
static const WCHAR* KEY_KBDRESPONSE = L"Control Panel\\Accessibility\\Keyboard Response";
static const WCHAR* KEY_HIGHCONTRAST = L"Control Panel\\Accessibility\\HighContrast";
static WCHAR gawcHighContrastScheme[MAX_PATH];
static const WCHAR* VAL_MOUSEKEYS_FLAGS = L"Flags";
static const WCHAR* VAL_MOUSEKEYS_MAX = L"MaximumSpeed";
static const WCHAR* VAL_MOUSEKEYS_TIMETOMAX = L"TimeToMaximumSpeed";

/** Loading the settings ******************************************************/

UINT
UserGetSystemDpi(VOID)
{
    if (gspv.uiSystemDpi >= USER_SYSTEM_DPI_MIN && gspv.uiSystemDpi <= USER_SYSTEM_DPI_MAX)
    {
        return gspv.uiSystemDpi;
    }

    return USER_SYSTEM_DPI_DEFAULT;
}

INT
UserScaleForDpi(INT Value, UINT Dpi)
{
    LONGLONG Magnitude;

    if (Dpi < USER_SYSTEM_DPI_MIN || Dpi > USER_SYSTEM_DPI_MAX)
        Dpi = USER_SYSTEM_DPI_DEFAULT;

    if (Value >= 0)
        return (INT)(((LONGLONG)Value * Dpi + USER_SYSTEM_DPI_DEFAULT / 2) / USER_SYSTEM_DPI_DEFAULT);

    Magnitude = -(LONGLONG)Value;
    return -(INT)((Magnitude * Dpi + USER_SYSTEM_DPI_DEFAULT / 2) / USER_SYSTEM_DPI_DEFAULT);
}

INT
UserScaleForSystemDpi(INT Value)
{
    return UserScaleForDpi(Value, UserGetSystemDpi());
}

static
INT
SpiUnscaleFromSystemDpi(INT Value)
{
    UINT Dpi = UserGetSystemDpi();
    LONGLONG Magnitude;

    if (Value >= 0)
        return (INT)(((LONGLONG)Value * USER_SYSTEM_DPI_DEFAULT + Dpi / 2) / Dpi);

    Magnitude = -(LONGLONG)Value;
    return -(INT)((Magnitude * USER_SYSTEM_DPI_DEFAULT + Dpi / 2) / Dpi);
}

#define SPI_RAW_SMBIOS_HEADER       8
#define SPI_MAX_SMBIOS_TABLE        (1024 * 1024)
#define SPI_MIN_EFFECTIVE_WIDTH     1280
#define SPI_MIN_EFFECTIVE_HEIGHT    1000

BOOLEAN
SpiIsPortableChassis(VOID)
{
    SYSTEM_FIRMWARE_TABLE_INFORMATION Query;
    PSYSTEM_FIRMWARE_TABLE_INFORMATION Info;
    PUCHAR Structure, End, Next;
    ULONG Length = 0;
    BOOLEAN Portable = FALSE;
    NTSTATUS Status;

    RtlZeroMemory(&Query, sizeof(Query));
    Query.ProviderSignature = 'RSMB';
    Query.Action = SystemFirmwareTable_Get;
    Status = ZwQuerySystemInformation(SystemFirmwareTableInformation, &Query, sizeof(Query), &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL ||
        Length <= FIELD_OFFSET(SYSTEM_FIRMWARE_TABLE_INFORMATION, TableBuffer) + SPI_RAW_SMBIOS_HEADER ||
        Length > SPI_MAX_SMBIOS_TABLE)
        return FALSE;
    Info = ExAllocatePoolWithTag(PagedPool, Length, USERTAG_SYSTEM);
    if (!Info)
        return FALSE;
    RtlZeroMemory(Info, Length);
    Info->ProviderSignature = 'RSMB';
    Info->Action = SystemFirmwareTable_Get;
    Status = ZwQuerySystemInformation(SystemFirmwareTableInformation, Info, Length, &Length);
    if (NT_SUCCESS(Status) && Info->TableBufferLength > SPI_RAW_SMBIOS_HEADER &&
        Info->TableBufferLength <= Length - FIELD_OFFSET(SYSTEM_FIRMWARE_TABLE_INFORMATION, TableBuffer))
    {
        Structure = Info->TableBuffer + SPI_RAW_SMBIOS_HEADER;
        End = Info->TableBuffer + Info->TableBufferLength;
        while (Structure + 4 <= End && Structure[1] >= 4 && Structure + Structure[1] <= End && Structure[0] != 127)
        {
            if (Structure[0] == 3 && Structure[1] > 5)
            {
                switch (Structure[5] & 0x7F)
                {
                    case 0x08:
                    case 0x09:
                    case 0x0A:
                    case 0x0B:
                    case 0x0E:
                    case 0x1E:
                    case 0x1F:
                    case 0x20:
                        Portable = TRUE;
                        break;
                }
                break;
            }
            Next = Structure + Structure[1];
            while (Next + 1 < End && (Next[0] || Next[1]))
                ++Next;
            if (Next + 1 >= End)
                break;
            Structure = Next + 2;
        }
    }
    ExFreePoolWithTag(Info, USERTAG_SYSTEM);
    return Portable;
}

static
UINT
SpiRecommendedSystemDpi(VOID)
{
    static const UINT Scales[] = { 100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500 };
    static UINT Recommended;
    ULONG Width = 0, Height = 0, Index;
    UINT Scale = 100;

    if (Recommended)
        return Recommended;
    Recommended = USER_SYSTEM_DPI_DEFAULT;
    if (InbvQueryBootScreen(NULL, 0, &Width, &Height) != STATUS_BUFFER_TOO_SMALL || !Width || !Height ||
        !SpiIsPortableChassis())
        return Recommended;
    for (Index = 0; Index < RTL_NUMBER_OF(Scales); ++Index)
    {
        if ((ULONGLONG)Width * 100 / Scales[Index] < SPI_MIN_EFFECTIVE_WIDTH ||
            (ULONGLONG)Height * 100 / Scales[Index] < SPI_MIN_EFFECTIVE_HEIGHT)
            break;
        Scale = Scales[Index];
    }
    TRACE("Recommended scale for the %lux%lu portable panel: %u%%\n", Width, Height, Scale);
    Recommended = USER_SYSTEM_DPI_DEFAULT * Scale / 100;
    return Recommended;
}

static
UINT
SpiLoadSystemDpi(VOID)
{
    HKEY hKey;
    DWORD Dpi;

    if (NT_SUCCESS(RegOpenKey(KEY_SYSTEM_DPI, &hKey)))
    {
        if (!RegReadDWORD(hKey, L"LogPixels", &Dpi))
            Dpi = USER_SYSTEM_DPI_DEFAULT;
        ZwClose(hKey);
    }
    else
    {
        Dpi = USER_SYSTEM_DPI_DEFAULT;
    }

    if (Dpi < USER_SYSTEM_DPI_MIN || Dpi > USER_SYSTEM_DPI_MAX)
    {
        WARN("Ignoring invalid system DPI %lu\n", Dpi);
        Dpi = USER_SYSTEM_DPI_DEFAULT;
    }

    /* FIXME: a machine LogPixels of 96 cannot keep 100% on a portable panel; per-monitor scaling settings are missing */
    if (Dpi == USER_SYSTEM_DPI_DEFAULT)
        Dpi = min(SpiRecommendedSystemDpi(), USER_SYSTEM_DPI_MAX);

    return Dpi;
}

static
INT
SpiMetricFromRegistry(INT RegistryValue)
{
    if (RegistryValue > 0)
        return UserScaleForSystemDpi(RegistryValue);

    return (INT)((-(LONGLONG)RegistryValue * UserGetSystemDpi() + 720) / 1440);
}

static
INT
SpiMetricToRegistry(INT Metric)
{
    return -(INT)(((LONGLONG)Metric * 1440 + UserGetSystemDpi() / 2) / UserGetSystemDpi());
}

static
INT
SpiLoadDWord(PCWSTR pwszKey, PCWSTR pwszValue, INT iValue)
{
    DWORD Result;
    if (!RegReadUserSetting(pwszKey, pwszValue, REG_DWORD, &Result, sizeof(Result)))
    {
        return iValue;
    }
    return Result;
}

static
INT
SpiLoadInt(PCWSTR pwszKey, PCWSTR pwszValue, INT iValue)
{
    WCHAR awcBuffer[12];
    ULONG cbSize;

    cbSize = sizeof(awcBuffer);
    if (!RegReadUserSetting(pwszKey, pwszValue, REG_SZ, awcBuffer, cbSize))
    {
        return iValue;
    }
    return _wtoi(awcBuffer);
}

static
ULONGLONG
SpiLoadUserPrefMask(ULONGLONG ullValue)
{
    ULONGLONG Result = ullValue;
    if (!RegReadUserSetting(KEY_DESKTOP, VAL_USERPREFMASK, REG_BINARY, &Result, sizeof(Result)))
    {
        return ullValue;
    }
    return Result;
}

static
BOOL
SpiLoadThemeActive(VOID)
{
    WCHAR awcBuffer[8];

    RtlZeroMemory(awcBuffer, sizeof(awcBuffer));
    if (!RegReadUserSetting(L"Software\\Microsoft\\Windows\\CurrentVersion\\ThemeManager",
                            L"ThemeActive", REG_SZ, awcBuffer, sizeof(awcBuffer)))
    {
        return FALSE;
    }
    return awcBuffer[0] != L'\0' && awcBuffer[0] != L'0';
}

static
BOOL
SpiLoadScreenSaverActive(VOID)
{   // Must have the string!
    WCHAR szApplicationName[MAX_PATH];
    RtlZeroMemory(&szApplicationName, sizeof(szApplicationName));
    if (!RegReadUserSetting(KEY_DESKTOP, VAL_SCRNSV, REG_SZ, &szApplicationName, sizeof(szApplicationName)))
    {
        return FALSE;
    }
    if (szApplicationName[0] == 0) return FALSE;
    return SpiLoadInt(KEY_DESKTOP, VAL_SCRACT, 0) != 0;
}

static
INT
SpiLoadMouse(PCWSTR pwszValue, INT iValue)
{
    return SpiLoadInt(KEY_MOUSE, pwszValue, iValue);
}

static
VOID
SpiLoadMouseCurves(VOID)
{
    static const LONGLONG DefaultX[5] = { 0, 0x6E15, 0x14000, 0x3DC29, 0x280000 };
    static const LONGLONG DefaultY[5] = { 0, 0x111FD, 0x42400, 0x12FC00, 0x1BBC000 };
    LONGLONG X[5] = { 0 }, Y[5] = { 0 };

    C_ASSERT(sizeof(X) == sizeof(gspv.SmoothMouseXCurve));
    C_ASSERT(sizeof(Y) == sizeof(gspv.SmoothMouseYCurve));

    /* FIXME: a value shorter than 40 bytes is not rejected */
    if (RegReadUserSetting(KEY_MOUSE, L"SmoothMouseXCurve", REG_BINARY, X, sizeof(X)) &&
        RegReadUserSetting(KEY_MOUSE, L"SmoothMouseYCurve", REG_BINARY, Y, sizeof(Y)))
    {
        RtlCopyMemory(gspv.SmoothMouseXCurve, X, sizeof(X));
        RtlCopyMemory(gspv.SmoothMouseYCurve, Y, sizeof(Y));
    }
    else
    {
        RtlCopyMemory(gspv.SmoothMouseXCurve, DefaultX, sizeof(DefaultX));
        RtlCopyMemory(gspv.SmoothMouseYCurve, DefaultY, sizeof(DefaultY));
    }
}

static
INT
SpiLoadMetric(PCWSTR pwszValue, INT iValue)
{
    INT iRegVal;
    INT iDefaultReg;

    /* Defaults and positive legacy values are 96-DPI design pixels. */
    iDefaultReg = -(INT)(((LONGLONG)iValue * 1440 + USER_SYSTEM_DPI_DEFAULT / 2) / USER_SYSTEM_DPI_DEFAULT);
    iRegVal = SpiLoadInt(KEY_METRIC, pwszValue, iDefaultReg);
    TRACE("Loaded metric setting '%S', iValue=%d(reg:%d), ret=%d(reg:%d)\n",
           pwszValue, iValue, iDefaultReg,
           SpiMetricFromRegistry(iRegVal), iRegVal);
    return SpiMetricFromRegistry(iRegVal);
}

static
VOID
SpiLoadFont(PLOGFONTW plfOut, LPWSTR pwszValueName, PLOGFONTW plfDefault)
{
    BOOL bResult;

    bResult = RegReadUserSetting(KEY_METRIC,
                                 pwszValueName,
                                 REG_BINARY,
                                 plfOut,
                                 sizeof(LOGFONTW));
    if (!bResult)
        *plfOut = *plfDefault;

    /*
     * Negative heights are 96-DPI design pixels in the registry. Positive
     * heights denote points; convert those to a negative pixel height first.
     * Width is stored verbatim, matching native SPI persistence semantics.
     */
    if (plfOut->lfHeight > 0)
    {
        plfOut->lfHeight = -(INT)(((LONGLONG)plfOut->lfHeight * UserGetSystemDpi() + 36) / 72);
    }
    else
    {
        plfOut->lfHeight = UserScaleForSystemDpi(plfOut->lfHeight);
    }
}

static
VOID
SpiUpdateFontMetrics(VOID)
{
    HDC hdc;
    HFONT hFont, hOldFont;
    TEXTMETRICW tm;
    DWORD dwAveCharWidth;

    hdc = GreCreateCompatibleDC(NULL, FALSE);
    if (!hdc)
        return;

    hFont = GreCreateFontIndirectW(&gspv.ncm.lfMenuFont);
    if (hFont)
    {
        hOldFont = NtGdiSelectFont(hdc, hFont);
        if (GreGetTextMetricsW(hdc, &tm))
        {
            gspv.tmMenuFont = tm;
            gspv.ncm.iMenuHeight = max(gspv.ncm.iMenuHeight, 2 + tm.tmHeight + tm.tmExternalLeading);
        }
        NtGdiSelectFont(hdc, hOldFont);
        GreDeleteObject(hFont);
    }

    hFont = GreCreateFontIndirectW(&gspv.ncm.lfSmCaptionFont);
    if (hFont)
    {
        hOldFont = NtGdiSelectFont(hdc, hFont);
        if (GreGetTextMetricsW(hdc, &tm))
            gspv.ncm.iSmCaptionHeight = max(gspv.ncm.iSmCaptionHeight, 2 + tm.tmHeight);
        NtGdiSelectFont(hdc, hOldFont);
        GreDeleteObject(hFont);
    }

    hFont = GreCreateFontIndirectW(&gspv.ncm.lfCaptionFont);
    if (hFont)
    {
        hOldFont = NtGdiSelectFont(hdc, hFont);
        dwAveCharWidth = IntGetCharDimensions(hdc, &tm, NULL);
        if (dwAveCharWidth)
        {
            gspv.tmCaptionFont = tm;
            gspv.tmCaptionFont.tmAveCharWidth = dwAveCharWidth;
            gspv.ncm.iCaptionHeight = max(gspv.ncm.iCaptionHeight, 2 + tm.tmHeight);
        }
        NtGdiSelectFont(hdc, hOldFont);
        GreDeleteObject(hFont);
    }

    IntGdiDeleteDC(hdc, TRUE);
}

static
VOID
SpiFixupValues(VOID)
{
    /* Fixup values */
    gspv.ncm.iCaptionWidth = max(gspv.ncm.iCaptionWidth, 8);
    gspv.ncm.iBorderWidth = max(gspv.ncm.iBorderWidth, 1);
    gspv.ncm.iScrollWidth = max(gspv.ncm.iScrollWidth, 8);
    gspv.ncm.iScrollHeight = max(gspv.ncm.iScrollHeight, 8);
//    gspv.ncm.iMenuHeight = max(gspv.ncm.iMenuHeight, gspv.tmMenuFont.tmHeight);
//    gspv.ncm.iMenuHeight = max(gspv.ncm.iMenuHeight,
//                               2 + gspv.tmMenuFont.tmHeight +
//                               gspv.tmMenuFont.tmExternalLeading);
    if (gspv.iDblClickTime == 0) gspv.iDblClickTime = 500;

    gspv.tmMenuFont.tmHeight = UserScaleForSystemDpi(11);
    gspv.tmMenuFont.tmExternalLeading = UserScaleForSystemDpi(2);

    gspv.tmCaptionFont.tmHeight = UserScaleForSystemDpi(11);
    gspv.tmCaptionFont.tmExternalLeading = UserScaleForSystemDpi(2);

    SpiUpdateFontMetrics();
}

static VOID
SpiAdoptBootScreenWallpaper(
    _In_ HBITMAP Bitmap,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    gspv.hbmWallpaper = Bitmap;
    IntInvalidateWallpaperDim();
    gspv.cxWallpaper = Width;
    gspv.cyWallpaper = Height;
    gspv.WallpaperMode = wmFill;
    gspv.bBootScreenWallpaper = TRUE;
    gspv.awcWallpaper[0] = UNICODE_NULL;
    gspv.ustrWallpaper.Buffer = gspv.awcWallpaper;
    gspv.ustrWallpaper.Length = 0;
    gspv.ustrWallpaper.MaximumLength = sizeof(gspv.awcWallpaper);
}

static
VOID
SpiUpdatePerUserSystemParameters(VOID)
{
    static LOGFONTW lf1 = {-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                           FALSE, DEFAULT_CHARSET, 0, 0, DEFAULT_QUALITY,
                           0, L"Segoe UI"};
    HBITMAP BootScreen = NULL;
    ULONG BootScreenWidth = 0;
    ULONG BootScreenHeight = 0;

    TRACE("Enter SpiUpdatePerUserSystemParameters\n");

    if (gspv.bBootScreenWallpaper)
    {
        BootScreen = gspv.hbmWallpaper;
        BootScreenWidth = gspv.cxWallpaper;
        BootScreenHeight = gspv.cyWallpaper;
    }

    /* Clear the structure */
    RtlZeroMemory(&gspv, sizeof(gspv));

    if (BootScreen)
        SpiAdoptBootScreenWallpaper(BootScreen, BootScreenWidth, BootScreenHeight);

    /* DPI is machine-wide and must be known before loading pixel metrics. */
    gspv.uiSystemDpi = SpiLoadSystemDpi();
    if (gpsi)
        gpsi->dmLogPixels = (USHORT)gspv.uiSystemDpi;
    UserLoadMonitorDpis();

    /* Load mouse settings */
    gspv.caiMouse.FirstThreshold = SpiLoadMouse(VAL_MOUSE1, 6);
    gspv.caiMouse.SecondThreshold = SpiLoadMouse(VAL_MOUSE2, 10);
    gspv.caiMouse.Acceleration = SpiLoadMouse(VAL_MOUSE3, 1);
    gspv.iMouseSpeed = SpiLoadMouse(VAL_SENSITIVITY, 10);
    SpiLoadMouseCurves();
    gspv.bMouseBtnSwap = SpiLoadMouse(VAL_SWAP, 0);
    gspv.bSnapToDefBtn = SpiLoadMouse(VAL_SNAPDEFBTN, 0);
    gspv.iMouseTrails = SpiLoadMouse(VAL_MOUSETRAILS, 0);
    gspv.iDblClickTime = SpiLoadMouse(VAL_DBLCLKTIME, 500);
    gspv.iDblClickWidth = SpiLoadMouse(VAL_DBLCLKWIDTH, 4);
    gspv.iDblClickHeight = SpiLoadMouse(VAL_DBLCLKHEIGHT, 4);
    gspv.iMouseHoverTime = SpiLoadMouse(VAL_HOVERTIME, 400);
    gspv.iMouseHoverWidth = SpiLoadMouse(VAL_HOVERWIDTH, 4);
    gspv.iMouseHoverHeight = SpiLoadMouse(VAL_HOVERHEIGHT, 4);
    gspv.iDragWidth = SpiLoadInt(KEY_DESKTOP, VAL_DRAGWIDTH, 4);
    gspv.iDragHeight = SpiLoadInt(KEY_DESKTOP, VAL_DRAGHEIGHT, 4);

    /* Load keyboard settings */
    gspv.dwKbdSpeed = SpiLoadInt(KEY_KBD, VAL_KBDSPD, 31);
    gspv.iKbdDelay = SpiLoadInt(KEY_KBD, VAL_KBDDELAY, 1);

    /* Load theme state before metrics so Classic ignores Aero padded borders */
    gspv.bThemeActive = SpiLoadThemeActive();

    /* Load NONCLIENTMETRICS */
    gspv.ncm.cbSize = sizeof(NONCLIENTMETRICSW);
    gspv.ncm.iBorderWidth = SpiLoadMetric(VAL_BORDER, 1);
    gspv.ncm.iScrollWidth = SpiLoadMetric(L"ScrollWidth", 16);
    gspv.ncm.iScrollHeight = SpiLoadMetric(L"ScrollHeight", 16);
    gspv.ncm.iCaptionWidth = SpiLoadMetric(L"CaptionWidth", 19);
    gspv.ncm.iCaptionHeight = SpiLoadMetric(L"CaptionHeight", 19);
    gspv.ncm.iSmCaptionWidth = SpiLoadMetric(L"SmCaptionWidth", 12);
    gspv.ncm.iSmCaptionHeight = SpiLoadMetric(L"SmCaptionHeight", 15);
    gspv.ncm.iMenuWidth = SpiLoadMetric(L"MenuWidth", 18);
    gspv.ncm.iMenuHeight = SpiLoadMetric(L"MenuHeight", 18);
    gspv.ncm.iPaddedBorderWidth = gspv.bThemeActive ? SpiLoadMetric(L"PaddedBorderWidth", 4) : 0;
    SpiLoadFont(&gspv.ncm.lfCaptionFont, L"CaptionFont", &lf1);
    SpiLoadFont(&gspv.ncm.lfSmCaptionFont, L"SmCaptionFont", &lf1);
    SpiLoadFont(&gspv.ncm.lfMenuFont, L"MenuFont", &lf1);
    SpiLoadFont(&gspv.ncm.lfStatusFont, L"StatusFont", &lf1);
    SpiLoadFont(&gspv.ncm.lfMessageFont, L"MessageFont", &lf1);

    /* Load MINIMIZEDMETRICS */
    gspv.mm.cbSize = sizeof(MINIMIZEDMETRICS);
    gspv.mm.iWidth = SpiLoadMetric(L"MinWidth", 154);
    gspv.mm.iHorzGap = SpiLoadMetric(L"MinHorzGap", 0);
    gspv.mm.iVertGap = SpiLoadMetric(L"MinVertGap", 0);
    gspv.mm.iArrange = SpiLoadInt(KEY_METRIC, L"MinArrange", ARW_HIDE);

    /* Load ICONMETRICS */
    gspv.im.cbSize = sizeof(ICONMETRICSW);
    gspv.im.iHorzSpacing = SpiLoadMetric(VAL_ICONSPC, 64);
    gspv.im.iVertSpacing = SpiLoadMetric(VAL_ICONVSPC, 64);
    gspv.im.iTitleWrap = SpiLoadInt(KEY_METRIC, VAL_ITWRAP, 1);
    SpiLoadFont(&gspv.im.lfFont, L"IconFont", &lf1);

    /* Load desktop settings */
    gspv.bDragFullWindows = SpiLoadInt(KEY_DESKTOP, VAL_DRAG, 0);
    /* Outline (XOR) drag cannot coexist with composition: a compose landing
     * between the outline's draw and its erase bakes the pattern into the
     * primary. Composited desktops always drag full windows (DWM behavior). */
    if (gbCompositionEnabled)
        gspv.bDragFullWindows = TRUE;
    gspv.iWheelScrollLines = SpiLoadInt(KEY_DESKTOP, VAL_SCRLLLINES, 3);
    gspv.dwMouseClickLockTime = SpiLoadDWord(KEY_DESKTOP, VAL_CLICKLOCKTIME, 1200);
    if (gpsi)
        gpsi->dtCaretBlink = SpiLoadInt(KEY_DESKTOP, VAL_CARETRATE, 530);
    gspv.dwCaretWidth = SpiLoadDWord(KEY_DESKTOP, VAL_CARETWIDTH, 1);
    gspv.dwCaretTimeout = SpiLoadDWord(KEY_DESKTOP, L"CaretTimeout", 5000);
    /* TODO: SPI_GETCLEARTYPE is user preference bit 36, kept apart from this mask */
    gspv.dwUserPrefMask = SpiLoadUserPrefMask((ULONG)UPM_DEFAULT | UPM_CLIENTAREAANIMATION);
    gspv.bMouseClickLock = (gspv.dwUserPrefMask & UPM_CLICKLOCK) != 0;
    gspv.bMouseCursorShadow = (gspv.dwUserPrefMask & UPM_CURSORSHADOW) != 0;
    gspv.bFontSmoothing = SpiLoadInt(KEY_DESKTOP, VAL_FONTSMOOTHING, 0) == 2;
    gspv.uiFontSmoothingType = SpiLoadDWord(KEY_DESKTOP, VAL_FONTSMOOTHINGTYPE, 1);
    gspv.uiFontSmoothingContrast = SpiLoadDWord(KEY_DESKTOP, VAL_FONTSMOOTHINGCONTRAST, 1400);
    gspv.uiFontSmoothingOrientation = SpiLoadDWord(KEY_DESKTOP, VAL_FONTSMOOTHINGORIENTATION, 1);
    gspv.uiWheelScrollChars = SpiLoadInt(KEY_DESKTOP, VAL_SCRLLCHARS, 3);

    /* Some hardcoded values for now */

    gspv.tmCaptionFont.tmAveCharWidth = UserScaleForSystemDpi(6);
    gspv.bBeep = TRUE;
    gspv.uiFocusBorderWidth = SpiLoadDWord(KEY_DESKTOP, L"FocusBorderWidth", 1);
    gspv.uiFocusBorderHeight = SpiLoadDWord(KEY_DESKTOP, L"FocusBorderHeight", 1);
    gspv.bMenuDropAlign = 0;
    gspv.dwMenuShowDelay = SpiLoadInt(KEY_DESKTOP, L"MenuShowDelay", 400);
    gspv.dwForegroundFlashCount = 3;

    gspv.iScrSaverTimeout = SpiLoadInt(KEY_DESKTOP, VAL_SCRTO, 600);
    gspv.bScrSaverActive = SpiLoadScreenSaverActive();
    gspv.bScrSaverRunning = FALSE;
    gspv.bScrSaverSecure = SpiLoadInt(KEY_DESKTOP, L"ScreenSaverIsSecure", 0) != 0;

    gspv.bFastTaskSwitch = TRUE;

    gspv.accesstimeout.cbSize = sizeof(ACCESSTIMEOUT);
    gspv.filterkeys.cbSize = sizeof(FILTERKEYS);
    gspv.filterkeys.dwFlags = SpiLoadInt(KEY_KBDRESPONSE, L"Flags", 126);
    gspv.filterkeys.iWaitMSec = SpiLoadInt(KEY_KBDRESPONSE, L"DelayBeforeAcceptance", 1000);
    gspv.filterkeys.iDelayMSec = SpiLoadInt(KEY_KBDRESPONSE, L"AutoRepeatDelay", 1000);
    gspv.filterkeys.iRepeatMSec = SpiLoadInt(KEY_KBDRESPONSE, L"AutoRepeatRate", 500);
    gspv.filterkeys.iBounceMSec = SpiLoadInt(KEY_KBDRESPONSE, L"BounceTime", 0);
    gspv.togglekeys.cbSize = sizeof(TOGGLEKEYS);
    gspv.togglekeys.dwFlags = SpiLoadInt(KEY_TOGGLEKEYS, L"Flags", 62);
    gspv.mousekeys.cbSize = sizeof(MOUSEKEYS);
    gspv.mousekeys.dwFlags = SpiLoadInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_FLAGS, 62);
    gspv.mousekeys.iMaxSpeed = SpiLoadInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_MAX, 80);
    gspv.mousekeys.iTimeToMaxSpeed = SpiLoadInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_TIMETOMAX, 3000);
    /* FIXME: Placeholder Ctrl multiplier, not stored in the registry; the Windows 11 value is unmeasured */
    gspv.mousekeys.iCtrlSpeed = 8;
    gspv.stickykeys.cbSize = sizeof(STICKYKEYS);
    gspv.stickykeys.dwFlags = SpiLoadInt(KEY_STICKYKEYS, L"Flags", 510) & 0x0000FFFF;
    gspv.serialkeys.cbSize = sizeof(SERIALKEYS);
    gspv.soundsentry.cbSize = sizeof(SOUNDSENTRYW);
    gspv.highcontrast.cbSize = sizeof(HIGHCONTRASTW);
    gspv.highcontrast.dwFlags = SpiLoadInt(KEY_HIGHCONTRAST, L"Flags", 126);
    RtlZeroMemory(gawcHighContrastScheme, sizeof(gawcHighContrastScheme));
    RegReadUserSetting(KEY_HIGHCONTRAST, L"High Contrast Scheme", REG_SZ, gawcHighContrastScheme,
                       sizeof(gawcHighContrastScheme) - sizeof(WCHAR));
    gspv.highcontrast.lpszDefaultScheme = gawcHighContrastScheme;
    gspv.animationinfo.cbSize = sizeof(ANIMATIONINFO);
    gspv.animationinfo.iMinAnimate = !!SpiLoadInt(KEY_METRIC, VAL_MINANIMATE, TRUE);

    g_bWindowSnapEnabled = SpiLoadInt(KEY_DESKTOP, VAL_SNAP_ENABLED, TRUE);
    gspv.bDockMoving = SpiLoadInt(KEY_DESKTOP, VAL_SNAP_DOCKMOVING, TRUE);

    /* Make sure we don't use broken values */
    SpiFixupValues();

    /* Update SystemMetrics */
    InitMetrics();

    if (gbSpiInitialized && gpsi)
    {
        if (gspv.bKbdPref) gpsi->dwSRVIFlags |= SRVINFO_KBDPREF;
        if (SPITESTPREF(UPM_KEYBOARDCUES)) gpsi->PUSIFlags |= PUSIF_KEYBOARDCUES;
        if (SPITESTPREF(UPM_COMBOBOXANIMATION)) gpsi->PUSIFlags |= PUSIF_COMBOBOXANIMATION;
        if (SPITESTPREF(UPM_LISTBOXSMOOTHSCROLLING)) gpsi->PUSIFlags |= PUSIF_LISTBOXSMOOTHSCROLLING;
    }

    gbEnableHexNumpad = SpiLoadInt(KEY_INPUT_METHOD, L"EnableHexNumpad", FALSE);

    gdwLanguageToggleKey = UserGetLanguageToggle(L"Language Hotkey", 1);
    gdwLayoutToggleKey = UserGetLanguageToggle(L"Layout Hotkey", 2);
}

BOOL
InitSysParams(VOID)
{
    SpiUpdatePerUserSystemParameters();
    gbSpiInitialized = TRUE;
    return TRUE;
}


BOOL
APIENTRY
NtUserUpdatePerUserSystemParameters(
    DWORD dwReserved,
    BOOL bEnable)
{
    TRACE("Enter NtUserUpdatePerUserSystemParameters\n");
    UserEnterExclusive();

    SpiUpdatePerUserSystemParameters();
    UserSetKeyboardTypematic();
    if(bEnable)
        g_PaintDesktopVersion = SpiLoadDWord(KEY_DESKTOP, VAL_PAINTDESKVER, 0);
    else
        g_PaintDesktopVersion = FALSE;

    TRACE("Leave NtUserUpdatePerUserSystemParameters\n");
    UserLeave();

    return FALSE;
}


/** Storing the settings ******************************************************/

static
VOID
SpiStoreDWord(PCWSTR pwszKey, PCWSTR pwszValue, DWORD Value)
{
    RegWriteUserSetting(pwszKey,
                        pwszValue,
                        REG_DWORD,
                        &Value,
                        sizeof(Value));
}

static
VOID
SpiStoreSz(PCWSTR pwszKey, PCWSTR pwszValue, PCWSTR pwsz)
{
    RegWriteUserSetting(pwszKey,
                        pwszValue,
                        REG_SZ,
                        pwsz,
                        (wcslen(pwsz) + 1) * sizeof(WCHAR));
}

static
VOID
SpiStoreSzInt(PCWSTR pwszKey, PCWSTR pwszValue, INT iValue)
{
    WCHAR awcBuffer[15];

    _itow(iValue, awcBuffer, 10);
    RegWriteUserSetting(pwszKey,
                        pwszValue,
                        REG_SZ,
                        awcBuffer,
                        (wcslen(awcBuffer) + 1) * sizeof(WCHAR));
}

static
VOID
SpiStoreMetric(LPCWSTR pwszValue, INT iValue)
{
    SpiStoreSzInt(KEY_METRIC, pwszValue, SpiMetricToRegistry(iValue));
}

static
VOID
SpiStoreFont(PCWSTR pwszValue, LOGFONTW* plogfont)
{
    LOGFONTW LogFont = *plogfont;

    /* Keep the registry representation independent of the active DPI. */
    if (LogFont.lfHeight < 0)
        LogFont.lfHeight = SpiUnscaleFromSystemDpi(LogFont.lfHeight);

    RegWriteUserSetting(KEY_METRIC,
                        pwszValue,
                        REG_BINARY,
                        &LogFont,
                        sizeof(LOGFONTW));
}


/** Get/Set value *************************************************************/

// FIXME: get rid of the flags and only use this from um. kernel can access data directly.
static
UINT_PTR
SpiMemCopy(PVOID pvDst, PVOID pvSrc, ULONG cbSize, BOOL bProtect)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (bProtect)
    {
        _SEH2_TRY
        {
            if ((ULONG_PTR)pvDst < MmUserProbeAddress)
                ProbeForWrite(pvDst, cbSize, sizeof(UCHAR));
            else
                ProbeForRead(pvSrc, cbSize, sizeof(UCHAR));
            RtlCopyMemory(pvDst, pvSrc, cbSize);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    else
    {
        RtlCopyMemory(pvDst, pvSrc, cbSize);
    }

    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        ERR("SpiMemCopy failed, pvDst=%p, pvSrc=%p, bProtect=%d\n", pvDst, pvSrc, bProtect);
    }

    return NT_SUCCESS(Status);
}

static
BOOL
SpiCheckSize(PVOID pvParam, ULONG cbExpected, FLONG fl)
{
    ULONG cbSize;

    return pvParam && SpiMemCopy(&cbSize, pvParam, sizeof(cbSize), fl & SPIF_PROTECT) && cbSize == cbExpected;
}

/* A call that came through the system service is held to its window station access; win32k's own calls are not */
static inline
BOOL
SpiCallerMayRead(FLONG fl)
{
    return !(fl & SPIF_PROTECT) || CheckWinstaAttributeAccess(WINSTA_READATTRIBUTES, ERROR_SUCCESS);
}

static inline
BOOL
SpiCallerMayWrite(FLONG fl)
{
    return !(fl & SPIF_PROTECT) ||
           CheckWinstaAttributeAccess(WINSTA_WRITEATTRIBUTES, ERROR_REQUIRES_INTERACTIVE_WINDOWSTATION);
}

static inline
UINT_PTR
SpiGet(PVOID pvParam, PVOID pvData, ULONG cbSize, FLONG fl)
{
    if (!SpiCallerMayRead(fl))
        return 0;
    return SpiMemCopy(pvParam, pvData, cbSize, fl & SPIF_PROTECT);
}

static
UINT_PTR
SpiGetWallpaper(PVOID pvParam, UINT cchBuffer, FLONG fl)
{
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T cchCopy;

    if (!SpiCallerMayRead(fl))
        return 0;
    if (cchBuffer == 0 || cchBuffer > MAXULONG / sizeof(WCHAR))
        return 0;

    ASSERT(gspv.ustrWallpaper.Length < sizeof(gspv.awcWallpaper));
    cchCopy = min((SIZE_T)cchBuffer - 1, gspv.ustrWallpaper.Length / sizeof(WCHAR));
    ASSERT(cchCopy < cchBuffer);
    _SEH2_TRY
    {
        if (fl & SPIF_PROTECT)
            ProbeForWrite(pvParam, cchBuffer * sizeof(WCHAR), sizeof(UCHAR));
        RtlCopyMemory(pvParam, gspv.awcWallpaper, cchCopy * sizeof(WCHAR));
        RtlZeroMemory((PWCHAR)pvParam + cchCopy, (cchBuffer - cchCopy) * sizeof(WCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return 0;
    }
    return 1;
}

static
BOOL
SpiIsSetAction(UINT uiAction)
{
    static const USHORT SetActions[] =
    {
        2, 4, 6, 11, 13, 15, 17, 19, 20, 21, 23, 24, 26, 28, 29, 30, 32, 33, 34,
        36, 37, 42, 44, 46, 47, 49, 51, 53, 55, 57, 59, 61, 63, 65, 67, 69, 71,
        73, 75, 76, 77, 78, 81, 82, 85, 86, 87, 88, 90, 91, 93, 96, 97, 99, 101,
        103, 105, 107, 109, 111, 113, 117, 119, 121, 123, 125, 127
    };
    ULONG i;

    if (uiAction >= 0x1000)
        return (uiAction & 1) != 0;

    for (i = 0; i < RTL_NUMBER_OF(SetActions); i++)
    {
        if (SetActions[i] == uiAction)
            return TRUE;
    }
    return FALSE;
}

static inline
UINT_PTR
SpiSet(PVOID pvData, PVOID pvParam, ULONG cbSize, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    return SpiMemCopy(pvData, pvParam, cbSize, fl & SPIF_PROTECT);
}

static
BOOL
SpiCopyHighContrastScheme(PWSTR pwszDst, FLONG fl)
{
    SIZE_T cbSize = (wcslen(gawcHighContrastScheme) + 1) * sizeof(WCHAR);

    if (fl & SPIF_PROTECT)
    {
        _SEH2_TRY
        {
            ProbeForWrite(pwszDst, cbSize, sizeof(WCHAR));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            SetLastNtError(_SEH2_GetExceptionCode());
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }
    return SpiMemCopy(pwszDst, gawcHighContrastScheme, (ULONG)cbSize, fl & SPIF_PROTECT);
}

static
BOOL
SpiCaptureHighContrastScheme(PCWSTR pwszSrc, FLONG fl)
{
    WCHAR awcScheme[MAX_PATH];
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    RtlZeroMemory(awcScheme, sizeof(awcScheme));
    _SEH2_TRY
    {
        if (fl & SPIF_PROTECT)
            ProbeForRead(pwszSrc, sizeof(WCHAR), sizeof(WCHAR));
        for (i = 0; i < _countof(awcScheme) - 1 && pwszSrc[i]; i++)
            awcScheme[i] = pwszSrc[i];
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        SetLastNtError(Status);
        return FALSE;
    }
    RtlCopyMemory(gawcHighContrastScheme, awcScheme, sizeof(awcScheme));
    return TRUE;
}

static inline
UINT_PTR
SpiGetEx(PVOID pvParam, PVOID pvData, ULONG cbSize, FLONG fl)
{
    ULONG cbBufSize;
    /* Get the cbSite member from UM memory */
    if (!SpiSet(&cbBufSize, pvParam, sizeof(ULONG), fl))
        return 0;
    /* Verify the correct size */
    if (cbBufSize != cbSize)
        return 0;
    return SpiGet(pvParam, pvData, cbSize, fl);
}

static
UINT_PTR
SpiGetNonClientMetrics(PVOID pvParam, FLONG fl)
{
    NONCLIENTMETRICSW Metrics;
    ULONG cbSize;
    PTHREADINFO pti;

    /*
     * NONCLIENTMETRICS gained iPaddedBorderWidth in Vista. Applications built
     * against older headers still pass the structure size that ends before
     * that member, and Windows continues to accept that form.
     */
    if (!SpiCallerMayRead(fl) ||
        !SpiMemCopy(&cbSize, pvParam, sizeof(cbSize), fl & SPIF_PROTECT))
    {
        return 0;
    }

    if (cbSize != sizeof(Metrics) &&
        cbSize != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    Metrics = gspv.ncm;
    if (!gspv.bThemeActive)
        Metrics.iPaddedBorderWidth = 0;
    Metrics.cbSize = cbSize;
    Metrics.iCaptionWidth = max(SPI_CAPTION_BUTTON_WIDTH(Metrics.iCaptionHeight), 8);
    pti = PsGetCurrentThreadWin32Thread();
    if (pti && LOWORD(pti->dwExpWinVer) < _WIN32_WINNT_VISTA)
    {
        Metrics.iBorderWidth += Metrics.iPaddedBorderWidth;
        Metrics.iPaddedBorderWidth = 0;
    }
    return SpiGet(pvParam, &Metrics, cbSize, fl);
}

static inline
UINT_PTR
SpiGetInt(PVOID pvParam, PVOID piValue, FLONG fl)
{
    return SpiGet(pvParam, piValue, sizeof(INT), fl);
}

static inline
UINT_PTR
SpiSetYesNo(BOOL *pbData, BOOL bValue, PCWSTR pwszKey, PCWSTR pwszValue, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    *pbData = bValue ? TRUE : FALSE;
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreSz(pwszKey, pwszValue, bValue ? L"Yes" : L"No");
    }
    return (UINT_PTR)pwszKey;
}

static inline
UINT_PTR
SpiSetBool(BOOL *pbData, INT iValue, PCWSTR pwszKey, PCWSTR pwszValue, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    *pbData = iValue ? TRUE : FALSE;
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreSzInt(pwszKey, pwszValue, iValue);
    }
    return (UINT_PTR)pwszKey;
}

static inline
UINT_PTR
SpiSetDWord(PVOID pvData, INT iValue, PCWSTR pwszKey, PCWSTR pwszValue, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    *(INT*)pvData = iValue;
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreDWord(pwszKey, pwszValue, iValue);
    }
    return (UINT_PTR)pwszKey;
}

static inline
UINT_PTR
SpiSetInt(PVOID pvData, INT iValue, PCWSTR pwszKey, PCWSTR pwszValue, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    *(INT*)pvData = iValue;
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreSzInt(pwszKey, pwszValue, iValue);
    }
    return (UINT_PTR)pwszKey;
}

static inline
UINT_PTR
SpiSetMetric(PVOID pvData, INT iValue, PCWSTR pwszValue, FLONG fl)
{
    if (!SpiCallerMayWrite(fl))
        return 0;
    *(INT*)pvData = iValue;
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreMetric(pwszValue, iValue);
    }
    return (UINT_PTR)KEY_METRIC;
}

static inline
UINT_PTR
SpiSetUserPref64(ULONGLONG ullMask, PVOID pvValue, FLONG fl)
{
    ULONGLONG ullRegMask;
    BOOL bValue = PtrToUlong(pvValue);

    ASSERT(ullMask != 0);
    ASSERT((ullMask & (ullMask - 1)) == 0);

    if (!SpiCallerMayWrite(fl))
        return 0;

    /* Set or clear bit according to bValue */
    gspv.dwUserPrefMask = bValue ? gspv.dwUserPrefMask | ullMask :
                                   gspv.dwUserPrefMask & ~ullMask;

    if (fl & SPIF_UPDATEINIFILE)
    {
        /* Read current value */
        ullRegMask = gspv.dwUserPrefMask;
        if (!RegReadUserSetting(KEY_DESKTOP,
                                VAL_USERPREFMASK,
                                REG_BINARY,
                                &ullRegMask,
                                sizeof(ullRegMask)))
        {
            WARN("Failed to read UserPreferencesMask setting\n");
            ullRegMask = gspv.dwUserPrefMask;
        }

        /* Set or clear bit according to bValue */
        ullRegMask = bValue ? (ullRegMask | ullMask) : (ullRegMask & ~ullMask);

        /* write back value */
        RegWriteUserSetting(KEY_DESKTOP,
                            VAL_USERPREFMASK,
                            REG_BINARY,
                            &ullRegMask,
                            sizeof(ullRegMask));
    }

    return (UINT_PTR)KEY_DESKTOP;
}

static inline
UINT_PTR
SpiSetUserPref(DWORD dwMask, PVOID pvValue, FLONG fl)
{
    return SpiSetUserPref64(dwMask, pvValue, fl);
}

static inline
UINT_PTR
SpiGetUserPref64(ULONGLONG ullMask, PVOID pvParam, FLONG fl)
{
    INT iValue = gspv.dwUserPrefMask & ullMask ? 1 : 0;
    ASSERT(ullMask != 0);
    return SpiGetInt(pvParam, &iValue, fl);
}

static inline
UINT_PTR
SpiGetUserPref(DWORD dwMask, PVOID pvParam, FLONG fl)
{
    return SpiGetUserPref64(dwMask, pvParam, fl);
}

static
WALLPAPER_MODE
SpiLoadWallpaperMode(VOID)
{
    ULONG ulTile = SpiLoadInt(KEY_DESKTOP, L"TileWallpaper", 0);
    ULONG ulStyle = SpiLoadInt(KEY_DESKTOP, L"WallpaperStyle", 0);

    TRACE("SpiLoadWallpaperMode: ulTile=%lu, ulStyle=%lu\n", ulTile, ulStyle);
    if (ulTile && !ulStyle)
        return wmTile;
    if (!ulTile && ulStyle == 2)
        return wmStretch;
    if (!ulTile && ulStyle == 6)
        return wmFit;
    if (!ulTile && ulStyle == 10)
        return wmFill;
    if (!ulTile && ulStyle == 22)
        return wmSpan;
    return wmCenter;
}

static
UINT_PTR
SpiSetWallpaper(PVOID pvParam, FLONG fl, HBITMAP hbmSupplied)
{
    UNICODE_STRING ustr;
    WCHAR awc[MAX_PATH];
    WCHAR awcCaptured[MAX_PATH + 1];
    BOOL bResult;
    HBITMAP hbmp, hOldBitmap;
    SURFACE *psurfBmp;

    if (!SpiCallerMayWrite(fl))
        return 0;

    if (!pvParam)
    {
        /* FIXME: Reset Wallpaper to registry value */
        return (UINT_PTR)KEY_DESKTOP;
    }

    /* Capture UNICODE_STRING */
    bResult = SpiMemCopy(&ustr, pvParam, sizeof(ustr), fl & SPIF_PROTECT);
    if (!bResult)
    {
        return 0;
    }
    if (ustr.Length > MAX_PATH * sizeof(WCHAR) || (ustr.Length % sizeof(WCHAR)) != 0)
    {
        return 0;
    }

    /* Copy the string buffer name */
    bResult = SpiMemCopy(awcCaptured, ustr.Buffer, ustr.Length, fl & SPIF_PROTECT);
    if (!bResult)
    {
        return 0;
    }
    awcCaptured[ustr.Length / sizeof(WCHAR)] = UNICODE_NULL;

    if (hbmSupplied)
    {
        if (ustr.Length == 0 || GreGetObjectOwner(hbmSupplied) != GDI_OBJ_HMGR_POWNED)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        psurfBmp = SURFACE_ShareLockSurface(hbmSupplied);
        if (!psurfBmp)
        {
            EngSetLastError(ERROR_INVALID_HANDLE);
            return 0;
        }
        bResult = !psurfBmp->hSecure && !psurfBmp->hDIBSection && !psurfBmp->hdc &&
                  psurfBmp->SurfObj.sizlBitmap.cx > 0 && psurfBmp->SurfObj.sizlBitmap.cy > 0;
        SURFACE_ShareUnlockSurface(psurfBmp);
        if (!bResult)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }

    RtlCopyMemory(gspv.awcWallpaper, awcCaptured, ustr.Length + sizeof(WCHAR));

    /* Update the UNICODE_STRING */
    gspv.ustrWallpaper.Buffer = gspv.awcWallpaper;
    gspv.ustrWallpaper.MaximumLength = sizeof(gspv.awcWallpaper);
    gspv.ustrWallpaper.Length = ustr.Length;

    TRACE("SpiSetWallpaper, name=%S\n", gspv.awcWallpaper);

    /* Update registry */
    if (fl & SPIF_UPDATEINIFILE)
    {
        SpiStoreSz(KEY_DESKTOP, L"Wallpaper", gspv.awcWallpaper);
    }

    /* Got a filename? */
    if (gspv.awcWallpaper[0] != 0)
    {
        /* Convert file name to nt file name */
        ustr.Buffer = awc;
        ustr.MaximumLength = MAX_PATH * sizeof(WCHAR);
        ustr.Length = 0;
        if (!W32kDosPathNameToNtPathName(gspv.awcWallpaper, &ustr))
        {
            ERR("W32kDosPathNameToNtPathName failed\n");
            return 0;
        }

        /* Load the Bitmap */
        hbmp = hbmSupplied ? hbmSupplied : UserLoadImage(ustr.Buffer);
        if (!hbmp)
        {
            gspv.cxWallpaper = 0;
            gspv.cyWallpaper = 0;
            goto ReplaceWallpaper;
        }

        /* Try to get the size of the wallpaper */
        if (!(psurfBmp = SURFACE_ShareLockSurface(hbmp)))
        {
            GreDeleteObject(hbmp);
            return 0;
        }

        gspv.cxWallpaper = psurfBmp->SurfObj.sizlBitmap.cx;
        gspv.cyWallpaper = psurfBmp->SurfObj.sizlBitmap.cy;
        SURFACE_ShareUnlockSurface(psurfBmp);

        /* Change the bitmap's ownership */
        GreSetObjectOwner(hbmp, GDI_OBJ_HMGR_PUBLIC);

        /* Yes, Windows really loads the current setting from the registry. */
        gspv.WallpaperMode = SpiLoadWallpaperMode();
    }
    else
    {
        /* Remove wallpaper */
        gspv.cxWallpaper = 0;
        gspv.cyWallpaper = 0;
        hbmp = 0;
    }

ReplaceWallpaper:
    /* Take care of the old wallpaper, if any */
    hOldBitmap = gspv.hbmWallpaper;
    if(hOldBitmap != NULL)
    {
        /* Delete the old wallpaper */
        GreSetObjectOwner(hOldBitmap, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(hOldBitmap);
    }

    /* Set the new wallpaper */
    gspv.hbmWallpaper = hbmp;
    IntInvalidateWallpaperDim();
    gspv.bBootScreenWallpaper = FALSE;
    gspv.bWallpaperApplied = TRUE;

    NtUserRedrawWindow(UserGetShellWindow(), NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    IntCompositionDamageWindow(UserGetInputDesktopWindow());


    return (UINT_PTR)KEY_DESKTOP;
}

VOID
SpiSetBootScreenWallpaper(VOID)
{
    HBITMAP Bitmap, OldBitmap;
    SURFACE *Surface;
    ULONG Width = 0, Height = 0;
    NTSTATUS Status;

    if (gspv.bWallpaperApplied)
    {
        InbvDiscardBootScreen();
        return;
    }

    if (InbvQueryBootScreen(NULL, 0, &Width, &Height) != STATUS_BUFFER_TOO_SMALL)
        return;

    Status = STATUS_NO_MEMORY;
    Bitmap = GreCreateBitmap(Width, Height, 1, 32, NULL);
    Surface = Bitmap ? SURFACE_ShareLockSurface(Bitmap) : NULL;
    if (Surface)
    {
        Status = InbvQueryBootScreen(Surface->SurfObj.pvScan0, Surface->SurfObj.lDelta, &Width, &Height);
        SURFACE_ShareUnlockSurface(Surface);
    }
    if (!NT_SUCCESS(Status) || !GreSetObjectOwner(Bitmap, GDI_OBJ_HMGR_PUBLIC))
    {
        ERR("Could not keep the boot screen on the desktop (status 0x%08lx)\n", Status);
        InbvDiscardBootScreen();
        if (Bitmap)
            GreDeleteObject(Bitmap);
        return;
    }

    OldBitmap = gspv.hbmWallpaper;
    SpiAdoptBootScreenWallpaper(Bitmap, Width, Height);

    if (OldBitmap && OldBitmap != Bitmap)
    {
        GreSetObjectOwner(OldBitmap, GDI_OBJ_HMGR_POWNED);
        GreDeleteObject(OldBitmap);
    }
}

static BOOL
SpiRecalcChildrenNC(PWND pwndParent, INT Caption, INT Menu, INT Border)
{
    PTHREADINFO pti = PsGetCurrentThreadWin32Thread();
    PWND pwndCurrent;
    HWND *ahwnd;
    USER_REFERENCE_ENTRY Ref;
    int i;

    ahwnd = IntWinListChildren(pwndParent);
    if(!ahwnd)
        return FALSE;

    for (i = 0; ahwnd[i]; i++)
    {
        pwndCurrent = UserGetWindowObject(ahwnd[i]);
        if(!pwndCurrent)
            continue;

        UserRefObjectCo(pwndCurrent, &Ref);
        if (pwndCurrent->head.pti == pti)
            co_WinPosUpdateFrame(pwndCurrent, Caption, Menu, Border);
        else
            co_IntSendMessageNoWait(ahwnd[i], WM_ASYNC_UPDATEFRAME, MAKEWPARAM(Caption, Menu), Border);
        if (!(pwndCurrent->state & WNDS_DESTROYED))
            SpiRecalcChildrenNC(pwndCurrent, Caption, Menu, Border);
        UserDerefObjectCo(pwndCurrent);
    }

    ExFreePoolWithTag(ahwnd, USERTAG_WINDOWLIST);

    return TRUE;
}

static BOOL
SpiNotifyNCMetricsChanged(INT Caption, INT Menu, INT Border)
{
    PWND pwndDesktop;

    if (!MenuUpdateFont())
        return FALSE;

    pwndDesktop = UserGetDesktopWindow();
    ASSERT(pwndDesktop);

    return SpiRecalcChildrenNC(pwndDesktop, Caption, Menu, Border);
}

static
UINT_PTR
SpiSetLntMenuMetrics(PVOID pvParam, FLONG fl)
{
    LNTMENUMETRICS Metrics;
    const INT *Values = &Metrics.iItemHeight;
    ULONG i;

    if (!SpiCallerMayWrite(fl) || !SpiMemCopy(&Metrics, pvParam, sizeof(Metrics), fl & SPIF_PROTECT))
        return 0;
    if (Metrics.cbSize != sizeof(Metrics))
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    for (i = 0; i < (sizeof(Metrics) - FIELD_OFFSET(LNTMENUMETRICS, iItemHeight)) / sizeof(INT); i++)
    {
        if (Values[i] < 0 || Values[i] > LNT_MENU_METRIC_MAX)
        {
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
    }
    if (Metrics.iItemHeight == 0)
        RtlZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    gspv.lntmenu = Metrics;
    return 1;
}

static
UINT_PTR
SpiSetLntScrollMetrics(PVOID pvParam, FLONG fl)
{
    LNTSCROLLMETRICS Metrics;

    if (!SpiCallerMayWrite(fl))
        return 0;
    if (!SpiMemCopy(&Metrics, pvParam, sizeof(Metrics), fl & SPIF_PROTECT))
        return 0;
    if (Metrics.cbSize != sizeof(Metrics) || (Metrics.bNoArrows != FALSE && Metrics.bNoArrows != TRUE) ||
        Metrics.iMinThumb < 0 || Metrics.iMinThumb > LNT_SCROLL_THUMB_MAX)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    gspv.lntscroll = Metrics;
    return 1;
}

static
UINT_PTR
SpiSetLntWindowShadow(PVOID pvParam, FLONG fl)
{
    LNTWINDOWSHADOW Shadow;
    const LNTSHADOWLAYER *Layer = Shadow.Active;
    BOOL Valid, System = TRUE;
    ULONG Index;

    if (!SpiCallerMayWrite(fl))
        return 0;
    if (!SpiMemCopy(&Shadow, pvParam, sizeof(Shadow), fl & SPIF_PROTECT))
        return 0;
    C_ASSERT(FIELD_OFFSET(LNTWINDOWSHADOW, Inactive) == FIELD_OFFSET(LNTWINDOWSHADOW, Active) + sizeof(Shadow.Active));
    Valid = Shadow.cbSize == sizeof(Shadow);
    for (Index = 0; Valid && Index < 2 * LNT_SHADOW_LAYERS; Index++)
    {
        Valid = Layer[Index].iOffsetY >= -LNT_SHADOW_OFFSET_MAX && Layer[Index].iOffsetY <= LNT_SHADOW_OFFSET_MAX &&
                Layer[Index].uBlur <= LNT_SHADOW_BLUR_MAX && Layer[Index].uAlpha <= 255;
        System = System && Layer[Index].uBlur == 0 && Layer[Index].uAlpha == 0 && Layer[Index].iOffsetY == 0;
    }
    if (!Valid)
    {
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (System)
        RtlZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    if (!RtlEqualMemory(&gspv.lntshadow, &Shadow, sizeof(Shadow)))
    {
        gspv.lntshadow = Shadow;
        IntCompositionDamageWindow(UserGetDesktopWindow());
    }
    return 1;
}

static
UINT_PTR
SpiSetLntMenuGlass(PVOID pvParam, FLONG fl)
{
    PLNTMENUGLASS Glass;
    ULONG Row, Column;
    BOOL Valid;

    if (!SpiCallerMayWrite(fl))
        return 0;
    Glass = ExAllocatePoolWithTag(PagedPool, sizeof(*Glass), USERTAG_SYSTEM);
    if (!Glass)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    if (!SpiMemCopy(Glass, pvParam, sizeof(*Glass), fl & SPIF_PROTECT))
    {
        ExFreePoolWithTag(Glass, USERTAG_SYSTEM);
        return 0;
    }
    Valid = Glass->cbSize == sizeof(*Glass) && Glass->ulWindowLuma <= LNT_GLASS_LUMA_MAX &&
            (Glass->ulGlass == 0 || (Glass->rcGrid.right > Glass->rcGrid.left && Glass->rcGrid.bottom > Glass->rcGrid.top));
    for (Row = 0; Valid && Row < LNT_GLASS_GRID_ROWS; Row++)
    {
        for (Column = 0; Column < LNT_GLASS_GRID_COLUMNS; Column++)
            Valid = Valid && Glass->bLuma[Row][Column] <= LNT_GLASS_LUMA_MAX / 4;
    }
    if (!Valid)
    {
        ExFreePoolWithTag(Glass, USERTAG_SYSTEM);
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Glass->ulGlass == 0)
        RtlZeroMemory(Glass, sizeof(*Glass));
    Glass->cbSize = sizeof(*Glass);
    gspv.lntmenuglass = *Glass;
    ExFreePoolWithTag(Glass, USERTAG_SYSTEM);
    return 1;
}

static
UINT_PTR
SpiSetLntMenuArrow(PVOID pvParam, FLONG fl)
{
    PLNTMENUARROW Arrow;

    if (!SpiCallerMayWrite(fl))
        return 0;
    Arrow = ExAllocatePoolWithTag(PagedPool, sizeof(*Arrow), USERTAG_SYSTEM);
    if (!Arrow)
    {
        EngSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    if (!SpiMemCopy(Arrow, pvParam, sizeof(*Arrow), fl & SPIF_PROTECT))
    {
        ExFreePoolWithTag(Arrow, USERTAG_SYSTEM);
        return 0;
    }
    if (Arrow->cbSize != sizeof(*Arrow) || Arrow->iSize < 0 || Arrow->iSize > LNT_MENU_ARROW_MAX)
    {
        ExFreePoolWithTag(Arrow, USERTAG_SYSTEM);
        EngSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (Arrow->iSize == 0)
        RtlZeroMemory(Arrow, sizeof(*Arrow));
    Arrow->cbSize = sizeof(*Arrow);
    gspv.lntmenuarrow = *Arrow;
    ExFreePoolWithTag(Arrow, USERTAG_SYSTEM);
    return 1;
}

static
UINT_PTR
SpiGetSet(UINT uiAction, UINT uiParam, PVOID pvParam, FLONG fl)
{
    switch (uiAction)
    {
        case SPI_GETBEEP:
            return SpiGetInt(pvParam, &gspv.bBeep, fl);

        case SPI_SETBEEP:
            return SpiSetYesNo(&gspv.bBeep, uiParam, KEY_SOUND, VAL_BEEP, fl);

        case SPI_GETMOUSE:
            return SpiGet(pvParam, &gspv.caiMouse, 3 * sizeof(INT), fl);

        case SPI_SETMOUSE:
            if (!SpiSet(&gspv.caiMouse, pvParam, 3 * sizeof(INT), fl))
                return 0;
            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_MOUSE, VAL_MOUSE1, gspv.caiMouse.FirstThreshold);
                SpiStoreSzInt(KEY_MOUSE, VAL_MOUSE2, gspv.caiMouse.SecondThreshold);
                SpiStoreSzInt(KEY_MOUSE, VAL_MOUSE3, gspv.caiMouse.Acceleration);
            }
            return (UINT_PTR)KEY_MOUSE;

        case SPI_GETBORDER:
            return SpiGetInt(pvParam, &gspv.ncm.iBorderWidth, fl);

        case SPI_SETBORDER:
            uiParam = max(uiParam, 1U);
            return SpiSetMetric(&gspv.ncm.iBorderWidth, uiParam, VAL_BORDER, fl);

        case SPI_GETKEYBOARDSPEED:
            return SpiGetInt(pvParam, &gspv.dwKbdSpeed, fl);

        case SPI_SETKEYBOARDSPEED:
        {
            UINT_PTR Result = SpiSetInt(&gspv.dwKbdSpeed, uiParam, KEY_KBD, VAL_KBDSPD, fl);

            if (Result)
                UserSetKeyboardTypematic();
            return Result;
        }

        case SPI_LANGDRIVER:
            ERR("SPI_LANGDRIVER is unimplemented\n");
            break;

        case SPI_GETSCREENSAVETIMEOUT:
            return SpiGetInt(pvParam, &gspv.iScrSaverTimeout, fl);

        case SPI_SETSCREENSAVETIMEOUT:
            return SpiSetInt(&gspv.iScrSaverTimeout, uiParam, KEY_DESKTOP, VAL_SCRTO, fl);

        case SPI_GETSCREENSAVEACTIVE:
            return SpiGetInt(pvParam, &gspv.bScrSaverActive, fl);

        case SPI_SETSCREENSAVEACTIVE:
            return SpiSetInt(&gspv.bScrSaverActive, uiParam, KEY_DESKTOP, VAL_SCRACT, fl);

        case SPI_GETGRIDGRANULARITY:
            return SpiGetInt(pvParam, &gspv.uiGridGranularity, fl);

        case SPI_SETGRIDGRANULARITY:
            return SpiSetInt(&gspv.uiGridGranularity, uiParam, KEY_DESKTOP, VAL_GRID, fl);

        case SPI_GETDESKWALLPAPER:
            return SpiGetWallpaper(pvParam, uiParam, fl);

        case SPI_SETDESKWALLPAPER:
            return SpiSetWallpaper(pvParam, fl, NULL);

        case SPI_ROS_SETDESKWALLPAPERBITMAP:
            return SpiSetWallpaper(pvParam, fl, LongToHandle((LONG)uiParam));

        case SPI_SETDESKPATTERN:
            ERR("SPI_SETDESKPATTERN is unimplemented\n");
            break;

        case SPI_GETKEYBOARDDELAY:
            return SpiGetInt(pvParam, &gspv.iKbdDelay, fl);

        case SPI_SETKEYBOARDDELAY:
        {
            UINT_PTR Result = SpiSetInt(&gspv.iKbdDelay, uiParam, KEY_KBD, VAL_KBDDELAY, fl);

            if (Result)
                UserSetKeyboardTypematic();
            return Result;
        }

        case SPI_ICONHORIZONTALSPACING:
            if (pvParam)
            {
                return SpiGetInt(pvParam, &gspv.im.iHorzSpacing, fl);
            }
            uiParam = max(uiParam, (UINT)UserScaleForSystemDpi(32));
            return SpiSetMetric(&gspv.im.iHorzSpacing, uiParam, VAL_ICONSPC, fl);

        case SPI_ICONVERTICALSPACING:
            if (pvParam)
            {
                return SpiGetInt(pvParam, &gspv.im.iVertSpacing, fl);
            }
            uiParam = max(uiParam, (UINT)UserScaleForSystemDpi(32));
            return SpiSetMetric(&gspv.im.iVertSpacing, uiParam, VAL_ICONVSPC, fl);

        case SPI_GETICONTITLEWRAP:
            return SpiGetInt(pvParam, &gspv.im.iTitleWrap, fl);

        case SPI_SETICONTITLEWRAP:
            return SpiSetInt(&gspv.im.iTitleWrap, uiParam, KEY_METRIC, VAL_ITWRAP, fl);

        case SPI_GETMENUDROPALIGNMENT:
            return SpiGetInt(pvParam, &gspv.bMenuDropAlign, fl);

        case SPI_SETMENUDROPALIGNMENT:
            return SpiSetBool(&gspv.bMenuDropAlign, uiParam, KEY_MDALIGN, VAL_MDALIGN, fl);

        case SPI_SETDOUBLECLKWIDTH:
            return SpiSetInt(&gspv.iDblClickWidth, uiParam, KEY_MOUSE, VAL_DBLCLKWIDTH, fl);

        case SPI_SETDOUBLECLKHEIGHT:
            return SpiSetInt(&gspv.iDblClickHeight, uiParam, KEY_MOUSE, VAL_DBLCLKHEIGHT, fl);

        case SPI_GETICONTITLELOGFONT:
            return SpiGet(pvParam, &gspv.im.lfFont, sizeof(LOGFONTW), fl);

        case SPI_SETICONTITLELOGFONT:
            if (!SpiSet(&gspv.im.lfFont, pvParam, sizeof(LOGFONTW), fl))
                return 0;
            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreFont(L"IconFont", &gspv.im.lfFont);
            }
            return (UINT_PTR)KEY_METRIC;

        case SPI_SETDOUBLECLICKTIME:
            return SpiSetInt(&gspv.iDblClickTime, uiParam, KEY_MOUSE, VAL_DBLCLKTIME, fl);

        case SPI_SETMOUSEBUTTONSWAP:
            return SpiSetInt(&gspv.bMouseBtnSwap, uiParam, KEY_MOUSE, VAL_SWAP, fl);

        case SPI_GETFASTTASKSWITCH:
            return SpiGetInt(pvParam, &gspv.bFastTaskSwitch, fl);

        case SPI_SETFASTTASKSWITCH:
            /* According to Winetest this one is unimplemented */
            return 1;

        case SPI_GETDRAGFULLWINDOWS:
            return SpiGetInt(pvParam, &gspv.bDragFullWindows, fl);

        case SPI_SETDRAGFULLWINDOWS:
            return SpiSetInt(&gspv.bDragFullWindows, uiParam, KEY_DESKTOP, VAL_DRAG, fl);

        case SPI_GETNONCLIENTMETRICS:
        {
            return SpiGetNonClientMetrics(pvParam, fl);
        }

        case SPI_SETNONCLIENTMETRICS:
        {
            INT Caption = UserGetSystemMetrics(SM_CYCAPTION), Menu = UserGetSystemMetrics(SM_CYMENU);
            INT Border = UserGetSystemMetrics(SM_CXSIZEFRAME) + UserGetSystemMetrics(SM_CXPADDEDBORDER);

            /* FIXME: Windows 11 leaves a padded border of 0 after this call whatever the structure holds; uxtheme applies themes through it, so the value is kept here */
            if (!SpiSet(&gspv.ncm, pvParam, sizeof(NONCLIENTMETRICSW), fl))
                return 0;
            gspv.ncm.cbSize = sizeof(NONCLIENTMETRICSW);

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreMetric(VAL_BORDER, gspv.ncm.iBorderWidth);
                SpiStoreMetric(L"ScrollWidth", gspv.ncm.iScrollWidth);
                SpiStoreMetric(L"ScrollHeight", gspv.ncm.iScrollHeight);
                SpiStoreMetric(L"CaptionWidth", gspv.ncm.iCaptionWidth);
                SpiStoreMetric(L"CaptionHeight", gspv.ncm.iCaptionHeight);
                SpiStoreMetric(L"SmCaptionWidth", gspv.ncm.iSmCaptionWidth);
                SpiStoreMetric(L"SmCaptionHeight", gspv.ncm.iSmCaptionHeight);
                SpiStoreMetric(L"MenuWidth", gspv.ncm.iMenuWidth);
                SpiStoreMetric(L"MenuHeight", gspv.ncm.iMenuHeight);
                SpiStoreMetric(L"PaddedBorderWidth", gspv.ncm.iPaddedBorderWidth);
                SpiStoreFont(L"CaptionFont", &gspv.ncm.lfCaptionFont);
                SpiStoreFont(L"SmCaptionFont", &gspv.ncm.lfSmCaptionFont);
                SpiStoreFont(L"MenuFont", &gspv.ncm.lfMenuFont);
                SpiStoreFont(L"StatusFont", &gspv.ncm.lfStatusFont);
                SpiStoreFont(L"MessageFont", &gspv.ncm.lfMessageFont);
            }

            SpiFixupValues();
            InitMetrics();

            Caption = UserGetSystemMetrics(SM_CYCAPTION) - Caption;
            Menu = UserGetSystemMetrics(SM_CYMENU) - Menu;
            Border = UserGetSystemMetrics(SM_CXSIZEFRAME) + UserGetSystemMetrics(SM_CXPADDEDBORDER) - Border;
            if (!SpiNotifyNCMetricsChanged(Caption, Menu, Border))
                return 0;

            return (UINT_PTR)KEY_METRIC;
        }

        case SPI_GETMINIMIZEDMETRICS:
        {
            return SpiGet(pvParam, &gspv.mm, sizeof(MINIMIZEDMETRICS), fl);
        }

        case SPI_SETMINIMIZEDMETRICS:
        {
            if (!SpiSet(&gspv.mm, pvParam, sizeof(MINIMIZEDMETRICS), fl))
                return 0;
            gspv.mm.cbSize = sizeof(MINIMIZEDMETRICS);

            gspv.mm.iWidth = max(0, gspv.mm.iWidth);
            gspv.mm.iHorzGap = max(0, gspv.mm.iHorzGap);
            gspv.mm.iVertGap = max(0, gspv.mm.iVertGap);
            gspv.mm.iArrange = gspv.mm.iArrange & 0xf;

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreMetric(L"MinWidth", gspv.mm.iWidth);
                SpiStoreMetric(L"MinHorzGap", gspv.mm.iHorzGap);
                SpiStoreMetric(L"MinVertGap", gspv.mm.iVertGap);
                SpiStoreSzInt(KEY_METRIC, L"MinArrange", gspv.mm.iArrange);
            }

            return (UINT_PTR)KEY_METRIC;
        }

        case SPI_GETICONMETRICS:
        {
            return SpiGet(pvParam, &gspv.im, sizeof(ICONMETRICSW), fl);
        }

        case SPI_SETICONMETRICS:
        {
            if (!SpiSet(&gspv.im, pvParam, sizeof(ICONMETRICSW), fl))
                return 0;
            gspv.im.cbSize = sizeof(ICONMETRICSW);

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreMetric(VAL_ICONSPC, gspv.im.iHorzSpacing);
                SpiStoreMetric(VAL_ICONVSPC, gspv.im.iVertSpacing);
                SpiStoreSzInt(KEY_METRIC, VAL_ITWRAP, gspv.im.iTitleWrap);
                SpiStoreFont(L"IconFont", &gspv.im.lfFont);
            }
            return (UINT_PTR)KEY_METRIC;
        }

        case SPI_GETWORKAREA:
        {
            PMONITOR pmonitor = UserGetPrimaryMonitor();

            if(!pmonitor)
                return 0;

            return SpiGet(pvParam, &pmonitor->rcWork, sizeof(RECTL), fl);
        }

        case SPI_SETWORKAREA:
        {
            PMONITOR pmonitor;
            RECTL rcWorkArea, rcIntersect;

            if (!pvParam)
            {
                EngSetLastError(ERROR_NOACCESS);
                return 0;
            }

            if (!SpiMemCopy(&rcWorkArea, pvParam, sizeof(rcWorkArea), fl & SPIF_PROTECT))
                return 0;

            /* fail if empty */
            if (RECTL_bIsEmptyRect(&rcWorkArea))
                return 0;

            /* get the nearest monitor */
            pmonitor = UserMonitorFromRect(&rcWorkArea, MONITOR_DEFAULTTONEAREST);
            if (!pmonitor)
                return 0;

            /* fail unless work area is completely in monitor */
            if (!RECTL_bIntersectRect(&rcIntersect, &pmonitor->rcMonitor, &rcWorkArea) ||
                !RtlEqualMemory(&rcIntersect, &rcWorkArea, sizeof(rcIntersect)))
            {
                return 0;
            }

            if (!SpiSet(&pmonitor->rcWork, pvParam, sizeof(RECTL), fl))
                return 0;

            if (fl & SPIF_UPDATEINIFILE)
            {
                // FIXME: What to do?
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_SETPENWINDOWS:
            ERR("SPI_SETPENWINDOWS is unimplemented\n");
            break;

        case SPI_GETFILTERKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(FILTERKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(FILTERKEYS), fl))
                return 0;

            return SpiGet(pvParam, &gspv.filterkeys, sizeof(FILTERKEYS), fl);
        }

        case SPI_SETFILTERKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(FILTERKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(FILTERKEYS), fl))
                return 0;

            if (!SpiSet(&gspv.filterkeys, pvParam, sizeof(FILTERKEYS), fl))
                return 0;
            UserAccessSettingsChanged();

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_KBDRESPONSE, L"Flags", gspv.filterkeys.dwFlags);
                SpiStoreSzInt(KEY_KBDRESPONSE, L"DelayBeforeAcceptance", gspv.filterkeys.iWaitMSec);
                SpiStoreSzInt(KEY_KBDRESPONSE, L"AutoRepeatDelay", gspv.filterkeys.iDelayMSec);
                SpiStoreSzInt(KEY_KBDRESPONSE, L"AutoRepeatRate", gspv.filterkeys.iRepeatMSec);
                SpiStoreSzInt(KEY_KBDRESPONSE, L"BounceTime", gspv.filterkeys.iBounceMSec);
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETTOGGLEKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(TOGGLEKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(TOGGLEKEYS), fl))
                return 0;

            return SpiGet(pvParam, &gspv.togglekeys, sizeof(TOGGLEKEYS), fl);
        }

        case SPI_SETTOGGLEKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(TOGGLEKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(TOGGLEKEYS), fl))
                return 0;

            if (!SpiSet(&gspv.togglekeys, pvParam, sizeof(TOGGLEKEYS), fl))
                return 0;

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_TOGGLEKEYS, L"Flags", gspv.togglekeys.dwFlags);
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETMOUSEKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(MOUSEKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(MOUSEKEYS), fl))
                return 0;

            return SpiGet(pvParam, &gspv.mousekeys, sizeof(MOUSEKEYS), fl);
        }

        case SPI_SETMOUSEKEYS:
        {
            DWORD State;

            if (uiParam != 0 && uiParam != sizeof(MOUSEKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(MOUSEKEYS), fl))
                return 0;

            State = gspv.mousekeys.dwFlags & (MKF_LEFTBUTTONDOWN | MKF_LEFTBUTTONSEL | MKF_MOUSEMODE |
                                              MKF_RIGHTBUTTONDOWN | MKF_RIGHTBUTTONSEL);
            if (!SpiSet(&gspv.mousekeys, pvParam, sizeof(MOUSEKEYS), fl))
                return 0;
            gspv.mousekeys.dwFlags = (gspv.mousekeys.dwFlags & ~(MKF_LEFTBUTTONDOWN | MKF_LEFTBUTTONSEL |
                                                                 MKF_MOUSEMODE | MKF_RIGHTBUTTONDOWN |
                                                                 MKF_RIGHTBUTTONSEL)) | State;
            UserAccessSettingsChanged();

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_FLAGS, gspv.mousekeys.dwFlags & 0x0000FFFF);
                SpiStoreSzInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_MAX, gspv.mousekeys.iMaxSpeed);
                SpiStoreSzInt(KEY_MOUSEKEYS, VAL_MOUSEKEYS_TIMETOMAX, gspv.mousekeys.iTimeToMaxSpeed);
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETSHOWSOUNDS:
            return SpiGetInt(pvParam, &gspv.bShowSounds, fl);

        case SPI_SETSHOWSOUNDS:
            return SpiSetBool(&gspv.bShowSounds, uiParam, KEY_SHOWSNDS, VAL_ON, fl);

        case SPI_GETSTICKYKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(STICKYKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(STICKYKEYS), fl))
                return 0;

            return SpiGetEx(pvParam, &gspv.stickykeys, sizeof(STICKYKEYS), fl);
        }

        case SPI_SETSTICKYKEYS:
        {
            DWORD State;

            if (uiParam != 0 && uiParam != sizeof(STICKYKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(STICKYKEYS), fl))
                return 0;

            State = gspv.stickykeys.dwFlags & 0xFFFF0000;
            if (!SpiSet(&gspv.stickykeys, pvParam, sizeof(STICKYKEYS), fl))
                return 0;
            gspv.stickykeys.dwFlags = (gspv.stickykeys.dwFlags & 0x0000FFFF) | State;
            UserAccessSettingsChanged();

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_STICKYKEYS, L"Flags", gspv.stickykeys.dwFlags & 0x0000FFFF);
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETACCESSTIMEOUT:
        {
            if (uiParam != 0 && uiParam != sizeof(ACCESSTIMEOUT))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(ACCESSTIMEOUT), fl))
                return 0;

            return SpiGetEx(pvParam, &gspv.accesstimeout, sizeof(ACCESSTIMEOUT), fl);
        }

        case SPI_SETACCESSTIMEOUT:
        {
            if (uiParam != 0 && uiParam != sizeof(ACCESSTIMEOUT))
            {
                return 0;
            }

            if (!SpiCheckSize(pvParam, sizeof(ACCESSTIMEOUT), fl))
            {
                return 0;
            }

            if (!SpiSet(&gspv.accesstimeout, pvParam, sizeof(ACCESSTIMEOUT), fl))
                return 0;

            if (fl & SPIF_UPDATEINIFILE)
            {
                // FIXME: What to do?
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETSERIALKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(SERIALKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(SERIALKEYS), fl))
                return 0;

            return SpiGet(pvParam, &gspv.serialkeys, sizeof(SERIALKEYS), fl);
        }

        case SPI_SETSERIALKEYS:
        {
            if (uiParam != 0 && uiParam != sizeof(SERIALKEYS))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(SERIALKEYS), fl))
                return 0;

            if (!SpiSet(&gspv.serialkeys, pvParam, sizeof(SERIALKEYS), fl))
                return 0;

            if (fl & SPIF_UPDATEINIFILE)
            {
                // FIXME: What to do?
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETSOUNDSENTRY:
        {
            if (uiParam != 0 && uiParam != sizeof(SOUNDSENTRYW))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(SOUNDSENTRYW), fl))
                return 0;

            return SpiGet(pvParam, &gspv.soundsentry, sizeof(SOUNDSENTRYW), fl);
        }

        case SPI_SETSOUNDSENTRY:
        {
            if (uiParam != 0 && uiParam != sizeof(SOUNDSENTRYW))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(SOUNDSENTRYW), fl))
                return 0;

            if (!SpiSet(&gspv.soundsentry, pvParam, sizeof(SOUNDSENTRYW), fl))
                return 0;

            if (fl & SPIF_UPDATEINIFILE)
            {
                // FIXME: What to do?
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETHIGHCONTRAST:
        {
            HIGHCONTRASTW Request;

            if (uiParam != 0 && uiParam != sizeof(HIGHCONTRASTW))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(HIGHCONTRASTW), fl))
                return 0;

            if (!SpiSet(&Request, pvParam, sizeof(Request), fl))
                return 0;
            Request.dwFlags = gspv.highcontrast.dwFlags;
            if (Request.lpszDefaultScheme && !SpiCopyHighContrastScheme(Request.lpszDefaultScheme, fl))
                return 0;
            return SpiGet(pvParam, &Request, sizeof(Request), fl);
        }

        case SPI_SETHIGHCONTRAST:
        {
            HIGHCONTRASTW Request;

            if (uiParam != 0 && uiParam != sizeof(HIGHCONTRASTW))
                return 0;

            if (!SpiCheckSize(pvParam, sizeof(HIGHCONTRASTW), fl))
                return 0;

            if (!SpiSet(&Request, pvParam, sizeof(Request), fl))
                return 0;
            if (Request.lpszDefaultScheme && !SpiCaptureHighContrastScheme(Request.lpszDefaultScheme, fl))
                return 0;
            gspv.highcontrast.dwFlags = (Request.dwFlags & ~(HCF_HOTKEYAVAILABLE | HCF_OPTION_NOTHEMECHANGE)) |
                                        (gspv.highcontrast.dwFlags & HCF_HOTKEYAVAILABLE);
            gspv.highcontrast.lpszDefaultScheme = gawcHighContrastScheme;

            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_HIGHCONTRAST, L"Flags", gspv.highcontrast.dwFlags);
                SpiStoreSz(KEY_HIGHCONTRAST, L"High Contrast Scheme", gawcHighContrastScheme);
            }
            return (UINT_PTR)KEY_DESKTOP;
        }

        case SPI_GETKEYBOARDPREF:
            return SpiGetInt(pvParam, &gspv.bKbdPref, fl);

        case SPI_SETKEYBOARDPREF:
            return SpiSetBool(&gspv.bKbdPref, uiParam, KEY_KDBPREF, VAL_ON, fl);

        case SPI_GETSCREENREADER:
            return SpiGetInt(pvParam, &gspv.bScreenReader, fl);

        case SPI_SETSCREENREADER:
            return SpiSetBool(&gspv.bScreenReader, uiParam, KEY_SCRREAD, VAL_ON, fl);

        case SPI_GETANIMATION:
            return SpiGet(pvParam, &gspv.animationinfo, sizeof(ANIMATIONINFO), fl);

        case SPI_SETANIMATION:
        {
            ANIMATIONINFO Animation;
            WCHAR Value[2];

            if (!SpiSet(&Animation, pvParam, sizeof(Animation), fl))
                return 0;
            Animation.iMinAnimate = !!Animation.iMinAnimate;
            if (fl & SPIF_UPDATEINIFILE)
            {
                Value[0] = Animation.iMinAnimate ? L'1' : L'0';
                Value[1] = UNICODE_NULL;
                if (!RegWriteUserSetting(KEY_METRIC, VAL_MINANIMATE, REG_SZ, Value, sizeof(Value)))
                {
                    EngSetLastError(ERROR_WRITE_FAULT);
                    return 0;
                }
            }
            gspv.animationinfo = Animation;
            return (UINT_PTR)KEY_METRIC;
        }

        case SPI_GETFONTSMOOTHING:
            return SpiGetInt(pvParam, &gspv.bFontSmoothing, fl);

        case SPI_SETFONTSMOOTHING:
            gspv.bFontSmoothing = !!uiParam;
            if (fl & SPIF_UPDATEINIFILE)
            {
                SpiStoreSzInt(KEY_DESKTOP, VAL_FONTSMOOTHING, gspv.bFontSmoothing ? 2 : 0);
            }
            return (UINT_PTR)KEY_DESKTOP;

        case SPI_SETDRAGWIDTH:
            return SpiSetInt(&gspv.iDragWidth, uiParam, KEY_DESKTOP, VAL_DRAGWIDTH, fl);

        case SPI_SETDRAGHEIGHT:
            return SpiSetInt(&gspv.iDragHeight, uiParam, KEY_DESKTOP, VAL_DRAGHEIGHT, fl);

        case SPI_SETHANDHELD:
            return SpiSetBool(&gspv.bHandHeld, uiParam, KEY_DESKTOP, L"HandHeld", fl);

        case SPI_GETLOWPOWERTIMEOUT:
            return SpiGetInt(pvParam, &gspv.iLowPwrTimeout, fl);

        case SPI_GETPOWEROFFTIMEOUT:
            return SpiGetInt(pvParam, &gspv.iPwrOffTimeout, fl);

        case SPI_SETLOWPOWERTIMEOUT:
            return SpiSetInt(&gspv.iLowPwrTimeout, uiParam, KEY_DESKTOP, L"LowPowerTimeOut", fl);

        case SPI_SETPOWEROFFTIMEOUT:
            return SpiSetInt(&gspv.iPwrOffTimeout, uiParam, KEY_DESKTOP, L"PowerOffTimeOut", fl);

        case SPI_GETLOWPOWERACTIVE:
            return SpiGetInt(pvParam, &gspv.bLowPwrActive, fl);

        case SPI_GETPOWEROFFACTIVE:
            return SpiGetInt(pvParam, &gspv.bPwrOffActive, fl);

        case SPI_SETLOWPOWERACTIVE:
            return SpiSetBool(&gspv.bLowPwrActive, uiParam, KEY_DESKTOP, L"LowPowerActive", fl);

        case SPI_SETPOWEROFFACTIVE:
            return SpiSetBool(&gspv.bPwrOffActive, uiParam, KEY_DESKTOP, L"PowerOffActive", fl);

        case SPI_SETCURSORS:
            return (UINT_PTR)KEY_DESKTOP;

        case SPI_SETICONS:
            ERR("SPI_SETICONS is unimplemented\n");
            break;

        case SPI_GETDEFAULTINPUTLANG:
            if (!gspklBaseLayout)
                return FALSE;

            return SpiGet(pvParam, &gspklBaseLayout->hkl, sizeof(HKL), fl);

        case SPI_SETDEFAULTINPUTLANG:
        {
            HKL hkl;

            /* Note: SPIF_UPDATEINIFILE is not supported */
            if ((fl & SPIF_UPDATEINIFILE) || !SpiSet(&hkl, pvParam, sizeof(hkl), fl))
                return FALSE;

            return UserSetDefaultInputLang(hkl);
        }

        case SPI_SETLANGTOGGLE:
            gdwLayoutToggleKey = UserGetLanguageToggle(L"Layout Hotkey", 2);
            gdwLanguageToggleKey = UserGetLanguageToggle(L"Language Hotkey", 1);
            return gdwLanguageToggleKey;

        case SPI_GETWINDOWSEXTENSION:
            ERR("SPI_GETWINDOWSEXTENSION is unimplemented\n");
            break;

        case SPI_GETMOUSETRAILS:
            return SpiGetInt(pvParam, &gspv.iMouseTrails, fl);

        case SPI_SETMOUSETRAILS:
            return SpiSetInt(&gspv.iMouseTrails, uiParam, KEY_MOUSE, VAL_MOUSETRAILS, fl);

        case SPI_GETSNAPTODEFBUTTON:
            return SpiGetInt(pvParam, &gspv.bSnapToDefBtn, fl);

        case SPI_SETSNAPTODEFBUTTON:
            return SpiSetBool(&gspv.bSnapToDefBtn, uiParam, KEY_MOUSE, VAL_SNAPDEFBTN, fl);

        case SPI_GETMOUSEHOVERWIDTH:
            return SpiGetInt(pvParam, &gspv.iMouseHoverWidth, fl);

        case SPI_SETMOUSEHOVERWIDTH:
            return SpiSetInt(&gspv.iMouseHoverWidth, uiParam, KEY_MOUSE, VAL_HOVERWIDTH, fl);

        case SPI_GETMOUSEHOVERHEIGHT:
            return SpiGetInt(pvParam, &gspv.iMouseHoverHeight, fl);

        case SPI_SETMOUSEHOVERHEIGHT:
            return SpiSetInt(&gspv.iMouseHoverHeight, uiParam, KEY_MOUSE, VAL_HOVERHEIGHT, fl);

        case SPI_GETMOUSEHOVERTIME:
            return SpiGetInt(pvParam, &gspv.iMouseHoverTime, fl);

        case SPI_SETMOUSEHOVERTIME:
           /* See https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-systemparametersinfoa
            * copy text from it, if some agument why xp and 2003 behovir diffent
            * only if they do not have SP install
            * " Windows Server 2003 and Windows XP: The operating system does not
            *   enforce the use of USER_TIMER_MAXIMUM and USER_TIMER_MINIMUM until
            *   Windows Server 2003 SP1 and Windows XP SP2 "
            */
            return SpiSetInt(&gspv.iMouseHoverTime, uiParam, KEY_MOUSE, VAL_HOVERTIME, fl);

        case SPI_GETWHEELSCROLLLINES:
            return SpiGetInt(pvParam, &gspv.iWheelScrollLines, fl);

        case SPI_SETWHEELSCROLLLINES:
            return SpiSetInt(&gspv.iWheelScrollLines, uiParam, KEY_DESKTOP, VAL_SCRLLLINES, fl);

        case SPI_GETMENUSHOWDELAY:
            return SpiGetInt(pvParam, &gspv.dwMenuShowDelay, fl);

        case SPI_SETMENUSHOWDELAY:
            return SpiSetInt(&gspv.dwMenuShowDelay, uiParam, KEY_DESKTOP, L"MenuShowDelay", fl);

        case SPI_GETWHEELSCROLLCHARS:
            return SpiGetInt(pvParam, &gspv.uiWheelScrollChars, fl);

        case SPI_SETWHEELSCROLLCHARS:
            return SpiSetInt(&gspv.uiWheelScrollChars, uiParam, KEY_DESKTOP, VAL_SCRLLCHARS, fl);
        case SPI_GETSHOWIMEUI:
            return SpiGetInt(pvParam, &gspv.bShowImeUi, fl);

        case SPI_SETSHOWIMEUI:
            return SpiSetBool(&gspv.bShowImeUi, uiParam, KEY_DESKTOP, L"", fl);

        case SPI_GETMOUSESPEED:
            return SpiGetInt(pvParam, &gspv.iMouseSpeed, fl);

        case SPI_SETMOUSESPEED:
        {
            /* Allowed range is [1:20] */
            if ((INT_PTR)pvParam < 1 || (INT_PTR)pvParam > 20)
                return 0;

            /* Windows 11 serves this set like a read: read access is enough, on any window station */
            if (!SpiCallerMayRead(fl))
                return 0;

            gspv.iMouseSpeed = (INT)(INT_PTR)pvParam;
            if (fl & SPIF_UPDATEINIFILE)
                SpiStoreSzInt(KEY_MOUSE, VAL_SENSITIVITY, (INT)(INT_PTR)pvParam);
            return (UINT_PTR)KEY_MOUSE;
        }

        case SPI_GETSCREENSAVERRUNNING:
            return SpiGetInt(pvParam, &gspv.bScrSaverRunning, fl);

        case SPI_SETSCREENSAVERRUNNING:
            // FIXME: also return value?
            return SpiSetBool(&gspv.bScrSaverRunning, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETAUDIODESCRIPTION:
            return SpiGet(pvParam, &gspv.audiodescription, sizeof(AUDIODESCRIPTION), fl);

        case SPI_SETAUDIODESCRIPTION:
            ERR("SPI_SETAUDIODESCRIPTION is unimplemented\n");
            break;

        case SPI_GETSCREENSAVESECURE:
            return SpiGetInt(pvParam, &gspv.bScrSaverSecure, fl);

        case SPI_SETSCREENSAVESECURE:
            return SpiSetBool(&gspv.bScrSaverSecure, uiParam, KEY_DESKTOP, L"ScreenSaverIsSecure", fl);

        case SPI_GETACTIVEWINDOWTRACKING:
            return SpiGetUserPref(UPM_ACTIVEWINDOWTRACKING, pvParam, fl);

        case SPI_SETACTIVEWINDOWTRACKING:
            return SpiSetUserPref(UPM_ACTIVEWINDOWTRACKING, pvParam, fl);

        case SPI_GETMENUANIMATION:
            return SpiGetUserPref(UPM_MENUANIMATION, pvParam, fl);

        case SPI_SETMENUANIMATION:
            return SpiSetUserPref(UPM_MENUANIMATION, pvParam, fl);

        case SPI_GETCOMBOBOXANIMATION:
            return SpiGetUserPref(UPM_COMBOBOXANIMATION, pvParam, fl);

        case SPI_SETCOMBOBOXANIMATION:
            return SpiSetUserPref(UPM_COMBOBOXANIMATION, pvParam, fl);

        case SPI_GETLISTBOXSMOOTHSCROLLING:
            return SpiGetUserPref(UPM_LISTBOXSMOOTHSCROLLING, pvParam, fl);

        case SPI_SETLISTBOXSMOOTHSCROLLING:
            return SpiSetUserPref(UPM_LISTBOXSMOOTHSCROLLING, pvParam, fl);

        case SPI_GETGRADIENTCAPTIONS:
        {
            if (NtGdiGetDeviceCaps(ScreenDeviceContext, BITSPIXEL) <= 8)
            {
                INT iValue = 0;
                return SpiGetInt(pvParam, &iValue, fl);
            }
            else
            {
                return SpiGetUserPref(UPM_GRADIENTCAPTIONS, pvParam, fl);
            }
        }

        case SPI_SETGRADIENTCAPTIONS:
            return SpiSetUserPref(UPM_GRADIENTCAPTIONS, pvParam, fl);

        case SPI_GETKEYBOARDCUES:
            return SpiGetUserPref(UPM_KEYBOARDCUES, pvParam, fl);

        case SPI_SETKEYBOARDCUES:
            return SpiSetUserPref(UPM_KEYBOARDCUES, pvParam, fl);

        case SPI_GETACTIVEWNDTRKZORDER:
            return SpiGetUserPref(UPM_ACTIVEWNDTRKZORDER, pvParam, fl);

        case SPI_SETACTIVEWNDTRKZORDER:
            return SpiSetUserPref(UPM_ACTIVEWNDTRKZORDER, pvParam, fl);

        case SPI_GETHOTTRACKING:
            return SpiGetUserPref(UPM_HOTTRACKING, pvParam, fl);

        case SPI_SETHOTTRACKING:
            return SpiSetUserPref(UPM_HOTTRACKING, pvParam, fl);

        case SPI_GETMENUFADE:
            return SpiGetUserPref(UPM_MENUFADE, pvParam, fl);

        case SPI_SETMENUFADE:
            return SpiSetUserPref(UPM_MENUFADE, pvParam, fl);

        case SPI_GETSELECTIONFADE:
            return SpiGetUserPref(UPM_SELECTIONFADE, pvParam, fl);

        case SPI_SETSELECTIONFADE:
            return SpiSetUserPref(UPM_SELECTIONFADE, pvParam, fl);

        case SPI_GETTOOLTIPANIMATION:
            return SpiGetUserPref(UPM_TOOLTIPANIMATION, pvParam, fl);

        case SPI_SETTOOLTIPANIMATION:
            return SpiSetUserPref(UPM_TOOLTIPANIMATION, pvParam, fl);

        case SPI_GETTOOLTIPFADE:
            return SpiGetUserPref(UPM_TOOLTIPFADE, pvParam, fl);

        case SPI_SETTOOLTIPFADE:
            return SpiSetUserPref(UPM_TOOLTIPFADE, pvParam, fl);

        case SPI_GETCURSORSHADOW:
            return SpiGetUserPref(UPM_CURSORSHADOW, pvParam, fl);

        case SPI_SETCURSORSHADOW:
            gspv.bMouseCursorShadow = PtrToUlong(pvParam);
            return SpiSetUserPref(UPM_CURSORSHADOW, pvParam, fl);

        case SPI_GETUIEFFECTS:
            return SpiGetUserPref(UPM_UIEFFECTS, pvParam, fl);

        case SPI_SETUIEFFECTS:
            return SpiSetUserPref(UPM_UIEFFECTS, pvParam, fl);

        case SPI_GETMOUSESONAR:
            return SpiGetInt(pvParam, &gspv.bMouseSonar, fl);

        case SPI_SETMOUSESONAR:
            return SpiSetBool(&gspv.bMouseSonar, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETMOUSECLICKLOCK:
            return SpiGetUserPref(UPM_CLICKLOCK, pvParam, fl);

        case SPI_SETMOUSECLICKLOCK:
            gspv.bMouseClickLock = PtrToUlong(pvParam);
            return SpiSetUserPref(UPM_CLICKLOCK, pvParam, fl);

        case SPI_GETMOUSEVANISH:
            return SpiGetInt(pvParam, &gspv.bMouseVanish, fl);

        case SPI_SETMOUSEVANISH:
            return SpiSetBool(&gspv.bMouseVanish, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETFLATMENU:
            return SpiGetUserPref(UPM_FLATMENU, pvParam, fl);

        case SPI_SETFLATMENU:
            return SpiSetUserPref(UPM_FLATMENU, pvParam, fl);

        case SPI_GETDROPSHADOW:
            return SpiGetUserPref(UPM_DROPSHADOW, pvParam, fl);

        case SPI_SETDROPSHADOW:
            return SpiSetUserPref(UPM_DROPSHADOW, pvParam, fl);

        case SPI_GETBLOCKSENDINPUTRESETS:
            return SpiGetInt(pvParam, &gspv.bBlockSendInputResets, fl);

        case SPI_SETBLOCKSENDINPUTRESETS:
            return SpiSetBool(&gspv.bBlockSendInputResets, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETDISABLEOVERLAPPEDCONTENT:
            return SpiGetInt(pvParam, &gspv.bDisableOverlappedContent, fl);

        case SPI_SETDISABLEOVERLAPPEDCONTENT:
            return SpiSetBool(&gspv.bDisableOverlappedContent, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETCLIENTAREAANIMATION:
            return SpiGetUserPref64(UPM_CLIENTAREAANIMATION, pvParam, fl);

        case SPI_SETCLIENTAREAANIMATION:
            return SpiSetUserPref64(UPM_CLIENTAREAANIMATION, pvParam, fl);

        case SPI_GETCLEARTYPE:
            return SpiGetInt(pvParam, &gspv.bClearType, fl);

        case SPI_SETCLEARTYPE:
            return SpiSetBool(&gspv.bClearType, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETSPEECHRECOGNITION:
            return SpiGetInt(pvParam, &gspv.bSpeechRecognition, fl);

        case SPI_SETSPEECHRECOGNITION:
            return SpiSetBool(&gspv.bSpeechRecognition, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETFOREGROUNDLOCKTIMEOUT:
            return SpiGetInt(pvParam, &gspv.dwForegroundLockTimeout, fl);

        case SPI_SETFOREGROUNDLOCKTIMEOUT:
            return SpiSetInt(&gspv.dwForegroundLockTimeout, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETACTIVEWNDTRKTIMEOUT:
            return SpiGetInt(pvParam, &gspv.dwActiveTrackingTimeout, fl);

        case SPI_SETACTIVEWNDTRKTIMEOUT:
            return SpiSetInt(&gspv.dwActiveTrackingTimeout, uiParam, KEY_MOUSE, L"", fl);

        case SPI_GETFOREGROUNDFLASHCOUNT:
            return SpiGetInt(pvParam, &gspv.dwForegroundFlashCount, fl);

        case SPI_SETFOREGROUNDFLASHCOUNT:
            return SpiSetInt(&gspv.dwForegroundFlashCount, uiParam, KEY_MOUSE, L"", fl);

        /* Undocumented cursor-size query used by modern desktop applications. */
        case 0x2028:
        {
            INT size = UserGetSystemMetrics(SM_CXCURSOR);
            return SpiGetInt(pvParam, &size, fl);
        }

        case SPI_GETCARETTIMEOUT:
            return SpiGetInt(pvParam, &gspv.dwCaretTimeout, fl);

        case SPI_SETCARETTIMEOUT:
            return SpiSetDWord(&gspv.dwCaretTimeout, PtrToUlong(pvParam), KEY_DESKTOP, L"CaretTimeout", fl);

        case SPI_GETCARETWIDTH:
            return SpiGetInt(pvParam, &gspv.dwCaretWidth, fl);

        case SPI_SETCARETWIDTH:
            return SpiSetDWord(&gspv.dwCaretWidth, PtrToUlong(pvParam), KEY_DESKTOP, VAL_CARETWIDTH, fl);

        case SPI_GETMOUSECLICKLOCKTIME:
            return SpiGetInt(pvParam, &gspv.dwMouseClickLockTime, fl);

        case SPI_SETMOUSECLICKLOCKTIME:
            return SpiSetDWord(&gspv.dwMouseClickLockTime, uiParam, KEY_DESKTOP, VAL_CLICKLOCKTIME, fl);

        case SPI_GETFONTSMOOTHINGTYPE:
            return SpiGetInt(pvParam, &gspv.uiFontSmoothingType, fl);

        case SPI_SETFONTSMOOTHINGTYPE:
        {
            ULONG Type = PtrToUlong(pvParam);
            if (Type > (FE_FONTSMOOTHINGSTANDARD | FE_FONTSMOOTHINGCLEARTYPE))
            {
                if (SpiCallerMayWrite(fl))
                    EngSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            return SpiSetDWord(&gspv.uiFontSmoothingType, Type, KEY_DESKTOP, VAL_FONTSMOOTHINGTYPE, fl);
        }

        case SPI_GETFONTSMOOTHINGCONTRAST:
            return SpiGetInt(pvParam, &gspv.uiFontSmoothingContrast, fl);

        case SPI_SETFONTSMOOTHINGCONTRAST:
            return SpiSetDWord(&gspv.uiFontSmoothingContrast, PtrToUlong(pvParam), KEY_DESKTOP, VAL_FONTSMOOTHINGCONTRAST, fl);

        case SPI_GETFOCUSBORDERWIDTH:
            return SpiGetInt(pvParam, &gspv.uiFocusBorderWidth, fl);

        case SPI_SETFOCUSBORDERWIDTH:
            return SpiSetDWord(&gspv.uiFocusBorderWidth, uiParam, KEY_DESKTOP, L"FocusBorderWidth", fl);

        case SPI_GETFOCUSBORDERHEIGHT:
            return SpiGetInt(pvParam, &gspv.uiFocusBorderHeight, fl);

        case SPI_SETFOCUSBORDERHEIGHT:
            return SpiSetDWord(&gspv.uiFocusBorderHeight, uiParam, KEY_DESKTOP, L"FocusBorderHeight", fl);

        case SPI_GETFONTSMOOTHINGORIENTATION:
            return SpiGetInt(pvParam, &gspv.uiFontSmoothingOrientation, fl);

        case SPI_SETFONTSMOOTHINGORIENTATION:
        {
            ULONG Orientation = PtrToUlong(pvParam);
            if (Orientation > FE_FONTSMOOTHINGORIENTATIONRGB)
            {
                if (SpiCallerMayWrite(fl))
                    EngSetLastError(ERROR_INVALID_PARAMETER);
                return 0;
            }
            return SpiSetDWord(&gspv.uiFontSmoothingOrientation, Orientation, KEY_DESKTOP,
                               VAL_FONTSMOOTHINGORIENTATION, fl);
        }

        case SPI_GETWINARRANGING:
            return SpiGetInt(pvParam, &g_bWindowSnapEnabled, fl);
        case SPI_SETWINARRANGING:
            return SpiSetInt(&g_bWindowSnapEnabled, uiParam, KEY_DESKTOP, VAL_SNAP_ENABLED, fl);

        case SPI_GETDOCKMOVING:
            return SpiGetInt(pvParam, &gspv.bDockMoving, fl);
        case SPI_SETDOCKMOVING:
            return SpiSetInt(&gspv.bDockMoving, uiParam, KEY_DESKTOP, VAL_SNAP_DOCKMOVING, fl);

        case SPI_GETLNTMENUMETRICS:
        {
            LNTMENUMETRICS Metrics = gspv.lntmenu;

            Metrics.cbSize = sizeof(Metrics);
            return SpiGet(pvParam, &Metrics, sizeof(Metrics), fl);
        }

        case SPI_SETLNTMENUMETRICS:
            return SpiSetLntMenuMetrics(pvParam, fl);

        case SPI_GETLNTMENUGLASS:
            gspv.lntmenuglass.cbSize = sizeof(LNTMENUGLASS);
            return SpiGet(pvParam, &gspv.lntmenuglass, sizeof(LNTMENUGLASS), fl);

        case SPI_SETLNTMENUGLASS:
            return SpiSetLntMenuGlass(pvParam, fl);

        case SPI_GETLNTMENUARROW:
            gspv.lntmenuarrow.cbSize = sizeof(LNTMENUARROW);
            return SpiGet(pvParam, &gspv.lntmenuarrow, sizeof(LNTMENUARROW), fl);

        case SPI_SETLNTMENUARROW:
            return SpiSetLntMenuArrow(pvParam, fl);

        case SPI_GETLNTSCROLLMETRICS:
            gspv.lntscroll.cbSize = sizeof(LNTSCROLLMETRICS);
            return SpiGet(pvParam, &gspv.lntscroll, sizeof(LNTSCROLLMETRICS), fl);

        case SPI_SETLNTSCROLLMETRICS:
            return SpiSetLntScrollMetrics(pvParam, fl);

        case SPI_GETLNTWINDOWSHADOW:
            gspv.lntshadow.cbSize = sizeof(LNTWINDOWSHADOW);
            return SpiGet(pvParam, &gspv.lntshadow, sizeof(LNTWINDOWSHADOW), fl);

        case SPI_SETLNTWINDOWSHADOW:
            return SpiSetLntWindowShadow(pvParam, fl);

        /* The following are undocumented, but valid SPI values */
        case 0x1010:
        case 0x1011:
        case 0x1028:
        case 0x1029:
        case 0x102A:
        case 0x102B:
        case 0x102C:
        case 0x102D:
        case 0x102E:
        case 0x102F:
        case 0x1030:
        case 0x1031:
        case 0x1032:
        case 0x1033:
        case 0x1034:
        case 0x1035:
        case 0x1036:
        case 0x1037:
        case 0x1038:
        case 0x1039:
        case 0x103A:
        case 0x103B:
        case 0x103C:
        case 0x103D:
            ERR("Undocumented SPI value %x is unimplemented\n", uiAction);
            break;

        default:
            ERR("Invalid SPI value: %u\n", uiAction);
            EngSetLastError(ERROR_INVALID_PARAMETER);
            return 0;
    }

    return 0;
}

static BOOL
SpiGetSetProbeBuffer(UINT uiAction, UINT uiParam, PVOID pvParam)
{
    BOOL bToUser = TRUE;
    ULONG cbSize = 0;

    switch (uiAction)
    {
        case SPI_GETBEEP:
        case SPI_GETBORDER:
        case SPI_GETKEYBOARDSPEED:
        case SPI_GETSCREENSAVETIMEOUT:
        case SPI_GETSCREENSAVEACTIVE:
        case SPI_GETGRIDGRANULARITY:
        case SPI_GETKEYBOARDDELAY:
        case SPI_GETICONTITLEWRAP:
        case SPI_GETMENUDROPALIGNMENT:
        case SPI_GETFASTTASKSWITCH:
        case SPI_GETDRAGFULLWINDOWS:
        case SPI_GETSHOWSOUNDS:
        case SPI_GETKEYBOARDPREF:
        case SPI_GETSCREENREADER:
        case SPI_GETFONTSMOOTHING:
        case SPI_GETLOWPOWERTIMEOUT:
        case SPI_GETPOWEROFFTIMEOUT:
        case SPI_GETLOWPOWERACTIVE:
        case SPI_GETPOWEROFFACTIVE:
        case SPI_GETMOUSETRAILS:
        case SPI_GETSNAPTODEFBUTTON:
        case SPI_GETMOUSEHOVERWIDTH:
        case SPI_GETMOUSEHOVERHEIGHT:
        case SPI_GETMOUSEHOVERTIME:
        case SPI_GETWHEELSCROLLLINES:
        case SPI_GETMENUSHOWDELAY:
        case SPI_GETWHEELSCROLLCHARS:
        case SPI_GETSHOWIMEUI:
        case SPI_GETMOUSESPEED:
        case SPI_GETSCREENSAVERRUNNING:
        case SPI_GETSCREENSAVESECURE:
        case SPI_GETACTIVEWINDOWTRACKING:
        case SPI_GETMENUANIMATION:
        case SPI_GETCOMBOBOXANIMATION:
        case SPI_GETLISTBOXSMOOTHSCROLLING:
        case SPI_GETGRADIENTCAPTIONS:
        case SPI_GETKEYBOARDCUES:
        case SPI_GETACTIVEWNDTRKZORDER:
        case SPI_GETHOTTRACKING:
        case SPI_GETMENUFADE:
        case SPI_GETSELECTIONFADE:
        case SPI_GETTOOLTIPANIMATION:
        case SPI_GETTOOLTIPFADE:
        case SPI_GETCURSORSHADOW:
        case SPI_GETUIEFFECTS:
        case SPI_GETMOUSESONAR:
        case SPI_GETMOUSECLICKLOCK:
        case SPI_GETMOUSEVANISH:
        case SPI_GETFLATMENU:
        case SPI_GETDROPSHADOW:
        case SPI_GETBLOCKSENDINPUTRESETS:
        case SPI_GETDISABLEOVERLAPPEDCONTENT:
        case SPI_GETCLIENTAREAANIMATION:
        case SPI_GETCLEARTYPE:
        case SPI_GETSPEECHRECOGNITION:
        case SPI_GETFOREGROUNDLOCKTIMEOUT:
        case SPI_GETACTIVEWNDTRKTIMEOUT:
        case SPI_GETFOREGROUNDFLASHCOUNT:
        case SPI_GETCARETWIDTH:
        case SPI_GETCARETTIMEOUT:
        case 0x2028: /* Cursor size, DWORD output. */
        case SPI_GETMOUSECLICKLOCKTIME:
        case SPI_GETFONTSMOOTHINGTYPE:
        case SPI_GETFONTSMOOTHINGCONTRAST:
        case SPI_GETFOCUSBORDERWIDTH:
        case SPI_GETFOCUSBORDERHEIGHT:
        case SPI_GETFONTSMOOTHINGORIENTATION:
            cbSize = sizeof(INT);
            break;

        case SPI_ICONHORIZONTALSPACING:
        case SPI_ICONVERTICALSPACING:
            if (pvParam) cbSize = sizeof(INT);
            break;

        case SPI_GETMOUSE:
            cbSize = 3 * sizeof(INT);
            break;

        case SPI_GETICONTITLELOGFONT:
            cbSize = sizeof(LOGFONTW);
            break;

        case SPI_GETNONCLIENTMETRICS:
        {
            ULONG cbMetrics;

            _SEH2_TRY
            {
                ProbeForRead(pvParam, sizeof(cbMetrics), sizeof(UCHAR));
                cbMetrics = *(PULONG)pvParam;
                if (cbMetrics != sizeof(NONCLIENTMETRICSW) &&
                    cbMetrics != FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth))
                {
                    EngSetLastError(ERROR_INVALID_PARAMETER);
                    _SEH2_YIELD(return FALSE);
                }
                ProbeForWrite(pvParam, cbMetrics, sizeof(UCHAR));
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                _SEH2_YIELD(return FALSE);
            }
            _SEH2_END;

            return TRUE;
        }

        case SPI_GETMINIMIZEDMETRICS:
            cbSize = sizeof(MINIMIZEDMETRICS);
            break;

        case SPI_GETICONMETRICS:
            cbSize = sizeof(ICONMETRICSW);
            break;

        case SPI_GETWORKAREA:
            cbSize = sizeof(RECTL);
            break;

        case SPI_GETFILTERKEYS:
            cbSize = sizeof(FILTERKEYS);
            break;

        case SPI_GETTOGGLEKEYS:
            cbSize = sizeof(TOGGLEKEYS);
            break;

        case SPI_GETMOUSEKEYS:
            cbSize = sizeof(MOUSEKEYS);
            break;

        case SPI_GETSTICKYKEYS:
            cbSize = sizeof(STICKYKEYS);
            break;

        case SPI_GETACCESSTIMEOUT:
            cbSize = sizeof(ACCESSTIMEOUT);
            break;

        case SPI_GETSERIALKEYS:
            cbSize = sizeof(SERIALKEYS);
            break;

        case SPI_GETSOUNDSENTRY:
            cbSize = sizeof(SOUNDSENTRYW);
            break;

        case SPI_GETHIGHCONTRAST:
            cbSize = sizeof(HIGHCONTRASTW);
            break;

        case SPI_GETANIMATION:
            cbSize = sizeof(ANIMATIONINFO);
            break;

        case SPI_GETDEFAULTINPUTLANG:
            cbSize = sizeof(HKL);
            break;

        case SPI_GETAUDIODESCRIPTION:
            cbSize = sizeof(AUDIODESCRIPTION);
            break;

        case SPI_SETMOUSE:
            cbSize = 3 * sizeof(INT);
            bToUser = FALSE;
            break;

        case SPI_SETICONTITLELOGFONT:
            cbSize = sizeof(LOGFONTW);
            bToUser = FALSE;
            break;

        case SPI_SETNONCLIENTMETRICS:
            cbSize = sizeof(NONCLIENTMETRICSW);
            bToUser = FALSE;
            break;

        case SPI_SETMINIMIZEDMETRICS:
            cbSize = sizeof(MINIMIZEDMETRICS);
            bToUser = FALSE;
            break;

        case SPI_SETICONMETRICS:
            cbSize = sizeof(ICONMETRICSW);
            bToUser = FALSE;
            break;

        case SPI_SETWORKAREA:
            cbSize = sizeof(RECTL);
            bToUser = FALSE;
            break;

        case SPI_SETFILTERKEYS:
            cbSize = sizeof(FILTERKEYS);
            bToUser = FALSE;
            break;

        case SPI_SETTOGGLEKEYS:
            cbSize = sizeof(TOGGLEKEYS);
            bToUser = FALSE;
            break;

        case SPI_SETMOUSEKEYS:
            cbSize = sizeof(MOUSEKEYS);
            bToUser = FALSE;
            break;

        case SPI_SETSTICKYKEYS:
            cbSize = sizeof(STICKYKEYS);
            bToUser = FALSE;
            break;

        case SPI_SETACCESSTIMEOUT:
            cbSize = sizeof(ACCESSTIMEOUT);
            bToUser = FALSE;
            break;

        case SPI_SETSERIALKEYS:
            cbSize = sizeof(SERIALKEYS);
            bToUser = FALSE;
            break;

        case SPI_SETSOUNDSENTRY:
            cbSize = sizeof(SOUNDSENTRYW);
            bToUser = FALSE;
            break;

        case SPI_SETHIGHCONTRAST:
            cbSize = sizeof(HIGHCONTRASTW);
            bToUser = FALSE;
            break;

        case SPI_SETANIMATION:
            cbSize = sizeof(ANIMATIONINFO);
            bToUser = FALSE;
            break;

        case SPI_SETDEFAULTINPUTLANG:
            cbSize = sizeof(HKL);
            bToUser = FALSE;
            break;

        case SPI_SETMOUSESPEED:
            cbSize = sizeof(INT);
            bToUser = FALSE;
            break;

        case SPI_GETLNTMENUMETRICS:
            cbSize = sizeof(LNTMENUMETRICS);
            break;

        case SPI_SETLNTMENUMETRICS:
            cbSize = sizeof(LNTMENUMETRICS);
            bToUser = FALSE;
            break;

        case SPI_GETLNTMENUGLASS:
            cbSize = sizeof(LNTMENUGLASS);
            break;

        case SPI_SETLNTMENUGLASS:
            cbSize = sizeof(LNTMENUGLASS);
            bToUser = FALSE;
            break;

        case SPI_GETLNTMENUARROW:
            cbSize = sizeof(LNTMENUARROW);
            break;

        case SPI_SETLNTMENUARROW:
            cbSize = sizeof(LNTMENUARROW);
            bToUser = FALSE;
            break;

        case SPI_GETLNTSCROLLMETRICS:
            cbSize = sizeof(LNTSCROLLMETRICS);
            break;

        case SPI_SETLNTSCROLLMETRICS:
            cbSize = sizeof(LNTSCROLLMETRICS);
            bToUser = FALSE;
            break;

        case SPI_GETLNTWINDOWSHADOW:
            cbSize = sizeof(LNTWINDOWSHADOW);
            break;

        case SPI_SETLNTWINDOWSHADOW:
            cbSize = sizeof(LNTWINDOWSHADOW);
            bToUser = FALSE;
            break;
    }

    if (cbSize)
    {
        _SEH2_TRY
        {
            if (bToUser)
            {
                ProbeForWrite(pvParam, cbSize, sizeof(UCHAR));
            }
            else
            {
                ProbeForRead(pvParam, cbSize, sizeof(UCHAR));
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
    }

    return TRUE;
}

BOOL
FASTCALL
UserSystemParametersInfo(
    UINT uiAction,
    UINT uiParam,
    PVOID pvParam,
    UINT fWinIni)
{
    ULONG_PTR ulResult;
    PPROCESSINFO ppi = PsGetCurrentProcessWin32Process();

    ASSERT(ppi);

    if (!gbSpiInitialized)
    {
        KeRosDumpStackFrames(NULL, 20);
        //ASSERT(FALSE);
        return FALSE;
    }

    /* Get a pointer to the current Windowstation */
    if (!ppi->prpwinsta)
    {
        ERR("UserSystemParametersInfo called without active window station.\n");
        //ASSERT(FALSE);
        //return FALSE;
    }

    if ((fWinIni & SPIF_PROTECT) && !SpiGetSetProbeBuffer(uiAction, uiParam, pvParam))
    {
        EngSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    /* Do the actual operation */
    if (SpiIsSetAction(uiAction) && IntIsJobUiLimited(JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS))
    {
        EngSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    ulResult = SpiGetSet(uiAction, uiParam, pvParam, fWinIni);

    /* Did we change something? */
    if (ulResult > 1)
    {
        SpiFixupValues();

        /* Update system metrics */
        InitMetrics();

        /* Send notification to toplevel windows, if requested */
        if (fWinIni & SPIF_SENDCHANGE)
        {
            /* Send WM_SETTINGCHANGE to all toplevel windows */
            co_IntSendMessageTimeout(HWND_BROADCAST,
                                     WM_SETTINGCHANGE,
                                     (WPARAM)(uiAction == SPI_ROS_SETDESKWALLPAPERBITMAP ? SPI_SETDESKWALLPAPER : uiAction),
                                     (LPARAM)ulResult,
                                     SMTO_NORMAL,
                                     100,
                                     &ulResult);
        }
        ulResult = 1;
    }

    return ulResult;
}

BOOL
APIENTRY
NtUserSystemParametersInfo(
    UINT uiAction,
    UINT uiParam,
    PVOID pvParam,
    UINT fWinIni)
{
    BOOL bResult;

    TRACE("Enter NtUserSystemParametersInfo(%u)\n", uiAction);
    UserEnterExclusive();

    // FIXME: Get rid of the flags and only use this from um. kernel can access data directly.
    /* Set UM memory protection flag */
    fWinIni |= SPIF_PROTECT;

    /* Call internal function */
    bResult = UserSystemParametersInfo(uiAction, uiParam, pvParam, fWinIni);

    TRACE("Leave NtUserSystemParametersInfo, returning %d\n", bResult);
    UserLeave();

    return bResult;
}

/* EOF */
