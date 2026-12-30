/*
 * PROJECT:     LiberNT user32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Desktop wallpaper decoding for image formats win32k cannot load
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "user_private.h"
#include "objbase.h"
#include "gdiplus.h"

typedef GpStatus (WINGDIPAPI *PGDIPLUS_STARTUP)(ULONG_PTR*, const struct GdiplusStartupInput*, struct GdiplusStartupOutput*);
typedef VOID (WINGDIPAPI *PGDIPLUS_SHUTDOWN)(ULONG_PTR);
typedef GpStatus (WINGDIPAPI *PGDIP_CREATE_BITMAP_FROM_FILE)(GDIPCONST WCHAR*, GpBitmap**);
typedef GpStatus (WINGDIPAPI *PGDIP_DISPOSE_IMAGE)(GpImage*);
typedef GpStatus (WINGDIPAPI *PGDIP_GET_IMAGE_SIZE)(GpImage*, UINT*);
typedef GpStatus (WINGDIPAPI *PGDIP_LOCK_BITS)(GpBitmap*, GDIPCONST GpRect*, UINT, PixelFormat, BitmapData*);
typedef GpStatus (WINGDIPAPI *PGDIP_UNLOCK_BITS)(GpBitmap*, BitmapData*);
typedef GpStatus (WINGDIPAPI *PGDIP_GET_RAW_FORMAT)(GpImage*, GUID*);
typedef GpStatus (WINGDIPAPI *PGDIP_ENCODERS_SIZE)(UINT*, UINT*);
typedef GpStatus (WINGDIPAPI *PGDIP_ENCODERS)(UINT, UINT, ImageCodecInfo*);
typedef GpStatus (WINGDIPAPI *PGDIP_SAVE_IMAGE)(GpImage*, GDIPCONST WCHAR*, GDIPCONST CLSID*, GDIPCONST EncoderParameters*);

static BOOL append_path( WCHAR *path, const WCHAR *part )
{
    SIZE_T length = lstrlenW( path ), extra = lstrlenW( part );

    if (length + extra >= MAX_PATH) return FALSE;
    memcpy( path + length, part, (extra + 1) * sizeof(WCHAR) );
    return TRUE;
}

static BOOL get_transcoded_wallpaper_path( WCHAR *path, BOOL create )
{
    static const WCHAR *parts[] = { L"\\Microsoft", L"\\Windows", L"\\Themes" };
    DWORD length;
    ULONG i;

    length = GetEnvironmentVariableW( L"APPDATA", path, MAX_PATH );
    if (length == 0 || length >= MAX_PATH) return FALSE;

    for (i = 0; i < ARRAY_SIZE(parts); i++)
    {
        if (!append_path( path, parts[i] )) return FALSE;
        if (create && !CreateDirectoryW( path, NULL ) && GetLastError() != ERROR_ALREADY_EXISTS) return FALSE;
    }
    return append_path( path, L"\\TranscodedWallpaper" );
}

static BOOL is_bitmap_file( const WCHAR *source, BOOL *readable )
{
    HANDLE file;
    WORD signature = 0;
    DWORD read = 0;

    *readable = FALSE;
    file = CreateFileW( source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
    if (file == INVALID_HANDLE_VALUE) return FALSE;

    *readable = ReadFile( file, &signature, sizeof(signature), &read, NULL ) && read == sizeof(signature);
    CloseHandle( file );
    return *readable && signature == 0x4D42;
}

static HBITMAP create_wallpaper_bitmap( const BitmapData *data )
{
    BITMAPINFO info = { { 0 } };
    HBITMAP bitmap;
    HDC dc;

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = data->Width;
    info.bmiHeader.biHeight = -(LONG)data->Height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    dc = NtUserGetDC( NULL );
    if (!dc) return NULL;
    bitmap = CreateDIBitmap( dc, &info.bmiHeader, CBM_INIT, data->Scan0, &info, DIB_RGB_COLORS );
    ReleaseDC( NULL, dc );
    return bitmap;
}

static void save_transcoded_wallpaper( HMODULE gdiplus, GpImage *image, const WCHAR *transcoded )
{
    PGDIP_GET_RAW_FORMAT get_raw_format = (PGDIP_GET_RAW_FORMAT)GetProcAddress( gdiplus, "GdipGetImageRawFormat" );
    PGDIP_ENCODERS_SIZE get_size = (PGDIP_ENCODERS_SIZE)GetProcAddress( gdiplus, "GdipGetImageEncodersSize" );
    PGDIP_ENCODERS get_encoders = (PGDIP_ENCODERS)GetProcAddress( gdiplus, "GdipGetImageEncoders" );
    PGDIP_SAVE_IMAGE save_image = (PGDIP_SAVE_IMAGE)GetProcAddress( gdiplus, "GdipSaveImageToFile" );
    ImageCodecInfo *codecs;
    UINT count = 0, size = 0, i;
    GUID format;

    if (!get_raw_format || !get_size || !get_encoders || !save_image ||
        get_raw_format( image, &format ) != Ok || get_size( &count, &size ) != Ok || size == 0)
        return;

    codecs = HeapAlloc( GetProcessHeap(), 0, size );
    if (!codecs) return;

    if (get_encoders( count, size, codecs ) == Ok)
    {
        for (i = 0; i < count; i++)
        {
            if (IsEqualGUID( &codecs[i].FormatID, &format ))
            {
                SetFileAttributesW( transcoded, FILE_ATTRIBUTE_NORMAL );
                save_image( image, transcoded, &codecs[i].Clsid, NULL );
                break;
            }
        }
    }
    HeapFree( GetProcessHeap(), 0, codecs );
}

static HBITMAP decode_wallpaper( const WCHAR *source, UINT winini )
{
    PGDIPLUS_STARTUP startup;
    PGDIPLUS_SHUTDOWN shutdown;
    PGDIP_CREATE_BITMAP_FROM_FILE create_bitmap;
    PGDIP_DISPOSE_IMAGE dispose_image;
    PGDIP_GET_IMAGE_SIZE get_width, get_height;
    PGDIP_LOCK_BITS lock_bits;
    PGDIP_UNLOCK_BITS unlock_bits;
    struct GdiplusStartupInput input = { 1, NULL, FALSE, FALSE };
    WCHAR transcoded[MAX_PATH];
    ULONG_PTR token = 0;
    GpBitmap *image = NULL;
    BitmapData data;
    GpRect rect;
    HMODULE gdiplus;
    HBITMAP bitmap = NULL;
    UINT width, height;

    gdiplus = LoadLibraryW( L"gdiplus.dll" );
    if (!gdiplus) return NULL;

    startup = (PGDIPLUS_STARTUP)GetProcAddress( gdiplus, "GdiplusStartup" );
    shutdown = (PGDIPLUS_SHUTDOWN)GetProcAddress( gdiplus, "GdiplusShutdown" );
    create_bitmap = (PGDIP_CREATE_BITMAP_FROM_FILE)GetProcAddress( gdiplus, "GdipCreateBitmapFromFile" );
    dispose_image = (PGDIP_DISPOSE_IMAGE)GetProcAddress( gdiplus, "GdipDisposeImage" );
    get_width = (PGDIP_GET_IMAGE_SIZE)GetProcAddress( gdiplus, "GdipGetImageWidth" );
    get_height = (PGDIP_GET_IMAGE_SIZE)GetProcAddress( gdiplus, "GdipGetImageHeight" );
    lock_bits = (PGDIP_LOCK_BITS)GetProcAddress( gdiplus, "GdipBitmapLockBits" );
    unlock_bits = (PGDIP_UNLOCK_BITS)GetProcAddress( gdiplus, "GdipBitmapUnlockBits" );

    if (startup && shutdown && create_bitmap && dispose_image && get_width && get_height && lock_bits &&
        unlock_bits && startup( &token, &input, NULL ) == Ok)
    {
        if (create_bitmap( source, &image ) == Ok)
        {
            if (get_width( (GpImage *)image, &width ) == Ok && get_height( (GpImage *)image, &height ) == Ok &&
                width && height && width <= MAXLONG / 4 && height <= MAXLONG)
            {
                rect.X = 0;
                rect.Y = 0;
                rect.Width = width;
                rect.Height = height;
                if (lock_bits( image, &rect, ImageLockModeRead, PixelFormat32bppRGB, &data ) == Ok)
                {
                    if (data.Stride == (INT)(width * 4))
                        bitmap = create_wallpaper_bitmap( &data );
                    unlock_bits( image, &data );
                }
            }
            if (bitmap && (winini & SPIF_UPDATEINIFILE) && get_transcoded_wallpaper_path( transcoded, TRUE ) &&
                lstrcmpiW( source, transcoded ) != 0)
                save_transcoded_wallpaper( gdiplus, (GpImage *)image, transcoded );
            dispose_image( (GpImage *)image );
        }
        shutdown( token );
    }

    FreeLibrary( gdiplus );
    return bitmap;
}

/* The wallpaper as a device bitmap, which win32k keeps after the calling process is gone */
HBITMAP load_wallpaper_bitmap( const WCHAR *path, UINT winini )
{
    WCHAR source[MAX_PATH];
    DWORD length;
    BOOL readable;

    length = ExpandEnvironmentStringsW( path, source, ARRAY_SIZE(source) );
    if (length == 0 || length > ARRAY_SIZE(source) || !source[0]) return NULL;
    if (is_bitmap_file( source, &readable ))
        return LoadImageW( 0, source, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE );
    if (!readable) return NULL;
    return decode_wallpaper( source, winini );
}
