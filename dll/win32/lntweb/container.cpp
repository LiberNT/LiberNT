/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     litehtml document container: GDI text, plutovg shapes, WIC and SVG images
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntwebp.h"
#include "pagestyle.h"
#include "webaddress.h"

#include <objbase.h>
#include <shlwapi.h>
#include <wininet.h>
#include <wincodec.h>
#include <lunasvg.h>
#include <litehtml/el_body.h>
#include <litehtml/url.h>
#include <woff2/decode.h>
#include <woff2/output.h>
#include <zlib.h>
#include <cmath>
#include <cstring>

namespace lntweb
{

std::wstring
Utf8ToWide(const std::string &Text)
{
    if (Text.empty())
        return std::wstring();
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text.data(), (int)Text.size(), nullptr, 0);
    std::wstring Wide(Length > 0 ? Length : 0, L'\0');
    if (Length > 0)
        MultiByteToWideChar(CP_UTF8, 0, Text.data(), (int)Text.size(), &Wide[0], Length);
    return Wide;
}

std::string
WideToUtf8(const std::wstring &Text)
{
    if (Text.empty())
        return std::string();
    int Length = WideCharToMultiByte(CP_UTF8, 0, Text.data(), (int)Text.size(), nullptr, 0, nullptr, nullptr);
    std::string Utf8(Length > 0 ? Length : 0, '\0');
    if (Length > 0)
        WideCharToMultiByte(CP_UTF8, 0, Text.data(), (int)Text.size(), &Utf8[0], Length, nullptr, nullptr);
    return Utf8;
}

static void
ClipDc(HDC Dc, const Painter &Paint, const litehtml::clipping *Clip)
{
    litehtml::clipping::apply(Clip, [Dc, &Paint](const litehtml::clipping &Region)
    {
        const litehtml::position &Box = Region.pos();
        int X = 0, Y = 0;
        RECT Now;

        if (GetClipBox(Dc, &Now) == ERROR)
            return;
        Paint.Offset((size_t)std::max(Region.transform_depth(), 0), X, Y);
        if (Region.clips_x())
        {
            Now.left = X + (int)std::floor(Box.x.value());
            Now.right = X + (int)std::ceil(Box.right().value());
        }
        if (Region.clips_y())
        {
            Now.top = Y + (int)std::floor(Box.y.value());
            Now.bottom = Y + (int)std::ceil(Box.bottom().value());
        }
        IntersectClipRect(Dc, Now.left, Now.top, Now.right, Now.bottom);
    });
}

Container::Container(const std::shared_ptr<Resources> &Cache, const std::string &Url, int ViewportWidth,
                     int ViewportHeight, int Dpi)
    : m_Cache(Cache), m_DocumentUrl(Url), m_BaseUrl(Url), m_Cursor(LoadCursorW(nullptr, IDC_ARROW)),
      m_ViewportWidth(ViewportWidth), m_ViewportHeight(ViewportHeight), m_Dpi(Dpi)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };

    m_MeasureDc = CreateCompatibleDC(nullptr);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        m_DefaultFont = WideToUtf8(Metrics.lfMessageFont.lfFaceName);
    if (m_DefaultFont.empty())
        m_DefaultFont = "Tahoma";
}

Container::~Container()
{
    for (auto &Entry : m_Images)
    {
        if (Entry.second.Surface)
            plutovg_surface_destroy(Entry.second.Surface);
    }
    for (auto &Entry : m_FallbackFonts)
    {
        if (Entry.second)
            DeleteObject(Entry.second);
    }
    if (m_MeasureDc)
        DeleteDC(m_MeasureDc);
}

std::string
ResolveUrl(const std::string &Reference, const std::string &Base)
{
    if (!_strnicmp(Base.c_str(), "file:", 5))
    {
        WCHAR Combined[INTERNET_MAX_URL_LENGTH];
        DWORD Length = ARRAYSIZE(Combined);

        if (FAILED(UrlCombineW(Utf8ToWide(Base).c_str(), Utf8ToWide(Reference).c_str(), Combined, &Length, 0)))
            return {};
        return WideToUtf8(Combined);
    }
    std::string Address = WebAddress(Reference, Base);
    if (!Address.empty())
        return Address;
    litehtml::url BaseUrl(Base);
    litehtml::url Relative(Reference);
    return litehtml::resolve(BaseUrl, Relative).str();
}

std::string
Container::Resolve(const std::string &Reference, const std::string &Base) const
{
    return ResolveUrl(Reference, Base.empty() ? m_BaseUrl : Base);
}

static std::wstring
FileDirectory(const std::string &Url)
{
    WCHAR Path[MAX_PATH];
    DWORD Length = ARRAYSIZE(Path);

    if (_strnicmp(Url.c_str(), "file:", 5) != 0 || PathCreateFromUrlW(Utf8ToWide(Url).c_str(), Path, &Length, 0) != S_OK ||
        PathGetDriveNumberW(Path) < 0 || Path[2] != L'\\' || !PathRemoveFileSpecW(Path))
        return {};
    return Path;
}

Resources::Resources(const LNTWEB_HOST &Host, const std::string &DocumentUrl)
    : m_Host(Host), m_FileDirectory(FileDirectory(DocumentUrl))
{
}

Resources::~Resources()
{
    for (auto &Entry : m_Images)
    {
        if (Entry.second.Surface)
            plutovg_surface_destroy(Entry.second.Surface);
    }
    for (HANDLE Font : m_FontHandles)
        RemoveFontMemResourceEx(Font);
    if (m_Wake)
        CloseHandle(m_Wake);
}

static uint16_t
Be16(const unsigned char *Data)
{
    return (uint16_t)(Data[0] << 8 | Data[1]);
}

static uint32_t
Be32(const unsigned char *Data)
{
    return (uint32_t)Data[0] << 24 | (uint32_t)Data[1] << 16 | (uint32_t)Data[2] << 8 | Data[3];
}

static bool
FontFamilyName(const std::string &Data, std::wstring &Family)
{
    const unsigned char *Font = (const unsigned char *)Data.data();
    size_t Size = Data.size();
    uint32_t Tag;
    uint16_t Tables;

    if (Size < 12)
        return false;
    Tag = Be32(Font);
    if (Tag != 0x00010000 && Tag != 0x4F54544F && Tag != 0x74727565)
        return false;
    Tables = Be16(Font + 4);
    if (12 + (size_t)Tables * 16 > Size)
        return false;
    for (uint16_t Table = 0; Table < Tables; Table++)
    {
        const unsigned char *Entry = Font + 12 + (size_t)Table * 16;
        uint32_t Offset = Be32(Entry + 8), Length = Be32(Entry + 12);
        const unsigned char *Name = Font + Offset;
        uint16_t Count, Strings;
        bool Found = false;

        if (Be32(Entry) != 0x6E616D65)
            continue;
        if (Offset > Size || Length > Size - Offset || Length < 6)
            return false;
        Count = Be16(Name + 2);
        Strings = Be16(Name + 4);
        if (6 + (size_t)Count * 12 > Length || Strings > Length)
            return false;
        for (uint16_t Record = 0; Record < Count; Record++)
        {
            const unsigned char *Item = Name + 6 + (size_t)Record * 12;
            uint16_t Platform = Be16(Item), Encoding = Be16(Item + 2), Language = Be16(Item + 4);
            uint16_t Id = Be16(Item + 6), Bytes = Be16(Item + 8), At = Be16(Item + 10);

            if (Platform != 3 || (Encoding != 0 && Encoding != 1) || Id != 1)
                continue;
            if ((size_t)Strings + At + Bytes > Length)
                return false;
            if (Found && Language != 0x0409)
                continue;
            Family.clear();
            for (uint16_t Offset16 = 0; Offset16 + 1 < Bytes; Offset16 += 2)
                Family += (wchar_t)Be16(Name + Strings + At + Offset16);
            Found = !Family.empty();
            if (Found && Language == 0x0409)
                break;
        }
        return Found && Family.size() < LF_FACESIZE;
    }
    return false;
}

static bool
DecodeWoff(const std::string &Data, std::string &Font)
{
    const unsigned char *Woff = (const unsigned char *)Data.data();
    size_t Size = Data.size(), Offset;
    uint16_t Tables, Shift = 0;

    if (Size < 44)
        return false;
    Tables = Be16(Woff + 12);
    if (!Tables || 44 + (size_t)Tables * 20 > Size || Be32(Woff + 16) > 64 * 1024 * 1024)
        return false;
    while ((2u << Shift) <= Tables)
        Shift++;
    Font.assign(12 + (size_t)Tables * 16, '\0');
    unsigned char *Header = (unsigned char *)&Font[0];
    auto Put16 = [](unsigned char *At, uint16_t Value) { At[0] = (unsigned char)(Value >> 8); At[1] = (unsigned char)Value; };
    auto Put32 = [&](unsigned char *At, uint32_t Value) { Put16(At, (uint16_t)(Value >> 16)); Put16(At + 2, (uint16_t)Value); };
    memcpy(Header, Woff + 4, 4);
    Put16(Header + 4, Tables);
    Put16(Header + 6, (uint16_t)(16u << Shift));
    Put16(Header + 8, Shift);
    Put16(Header + 10, (uint16_t)(Tables * 16 - (16u << Shift)));
    Offset = Font.size();
    for (uint16_t Table = 0; Table < Tables; Table++)
    {
        const unsigned char *Entry = Woff + 44 + (size_t)Table * 20;
        uint32_t At = Be32(Entry + 4), Compressed = Be32(Entry + 8), Original = Be32(Entry + 12);
        std::string Content;

        if (At > Size || Compressed > Size - At || Compressed > Original || Original > 64 * 1024 * 1024)
            return false;
        if (Compressed < Original)
        {
            uLongf Length = Original;
            Content.assign(Original, '\0');
            if (uncompress((Bytef *)&Content[0], &Length, Woff + At, Compressed) != Z_OK || Length != Original)
                return false;
        }
        else
        {
            Content.assign((const char *)Woff + At, Original);
        }
        Header = (unsigned char *)&Font[0] + 12 + (size_t)Table * 16;
        memcpy(Header, Entry, 4);
        Put32(Header + 4, Be32(Entry + 16));
        Put32(Header + 8, (uint32_t)Offset);
        Put32(Header + 12, Original);
        Font += Content;
        Font.append((4 - Font.size() % 4) % 4, '\0');
        Offset = Font.size();
    }
    return true;
}

static bool
DecodeWoff2(const std::string &Data, std::string &Font)
{
    const uint8_t *Woff = (const uint8_t *)Data.data();
    size_t Size = woff2::ComputeWOFF2FinalSize(Woff, Data.size());

    if (!Size || Size > 64 * 1024 * 1024)
        return false;
    Font.reserve(Size);
    woff2::WOFF2StringOut Out(&Font);
    return woff2::ConvertWOFF2ToTTF(Woff, Data.size(), &Out);
}

static HANDLE
InstallFont(std::string &Data, std::wstring &Face)
{
    std::string Unpacked;
    DWORD Count = 0;
    HANDLE Font = nullptr;

    if (Data.size() < 4)
        return nullptr;
    if ((Data.compare(0, 4, "wOFF") == 0 && DecodeWoff(Data, Unpacked)) || (Data.compare(0, 4, "wOF2") == 0 && DecodeWoff2(Data, Unpacked)))
        Data.swap(Unpacked);
    if (Data.size() <= MAXDWORD && FontFamilyName(Data, Face))
    {
        Font = AddFontMemResourceEx((PVOID)Data.data(), (DWORD)Data.size(), nullptr, &Count);
        if (!Font || !Count)
            Face.clear();
    }
    return Font;
}

/* The caller holds the lock */
void
Resources::StoreFont(const std::string &Url, const std::wstring &Face, HANDLE Font)
{
    m_Fonts[Url] = Face;
    m_FontsLoading.erase(Url);
    m_FontChanges++;
    if (Font)
    {
        m_FontHandles.push_back(Font);
        m_Widths.FontsChanged();
    }
}

bool
Resources::LoadFont(const std::string &Url, std::wstring &Face)
{
    std::string Data;
    HANDLE Font = nullptr;
    bool Known;

    AcquireSRWLockShared(&m_Lock);
    auto Cached = m_Fonts.find(Url);
    Known = Cached != m_Fonts.end();
    if (Known)
        Face = Cached->second;
    ReleaseSRWLockShared(&m_Lock);
    if (Known)
        return !Face.empty();

    Face.clear();
    if (Fetch(Url, Data))
        Font = InstallFont(Data, Face);
    AcquireSRWLockExclusive(&m_Lock);
    StoreFont(Url, Face, Font);
    ReleaseSRWLockExclusive(&m_Lock);
    return !Face.empty();
}

/* The caller holds the lock */
void
Resources::WantFont(const std::string &Url)
{
    if (!m_Pictures.Want(Url, true))
        return;
    m_FontsLoading.insert(Url);
    m_FontChanges++;
    SetEvent(m_Wake);
}

/* False while the font still loads */
bool
Resources::FindOrWantFont(const std::string &Url, std::wstring &Face)
{
    AcquireSRWLockExclusive(&m_Lock);
    bool Background = m_Wake && !m_Fonts.count(Url);
    if (Background)
        WantFont(Url);
    ReleaseSRWLockExclusive(&m_Lock);
    if (Background)
        return false;
    LoadFont(Url, Face);
    return true;
}

FontState
Resources::LookAtFont(const std::string &Url, bool Want)
{
    FontState State = FontState::Unknown;

    AcquireSRWLockExclusive(&m_Lock);
    auto Known = m_Fonts.find(Url);
    if (Known == m_Fonts.end() && Want && m_Wake)
        WantFont(Url);
    if (Known != m_Fonts.end())
        State = Known->second.empty() ? FontState::Failed : FontState::Loaded;
    else if (m_FontsLoading.count(Url))
        State = FontState::Loading;
    ReleaseSRWLockExclusive(&m_Lock);
    return State;
}

/* The address of a font that a script made, empty when the data is no font */
std::string
Resources::AddFont(std::string &Data)
{
    std::wstring Face;
    HANDLE Font = InstallFont(Data, Face);

    if (Face.empty())
        return {};
    AcquireSRWLockExclusive(&m_Lock);
    std::string Url = ResolveUrl("lnt-font://" + std::to_string(++m_OwnFonts) + "/", {});
    StoreFont(Url, Face, Font);
    ReleaseSRWLockExclusive(&m_Lock);
    return Url;
}

void
Resources::FailFont(const std::string &Url)
{
    AcquireSRWLockExclusive(&m_Lock);
    if (!m_Fonts.count(Url))
        StoreFont(Url, {}, nullptr);
    ReleaseSRWLockExclusive(&m_Lock);
}

size_t
Resources::FontsLoading()
{
    AcquireSRWLockShared(&m_Lock);
    size_t Count = m_FontsLoading.size();
    ReleaseSRWLockShared(&m_Lock);
    return Count;
}

size_t
Resources::FontsLoaded()
{
    AcquireSRWLockShared(&m_Lock);
    size_t Count = m_FontHandles.size();
    ReleaseSRWLockShared(&m_Lock);
    return Count;
}

unsigned
Resources::FontChanges()
{
    AcquireSRWLockShared(&m_Lock);
    unsigned Changes = m_FontChanges;
    ReleaseSRWLockShared(&m_Lock);
    return Changes;
}

size_t
Resources::WidthFont(const LOGFONTW &Font)
{
    std::wstring Key = std::to_wstring(Font.lfHeight) + L' ' + std::to_wstring(Font.lfWeight) +
                       (Font.lfItalic ? L" italic " : L" ") + Font.lfFaceName;

    AcquireSRWLockExclusive(&m_Lock);
    size_t Result = m_Widths.Font(Key);
    ReleaseSRWLockExclusive(&m_Lock);
    return Result;
}

bool
Resources::FindWidth(size_t Font, const std::string &Text, int &Width, unsigned &Generation)
{
    AcquireSRWLockShared(&m_Lock);
    bool Found = m_Widths.Find(Font, Text, Width);
    Generation = m_Widths.Generation();
    ReleaseSRWLockShared(&m_Lock);
    return Found;
}

void
Resources::AddWidth(size_t Font, const std::string &Text, int Width, unsigned Generation)
{
    AcquireSRWLockExclusive(&m_Lock);
    m_Widths.Add(Font, Text, Width, Generation);
    ReleaseSRWLockExclusive(&m_Lock);
}

std::shared_ptr<const litehtml::parsed_stylesheets>
Resources::StyleSheets()
{
    AcquireSRWLockShared(&m_Lock);
    std::shared_ptr<const litehtml::parsed_stylesheets> Result = m_StyleSheets;
    ReleaseSRWLockShared(&m_Lock);
    return Result;
}

void
Resources::KeepStyleSheets(std::shared_ptr<const litehtml::parsed_stylesheets> Parsed)
{
    AcquireSRWLockExclusive(&m_Lock);
    m_StyleSheets.swap(Parsed);
    ReleaseSRWLockExclusive(&m_Lock);
}

std::shared_ptr<litehtml::selector_matches>
Resources::ExchangeMatches(std::shared_ptr<litehtml::selector_matches> Matches)
{
    AcquireSRWLockExclusive(&m_Lock);
    m_Matches.swap(Matches);
    ReleaseSRWLockExclusive(&m_Lock);
    return Matches;
}

bool
Resources::Fetch(const std::string &Url, std::string &Data)
{
    AcquireSRWLockExclusive(&m_Lock);
    bool Taken = m_Ahead.Take(Url);
    while (!Taken && m_Ahead.Loading(Url))
        SleepConditionVariableSRW(&m_AheadDone, &m_Lock, INFINITE, 0);
    ReleaseSRWLockExclusive(&m_Lock);
    return Taken ? FetchTaken(Url, Data) : FetchNow(Url, Data);
}

bool
Resources::Waiting(const std::string &Url)
{
    AcquireSRWLockShared(&m_Lock);
    bool Result = !m_Data.count(Url) && !m_Failed.count(Url);
    ReleaseSRWLockShared(&m_Lock);
    return Result;
}

/* The number of loaders to start, each of which calls FetchNextAhead() until it returns false */
size_t
Resources::WantAhead(const std::vector<std::string> &Urls)
{
    AcquireSRWLockExclusive(&m_Lock);
    for (const auto &Url : Urls)
    {
        if (!m_Data.count(Url) && !m_Failed.count(Url))
            m_Ahead.Want(Url);
    }
    size_t Count = m_Ahead.StartLoaders();
    ReleaseSRWLockExclusive(&m_Lock);
    return Count;
}

/* Loads a file that came out of the queue and wakes those who wait for it */
bool
Resources::FetchTaken(const std::string &Url, std::string &Data)
{
    bool Fetched = false;

    try
    {
        Fetched = FetchNow(Url, Data);
    }
    catch (const std::bad_alloc &)
    {
    }
    AcquireSRWLockExclusive(&m_Lock);
    m_Ahead.Done(Url);
    ReleaseSRWLockExclusive(&m_Lock);
    WakeAllConditionVariable(&m_AheadDone);
    return Fetched;
}

bool
Resources::FetchNextAhead()
{
    std::string Url, Data;

    AcquireSRWLockExclusive(&m_Lock);
    bool Found = m_Ahead.Next(Url);
    ReleaseSRWLockExclusive(&m_Lock);
    if (Found)
        FetchTaken(Url, Data);
    return Found;
}

void
Resources::FailAhead()
{
    AcquireSRWLockExclusive(&m_Lock);
    m_Ahead.LoaderFailed();
    ReleaseSRWLockExclusive(&m_Lock);
}

void
Resources::DropAhead()
{
    AcquireSRWLockExclusive(&m_Lock);
    m_Ahead.Drop();
    ReleaseSRWLockExclusive(&m_Lock);
}

bool
Resources::FetchNow(const std::string &Url, std::string &Data)
{
    PSTR Buffer = nullptr;
    SIZE_T Length = 0;
    bool Fetched;

    if (!m_Host.Fetch || Url.find(':') == std::string::npos ||
        Url.compare(0, 6, "about:") == 0 || Url.compare(0, 5, "data:") == 0 || Url.compare(0, 11, "javascript:") == 0)
        return false;
    if (!_strnicmp(Url.c_str(), "file:", 5) &&
        (m_FileDirectory.empty() || CompareStringOrdinal(m_FileDirectory.c_str(), -1, FileDirectory(Url).c_str(), -1, TRUE) != CSTR_EQUAL))
        return false;
    AcquireSRWLockShared(&m_Lock);
    auto Cached = m_Data.find(Url);
    bool Hit = Cached != m_Data.end();
    bool Known = Hit || m_Failed.count(Url) != 0;
    if (Hit)
        Data = Cached->second;
    ReleaseSRWLockShared(&m_Lock);
    if (Known)
        return Hit;

    Fetched = m_Host.Fetch(m_Host.Context, Url.c_str(), &Buffer, &Length) && Buffer;
    if (Fetched)
    {
        Data.assign(Buffer, Length);
        if (m_Host.Free)
            m_Host.Free(m_Host.Context, Buffer);
    }
    AcquireSRWLockExclusive(&m_Lock);
    if (Fetched)
        m_Data[Url] = Data;
    else
        m_Failed[Url] = true;
    ReleaseSRWLockExclusive(&m_Lock);
    return Fetched;
}

bool
Resources::FindImage(const std::string &Url, Image &Found)
{
    bool Known;

    AcquireSRWLockShared(&m_Lock);
    auto Entry = m_Images.find(Url);
    Known = Entry != m_Images.end();
    if (Known)
    {
        Found = Entry->second;
        if (Found.Surface)
            plutovg_surface_reference(Found.Surface);
    }
    ReleaseSRWLockShared(&m_Lock);
    return Known;
}

void
Resources::AddImage(const std::string &Url, const Image &Decoded)
{
    AcquireSRWLockExclusive(&m_Lock);
    if (!m_Images.count(Url))
    {
        m_Images[Url] = Decoded;
        if (Decoded.Surface)
            plutovg_surface_reference(Decoded.Surface);
    }
    ReleaseSRWLockExclusive(&m_Lock);
}

bool
Container::Fetch(const std::string &Url, std::string &Data)
{
    return m_Cache->Fetch(Url, Data);
}

static int CALLBACK
FaceExists(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM Found)
{
    *(BOOL *)Found = TRUE;
    return 0;
}

static std::string
TrimValue(std::string Text)
{
    while (!Text.empty() && (isspace((unsigned char)Text.front()) || Text.front() == '"' || Text.front() == '\''))
        Text.erase(0, 1);
    while (!Text.empty() && (isspace((unsigned char)Text.back()) || Text.back() == '"' || Text.back() == '\''))
        Text.pop_back();
    return Text;
}

static std::vector<std::string>
SplitOutside(const std::string &Text, char Separator)
{
    std::vector<std::string> Parts;
    std::string Current;
    int Depth = 0;
    char Quote = 0;

    for (char Character : Text)
    {
        if (Quote)
        {
            if (Character == Quote)
                Quote = 0;
        }
        else if (Character == '"' || Character == '\'')
            Quote = Character;
        else if (Character == '(')
            Depth++;
        else if (Character == ')' && Depth > 0)
            Depth--;
        else if (Character == Separator && Depth == 0)
        {
            Parts.push_back(Current);
            Current.clear();
            continue;
        }
        Current += Character;
    }
    Parts.push_back(Current);
    return Parts;
}

static std::string
FunctionArgument(const std::string &Text, const char *Name)
{
    std::string Lower = LowerCase(Text);
    size_t Start = Lower.find(std::string(Name) + "(");
    size_t End;

    if (Start == std::string::npos)
        return std::string();
    Start += strlen(Name) + 1;
    End = Text.find(')', Start);
    return End == std::string::npos ? std::string() : TrimValue(Text.substr(Start, End - Start));
}

static int
CssWeight(const std::string &Value)
{
    std::string Lower = LowerCase(TrimValue(Value));

    if (Lower == "bold" || Lower == "bolder")
        return FW_BOLD;
    if (Lower.empty() || Lower == "normal" || Lower == "lighter")
        return FW_NORMAL;
    int Weight = atoi(Lower.c_str());
    return Weight >= 1 && Weight <= 1000 ? Weight : FW_NORMAL;
}

void
Container::LoadFontFaces(const std::string &Css, const std::string &BaseUrl)
{
    std::string Lower = LowerCase(Css);
    size_t At = 0;

    while ((At = Lower.find("@font-face", At)) != std::string::npos)
    {
        size_t Open = Css.find('{', At);
        size_t Close = Open == std::string::npos ? std::string::npos : Css.find('}', Open);
        std::string Family, Source, Weight, Style;

        if (Close == std::string::npos)
            break;
        for (const auto &Declaration : SplitOutside(Css.substr(Open + 1, Close - Open - 1), ';'))
        {
            size_t Colon = Declaration.find(':');
            if (Colon == std::string::npos)
                continue;
            std::string Name = LowerCase(TrimValue(Declaration.substr(0, Colon))), Value = Declaration.substr(Colon + 1);
            if (Name == "font-family")
                Family = LowerCase(TrimValue(Value));
            else if (Name == "src")
                Source = Value;
            else if (Name == "font-weight")
                Weight = Value;
            else if (Name == "font-style")
                Style = LowerCase(TrimValue(Value));
        }
        At = Close + 1;
        if (Family.empty())
            continue;
        for (const auto &Entry : SplitOutside(Source, ','))
        {
            std::string Url = FunctionArgument(Entry, "url"), Format = LowerCase(FunctionArgument(Entry, "format"));
            std::string Path = LowerCase(Url.substr(0, Url.find_first_of("?#")));
            size_t Dot = Path.rfind('.');
            std::string Extension = Dot == std::string::npos ? std::string() : Path.substr(Dot);
            bool Sfnt = Format.empty() ? (Extension == ".ttf" || Extension == ".otf" || Extension == ".woff" ||
                                          Extension == ".woff2")
                                       : (Format == "truetype" || Format == "opentype" || Format == "woff" ||
                                          Format == "woff2");
            std::wstring Face;

            if (Url.empty() || !Sfnt || Url.compare(0, 5, "data:") == 0)
                continue;
            if (!m_Cache->FindOrWantFont(Resolve(Url, BaseUrl), Face))
                break;
            if (!Face.empty())
            {
                m_FontFaces[Family].push_back({ CssWeight(Weight), Style == "italic" || Style == "oblique", Face });
                break;
            }
        }
    }
}

void
Container::LoadInlineFontFaces(const std::string &Html)
{
    std::string Lower = LowerCase(Html);
    size_t At = 0;

    while ((At = Lower.find("<style", At)) != std::string::npos)
    {
        size_t Start = Lower.find('>', At), End;
        if (Start == std::string::npos)
            break;
        End = Lower.find("</style", Start);
        if (End == std::string::npos)
            break;
        if (Lower.find("@font-face", Start) < End)
        {
            LoadFontFaces(Html.substr(Start + 1, End - Start - 1), m_BaseUrl);
        }
        At = End + 1;
    }
}

std::wstring
Container::PickFace(const std::string &Families, int &Weight, bool &Italic)
{
    auto Cached = m_Faces.find(Families);
    if (Cached != m_Faces.end())
        return Cached->second;

    std::wstring Result = Utf8ToWide(m_DefaultFont);
    size_t Start = 0;
    while (Start <= Families.size())
    {
        size_t End = Families.find(',', Start);
        std::string Name = Families.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
        Start = (End == std::string::npos) ? Families.size() + 1 : End + 1;

        while (!Name.empty() && (Name.front() == ' ' || Name.front() == '"' || Name.front() == '\''))
            Name.erase(0, 1);
        while (!Name.empty() && (Name.back() == ' ' || Name.back() == '"' || Name.back() == '\''))
            Name.pop_back();
        if (Name.empty())
            continue;

        std::string Lower = LowerCase(Name);
        auto Web = m_FontFaces.find(Lower);
        if (Web != m_FontFaces.end() && !Web->second.empty())
        {
            const FontFace *Best = &Web->second.front();
            for (const auto &Candidate : Web->second)
            {
                if ((Candidate.Italic == Italic) != (Best->Italic == Italic))
                {
                    if (Candidate.Italic == Italic)
                        Best = &Candidate;
                    continue;
                }
                if (abs(Candidate.Weight - Weight) < abs(Best->Weight - Weight))
                    Best = &Candidate;
            }
            Weight = Best->Weight;
            Italic = Best->Italic;
            return Best->Face;
        }
        if (const wchar_t *Generic = GenericFace(Lower))
        {
            Result = Generic;
            break;
        }
        if (Lower == "system-ui" || Lower == "-apple-system" || Lower == "blinkmacsystemfont" ||
            Lower == "ui-sans-serif")
        {
            break;
        }

        LOGFONTW Query = {};
        BOOL Found = FALSE;
        std::wstring Face = Utf8ToWide(Name);
        if (Face.size() >= LF_FACESIZE)
            continue;
        wcscpy(Query.lfFaceName, Face.c_str());
        Query.lfCharSet = DEFAULT_CHARSET;
        EnumFontFamiliesExW(m_MeasureDc, &Query, FaceExists, (LPARAM)&Found, 0);
        if (Found)
        {
            Result = Face;
            break;
        }
    }
    m_Faces[Families] = Result;
    return Result;
}

litehtml::uint_ptr
Container::create_font(const litehtml::font_description &Description, const litehtml::document *,
                       litehtml::font_metrics *Metrics)
{
    LOGFONTW Font = {};
    TEXTMETRICW Text = {};
    SIZE Zero = {}, X = {};
    int Weight = Description.weight;
    bool Italic = Description.style != litehtml::font_style_normal;
    std::wstring Face = PickFace(Description.family, Weight, Italic);

    Font.lfHeight = -(LONG)std::lround(Description.size.value());
    Font.lfWeight = Weight;
    Font.lfItalic = Italic;
    Font.lfUnderline = (Description.decoration_line & litehtml::text_decoration_line_underline) != 0;
    Font.lfStrikeOut = (Description.decoration_line & litehtml::text_decoration_line_line_through) != 0;
    Font.lfCharSet = DEFAULT_CHARSET;
    /* ANTIALIASED_QUALITY leaves small text jagged when the font asks for it, as Arial does below 18 pixels */
    Font.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy(Font.lfFaceName, Face.c_str(), LF_FACESIZE - 1);

    HFONT Handle = CreateFontIndirectW(&Font);
    if (!Handle)
        return 0;

    HGDIOBJ Old = SelectObject(m_MeasureDc, Handle);
    GetTextMetricsW(m_MeasureDc, &Text);
    GetTextExtentPoint32W(m_MeasureDc, L"0", 1, &Zero);
    GetTextExtentPoint32W(m_MeasureDc, L"x", 1, &X);
    SelectObject(m_MeasureDc, Old);

    if (Metrics)
    {
        Metrics->font_size = Description.size;
        Metrics->height = (int)Text.tmHeight;
        Metrics->ascent = (int)Text.tmAscent;
        Metrics->descent = (int)Text.tmDescent;
        Metrics->x_height = std::round(Text.tmAscent * 0.55f);
        Metrics->ch_width = (int)Zero.cx;
        Metrics->draw_spaces = Font.lfUnderline || Font.lfStrikeOut;
        Metrics->sub_shift = Description.size / 5;
        Metrics->super_shift = Description.size / 3;
    }
    m_Descents[(litehtml::uint_ptr)Handle] = Text.tmDescent;
    m_WidthFonts[(litehtml::uint_ptr)Handle] = m_Cache->WidthFont(Font);
    m_FontMarks[(litehtml::uint_ptr)Handle] = (DrawMark() << WideToUtf8(Font.lfFaceName) << Font.lfHeight << Font.lfWeight
                                                          << Font.lfItalic << Font.lfUnderline << Font.lfStrikeOut).Value();
    return (litehtml::uint_ptr)Handle;
}

void
Container::delete_font(litehtml::uint_ptr Font)
{
    HFONT Primary = (HFONT)Font;

    m_Reaches.clear();
    for (auto Entry = m_FallbackFonts.begin(); Entry != m_FallbackFonts.end();)
    {
        if (Entry->first.first != Primary)
        {
            ++Entry;
            continue;
        }
        if (Entry->second)
            DeleteObject(Entry->second);
        Entry = m_FallbackFonts.erase(Entry);
    }
    for (auto Entry = m_FallbackChoice.begin(); Entry != m_FallbackChoice.end();)
        Entry = Entry->first.first == Primary ? m_FallbackChoice.erase(Entry) : std::next(Entry);
    m_Descents.erase(Font);
    m_WidthFonts.erase(Font);
    DeleteObject(Primary);
}

static const wchar_t *const FallbackFaces[] = {
    L"Segoe UI Symbol", L"Segoe UI Emoji", L"Segoe UI", L"Verdana", L"FreeSans", L"Lucida Console",
    L"Courier New", L"Noto Sans JP", L"Noto Sans SC",
};

static bool
HasGlyph(HDC Dc, wchar_t Character)
{
    WORD Index = 0xFFFF;

    return GetGlyphIndicesW(Dc, &Character, 1, &Index, GGI_MARK_NONEXISTING_GLYPHS) == 1 && Index != 0xFFFF;
}

HFONT
Container::FallbackFont(HDC Dc, HFONT Font, wchar_t Character)
{
    auto Chosen = m_FallbackChoice.find({ Font, Character });
    HFONT Result = nullptr;

    if (Chosen != m_FallbackChoice.end())
        return Chosen->second;
    for (size_t Index = 0; Index < ARRAYSIZE(FallbackFaces) && !Result; Index++)
    {
        auto Cached = m_FallbackFonts.find({ Font, Index });
        HFONT Candidate;

        if (Cached != m_FallbackFonts.end())
        {
            Candidate = Cached->second;
        }
        else
        {
            LOGFONTW Log = {};
            WCHAR Face[LF_FACESIZE] = L"";
            Candidate = nullptr;
            if (GetObjectW(Font, sizeof(Log), &Log) == sizeof(Log))
            {
                wcsncpy(Log.lfFaceName, FallbackFaces[Index], LF_FACESIZE - 1);
                Candidate = CreateFontIndirectW(&Log);
            }
            if (Candidate)
            {
                HGDIOBJ Old = SelectObject(Dc, Candidate);
                GetTextFaceW(Dc, LF_FACESIZE, Face);
                SelectObject(Dc, Old);
                if (_wcsicmp(Face, FallbackFaces[Index]) != 0)
                {
                    DeleteObject(Candidate);
                    Candidate = nullptr;
                }
            }
            m_FallbackFonts[{ Font, Index }] = Candidate;
        }
        if (Candidate)
        {
            HGDIOBJ Old = SelectObject(Dc, Candidate);
            if (HasGlyph(Dc, Character))
                Result = Candidate;
            SelectObject(Dc, Old);
        }
    }
    m_FallbackChoice[{ Font, Character }] = Result;
    return Result;
}

void
Container::SplitRuns(HDC Dc, HFONT Font, const std::wstring &Text, std::vector<TextRun> &Runs)
{
    std::vector<WORD> Indices(Text.size(), 0xFFFF);
    HGDIOBJ Old = SelectObject(Dc, Font);
    bool Mapped = !Text.empty() && GetGlyphIndicesW(Dc, Text.c_str(), (int)Text.size(), Indices.data(),
                                                    GGI_MARK_NONEXISTING_GLYPHS) == Text.size();

    SelectObject(Dc, Old);
    for (size_t Index = 0; Index < Text.size(); Index++)
    {
        wchar_t Character = Text[Index];
        HFONT Use = Font;

        if (Mapped && Indices[Index] == 0xFFFF && Character > 0x20 && (Character < 0xD800 || Character > 0xDFFF))
        {
            HFONT Fallback = FallbackFont(Dc, Font, Character);
            if (Fallback)
                Use = Fallback;
        }
        if (Runs.empty() || Runs.back().Font != Use)
            Runs.push_back({ std::wstring(), Use });
        Runs.back().Text += Character;
    }
}

/* How far a letter of the font can be drawn from where it starts */
int
Container::FontReach(HFONT Font)
{
    auto Known = m_Reaches.find(Font);

    if (Known != m_Reaches.end())
        return Known->second;

    HGDIOBJ Old = SelectObject(m_MeasureDc, Font);
    UINT Size = GetOutlineTextMetricsW(m_MeasureDc, 0, nullptr);
    std::vector<BYTE> Buffer(std::max<size_t>(Size, sizeof(OUTLINETEXTMETRICW)));
    OUTLINETEXTMETRICW *Metrics = (OUTLINETEXTMETRICW *)Buffer.data();
    int Reach = 0;

    if (Size && GetOutlineTextMetricsW(m_MeasureDc, Size, Metrics))
    {
        const RECT &Box = Metrics->otmrcFontBox;
        Reach = (int)std::max({ std::abs(Box.left), std::abs(Box.top), std::abs(Box.right), std::abs(Box.bottom) });
    }
    SelectObject(m_MeasureDc, Old);
    m_Reaches[Font] = Reach;
    return Reach;
}

float
Container::TextReach(HFONT Font, const std::wstring &Text)
{
    int Reach = FontReach(Font);

    if (std::any_of(Text.begin(), Text.end(), [](wchar_t Character) { return Character > 0x7E; }))
    {
        std::vector<TextRun> Runs;

        SplitRuns(m_MeasureDc, Font, Text, Runs);
        for (const auto &Run : Runs)
            Reach = std::max(Reach, FontReach(Run.Font));
    }
    return (float)Reach;
}

litehtml::pixel_t
Container::text_width(const char *Text, litehtml::uint_ptr Font)
{
    auto Key = m_WidthFonts.find(Font);
    unsigned Generation = 0;
    int Known;

    if (Key != m_WidthFonts.end() && m_Cache->FindWidth(Key->second, Text, Known, Generation))
        return Known;

    std::wstring Wide = Utf8ToWide(Text);
    std::vector<TextRun> Runs;
    LONG Width = 0;

    SplitRuns(m_MeasureDc, (HFONT)Font, Wide, Runs);
    for (const auto &Run : Runs)
    {
        SIZE Size = {};
        HGDIOBJ Old = SelectObject(m_MeasureDc, Run.Font);
        GetTextExtentPoint32W(m_MeasureDc, Run.Text.c_str(), (int)Run.Text.size(), &Size);
        SelectObject(m_MeasureDc, Old);
        Width += Size.cx;
    }
    if (Key != m_WidthFonts.end())
        m_Cache->AddWidth(Key->second, Text, (int)Width, Generation);
    return (int)Width;
}

SurfacePtr
Container::DrawRuns(HDC Dc, const std::vector<TextRun> &Runs, const litehtml::web_color &Color, int Margin, SIZE &Origin)
{
    BITMAPINFO Info = {};
    LONG Width = 0, Ascent = 0, Descent = 0;
    void *Bits = nullptr;
    SurfacePtr Surface;
    HDC Memory = CreateCompatibleDC(Dc);

    if (!Memory)
        return nullptr;
    HGDIOBJ OldFont = GetCurrentObject(Memory, OBJ_FONT);
    for (const auto &Run : Runs)
    {
        SIZE Size = {};
        TEXTMETRICW Metrics = {};
        SelectObject(Memory, Run.Font);
        GetTextExtentPoint32W(Memory, Run.Text.c_str(), (int)Run.Text.size(), &Size);
        GetTextMetricsW(Memory, &Metrics);
        Width += Size.cx;
        Ascent = std::max(Ascent, Metrics.tmAscent);
        Descent = std::max(Descent, Metrics.tmDescent);
    }
    Origin.cx = Margin + Ascent / 2;
    Origin.cy = Margin + Ascent;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = std::min<LONG>(Width + 2 * Origin.cx, 16384);
    Info.bmiHeader.biHeight = -(Origin.cy + Descent + Margin);
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    HBITMAP Bitmap = Width > 0 && Ascent > 0 ? CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, nullptr, 0) : nullptr;
    if (Bitmap)
    {
        int Columns = Info.bmiHeader.biWidth, Rows = -Info.bmiHeader.biHeight, X = Origin.cx;
        HGDIOBJ OldBitmap = SelectObject(Memory, Bitmap);

        memset(Bits, 0, (size_t)Columns * Rows * 4);
        SetTextColor(Memory, RGB(255, 255, 255));
        SetBkMode(Memory, TRANSPARENT);
        SetTextAlign(Memory, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
        for (const auto &Run : Runs)
        {
            SIZE Size = {};
            SelectObject(Memory, Run.Font);
            ExtTextOutW(Memory, X, Origin.cy, 0, nullptr, Run.Text.c_str(), (UINT)Run.Text.size(), nullptr);
            GetTextExtentPoint32W(Memory, Run.Text.c_str(), (int)Run.Text.size(), &Size);
            X += Size.cx;
        }
        GdiFlush();
        Surface.reset(plutovg_surface_create(Columns, Rows));
        for (int Row = 0; Surface && Row < Rows; Row++)
        {
            CoverageToColor((uint32_t *)(plutovg_surface_get_data(Surface.get()) +
                                         (size_t)Row * plutovg_surface_get_stride(Surface.get())),
                            (const uint32_t *)Bits + (size_t)Row * Columns, Columns, Color);
        }
        SelectObject(Memory, OldBitmap);
        DeleteObject(Bitmap);
    }
    SelectObject(Memory, OldFont);
    DeleteDC(Memory);
    return Surface;
}

void
Container::draw_text(litehtml::uint_ptr Hdc, const char *Text, const litehtml::draw_text_opt &Options)
{
    litehtml::uint_ptr Font = Options.font;
    litehtml::web_color Color = Options.color;
    const litehtml::position &Position = Options.pos;
    DrawContext *Context = (DrawContext *)Hdc;
    std::wstring Wide = Utf8ToWide(Text);
    auto Descent = m_Descents.find(Font);
    int OffsetX = 0, OffsetY = 0;

    if (Color.alpha == 0 || Wide.empty())
        return;
    if (m_List)
    {
        m_List->Add(DrawMark() << 't' << std::string(Text) << m_FontMarks[Font] << Color << Position, Options.clip, Position,
                    std::max(Position.height.value(), TextReach((HFONT)Font, Wide)) + 2);
        return;
    }
    std::vector<TextRun> Runs;
    SplitRuns(Context->Dc, (HFONT)Font, Wide, Runs);
    int X = (int)std::lround(Position.x.value());
    int Baseline = (int)std::lround(Position.bottom().value()) - (Descent != m_Descents.end() ? Descent->second : 0);

    if (Color.alpha < 255 || !Context->Paint.IsDirect(OffsetX, OffsetY))
    {
        SIZE Origin;
        SurfacePtr Surface = DrawRuns(Context->Dc, Runs, Color, 0, Origin);
        GdiFlush();
        if (Surface)
            Context->Paint.DrawSurface(Surface.get(), (float)(X - Origin.cx), (float)(Baseline - Origin.cy), Options.clip);
        return;
    }
    SaveDC(Context->Dc);
    ClipDc(Context->Dc, Context->Paint, Options.clip);
    X += OffsetX;
    Baseline += OffsetY;
    SetTextColor(Context->Dc, RGB(Color.red, Color.green, Color.blue));
    SetBkMode(Context->Dc, TRANSPARENT);
    SetTextAlign(Context->Dc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
    for (const auto &Run : Runs)
    {
        SIZE Size = {};
        SelectObject(Context->Dc, Run.Font);
        ExtTextOutW(Context->Dc, X, Baseline, 0, nullptr, Run.Text.c_str(), (UINT)Run.Text.size(), nullptr);
        GetTextExtentPoint32W(Context->Dc, Run.Text.c_str(), (int)Run.Text.size(), &Size);
        X += Size.cx;
    }
    RestoreDC(Context->Dc, -1);
}

void
Container::draw_text_shadow(litehtml::uint_ptr Hdc, const char *Text, const litehtml::text_shadow_paint &Shadow,
                            const litehtml::draw_text_opt &Options)
{
    DrawContext *Context = (DrawContext *)Hdc;
    std::wstring Wide = Utf8ToWide(Text);
    auto Descent = m_Descents.find(Options.font);
    float Deviation = std::min(Shadow.blur.value() / 2, MaximumBlur);
    std::vector<TextRun> Runs;
    SIZE Origin;

    if (Shadow.color.alpha == 0 || Wide.empty())
        return;
    if (m_List)
    {
        litehtml::position Place = Options.pos;

        Place.x += Shadow.x;
        Place.y += Shadow.y;
        m_List->Add(DrawMark() << 's' << std::string(Text) << m_FontMarks[Options.font] << Shadow.color << Shadow.blur << Place,
                    Options.clip, Place, Place.height.value() + std::ceil(Deviation * 3) + 2);
        return;
    }
    SplitRuns(Context->Dc, (HFONT)Options.font, Wide, Runs);
    SurfacePtr Surface = DrawRuns(Context->Dc, Runs, Shadow.color, (int)std::ceil(Deviation * 3), Origin);
    if (!Surface)
        return;
    if (Deviation > 0)
    {
        plutovg_surface_blur(Surface.get(), 0, 0, plutovg_surface_get_width(Surface.get()),
                             plutovg_surface_get_height(Surface.get()), Deviation, Deviation);
    }
    GdiFlush();
    Context->Paint.DrawSurface(Surface.get(), (Options.pos.x + Shadow.x).value() - Origin.cx,
                               (Options.pos.bottom() + Shadow.y).value() -
                                   (Descent != m_Descents.end() ? Descent->second : 0) - Origin.cy,
                               Options.clip);
}

litehtml::pixel_t
Container::pt_to_px(float Points) const
{
    return Points * m_Dpi / 72.0f;
}

litehtml::pixel_t
Container::get_default_font_size() const
{
    return 16.0f * m_Dpi / 96.0f;
}

const char *
Container::get_default_font_name() const
{
    return m_DefaultFont.c_str();
}

static void
MarkImage(DrawMark &Mark, litehtml::uint_ptr Id)
{
    const Image *Found = (const Image *)Id;

    Mark << Id << (Found ? (litehtml::uint_ptr)Found->Surface : 0) << (Found ? Found->Width : 0) << (Found ? Found->Height : 0);
}

void
Container::ListDrawing(litehtml::document &Document, int ScrollY, int Width, int Height, DrawList &List)
{
    litehtml::position Clip(0, 0, (litehtml::pixel_t)Width, (litehtml::pixel_t)Height);

    List.Add(DrawMark() << m_Cache->FontsLoaded());
    m_List = &List;
    try
    {
        Document.draw(0, 0, (litehtml::pixel_t)-ScrollY, &Clip);
    }
    catch (...)
    {
        m_List = nullptr;
        throw;
    }
    m_List = nullptr;
}

void
Container::draw_list_marker(litehtml::uint_ptr Hdc, const litehtml::list_marker &Marker,
                            const litehtml::clipping *Clip)
{
    if (m_List)
    {
        DrawMark Mark;

        Mark << 'l' << Marker.marker_type << Marker.color << Marker.pos;
        if (Marker.image_id)
            MarkImage(Mark, *Marker.image_id);
        m_List->Add(Mark, Clip, Marker.pos, 2);
        return;
    }
    GdiFlush();
    DrawContext *Context = (DrawContext *)Hdc;
    Painter &Paint = Context->Paint;
    plutovg_canvas_t *Canvas = Paint.Canvas();
    const litehtml::position &Box = Marker.pos;

    if (Marker.image_id && ((const Image *)*Marker.image_id)->Surface)
    {
        litehtml::background_layer Layer;
        Layer.border_box = Layer.clip_box = Layer.origin_box = Box;
        Layer.repeat = litehtml::background_repeat_no_repeat;
        draw_image(Hdc, Layer, *Marker.image_id, Clip);
        return;
    }

    plutovg_canvas_save(Canvas);
    Paint.Clip(Clip);
    SetColor(Canvas, Marker.color);
    switch (Marker.marker_type)
    {
        case litehtml::list_style_type_circle:
            plutovg_canvas_ellipse(Canvas, Box.x + Box.width / 2, Box.y + Box.height / 2, Box.width / 2 - 0.5f,
                                   Box.height / 2 - 0.5f);
            plutovg_canvas_set_line_width(Canvas, 1.0f);
            plutovg_canvas_stroke(Canvas);
            break;
        case litehtml::list_style_type_square:
            plutovg_canvas_fill_rect(Canvas, Box.x, Box.y, Box.width, Box.height);
            break;
        case litehtml::list_style_type_none:
            break;
        case litehtml::list_style_type_disc:
            plutovg_canvas_ellipse(Canvas, Box.x + Box.width / 2, Box.y + Box.height / 2, Box.width / 2, Box.height / 2);
            plutovg_canvas_fill(Canvas);
            break;
        default:
            break;
    }
    plutovg_canvas_restore(Canvas);
}

static bool
LooksLikeSvg(const std::string &Data, const std::string &Url)
{
    size_t Index = 0;

    while (Index < Data.size() && Index < 512 && (Data[Index] == ' ' || Data[Index] == '\r' || Data[Index] == '\n' ||
                                                   Data[Index] == '\t' || (unsigned char)Data[Index] == 0xEF ||
                                                   (unsigned char)Data[Index] == 0xBB || (unsigned char)Data[Index] == 0xBF))
    {
        Index++;
    }
    if (Data.compare(Index, 4, "<svg") == 0)
        return true;
    if (Data.compare(Index, 5, "<?xml") == 0 && Data.find("<svg", Index) != std::string::npos)
        return true;
    std::string Path = Url.substr(0, Url.find_first_of("?#"));
    return Path.size() > 4 && Path.compare(Path.size() - 4, 4, ".svg") == 0;
}

static Image
DecodeSvg(const std::string &Data)
{
    Image Result;
    auto Document = lunasvg::Document::loadFromData(Data.data(), Data.size());
    if (!Document)
        return Result;

    float Width = Document->width(), Height = Document->height();
    if (Width <= 0 || Height <= 0)
    {
        Width = 300;
        Height = 150;
    }
    Result.Width = (int)std::ceil(Width);
    Result.Height = (int)std::ceil(Height);

    lunasvg::Bitmap Bitmap = Document->renderToBitmap(Result.Width * 2, Result.Height * 2);
    if (Bitmap.isNull())
        return Image();
    Result.Surface = plutovg_surface_create(Bitmap.width(), Bitmap.height());
    if (!Result.Surface)
        return Image();
    for (int Row = 0; Row < Bitmap.height(); Row++)
    {
        memcpy(plutovg_surface_get_data(Result.Surface) + Row * plutovg_surface_get_stride(Result.Surface),
               Bitmap.data() + Row * Bitmap.stride(), Bitmap.width() * 4);
    }
    return Result;
}

static Image
DecodeRaster(const std::string &Data)
{
    Image Result;
    IWICImagingFactory *Factory = nullptr;
    IStream *Stream = nullptr;
    IWICBitmapDecoder *Decoder = nullptr;
    IWICBitmapFrameDecode *Frame = nullptr;
    IWICFormatConverter *Converter = nullptr;
    UINT Width = 0, Height = 0;

    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                (void **)&Factory)))
    {
        return Result;
    }
    Stream = SHCreateMemStream((const BYTE *)Data.data(), (UINT)Data.size());
    if (Stream && SUCCEEDED(Factory->CreateDecoderFromStream(Stream, nullptr, WICDecodeMetadataCacheOnDemand, &Decoder)) &&
        SUCCEEDED(Decoder->GetFrame(0, &Frame)) && SUCCEEDED(Factory->CreateFormatConverter(&Converter)) &&
        SUCCEEDED(Converter->Initialize(Frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(Converter->GetSize(&Width, &Height)) && Width > 0 && Height > 0 && Width <= 16384 && Height <= 16384)
    {
        Result.Surface = plutovg_surface_create((int)Width, (int)Height);
        if (Result.Surface &&
            SUCCEEDED(Converter->CopyPixels(nullptr, (UINT)plutovg_surface_get_stride(Result.Surface),
                                            (UINT)(plutovg_surface_get_stride(Result.Surface) * Height),
                                            plutovg_surface_get_data(Result.Surface))))
        {
            Result.Width = (int)Width;
            Result.Height = (int)Height;
        }
        else if (Result.Surface)
        {
            plutovg_surface_destroy(Result.Surface);
            Result.Surface = nullptr;
        }
    }
    if (Converter)
        Converter->Release();
    if (Frame)
        Frame->Release();
    if (Decoder)
        Decoder->Release();
    if (Stream)
        Stream->Release();
    Factory->Release();
    return Result;
}

/* The caller owns a reference to the surface */
Image
Resources::LoadImageData(const std::string &Url)
{
    std::string Data;
    Image Result;

    AcquireSRWLockExclusive(&m_Lock);
    while (m_Loading.count(Url))
        SleepConditionVariableSRW(&m_Loaded, &m_Lock, INFINITE, 0);
    bool Known = m_Images.count(Url) != 0;
    if (!Known)
        m_Loading.insert(Url);
    ReleaseSRWLockExclusive(&m_Lock);
    if (Known)
    {
        FindImage(Url, Result);
        return Result;
    }
    try
    {
        if ((IsDataUrl(Url) ? DecodeDataUrl(Url, Data) : Fetch(Url, Data)) && !Data.empty())
            Result = LooksLikeSvg(Data, Url) ? DecodeSvg(Data) : DecodeRaster(Data);
        AddImage(Url, Result);
    }
    catch (const std::bad_alloc &)
    {
    }
    AcquireSRWLockExclusive(&m_Lock);
    m_Loading.erase(Url);
    ReleaseSRWLockExclusive(&m_Lock);
    WakeAllConditionVariable(&m_Loaded);
    return Result;
}

bool
Resources::LoadInBackground(HANDLE Wake)
{
    HANDLE Copy = nullptr;

    if (!DuplicateHandle(GetCurrentProcess(), Wake, GetCurrentProcess(), &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return false;
    AcquireSRWLockExclusive(&m_Lock);
    std::swap(m_Wake, Copy);
    ReleaseSRWLockExclusive(&m_Lock);
    if (Copy)
        CloseHandle(Copy);
    return true;
}

bool
Resources::FindOrWant(const std::string &Url, Image &Found)
{
    if (FindImage(Url, Found))
        return true;
    AcquireSRWLockExclusive(&m_Lock);
    bool Background = m_Wake && !IsDataUrl(Url);
    if (Background && m_Pictures.Want(Url))
        SetEvent(m_Wake);
    ReleaseSRWLockExclusive(&m_Lock);
    if (Background)
        return false;
    Found = LoadImageData(Url);
    return true;
}

bool
Resources::NextPicture(std::string &Url, bool &Font)
{
    AcquireSRWLockExclusive(&m_Lock);
    bool Found = m_Pictures.Next(GetTickCount64(), Url, Font);
    ReleaseSRWLockExclusive(&m_Lock);
    return Found;
}

bool
Resources::FinishPicture()
{
    AcquireSRWLockExclusive(&m_Lock);
    bool Draw = m_Pictures.Finish(GetTickCount64());
    ReleaseSRWLockExclusive(&m_Lock);
    return Draw;
}

/* The pictures that were not there yet when the document asked for them */
void
Container::LookForImages()
{
    for (auto &Entry : m_Images)
    {
        if (!Entry.second.Surface)
            m_Cache->FindImage(Entry.first, Entry.second);
    }
}

litehtml::uint_ptr
Container::load_image(const std::string &Source, const std::string &BaseUrl, bool)
{
    std::string Url = IsDataUrl(Source) ? Source : Resolve(Source, BaseUrl);
    auto Entry = m_Images.find(Url);

    if (Entry == m_Images.end())
    {
        Image Found;

        m_Cache->FindOrWant(Url, Found);
        Entry = m_Images.emplace(Url, Found).first;
    }
    return (litehtml::uint_ptr)&Entry->second;
}

void
Container::get_image_size(litehtml::uint_ptr Id, litehtml::size &Size)
{
    const Image *Found = (const Image *)Id;

    Size.width = Found ? Found->Width : 0;
    Size.height = Found ? Found->Height : 0;
}

void
Container::draw_image(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer, litehtml::uint_ptr Id,
                      const litehtml::clipping *Clip)
{
    if (m_List)
    {
        DrawMark Mark;

        MarkImage(Mark << 'i' << Layer, Id);
        m_List->Add(Mark, Clip, Layer.border_box, 1);
        return;
    }
    GdiFlush();
    DrawContext *Context = (DrawContext *)Hdc;
    Painter &Paint = Context->Paint;
    plutovg_canvas_t *Canvas = Paint.Canvas();
    const Image *Found = (const Image *)Id;
    const litehtml::position &Origin = Layer.origin_box;
    plutovg_matrix_t Matrix;

    if (!Found || !Found->Surface || Origin.width.value() <= 0 || Origin.height.value() <= 0)
        return;

    plutovg_canvas_save(Canvas);
    Paint.Clip(Clip);
    plutovg_canvas_clip_rect(Canvas, Layer.clip_box.x, Layer.clip_box.y, Layer.clip_box.width, Layer.clip_box.height);
    RoundedRect(Canvas, Layer.border_box, Layer.border_radius);
    plutovg_canvas_clip(Canvas);

    plutovg_matrix_init_translate(&Matrix, Origin.x, Origin.y);
    plutovg_matrix_scale(&Matrix, Origin.width / plutovg_surface_get_width(Found->Surface),
                         Origin.height / plutovg_surface_get_height(Found->Surface));
    plutovg_canvas_set_texture(Canvas, Found->Surface,
                               Layer.repeat == litehtml::background_repeat_no_repeat ? PLUTOVG_TEXTURE_TYPE_PLAIN
                                                                                     : PLUTOVG_TEXTURE_TYPE_TILED,
                               1.0f, &Matrix);
    switch (Layer.repeat)
    {
        case litehtml::background_repeat_no_repeat:
            plutovg_canvas_fill_rect(Canvas, Origin.x, Origin.y, Origin.width, Origin.height);
            break;
        case litehtml::background_repeat_repeat_x:
            plutovg_canvas_fill_rect(Canvas, Layer.clip_box.x, Origin.y, Layer.clip_box.width, Origin.height);
            break;
        case litehtml::background_repeat_repeat_y:
            plutovg_canvas_fill_rect(Canvas, Origin.x, Layer.clip_box.y, Origin.width, Layer.clip_box.height);
            break;
        default:
            plutovg_canvas_fill_rect(Canvas, Layer.clip_box.x, Layer.clip_box.y, Layer.clip_box.width,
                                     Layer.clip_box.height);
            break;
    }
    plutovg_canvas_restore(Canvas);
}

void
Container::draw_solid_fill(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                           const litehtml::web_color &Color, const litehtml::clipping *Clip)
{
    if (m_List)
    {
        DrawMark Mark;

        Mark << 'f' << Color;
        if (IsSquare(Layer.border_radius))
            Mark << m_List->Seen(Layer.border_box, 1) << m_List->Seen(Layer.clip_box, 1);
        else
            Mark << Layer.border_box << Layer.border_radius << Layer.clip_box;
        m_List->Add(Mark, Clip, Layer.border_box, 1);
        return;
    }
    GdiFlush();
    Painter &Paint = ((DrawContext *)Hdc)->Paint;
    plutovg_canvas_t *Canvas = Paint.Canvas();

    if (Color.alpha == 0)
        return;
    plutovg_canvas_save(Canvas);
    Paint.Clip(Clip);
    plutovg_canvas_clip_rect(Canvas, Layer.clip_box.x, Layer.clip_box.y, Layer.clip_box.width, Layer.clip_box.height);
    SetColor(Canvas, Color);
    RoundedRect(Canvas, Layer.border_box, Layer.border_radius);
    plutovg_canvas_fill(Canvas);
    plutovg_canvas_restore(Canvas);
}

void
Container::draw_scrollbar(litehtml::uint_ptr Hdc, litehtml::scrollbar_type Type, const litehtml::position &Track,
                          const litehtml::position &Thumb, const litehtml::web_color &TrackColor,
                          const litehtml::web_color &ThumbColor, const litehtml::clipping *Clip)
{
    if (m_List)
    {
        m_List->Add(DrawMark() << 'b' << Type << Track << TrackColor, Clip, Track, 1);
        m_List->Add(DrawMark() << 'h' << Thumb << ThumbColor, Clip, Thumb, 1);
        return;
    }
    GdiFlush();
    Painter &Paint = ((DrawContext *)Hdc)->Paint;
    plutovg_canvas_t *Canvas = Paint.Canvas();
    float Radius = std::min(Thumb.width, Thumb.height).value() / 2;

    plutovg_canvas_save(Canvas);
    Paint.Clip(Clip);
    if (Type == litehtml::scrollbar_vertical || Type == litehtml::scrollbar_horizontal)
    {
        SetColor(Canvas, TrackColor);
        plutovg_canvas_rect(Canvas, Track.x, Track.y, Track.width, Track.height);
        plutovg_canvas_fill(Canvas);
    }
    SetColor(Canvas, ThumbColor);
    plutovg_canvas_round_rect(Canvas, Thumb.x, Thumb.y, Thumb.width, Thumb.height, Radius, Radius);
    plutovg_canvas_fill(Canvas);
    plutovg_canvas_restore(Canvas);
}

void
Container::draw_linear_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                                const litehtml::background_layer::linear_gradient &Gradient,
                                const litehtml::clipping *Clip)
{
    if (m_List)
    {
        m_List->Add(DrawMark() << 'g' << Layer << Gradient << Gradient.start << Gradient.end, Clip, Layer.border_box, 1);
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.DrawLinearGradient(Layer, Gradient, Clip);
}

void
Container::draw_radial_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                                const litehtml::background_layer::radial_gradient &Gradient,
                                const litehtml::clipping *Clip)
{
    if (m_List)
    {
        m_List->Add(DrawMark() << 'r' << Layer << Gradient << Gradient.position << Gradient.radius, Clip, Layer.border_box, 1);
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.DrawRadialGradient(Layer, Gradient, Clip);
}

void
Container::draw_conic_gradient(litehtml::uint_ptr Hdc, const litehtml::background_layer &Layer,
                               const litehtml::background_layer::conic_gradient &Gradient,
                               const litehtml::clipping *Clip)
{
    if (m_List)
    {
        m_List->Add(DrawMark() << 'n' << Layer << Gradient << Gradient.position << Gradient.angle << Gradient.radius,
                    Clip, Layer.border_box, 1);
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.DrawConicGradient(Layer, Gradient, Clip);
}

void
Container::draw_box_shadow(litehtml::uint_ptr Hdc, const litehtml::position &Box, const litehtml::border_radiuses &Radius,
                           const litehtml::shadow_paint &Shadow, const litehtml::clipping *Clip)
{
    if (m_List)
    {
        litehtml::position Shape = Box;

        if (!Shadow.inset)
        {
            Shape.x += Shadow.x;
            Shape.y += Shadow.y;
        }
        m_List->Add(DrawMark() << 'w' << Box << Radius << Shadow.x << Shadow.y << Shadow.blur << Shadow.spread << Shadow.color
                               << Shadow.inset,
                    Clip, Shape, std::fabs(Shadow.spread.value()) + std::ceil(Shadow.blur.value() * 1.5f) + 4);
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.DrawBoxShadow(Box, Radius, Shadow, Clip);
}

litehtml::uint_ptr
Container::svg_load(const char *Code)
{
    std::unique_ptr<SvgImage> Loaded = SvgImage::Load(Code);

    if (!Loaded)
        return 0;
    m_Drawings.push_back(std::move(Loaded));
    return (litehtml::uint_ptr)m_Drawings.back().get();
}

litehtml::size
Container::svg_size(litehtml::uint_ptr Id)
{
    return ((SvgImage *)Id)->Size();
}

void
Container::svg_draw(litehtml::uint_ptr Hdc, litehtml::uint_ptr Id, const litehtml::position &Position,
                    const litehtml::web_color &Color, const litehtml::svg_paint &Fill, const litehtml::clipping *Clip)
{
    if (m_List)
    {
        m_List->Add(DrawMark() << 'v' << ((SvgImage *)Id)->Code() << Position << Color << Fill.type << Fill.color << Fill.url,
                    Clip, Position, 1);
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.DrawSvg(*(SvgImage *)Id, Position, Color, Fill, Clip);
}

static bool
Visible(const litehtml::border &Side)
{
    return Side.width.value() > 0 && Side.style != litehtml::border_style_none && Side.style != litehtml::border_style_hidden &&
           Side.color.alpha > 0;
}

void
Container::draw_borders(litehtml::uint_ptr Hdc, const litehtml::borders &Borders, const litehtml::position &Position,
                        bool, const litehtml::clipping *Clip)
{
    if (m_List)
    {
        float Widest = std::max(std::max(Borders.left.width, Borders.right.width), std::max(Borders.top.width, Borders.bottom.width)).value();

        m_List->Add(DrawMark() << 'o' << Borders << (IsSquare(Borders.radius) ? m_List->Seen(Position, Widest + 1) : Position), Clip,
                    Position, 1);
        return;
    }
    GdiFlush();
    Painter &Paint = ((DrawContext *)Hdc)->Paint;
    plutovg_canvas_t *Canvas = Paint.Canvas();
    const litehtml::border *Sides[4] = { &Borders.top, &Borders.right, &Borders.bottom, &Borders.left };
    float x = Position.x, y = Position.y, w = Position.width, h = Position.height;
    float lw = Borders.left.width, tw = Borders.top.width, rw = Borders.right.width, bw = Borders.bottom.width;
    bool Uniform = true;

    for (int Index = 1; Index < 4; Index++)
    {
        if (Visible(*Sides[Index]) != Visible(*Sides[0]) ||
            memcmp(&Sides[Index]->color, &Sides[0]->color, sizeof(Sides[0]->color)) != 0)
        {
            Uniform = false;
        }
    }

    plutovg_canvas_save(Canvas);
    Paint.Clip(Clip);
    if (Uniform && Visible(Borders.top))
    {
        litehtml::position Inner(x + lw, y + tw, w - lw - rw, h - tw - bw);
        litehtml::border_radiuses InnerRadius = Borders.radius;

        InnerRadius.top_left_x = std::max<float>(0, InnerRadius.top_left_x - lw);
        InnerRadius.top_left_y = std::max<float>(0, InnerRadius.top_left_y - tw);
        InnerRadius.top_right_x = std::max<float>(0, InnerRadius.top_right_x - rw);
        InnerRadius.top_right_y = std::max<float>(0, InnerRadius.top_right_y - tw);
        InnerRadius.bottom_right_x = std::max<float>(0, InnerRadius.bottom_right_x - rw);
        InnerRadius.bottom_right_y = std::max<float>(0, InnerRadius.bottom_right_y - bw);
        InnerRadius.bottom_left_x = std::max<float>(0, InnerRadius.bottom_left_x - lw);
        InnerRadius.bottom_left_y = std::max<float>(0, InnerRadius.bottom_left_y - bw);
        SetColor(Canvas, Borders.top.color);
        plutovg_canvas_set_fill_rule(Canvas, PLUTOVG_FILL_RULE_EVEN_ODD);
        RoundedRect(Canvas, Position, Borders.radius);
        if (Inner.width.value() > 0 && Inner.height.value() > 0)
            RoundedRect(Canvas, Inner, InnerRadius);
        plutovg_canvas_fill(Canvas);
    }
    else
    {
        const float Quads[4][8] =
        {
            { x, y, x + w, y, x + w - rw, y + tw, x + lw, y + tw },
            { x + w, y, x + w, y + h, x + w - rw, y + h - bw, x + w - rw, y + tw },
            { x + w, y + h, x, y + h, x + lw, y + h - bw, x + w - rw, y + h - bw },
            { x, y + h, x, y, x + lw, y + tw, x + lw, y + h - bw },
        };
        for (int Index = 0; Index < 4; Index++)
        {
            if (!Visible(*Sides[Index]))
                continue;
            SetColor(Canvas, Sides[Index]->color);
            plutovg_canvas_move_to(Canvas, Quads[Index][0], Quads[Index][1]);
            plutovg_canvas_line_to(Canvas, Quads[Index][2], Quads[Index][3]);
            plutovg_canvas_line_to(Canvas, Quads[Index][4], Quads[Index][5]);
            plutovg_canvas_line_to(Canvas, Quads[Index][6], Quads[Index][7]);
            plutovg_canvas_close_path(Canvas);
            plutovg_canvas_fill(Canvas);
        }
    }
    plutovg_canvas_restore(Canvas);
}

void
Container::set_caption(const char *)
{
}

void
Container::set_base_url(const char *BaseUrl)
{
    if (BaseUrl && *BaseUrl)
        m_BaseUrl = Resolve(BaseUrl, m_DocumentUrl);
}

void
Container::link(const std::shared_ptr<litehtml::document> &, const litehtml::element::ptr &)
{
}

void
Container::on_anchor_click(const char *Url, const litehtml::element::ptr &)
{
    if (Url && m_ClickHandler)
        m_ClickHandler(m_ClickContext, Url);
}

void
Container::on_mouse_event(const litehtml::element::ptr &, litehtml::mouse_event)
{
}

void
Container::set_cursor(const char *Cursor)
{
    m_Cursor = LoadCursorW(nullptr, (Cursor && strcmp(Cursor, "pointer") == 0) ? IDC_HAND : IDC_ARROW);
}

void
Container::transform_text(std::string &Text, litehtml::text_transform Transform)
{
    std::wstring Wide = Utf8ToWide(Text);

    if (Wide.empty())
        return;
    switch (Transform)
    {
        case litehtml::text_transform_uppercase:
            CharUpperBuffW(&Wide[0], (DWORD)Wide.size());
            break;
        case litehtml::text_transform_lowercase:
            CharLowerBuffW(&Wide[0], (DWORD)Wide.size());
            break;
        case litehtml::text_transform_capitalize:
            CharUpperBuffW(&Wide[0], 1);
            break;
        default:
            return;
    }
    Text = WideToUtf8(Wide);
}

void
Container::import_css(std::string &Text, const std::string &Url, std::string &BaseUrl)
{
    std::string Resolved = Resolve(Url, BaseUrl);

    Text.clear();
    if (Fetch(Resolved, Text))
    {
        BaseUrl = Resolved;
        LoadFontFaces(Text, Resolved);
    }
}

void
Container::import_css_ahead(const std::vector<std::string> &Urls, const std::string &BaseUrl)
{
    std::string Base = BaseUrl.empty() ? m_BaseUrl : Resolve(BaseUrl, m_DocumentUrl);
    std::vector<std::string> Files;

    for (const auto &Url : Urls)
    {
        std::string Address = WebAddress(Url, Base);

        if (!Address.empty())
            Files.push_back(std::move(Address));
    }
    LoadAhead(m_Cache, Files);
}

std::shared_ptr<const litehtml::parsed_stylesheets>
Container::get_parsed_stylesheets()
{
    return m_Cache->StyleSheets();
}

void
Container::keep_parsed_stylesheets(const std::shared_ptr<const litehtml::parsed_stylesheets> &Parsed)
{
    m_Cache->KeepStyleSheets(Parsed);
}

std::shared_ptr<litehtml::selector_matches>
Container::exchange_selector_matches(const std::shared_ptr<litehtml::selector_matches> &Matches)
{
    return m_Cache->ExchangeMatches(Matches);
}

void
Container::push_opacity(litehtml::uint_ptr Hdc, float Opacity)
{
    const plutovg_rect_t Nothing = {};

    if (m_List)
    {
        m_List->BeginGroup(DrawMark() << 'a' << Opacity, false);
        return;
    }
    GdiFlush();
    m_Opacities.push_back(Opacity);
    ((DrawContext *)Hdc)->Paint.PushGroup(Opacity > 0 ? nullptr : &Nothing);
}

void
Container::pop_opacity(litehtml::uint_ptr Hdc)
{
    if (m_List)
    {
        m_List->EndGroup();
        return;
    }
    ((DrawContext *)Hdc)->Paint.PopGroup(m_Opacities.back());
    m_Opacities.pop_back();
}

void
Container::push_mask(litehtml::uint_ptr Hdc, const std::vector<litehtml::mask_layer> &Layers)
{
    if (m_List)
    {
        m_List->BeginGroup(DrawMark() << 'k' << Layers.size(), true);
        for (const litehtml::mask_layer &Layer : Layers)
        {
            litehtml::background Source;
            litehtml::background_layer Place;

            MaskSource(Layer, Source, Place);
            m_List->Add(DrawMark() << 'p' << Layer.mode << Layer.composite, nullptr, Place.clip_box, 0);
            Source.draw_layer(0, 0, Place, this, nullptr);
        }
        m_List->EndMask();
        return;
    }
    GdiFlush();
    ((DrawContext *)Hdc)->Paint.PushMask(Layers);
}

void
Container::pop_mask(litehtml::uint_ptr Hdc)
{
    if (m_List)
    {
        m_List->EndGroup();
        return;
    }
    DrawContext *Context = (DrawContext *)Hdc;

    Context->Paint.PopMask([this, Context](Painter &Paint, const litehtml::background &Source,
                                           const litehtml::background_layer &Layer)
    {
        DrawContext Inner = { Context->Dc, Paint };
        Source.draw_layer((litehtml::uint_ptr)&Inner, 0, Layer, this, nullptr);
    });
}

void
Container::push_transform(litehtml::uint_ptr Hdc, const litehtml::transform_matrix &Matrix)
{
    if (m_List)
    {
        m_List->BeginTransform(Matrix);
        return;
    }
    ((DrawContext *)Hdc)->Paint.PushTransform(Matrix);
}

void
Container::pop_transform(litehtml::uint_ptr Hdc)
{
    if (m_List)
    {
        m_List->EndTransform();
        return;
    }
    ((DrawContext *)Hdc)->Paint.PopTransform();
}

void
Container::get_viewport(litehtml::position &Viewport) const
{
    Viewport = litehtml::position(0, 0, (litehtml::pixel_t)m_ViewportWidth, (litehtml::pixel_t)m_ViewportHeight);
}

class Body : public litehtml::el_body
{
public:
    explicit Body(const std::shared_ptr<litehtml::document> &Document) : el_body(Document)
    {
    }

    void parse_attributes() override
    {
        const char *Value = get_attr("bgcolor");

        if (Value)
            m_style.add_property(litehtml::_background_color_, Value, "", false, get_document()->container());
        Value = get_attr("background");
        if (Value)
            m_style.add_property(litehtml::_background_image_, std::string("url('") + Value + "')");
        Value = get_attr("text");
        if (Value)
            m_style.add_property(litehtml::_color_, Value, "", false, get_document()->container());
        el_body::parse_attributes();
    }
};

litehtml::element::ptr
Container::create_element(const char *TagName, const litehtml::string_map &Attributes,
                          const std::shared_ptr<litehtml::document> &Document)
{
    litehtml::element::ptr Element;

    if (TagName && (strcmp(TagName, "input") == 0 || strcmp(TagName, "select") == 0 || strcmp(TagName, "textarea") == 0))
        Element = std::make_shared<Control>(Document);
    else if (TagName && strcmp(TagName, "button") == 0)
        Element = std::make_shared<ButtonBox>(Document);
    else if (TagName && strcmp(TagName, "iframe") == 0)
        Element = std::make_shared<FrameBox>(Document);
    else if (TagName && strcmp(TagName, "body") == 0)
        Element = std::make_shared<Body>(Document);
    if (m_InDefaultElement || !Attributes.count("data-lnt-target"))
        return Element;
    if (!Element)
    {
        m_InDefaultElement = true;
        Element = Document->create_element(TagName, Attributes);
        m_InDefaultElement = false;
    }
    if (Element)
        Element->set_pseudo_class(litehtml::_id("target"), true);
    return Element;
}

void
Container::get_media_features(litehtml::media_features &Media) const
{
    Media.type = litehtml::media_type_screen;
    Media.width = (litehtml::pixel_t)m_ViewportWidth;
    Media.height = (litehtml::pixel_t)m_ViewportHeight;
    Media.device_width = (litehtml::pixel_t)GetSystemMetrics(SM_CXSCREEN);
    Media.device_height = (litehtml::pixel_t)GetSystemMetrics(SM_CYSCREEN);
    Media.color = 8;
    Media.color_index = 256;
    Media.monochrome = 0;
    Media.resolution = (litehtml::pixel_t)m_Dpi;
    Media.hover = Media.any_hover = litehtml::media_hover_hover;
    Media.pointer = Media.any_pointer = litehtml::media_pointer_fine;
}

void
Container::get_language(std::string &Language, std::string &Culture) const
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH] = L"";
    std::string Locale;

    if (GetUserDefaultLocaleName(Name, LOCALE_NAME_MAX_LENGTH))
        Locale = WideToUtf8(Name);
    size_t Dash = Locale.find('-');
    Language = Locale.substr(0, Dash);
    Culture = Dash == std::string::npos ? std::string() : Locale.substr(Dash + 1);
}

}
