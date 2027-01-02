
#include "precomp.h"

// FIXME user32

void
Test_GetIconInfo(BOOL fIcon)
{
    HICON hicon;
    ICONINFO iconinfo, iconinfo2;
    BITMAP bitmap;

    iconinfo.fIcon = fIcon;
    iconinfo.xHotspot = 0;
    iconinfo.yHotspot = 0;
    iconinfo.hbmMask = NULL;
    iconinfo.hbmColor = NULL;

    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon == 0, "should fail\n");

    iconinfo.hbmMask = CreateBitmap(8, 16, 1, 1, NULL);
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon != 0, "should not fail\n");

    ok(GetIconInfo(hicon, &iconinfo2), "\n");
    ok_int(iconinfo2.fIcon, iconinfo.fIcon);
    if (fIcon)
    {
        ok(iconinfo2.xHotspot == 4, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 4, "%ld\n", iconinfo2.yHotspot);
    }
    else
    {
        ok(iconinfo2.xHotspot == 0, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 0, "%ld\n", iconinfo2.yHotspot);
    }
    ok(iconinfo2.hbmMask != NULL, "iconinfo2.hbmMask was NULL\n");
    ok(iconinfo2.hbmMask != iconinfo.hbmMask, "\n");
    ok(iconinfo2.hbmColor == NULL, "iconinfo2.hbmColor was not NULL\n");

    ok(GetIconInfo(hicon, &iconinfo2), "\n");
    ok(iconinfo2.fIcon == iconinfo.fIcon, "\n");
    if (fIcon)
    {
        ok(iconinfo2.xHotspot == 4, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 4, "%ld\n", iconinfo2.yHotspot);
    }
    else
    {
        ok(iconinfo2.xHotspot == 0, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 0, "%ld\n", iconinfo2.yHotspot);
    }
    ok(iconinfo2.hbmMask != NULL, "\n");
    ok(iconinfo2.hbmMask != iconinfo.hbmMask, "\n");
    ok(iconinfo2.hbmColor == NULL, "\n");

    iconinfo.hbmColor = CreateBitmap(2, 2, 1, 1, NULL);
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon == 0, "should fail\n");
    DeleteObject(iconinfo.hbmColor);

    iconinfo.hbmColor = CreateBitmap(8, 16, 1, 1, NULL);
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon != 0, "should not fail\n");

    ok(GetIconInfo(hicon, &iconinfo2), "\n");
    ok_int(iconinfo2.fIcon, iconinfo.fIcon);
    if (fIcon)
    {
        ok(iconinfo2.xHotspot == 4, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 8, "%ld\n", iconinfo2.yHotspot);
    }
    else
    {
        ok(iconinfo2.xHotspot == 0, "%ld\n", iconinfo2.xHotspot);
        ok(iconinfo2.yHotspot == 0, "%ld\n", iconinfo2.yHotspot);
    }
    ok(iconinfo2.hbmMask != NULL, "\n");
    ok(iconinfo2.hbmMask != iconinfo.hbmMask, "\n");
    ok(iconinfo2.hbmColor != NULL, "\n");
    ok(iconinfo2.hbmMask != iconinfo.hbmColor, "\n");

    ok(GetObject(iconinfo2.hbmMask, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok_int(bitmap.bmWidth, 8);
    ok_int(bitmap.bmHeight, 16);
    ok_int(bitmap.bmWidthBytes, 2);
    ok_int(bitmap.bmPlanes, 1);
    ok_int(bitmap.bmBitsPixel, 1);
    ok(bitmap.bmBits == NULL, "\n");

    ok(GetObject(iconinfo2.hbmColor, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok_int(bitmap.bmWidth, 8);
    ok_int(bitmap.bmHeight, 16);
    ok_int(bitmap.bmWidthBytes, ((bitmap.bmWidth * bitmap.bmBitsPixel + 15) & ~15) / 8);
    ok_int(bitmap.bmPlanes, 1);
    ok(bitmap.bmBitsPixel == 1 || bitmap.bmBitsPixel == 2 || bitmap.bmBitsPixel == 4 ||
       bitmap.bmBitsPixel == 8 || bitmap.bmBitsPixel == 16 || bitmap.bmBitsPixel == 32,
      "bmBitsPixel = %u\n", bitmap.bmBitsPixel);
    ok(bitmap.bmBits == NULL, "\n");

    DeleteObject(iconinfo.hbmMask);
    iconinfo.hbmMask = NULL;
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon == 0, "should fail\n");

    DeleteObject(iconinfo.hbmColor);
    iconinfo.hbmColor = CreateCompatibleBitmap(GetDC(0), 16, 16);
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon == 0, "should fail\n");

    iconinfo.hbmMask = CreateCompatibleBitmap(GetDC(0), 8, 16);
    hicon = CreateIconIndirect(&iconinfo);
    ok(hicon != 0, "should not fail\n");

    ok(GetIconInfo(hicon, &iconinfo2), "\n");

    ok(GetObject(iconinfo2.hbmMask, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok_int(bitmap.bmWidth, 8);
    ok_int(bitmap.bmHeight, 16);
    ok_int(bitmap.bmWidthBytes, 2);
    ok_int(bitmap.bmPlanes, 1);
    ok_int(bitmap.bmBitsPixel, 1);
    ok(bitmap.bmBits == NULL, "\n");

    ok(GetObject(iconinfo2.hbmColor, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok_int(bitmap.bmWidth, 8);
    ok_int(bitmap.bmHeight, 16);
    ok_int(bitmap.bmWidthBytes, ((bitmap.bmWidth * bitmap.bmBitsPixel + 15) & ~15) / 8);
    ok_int(bitmap.bmPlanes, 1);
    ok(bitmap.bmBitsPixel == 1 || bitmap.bmBitsPixel == 2 || bitmap.bmBitsPixel == 4 ||
       bitmap.bmBitsPixel == 8 || bitmap.bmBitsPixel == 16 || bitmap.bmBitsPixel == 32,
      "bmBitsPixel = %u\n", bitmap.bmBitsPixel);
    ok(bitmap.bmBits == NULL, "\n");
}


/* An icon is as big as its mask; the color bitmap is at least as wide and once or twice as high, and is cut to the mask */
static
void
Test_Sizes(void)
{
    static const struct { int cxMask, cyMask, cxColor, cyColor; BOOL bCreates; } Tests[] =
    {
        { 8, 16, 2, 2, FALSE }, { 8, 16, 4, 16, FALSE }, { 8, 16, 8, 8, FALSE }, { 8, 16, 8, 16, TRUE },
        { 8, 16, 16, 8, FALSE }, { 8, 16, 16, 16, TRUE }, { 8, 16, 32, 32, TRUE }, { 8, 16, 48, 48, FALSE },
        { 16, 16, 15, 16, FALSE }, { 16, 16, 17, 16, TRUE }, { 16, 16, 100, 16, TRUE }, { 16, 16, 16, 17, FALSE },
        { 16, 16, 16, 24, FALSE }, { 16, 16, 16, 31, FALSE }, { 16, 16, 16, 32, TRUE }, { 16, 16, 16, 33, FALSE },
        { 16, 16, 64, 32, TRUE }, { 16, 16, 48, 48, FALSE }, { 16, 16, 64, 64, FALSE }, { 16, 20, 32, 20, TRUE },
        { 16, 20, 32, 40, TRUE }, { 16, 20, 32, 32, FALSE }, { 32, 32, 16, 16, FALSE }, { 32, 32, 32, 32, TRUE },
    };
    BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    ICONINFO Info, Result;
    BITMAP bm;
    PDWORD Bits, Out;
    HICON hIcon;
    HDC hdc = GetDC(NULL);
    int i, x, y, Wrong;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        int cx = Tests[i].cxMask, cy = Tests[i].cyMask;

        ZeroMemory(&Info, sizeof(Info));
        ZeroMemory(&Result, sizeof(Result));
        Info.fIcon = TRUE;
        Info.hbmMask = CreateBitmap(cx, cy, 1, 1, NULL);
        bmi.bmiHeader.biWidth = Tests[i].cxColor;
        bmi.bmiHeader.biHeight = -Tests[i].cyColor;
        Info.hbmColor = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        ok(Info.hbmMask && Info.hbmColor, "%d: no bitmaps\n", i);
        if (!Info.hbmMask || !Info.hbmColor)
            continue;
        for (y = 0; y < Tests[i].cyColor; y++)
            for (x = 0; x < Tests[i].cxColor; x++)
                Bits[y * Tests[i].cxColor + x] = 0xff000000 | (x << 8) | y;

        SetLastError(0xdeadbeef);
        hIcon = CreateIconIndirect(&Info);
        ok(!!hIcon == Tests[i].bCreates, "%d: mask %dx%d, color %dx%d gave %p\n", i, cx, cy, Tests[i].cxColor,
           Tests[i].cyColor, hIcon);
        ok(GetLastError() == (Tests[i].bCreates ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "%d: error %lu\n", i, GetLastError());
        if (hIcon && GetIconInfo(hIcon, &Result))
        {
            ok(Result.xHotspot == cx / 2 && Result.yHotspot == cy / 2, "%d: hot spot %lu,%lu\n", i, Result.xHotspot,
               Result.yHotspot);
            ok(GetObjectW(Result.hbmMask, sizeof(bm), &bm) && bm.bmWidth == cx && bm.bmHeight == cy, "%d: mask %ldx%ld\n", i,
               bm.bmWidth, bm.bmHeight);
            ok(GetObjectW(Result.hbmColor, sizeof(bm), &bm) && bm.bmWidth == cx && bm.bmHeight == cy, "%d: color %ldx%ld\n",
               i, bm.bmWidth, bm.bmHeight);
            Out = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cx * cy * sizeof(DWORD));
            bmi.bmiHeader.biWidth = cx;
            bmi.bmiHeader.biHeight = -cy;
            ok(GetDIBits(hdc, Result.hbmColor, 0, cy, Out, &bmi, DIB_RGB_COLORS) == cy, "%d: no pixels\n", i);
            for (y = Wrong = 0; y < cy; y++)
                for (x = 0; x < cx; x++)
                    Wrong += Out[y * cx + x] != (0xff000000 | (x << 8) | y);
            ok(Wrong == 0, "%d: %d pixels are not those of the color bitmap\n", i, Wrong);
            HeapFree(GetProcessHeap(), 0, Out);
            DeleteObject(Result.hbmMask);
            DeleteObject(Result.hbmColor);
        }
        if (hIcon)
            DestroyIcon(hIcon);
        DeleteObject(Info.hbmMask);
        DeleteObject(Info.hbmColor);
    }
    ReleaseDC(NULL, hdc);
}

START_TEST(CreateIconIndirect)
{
    HCURSOR hcursor;
    HICON hicon;
    ICONINFO iconinfo2;
    BITMAP bitmap;
    DWORD data[] = {0, 0, 0, 0, 0, 0};

    Test_GetIconInfo(0);
    Test_GetIconInfo(1);

    hcursor = LoadCursor(NULL, IDC_APPSTARTING);
    ok(hcursor != 0, "should not fail\n");
    ok(GetIconInfo(hcursor, &iconinfo2), "\n");
    ok(iconinfo2.fIcon == 0, "\n");
    ok(iconinfo2.hbmMask != NULL, "\n");

    ok(GetObject(iconinfo2.hbmMask, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok(bitmap.bmWidth > 4, "bmWidth = %lu\n", bitmap.bmWidth);
    ok(bitmap.bmHeight > 4, "bmHeight = %lu\n", bitmap.bmHeight);
    ok_int(bitmap.bmWidthBytes, ((bitmap.bmWidth * bitmap.bmBitsPixel + 15) & ~15) / 8);
    ok_int(bitmap.bmPlanes, 1);
    ok_int(bitmap.bmBitsPixel, 1);
    ok(bitmap.bmBits == NULL, "\n");

    ok(iconinfo2.xHotspot < bitmap.bmWidth, "xHotspot = %lu, bmWidth = %lu\n", iconinfo2.xHotspot, bitmap.bmWidth);
    ok(iconinfo2.yHotspot < bitmap.bmHeight, "yHotspot = %lu, bmHeight = %lu\n", iconinfo2.yHotspot, bitmap.bmHeight);

    hcursor = CreateCursor(NULL, 1, 2, 4, 4, data, data);
    ok(hcursor != 0, "should not fail\n");
    ok(GetIconInfo(hcursor, &iconinfo2), "\n");
    ok(iconinfo2.fIcon == 0, "\n");
    ok_int(iconinfo2.xHotspot, 1);
    ok_int(iconinfo2.yHotspot, 2);
    ok(iconinfo2.hbmMask != NULL, "\n");
    ok(iconinfo2.hbmColor == NULL, "\n");

    ok(GetObject(iconinfo2.hbmMask, sizeof(bitmap), &bitmap), "GetObject failed\n");
    ok_int(bitmap.bmType, 0);
    ok_int(bitmap.bmWidth, 4);
    ok_int(bitmap.bmHeight, 8);
    ok_int(bitmap.bmWidthBytes, 2);
    ok_int(bitmap.bmPlanes, 1);
    ok_int(bitmap.bmBitsPixel, 1);
    ok(bitmap.bmBits == NULL, "\n");


    hicon = CreateIcon(0, 4, 4, 1, 1, (PBYTE)data, (PBYTE)data);
    ok(hicon != 0, "should not fail\n");

    ok(GetIconInfo(hicon, &iconinfo2), "\n");
    ok(iconinfo2.fIcon == 0 || iconinfo2.fIcon == 1, "fIcon = 0x%x\n", iconinfo2.fIcon);
    ok_int(iconinfo2.xHotspot, 2);
    ok_int(iconinfo2.yHotspot, 2);
    ok(iconinfo2.hbmMask != NULL, "\n");
    ok(iconinfo2.hbmColor == NULL, "\n");


    Test_Sizes();
}
