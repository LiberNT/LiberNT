/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installed KDE themes: listing, global theme selection and the default selection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <winreg.h>
#include <libernt/colorscheme.h>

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

void
SetSystemColors(const COLORREF *Colors)
{
    INT Elements[COLOR_MENUBAR + 1];
    HKEY Key;

    for (INT i = 0; i <= COLOR_MENUBAR; i++)
        Elements[i] = i;
    SetSysColors(COLOR_MENUBAR + 1, Elements, Colors);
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
    COLORREF Saved[COLOR_MENUBAR + 1];
    DWORD Size = sizeof(Saved), Type = 0;
    bool HasSaved = RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDCOLORS, NULL, &Type, (LPBYTE)Saved, &Size) ==
                        ERROR_SUCCESS &&
                    Type == REG_BINARY && Size == sizeof(Saved);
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
            for (INT i = 0; i <= COLOR_MENUBAR; i++)
                Saved[i] = GetSysColor(i);
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDCOLORS, 0, REG_BINARY, (const BYTE *)Saved, sizeof(Saved));
            RegSetValueExW(Key, LNT_THEME_VALUE_SAVEDMODE, 0, REG_BINARY, (const BYTE *)SavedMode, sizeof(SavedMode));
        }
        SetSystemColors(Colors);
        DwmSettingsWriteColorScheme(Mode);
    }
    else if (HasSaved)
    {
        DWORD SavedMode[ModeValueCount * 2], ModeSize = sizeof(SavedMode), ModeType = 0;

        SetSystemColors(Saved);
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

void
SetSystemFonts(const SavedFonts &Fonts)
{
    NONCLIENTMETRICSW Metrics = Fonts.Metrics;
    LOGFONTW IconTitle = Fonts.IconTitle;

    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(IconTitle), &IconTitle, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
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
UpdateSystemFonts(HKEY Key)
{
    SavedFonts Saved = {}, Current = {};
    DWORD Size = sizeof(Saved), Type = 0;
    bool HasSaved = RegQueryValueExW(Key, LNT_THEME_VALUE_SAVEDFONTS, NULL, &Type, (LPBYTE)&Saved, &Size) ==
                        ERROR_SUCCESS &&
                    Type == REG_BINARY && Size == sizeof(Saved);
    WCHAR Text[256];
    LOGFONTW Font;
    bool HasFont, HasCaption;
    int CaptionHeight = 0;

    Size = sizeof(Text);
    HasFont = RegGetValueW(Key, NULL, LNT_THEME_VALUE_FONT, RRF_RT_REG_SZ, NULL, Text, &Size) == ERROR_SUCCESS &&
              KdeFont(Text, Font);
    Current.Metrics.cbSize = sizeof(Current.Metrics);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Current.Metrics), &Current.Metrics, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(Current.IconTitle), &Current.IconTitle, 0);
    HasCaption = DecorationCaptionHeight(HasFont ? Font : (HasSaved ? Saved.Metrics.lfCaptionFont : Current.Metrics.lfCaptionFont),
                                         CaptionHeight);
    if (HasFont || HasCaption)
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
        SetSystemFonts(Current);
    }
    else if (HasSaved)
    {
        SetSystemFonts(Saved);
        RegDeleteValueW(Key, LNT_THEME_VALUE_SAVEDFONTS);
    }
}

void
BroadcastThemeChange(VOID)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        UpdateSystemColors(Key);
        UpdateSystemFonts(Key);
        RegCloseKey(Key);
    }
    DwmSettingsBroadcastColorScheme();
    SendMessageTimeoutW(HWND_BROADCAST, WM_THEMECHANGED, 0, 0, SMTO_ABORTIFHUNG, 2000, NULL);
}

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
    std::wstring Package, Style, Scheme, Found, WidgetStyle, Font;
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
        Font = Utf8ToWide(Defaults.String("kdeglobals][General", "font", std::string("Noto Sans,10")));
        Status = RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
        if (Status != ERROR_SUCCESS)
            return HRESULT_FROM_WIN32(Status);
        Status = WriteSelection(Key, LNT_THEME_VALUE_COLORS, Scheme);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_STYLE, Style);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_WIDGETSTYLE, WidgetStyle);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_FONT, Font);
        if (Status == ERROR_SUCCESS)
            Status = WriteSelection(Key, LNT_THEME_VALUE_GLOBAL, Id);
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

extern "C" HRESULT WINAPI
LntThemeClearSelection(VOID)
{
    static const PCWSTR Values[] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_WIDGETS,
                                     LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_FONT, LNT_THEME_VALUE_GLOBAL };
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
    BroadcastThemeChange();
    return S_OK;
}
