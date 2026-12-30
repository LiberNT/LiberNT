/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Manage Quick Access pins in the navigation pane
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <tchar.h>
#include "cabinet.h"
#include <atlbase.h>
#include <atlstr.h>
#include <libernt/shlguid_undoc.h>

using ATL::CComHeapPtr;
using ATL::CComPtr;

static const UINT_PTR PinScrollTimer = 0x5049;

static HRESULT
ExecutePinCommand(IShellItemArray *items, IShellItem *anchor, bool after, bool move)
{
    CComPtr<IExecuteCommand> command;
    CComPtr<IObjectWithSelection> selection;
    HRESULT hr = CoCreateInstance(anchor ? CLSID_PinToFrequentCommand : CLSID_UnpinFromFrequentCommand, NULL,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARG(IExecuteCommand, &command));
    if (SUCCEEDED(hr))
        hr = command->QueryInterface(IID_PPV_ARG(IObjectWithSelection, &selection));
    if (SUCCEEDED(hr))
        hr = selection->SetSelection(items);
    if (SUCCEEDED(hr) && anchor)
    {
        CComHeapPtr<WCHAR> path;
        hr = anchor->GetDisplayName(SIGDN_FILESYSPATH, &path);
        if (FAILED(hr))
            return hr;
        ATL::CStringW parameters(move ? (after ? L"/move-after " : L"/move-before ") :
                                        (after ? L"/insert-after " : L"/insert-before "));
        parameters += static_cast<PCWSTR>(path);
        hr = command->SetParameters(parameters);
    }
    return SUCCEEDED(hr) ? command->Execute() : hr;
}

CCabinetWindow::PinDrop
CCabinetWindow::NavigationPinDrop(HWND tree, POINT point, int source)
{
    RECT client;
    if (!GetClientRect(tree, &client) || !PtInRect(&client, point))
        return {};

    int height = TreeView_GetItemHeight(tree), margin = Scale(6);
    HTREEITEM item = TreeView_GetRoot(tree);
    for (UINT i = 0; item && i < m_PinnedCount; ++i, item = TreeView_GetNextSibling(tree, item))
    {
        RECT row;
        if (i < m_PinStart || !TreeView_GetItemRect(tree, item, &row, FALSE))
            continue;
        /* The first root includes a divider. Only the last line is the folder. */
        int top = row.bottom - height;
        if (point.y < top - margin || point.y >= row.bottom + margin)
            continue;
        if (source < 0 && point.y >= top + margin && point.y < row.bottom - margin)
            continue; /* External folder drops belong between rows. */
        int middle = top + height / 2;
        PinDrop mark;
        mark.Index = i;
        mark.After = point.y > middle || (point.y == middle && mark.Index > source);
        int slot = mark.Index + mark.After;
        if (source >= 0 && (slot == source || slot == source + 1))
            return {};
        return mark;
    }
    return {};
}

void
CCabinetWindow::SetPinMark(HWND tree, PinDrop mark)
{
    if (m_PinMark.Index == mark.Index && m_PinMark.After == mark.After)
        return;
    m_PinMark = mark;
    InvalidateRect(tree, NULL, FALSE);
}

/* Custom drawing skips the tree control's own insertion mark. */
void
CCabinetWindow::DrawPinMark(HDC dc, const RECT &row, int index, COLORREF color)
{
    if (index < 0 || index != m_PinMark.Index)
        return;
    int thickness = max(1, Scale(2));
    int y = m_PinMark.After ? row.bottom - thickness : row.top;
    RECT line = { row.left + Scale(8), y, row.right - Scale(8), y + thickness };
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &line, brush);
    DeleteObject(brush);
}

void
CCabinetWindow::CancelPinGesture()
{
    HWND tree = m_PinGesture.Tree;
    if (!tree)
        return;
    if (m_PinGesture.Dragging)
        KillTimer(tree, PinScrollTimer);
    m_PinGesture = {};
    SetPinMark(tree, {});
    SetNavigationHot(tree, NULL);
    if (GetCapture() == tree)
        ReleaseCapture();
}

BOOL
CCabinetWindow::TrackPinGesture(UINT msg, WPARAM wParam, POINT point)
{
    HWND tree = m_PinGesture.Tree;
    if (msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED || msg == WM_DESTROY ||
        msg == WM_RBUTTONDOWN || (msg == WM_KEYDOWN && wParam == VK_ESCAPE))
    {
        CancelPinGesture();
        return msg == WM_KEYDOWN || msg == WM_RBUTTONDOWN;
    }
    if (msg == WM_TIMER && wParam == PinScrollTimer && m_PinGesture.Dragging)
    {
        RECT client;
        int edge = TreeView_GetItemHeight(tree) / 2;
        if (!GetCursorPos(&point) || !ScreenToClient(tree, &point) || !GetClientRect(tree, &client) ||
            !PtInRect(&client, point) || (point.y >= edge && point.y < client.bottom - edge))
            return TRUE;
        SendMessageW(tree, WM_VSCROLL, point.y < edge ? SB_LINEUP : SB_LINEDOWN, 0);
        if (!m_PinGesture.Tree)
            return TRUE;
    }
    else if (msg != WM_MOUSEMOVE && msg != WM_LBUTTONUP)
        return FALSE;

    if (!m_PinGesture.Dragging)
    {
        UINT dpi = GetDpiForWindow(tree);
        if (abs(point.x - m_PinGesture.Origin.x) >= GetSystemMetricsForDpi(SM_CXDRAG, dpi) ||
            abs(point.y - m_PinGesture.Origin.y) >= GetSystemMetricsForDpi(SM_CYDRAG, dpi))
        {
            m_PinGesture.Dragging = true;
            SetNavigationHot(tree, NULL);
            SetTimer(tree, PinScrollTimer, 100, NULL);
        }
    }
    PinDrop mark;
    if (m_PinGesture.Dragging)
    {
        mark = NavigationPinDrop(tree, point, m_PinGesture.Source);
        SetPinMark(tree, mark);
        SetCursor(LoadCursorW(NULL, mark.Index >= 0 ? IDC_SIZEALL : IDC_NO));
    }
    if (msg != WM_LBUTTONUP)
        return TRUE;

    /* Releasing capture or calling the shell can reload the roots. */
    PinGesture gesture = m_PinGesture;
    CComPtr<IShellItem> item = m_NavigationRoots[gesture.Source], anchor;
    if (mark.Index >= 0)
        anchor = m_NavigationRoots[mark.Index];
    CancelPinGesture();
    if (gesture.Dragging ? !anchor : !PtInRect(&gesture.Bounds, point))
        return TRUE;
    if (!gesture.Dragging && !gesture.Button)
    {
        SetFocus(tree);
        OnNavigationItem(item, FALSE);
        return TRUE;
    }
    CComPtr<IShellItemArray> items;
    HRESULT hr = SHCreateShellItemArrayFromShellItem(item, IID_PPV_ARG(IShellItemArray, &items));
    if (SUCCEEDED(hr))
        hr = ExecutePinCommand(items, anchor, mark.After, gesture.Dragging);
    if (FAILED(hr))
        MessageBeep(MB_ICONWARNING);
    return TRUE;
}

class CCabinetWindow::NavigationPinDropTarget final : public IDropTarget
{
public:
    NavigationPinDropTarget(CCabinetWindow *window, HWND tree) : m_Window(window), m_Tree(tree) {}

    STDMETHODIMP QueryInterface(REFIID iid, void **object) override
    {
        if (!object)
            return E_POINTER;
        *object = NULL;
        if (iid != IID_IUnknown && iid != IID_IDropTarget)
            return E_NOINTERFACE;
        *object = static_cast<IDropTarget *>(this);
        AddRef();
        return S_OK;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Ref); }

    STDMETHODIMP_(ULONG) Release() override
    {
        ULONG refs = InterlockedDecrement(&m_Ref);
        if (!refs)
            delete this;
        return refs;
    }

    STDMETHODIMP DragEnter(IDataObject *data, DWORD keys, POINTL point, DWORD *effect) override
    {
        DragLeave();
        if (data && effect && (*effect & DROPEFFECT_LINK) && !(keys & MK_RBUTTON))
        {
            SFGAOF attributes;
            if (FAILED(SHCreateShellItemArrayFromDataObject(data, IID_PPV_ARG(IShellItemArray, &m_Items))) ||
                !m_Items ||
                FAILED(m_Items->GetAttributes(SIATTRIBFLAGS_AND, SFGAO_FOLDER | SFGAO_FILESYSTEM, &attributes)) ||
                (attributes & (SFGAO_FOLDER | SFGAO_FILESYSTEM)) != (SFGAO_FOLDER | SFGAO_FILESYSTEM))
                m_Items.Release();
        }
        return DragOver(keys, point, effect);
    }

    STDMETHODIMP DragOver(DWORD keys, POINTL point, DWORD *effect) override
    {
        if (!effect)
            return E_POINTER;
        PinDrop mark = Slot(keys, point, *effect);
        if (m_Tree)
            m_Window->SetPinMark(m_Tree, mark);
        *effect = mark.Index >= 0 ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        if (m_Tree)
            m_Window->SetPinMark(m_Tree, {});
        m_Items.Release();
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *, DWORD keys, POINTL point, DWORD *effect) override
    {
        if (!effect)
            return E_POINTER;
        PinDrop mark = Slot(keys, point, *effect);
        CComPtr<IShellItem> anchor;
        if (mark.Index >= 0)
            anchor = m_Window->m_NavigationRoots[mark.Index];
        CComPtr<IShellItemArray> items = m_Items;
        DragLeave();
        *effect = DROPEFFECT_NONE;
        if (!anchor)
            return S_OK;

        HRESULT hr = ExecutePinCommand(items, anchor, mark.After, false);
        if (hr == S_OK)
            *effect = DROPEFFECT_LINK;
        return FAILED(hr) ? hr : S_OK;
    }

    void Detach()
    {
        DragLeave();
        HWND tree = m_Tree;
        m_Tree = NULL;
        m_Window = NULL;
        RevokeDragDrop(tree);
    }

private:
    PinDrop Slot(DWORD keys, POINTL screen, DWORD effect)
    {
        POINT point = {screen.x, screen.y};
        if (!(effect & DROPEFFECT_LINK) || (keys & MK_RBUTTON) || !m_Window || !m_Items ||
            !m_Window->m_QuickAccess || !IsWindowVisible(m_Tree) || !ScreenToClient(m_Tree, &point))
            return {};
        return m_Window->NavigationPinDrop(m_Tree, point, -1);
    }

    LONG m_Ref = 1;
    CCabinetWindow *m_Window;
    HWND m_Tree;
    CComPtr<IShellItemArray> m_Items;
};

void CCabinetWindow::RegisterNavigationPinDrop(HWND tree)
{
    NavigationPinDropTarget *target = new NavigationPinDropTarget(this, tree);
    if (!target)
        return;
    if (SUCCEEDED(RegisterDragDrop(tree, target)))
        m_NavigationPinDrop = target;
    else
        target->Release();
}

void CCabinetWindow::RevokeNavigationPinDrop()
{
    if (!m_NavigationPinDrop)
        return;
    NavigationPinDropTarget *target = m_NavigationPinDrop;
    m_NavigationPinDrop = NULL;
    target->Detach();
    target->Release();
}
