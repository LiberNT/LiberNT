/*
 * PROJECT:     shell32
 * LICENSE:     GPL - See COPYING in the top level directory
 * FILE:        dll/win32/shell32/CDefViewBckgrndMenu.cpp
 * PURPOSE:     background context menu of the CDefView
 * PROGRAMMERS: Giannis Adamopoulos
 */

#include <precomp.h>
#include <menuglyphs.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

class CDefViewBckgrndMenu :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IContextMenu3,
    public IObjectWithSite
{
    private:
        CComPtr<IUnknown> m_site;
        CComPtr<IShellFolder> m_psf;
        CComPtr<IContextMenu> m_folderCM;
        CComPtr<IContextMenu> m_desktopCM;

        UINT m_idCmdFirst;
        UINT m_LastFolderCMId;
        UINT m_LastDesktopCMId;

        BOOL _bIsDesktopBrowserMenu();
        BOOL _bCanPaste();
        HWND _GetViewWindow();
        void _BuildDesktopPart(HMENU hMenuPart);
        UINT _AddDesktopBackgroundVerbs(HMENU hMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags);
    public:
        CDefViewBckgrndMenu();
        ~CDefViewBckgrndMenu();
        HRESULT Initialize(IShellFolder* psf);

        // IContextMenu
        STDMETHOD(QueryContextMenu)(HMENU hMenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags) override;
        STDMETHOD(InvokeCommand)(LPCMINVOKECOMMANDINFO lpcmi) override;
        STDMETHOD(GetCommandString)(UINT_PTR idCommand, UINT uFlags, UINT *lpReserved, LPSTR lpszName, UINT uMaxNameLen) override;

        // IContextMenu2
        STDMETHOD(HandleMenuMsg)(UINT uMsg, WPARAM wParam, LPARAM lParam) override;

        // IContextMenu3
        STDMETHOD(HandleMenuMsg2)(UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *plResult) override;

        // IObjectWithSite
        STDMETHOD(SetSite)(IUnknown *pUnkSite) override;
        STDMETHOD(GetSite)(REFIID riid, void **ppvSite) override;

        BEGIN_COM_MAP(CDefViewBckgrndMenu)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu, IContextMenu)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu2, IContextMenu2)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu3, IContextMenu3)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        END_COM_MAP()
};

CDefViewBckgrndMenu::CDefViewBckgrndMenu()
{
    m_idCmdFirst = 0;
    m_LastFolderCMId = 0;
    m_LastDesktopCMId = 0;
}

CDefViewBckgrndMenu::~CDefViewBckgrndMenu()
{
}

BOOL CDefViewBckgrndMenu::_bIsDesktopBrowserMenu()
{
    if (!m_site)
        return FALSE;

    /* Get a pointer to the shell browser */
    CComPtr<IShellView> psv;
    HRESULT hr = IUnknown_QueryService(m_site, SID_SFolderView, IID_PPV_ARG(IShellView, &psv));
    if (FAILED_UNEXPECTEDLY(hr))
        return FALSE;

    FOLDERSETTINGS FolderSettings;
    hr = psv->GetCurrentInfo(&FolderSettings);
    if (FAILED_UNEXPECTEDLY(hr))
        return FALSE;

    return ((FolderSettings.fFlags & FWF_DESKTOP) == FWF_DESKTOP);
}

BOOL CDefViewBckgrndMenu::_bCanPaste()
{
    /* If the folder doesn't have a drop target we can't paste */
    CComPtr<IDropTarget> pdt;
    HRESULT hr = m_psf->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget, &pdt));
    if (FAILED(hr))
        return FALSE;

    /* We can only paste if CFSTR_SHELLIDLIST is present in the clipboard */
    CComPtr<IDataObject> pDataObj;
    hr = OleGetClipboard(&pDataObj);
    if (FAILED(hr))
        return FALSE;

    STGMEDIUM medium;
    FORMATETC formatetc;

    /* Set the FORMATETC structure*/
    InitFormatEtc(formatetc, RegisterClipboardFormatW(CFSTR_SHELLIDLIST), TYMED_HGLOBAL);
    hr = pDataObj->GetData(&formatetc, &medium);
    if (FAILED(hr))
        return FALSE;

    ReleaseStgMedium(&medium);
    return TRUE;
}

HWND CDefViewBckgrndMenu::_GetViewWindow()
{
    CComPtr<IShellView> psv;
    HWND hwndSV = NULL;

    if (m_site && SUCCEEDED(IUnknown_QueryService(m_site, SID_SFolderView, IID_PPV_ARG(IShellView, &psv))))
        psv->GetWindow(&hwndSV);
    return hwndSV;
}

void CDefViewBckgrndMenu::_BuildDesktopPart(HMENU hMenuPart)
{
    static const struct { UINT Id; UINT Type; UINT String; } ViewItems[] =
    {
        { FCIDM_SHVIEW_DESKTOPLARGE, MFT_STRING | MFT_RADIOCHECK, IDS_DESKMENU_LARGEICONS },
        { FCIDM_SHVIEW_DESKTOPMEDIUM, MFT_STRING | MFT_RADIOCHECK, IDS_DESKMENU_MEDIUMICONS },
        { FCIDM_SHVIEW_DESKTOPSMALL, MFT_STRING | MFT_RADIOCHECK, IDS_DESKMENU_SMALLICONS },
        { 0, MFT_SEPARATOR, 0 },
        { FCIDM_SHVIEW_AUTOARRANGE, MFT_STRING, IDS_DESKMENU_AUTOARRANGE },
        { FCIDM_SHVIEW_ALIGNTOGRID, MFT_STRING, IDS_DESKMENU_ALIGNTOGRID },
        { 0, MFT_SEPARATOR, 0 },
        { FCIDM_SHVIEW_DESKTOPICONS, MFT_STRING, IDS_DESKMENU_SHOWICONS },
    };
    HMENU hPopup = GetSubMenu(hMenuPart, 0);
    MENUITEMINFOW mii = { sizeof(mii), MIIM_SUBMENU };
    WCHAR szSortBy[64];

    if (GetMenuItemInfoW(hPopup, FCIDM_SHVIEW_VIEW, FALSE, &mii) && mii.hSubMenu)
    {
        while (DeleteMenu(mii.hSubMenu, 0, MF_BYPOSITION))
            ;
        for (UINT i = 0; i < _countof(ViewItems); i++)
        {
            MENUITEMINFOW item = { sizeof(item), MIIM_ID | MIIM_FTYPE | MIIM_STATE };
            WCHAR szText[64];

            item.wID = ViewItems[i].Id;
            item.fType = ViewItems[i].Type;
            item.fState = MFS_ENABLED;
            if (ViewItems[i].String && LoadStringW(shell32_hInstance, ViewItems[i].String, szText, _countof(szText)))
            {
                item.fMask |= MIIM_STRING;
                item.dwTypeData = szText;
            }
            InsertMenuItemW(mii.hSubMenu, i, TRUE, &item);
        }
    }
    mii.fMask = MIIM_FTYPE;
    if (GetMenuItemInfoW(hPopup, 1, TRUE, &mii) && (mii.fType & MFT_SEPARATOR))
        DeleteMenu(hPopup, 1, MF_BYPOSITION);
    mii.fMask = MIIM_SUBMENU;
    if (GetMenuItemInfoW(hPopup, FCIDM_SHVIEW_ARRANGE, FALSE, &mii) && mii.hSubMenu)
    {
        while (DeleteMenu(mii.hSubMenu, 0, MF_BYPOSITION))
            ;
    }
    if (LoadStringW(shell32_hInstance, IDS_DESKMENU_SORTBY, szSortBy, _countof(szSortBy)))
    {
        mii.fMask = MIIM_STRING;
        mii.dwTypeData = szSortBy;
        SetMenuItemInfoW(hPopup, FCIDM_SHVIEW_ARRANGE, FALSE, &mii);
    }
}

UINT CDefViewBckgrndMenu::_AddDesktopBackgroundVerbs(HMENU hMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags)
{
    CComHeapPtr<ITEMIDLIST> pidlDesktop(_ILCreateDesktop());
    CRegKeyHandleArray keys;
    UINT indexMenu = GetMenuItemCount(hMenu);
    HRESULT hr;

    _InsertMenuItemW(hMenu, indexMenu++, TRUE, 0, MFT_SEPARATOR, NULL, MFS_ENABLED);
    m_desktopCM.Release();
    if (!pidlDesktop)
        return 0;
    AddClassKeyToArray(L"DesktopBackground", keys, keys);
    DEFCONTEXTMENU dcm = { _GetViewWindow(), NULL, pidlDesktop, m_psf, 0, NULL, NULL, keys, keys };
    if (FAILED(SHCreateDefaultContextMenu(&dcm, IID_PPV_ARG(IContextMenu, &m_desktopCM))))
        return 0;
    IUnknown_SetSite(m_desktopCM, m_site);
    hr = m_desktopCM->QueryContextMenu(hMenu, indexMenu, idCmdFirst, idCmdLast, uFlags);
    if (FAILED(hr))
    {
        m_desktopCM.Release();
        return 0;
    }
    return LOWORD(hr);
}

HRESULT
CDefViewBckgrndMenu::Initialize(IShellFolder* psf)
{
    m_psf = psf;

    /* Get the context menu of the folder. Do it here because someone may call
       InvokeCommand without calling QueryContextMenu. It is fine if this fails */
    if (FAILED(m_psf->CreateViewObject(NULL, IID_PPV_ARG(IContextMenu, &m_folderCM))))
    {
        CComPtr<IContextMenuCB> pcmcb;
        CComPtr<IPersist> pPersist;
        CLSID clsid;
        WCHAR szClass[6 + CHARS_IN_GUID] = L"CLSID\\";

        if (SUCCEEDED(m_psf->QueryInterface(IID_PPV_ARG(IContextMenuCB, &pcmcb))) &&
            SUCCEEDED(m_psf->QueryInterface(IID_PPV_ARG(IPersist, &pPersist))) &&
            SUCCEEDED(pPersist->GetClassID(&clsid)) &&
            StringFromGUID2(clsid, szClass + 6, CHARS_IN_GUID))
        {
            CRegKeyHandleArray keys;
            AddClassKeyToArray(szClass, keys, keys);
            DEFCONTEXTMENU dcm = { NULL, pcmcb, NULL, m_psf, 0, NULL, NULL, keys, keys };
            SHCreateDefaultContextMenu(&dcm, IID_PPV_ARG(IContextMenu, &m_folderCM));
        }
    }

    return S_OK;
}

HRESULT
WINAPI
CDefViewBckgrndMenu::SetSite(IUnknown *pUnkSite)
{
    m_site = pUnkSite;

    if(m_folderCM)
        IUnknown_SetSite(m_folderCM, pUnkSite);

    return S_OK;
}

HRESULT
WINAPI
CDefViewBckgrndMenu::GetSite(REFIID riid, void **ppvSite)
{
    if (!m_site)
        return E_FAIL;

    return m_site->QueryInterface(riid, ppvSite);
}

HRESULT
WINAPI
CDefViewBckgrndMenu::QueryContextMenu(HMENU hMenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags)
{
    HRESULT hr;
    HMENU hMenuPart;
    UINT cIds = 0;
    BOOL bDesktop = _bIsDesktopBrowserMenu();

    /* This is something the implementations of IContextMenu should never really do.
       However CDefViewBckgrndMenu is more or less an overengineering result, its code could really be part of the
       CDefView. Given this, I think that abusing the interface here is not that bad since only CDefView is the ony
       user of this class. Here we need to do two things to keep things as simple as possible.
       First we want the menu part added by the shell folder to be the first to add so as to make as few id translations
       as possible. Second, we want to add the default part of the background menu without shifted ids, so as
       to let the CDefView fill some parts like filling the arrange modes or checking the view mode. In order
       for that to work we need to save idCmdFirst because our caller will pass id offsets to InvokeCommand.
       This makes it impossible to concatenate the CDefViewBckgrndMenu with other menus since it abuses IContextMenu
       but as stated above, its sole user is CDefView and should really be that way. */
    m_idCmdFirst = idCmdFirst;
    m_LastFolderCMId = 0;
    m_LastDesktopCMId = 0;

    /* Let the shell folder add any items it wants to add in the background context menu */
    if (m_folderCM)
    {
        hr = m_folderCM->QueryContextMenu(hMenu, indexMenu, idCmdFirst, idCmdLast, uFlags);
        if (SUCCEEDED(hr))
        {
            m_LastFolderCMId = LOWORD(hr);
            cIds = m_LastFolderCMId;
        }
        else
        {
            WARN("QueryContextMenu failed!\n");
        }
    }
    else
    {
        WARN("GetUIObjectOf didn't give any context menu!\n");
    }

    /* Load the default part of the background context menu */
    hMenuPart = LoadMenuW(shell32_hInstance, L"MENU_002");
    if (hMenuPart)
    {
        if (bDesktop)
            _BuildDesktopPart(hMenuPart);

        if (!_bCanPaste())
        {
            EnableMenuItem(hMenuPart, FCIDM_SHVIEW_INSERT, MF_BYCOMMAND | MF_GRAYED);
            DeleteMenu(hMenuPart, FCIDM_SHVIEW_INSERTLINK, MF_BYCOMMAND);
        }

        /* merge general background context menu in */
        Shell_MergeMenus(hMenu, GetSubMenu(hMenuPart, 0), indexMenu, 0, idCmdLast, MM_DONTREMOVESEPS | MM_SUBMENUSHAVEIDS | MM_ADDSEPARATOR);
        DestroyMenu(hMenuPart);
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_VIEW, FALSE, L"grid_16_regular");
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_ARRANGE, FALSE, L"arrow_sort_16_regular");
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_BIGICON, FALSE, L"grid_16_regular");
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_SMALLICON, FALSE, L"grid_dots_16_regular");
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_LISTVIEW, FALSE, L"list_16_regular");
        ShellFrame::SetMenuGlyph(hMenu, FCIDM_SHVIEW_REPORTVIEW, FALSE, L"text_bullet_list_ltr_16_regular");
        ShellFrame::SetMenuVerbGlyph(hMenu, FCIDM_SHVIEW_REFRESH, FALSE, L"refresh");
        ShellFrame::SetMenuVerbGlyph(hMenu, FCIDM_SHVIEW_INSERT, FALSE, L"paste");
        ShellFrame::SetMenuVerbGlyph(hMenu, FCIDM_SHVIEW_INSERTLINK, FALSE, L"pastelink");
    }
    else
    {
        ERR("Failed to load menu from resource!\n");
    }

    if (bDesktop && idCmdFirst + cIds < FCIDM_SHVIEW_ARRANGE && idCmdFirst + cIds <= idCmdLast)
    {
        cIds += _AddDesktopBackgroundVerbs(hMenu, idCmdFirst + cIds, min(idCmdLast, FCIDM_SHVIEW_ARRANGE - 1), uFlags);
        m_LastDesktopCMId = cIds;
    }

    HWND hwndSV = _GetViewWindow();
    if (hwndSV)
        SendMessageW(hwndSV, SHV_FILL_BACKGROUND_MENU, (WPARAM)hMenu, 0);

    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, cIds);
}

HRESULT
WINAPI
CDefViewBckgrndMenu::InvokeCommand(LPCMINVOKECOMMANDINFO lpcmi)
{
    UINT idCmd = LOWORD(lpcmi->lpVerb);

    if (HIWORD(lpcmi->lpVerb) && !strcmp(lpcmi->lpVerb, CMDSTR_VIEWLISTA))
    {
        idCmd = FCIDM_SHVIEW_LISTVIEW;
    }
    else if (HIWORD(lpcmi->lpVerb) && !strcmp(lpcmi->lpVerb, CMDSTR_VIEWDETAILSA))
    {
        idCmd = FCIDM_SHVIEW_REPORTVIEW;
    }
    else if (!HIWORD(lpcmi->lpVerb) && m_desktopCM && idCmd >= m_LastFolderCMId && idCmd < m_LastDesktopCMId)
    {
        CMINVOKECOMMANDINFOEX ici = {};
        memcpy(&ici, lpcmi, min(sizeof(ici), (SIZE_T)lpcmi->cbSize));
        ici.lpVerb = MAKEINTRESOURCEA(idCmd - m_LastFolderCMId);
        if (ici.cbSize >= sizeof(ici))
            ici.lpVerbW = MAKEINTRESOURCEW(idCmd - m_LastFolderCMId);
        return m_desktopCM->InvokeCommand((LPCMINVOKECOMMANDINFO)&ici);
    }
    else if(HIWORD(lpcmi->lpVerb) != 0 || idCmd < m_LastFolderCMId)
    {
        if (m_folderCM)
        {
            return m_folderCM->InvokeCommand(lpcmi);
        }
        WARN("m_folderCM is NULL!\n");
        return E_NOTIMPL;
    }
    else
    {
        /* The default part of the background menu doesn't have shifted ids so we need to convert the id offset to the real id */
        idCmd += m_idCmdFirst;
    }

    /* The commands that are handled by the def view are forwarded to it */
    switch (idCmd)
    {
    case FCIDM_SHVIEW_INSERT:
    case FCIDM_SHVIEW_INSERTLINK:
        if (m_folderCM)
        {
            lpcmi->lpVerb = MAKEINTRESOURCEA(idCmd);
            return m_folderCM->InvokeCommand(lpcmi);
        }
        WARN("m_folderCM is NULL!\n");
        return E_NOTIMPL;
    case FCIDM_SHVIEW_BIGICON:
    case FCIDM_SHVIEW_SMALLICON:
    case FCIDM_SHVIEW_LISTVIEW:
    case FCIDM_SHVIEW_REPORTVIEW:
    case FCIDM_SHVIEW_AUTOARRANGE:
    case FCIDM_SHVIEW_SNAPTOGRID:
    case FCIDM_SHVIEW_REFRESH:
    case FCIDM_SHVIEW_ALIGNTOGRID:
    case FCIDM_SHVIEW_DESKTOPLARGE:
    case FCIDM_SHVIEW_DESKTOPMEDIUM:
    case FCIDM_SHVIEW_DESKTOPSMALL:
    case FCIDM_SHVIEW_DESKTOPICONS:
        if (!m_site)
            return E_FAIL;

        /* Get a pointer to the shell browser */
        CComPtr<IShellView> psv;
        HRESULT hr = IUnknown_QueryService(m_site, SID_SFolderView, IID_PPV_ARG(IShellView, &psv));
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;

        HWND hwndSV = NULL;
        if (SUCCEEDED(psv->GetWindow(&hwndSV)))
            SendMessageW(hwndSV, WM_COMMAND, MAKEWPARAM(idCmd, 0), 0);
        return S_OK;
    }

    if (idCmd >= FCIDM_SHVIEWFIRST && idCmd <= FCIDM_SHVIEWLAST && idCmd > FCIDM_SHVIEW_REFRESH)
    {
        HWND hwndSV = _GetViewWindow();
        if (!hwndSV)
            return E_FAIL;
        SendMessageW(hwndSV, WM_COMMAND, MAKEWPARAM(idCmd, 0), 0);
        return S_OK;
    }

    ERR("Got unknown command id %ul\n", LOWORD(lpcmi->lpVerb));
    return E_FAIL;
}

HRESULT
WINAPI
CDefViewBckgrndMenu::GetCommandString(UINT_PTR idCommand, UINT uFlags, UINT *lpReserved, LPSTR lpszName, UINT uMaxNameLen)
{
    static const struct { UINT Id; LPCSTR Verb; } Verbs[] =
    {
        { FCIDM_SHVIEW_VIEW, "view" },
        { FCIDM_SHVIEW_ARRANGE, "arrange" },
        { FCIDM_SHVIEW_REFRESH, "refresh" },
        { FCIDM_SHVIEW_INSERT, "paste" },
        { FCIDM_SHVIEW_INSERTLINK, "pastelink" },
        { FCIDM_SHVIEW_DESKTOPLARGE, "viewlogicaliconslarge" },
        { FCIDM_SHVIEW_DESKTOPMEDIUM, "viewlogicaliconsmedium" },
        { FCIDM_SHVIEW_DESKTOPSMALL, "viewlogicaliconssmall" },
        { FCIDM_SHVIEW_AUTOARRANGE, "arrangeauto" },
        { FCIDM_SHVIEW_ALIGNTOGRID, "arrangeautogrid" },
        { FCIDM_SHVIEW_DESKTOPICONS, "showdesktopicons" },
    };
    UINT idCmd = LOWORD(idCommand);

    if (HIWORD(idCommand))
        return E_INVALIDARG;
    if (idCmd < m_LastFolderCMId)
        return m_folderCM ? m_folderCM->GetCommandString(idCommand, uFlags, lpReserved, lpszName, uMaxNameLen) : E_FAIL;
    if (m_desktopCM && idCmd < m_LastDesktopCMId)
        return m_desktopCM->GetCommandString(idCmd - m_LastFolderCMId, uFlags, lpReserved, lpszName, uMaxNameLen);

    idCmd += m_idCmdFirst;
    for (UINT i = 0; i < _countof(Verbs); i++)
    {
        if (Verbs[i].Id != idCmd)
            continue;
        switch (uFlags)
        {
        case GCS_VALIDATEA:
        case GCS_VALIDATEW:
            return S_OK;
        case GCS_VERBA:
            return StringCchCopyA(lpszName, uMaxNameLen, Verbs[i].Verb);
        case GCS_VERBW:
            return SHAnsiToUnicode(Verbs[i].Verb, (LPWSTR)lpszName, uMaxNameLen) ? S_OK : E_FAIL;
        default:
            return E_NOTIMPL;
        }
    }
    return E_INVALIDARG;
}

HRESULT
WINAPI
CDefViewBckgrndMenu::HandleMenuMsg(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if(m_folderCM)
    {
        CComPtr<IContextMenu2> pfolderCM2;
        HRESULT hr = m_folderCM->QueryInterface(IID_PPV_ARG(IContextMenu2, &pfolderCM2));
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;

        return pfolderCM2->HandleMenuMsg(uMsg, wParam, lParam);
    }

    return E_NOTIMPL;
}

HRESULT
WINAPI
CDefViewBckgrndMenu::HandleMenuMsg2(UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *plResult)
{
    if(m_folderCM)
    {
        CComPtr<IContextMenu3> pfolderCM3;
        HRESULT hr = m_folderCM->QueryInterface(IID_PPV_ARG(IContextMenu3, &pfolderCM3));
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;

        return pfolderCM3->HandleMenuMsg2(uMsg, wParam, lParam, plResult);
    }

    return E_NOTIMPL;
}


HRESULT
CDefViewBckgrndMenu_CreateInstance(IShellFolder* psf, REFIID riid, void **ppv)
{
    return ShellObjectCreatorInit<CDefViewBckgrndMenu>(psf, riid, ppv);
}
