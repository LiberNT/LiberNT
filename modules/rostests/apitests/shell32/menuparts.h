/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A stand-in for everything around the bar of a menu, which writes down what it is asked
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include "shelltest.h"
#include <stdio.h>
#include <strsafe.h>
#include <shlwapi.h>
#include <shlwapi_undoc.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shellutils.h>

/* Every test has its own */
namespace
{

CHAR g_Log[4096];
HWND g_BarWindow;

void Log(PCSTR Format, ...)
{
    const SIZE_T Used = strlen(g_Log);
    va_list Arguments;

    va_start(Arguments, Format);
    StringCchVPrintfA(g_Log + Used, _countof(g_Log) - Used, Format, Arguments);
    va_end(Arguments);
}

PCSTR WindowName(HWND Window, HWND Own)
{
    return !Window ? "none" : Window == Own ? "own" : Window == g_BarWindow ? "bar" : "other";
}

PCSTR GroupName(const GUID *Group)
{
    if (!Group)
        return "none";
    if (IsEqualGUID(*Group, CLSID_MenuBand))
        return "MenuBand";
    if (IsEqualGUID(*Group, CGID_MenuDeskBar))
        return "MenuDeskBar";
    if (IsEqualGUID(*Group, CGID_Explorer))
        return "Explorer";
    if (IsEqualGUID(*Group, CGID_DeskBand))
        return "DeskBand";
    if (IsEqualGUID(*Group, IID_IDeskBarClient))
        return "DeskBarClient";
    if (IsEqualGUID(*Group, SID_SMenuBandChild))
        return "Child";
    if (IsEqualGUID(*Group, SID_SMenuBandBottom))
        return "Bottom";
    if (IsEqualGUID(*Group, SID_SMenuBandBottomSelected))
        return "BottomSelected";
    if (IsEqualGUID(*Group, SID_SMenuBandParent))
        return "Parent";
    if (IsEqualGUID(*Group, SID_SMenuPopup))
        return "Popup";
    if (IsEqualGUID(*Group, SID_STopLevelBrowser))
        return "TopLevelBrowser";
    return "other";
}

inline void CheckLog(PCSTR Name, PCSTR Expected)
{
    ok(!strcmp(g_Log, Expected), "%s: \"%s\" instead of \"%s\"\n", Name, g_Log, Expected);
    g_Log[0] = 0;
}

/* One object in every role. Its name stands in front of what it writes down */
class CMenuPart : public IDeskBarClient, public IInputObject, public IInputObjectSite, public IWinEventHandler,
                  public IServiceProvider, public IOleCommandTarget, public IMenuPopup
{
public:
    const char m_Name;
    LONG m_References = 1;
    HWND m_Window = NULL;
    SIZE m_Size = { 100, 50 };
    const IID *m_Refused[4] = {};
    HRESULT m_SiteAnswer = S_OK, m_ShowAnswer = S_OK, m_SizeAnswer = S_OK, m_ActivateAnswer = S_OK, m_ExecAnswer = S_OK;
    HRESULT m_ServiceAnswer = S_OK, m_ModeAnswer = E_NOTIMPL, m_EventAnswer = S_OK, m_SelectAnswer = S_OK, m_ClientAnswer = S_OK;
    VARTYPE m_LastType = 0;
    VARTYPE m_LastOut = 0;
    VARTYPE m_AnswerType = 0;
    LONG m_Answer = 0;
    LONGLONG m_LastValue = 0;
    IUnknown *m_Service = NULL;
    IUnknown *m_Client = NULL;
    CComPtr<IUnknown> m_Bar;

    CMenuPart(char Name) : m_Name(Name) {}

    STDMETHODIMP QueryInterface(REFIID Interface, void **Object) override
    {
        *Object = NULL;
        for (const IID *Refused : m_Refused)
        {
            if (Refused && IsEqualIID(Interface, *Refused))
                return E_NOINTERFACE;
        }
        if (IsEqualIID(Interface, IID_IUnknown) || IsEqualIID(Interface, IID_IOleWindow) || IsEqualIID(Interface, IID_IDeskBarClient))
            *Object = static_cast<IDeskBarClient *>(this);
        else if (IsEqualIID(Interface, IID_IInputObject))
            *Object = static_cast<IInputObject *>(this);
        else if (IsEqualIID(Interface, IID_IInputObjectSite))
            *Object = static_cast<IInputObjectSite *>(this);
        else if (IsEqualIID(Interface, IID_IWinEventHandler))
            *Object = static_cast<IWinEventHandler *>(this);
        else if (IsEqualIID(Interface, IID_IServiceProvider))
            *Object = static_cast<IServiceProvider *>(this);
        else if (IsEqualIID(Interface, IID_IOleCommandTarget))
            *Object = static_cast<IOleCommandTarget *>(this);
        else if (IsEqualIID(Interface, IID_IMenuPopup) || IsEqualIID(Interface, IID_IDeskBar))
            *Object = static_cast<IMenuPopup *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_References; }
    STDMETHODIMP_(ULONG) Release() override { return --m_References; }

    STDMETHODIMP GetWindow(HWND *Window) override { *Window = m_Window; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { Log("%c.Help ", m_Name); return E_NOTIMPL; }
    STDMETHODIMP SetDeskBarSite(IUnknown *Bar) override { Log("%c.Bar(%d) ", m_Name, Bar != NULL); m_Bar = Bar; return m_SiteAnswer; }
    STDMETHODIMP SetModeDBC(DWORD Mode) override { Log("%c.Mode(%lx) ", m_Name, Mode); return m_ModeAnswer; }
    STDMETHODIMP UIActivateDBC(DWORD State) override { Log("%c.Show(%lx) ", m_Name, State); return m_ShowAnswer; }
    STDMETHODIMP GetSize(DWORD Which, LPRECT Size) override
    {
        Log("%c.Size(%lx) ", m_Name, Which);
        SetRect(Size, 0, 0, m_Size.cx, m_Size.cy);
        return m_SizeAnswer;
    }

    STDMETHODIMP UIActivateIO(BOOL Activate, LPMSG Message) override { Log("%c.Activate(%d%s) ", m_Name, Activate, Message ? ",m" : ""); return m_ActivateAnswer; }
    STDMETHODIMP HasFocusIO() override { Log("%c.HasFocus ", m_Name); return S_FALSE; }
    STDMETHODIMP TranslateAcceleratorIO(LPMSG) override { Log("%c.Key ", m_Name); return S_FALSE; }
    STDMETHODIMP OnFocusChangeIS(IUnknown *, BOOL Focus) override { Log("%c.Focus(%d) ", m_Name, Focus); return S_FALSE; }

    STDMETHODIMP OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM, LRESULT *Result) override
    {
        Log("%c.Event(%s,%x,%Ix) ", m_Name, WindowName(Window, m_Window), Message, wParam);
        *Result = 55;
        return m_EventAnswer;
    }
    STDMETHODIMP IsWindowOwner(HWND Window) override { Log("%c.Owner(%s) ", m_Name, WindowName(Window, m_Window)); return Window && Window == m_Window ? S_OK : S_FALSE; }

    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override
    {
        Log("%c.Service(%s) ", m_Name, GroupName(&Service));
        *Object = NULL;
        if (FAILED(m_ServiceAnswer))
            return m_ServiceAnswer;
        return m_Service ? m_Service->QueryInterface(Interface, Object) : QueryInterface(Interface, Object);
    }

    STDMETHODIMP QueryStatus(const GUID *Group, ULONG, OLECMD *, OLECMDTEXT *) override { Log("%c.Status(%s) ", m_Name, GroupName(Group)); return m_ExecAnswer; }
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override
    {
        m_LastOut = Out ? V_VT(Out) : 0xffff;
        if (Out && m_AnswerType)
        {
            V_VT(Out) = m_AnswerType;
            V_I4(Out) = m_Answer;
        }
        Log("%c.Exec(%s,%ld,%ld) ", m_Name, GroupName(Group), Command, Option);
        m_LastType = In ? V_VT(In) : 0xffff;
        m_LastValue = In ? V_I8(In) : 0;
        return m_ExecAnswer;
    }

    STDMETHODIMP SetClient(IUnknown *Client) override { Log("%c.SetClient(%d) ", m_Name, Client != NULL); return S_OK; }
    STDMETHODIMP GetClient(IUnknown **Client) override
    {
        Log("%c.GetClient ", m_Name);
        *Client = m_Client;
        if (m_Client)
            m_Client->AddRef();
        return m_ClientAnswer;
    }
    STDMETHODIMP OnPosRectChangeDB(RECT *) override { Log("%c.Place ", m_Name); return S_OK; }
    STDMETHODIMP Popup(POINTL *, RECTL *, MP_POPUPFLAGS Flags) override { Log("%c.Popup(%x) ", m_Name, Flags); return S_OK; }
    STDMETHODIMP OnSelect(DWORD Type) override { Log("%c.Select(%ld) ", m_Name, Type); return m_SelectAnswer; }
    STDMETHODIMP SetSubMenu(IMenuPopup *, BOOL Set) override { Log("%c.SubMenu(%d) ", m_Name, Set); return S_OK; }
};

}
