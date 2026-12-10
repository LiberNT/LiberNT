/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a DirectX Diagnostic Tool DirectDraw test restores surfaces lost to a display change
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include "precomp.h"

static ULONG Restores;
static HRESULT RestoreResult;

static HRESULT FakeRestore(PVOID Context)
{
    ok(Context == &Restores, "restore got context %p\n", Context);
    Restores++;
    return RestoreResult;
}

START_TEST(DDLost)
{
    HRESULT Result;

    Restores = 0;
    RestoreResult = DD_OK;
    ok(DDTestRecover(DD_OK, FakeRestore, &Restores, &Result), "a drawn step stops the test\n");
    ok(Result == DD_OK && Restores == 0, "a drawn step gave 0x%lx after %lu restores\n", Result, Restores);

    ok(DDTestRecover(DDERR_SURFACELOST, FakeRestore, &Restores, &Result), "a lost surface stops the test\n");
    ok(Result == S_FALSE && Restores == 1, "a lost surface gave 0x%lx after %lu restores\n", Result, Restores);

    RestoreResult = DDERR_WRONGMODE;
    ok(!DDTestRecover(DDERR_SURFACELOST, FakeRestore, &Restores, &Result), "a failed restore lets the test go on\n");
    ok(Result == DDERR_WRONGMODE && Restores == 2, "a failed restore gave 0x%lx after %lu restores\n", Result, Restores);

    ok(!DDTestRecover(DDERR_GENERIC, FakeRestore, &Restores, &Result), "another failure lets the test go on\n");
    ok(Result == DDERR_GENERIC && Restores == 2, "another failure gave 0x%lx after %lu restores\n", Result, Restores);
}
