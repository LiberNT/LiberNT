/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the menu band of the internet toolbar asks for its menus
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

class CToolbarMenuCallback :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellMenuCallback
{
    CComPtr<IShellMenu> m_Favorites;

    HRESULT CreateFavorites(IShellMenu **Menu);
    HRESULT GetFavorites(LPSMDATA Data, void **Object);

public:
    /* The menu of the favorites keeps this object as long as it lives */
    void Close() { m_Favorites.Release(); }

    STDMETHOD(CallbackSM)(LPSMDATA Data, UINT Message, WPARAM wParam, LPARAM lParam) override;

    BEGIN_COM_MAP(CToolbarMenuCallback)
        COM_INTERFACE_ENTRY_IID(IID_IShellMenuCallback, IShellMenuCallback)
    END_COM_MAP()
};
