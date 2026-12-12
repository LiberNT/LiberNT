/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Automation object that lists a folder window tab in ShellWindows
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <atlbase.h>
#include <atlcom.h>
#include "cabinet.h"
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

    CCabinetAutomation() : m_Window(NULL), m_Browser(NULL)
    {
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

    STDMETHOD(GoBack)() override { return E_NOTIMPL; }
    STDMETHOD(GoForward)() override { return E_NOTIMPL; }
    STDMETHOD(GoHome)() override { return E_NOTIMPL; }
    STDMETHOD(GoSearch)() override { return E_NOTIMPL; }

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
    STDMETHOD(get_Application)(IDispatch **ppDisp) override { return E_NOTIMPL; }
    STDMETHOD(get_Parent)(IDispatch **ppDisp) override { return E_NOTIMPL; }
    STDMETHOD(get_Container)(IDispatch **ppDisp) override { return E_NOTIMPL; }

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

    STDMETHOD(get_Type)(BSTR *Type) override { return E_NOTIMPL; }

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

    STDMETHOD(ClientToWindow)(int *pcx, int *pcy) override { return E_NOTIMPL; }
    STDMETHOD(PutProperty)(BSTR Property, VARIANT vtValue) override { return E_NOTIMPL; }
    STDMETHOD(GetProperty)(BSTR Property, VARIANT *pvtValue) override { return E_NOTIMPL; }
    STDMETHOD(get_Name)(BSTR *Name) override { return E_NOTIMPL; }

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

    STDMETHOD(get_StatusBar)(VARIANT_BOOL *pBool) override { return E_NOTIMPL; }
    STDMETHOD(put_StatusBar)(VARIANT_BOOL Value) override { return E_NOTIMPL; }
    STDMETHOD(get_StatusText)(BSTR *StatusText) override { return E_NOTIMPL; }
    STDMETHOD(put_StatusText)(BSTR StatusText) override { return E_NOTIMPL; }
    STDMETHOD(get_ToolBar)(int *Value) override { return E_NOTIMPL; }
    STDMETHOD(put_ToolBar)(int Value) override { return E_NOTIMPL; }
    STDMETHOD(get_MenuBar)(VARIANT_BOOL *Value) override { return E_NOTIMPL; }
    STDMETHOD(put_MenuBar)(VARIANT_BOOL Value) override { return E_NOTIMPL; }
    STDMETHOD(get_FullScreen)(VARIANT_BOOL *pbFullScreen) override { return E_NOTIMPL; }
    STDMETHOD(put_FullScreen)(VARIANT_BOOL bFullScreen) override { return E_NOTIMPL; }

    STDMETHOD(Navigate2)(VARIANT *URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers) override
    {
        if (!URL || V_VT(URL) != VT_BSTR)
            return E_INVALIDARG;
        return Navigate(V_BSTR(URL), Flags, TargetFrameName, PostData, Headers);
    }

    STDMETHOD(QueryStatusWB)(OLECMDID cmdID, OLECMDF *pcmdf) override { return E_NOTIMPL; }
    STDMETHOD(ExecWB)(OLECMDID cmdID, OLECMDEXECOPT cmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut) override { return E_NOTIMPL; }
    STDMETHOD(ShowBrowserBar)(VARIANT *pvaClsid, VARIANT *pvarShow, VARIANT *pvarSize) override { return E_NOTIMPL; }

    STDMETHOD(get_ReadyState)(READYSTATE *plReadyState) override
    {
        if (!plReadyState)
            return E_POINTER;
        *plReadyState = READYSTATE_COMPLETE;
        return S_OK;
    }

    STDMETHOD(get_Offline)(VARIANT_BOOL *pbOffline) override { return E_NOTIMPL; }
    STDMETHOD(put_Offline)(VARIANT_BOOL bOffline) override { return E_NOTIMPL; }
    STDMETHOD(get_Silent)(VARIANT_BOOL *pbSilent) override { return E_NOTIMPL; }
    STDMETHOD(put_Silent)(VARIANT_BOOL bSilent) override { return E_NOTIMPL; }
    STDMETHOD(get_RegisterAsBrowser)(VARIANT_BOOL *pbRegister) override { return E_NOTIMPL; }
    STDMETHOD(put_RegisterAsBrowser)(VARIANT_BOOL bRegister) override { return E_NOTIMPL; }
    STDMETHOD(get_RegisterAsDropTarget)(VARIANT_BOOL *pbRegister) override { return E_NOTIMPL; }
    STDMETHOD(put_RegisterAsDropTarget)(VARIANT_BOOL bRegister) override { return E_NOTIMPL; }
    STDMETHOD(get_TheaterMode)(VARIANT_BOOL *pbRegister) override { return E_NOTIMPL; }
    STDMETHOD(put_TheaterMode)(VARIANT_BOOL bRegister) override { return E_NOTIMPL; }
    STDMETHOD(get_AddressBar)(VARIANT_BOOL *Value) override { return E_NOTIMPL; }
    STDMETHOD(put_AddressBar)(VARIANT_BOOL Value) override { return E_NOTIMPL; }
    STDMETHOD(get_Resizable)(VARIANT_BOOL *Value) override { return E_NOTIMPL; }
    STDMETHOD(put_Resizable)(VARIANT_BOOL Value) override { return E_NOTIMPL; }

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
