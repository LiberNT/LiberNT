
#include "precomp.h"

static void test_stretch_sampling(void)
{
    static const DWORD source[4] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff };
    static const int sizes[] = { 4, 3, 6 };
    static const WORD maskBits[2] = { 0, 0 };
    BITMAPINFO bmi;
    ICONINFO ii;
    HICON icon;
    HBITMAP color, mask;
    DWORD *bits;
    UINT i;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 2;
    bmi.bmiHeader.biHeight = -2;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    color = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    ok(color != NULL, "CreateDIBSection failed\n");
    if (!color)
        return;
    CopyMemory(bits, source, sizeof(source));
    mask = CreateBitmap(2, 2, 1, 1, maskBits);

    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    icon = CreateIconIndirect(&ii);
    ok(icon != NULL, "CreateIconIndirect failed\n");
    DeleteObject(color);
    DeleteObject(mask);
    if (!icon)
        return;

    for (i = 0; i < ARRAYSIZE(sizes); i++)
    {
        int size = sizes[i], x, y;
        HBITMAP target, old;
        HDC hdc;
        DWORD *pixels;
        BOOL ret;

        bmi.bmiHeader.biWidth = size;
        bmi.bmiHeader.biHeight = -size;
        target = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
        hdc = CreateCompatibleDC(NULL);
        ok(target != NULL && hdc != NULL, "cannot create a %dx%d target\n", size, size);
        if (!target || !hdc)
            continue;
        for (y = 0; y < size * size; y++)
            pixels[y] = 0xff7f7f7f;
        old = SelectObject(hdc, target);

        ret = DrawIconEx(hdc, 0, 0, icon, size, size, 0, NULL, DI_NORMAL);
        ok(ret, "DrawIconEx %dx%d failed\n", size, size);
        GdiFlush();

        for (y = 0; y < size; y++)
        {
            for (x = 0; x < size; x++)
            {
                DWORD expected = source[(y * 2 / size) * 2 + (x * 2 / size)] & 0xffffff;
                DWORD centered = source[((2 * y + 1) / size) * 2 + ((2 * x + 1) / size)] & 0xffffff;
                DWORD got = pixels[y * size + x] & 0xffffff;
                ok(got == expected || broken(got == centered), "%dx%d (%d,%d): got %06lx, point sampling expects %06lx\n",
                   size, size, x, y, got, expected);
            }
            if (size == 3)
                trace("3x3 row %d: %06lx %06lx %06lx\n", y, pixels[y * 3] & 0xffffff,
                      pixels[y * 3 + 1] & 0xffffff, pixels[y * 3 + 2] & 0xffffff);
        }

        SelectObject(hdc, old);
        DeleteObject(target);
        DeleteDC(hdc);
    }

    DestroyIcon(icon);
}

typedef struct _ICON_TARGET
{
    HDC Dc;
    HBITMAP Bitmap;
    HBITMAP Previous;
    DWORD *Pixels;
    int Size;
} ICON_TARGET;

static BOOL CreateIconTarget(ICON_TARGET *Target, int Size, DWORD Fill)
{
    BITMAPINFO bmi;
    int i;

    ZeroMemory(Target, sizeof(*Target));
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = Size;
    bmi.bmiHeader.biHeight = -Size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    Target->Dc = CreateCompatibleDC(NULL);
    Target->Bitmap = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void **)&Target->Pixels, NULL, 0);
    if (!Target->Dc || !Target->Bitmap)
    {
        DeleteObject(Target->Bitmap);
        DeleteDC(Target->Dc);
        return FALSE;
    }
    Target->Size = Size;
    Target->Previous = SelectObject(Target->Dc, Target->Bitmap);
    for (i = 0; i < Size * Size; i++)
        Target->Pixels[i] = Fill;
    return TRUE;
}

static void FreeIconTarget(ICON_TARGET *Target)
{
    SelectObject(Target->Dc, Target->Previous);
    DeleteObject(Target->Bitmap);
    DeleteDC(Target->Dc);
}

static DWORD IconPixel(const ICON_TARGET *Target, int X, int Y)
{
    GdiFlush();
    return Target->Pixels[Y * Target->Size + X] & 0xffffff;
}

static BOOL ColorNear(DWORD Got, DWORD Expected)
{
    int Shift;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        int Difference = (int)((Got >> Shift) & 0xff) - (int)((Expected >> Shift) & 0xff);
        if (Difference < -2 || Difference > 2)
            return FALSE;
    }
    return TRUE;
}

static HICON CreateMaskColorIcon(void)
{
    static const WORD MaskBits[2] = { 0x0040, 0x0080 };
    static const DWORD ColorBits[4] = { 0x00ff0000, 0x00000000, 0x00ffffff, 0x000000ff };
    BITMAPINFO bmi;
    ICONINFO ii;
    HICON Icon;
    DWORD *Bits;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 2;
    bmi.bmiHeader.biHeight = -2;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmColor = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ii.hbmMask = CreateBitmap(2, 2, 1, 1, MaskBits);
    if (!ii.hbmColor || !ii.hbmMask)
    {
        DeleteObject(ii.hbmColor);
        DeleteObject(ii.hbmMask);
        return NULL;
    }
    CopyMemory(Bits, ColorBits, sizeof(ColorBits));
    Icon = CreateIconIndirect(&ii);
    DeleteObject(ii.hbmColor);
    DeleteObject(ii.hbmMask);
    return Icon;
}

static void test_mask_and_color(void)
{
    static const struct
    {
        UINT Flags;
        BOOL Brush;
        DWORD Expected[4];
    } Cases[] =
    {
        { DI_NORMAL, FALSE, { 0xff0000, 0x7f7f7f, 0x808080, 0x0000ff } },
        { DI_MASK, FALSE, { 0x000000, 0xffffff, 0xffffff, 0x000000 } },
        { DI_IMAGE, FALSE, { 0xff0000, 0x000000, 0xffffff, 0x0000ff } },
        { DI_NORMAL, TRUE, { 0xff0000, 0x00ff00, 0xff00ff, 0x0000ff } },
    };
    ICON_TARGET Target;
    HBRUSH Brush;
    HICON Icon;
    UINT i;
    int p;

    Icon = CreateMaskColorIcon();
    ok(Icon != NULL, "CreateIconIndirect failed, error %lu\n", GetLastError());
    if (!Icon)
        return;
    Brush = CreateSolidBrush(RGB(0, 0xff, 0));
    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        if (!CreateIconTarget(&Target, 4, 0x7f7f7f))
        {
            ok(0, "cannot create the target\n");
            continue;
        }
        SetTextColor(Target.Dc, RGB(0, 0xff, 0));
        SetBkColor(Target.Dc, RGB(0xff, 0xff, 0));
        ok(DrawIconEx(Target.Dc, 0, 0, Icon, 2, 2, 0, Cases[i].Brush ? Brush : NULL, Cases[i].Flags),
           "case %u: DrawIconEx failed, error %lu\n", i, GetLastError());
        for (p = 0; p < 4; p++)
        {
            DWORD Got = IconPixel(&Target, p % 2, p / 2);
            ok(Got == Cases[i].Expected[p], "case %u: pixel (%d,%d) is %06lx, expected %06lx\n", i, p % 2, p / 2,
               Got, Cases[i].Expected[p]);
        }
        ok(IconPixel(&Target, 2, 2) == 0x7f7f7f, "case %u: DrawIconEx drew outside the icon\n", i);
        ok(GetTextColor(Target.Dc) == RGB(0, 0xff, 0), "case %u: text color is %06lx\n", i, GetTextColor(Target.Dc));
        ok(GetBkColor(Target.Dc) == RGB(0xff, 0xff, 0), "case %u: background color is %06lx\n", i,
           GetBkColor(Target.Dc));
        FreeIconTarget(&Target);
    }
    DeleteObject(Brush);

    if (CreateIconTarget(&Target, 40, 0x7f7f7f))
    {
        ok(DrawIconEx(Target.Dc, 0, 0, Icon, 0, 0, 0, NULL, DI_NORMAL), "DrawIconEx failed\n");
        ok(IconPixel(&Target, 1, 1) == 0x0000ff, "own size: pixel (1,1) is %06lx\n", IconPixel(&Target, 1, 1));
        ok(IconPixel(&Target, 2, 2) == 0x7f7f7f, "own size: pixel (2,2) is %06lx\n", IconPixel(&Target, 2, 2));
        ok(DrawIconEx(Target.Dc, 0, 0, Icon, 0, 0, 0, NULL, DI_NORMAL | DI_DEFAULTSIZE), "DrawIconEx failed\n");
        ok(IconPixel(&Target, GetSystemMetrics(SM_CXICON) - 1, GetSystemMetrics(SM_CYICON) - 1) == 0x0000ff,
           "default size: last pixel is %06lx\n",
           IconPixel(&Target, GetSystemMetrics(SM_CXICON) - 1, GetSystemMetrics(SM_CYICON) - 1));
        ok(IconPixel(&Target, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)) == 0x7f7f7f,
           "default size: pixel past the icon is %06lx\n",
           IconPixel(&Target, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON)));
        FreeIconTarget(&Target);
    }
    DestroyIcon(Icon);
}

static void test_resource_alpha(void)
{
    static const struct
    {
        BITMAPINFOHEADER Header;
        DWORD Xor[4];
        DWORD And[2];
    } Resource =
    {
        { sizeof(BITMAPINFOHEADER), 2, 4, 1, 32, BI_RGB, 0, 0, 0, 0, 0 },
        { 0x00000000, 0x40ff0000, 0x80ffffff, 0xff0000ff },
        { 0, 0 }
    };
    static const DWORD Expected[4] = { 0x9f9f9f, 0x0000ff, 0x404040, 0x703030 };
    ICON_TARGET Target;
    HICON Icon;
    int p;

    Icon = CreateIconFromResourceEx((BYTE *)&Resource, sizeof(Resource), TRUE, 0x00030000, 2, 2, 0);
    ok(Icon != NULL, "CreateIconFromResourceEx failed, error %lu\n", GetLastError());
    if (!Icon)
        return;
    if (CreateIconTarget(&Target, 4, 0x404040))
    {
        ok(DrawIconEx(Target.Dc, 0, 0, Icon, 2, 2, 0, NULL, DI_NORMAL), "DrawIconEx failed\n");
        for (p = 0; p < 4; p++)
        {
            DWORD Got = IconPixel(&Target, p % 2, p / 2);
            ok(ColorNear(Got, Expected[p]), "alpha pixel (%d,%d) is %06lx, expected %06lx\n", p % 2, p / 2, Got,
               Expected[p]);
        }
        FreeIconTarget(&Target);
    }
    DestroyIcon(Icon);
}

static void test_icon_lifetime(void)
{
    ICONINFO Info;
    BITMAP Bitmap;
    HMODULE Shell;
    HICON Icon, Shared, Again;

    Icon = CreateMaskColorIcon();
    ok(Icon != NULL, "CreateIconIndirect failed\n");
    if (!Icon)
        return;
    ZeroMemory(&Info, sizeof(Info));
    ok(GetIconInfo(Icon, &Info), "GetIconInfo failed, error %lu\n", GetLastError());
    ok(Info.fIcon == TRUE, "fIcon is %d\n", Info.fIcon);
    ok(Info.xHotspot == 1 && Info.yHotspot == 1, "hotspot is %lu,%lu\n", Info.xHotspot, Info.yHotspot);
    ok(Info.hbmMask != NULL && GetObjectW(Info.hbmMask, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap) &&
       Bitmap.bmWidth == 2 && Bitmap.bmHeight == 2 && Bitmap.bmBitsPixel == 1, "mask copy is wrong\n");
    ok(Info.hbmColor != NULL && GetObjectW(Info.hbmColor, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap) &&
       Bitmap.bmWidth == 2 && Bitmap.bmHeight == 2, "color copy is wrong\n");
    ok(DeleteObject(Info.hbmMask), "the mask copy is not the caller's\n");
    ok(DeleteObject(Info.hbmColor), "the color copy is not the caller's\n");
    ok(DestroyIcon(Icon), "DestroyIcon failed\n");
    ok(!DestroyIcon(Icon), "DestroyIcon of a destroyed icon succeeded\n");
    SetLastError(0xdeadbeef);
    ok(!GetIconInfo(Icon, &Info), "GetIconInfo of a destroyed icon succeeded\n");
    ok(GetLastError() == ERROR_INVALID_CURSOR_HANDLE, "error %lu\n", GetLastError());

    Shell = LoadLibraryW(L"shell32.dll");
    ok(Shell != NULL, "shell32 did not load\n");
    if (!Shell)
        return;
    Shared = LoadImageW(Shell, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_SHARED);
    ok(Shared != NULL, "shared icon did not load, error %lu\n", GetLastError());
    Again = LoadImageW(Shell, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_SHARED);
    ok(Again == Shared, "second shared load gave %p, first %p\n", Again, Shared);
    ok(DestroyIcon(Shared), "DestroyIcon of a shared icon failed\n");
    ZeroMemory(&Info, sizeof(Info));
    ok(GetIconInfo(Shared, &Info), "a shared icon did not survive DestroyIcon\n");
    ok(Info.hbmMask != NULL && GetObjectW(Info.hbmMask, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap) &&
       Bitmap.bmWidth == 32 && Bitmap.bmHeight == 32, "shared icon mask is wrong\n");
    DeleteObject(Info.hbmMask);
    DeleteObject(Info.hbmColor);
}

START_TEST(DrawIconEx)
{
    HCURSOR hcursor;
    HBITMAP hbmp;
    ICONINFO ii;
    HDC hdcScreen, hdc;
    BOOL ret;
    HBRUSH hbrush;

    ZeroMemory(&ii, sizeof(ii));

    ii.hbmMask = CreateBitmap(8, 16, 1, 1, NULL);
    ok(ii.hbmMask != NULL, "\n");
    hcursor = CreateIconIndirect(&ii);
    ok(hcursor != NULL, "\n");
    DeleteObject(ii.hbmMask);

    hdcScreen = GetDC(0);
    hbmp = CreateCompatibleBitmap(hdcScreen, 8, 8);
    ok(hbmp != NULL, "\n");
    hdc = CreateCompatibleDC(hdcScreen);
    ok(hdc != NULL, "\n");
    ReleaseDC(0, hdcScreen);

    hbmp = SelectObject(hdc, hbmp);
    ok(hbmp != NULL, "\n");

    hbrush = GetStockObject(DKGRAY_BRUSH);
    ok(hbrush != NULL, "\n");

    ret = DrawIconEx(hdc, 0, 0, hcursor, 8, 8, 0, hbrush, DI_NORMAL);
    ok(ret, "\n");
    DestroyCursor(hcursor);

    /* Try with color */
    ii.hbmMask = CreateBitmap(8, 8, 1, 1, NULL);
    ok(ii.hbmMask != NULL, "\n");
    ii.hbmColor = CreateBitmap(8, 8, 16, 1, NULL);
    ok(ii.hbmColor != NULL, "\n");
    hcursor = CreateIconIndirect(&ii);
    ok(hcursor != NULL, "\n");
    DeleteObject(ii.hbmMask);
    DeleteObject(ii.hbmColor);

    ret = DrawIconEx(hdc, 0, 0, hcursor, 8, 8, 0, hbrush, DI_NORMAL);
    ok(ret, "\n");
    DestroyCursor(hcursor);

    hbmp = SelectObject(hdc, hbmp);
    DeleteObject(hbmp);
    DeleteDC(hdc);

    test_stretch_sampling();
    test_mask_and_color();
    test_resource_alpha();
    test_icon_lifetime();
}
