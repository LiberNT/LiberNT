/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TileWindows layout when no supplied window can be tiled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <hostcheck.h>

#define TRACE(...) do { } while (0)
#define FIXME(...) do { } while (0)

static DWORD WindowStyle;

HWND *WIN_ListChildren(HWND Parent)
{
    return NULL;
}
static UINT SetPosCalls;
static RECT LastPos;

LONG WINAPI GetWindowLongW(HWND Window, INT Index)
{
    HOST_CHECK(Index == GWL_STYLE);
    return WindowStyle;
}

HWND WINAPI NtUserGetAncestor(HWND Window, UINT Flags)
{
    HOST_CHECK(Flags == GA_PARENT);
    return (HWND)2;
}

BOOL WINAPI NtUserSetWindowPos(HWND Window, HWND InsertAfter, INT X, INT Y, INT Width, INT Height, UINT Flags)
{
    SetPosCalls++;
    LastPos.left = X;
    LastPos.top = Y;
    LastPos.right = X + Width;
    LastPos.bottom = Y + Height;
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memblock)
{
    HOST_CHECK(Memblock == NULL);
    return TRUE;
}

#include "tile_windows_code.h"

int main(void)
{
    RECT Rect = {10, 20, 110, 120};
    HWND Windows[] = {(HWND)1};
    WORD Ret;

    WindowStyle = 0;
    Ret = TileWindows((HWND)2, 0, &Rect, ARRAYSIZE(Windows), Windows);
    HOST_CHECK(Ret == 0);
    HOST_CHECK(SetPosCalls == 0);

    WindowStyle = WS_VISIBLE | WS_CAPTION | WS_THICKFRAME;
    Ret = TileWindows((HWND)2, 0, &Rect, ARRAYSIZE(Windows), Windows);
    HOST_CHECK(Ret == 1);
    HOST_CHECK(SetPosCalls == 1);
    HOST_CHECK(LastPos.left == 10);
    HOST_CHECK(LastPos.top == 20);
    HOST_CHECK(LastPos.right == 110);
    HOST_CHECK(LastPos.bottom == 120);

    return HOST_CHECK_DONE();
}
