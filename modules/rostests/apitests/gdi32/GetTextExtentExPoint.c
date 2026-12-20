/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for GetTextExtentExPoint
 * PROGRAMMERS:     Timo Kreuzer
 *                  Katayama Hirofumi MZ
 */

#include "precomp.h"

void Test_GetTextExtentExPoint()
{
    INT nFit;
    SIZE size;
    BOOL result;

    SetLastError(0);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, 1000, &nFit, NULL, &size);
    ok_int(result, 1);
    ok_int(nFit, 4);
    ok_err(0);
    printf("nFit = %d\n", nFit);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, 1, &nFit, NULL, &size);
    ok_int(result, 1);
    ok_int(nFit, 0);
    ok_err(0);
    printf("nFit = %d\n", nFit);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, 0, &nFit, NULL, &size);
    ok_int(result, 1);
    ok_int(nFit, 0);
    ok_err(0);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, -1, &nFit, NULL, &size);
    ok_int(result, 1);
    ok_int(nFit, 4);
    ok_err(0);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, -2, &nFit, NULL, &size);
    ok_int(result, 0);
    ok_err(87);

    result = GetTextExtentExPointW(GetDC(0), L"test", 4, -10, &nFit, NULL, &size);
    ok_int(result, 1);

    result = GetTextExtentExPointA(GetDC(0), "test", 4, -10, &nFit, NULL, &size);
    ok_int(result, 0);
}

static void Test_LargeHeights(void)
{
    static const LONG Heights[] = { -1000, -4000, -8000, -16000, -30000 };
    static const PCWSTR Faces[] = { L"Arial", L"Tahoma" };
    static const WCHAR Text[] = L"LPLW";
    HDC hdc = CreateCompatibleDC(NULL);
    UINT f, h, i;

    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    if (!hdc)
        return;
    for (f = 0; f < _countof(Faces); f++)
    {
        for (h = 0; h < _countof(Heights); h++)
        {
            LOGFONTW lf = { 0 };
            HFONT hFont, hOld;
            INT nFit = -1, Dx[4] = { 0 }, Width, Sum = 0;
            SIZE size = { 0 };
            BOOL result;

            lf.lfHeight = Heights[h];
            StringCchCopyW(lf.lfFaceName, _countof(lf.lfFaceName), Faces[f]);
            hFont = CreateFontIndirectW(&lf);
            ok(hFont != NULL, "CreateFontIndirectW(%ls, %ld) failed\n", Faces[f], Heights[h]);
            if (!hFont)
                continue;
            hOld = SelectObject(hdc, hFont);
            for (i = 0; i < 4; i++)
            {
                Width = 0;
                ok(GetCharWidth32W(hdc, Text[i], Text[i], &Width), "GetCharWidth32W failed\n");
                Sum += Width;
            }
            result = GetTextExtentExPointW(hdc, Text, 4, MAXLONG, &nFit, Dx, &size);
            ok(result, "%ls %ld: GetTextExtentExPointW failed\n", Faces[f], Heights[h]);
            ok(nFit == 4, "%ls %ld: nFit is %d\n", Faces[f], Heights[h], nFit);
            ok(Dx[3] == size.cx, "%ls %ld: the last extent %d is not the width %ld\n", Faces[f], Heights[h], Dx[3], size.cx);
            ok(size.cx == Sum, "%ls %ld: the width %ld is not the sum %d of the character widths\n",
               Faces[f], Heights[h], size.cx, Sum);
            SelectObject(hdc, hOld);
            DeleteObject(hFont);
        }
    }
    DeleteDC(hdc);
}

START_TEST(GetTextExtentExPoint)
{
    Test_GetTextExtentExPoint();
    Test_LargeHeights();
}

