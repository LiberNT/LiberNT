/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a click outside a DirectX Diagnostic Tool rendering test window ends the test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "precomp.h"

START_TEST(D3DClick)
{
    RECT Window = { 100, 100, 900, 700 };
    POINT Inside = { 500, 400 };
    POINT Outside = { 50, 400 };
    POINT RightEdge = { 900, 400 };
    POINT LastColumn = { 899, 699 };
    D3DTEST_CLICK Click;

    D3DTestClickBegin(&Click, &Window, TRUE);
    ok(!D3DTestClickOutside(&Click, TRUE, Outside), "a button held since the test started ends it\n");
    ok(!D3DTestClickOutside(&Click, FALSE, Outside), "a release ends the test\n");
    ok(D3DTestClickOutside(&Click, TRUE, Outside), "a press outside the window does not end the test\n");
    ok(!D3DTestClickOutside(&Click, TRUE, Outside), "a held button ends the test twice\n");
    ok(!D3DTestClickOutside(&Click, FALSE, Inside), "a release ends the test\n");
    ok(!D3DTestClickOutside(&Click, TRUE, Inside), "a press inside the window ends the test\n");
    ok(!D3DTestClickOutside(&Click, FALSE, Inside), "a release ends the test\n");
    ok(!D3DTestClickOutside(&Click, TRUE, LastColumn), "a press on the last pixel of the window ends the test\n");
    ok(!D3DTestClickOutside(&Click, FALSE, Inside), "a release ends the test\n");
    ok(D3DTestClickOutside(&Click, TRUE, RightEdge), "a press just right of the window does not end the test\n");

    D3DTestClickBegin(&Click, &Window, FALSE);
    ok(!D3DTestClickOutside(&Click, FALSE, Outside), "moving outside the window ends the test\n");
    ok(D3DTestClickOutside(&Click, TRUE, Outside), "a press outside the window does not end the test\n");
}
