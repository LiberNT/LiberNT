/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a file dropped on a folder of the namespace tree control lands in that folder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <commctrl.h>
#include <shellutils.h>
#include <strsafe.h>

class CDropSource : public IDropSource
{
public:
    ULONG m_FeedbackCount;
    DWORD m_FeedbackEffect;

    CDropSource() : m_FeedbackCount(0), m_FeedbackEffect(DROPEFFECT_NONE)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropSource)
        {
            *ppv = static_cast<IDropSource *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState) override
    {
        return m_FeedbackCount ? DRAGDROP_S_DROP : S_OK;
    }

    STDMETHODIMP GiveFeedback(DWORD dwEffect) override
    {
        m_FeedbackCount++;
        m_FeedbackEffect = dwEffect;
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }
};

class CDummyDropTarget : public IDropTarget
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropTarget)
        {
            *ppv = static_cast<IDropTarget *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP DragEnter(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHODIMP DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        *pdwEffect = DROPEFFECT_NONE;
        return S_OK;
    }
};

static LRESULT CALLBACK
HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

class CItemDropTarget : public IDropTarget
{
public:
    HRESULT m_OverResult;
    DWORD m_Accept;
    ULONG m_DropCount;

    CItemDropTarget(HRESULT OverResult, DWORD Accept) : m_OverResult(OverResult), m_Accept(Accept), m_DropCount(0)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDropTarget)
        {
            *ppv = static_cast<IDropTarget *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP DragEnter(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        *pdwEffect &= DROPEFFECT_COPY;
        return S_OK;
    }

    STDMETHODIMP DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        if (FAILED(m_OverResult))
            return m_OverResult;
        *pdwEffect &= m_Accept;
        return S_OK;
    }

    STDMETHODIMP DragLeave() override
    {
        return S_OK;
    }

    STDMETHODIMP Drop(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override
    {
        m_DropCount++;
        *pdwEffect &= m_Accept;
        return S_OK;
    }
};

class CDropTargetItem : public IShellItem, public IPersistIDList
{
public:
    IDropTarget *m_Target;
    IShellItem *m_Item;

    CDropTargetItem(IDropTarget *Target, IShellItem *Item) : m_Target(Target), m_Item(Item)
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IShellItem)
        {
            *ppv = static_cast<IShellItem *>(this);
            return S_OK;
        }
        if (riid == IID_IPersist || riid == IID_IPersistIDList)
        {
            *ppv = static_cast<IPersistIDList *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP BindToHandler(IBindCtx *pbc, REFGUID bhid, REFIID riid, void **ppv) override
    {
        if (IsEqualGUID(bhid, BHID_SFUIObject) && IsEqualIID(riid, IID_IDropTarget))
        {
            *ppv = m_Target;
            return S_OK;
        }
        return m_Item->BindToHandler(pbc, bhid, riid, ppv);
    }

    STDMETHODIMP GetParent(IShellItem **ppsi) override
    {
        return m_Item->GetParent(ppsi);
    }

    STDMETHODIMP GetDisplayName(SIGDN sigdnName, LPWSTR *ppszName) override
    {
        return m_Item->GetDisplayName(sigdnName, ppszName);
    }

    STDMETHODIMP GetAttributes(SFGAOF sfgaoMask, SFGAOF *psfgaoAttribs) override
    {
        return m_Item->GetAttributes(sfgaoMask, psfgaoAttribs);
    }

    STDMETHODIMP Compare(IShellItem *psi, SICHINTF hint, int *piOrder) override
    {
        return m_Item->Compare(psi, hint, piOrder);
    }

    STDMETHODIMP GetClassID(CLSID *pClassID) override
    {
        *pClassID = CLSID_ShellItem;
        return S_OK;
    }

    STDMETHODIMP SetIDList(PCIDLIST_ABSOLUTE pidl) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP GetIDList(PIDLIST_ABSOLUTE *ppidl) override
    {
        return SHGetIDListFromObject(m_Item, ppidl);
    }
};

static HRESULT
GetFileDataObject(PCWSTR Path, IDataObject **DataObject)
{
    CComHeapPtr<ITEMIDLIST> Pidl;
    CComPtr<IShellFolder> Parent;
    PCUITEMID_CHILD Child;
    HRESULT hr;

    *DataObject = NULL;
    hr = SHParseDisplayName(Path, NULL, &Pidl, 0, NULL);
    if (FAILED(hr))
        return hr;
    hr = SHBindToParent(Pidl, IID_PPV_ARG(IShellFolder, &Parent), &Child);
    if (FAILED(hr))
        return hr;
    return Parent->GetUIObjectOf(NULL, 1, &Child, IID_IDataObject, NULL, (void **)DataObject);
}

static BOOL
IsDropRegistered(HWND Window)
{
    CDummyDropTarget Target;
    HRESULT hr = RegisterDragDrop(Window, &Target);

    if (SUCCEEDED(hr))
        RevokeDragDrop(Window);
    ok(hr == S_OK || hr == DRAGDROP_E_ALREADYREGISTERED, "RegisterDragDrop returned 0x%lx\n", hr);
    return hr == DRAGDROP_E_ALREADYREGISTERED;
}

class CViewWindow
{
public:
    ~CViewWindow()
    {
        if (m_hWnd)
            DestroyWindow(m_hWnd);
    }

    operator HWND() const { return m_hWnd; }
    HWND *operator&() { return &m_hWnd; }

private:
    HWND m_hWnd = NULL;
};

static void
TestDrop(HWND Host, NSTCSTYLE Style, IShellItem *RootItem, PCWSTR Source, PCWSTR Target)
{
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IOleWindow> Window;
    CComPtr<IDataObject> DataObject;
    CComPtr<IAsyncOperation> Async;
    CDropSource DropSource;
    RECT rc = { 0, 0, 300, 200 };
    CViewWindow View;
    HWND Tree = NULL;
    HTREEITEM Root;
    POINT Point;
    DWORD Effect = DROPEFFECT_NONE;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(INameSpaceTreeControl, &Control));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->Initialize(Host, &rc, Style);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->AppendRoot(RootItem, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = Control->QueryInterface(IID_PPV_ARG(IOleWindow, &Window));
    ok_hex(hr, S_OK);
    if (Window)
        hr = Window->GetWindow(&View);
    ok_hex(hr, S_OK);
    if (View)
        Tree = FindWindowExW(View, NULL, WC_TREEVIEWW, NULL);
    ok(Tree != NULL, "The folder tree has no tree view control\n");
    if (!Tree)
        return;

    ok(!IsDropRegistered(View), "The control window is a drop target\n");
    ok(IsDropRegistered(Tree), "The tree view is not a drop target\n");

    Root = TreeView_GetRoot(Tree);
    ok(Root != NULL, "The folder tree has no root item\n");
    if (!Root || !TreeView_GetItemRect(Tree, Root, &rc, TRUE))
    {
        skip("The root item has no rectangle\n");
        return;
    }
    Point.x = (rc.left + rc.right) / 2;
    Point.y = (rc.top + rc.bottom) / 2;
    ClientToScreen(Tree, &Point);
    ok(SetCursorPos(Point.x, Point.y), "SetCursorPos failed: %lu\n", GetLastError());
    ok(WindowFromPoint(Point) == Tree, "The root item is not under the cursor\n");

    hr = GetFileDataObject(Source, &DataObject);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = DataObject->QueryInterface(IID_PPV_ARG(IAsyncOperation, &Async));
    ok_hex(hr, S_OK);
    if (Async)
        ok_hex(Async->SetAsyncMode(FALSE), S_OK);

    hr = DoDragDrop(DataObject, &DropSource, DROPEFFECT_COPY, &Effect);
    ok_hex(hr, DRAGDROP_S_DROP);
    ok(DropSource.m_FeedbackCount != 0, "GiveFeedback was not called\n");
    ok_long(DropSource.m_FeedbackEffect, DROPEFFECT_COPY);
    ok_long(Effect, DROPEFFECT_COPY);

    ok(GetFileAttributesW(Target) != INVALID_FILE_ATTRIBUTES, "The file was not copied into the folder\n");
    ok(GetFileAttributesW(Source) != INVALID_FILE_ATTRIBUTES, "The source file is gone\n");
    if (GetFileAttributesW(Target) != INVALID_FILE_ATTRIBUTES)
        ok(DeleteFileW(Target), "The copied file could not be deleted: %lu\n", GetLastError());
}

static void
TestRejectedDrop(HWND Host, IShellItem *RootItem, PCWSTR Source);
static void
TestItemTargetDrop(HWND Host, IShellItem *Folder, HRESULT OverResult, DWORD Accept);

static void
TestFolder(HWND Host, NSTCSTYLE Style, PCWSTR Dir, PCWSTR Name, PCWSTR Source, UINT Index)
{
    WCHAR Dest[MAX_PATH], Target[MAX_PATH];
    CComPtr<IShellItem> DestItem;
    HRESULT hr;

    StringCchPrintfW(Dest, _countof(Dest), L"%s\\Dest%u", Dir, Index);
    StringCchPrintfW(Target, _countof(Target), L"%s\\%s", Dest, Name);
    if (!CreateDirectoryW(Dest, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed: %lu\n", GetLastError());
        return;
    }
    hr = SHCreateItemFromParsingName(Dest, NULL, IID_PPV_ARG(IShellItem, &DestItem));
    ok_hex(hr, S_OK);
    if (DestItem)
        TestDrop(Host, Style, DestItem, Source, Target);
    if (DestItem && Index == 1)
    {
        trace("Folder, rejected drop\n");
        TestRejectedDrop(Host, DestItem, Source);
        trace("Folder, item target fails its last DragOver\n");
        TestItemTargetDrop(Host, DestItem, E_FAIL, DROPEFFECT_COPY);
        trace("Folder, item target rejects the drop\n");
        TestItemTargetDrop(Host, DestItem, S_OK, DROPEFFECT_NONE);
    }
    DestItem.Release();
    DeleteFileW(Target);
    ok(RemoveDirectoryW(Dest), "RemoveDirectoryW failed: %lu\n", GetLastError());
}


class CEmptyDataObject : public IDataObject
{
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override
    {
        if (riid == IID_IUnknown || riid == IID_IDataObject)
        {
            *ppv = static_cast<IDataObject *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return 2;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        return 1;
    }

    STDMETHODIMP GetData(FORMATETC *pformatetcIn, STGMEDIUM *pmedium) override
    {
        return DV_E_FORMATETC;
    }

    STDMETHODIMP GetDataHere(FORMATETC *pformatetc, STGMEDIUM *pmedium) override
    {
        return DV_E_FORMATETC;
    }

    STDMETHODIMP QueryGetData(FORMATETC *pformatetc) override
    {
        return DV_E_FORMATETC;
    }

    STDMETHODIMP GetCanonicalFormatEtc(FORMATETC *pformatectIn, FORMATETC *pformatetcOut) override
    {
        pformatetcOut->ptd = NULL;
        return E_NOTIMPL;
    }

    STDMETHODIMP SetData(FORMATETC *pformatetc, STGMEDIUM *pmedium, BOOL fRelease) override
    {
        return E_NOTIMPL;
    }

    STDMETHODIMP EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC **ppenumFormatEtc) override
    {
        *ppenumFormatEtc = NULL;
        return E_NOTIMPL;
    }

    STDMETHODIMP DAdvise(FORMATETC *pformatetc, DWORD advf, IAdviseSink *pAdvSink, DWORD *pdwConnection) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP DUnadvise(DWORD dwConnection) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }

    STDMETHODIMP EnumDAdvise(IEnumSTATDATA **ppenumAdvise) override
    {
        return OLE_E_ADVISENOTSUPPORTED;
    }
};

static void
TestRejectedDrop(HWND Host, IShellItem *RootItem, PCWSTR Source)
{
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IOleWindow> Window;
    CEmptyDataObject DataObject;
    RECT rc = { 0, 0, 300, 200 };
    CViewWindow View;
    CComPtr<IDropTarget> DropTarget;
    HWND Tree = NULL;
    HTREEITEM Root;
    POINT Point;
    POINTL DropPoint, Away;
    CComPtr<IDataObject> FileData;
    DWORD Effect;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(INameSpaceTreeControl, &Control));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->Initialize(Host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->AppendRoot(RootItem, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->QueryInterface(IID_PPV_ARG(IOleWindow, &Window));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Window->GetWindow(&View);
    ok_hex(hr, S_OK);
    if (FAILED(hr) || !View)
        return;
    Tree = FindWindowExW(View, NULL, WC_TREEVIEWW, NULL);
    ok(Tree != NULL, "The folder tree has no tree view control\n");
    if (!Tree)
        return;
    hr = Control->QueryInterface(IID_PPV_ARG(IDropTarget, &DropTarget));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    Root = TreeView_GetRoot(Tree);
    ok(Root != NULL, "The folder tree has no root item\n");
    if (!Root || !TreeView_GetItemRect(Tree, Root, &rc, TRUE))
    {
        ok(0, "The root item has no rectangle\n");
        return;
    }
    Point.x = (rc.left + rc.right) / 2;
    Point.y = (rc.top + rc.bottom) / 2;
    ClientToScreen(Tree, &Point);
    DropPoint.x = Point.x;
    DropPoint.y = Point.y;

    Away.x = Point.x;
    Away.y = Point.y + 150;

    Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    hr = DropTarget->DragEnter(&DataObject, 0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK);
    ok(TreeView_GetDropHilight(Tree) == NULL, "DragEnter highlighted an item\n");

    Effect = DROPEFFECT_COPY;
    hr = DropTarget->DragOver(0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_NONE);
    ok(TreeView_GetDropHilight(Tree) == Root, "DragOver did not highlight the root item\n");

    Effect = DROPEFFECT_COPY;
    hr = DropTarget->Drop(&DataObject, 0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_NONE);
    ok(TreeView_GetDropHilight(Tree) == NULL, "The root item is still highlighted after the drop\n");

    Effect = DROPEFFECT_COPY;
    hr = DropTarget->DragEnter(&DataObject, 0, Away, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_COPY);
    Effect = DROPEFFECT_COPY;
    hr = DropTarget->DragOver(0, Away, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_NONE);
    ok(TreeView_GetDropHilight(Tree) == NULL, "An item is highlighted away from the items\n");
    hr = DropTarget->DragLeave();
    ok_hex(hr, S_OK);

    hr = GetFileDataObject(Source, &FileData);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    hr = DropTarget->DragEnter(FileData, 0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK);
    Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    hr = DropTarget->DragOver(0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect & (DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK), DROPEFFECT_MOVE);
    ok(TreeView_GetDropHilight(Tree) == Root, "DragOver did not highlight the root item\n");
    Effect = DROPEFFECT_COPY | DROPEFFECT_MOVE | DROPEFFECT_LINK;
    hr = DropTarget->DragOver(0, Away, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_NONE);
    hr = DropTarget->DragLeave();
    ok_hex(hr, S_OK);
    ok(TreeView_GetDropHilight(Tree) == NULL, "An item is still highlighted after DragLeave\n");
}

static void
TestItemTargetDrop(HWND Host, IShellItem *Folder, HRESULT OverResult, DWORD Accept)
{
    CComPtr<INameSpaceTreeControl> Control;
    CComPtr<IOleWindow> Window;
    CItemDropTarget Target(OverResult, Accept);
    CDropTargetItem Item(&Target, Folder);
    CEmptyDataObject DataObject;
    RECT rc = { 0, 0, 300, 200 };
    CViewWindow View;
    CComPtr<IDropTarget> DropTarget;
    HWND Tree = NULL;
    HTREEITEM Root;
    POINT Point;
    POINTL DropPoint;
    DWORD Effect;
    HRESULT hr;

    hr = CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARG(INameSpaceTreeControl, &Control));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->Initialize(Host, &rc, NSTCS_HASEXPANDOS);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->AppendRoot(&Item, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Control->QueryInterface(IID_PPV_ARG(IOleWindow, &Window));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = Window->GetWindow(&View);
    ok_hex(hr, S_OK);
    if (FAILED(hr) || !View)
        return;
    Tree = FindWindowExW(View, NULL, WC_TREEVIEWW, NULL);
    ok(Tree != NULL, "The folder tree has no tree view control\n");
    if (!Tree)
        return;
    hr = Control->QueryInterface(IID_PPV_ARG(IDropTarget, &DropTarget));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    Root = TreeView_GetRoot(Tree);
    ok(Root != NULL, "The folder tree has no root item\n");
    if (!Root || !TreeView_GetItemRect(Tree, Root, &rc, TRUE))
    {
        ok(0, "The root item has no rectangle\n");
        return;
    }
    Point.x = (rc.left + rc.right) / 2;
    Point.y = (rc.top + rc.bottom) / 2;
    ClientToScreen(Tree, &Point);
    DropPoint.x = Point.x;
    DropPoint.y = Point.y;

    Effect = DROPEFFECT_COPY;
    hr = DropTarget->DragEnter(&DataObject, 0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    Effect = DROPEFFECT_COPY;
    hr = DropTarget->DragOver(0, DropPoint, &Effect);
    ok_hex(hr, S_OK);

    Effect = DROPEFFECT_COPY;
    hr = DropTarget->Drop(&DataObject, 0, DropPoint, &Effect);
    ok_hex(hr, S_OK);
    ok_long(Effect, DROPEFFECT_NONE);
    ok_long(Target.m_DropCount, 0);
    ok(TreeView_GetDropHilight(Tree) == NULL, "The root item is still highlighted after the drop\n");
}

static BOOL
TestDesktopDrop(HWND Host, IShellItem *DesktopItem, PCWSTR Source, PCWSTR Target)
{
    if (GetFileAttributesW(Target) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)
        return FALSE;

    TestDrop(Host, NSTCS_HASEXPANDOS, DesktopItem, Source, Target);
    DeleteFileW(Target);
    return TRUE;
}

static void
TestDesktop(HWND Host, PCWSTR Name, PCWSTR Source)
{
    static const char Content[] = "FolderTreeDrop";
    WCHAR Desktop[MAX_PATH], Target[MAX_PATH];
    CComPtr<IShellItem> DesktopItem;
    char Buffer[sizeof(Content)] = "";
    DWORD Size = 0;
    HANDLE File;
    HRESULT hr;

    hr = SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, Desktop);
    ok_hex(hr, S_OK);
    if (hr != S_OK)
        return;
    hr = StringCchPrintfW(Target, _countof(Target), L"%s\\%s", Desktop, Name);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHGetKnownFolderItem(FOLDERID_Desktop, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &DesktopItem));
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;

    File = CreateFileW(Target, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        skip("%S cannot be created: %lu\n", Target, GetLastError());
        return;
    }
    ok(WriteFile(File, Content, sizeof(Content), &Size, NULL) && Size == sizeof(Content),
       "WriteFile failed: %lu\n", GetLastError());
    CloseHandle(File);

    ok(!TestDesktopDrop(Host, DesktopItem, Source, Target), "The drop ran with a file of that name on the desktop\n");
    File = CreateFileW(Target, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The file on the desktop is gone: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, Buffer, sizeof(Buffer), &Size, NULL) && Size == sizeof(Content) &&
       !memcmp(Buffer, Content, sizeof(Content)), "The file on the desktop has changed\n");
    CloseHandle(File);
    ok(DeleteFileW(Target), "DeleteFileW failed: %lu\n", GetLastError());

    ok(TestDesktopDrop(Host, DesktopItem, Source, Target), "%S is not free\n", Target);
}

START_TEST(FolderTreeDrop)
{
    WCHAR Base[MAX_PATH], Dir[MAX_PATH];
    WCHAR Name[64], Source[MAX_PATH];
    WNDCLASSW wc = { 0 };
    HANDLE File;
    HWND Host;
    HRESULT hr;

    GetTempPathW(_countof(Base), Base);
    StringCchPrintfW(Name, _countof(Name), L"FolderTreeDrop%lu.txt", GetCurrentProcessId());
    StringCchPrintfW(Dir, _countof(Dir), L"%sFolderTreeDrop%lu", Base, GetCurrentProcessId());
    StringCchPrintfW(Source, _countof(Source), L"%s\\%s", Dir, Name);
    if (!CreateDirectoryW(Dir, NULL))
    {
        ok(FALSE, "CreateDirectoryW failed: %lu\n", GetLastError());
        return;
    }
    File = CreateFileW(Source, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        RemoveDirectoryW(Dir);
        return;
    }
    CloseHandle(File);

    hr = OleInitialize(NULL);
    ok_hex(hr, S_OK);

    wc.lpfnWndProc = HostWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW);
    wc.lpszClassName = L"FolderTreeDropHost";
    RegisterClassW(&wc);
    Host = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"FolderTreeDrop", WS_POPUP | WS_VISIBLE,
                           100, 100, 300, 200, NULL, NULL, wc.hInstance, NULL);
    ok(Host != NULL, "The host window could not be created: %lu\n", GetLastError());
    if (SUCCEEDED(hr) && Host)
    {
        SetForegroundWindow(Host);
        UpdateWindow(Host);

        trace("Folder\n");
        TestFolder(Host, NSTCS_HASEXPANDOS, Dir, Name, Source, 1);
        trace("Folder, NSTCS_DISABLEDRAGDROP\n");
        TestFolder(Host, NSTCS_HASEXPANDOS | NSTCS_DISABLEDRAGDROP, Dir, Name, Source, 2);

        trace("Desktop\n");
        TestDesktop(Host, Name, Source);
    }
    if (Host)
        DestroyWindow(Host);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    OleUninitialize();

    DeleteFileW(Source);
    RemoveDirectoryW(Dir);
}
