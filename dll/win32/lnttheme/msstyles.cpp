/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LiberNT default visual styles: theme file resources, properties and part drawing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lntthemep.h"

#include <uxtheme.h>
#include <vssym32.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <list>
#include <new>

struct LntThemeBitmap
{
    HBITMAP Bitmap;
    BOOL HasAlpha;
    BOOL HasDefaultTransparent;
};

struct LntThemeValue
{
    bool Found;
    int Origin;
    std::wstring Text;
};

struct LntThemeImage
{
    HBITMAP Bitmap;
    HBITMAP Mask;
    int Kind;
    RECT Drawn;
    LONG Pixels;
    std::list<std::wstring>::iterator Use;
};

struct _LNT_MSSTYLES
{
    HMODULE Module;
    std::map<std::wstring, std::map<std::wstring, std::wstring>> Sections;
    std::map<std::wstring, LntThemeValue> Values;
    std::map<std::wstring, LntThemeImage> Images;
    std::list<std::wstring> ImageUse;
    LONG ImagePixels = 0;
    std::map<std::wstring, LntThemeBitmap> Bitmaps;
    std::map<std::wstring, bool> Classes;
    std::vector<std::pair<std::wstring, std::wstring>> Metrics;
};

namespace
{

LONG DrawCount;
LONG ValueCount;
LONG LookupCount;
LONG ComposeCount;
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
ResolveValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, std::wstring &Value, int &Origin)
{
    std::vector<std::wstring> Chain;
    std::wstring Key = Upper(Property), Base = Upper(Part->ClassName);
    PCWSTR PartName = Part->PartId ? Part->PartName : NULL;
    PCWSTR StateName = Part->StateId ? Part->StateName : NULL;
    bool UseGlobals;

    InterlockedIncrement(&LookupCount);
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
                Origin = StateName ? 0 : PartName ? 1 : Class == L"GLOBALS" ? 3 : 2;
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

std::wstring
PartKey(const LNT_MSSTYLES_PART *Part, PCWSTR Suffix)
{
    PCWSTR PartName = Part->PartId ? Part->PartName : NULL;
    PCWSTR StateName = Part->StateId ? Part->StateName : NULL;
    std::wstring Key;

    Key.reserve(96);
    if (Part->AppName)
        Key += Part->AppName;
    Key += L'\x1';
    Key += Part->ClassName;
    Key += L'\x1';
    if (PartName)
        Key += PartName;
    Key += L'\x1';
    if (StateName)
        Key += StateName;
    Key += L'\x1';
    Key += Suffix;
    for (auto &Character : Key)
        Character = (wchar_t)towupper(Character);
    return Key;
}

bool
FindValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property, std::wstring &Value, int *Origin = NULL)
{
    std::wstring Key = PartKey(Part, Property);
    auto Cached = Theme->Values.find(Key);
    if (Cached == Theme->Values.end())
    {
        LntThemeValue Entry;

        Entry.Origin = 0;
        Entry.Found = ResolveValue(Theme, Part, Property, Entry.Text, Entry.Origin);
        Cached = Theme->Values.emplace(Key, Entry).first;
    }
    if (!Cached->second.Found)
        return false;
    Value = Cached->second.Text;
    if (Origin)
        *Origin = Cached->second.Origin;
    return true;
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
DrawPopupBackground(HDC Dc, const LNT_MSSTYLES_PART *Part, RECT Rect, DWORD Flags)
{
    if (Part->PartId != MENU_POPUPBACKGROUND && Part->PartId != MENU_POPUPGUTTER &&
        Part->PartId != MENU_POPUPITEM && Part->PartId != MENU_POPUPSEPARATOR)
        return S_FALSE;
    if ((Flags & DTBG_OMITCONTENT) || IsRectEmpty(&Rect))
        return S_OK;

    const ULONG Width = (ULONG)Rect.right - (ULONG)Rect.left;
    const ULONG Height = (ULONG)Rect.bottom - (ULONG)Rect.top;
    if (Part->PartId == MENU_POPUPITEM)
    {
        if (Part->StateId != MPI_HOT && Part->StateId != MPI_DISABLEDHOT)
            return S_OK;

        if (Width > MAXLONG || Height > MAXLONG)
            return E_INVALIDARG;

        /* Windows 11 blends the hot and disabled-hot fills at 102 and 13 alpha on a clear DIB. */
        BLENDFUNCTION Blend = { AC_SRC_OVER, 0, (BYTE)(Part->StateId == MPI_HOT ? 102 : 13), 0 };
        RECT Pixel = { 0, 0, 1, 1 };
        HDC Source = CreateCompatibleDC(Dc);
        if (!Source)
            return E_OUTOFMEMORY;
        HBITMAP Bitmap = CreateCompatibleBitmap(Dc, 1, 1);
        HGDIOBJ Old = Bitmap ? SelectObject(Source, Bitmap) : NULL;
        BOOL Drawn = Old && FillRect(Source, &Pixel, GetSysColorBrush(COLOR_MENUHILIGHT)) &&
                     GdiAlphaBlend(Dc, Rect.left, Rect.top, Width, Height, Source, 0, 0, 1, 1, Blend);
        if (Old)
            SelectObject(Source, Old);
        if (Bitmap)
            DeleteObject(Bitmap);
        DeleteDC(Source);
        return Drawn ? S_OK : E_FAIL;
    }

    if (Part->PartId == MENU_POPUPSEPARATOR)
    {
        Rect.top += (LONG)((Height - 1) / 2);
        Rect.bottom = Rect.top + 1;
        return FillRect(Dc, &Rect, GetSysColorBrush(COLOR_3DSHADOW)) ? S_OK : E_FAIL;
    }
    return FillRect(Dc, &Rect, GetSysColorBrush(COLOR_MENU)) ? S_OK : E_FAIL;
}

HRESULT
DrawBorderFill(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, RECT Rect, DWORD Flags)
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
        if (!(Flags & DTBG_OMITBORDER))
        {
            ColorValue(Theme, Part, L"BorderColor", BorderColor);
            Pen = CreatePen(PS_SOLID, BorderSize, BorderColor);
            if (!Pen)
                return HRESULT_FROM_WIN32(GetLastError());
            OldPen = SelectObject(Dc, Pen);
            Polyline(Dc, Corners, 5);
            SelectObject(Dc, OldPen);
            DeleteObject(Pen);
        }
    }
    if (Flags & DTBG_OMITCONTENT)
        return S_OK;
    EnumValue(Theme, Part, L"FillType",
              { { L"SOLID", FillSolid },
                { L"VERTGRADIENT", FillVerticalGradient },
                { L"HORZGRADIENT", FillHorizontalGradient },
                { L"RADIALGRADIENT", FillRadialGradient },
                { L"TILEIMAGE", FillTileImage } },
              FillType);
    if (FillType == FillVerticalGradient || FillType == FillHorizontalGradient)
    {
        /* FIXME: only GradientColor1 and GradientColor2 are drawn and the gradient ratios are ignored */
        COLORREF First = RGB(0, 0, 0), Second = RGB(255, 255, 255);
        TRIVERTEX Vertex[2];
        GRADIENT_RECT Mesh = { 0, 1 };

        ColorValue(Theme, Part, L"GradientColor1", First);
        ColorValue(Theme, Part, L"GradientColor2", Second);
        Vertex[0].x = Rect.left;
        Vertex[0].y = Rect.top;
        Vertex[0].Red = (COLOR16)(GetRValue(First) << 8);
        Vertex[0].Green = (COLOR16)(GetGValue(First) << 8);
        Vertex[0].Blue = (COLOR16)(GetBValue(First) << 8);
        Vertex[0].Alpha = 0xff00;
        Vertex[1].x = Rect.right;
        Vertex[1].y = Rect.bottom;
        Vertex[1].Red = (COLOR16)(GetRValue(Second) << 8);
        Vertex[1].Green = (COLOR16)(GetGValue(Second) << 8);
        Vertex[1].Blue = (COLOR16)(GetBValue(Second) << 8);
        Vertex[1].Alpha = 0xff00;
        GdiGradientFill(Dc, Vertex, 2, &Mesh, 1,
                        FillType == FillHorizontalGradient ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
        return S_OK;
    }
    if (FillType != FillSolid)
    {
        /* FIXME: radial gradient and tile image fills are not drawn */
        return S_OK;
    }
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
    Index = (std::max)((std::min)(Count, Part->StateId), 1) - 1;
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
        return CopyPiece(Destination, X, Y, (std::min)(Width, SourceWidth), (std::min)(Height, SourceHeight), Source,
                         SourceX, SourceY, Blend, TransparentColor);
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
        Grow = (std::min)(Grow, Remaining);
        BitBlt(Temp, Offset, 0, Grow, SourceHeight, Temp, 0, 0, SRCCOPY);
        Offset += Grow;
        Remaining -= Grow;
        Grow *= 2;
    }
    for (Offset = SourceHeight, Remaining = TileHeight - SourceHeight, Grow = SourceHeight; Remaining > 0;)
    {
        Grow = (std::min)(Grow, Remaining);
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
ComposeImageBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, RECT &Area, UINT Dpi)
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
    InterlockedIncrement(&ComposeCount);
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

        TargetSize.x = std::abs(TargetSize.x);
        TargetSize.y = std::abs(TargetSize.y);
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

enum
{
    ImageBlend,
    ImageCopy,
    ImageMasked,
    ImageDirect,
    ImageSeen
};

void
DropImages(HLNTMSSTYLES Theme, LONG MaxPixels, size_t MaxImages)
{
    while ((Theme->ImagePixels > MaxPixels || Theme->Images.size() > MaxImages) && !Theme->ImageUse.empty())
    {
        auto Oldest = Theme->Images.find(Theme->ImageUse.back());

        Theme->ImagePixels -= Oldest->second.Pixels;
        if (Oldest->second.Bitmap)
            DeleteObject(Oldest->second.Bitmap);
        if (Oldest->second.Mask)
            DeleteObject(Oldest->second.Mask);
        Theme->Images.erase(Oldest);
        Theme->ImageUse.pop_back();
    }
}

HBITMAP
ComposeInto(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, LONG Width, LONG Height, UINT Dpi, BYTE Fill,
            RECT &Drawn, ULONG **Pixels)
{
    BITMAPINFO Info = {};
    void *Bits = NULL;
    HBITMAP Bitmap;
    HDC ComposeDc;
    HGDIOBJ Old;
    HRESULT Result;

    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    if (!(ComposeDc = CreateCompatibleDC(Dc)))
        return NULL;
    Bitmap = CreateDIBSection(ComposeDc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (!Bitmap || !Bits)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        DeleteDC(ComposeDc);
        return NULL;
    }
    FillMemory(Bits, (SIZE_T)Width * Height * sizeof(ULONG), Fill);
    SetRect(&Drawn, 0, 0, Width, Height);
    Old = SelectObject(ComposeDc, Bitmap);
    Result = ComposeImageBackground(Theme, ComposeDc, Part, Drawn, Dpi);
    GdiFlush();
    SelectObject(ComposeDc, Old);
    DeleteDC(ComposeDc);
    if (Result != S_OK)
    {
        DeleteObject(Bitmap);
        return NULL;
    }
    *Pixels = (ULONG *)Bits;
    return Bitmap;
}

bool
CoverageMask(LntThemeImage &Entry, const ULONG *Low, const ULONG *High, LONG Width, LONG Height)
{
    LONG Stride = ((Width + 15) / 16) * 2;
    std::vector<BYTE> Bits((size_t)Stride * Height);
    bool Covered = true;

    for (LONG Y = 0; Y < Height; Y++)
    {
        for (LONG X = 0; X < Width; X++)
        {
            POINT Point = { X, Y };

            if (PtInRect(&Entry.Drawn, Point) && Low[Y * Width + X] == High[Y * Width + X])
                Bits[(size_t)Y * Stride + X / 8] |= (BYTE)(0x80 >> (X % 8));
            else if (PtInRect(&Entry.Drawn, Point))
                Covered = false;
        }
    }
    Entry.Kind = Covered ? ImageCopy : ImageMasked;
    if (Covered)
        return true;
    Entry.Mask = CreateBitmap(Width, Height, 1, 1, Bits.data());
    return Entry.Mask != NULL;
}

bool
FillImage(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, LONG Width, LONG Height, UINT Dpi, bool Alpha,
          LntThemeImage &Entry)
{
    ULONG *Low = NULL, *High = NULL;
    HBITMAP Bitmap, Second;
    RECT Drawn, Other;

    if (!(Bitmap = ComposeInto(Theme, Dc, Part, Width, Height, Dpi, 0x00, Drawn, &Low)))
        return false;
    Entry.Drawn = Drawn;
    Entry.Mask = NULL;
    if (Drawn.left < 0 || Drawn.top < 0 || Drawn.right > Width || Drawn.bottom > Height)
    {
        DeleteObject(Bitmap);
        Entry.Bitmap = NULL;
        Entry.Kind = ImageDirect;
        Entry.Pixels = 0;
        return true;
    }
    Entry.Kind = ImageBlend;
    if (!Alpha)
    {
        bool Made;

        if (!(Second = ComposeInto(Theme, Dc, Part, Width, Height, Dpi, 0xFF, Other, &High)))
        {
            DeleteObject(Bitmap);
            return false;
        }
        Made = EqualRect(&Drawn, &Other) && CoverageMask(Entry, Low, High, Width, Height);
        DeleteObject(Second);
        if (!Made)
        {
            DeleteObject(Bitmap);
            Entry.Kind = ImageSeen;
            return false;
        }
    }
    Entry.Bitmap = Bitmap;
    Entry.Pixels = Width * Height;
    return true;
}

const LntThemeImage *
ComposedImage(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, LONG Width, LONG Height, UINT Dpi, bool Alpha)
{
    const LONG MaxPixels = 256 * 1024;
    const size_t MaxImages = 128;
    WCHAR Size[48];
    std::wstring Key;
    LntThemeImage Entry = {};

    wsprintfW(Size, L"\x2%u\x2%ld\x2%ld", Dpi, Width, Height);
    Key = PartKey(Part, Size);
    auto Found = Theme->Images.find(Key);
    if (Found != Theme->Images.end())
    {
        Theme->ImageUse.splice(Theme->ImageUse.begin(), Theme->ImageUse, Found->second.Use);
        if (Found->second.Kind != ImageSeen)
            return &Found->second;
        if (!FillImage(Theme, Dc, Part, Width, Height, Dpi, Alpha, Found->second))
            return NULL;
        Theme->ImagePixels += Found->second.Pixels;
        DropImages(Theme, MaxPixels, MaxImages);
        return &Found->second;
    }
    Entry.Kind = ImageSeen;
    try
    {
        Theme->ImageUse.push_front(Key);
        Entry.Use = Theme->ImageUse.begin();
        Found = Theme->Images.emplace(Key, Entry).first;
    }
    catch (...)
    {
        if (!Theme->ImageUse.empty() && Theme->ImageUse.front() == Key)
            Theme->ImageUse.pop_front();
        throw;
    }
    DropImages(Theme, MaxPixels, MaxImages);
    return &Found->second;
}

HRESULT
DrawImageBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part, RECT &Area, UINT Dpi)
{
    static const BLENDFUNCTION Function = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    const LONG MaxImagePixels = 64 * 1024;
    LONG Width = Area.right - Area.left, Height = Area.bottom - Area.top, DrawnWidth, DrawnHeight;
    const LntThemeBitmap *Image;
    const LntThemeImage *Composed;
    RECT Source, Drawn;
    int ImageDpi;
    HDC ImageDc;
    HGDIOBJ Old;
    BOOL Done = TRUE;

    if (Width <= 0 || Height <= 0 || Width > MaxImagePixels / Height ||
        GetDeviceCaps(Dc, TECHNOLOGY) != DT_RASDISPLAY || GetDeviceCaps(Dc, BITSPIXEL) != 32 || GetLayout(Dc) != 0 ||
        GetGraphicsMode(Dc) != GM_COMPATIBLE || GetMapMode(Dc) != MM_TEXT ||
        !LoadPartImage(Theme, Part, Area, Dpi, false, &Image, Source, ImageDpi) ||
        !(Composed = ComposedImage(Theme, Dc, Part, Width, Height, Dpi, Image->HasAlpha != FALSE)) ||
        Composed->Kind == ImageDirect || Composed->Kind == ImageSeen)
        return ComposeImageBackground(Theme, Dc, Part, Area, Dpi);
    Drawn = Composed->Drawn;
    DrawnWidth = Drawn.right - Drawn.left;
    DrawnHeight = Drawn.bottom - Drawn.top;
    if (!IsRectEmpty(&Drawn))
    {
        if (!(ImageDc = CreateCompatibleDC(Dc)))
            return ComposeImageBackground(Theme, Dc, Part, Area, Dpi);
        Old = SelectObject(ImageDc, Composed->Bitmap);
        if (Composed->Kind == ImageBlend)
            Done = GdiAlphaBlend(Dc, Area.left + Drawn.left, Area.top + Drawn.top, DrawnWidth, DrawnHeight, ImageDc,
                                 Drawn.left, Drawn.top, DrawnWidth, DrawnHeight, Function);
        else if (Composed->Kind == ImageCopy)
            Done = BitBlt(Dc, Area.left + Drawn.left, Area.top + Drawn.top, DrawnWidth, DrawnHeight, ImageDc,
                          Drawn.left, Drawn.top, SRCCOPY);
        else
            Done = MaskBlt(Dc, Area.left + Drawn.left, Area.top + Drawn.top, DrawnWidth, DrawnHeight, ImageDc,
                           Drawn.left, Drawn.top, Composed->Mask, Drawn.left, Drawn.top,
                           MAKEROP4(SRCCOPY, 0x00AA0029));
        SelectObject(ImageDc, Old);
        DeleteDC(ImageDc);
    }
    if (!Done)
        return ComposeImageBackground(Theme, Dc, Part, Area, Dpi);
    OffsetRect(&Drawn, Area.left, Area.top);
    Area = Drawn;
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
    StretchDIBits(Dc, Area.left, Area.top, std::abs(Area.right - Area.left), std::abs(Area.bottom - Area.top), 0, 0,
                  1, 1, &Opaque, &Info, DIB_RGB_COLORS, SRCPAINT);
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

extern "C" HRESULT WINAPI
LntThemeGetMsstylesPartImage(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const RECT *Rect, BOOL Glyph,
                             HBITMAP *Bitmap, RECT *Source, BOOL *HasAlpha, BOOL *HasDefaultTransparent, INT *ImageDpi)
{
    try
    {
        const LntThemeBitmap *Image;
        RECT Area = {};
        std::wstring File;
        int Dpi;
        DWORD Error;

        if (!Theme || !Part || !Part->ClassName || !Bitmap || !Source)
            return E_INVALIDARG;
        if (Rect)
            Area = *Rect;
        if (!SelectImageFile(Theme, Part, Area, Part->Dpi ? Part->Dpi : 96, Glyph != FALSE, File, Dpi))
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        if (!PartImage(Theme, Part, File, &Image, *Source))
        {
            Error = GetLastError();
            return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
        }
        *Bitmap = Image->Bitmap;
        InterlockedIncrement(&BitmapCount);
        if (HasAlpha)
            *HasAlpha = Image->HasAlpha;
        if (HasDefaultTransparent)
            *HasDefaultTransparent = Image->HasDefaultTransparent;
        if (ImageDpi)
            *ImageDpi = Dpi;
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
    DropImages(Theme, 0, 0);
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

        if (!Theme || !Dc || !Part || !Part->ClassName || !Rect || (Flags & ~(DTBG_OMITBORDER | DTBG_OMITCONTENT)))
            return E_INVALIDARG;
        bool Defined = EnumValue(Theme, Part, L"BgType",
                                 { { L"IMAGEFILE", BackgroundImage }, { L"BORDERFILL", BackgroundBorderFill },
                                   { L"NONE", BackgroundNone } },
                                 Background);
        if (Background == BackgroundNone)
        {
            InterlockedIncrement(&DrawCount);
            return S_OK;
        }
        if (Background != BackgroundBorderFill && Background != BackgroundImage)
            return S_FALSE;
        if (Background == BackgroundImage)
        {
            const LntThemeBitmap *Image;
            std::wstring File;
            RECT Source;
            int ImageDpi;
            DWORD Error;

            if (!SelectImageFile(Theme, Part, *Rect, Part->Dpi ? Part->Dpi : 96, false, File, ImageDpi))
                return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            if (!PartImage(Theme, Part, File, &Image, Source))
            {
                Error = GetLastError();
                return Error ? HRESULT_FROM_WIN32(Error) : E_FAIL;
            }
        }
        if (Clip)
        {
            OldClip = CreateRectRgn(0, 0, 1, 1);
            HadClip = GetClipRgn(Dc, OldClip);
            IntersectClipRect(Dc, Clip->left, Clip->top, Clip->right, Clip->bottom);
        }
        RECT Drawn = *Rect;

        Result = S_FALSE;
        if (!Defined && !lstrcmpiW(Part->ClassName, L"MENU"))
            Result = DrawPopupBackground(Dc, Part, Drawn, Flags);
        if (Result == S_FALSE)
            Result = Background == BackgroundImage ? DrawImageBackground(Theme, Dc, Part, Drawn, Part->Dpi ? Part->Dpi : 96)
                                                   : DrawBorderFill(Theme, Dc, Part, Drawn, Flags);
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
        if (Upper(Part->ClassName) == L"TEXTSTYLE" && Upper(Property) == L"FONT" &&
            (Part->PartId == TEXT_BODYTEXT || Part->PartId == TEXT_INSTRUCTION) && LntTheme::TextStyleFont(Found))
        {
            if (Origin)
                *Origin = 1;
        }
        else if (!FindValue(Theme, Part, Property, Found, Origin))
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

extern "C" ULONG WINAPI
LntThemeGetMsstylesLookupCount(VOID)
{
    return (ULONG)LookupCount;
}

extern "C" ULONG WINAPI
LntThemeGetMsstylesComposeCount(VOID)
{
    return (ULONG)ComposeCount;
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
        std::wstring Name, Font;

        if (!Theme || !ClassName || !*ClassName)
            return E_INVALIDARG;
        Name = Upper(ClassName);
        if (AppName && *AppName)
            Name = Upper(AppName) + L"::" + Name;
        if (Name == L"SYSMETRICS")
            return S_FALSE;
        if (Name == L"TEXTSTYLE" && !Theme->Classes.count(Name) && LntTheme::TextStyleFont(Font))
            return S_OK;
        return Theme->Classes.count(Name) ? S_OK : S_FALSE;
    }
    catch (...)
    {
        return E_FAIL;
    }
}
