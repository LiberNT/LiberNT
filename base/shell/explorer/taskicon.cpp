/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load and scale the icons of the task buttons
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include "precomp.h"
#include <wincodec.h>

/* Sizes that icon files carry; the next one up leaves only scaling down to do */
static INT StoredIconSize(INT Size)
{
    static const INT Sizes[] = { 16, 24, 32, 48, 64, 96, 128 };

    for (UINT i = 0; i < _countof(Sizes); ++i)
    {
        if (Sizes[i] >= Size)
            return Sizes[i];
    }
    return 256;
}

static INT IconWidth(HICON Icon)
{
    ICONINFO Info;
    BITMAP Mask = { 0 };

    if (!GetIconInfo(Icon, &Info))
        return 0;
    GetObjectW(Info.hbmMask, sizeof(Mask), &Mask);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    DeleteObject(Info.hbmMask);
    return Mask.bmWidth;
}

static HICON ScaleIcon(HICON Icon, INT Size)
{
    CComPtr<IWICImagingFactory> Factory;
    CComPtr<IWICBitmap> Source;
    CComPtr<IWICFormatConverter> Premultiplied, Straight;
    CComPtr<IWICBitmapScaler> Scaler;
    BITMAPINFO Info = {};
    ICONINFO Scaled = { TRUE };
    HICON Result = NULL;
    BYTE *Bits;

    if (FAILED(Factory.CoCreateInstance(CLSID_WICImagingFactory, IID_IWICImagingFactory, NULL, CLSCTX_INPROC_SERVER)) ||
        FAILED(Factory->CreateBitmapFromHICON(Icon, &Source)) ||
        FAILED(Factory->CreateFormatConverter(&Premultiplied)) ||
        FAILED(Premultiplied->Initialize(Source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0,
                                         WICBitmapPaletteTypeCustom)) ||
        FAILED(Factory->CreateBitmapScaler(&Scaler)) ||
        FAILED(Scaler->Initialize(Premultiplied, Size, Size, WICBitmapInterpolationModeFant)) ||
        FAILED(Factory->CreateFormatConverter(&Straight)) ||
        FAILED(Straight->Initialize(Scaler, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0,
                                    WICBitmapPaletteTypeCustom)))
    {
        return NULL;
    }
    Info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    Info.bmiHeader.biWidth = Size;
    Info.bmiHeader.biHeight = -Size;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Scaled.hbmColor = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    Scaled.hbmMask = CreateBitmap(Size, Size, 1, 1, NULL);
    if (Scaled.hbmColor && Scaled.hbmMask && SUCCEEDED(Straight->CopyPixels(NULL, Size * 4, Size * Size * 4, Bits)))
        Result = CreateIconIndirect(&Scaled);
    if (Scaled.hbmColor)
        DeleteObject(Scaled.hbmColor);
    if (Scaled.hbmMask)
        DeleteObject(Scaled.hbmMask);
    return Result;
}

/* Returns NULL when the icon already has the size or cannot be scaled */
HICON CreateTaskIcon(HICON Icon, INT Size)
{
    INT Width = Icon ? IconWidth(Icon) : 0, Stored = StoredIconSize(Size);
    HICON Larger = NULL, Result;

    if (Width <= 0 || Width == Size)
        return NULL;
    if (Width < Size)
        Larger = (HICON)CopyImage(Icon, IMAGE_ICON, Stored, Stored, LR_COPYFROMRESOURCE);
    if (Larger && Stored == Size)
        return Larger;
    Result = ScaleIcon(Larger ? Larger : Icon, Size);
    if (Larger)
        DestroyIcon(Larger);
    return Result;
}

HICON LoadTaskIcon(PCWSTR Path, INT Size)
{
    SHFILEINFOW Info = { 0 };
    HICON Icon = NULL;
    UINT Id;
    INT Stored = StoredIconSize(Size);

    if (!SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICONLOCATION) || !Info.szDisplayName[0] ||
        PrivateExtractIconsW(Info.szDisplayName, Info.iIcon, Stored, Stored, &Icon, &Id, 1, LR_DEFAULTCOLOR) != 1)
    {
        return NULL;
    }
    return Icon;
}

/* The theme's own drawing of a program that comes with the system, or NULL; hWnd is NULL for a pinned program */
HICON LoadThemeTaskIcon(PCWSTR Path, HWND hWnd, INT Size)
{
    WCHAR Name[64], Class[32];

    if (!ShellThemeProgramName(Path, Name, _countof(Name)))
        return NULL;
    /* The folder stands for File Explorer windows, not for the shell's dialogs */
    if (hWnd && !lstrcmpiW(Name, L"app-explorer") &&
        (!GetClassNameW(hWnd, Class, _countof(Class)) ||
         (lstrcmpiW(Class, L"CabinetWClass") && lstrcmpiW(Class, L"ExploreWClass"))))
    {
        return NULL;
    }
    return ShellCopyThemeIcon(Name, Size);
}
