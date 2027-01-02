/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only the lower 32 bits of a GDI handle are significant
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
HBITMAP
CreateHighBitmap(
    ULONG *Created)
{
    HBITMAP Bitmap;

    for (*Created = 0; *Created < 4096; (*Created)++)
    {
        Bitmap = CreateBitmap(1, 1, 1, 1, NULL);
        if (Bitmap == NULL)
            return NULL;
        if ((ULONG)(ULONG_PTR)Bitmap & 0x80000000)
            return Bitmap;
        DeleteObject(Bitmap);
    }
    return NULL;
}

START_TEST(GdiHandleExtension)
{
    HBITMAP Bitmap;
    HGDIOBJ Zero, Sign;
    BITMAP Info;
    ULONG Created, Low;

    Bitmap = CreateHighBitmap(&Created);
    ok(Bitmap != NULL, "no bitmap handle with bit 31 set after %lu bitmaps, error %lu\n", Created, GetLastError());
    if (Bitmap == NULL)
        return;

    Low = (ULONG)(ULONG_PTR)Bitmap;
    Zero = (HGDIOBJ)(ULONG_PTR)Low;
    Sign = (HGDIOBJ)(LONG_PTR)(LONG)Low;
    ok(Bitmap == Sign, "handle %p is not the sign extension of %08lx\n", Bitmap, Low);

    ok(GetObjectType(Zero) == OBJ_BITMAP, "zero extension %p: type %lu\n", Zero, GetObjectType(Zero));
    ok(GetObjectType(Sign) == OBJ_BITMAP, "sign extension %p: type %lu\n", Sign, GetObjectType(Sign));

    memset(&Info, 0xcc, sizeof(Info));
    ok(GetObjectW(Zero, sizeof(Info), &Info) == sizeof(Info), "zero extension %p: no bitmap information\n", Zero);
    ok(Info.bmWidth == 1 && Info.bmHeight == 1 && Info.bmBitsPixel == 1, "zero extension %p: %ldx%ld %u bpp\n",
       Zero, Info.bmWidth, Info.bmHeight, Info.bmBitsPixel);
    memset(&Info, 0xcc, sizeof(Info));
    ok(GetObjectW(Sign, sizeof(Info), &Info) == sizeof(Info), "sign extension %p: no bitmap information\n", Sign);
    ok(Info.bmWidth == 1 && Info.bmHeight == 1 && Info.bmBitsPixel == 1, "sign extension %p: %ldx%ld %u bpp\n",
       Sign, Info.bmWidth, Info.bmHeight, Info.bmBitsPixel);

    ok(DeleteObject(Zero), "deleting %p through its zero extension failed\n", Bitmap);
    ok(!DeleteObject(Sign), "%p outlived its deletion through the zero extension\n", Bitmap);

    Bitmap = CreateHighBitmap(&Created);
    ok(Bitmap != NULL, "no second bitmap handle with bit 31 set after %lu bitmaps\n", Created);
    if (Bitmap == NULL)
        return;
    Low = (ULONG)(ULONG_PTR)Bitmap;
    Zero = (HGDIOBJ)(ULONG_PTR)Low;
    Sign = (HGDIOBJ)(LONG_PTR)(LONG)Low;
    ok(Bitmap == Sign, "handle %p is not the sign extension of %08lx\n", Bitmap, Low);
    ok(DeleteObject(Sign), "deleting %p through its sign extension failed\n", Bitmap);
    ok(!DeleteObject(Zero), "%p outlived its deletion through the sign extension\n", Bitmap);
}
