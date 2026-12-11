/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test BITMAPCOREHEADER GetDIBits header queries
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "precomp.h"

static void
Test_CoreHeaderHighColor(UINT Usage)
{
    ULONG ajBuffer[256];
    PBITMAPCOREHEADER pbch = (PBITMAPCOREHEADER)ajBuffer;
    HBITMAP hbmp;
    HDC hdc;
    INT Ret;
    DWORD Error;

    hdc = GetDC(NULL);
    ok(hdc != NULL, "GetDC failed, skipping core-header test\n");
    if (!hdc)
        return;

    hbmp = CreateBitmap(4, 4, 1, 24, NULL);
    ok(hbmp != NULL, "CreateBitmap failed, skipping core-header test\n");
    if (!hbmp)
    {
        ReleaseDC(NULL, hdc);
        return;
    }

    memset(ajBuffer, 0xA5, sizeof(ajBuffer));
    ZeroMemory(pbch, sizeof(*pbch));
    pbch->bcSize = sizeof(*pbch);

    SetLastError(ERROR_SUCCESS);
    Ret = GetDIBits(hdc, hbmp, 0, 0, NULL, (PBITMAPINFO)pbch, Usage);
    Error = GetLastError();
    ok_int(Ret, 1);
    ok(Error == ERROR_SUCCESS, "usage %u: last error is %lu\n", Usage, Error);
    ok(pbch->bcSize == sizeof(*pbch), "usage %u: bcSize is %lu\n", Usage, pbch->bcSize);
    ok(pbch->bcWidth == 4, "usage %u: bcWidth is %u\n", Usage, pbch->bcWidth);
    ok(pbch->bcHeight == 4, "usage %u: bcHeight is %u\n", Usage, pbch->bcHeight);
    ok(pbch->bcPlanes == 1, "usage %u: bcPlanes is %u\n", Usage, pbch->bcPlanes);
    ok(pbch->bcBitCount == 24, "usage %u: bcBitCount is %u\n", Usage, pbch->bcBitCount);
    ok(((PUCHAR)pbch)[sizeof(*pbch)] == 0xA5,
       "usage %u: first byte after the core header is 0x%02x\n",
       Usage, ((PUCHAR)pbch)[sizeof(*pbch)]);

    DeleteObject(hbmp);
    ReleaseDC(NULL, hdc);
}

static void
Test_CoreHeaderIndexed(UINT Usage)
{
    ULONG ajBuffer[256];
    PBITMAPCOREHEADER pbch = (PBITMAPCOREHEADER)ajBuffer;
    BITMAP Bitmap;
    HBITMAP hbmp;
    HDC hdc;
    INT Ret;
    DWORD Error;

    hdc = GetDC(NULL);
    ok(hdc != NULL, "GetDC failed, skipping indexed core-header test\n");
    if (!hdc)
        return;

    hbmp = CreateBitmap(4, 4, 1, 8, NULL);
    ok(hbmp != NULL, "CreateBitmap failed, skipping indexed core-header test\n");
    if (!hbmp)
    {
        ReleaseDC(NULL, hdc);
        return;
    }

    ZeroMemory(&Bitmap, sizeof(Bitmap));
    ok(GetObjectW(hbmp, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap),
       "GetObjectW failed\n");
    ok(Bitmap.bmBitsPixel == 8, "bitmap bit count is %u\n", Bitmap.bmBitsPixel);

    memset(ajBuffer, 0xA5, sizeof(ajBuffer));
    ZeroMemory(pbch, sizeof(*pbch));
    pbch->bcSize = sizeof(*pbch);

    SetLastError(ERROR_SUCCESS);
    Ret = GetDIBits(hdc, hbmp, 0, 0, NULL, (PBITMAPINFO)pbch, Usage);
    Error = GetLastError();
    ok_int(Ret, 1);
    ok(Error == ERROR_SUCCESS, "usage %u: indexed last error is %lu\n", Usage, Error);
    ok(pbch->bcSize == sizeof(*pbch), "usage %u: indexed bcSize is %lu\n", Usage, pbch->bcSize);
    ok(pbch->bcWidth == 4, "usage %u: indexed bcWidth is %u\n", Usage, pbch->bcWidth);
    ok(pbch->bcHeight == 4, "usage %u: indexed bcHeight is %u\n", Usage, pbch->bcHeight);
    ok(pbch->bcPlanes == 1, "usage %u: indexed bcPlanes is %u\n", Usage, pbch->bcPlanes);
    ok(pbch->bcBitCount == 8, "usage %u: indexed bcBitCount is %u\n", Usage, pbch->bcBitCount);
    ok(((PUCHAR)pbch)[sizeof(*pbch)] == 0xA5,
       "usage %u: indexed first byte after the core header is 0x%02x\n",
       Usage, ((PUCHAR)pbch)[sizeof(*pbch)]);

    DeleteObject(hbmp);
    ReleaseDC(NULL, hdc);
}

START_TEST(GetDIBitsCorePal)
{
    Test_CoreHeaderHighColor(DIB_RGB_COLORS);
    Test_CoreHeaderHighColor(DIB_PAL_COLORS);
    Test_CoreHeaderIndexed(DIB_RGB_COLORS);
    Test_CoreHeaderIndexed(DIB_PAL_COLORS);
}
