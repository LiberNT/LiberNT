/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise device selection and property sheet cancellation with a tree view
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "view.h"

static CDeviceView View(nullptr);

static LRESULT CALLBACK ParentProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_NOTIFY)
    {
        LPNMHDR Header = reinterpret_cast<LPNMHDR>(LParam);
        if (Header->hwndFrom == View.m_hTreeView && Header->code == NM_DBLCLK)
            return View.OnDoubleClick(Header);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HTREEITEM Insert(HTREEITEM Parent, CNode *Node)
{
    TVINSERTSTRUCTW Item = {};
    Item.hParent = Parent;
    Item.hInsertAfter = TVI_LAST;
    Item.item.mask = TVIF_TEXT | TVIF_PARAM;
    Item.item.pszText = Node->GetDeviceId();
    Item.item.lParam = reinterpret_cast<LPARAM>(Node);
    return TreeView_InsertItem(View.m_hTreeView, &Item);
}

static bool IsExpanded(HWND Tree, HTREEITEM Target)
{
    return (TreeView_GetItemState(Tree, Target, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
}

static void TestClick(HTREEITEM Other, HTREEITEM Target, CNode *Device, bool Expanded)
{
    HWND Tree = View.m_hTreeView;
    TreeView_SelectItem(Tree, Other);
    TreeView_Expand(Tree, Target, Expanded ? TVE_EXPAND : TVE_COLLAPSE);
    HOST_CHECK(TreeView_GetSelection(Tree) == Other);
    HOST_CHECK(IsExpanded(Tree, Target) == Expanded);

    RECT Label = {};
    if (!TreeView_GetItemRect(Tree, Target, &Label, TRUE))
    {
        HOST_CHECK_MSG(false, "Missing device label");
        return;
    }
    TVHITTESTINFO Hit = {};
    Hit.pt = { (Label.left + Label.right) / 2, (Label.top + Label.bottom) / 2 };
    HOST_CHECK(TreeView_HitTest(Tree, &Hit) == Target && Hit.flags == TVHT_ONITEMLABEL);
    Click = Hit.pt;
    Calls = 0;
    DeviceId = nullptr;
    LPARAM Point = MAKELPARAM(Hit.pt.x, Hit.pt.y);
    SendMessageW(Tree, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    SendMessageW(Tree, WM_LBUTTONUP, 0, Point);
    HOST_CHECK(TreeView_GetSelection(Tree) == Target);
    SendMessageW(Tree, WM_LBUTTONDBLCLK, MK_LBUTTON, Point);
    SendMessageW(Tree, WM_LBUTTONUP, 0, Point);
    HOST_CHECK(Calls == 1 && DeviceId == Device->GetDeviceId());
    HOST_CHECK(TreeView_GetSelection(Tree) == Target);
    bool AfterCancel = IsExpanded(Tree, Target);
    HOST_CHECK(AfterCancel == Expanded);

    for (Hit.pt.x = 0; Hit.pt.x < Label.left; ++Hit.pt.x)
        if (TreeView_HitTest(Tree, &Hit) == Target && Hit.flags == TVHT_ONITEMBUTTON)
            break;
    if (Hit.pt.x == Label.left)
    {
        HOST_CHECK_MSG(false, "Missing expand button");
        return;
    }
    Click = Hit.pt;
    Point = MAKELPARAM(Hit.pt.x, Hit.pt.y);
    SendMessageW(Tree, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    SendMessageW(Tree, WM_LBUTTONUP, 0, Point);
    HOST_CHECK(IsExpanded(Tree, Target) != AfterCancel);
    HOST_CHECK(Calls == 1);
}

int main()
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_TREEVIEW_CLASSES };
    HOST_CHECK(InitCommonControlsEx(&Controls));
    WNDCLASSW Class = {};
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(nullptr);
    Class.lpszClassName = L"DeviceViewTest";
    HOST_CHECK(RegisterClassW(&Class));
    HWND Parent = CreateWindowW(Class.lpszClassName, nullptr, WS_POPUP, 0, 0, 320, 200,
                                nullptr, nullptr, Class.hInstance, nullptr);
    HOST_CHECK(Parent != nullptr);
    if (Parent)
    {
        TreeWindow = View.m_hTreeView = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, nullptr,
            WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASLINES | TVS_HASBUTTONS |
            TVS_SHOWSELALWAYS | TVS_LINESATROOT | TVS_DISABLEDRAGDROP,
            0, 0, 320, 200, Parent, nullptr, Class.hInstance, nullptr);
        HOST_CHECK(View.m_hTreeView != nullptr);
        if (View.m_hTreeView)
        {
            SetWindowTheme(View.m_hTreeView, L"explorer", nullptr);
            WCHAR Ids[][16] = {L"ROOT\\TEST\\0000", L"ROOT\\TEST\\0001", L"ROOT\\TEST\\0002"};
            TestNode Nodes[] = {TestNode(Ids[0]), TestNode(Ids[1]), TestNode(Ids[2])};
            HTREEITEM Other = Insert(TVI_ROOT, &Nodes[0]);
            HTREEITEM Target = Insert(TVI_ROOT, &Nodes[1]);
            HTREEITEM Child = Insert(Target, &Nodes[2]);
            HOST_CHECK(Other && Target && Child);
            if (Other && Target && Child)
            {
                TestClick(Other, Target, &Nodes[1], false);
                TestClick(Other, Target, &Nodes[1], true);
            }
            TreeView_DeleteAllItems(TreeWindow);
            DeviceId = nullptr;
        }
        DestroyWindow(Parent);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return HOST_CHECK_DONE();
}
