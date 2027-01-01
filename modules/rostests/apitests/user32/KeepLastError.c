/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for calls that succeed and keep the last error
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT_ERROR 0xBEEF

static VOID
PrepareLastError(VOID)
{
    SetLastError(0);
    ok(!DestroyWindow((HWND)(ULONG_PTR)0xDEAD), "DestroyWindow succeeded\n");
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "DestroyWindow: error %lu\n", GetLastError());
    SetLastError(KEPT_ERROR);
}

static VOID
CheckLastError(
    _In_ PCSTR Name)
{
    DWORD Error = GetLastError();

    ok(Error == KEPT_ERROR, "%s: error %lu\n", Name, Error);
}

static VOID
TestGdiObjects(VOID)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 8, 8, 1, 32, BI_RGB } };
    HBITMAP Bitmap;
    HBRUSH Brush;
    PVOID Bits;
    BOOL Ret;

    Brush = CreateSolidBrush(RGB(1, 2, 3));
    ok(Brush != NULL, "CreateSolidBrush failed\n");
    PrepareLastError();
    Ret = DeleteObject(Brush);
    CheckLastError("DeleteObject, brush");
    ok(Ret, "DeleteObject failed\n");

    PrepareLastError();
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    CheckLastError("CreateDIBSection");
    ok(Bitmap != NULL, "CreateDIBSection failed\n");

    PrepareLastError();
    Ret = DeleteObject(Bitmap);
    CheckLastError("DeleteObject, bitmap");
    ok(Ret, "DeleteObject failed\n");
}

static VOID
TestWindowPositions(VOID)
{
    const UINT Flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    HDWP Positions;
    HWND Window;
    BOOL Ret;

    Window = CreateWindowW(L"STATIC", L"KeepLastError", WS_POPUP, 10, 10, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowW failed\n");

    PrepareLastError();
    Ret = SetWindowPos(Window, NULL, 0, 0, 0, 0, Flags);
    CheckLastError("SetWindowPos");
    ok(Ret, "SetWindowPos failed\n");

    Positions = BeginDeferWindowPos(1);
    ok(Positions != NULL, "BeginDeferWindowPos failed\n");
    Positions = DeferWindowPos(Positions, Window, NULL, 0, 0, 0, 0, Flags);
    ok(Positions != NULL, "DeferWindowPos failed\n");
    PrepareLastError();
    Ret = EndDeferWindowPos(Positions);
    CheckLastError("EndDeferWindowPos");
    ok(Ret, "EndDeferWindowPos failed\n");

    ok(DestroyWindow(Window), "DestroyWindow failed\n");
}

START_TEST(KeepLastError)
{
    TestGdiObjects();
    TestWindowPositions();
}
