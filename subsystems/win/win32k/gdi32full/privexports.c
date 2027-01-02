/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The undocumented gdi32.dll exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "gdi_private.h"
#include "winuser.h"
#include "winnls.h"
#include "winternl.h"

typedef struct _ENGINE_TIME
{
    USHORT Year;
    USHORT Month;
    USHORT Day;
    USHORT Hour;
    USHORT Minute;
    USHORT Second;
    USHORT Milliseconds;
    USHORT Weekday;
} ENGINE_TIME;

typedef struct _XLATE_HEADER
{
    ULONG Unique;
    ULONG Flags;
    USHORT SourceType;
    USHORT TargetType;
    ULONG Entries;
    ULONG *Vector;
} XLATE_HEADER;

HGDIOBJ WINAPI GdiFixUpHandle(HGDIOBJ Object)
{
    HGDIOBJ Full;

    if (HIWORD(HandleToULong(Object)))
        return NULL;
    Full = get_full_gdi_handle(Object);
    return Full ? Full : Object;
}

BOOL WINAPI GdiValidateHandle(HGDIOBJ Object)
{
    DWORD Error = GetLastError();
    BOOL Valid = HIWORD(HandleToULong(Object)) && GetObjectType(Object);

    SetLastError(Error);
    return Valid;
}

BOOL WINAPI GdiIsScreenDC(HDC Dc)
{
    DWORD Error = GetLastError();
    BOOL Screen = GetObjectType(Dc) == OBJ_DC && GetDeviceCaps(Dc, TECHNOLOGY) == DT_RASDISPLAY;

    SetLastError(Error);
    return Screen;
}

HFONT WINAPI GetHFONT(HDC Dc)
{
    DWORD Error = GetLastError();
    HFONT Font = GetCurrentObject(Dc, OBJ_FONT);

    SetLastError(Error);
    return Font;
}

BOOL WINAPI GdiReleaseDC(HDC Dc)
{
    return TRUE;
}

void WINAPI GdiSetLastError(DWORD Error)
{
    SetLastError(Error);
}

BOOL WINAPI GetCurrentDpiInfo(HMONITOR Monitor, void *Information)
{
    NTSTATUS Status = NtGdiGetCurrentDpiInfo(Monitor, Information);

    if (NT_SUCCESS(Status))
        return TRUE;
    SetLastError(RtlNtStatusToDosError(Status));
    return FALSE;
}

DWORD WINAPI SetLayoutWidth(HDC Dc, LONG Width, DWORD Layout)
{
    return NtGdiSetLayout(Dc, Width, Layout);
}

BOOL WINAPI GetCharABCWidthsFloatI(HDC Dc, UINT First, UINT Count, WORD *Glyphs, ABCFLOAT *Widths)
{
    if (!Widths)
        return FALSE;
    return NtGdiGetCharABCWidthsW(Dc, First, Count, Glyphs, NTGDI_GETCHARABCWIDTHS_INDICES, Widths);
}

DWORD WINAPI GdiGetBitmapBitsSize(const BITMAPINFO *Info)
{
    const BITMAPINFOHEADER *Header = &Info->bmiHeader;
    const BITMAPCOREHEADER *Core = (const BITMAPCOREHEADER *)Info;
    ULONGLONG Stride, Size;

    if (Header->biSize == sizeof(BITMAPCOREHEADER))
    {
        Stride = (((ULONGLONG)Core->bcWidth * Core->bcPlanes * Core->bcBitCount + 31) / 32) * 4;
        Size = Stride * Core->bcHeight;
    }
    else
    {
        if (Header->biCompression != BI_RGB && Header->biCompression != BI_BITFIELDS)
            return Header->biSizeImage;
        if (Header->biWidth < 0)
            return 0;
        Stride = (((ULONGLONG)Header->biWidth * Header->biPlanes * Header->biBitCount + 31) / 32) * 4;
        Size = Stride * (Header->biHeight < 0 ? 0u - (ULONG)Header->biHeight : (ULONG)Header->biHeight);
    }
    return Size <= MAXDWORD ? (DWORD)Size : 0;
}

HBITMAP WINAPI CreateScaledCompatibleBitmap(HDC Dc, INT Width, INT Height, UINT Dpi)
{
    /* TODO: bitmaps of another DPI than the default one */
    if (Dpi != USER_DEFAULT_SCREEN_DPI)
        return NULL;
    return CreateCompatibleBitmap(Dc, Width, Height);
}

HBITMAP WINAPI CreateDPIScaledDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, void **Bits, HANDLE Section,
                                         DWORD Offset, UINT Dpi)
{
    /* TODO: bitmaps of another DPI than the default one */
    if (Dpi != USER_DEFAULT_SCREEN_DPI)
        return NULL;
    return CreateDIBSection(Dc, Info, Usage, Bits, Section, Offset);
}

UINT WINAPI GetStringBitmapA(HDC Dc, const char *String, UINT Count, UINT Size, BYTE *Data)
{
    WCHAR Character;

    if (Count != 1 || !MultiByteToWideChar(CP_ACP, 0, String, 1, &Character, 1))
        return 0;
    return NtGdiGetStringBitmapW(Dc, &Character, 1, Size, Data);
}

ULONG *WINAPI XLATEOBJ_piVector(void *Translation)
{
    return ((XLATE_HEADER *)Translation)->Vector;
}

const void *WINAPI LpkGetEditControl(void)
{
    HMODULE Module = LoadLibraryW(L"lpk.dll");

    return Module ? (const void *)GetProcAddress(Module, "LpkEditControl") : NULL;
}

HANDLE WINAPI EngLoadModule(const WCHAR *Path)
{
    return LoadLibraryW(Path);
}

void *WINAPI EngFindResource(HANDLE Module, INT Name, INT Type, ULONG *Size)
{
    HRSRC Resource = FindResourceW(Module, MAKEINTRESOURCEW(Name), MAKEINTRESOURCEW(Type));
    HGLOBAL Loaded;

    *Size = 0;
    if (!Resource || !(Loaded = LoadResource(Module, Resource)))
        return NULL;
    *Size = SizeofResource(Module, Resource);
    return LockResource(Loaded);
}

BOOL WINAPI EngFreeModule(HANDLE Module)
{
    return FreeLibrary(Module);
}

INT WINAPI EngMultiByteToWideChar(UINT CodePage, WCHAR *Wide, INT WideBytes, const char *Multi, INT MultiBytes)
{
    return MultiByteToWideChar(CodePage, 0, Multi, MultiBytes, Wide, WideBytes / sizeof(WCHAR));
}

INT WINAPI EngWideCharToMultiByte(UINT CodePage, const WCHAR *Wide, INT WideBytes, char *Multi, INT MultiBytes)
{
    return WideCharToMultiByte(CodePage, 0, Wide, WideBytes / sizeof(WCHAR), Multi, MultiBytes, NULL, NULL);
}

void WINAPI EngGetCurrentCodePage(USHORT *OemCodePage, USHORT *AnsiCodePage)
{
    *OemCodePage = (USHORT)GetOEMCP();
    *AnsiCodePage = (USHORT)GetACP();
}

void WINAPI EngQueryLocalTime(ENGINE_TIME *Time)
{
    SYSTEMTIME Now;

    GetLocalTime(&Now);
    Time->Year = Now.wYear;
    Time->Month = Now.wMonth;
    Time->Day = Now.wDay;
    Time->Hour = Now.wHour;
    Time->Minute = Now.wMinute;
    Time->Second = Now.wSecond;
    Time->Milliseconds = Now.wMilliseconds;
    Time->Weekday = Now.wDayOfWeek;
}
