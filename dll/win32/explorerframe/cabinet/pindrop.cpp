/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Drop folders between Quick Access navigation pins
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <tchar.h>
#include "cabinet.h"
#include <atlbase.h>
#include <atlstr.h>
#include <libernt/shlguid_undoc.h>

using ATL::CComHeapPtr;
using ATL::CComPtr;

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
        HTREEITEM mark = NULL;
        int slot = *effect & DROPEFFECT_LINK && !(keys & MK_RBUTTON) ? Slot(point, &mark) : -1;
        if (m_Tree)
            TreeView_SetInsertMark(m_Tree, mark, FALSE);
        *effect = slot >= 0 ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        if (m_Tree)
            TreeView_SetInsertMark(m_Tree, NULL, FALSE);
        m_Items.Release();
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *, DWORD keys, POINTL point, DWORD *effect) override
    {
        if (!effect)
            return E_POINTER;
        HTREEITEM mark = NULL;
        int slot = *effect & DROPEFFECT_LINK && !(keys & MK_RBUTTON) ? Slot(point, &mark) : -1;
        CComPtr<IShellItem> anchor;
        if (slot >= 0)
            anchor = m_Window->m_NavigationRoots[slot];
        CComPtr<IShellItemArray> items = m_Items;
        DragLeave();
        *effect = DROPEFFECT_NONE;
        if (!anchor)
            return S_OK;

        CComHeapPtr<WCHAR> before;
        HRESULT hr = anchor->GetDisplayName(SIGDN_FILESYSPATH, &before);
        if (FAILED(hr))
            return hr;

        CComPtr<IExecuteCommand> command;
        CComPtr<IObjectWithSelection> selection;
        hr = CoCreateInstance(CLSID_PinToFrequentCommand, NULL, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARG(IExecuteCommand, &command));
        if (SUCCEEDED(hr))
            hr = command->QueryInterface(IID_PPV_ARG(IObjectWithSelection, &selection));
        if (SUCCEEDED(hr))
            hr = selection->SetSelection(items);
        if (SUCCEEDED(hr))
        {
            ATL::CStringW parameters(L"/insert-before ");
            parameters += static_cast<PCWSTR>(before);
            hr = command->SetParameters(parameters);
        }
        if (SUCCEEDED(hr))
            hr = command->Execute();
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
    int Slot(POINTL screen, HTREEITEM *mark)
    {
        if (!m_Window || !m_Items || !m_Window->m_QuickAccess || !IsWindowVisible(m_Tree))
            return -1;
        POINT point = {screen.x, screen.y};
        RECT client;
        if (!ScreenToClient(m_Tree, &point) || !GetClientRect(m_Tree, &client) || !PtInRect(&client, point))
            return -1;

        HTREEITEM item = TreeView_GetRoot(m_Tree);
        for (UINT i = 0; item && i < m_Window->m_PinnedCount; ++i, item = TreeView_GetNextSibling(m_Tree, item))
        {
            if (i <= m_Window->m_PinStart)
                continue;
            RECT row;
            if (TreeView_GetItemRect(m_Tree, item, &row, FALSE) &&
                abs(point.y - row.top) < m_Window->Scale(6))
            {
                *mark = item;
                return i;
            }
        }
        return -1;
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
