/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Automation object that lists a folder window tab in ShellWindows
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <atlbase.h>
#include <atlcom.h>
#include <atlsimpcoll.h>
#include "cabinet.h"
#include "cabinet_res.h"
#include <shldisp.h>
#include <shlguid.h>
#include <propvarutil.h>

class CCabinetAutomation :
    public CComObjectRootEx<CComSingleThreadModel>,
    public IDispatchImpl<IWebBrowser2, &IID_IWebBrowser2, &LIBID_SHDocVw, 1, 1>,
    public IServiceProvider
{
public:
    CCabinetWindow *m_Window;
    IExplorerBrowser *m_Browser;
    CComBSTR m_StatusText;
    CSimpleMap<CComBSTR, CComVariant> m_Properties;
    int m_ToolBar;
    VARIANT_BOOL m_MenuBar, m_AddressBar, m_Resizable, m_Offline, m_Silent;
    VARIANT_BOOL m_RegisterAsBrowser, m_RegisterAsDropTarget, m_TheaterMode, m_FullScreen;

    CCabinetAutomation() :
        m_Window(NULL), m_Browser(NULL), m_ToolBar(0), m_MenuBar(VARIANT_TRUE), m_AddressBar(VARIANT_TRUE),
        m_Resizable(VARIANT_TRUE), m_Offline(VARIANT_FALSE), m_Silent(VARIANT_FALSE),
        m_RegisterAsBrowser(VARIANT_FALSE), m_RegisterAsDropTarget(VARIANT_TRUE), m_TheaterMode(VARIANT_FALSE),
        m_FullScreen(VARIANT_FALSE)
    {
    }

    HRESULT GetSwitch(VARIANT_BOOL current, VARIANT_BOOL *value)
    {
        if (!value)
            return E_POINTER;
        *value = current;
        return S_OK;
    }

    HRESULT PutSwitch(VARIANT_BOOL *current, VARIANT_BOOL value)
    {
        *current = value ? VARIANT_TRUE : VARIANT_FALSE;
        return S_OK;
    }

    HRESULT HideBar(VARIANT_BOOL *current, VARIANT_BOOL value)
    {
        if (!value)
            *current = VARIANT_FALSE;
        return S_OK;
    }

    HRESULT UpdateFullScreen()
    {
        if (!m_Window)
            return E_FAIL;
        m_Window->SetFullScreen(m_TheaterMode || m_FullScreen);
        return S_OK;
    }

    HRESULT GetSelf(IDispatch **object)
    {
        if (!object)
            return E_POINTER;
        *object = static_cast<IWebBrowser2 *>(this);
        AddRef();
        return S_OK;
    }

    int FindProperty(PCWSTR name)
    {
        for (int i = 0; i < m_Properties.GetSize(); i++)
        {
            if (!wcscmp(m_Properties.GetKeyAt(i), name))
                return i;
        }
        return -1;
    }

    HRESULT Travel(int delta)
    {
        return m_Window ? m_Window->NavigateHistory(m_Browser, delta) : E_FAIL;
    }

    HWND Window()
    {
        return m_Window ? m_Window->Hwnd() : NULL;
    }

    HRESULT GetView(REFIID riid, void **ppv)
    {
        *ppv = NULL;
        if (!m_Window || !m_Browser)
            return E_FAIL;
        return m_Browser->GetCurrentView(riid, ppv);
    }

    HRESULT LocationText(SIGDN form, BSTR *name)
    {
        PCIDLIST_ABSOLUTE pidl;
        PWSTR text = NULL;

        if (!name)
            return E_POINTER;
        *name = NULL;
        if (!m_Window)
            return E_FAIL;
        pidl = m_Window->TabLocation(m_Browser);
        if (pidl)
            SHGetNameFromIDList(pidl, form, &text);
        *name = SysAllocString(text ? text : L"");
        CoTaskMemFree(text);
        return *name ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT GetRect(RECT *rc)
    {
        HWND hwnd = Window();
        return hwnd && GetWindowRect(hwnd, rc) ? S_OK : E_FAIL;
    }

    HRESULT MoveTo(LONG left, LONG top, LONG width, LONG height, UINT flags)
    {
        HWND hwnd = Window();
        return hwnd && SetWindowPos(hwnd, NULL, left, top, width, height, flags | SWP_NOZORDER | SWP_NOACTIVATE) ?
               S_OK : E_FAIL;
    }

    HRESULT ModulePath(BSTR *path, BOOL directory)
    {
        WCHAR buffer[MAX_PATH];
        DWORD length;

        if (!path)
            return E_POINTER;
        *path = NULL;
        length = GetModuleFileNameW(NULL, buffer, _countof(buffer));
        if (!length || length >= _countof(buffer))
            return E_FAIL;
        if (directory && (!PathRemoveFileSpecW(buffer) || !PathAddBackslashW(buffer)))
            return E_FAIL;
        *path = SysAllocString(buffer);
        return *path ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHOD(QueryService)(REFGUID guidService, REFIID riid, void **ppvObject) override
    {
        if (!ppvObject)
            return E_POINTER;
        *ppvObject = NULL;
        if (!m_Window || !m_Browser)
            return E_FAIL;
        if (IsEqualGUID(guidService, SID_STopLevelBrowser) || IsEqualGUID(guidService, SID_SShellBrowser))
            return m_Browser->QueryInterface(riid, ppvObject);
        return E_NOINTERFACE;
    }

    STDMETHOD(GoBack)() override { return Travel(-1); }
    STDMETHOD(GoForward)() override { return Travel(1); }
    STDMETHOD(GoHome)() override { return S_FALSE; }
    STDMETHOD(GoSearch)() override { return S_FALSE; }

    STDMETHOD(Navigate)(BSTR URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers) override
    {
        PIDLIST_ABSOLUTE pidl = NULL;
        HRESULT hr;

        if (!URL)
            return E_INVALIDARG;
        if (!m_Window)
            return E_FAIL;
        hr = SHParseDisplayName(URL, NULL, &pidl, 0, NULL);
        if (FAILED(hr))
            return hr;
        hr = m_Window->NavigateBrowser(m_Browser, pidl);
        ILFree(pidl);
        return hr;
    }

    STDMETHOD(Refresh)() override
    {
        CComPtr<IShellView> view;
        HRESULT hr = GetView(IID_PPV_ARG(IShellView, &view));
        return SUCCEEDED(hr) ? view->Refresh() : hr;
    }

    STDMETHOD(Refresh2)(VARIANT *Level) override { return Refresh(); }
    STDMETHOD(Stop)() override { return S_OK; }
    STDMETHOD(get_Application)(IDispatch **ppDisp) override { return GetSelf(ppDisp); }
    STDMETHOD(get_Parent)(IDispatch **ppDisp) override { return GetSelf(ppDisp); }

    STDMETHOD(get_Container)(IDispatch **ppDisp) override
    {
        if (!ppDisp)
            return E_POINTER;
        *ppDisp = NULL;
        return S_OK;
    }

    STDMETHOD(get_Document)(IDispatch **ppDisp) override
    {
        CComPtr<IShellView> view;
        HRESULT hr;

        if (!ppDisp)
            return E_POINTER;
        *ppDisp = NULL;
        hr = GetView(IID_PPV_ARG(IShellView, &view));
        if (FAILED(hr))
            return hr;
        return view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, ppDisp));
    }

    STDMETHOD(get_TopLevelContainer)(VARIANT_BOOL *pBool) override
    {
        if (!pBool)
            return E_POINTER;
        *pBool = VARIANT_TRUE;
        return S_OK;
    }

    STDMETHOD(get_Type)(BSTR *Type) override
    {
        if (!Type)
            return E_POINTER;
        *Type = NULL;
        return E_NOINTERFACE;
    }

    STDMETHOD(get_Left)(LONG *pl) override
    {
        RECT rc;
        if (!pl)
            return E_POINTER;
        if (FAILED(GetRect(&rc)))
            return E_FAIL;
        *pl = rc.left;
        return S_OK;
    }

    STDMETHOD(put_Left)(LONG Left) override
    {
        RECT rc;
        return SUCCEEDED(GetRect(&rc)) ? MoveTo(Left, rc.top, 0, 0, SWP_NOSIZE) : E_FAIL;
    }

    STDMETHOD(get_Top)(LONG *pl) override
    {
        RECT rc;
        if (!pl)
            return E_POINTER;
        if (FAILED(GetRect(&rc)))
            return E_FAIL;
        *pl = rc.top;
        return S_OK;
    }

    STDMETHOD(put_Top)(LONG Top) override
    {
        RECT rc;
        return SUCCEEDED(GetRect(&rc)) ? MoveTo(rc.left, Top, 0, 0, SWP_NOSIZE) : E_FAIL;
    }

    STDMETHOD(get_Width)(LONG *pl) override
    {
        RECT rc;
        if (!pl)
            return E_POINTER;
        if (FAILED(GetRect(&rc)))
            return E_FAIL;
        *pl = rc.right - rc.left;
        return S_OK;
    }

    STDMETHOD(put_Width)(LONG Width) override
    {
        RECT rc;
        return SUCCEEDED(GetRect(&rc)) ? MoveTo(0, 0, Width, rc.bottom - rc.top, SWP_NOMOVE) : E_FAIL;
    }

    STDMETHOD(get_Height)(LONG *pl) override
    {
        RECT rc;
        if (!pl)
            return E_POINTER;
        if (FAILED(GetRect(&rc)))
            return E_FAIL;
        *pl = rc.bottom - rc.top;
        return S_OK;
    }

    STDMETHOD(put_Height)(LONG Height) override
    {
        RECT rc;
        return SUCCEEDED(GetRect(&rc)) ? MoveTo(0, 0, rc.right - rc.left, Height, SWP_NOMOVE) : E_FAIL;
    }

    STDMETHOD(get_LocationName)(BSTR *LocationName) override { return LocationText(SIGDN_NORMALDISPLAY, LocationName); }
    STDMETHOD(get_LocationURL)(BSTR *LocationURL) override { return LocationText(SIGDN_URL, LocationURL); }

    STDMETHOD(get_Busy)(VARIANT_BOOL *pBool) override
    {
        if (!pBool)
            return E_POINTER;
        *pBool = VARIANT_FALSE;
        return S_OK;
    }

    STDMETHOD(Quit)() override
    {
        HWND hwnd = Window();
        return hwnd && PostMessageW(hwnd, WM_CLOSE, 0, 0) ? S_OK : E_FAIL;
    }

    STDMETHOD(ClientToWindow)(int *pcx, int *pcy) override
    {
        if (!pcx || !pcy)
            return E_POINTER;
        if (!m_Window)
            return E_FAIL;
        *pcy += m_Window->BrowseAreaTop();
        return S_OK;
    }

    STDMETHOD(PutProperty)(BSTR Property, VARIANT vtValue) override
    {
        CComVariant value;
        HRESULT hr;
        int index;

        if (!Property)
            return E_INVALIDARG;
        hr = value.Copy(&vtValue);
        if (FAILED(hr))
            return hr;
        index = FindProperty(Property);
        if (index >= 0)
            return m_Properties.GetValueAt(index).Copy(&value);
        return m_Properties.Add(CComBSTR(Property), value) ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHOD(GetProperty)(BSTR Property, VARIANT *pvtValue) override
    {
        int index;

        if (!pvtValue)
            return E_POINTER;
        VariantInit(pvtValue);
        if (!Property)
            return E_INVALIDARG;
        index = FindProperty(Property);
        return index < 0 ? S_OK : VariantCopy(pvtValue, &m_Properties.GetValueAt(index));
    }

    STDMETHOD(get_Name)(BSTR *Name) override
    {
        WCHAR text[64];

        if (!Name)
            return E_POINTER;
        *Name = NULL;
        if (!LoadStringW(CabinetModule(), IDS_CAB_TITLE, text, _countof(text)))
            return E_FAIL;
        *Name = SysAllocString(text);
        return *Name ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHOD(get_HWND)(SHANDLE_PTR *pHWND) override
    {
        HWND hwnd = Window();
        if (!pHWND)
            return E_POINTER;
        *pHWND = (SHANDLE_PTR)hwnd;
        return hwnd ? S_OK : E_FAIL;
    }

    STDMETHOD(get_FullName)(BSTR *FullName) override { return ModulePath(FullName, FALSE); }
    STDMETHOD(get_Path)(BSTR *Path) override { return ModulePath(Path, TRUE); }

    STDMETHOD(get_Visible)(VARIANT_BOOL *pBool) override
    {
        HWND hwnd = Window();
        if (!pBool)
            return E_POINTER;
        *pBool = hwnd && IsWindowVisible(hwnd) ? VARIANT_TRUE : VARIANT_FALSE;
        return hwnd ? S_OK : E_FAIL;
    }

    STDMETHOD(put_Visible)(VARIANT_BOOL Value) override
    {
        HWND hwnd = Window();
        if (!hwnd)
            return E_FAIL;
        ShowWindow(hwnd, Value ? SW_SHOW : SW_HIDE);
        return S_OK;
    }

    STDMETHOD(get_StatusBar)(VARIANT_BOOL *pBool) override { return GetSwitch(VARIANT_FALSE, pBool); }
    STDMETHOD(put_StatusBar)(VARIANT_BOOL Value) override { return S_OK; }

    STDMETHOD(get_StatusText)(BSTR *StatusText) override
    {
        if (!StatusText)
            return E_POINTER;
        *StatusText = SysAllocStringLen(m_StatusText, m_StatusText.Length());
        return *StatusText ? S_OK : E_OUTOFMEMORY;
    }

    STDMETHOD(put_StatusText)(BSTR StatusText) override
    {
        m_StatusText = StatusText;
        return StatusText && !m_StatusText ? E_OUTOFMEMORY : S_OK;
    }

    STDMETHOD(get_ToolBar)(int *Value) override
    {
        if (!Value)
            return E_POINTER;
        *Value = m_ToolBar;
        return S_OK;
    }

    STDMETHOD(put_ToolBar)(int Value) override
    {
        m_ToolBar = Value;
        return S_OK;
    }

    STDMETHOD(get_MenuBar)(VARIANT_BOOL *Value) override { return GetSwitch(m_MenuBar, Value); }
    STDMETHOD(put_MenuBar)(VARIANT_BOOL Value) override { return HideBar(&m_MenuBar, Value); }
    STDMETHOD(get_FullScreen)(VARIANT_BOOL *pbFullScreen) override { return GetSwitch(m_FullScreen, pbFullScreen); }

    STDMETHOD(put_FullScreen)(VARIANT_BOOL bFullScreen) override
    {
        PutSwitch(&m_FullScreen, bFullScreen);
        return UpdateFullScreen();
    }

    STDMETHOD(Navigate2)(VARIANT *URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers) override
    {
        if (!URL || V_VT(URL) != VT_BSTR)
            return E_INVALIDARG;
        return Navigate(V_BSTR(URL), Flags, TargetFrameName, PostData, Headers);
    }

    STDMETHOD(QueryStatusWB)(OLECMDID cmdID, OLECMDF *pcmdf) override
    {
        if (!pcmdf)
            return E_POINTER;
        *pcmdf = cmdID == OLECMDID_REFRESH ? OLECMDF_ENABLED : (OLECMDF)0;
        return OLECMDERR_E_NOTSUPPORTED;
    }

    STDMETHOD(ExecWB)(OLECMDID cmdID, OLECMDEXECOPT cmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut) override
    {
        switch (cmdID)
        {
            case OLECMDID_REFRESH: return Refresh();
            case OLECMDID_STOP: return Stop();
            default: return OLECMDERR_E_UNKNOWNGROUP;
        }
    }

    STDMETHOD(ShowBrowserBar)(VARIANT *pvaClsid, VARIANT *pvarShow, VARIANT *pvarSize) override { return S_OK; }

    STDMETHOD(get_ReadyState)(READYSTATE *plReadyState) override
    {
        if (!plReadyState)
            return E_POINTER;
        *plReadyState = READYSTATE_COMPLETE;
        return S_OK;
    }

    STDMETHOD(get_Offline)(VARIANT_BOOL *pbOffline) override { return GetSwitch(m_Offline, pbOffline); }
    STDMETHOD(put_Offline)(VARIANT_BOOL bOffline) override { return PutSwitch(&m_Offline, bOffline); }
    STDMETHOD(get_Silent)(VARIANT_BOOL *pbSilent) override { return GetSwitch(m_Silent, pbSilent); }
    STDMETHOD(put_Silent)(VARIANT_BOOL bSilent) override { return PutSwitch(&m_Silent, bSilent); }
    STDMETHOD(get_RegisterAsBrowser)(VARIANT_BOOL *pbRegister) override
    {
        return GetSwitch(m_RegisterAsBrowser, pbRegister);
    }

    STDMETHOD(put_RegisterAsBrowser)(VARIANT_BOOL bRegister) override
    {
        return bRegister ? PutSwitch(&m_RegisterAsBrowser, bRegister) : E_FAIL;
    }

    STDMETHOD(get_RegisterAsDropTarget)(VARIANT_BOOL *pbRegister) override
    {
        return GetSwitch(m_RegisterAsDropTarget, pbRegister);
    }

    STDMETHOD(put_RegisterAsDropTarget)(VARIANT_BOOL bRegister) override
    {
        return PutSwitch(&m_RegisterAsDropTarget, bRegister);
    }

    STDMETHOD(get_TheaterMode)(VARIANT_BOOL *pbRegister) override { return GetSwitch(m_TheaterMode, pbRegister); }

    STDMETHOD(put_TheaterMode)(VARIANT_BOOL bRegister) override
    {
        PutSwitch(&m_TheaterMode, bRegister);
        return UpdateFullScreen();
    }

    STDMETHOD(get_AddressBar)(VARIANT_BOOL *Value) override { return GetSwitch(m_AddressBar, Value); }
    STDMETHOD(put_AddressBar)(VARIANT_BOOL Value) override { return HideBar(&m_AddressBar, Value); }
    STDMETHOD(get_Resizable)(VARIANT_BOOL *Value) override { return GetSwitch(m_Resizable, Value); }

    STDMETHOD(put_Resizable)(VARIANT_BOOL Value) override
    {
        if (!m_Window)
            return E_FAIL;
        m_Window->SetResizable(Value != VARIANT_FALSE);
        return PutSwitch(&m_Resizable, Value);
    }

BEGIN_COM_MAP(CCabinetAutomation)
    COM_INTERFACE_ENTRY_IID(IID_IDispatch, IDispatch)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowser, IWebBrowser)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowserApp, IWebBrowserApp)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowser2, IWebBrowser2)
    COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
END_COM_MAP()
};

HRESULT
CabinetAutomation_Register(CCabinetWindow *window, IExplorerBrowser *browser, IWebBrowser2 **automation,
                           IShellWindows **windows, LONG *cookie)
{
    CComObject<CCabinetAutomation> *object;
    HRESULT hr;

    ATLASSERT(window && browser && automation && windows && cookie);
    *automation = NULL;
    *windows = NULL;
    *cookie = 0;
    hr = CComObject<CCabinetAutomation>::CreateInstance(&object);
    if (FAILED(hr))
        return hr;
    object->AddRef();
    object->m_Window = window;
    object->m_Browser = browser;
    browser->AddRef();
    hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, IID_PPV_ARG(IShellWindows, windows));
    if (SUCCEEDED(hr))
    {
        hr = (*windows)->Register(static_cast<IDispatch *>(static_cast<IWebBrowser2 *>(object)),
                                  HandleToLong(window->Hwnd()), SWC_EXPLORER, cookie);
    }
    *automation = static_cast<IWebBrowser2 *>(object);
    if (FAILED(hr))
    {
        CabinetAutomation_Revoke(*automation, *windows, 0);
        *automation = NULL;
        *windows = NULL;
        *cookie = 0;
    }
    return hr;
}

void
CabinetAutomation_OnNavigate(IShellWindows *windows, LONG cookie, PCIDLIST_ABSOLUTE pidl)
{
    VARIANT location;

    if (SUCCEEDED(InitVariantFromBuffer(pidl, ILGetSize(pidl), &location)))
    {
        windows->OnNavigate(cookie, &location);
        VariantClear(&location);
    }
}

void
CabinetAutomation_Revoke(IWebBrowser2 *automation, IShellWindows *windows, LONG cookie)
{
    if (windows)
    {
        if (cookie)
            windows->Revoke(cookie);
        windows->Release();
    }
    if (automation)
    {
        CCabinetAutomation *object = static_cast<CCabinetAutomation *>(automation);
        IExplorerBrowser *browser = object->m_Browser;

        object->m_Window = NULL;
        object->m_Browser = NULL;
        if (browser)
            browser->Release();
        automation->Release();
    }
}
