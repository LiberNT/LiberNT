/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the internet toolbar keeps between two runs: its bands, their places and the lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The browser hears with this command that the toolbar has something to save */
#define BROWSER_TOOLBARCHANGED 0xA090

static DWORD GetBandBit(UINT Id)
{
    return 1U << (Id < ToolbarFirstExternalBand ? Id - 1 : Id + 10);
}

void CInternetToolbar::SetDefaultState()
{
    ZeroMemory(&m_Saved, sizeof(m_Saved));
    m_Saved.Version = TOOLBARSAVE::CurrentVersion;
    m_Saved.Flags = TOOLBARSAVE::FlagAlways;
    m_Saved.Visible = GetBandBit(ITBBID_MENUBAND) | GetBandBit(ITBBID_TOOLSBAND) | GetBandBit(ITBBID_ADDRESSBAND);
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetClassID(CLSID *Class)
{
    if (!Class)
        return E_POINTER;
    *Class = CLSID_InternetToolbar;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::IsDirty()
{
    return m_Dirty && !m_Loading ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetSizeMax(ULARGE_INTEGER *Size)
{
    if (!Size)
        return E_POINTER;
    Size->QuadPart = sizeof(TOOLBARSAVE);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::InitNew()
{
    SetDefaultState();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::Load(IStream *Stream)
{
    ULONG Read = 0;
    HRESULT hr;

    if (!Stream || FAILED(Stream->Read(&m_Saved, sizeof(m_Saved), &Read)) || Read != sizeof(m_Saved) ||
        m_Saved.Version != TOOLBARSAVE::CurrentVersion)
        SetDefaultState();

    if (m_hWnd)
    {
        m_Loading = TRUE;
        RestoreBands();
        m_Loading = FALSE;
        UpdateBorder();
        return S_OK;
    }
    hr = CreateWindows();
    UpdateBorder();
    return hr;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::Save(IStream *Stream, BOOL ClearDirty)
{
    HRESULT hr;

    if (!m_Dirty || m_Loading)
        return S_OK;
    if (!Stream)
        return E_POINTER;
    /* TODO: the bands of programs do not keep a state of their own */
    DescribeBands(&m_Saved);
    hr = Stream->Write(&m_Saved, sizeof(m_Saved), NULL);
    if (SUCCEEDED(hr) && ClearDirty)
        m_Dirty = FALSE;
    return hr;
}

void CInternetToolbar::DescribeBands(TOOLBARSAVE *Save)
{
    REBARBANDINFOW Info = { sizeof(Info) };
    RECT Rect;

    if (!m_Rebar)
        return;
    ZeroMemory(Save, sizeof(*Save));
    Save->Version = TOOLBARSAVE::CurrentVersion;
    Save->Flags = TOOLBARSAVE::FlagAlways;
    if (::GetWindowRect(m_Rebar, &Rect))
        Save->Width = Rect.right - Rect.left;

    Info.fMask = RBBIM_ID | RBBIM_STYLE | RBBIM_SIZE;
    for (UINT i = 0; i < _countof(Save->Bands); i++)
    {
        CToolbarBand *Band;

        Save->Bands[i].Id = ~0U;
        if (!::SendMessageW(m_Rebar, RB_GETBANDINFOW, i, (LPARAM)&Info) || Info.wID >= ToolbarBandLimit)
            continue;
        Band = m_Bands[Info.wID];
        if (!Band)
            continue;
        Save->Bands[i].Id = Info.wID;
        Save->Bands[i].Style = Info.fStyle;
        Save->Bands[i].Width = Info.cx;
        if (Band->IsWanted())
            Save->Visible |= GetBandBit(Info.wID);
        if (!Band->IsAvailable())
            Save->Unavailable |= GetBandBit(Info.wID);
        if (Info.wID >= ToolbarFirstExternalBand)
            Save->ExternalBands[Info.wID - ToolbarFirstExternalBand] = Band->GetClass();
    }
}

/* Gives the bands the order, the rows, the widths and the visibility they had */
void CInternetToolbar::RestoreBands()
{
    REBARBANDINFOW Info = { sizeof(Info) };
    TOOLBARSAVE Saved = m_Saved;
    UINT Position = 0;

    for (UINT Id = ToolbarFirstExternalBand; Id < ToolbarBandLimit; Id++)
    {
        const CLSID &Class = Saved.ExternalBands[Id - ToolbarFirstExternalBand];

        if (!m_Bands[Id] && !IsEqualCLSID(Class, CLSID_NULL) && !FindBand(Class))
            InsertExternalBand(Id, Class);
    }

    for (UINT i = 0; i < _countof(Saved.Bands); i++)
    {
        UINT Id = Saved.Bands[i].Id;
        int Index;

        if (!Id || Id >= ToolbarBandLimit || !m_Bands[Id])
            continue;
        Index = m_Bands[Id]->GetIndex();
        /* A band that comes a second time already has its place */
        if (Index < (int)Position)
            continue;
        ::SendMessageW(m_Rebar, RB_MOVEBAND, Index, Position);
        Info.fMask = RBBIM_STYLE;
        ::SendMessageW(m_Rebar, RB_GETBANDINFOW, Position, (LPARAM)&Info);
        Info.fMask = RBBIM_STYLE | RBBIM_SIZE;
        Info.fStyle = (Info.fStyle & ~RBBS_BREAK) | (Saved.Bands[i].Style & RBBS_BREAK);
        Info.cx = Saved.Bands[i].Width;
        ::SendMessageW(m_Rebar, RB_SETBANDINFOW, Position, (LPARAM)&Info);
        Position++;
    }

    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        CComPtr<CToolbarBand> Band = m_Bands[Id];

        if (!Band)
            continue;
        Band->SetVisibility(!!(Saved.Visible & GetBandBit(Id)), !(Saved.Unavailable & GetBandBit(Id)));
        Band->Show(m_Shown);
    }
}

void CInternetToolbar::SetDirty()
{
    if (m_Loading)
        return;
    m_Dirty = TRUE;
    IUnknown_Exec(m_Site, CGID_ShellBrowser, BROWSER_TOOLBARCHANGED, 0, NULL, NULL);
}

void CInternetToolbar::SetLocked(BOOL Locked)
{
    DWORD Value = Locked;

    m_Locked = Locked;
    SHSetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Internet Explorer\\Toolbar", L"Locked", REG_DWORD, &Value,
                sizeof(Value));
    StopSizing();
    RefreshBands(0);
    UpdateBorder();
    SetDirty();
}
