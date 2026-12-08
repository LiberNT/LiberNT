/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LiberNT default visual styles: theme file resources, properties and part drawing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <uxtheme.h>
#include <wincodec.h>

#include <cstdlib>
#include <cwctype>
#include <new>

struct LntThemeBitmap
{
    HBITMAP Bitmap;
    BOOL HasAlpha;
    BOOL HasDefaultTransparent;
};

struct _LNT_MSSTYLES
{
    HMODULE Module;
    std::map<std::wstring, std::map<std::wstring, std::wstring>> Sections;
    std::map<std::wstring, LntThemeBitmap> Bitmaps;
    std::map<std::wstring, bool> Classes;
    std::vector<std::pair<std::wstring, std::wstring>> Metrics;
};

namespace
{

LONG DrawCount;
LONG ValueCount;
LONG BitmapCount;

std::wstring
Upper(const std::wstring &Text)
{
    std::wstring Result = Text;

    for (auto &Character : Result)
        Character = (wchar_t)towupper(Character);
    return Result;
}

std::wstring
TrimWide(const std::wstring &Text)
{
    size_t First = Text.find_first_not_of(L" \t\r\n\f\v");
    size_t Last;

    if (First == std::wstring::npos)
        return std::wstring();
    Last = Text.find_last_not_of(L" \t\r\n\f\v");
    return Text.substr(First, Last - First + 1);
}

std::vector<std::wstring>
ResourceStrings(HMODULE Module, PCWSTR Type)
{
    std::vector<std::wstring> Result;
    HRSRC Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), Type);
    HGLOBAL Data;
    const WCHAR *Text;
    DWORD Size;

    if (!Resource || !(Data = LoadResource(Module, Resource)) || !(Text = (const WCHAR *)LockResource(Data)))
        return Result;
    Size = SizeofResource(Module, Resource) / sizeof(WCHAR);
    for (DWORD i = 0; i < Size && Text[i];)
    {
        std::wstring Item(Text + i);

        Result.push_back(Item);
        i += (DWORD)Item.size() + 1;
    }
    return Result;
}

size_t
FindName(const std::vector<std::wstring> &Names, PCWSTR Name)
{
    for (size_t i = 0; Name && i < Names.size(); i++)
    {
        if (!lstrcmpiW(Names[i].c_str(), Name))
            return i;
    }
    return 0;
}

void
ParseIni(const WCHAR *Text, size_t Length, std::map<std::wstring, std::map<std::wstring, std::wstring>> &Sections,
         std::vector<std::pair<std::wstring, std::wstring>> &Metrics)
{
    std::wstring Section;
    size_t Position = 0;

    if (Length && Text[0] == 0xFEFF)
        Position = 1;
    while (Position < Length)
    {
        size_t End = Position;
        std::wstring Line;
        size_t Equal;

        while (End < Length && Text[End] != L'\n')
            End++;
        Line.assign(Text + Position, End - Position);
        Position = End + 1;
        if (Line.find(L';') != std::wstring::npos)
            Line.erase(Line.find(L';'));
        Line = TrimWide(Line);
        if (Line.empty())
            continue;
        if (Line[0] == L'[')
        {
            size_t Close = Line.find(L']');

            Section = Upper(TrimWide(Line.substr(1, Close == std::wstring::npos ? std::wstring::npos : Close - 1)));
            Sections[Section];
            continue;
        }
        Equal = Line.find(L'=');
        if (Equal == std::wstring::npos)
            continue;
        Sections[Section].emplace(Upper(TrimWide(Line.substr(0, Equal))), TrimWide(Line.substr(Equal + 1)));
        if (Section == L"SYSMETRICS")
            Metrics.emplace_back(TrimWide(Line.substr(0, Equal)), TrimWide(Line.substr(Equal + 1)));
    }
}

std::wstring
SectionName(const std::wstring &Class, PCWSTR Part, PCWSTR State)
{
    std::wstring Name = Class;

    if (Part && *Part)
        Name += std::wstring(L".") + Part;
    if (State && *State)
        Name += std::wstring(L"(") + State + L")";
    return Upper(Name);
}

bool
FindValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, std::wstring &Value, int *Origin = NULL)
{
    std::vector<std::wstring> Chain;
    std::wstring Key = Upper(Property), Base = Upper(Part->ClassName);
    PCWSTR PartName = Part->PartId ? Part->PartName : NULL;
    PCWSTR StateName = Part->StateId ? Part->StateName : NULL;
    bool UseGlobals;

    if (Part->AppName && *Part->AppName && Theme->Classes.count(Upper(Part->AppName) + L"::" + Base))
    {
        Chain.push_back(Upper(Part->AppName) + L"::" + Base);
        UseGlobals = Theme->Classes.count(Base) != 0;
    }
    else
    {
        Chain.push_back(Base);
        UseGlobals = Base != L"GLOBALS";
    }
    if (UseGlobals)
        Chain.push_back(L"GLOBALS");
    for (;;)
    {
        for (const auto &Class : Chain)
        {
            auto Section = Theme->Sections.find(SectionName(Class, PartName, StateName));

            if (Section == Theme->Sections.end())
                continue;
            auto Item = Section->second.find(Key);
            if (Item != Section->second.end())
            {
                Value = Item->second;
                if (Origin)
                    *Origin = StateName ? 0 : PartName ? 1 : Class == L"GLOBALS" ? 3 : 2;
                return true;
            }
        }
        if (StateName)
            StateName = NULL;
        else if (PartName)
            PartName = NULL;
        else
            break;
    }
    return false;
}

std::vector<long>
Numbers(const std::wstring &Value)
{
    std::vector<long> Result;
    size_t Position = 0;

    while (Position < Value.size())
    {
        bool Negative = false;
        long Total = 0;

        while (Position < Value.size() && !iswdigit(Value[Position]) && Value[Position] != L'-')
            Position++;
        if (Position >= Value.size())
            break;
        if (Value[Position] == L'-')
        {
            Negative = true;
            Position++;
        }
        while (Position < Value.size() && iswdigit(Value[Position]))
            Total = Total * 10 + (Value[Position++] - L'0');
        Result.push_back(Negative ? -Total : Total);
    }
    return Result;
}

bool
IntValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, int &Result)
{
    std::wstring Value;
    std::vector<long> Parsed;

    if (!FindValue(Theme, Part, Property, Value) || (Parsed = Numbers(Value)).empty())
        return false;
    Result = (int)Parsed[0];
    return true;
}

bool
ColorValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, COLORREF &Result)
{
    std::wstring Value;
    std::vector<long> Parsed;

    if (!FindValue(Theme, Part, Property, Value) || (Parsed = Numbers(Value)).size() < 3)
        return false;
    Result = RGB(Parsed[0], Parsed[1], Parsed[2]);
    return true;
}

bool
EnumValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property,
          const std::vector<std::pair<PCWSTR, int>> &Names, int &Result)
{
    std::wstring Value;

    if (!FindValue(Theme, Part, Property, Value))
        return false;
    for (const auto &Name : Names)
    {
        if (!lstrcmpiW(Name.first, Value.c_str()))
        {
            Result = Name.second;
            return true;
        }
    }
    return false;
}

enum
{
    BackgroundImage,
    BackgroundBorderFill,
    BackgroundNone
};

enum
{
    FillSolid,
    FillVerticalGradient,
    FillHorizontalGradient,
    FillRadialGradient,
    FillTileImage
};

HRESULT
DrawBorderFill(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, RECT Rect)
{
    int BorderSize = 1, FillType = FillSolid;
    COLORREF BorderColor = RGB(0, 0, 0), FillColor = RGB(255, 255, 255);

    IntValue(Theme, Part, L"BorderSize", BorderSize);
    if (BorderSize > 0)
    {
        POINT Corners[5] = { { Rect.left, Rect.top },
                             { Rect.right - 1, Rect.top },
                             { Rect.right - 1, Rect.bottom - 1 },
                             { Rect.left, Rect.bottom - 1 },
                             { Rect.left, Rect.top } };
        HPEN Pen;
        HGDIOBJ OldPen;

        InflateRect(&Rect, -BorderSize, -BorderSize);
        ColorValue(Theme, Part, L"BorderColor", BorderColor);
        Pen = CreatePen(PS_SOLID, BorderSize, BorderColor);
        if (!Pen)
            return HRESULT_FROM_WIN32(GetLastError());
        OldPen = SelectObject(Dc, Pen);
        Polyline(Dc, Corners, 5);
        SelectObject(Dc, OldPen);
        DeleteObject(Pen);
    }
    EnumValue(Theme, Part, L"FillType",
              { { L"SOLID", FillSolid },
                { L"VERTGRADIENT", FillVerticalGradient },
                { L"HORZGRADIENT", FillHorizontalGradient },
                { L"RADIALGRADIENT", FillRadialGradient },
                { L"TILEIMAGE", FillTileImage } },
              FillType);
    if (FillType != FillSolid)
        return S_FALSE;
    ColorValue(Theme, Part, L"FillColor", FillColor);
    {
        HBRUSH Brush = CreateSolidBrush(FillColor);

        FillRect(Dc, &Rect, Brush);
        DeleteObject(Brush);
    }
    return S_OK;
}


#define DEFAULT_TRANSPARENT RGB(255, 0, 255)

enum
{
    BlendNone,
    BlendBinary,
    BlendFull
};

enum
{
    SizingTrueSize,
    SizingStretch,
    SizingTile
};

bool
BoolValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, BOOL &Result)
{
    std::wstring Value;

    if (!FindValue(Theme, Part, Property, Value))
        return false;
    Result = !Value.empty() && (Value[0] == L't' || Value[0] == L'T');
    return true;
}

void
PrepareBitmap(LntThemeBitmap &Entry)
{
    DIBSECTION Dib;

    Entry.HasAlpha = FALSE;
    Entry.HasDefaultTransparent = FALSE;
    if (!Entry.Bitmap || GetObjectW(Entry.Bitmap, sizeof(Dib), &Dib) != sizeof(Dib))
        return;
    if (Dib.dsBm.bmBitsPixel <= 8)
    {
        RGBQUAD Palette[256];
        HDC Dc = CreateCompatibleDC(NULL);
        HGDIOBJ Old = SelectObject(Dc, Entry.Bitmap);
        UINT Count = GetDIBColorTable(Dc, 0, 256, Palette);

        SelectObject(Dc, Old);
        DeleteDC(Dc);
        for (UINT i = 0; i < Count; i++)
        {
            if (RGB(Palette[i].rgbRed, Palette[i].rgbGreen, Palette[i].rgbBlue) == DEFAULT_TRANSPARENT)
            {
                Entry.HasDefaultTransparent = TRUE;
                break;
            }
        }
        return;
    }
    if (Dib.dsBm.bmBitsPixel == 16)
    {
        unsigned short Transparent;
        int Stride = (Dib.dsBmih.biWidth * 2 + 3) & ~3;

        if (Dib.dsBmih.biCompression == BI_RGB)
            Transparent = 0x7c00 | 0x001f;
        else if (Dib.dsBmih.biCompression == BI_BITFIELDS && Dib.dsBitfields[0])
            Transparent = (unsigned short)(Dib.dsBitfields[0] | Dib.dsBitfields[2]);
        else
            return;
        for (int y = 0; y < Dib.dsBmih.biHeight; y++)
        {
            const BYTE *Row = (const BYTE *)Dib.dsBm.bmBits + Stride * y;

            for (int x = 0; x < Dib.dsBmih.biWidth; x++)
            {
                if ((Row[2 * x] | (Row[2 * x + 1] << 8)) == Transparent)
                {
                    Entry.HasDefaultTransparent = TRUE;
                    return;
                }
            }
        }
        return;
    }
    if (Dib.dsBmih.biCompression != BI_RGB)
        return;
    if (Dib.dsBm.bmBitsPixel == 24)
    {
        int Stride = (Dib.dsBmih.biWidth * 3 + 3) & ~3;

        for (int y = 0; y < Dib.dsBmih.biHeight; y++)
        {
            const BYTE *Row = (const BYTE *)Dib.dsBm.bmBits + Stride * y;

            for (int x = 0; x < Dib.dsBmih.biWidth; x++)
            {
                if (RGB(Row[3 * x], Row[3 * x + 1], Row[3 * x + 2]) == DEFAULT_TRANSPARENT)
                {
                    Entry.HasDefaultTransparent = TRUE;
                    return;
                }
            }
        }
        return;
    }
    if (Dib.dsBm.bmBitsPixel != 32)
        return;
    {
        BYTE *Pixel = (BYTE *)Dib.dsBm.bmBits;
        LONG Count = Dib.dsBmih.biWidth * Dib.dsBmih.biHeight;

        for (LONG i = 0; i < Count; i++, Pixel += 4)
        {
            if ((Entry.HasAlpha = (Pixel[3] != 0xff)))
                break;
            if (RGB(Pixel[0], Pixel[1], Pixel[2]) == DEFAULT_TRANSPARENT)
                Entry.HasDefaultTransparent = TRUE;
        }
        if (!Entry.HasAlpha)
            return;
        Pixel = (BYTE *)Dib.dsBm.bmBits;
        for (LONG i = 0; i < Count; i++, Pixel += 4)
        {
            int Alpha = Pixel[3] + 1;

            Pixel[0] = (BYTE)((Pixel[0] * Alpha) >> 8);
            Pixel[1] = (BYTE)((Pixel[1] * Alpha) >> 8);
            Pixel[2] = (BYTE)((Pixel[2] * Alpha) >> 8);
        }
    }
}

static const GUID PixelFormatBgra = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0f } };

template <typename Interface> struct ComHolder
{
    Interface *Pointer = NULL;

    ~ComHolder()
    {
        if (Pointer)
            Pointer->Release();
    }
};

HBITMAP
DecodePngImage(HMODULE Module, const std::wstring &Name)
{
    typedef HRESULT(WINAPI * PFN_CREATE_FACTORY)(UINT, IWICImagingFactory **);
    static PFN_CREATE_FACTORY pCreateFactory;
    static bool Loaded;
    HRSRC Resource = FindResourceW(Module, Name.c_str(), L"IMAGE");
    ComHolder<IWICImagingFactory> Factory;
    ComHolder<IWICStream> Stream;
    ComHolder<IWICBitmapDecoder> Decoder;
    ComHolder<IWICBitmapFrameDecode> Frame;
    ComHolder<IWICFormatConverter> Converter;
    HGLOBAL Data;
    DWORD Size;
    UINT Width = 0, Height = 0;
    BITMAPINFO Info = {};
    BYTE *Bits = NULL;
    HBITMAP Bitmap;

    if (!Resource || !(Data = LoadResource(Module, Resource)) || !(Size = SizeofResource(Module, Resource)))
        return NULL;
    if (!Loaded)
    {
        HMODULE Codecs = LoadLibraryW(L"windowscodecs.dll");

        pCreateFactory = Codecs ? (PFN_CREATE_FACTORY)GetProcAddress(Codecs, "WICCreateImagingFactory_Proxy") : NULL;
        Loaded = true;
    }
    if (!pCreateFactory || FAILED(pCreateFactory(WINCODEC_SDK_VERSION, &Factory.Pointer)) ||
        FAILED(Factory.Pointer->CreateStream(&Stream.Pointer)) ||
        FAILED(Stream.Pointer->InitializeFromMemory((BYTE *)LockResource(Data), Size)) ||
        FAILED(Factory.Pointer->CreateDecoderFromStream(Stream.Pointer, NULL, WICDecodeMetadataCacheOnDemand,
                                                        &Decoder.Pointer)) ||
        FAILED(Decoder.Pointer->GetFrame(0, &Frame.Pointer)) ||
        FAILED(Factory.Pointer->CreateFormatConverter(&Converter.Pointer)) ||
        FAILED(Converter.Pointer->Initialize(Frame.Pointer, PixelFormatBgra, WICBitmapDitherTypeNone, NULL, 0.0,
                                             WICBitmapPaletteTypeCustom)) ||
        FAILED(Converter.Pointer->GetSize(&Width, &Height)) || !Width || !Height || Width > 0x4000 || Height > 0x4000)
        return NULL;
    std::vector<BYTE> Rows((size_t)Width * Height * 4);
    if (FAILED(Converter.Pointer->CopyPixels(NULL, Width * 4, (UINT)Rows.size(), Rows.data())))
        return NULL;
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = (LONG)Width;
    Info.bmiHeader.biHeight = (LONG)Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (!Bitmap || !Bits)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        return NULL;
    }
    for (UINT Y = 0; Y < Height; Y++)
        memcpy(Bits + (size_t)(Height - 1 - Y) * Width * 4, Rows.data() + (size_t)Y * Width * 4, (size_t)Width * 4);
    return Bitmap;
}

const LntThemeBitmap *
LoadThemeBitmap(HLNTMSSTYLES Theme, const std::wstring &File)
{
    std::wstring Name = File;

    for (auto &Character : Name)
    {
        if (Character == L'\\' || Character == L'/' || Character == L'.')
            Character = L'_';
    }
    Name = Upper(Name);
    auto Cached = Theme->Bitmaps.find(Name);
    if (Cached != Theme->Bitmaps.end())
        return Cached->second.Bitmap ? &Cached->second : NULL;
    LntThemeBitmap &Entry = Theme->Bitmaps[Name];
    Entry.Bitmap = DecodePngImage(Theme->Module, Name);
    if (Entry.Bitmap)
    {
        PrepareBitmap(Entry);
        Entry.HasDefaultTransparent = FALSE;
        return &Entry;
    }
    Entry.Bitmap = (HBITMAP)LoadImageW(Theme->Module, Name.c_str(), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    PrepareBitmap(Entry);
    return Entry.Bitmap ? &Entry : NULL;
}

bool PartImage(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const std::wstring &File, const LntThemeBitmap **Image,
               RECT &Source);

bool
SelectImageFile(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const RECT &Area, UINT Dpi, bool Glyph,
                std::wstring &File, int &ImageDpi)
{
    int SelectType = 0, GlyphType = 0;
    WCHAR Name[16];

    ImageDpi = 96;
    if (!Glyph)
    {
        EnumValue(Theme, Part, L"GlyphType", { { L"NONE", 0 }, { L"IMAGEGLYPH", 1 }, { L"FONTGLYPH", 2 } }, GlyphType);
        if (GlyphType == 1 && FindValue(Theme, Part, L"ImageFile", File))
            return true;
    }
    EnumValue(Theme, Part, L"ImageSelectType", { { L"NONE", 0 }, { L"SIZE", 1 }, { L"DPI", 2 } }, SelectType);
    if (SelectType == 2)
    {
        for (int i = 7; i >= 1; i--)
        {
            int Required = 0;

            wsprintfW(Name, L"MinDpi%d", i);
            if (IntValue(Theme, Part, Name, Required) && Required != 0 && (int)Dpi >= Required)
            {
                ImageDpi = Required;
                wsprintfW(Name, L"ImageFile%d", i);
                return FindValue(Theme, Part, Name, File);
            }
        }
        if (FindValue(Theme, Part, L"ImageFile1", File))
            return true;
    }
    else if (SelectType == 1)
    {
        POINT Size = { Area.right - Area.left, Area.bottom - Area.top };

        for (int i = 7; i >= 1; i--)
        {
            std::wstring Candidate, MinSize;
            std::vector<long> Parsed;
            POINT Required;

            wsprintfW(Name, L"ImageFile%d", i);
            if (!FindValue(Theme, Part, Name, Candidate))
                continue;
            wsprintfW(Name, L"MinSize%d", i);
            if (FindValue(Theme, Part, Name, MinSize) && (Parsed = Numbers(MinSize)).size() >= 2)
            {
                Required.x = (LONG)Parsed[0];
                Required.y = (LONG)Parsed[1];
            }
            else
            {
                const LntThemeBitmap *Image;
                RECT Strip;

                if (!PartImage(Theme, Part, Candidate, &Image, Strip))
                    continue;
                Required.x = Strip.right - Strip.left;
                Required.y = Strip.bottom - Strip.top;
            }
            if (Required.x <= Size.x && Required.y <= Size.y)
            {
                File = Candidate;
                return true;
            }
        }
        if (FindValue(Theme, Part, L"ImageFile1", File))
            return true;
    }
    return FindValue(Theme, Part, Glyph ? L"GlyphImageFile" : L"ImageFile", File);
}

bool
PartImage(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const std::wstring &File, const LntThemeBitmap **Image,
          RECT &Source)
{
    int Layout = 1, Count = 1, Index;
    BITMAP Info;

    if (!(*Image = LoadThemeBitmap(Theme, File)))
        return false;
    EnumValue(Theme, Part, L"ImageLayout", { { L"VERTICAL", 0 }, { L"HORIZONTAL", 1 } }, Layout);
    IntValue(Theme, Part, L"ImageCount", Count);
    Index = max(min(Count, Part->StateId), 1) - 1;
    GetObjectW((*Image)->Bitmap, sizeof(Info), &Info);
    if (Count < 1)
        Count = 1;
    if (Layout == 0)
        SetRect(&Source, 0, Index * (Info.bmHeight / Count), Info.bmWidth, (Index + 1) * (Info.bmHeight / Count));
    else
        SetRect(&Source, Index * (Info.bmWidth / Count), 0, (Index + 1) * (Info.bmWidth / Count), Info.bmHeight);
    return true;
}

bool
LoadPartImage(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const RECT &Area, UINT Dpi, bool Glyph,
              const LntThemeBitmap **Image, RECT &Source, int &ImageDpi)
{
    std::wstring File;

    return SelectImageFile(Theme, Part, Area, Dpi, Glyph, File, ImageDpi) &&
           PartImage(Theme, Part, File, Image, Source);
}

int
PartBlend(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const LntThemeBitmap *Image, bool Glyph,
          COLORREF &TransparentColor)
{
    BOOL Transparent = FALSE;
    int Blend = BlendNone;

    TransparentColor = DEFAULT_TRANSPARENT;
    if (Image->HasAlpha)
        return BlendFull;
    BoolValue(Theme, Part, Glyph ? L"GlyphTransparent" : L"Transparent", Transparent);
    if (Transparent)
    {
        Blend = BlendBinary;
        if (!ColorValue(Theme, Part, Glyph ? L"GlyphTransparentColor" : L"TransparentColor", TransparentColor))
            TransparentColor = DEFAULT_TRANSPARENT;
        if (!Image->HasDefaultTransparent && TransparentColor == DEFAULT_TRANSPARENT)
            Blend = BlendNone;
    }
    return Blend;
}

void
MarginValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, MARGINS &Margins)
{
    std::wstring Value;
    std::vector<long> Parsed;
    int *Fields[4] = { &Margins.cxLeftWidth, &Margins.cxRightWidth, &Margins.cyTopHeight, &Margins.cyBottomHeight };

    ZeroMemory(&Margins, sizeof(Margins));
    if (!FindValue(Theme, Part, Property, Value))
        return;
    Parsed = Numbers(Value);
    for (size_t i = 0; i < 4 && i < Parsed.size(); i++)
        *Fields[i] = (int)Parsed[i];
}

BOOL
StretchPiece(HDC Destination, int X, int Y, int Width, int Height, HDC Source, int SourceX, int SourceY,
             int SourceWidth, int SourceHeight, int Blend, COLORREF TransparentColor)
{
    static const BLENDFUNCTION Function = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    BOOL Result = TRUE;
    int OldMode = SetStretchBltMode(Destination, HALFTONE);
    POINT OldOrigin;

    SetBrushOrgEx(Destination, X, Y, &OldOrigin);
    if (Blend == BlendBinary)
        Result = GdiTransparentBlt(Destination, X, Y, abs(Width), abs(Height), Source, SourceX, SourceY,
                                   abs(SourceWidth), abs(SourceHeight), TransparentColor);
    else if (Blend == BlendNone || !GdiAlphaBlend(Destination, X, Y, Width, Height, Source, SourceX, SourceY,
                                                  SourceWidth, SourceHeight, Function))
        Result = StretchBlt(Destination, X, Y, Width, Height, Source, SourceX, SourceY, SourceWidth, SourceHeight,
                            SRCCOPY);
    SetBrushOrgEx(Destination, OldOrigin.x, OldOrigin.y, NULL);
    SetStretchBltMode(Destination, OldMode);
    return Result;
}

BOOL
CopyPiece(HDC Destination, int X, int Y, int Width, int Height, HDC Source, int SourceX, int SourceY, int Blend,
          COLORREF TransparentColor)
{
    return StretchPiece(Destination, X, Y, Width, Height, Source, SourceX, SourceY, Width, Height, Blend,
                        TransparentColor);
}

BOOL
SizedPiece(HDC Destination, int X, int Y, int Width, int Height, HDC Source, int SourceX, int SourceY,
           int SourceWidth, int SourceHeight, int Sizing, int Blend, COLORREF TransparentColor)
{
    HDC Temp;
    HBITMAP Tiles, OldTiles;
    int TileWidth, TileHeight, Offset, Remaining, Grow;
    BOOL Result;

    if (Sizing != SizingTile)
        return StretchPiece(Destination, X, Y, Width, Height, Source, SourceX, SourceY, SourceWidth, SourceHeight,
                            Blend, TransparentColor);
    if (!SourceWidth || !SourceHeight)
        return TRUE;
    if (SourceWidth >= Width && SourceHeight >= Height)
        return CopyPiece(Destination, X, Y, min(Width, SourceWidth), min(Height, SourceHeight), Source, SourceX,
                         SourceY, Blend, TransparentColor);
    Temp = CreateCompatibleDC(Source);
    if (!Temp)
        return FALSE;
    TileWidth = ((Width + SourceWidth - 1) / SourceWidth) * SourceWidth;
    TileHeight = ((Height + SourceHeight - 1) / SourceHeight) * SourceHeight;
    Tiles = CreateCompatibleBitmap(Source, TileWidth, TileHeight);
    OldTiles = (HBITMAP)SelectObject(Temp, Tiles);
    BitBlt(Temp, 0, 0, SourceWidth, SourceHeight, Source, SourceX, SourceY, SRCCOPY);
    for (Offset = SourceWidth, Remaining = TileWidth - SourceWidth, Grow = SourceWidth; Remaining > 0;)
    {
        Grow = min(Grow, Remaining);
        BitBlt(Temp, Offset, 0, Grow, SourceHeight, Temp, 0, 0, SRCCOPY);
        Offset += Grow;
        Remaining -= Grow;
        Grow *= 2;
    }
    for (Offset = SourceHeight, Remaining = TileHeight - SourceHeight, Grow = SourceHeight; Remaining > 0;)
    {
        Grow = min(Grow, Remaining);
        BitBlt(Temp, 0, Offset, TileWidth, Grow, Temp, 0, 0, SRCCOPY);
        Offset += Grow;
        Remaining -= Grow;
        Grow *= 2;
    }
    Result = CopyPiece(Destination, X, Y, Width, Height, Temp, 0, 0, Blend, TransparentColor);
    SelectObject(Temp, OldTiles);
    DeleteObject(Tiles);
    DeleteDC(Temp);
    return Result;
}

HRESULT
DrawImageBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, RECT &Area, UINT Dpi)
{
    const LntThemeBitmap *Image;
    int ImageDpi, Sizing = SizingStretch, Blend;
    RECT Source, Target = Area;
    POINT TargetSize, SourceSize;
    COLORREF TransparentColor;
    HDC SourceDc;
    HGDIOBJ OldSource;

    if (!LoadPartImage(Theme, Part, Area, Dpi, false, &Image, Source, ImageDpi))
        return S_FALSE;
    Blend = PartBlend(Theme, Part, Image, false, TransparentColor);
    EnumValue(Theme, Part, L"SizingType", { { L"TRUESIZE", SizingTrueSize }, { L"STRETCH", SizingStretch },
                                            { L"TILE", SizingTile } },
              Sizing);
    TargetSize.x = Target.right - Target.left;
    TargetSize.y = Target.bottom - Target.top;
    SourceSize.x = Source.right - Source.left;
    SourceSize.y = Source.bottom - Source.top;
    SourceDc = CreateCompatibleDC(Dc);
    if (!SourceDc)
        return HRESULT_FROM_WIN32(GetLastError());
    OldSource = SelectObject(SourceDc, Image->Bitmap);
    if (Sizing == SizingTrueSize)
    {
        int Scaling = 0, StretchMark = 0, HAlign = 1, VAlign = 1;
        POINT Draw = SourceSize, Size = TargetSize;
        BOOL Uniform = FALSE;

        EnumValue(Theme, Part, L"TrueSizeScalingType", { { L"NONE", 0 }, { L"SIZE", 1 }, { L"DPI", 2 } }, Scaling);
        IntValue(Theme, Part, L"TrueSizeStretchMark", StretchMark);
        if (Scaling == 2 && (int)Dpi != ImageDpi && MulDiv(100, Dpi, ImageDpi) >= StretchMark + 100)
        {
            Draw.x = MulDiv(Draw.x, Dpi, ImageDpi);
            Draw.y = MulDiv(Draw.y, Dpi, ImageDpi);
        }
        BoolValue(Theme, Part, L"UniformSizing", Uniform);
        if (Uniform)
        {
            if (Size.x * Draw.y < Size.y * Draw.x)
                Size.y = MulDiv(Draw.y, Size.x, Draw.x);
            else
                Size.x = MulDiv(Draw.x, Size.y, Draw.y);
        }
        if ((Size.x < 0 || Size.y < 0) || (Size.x < Draw.x && Size.y < Draw.y) ||
            (Scaling == 1 && MulDiv(100, Size.x, Draw.x) >= StretchMark + 100 &&
             MulDiv(100, Size.y, Draw.y) >= StretchMark + 100))
        {
            Draw = Size;
        }
        EnumValue(Theme, Part, L"HAlign", { { L"LEFT", 0 }, { L"CENTER", 1 }, { L"RIGHT", 2 } }, HAlign);
        EnumValue(Theme, Part, L"VAlign", { { L"TOP", 0 }, { L"CENTER", 1 }, { L"BOTTOM", 2 } }, VAlign);
        if (HAlign == 1)
            Target.left += (TargetSize.x - Draw.x) / 2;
        else if (HAlign == 2)
            Target.left = Target.right - Draw.x;
        if (VAlign == 1)
            Target.top += (TargetSize.y - Draw.y) / 2;
        else if (VAlign == 2)
            Target.top = Target.bottom - Draw.y;
        Target.right = Target.left + Draw.x;
        Target.bottom = Target.top + Draw.y;
        StretchPiece(Dc, Target.left, Target.top, Draw.x, Draw.y, SourceDc, Source.left, Source.top, SourceSize.x,
                     SourceSize.y, Blend, TransparentColor);
    }
    else
    {
        MARGINS Margins;
        POINT Origin;
        int CenterWidth, SourceCenterWidth, CenterHeight, SourceCenterHeight;

        TargetSize.x = abs(TargetSize.x);
        TargetSize.y = abs(TargetSize.y);
        MarginValue(Theme, Part, L"SizingMargins", Margins);
        if (Margins.cyTopHeight + Margins.cyBottomHeight > TargetSize.y)
        {
            Margins.cyTopHeight = MulDiv(Margins.cyTopHeight, TargetSize.y, SourceSize.y);
            Margins.cyBottomHeight = TargetSize.y - Margins.cyTopHeight;
        }
        if (Margins.cxLeftWidth + Margins.cxRightWidth > TargetSize.x)
        {
            Margins.cxLeftWidth = MulDiv(Margins.cxLeftWidth, TargetSize.x, SourceSize.x);
            Margins.cxRightWidth = TargetSize.x - Margins.cxLeftWidth;
        }
        OffsetViewportOrgEx(Dc, Target.left, Target.top, &Origin);
        CopyPiece(Dc, 0, 0, Margins.cxLeftWidth, Margins.cyTopHeight, SourceDc, Source.left, Source.top, Blend,
                  TransparentColor);
        CopyPiece(Dc, TargetSize.x - Margins.cxRightWidth, 0, Margins.cxRightWidth, Margins.cyTopHeight, SourceDc,
                  Source.right - Margins.cxRightWidth, Source.top, Blend, TransparentColor);
        CopyPiece(Dc, 0, TargetSize.y - Margins.cyBottomHeight, Margins.cxLeftWidth, Margins.cyBottomHeight,
                  SourceDc, Source.left, Source.bottom - Margins.cyBottomHeight, Blend, TransparentColor);
        CopyPiece(Dc, TargetSize.x - Margins.cxRightWidth, TargetSize.y - Margins.cyBottomHeight,
                  Margins.cxRightWidth, Margins.cyBottomHeight, SourceDc, Source.right - Margins.cxRightWidth,
                  Source.bottom - Margins.cyBottomHeight, Blend, TransparentColor);
        CenterWidth = TargetSize.x - (Margins.cxLeftWidth + Margins.cxRightWidth);
        SourceCenterWidth = SourceSize.x - (Margins.cxLeftWidth + Margins.cxRightWidth);
        CenterHeight = TargetSize.y - (Margins.cyTopHeight + Margins.cyBottomHeight);
        SourceCenterHeight = SourceSize.y - (Margins.cyTopHeight + Margins.cyBottomHeight);
        if (CenterWidth > 0)
        {
            SizedPiece(Dc, Margins.cxLeftWidth, 0, CenterWidth, Margins.cyTopHeight, SourceDc,
                       Source.left + Margins.cxLeftWidth, Source.top, SourceCenterWidth, Margins.cyTopHeight, Sizing,
                       Blend, TransparentColor);
            SizedPiece(Dc, Margins.cxLeftWidth, TargetSize.y - Margins.cyBottomHeight, CenterWidth,
                       Margins.cyBottomHeight, SourceDc, Source.left + Margins.cxLeftWidth,
                       Source.bottom - Margins.cyBottomHeight, SourceCenterWidth, Margins.cyBottomHeight, Sizing,
                       Blend, TransparentColor);
        }
        if (CenterHeight > 0)
        {
            SizedPiece(Dc, 0, Margins.cyTopHeight, Margins.cxLeftWidth, CenterHeight, SourceDc, Source.left,
                       Source.top + Margins.cyTopHeight, Margins.cxLeftWidth, SourceCenterHeight, Sizing, Blend,
                       TransparentColor);
            SizedPiece(Dc, TargetSize.x - Margins.cxRightWidth, Margins.cyTopHeight, Margins.cxRightWidth,
                       CenterHeight, SourceDc, Source.right - Margins.cxRightWidth, Source.top + Margins.cyTopHeight,
                       Margins.cxRightWidth, SourceCenterHeight, Sizing, Blend, TransparentColor);
        }
        if (CenterHeight > 0 && CenterWidth > 0)
        {
            BOOL BorderOnly = FALSE;

            BoolValue(Theme, Part, L"BorderOnly", BorderOnly);
            if (!BorderOnly)
                SizedPiece(Dc, Margins.cxLeftWidth, Margins.cyTopHeight, CenterWidth, CenterHeight, SourceDc,
                           Source.left + Margins.cxLeftWidth, Source.top + Margins.cyTopHeight, SourceCenterWidth,
                           SourceCenterHeight, Sizing, Blend, TransparentColor);
        }
        SetViewportOrgEx(Dc, Origin.x, Origin.y, NULL);
    }
    SelectObject(SourceDc, OldSource);
    DeleteDC(SourceDc);
    Area = Target;
    return S_OK;
}

void
ResetOpaqueAlpha(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT &Area, UINT Dpi)
{
    static const RGBQUAD Opaque = { 0x0, 0x0, 0x0, 0xFF };
    BITMAPINFO Info = {};
    const LntThemeBitmap *Image;
    RECT Source;
    int Background, ImageDpi;

    if (GetDeviceCaps(Dc, BITSPIXEL) != 32)
        return;
    if (!EnumValue(Theme, Part, L"BgType",
                   { { L"IMAGEFILE", BackgroundImage }, { L"BORDERFILL", BackgroundBorderFill }, { L"NONE", BackgroundNone } },
                   Background) ||
        Background != BackgroundImage)
        return;
    if (!LoadPartImage(Theme, Part, Area, Dpi, false, &Image, Source, ImageDpi) || Image->HasAlpha)
        return;
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = 1;
    Info.bmiHeader.biHeight = 1;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(Dc, Area.left, Area.top, abs(Area.right - Area.left), abs(Area.bottom - Area.top), 0, 0, 1, 1,
                  &Opaque, &Info, DIB_RGB_COLORS, SRCPAINT);
}

HRESULT
DrawImageGlyph(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT &Area, UINT Dpi)
{
    const LntThemeBitmap *Image;
    RECT Source;
    int ImageDpi, Blend, HAlign = 1, VAlign = 1;
    COLORREF TransparentColor;
    POINT TargetSize, SourceSize, TopLeft;
    HDC SourceDc;
    HGDIOBJ OldSource;
    BOOL Ok;

    if (!LoadPartImage(Theme, Part, Area, Dpi, true, &Image, Source, ImageDpi))
        return E_FAIL;
    SourceDc = CreateCompatibleDC(Dc);
    if (!SourceDc)
        return HRESULT_FROM_WIN32(GetLastError());
    OldSource = SelectObject(SourceDc, Image->Bitmap);
    TargetSize.x = Area.right - Area.left;
    TargetSize.y = Area.bottom - Area.top;
    SourceSize.x = Source.right - Source.left;
    SourceSize.y = Source.bottom - Source.top;
    Blend = PartBlend(Theme, Part, Image, true, TransparentColor);
    EnumValue(Theme, Part, L"VAlign", { { L"TOP", 0 }, { L"CENTER", 1 }, { L"BOTTOM", 2 } }, VAlign);
    EnumValue(Theme, Part, L"HAlign", { { L"LEFT", 0 }, { L"CENTER", 1 }, { L"RIGHT", 2 } }, HAlign);
    TopLeft.x = Area.left;
    TopLeft.y = Area.top;
    if (HAlign == 1)
        TopLeft.x += (TargetSize.x - SourceSize.x) / 2;
    else if (HAlign == 2)
        TopLeft.x += TargetSize.x - SourceSize.x;
    if (VAlign == 1)
        TopLeft.y += (TargetSize.y - SourceSize.y) / 2;
    else if (VAlign == 2)
        TopLeft.y += TargetSize.y - SourceSize.y;
    Ok = CopyPiece(Dc, TopLeft.x, TopLeft.y, SourceSize.x, SourceSize.y, SourceDc, Source.left, Source.top, Blend,
                   TransparentColor);
    SelectObject(SourceDc, OldSource);
    DeleteDC(SourceDc);
    if (Ok && Image->HasAlpha)
        ResetOpaqueAlpha(Theme, Dc, Part, Area, Dpi);
    return Ok ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}
}

extern "C" HRESULT WINAPI
LntThemeOpenMsstyles(PCWSTR Path, PCWSTR ColorName, PCWSTR SizeName, HLNTMSSTYLES *Theme)
{
    try
    {
        std::unique_ptr<_LNT_MSSTYLES> Result(new _LNT_MSSTYLES());
        std::vector<std::wstring> Colors, Sizes, Files;
        size_t Index;
        HRSRC Resource;
        HGLOBAL Data;
        const WCHAR *Text;

        if (!Path || !Theme)
            return E_INVALIDARG;
        *Theme = NULL;
        Result->Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
        if (!Result->Module)
            return HRESULT_FROM_WIN32(GetLastError());
        Colors = ResourceStrings(Result->Module, L"COLORNAMES");
        Sizes = ResourceStrings(Result->Module, L"SIZENAMES");
        Files = ResourceStrings(Result->Module, L"FILERESNAMES");
        Index = Sizes.size() * FindName(Colors, ColorName) + FindName(Sizes, SizeName);
        if (Index >= Files.size() ||
            !(Resource = FindResourceW(Result->Module, Files[Index].c_str(), L"TEXTFILE")) ||
            !(Data = LoadResource(Result->Module, Resource)) || !(Text = (const WCHAR *)LockResource(Data)))
        {
            FreeLibrary(Result->Module);
            return HRESULT_FROM_WIN32(ERROR_RESOURCE_NAME_NOT_FOUND);
        }
        ParseIni(Text, SizeofResource(Result->Module, Resource) / sizeof(WCHAR), Result->Sections, Result->Metrics);
        for (const auto &Section : Result->Sections)
            Result->Classes[Section.first.substr(0, Section.first.find_first_of(L".("))] = true;
        *Theme = Result.release();
        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" ULONG WINAPI
LntThemeGetMsstylesDrawCount(VOID)
{
    return (ULONG)DrawCount;
}

extern "C" VOID WINAPI
LntThemeCloseMsstyles(HLNTMSSTYLES Theme)
{
    if (!Theme)
        return;
    for (auto &Entry : Theme->Bitmaps)
    {
        if (Entry.second.Bitmap)
            DeleteObject(Entry.second.Bitmap);
    }
    FreeLibrary(Theme->Module);
    delete Theme;
}

extern "C" HRESULT WINAPI
LntThemeDrawMsstylesBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                               const RECT *Clip, DWORD Flags)
{
    try
    {
        int Background = BackgroundBorderFill;
        HRGN OldClip = NULL;
        int HadClip = -1;
        HRESULT Result;

        if (!Theme || !Dc || !Part || !Part->ClassName || !Rect || Flags)
            return E_INVALIDARG;
        EnumValue(Theme, Part, L"BgType",
                  { { L"IMAGEFILE", BackgroundImage }, { L"BORDERFILL", BackgroundBorderFill }, { L"NONE", BackgroundNone } },
                  Background);
        if (Background == BackgroundNone)
        {
            InterlockedIncrement(&DrawCount);
            return S_OK;
        }
        if (Background != BackgroundBorderFill && Background != BackgroundImage)
            return S_FALSE;
        {
            const LntThemeBitmap *Image;
            RECT Source;
            int ImageDpi, FillType = FillSolid;

            EnumValue(Theme, Part, L"FillType",
                      { { L"SOLID", FillSolid },
                        { L"VERTGRADIENT", FillVerticalGradient },
                        { L"HORZGRADIENT", FillHorizontalGradient },
                        { L"RADIALGRADIENT", FillRadialGradient },
                        { L"TILEIMAGE", FillTileImage } },
                      FillType);
            if (Background == BackgroundBorderFill && FillType != FillSolid)
                return S_FALSE;
            if (Background == BackgroundImage &&
                !LoadPartImage(Theme, Part, *Rect, Part->Dpi ? Part->Dpi : 96, false, &Image, Source, ImageDpi))
                return S_FALSE;
        }
        if (Clip)
        {
            OldClip = CreateRectRgn(0, 0, 1, 1);
            HadClip = GetClipRgn(Dc, OldClip);
            IntersectClipRect(Dc, Clip->left, Clip->top, Clip->right, Clip->bottom);
        }
        RECT Drawn = *Rect;

        Result = Background == BackgroundImage ? DrawImageBackground(Theme, Dc, Part, Drawn, Part->Dpi ? Part->Dpi : 96)
                                               : DrawBorderFill(Theme, Dc, Part, Drawn);
        if (SUCCEEDED(Result))
        {
            int GlyphType = 0;

            EnumValue(Theme, Part, L"GlyphType", { { L"NONE", 0 }, { L"IMAGEGLYPH", 1 }, { L"FONTGLYPH", 2 } },
                      GlyphType);
            if (GlyphType == 1)
            {
                HRESULT GlyphResult = DrawImageGlyph(Theme, Dc, Part, Drawn, Part->Dpi ? Part->Dpi : 96);

                if (FAILED(GlyphResult))
                    Result = GlyphResult;
            }
        }
        if (Result == S_FALSE)
            Result = E_FAIL;
        if (Result == S_OK)
            InterlockedIncrement(&DrawCount);
        if (Clip)
        {
            SelectClipRgn(Dc, HadClip == 1 ? OldClip : NULL);
            DeleteObject(OldClip);
        }
        return Result;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HRESULT WINAPI
LntThemeGetMsstylesValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, PWSTR Value,
                         UINT Length, INT *Origin)
{
    try
    {
        std::wstring Found;

        if (!Theme || !Part || !Part->ClassName || !Property || !Value || !Length)
            return E_INVALIDARG;
        if (!FindValue(Theme, Part, Property, Found, Origin))
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        InterlockedIncrement(&ValueCount);
        if (Found.size() + 1 > Length)
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        memcpy(Value, Found.c_str(), (Found.size() + 1) * sizeof(WCHAR));
        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" ULONG WINAPI
LntThemeGetMsstylesValueCount(VOID)
{
    return (ULONG)ValueCount;
}

extern "C" HRESULT WINAPI
LntThemeGetMsstylesMetric(HLNTMSSTYLES Theme, PCWSTR Property, PWSTR Value, UINT Length)
{
    try
    {
        if (!Theme || !Property || !Value || !Length)
            return E_INVALIDARG;
        auto Section = Theme->Sections.find(L"SYSMETRICS");
        if (Section == Theme->Sections.end())
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        auto Item = Section->second.find(Upper(Property));
        if (Item == Section->second.end())
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        if (Item->second.size() + 1 > Length)
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        memcpy(Value, Item->second.c_str(), (Item->second.size() + 1) * sizeof(WCHAR));
        InterlockedIncrement(&ValueCount);
        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HBITMAP WINAPI
LntThemeGetMsstylesBitmap(HLNTMSSTYLES Theme, PCWSTR File, BOOL *HasAlpha, BOOL *HasDefaultTransparent)
{
    try
    {
        const LntThemeBitmap *Image;

        if (!Theme || !File || !(Image = LoadThemeBitmap(Theme, File)))
            return NULL;
        if (HasAlpha)
            *HasAlpha = Image->HasAlpha;
        if (HasDefaultTransparent)
            *HasDefaultTransparent = Image->HasDefaultTransparent;
        InterlockedIncrement(&BitmapCount);
        return Image->Bitmap;
    }
    catch (...)
    {
        return NULL;
    }
}

extern "C" ULONG WINAPI
LntThemeGetMsstylesBitmapCount(VOID)
{
    return (ULONG)BitmapCount;
}

extern "C" HRESULT WINAPI
LntThemeIsMsstylesPartDefined(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part)
{
    try
    {
        std::vector<std::wstring> Chain;
        std::wstring Base;

        if (!Theme || !Part || !Part->ClassName || (!Part->PartName && !(Part->StateId && Part->StateName)))
            return E_INVALIDARG;
        Base = Upper(Part->ClassName);
        if (Part->AppName && *Part->AppName && Theme->Classes.count(Upper(Part->AppName) + L"::" + Base))
        {
            Chain.push_back(Upper(Part->AppName) + L"::" + Base);
            if (Theme->Classes.count(Base))
                Chain.push_back(L"GLOBALS");
        }
        else
        {
            Chain.push_back(Base);
            if (Base != L"GLOBALS")
                Chain.push_back(L"GLOBALS");
        }
        for (const auto &Class : Chain)
        {
            std::wstring Name = SectionName(Class, Part->PartName, NULL);
            auto Item = Theme->Sections.lower_bound(Name);

            if (Part->StateId && Part->StateName)
            {
                if (Theme->Sections.count(SectionName(Class, Part->PartName, Part->StateName)))
                    return S_OK;
                continue;
            }

            if (Item != Theme->Sections.end() &&
                (Item->first == Name || Item->first.compare(0, Name.size() + 1, Name + L"(") == 0))
                return S_OK;
        }
        return S_FALSE;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

extern "C" HRESULT WINAPI
LntThemeEnumMsstylesMetrics(HLNTMSSTYLES Theme, LNT_ENUM_METRIC_PROC Proc, PVOID Context)
{
    if (!Theme || !Proc)
        return E_INVALIDARG;
    for (const auto &Entry : Theme->Metrics)
    {
        InterlockedIncrement(&ValueCount);
        if (!Proc(Entry.first.c_str(), Entry.second.c_str(), Context))
            break;
    }
    return S_OK;
}

extern "C" HRESULT WINAPI
LntThemeIsMsstylesClassDefined(HLNTMSSTYLES Theme, PCWSTR AppName, PCWSTR ClassName)
{
    try
    {
        std::wstring Name;

        if (!Theme || !ClassName || !*ClassName)
            return E_INVALIDARG;
        Name = Upper(ClassName);
        if (AppName && *AppName)
            Name = Upper(AppName) + L"::" + Name;
        if (Name == L"SYSMETRICS")
            return S_FALSE;
        return Theme->Classes.count(Name) ? S_OK : S_FALSE;
    }
    catch (...)
    {
        return E_FAIL;
    }
}
