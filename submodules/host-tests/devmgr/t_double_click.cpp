/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the tree view from toggling a device when opening its properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef DEVMGR_NATIVE_WINDOWS
#include <hostatl.h>
#endif
#include "dll/win32/devmgr/precomp.h"

#ifndef DEVMGR_NATIVE_WINDOWS
#include <hostkernel32.h>

extern "C"
{
extern const GUID GUID_NULL = {};
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) {}
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) {}
BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module)
{
    *Module = reinterpret_cast<HMODULE>(1);
    return TRUE;
}
VOID WINAPI OutputDebugStringA(LPCSTR) {}
uintptr_t __cdecl _beginthreadex(void *, unsigned, unsigned (__stdcall *)(void *), void *, unsigned, unsigned *)
{
    abort();
}
}
#endif

static void *Selected;
static UINT Flags = TVHT_ONITEMLABEL;
static HTREEITEM Item;

static LRESULT TreeMessage(HWND, UINT Message, WPARAM, LPARAM Param)
{
    switch (Message)
    {
        case TVM_HITTEST:
        {
            TVHITTESTINFO *Hit = reinterpret_cast<TVHITTESTINFO *>(Param);
            Hit->flags = Flags;
            Hit->hItem = Item;
            return reinterpret_cast<LRESULT>(Item);
        }
        case TVM_GETNEXTITEM:
            return reinterpret_cast<LRESULT>(Item);
        case TVM_GETITEMW:
            reinterpret_cast<TVITEMW *>(Param)->lParam = reinterpret_cast<LPARAM>(Selected);
            return TRUE;
        default:
            return 0;
    }
}

#define SendMessageW TreeMessage
#define ScreenToClient(Window, Point) TRUE
#include "view.h"
#undef ScreenToClient
#undef SendMessageW

int main()
{
    WCHAR Id[] = L"ROOT\\TEST\\0000";
    TestNode Device(Id), Category(nullptr);
    CDeviceView View(nullptr);
    Item = reinterpret_cast<HTREEITEM>(&Device);
    Result = 1;
    Selected = &Device;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(Calls == 1 && DeviceId == Id);

    Flags = TVHT_ONITEMICON;
    Result = 0;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(Calls == 2);

    Result = -1;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(Calls == 3);

    Flags = TVHT_ONITEMLABEL;
    Selected = &Category;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    Selected = nullptr;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    Selected = &Device;
    Flags = TVHT_ONITEMBUTTON;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    Flags = TVHT_ONITEMRIGHT;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    Item = nullptr;
    Flags = TVHT_NOWHERE;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    HOST_CHECK(Calls == 3);
    Selected = nullptr;
    DeviceId = nullptr;
    return HOST_CHECK_DONE();
}
