/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a shell link shows and takes in a view: its tip, its site and objects dropped on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The name of the target and the folder it is in */
static void DescribeTarget(PCIDLIST_ABSOLUTE Target, CStringW &Tip)
{
    CComHeapPtr<ITEMIDLIST> Parent;
    CComHeapPtr<WCHAR> Name, Folder;

    if (!Target || ILIsEmpty(Target))
        return;
    Parent.Attach(ILClone(Target));
    if (!Parent || !ILRemoveLastID(Parent) || FAILED(SHGetNameFromIDList(Target, SIGDN_NORMALDISPLAY, &Name)))
        return;
    if (SUCCEEDED(SHGetNameFromIDList(Parent, SIGDN_FILESYSPATH, &Folder)) ||
        SUCCEEDED(SHGetNameFromIDList(Parent, SIGDN_DESKTOPABSOLUTEEDITING, &Folder)))
    {
        Tip.Format(IDS_SHORTCUT_INFOTIP_LOCATION, (PCWSTR)Name, (PCWSTR)Folder);
    }
}

HRESULT STDMETHODCALLTYPE CShellLink::GetInfoTip(DWORD Flags, WCHAR **Tip)
{
    CStringW Text(m_Description);

    *Tip = NULL;
    if (Text.IsEmpty())
        DescribeTarget(m_Target, Text);
    if (Text.IsEmpty())
        return S_FALSE;
    if (!StrIsNullOrEmpty((PCWSTR)m_TipPrefix))
        Text = CStringW(m_TipPrefix) + L"\r\n" + Text;
    return SHStrDupW(Text, Tip);
}

HRESULT STDMETHODCALLTYPE CShellLink::GetInfoFlags(DWORD *Flags)
{
    *Flags = 0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetPrefixText(LPCWSTR Prefix)
{
    m_TipPrefix.Free();
    return Prefix ? SHStrDupW(Prefix, &m_TipPrefix) : S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetExtraProperties(const PROPERTYKEY *Keys, UINT Count)
{
    /* TODO: the tip does not show them */
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (IsEqualGUID(Service, SID_LinkSite))
        return QueryInterface(Interface, Object);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CShellLink::SetSite(IUnknown *Site)
{
    m_Site = Site;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::GetSite(REFIID Interface, void **Site)
{
    *Site = NULL;
    return m_Site ? m_Site->QueryInterface(Interface, Site) : E_FAIL;
}

/* What is dropped on a link goes to its target. Without one there is no effect, which is no failure */
HRESULT STDMETHODCALLTYPE CShellLink::DragEnter(IDataObject *Object, DWORD KeyState, POINTL Point, DWORD *Effect)
{
    m_DropTarget.Release();
    if (*Effect == DROPEFFECT_NONE)
        return S_OK;
    if (!m_Target || FAILED(SHELL_GetUIObjectOfAbsoluteItem(NULL, m_Target, IID_PPV_ARG(IDropTarget, &m_DropTarget))))
    {
        *Effect = DROPEFFECT_NONE;
        return S_OK;
    }
    return m_DropTarget->DragEnter(Object, KeyState, Point, Effect);
}

HRESULT STDMETHODCALLTYPE CShellLink::DragOver(DWORD KeyState, POINTL Point, DWORD *Effect)
{
    if (m_DropTarget)
        return m_DropTarget->DragOver(KeyState, Point, Effect);
    *Effect = DROPEFFECT_NONE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::DragLeave()
{
    CComPtr<IDropTarget> Target(m_DropTarget);

    m_DropTarget.Release();
    return Target ? Target->DragLeave() : S_OK;
}

HRESULT STDMETHODCALLTYPE CShellLink::Drop(IDataObject *Object, DWORD KeyState, POINTL Point, DWORD *Effect)
{
    CComPtr<IDropTarget> Target(m_DropTarget);

    m_DropTarget.Release();
    if (Target)
        return Target->Drop(Object, KeyState, Point, Effect);
    *Effect = DROPEFFECT_NONE;
    return S_OK;
}
