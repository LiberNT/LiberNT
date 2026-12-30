/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which size of a shared icon or cursor LoadImage returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
VOID
CheckSize(
    _In_ HICON Icon,
    _In_ LONG Width,
    _In_ LONG Height)
{
    ICONINFO Info;
    BITMAP Mask = { 0 };

    if (!GetIconInfo(Icon, &Info))
    {
        ok(FALSE, "GetIconInfo(%p) failed with %lu\n", Icon, GetLastError());
        return;
    }
    GetObjectW(Info.hbmMask, sizeof(Mask), &Mask);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    else
        Mask.bmHeight /= 2;
    DeleteObject(Info.hbmMask);
    ok(Mask.bmWidth == Width && Mask.bmHeight == Height, "The image is %ldx%ld, expected %ldx%ld\n", Mask.bmWidth,
       Mask.bmHeight, Width, Height);
}

static
VOID
TestOwn(
    _In_ PCWSTR Name,
    _In_ UINT Type)
{
    static const struct
    {
        INT Width, Height;
        UINT Same;
        LONG ActualWidth, ActualHeight;
    } Loads[] =
    {
        { 32, 32, 0, 32, 32 }, { 16, 16, 1, 16, 16 }, { 32, 32, 0, 32, 32 }, { 16, 16, 1, 16, 16 },
        { 0, 0, 1, 16, 16 }, { 48, 48, 5, 48, 48 }, { 0, 0, 5, 48, 48 }, { 48, 48, 5, 48, 48 },
        { 32, 0, 0, 32, 32 }, { 0, 16, 1, 16, 16 }, { 32, 16, 10, 32, 16 }, { 32, 16, 10, 32, 16 },
    };
    HANDLE Images[ARRAYSIZE(Loads)];
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Loads); i++)
    {
        Images[i] = LoadImageW(GetModuleHandleW(NULL), Name, Type, Loads[i].Width, Loads[i].Height, LR_SHARED);
        winetest_push_context("Type %u, load %u, %dx%d", Type, i, Loads[i].Width, Loads[i].Height);
        ok(Images[i] != NULL, "LoadImageW failed with %lu\n", GetLastError());
        if (Images[i])
            CheckSize(Images[i], Loads[i].ActualWidth, Loads[i].ActualHeight);
        for (j = 0; j < i; j++)
        {
            ok((Images[i] == Images[j]) == (Loads[i].Same == Loads[j].Same), "Load %u is %p, load %u is %p\n", i,
               Images[i], j, Images[j]);
        }
        winetest_pop_context();
    }
}

static
VOID
TestDefaultSize(VOID)
{
    HMODULE Module = GetModuleHandleW(NULL);
    HICON Icon = LoadIconW(Module, MAKEINTRESOURCEW(IDI_TEST));
    HCURSOR Cursor = LoadCursorW(Module, L"TESTCURSOR");

    ok(Icon != NULL && Cursor != NULL, "Loading the icon and the cursor failed with %lu\n", GetLastError());
    ok(LoadIconW(Module, MAKEINTRESOURCEW(IDI_TEST)) == Icon, "LoadIconW returned another icon\n");
    ok(LoadCursorW(Module, L"TESTCURSOR") == Cursor, "LoadCursorW returned another cursor\n");
    ok(LoadImageW(Module, MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON, 0, 0, LR_SHARED | LR_DEFAULTSIZE) == Icon,
       "LoadImageW returned another icon\n");
    ok(LoadImageW(Module, L"TESTCURSOR", IMAGE_CURSOR, 0, 0, LR_SHARED | LR_DEFAULTSIZE) == Cursor,
       "LoadImageW returned another cursor\n");
}

static
VOID
TestSystem(
    _In_ PCWSTR Name,
    _In_ UINT Type)
{
    static const INT Sizes[] = { 16, 48, 0, 24 };
    HANDLE First = LoadImageW(NULL, Name, Type, 32, 32, LR_SHARED);
    UINT i;

    ok(First != NULL, "Type %u: LoadImageW failed with %lu\n", Type, GetLastError());
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        HANDLE Image = LoadImageW(NULL, Name, Type, Sizes[i], Sizes[i], LR_SHARED);

        ok(Image == First, "Type %u, size %d: the system image is %p, expected %p\n", Type, Sizes[i], Image, First);
    }
}

START_TEST(LoadImage_SharedSize)
{
    TestOwn(MAKEINTRESOURCEW(IDI_TEST), IMAGE_ICON);
    TestOwn(L"TESTCURSOR", IMAGE_CURSOR);
    TestDefaultSize();
    TestSystem((PCWSTR)IDI_APPLICATION, IMAGE_ICON);
    TestSystem((PCWSTR)IDC_ARROW, IMAGE_CURSOR);
}
