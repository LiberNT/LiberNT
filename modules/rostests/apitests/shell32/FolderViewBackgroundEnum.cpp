/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a folder view does not wait for a folder that allows SFVM_BACKGROUNDENUM
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "shelltest.h"
#include <shldisp.h>
#include <shdispid.h>
#include <strsafe.h>
#include <shellutils.h>
#include "../include/waitlimit.h"

namespace
{

/* the listing says that it began, then waits for the test; on the window's own thread it only counts */
struct GATE
{
    DWORD WindowThread;
    HANDLE Entered;
    HANDLE Open;
    HANDLE AllGone;
    LONG OnWindowThread;
    LONG Alive;
} Gate;

class CGateEnum final : public IEnumIDList
{
public:
    CGateEnum(IEnumIDList *Inner) : m_Refs(1), m_First(TRUE), m_Inner(Inner)
    {
        InterlockedIncrement(&Gate.Alive);
        ResetEvent(Gate.AllGone);
    }
    ~CGateEnum()
    {
        if (!InterlockedDecrement(&Gate.Alive))
            SetEvent(Gate.AllGone);
    }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumIDList) ? static_cast<IEnumIDList *>(this) : NULL;
        if (!*ppv)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP Next(ULONG Count, PITEMID_CHILD *Items, ULONG *Fetched) override
    {
        BOOL First = m_First;

        m_First = FALSE;
        if (GetCurrentThreadId() == Gate.WindowThread)
            InterlockedIncrement(&Gate.OnWindowThread);
        if (First)
            SetEvent(Gate.Entered);
        if (First && GetCurrentThreadId() != Gate.WindowThread)
            WaitForSingleObject(Gate.Open, WAIT_LIMIT);
        return m_Inner->Next(Count, Items, Fetched);
    }
    STDMETHODIMP Skip(ULONG Count) override { return m_Inner->Skip(Count); }
    STDMETHODIMP Reset() override { return m_Inner->Reset(); }
    STDMETHODIMP Clone(IEnumIDList **Enum) override { return m_Inner->Clone(Enum); }

private:
    LONG m_Refs;
    BOOL m_First;
    CComPtr<IEnumIDList> m_Inner;
};

class CGateFolder final : public IShellFolder2
{
public:
    CGateFolder(IShellFolder2 *Inner) : m_Refs(1), m_Inner(Inner) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (!IsEqualIID(riid, IID_IUnknown) && !IsEqualIID(riid, IID_IShellFolder) && !IsEqualIID(riid, IID_IShellFolder2))
            return m_Inner->QueryInterface(riid, ppv);
        *ppv = static_cast<IShellFolder2 *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        LONG Refs = InterlockedDecrement(&m_Refs);
        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP EnumObjects(HWND Owner, SHCONTF Flags, IEnumIDList **Enum) override
    {
        CComPtr<IEnumIDList> Inner;
        HRESULT hr = m_Inner->EnumObjects(NULL, Flags, &Inner);

        *Enum = hr == S_OK ? new CGateEnum(Inner) : NULL;
        return hr;
    }
    STDMETHODIMP ParseDisplayName(HWND Owner, IBindCtx *Bind, LPWSTR Name, ULONG *Eaten, PIDLIST_RELATIVE *Pidl,
                                  ULONG *Attributes) override
    {
        return m_Inner->ParseDisplayName(Owner, Bind, Name, Eaten, Pidl, Attributes);
    }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE Pidl, IBindCtx *Bind, REFIID riid, void **ppv) override
    {
        return m_Inner->BindToObject(Pidl, Bind, riid, ppv);
    }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE Pidl, IBindCtx *Bind, REFIID riid, void **ppv) override
    {
        return m_Inner->BindToStorage(Pidl, Bind, riid, ppv);
    }
    STDMETHODIMP CompareIDs(LPARAM Param, PCUIDLIST_RELATIVE First, PCUIDLIST_RELATIVE Second) override
    {
        return m_Inner->CompareIDs(Param, First, Second);
    }
    STDMETHODIMP CreateViewObject(HWND Owner, REFIID riid, void **ppv) override
    {
        return m_Inner->CreateViewObject(Owner, riid, ppv);
    }
    STDMETHODIMP GetAttributesOf(UINT Count, PCUITEMID_CHILD_ARRAY Items, SFGAOF *Attributes) override
    {
        return m_Inner->GetAttributesOf(Count, Items, Attributes);
    }
    STDMETHODIMP GetUIObjectOf(HWND Owner, UINT Count, PCUITEMID_CHILD_ARRAY Items, REFIID riid, UINT *Reserved,
                               void **ppv) override
    {
        return m_Inner->GetUIObjectOf(Owner, Count, Items, riid, Reserved, ppv);
    }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD Item, SHGDNF Flags, STRRET *Name) override
    {
        return m_Inner->GetDisplayNameOf(Item, Flags, Name);
    }
    STDMETHODIMP SetNameOf(HWND Owner, PCUITEMID_CHILD Item, LPCWSTR Name, SHGDNF Flags, PITEMID_CHILD *New) override
    {
        return m_Inner->SetNameOf(Owner, Item, Name, Flags, New);
    }
    STDMETHODIMP GetDefaultSearchGUID(GUID *Guid) override { return m_Inner->GetDefaultSearchGUID(Guid); }
    STDMETHODIMP EnumSearches(IEnumExtraSearch **Enum) override { return m_Inner->EnumSearches(Enum); }
    STDMETHODIMP GetDefaultColumn(DWORD Reserved, ULONG *Sort, ULONG *Display) override
    {
        return m_Inner->GetDefaultColumn(Reserved, Sort, Display);
    }
    STDMETHODIMP GetDefaultColumnState(UINT Column, SHCOLSTATEF *State) override
    {
        return m_Inner->GetDefaultColumnState(Column, State);
    }
    STDMETHODIMP GetDetailsEx(PCUITEMID_CHILD Item, const SHCOLUMNID *Column, VARIANT *Value) override
    {
        return m_Inner->GetDetailsEx(Item, Column, Value);
    }
    STDMETHODIMP GetDetailsOf(PCUITEMID_CHILD Item, UINT Column, SHELLDETAILS *Details) override
    {
        return m_Inner->GetDetailsOf(Item, Column, Details);
    }
    STDMETHODIMP MapColumnToSCID(UINT Column, SHCOLUMNID *Id) override { return m_Inner->MapColumnToSCID(Column, Id); }

private:
    LONG m_Refs;
    CComPtr<IShellFolder2> m_Inner;
};

class CGateCallback : public IShellFolderViewCB
{
public:
    CGateCallback() : m_Allow(S_OK), m_Asked(0), m_Ended(0) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IShellFolderViewCB) ? static_cast<IShellFolderViewCB *>(this)
                                                                                          : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP MessageSFVCB(UINT Message, WPARAM wParam, LPARAM lParam) override
    {
        if (Message == SFVM_BACKGROUNDENUM)
        {
            m_Asked++;
            return m_Allow;
        }
        if (Message == SFVM_BACKGROUNDENUMDONE)
            m_Ended++;
        return E_NOTIMPL;
    }

    HRESULT m_Allow;
    INT m_Asked, m_Ended;
};

class CGateBrowser : public IShellBrowser
{
public:
    HWND m_Window;

    CGateBrowser()
    {
        m_Window = CreateWindowExW(0, L"Static", L"host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    }
    ~CGateBrowser() { DestroyWindow(m_Window); }
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IOleWindow) || IsEqualIID(riid, IID_IShellBrowser)
                   ? static_cast<IShellBrowser *>(this)
                   : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetWindow(HWND *Window) override { *Window = m_Window; return S_OK; }
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP InsertMenusSB(HMENU, LPOLEMENUGROUPWIDTHS) override { return E_NOTIMPL; }
    STDMETHODIMP SetMenuSB(HMENU, HOLEMENU, HWND) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveMenusSB(HMENU) override { return E_NOTIMPL; }
    STDMETHODIMP SetStatusTextSB(LPCOLESTR) override { return E_NOTIMPL; }
    STDMETHODIMP EnableModelessSB(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP TranslateAcceleratorSB(MSG *, WORD) override { return E_NOTIMPL; }
    STDMETHODIMP BrowseObject(PCUIDLIST_RELATIVE, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetViewStateStream(DWORD, IStream **) override { return E_NOTIMPL; }
    STDMETHODIMP GetControlWindow(UINT, HWND *) override { return E_NOTIMPL; }
    STDMETHODIMP SendControlMsg(UINT, UINT, WPARAM, LPARAM, LRESULT *) override { return E_NOTIMPL; }
    STDMETHODIMP QueryActiveShellView(IShellView **) override { return E_NOTIMPL; }
    STDMETHODIMP OnViewWindowActive(IShellView *) override { return E_NOTIMPL; }
    STDMETHODIMP SetToolbarItems(LPTBBUTTONSB, UINT, UINT) override { return E_NOTIMPL; }
};

class CGateSink : public IDispatch
{
public:
    INT m_Done;

    CGateSink() : m_Done(0) {}
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        *ppv = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDispatch) || IsEqualIID(riid, DIID_DShellFolderViewEvents)
                   ? static_cast<IDispatch *>(this)
                   : NULL;
        return *ppv ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetTypeInfoCount(UINT *Count) override { *Count = 0; return S_OK; }
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo **) override { return E_NOTIMPL; }
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override { return E_NOTIMPL; }
    STDMETHODIMP Invoke(DISPID Id, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *) override
    {
        if (Id == DISPID_FILELISTENUMDONE)
            m_Done++;
        return S_OK;
    }
};

#define LIMIT 300000    /* only a test that fails waits this long */

class CGateView
{
public:
    CComPtr<IShellView> m_View;
    CComPtr<IFolderView> m_Items;
    CComPtr<IConnectionPoint> m_Point;
    CGateSink m_Sink;
    DWORD m_Cookie;

    CGateView(CGateBrowser &Browser, IShellFolder *Folder, IShellFolderViewCB *Callback) : m_Cookie(0)
    {
        SFV_CREATE Create = {sizeof(Create), Folder, NULL, Callback};
        FOLDERSETTINGS Settings = {FVM_DETAILS, 0};
        RECT Rect = {0, 0, 300, 200};
        CComPtr<IDispatch> Background;
        CComPtr<IConnectionPointContainer> Container;
        HWND Window = NULL;

        ok_hex(SHCreateShellFolderView(&Create, &m_View), S_OK);
        if (!m_View)
            return;
        ok_hex(m_View->CreateViewWindow(NULL, &Settings, &Browser, &Rect, &Window), S_OK);
        if (!Window)
            return;
        ok_hex(m_View->UIActivate(SVUIA_ACTIVATE_NOFOCUS), S_OK);
        ok_hex(m_View->QueryInterface(IID_PPV_ARG(IFolderView, &m_Items)), S_OK);
        ok_hex(m_View->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &Background)), S_OK);
        if (Background)
            ok_hex(Background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &Container)), S_OK);
        if (Container)
            ok_hex(Container->FindConnectionPoint(DIID_DShellFolderViewEvents, &m_Point), S_OK);
        if (m_Point)
            ok_hex(m_Point->Advise(&m_Sink, &m_Cookie), S_OK);
    }
    BOOL Ready()
    {
        ok(m_Items && m_Cookie, "The view is not there\n");
        return m_Items && m_Cookie;
    }
    void Close()
    {
        if (m_Cookie)
            m_Point->Unadvise(m_Cookie);
        m_Point.Release();
        m_Items.Release();
        if (m_View)
            ok_hex(m_View->DestroyViewWindow(), S_OK);
        m_View.Release();
    }
    INT Count()
    {
        INT Items = -1;
        ok_hex(m_Items->ItemCount(SVGIO_ALLVIEW, &Items), S_OK);
        return Items;
    }
    void WaitDone(INT Times)
    {
        ULONGLONG End = GetTickCount64() + LIMIT;
        DWORD Result = WAIT_OBJECT_0;
        MSG Message;

        while (m_Sink.m_Done < Times && Result == WAIT_OBJECT_0)
        {
            if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
            else
                Result = WaitWithMessages(0, NULL, QS_ALLINPUT, End);
        }
        ok(m_Sink.m_Done >= Times, "The listing ended %d times and not %d\n", m_Sink.m_Done, Times);
    }
};

void WaitFor(HANDLE Event)
{
    ULONGLONG End = GetTickCount64() + LIMIT;
    DWORD Result;
    MSG Message;

    while ((Result = WaitWithMessages(1, &Event, QS_ALLINPUT, End)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Result == WAIT_OBJECT_0, "The listing does not go on, %lu\n", Result);
}

void DispatchPending()
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

void TestViews(IShellFolder2 *Inner)
{
    CComPtr<IShellFolder2> Folder;
    CGateBrowser Browser;
    CGateCallback Callback;

    Folder.Attach(new CGateFolder(Inner));

    /* the listing is held: the window has nothing yet, and has not waited for it */
    {
        CGateView View(Browser, Folder, &Callback);

        if (!View.Ready())
        {
            SetEvent(Gate.Open);
            View.Close();
            return;
        }
        WaitFor(Gate.Entered);
        ok_int(Gate.OnWindowThread, 0);
        ok(Callback.m_Asked != 0, "The view did not send SFVM_BACKGROUNDENUM\n");
        if (!Gate.OnWindowThread)
        {
            ok_int(View.Count(), 0);
            ok_int(View.m_Sink.m_Done, 0);
            ok_int(Callback.m_Ended, 0);
        }
        SetEvent(Gate.Open);
        View.WaitDone(1);
        ok_int(View.Count(), 3);
        ok_int(Callback.m_Ended, 1);

        /* a refresh while the listing is held: its items come once */
        ResetEvent(Gate.Open);
        ok_hex(View.m_View->Refresh(), S_OK);
        WaitFor(Gate.Entered);
        ok_hex(View.m_View->Refresh(), S_OK);
        SetEvent(Gate.Open);
        View.WaitDone(2);
        WaitFor(Gate.AllGone);
        DispatchPending();
        ok_int(View.Count(), 3);
        View.Close();
    }

    /* the window goes away while the listing is held */
    ResetEvent(Gate.Open);
    ResetEvent(Gate.Entered);
    {
        CGateView View(Browser, Folder, &Callback);

        if (!View.Ready())
        {
            SetEvent(Gate.Open);
            View.Close();
            return;
        }
        WaitFor(Gate.Entered);
        View.Close();
        SetEvent(Gate.Open);
        WaitFor(Gate.AllGone);
        DispatchPending();
        ok_int(Gate.Alive, 0);
    }
    ok_int(Gate.OnWindowThread, 0);

    /* a folder that does not allow it */
    Callback.m_Allow = E_NOTIMPL;
    ResetEvent(Gate.Entered);
    {
        CGateView View(Browser, Folder, &Callback);

        if (!View.Ready())
        {
            SetEvent(Gate.Open);
            View.Close();
            return;
        }
        WaitFor(Gate.Entered);
        View.WaitDone(1);
        ok_int(View.Count(), 3);
        trace("Without SFVM_BACKGROUNDENUM: %ld calls on the thread of the window\n", Gate.OnWindowThread);
        View.Close();
    }
}

} // namespace

START_TEST(FolderViewBackgroundEnum)
{
    static const PCWSTR Names[] = {L"a.txt", L"b.txt", L"c.txt"};
    WCHAR Temp[MAX_PATH], Dir[MAX_PATH], Path[MAX_PATH];
    PIDLIST_ABSOLUTE Pidl = NULL;
    CComPtr<IShellFolder2> Folder;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "CoInitializeEx failed: %#lx\n", hr);
    GetTempPathW(_countof(Temp), Temp);
    ok(GetTempFileNameW(Temp, L"fve", 0, Dir) && DeleteFileW(Dir) && CreateDirectoryW(Dir, NULL),
       "Could not create the test folder: %lu\n", GetLastError());
    for (PCWSTR Name : Names)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Dir, Name);
        CloseHandle(CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL));
    }
    Gate.WindowThread = GetCurrentThreadId();
    Gate.Entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    Gate.Open = CreateEventW(NULL, TRUE, FALSE, NULL);
    Gate.AllGone = CreateEventW(NULL, TRUE, FALSE, NULL);

    ok_hex(SHParseDisplayName(Dir, NULL, &Pidl, 0, NULL), S_OK);
    ok_hex(SHBindToObject(NULL, Pidl, NULL, IID_PPV_ARG(IShellFolder2, &Folder)), S_OK);
    if (Folder)
        TestViews(Folder);
    Folder.Release();
    ILFree(Pidl);

    for (PCWSTR Name : Names)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Dir, Name);
        DeleteFileW(Path);
    }
    RemoveDirectoryW(Dir);
    CloseHandle(Gate.Entered);
    CloseHandle(Gate.Open);
    CloseHandle(Gate.AllGone);
    if (SUCCEEDED(hr))
        CoUninitialize();
}
