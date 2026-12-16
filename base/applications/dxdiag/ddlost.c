/*
 * PROJECT:     LiberNT DirectX Diagnostic Tool
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Restore DirectDraw surfaces lost to a display change during a rendering test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

BOOL DDTestRecover(HRESULT Status, PDDTEST_RESTORE Restore, PVOID Context, HRESULT *Result)
{
    if (SUCCEEDED(Status))
    {
        *Result = Status;
        return TRUE;
    }
    if (Status != DDERR_SURFACELOST)
    {
        *Result = Status;
        return FALSE;
    }
    *Result = Restore(Context);
    if (FAILED(*Result))
        return FALSE;
    *Result = S_FALSE;
    return TRUE;
}
