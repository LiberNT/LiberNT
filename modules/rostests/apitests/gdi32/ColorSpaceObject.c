/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the handle and the lifetime of a colour space object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(ColorSpaceObject)
{
    LOGCOLORSPACEW lcs;
    HCOLORSPACE hcs;

    ZeroMemory(&lcs, sizeof(lcs));
    lcs.lcsSignature = LCS_SIGNATURE;
    lcs.lcsVersion = 0x400;
    lcs.lcsSize = sizeof(lcs);
    lcs.lcsCSType = LCS_CALIBRATED_RGB;
    lcs.lcsIntent = LCS_GM_IMAGES;
    lcs.lcsEndpoints.ciexyzRed.ciexyzX = 0x1A3D70A4;
    lcs.lcsEndpoints.ciexyzRed.ciexyzY = 0x0D9F55A2;
    lcs.lcsEndpoints.ciexyzRed.ciexyzZ = 0x00C6A7F0;
    lcs.lcsEndpoints.ciexyzGreen.ciexyzX = 0x16E3BCD3;
    lcs.lcsEndpoints.ciexyzGreen.ciexyzY = 0x2DC7C1E4;
    lcs.lcsEndpoints.ciexyzGreen.ciexyzZ = 0x0638E9A1;
    lcs.lcsEndpoints.ciexyzBlue.ciexyzX = 0x09279D53;
    lcs.lcsEndpoints.ciexyzBlue.ciexyzY = 0x03A5E354;
    lcs.lcsEndpoints.ciexyzBlue.ciexyzZ = 0x30D9168F;
    lcs.lcsGammaRed = 0x00023333;
    lcs.lcsGammaGreen = 0x00023333;
    lcs.lcsGammaBlue = 0x00023333;

    SetLastError(0xdeadbeef);
    hcs = CreateColorSpaceW(&lcs);
    ok(hcs != NULL, "CreateColorSpaceW failed with %lu\n", GetLastError());
    if (!hcs)
        return;
    ok((((ULONG_PTR)hcs >> 16) & 0x7f) == 0x09, "the colour space handle %p has type 0x%lx\n", hcs,
       (ULONG)(((ULONG_PTR)hcs >> 16) & 0x7f));
    ok(GetObjectType(hcs) == OBJ_COLORSPACE, "GetObjectType returned %lu\n", GetObjectType(hcs));
    ok(DeleteColorSpace(hcs), "DeleteColorSpace failed with %lu\n", GetLastError());
}
