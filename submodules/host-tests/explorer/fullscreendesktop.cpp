/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop window of shell32 for the full-screen taskbar test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostshell.h"
#include "dll/win32/shell32/shelldesktop/CDesktopBrowser.cpp"

HWND AddDesktopWindow(void);

/* The desktop window is complete when the browser asks for its view, which this folder refuses */
static struct CNoViewFolder : IShellFolder
{
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP ParseDisplayName(HWND, IBindCtx *, LPOLESTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EnumObjects(HWND, SHCONTF, IEnumIDList **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) override { return E_NOTIMPL; }
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF *) override { return E_NOTIMPL; }
    STDMETHODIMP GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID, UINT *, void **) override { return E_NOTIMPL; }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD, SHGDNF, STRRET *) override { return E_NOTIMPL; }
    STDMETHODIMP SetNameOf(HWND, PCUITEMID_CHILD, LPCOLESTR, SHGDNF, PITEMID_CHILD *) override { return E_NOTIMPL; }
} NoViewFolder;

static CDesktopBrowser *Browser;

PDESKTOP_VOLUMES DesktopVolumesStart(HWND) { return NULL; }

extern "C"
{
HRESULT WINAPI SHGetDesktopFolder(IShellFolder **Result) { *Result = &NoViewFolder; return S_OK; }
ATOM WINAPI RegisterClassExW(const WNDCLASSEXW *Class) { return !lstrcmpW(Class->lpszClassName, L"Progman"); }
DWORD WINAPI GetLogicalDrives(void) { return 0; }
HANDLE WINAPI GetCurrentProcess(void) { return (HANDLE)-1; }
DWORD WINAPI GetCurrentThreadId(void) { return 1; }
BOOL WINAPI FlushInstructionCache(HANDLE, LPCVOID, SIZE_T) { return TRUE; }
HCURSOR WINAPI LoadCursorW(HINSTANCE, LPCWSTR) { return NULL; }
BOOL WINAPI ChangeWindowMessageFilterEx(HWND, UINT, DWORD, PCHANGEFILTERSTRUCT) { return TRUE; }
HDEVNOTIFY WINAPI RegisterDeviceNotificationW(HANDLE, LPVOID, DWORD) { return NULL; }

/* The window procedure would tell the browser its window with the first message */
HWND WINAPI CreateWindowExW(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID)
{
    return Browser->m_hWnd = AddDesktopWindow();
}
}

/* The browser stays: the taskbars look at its window until the process ends */
HWND CreateHostDesktop(void)
{
    Browser = new CComObject<CDesktopBrowser>;
    return Browser->Initialize(NULL) == E_NOTIMPL ? Browser->m_hWnd : NULL;
}
