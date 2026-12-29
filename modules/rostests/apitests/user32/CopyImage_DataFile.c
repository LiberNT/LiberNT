/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test LR_COPYFROMRESOURCE on shared and private icons, from an image and from a data file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
BOOL
GetIconBits(
    _In_ HICON Icon,
    _Out_writes_(Size * Size * 2) DWORD *Bits,
    _In_ INT Size)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    ICONINFO IconInfo;
    HDC Dc;
    BOOL Result = FALSE;

    if (!GetIconInfo(Icon, &IconInfo))
        return FALSE;
    Info.bmiHeader.biWidth = Size;
    Info.bmiHeader.biHeight = -Size;
    Dc = CreateCompatibleDC(NULL);
    if (Dc && IconInfo.hbmColor &&
        GetDIBits(Dc, IconInfo.hbmColor, 0, Size, Bits, &Info, DIB_RGB_COLORS) == Size &&
        GetDIBits(Dc, IconInfo.hbmMask, 0, Size, Bits + Size * Size, &Info, DIB_RGB_COLORS) == Size)
    {
        Result = TRUE;
    }
    if (Dc)
        DeleteDC(Dc);
    DeleteObject(IconInfo.hbmColor);
    DeleteObject(IconInfo.hbmMask);
    return Result;
}

static
VOID
TestCopy(
    _In_ HMODULE Module,
    _In_ UINT Load)
{
    static DWORD Expected[16 * 16 * 2], Copied[16 * 16 * 2];
    HICON Large, Small, Copy, Stretched;

    Large = LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 32, 32, Load);
    Small = LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 16, 16, 0);
    ok(Large != NULL && Small != NULL, "Loading the icons with 0x%x failed with %lu\n", Load, GetLastError());
    if (!Large || !Small)
    {
        if (Small)
            DestroyIcon(Small);
        if (Large && !(Load & LR_SHARED))
            DestroyIcon(Large);
        return;
    }

    Stretched = CopyImage(Large, IMAGE_ICON, 16, 16, 0);
    Copy = CopyImage(Large, IMAGE_ICON, 16, 16, LR_COPYFROMRESOURCE);
    ok(Stretched != NULL && Copy != NULL, "CopyImage with 0x%x failed with %lu\n", Load, GetLastError());
    if (Stretched && Copy)
    {
        ok(GetIconBits((Load & LR_SHARED) ? Small : Stretched, Expected, 16), "Reading the expected icon failed\n");
        ok(GetIconBits(Copy, Copied, 16), "Reading the copy failed\n");
        ok(!memcmp(Expected, Copied, sizeof(Expected)), "The copy of the icon loaded with 0x%x is not the %s\n", Load,
           (Load & LR_SHARED) ? "16x16 image of the resource" : "stretched image");
    }
    if (Copy)
        DestroyIcon(Copy);
    if (Stretched)
        DestroyIcon(Stretched);
    if (!(Load & LR_SHARED))
        DestroyIcon(Large);
    DestroyIcon(Small);
}

static
VOID
TestIconInfo(
    _In_ HMODULE Module,
    _In_ UINT Load)
{
    ICONINFOEXW Info = { sizeof(Info) };
    HICON Icon;

    Icon = LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 32, 32, Load);
    ok(Icon != NULL, "Loading the icon with 0x%x failed with %lu\n", Load, GetLastError());
    if (!Icon)
        return;
    ok(GetIconInfoExW(Icon, &Info), "GetIconInfoExW failed with %lu\n", GetLastError());
    ok(Info.wResID == IDI_TEST, "The icon loaded with 0x%x from %p has resource %u\n", Load, Module, Info.wResID);
    ok(Info.szModName[0] != 0, "The icon loaded with 0x%x from %p has no module\n", Load, Module);
    DeleteObject(Info.hbmColor);
    DeleteObject(Info.hbmMask);
    if (!(Load & LR_SHARED))
        DestroyIcon(Icon);
}

static
VOID
TestOtherProcess(
    _In_ HICON Icon,
    _In_ INT Cached)
{
    static DWORD Expected[16 * 16 * 2], Copied[16 * 16 * 2];
    HMODULE Module = GetModuleHandleW(NULL);
    BOOL Reloaded = Cached == 16;
    HICON Source, Copy;

    if (Cached)
        ok(LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, Cached, Cached, LR_SHARED) != NULL,
           "Loading the shared icon failed with %lu\n", GetLastError());
    if (Reloaded)
        Source = LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 16, 16, 0);
    else
        Source = CopyImage(Icon, IMAGE_ICON, 16, 16, 0);
    Copy = CopyImage(Icon, IMAGE_ICON, 16, 16, LR_COPYFROMRESOURCE | LR_SHARED);
    ok(Source != NULL && Copy != NULL, "Copying the icon failed with %lu\n", GetLastError());
    if (!Source || !Copy)
        return;
    ok(GetIconBits(Source, Expected, 16), "Reading the expected icon failed\n");
    ok(GetIconBits(Copy, Copied, 16), "Reading the copy failed\n");
    ok(!memcmp(Expected, Copied, sizeof(Expected)), "The copy is not the %s\n",
       Reloaded ? "16x16 image of the resource" : "stretched image");
    DestroyIcon(Source);
    ok(DestroyIcon(Copy), "The first DestroyIcon failed with %lu\n", GetLastError());
    ok(DestroyIcon(Copy) == Reloaded, "The copy is %sshared\n", Reloaded ? "not " : "");
}

static
VOID
RunOtherProcess(
    _In_ UINT Load,
    _In_ INT Cached)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    CHAR Command[MAX_PATH + 64], Path[MAX_PATH];
    PROCESS_INFORMATION Info;
    HICON Icon;

    Icon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 32, 32, Load);
    ok(Icon != NULL, "Loading the icon with 0x%x failed with %lu\n", Load, GetLastError());
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" CopyImage_DataFile %p %d", Path, Icon, Cached);
    if (CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info))
    {
        winetest_push_context("Icon loaded with 0x%x, cached size %d", Load, Cached);
        winetest_wait_child_process(Info.hProcess);
        winetest_pop_context();
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    else
    {
        ok(FALSE, "Starting %s failed with %lu\n", Command, GetLastError());
    }
    if (!(Load & LR_SHARED))
        DestroyIcon(Icon);
}

START_TEST(CopyImage_DataFile)
{
    static const INT Cached[] = { 0, 32, 16 };
    WCHAR Path[MAX_PATH], Directory[MAX_PATH], Copy[MAX_PATH];
    HMODULE Module;
    HICON Icon;
    PSTR *Arguments;
    UINT i;

    if (winetest_get_mainargs(&Arguments) == 4)
    {
        if (sscanf(Arguments[2], "%p", &Icon) == 1)
            TestOtherProcess(Icon, atoi(Arguments[3]));
        return;
    }

    ok(GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) != 0, "GetModuleFileNameW failed with %lu\n", GetLastError());
    ok(GetTempPathW(ARRAYSIZE(Directory), Directory) != 0, "GetTempPathW failed with %lu\n", GetLastError());
    ok(GetTempFileNameW(Directory, L"cid", 0, Copy) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    if (!CopyFileW(Path, Copy, FALSE))
    {
        ok(FALSE, "Copying %ls to %ls failed with %lu\n", Path, Copy, GetLastError());
        DeleteFileW(Copy);
        return;
    }
    Module = LoadLibraryExW(Copy, NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(((ULONG_PTR)Module & 3) != 0, "Loading %ls as a data file returned %p\n", Copy, Module);
    if ((ULONG_PTR)Module & 3)
    {
        TestCopy(Module, 0);
        TestCopy(Module, LR_SHARED);
        TestIconInfo(Module, 0);
        TestIconInfo(Module, LR_SHARED);
        FreeLibrary(Module);
    }
    ok(DeleteFileW(Copy), "Deleting %ls failed with %lu\n", Copy, GetLastError());

    TestCopy(GetModuleHandleW(NULL), 0);
    TestCopy(GetModuleHandleW(NULL), LR_SHARED);
    TestIconInfo(GetModuleHandleW(NULL), 0);
    TestIconInfo(GetModuleHandleW(NULL), LR_SHARED);

    for (i = 0; i < ARRAYSIZE(Cached); i++)
    {
        RunOtherProcess(0, Cached[i]);
        RunOtherProcess(LR_SHARED, Cached[i]);
    }
}
