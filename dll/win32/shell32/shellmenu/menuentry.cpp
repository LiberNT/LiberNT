/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One entry of a menu
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include "menuentry.h"

WCHAR UpperLetter(WCHAR Letter)
{
    const ULONG_PTR Upper = reinterpret_cast<ULONG_PTR>(CharUpperW(reinterpret_cast<LPWSTR>(static_cast<ULONG_PTR>(Letter))));

    return static_cast<WCHAR>(Upper);
}

/* The letter behind the sign. Two signs are one that the text shows */
static LPCWSTR FindLetter(LPCWSTR Text)
{
    for (LPCWSTR Place = Text; *Place; Place++)
    {
        if (*Place != L'&')
            continue;
        Place++;
        if (*Place != L'&')
            return Place;
    }
    return Text;
}

VOID CMenuEntry::Release()
{
    if (!--m_References)
        delete this;
}

VOID CMenuEntry::SetLook(INT Image, DWORD Flags)
{
    m_Image = Image;
    m_ItemFlags = Flags;
}

VOID CMenuEntry::TakeText(CComHeapPtr<WCHAR> &Text, BOOL HasSigns)
{
    m_Text.Free();
    m_Text.Attach(Text.Detach());
    m_HasSigns = HasSigns;
    m_Letter = UpperLetter(*(HasSigns ? FindLetter(m_Text) : m_Text.m_pData));
}

HRESULT CMenuEntry::GetMenu(CShellMenuBand *Band, IShellMenu **Menu)
{
    if (!m_Menu)
    {
        CComPtr<IShellMenu> Created;
        const HRESULT hr = CreateMenu(Band, &Created);

        if (FAILED(hr))
            return hr;
        m_Menu = Created;
    }
    *Menu = m_Menu;
    if (!*Menu)
        return S_FALSE;
    (*Menu)->AddRef();
    return S_OK;
}
