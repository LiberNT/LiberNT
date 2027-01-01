/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The view of a file system folder: its objects, its menu and what desktop.ini changes on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

static HRESULT CreateOwnView(PCWSTR Path, PCIDLIST_ABSOLUTE Root, REFIID Interface, void **Object)
{
    CComPtr<IPersistFolder> Folder;
    CLSID Class;
    HRESULT hr;

    if (!Path || !Root || !(_ILGetFileAttributes(ILFindLastID(Root), NULL, 0) & FS_CUSTOMIZED))
        return E_FAIL;
    hr = FsDirectoryClass(Path, L"UICLSID", &Class);
    if (SUCCEEDED(hr))
        hr = SHCoCreateInstance(NULL, &Class, NULL, IID_PPV_ARG(IPersistFolder, &Folder));
    if (SUCCEEDED(hr))
        hr = Folder->Initialize(Root);
    return SUCCEEDED(hr) ? Folder->QueryInterface(Interface, Object) : hr;
}

HRESULT WINAPI CFSFolder::CreateViewObject(HWND hwndOwner, REFIID riid, LPVOID *ppvOut)
{
    const BOOL DropTarget = IsEqualIID(riid, IID_IDropTarget);
    HRESULT hr;

    if (!ppvOut)
        return E_INVALIDARG;
    *ppvOut = NULL;

    if (IsEqualIID(riid, IID_IContextMenu))
    {
        CRegKeyHandleArray Classes;
        DEFCONTEXTMENU Menu = { hwndOwner, this, m_pidlRoot, this };

        AddClassKeyToArray(L"Directory\\Background", Classes, Classes);
        Menu.cKeys = Classes.cKeys;
        Menu.aKeys = Classes.hKeys;
        return SHCreateDefaultContextMenu(&Menu, riid, ppvOut);
    }
    if (!DropTarget && !IsEqualIID(riid, IID_IShellView))
        return E_INVALIDARG;

    if (SUCCEEDED(CreateOwnView(m_sPathTarget, m_pidlRoot, riid, ppvOut)))
        return S_OK;
    if (DropTarget)
        return CFSDropTarget_CreateInstance(m_sPathTarget, riid, ppvOut);

    CComPtr<CFSFolderViewCB> sfviewcb;
    hr = ShellObjectCreator(sfviewcb);
    if (FAILED(hr))
        return hr;
    sfviewcb->Initialize(this);
    SFV_CREATE sfvparams = { sizeof(SFV_CREATE), this, NULL, sfviewcb };
    return SHCreateShellFolderView(&sfvparams, reinterpret_cast<IShellView **>(ppvOut));
}

HRESULT WINAPI CFSFolder::CallBack(IShellFolder *psf, HWND hwndOwner, IDataObject *pdtobj, UINT uMsg, WPARAM wParam,
                                   LPARAM lParam)
{
    enum { PropertiesCommand };

    if (!pdtobj && uMsg == DFM_INVOKECOMMAND && wParam == PropertiesCommand)
        return SHELL_ShowItemIDListProperties(m_pidlRoot);
    if (!pdtobj && uMsg == DFM_MERGECONTEXTMENU)
    {
        QCMINFO *Info = reinterpret_cast<QCMINFO *>(lParam);
        HMENU Added = CreatePopupMenu();

        if (!Added)
            return HRESULT_FROM_WIN32(GetLastError());
        _InsertMenuItemW(Added, 0, TRUE, PropertiesCommand, MFT_STRING, MAKEINTRESOURCEW(IDS_PROPERTIES), MFS_ENABLED);
        Info->idCmdFirst = Shell_MergeMenus(Info->hmenu, Added, Info->indexMenu, Info->idCmdFirst, Info->idCmdLast,
                                            MM_ADDSEPARATOR);
        DestroyMenu(Added);
        return S_OK;
    }
    return SHELL32_DefaultContextMenuCallBack(psf, pdtobj, uMsg);
}

static HBITMAP LoadBackground(PCWSTR File)
{
    CComPtr<IStream> Stream;
    CComPtr<IPicture> Picture;
    OLE_HANDLE Handle;

    if (FAILED(SHCreateStreamOnFileEx(File, STGM_READ, FILE_ATTRIBUTE_NORMAL, FALSE, NULL, &Stream)) ||
        FAILED(OleLoadPicture(Stream, 0, FALSE, IID_PPV_ARG(IPicture, &Picture))) ||
        FAILED(Picture->get_Handle(&Handle)))
    {
        return NULL;
    }
    return static_cast<HBITMAP>(CopyImage(UlongToHandle(Handle), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
}

static BOOL IconAreaEntry(PCWSTR File, PCWSTR Entry, PWSTR Text, DWORD Count)
{
    GetPrivateProfileStringW(L"{BE098140-A513-11D0-A3A4-00C04FD706EC}", Entry, L"", Text, Count, File);
    StrTrimW(Text, L" \t\n\r\f\v");
    return Text[0] != UNICODE_NULL;
}

static COLORREF IconAreaColor(PCWSTR File, PCWSTR Entry)
{
    WCHAR Text[64], *End;
    COLORREF Color;

    if (!IconAreaEntry(File, Entry, Text, _countof(Text)))
        return CLR_INVALID;
    Color = wcstol(Text, &End, 0) & 0xFFFFFF;
    return *End ? CLR_INVALID : Color;
}

HRESULT WINAPI CFSFolder::GetCustomViewInfo(ULONG unknown, SFVM_CUSTOMVIEWINFO_DATA *data)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH], Text[MAX_PATH], Image[MAX_PATH];

    if (!data)
        return E_POINTER;
    if (data->cbSize != sizeof(*data))
        return E_INVALIDARG;
    data->clrText = data->clrTextBack = CLR_INVALID;
    data->hbmBack = NULL;

    if (!SHGetPathFromIDListW(m_pidlRoot, Folder) || !PathIsDirectoryW(Folder))
        return E_INVALIDARG;
    /* Another computer does not choose what is loaded here */
    if (PathIsNetworkPathW(Folder))
        return E_ACCESSDENIED;
    if (!PathCombineW(File, Folder, L"desktop.ini"))
        return FS_E_PATH_TOO_LONG;

    if (IconAreaEntry(File, L"IconArea_Image", Text, _countof(Text)) && PathCombineW(Image, Folder, Text))
        data->hbmBack = LoadBackground(Image);
    data->clrText = IconAreaColor(File, L"IconArea_Text");
    data->clrTextBack = IconAreaColor(File, L"IconArea_TextBackground");
    return data->hbmBack || data->clrText != CLR_INVALID || data->clrTextBack != CLR_INVALID ? S_OK : E_FAIL;
}

HRESULT WINAPI CFSFolder::MessageSFVCB(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == SFVM_GET_CUSTOMVIEWINFO)
        return GetCustomViewInfo((ULONG)wParam, reinterpret_cast<SFVM_CUSTOMVIEWINFO_DATA *>(lParam));
    if (uMsg == SFVM_GETCOMMANDDIR && m_sPathTarget)
        return StringCchCopyW(reinterpret_cast<PWSTR>(lParam), wParam, m_sPathTarget);
    return E_NOTIMPL;
}

HRESULT WINAPI CFSFolder::GetFolderType(FOLDERTYPEID *pftid)
{
    static const struct
    {
        const KNOWNFOLDERID *pkfid;
        const FOLDERTYPEID *pftid;
    } s_KnownTypes[] =
    {
        { &FOLDERID_Documents, &FOLDERTYPEID_Documents },
        { &FOLDERID_PublicDocuments, &FOLDERTYPEID_Documents },
        { &FOLDERID_Pictures, &FOLDERTYPEID_Pictures },
        { &FOLDERID_PublicPictures, &FOLDERTYPEID_Pictures },
        { &FOLDERID_Music, &FOLDERTYPEID_Music },
        { &FOLDERID_PublicMusic, &FOLDERTYPEID_Music },
        { &FOLDERID_Videos, &FOLDERTYPEID_Videos },
        { &FOLDERID_PublicVideos, &FOLDERTYPEID_Videos },
        { &FOLDERID_Contacts, &FOLDERTYPEID_Contacts },
    };
    static const struct
    {
        LPCWSTR pszName;
        const FOLDERTYPEID *pftid;
    } s_NamedTypes[] =
    {
        { L"Generic", &FOLDERTYPEID_Generic },
        { L"Documents", &FOLDERTYPEID_Documents },
        { L"Pictures", &FOLDERTYPEID_Pictures },
        { L"Music", &FOLDERTYPEID_Music },
        { L"Videos", &FOLDERTYPEID_Videos },
        { L"Contacts", &FOLDERTYPEID_Contacts },
    };
    WCHAR szIni[MAX_PATH], szType[64];

    if (!pftid)
        return E_POINTER;
    *pftid = FOLDERTYPEID_Generic;
    if (!m_sPathTarget)
        return S_OK;

    if (PathCombineW(szIni, m_sPathTarget, L"desktop.ini") &&
        GetPrivateProfileStringW(L"ViewState", L"FolderType", L"", szType, _countof(szType), szIni))
    {
        for (UINT i = 0; i < _countof(s_NamedTypes); i++)
        {
            if (!_wcsicmp(szType, s_NamedTypes[i].pszName))
            {
                *pftid = *s_NamedTypes[i].pftid;
                return S_OK;
            }
        }
    }

    for (UINT i = 0; i < _countof(s_KnownTypes); i++)
    {
        CComHeapPtr<WCHAR> pszKnown;
        if (SUCCEEDED(SHGetKnownFolderPath(*s_KnownTypes[i].pkfid, KF_FLAG_DONT_VERIFY, NULL, &pszKnown)) &&
            !_wcsicmp(pszKnown, m_sPathTarget))
        {
            *pftid = *s_KnownTypes[i].pftid;
            break;
        }
    }
    return S_OK;
}
