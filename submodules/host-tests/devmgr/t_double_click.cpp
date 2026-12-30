/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the tree view from toggling a device when opening its properties
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

#define _In_
using VOID = void;
using UINT = unsigned int;
using LRESULT = intptr_t;
using LPNMHDR = void *;
using HTREEITEM = void *;
using LPWSTR = wchar_t *;
using ViewType = int;
enum { FALSE, TRUE };
struct POINT { int x, y; };
#include "hit_test.inc"

struct CNode
{
    LPWSTR m_DeviceId;
#include "node.inc"
};

struct CDeviceView
{
    void *m_hTreeView = this;
    HTREEITEM Item = this;
    CNode *Selected = nullptr;
    UINT Flags = TVHT_ONITEMLABEL;
    intptr_t Result = 1;
    int Calls = 0;
    const wchar_t *DeviceId = nullptr;

    CNode *GetSelectedNode() { return Selected; }
    void GetCursorPos(POINT *Point) { *Point = {}; }
    void ScreenToClient(void *, POINT *) {}

    HTREEITEM TreeView_HitTest(void *, TVHITTESTINFO *Hit)
    {
        Hit->flags = Flags;
        Hit->hItem = Item;
        return Item;
    }

    intptr_t DevicePropertiesExW(void *Parent, const wchar_t *, const wchar_t *Id, UINT, int)
    {
        HOST_CHECK(Parent == m_hTreeView);
        ++Calls;
        DeviceId = Id;
        return Result;
    }

#include "view.inc"
};

#include "double_click.inc"

int main()
{
    wchar_t Id[] = L"ROOT\\TEST\\0000";
    CNode Device = { Id }, Category = { nullptr };
    CDeviceView View;
    View.Selected = &Device;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(View.Calls == 1 && View.DeviceId == Id);

    View.Flags = TVHT_ONITEMICON;
    View.Result = 0;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(View.Calls == 2);

    View.Result = -1;
    HOST_CHECK(View.OnDoubleClick(nullptr) != 0);
    HOST_CHECK(View.Calls == 3);

    View.Flags = TVHT_ONITEMLABEL;
    View.Selected = &Category;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    View.Selected = nullptr;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    View.Selected = &Device;
    View.Flags = TVHT_ONITEMBUTTON;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    View.Flags = TVHT_ONITEMRIGHT;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    View.Item = nullptr;
    View.Flags = TVHT_NOWHERE;
    HOST_CHECK(View.OnDoubleClick(nullptr) == 0);
    HOST_CHECK(View.Calls == 3);
    return HOST_CHECK_DONE();
}
