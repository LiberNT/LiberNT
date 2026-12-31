/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Picture files and the clipboard
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "codec.h"
#include "psd.h"

#include <objidl.h>
#include <shlwapi.h>
#include <initguid.h>
#include <gdiplus.h>

namespace Paint
{

static bool ReadWhole(const wchar_t *path, HGLOBAL *memory, SIZE_T *size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    LARGE_INTEGER length;
    BYTE *data;
    DWORD done;
    bool good;

    *memory = NULL;
    *size = 0;
    if (file == INVALID_HANDLE_VALUE)
        return false;
    good = GetFileSizeEx(file, &length) && length.QuadPart <= MAXLONG;
    if (good && length.QuadPart)
    {
        *memory = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)length.QuadPart);
        data = *memory ? (BYTE *)GlobalLock(*memory) : NULL;
        good = data && ReadFile(file, data, (DWORD)length.QuadPart, &done, NULL) && done == length.QuadPart;
        if (data)
            GlobalUnlock(*memory);
        *size = (SIZE_T)length.QuadPart;
    }
    CloseHandle(file);
    if (!good && *memory)
    {
        GlobalFree(*memory);
        *memory = NULL;
    }
    return good;
}

static bool WriteWhole(const wchar_t *path, const void *data, DWORD size)
{
    wchar_t folder[MAX_PATH], temporary[MAX_PATH];
    bool swap = lstrlenW(path) < MAX_PATH - 16;
    HANDLE file;
    DWORD done = 0;
    bool good;

    if (swap)
    {
        lstrcpynW(folder, path, MAX_PATH);
        PathRemoveFileSpecW(folder);
        swap = GetTempFileNameW(folder[0] ? folder : L".", L"pnt", 0, temporary) != 0;
    }
    file = CreateFileW(swap ? temporary : path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    good = WriteFile(file, data, size, &done, NULL) && done == size && FlushFileBuffers(file);
    CloseHandle(file);
    if (!swap)
        return good;
    if (good && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
        good = ReplaceFileW(path, temporary, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL) ||
               MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING);
    else if (good)
        good = MoveFileExW(temporary, path, 0) != FALSE;
    if (!good)
        DeleteFileW(temporary);
    return good;
}

static void ApplyOrientation(Gdiplus::Image *image)
{
    union
    {
        Gdiplus::PropertyItem Item;
        BYTE Room[128];
    } property;
    UINT size = image->GetPropertyItemSize(PropertyTagOrientation);
    static const Gdiplus::RotateFlipType Turns[] = {
        Gdiplus::RotateNoneFlipNone, Gdiplus::RotateNoneFlipNone, Gdiplus::RotateNoneFlipX,
        Gdiplus::Rotate180FlipNone,  Gdiplus::Rotate180FlipX,     Gdiplus::Rotate90FlipX,
        Gdiplus::Rotate90FlipNone,   Gdiplus::Rotate270FlipX,     Gdiplus::Rotate270FlipNone };

    if (!size || size > sizeof(property) ||
        image->GetPropertyItem(PropertyTagOrientation, size, &property.Item) != Gdiplus::Ok ||
        property.Item.type != PropertyTagTypeShort || property.Item.length < 2)
        return;
    WORD turn = *(WORD *)property.Item.value;
    if (turn >= 2 && turn <= 8)
        image->RotateFlip(Turns[turn]);
}

static LoadResult Decode(IStream *stream, Image **out)
{
    LoadResult result = LoadResult::Failed;
    Gdiplus::Image *source = Gdiplus::Image::FromStream(stream);
    Image *image = NULL;

    *out = NULL;
    if (!source || source->GetLastStatus() != Gdiplus::Ok)
    {
        delete source;
        return result;
    }
    ApplyOrientation(source);
    INT width = (INT)source->GetWidth(), height = (INT)source->GetHeight();
    if (width > 0 && height > 0)
    {
        image = Image::Create(width, height);
        if (!image)
            result = LoadResult::TooLarge;
    }
    if (image)
    {
        bool drawn;
        if (source->GetType() == Gdiplus::ImageTypeBitmap)
        {
            Gdiplus::Rect all(0, 0, width, height);
            Gdiplus::BitmapData data;
            data.Width = (UINT)width;
            data.Height = (UINT)height;
            data.Stride = width * 4;
            data.PixelFormat = PixelFormat32bppPARGB;
            data.Scan0 = image->Data;
            data.Reserved = 0;
            drawn = ((Gdiplus::Bitmap *)source)->LockBits(&all, Gdiplus::ImageLockModeRead |
                                                          Gdiplus::ImageLockModeUserInputBuf,
                                                          PixelFormat32bppPARGB, &data) == Gdiplus::Ok;
            if (drawn)
                ((Gdiplus::Bitmap *)source)->UnlockBits(&data);
        }
        else
        {
            Gdiplus::Bitmap target(width, height, width * 4, PixelFormat32bppPARGB, (BYTE *)image->Data);
            Gdiplus::Graphics graphics(&target);
            graphics.Clear(Gdiplus::Color(255, 255, 255, 255));
            drawn = graphics.DrawImage(source, 0, 0, width, height) == Gdiplus::Ok;
            graphics.Flush(Gdiplus::FlushIntentionSync);
        }
        for (size_t i = 0; i < (size_t)width * height; i++)
        {
            Pixel p = image->Data[i];
            unsigned a = AlphaOf(p);
            image->Data[i] = MakePixel(a, Min(a, RedOf(p)), Min(a, GreenOf(p)), Min(a, BlueOf(p)));
        }
        if (drawn)
        {
            *out = image;
            result = LoadResult::Good;
        }
        else
            image->Release();
    }
    delete source;
    return result;
}

LoadResult LoadPicture(const wchar_t *path, const wchar_t *layerName, Document **document)
{
    HGLOBAL memory;
    SIZE_T size;
    LoadResult result = LoadResult::Failed;
    const uint8_t *data;
    IStream *stream;
    Image *image;

    *document = NULL;
    if (!ReadWhole(path, &memory, &size))
        return LoadResult::Failed;
    if (!size)
        return LoadResult::Empty;
    data = (const uint8_t *)GlobalLock(memory);
    if (IsLayerFile(data, size) || IsPsd(data, size))
    {
        *document = IsPsd(data, size) ? LoadPsd(data, size, layerName) : LoadLayers(data, size);
        result = *document ? LoadResult::Good : LoadResult::Failed;
        GlobalUnlock(memory);
        GlobalFree(memory);
        return result;
    }
    GlobalUnlock(memory);
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream)))
    {
        GlobalFree(memory);
        return result;
    }
    result = Decode(stream, &image);
    stream->Release();
    if (result == LoadResult::Good)
        *document = Document::FromImage(image, layerName);
    return result == LoadResult::Good && !*document ? LoadResult::Failed : result;
}

bool IsPsdName(const wchar_t *path)
{
    return !lstrcmpiW(PathFindExtensionW(path), L".psd");
}

bool KeepsLayers(const wchar_t *path)
{
    return !lstrcmpiW(PathFindExtensionW(path), L".lpaint") || IsPsdName(path);
}

static bool FindEncoder(const wchar_t *mime, CLSID *id)
{
    UINT count = 0, size = 0;
    Gdiplus::ImageCodecInfo *codecs;
    bool found = false;

    if (Gdiplus::DllExports::GdipGetImageEncodersSize(&count, &size) != Gdiplus::Ok || !size ||
        !(codecs = (Gdiplus::ImageCodecInfo *)malloc(size)))
        return false;
    if (Gdiplus::DllExports::GdipGetImageEncoders(count, size, codecs) == Gdiplus::Ok)
    {
        for (UINT i = 0; i < count && !found; i++)
        {
            if (!lstrcmpiW(codecs[i].MimeType, mime))
            {
                *id = codecs[i].Clsid;
                found = true;
            }
        }
    }
    free(codecs);
    return found;
}

static IStream *Encode(const Image *image, const wchar_t *extension)
{
    static const struct
    {
        const wchar_t *Extension, *Mime;
        bool Alpha;
    } Types[] = {
        { L".png", L"image/png", true },   { L".jpg", L"image/jpeg", false },  { L".jpeg", L"image/jpeg", false },
        { L".jpe", L"image/jpeg", false }, { L".jfif", L"image/jpeg", false }, { L".bmp", L"image/bmp", false },
        { L".dib", L"image/bmp", false },  { L".gif", L"image/gif", true },    { L".tif", L"image/tiff", true },
        { L".tiff", L"image/tiff", true } };
    Gdiplus::EncoderParameters options;
    ULONG quality = 92;
    IStream *stream = NULL;
    Image *flat = NULL;
    CLSID encoder;
    int type = -1;
    bool good = false;

    for (int i = 0; i < (int)ARRAYSIZE(Types); i++)
    {
        if (!lstrcmpiW(extension, Types[i].Extension))
            type = i;
    }
    if (type < 0 || !FindEncoder(Types[type].Mime, &encoder) || !(flat = image->Clone()))
        return NULL;
    for (size_t i = 0; i < (size_t)flat->Width * flat->Height; i++)
        flat->Data[i] = Types[type].Alpha ? Unpremultiply(flat->Data[i]) : Over(flat->Data[i], 0xFFFFFFFF);
    options.Count = 1;
    options.Parameter[0].Guid = Gdiplus::EncoderQuality;
    options.Parameter[0].NumberOfValues = 1;
    options.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    options.Parameter[0].Value = &quality;
    if (SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &stream)))
    {
        Gdiplus::Bitmap whole(flat->Width, flat->Height, flat->Width * 4,
                              Types[type].Alpha ? PixelFormat32bppARGB : PixelFormat32bppRGB, (BYTE *)flat->Data);
        if (Types[type].Alpha)
            good = whole.Save(stream, &encoder, NULL) == Gdiplus::Ok;
        else
        {
            Gdiplus::Bitmap *plain = whole.Clone(0, 0, flat->Width, flat->Height, PixelFormat24bppRGB);
            good = plain && plain->Save(stream, &encoder, lstrcmpW(Types[type].Mime, L"image/jpeg") ? NULL :
                                                          &options) == Gdiplus::Ok;
            delete plain;
        }
    }
    flat->Release();
    if (!good && stream)
    {
        stream->Release();
        stream = NULL;
    }
    return stream;
}

bool SaveImage(const Image *image, const wchar_t *path)
{
    IStream *stream = Encode(image, PathFindExtensionW(path));
    HGLOBAL memory;
    STATSTG stat;
    bool good = false;

    if (!stream)
        return false;
    if (SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)) && !stat.cbSize.HighPart &&
        SUCCEEDED(GetHGlobalFromStream(stream, &memory)))
    {
        void *data = GlobalLock(memory);
        good = data && WriteWhole(path, data, stat.cbSize.LowPart);
        GlobalUnlock(memory);
    }
    stream->Release();
    return good;
}

bool SavePicture(const Document *document, const wchar_t *path)
{
    if (KeepsLayers(path))
    {
        List<uint8_t> bytes;
        return (IsPsdName(path) ? SavePsd(document, &bytes) : SaveLayers(document, &bytes)) &&
               WriteWhole(path, bytes.Data(), (DWORD)bytes.Count());
    }
    return SaveImage(document->Flat(), path);
}

HBITMAP MakeSection(HDC dc, int width, int height, void **bits)
{
    BITMAPINFO info;

    ZeroMemory(&info, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    return CreateDIBSection(dc, &info, DIB_RGB_COLORS, bits, NULL, 0);
}

static HGLOBAL MakeDib(const Image *image)
{
    SIZE_T bytes = image->Bytes();
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(BITMAPV5HEADER) + bytes);
    BITMAPV5HEADER *header = memory ? (BITMAPV5HEADER *)GlobalLock(memory) : NULL;
    Pixel *out;

    if (!header)
    {
        if (memory)
            GlobalFree(memory);
        return NULL;
    }
    header->bV5Size = sizeof(*header);
    header->bV5Width = image->Width;
    header->bV5Height = image->Height;
    header->bV5Planes = 1;
    header->bV5BitCount = 32;
    header->bV5Compression = BI_BITFIELDS;
    header->bV5SizeImage = (DWORD)bytes;
    header->bV5RedMask = 0x00FF0000;
    header->bV5GreenMask = 0x0000FF00;
    header->bV5BlueMask = 0x000000FF;
    header->bV5AlphaMask = 0xFF000000;
    header->bV5CSType = LCS_sRGB;
    header->bV5Intent = LCS_GM_IMAGES;
    out = (Pixel *)(header + 1);
    for (int y = image->Height - 1; y >= 0; y--)
    {
        const Pixel *row = image->Row(y);
        for (int x = 0; x < image->Width; x++)
            *out++ = Unpremultiply(row[x]);
    }
    GlobalUnlock(memory);
    return memory;
}

bool CopyImage(HWND owner, const Image *image)
{
    HGLOBAL dib = MakeDib(image), png = NULL;
    IStream *stream = Encode(image, L".png");
    UINT format = RegisterClipboardFormatW(L"PNG");
    STATSTG stat;
    HGLOBAL memory;
    bool good = false;

    if (stream)
    {
        if (SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)) && SUCCEEDED(GetHGlobalFromStream(stream, &memory)) &&
            (png = GlobalAlloc(GMEM_MOVEABLE, stat.cbSize.LowPart)))
        {
            void *from = GlobalLock(memory), *to = GlobalLock(png);
            if (from && to)
                memcpy(to, from, stat.cbSize.LowPart);
            GlobalUnlock(memory);
            GlobalUnlock(png);
        }
        stream->Release();
    }
    if (dib && OpenClipboard(owner))
    {
        EmptyClipboard();
        good = SetClipboardData(CF_DIBV5, dib) != NULL;
        if (good)
            dib = NULL;
        if (png && SetClipboardData(format, png))
            png = NULL;
        CloseClipboard();
    }
    if (dib)
        GlobalFree(dib);
    if (png)
        GlobalFree(png);
    return good;
}

static Image *FromDib(const BITMAPINFOHEADER *header, SIZE_T size)
{
    const BITMAPV5HEADER *wide = (const BITMAPV5HEADER *)header;
    int width, height;
    DWORD colors, masks;
    SIZE_T stride, offset;
    const BYTE *bits;
    Image *image;
    HDC dc;
    HBITMAP bitmap;
    void *data;
    bool alpha;

    if (size < sizeof(*header) || header->biSize < sizeof(*header) || header->biSize > size ||
        header->biWidth <= 0 || header->biHeight == (LONG)MINLONG || header->biHeight == 0 ||
        (header->biBitCount != 1 && header->biBitCount != 4 && header->biBitCount != 8 &&
         header->biBitCount != 16 && header->biBitCount != 24 && header->biBitCount != 32) ||
        header->biClrUsed > 256)
        return NULL;
    width = header->biWidth;
    height = header->biHeight < 0 ? -header->biHeight : header->biHeight;
    if (width > MaxSide || height > MaxSide)
        return NULL;
    colors = header->biBitCount <= 8 ? (header->biClrUsed ? header->biClrUsed : 1u << header->biBitCount) :
                                       header->biClrUsed;
    masks = header->biCompression == BI_BITFIELDS && header->biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0;
    offset = header->biSize + masks + colors * sizeof(RGBQUAD);
    stride = (((SIZE_T)width * header->biBitCount + 31) / 32) * 4;
    if (offset > size || ((header->biCompression == BI_RGB || header->biCompression == BI_BITFIELDS) &&
                          stride * height > size - offset) ||
        !(image = Image::Create(width, height)))
        return NULL;
    bits = (const BYTE *)header + offset;
    alpha = header->biSize >= sizeof(BITMAPV4HEADER) && header->biBitCount == 32 &&
            header->biCompression == BI_BITFIELDS && wide->bV5AlphaMask == 0xFF000000 &&
            wide->bV5RedMask == 0x00FF0000 && wide->bV5GreenMask == 0x0000FF00 && wide->bV5BlueMask == 0x000000FF;
    if (alpha)
    {
        bool solid = false;
        for (int y = 0; y < height; y++)
        {
            const Pixel *from = (const Pixel *)(bits + stride * (header->biHeight < 0 ? y : height - 1 - y));
            for (int x = 0; x < width; x++)
            {
                image->Row(y)[x] = Premultiply(from[x]);
                solid |= AlphaOf(from[x]) != 0;
            }
        }
        if (solid)
            return image;
    }
    dc = CreateCompatibleDC(NULL);
    bitmap = MakeSection(dc, width, height, &data);
    if (bitmap)
    {
        HGDIOBJ old = SelectObject(dc, bitmap);
        SetDIBitsToDevice(dc, 0, 0, width, height, 0, 0, 0, height, bits, (const BITMAPINFO *)header, DIB_RGB_COLORS);
        GdiFlush();
        for (size_t i = 0; i < (size_t)width * height; i++)
            image->Data[i] = ((const Pixel *)data)[i] | 0xFF000000;
        SelectObject(dc, old);
        DeleteObject(bitmap);
    }
    else
        Drop(image);
    DeleteDC(dc);
    return image;
}

static Image *FromMetafile(HENHMETAFILE file)
{
    Gdiplus::Metafile *metafile = new Gdiplus::Metafile(file, FALSE);
    int width = (int)metafile->GetWidth(), height = (int)metafile->GetHeight();
    Image *image = metafile->GetLastStatus() == Gdiplus::Ok ? Image::Create(width, height) : NULL;

    if (image)
    {
        Gdiplus::Bitmap target(width, height, width * 4, PixelFormat32bppPARGB, (BYTE *)image->Data);
        Gdiplus::Graphics graphics(&target);
        graphics.DrawImage(metafile, 0, 0, width, height);
        graphics.Flush(Gdiplus::FlushIntentionSync);
    }
    delete metafile;
    return image;
}

Image *PasteClipboard(HWND owner)
{
    UINT png = RegisterClipboardFormatW(L"PNG");
    Image *image = NULL;
    HANDLE data;

    if (!OpenClipboard(owner))
        return NULL;
    if ((data = GetClipboardData(png)))
    {
        SIZE_T size = GlobalSize(data);
        void *from = GlobalLock(data);
        HGLOBAL copy = from ? GlobalAlloc(GMEM_MOVEABLE, size) : NULL;
        IStream *stream;
        if (copy)
        {
            memcpy(GlobalLock(copy), from, size);
            GlobalUnlock(copy);
            if (SUCCEEDED(CreateStreamOnHGlobal(copy, TRUE, &stream)))
            {
                Decode(stream, &image);
                stream->Release();
            }
            else
                GlobalFree(copy);
        }
        if (from)
            GlobalUnlock(data);
    }
    for (int i = 0; !image && i < 2; i++)
    {
        if ((data = GetClipboardData(i ? CF_DIB : CF_DIBV5)))
        {
            const BITMAPINFOHEADER *header = (const BITMAPINFOHEADER *)GlobalLock(data);
            if (header)
                image = FromDib(header, GlobalSize(data));
            GlobalUnlock(data);
        }
    }
    if (!image && (data = GetClipboardData(CF_ENHMETAFILE)))
        image = FromMetafile((HENHMETAFILE)data);
    CloseClipboard();
    return image;
}

}
