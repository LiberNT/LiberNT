/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The commands of the internet toolbar, from its host, its browser and its buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* The commands of the browser that the buttons stand for */
#define BROWSER_SEARCH 0x1C
#define BROWSER_FOLDERS 0x23

/* What a browser says has changed */
enum
{
    StateAll = -1,
    StateForward = 1,
    StateBack = 2,
    StateUp = 3
};

/* The commands that show and hide the bands of programs, in the order of the bands */
#define ITID_FIRSTEXTERNALBAND 0x1E

static const struct
{
    DWORD Command;
    UINT Band;
} BandCommands[] =
{
    { ITID_TOOLBARBANDSHOWN, ITBBID_TOOLSBAND },
    { ITID_ADDRESSBANDSHOWN, ITBBID_ADDRESSBAND },
    { ITID_MENUBANDSHOWN, ITBBID_MENUBAND },
};

/* The band a command shows and hides, or zero */
static UINT BandFromCommand(DWORD Command)
{
    if (Command - ITID_FIRSTEXTERNALBAND < ToolbarBandLimit - ToolbarFirstExternalBand)
        return Command - ITID_FIRSTEXTERNALBAND + ToolbarFirstExternalBand;
    for (UINT i = 0; i < _countof(BandCommands); i++)
    {
        if (BandCommands[i].Command == Command)
            return BandCommands[i].Band;
    }
    return 0;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::QueryStatus(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text)
{
    if (!Group || !IsEqualGUID(*Group, CGID_PrivCITCommands))
        return OLECMDERR_E_UNKNOWNGROUP;
    if (Count && !Commands)
        return E_POINTER;

    for (ULONG i = 0; i < Count; i++)
    {
        UINT Band = BandFromCommand(Commands[i].cmdID);

        Commands[i].cmdf = 0;
        if (Band >= ToolbarFirstExternalBand && m_Bands[Band] && m_Bands[Band]->IsAvailable())
        {
            /* TODO: a band that the add-on policy forbids is not kept off the menus (OLECMDF_DEFHIDEONCTXTMENU) */
            Commands[i].cmdf = OLECMDF_SUPPORTED;
            if (IsBandVisible(Band))
                Commands[i].cmdf |= OLECMDF_ENABLED;
        }
        else if (Band && Band < ToolbarFirstExternalBand)
        {
            Commands[i].cmdf = OLECMDF_SUPPORTED;
            if (Band != ITBBID_MENUBAND)
                Commands[i].cmdf |= OLECMDF_ENABLED;
            if (IsBandVisible(Band))
                Commands[i].cmdf |= OLECMDF_LATCHED;
        }
        else if (Commands[i].cmdID == ITID_TEXTLABELS || Commands[i].cmdID == ITID_CUSTOMIZEENABLED)
        {
            Commands[i].cmdf = OLECMDF_SUPPORTED;
        }
        else if (Commands[i].cmdID == ITID_TOOLBARLOCKED && m_Locked)
        {
            /* Enabled stands for locked, an unlocked toolbar gives no flag */
            Commands[i].cmdf = OLECMDF_ENABLED;
        }
    }
    /* TODO: the names of the bands of programs are not given in Text */
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (!Group || !IsEqualGUID(*Group, CGID_PrivCITCommands))
        return OLECMDERR_E_UNKNOWNGROUP;

    /* TODO: the text labels and the customize dialog have no command here */
    /* TODO: the commands 9, 15 and 21, which show or hide a band by their option, 19 and 50, for the stored layout, do nothing */
    if (Command == ITID_TOOLBARLOCKED)
        SetLocked(!m_Locked);
    else if (BandFromCommand(Command))
        ToggleBand(BandFromCommand(Command));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetTypeInfoCount(UINT *Count)
{
    if (Count)
        *Count = 0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetTypeInfo(UINT Index, LCID Locale, ITypeInfo **Info)
{
    if (Info)
        *Info = NULL;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetIDsOfNames(REFIID Interface, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::Invoke(DISPID Id, REFIID Interface, LCID Locale, WORD Flags,
                                                   DISPPARAMS *Parameters, VARIANT *Result, EXCEPINFO *Exception,
                                                   UINT *ArgumentError)
{
    if (Id != DISPID_COMMANDSTATECHANGE)
        return S_OK;
    if (!Parameters || Parameters->cArgs != 2 || V_VT(&Parameters->rgvarg[0]) != VT_BOOL ||
        V_VT(&Parameters->rgvarg[1]) != VT_I4)
        return E_INVALIDARG;
    return CommandStateChanged(V_I4(&Parameters->rgvarg[1]), V_BOOL(&Parameters->rgvarg[0]) != VARIANT_FALSE);
}

void CInternetToolbar::SetButton(UINT Button, DWORD Status)
{
    WORD State = 0;

    if (Status & OLECMDF_ENABLED)
        State |= TBSTATE_ENABLED;
    if (Status & OLECMDF_LATCHED)
        State |= TBSTATE_CHECKED;
    ::SendMessageW(GetBandWindow(ITBBID_TOOLSBAND), TB_SETSTATE, Button, MAKELONG(State, 0));
}

HRESULT CInternetToolbar::CommandStateChanged(long Command, BOOL Enable)
{
    OLECMD Status[] = { { BROWSER_SEARCH }, { BROWSER_FOLDERS } };
    DWORD Button = Enable ? OLECMDF_ENABLED : 0;

    switch (Command)
    {
        case StateAll:
            /* TODO: the buttons of the command target are not updated */
            if (SUCCEEDED(IUnknown_QueryStatus(m_Site, CGID_Explorer, _countof(Status), Status, NULL)))
            {
                SetButton(gSearchCommandID, Status[0].cmdf);
                SetButton(gFoldersCommandID, Status[1].cmdf);
            }
            break;
        case StateForward:
            SetButton(IDM_GOTO_FORWARD, Button);
            break;
        case StateBack:
            SetButton(IDM_GOTO_BACK, Button);
            break;
        case StateUp:
            SetButton(IDM_GOTO_UPONELEVEL, Button);
            break;
        default:
            break;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbarEventSink::GetTypeInfoCount(UINT *Count)
{
    if (Count)
        *Count = 0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbarEventSink::GetTypeInfo(UINT Index, LCID Locale, ITypeInfo **Info)
{
    if (Info)
        *Info = NULL;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbarEventSink::GetIDsOfNames(REFIID Interface, LPOLESTR *Names, UINT Count, LCID Locale,
                                                                   DISPID *Ids)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbarEventSink::Invoke(DISPID Id, REFIID Interface, LCID Locale, WORD Flags,
                                                            DISPPARAMS *Parameters, VARIANT *Result, EXCEPINFO *Exception,
                                                            UINT *ArgumentError)
{
    return m_Toolbar ? m_Toolbar->Invoke(Id, Interface, Locale, Flags, Parameters, Result, Exception, ArgumentError) : S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetCommandTarget(IUnknown *Target, GUID *Group, long Flags)
{
    CComPtr<IOleCommandTarget> CommandTarget;
    HRESULT hr;

    if (!Target || !Group)
        return E_INVALIDARG;
    hr = Target->QueryInterface(IID_PPV_ARG(IOleCommandTarget, &CommandTarget));
    m_CommandTarget = CommandTarget;
    m_CommandGroup = *Group;
    return hr;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::Unknown1()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::AddButtons(const GUID *Group, long Count, TBBUTTON *Buttons)
{
    /* TODO: the buttons are those of the tools band, a host cannot add its own */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::AddString(const GUID *Group, HINSTANCE Instance, LPCTSTR String, long *Index)
{
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);
    long First = Tools ? (long)::SendMessageW(Tools, TB_ADDSTRINGW, (WPARAM)Instance, (LPARAM)String) : -1;

    if (Index)
        *Index = First;
    return First == -1 ? E_FAIL : S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetButton(const GUID *Group, long Command, long Button)
{
    /* TODO: the description of a button is not given */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetState(const GUID *Group, long Command, long *State)
{
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);

    if (!State)
        return E_POINTER;
    *State = Tools ? (long)::SendMessageW(Tools, TB_GETSTATE, Command, 0) : 0;
    return Tools ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetState(const GUID *Group, long Command, long State)
{
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);

    if (!Tools)
        return E_FAIL;
    ::SendMessageW(Tools, TB_SETSTATE, Command, MAKELONG(State, 0));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::AddBitmap(const GUID *Group, long Type, long Count, TBADDBITMAP *Bitmap, long *Index,
                                                      COLORREF Mask)
{
    /* TODO: the images of the buttons are those of the tools band */
    if (Index)
        *Index = 0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetBitmapSize(long *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = MAKELONG(24, 24);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SendToolbarMsg(const GUID *Group, UINT Message, WPARAM wParam, LPARAM lParam,
                                                           LRESULT *Result)
{
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);
    LRESULT Answer = Tools ? ::SendMessageW(Tools, Message, wParam, lParam) : 0;

    if (Result)
        *Result = Answer;
    return Tools ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetImageList(const GUID *Group, HIMAGELIST Normal, HIMAGELIST Hot, HIMAGELIST Disabled)
{
    /* TODO: the images of the buttons are those of the tools band */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::ModifyButton(const GUID *Group, long Command, long Button)
{
    /* TODO: a host cannot change a button of the tools band */
    return E_NOTIMPL;
}

HRESULT CInternetToolbar::Travel(BOOL Forward)
{
    CComPtr<IWebBrowser> Browser;
    HRESULT hr = IUnknown_QueryService(m_Site, SID_SShellBrowser, IID_PPV_ARG(IWebBrowser, &Browser));

    if (FAILED(hr))
        return hr;
    return Forward ? Browser->GoForward() : Browser->GoBack();
}

LRESULT CInternetToolbar::OnTravelBack(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    Travel(FALSE);
    return 0;
}

LRESULT CInternetToolbar::OnTravelForward(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    Travel(TRUE);
    return 0;
}

LRESULT CInternetToolbar::OnUpLevel(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    IUnknown_Exec(m_Site, CGID_ShellBrowser, IDM_GOTO_UPONELEVEL, 0, NULL, NULL);
    return 0;
}

LRESULT CInternetToolbar::OnSearch(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    IUnknown_Exec(m_Site, CGID_Explorer, BROWSER_SEARCH, 1, NULL, NULL);
    return 0;
}

LRESULT CInternetToolbar::OnFolders(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    IUnknown_Exec(m_Site, CGID_Explorer, BROWSER_FOLDERS, 0, NULL, NULL);
    return 0;
}

LRESULT CInternetToolbar::OnForwardToCommandTarget(WORD Code, WORD Id, HWND Control, BOOL &Handled)
{
    CComPtr<IOleCommandTarget> Target = m_CommandTarget;

    if (Target && FAILED(Target->Exec(&m_CommandGroup, Id, 0, NULL, NULL)))
        ::SendMessageW(GetParent(), WM_COMMAND, Id, 0);
    return 0;
}

LRESULT CInternetToolbar::OnCommand(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled)
{
    LRESULT Result;

    Handled = OnWinEvent((HWND)lParam, Message, wParam, lParam, &Result) == S_OK;
    return Result;
}
