/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test icon arrangement and positions of folder views and the desktop
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shelltest.h"
#include <exdisp.h>
#include <shdispid.h>
#include <shlguid.h>
#include <shellutils.h>
#include <undocshell.h>
#include <strsafe.h>
#include <versionhelpers.h>
#include "../../../../dll/win32/explorerframe/cabinet/cabinet_res.h"

#define DESKTOP_ITEM L"IconPositions.txt"
#define WAIT_MS 120000

class CIconPositionsBrowser : public IShellBrowser
{
public:
    HWND m_hwnd;

    CIconPositionsBrowser() : m_hwnd(NULL)
    {
        WNDCLASSW wc = {};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"IconPositionsBrowser";
        RegisterClassW(&wc);
        m_hwnd = CreateWindowExW(0, wc.lpszClassName, L"IconPositions", WS_OVERLAPPEDWINDOW,
                                 0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
    }

    ~CIconPositionsBrowser()
    {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    }

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IShellBrowser || riid == IID_IOleWindow || riid == IID_IUnknown)
        {
            *ppv = static_cast<IShellBrowser *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetWindow)(HWND *phwnd) override { *phwnd = m_hwnd; return S_OK; }
    STDMETHOD(ContextSensitiveHelp)(BOOL fEnterMode) override { return E_NOTIMPL; }
    STDMETHOD(InsertMenusSB)(HMENU hmenuShared, LPOLEMENUGROUPWIDTHS lpMenuWidths) override { return S_OK; }
    STDMETHOD(SetMenuSB)(HMENU hmenuShared, HOLEMENU holemenuRes, HWND hwndActiveObject) override { return S_OK; }
    STDMETHOD(RemoveMenusSB)(HMENU hmenuShared) override { return S_OK; }
    STDMETHOD(SetStatusTextSB)(LPCWSTR pszStatusText) override { return S_OK; }
    STDMETHOD(EnableModelessSB)(BOOL fEnable) override { return S_OK; }
    STDMETHOD(TranslateAcceleratorSB)(MSG *pmsg, WORD wID) override { return S_FALSE; }
    STDMETHOD(BrowseObject)(PCUIDLIST_RELATIVE pidl, UINT wFlags) override { return E_NOTIMPL; }
    STDMETHOD(GetViewStateStream)(DWORD grfMode, IStream **ppStrm) override { *ppStrm = NULL; return E_NOTIMPL; }
    STDMETHOD(GetControlWindow)(UINT id, HWND *phwnd) override { *phwnd = NULL; return E_NOTIMPL; }
    STDMETHOD(SendControlMsg)(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *pret) override
    {
        if (pret)
            *pret = 0;
        return E_NOTIMPL;
    }
    STDMETHOD(QueryActiveShellView)(IShellView **ppshv) override { *ppshv = NULL; return E_NOTIMPL; }
    STDMETHOD(OnViewWindowActive)(IShellView *pshv) override { return S_OK; }
    STDMETHOD(SetToolbarItems)(LPTBBUTTONSB lpButtons, UINT nButtons, UINT uFlags) override { return S_OK; }
};

static BOOL CreateTestFile(LPCWSTR pszDir, LPCWSTR pszName, LPWSTR pszPath, UINT cchPath)
{
    if (FAILED(StringCchPrintfW(pszPath, cchPath, L"%s\\%s", pszDir, pszName)))
        return FALSE;
    HANDLE hFile = CreateFileW(pszPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(hFile);
    SHChangeNotify(SHCNE_CREATE, SHCNF_PATHW | SHCNF_FLUSH, pszPath, NULL);
    return TRUE;
}

static void DeleteTestFile(LPCWSTR pszPath)
{
    if (DeleteFileW(pszPath))
        SHChangeNotify(SHCNE_DELETE, SHCNF_PATHW | SHCNF_FLUSH, pszPath, NULL);
}

static void CheckAutoArrange(IFolderView2 *pfv, HRESULT hrExpected, int line)
{
    DWORD flags = 0;
    ok_(__FILE__, line)(pfv->GetAutoArrange() == hrExpected, "GetAutoArrange() is not 0x%lx\n", hrExpected);
    ok_(__FILE__, line)(SUCCEEDED(pfv->GetCurrentFolderFlags(&flags)), "GetCurrentFolderFlags failed\n");
    ok_(__FILE__, line)(!!(flags & FWF_AUTOARRANGE) == (hrExpected == S_OK),
                        "Folder flags 0x%lx do not match the arrangement\n", flags);
}

static void TestHostedView(IShellFolder *psf, DWORD fFlags)
{
    CComPtr<IShellView> psv;
    SFV_CREATE sfvc = { sizeof(sfvc), psf };
    HRESULT hr = SHCreateShellFolderView(&sfvc, &psv);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    CIconPositionsBrowser browser;
    FOLDERSETTINGS fs = { FVM_ICON, fFlags };
    RECT rc = { 0, 0, 400, 300 };
    HWND hwndView = NULL;
    hr = psv->CreateViewWindow(NULL, &fs, &browser, &rc, &hwndView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    CComPtr<IFolderView2> pfv;
    hr = psv->QueryInterface(IID_PPV_ARG(IFolderView2, &pfv));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        HRESULT hrArranged = (fFlags & FWF_AUTOARRANGE) ? S_OK : S_FALSE;
        UINT mode = 0;
        ok_hex(pfv->GetCurrentViewMode(&mode), S_OK);
        ok_int(mode, FVM_ICON);
        CheckAutoArrange(pfv, hrArranged, __LINE__);

        ok_hex(pfv->SetCurrentViewMode(FVM_SMALLICON), S_OK);
        CheckAutoArrange(pfv, hrArranged, __LINE__);
        ok_hex(pfv->SetCurrentViewMode(FVM_ICON), S_OK);
        CheckAutoArrange(pfv, hrArranged, __LINE__);

        ok_hex(pfv->SetCurrentFolderFlags(FWF_AUTOARRANGE, FWF_AUTOARRANGE), S_OK);
        CheckAutoArrange(pfv, S_OK, __LINE__);
        ok_hex(pfv->SetCurrentFolderFlags(FWF_AUTOARRANGE, 0), S_OK);
        CheckAutoArrange(pfv, S_FALSE, __LINE__);
    }

    psv->UIActivate(SVUIA_DEACTIVATE);
    psv->DestroyViewWindow();
}

static void MoveItem(IFolderView2 *pfv, PCUITEMID_CHILD pidl, POINT target)
{
    POINT pt = { -1, -1 };
    ok_hex(pfv->SelectAndPositionItems(1, &pidl, &target, SVSI_POSITIONITEM), S_OK);
    ok_hex(pfv->GetItemPosition(pidl, &pt), S_OK);
    ok(pt.x == target.x && pt.y == target.y, "The moved item is at (%ld,%ld) instead of (%ld,%ld)\n",
       pt.x, pt.y, target.x, target.y);
}

enum REFRESH_STEP
{
    MoveWhileFilling,
    ReadWhileFilling,
    MoveWhenListed,
    MoveBeforeListed,
    AddWhileFilling
};

/* Passes a folder through, and stops its enumeration after some items until the test has done its step */
class CSteppedFolder :
    public IShellFolder2,
    public IShellFolderViewCB
{
public:
    CComPtr<IShellFolder2> m_psf;
    CComHeapPtr<ITEMID_CHILD> m_Item;
    IFolderView2 *m_pfv;
    HANDLE m_Paused, m_Resume;
    REFRESH_STEP m_Step;
    POINT m_Target;
    int m_Total;
    BOOL m_Armed, m_Done, m_Skipped;
    LONG m_Escaped, m_Listed;

    CSteppedFolder() :
        m_pfv(NULL), m_Paused(CreateEventW(NULL, FALSE, FALSE, NULL)), m_Resume(CreateEventW(NULL, FALSE, FALSE, NULL)),
        m_Step(MoveWhileFilling), m_Total(0), m_Armed(FALSE), m_Done(FALSE), m_Skipped(FALSE), m_Escaped(0),
        m_Listed(0), m_PauseAfter(0),
        m_Thread(GetCurrentThreadId()), m_OtherThread(FALSE), m_Refs(1)
    {
        m_Target.x = m_Target.y = 0;
    }

    void Arm(IFolderView2 *pfv, REFRESH_STEP step, POINT target)
    {
        m_pfv = pfv;
        m_Step = step;
        m_Target = target;
        m_Armed = TRUE;
        if (step != MoveWhenListed)
            InterlockedExchange(&m_PauseAfter, m_Total / 2);
    }

    void Disarm()
    {
        InterlockedExchange(&m_PauseAfter, 0);
        m_Armed = FALSE;
        m_pfv = NULL;
        SetEvent(m_Resume);
    }

    void RunStep()
    {
        const BOOL listed = m_Step != MoveBeforeListed && m_Step != AddWhileFilling;
        int count = -1;
        POINT pt = { -1, -1 };

        m_Armed = FALSE;
        if (m_Step != MoveWhenListed)
        {
            ok_hex(m_pfv->ItemCount(SVGIO_ALLVIEW, &count), S_OK);
            if (count == 0 && m_OtherThread)
            {
                skip("This view lists its items only when it has all of them\n");
                m_Skipped = TRUE;
                return;
            }
            ok(count > 0 && count < m_Total, "The view lists %d of %d items in the middle of the refresh\n", count, m_Total);
            if (count <= 0 || count >= m_Total)
                return;
        }
        if (SUCCEEDED(m_pfv->GetItemPosition(m_Item, &pt)) != listed)
        {
            ok(0, "Step %d: the item is %s\n", m_Step, listed ? "not listed yet" : "already listed");
            return;
        }
        m_Done = TRUE;
        switch (m_Step)
        {
            case ReadWhileFilling:
                CheckPosition(pt);
                break;
            case MoveBeforeListed:
            {
                PCUITEMID_CHILD pidl = m_Item;
                ok_hex(m_pfv->SelectAndPositionItems(1, &pidl, &m_Target, SVSI_POSITIONITEM), S_OK);
                break;
            }
            case AddWhileFilling:
            {
                CComPtr<IShellFolderView> view;
                UINT index = ~0u;
                ok_hex(m_pfv->QueryInterface(IID_PPV_ARG(IShellFolderView, &view)), S_OK);
                if (!view)
                    break;
                ok_hex(view->AddObject(m_Item, &index), S_OK);
                ok_hex(m_pfv->GetItemPosition(m_Item, &pt), S_OK);
                CheckPosition(pt);
                break;
            }
            default:
                MoveItem(m_pfv, m_Item, m_Target);
                break;
        }
    }

    void CheckPosition(POINT pt)
    {
        ok(pt.x == m_Target.x && pt.y == m_Target.y,
           "Step %d: while the view refills the item is at (%ld,%ld) instead of (%ld,%ld)\n",
           m_Step, pt.x, pt.y, m_Target.x, m_Target.y);
    }

    void BeforeItem(UINT index)
    {
        if (!index || InterlockedCompareExchange(&m_PauseAfter, 0, index) != (LONG)index)
            return;
        m_OtherThread = GetCurrentThreadId() != m_Thread;
        if (!m_OtherThread)
        {
            RunStep();
            return;
        }
        SetEvent(m_Paused);
        if (WaitForSingleObject(m_Resume, WAIT_MS) != WAIT_OBJECT_0)
            InterlockedExchange(&m_Escaped, 1);
    }

    /* Dispatches messages until the view lists all items and an armed step is done */
    BOOL WaitForItems(IFolderView2 *pfv)
    {
        const DWORD start = GetTickCount();
        DWORD elapsed, wait;
        int count = -1;
        MSG msg;

        for (;;)
        {
            elapsed = GetTickCount() - start;
            if (elapsed >= WAIT_MS)
                break;
            if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
                continue;
            }
            count = -1;
            if (FAILED(pfv->ItemCount(SVGIO_ALLVIEW, &count)))
                break;
            if (!m_Armed && count >= m_Total)
            {
                ok(!m_Escaped, "The refresh went on before the step of the test was done\n");
                return !m_Escaped;
            }
            wait = MsgWaitForMultipleObjects(1, &m_Paused, FALSE, WAIT_MS - elapsed, QS_ALLINPUT);
            if (wait == WAIT_OBJECT_0)
            {
                RunStep();
                ok(SetEvent(m_Resume), "The refresh could not go on: %lu\n", GetLastError());
            }
            else if (wait != WAIT_OBJECT_0 + 1)
            {
                break;
            }
        }
        ok(0, "The view lists %d of %d items, and the step of the test is %s\n",
           count, m_Total, m_Armed ? "missing" : "done");
        return FALSE;
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IShellFolder || riid == IID_IShellFolder2)
            *ppv = static_cast<IShellFolder2 *>(this);
        else if (riid == IID_IShellFolderViewCB)
            *ppv = static_cast<IShellFolderViewCB *>(this);
        else
            return m_psf->QueryInterface(riid, ppv);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        const LONG refs = InterlockedDecrement(&m_Refs);
        if (!refs)
            delete this;
        return refs;
    }

    STDMETHODIMP ParseDisplayName(HWND hwnd, LPBC pbc, LPOLESTR name, ULONG *eaten, PIDLIST_RELATIVE *ppidl,
                                  ULONG *attributes) override
    {
        return m_psf->ParseDisplayName(hwnd, pbc, name, eaten, ppidl, attributes);
    }
    STDMETHODIMP EnumObjects(HWND hwnd, DWORD flags, LPENUMIDLIST *ppenum) override;
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE pidl, LPBC pbc, REFIID riid, LPVOID *ppv) override
    {
        return m_psf->BindToObject(pidl, pbc, riid, ppv);
    }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE pidl, LPBC pbc, REFIID riid, LPVOID *ppv) override
    {
        return m_psf->BindToStorage(pidl, pbc, riid, ppv);
    }
    STDMETHODIMP CompareIDs(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2) override
    {
        return m_psf->CompareIDs(lParam, pidl1, pidl2);
    }
    STDMETHODIMP CreateViewObject(HWND hwnd, REFIID riid, LPVOID *ppv) override
    {
        return m_psf->CreateViewObject(hwnd, riid, ppv);
    }
    STDMETHODIMP GetAttributesOf(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, SFGAOF *attributes) override
    {
        return m_psf->GetAttributesOf(cidl, apidl, attributes);
    }
    STDMETHODIMP GetUIObjectOf(HWND hwnd, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, REFIID riid, UINT *reserved,
                               LPVOID *ppv) override
    {
        return m_psf->GetUIObjectOf(hwnd, cidl, apidl, riid, reserved, ppv);
    }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD pidl, SHGDNF flags, STRRET *name) override
    {
        return m_psf->GetDisplayNameOf(pidl, flags, name);
    }
    STDMETHODIMP SetNameOf(HWND hwnd, PCUITEMID_CHILD pidl, LPCOLESTR name, SHGDNF flags, PITEMID_CHILD *ppidl) override
    {
        return m_psf->SetNameOf(hwnd, pidl, name, flags, ppidl);
    }
    STDMETHODIMP GetDefaultSearchGUID(GUID *guid) override { return m_psf->GetDefaultSearchGUID(guid); }
    STDMETHODIMP EnumSearches(IEnumExtraSearch **ppenum) override { return m_psf->EnumSearches(ppenum); }
    STDMETHODIMP GetDefaultColumn(DWORD reserved, ULONG *sort, ULONG *display) override
    {
        return m_psf->GetDefaultColumn(reserved, sort, display);
    }
    STDMETHODIMP GetDefaultColumnState(UINT column, SHCOLSTATEF *state) override
    {
        return m_psf->GetDefaultColumnState(column, state);
    }
    STDMETHODIMP GetDetailsEx(PCUITEMID_CHILD pidl, const SHCOLUMNID *id, VARIANT *value) override
    {
        return m_psf->GetDetailsEx(pidl, id, value);
    }
    STDMETHODIMP GetDetailsOf(PCUITEMID_CHILD pidl, UINT column, SHELLDETAILS *details) override
    {
        return m_psf->GetDetailsOf(pidl, column, details);
    }
    STDMETHODIMP MapColumnToSCID(UINT column, SHCOLUMNID *id) override { return m_psf->MapColumnToSCID(column, id); }

    STDMETHODIMP MessageSFVCB(UINT uMsg, WPARAM wParam, LPARAM lParam) override
    {
        if (uMsg != SFVM_LISTREFRESHED || wParam || !m_Armed || m_Step != MoveWhenListed)
            return E_NOTIMPL;
        RunStep();
        return S_OK;
    }

protected:
    LONG m_PauseAfter;
    DWORD m_Thread;
    BOOL m_OtherThread;
    LONG m_Refs;

    virtual ~CSteppedFolder()
    {
        CloseHandle(m_Paused);
        CloseHandle(m_Resume);
    }
};

class CSteppedEnum :
    public IEnumIDList
{
public:
    CSteppedEnum(CSteppedFolder *folder, IEnumIDList *inner) : m_Folder(folder), m_Inner(inner), m_Index(0), m_Refs(1) {}

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid != IID_IUnknown && riid != IID_IEnumIDList)
        {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        *ppv = static_cast<IEnumIDList *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&m_Refs); }
    STDMETHODIMP_(ULONG) Release() override
    {
        const LONG refs = InterlockedDecrement(&m_Refs);
        if (!refs)
            delete this;
        return refs;
    }
    STDMETHODIMP Next(ULONG celt, PITEMID_CHILD *rgelt, ULONG *fetched) override
    {
        HRESULT hr = S_OK;
        ULONG count = 0;

        while (count < celt)
        {
            m_Folder->BeforeItem(m_Index);
            hr = m_Inner->Next(1, &rgelt[count], NULL);
            if (hr != S_OK)
                break;
            ++m_Index;
            ++count;
        }
        if (fetched)
            *fetched = count;
        return hr;
    }
    STDMETHODIMP Skip(ULONG celt) override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override
    {
        m_Index = 0;
        return m_Inner->Reset();
    }
    STDMETHODIMP Clone(IEnumIDList **ppenum) override { return E_NOTIMPL; }

protected:
    CComPtr<CSteppedFolder> m_Folder;
    CComPtr<IEnumIDList> m_Inner;
    UINT m_Index;
    LONG m_Refs;

    virtual ~CSteppedEnum() {}
};

STDMETHODIMP CSteppedFolder::EnumObjects(HWND hwnd, DWORD flags, LPENUMIDLIST *ppenum)
{
    CComPtr<IEnumIDList> inner;
    HRESULT hr = m_psf->EnumObjects(hwnd, flags, &inner);

    InterlockedExchange(&m_Listed, 1);
    *ppenum = NULL;
    if (hr != S_OK)
        return hr;
    *ppenum = new CSteppedEnum(this, inner);
    return S_OK;
}

static BOOL MoveAllItemsOffTheGrid(IFolderView2 *pfv, int total)
{
    for (int i = 0; i < total; ++i)
    {
        CComHeapPtr<ITEMID_CHILD> pidl;
        POINT pt = { 0, 0 };
        if (pfv->Item(i, &pidl) != S_OK || pfv->GetItemPosition(pidl, &pt) != S_OK)
        {
            ok(0, "Item %d could not be read\n", i);
            return FALSE;
        }
        pt.x += 13 + i;
        pt.y += 7;
        MoveItem(pfv, pidl, pt);
    }
    return TRUE;
}

static void CheckRefresh(IShellView *psv, IFolderView2 *pfv, CSteppedFolder *folder, REFRESH_STEP step)
{
    POINT spacing = { 0, 0 }, target = { 0, 0 }, pt = { -1, -1 };
    int count = -1;

    if (!folder->WaitForItems(pfv))
        return;
    if (!folder->m_Listed && step != MoveWhileFilling)
    {
        skip("Step %d: this view doesn't list its items through the folder it was given, so the refresh can't be stopped\n", step);
        return;
    }
    ok_hex(pfv->Item(step == MoveBeforeListed || step == AddWhileFilling ? folder->m_Total - 1 : 0, &folder->m_Item), S_OK);
    if (!folder->m_Item)
        return;
    if (step == ReadWhileFilling || step == AddWhileFilling)
    {
        if (!MoveAllItemsOffTheGrid(pfv, folder->m_Total))
            return;
        ok_hex(pfv->GetItemPosition(folder->m_Item, &target), S_OK);
    }
    else
    {
        if (FAILED(pfv->GetSpacing(&spacing)) || spacing.x <= 0 || spacing.y <= 0)
            spacing.x = spacing.y = 100;
        target.x = spacing.x * 5 / 2;
        target.y = spacing.y * 3 / 2;
    }

    if (folder->m_Listed)
        folder->Arm(pfv, step, target);
    ok_hex(psv->Refresh(), S_OK);
    if (!folder->WaitForItems(pfv) || folder->m_Skipped)
        return;
    if (!folder->m_Listed)
        MoveItem(pfv, folder->m_Item, target);
    else if (!folder->m_Done)
        return;
    ok_hex(pfv->ItemCount(SVGIO_ALLVIEW, &count), S_OK);
    ok_int(count, folder->m_Total);
    ok_hex(pfv->GetItemPosition(folder->m_Item, &pt), S_OK);
    ok(pt.x == target.x && pt.y == target.y, "Step %d: after the refresh the item is at (%ld,%ld) instead of (%ld,%ld)\n",
       step, pt.x, pt.y, target.x, target.y);
}

static void TestRefresh(IShellFolder *psf, int total, REFRESH_STEP step)
{
    CComPtr<CSteppedFolder> folder;
    CComPtr<IShellView> psv;
    CComPtr<IFolderView2> pfv;

    folder.Attach(new CSteppedFolder());
    folder->m_Total = total;
    ok(folder->m_Paused && folder->m_Resume, "The events could not be created: %lu\n", GetLastError());
    ok_hex(psf->QueryInterface(IID_PPV_ARG(IShellFolder2, &folder->m_psf)), S_OK);
    if (!folder->m_Paused || !folder->m_Resume || !folder->m_psf)
        return;

    SFV_CREATE sfvc = { sizeof(sfvc), folder, NULL, folder };
    ok_hex(SHCreateShellFolderView(&sfvc, &psv), S_OK);
    if (!psv)
        return;

    CIconPositionsBrowser browser;
    FOLDERSETTINGS fs = { FVM_ICON, 0 };
    RECT rc = { 0, 0, 400, 300 };
    HWND hwndView = NULL;
    HRESULT hr = psv->CreateViewWindow(NULL, &fs, &browser, &rc, &hwndView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    ok_hex(psv->QueryInterface(IID_PPV_ARG(IFolderView2, &pfv)), S_OK);
    if (pfv)
        CheckRefresh(psv, pfv, folder, step);
    folder->Disarm();

    psv->UIActivate(SVUIA_DEACTIVATE);
    psv->DestroyViewWindow();
}

static HRESULT ViewFromDispatch(IDispatch *pDispatch, IFolderView2 **ppfv)
{
    CComPtr<IShellBrowser> pBrowser;
    HRESULT hr = IUnknown_QueryService(pDispatch, SID_STopLevelBrowser, IID_PPV_ARG(IShellBrowser, &pBrowser));
    if (FAILED(hr))
        return hr;

    CComPtr<IShellView> pView;
    hr = pBrowser->QueryActiveShellView(&pView);
    if (FAILED(hr))
        return hr;

    return pView->QueryInterface(IID_PPV_ARG(IFolderView2, ppfv));
}

static IFileDialog *s_pFileDialog;
static DWORD s_dwFileDialogStart;
static BOOL s_bFileDialogChecked;

static void CALLBACK FileDialogTimer(HWND hwnd, UINT uMsg, UINT_PTR idEvent, DWORD dwTime)
{
    CComPtr<IServiceProvider> psp;
    CComPtr<IFolderView2> pfv;
    int count = 0;
    if (FAILED(s_pFileDialog->QueryInterface(IID_PPV_ARG(IServiceProvider, &psp))) ||
        FAILED(psp->QueryService(SID_SFolderView, IID_PPV_ARG(IFolderView2, &pfv))) ||
        FAILED(pfv->ItemCount(SVGIO_ALLVIEW, &count)) || count < 3)
    {
        if (GetTickCount() - s_dwFileDialogStart < WAIT_MS)
            return;
        KillTimer(NULL, idEvent);
        s_pFileDialog->Close(S_OK);
        return;
    }

    KillTimer(NULL, idEvent);
    s_bFileDialogChecked = TRUE;
    CheckAutoArrange(pfv, S_OK, __LINE__);
    ok_hex(pfv->SetCurrentViewMode(FVM_ICON), S_OK);
    CheckAutoArrange(pfv, S_OK, __LINE__);
    s_pFileDialog->Close(S_OK);
}

static void TestFileDialog(PCIDLIST_ABSOLUTE pidlFolder)
{
    CComPtr<IFileDialog> pfd;
    CComPtr<IShellItem> psi;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IFileDialog, &pfd));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHCreateItemFromIDList(pidlFolder, IID_PPV_ARG(IShellItem, &psi));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ok_hex(pfd->SetFolder(psi), S_OK);

    s_pFileDialog = pfd;
    s_dwFileDialogStart = GetTickCount();
    s_bFileDialogChecked = FALSE;
    UINT_PTR idTimer = SetTimer(NULL, 0, 100, FileDialogTimer);
    ok(idTimer != 0, "SetTimer failed (%lu)\n", GetLastError());
    if (idTimer)
        pfd->Show(NULL);
    ok(s_bFileDialogChecked, "The file dialog view did not show the test folder\n");
    s_pFileDialog = NULL;
}

static void TestFolderViews(void)
{
    WCHAR szTemp[MAX_PATH], szDir[MAX_PATH], szFiles[40][MAX_PATH];
    const DWORD cch = GetTempPathW(_countof(szTemp), szTemp);
    BOOL created = cch && cch < _countof(szTemp) && GetTempFileNameW(szTemp, L"icp", 0, szDir) && DeleteFileW(szDir) &&
                   CreateDirectoryW(szDir, NULL);
    ok(created, "The test folder could not be created (%lu)\n", GetLastError());
    if (!created)
        return;

    UINT files = 0;
    while (files < _countof(szFiles))
    {
        WCHAR szName[32];
        StringCchPrintfW(szName, _countof(szName), L"item%02u.txt", files);
        if (!CreateTestFile(szDir, szName, szFiles[files], _countof(szFiles[files])))
        {
            ok(0, "%ls could not be created (%lu)\n", szName, GetLastError());
            created = FALSE;
            break;
        }
        ++files;
    }

    CComPtr<IShellFolder> pDesktop;
    CComHeapPtr<ITEMIDLIST> pidl;
    CComPtr<IShellFolder> psf;
    HRESULT hr = created ? SHGetDesktopFolder(&pDesktop) : E_ABORT;
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(szDir, NULL, &pidl, 0, NULL);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = pDesktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &psf));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestHostedView(psf, 0);
        TestHostedView(psf, FWF_AUTOARRANGE);
        TestRefresh(psf, _countof(szFiles), MoveWhileFilling);
        TestRefresh(psf, _countof(szFiles), ReadWhileFilling);
        TestRefresh(psf, _countof(szFiles), MoveWhenListed);
        TestRefresh(psf, _countof(szFiles), MoveBeforeListed);
        TestRefresh(psf, _countof(szFiles), AddWhileFilling);
        TestFileDialog(pidl);
    }

    while (files)
        DeleteTestFile(szFiles[--files]);
    ok(RemoveDirectoryW(szDir), "The test folder could not be removed (%lu)\n", GetLastError());
}

static BOOL FindViewItem(IFolderView *pfv, IShellFolder *psf, LPCWSTR pszName, PITEMID_CHILD *ppidl, BOOL *valid = NULL)
{
    if (valid)
        *valid = FALSE;
    *ppidl = NULL;
    int count = 0;
    if (FAILED(pfv->ItemCount(SVGIO_ALLVIEW, &count)))
        return FALSE;

    for (int i = 0; i < count; ++i)
    {
        PITEMID_CHILD pidl = NULL;
        if (FAILED(pfv->Item(i, &pidl)) || !pidl)
        {
            CoTaskMemFree(pidl);
            if (valid)
                return FALSE;
            continue;
        }
        STRRET sr;
        WCHAR szName[MAX_PATH];
        HRESULT hr = psf->GetDisplayNameOf(pidl, SHGDN_INFOLDER | SHGDN_FORPARSING, &sr);
        if (SUCCEEDED(hr))
            hr = StrRetToBufW(&sr, pidl, szName, _countof(szName));
        if (FAILED(hr) && valid)
        {
            CoTaskMemFree(pidl);
            return FALSE;
        }
        if (SUCCEEDED(hr) && !lstrcmpiW(szName, pszName))
        {
            *ppidl = pidl;
            if (valid)
                *valid = TRUE;
            return TRUE;
        }
        CoTaskMemFree(pidl);
    }
    if (valid)
        *valid = TRUE;
    return FALSE;
}

static void TestDesktop(void)
{
    CComPtr<IShellWindows> pShellWindows;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER,
                                  IID_PPV_ARG(IShellWindows, &pShellWindows));
    if (FAILED(hr))
    {
        skip("No shell windows (0x%lx)\n", hr);
        return;
    }

    VARIANT vLocation, vRoot;
    V_VT(&vLocation) = VT_I4;
    V_I4(&vLocation) = CSIDL_DESKTOP;
    VariantInit(&vRoot);
    long hwnd = 0;
    CComPtr<IDispatch> pDispatch;
    CComPtr<IFolderView2> pfv;
    hr = pShellWindows->FindWindowSW(&vLocation, &vRoot, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &pDispatch);
    if (hr == S_OK && pDispatch)
        hr = ViewFromDispatch(pDispatch, &pfv);
    if (hr != S_OK || !pfv)
    {
        skip("No desktop folder view (0x%lx)\n", hr);
        return;
    }

    DWORD flags = 0;
    ok_hex(pfv->GetAutoArrange(), S_FALSE);
    ok_hex(pfv->GetCurrentFolderFlags(&flags), S_OK);
    ok(flags & FWF_DESKTOP, "Desktop folder flags 0x%lx lack FWF_DESKTOP\n", flags);
    ok(flags & FWF_SNAPTOGRID, "Desktop folder flags 0x%lx lack FWF_SNAPTOGRID\n", flags);
    ok(!(flags & FWF_AUTOARRANGE), "Desktop folder flags 0x%lx have FWF_AUTOARRANGE\n", flags);
    ok(!(flags & FWF_NOSCROLL), "Desktop folder flags 0x%lx have FWF_NOSCROLL\n", flags);

    CComPtr<IShellView> psv;
    CComPtr<IShellFolder> psf;
    WCHAR szDir[MAX_PATH], szPath[MAX_PATH];
    ok_hex(pfv->QueryInterface(IID_PPV_ARG(IShellView, &psv)), S_OK);
    ok_hex(SHGetDesktopFolder(&psf), S_OK);
    if (!psv || !psf || FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, szDir)))
        return;
    if (!CreateTestFile(szDir, DESKTOP_ITEM, szPath, _countof(szPath)))
    {
        ok(FALSE, "Creating %S on the desktop failed (%lu)\n", DESKTOP_ITEM, GetLastError());
        return;
    }

    ok_hex(psv->Refresh(), S_OK);
    CComHeapPtr<ITEMID_CHILD> pidl;
    for (DWORD start = GetTickCount(); !pidl && GetTickCount() - start < WAIT_MS; Sleep(100))
        FindViewItem(pfv, psf, DESKTOP_ITEM, &pidl);
    ok(pidl != NULL, "%S did not appear on the desktop\n", DESKTOP_ITEM);
    if (pidl)
    {
        POINT spacing = { 0, 0 };
        if (FAILED(pfv->GetSpacing(&spacing)) || spacing.x <= 0 || spacing.y <= 0)
            spacing.x = spacing.y = 100;

        POINT target = { spacing.x * 4, spacing.y }, pt = { -1, -1 };
        PCUITEMID_CHILD apidl[1] = { pidl };
        ok_hex(pfv->SelectAndPositionItems(1, apidl, &target, SVSI_POSITIONITEM), S_OK);
        ok_hex(pfv->GetItemPosition(pidl, &pt), S_OK);
        ok(pt.x == target.x && pt.y == target.y, "%S is at (%ld,%ld) instead of (%ld,%ld)\n",
           DESKTOP_ITEM, pt.x, pt.y, target.x, target.y);
        ok_hex(pfv->GetAutoArrange(), S_FALSE);

        HWND hwndProgman = FindWindowW(L"Progman", NULL);
        HWND hwndView = hwndProgman ? FindWindowExW(hwndProgman, NULL, L"SHELLDLL_DefView", NULL) : NULL;
        HWND hwndList = hwndView ? FindWindowExW(hwndView, NULL, WC_LISTVIEWW, NULL) : NULL;
        ok(hwndList != NULL, "No desktop list view\n");
        if (hwndList)
        {
            LONG style = GetWindowLongW(hwndList, GWL_STYLE);
            ok(style & LVS_NOSCROLL, "Desktop list view style 0x%lx lacks LVS_NOSCROLL\n", style);

            RECT rcClient;
            GetClientRect(hwndList, &rcClient);
            POINT outside = { rcClient.right + spacing.x * 2, rcClient.bottom + spacing.y * 2 };
            ok_hex(pfv->SelectAndPositionItems(1, apidl, &outside, SVSI_POSITIONITEM), S_OK);
            UpdateWindow(hwndList);
            pt.x = pt.y = -1;
            pfv->GetItemPosition(pidl, &pt);
            trace("%S put at (%ld,%ld) is at (%ld,%ld)\n", DESKTOP_ITEM, outside.x, outside.y, pt.x, pt.y);
            style = GetWindowLongW(hwndList, GWL_STYLE);
            ok(!(style & (WS_HSCROLL | WS_VSCROLL)),
               "Desktop list view style 0x%lx has scroll bars with %S put at (%ld,%ld) outside %s\n",
               style, DESKTOP_ITEM, outside.x, outside.y, wine_dbgstr_rect(&rcClient));
        }
    }

    DeleteTestFile(szPath);
}

static BOOL CALLBACK FindSecondaryMonitor(HMONITOR hMonitor, HDC hdc, LPRECT prc, LPARAM lParam)
{
    MONITORINFO info = { sizeof(info) };
    if (GetMonitorInfoW(hMonitor, &info) && !(info.dwFlags & MONITORINFOF_PRIMARY))
    {
        *(HMONITOR *)lParam = hMonitor;
        return FALSE;
    }
    return TRUE;
}

typedef struct _DESKTOP_AREAS
{
    HWND hwndList;
    RECT rcAreas[LV_MAX_WORKAREAS];
    UINT nAreas;
} DESKTOP_AREAS;

static BOOL ReadDesktopWorkAreas(DESKTOP_AREAS *pAreas)
{
    struct
    {
        UINT nAreas;
        RECT rcAreas[LV_MAX_WORKAREAS];
    } remote = {};
    DWORD dwProcessId = 0;
    BOOL bRead = FALSE;

    GetWindowThreadProcessId(pAreas->hwndList, &dwProcessId);
    HANDLE hProcess = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, dwProcessId);
    if (!hProcess)
        return FALSE;
    BYTE *pRemote = (BYTE *)VirtualAllocEx(hProcess, NULL, sizeof(remote), MEM_COMMIT, PAGE_READWRITE);
    if (pRemote)
    {
        SendMessageW(pAreas->hwndList, LVM_GETNUMBEROFWORKAREAS, 0, (LPARAM)pRemote);
        SendMessageW(pAreas->hwndList, LVM_GETWORKAREAS, LV_MAX_WORKAREAS, (LPARAM)(pRemote + FIELD_OFFSET(decltype(remote), rcAreas)));
        bRead = ReadProcessMemory(hProcess, pRemote, &remote, sizeof(remote), NULL);
        VirtualFreeEx(hProcess, pRemote, 0, MEM_RELEASE);
    }
    CloseHandle(hProcess);
    if (!bRead)
        return FALSE;
    pAreas->nAreas = min(remote.nAreas, (UINT)LV_MAX_WORKAREAS);
    CopyMemory(pAreas->rcAreas, remote.rcAreas, sizeof(pAreas->rcAreas));
    return TRUE;
}

static BOOL CALLBACK CheckMonitorWorkArea(HMONITOR hMonitor, HDC hdc, LPRECT prc, LPARAM lParam)
{
    const DESKTOP_AREAS *pAreas = (const DESKTOP_AREAS *)lParam;
    MONITORINFO info = { sizeof(info) };
    BOOL bFound = FALSE;

    if (!GetMonitorInfoW(hMonitor, &info))
        return TRUE;
    MapWindowPoints(NULL, pAreas->hwndList, (POINT *)&info.rcWork, 2);
    for (UINT i = 0; i < pAreas->nAreas && !bFound; ++i)
        bFound = EqualRect(&pAreas->rcAreas[i], &info.rcWork);
    ok(bFound, "The desktop has no work area %s for monitor %p\n", wine_dbgstr_rect(&info.rcWork), hMonitor);
    return TRUE;
}

static void TestDesktopDisplays(void)
{
    if (GetSystemMetrics(SM_CMONITORS) < 2)
    {
        skip("The desktop has one display\n");
        return;
    }

    HWND hwndProgman = FindWindowW(L"Progman", NULL);
    HWND hwndView = hwndProgman ? FindWindowExW(hwndProgman, NULL, L"SHELLDLL_DefView", NULL) : NULL;
    HWND hwndList = hwndView ? FindWindowExW(hwndView, NULL, WC_LISTVIEWW, NULL) : NULL;
    if (!hwndList)
    {
        skip("No desktop list view\n");
        return;
    }

    RECT rcDesktop, rcVirtual;
    SetRect(&rcVirtual, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
            GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
            GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    GetWindowRect(hwndProgman, &rcDesktop);
    ok(EqualRect(&rcDesktop, &rcVirtual), "The desktop window is %s, the displays cover %s\n",
       wine_dbgstr_rect(&rcDesktop), wine_dbgstr_rect(&rcVirtual));
    GetWindowRect(hwndList, &rcDesktop);
    ok(EqualRect(&rcDesktop, &rcVirtual), "The desktop list view is %s, the displays cover %s\n",
       wine_dbgstr_rect(&rcDesktop), wine_dbgstr_rect(&rcVirtual));

    DESKTOP_AREAS areas = {};
    areas.hwndList = hwndList;
    ok(ReadDesktopWorkAreas(&areas), "Cannot read the desktop work areas (%lu)\n", GetLastError());
    ok_int(areas.nAreas, GetSystemMetrics(SM_CMONITORS));
    EnumDisplayMonitors(NULL, NULL, CheckMonitorWorkArea, (LPARAM)&areas);

    HMONITOR hSecondary = NULL;
    MONITORINFO info = { sizeof(info) };
    EnumDisplayMonitors(NULL, NULL, FindSecondaryMonitor, (LPARAM)&hSecondary);
    if (!hSecondary || !GetMonitorInfoW(hSecondary, &info))
        return;

    CComPtr<IShellWindows> pShellWindows;
    VARIANT vLocation, vRoot;
    long hwnd = 0;
    CComPtr<IDispatch> pDispatch;
    CComPtr<IFolderView2> pfv;
    CComPtr<IShellFolder> psf;
    V_VT(&vLocation) = VT_I4;
    V_I4(&vLocation) = CSIDL_DESKTOP;
    VariantInit(&vRoot);
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, IID_PPV_ARG(IShellWindows, &pShellWindows));
    if (SUCCEEDED(hr))
        hr = pShellWindows->FindWindowSW(&vLocation, &vRoot, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &pDispatch);
    if (hr == S_OK && pDispatch)
        hr = ViewFromDispatch(pDispatch, &pfv);
    if (hr == S_OK && pfv)
        hr = SHGetDesktopFolder(&psf);
    if (hr != S_OK || !pfv || !psf)
    {
        skip("No desktop folder view (0x%lx)\n", hr);
        return;
    }

    WCHAR szDir[MAX_PATH], szPath[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, szDir)) ||
        !CreateTestFile(szDir, DESKTOP_ITEM, szPath, _countof(szPath)))
    {
        ok(FALSE, "Creating %S on the desktop failed (%lu)\n", DESKTOP_ITEM, GetLastError());
        return;
    }
    CComPtr<IShellView> psv;
    if (SUCCEEDED(pfv->QueryInterface(IID_PPV_ARG(IShellView, &psv))))
        psv->Refresh();
    CComHeapPtr<ITEMID_CHILD> pidl;
    for (DWORD start = GetTickCount(); !pidl && GetTickCount() - start < WAIT_MS; Sleep(100))
        FindViewItem(pfv, psf, DESKTOP_ITEM, &pidl);
    ok(pidl != NULL, "%S did not appear on the desktop\n", DESKTOP_ITEM);
    if (pidl)
    {
        POINT spacing = { 0, 0 };
        if (FAILED(pfv->GetSpacing(&spacing)) || spacing.x <= 0 || spacing.y <= 0)
            spacing.x = spacing.y = 100;
        RECT rcWork = info.rcWork;
        MapWindowPoints(NULL, hwndList, (POINT *)&rcWork, 2);
        POINT target = { rcWork.left + spacing.x * 2, rcWork.top + spacing.y }, pt = { -1, -1 };
        PCUITEMID_CHILD apidl[1] = { pidl };
        ok_hex(pfv->SelectAndPositionItems(1, apidl, &target, SVSI_POSITIONITEM), S_OK);
        ok_hex(pfv->GetItemPosition(pidl, &pt), S_OK);
        MapWindowPoints(hwndList, NULL, &pt, 1);
        RECT rcList;
        GetWindowRect(hwndList, &rcList);
        ok(MonitorFromPoint(pt, MONITOR_DEFAULTTONULL) == hSecondary && PtInRect(&rcList, pt),
           "%S was put on the secondary display at %s and is at (%ld,%ld) for a desktop list view at %s\n",
           DESKTOP_ITEM, wine_dbgstr_point(&target), pt.x, pt.y, wine_dbgstr_rect(&rcList));
    }
    DeleteTestFile(szPath);
}

static BOOL WaitDesktopRename(IFolderView *view, IShellFolder *desktop, LPCWSTR oldName,
                              LPCWSTR newName, BOOL wantOld, BOOL wantNew)
{
    BOOL oldFound = FALSE, newFound = FALSE, validOld = FALSE, validNew = FALSE;
    DWORD start = GetTickCount();
    do
    {
        CComHeapPtr<ITEMID_CHILD> oldPidl, newPidl;
        oldFound = FindViewItem(view, desktop, oldName, &oldPidl, &validOld);
        newFound = FindViewItem(view, desktop, newName, &newPidl, &validNew);
        if (validOld && validNew && oldFound == wantOld && newFound == wantNew)
            return TRUE;
        Sleep(100);
    } while (GetTickCount() - start < WAIT_MS);
    trace("Desktop view old=%d new=%d valid=%d/%d, expected=%d/%d\n",
          oldFound, newFound, validOld, validNew, wantOld, wantNew);
    return FALSE;
}

static void RemoveOwnedDesktopFile(LPCWSTR path, const BY_HANDLE_FILE_INFORMATION *identity)
{
    HANDLE file = CreateFileW(path, DELETE | FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        DWORD error = GetLastError();
        ok(error == ERROR_FILE_NOT_FOUND, "Cannot open cleanup path: %lu\n", error);
        return;
    }
    BY_HANDLE_FILE_INFORMATION current;
    BOOL got = GetFileInformationByHandle(file, &current);
    DWORD error = got ? ERROR_SUCCESS : GetLastError();
    ok(got, "Cannot identify cleanup path: %lu\n", error);
    BOOL same = got && current.dwVolumeSerialNumber == identity->dwVolumeSerialNumber &&
                current.nFileIndexHigh == identity->nFileIndexHigh && current.nFileIndexLow == identity->nFileIndexLow;
    if (got)
        ok(same, "Cleanup path refers to a different file\n");
    if (same)
    {
        FILE_DISPOSITION_INFO disposition = { TRUE };
        BOOL removed = SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition));
        error = removed ? ERROR_SUCCESS : GetLastError();
        ok(removed, "Cannot remove own test file: %lu\n", error);
    }
    CloseHandle(file);
}

static BOOL OpenOrdinaryDesktop(CComPtr<IFolderView2> &view, CComPtr<IShellFolder> &desktop, WCHAR (&dir)[MAX_PATH])
{
    CComPtr<IShellWindows> windows;
    CComPtr<IDispatch> dispatch;
    HRESULT hr = CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER,
                                  IID_PPV_ARG(IShellWindows, &windows));
    if (FAILED(hr) || !windows)
    {
        skip("No shell windows (0x%lx)\n", hr);
        return FALSE;
    }
    VARIANT location, root;
    V_VT(&location) = VT_I4;
    V_I4(&location) = CSIDL_DESKTOP;
    VariantInit(&root);
    long hwnd = 0;
    hr = windows->FindWindowSW(&location, &root, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &dispatch);
    if (hr == S_OK && dispatch)
        hr = ViewFromDispatch(dispatch, &view);
    if (hr != S_OK || !view || FAILED(SHGetDesktopFolder(&desktop)) || !desktop)
    {
        skip("No desktop folder view (0x%lx)\n", hr);
        return FALSE;
    }

    WCHAR expected[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"USERPROFILE", expected, _countof(expected));
    if (!length || length >= _countof(expected) || FAILED(StringCchCatW(expected, _countof(expected), L"\\Desktop")) ||
        FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, dir)) ||
        lstrcmpiW(expected, dir) || PathIsUNCW(dir) || dir[1] != L':' || dir[2] != L'\\')
    {
        skip("Desktop is not the ordinary local user profile Desktop\n");
        return FALSE;
    }
    WCHAR rootPath[] = {dir[0], L':', L'\\', 0};
    if (GetDriveTypeW(rootPath) != DRIVE_FIXED)
    {
        skip("Desktop is not on a fixed local drive\n");
        return FALSE;
    }
    return TRUE;
}

static void TestDesktopRename(void)
{
    CComPtr<IFolderView2> view;
    CComPtr<IShellFolder> desktop;
    WCHAR dir[MAX_PATH], oldName[80], newName[80], oldPath[MAX_PATH], newPath[MAX_PATH];
    if (!OpenOrdinaryDesktop(view, desktop, dir))
        return;
    GUID id;
    WCHAR guid[40];
    HRESULT hr = CoCreateGuid(&id);
    if (FAILED(hr) || !StringFromGUID2(id, guid, _countof(guid)) ||
        FAILED(StringCchPrintfW(oldName, _countof(oldName), L"rename-%s-old.txt", guid)) ||
        FAILED(StringCchPrintfW(newName, _countof(newName), L"rename-%s-new.txt", guid)) ||
        FAILED(StringCchPrintfW(oldPath, _countof(oldPath), L"%s\\%s", dir, oldName)) ||
        FAILED(StringCchPrintfW(newPath, _countof(newPath), L"%s\\%s", dir, newName)))
    {
        ok(FALSE, "Cannot construct unique desktop paths (0x%lx)\n", hr);
        return;
    }
    trace("Desktop rename %S -> %S\n", oldName, newName);
    DWORD attrs = GetFileAttributesW(newPath);
    if (attrs != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)
    {
        ok(FALSE, "Destination is not absent (%lu, error %lu)\n", attrs, GetLastError());
        return;
    }
    HANDLE file = CreateFileW(oldPath, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        ok(FALSE, "Create old file failed: %lu\n", GetLastError());
        return;
    }
    BY_HANDLE_FILE_INFORMATION identity;
    if (!GetFileInformationByHandle(file, &identity))
    {
        ok(FALSE, "Cannot identify created file: %lu\n", GetLastError());
        FILE_DISPOSITION_INFO disposition = { TRUE };
        BOOL removed = SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition));
        DWORD error = removed ? ERROR_SUCCESS : GetLastError();
        ok(removed, "Cannot remove created file: %lu\n", error);
        CloseHandle(file);
        return;
    }
    CloseHandle(file);
    BOOL observed = WaitDesktopRename(view, desktop, oldName, newName, TRUE, FALSE);
    BOOL renamedVisible = FALSE;
    ok(observed, "Created old file did not appear alone in the live desktop view\n");
    if (observed)
    {
        BOOL moved = MoveFileW(oldPath, newPath);
        DWORD moveError = moved ? ERROR_SUCCESS : GetLastError();
        ok(moved, "MoveFileW failed: %lu\n", moveError);
        if (moved)
        {
            DWORD oldAttrs = GetFileAttributesW(oldPath);
            DWORD oldError = oldAttrs == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
            HANDLE renamed = CreateFileW(newPath, FILE_READ_ATTRIBUTES,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                         NULL, OPEN_EXISTING, 0, NULL);
            DWORD openError = renamed == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
            ok(oldAttrs == INVALID_FILE_ATTRIBUTES && oldError == ERROR_FILE_NOT_FOUND,
               "Old file still exists or check failed: %lu, error %lu\n", oldAttrs, oldError);
            ok(renamed != INVALID_HANDLE_VALUE, "Cannot open renamed file: %lu\n", openError);
            if (renamed != INVALID_HANDLE_VALUE)
            {
                BY_HANDLE_FILE_INFORMATION newIdentity;
                BOOL got = GetFileInformationByHandle(renamed, &newIdentity);
                DWORD error = got ? ERROR_SUCCESS : GetLastError();
                ok(got, "Cannot identify renamed file: %lu\n", error);
                if (got)
                    ok(newIdentity.dwVolumeSerialNumber == identity.dwVolumeSerialNumber &&
                       newIdentity.nFileIndexHigh == identity.nFileIndexHigh &&
                       newIdentity.nFileIndexLow == identity.nFileIndexLow,
                       "Renamed path does not refer to the created file\n");
                CloseHandle(renamed);
            }
            renamedVisible = WaitDesktopRename(view, desktop, oldName, newName, FALSE, TRUE);
            ok(renamedVisible, "Live desktop view did not update the renamed file\n");
        }
    }
    RemoveOwnedDesktopFile(oldPath, &identity);
    RemoveOwnedDesktopFile(newPath, &identity);
    if (renamedVisible)
    {
        attrs = GetFileAttributesW(newPath);
        DWORD error = attrs == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_SUCCESS;
        ok(attrs == INVALID_FILE_ATTRIBUTES && error == ERROR_FILE_NOT_FOUND,
           "Deleted file remains or check failed: %lu, error %lu\n", attrs, error);
        ok(WaitDesktopRename(view, desktop, oldName, newName, FALSE, FALSE),
           "Live desktop view did not remove the deleted file\n");
    }
}

START_TEST(DesktopRename)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestDesktopRename();
        CoUninitialize();
    }
}

static BOOL WaitDesktopFolder(IFolderView *view, IShellFolder *desktop, LPCWSTR name, BOOL visible)
{
    DWORD start = GetTickCount();
    do
    {
        CComHeapPtr<ITEMID_CHILD> pidl;
        BOOL valid;
        BOOL found = FindViewItem(view, desktop, name, &pidl, &valid);
        if (valid && found == visible)
            return TRUE;
        Sleep(100);
    } while (GetTickCount() - start < WAIT_MS);
    return FALSE;
}

static void TestDesktopFolderNotifications(void)
{
    CComPtr<IFolderView2> view;
    CComPtr<IShellFolder> desktop;
    WCHAR path[MAX_PATH], renamedPath[MAX_PATH], dir[MAX_PATH], name[80], renamedName[80], guid[40];
    if (!OpenOrdinaryDesktop(view, desktop, dir))
        return;

    GUID id;
    HRESULT hr = CoCreateGuid(&id);
    BOOL named = SUCCEEDED(hr) && StringFromGUID2(id, guid, _countof(guid)) &&
                 SUCCEEDED(StringCchPrintfW(name, _countof(name), L"notify-%s", guid)) &&
                 SUCCEEDED(StringCchPrintfW(renamedName, _countof(renamedName), L"%s-renamed", name)) &&
                 SUCCEEDED(StringCchPrintfW(path, _countof(path), L"%s\\%s", dir, name)) &&
                 SUCCEEDED(StringCchPrintfW(renamedPath, _countof(renamedPath), L"%s\\%s", dir, renamedName));
    ok(named, "Could not construct a unique Desktop folder path\n");
    if (!named)
        return;

    BOOL created = CreateDirectoryW(path, NULL);
    ok(created, "CreateDirectoryW failed: %lu\n", GetLastError());
    if (!created)
        return;

    HANDLE folder = CreateFileW(path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(folder != INVALID_HANDLE_VALUE, "Could not open the new empty folder: %lu\n", GetLastError());
    if (folder == INVALID_HANDLE_VALUE)
    {
        ok(RemoveDirectoryW(path), "Could not remove the new empty folder: %lu\n", GetLastError());
        return;
    }

    BOOL appeared = WaitDesktopFolder(view, desktop, name, TRUE);
    ok(appeared, "New folder did not appear in the live Desktop view\n");
    BOOL renamed = FALSE;
    if (appeared)
    {
        renamed = MoveFileW(path, renamedPath);
        ok(renamed, "MoveFileW failed to rename the empty folder: %lu\n", GetLastError());
        if (renamed)
        {
            DWORD attributes = GetFileAttributesW(path);
            DWORD error = GetLastError();
            ok(attributes == INVALID_FILE_ATTRIBUTES && error == ERROR_FILE_NOT_FOUND,
               "Old folder path remains on disk or attribute check failed: %lu, error %lu\n", attributes, error);
            ok(WaitDesktopRename(view, desktop, name, renamedName, FALSE, TRUE),
               "Live Desktop view did not show the folder under its new name\n");
        }
    }
    FILE_DISPOSITION_INFO disposition = { TRUE };
    BOOL removed = SetFileInformationByHandle(folder, FileDispositionInfo, &disposition, sizeof(disposition));
    ok(removed, "Could not mark the new folder for deletion: %lu\n", GetLastError());
    CloseHandle(folder);
    if (removed)
    {
        DWORD attributes = GetFileAttributesW(renamed ? renamedPath : path);
        DWORD error = GetLastError();
        ok(attributes == INVALID_FILE_ATTRIBUTES && error == ERROR_FILE_NOT_FOUND,
           "Deleted folder remains on disk or attribute check failed: %lu, error %lu\n", attributes, error);
        ok(WaitDesktopRename(view, desktop, name, renamedName, FALSE, FALSE),
           "Deleted folder remains in the live Desktop view\n");
    }
}

#define BURST_FOLDERS 16
#define BURST_WAIT_MS 10000

static void WaitDesktopFolders(IFolderView *view, IShellFolder *desktop, WCHAR (*names)[80], const BOOL *made,
                               UINT count, BOOL visible, BOOL *seen)
{
    DWORD start = GetTickCount();
    BOOL all;
    do
    {
        all = TRUE;
        for (UINT i = 0; i < count; i++)
        {
            if (!made[i] || seen[i])
                continue;
            CComHeapPtr<ITEMID_CHILD> pidl;
            BOOL valid;
            BOOL found = FindViewItem(view, desktop, names[i], &pidl, &valid);
            if (valid && found == visible)
                seen[i] = TRUE;
            else
                all = FALSE;
        }
        if (!all)
            Sleep(100);
    } while (!all && GetTickCount() - start < BURST_WAIT_MS);
}

static void TestDesktopFolderBurst(void)
{
    CComPtr<IFolderView2> view;
    CComPtr<IShellFolder> desktop;
    WCHAR dirs[2][MAX_PATH], guid[40];
    WCHAR names[2 * BURST_FOLDERS][80], paths[2 * BURST_FOLDERS][MAX_PATH];
    BOOL made[2 * BURST_FOLDERS] = { FALSE }, seen[2 * BURST_FOLDERS] = { FALSE };
    UINT count = BURST_FOLDERS, i;
    GUID id;

    if (!OpenOrdinaryDesktop(view, desktop, dirs[0]))
        return;
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, guid, _countof(guid)))
    {
        ok(FALSE, "Could not construct unique Desktop folder names\n");
        return;
    }
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, dirs[1])))
        count = 2 * BURST_FOLDERS;
    else
        skip("No public Desktop\n");

    for (i = 0; i < count; i++)
    {
        StringCchPrintfW(names[i], _countof(names[i]), L"burst-%s-%u", guid, i);
        StringCchPrintfW(paths[i], _countof(paths[i]), L"%s\\%s", dirs[count > BURST_FOLDERS ? i % 2 : 0], names[i]);
    }
    for (i = 0; i < count; i++)
    {
        made[i] = CreateDirectoryW(paths[i], NULL);
        if (!made[i] && GetLastError() == ERROR_ACCESS_DENIED && count > BURST_FOLDERS && i % 2)
            continue;
        ok(made[i], "CreateDirectoryW(%S) failed: %lu\n", paths[i], GetLastError());
    }

    WaitDesktopFolders(view, desktop, names, made, count, TRUE, seen);
    for (i = 0; i < count; i++)
    {
        if (made[i])
            ok(seen[i], "%S did not appear in the live Desktop view\n", paths[i]);
    }

    ZeroMemory(seen, sizeof(seen));
    for (i = 0; i < count; i++)
    {
        if (made[i])
        {
            made[i] = RemoveDirectoryW(paths[i]);
            ok(made[i], "RemoveDirectoryW(%S) failed: %lu\n", paths[i], GetLastError());
        }
    }
    WaitDesktopFolders(view, desktop, names, made, count, FALSE, seen);
    for (i = 0; i < count; i++)
    {
        if (made[i])
            ok(seen[i], "%S remains in the live Desktop view\n", paths[i]);
    }
}

static void TestDriveNotifications(LPCWSTR dir)
{
    CComPtr<IShellFolder> desktop, folder;
    CComHeapPtr<ITEMIDLIST> pidl;
    ok_hex(SHGetDesktopFolder(&desktop), S_OK);
    ok_hex(SHParseDisplayName(dir, NULL, &pidl, 0, NULL), S_OK);
    if (!desktop || !pidl)
        return;
    ok_hex(desktop->BindToObject(pidl, NULL, IID_PPV_ARG(IShellFolder, &folder)), S_OK);
    if (!folder)
        return;

    CIconPositionsBrowser browser;
    CComPtr<IShellView> view;
    SFV_CREATE create = { sizeof(create), folder };
    ok_hex(SHCreateShellFolderView(&create, &view), S_OK);
    if (!view)
        return;

    FOLDERSETTINGS settings = { FVM_ICON, 0 };
    RECT rect = { 0, 0, 400, 300 };
    HWND window = NULL;
    HRESULT hr = view->CreateViewWindow(NULL, &settings, &browser, &rect, &window);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    CComPtr<IFolderView> items;
    ok_hex(view->QueryInterface(IID_PPV_ARG(IFolderView, &items)), S_OK);
    WCHAR drive[] = L"Z:", root[] = L"Z:\\";
    DWORD drives = GetLogicalDrives();
    while (drive[0] >= L'D' && (drives & (1u << (drive[0] - L'A'))))
        --drive[0];
    if (!drives || drive[0] < L'D')
        skip("No free drive letter\n");
    else if (items)
    {
        int count = -1;
        ok_hex(items->ItemCount(SVGIO_ALLVIEW, &count), S_OK);
        ok_int(count, 0);
        root[0] = drive[0];
        BOOL added = DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, drive, dir);
        ok(added, "Mapping %ls failed, error %lu\n", drive, GetLastError());
        if (added)
        {
            SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW | SHCNF_FLUSH, root, NULL);
            ok_hex(items->ItemCount(SVGIO_ALLVIEW, &count), S_OK);
            ok(count == 0, "Adding %ls put %d items in an empty folder view\n", root, count);

            BOOL removed = DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM | DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE, drive, dir);
            ok(removed, "Removing %ls failed, error %lu\n", drive, GetLastError());
            if (removed)
                SHChangeNotify(SHCNE_DRIVEREMOVED, SHCNF_PATHW | SHCNF_FLUSH, root, NULL);
            ok_hex(items->ItemCount(SVGIO_ALLVIEW, &count), S_OK);
            ok_int(count, 0);
        }
    }
    view->DestroyViewWindow();
}

START_TEST(FolderViewDriveNotifications)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    WCHAR temp[MAX_PATH], dir[MAX_PATH];
    DWORD length = GetTempPathW(_countof(temp), temp);
    BOOL created = length && length < _countof(temp) && GetTempFileNameW(temp, L"drv", 0, dir) &&
                   DeleteFileW(dir) && CreateDirectoryW(dir, NULL);
    ok(created, "Creating the test folder failed, error %lu\n", GetLastError());
    if (created)
    {
        TestDriveNotifications(dir);
        ok(RemoveDirectoryW(dir), "Removing the test folder failed, error %lu\n", GetLastError());
    }
    CoUninitialize();
}

START_TEST(DesktopFolderNotifications)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestDesktopFolderNotifications();
        TestDesktopFolderBurst();
        CoUninitialize();
    }
}

START_TEST(IconPositions)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);

    TestFolderViews();
    TestDesktop();
    TestDesktopDisplays();

    if (SUCCEEDED(hr))
        CoUninitialize();
}

struct ExplorerLabelLanguages
{
    bool English;
    bool Neutral;
    bool SimplifiedChinese;
};

static BOOL CALLBACK RecordExplorerLabelLanguage(HMODULE, LPCWSTR, LPCWSTR, WORD language, LONG_PTR context)
{
    ExplorerLabelLanguages &languages = *reinterpret_cast<ExplorerLabelLanguages *>(context);
    languages.English |= language == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    languages.Neutral |= language == MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    languages.SimplifiedChinese |= language == MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    return TRUE;
}

START_TEST(ExplorerLabelLanguage)
{
    if (!IsReactOS())
    {
        win_skip("This test checks the installed LiberNT Explorer labels\n");
        return;
    }

    HMODULE frame = LoadLibraryExW(L"explorerframe.dll", NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(frame != NULL, "Could not open Explorer resources, error %lu\n", GetLastError());
    if (!frame)
        return;

    ExplorerLabelLanguages languages = {};
    BOOL enumerated = EnumResourceLanguagesW(frame, RT_STRING, MAKEINTRESOURCEW(IDS_CAB_NEW / 16 + 1),
                                             RecordExplorerLabelLanguage, reinterpret_cast<LONG_PTR>(&languages));
    ok(enumerated, "Could not enumerate Explorer toolbar labels, error %lu\n", GetLastError());
    ok(languages.English, "The Explorer toolbar has no en-US fallback\n");
    ok(!languages.Neutral, "A neutral toolbar string table overrides translations\n");
    if (languages.SimplifiedChinese)
    {
        LANGID original = GetThreadUILanguage();
        LANGID chinese = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
        LANGID selected = SetThreadUILanguage(chinese);
        ok(selected == chinese, "Setting the thread UI language returned %#x\n", selected);
        if (selected == chinese)
        {
            WCHAR label[32] = {};
            int length = LoadStringW(frame, IDS_CAB_NEW, label, _countof(label));
            ok(length == 2 && !wcscmp(label, L"\x65b0\x5efa"), "Could not load the translated New label: %s\n",
               wine_dbgstr_w(label));
        }
        ok(SetThreadUILanguage(original) == original, "Could not restore the thread UI language\n");
    }
    FreeLibrary(frame);
}

static void TestFolderTileModes(IShellFolder *folder)
{
    SFV_CREATE parameters = {sizeof(parameters), folder};
    CComPtr<IShellView> shellView;
    CIconPositionsBrowser browser;
    FOLDERSETTINGS settings = {FVM_DETAILS, FWF_AUTOARRANGE};
    RECT bounds = {0, 0, 400, 300};
    HWND viewWindow = NULL;

    HRESULT hr = SHCreateShellFolderView(&parameters, &shellView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = shellView->CreateViewWindow(NULL, &settings, &browser, &bounds, &viewWindow);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    CComPtr<IFolderView2> folderView;
    hr = shellView->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ShowWindow(browser.m_hwnd, SW_SHOWNOACTIVATE);
        const DWORD start = GetTickCount();
        INT count = 0;
        do
        {
            MSG message;
            while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            folderView->ItemCount(SVGIO_ALLVIEW, &count);
            if (count == 4)
                break;
            Sleep(25);
        } while (GetTickCount() - start < 5000);
        ok_int(count, 4);

        static const struct { UINT mode; DWORD controlMode; } cases[] = {
            {FVM_LIST, LV_VIEW_LIST}, {FVM_TILE, LV_VIEW_TILE}, {FVM_CONTENT, LV_VIEW_TILE},
            {FVM_DETAILS, LV_VIEW_DETAILS}, {FVM_CONTENT, LV_VIEW_TILE}, {FVM_LIST, LV_VIEW_LIST}
        };
        for (const auto &entry : cases)
        {
            UINT mode = 0;
            ok_hex(folderView->SetCurrentViewMode(entry.mode), S_OK);
            ok_hex(folderView->GetCurrentViewMode(&mode), S_OK);
            ok_long(mode, entry.mode);
            HWND control = FindWindowExW(viewWindow, NULL, WC_LISTVIEWW, NULL);
            ok(control != NULL, "folder view list control is missing\n");
            if (control)
                ok_long(SendMessageW(control, LVM_GETVIEW, 0, 0), entry.controlMode);
        }
    }
    shellView->UIActivate(SVUIA_DEACTIVATE);
    shellView->DestroyViewWindow();
}

static void ExerciseFolderTileModes(void)
{
    WCHAR temp[MAX_PATH], path[MAX_PATH], guidString[40];
    GUID identity;
    DWORD length = GetTempPathW(_countof(temp), temp);
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "could not initialize COM: %lx\n", hr);
    if (FAILED(hr))
        return;

    BOOL named = length && length < _countof(temp) && SUCCEEDED(CoCreateGuid(&identity)) &&
                 StringFromGUID2(identity, guidString, _countof(guidString)) &&
                 SUCCEEDED(StringCchPrintfW(path, _countof(path), L"%sFolderTileModes-%s", temp, guidString));
    BOOL created = named && CreateDirectoryW(path, NULL);
    ok(created, "could not create a local test folder\n");
    if (created)
    {
        WCHAR files[4][MAX_PATH] = {};
        for (UINT index = 0; index < _countof(files); ++index)
        {
            WCHAR name[32];
            StringCchPrintfW(name, _countof(name), L"Entry-%u.txt", index);
            ok(CreateTestFile(path, name, files[index], _countof(files[index])), "could not create entry %u\n", index);
        }

        CComHeapPtr<ITEMIDLIST> absolute;
        CComPtr<IShellFolder> desktop, folder;
        hr = SHParseDisplayName(path, NULL, &absolute, 0, NULL);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr) && SUCCEEDED(SHGetDesktopFolder(&desktop)))
        {
            hr = desktop->BindToObject(absolute, NULL, IID_PPV_ARG(IShellFolder, &folder));
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
                TestFolderTileModes(folder);
        }
        for (UINT index = 0; index < _countof(files); ++index)
            if (files[index][0]) DeleteTestFile(files[index]);
        ok(RemoveDirectoryW(path), "could not remove the test folder\n");
    }
    CoUninitialize();
}

static void ShowPaintedView(HWND frame, HWND control)
{
    typedef HRESULT (WINAPI *DwmFlushProc)(void);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    DwmFlushProc flush = dwm ? reinterpret_cast<DwmFlushProc>(GetProcAddress(dwm, "DwmFlush")) : NULL;

    RECT outer = {0, 0, 400, 300};

    AdjustWindowRectEx(&outer, GetWindowLongW(frame, GWL_STYLE), FALSE, GetWindowLongW(frame, GWL_EXSTYLE));
    SetWindowPos(frame, HWND_TOPMOST, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
    RedrawWindow(control, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    if (flush)
        flush();
    if (dwm)
        FreeLibrary(dwm);
}

static void TestFolderVisualProperties(IShellFolder *folder)
{
    SFV_CREATE parameters = {sizeof(parameters), folder};
    CComPtr<IShellView> shellView;
    CIconPositionsBrowser browser;
    FOLDERSETTINGS settings = {FVM_DETAILS, 0};
    RECT bounds = {0, 0, 400, 300};
    HWND viewWindow = NULL;
    const COLORREF back = RGB(0x12, 0x34, 0x56), text = RGB(0xAB, 0xCD, 0xEF);

    HRESULT hr = SHCreateShellFolderView(&parameters, &shellView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = shellView->CreateViewWindow(NULL, &settings, &browser, &bounds, &viewWindow);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    CComPtr<IVisualProperties> visual;
    hr = shellView->QueryInterface(IID_PPV_ARG(IVisualProperties, &visual));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        HWND control = FindWindowExW(viewWindow, NULL, WC_LISTVIEWW, NULL);
        COLORREF color = CLR_INVALID;
        LOGFONTW font = {}, read = {};
        int height = 0;

        ok(control != NULL, "folder view list control is missing\n");
        ok_hex(visual->SetColor(VPCF_BACKGROUND, back), S_OK);
        ok_hex(visual->GetColor(VPCF_BACKGROUND, &color), S_OK);
        ok_hex(color, back);
        ok_hex(visual->SetColor(VPCF_TEXT, text), S_OK);
        ok_hex(visual->GetColor(VPCF_TEXT, &color), S_OK);
        ok_hex(color, text);
        if (control)
        {
            RECT client;
            HDC dc;

            ok_hex((COLORREF)SendMessageW(control, LVM_GETTEXTCOLOR, 0, 0), text);
            ShowPaintedView(browser.m_hwnd, control);
            GetClientRect(control, &client);
            dc = GetDC(control);
            if (GetPixel(dc, client.right - 4, client.bottom - 4) == CLR_INVALID)
                skip("The folder view is not visible on this desktop\n");
            else
                ok_hex(GetPixel(dc, client.right - 4, client.bottom - 4), back);
            ReleaseDC(control, dc);
            ShowWindow(browser.m_hwnd, SW_HIDE);
        }

        font.lfHeight = -20;
        font.lfWeight = FW_NORMAL;
        font.lfCharSet = DEFAULT_CHARSET;
        StringCchCopyW(font.lfFaceName, _countof(font.lfFaceName), L"Tahoma");
        ok_hex(visual->SetFont(&font, TRUE), E_NOTIMPL);
        ok_hex(visual->GetFont(&read), E_NOTIMPL);
        ok_hex(visual->SetItemHeight(36), E_NOTIMPL);
        ok_hex(visual->GetItemHeight(&height), E_NOTIMPL);
        ok_hex(visual->SetWatermark(NULL, VPWF_DEFAULT), S_OK);
        ok_hex(visual->SetTheme(L"Explorer", NULL), S_OK);
    }
    shellView->DestroyViewWindow();
}

class CEnumDoneSink : public IDispatch
{
public:
    BOOL m_Done = FALSE;

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override
    {
        if (riid == IID_IDispatch || riid == IID_IUnknown || riid == DIID_DShellFolderViewEvents)
        {
            *ppv = static_cast<IDispatch *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetTypeInfoCount)(UINT *pctinfo) override { *pctinfo = 0; return S_OK; }
    STDMETHOD(GetTypeInfo)(UINT, LCID, ITypeInfo **ppTInfo) override { *ppTInfo = NULL; return E_NOTIMPL; }
    STDMETHOD(GetIDsOfNames)(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override { return E_NOTIMPL; }
    STDMETHOD(Invoke)(DISPID dispIdMember, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *, UINT *) override
    {
        if (dispIdMember == DISPID_FILELISTENUMDONE)
        {
            m_Done = TRUE;
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
        }
        return S_OK;
    }
};

static void TestFolderEmptyText(IShellFolder *folder)
{
    SFV_CREATE parameters = {sizeof(parameters), folder};
    CComPtr<IShellView> shellView;
    CComPtr<IDispatch> background;
    CComPtr<IConnectionPointContainer> container;
    CComPtr<IConnectionPoint> point;
    CIconPositionsBrowser browser;
    CEnumDoneSink sink;
    FOLDERSETTINGS settings = {FVM_DETAILS, 0};
    RECT bounds = {0, 0, 400, 300};
    HWND viewWindow = NULL, control, header;
    DWORD cookie = 0;
    MSG message;

    HRESULT hr = SHCreateShellFolderView(&parameters, &shellView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = shellView->CreateViewWindow(NULL, &settings, &browser, &bounds, &viewWindow);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = shellView->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &background));
    if (SUCCEEDED(hr))
        hr = background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &container));
    if (SUCCEEDED(hr))
        hr = container->FindConnectionPoint(DIID_DShellFolderViewEvents, &point);
    if (SUCCEEDED(hr))
        hr = point->Advise(&sink, &cookie);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        while (!sink.m_Done && GetMessageW(&message, NULL, 0, 0))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        point->Unadvise(cookie);
    }

    control = FindWindowExW(viewWindow, NULL, WC_LISTVIEWW, NULL);
    ok(control != NULL, "folder view list control is missing\n");
    if (control && sink.m_Done)
    {
        RECT client, top = {};
        HDC dc;
        LONG ink = 0, left = LONG_MAX, right = -1;
        COLORREF back;

        ShowPaintedView(browser.m_hwnd, control);
        header = (HWND)SendMessageW(control, LVM_GETHEADER, 0, 0);
        if (header && IsWindowVisible(header))
            GetClientRect(header, &top);
        GetClientRect(control, &client);
        dc = GetDC(control);
        back = GetPixel(dc, client.right - 2, client.bottom - 2);
        if (back == CLR_INVALID)
        {
            skip("The empty folder view is not visible on this desktop\n");
            client.bottom = top.bottom;
        }
        for (LONG y = top.bottom; y < client.bottom; y++)
        {
            for (LONG x = 0; x < client.right; x++)
            {
                if (GetPixel(dc, x, y) != back)
                {
                    ink++;
                    left = min(left, x);
                    right = max(right, x);
                }
            }
        }
        if (back != CLR_INVALID)
        {
            ok(ink > 0, "An empty folder view shows no empty-folder text\n");
            ok(right >= left && abs((left + right) / 2 - client.right / 2) <= 16,
               "The empty-folder text spans %ld-%ld instead of the middle of %ld pixels\n", left, right,
               client.right);
        }
        ReleaseDC(control, dc);
        ShowWindow(browser.m_hwnd, SW_HIDE);
    }
    shellView->DestroyViewWindow();
}

static void TestFolderDefaultColumns(IShellFolder *folder)
{
    static const PCWSTR expected[] = {L"Name", L"Size", L"Item type", L"Date modified"};
    SFV_CREATE parameters = {sizeof(parameters), folder};
    CComPtr<IShellView> shellView;
    CComPtr<IDispatch> background;
    CComPtr<IConnectionPointContainer> container;
    CComPtr<IConnectionPoint> point;
    CComPtr<IShellFolder2> details;
    CIconPositionsBrowser browser;
    CEnumDoneSink sink;
    FOLDERSETTINGS settings = {FVM_DETAILS, 0};
    RECT bounds = {0, 0, 400, 300};
    HWND viewWindow = NULL, control, header;
    DWORD cookie = 0;
    MSG message;

    if (SUCCEEDED(folder->QueryInterface(IID_PPV_ARG(IShellFolder2, &details))))
    {
        for (UINT column = 0; column < 6; column++)
        {
            SHELLDETAILS info = {};
            WCHAR title[64] = L"";

            if (FAILED(details->GetDetailsOf(NULL, column, &info)))
                break;
            StrRetToBufW(&info.str, NULL, title, _countof(title));
            trace("file system folder column %u is %s\n", column, wine_dbgstr_w(title));
        }
    }
    HRESULT hr = SHCreateShellFolderView(&parameters, &shellView);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = shellView->CreateViewWindow(NULL, &settings, &browser, &bounds, &viewWindow);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = shellView->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &background));
    if (SUCCEEDED(hr))
        hr = background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &container));
    if (SUCCEEDED(hr))
        hr = container->FindConnectionPoint(DIID_DShellFolderViewEvents, &point);
    if (SUCCEEDED(hr))
        hr = point->Advise(&sink, &cookie);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        while (!sink.m_Done && GetMessageW(&message, NULL, 0, 0))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        point->Unadvise(cookie);
    }
    control = FindWindowExW(viewWindow, NULL, WC_LISTVIEWW, NULL);
    header = control ? (HWND)SendMessageW(control, LVM_GETHEADER, 0, 0) : NULL;
    ok(header != NULL, "The details view has no column header\n");
    if (header)
    {
        INT count = (INT)SendMessageW(header, HDM_GETITEMCOUNT, 0, 0);
        INT order[16] = {};

        ok(count >= (INT)_countof(expected), "The details view shows %d columns instead of at least %u\n", count,
           (UINT)_countof(expected));
        count = min(count, (INT)_countof(order));
        SendMessageW(header, HDM_GETORDERARRAY, count, (LPARAM)order);
        for (INT position = 0; position < count; position++)
        {
            WCHAR title[64] = L"";
            HDITEMW item = {HDI_TEXT};

            item.pszText = title;
            item.cchTextMax = _countof(title);
            SendMessageW(header, HDM_GETITEMW, order[position], (LPARAM)&item);
            trace("details column %d is %s\n", position, wine_dbgstr_w(title));
            if (position < (INT)_countof(expected))
                ok(!wcscmp(title, expected[position]), "Details column %d is %s instead of %s\n", position,
                   wine_dbgstr_w(title), wine_dbgstr_w(expected[position]));
        }
    }
    shellView->DestroyViewWindow();
}

static void ExerciseFolderVisualProperties(void)
{
    WCHAR temp[MAX_PATH], path[MAX_PATH];
    DWORD length = GetTempPathW(_countof(temp), temp);
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "could not initialize COM: %lx\n", hr);
    if (FAILED(hr))
        return;

    BOOL created = length && length < _countof(temp) &&
                   SUCCEEDED(StringCchPrintfW(path, _countof(path), L"%sFolderVisual-%lu", temp, GetCurrentProcessId())) &&
                   CreateDirectoryW(path, NULL);
    ok(created, "could not create a local test folder\n");
    if (created)
    {
        CComHeapPtr<ITEMIDLIST> absolute;
        CComPtr<IShellFolder> desktop, folder;
        hr = SHParseDisplayName(path, NULL, &absolute, 0, NULL);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr) && SUCCEEDED(SHGetDesktopFolder(&desktop)))
        {
            hr = desktop->BindToObject(absolute, NULL, IID_PPV_ARG(IShellFolder, &folder));
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                TestFolderVisualProperties(folder);
                TestFolderEmptyText(folder);
                TestFolderDefaultColumns(folder);
            }
        }
        ok(RemoveDirectoryW(path), "could not remove the test folder\n");
    }
    CoUninitialize();
}

static void RunWithListControls(void (*body)(void))
{
    ACTCTXW activation = {sizeof(activation)};
    activation.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID;
    activation.hModule = GetModuleHandleW(NULL);
    activation.lpResourceName = ISOLATIONAWARE_MANIFEST_RESOURCE_ID;
    HANDLE context = CreateActCtxW(&activation);
    const bool haveContext = context != INVALID_HANDLE_VALUE;
    ok(haveContext, "could not create the common-controls context\n");
    if (!haveContext)
        return;

    ULONG_PTR cookie;
    BOOL active = ActivateActCtx(context, &cookie);
    ok(active, "could not activate the common-controls context\n");
    if (active)
    {
        HMODULE controls = LoadLibraryW(L"comctl32.dll");
        ok(controls != NULL, "could not load common controls\n");
        if (controls)
        {
            typedef BOOL (WINAPI *InitControls)(const INITCOMMONCONTROLSEX *);
            auto init = reinterpret_cast<InitControls>(GetProcAddress(controls, "InitCommonControlsEx"));
            INITCOMMONCONTROLSEX classes = {sizeof(classes), ICC_LISTVIEW_CLASSES};
            BOOL initialized = init && init(&classes);
            ok(initialized, "could not initialize the list-view class\n");
            if (initialized)
                body();
            FreeLibrary(controls);
        }
        DeactivateActCtx(0, cookie);
    }
    ReleaseActCtx(context);
}

static void ExerciseComputerFirstPaint(void)
{
    CComPtr<IShellFolder> desktop, computer;
    CComHeapPtr<ITEMIDLIST> drives;
    CComPtr<IShellView> shellView;
    CComPtr<IDispatch> background;
    CComPtr<IConnectionPointContainer> container;
    CComPtr<IConnectionPoint> point;
    CIconPositionsBrowser browser;
    CEnumDoneSink sink;
    FOLDERSETTINGS settings = {FVM_ICON, 0};
    RECT bounds = {0, 0, 400, 300};
    HWND viewWindow = NULL, control;
    DWORD cookie = 0;
    MSG message;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "could not initialize COM: %lx\n", hr);
    if (FAILED(hr))
        return;
    hr = SHGetDesktopFolder(&desktop);
    if (SUCCEEDED(hr))
        hr = SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &drives);
    if (SUCCEEDED(hr))
        hr = desktop->BindToObject(drives, NULL, IID_PPV_ARG(IShellFolder, &computer));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        SFV_CREATE parameters = {sizeof(parameters), computer};

        hr = SHCreateShellFolderView(&parameters, &shellView);
        ok_hex(hr, S_OK);
    }
    if (SUCCEEDED(hr))
    {
        hr = shellView->CreateViewWindow(NULL, &settings, &browser, &bounds, &viewWindow);
        ok_hex(hr, S_OK);
    }
    if (SUCCEEDED(hr))
    {
        hr = shellView->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &background));
        if (SUCCEEDED(hr))
            hr = background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &container));
        if (SUCCEEDED(hr))
            hr = container->FindConnectionPoint(DIID_DShellFolderViewEvents, &point);
        if (SUCCEEDED(hr))
            hr = point->Advise(&sink, &cookie);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            while (!sink.m_Done && GetMessageW(&message, NULL, 0, 0))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            point->Unadvise(cookie);
        }
        control = FindWindowExW(viewWindow, NULL, WC_LISTVIEWW, NULL);
        ok(control != NULL, "The This PC view has no list control\n");
        if (control && sink.m_Done)
        {
            RECT client;
            HDC dc;
            COLORREF back;
            LONG ink = 0;

            ShowPaintedView(browser.m_hwnd, control);
            GetClientRect(control, &client);
            dc = GetDC(control);
            back = GetPixel(dc, client.right - 2, client.bottom - 2);
            if (back == CLR_INVALID)
            {
                skip("The This PC view is not visible on this desktop\n");
            }
            else
            {
                for (LONG y = 0; y < client.bottom; y += 2)
                {
                    for (LONG x = 0; x < client.right; x += 2)
                        ink += GetPixel(dc, x, y) != back;
                }
                ok(ink > 0, "The first paint after This PC was listed shows nothing\n");
            }
            ReleaseDC(control, dc);
        }
        shellView->DestroyViewWindow();
    }
    CoUninitialize();
}

static void ExerciseExplorerBrowserColumns(void)
{
    static const PCWSTR expected[] = {L"Name", L"Date modified", L"Type", L"Size"};
    WCHAR temp[MAX_PATH], folder[MAX_PATH], file[MAX_PATH];
    CComPtr<IExplorerBrowser> browser;
    CComPtr<IShellView> view;
    CComPtr<IDispatch> background;
    CComPtr<IConnectionPointContainer> container;
    CComPtr<IConnectionPoint> point;
    CComHeapPtr<ITEMIDLIST> pidl;
    CEnumDoneSink sink;
    FOLDERSETTINGS settings = {FVM_DETAILS, 0};
    RECT bounds = {0, 0, 600, 400};
    DWORD cookie = 0;
    HWND parent, window = NULL, control = NULL, header = NULL;
    HANDLE handle;
    MSG message;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    ok(SUCCEEDED(hr), "could not initialize COM: %lx\n", hr);
    if (FAILED(hr))
        return;
    GetTempPathW(_countof(temp), temp);
    StringCchPrintfW(folder, _countof(folder), L"%sBrowserColumns-%lu", temp, GetCurrentProcessId());
    CreateDirectoryW(folder, NULL);
    StringCchPrintfW(file, _countof(file), L"%s\\entry.txt", folder);
    handle = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle != INVALID_HANDLE_VALUE)
        CloseHandle(handle);
    parent = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 600, 400, NULL, NULL, NULL, NULL);
    hr = CoCreateInstance(CLSID_ExplorerBrowser, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IExplorerBrowser, &browser));
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = browser->Initialize(parent, &bounds, &settings);
    if (SUCCEEDED(hr))
        hr = SHParseDisplayName(folder, NULL, &pidl, 0, NULL);
    if (SUCCEEDED(hr))
        hr = browser->BrowseToIDList(pidl, SBSP_ABSOLUTE);
    if (SUCCEEDED(hr))
        hr = browser->GetCurrentView(IID_PPV_ARG(IShellView, &view));
    if (SUCCEEDED(hr))
        hr = view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &background));
    if (SUCCEEDED(hr))
        hr = background->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &container));
    if (SUCCEEDED(hr))
        hr = container->FindConnectionPoint(DIID_DShellFolderViewEvents, &point);
    if (SUCCEEDED(hr))
        hr = point->Advise(&sink, &cookie);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        while (!sink.m_Done && GetMessageW(&message, NULL, 0, 0))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        point->Unadvise(cookie);
        if (SUCCEEDED(view->GetWindow(&window)))
            control = FindWindowExW(window, NULL, WC_LISTVIEWW, NULL);
        header = control ? (HWND)SendMessageW(control, LVM_GETHEADER, 0, 0) : NULL;
        ok(header != NULL, "The explorer browser's details view has no column header\n");
        if (header)
        {
            INT count = min((INT)SendMessageW(header, HDM_GETITEMCOUNT, 0, 0), 16);
            INT order[16] = {};

            SendMessageW(header, HDM_GETORDERARRAY, count, (LPARAM)order);
            for (INT position = 0; position < count; position++)
            {
                WCHAR title[64] = L"";
                HDITEMW item = {HDI_TEXT};

                item.pszText = title;
                item.cchTextMax = _countof(title);
                SendMessageW(header, HDM_GETITEMW, order[position], (LPARAM)&item);
                trace("explorer browser column %d is %s\n", position, wine_dbgstr_w(title));
                if (position < (INT)_countof(expected))
                    ok(!wcscmp(title, expected[position]), "Explorer browser column %d is %s instead of %s\n", position,
                       wine_dbgstr_w(title), wine_dbgstr_w(expected[position]));
            }
        }
    }
    view.Release();
    if (browser)
        browser->Destroy();
    DestroyWindow(parent);
    DeleteFileW(file);
    RemoveDirectoryW(folder);
}

START_TEST(ExplorerBrowserColumns)
{
    RunWithListControls(ExerciseExplorerBrowserColumns);
}

START_TEST(ComputerFirstPaint)
{
    RunWithListControls(ExerciseComputerFirstPaint);
}

START_TEST(FolderVisualProperties)
{
    RunWithListControls(ExerciseFolderVisualProperties);
}

START_TEST(FolderTileModes)
{
    RunWithListControls(ExerciseFolderTileModes);
}

static void CheckHostedIconSize(IFolderView2 *view, FOLDERVIEWMODE expectedMode, int expectedSize)
{
    FOLDERVIEWMODE mode = FVM_AUTO;
    int size = 0;
    ok_hex(view->GetViewModeAndIconSize(&mode, &size), S_OK);
    ok_int(mode, expectedMode);
    ok_int(size, expectedSize);
}

static void TestHostedIconSizeIsolation(IShellFolder *folder)
{
    CIconPositionsBrowser hosts[2];
    CComPtr<IShellView> shellViews[2];
    CComPtr<IFolderView2> views[2];
    bool created[2] = {};
    bool ready = true;

    for (UINT i = 0; ready && i < _countof(hosts); ++i)
    {
        SFV_CREATE create = { sizeof(create), folder };
        HRESULT hr = SHCreateShellFolderView(&create, &shellViews[i]);
        ok_hex(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            FOLDERSETTINGS settings = { FVM_SMALLICON, FWF_AUTOARRANGE };
            RECT bounds = { 0, 0, 400, 300 };
            HWND window = NULL;
            hr = shellViews[i]->CreateViewWindow(NULL, &settings, &hosts[i], &bounds, &window);
            ok_hex(hr, S_OK);
            created[i] = SUCCEEDED(hr);
            if (created[i])
            {
                hr = shellViews[i]->QueryInterface(IID_PPV_ARG(IFolderView2, &views[i]));
                ok_hex(hr, S_OK);
            }
        }
        ready = SUCCEEDED(hr);
    }

    if (ready)
    {
        ok_hex(views[0]->SetViewModeAndIconSize(FVM_SMALLICON, 25), S_OK);
        ok_hex(views[1]->SetViewModeAndIconSize(FVM_SMALLICON, 31), S_OK);
        CheckHostedIconSize(views[0], FVM_SMALLICON, 25);
        CheckHostedIconSize(views[1], FVM_SMALLICON, 31);

        ok_hex(views[1]->SetViewModeAndIconSize(FVM_SMALLICON, 25), S_OK);
        shellViews[0]->UIActivate(SVUIA_DEACTIVATE);
        ok_hex(shellViews[0]->DestroyViewWindow(), S_OK);
        created[0] = false;
        CheckHostedIconSize(views[1], FVM_SMALLICON, 25);

        static const struct
        {
            FOLDERVIEWMODE Mode;
            int Size;
        } Steps[] =
        {
            { FVM_SMALLICON, 24 }, { FVM_ICON, 40 }, { FVM_ICON, 64 }, { FVM_SMALLICON, 24 },
        };
        for (UINT i = 0; i < _countof(Steps); ++i)
        {
            ok_hex(views[1]->SetViewModeAndIconSize(Steps[i].Mode, Steps[i].Size), S_OK);
            CheckHostedIconSize(views[1], Steps[i].Mode, Steps[i].Size);
        }

        ok_hex(views[1]->SetViewModeAndIconSize(FVM_DETAILS, 16), S_OK);
        CheckHostedIconSize(views[1], FVM_DETAILS, 16);
    }

    for (UINT i = 0; i < _countof(hosts); ++i)
    {
        if (created[i])
        {
            shellViews[i]->UIActivate(SVUIA_DEACTIVATE);
            shellViews[i]->DestroyViewWindow();
        }
    }
}

START_TEST(FolderViewSizeIsolation)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    {
        CComPtr<IShellFolder> desktop;
        CComPtr<IShellFolder> folder;
        CComHeapPtr<ITEMIDLIST> absolute;
        WCHAR directory[MAX_PATH];
        UINT length = GetWindowsDirectoryW(directory, _countof(directory));
        BOOL ready = length && length < _countof(directory) &&
                     SHGetDesktopFolder(&desktop) == S_OK &&
                     SHParseDisplayName(directory, NULL, &absolute, 0, NULL) == S_OK &&
                     desktop->BindToObject(absolute, NULL, IID_PPV_ARG(IShellFolder, &folder)) == S_OK;
        ok(ready, "Cannot bind the Windows folder\n");
        if (ready)
            TestHostedIconSizeIsolation(folder);
    }
    CoUninitialize();
}

struct IconCacheRequest
{
    HANDLE ready, start;
    HIMAGELIST largeIcons, smallIcons;
    HRESULT initialized;
    BOOL available;
};

static DWORD WINAPI RequestIconLists(void *parameter)
{
    IconCacheRequest *request = static_cast<IconCacheRequest *>(parameter);
    request->initialized = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ReleaseSemaphore(request->ready, 1, NULL);
    WaitForSingleObject(request->start, INFINITE);
    if (SUCCEEDED(request->initialized))
    {
        request->available = Shell_GetImageLists(&request->largeIcons, &request->smallIcons);
        CoUninitialize();
    }
    return 0;
}

START_TEST(ShellImageListInitialization)
{
    IconCacheRequest requests[16] = {};
    HANDLE threads[_countof(requests)];
    HANDLE ready = CreateSemaphoreW(NULL, 0, _countof(requests), NULL);
    HANDLE start = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(ready && start, "Cannot create icon-cache synchronization objects\n");
    if (ready && start)
    {
        DWORD count = 0;
        for (; count < _countof(requests); ++count)
        {
            requests[count].ready = ready;
            requests[count].start = start;
            threads[count] = CreateThread(NULL, 0, RequestIconLists, &requests[count], 0, NULL);
            if (!threads[count])
                break;
        }
        ok_int(count, _countof(requests));
        for (DWORD i = 0; i < count; ++i)
            WaitForSingleObject(ready, INFINITE);
        SetEvent(start);
        if (count)
            WaitForMultipleObjects(count, threads, TRUE, INFINITE);

        HIMAGELIST largeIcons = NULL, smallIcons = NULL;
        BOOL available = Shell_GetImageLists(&largeIcons, &smallIcons);
        ok(available && largeIcons && smallIcons, "Cache unavailable after initialization: %d, %p, %p\n",
           available, largeIcons, smallIcons);
        for (DWORD i = 0; i < count; ++i)
        {
            const IconCacheRequest &request = requests[i];
            ok_hex(request.initialized, S_OK);
            if (request.available)
                ok(request.largeIcons && request.smallIcons &&
                   request.largeIcons == largeIcons && request.smallIcons == smallIcons,
                   "Caller %lu received %p, %p; expected %p, %p\n",
                   i, request.largeIcons, request.smallIcons, largeIcons, smallIcons);
            else
                ok(!request.largeIcons && !request.smallIcons, "Caller %lu received partial lists %p, %p\n",
                   i, request.largeIcons, request.smallIcons);
            CloseHandle(threads[i]);
        }
    }
    if (start) CloseHandle(start);
    if (ready) CloseHandle(ready);
}
