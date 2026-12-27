/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internet shortcut icon extraction and shell image selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <intshcut.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>

#pragma pack(push, 2)
typedef struct
{
    BYTE Width, Height, Colors, Reserved;
    WORD Planes, Depth;
    DWORD Size, Offset;
} ICON_ENTRY;

typedef struct
{
    WORD Reserved, Type, Count;
    ICON_ENTRY Entries[2];
} ICON_DIRECTORY;
#pragma pack(pop)

C_ASSERT(sizeof(ICON_ENTRY) == 16);
C_ASSERT(sizeof(ICON_DIRECTORY) == 38);

static BOOL WriteData(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Success;
}

static BOOL WriteIcon(PCWSTR Path, BOOL Multi)
{
    static const BYTE Png[] =
    {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x30, 0x00, 0x00, 0x00, 0x30,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x57, 0x02, 0xf9, 0x87, 0x00, 0x00, 0x00,
        0x45, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0xed, 0xcf, 0x41, 0x11, 0x00,
        0x00, 0x04, 0x00, 0x30, 0x01, 0xf4, 0x8f, 0x23, 0x8b, 0x26, 0x54, 0xf0,
        0x75, 0xb7, 0xc7, 0x02, 0x2c, 0xb2, 0x7a, 0x3e, 0x0b, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x81, 0xab, 0x05, 0xb5, 0x34,
        0xf2, 0x5a, 0x87, 0x4c, 0x46, 0x19, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45,
        0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
    };
    BYTE Data[sizeof(ICON_DIRECTORY) + sizeof(BITMAPINFOHEADER) + 32 * 33 * 4 + sizeof(Png)] = {0};
    const BYTE Size = 32;
    DWORD Offset = Multi ? sizeof(ICON_DIRECTORY) : FIELD_OFFSET(ICON_DIRECTORY, Entries[1]);
    DWORD Bytes = sizeof(BITMAPINFOHEADER) + Size * (Size + 1) * 4;
    ICON_DIRECTORY Dir = {0, 1, Multi ? 2 : 1, {{Size, Size, 0, 0, 1, 32, Bytes, Offset},
                                              {48, 48, 0, 0, 1, 32, sizeof(Png), Offset + Bytes}}};
    BITMAPINFOHEADER Header = {sizeof(Header), Size, Size * 2, 1, 32, BI_RGB};
    DWORD Color = Multi ? 0xff0cbee0 : 0xffe52561;
    UINT i;

    CopyMemory(Data, &Dir, Offset);
    CopyMemory(Data + Offset, &Header, sizeof(Header));
    for (i = 0; i < Size * Size; i++)
        CopyMemory(Data + Offset + sizeof(Header) + i * 4, &Color, sizeof(Color));
    if (Multi)
        CopyMemory(Data + Offset + Bytes, Png, sizeof(Png));
    return WriteData(Path, Data, Offset + Bytes + (Multi ? sizeof(Png) : 0));
}

static BOOL WriteShortcut(PCWSTR Path, PCWSTR Icon, int Index)
{
    char Data[MAX_PATH * 2 + 128] = "[InternetShortcut]\r\nURL=steam://rungameid/404410\r\n";
    size_t Length = strlen(Data);

    if (Icon)
    {
        int Count = _snprintf(Data + Length, sizeof(Data) - Length, "ICONFILE=%ls\r\nICONINDEX=%d\r\n", Icon, Index);
        if (Count < 0 || (size_t)Count >= sizeof(Data) - Length)
            return FALSE;
        Length += Count;
    }
    return WriteData(Path, Data, Length);
}

static DWORD Pixels(HICON Icon, DWORD Color)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), 32, -32, 1, 32, BI_RGB}};
    DWORD *Bits, Result = 0;
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    UINT i;

    if (!Icon)
        return 0;
    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        memset(Bits, 0x33, 32 * 32 * sizeof(*Bits));
        if (DrawIconEx(Dc, 0, 0, Icon, 32, 32, 0, NULL, DI_NORMAL))
        {
            GdiFlush();
            for (i = 0; i < 32 * 32; i++)
            {
                DWORD Pixel = Bits[i] & 0xffffff;
                if (Color)
                    Result += Pixel == Color;
                else
                    Result = Result * 33 + Pixel;
            }
        }
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
    DestroyIcon(Icon);
    return Result;
}

static void CheckHandler(IExtractIconW *Handler, PCSTR Source, PCWSTR Icon, int Index, DWORD Color)
{
    WCHAR Location[MAX_PATH] = {0}, Expected[MAX_PATH];
    int ActualIndex = -99;
    UINT Flags = 0;
    DWORD Length = ARRAYSIZE(Expected);
    HICON Large = NULL, Small = NULL;
    HRESULT hr, ExpectedResult = S_OK;

    winetest_push_context("%s", Source);
    hr = IExtractIconW_GetIconLocation(Handler, GIL_FORSHELL, Location, ARRAYSIZE(Location), &ActualIndex, &Flags);
    ok_hr(hr, S_OK);
    if (Icon)
    {
        ok_hr(UrlCreateFromPathW(Icon, Expected, &Length, 0), S_OK);
        ok(!lstrcmpiW(Location, Expected), "Got location %ls, expected %ls\n", Location, Expected);
        ok_int(ActualIndex, Index);
        ok_hex(Flags, GIL_NOTFILENAME);
        if (!Color)
            ExpectedResult = Index ? S_FALSE : E_NOTIMPL;
    }
    else
    {
        ok(!lstrcmpiW(PathFindFileNameW(Location), L"url.dll"), "Default icon %ls\n", Location);
        ok_hex(Flags, 0);
    }
    hr = IExtractIconW_Extract(Handler, Location, ActualIndex, &Large, &Small, MAKELONG(32, 16));
    ok_hr(hr, ExpectedResult);
    if (ExpectedResult == S_OK)
    {
        DWORD LargePixels = Pixels(Large, Color);
        DWORD SmallPixels = Pixels(Small, Color);
        if (Color)
        {
            ok(LargePixels > 512, "Only %lu large icon pixels matched %#lx\n", LargePixels, Color);
            ok(SmallPixels > 512, "Only %lu small icon pixels matched %#lx\n", SmallPixels, Color);
        }
        else
        {
            HICON Default = NULL;
            DWORD DefaultPixels;
            ok_int(PrivateExtractIconsW(Location, ActualIndex, 32, 32, &Default, NULL, 1, 0), 1);
            DefaultPixels = Pixels(Default, 0);
            ok(LargePixels && LargePixels == DefaultPixels, "Default icon pixels differ\n");
            ok(SmallPixels != 0, "Missing small default icon\n");
        }
    }
    else
    {
        ok(!Large && !Small, "Unexpected icons %p and %p\n", Large, Small);
        if (Large)
            DestroyIcon(Large);
        if (Small)
            DestroyIcon(Small);
    }
    if (Color == 0x0cbee0)
    {
        HICON Raw = NULL;
        if (PrivateExtractIconsW(Icon, 0, 48, 48, &Raw, NULL, 1, 0) == 1 && Raw)
        {
            DWORD Reference = Pixels(Raw, 0);
            Large = NULL;
            hr = IExtractIconW_Extract(Handler, Location, ActualIndex, &Large, NULL, MAKELONG(48, 16));
            ok_hr(hr, S_OK);
            ok(Reference != 0, "Missing PNG reference\n");
            ok_hex(Pixels(Large, 0), Reference);
        }
        else
            skip("48px PNG decoder unavailable, error %lu\n", GetLastError());
    }
    IExtractIconW_Release(Handler);
    winetest_pop_context();
}

static DWORD CheckShortcut(PCWSTR Path, PCWSTR Icon, int Index, DWORD Color)
{
    IPersistFile *File;
    IShellFolder *Folder;
    IExtractIconW *Handler;
    PIDLIST_ABSOLUTE Pidl;
    PCUITEMID_CHILD Child;
    SHFILEINFOW Info = {0};
    HRESULT hr;
    DWORD Result;

    ok(WriteShortcut(Path, Icon, Index), "WriteShortcut failed %lu\n", GetLastError());
    hr = CoCreateInstance(&CLSID_InternetShortcut, NULL, CLSCTX_INPROC_SERVER, &IID_IPersistFile, (void **)&File);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = IPersistFile_Load(File, Path, STGM_READ);
        ok_hr(hr, S_OK);
        hr = IPersistFile_QueryInterface(File, &IID_IExtractIconW, (void **)&Handler);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
            CheckHandler(Handler, "direct", Icon, Index, Color);
        IPersistFile_Release(File);
    }

    hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = SHBindToParent(Pidl, &IID_IShellFolder, (void **)&Folder, &Child);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            hr = IShellFolder_GetUIObjectOf(Folder, NULL, 1, &Child, &IID_IExtractIconW, NULL, (void **)&Handler);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr))
                CheckHandler(Handler, "folder", Icon, Index, Color);
            IShellFolder_Release(Folder);
        }
        CoTaskMemFree(Pidl);
    }
    ok(SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICONLOCATION), "No shell location\n");
    if (Icon)
    {
        ok(!Info.szDisplayName[0], "Unexpected location %ls\n", Info.szDisplayName);
        ok_int(Info.iIcon, 0);
    }
    else
    {
        ok(!lstrcmpiW(PathFindFileNameW(Info.szDisplayName), L"url.dll"), "Default icon %ls\n", Info.szDisplayName);
    }
    ok(SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICON), "No shell icon\n");
    Result = Pixels(Info.hIcon, Color);
    if (Color)
        ok(Result > 512, "Only %lu shell icon pixels matched %#lx\n", Result, Color);
    else
        ok(Result != 0, "Missing fallback icon\n");
    return Result;
}

START_TEST(InternetShortcutIcon)
{
    WCHAR Base[MAX_PATH], Name[64], Dir[MAX_PATH], Plain[MAX_PATH], Multi[MAX_PATH], Missing[MAX_PATH], Path[MAX_PATH];
    PCWSTR Icons[] = {Plain, Multi, Missing, NULL, Plain, Plain};
    int Indices[] = {0, 0, 0, 0, -7, 12345};
    DWORD Colors[] = {0xe52561, 0x0cbee0, 0, 0, 0xe52561, 0};
    DWORD Results[ARRAYSIZE(Icons)];
    UINT i;
    HRESULT hr = CoInitialize(NULL);

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    i = GetTempPathW(ARRAYSIZE(Base), Base);
    wsprintfW(Name, L"Program Files (x86) %lu", GetCurrentProcessId());
    if (i && i < ARRAYSIZE(Base) && PathCombineW(Dir, Base, Name) && wcslen(Dir) < MAX_PATH - 48 && CreateDirectoryW(Dir, NULL))
    {
        PathCombineW(Plain, Dir, L"b3193e2fa0036b0c506e92348c7968086b1c143a.ico");
        PathCombineW(Multi, Dir, L"multi.ico");
        PathCombineW(Missing, Dir, L"missing.ico");
        ok(WriteIcon(Plain, FALSE), "Writing bitmap icon failed %lu\n", GetLastError());
        ok(WriteIcon(Multi, TRUE), "Writing multi icon failed %lu\n", GetLastError());
        for (i = 0; i < ARRAYSIZE(Icons); i++)
        {
            wsprintfW(Path, L"%s\\%u.url", Dir, i);
            winetest_push_context("case %u", i);
            Results[i] = CheckShortcut(Path, Icons[i], Indices[i], Colors[i]);
            ok(DeleteFileW(Path), "DeleteFile failed %lu\n", GetLastError());
            winetest_pop_context();
        }
        ok(Results[2] == Results[5], "Different fallback for missing and out-of-range icons\n");
        ok(Results[3] != Results[2], "No IconFile gave the same page as a missing file\n");
        DeleteFileW(Plain);
        DeleteFileW(Multi);
        RemoveDirectoryW(Dir);
    }
    else
        ok(0, "CreateDirectory failed %lu\n", GetLastError());
    CoUninitialize();
}
