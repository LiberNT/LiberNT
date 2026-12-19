
#include "precomp.h"

START_TEST(CreateIconFromResourceEx)
{
    HCURSOR hcur1, hcur2;
    HMODULE hMod;
    HRSRC hResource;    // handle to FindResource
    HRSRC hMem;         // handle to LoadResource
    BYTE *lpResource;   // pointer to resource data
    DWORD err;
    int wResId;

    hMod = GetModuleHandle(NULL);
    ok(hMod != NULL, "\n");
    /* Create a shared cursor */
    hcur1 = LoadCursor(hMod, "TESTCURSOR");
    ok(hcur1 != NULL, "\n");

    /* Create it manually using CreateIconFromResourceEx */
    hResource = FindResourceA(hMod,
                            "TESTCURSOR",
                            RT_GROUP_CURSOR);
    ok(hResource != NULL, "\n");

    hMem = LoadResource(hMod, hResource);
    ok(hMem != NULL, "\n");

    lpResource = LockResource(hMem);
    ok(lpResource != NULL, "\n");

    /* MSDN states that LR_SHARED permits to not load twice the same cursor again.
     * But CreateIconFromResourceEx still returns two different handles */
    hcur2 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), FALSE, 0x00030000, 0, 0, LR_SHARED);
    ok(hcur2 != NULL, "\n");
    ok(hcur2 != hcur1, "\n");
    hcur1 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), FALSE, 0x00030000, 0, 0, LR_SHARED);
    ok(hcur1 != NULL, "\n");
    ok(hcur2 != hcur1, "\n");

    /* Try to destroy them multiple times (see DestroyCursor test) */
    ok(DestroyCursor(hcur1), "\n");
    ok(DestroyCursor(hcur1), "\n");
    ok(DestroyCursor(hcur2), "\n");
    ok(DestroyCursor(hcur2), "\n");

    /* See what happens if we ask for an icon on a cursor resource (directory) */
    SetLastError(0x0badf00d);
    hcur1 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), TRUE, 0x00030000, 0, 0, 0);
    ok(hcur1 == NULL, "\n");
    err = GetLastError();
    ok(err == 0x0badf00d, "err: %lu\n", err);

    /* Same tests, but for cursor resource (not directory) */
    wResId = LookupIconIdFromDirectoryEx(lpResource, FALSE, 0, 0, 0);
    ok(wResId != 0, "\n");
    FreeResource(hResource);

    hResource = FindResourceA(hMod, MAKEINTRESOURCEA(wResId), RT_CURSOR);
    ok(hResource != NULL, "\n");

    hMem = LoadResource(hMod, hResource);
    ok(hMem != NULL, "\n");

    lpResource = LockResource(hMem);
    ok(lpResource != NULL, "\n");

    /* MSDN states that LR_SHARED permits to not load twice the same cursor again.
     * But CreateIconFromResourceEx still returns two different handles */
    hcur2 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), FALSE, 0x00030000, 0, 0, LR_SHARED);
    ok(hcur2 != NULL, "\n");
    ok(hcur2 != hcur1, "\n");
    hcur1 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), FALSE, 0x00030000, 0, 0, LR_SHARED);
    ok(hcur1 != NULL, "\n");
    ok(hcur2 != hcur1, "\n");

    /* Try to destroy them multiple times (see DestroyCursor test) */
    ok(DestroyCursor(hcur1), "\n");
    ok(DestroyCursor(hcur1), "\n");
    ok(DestroyCursor(hcur2), "\n");
    ok(DestroyCursor(hcur2), "\n");

    /* See what happens if we ask for an icon on a cursor resource (no directory) */
    SetLastError(0x0badf00d);
    hcur1 = CreateIconFromResourceEx(lpResource, SizeofResource(hMod, hResource), TRUE, 0x00030000, 0, 0, 0);
    ok(hcur1 == NULL, "\n");
    err = GetLastError();
    ok(err == 0x0badf00d, "err: %lu\n", err);
}

static void CheckScaledIcon(HDC dc, HICON icon, INT width, INT height, DWORD color, DWORD drawn)
{
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB}};
    ICONINFO ii = {0};
    HBITMAP image;
    DWORD *pixels = NULL;
    BOOL success;

    ok(icon != NULL, "Could not load %dx%d icon\n", width, height);
    if (!icon)
        return;

    success = GetIconInfo(icon, &ii);
    ok(success && ii.hbmColor && ii.hbmMask, "Missing icon planes\n");
    image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    ok(image != NULL, "Could not create DIB\n");
    if (image && success && ii.hbmColor)
    {
        INT rows = GetDIBits(dc, ii.hbmColor, 0, height, pixels, &info, DIB_RGB_COLORS);
        HGDIOBJ old;

        ok(rows == height, "Read %d rows instead of %d\n", rows, height);
        if (rows == height)
            ok_hex(pixels[width + 1], color);

        ZeroMemory(pixels, (SIZE_T)width * height * sizeof(*pixels));
        old = SelectObject(dc, image);
        ok(old != NULL, "Could not select DIB\n");
        if (old)
        {
            success = DrawIconEx(dc, 0, 0, icon, width, height, 0, NULL, DI_NORMAL);
            GdiFlush();
            ok(success, "DrawIconEx failed\n");
            ok_hex(pixels[width + 1], drawn);
            SelectObject(dc, old);
        }
    }
    if (image)
        DeleteObject(image);
    if (ii.hbmColor)
        DeleteObject(ii.hbmColor);
    if (ii.hbmMask)
        DeleteObject(ii.hbmMask);
    DestroyIcon(icon);
}

START_TEST(IconResourceScale)
{
    /* Windows 11 pixel (1,1) in the straight BGRA plane and drawn on black. */
    static const struct { INT width, height; BOOL alpha; DWORD color, drawn; } cases[] =
    {
        {16, 16, TRUE,  0x800000ff, 0x80000080},
        {24, 24, TRUE,  0xbf7f7fff, 0xbf5f5fbf},
        {24, 40, TRUE,  0x850bc9fe, 0x85056884},
        {40, 40, TRUE,  0xe4cac9fe, 0xe4b4b3e3},
        {40, 40, FALSE, 0x00cac9fe, 0x00cac9fe},
        {48, 48, TRUE,  0xffffffff, 0xffffffff},
        {56, 56, TRUE,  0xebd9d9fe, 0xebc7c7ea},
        {95, 95, TRUE,  0xbf7f7fff, 0xbf5f5fbf}
    };
    struct
    {
        BITMAPINFOHEADER header;
        DWORD pixels[48][48];
        BYTE mask[48][8];
    } resource = {{sizeof(BITMAPINFOHEADER), 48, 96, 1, 32, BI_RGB}};
    HDC dc = CreateCompatibleDC(NULL);
    UINT i, x, y;

    ok(dc != NULL, "CreateCompatibleDC failed\n");
    if (!dc)
        return;

    for (i = 0; i < _countof(cases); ++i)
    {
        INT width = cases[i].width, height = cases[i].height;
        HICON original, icon;

        /* Bottom-up DIB. Vary red and alpha by column, green by row. */
        for (y = 0; y < 48; ++y)
        {
            for (x = 0; x < 48; ++x)
            {
                DWORD color = (x % 2 ? 0xffff00ff : 0x800000ff) | (y % 2 ? 0xff00 : 0);
                resource.pixels[47 - y][x] = cases[i].alpha ? color : color & 0x00ffffff;
            }
        }

        winetest_push_context("%dx%d alpha %d", width, height, cases[i].alpha);
        icon = CreateIconFromResourceEx((PBYTE)&resource, sizeof(resource), TRUE, 0x30000, width, height, 0);
        CheckScaledIcon(dc, icon, width, height, cases[i].color, cases[i].drawn);

        original = CreateIconFromResourceEx((PBYTE)&resource, sizeof(resource), TRUE, 0x30000, 0, 0, 0);
        ok(original != NULL, "Could not load original icon\n");
        if (original)
        {
            winetest_push_context("CopyImage");
            icon = CopyImage(original, IMAGE_ICON, width, height, 0);
            CheckScaledIcon(dc, icon, width, height, cases[i].color, cases[i].drawn);
            winetest_pop_context();
            DestroyIcon(original);
        }
        winetest_pop_context();
    }
    DeleteDC(dc);
}
