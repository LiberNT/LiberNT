/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installed KDE themes: listing, global theme selection and the default selection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#include "lntthemep.h"

#include <regex>

#include <winreg.h>
#include <libernt/colorscheme.h>
#include <libernt/dwmframe.h>
#include <libernt/lntspi.h>
#include <libernt/undocuser.h>
#include <uxtheme.h>
#include <libernt/uxundoc.h>
#include <algorithm>
#include <cmath>

#include <set>

using namespace LntTheme;

namespace
{

class JsonReader
{
public:
    explicit JsonReader(const std::string &Data) : m_Data(Data), m_Pos(0)
    {
    }

    bool
    FindPluginName(std::string &Name)
    {
        std::string Key;

        if (!Enter('{'))
            return false;
        while (NextKey(Key))
        {
            if (Key == "KPlugin")
            {
                if (!Enter('{'))
                    return false;
                while (NextKey(Key))
                {
                    if (Key == "Name")
                        return ReadString(Name);
                    if (!SkipValue())
                        return false;
                }
                return false;
            }
            if (!SkipValue())
                return false;
        }
        return false;
    }

private:
    const std::string &m_Data;
    size_t m_Pos;

    void
    SkipSpace()
    {
        while (m_Pos < m_Data.size() && (m_Data[m_Pos] == ' ' || m_Data[m_Pos] == '\t' || m_Data[m_Pos] == '\r' ||
                                         m_Data[m_Pos] == '\n'))
            m_Pos++;
    }

    bool
    Enter(char Open)
    {
        SkipSpace();
        if (m_Pos >= m_Data.size() || m_Data[m_Pos] != Open)
            return false;
        m_Pos++;
        return true;
    }

    bool
    NextKey(std::string &Key)
    {
        SkipSpace();
        if (m_Pos < m_Data.size() && m_Data[m_Pos] == ',')
        {
            m_Pos++;
            SkipSpace();
        }
        if (m_Pos >= m_Data.size() || m_Data[m_Pos] != '"' || !ReadString(Key))
            return false;
        SkipSpace();
        if (m_Pos >= m_Data.size() || m_Data[m_Pos] != ':')
            return false;
        m_Pos++;
        return true;
    }

    static void
    AppendUtf8(std::string &Out, unsigned Code)
    {
        if (Code < 0x80)
            Out += (char)Code;
        else if (Code < 0x800)
        {
            Out += (char)(0xC0 | (Code >> 6));
            Out += (char)(0x80 | (Code & 0x3F));
        }
        else if (Code < 0x10000)
        {
            Out += (char)(0xE0 | (Code >> 12));
            Out += (char)(0x80 | ((Code >> 6) & 0x3F));
            Out += (char)(0x80 | (Code & 0x3F));
        }
        else
        {
            Out += (char)(0xF0 | (Code >> 18));
            Out += (char)(0x80 | ((Code >> 12) & 0x3F));
            Out += (char)(0x80 | ((Code >> 6) & 0x3F));
            Out += (char)(0x80 | (Code & 0x3F));
        }
    }

    bool
    ReadHex4(unsigned &Code)
    {
        Code = 0;
        if (m_Pos + 4 > m_Data.size())
            return false;
        for (int i = 0; i < 4; i++)
        {
            char c = m_Data[m_Pos++];

            Code <<= 4;
            if (c >= '0' && c <= '9')
                Code |= c - '0';
            else if (c >= 'a' && c <= 'f')
                Code |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                Code |= c - 'A' + 10;
            else
                return false;
        }
        return true;
    }

    bool
    ReadString(std::string &Out)
    {
        SkipSpace();
        Out.clear();
        if (m_Pos >= m_Data.size() || m_Data[m_Pos] != '"')
            return false;
        m_Pos++;
        while (m_Pos < m_Data.size())
        {
            char c = m_Data[m_Pos++];
            unsigned Code, Low;

            if (c == '"')
                return true;
            if (c != '\\')
            {
                Out += c;
                continue;
            }
            if (m_Pos >= m_Data.size())
                return false;
            c = m_Data[m_Pos++];
            switch (c)
            {
                case 'b': Out += '\b'; break;
                case 'f': Out += '\f'; break;
                case 'n': Out += '\n'; break;
                case 'r': Out += '\r'; break;
                case 't': Out += '\t'; break;
                case 'u':
                    if (!ReadHex4(Code))
                        return false;
                    if (Code >= 0xD800 && Code < 0xDC00 && m_Pos + 6 <= m_Data.size() && m_Data[m_Pos] == '\\' &&
                        m_Data[m_Pos + 1] == 'u')
                    {
                        m_Pos += 2;
                        if (!ReadHex4(Low) || Low < 0xDC00 || Low >= 0xE000)
                            return false;
                        Code = 0x10000 + ((Code - 0xD800) << 10) + (Low - 0xDC00);
                    }
                    AppendUtf8(Out, Code);
                    break;
                default: Out += c; break;
            }
        }
        return false;
    }

    bool
    SkipValue()
    {
        std::string Ignored;
        int Depth = 0;

        SkipSpace();
        if (m_Pos >= m_Data.size())
            return false;
        if (m_Data[m_Pos] == '"')
            return ReadString(Ignored);
        do
        {
            char c;

            if (m_Pos >= m_Data.size())
                return false;
            c = m_Data[m_Pos];
            if (c == '"')
            {
                if (!ReadString(Ignored))
                    return false;
                continue;
            }
            if (c == '{' || c == '[')
                Depth++;
            else if (c == '}' || c == ']')
            {
                if (Depth == 0)
                    return true;
                Depth--;
            }
            else if (c == ',' && Depth == 0)
                return true;
            m_Pos++;
        } while (Depth > 0 || (m_Pos < m_Data.size() && m_Data[m_Pos] != ',' && m_Data[m_Pos] != '}'));
        return true;
    }
};

std::wstring
PackageName(const std::wstring &Directory, const std::wstring &Fallback)
{
    std::string Data;
    Config Desktop;

    if (ReadWholeFile(Directory + L"\\metadata.json", Data))
    {
        std::string Name;

        if (JsonReader(Data).FindPluginName(Name) && !Name.empty())
            return Utf8ToWide(Name);
    }
    if (Desktop.LoadFile(Directory + L"\\metadata.desktop"))
    {
        std::string Name = Desktop.String("Desktop Entry", "Name", std::string());

        if (!Name.empty())
            return Utf8ToWide(Name);
    }
    return Fallback;
}

template <typename Callback>
void
ForEachEntry(const std::wstring &Relative, bool Directories, Callback Visit)
{
    std::set<std::wstring> Seen;

    for (const auto &Root : ThemeRoots())
    {
        WIN32_FIND_DATAW Data;
        HANDLE Find = FindFirstFileW((Root + L"\\" + Relative + L"\\*").c_str(), &Data);

        if (Find == INVALID_HANDLE_VALUE)
            continue;
        do
        {
            bool IsDirectory = (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            std::wstring Name = Data.cFileName;

            if (Name == L"." || Name == L".." || IsDirectory != Directories || !Seen.insert(Name).second)
                continue;
            Visit(Root + L"\\" + Relative + L"\\" + Name, Name);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
}

bool
FindPackage(const std::wstring &Relative, std::wstring &Path)
{
    for (const auto &Root : ThemeRoots())
    {
        DWORD Attributes;

        Path = Root + L"\\" + Relative;
        Attributes = GetFileAttributesW(Path.c_str());
        if (Attributes != INVALID_FILE_ATTRIBUTES)
            return true;
    }
    return false;
}

LSTATUS
WriteSelection(HKEY Key, PCWSTR Value, const std::wstring &Name)
{
    if (Name.empty())
    {
        LSTATUS Status = RegDeleteValueW(Key, Value);

        return Status == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Status;
    }
    return RegSetValueExW(Key, Value, 0, REG_SZ, (const BYTE *)Name.c_str(),
                          (DWORD)((Name.size() + 1) * sizeof(WCHAR)));
}

const PCWSTR SystemColorNames[COLOR_MENUBAR + 1] = {
    L"Scrollbar",      L"Background",      L"ActiveTitle",       L"InactiveTitle",       L"Menu",
    L"Window",         L"WindowFrame",     L"MenuText",          L"WindowText",          L"TitleText",
    L"ActiveBorder",   L"InactiveBorder",  L"AppWorkspace",      L"Hilight",             L"HilightText",
    L"ButtonFace",     L"ButtonShadow",    L"GrayText",          L"ButtonText",          L"InactiveTitleText",
    L"ButtonHilight",  L"ButtonDkShadow",  L"ButtonLight",       L"InfoText",            L"InfoWindow",
    L"ButtonAlternateFace", L"HotTrackingColor", L"GradientActiveTitle", L"GradientInactiveTitle",
    L"MenuHilight",    L"MenuBar"
};

static void
ReadSystemColorTable(BOOL Defaults, COLORREF *Colors)
{
    UserGetSysColorTable(Defaults, COLOR_MENUBAR + 1, Colors);
}

void
SetSystemColors(const COLORREF *Colors, const COLORREF *Defaults)
{
    INT Elements[COLOR_MENUBAR + 1];
    COLORREF Current[COLOR_MENUBAR + 1];
    HKEY Key;

    for (INT i = 0; i <= COLOR_MENUBAR; i++)
        Elements[i] = i;
    ReadSystemColorTable(TRUE, Current);
    if (memcmp(Current, Defaults, sizeof(Current)))
        UserSetSysColorTable(TRUE, COLOR_MENUBAR + 1, Elements, Defaults);
    ReadSystemColorTable(FALSE, Current);
    if (!memcmp(Current, Colors, sizeof(Current)))
        return;
    UserSetSysColorTable(FALSE, COLOR_MENUBAR + 1, Elements, Colors);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Colors", 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) !=
        ERROR_SUCCESS)
        return;
    for (INT i = 0; i <= COLOR_MENUBAR; i++)
    {
        WCHAR Text[16];
        INT Length = wsprintfW(Text, L"%u %u %u", GetRValue(Colors[i]), GetGValue(Colors[i]), GetBValue(Colors[i]));

        RegSetValueExW(Key, SystemColorNames[i], 0, REG_SZ, (const BYTE *)Text, (Length + 1) * sizeof(WCHAR));
    }
    RegCloseKey(Key);
}

const struct
{
    PCWSTR Key;
    PCWSTR Value;
} ModeValues[] = { { REACTOS_PERSONALIZE_KEY, L"AppsUseLightTheme" },
                   { REACTOS_PERSONALIZE_KEY, L"SystemUsesLightTheme" },
                   { REACTOS_DWM_SETTINGS_KEY, REACTOS_DWM_COLOR_SCHEME } };
const INT ModeValueCount = ARRAYSIZE(ModeValues);

void
UpdateSystemColors(HKEY Key)
{
    COLORREF Saved[COLOR_MENUBAR + 1], SavedDefaults[COLOR_MENUBAR + 1];
    DWORD Size = sizeof(Saved), Type = 0;
    bool HasSaved = RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDCOLORS, NULL, &Type, (LPBYTE)Saved, &Size) ==
                        ERROR_SUCCESS &&
                    Type == REG_BINARY && Size == sizeof(Saved);
    bool HasSavedDefaults;

    Size = sizeof(SavedDefaults);
    Type = 0;
    HasSavedDefaults = RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDDEFAULTCOLORS, NULL, &Type, (LPBYTE)SavedDefaults,
                                        &Size) == ERROR_SUCCESS &&
                       Type == REG_BINARY && Size == sizeof(SavedDefaults);
    HLNTCOLORS Scheme = NULL;
    COLORREF Colors[COLOR_MENUBAR + 1];

    if (LntThemeLoadActiveColorScheme(&Scheme) == S_OK && LntThemeGetSysColors(Scheme, Colors, COLOR_MENUBAR + 1) == S_OK)
    {
        DWORD Mode = Luma(SchemeColor(Scheme, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal)) < 0.5
                         ? DWM_COLOR_SCHEME_DARK
                         : DWM_COLOR_SCHEME_LIGHT;

        if (!HasSaved)
        {
            DWORD SavedMode[ModeValueCount * 2];

            for (INT i = 0; i < ModeValueCount; i++)
                SavedMode[2 * i] = DwmSettingsQueryDword(ModeValues[i].Key, ModeValues[i].Value, &SavedMode[2 * i + 1]);
            ReadSystemColorTable(FALSE, Saved);
            ReadSystemColorTable(TRUE, SavedDefaults);
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDCOLORS, 0, REG_BINARY, (const BYTE *)Saved, sizeof(Saved));
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDDEFAULTCOLORS, 0, REG_BINARY, (const BYTE *)SavedDefaults,
                           sizeof(SavedDefaults));
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDMODE, 0, REG_BINARY, (const BYTE *)SavedMode, sizeof(SavedMode));
        }
        SetSystemColors(Colors, Colors);
        DwmSettingsWriteColorScheme(Mode);
    }
    else if (HasSaved)
    {
        DWORD SavedMode[ModeValueCount * 2], ModeSize = sizeof(SavedMode), ModeType = 0;

        SetSystemColors(Saved, HasSavedDefaults ? SavedDefaults : Saved);
        if (RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDMODE, NULL, &ModeType, (LPBYTE)SavedMode, &ModeSize) ==
                ERROR_SUCCESS &&
            ModeType == REG_BINARY && ModeSize == sizeof(SavedMode))
        {
            for (INT i = 0; i < ModeValueCount; i++)
            {
                HKEY ModeKey;

                if (RegCreateKeyExW(HKEY_CURRENT_USER, ModeValues[i].Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &ModeKey,
                                    NULL) != ERROR_SUCCESS)
                    continue;
                if (SavedMode[2 * i])
                    RegSetValueExW(ModeKey, ModeValues[i].Value, 0, REG_DWORD, (const BYTE *)&SavedMode[2 * i + 1],
                                   sizeof(DWORD));
                else
                    RegDeleteValueW(ModeKey, ModeValues[i].Value);
                RegCloseKey(ModeKey);
            }
        }
        RegDeleteValueW(Key, LNT_THEME_VALUE_SAVEDCOLORS);
        RegDeleteValueW(Key, LNT_THEME_VALUE_SAVEDDEFAULTCOLORS);
        RegDeleteValueW(Key, LNT_THEME_VALUE_SAVEDMODE);
    }
    LntThemeCloseColorScheme(Scheme);
}

struct SavedFonts
{
    NONCLIENTMETRICSW Metrics;
    LOGFONTW IconTitle;
};

int CALLBACK
FoundFamily(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM Param)
{
    *(bool *)Param = true;
    return 0;
}

bool
FamilyInstalled(const std::wstring &Family)
{
    LOGFONTW Query = {};
    bool Found = false;
    HDC Dc;

    if (Family.empty() || Family.size() >= LF_FACESIZE || !(Dc = GetDC(NULL)))
        return false;
    Query.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(Query.lfFaceName, Family.c_str(), LF_FACESIZE);
    EnumFontFamiliesExW(Dc, &Query, FoundFamily, (LPARAM)&Found, 0);
    ReleaseDC(NULL, Dc);
    return Found;
}

LONG
QtWeight(int Weight)
{
    static const struct
    {
        int Qt5;
        LONG Css;
    } Weights[] = { { 0, 100 }, { 12, 200 }, { 25, 300 }, { 50, 400 }, { 57, 500 },
                    { 63, 600 }, { 75, 700 }, { 81, 800 }, { 87, 900 } };
    LONG Result = 400;

    if (Weight >= 100)
        return Weight;
    for (const auto &Entry : Weights)
    {
        if (Weight >= Entry.Qt5)
            Result = Entry.Css;
    }
    return Result;
}

bool
KdeFont(const std::wstring &Text, LOGFONTW &Font)
{
    std::vector<std::wstring> Fields;
    size_t Start = 0, Comma;
    double Points;
    HDC Dc;
    int Dpi;

    do
    {
        Comma = Text.find(L',', Start);
        Fields.push_back(Text.substr(Start, Comma == std::wstring::npos ? std::wstring::npos : Comma - Start));
        Start = Comma + 1;
    } while (Comma != std::wstring::npos);
    if (Fields.size() < 2 || !FamilyInstalled(Fields[0]) || (Points = _wtof(Fields[1].c_str())) <= 0.0)
        return false;
    Dc = GetDC(NULL);
    Dpi = Dc ? GetDeviceCaps(Dc, LOGPIXELSY) : 96;
    if (Dc)
        ReleaseDC(NULL, Dc);
    Font = {};
    Font.lfHeight = -(LONG)(Points * Dpi / 72.0 + 0.5);
    Font.lfWeight = Fields.size() > 4 ? QtWeight(_wtoi(Fields[4].c_str())) : FW_NORMAL;
    Font.lfItalic = Fields.size() > 5 && _wtoi(Fields[5].c_str()) != 0;
    Font.lfUnderline = Fields.size() > 6 && _wtoi(Fields[6].c_str()) != 0;
    Font.lfStrikeOut = Fields.size() > 7 && _wtoi(Fields[7].c_str()) != 0;
    Font.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(Font.lfFaceName, Fields[0].c_str(), LF_FACESIZE);
    return true;
}

/* SPI_GETNONCLIENTMETRICS reports the width that follows from the caption height, not the stored one */
void
KeepStoredCaptionWidth(NONCLIENTMETRICSW &Metrics)
{
    WCHAR Text[32];
    DWORD Size = sizeof(Text);
    LONG Width;

    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"CaptionWidth", RRF_RT_REG_SZ, NULL,
                     Text, &Size) != ERROR_SUCCESS ||
        (Width = _wtol(Text)) == 0)
    {
        return;
    }
    if (Width < 0)
    {
        HDC Dc = GetDC(NULL);

        Width = MulDiv(-Width, Dc ? GetDeviceCaps(Dc, LOGPIXELSX) : 96, 1440);
        if (Dc)
            ReleaseDC(NULL, Dc);
    }
    Metrics.iCaptionWidth = Width;
}

void
SetSystemFonts(const SavedFonts &Fonts, UINT &Changed)
{
    NONCLIENTMETRICSW Metrics = Fonts.Metrics, Current = { sizeof(Current) };
    LOGFONTW IconTitle = Fonts.IconTitle, CurrentIcon;

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Current), &Current, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(CurrentIcon), &CurrentIcon, 0);
    Metrics.cbSize = sizeof(Metrics);
    if (memcmp(&Metrics, &Current, sizeof(Metrics)))
    {
        KeepStoredCaptionWidth(Metrics);
        SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, SPIF_UPDATEINIFILE);
        Changed |= 1;
    }
    if (memcmp(&IconTitle, &CurrentIcon, sizeof(IconTitle)))
    {
        SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(IconTitle), &IconTitle, SPIF_UPDATEINIFILE);
        Changed |= 2;
    }
}

bool
DecorationCaptionHeight(const LOGFONTW &TitleFont, int &CaptionHeight)
{
    HLNTWIDGETSTYLE Style = NULL;
    LNT_CAPTION_METRICS Metrics;
    LOGFONTW Logical = TitleFont;
    TEXTMETRICW Text;
    HFONT Font, Old;
    HDC Dc;
    int Dpi, FontHeight, Title;
    bool Found;

    if (LntThemeOpenActiveWidgetStyle(&Style) != S_OK)
        return false;
    Dc = GetDC(NULL);
    Dpi = Dc ? GetDeviceCaps(Dc, LOGPIXELSY) : 96;
    Logical.lfHeight = MulDiv(TitleFont.lfHeight, 96, Dpi);
    Found = LntThemeGetWidgetCaptionMetrics(Style, &Logical, Dpi, &Metrics) == S_OK;
    LntThemeCloseWidgetStyle(Style);
    if (!Found || !Dc || !(Font = CreateFontIndirectW(&TitleFont)))
    {
        if (Dc)
            ReleaseDC(NULL, Dc);
        return false;
    }
    Old = (HFONT)SelectObject(Dc, Font);
    GetTextMetricsW(Dc, &Text);
    SelectObject(Dc, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Dc);
    FontHeight = Text.tmAscent + Text.tmDescent;
    Title = Metrics.TopMargin + (FontHeight > Metrics.ButtonSize ? FontHeight : Metrics.ButtonSize) + Metrics.BottomMargin;
    CaptionHeight = Metrics.Border == 0 ? Title - GetSystemMetrics(SM_CYBORDER)
                                        : Title - GetSystemMetrics(SM_CYFRAME) - GetSystemMetrics(SM_CXPADDEDBORDER) -
                                              GetSystemMetrics(SM_CYBORDER);
    return CaptionHeight > 0;
}

void
UpdateSystemFonts(HKEY Key, UINT &Changed)
{
    SavedFonts Saved = {}, Current = {};
    DWORD Size = sizeof(Saved), Type = 0;
    bool HasSaved = RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDFONTS, NULL, &Type, (LPBYTE)&Saved, &Size) ==
                        ERROR_SUCCESS &&
                    Type == REG_BINARY && Size == sizeof(Saved);
    WCHAR Text[256];
    LOGFONTW Font;
    bool HasFont, HasCaption, HasScroll = false;
    int CaptionHeight = 0, ScrollWidth = 0;
    HLNTWIDGETS Widgets = NULL;

    Size = sizeof(Text);
    HasFont = RegGetValueW(Key, NULL, LNT_THEME_VALUE_FONT, RRF_RT_REG_SZ, NULL, Text, &Size) == ERROR_SUCCESS &&
              KdeFont(Text, Font);
    Current.Metrics.cbSize = sizeof(Current.Metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Current.Metrics), &Current.Metrics, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(Current.IconTitle), &Current.IconTitle, 0);
    HasCaption = DecorationCaptionHeight(HasFont ? Font : (HasSaved ? Saved.Metrics.lfCaptionFont : Current.Metrics.lfCaptionFont),
                                         CaptionHeight);
    if (LntThemeOpenActiveWidgets(&Widgets) == S_OK)
    {
        HDC Dc = GetDC(NULL);

        HasScroll = KvantumGeneralInt(Widgets, "scroll_width", ScrollWidth) && ScrollWidth > 0;
        ScrollWidth = MulDiv(ScrollWidth, Dc ? GetDeviceCaps(Dc, LOGPIXELSY) : 96, 96);
        if (Dc)
            ReleaseDC(NULL, Dc);
        LntThemeCloseWidgets(Widgets);
    }
    if (HasFont || HasCaption || HasScroll)
    {
        if (!HasSaved)
        {
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDFONTS, 0, REG_BINARY, (const BYTE *)&Current, sizeof(Current));
            Saved = Current;
        }
        if (HasFont)
        {
            Current.Metrics.lfCaptionFont = Font;
            Current.Metrics.lfSmCaptionFont = Font;
            Current.Metrics.lfMenuFont = Font;
            Current.Metrics.lfStatusFont = Font;
            Current.Metrics.lfMessageFont = Font;
            Current.IconTitle = Font;
        }
        else
        {
            Current.Metrics.lfCaptionFont = Saved.Metrics.lfCaptionFont;
            Current.Metrics.lfSmCaptionFont = Saved.Metrics.lfSmCaptionFont;
            Current.Metrics.lfMenuFont = Saved.Metrics.lfMenuFont;
            Current.Metrics.lfStatusFont = Saved.Metrics.lfStatusFont;
            Current.Metrics.lfMessageFont = Saved.Metrics.lfMessageFont;
            Current.IconTitle = Saved.IconTitle;
        }
        Current.Metrics.iCaptionHeight = HasCaption ? CaptionHeight : Saved.Metrics.iCaptionHeight;
        Current.Metrics.iScrollWidth = HasScroll ? ScrollWidth : Saved.Metrics.iScrollWidth;
        Current.Metrics.iScrollHeight = HasScroll ? ScrollWidth : Saved.Metrics.iScrollHeight;
        SetSystemFonts(Current, Changed);
    }
    else if (HasSaved)
    {
        SetSystemFonts(Saved, Changed);
        RegDeleteValueW(Key, LNT_THEME_VALUE_SAVEDFONTS);
    }
}

void
PublishMenuGlass(VOID)
{
    static const WCHAR Image[] = L"dialogs/background";
    LNTMENUGLASS *Glass = (LNTMENUGLASS *)calloc(1, sizeof(LNTMENUGLASS));
    MONITORINFO Monitor = { sizeof(Monitor) };
    POINT Origin = { 0, 0 };
    HLNTSTYLE Style = NULL;
    HBITMAP Frame = NULL;
    BITMAP Bitmap;
    ULONG Blur = 0, Saturation = 0, Alpha = 0, Pixel = 0;
    std::vector<RECT> Cells;
    std::vector<ULONG> Luma;
    COLORREF Tint;

    if (!Glass)
        return;
    Glass->cbSize = sizeof(*Glass);
    if (LntThemeOpenActiveStyle(LNT_STYLE_TRANSLUCENT, &Style) == S_OK && Style &&
        LntThemeGetStyleBlurBehind(Style) == S_OK && LntThemeGetStyleGlass(Style, Image, &Blur, &Saturation) == S_OK &&
        LntThemeGetAdaptiveGlass(Style, Image, 0, &Tint, &Alpha) == S_OK &&
        SUCCEEDED(LntThemeRenderFrame(Style, Image, NULL, LNT_FRAME_BORDER_ALL, 64, 64, 96, LntColorSetWindow,
                                      LntSvgStatusNormal, &Frame)) && Frame &&
        GetObjectW(Frame, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap) && Bitmap.bmBits && Bitmap.bmBitsPixel == 32 &&
        GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &Monitor))
    {
        Pixel = ((const ULONG *)Bitmap.bmBits)[(SIZE_T)(Bitmap.bmHeight / 2) * (Bitmap.bmWidthBytes / 4) + Bitmap.bmWidth / 2];
        Alpha = Pixel >> 24;
    }
    if (Alpha != 0 && Alpha != 255)
    {
        Glass->ulGlass = DWM_BACKDROP_GLASS(Blur, Saturation);
        Glass->crKey = RGB((std::min)(255ul, (((Pixel >> 16) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                           (std::min)(255ul, (((Pixel >> 8) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                           (std::min)(255ul, ((Pixel & 0xFFu) * 255u + Alpha / 2) / Alpha));
        Glass->ulWindowLuma = GetRValue(Glass->crKey) * 299 + GetGValue(Glass->crKey) * 587 + GetBValue(Glass->crKey) * 114 <
                                      128000 ? 170 : 950;
        Glass->rcGrid = Monitor.rcMonitor;
        for (UINT Level = 0; Level < LNT_GLASS_LEVELS; Level++)
        {
            LntThemeGetAdaptiveGlass(Style, Image, Level * (LNT_GLASS_LUMA_MAX / (LNT_GLASS_LEVELS - 1)),
                                     &Glass->crTint[Level], &Alpha);
            Glass->bAlpha[Level] = (BYTE)(std::min)(255ul, Alpha);
        }
        for (UINT Row = 0; Row < LNT_GLASS_GRID_ROWS; Row++)
        {
            for (UINT Column = 0; Column < LNT_GLASS_GRID_COLUMNS; Column++)
            {
                RECT Cell;

                Cell.left = Monitor.rcMonitor.left + MulDiv(Monitor.rcMonitor.right - Monitor.rcMonitor.left, Column,
                                                            LNT_GLASS_GRID_COLUMNS);
                Cell.right = Monitor.rcMonitor.left + MulDiv(Monitor.rcMonitor.right - Monitor.rcMonitor.left, Column + 1,
                                                             LNT_GLASS_GRID_COLUMNS);
                Cell.top = Monitor.rcMonitor.top + MulDiv(Monitor.rcMonitor.bottom - Monitor.rcMonitor.top, Row,
                                                          LNT_GLASS_GRID_ROWS);
                Cell.bottom = Monitor.rcMonitor.top + MulDiv(Monitor.rcMonitor.bottom - Monitor.rcMonitor.top, Row + 1,
                                                             LNT_GLASS_GRID_ROWS);
                Cells.push_back(Cell);
            }
        }
        WallpaperLumaCells(Style, &Monitor.rcMonitor, Cells, Luma);
        for (size_t Index = 0; Index < Luma.size(); Index++)
            Glass->bLuma[Index / LNT_GLASS_GRID_COLUMNS][Index % LNT_GLASS_GRID_COLUMNS] =
                (BYTE)((std::min)((ULONG)LNT_GLASS_LUMA_MAX, Luma[Index]) / 4);
    }
    if (Frame)
        DeleteObject(Frame);
    if (Style)
        LntThemeCloseStyle(Style);
    SystemParametersInfoW(SPI_SETLNTMENUGLASS, 0, Glass, 0);
    free(Glass);
}

void
PublishScrollMetrics(VOID)
{
    LNTSCROLLMETRICS Metrics = { sizeof(Metrics) };
    HLNTWIDGETS Widgets = NULL;
    bool Arrows = true;
    int MinThumb = 0;

    if (LntThemeOpenActiveWidgets(&Widgets) == S_OK)
    {
        if (KvantumGeneralBool(Widgets, "scroll_arrows", Arrows))
            Metrics.bNoArrows = !Arrows;
        if (KvantumGeneralInt(Widgets, "scroll_min_extent", MinThumb))
            Metrics.iMinThumb = (std::min)(LNT_SCROLL_THUMB_MAX, (std::max)(0, MinThumb));
        LntThemeCloseWidgets(Widgets);
    }
    SystemParametersInfoW(SPI_SETLNTSCROLLMETRICS, 0, &Metrics, 0);
}

static void
RenderMenuArrow(HLNTWIDGETS Widgets, PCWSTR State, INT Size, UINT Dpi, ULONG *Target)
{
    HBITMAP Bitmap = NULL;
    DIBSECTION Section;

    if (SUCCEEDED(LntThemeRenderWidget(Widgets, L"IndicatorArrow", State, 0, Size, Size, Dpi, &Bitmap)) && Bitmap &&
        GetObjectW(Bitmap, sizeof(Section), &Section) == sizeof(Section) && Section.dsBm.bmBits &&
        Section.dsBm.bmBitsPixel == 32 && Section.dsBm.bmWidth == Size && Section.dsBm.bmHeight == Size)
    {
        for (INT Row = 0; Row < Size; Row++)
        {
            INT Source = Section.dsBmih.biHeight < 0 ? Row : Size - 1 - Row;

            CopyMemory(Target + Row * Size, (const BYTE *)Section.dsBm.bmBits + Source * Section.dsBm.bmWidthBytes,
                       Size * sizeof(ULONG));
        }
    }
    if (Bitmap)
        DeleteObject(Bitmap);
}

static void
PublishMenuArrow(HLNTWIDGETS Widgets)
{
    LNTMENUARROW *Arrow = (LNTMENUARROW *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(LNTMENUARROW));
    UINT Dpi = GetDpiForSystem();
    int Size = 0;

    if (!Arrow)
        return;
    Arrow->cbSize = sizeof(*Arrow);
    if (Widgets && KvantumHasSection(Widgets, L"IndicatorArrow") &&
        KvantumSectionInt(Widgets, "IndicatorArrow", "indicator.size", Size) && Size > 0)
    {
        Arrow->iSize = (std::min)(LNT_MENU_ARROW_MAX, MulDiv(Size, (int)Dpi, 96));
        RenderMenuArrow(Widgets, L"right-normal", Arrow->iSize, Dpi, Arrow->ulNormal);
        RenderMenuArrow(Widgets, L"right-disabled", Arrow->iSize, Dpi, Arrow->ulDisabled);
    }
    SystemParametersInfoW(SPI_SETLNTMENUARROW, 0, Arrow, 0);
    HeapFree(GetProcessHeap(), 0, Arrow);
}

void
PublishMenuMetrics(VOID)
{
    LNTMENUMETRICS Metrics = { sizeof(Metrics) };
    HLNTWIDGETS Widgets = NULL;
    HLNTCOLORS Colors = NULL;
    INT *Values = &Metrics.iItemHeight;

    if (LntThemeOpenActiveWidgets(&Widgets) == S_OK)
    {
        if (KvantumSectionInt(Widgets, "MenuItem", "min_height", Metrics.iItemHeight) && Metrics.iItemHeight > 0)
        {
            KvantumSectionInt(Widgets, "MenuItem", "text.margin.left", Metrics.iItemPadding);
            KvantumSectionInt(Widgets, "LiberNT:Menu", "icon-gap", Metrics.iIconGap);
            KvantumSectionInt(Widgets, "Menu", "frame.top", Metrics.iPadding);
            KvantumGeneralInt(Widgets, "menu_separator_height", Metrics.iSeparatorHeight);
            KvantumSectionInt(Widgets, "MenuItem", "min_width", Metrics.iMinWidth);
            KvantumGeneralInt(Widgets, "menu_blur_radius", Metrics.iRadius);
            KvantumSectionInt(Widgets, "LiberNT:Menu", "item-radius", Metrics.iItemRadius);
            KvantumSectionInt(Widgets, "LiberNT:Menu", "item-tint", Metrics.iItemTint);
            if (LntThemeLoadActiveColorScheme(&Colors) == S_OK)
            {
                Metrics.ulBorder = Colors->MenuBorder;
                Metrics.ulSeparator = Colors->MenuSeparator;
                Metrics.ulShortcut = Colors->MenuShortcut;
                Metrics.ulIcon = Colors->MenuIcon;
                LntThemeCloseColorScheme(Colors);
            }
        }
        PublishMenuArrow(Widgets);
        LntThemeCloseWidgets(Widgets);
    }
    else
        PublishMenuArrow(NULL);
    for (UINT Index = 0; Index < (FIELD_OFFSET(LNTMENUMETRICS, ulBorder) - FIELD_OFFSET(LNTMENUMETRICS, iItemHeight)) / sizeof(INT); Index++)
        Values[Index] = (std::min)(LNT_MENU_METRIC_MAX, (std::max)(0, Values[Index]));
    if (Metrics.iItemHeight == 0)
        ZeroMemory(Values, sizeof(Metrics) - FIELD_OFFSET(LNTMENUMETRICS, iItemHeight));
    SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0);
    PublishMenuGlass();
}

void
PublishMenuTransition(HWND Desktop, Config &Settings)
{
    double Scale = Settings.Number("LiberNT:Animation", "menu-open-scale", 0.0);
    double Duration = Settings.Number("LiberNT:Animation", "menu-open-duration", 0.0);
    double Offset = Settings.Number("LiberNT:Animation", "menu-open-offset", 0.0), Point[4] = {};
    std::string Curve = Settings.String("LiberNT:Animation", "menu-open-curve", std::string());

    if (!(Scale > 0.0 && Scale <= 1.0 && Duration >= DWM_TRANSITION_UNIT_MS && Duration <= 255.0 * DWM_TRANSITION_UNIT_MS &&
          Offset >= -128.0 && Offset <= 127.0) ||
        sscanf(Curve.c_str(), "%lf,%lf,%lf,%lf", &Point[0], &Point[1], &Point[2], &Point[3]) != 4)
    {
        RemovePropW(Desktop, DWM_PROP_MENU_TRANSITION);
        RemovePropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE);
        return;
    }
    for (double &Value : Point)
        Value = (std::min)(1.0, (std::max)(0.0, Value));
    SetPropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE,
             (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(lround(Point[0] * 255.0), lround(Point[1] * 255.0),
                                                     lround(Point[2] * 255.0), lround(Point[3] * 255.0)));
    SetPropW(Desktop, DWM_PROP_MENU_TRANSITION,
             (HANDLE)(ULONG_PTR)DWM_MENU_TRANSITION_PACK(lround(Scale * 1000.0), lround(Duration), lround(Offset)));
}

static void
PublishWindowTransition(HWND Desktop, Config &Settings, const char *Prefix, PCWSTR Prop, PCWSTR CurveProp)
{
    std::string Base(Prefix), Curve = Settings.String("LiberNT:Animation", Base + "-curve", std::string());
    double Scale = Settings.Number("LiberNT:Animation", Base + "-scale", 0.0);
    double Duration = Settings.Number("LiberNT:Animation", Base + "-duration", 0.0), Point[4] = {};

    if (!(Scale > 0.0 && Scale <= 1.0 && Duration >= DWM_TRANSITION_UNIT_MS && Duration <= 255.0 * DWM_TRANSITION_UNIT_MS) ||
        sscanf(Curve.c_str(), "%lf,%lf,%lf,%lf", &Point[0], &Point[1], &Point[2], &Point[3]) != 4)
    {
        RemovePropW(Desktop, Prop);
        RemovePropW(Desktop, CurveProp);
        return;
    }
    for (double &Value : Point)
        Value = (std::min)(1.0, (std::max)(0.0, Value));
    SetPropW(Desktop, CurveProp,
             (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(lround(Point[0] * 255.0), lround(Point[1] * 255.0),
                                                     lround(Point[2] * 255.0), lround(Point[3] * 255.0)));
    SetPropW(Desktop, Prop, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(lround(Scale * 1000.0), lround(Duration)));
}

/* A window shadow is "none" or a CSS box-shadow list of black layers "0 <y>px <blur>px #rgba|#rrggbbaa" */
BOOL
ParseBoxShadow(const std::string &Text, LNTSHADOWLAYER Layers[LNT_SHADOW_LAYERS])
{
    size_t Start = 0;
    UINT Count = 0;

    ZeroMemory(Layers, sizeof(LNTSHADOWLAYER) * LNT_SHADOW_LAYERS);
    if (Text == "none")
        return TRUE;
    while (Start < Text.size())
    {
        size_t End = Text.find(',', Start), Unit;
        std::string Part = Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
        double X, Y, Blur;
        char Color[16] = "";
        unsigned long Rgba;
        char *Rest;

        while ((Unit = Part.find("px")) != std::string::npos)
            Part.erase(Unit, 2);
        if (Count == LNT_SHADOW_LAYERS || sscanf(Part.c_str(), " %lf %lf %lf #%15s", &X, &Y, &Blur, Color) != 4)
            return FALSE;
        Rgba = strtoul(Color, &Rest, 16);
        if (*Rest || (strlen(Color) != 4 && strlen(Color) != 8))
            return FALSE;
        if (strlen(Color) == 4)
            Rgba = ((Rgba >> 12) & 0xF) * 0x11000000ul | ((Rgba >> 8) & 0xF) * 0x110000ul | ((Rgba >> 4) & 0xF) * 0x1100ul |
                   (Rgba & 0xF) * 0x11ul;
        if (X != 0.0 || (Rgba >> 8) != 0 || Y < -LNT_SHADOW_OFFSET_MAX || Y > LNT_SHADOW_OFFSET_MAX || Blur < 0.0 ||
            Blur > LNT_SHADOW_BLUR_MAX)
            return FALSE;
        Layers[Count].iOffsetY = (INT)lround(Y);
        Layers[Count].uBlur = (UINT)lround(Blur);
        Layers[Count].uAlpha = Rgba & 0xFF;
        Count++;
        Start = End == std::string::npos ? Text.size() : End + 1;
    }
    return Count != 0;
}

void
PublishWindowShadow(Config &Settings)
{
    LNTWINDOWSHADOW Shadow = { sizeof(Shadow) };
    std::string Active = Settings.String("LiberNT:Shadow", "active", std::string());

    Shadow.bNone = Active == "none";
    if (!ParseBoxShadow(Active, Shadow.Active))
        ZeroMemory(Shadow.Active, sizeof(Shadow.Active));
    else if (!ParseBoxShadow(Settings.String("LiberNT:Shadow", "inactive", std::string()), Shadow.Inactive))
        CopyMemory(Shadow.Inactive, Shadow.Active, sizeof(Shadow.Active));
    if (Shadow.Active[0].uAlpha == 0 && Shadow.Active[1].uAlpha == 0)
        ZeroMemory(Shadow.Inactive, sizeof(Shadow.Inactive));
    SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0);
}

void
PublishWindowCorners(HWND Desktop, Config &Settings)
{
    double Radius = Settings.Number("LiberNT:Window", "corner-radius", 0.0);

    if (Radius >= 1.0 && Radius <= DWM_CORNER_RADIUS_MAX)
        SetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS, (HANDLE)(ULONG_PTR)lround(Radius));
    else
        RemovePropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS);
}

void
PublishDesktopEffects(VOID)
{
    HWND Desktop = GetDesktopWindow(), Shell;
    HLNTSTYLE Style = NULL;
    Config Settings;
    ULONG Duration, Strength;
    BOOL Dim;

    if (LntThemeOpenActiveStyle(0, &Style) == S_OK && Style)
    {
        Settings.LoadFile(Style->Root + L"\\plasmarc");
        LntThemeCloseStyle(Style);
    }
    Dim = Settings.Boolean("LiberNT:Glass", "wallpaper-dim", false);
    if (Dim != (GetPropW(Desktop, DWM_PROP_WALLPAPER_DIM) != NULL))
    {
        if (Dim)
            SetPropW(Desktop, DWM_PROP_WALLPAPER_DIM, (HANDLE)1);
        else
            RemovePropW(Desktop, DWM_PROP_WALLPAPER_DIM);
        Shell = GetShellWindow();
        if (Shell)
            RedrawWindow(Shell, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    if (Settings.Boolean("LiberNT:Glass", "backdrop-clip", false))
        SetPropW(Desktop, DWM_PROP_GLASS_CLIP, (HANDLE)1);
    else
        RemovePropW(Desktop, DWM_PROP_GLASS_CLIP);
    if (ReadOption(LntOptionAnimationDuration, Duration))
        SetPropW(Desktop, DWM_PROP_ANIMATION_SCALE, (HANDLE)(ULONG_PTR)Duration);
    else
        RemovePropW(Desktop, DWM_PROP_ANIMATION_SCALE);
    static_assert(LNT_BLUR_STRENGTH_MAX == DWM_BLUR_SCALE_MAX, "The compositor scales every blur strength");
    if (ReadOption(LntOptionBlurStrength, Strength))
        SetPropW(Desktop, DWM_PROP_BLUR_SCALE, (HANDLE)DWM_BLUR_SCALE(Strength));
    else
        RemovePropW(Desktop, DWM_PROP_BLUR_SCALE);
    PublishMenuTransition(Desktop, Settings);
    PublishWindowTransition(Desktop, Settings, "window-open", DWM_PROP_OPEN_TRANSITION, DWM_PROP_OPEN_TRANSITION_CURVE);
    PublishWindowTransition(Desktop, Settings, "window-close", DWM_PROP_CLOSE_TRANSITION, DWM_PROP_CLOSE_TRANSITION_CURVE);
    PublishWindowShadow(Settings);
    PublishWindowCorners(Desktop, Settings);
}

BOOL CALLBACK
PaintThreadWindow(HWND Window, LPARAM Param)
{
    RedrawWindow(Window, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
    return TRUE;
}

struct CompositionHold
{
    CompositionHold() { Renew(); }
    ~CompositionHold()
    {
        EnumThreadWindows(GetCurrentThreadId(), PaintThreadWindow, 0);
        RemovePropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD);
    }
    static void Renew()
    {
        SetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1));
    }
};

struct ThemeChange
{
    WPARAM Name;
    bool Hold;
};

BOOL CALLBACK
TellChildThemeChanged(HWND Window, LPARAM)
{
    SendNotifyMessageW(Window, WM_THEMECHANGED, 0, 0);
    return TRUE;
}

BOOL CALLBACK
TellThemeChanged(HWND Window, LPARAM Param)
{
    const ThemeChange *Change = (const ThemeChange *)Param;

    if (Change->Hold)
        CompositionHold::Renew();
    /* A request that times out is taken back from a window that did not read it yet */
    if (!SendMessageTimeoutW(Window, WM_THEMECHANGED, Change->Name, 0, SMTO_ABORTIFHUNG, 2000, NULL) &&
        GetLastError() == ERROR_TIMEOUT)
    {
        SendNotifyMessageW(Window, WM_THEMECHANGED, Change->Name, 0);
    }
    if (Window != GetDesktopWindow() && IsWindow(Window))
    {
        EnumChildWindows(Window, TellChildThemeChanged, 0);
        if (IsWindow(Window))
            RedrawWindow(Window, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    return TRUE;
}

void
BroadcastThemeChange(bool Hold = false, bool UpdateThemePalette = true)
{
    LARGE_INTEGER Now;
    UINT Fonts = 0;
    HKEY Key;

    PublishDesktopEffects();
    PublishMenuMetrics();
    PublishScrollMetrics();

    if (UpdateThemePalette &&
        RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        UpdateSystemFonts(Key, Fonts);
        UpdateSystemColors(Key);
        RegCloseKey(Key);
    }
    DwmSettingsNotifyThemeChange();
    QueryPerformanceCounter(&Now);
    const ThemeChange Change = { LNT_THEME_CHANGE_NAMED | Now.LowPart, Hold };
    TellThemeChanged(GetDesktopWindow(), (LPARAM)&Change);
    EnumWindows(TellThemeChanged, (LPARAM)&Change);
    if (Hold)
        CompositionHold::Renew();
    if (Fonts & 1)
    {
        NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };

        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
        KeepStoredCaptionWidth(Metrics);
        SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, SPIF_SENDCHANGE);
    }
    if (Fonts & 2)
    {
        LOGFONTW IconTitle;

        SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(IconTitle), &IconTitle, 0);
        SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(IconTitle), &IconTitle, SPIF_SENDCHANGE);
    }
    DwmSettingsBroadcastColorScheme();
}

bool
ReadLayoutScript(const std::wstring &Id, std::string &Script)
{
    std::wstring Package;

    if (Id.empty() || Id.find_first_of(L"\\/:") != std::wstring::npos || Id == L"." || Id == L"..")
        return false;
    return FindPackage(L"plasma\\look-and-feel\\" + Id, Package) &&
           ReadWholeFile(Package + L"\\contents\\layouts\\org.kde.plasma.desktop-layout.js", Script);
}

}

bool
LntTheme::TextStyleFont(std::wstring &Value)
{
    std::wstring Text, Part;
    LOGFONTW Font;
    size_t Comma;

    if (!ReadSelection(LNT_THEME_VALUE_WIDGETSTYLE, Part) && !ReadSelection(LNT_THEME_VALUE_WIDGETS, Part) &&
        !ReadSelection(LNT_THEME_VALUE_DECORATION, Part))
        return false;
    if (!ReadSelection(LNT_THEME_VALUE_FONT, Text) || !KdeFont(Text, Font) ||
        (Comma = Text.find(L',')) == std::wstring::npos)
        return false;
    Value = std::wstring(Font.lfFaceName) + L", " + std::to_wstring((int)(_wtof(Text.c_str() + Comma + 1) + 0.5));
    if (Font.lfWeight >= FW_SEMIBOLD)
        Value += L", bold";
    if (Font.lfItalic)
        Value += L", italic";
    return true;
}

extern "C" HRESULT WINAPI
LntThemeEnumThemes(LNT_ENUM_THEME_PROC Proc, PVOID Context)
{
    bool Continue = true;

    if (!Proc)
        return E_INVALIDARG;
    try
    {
        ForEachEntry(L"plasma\\look-and-feel", true, [&](const std::wstring &Path, const std::wstring &Id) {
            if (Continue && FileExists(Path + L"\\contents\\defaults"))
                Continue = Proc(LntThemeKindGlobal, Id.c_str(), PackageName(Path, Id).c_str(), Context) != FALSE;
        });
        ForEachEntry(L"plasma\\desktoptheme", true, [&](const std::wstring &Path, const std::wstring &Id) {
            if (Continue)
                Continue = Proc(LntThemeKindPlasmaStyle, Id.c_str(), PackageName(Path, Id).c_str(), Context) != FALSE;
        });
        ForEachEntry(L"color-schemes", false, [&](const std::wstring &Path, const std::wstring &File) {
            Config Scheme;
            std::wstring Id;

            if (!Continue || File.size() <= 7 || _wcsicmp(File.c_str() + File.size() - 7, L".colors"))
                return;
            Id = File.substr(0, File.size() - 7);
            Scheme.LoadFile(Path);
            std::string Name = Scheme.String("General", "Name", std::string());
            Continue = Proc(LntThemeKindColorScheme, Id.c_str(), Name.empty() ? Id.c_str() : Utf8ToWide(Name).c_str(),
                            Context) != FALSE;
        });
        ForEachEntry(L"Kvantum", true, [&](const std::wstring &Path, const std::wstring &Id) {
            if (Continue && FileExists(Path + L"\\" + Id + L".kvconfig"))
                Continue = Proc(LntThemeKindWidgets, Id.c_str(), Id.c_str(), Context) != FALSE;
        });
        ForEachEntry(L"aurorae\\themes", true, [&](const std::wstring &Path, const std::wstring &Id) {
            if (Continue && FileExists(Path + L"\\decoration.svg"))
                Continue = Proc(LntThemeKindDecoration, Id.c_str(), PackageName(Path, Id).c_str(), Context) != FALSE;
        });
        if (Continue)
            Continue = Proc(LntThemeKindWidgetStyle, L"Breeze", L"Breeze", Context) != FALSE;
        if (Continue)
            Continue = Proc(LntThemeKindLayout, LNT_LAYOUT_DEFAULT, L"Default", Context) != FALSE;
        if (Continue)
            Continue = Proc(LntThemeKindLayout, LNT_LAYOUT_CLASSIC, L"Classic", Context) != FALSE;
        ForEachEntry(L"plasma\\look-and-feel", true, [&](const std::wstring &Path, const std::wstring &Id) {
            if (Continue && FileExists(Path + L"\\contents\\layouts\\org.kde.plasma.desktop-layout.js"))
                Continue = Proc(LntThemeKindLayout, Id.c_str(), PackageName(Path, Id).c_str(), Context) != FALSE;
        });
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

static double
OklabLinear(BYTE Channel)
{
    const double Value = Channel / 255.0;

    return Value <= 0.04045 ? Value / 12.92 : pow((Value + 0.055) / 1.055, 2.4);
}

static BYTE
OklabEncode(double Value)
{
    Value = Value < 0.0 ? 0.0 : Value > 1.0 ? 1.0 : Value;
    Value = Value <= 0.0031308 ? 12.92 * Value : 1.055 * pow(Value, 1.0 / 2.4) - 0.055;
    return (BYTE)floor(Value * 255.0 + 0.5);
}

static COLORREF
SpecDarkAccent(COLORREF Accent)
{
    const double R = OklabLinear(GetRValue(Accent)), G = OklabLinear(GetGValue(Accent)), B = OklabLinear(GetBValue(Accent));
    const double L1 = std::cbrt(0.4122214708 * R + 0.5363325363 * G + 0.0514459929 * B);
    const double M1 = std::cbrt(0.2119034982 * R + 0.6806995451 * G + 0.1073969566 * B);
    const double S1 = std::cbrt(0.0883024619 * R + 0.2817188376 * G + 0.6299787005 * B);
    const double A = (1.9779984951 * L1 - 2.4285922050 * M1 + 0.4505937099 * S1) * 0.72;
    const double Bb = (0.0259040371 * L1 + 0.7827717662 * M1 - 0.8086757660 * S1) * 0.72;
    const double L2 = pow(0.78 + 0.3963377774 * A + 0.2158037573 * Bb, 3);
    const double M2 = pow(0.78 - 0.1055613458 * A - 0.0638541728 * Bb, 3);
    const double S2 = pow(0.78 - 0.0894841775 * A - 1.2914855480 * Bb, 3);

    return RGB(OklabEncode(4.0767416621 * L2 - 3.3077115913 * M2 + 0.2309699292 * S2),
               OklabEncode(-1.2684380046 * L2 + 2.6097574011 * M2 - 0.3413193965 * S2),
               OklabEncode(-0.0041960863 * L2 - 0.7034186147 * M2 + 1.7076147010 * S2));
}

static bool
ParseAccent(const std::string &Text, COLORREF &Color)
{
    int R, G, B;

    if (sscanf(Text.c_str(), "%d,%d,%d", &R, &G, &B) != 3 || R < 0 || R > 255 || G < 0 || G > 255 || B < 0 || B > 255)
        return false;
    Color = RGB(R, G, B);
    return true;
}

static void
ApplyThemeAccent(const std::string &Accent, const std::string &DarkAccent)
{
    static const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
    static const BYTE WindowsPalette[32] = LNT_DEFAULT_ACCENT_PALETTE;
    static const UINT Mix[] = { 70, 45, 20, 0, 15, 45, 70, 0 };
    BYTE Current[32], Written[32], Palette[32];
    DWORD CurrentSize = sizeof(Current), WrittenSize = sizeof(Written);
    const bool HasCurrent = RegGetValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", RRF_RT_REG_BINARY, NULL,
                                         Current, &CurrentSize) == ERROR_SUCCESS && CurrentSize == sizeof(Current);
    const bool HasWritten = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT,
                                         RRF_RT_REG_BINARY, NULL, Written, &WrittenSize) == ERROR_SUCCESS &&
                            WrittenSize == sizeof(Written);
    const bool ThemeOwned = HasCurrent && HasWritten && !memcmp(Current, Written, sizeof(Current));
    COLORREF Base, Dark;

    if (HasCurrent && memcmp(Current, WindowsPalette, sizeof(Current)) && !ThemeOwned)
        return;
    if (ParseAccent(Accent, Base))
    {
        if (!ParseAccent(DarkAccent, Dark))
            Dark = SpecDarkAccent(Base);
        for (UINT i = 0; i < 8; i++)
        {
            const COLORREF With = i < 3 ? RGB(0xFF, 0xFF, 0xFF) : RGB(0x00, 0x00, 0x00);
            COLORREF Color = i == 1 ? Dark
                                    : RGB((GetRValue(Base) * (100 - Mix[i]) + GetRValue(With) * Mix[i] + 50) / 100,
                                          (GetGValue(Base) * (100 - Mix[i]) + GetGValue(With) * Mix[i] + 50) / 100,
                                          (GetBValue(Base) * (100 - Mix[i]) + GetBValue(With) * Mix[i] + 50) / 100);

            Palette[i * 4] = GetRValue(Color);
            Palette[i * 4 + 1] = GetGValue(Color);
            Palette[i * 4 + 2] = GetBValue(Color);
            Palette[i * 4 + 3] = 0;
        }
        if (HasCurrent && !memcmp(Current, Palette, sizeof(Palette)))
            return;
        if (!ThemeOwned)
            RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS, REG_BINARY, Current,
                            HasCurrent ? sizeof(Current) : 0);
        RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, Palette, sizeof(Palette));
        RegSetKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT, REG_BINARY, Palette,
                        sizeof(Palette));
    }
    else if (ThemeOwned)
    {
        BYTE Previous[32];
        DWORD PreviousSize = sizeof(Previous);
        const LSTATUS Saved = RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS,
                                           RRF_RT_REG_BINARY, NULL, Previous, &PreviousSize);

        if (Saved == ERROR_SUCCESS && PreviousSize == 0)
            RegDeleteKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette");
        else
            RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY,
                            Saved == ERROR_SUCCESS && PreviousSize == sizeof(Previous) ? Previous : WindowsPalette,
                            sizeof(Previous));
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENT);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_THEMEACCENTPREVIOUS);
    }
    else
        return;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 2000, NULL);
}

static HRESULT
WriteGlobalThemeSelection(PCWSTR Id)
{
    std::wstring Package, Style, Scheme, Found, WidgetStyle, Widgets, Font, Decoration;
    std::string Accent, DarkAccent;
    Config Defaults;
    HKEY Key;
    LSTATUS Status;

    if (!Id || !*Id || wcschr(Id, L'\\') || wcschr(Id, L'/'))
        return E_INVALIDARG;
    try
    {
        if (!FindPackage(std::wstring(L"plasma\\look-and-feel\\") + Id, Package) ||
            !Defaults.LoadFile(Package + L"\\contents\\defaults"))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        Scheme = Utf8ToWide(Defaults.String("kdeglobals][General", "ColorScheme", std::string()));
        Style = Utf8ToWide(Defaults.String("plasmarc][Theme", "name", std::string()));
        if (!Scheme.empty() && !FindPackage(L"color-schemes\\" + Scheme + L".colors", Found))
            Scheme.clear();
        if (!Style.empty() && !FindPackage(L"plasma\\desktoptheme\\" + Style, Found))
            Style = FindPackage(L"plasma\\desktoptheme\\default", Found) ? L"default" : std::wstring();
        WidgetStyle = Utf8ToWide(Defaults.String("kdeglobals][KDE", "widgetStyle", std::string()));
        if (!_wcsicmp(WidgetStyle.c_str(), L"kvantum"))
        {
            Widgets = Utf8ToWide(Defaults.String("Kvantum/kvantum.kvconfig][General", "theme", std::string()));
            if (!Widgets.empty() && !FindDirectory(L"Kvantum\\" + Widgets, Found))
                Widgets.clear();
        }
        if (Defaults.String("kwinrc][org.kde.kdecoration2", "library", std::string()) == "org.kde.kwin.aurorae")
        {
            std::string Theme = Defaults.String("kwinrc][org.kde.kdecoration2", "theme", std::string());
            const std::string Svg = "__aurorae__svg__";

            if (Theme.compare(0, Svg.size(), Svg) == 0)
                Decoration = Utf8ToWide(Theme.substr(Svg.size()));
            if (!Decoration.empty() && !FindPackage(L"aurorae\\themes\\" + Decoration, Found))
                Decoration.clear();
        }
        Font = Utf8ToWide(Defaults.String("kdeglobals][General", "font", std::string("Noto Sans,10")));
        Accent = Defaults.String("kdeglobals][General", "AccentColor", std::string());
        DarkAccent = Defaults.String("LiberNT:Accent", "Dark", std::string());
        Status = RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        Status = WriteSelection(Key, LNT_THEME_VALUE_COLORS, Scheme);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_STYLE, Style);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETSTYLE, WidgetStyle);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETS, Widgets);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_DECORATION, Decoration);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_FONT, Font);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_GLOBAL, Id);
        RegCloseKey(Key);
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        ApplyThemeAccent(Accent, DarkAccent);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

/* A name of one folder, so that it cannot lead out of the theme folders */
static bool
IsPackageId(PCWSTR Id)
{
    return Id && *Id && !wcspbrk(Id, L"\\/:") && wcscmp(Id, L".") && wcscmp(Id, L"..");
}

extern "C" HRESULT WINAPI
LntThemeLoadGlobalColorScheme(PCWSTR Id, HLNTCOLORS *Colors)
{
    std::wstring Package, Scheme, Path;
    Config Defaults, Source;

    if (!Colors)
        return E_INVALIDARG;
    *Colors = NULL;
    if (!IsPackageId(Id))
        return E_INVALIDARG;
    try
    {
        if (!FindPackage(std::wstring(L"plasma\\look-and-feel\\") + Id, Package) ||
            !Defaults.LoadFile(Package + L"\\contents\\defaults"))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        Scheme = Utf8ToWide(Defaults.String("kdeglobals][General", "ColorScheme", std::string()));
        if (Scheme.empty() || !FindPackage(L"color-schemes\\" + Scheme + L".colors", Path) || !Source.LoadFile(Path))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        /* The theme sets its own accent when it is applied, so the colours are not shifted to the current one */
        *Colors = CreateColorScheme(Source);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeApplyGlobalTheme(PCWSTR Id)
{
    HRESULT Hr = WriteGlobalThemeSelection(Id);
    if (FAILED(Hr))
        return Hr;
    {
        CompositionHold Hold;

        BroadcastThemeChange(true);
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemePublishDesktopEffects(VOID)
{
    try
    {
        PublishDesktopEffects();
        PublishMenuMetrics();
        PublishScrollMetrics();
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeSetPart(LNT_THEME_KIND Kind, PCWSTR Id)
{
    HKEY Key;
    LSTATUS Status;

    try
    {
        std::wstring Name = Id ? Id : L"", Found, Current;
        bool Exists;

        if (Name.find_first_of(L"\\/:") != std::wstring::npos || Name == L"." || Name == L"..")
            return E_INVALIDARG;
        switch (Kind)
        {
            case LntThemeKindColorScheme:
                Exists = Name.empty() || FindPackage(L"color-schemes\\" + Name + L".colors", Found);
                break;
            case LntThemeKindPlasmaStyle:
                Exists = Name.empty() || FindDirectory(L"plasma\\desktoptheme\\" + Name, Found);
                break;
            case LntThemeKindDecoration:
                Exists = Name.empty() || FindPackage(L"aurorae\\themes\\" + Name + L"\\decoration.svg", Found);
                break;
            case LntThemeKindWidgets:
                Exists = Name.empty() || FindPackage(L"Kvantum\\" + Name + L"\\" + Name + L".kvconfig", Found);
                break;
            case LntThemeKindWidgetStyle:
                Exists = Name.empty() || !_wcsicmp(Name.c_str(), L"Breeze");
                break;
            case LntThemeKindLayout:
            {
                std::string Script;

                Exists = Name.empty() || Name == LNT_LAYOUT_DEFAULT || Name == LNT_LAYOUT_CLASSIC ||
                         ReadLayoutScript(Name, Script);
                break;
            }
            case LntThemeKindDefaultLight:
            case LntThemeKindDefaultDark:
                Exists = Name.empty() || FindPackage(L"plasma\\look-and-feel\\" + Name + L"\\contents\\defaults", Found);
                break;
            default:
                return E_INVALIDARG;
        }
        if (!Exists)
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        Status = RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        switch (Kind)
        {
            case LntThemeKindColorScheme:
                Status = WriteSelection(Key, LNT_THEME_VALUE_COLORS, Name);
                break;
            case LntThemeKindPlasmaStyle:
                Status = WriteSelection(Key, LNT_THEME_VALUE_STYLE, Name);
                break;
            case LntThemeKindDecoration:
                Status = WriteSelection(Key, LNT_THEME_VALUE_DECORATION, Name);
                break;
            case LntThemeKindLayout:
                Status = WriteSelection(Key, LNT_THEME_VALUE_LAYOUT, Name);
                break;
            case LntThemeKindDefaultLight:
            case LntThemeKindDefaultDark:
                Status = WriteSelection(Key, Kind == LntThemeKindDefaultLight ? LNT_THEME_VALUE_DEFAULTLIGHT
                                                                             : LNT_THEME_VALUE_DEFAULTDARK, Name);
                RegCloseKey(Key);
                return Status == ERROR_SUCCESS ? S_OK : HRESULT_FROM_WIN32(Status);
            case LntThemeKindWidgets:
                if (!Name.empty() ||
                    (ReadSelection(LNT_THEME_VALUE_WIDGETSTYLE, Current) && !_wcsicmp(Current.c_str(), L"kvantum")))
                    Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETSTYLE, Name.empty() ? Name : L"kvantum");
                if (Status == ERROR_SUCCESS)
                    Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETS, Name);
                break;
            default:
                Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETSTYLE, Name.empty() ? Name : L"Breeze");
                if (Status == ERROR_SUCCESS)
                    Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETS, std::wstring());
                break;
        }
        RegCloseKey(Key);
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    BroadcastThemeChange();
    return S_OK;
}

void
LntTheme::NotifyThemeChange(void)
{
    BroadcastThemeChange();
}

bool
LntTheme::ReadThemeModes(const std::wstring &Id, std::wstring (&Modes)[2])
{
    static const char *const Names[2] = { "Light", "Dark" };
    std::wstring Package;
    Config Defaults;

    if (Id.empty() || Id.find_first_of(L"\\/:") != std::wstring::npos || Id == L"." || Id == L".." ||
        !FindPackage(L"plasma\\look-and-feel\\" + Id, Package) || !Defaults.LoadFile(Package + L"\\contents\\defaults"))
        return false;
    for (int Mode = 0; Mode < 2; Mode++)
    {
        Modes[Mode] = Utf8ToWide(Defaults.String("LiberNT:Mode", Names[Mode], std::string()));
        if (Modes[Mode].empty() || Modes[Mode].find_first_of(L"\\/:") != std::wstring::npos || Modes[Mode] == L"." ||
            Modes[Mode] == L".." || !FindPackage(L"plasma\\look-and-feel\\" + Modes[Mode], Package))
            return false;
    }
    return !_wcsicmp(Id.c_str(), Modes[0].c_str()) || !_wcsicmp(Id.c_str(), Modes[1].c_str());
}

static LNT_LAUNCHER
LayoutLauncher(const std::string &Script)
{
    static const struct
    {
        const char *Name;
        LNT_LAUNCHER Launcher;
    } Names[] = { { "org.kde.plasma.desktop.defaultPanel", LntLauncherKickoff },
                  { "org.kde.plasma.kickoff", LntLauncherKickoff },
                  { "org.kde.plasma.kickerdash", LntLauncherDashboard },
                  { "org.kde.plasma.kicker", LntLauncherKicker } };
    size_t First = std::string::npos;
    LNT_LAUNCHER Result = LntLauncherDefault;

    /* FIXME: the layout script is scanned for the launcher it names, not run */
    for (const auto &Entry : Names)
    {
        for (char Quote : { '"', '\'' })
        {
            std::string Quoted = std::string(1, Quote) + Entry.Name + Quote;
            size_t At = Script.find(Quoted);

            if (At < First)
            {
                First = At;
                Result = Entry.Launcher;
            }
        }
    }
    return Result;
}

static bool
ActiveLayoutPackage(std::wstring &Id, std::string &Script)
{
    if (ReadSelection(LNT_THEME_VALUE_LAYOUT, Id))
        return Id != LNT_LAYOUT_DEFAULT && Id != LNT_LAYOUT_CLASSIC && ReadLayoutScript(Id, Script);
    return ReadSelection(LNT_THEME_VALUE_GLOBAL, Id) && ReadLayoutScript(Id, Script);
}

static bool
ActiveLayoutScript(std::string &Script)
{
    std::wstring Id;

    return ActiveLayoutPackage(Id, Script);
}

struct LayoutPanel
{
    LNT_PANEL_LAYOUT Layout;
    std::vector<std::string> Widgets;
};

static void
LayoutPanels(const std::string &Script, std::vector<LayoutPanel> &Panels)
{
    std::regex Declaration("(?:var|let|const)\\s+(\\w+)\\s*=\\s*new\\s+Panel\\b");

    /* FIXME: the layout script is scanned for literal panel assignments, not run */
    for (auto Found = std::sregex_iterator(Script.begin(), Script.end(), Declaration); Found != std::sregex_iterator();
         ++Found)
    {
        std::string Variable = (*Found)[1].str(), Name, Value;
        std::regex Assignment("\\b" + Variable +
                              "\\.(location|lengthMode|alignment|height)\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|(\\d+))");
        std::regex Widget("\\b" + Variable + "\\.addWidget\\s*\\(\\s*(?:\"([^\"]*)\"|'([^']*)')");
        LayoutPanel Panel;

        Panel.Layout.Location = LntPanelBottom;
        Panel.Layout.LengthMode = LntPanelLengthFill;
        Panel.Layout.Alignment = LntPanelAlignCenter;
        Panel.Layout.Height = 0;
        Panel.Layout.Flags = 0;
        for (auto It = std::sregex_iterator(Script.begin(), Script.end(), Assignment); It != std::sregex_iterator(); ++It)
        {
            Name = (*It)[1].str();
            Value = (*It)[2].matched ? (*It)[2].str() : (*It)[3].matched ? (*It)[3].str() : (*It)[4].str();
            if (Name == "height")
                Panel.Layout.Height = atoi(Value.c_str());
            else if (Name == "location")
                Panel.Layout.Location = Value == "top" ? LntPanelTop : Value == "left" ? LntPanelLeft :
                                        Value == "right" ? LntPanelRight : Value == "floating" ? LntPanelFloating :
                                                                           LntPanelBottom;
            else if (Name == "lengthMode")
                Panel.Layout.LengthMode = Value == "fit" ? LntPanelLengthFit :
                                          Value == "custom" ? LntPanelLengthCustom : LntPanelLengthFill;
            else
                Panel.Layout.Alignment = Value == "left" ? LntPanelAlignLeft :
                                         Value == "right" ? LntPanelAlignRight : LntPanelAlignCenter;
        }
        for (auto It = std::sregex_iterator(Script.begin(), Script.end(), Widget); It != std::sregex_iterator(); ++It)
            Panel.Widgets.push_back((*It)[1].matched ? (*It)[1].str() : (*It)[2].str());
        Panels.push_back(Panel);
    }
}

static void
CachedLayoutPanels(const std::string &Script, std::vector<LayoutPanel> &Panels)
{
    static SRWLOCK Lock = SRWLOCK_INIT;
    static std::string KnownScript;
    static std::vector<LayoutPanel> KnownPanels;
    std::string ParsedScript;
    std::vector<LayoutPanel> Parsed;
    bool Known;

    AcquireSRWLockShared(&Lock);
    Known = !KnownScript.empty() && KnownScript == Script;
    try
    {
        if (Known)
            Panels = KnownPanels;
    }
    catch (...)
    {
        ReleaseSRWLockShared(&Lock);
        throw;
    }
    ReleaseSRWLockShared(&Lock);
    if (Known)
        return;
    LayoutPanels(Script, Panels);
    ParsedScript = Script;
    Parsed = Panels;
    AcquireSRWLockExclusive(&Lock);
    KnownScript.swap(ParsedScript);
    KnownPanels.swap(Parsed);
    ReleaseSRWLockExclusive(&Lock);
}

static bool
ApplyPanelOptions(LNT_PANEL_LAYOUT &Layout)
{
    ULONG Alignment, Length, Height;
    const bool HasAlignment = ReadOption(LntOptionPanelAlignment, Alignment);
    const bool HasLength = ReadOption(LntOptionPanelLength, Length);
    const bool HasHeight = ReadOption(LntOptionPanelHeight, Height);

    if (LntPanelIsDock(&Layout))
        Layout.Flags |= LNT_PANEL_THEME_DOCK;
    if (!HasAlignment && !HasLength && !HasHeight)
        return false;
    if (HasAlignment)
        Layout.Alignment = (LNT_PANEL_ALIGNMENT)Alignment;
    else if (Layout.LengthMode == LntPanelLengthFill)
        Layout.Alignment = LntPanelAlignLeft;
    if (HasLength)
        Layout.LengthMode = (LNT_PANEL_LENGTH)Length;
    if (HasHeight)
        Layout.Height = (INT)Height;
    else if (Layout.Height <= 0)
        Layout.Height = LNT_PANEL_HEIGHT_DEFAULT;
    Layout.Flags |= LNT_PANEL_CUSTOMIZED;
    return true;
}

static bool
ActivePanel(std::vector<LayoutPanel> &Panels, LNT_PANEL_LAYOUT &Layout)
{
    std::string Script;
    std::wstring Id;
    bool Described = false;

    Layout.Location = LntPanelBottom;
    Layout.LengthMode = LntPanelLengthFill;
    Layout.Alignment = LntPanelAlignCenter;
    Layout.Height = 0;
    Layout.Flags = 0;
    if (ActiveLayoutScript(Script))
    {
        CachedLayoutPanels(Script, Panels);
        Described = !Panels.empty() || Script.find("org.kde.plasma.desktop.defaultPanel") != std::string::npos;
        if (!Panels.empty())
            Layout = Panels[0].Layout;
    }
    else if (ReadSelection(LNT_THEME_VALUE_LAYOUT, Id) && Id == LNT_LAYOUT_CLASSIC)
    {
        return false;
    }
    return ApplyPanelOptions(Layout) || Described;
}

extern "C" HRESULT WINAPI
LntThemeGetGlobalPreview(PCWSTR Id, PLNT_THEME_PREVIEW Preview)
{
    LNT_THEME_PREVIEW Result = { { LntPanelBottom, LntPanelLengthFill, LntPanelAlignLeft, 0, 0 } };

    if (!Preview || !IsPackageId(Id))
        return E_INVALIDARG;
    try
    {
        std::wstring Package, Style, Scheme, Path;
        std::vector<LayoutPanel> Panels;
        std::string Script, Library;
        Config Defaults, Settings, Colors;
        Color Window, Selected;

        if (!FindPackage(std::wstring(L"plasma\\look-and-feel\\") + Id, Package) ||
            !Defaults.LoadFile(Package + L"\\contents\\defaults"))
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        if (ReadLayoutScript(Id, Script))
        {
            LayoutPanels(Script, Panels);
            if (!Panels.empty())
                Result.Panel = Panels[0].Layout;
        }
        Library = Defaults.String("kwinrc][org.kde.kdecoration2", "library", std::string());
        Result.Caption = Library == "org.kde.breeze" ? LntCaptionBreeze :
                         Library == "org.kde.oxygen" ? LntCaptionOxygen : LntCaptionPlain;
        Result.Shadow = TRUE;
        Style = Utf8ToWide(Defaults.String("plasmarc][Theme", "name", std::string()));
        if (!Style.empty() && FindPackage(L"plasma\\desktoptheme\\" + Style, Path) &&
            Settings.LoadFile(Path + L"\\plasmarc"))
        {
            double Radius = Settings.Number("LiberNT:Window", "corner-radius", 0.0);

            if (Radius >= 1.0 && Radius <= DWM_CORNER_RADIUS_MAX)
                Result.CornerRadius = (LONG)lround(Radius);
            Result.RunningDots = (LONG)lround(Settings.Number("LiberNT:Tasks", "running-dots", 0.0));
            Result.Shadow = Settings.String("LiberNT:Shadow", "active", std::string()) != "none";
            Result.Glass = Settings.HasGroup("LiberNT:Glass");
        }
        Scheme = Utf8ToWide(Defaults.String("kdeglobals][General", "ColorScheme", std::string()));
        if (!Scheme.empty() && FindPackage(L"color-schemes\\" + Scheme + L".colors", Path) && Colors.LoadFile(Path) &&
            Colors.ColorValue("LiberNT:Shell", "Window", Window) &&
            Colors.ColorValue("LiberNT:Shell", "Selected", Selected))
        {
            Result.HasShellColors = TRUE;
            Result.Window = ToColorRef(Window);
            Result.Selected = ToColorRef(Selected);
        }
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    *Preview = Result;
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeGetActivePanelLayout(PLNT_PANEL_LAYOUT Layout)
{
    if (!Layout)
        return E_INVALIDARG;
    try
    {
        std::vector<LayoutPanel> Panels;
        LNT_PANEL_LAYOUT Active;

        if (!ActivePanel(Panels, Active))
            return S_FALSE;
        *Layout = Active;
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

static bool
ApplyTrayOption(const LNT_PANEL_LAYOUT &Dock, const std::vector<LayoutPanel> &Panels, size_t Holder,
                LNT_PANEL_LAYOUT &Layout, UINT &Index)
{
    const bool Separate = Holder && Holder < Panels.size();
    ULONG Placement;

    if (!ReadOption(LntOptionTrayPlacement, Placement))
    {
        if (!(Dock.Flags & LNT_PANEL_CUSTOMIZED) || Holder == Panels.size())
            return false;
        Placement = !Separate ? LntTrayJoined
                    : Panels[Holder].Layout.Alignment == LntPanelAlignLeft ? LntTrayLeftCorner : LntTrayRightCorner;
    }
    Layout = Dock;
    Index = 0;
    if (Placement == LntTrayJoined)
        return true;
    Index = Separate ? (UINT)Holder : 1;
    if (Dock.Alignment == LntPanelAlignCenter)
        Layout.Alignment = Placement == LntTrayLeftCorner ? LntPanelAlignLeft : LntPanelAlignRight;
    else
        Layout.Alignment = Dock.Alignment == LntPanelAlignLeft ? LntPanelAlignRight : LntPanelAlignLeft;
    Layout.LengthMode = LntPanelLengthFit;
    return true;
}

extern "C" HRESULT WINAPI
LntThemeGetActiveWidgetPanel(PCWSTR Widget, PLNT_PANEL_LAYOUT Layout, PUINT Index)
{
    if (!Widget || !Layout || !Index)
        return E_INVALIDARG;
    try
    {
        std::vector<LayoutPanel> Panels;
        std::string Name = WideToUtf8(Widget);
        const bool Tray = Name == "org.kde.plasma.systemtray" || Name == "org.kde.plasma.digitalclock";
        LNT_PANEL_LAYOUT Dock;
        size_t Holder;

        if (!ActivePanel(Panels, Dock))
            return S_FALSE;
        for (Holder = 0; Holder < Panels.size(); ++Holder)
        {
            const std::vector<std::string> &Held = Panels[Holder].Widgets;

            if (std::find(Held.begin(), Held.end(), Name) != Held.end())
                break;
        }
        if (Tray && LntPanelIsDock(&Dock) && ApplyTrayOption(Dock, Panels, Holder, *Layout, *Index))
            return S_OK;
        if (Holder == Panels.size())
            return S_FALSE;
        *Layout = Holder ? Panels[Holder].Layout : Dock;
        *Index = (UINT)Holder;
        return S_OK;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HRESULT WINAPI
LntThemeGetActiveLauncher(LNT_LAUNCHER *Launcher)
{
    std::string Script;

    if (!Launcher)
        return E_INVALIDARG;
    *Launcher = LntLauncherDefault;
    try
    {
        if (ActiveLayoutScript(Script))
            *Launcher = LayoutLauncher(Script);
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeOpenLayoutStyle(DWORD Flags, HLNTSTYLE *Style)
{
    std::wstring Id, Package, StyleName, SchemeName, Path, SchemePath;
    std::string Script;
    Config Defaults;
    HLNTCOLORS Colors = NULL;
    HRESULT Result;

    if (!Style)
        return E_INVALIDARG;
    *Style = NULL;
    try
    {
        if (!ActiveLayoutPackage(Id, Script))
            Id = DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_DARK ? L"org.libernt.earzudark" : L"org.libernt.default";
        if (!FindPackage(L"plasma\\look-and-feel\\" + Id, Package) ||
            !Defaults.LoadFile(Package + L"\\contents\\defaults"))
            return S_FALSE;
        StyleName = Utf8ToWide(Defaults.String("plasmarc][Theme", "name", std::string()));
        SchemeName = Utf8ToWide(Defaults.String("kdeglobals][General", "ColorScheme", std::string()));
        if (StyleName.empty() || StyleName.find_first_of(L"\\/:") != std::wstring::npos || StyleName == L"." ||
            StyleName == L"..")
            return S_FALSE;
        if (!FindDirectory(L"plasma\\desktoptheme\\" + StyleName, Path))
            return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        if (!SchemeName.empty() && SchemeName.find_first_of(L"\\/:") == std::wstring::npos &&
            FindPackage(L"color-schemes\\" + SchemeName + L".colors", SchemePath) &&
            FAILED(LntThemeLoadColorScheme(SchemePath.c_str(), &Colors)))
            Colors = NULL;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    Result = LntThemeOpenStyle(Path.c_str(), Colors, Flags, Style);
    if (SUCCEEDED(Result) && Colors && !(*Style)->OwnColors)
    {
        (*Style)->OwnColors = Colors;
        Colors = NULL;
    }
    LntThemeCloseColorScheme(Colors);
    return Result;
}

extern "C" HRESULT WINAPI
LntThemeGetActiveLayout(LNT_LAYOUT *Layout)
{
    std::wstring Id;
    std::string Script;

    if (!Layout)
        return E_INVALIDARG;
    try
    {
        if (ReadSelection(LNT_THEME_VALUE_LAYOUT, Id) && Id == LNT_LAYOUT_CLASSIC)
            *Layout = LntLayoutClassic;
        else
            *Layout = ActiveLayoutScript(Script) ? LntLayoutScript : LntLayoutDefault;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

static HRESULT
ClearThemeSelection(VOID)
{
    static const PCWSTR Values[] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_WIDGETS,
                                     LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_FONT, LNT_THEME_VALUE_GLOBAL,
                                     LNT_THEME_VALUE_DECORATION };
    HKEY Key;
    LSTATUS Status = RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_SET_VALUE, &Key);

    if (Status == ERROR_FILE_NOT_FOUND)
        return S_OK;
    if (Status != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Status);
    for (auto Value : Values)
    {
        Status = RegDeleteValueW(Key, Value);
        if (Status != ERROR_SUCCESS && Status != ERROR_FILE_NOT_FOUND)
            break;
        Status = ERROR_SUCCESS;
    }
    RegCloseKey(Key);
    if (Status != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Status);
    try
    {
        ApplyThemeAccent(std::string(), std::string());
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeClearSelection(VOID)
{
    HRESULT Hr = ClearThemeSelection();
    if (FAILED(Hr))
        return Hr;
    {
        CompositionHold Hold;

        BroadcastThemeChange(true);
    }
    return S_OK;
}

/*
 * Atomically switch the system theme in a single CompositionHold + single
 * WM_THEMECHANGED broadcast:
 *   Id == NULL       -> Classic (ThemeActive = 0, lnttheme cleared)
 *   Id[0] == L'\0'   -> LiberNT Default (aero.msstyles, lnttheme cleared)
 *   Id[0] != L'\0'   -> Named KDE/LiberNT global theme (aero.msstyles + lnttheme)
 */
extern "C" HRESULT WINAPI
LntThemeApplySystemTheme(PCWSTR Id)
{
    typedef BOOL(WINAPI *PFN_IS_THEME_ACTIVE)(VOID);
    typedef HRESULT(WINAPI *PFN_SET_SYSTEM_VISUAL_STYLE)(PCWSTR, PCWSTR, PCWSTR, UINT);

    HMODULE UxTheme = LoadLibraryW(L"uxtheme.dll");
    PFN_IS_THEME_ACTIVE pIsThemeActive =
        UxTheme ? (PFN_IS_THEME_ACTIVE)GetProcAddress(UxTheme, "IsThemeActive") : NULL;
    PFN_SET_SYSTEM_VISUAL_STYLE pSetVisualStyle =
        UxTheme ? (PFN_SET_SYSTEM_VISUAL_STYLE)GetProcAddress(UxTheme, MAKEINTRESOURCEA(65)) : NULL;

    bool WasThemed = pIsThemeActive ? (pIsThemeActive() != FALSE) : false;
    bool WantThemed = (Id != NULL);
    HRESULT Hr = S_OK;

    {
        CompositionHold Hold;

        if (!WantThemed || !*Id)
            Hr = ClearThemeSelection();
        else
            Hr = WriteGlobalThemeSelection(Id);

        if (SUCCEEDED(Hr) && pSetVisualStyle != NULL)
        {
            CompositionHold::Renew();
            if (!WantThemed && WasThemed)
            {
                Hr = pSetVisualStyle(NULL, NULL, NULL, UXTAPPLYFLAG_NOBROADCAST);
            }
            else if (WantThemed && !WasThemed)
            {
                WCHAR Windows[MAX_PATH];
                if (GetWindowsDirectoryW(Windows, _countof(Windows)))
                {
                    std::wstring Aero = std::wstring(Windows) + L"\\Resources\\Themes\\Aero\\aero.msstyles";
                    Hr = pSetVisualStyle(Aero.c_str(), L"Normal Color", L"Normal Size", UXTAPPLYFLAG_NOBROADCAST);
                }
            }
            CompositionHold::Renew();
        }

        if (SUCCEEDED(Hr))
        {
            BroadcastThemeChange(true, WantThemed);
            CompositionHold::Renew();
            /* Allow visible top-level windows to finish painting into their
             * redirection bitmaps behind the frozen DWM frame before unfreezing. */
            Sleep(250);
            CompositionHold::Renew();
        }
    }

    if (UxTheme)
        FreeLibrary(UxTheme);
    return Hr;
}
