/*
 *    Network Places (Neighbourhood) folder
 *
 *    Copyright 1997                Marcus Meissner
 *    Copyright 1998, 1999, 2002    Juergen Schmied
 *    Copyright 2003              Mike McCormack for Codeweavers
 *    Copyright 2009              Andrew Hill
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <precomp.h>
#include <propkey.h>
#include "netconnect.h"
#include "netstate.h"

WINE_DEFAULT_DEBUG_CHANNEL (shell);

/* an item is the network name of a server or a share, and its comment when it has one */
static LPITEMIDLIST NetItemCreate(PCWSTR Name, PCWSTR Comment = NULL)
{
    size_t cbName = (wcslen(Name) + 1) * sizeof(WCHAR);
    size_t cbComment = Comment && Comment[0] ? (wcslen(Comment) + 1) * sizeof(WCHAR) : 0;
    size_t cbItem = sizeof(WORD) + cbName + cbComment;

    if (cbItem > 0xFFFF)
        return NULL;
    LPITEMIDLIST pidl = (LPITEMIDLIST)SHAlloc(cbItem + sizeof(WORD));
    if (!pidl)
        return NULL;
    pidl->mkid.cb = (USHORT)cbItem;
    CopyMemory(pidl->mkid.abID, Name, cbName);
    if (cbComment)
        CopyMemory(pidl->mkid.abID + cbName, Comment, cbComment);
    ZeroMemory((PBYTE)pidl + cbItem, sizeof(WORD));
    return pidl;
}

static PCWSTR NetItemName(PCUIDLIST_RELATIVE pidl)
{
    if (!pidl || pidl->mkid.cb < sizeof(WORD) + 4 * sizeof(WCHAR) || (pidl->mkid.cb & 1))
        return NULL;
    PCWSTR Name = (PCWSTR)pidl->mkid.abID;
    size_t cch = (pidl->mkid.cb - sizeof(WORD)) / sizeof(WCHAR);
    if (Name[0] != L'\\' || Name[1] != L'\\' || Name[cch - 1] != 0)
        return NULL;
    return Name;
}

static PCWSTR NetItemComment(PCUIDLIST_RELATIVE pidl)
{
    PCWSTR Name = NetItemName(pidl);
    size_t cch = Name ? wcslen(Name) + 1 : 0;
    return cch && cch < (pidl->mkid.cb - sizeof(WORD)) / sizeof(WCHAR) ? Name + cch : L"";
}

static PCWSTR NetItemLeaf(PCWSTR Name)
{
    PCWSTR Share = wcschr(Name + 2, L'\\');
    return Share ? Share + 1 : Name + 2;
}

static HRESULT NetTextToVariant(PCWSTR Text, VARIANT *pv)
{
    V_BSTR(pv) = SysAllocString(Text);
    if (!V_BSTR(pv))
        return E_OUTOFMEMORY;
    V_VT(pv) = VT_BSTR;
    return S_OK;
}

/***********************************************************************
*   IShellFolder implementation
*/

HRESULT CNetFolderExtractIcon_CreateInstance(LPCITEMIDLIST pidl, REFIID riid, LPVOID * ppvOut)
{
    CComPtr<IDefaultExtractIconInit> initIcon;
    HRESULT hr = SHCreateDefaultExtractIcon(IID_PPV_ARG(IDefaultExtractIconInit, &initIcon));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    PCWSTR Name = NetItemName(pidl);
    initIcon->SetNormalIcon(swShell32Name, Name && NetIsServerName(Name) ? -IDI_SHELL_MY_COMPUTER : -IDI_SHELL_NETWORK_FOLDER);

    return initIcon->QueryInterface(riid, ppvOut);
}

HRESULT CALLBACK NetFolderMenuCallback(IShellFolder *psf,
                                       HWND         hwnd,
                                       IDataObject  *pdtobj,
                                       UINT         uMsg,
                                       WPARAM       wParam,
                                       LPARAM       lParam)
{
    return SHELL32_DefaultContextMenuCallBack(psf, pdtobj, uMsg);
}

class CNetFolderEnum :
    public CEnumIDListBase
{
    public:
        HRESULT WINAPI Initialize(HWND hwndOwner, DWORD dwFlags, PCWSTR Server);

        BEGIN_COM_MAP(CNetFolderEnum)
        COM_INTERFACE_ENTRY_IID(IID_IEnumIDList, IEnumIDList)
        END_COM_MAP()

    private:
        BOOL AddItem(PCWSTR Name, PCWSTR Comment);
        void AddServers(LPNETRESOURCEW Container);
        HRESULT AddShares(HWND hwndOwner, PCWSTR Server);
};

static const shvheader NetworkPlacesSFHeader[] = {
    {IDS_SHV_COLUMN_NAME, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 30},
    {IDS_SHV_COLUMN_TYPE, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 30},
    {IDS_SHV_COLUMN_COMMENTS, SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT, LVCFMT_LEFT, 30}
};

#define COLUMN_NAME          0
#define COLUMN_TYPE          1
#define COLUMN_COMMENTS      2

#define NETWORKPLACESSHELLVIEWCOLUMNS 3

#define NET_SERVER_ATTRIBUTES (SFGAO_CANLINK | SFGAO_READONLY | SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_FILESYSANCESTOR | \
                               SFGAO_STORAGEANCESTOR)
#define NET_SHARE_ATTRIBUTES (SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_STORAGE | SFGAO_HASPROPSHEET | SFGAO_DROPTARGET | \
                              SFGAO_FILESYSTEM | SFGAO_FOLDER | SFGAO_HASSUBFOLDER | SFGAO_FILESYSANCESTOR | \
                              SFGAO_STORAGEANCESTOR)

BOOL CNetFolderEnum::AddItem(PCWSTR Name, PCWSTR Comment)
{
    LPITEMIDLIST pidl = NetItemCreate(Name, Comment);

    return pidl && AddToEnumList(pidl);
}

void CNetFolderEnum::AddServers(LPNETRESOURCEW Container)
{
    CHeapPtr<BYTE, CComAllocator> Buffer;
    DWORD Size = 0x4000, Error;
    HANDLE hEnum;

    if (!Buffer.Allocate(Size))
        return;
    Error = WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_DISK, 0, Container, &hEnum);
    if (Error != WN_SUCCESS)
    {
        WARN("WNetOpenEnumW() failed: %lu\n", Error);
        return;
    }
    for (;;)
    {
        LPNETRESOURCEW Resource = (LPNETRESOURCEW)(PBYTE)Buffer;
        DWORD Count = (DWORD)-1, cb = Size;

        Error = WNetEnumResourceW(hEnum, &Count, Resource, &cb);
        if (Error == WN_MORE_DATA && cb > Size)
        {
            if (!Buffer.Reallocate(cb))
                break;
            Size = cb;
            continue;
        }
        if (Error != WN_SUCCESS)
            break;
        for (; Count; Count--, Resource++)
        {
            if (Resource->dwDisplayType == RESOURCEDISPLAYTYPE_SERVER)
                AddItem(Resource->lpRemoteName, Resource->lpComment);
            else if (Resource->dwUsage & RESOURCEUSAGE_CONTAINER)
                AddServers(Resource);
            else if (Resource->lpRemoteName)
                AddItem(Resource->lpRemoteName, Resource->lpComment);
        }
    }
    WNetCloseEnum(hEnum);
}

HRESULT CNetFolderEnum::AddShares(HWND hwndOwner, PCWSTR Server)
{
    WCHAR Name[MAX_PATH];
    PSHARE_INFO_1 Shares;
    DWORD Count, Error;

    Error = NetListShares(hwndOwner, Server, &Shares, &Count);
    if (Error != NO_ERROR && Error != ERROR_MORE_DATA)
    {
        if (hwndOwner && Error != ERROR_CANCELLED)
            NetShowError(hwndOwner, Server, Error);
        return HRESULT_FROM_WIN32(Error);
    }
    for (DWORD i = 0; i < Count; i++)
    {
        size_t cch = wcslen(Shares[i].shi1_netname);

        if (Shares[i].shi1_type != STYPE_DISKTREE || !cch || Shares[i].shi1_netname[cch - 1] == L'$')
            continue;
        if (SUCCEEDED(StringCchPrintfW(Name, _countof(Name), L"%s\\%s", Server, Shares[i].shi1_netname)))
            AddItem(Name, Shares[i].shi1_remark);
    }
    if (Shares)
        NetApiBufferFree(Shares);
    return S_OK;
}

HRESULT WINAPI CNetFolderEnum::Initialize(HWND hwndOwner, DWORD dwFlags, PCWSTR Server)
{
    TRACE("(%p)->(flags=0x%08x server=%s)\n", this, dwFlags, debugstr_w(Server));

    if (!(dwFlags & SHCONTF_FOLDERS))
        return S_OK;
    if (Server[0])
        return AddShares(hwndOwner, Server);
    AddServers(NULL);
    return S_OK;
}

/**************************************************************************
 * CNetFolder background context menu
 */
static HRESULT CALLBACK CNetFolderBackgroundMenuCB(IShellFolder *psf, HWND hwnd, IDataObject *pdtobj,
                                                   UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    enum { IDC_PROPERTIES };
    if (uMsg == DFM_INVOKECOMMAND && wParam == IDC_PROPERTIES)
    {
        return SHELL_ExecuteControlPanelCPL(hwnd, L"ncpa.cpl") ? S_OK : E_FAIL;
    }
    else if (uMsg == DFM_MERGECONTEXTMENU) // TODO: DFM_MERGECONTEXTMENU_BOTTOM
    {
        QCMINFO *pqcminfo = (QCMINFO*)lParam;
        HMENU hpopup = CreatePopupMenu();
        _InsertMenuItemW(hpopup, 0, TRUE, IDC_PROPERTIES, MFT_STRING, MAKEINTRESOURCEW(IDS_PROPERTIES), MFS_ENABLED);
        pqcminfo->idCmdFirst = Shell_MergeMenus(pqcminfo->hmenu, hpopup, pqcminfo->indexMenu, pqcminfo->idCmdFirst, pqcminfo->idCmdLast, MM_ADDSEPARATOR);
        DestroyMenu(hpopup);
        return S_OK;
    }
    return SHELL32_DefaultContextMenuCallBack(psf, pdtobj, uMsg);
}

/**************************************************************************
 * CNetFolder
 */

HRESULT WINAPI CNetFolder::CallBack(IShellFolder *psf, HWND hwndOwner, IDataObject *pdtobj, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return CNetFolderBackgroundMenuCB(psf, hwndOwner, pdtobj, uMsg, wParam, lParam);
}

CNetFolder::CNetFolder()
{
    pidlRoot = NULL;
    m_Server[0] = 0;
}

CNetFolder::~CNetFolder()
{
    if (pidlRoot)
        SHFree(pidlRoot);
}

/**************************************************************************
*    CNetFolder::ParseDisplayName
*/
HRESULT WINAPI CNetFolder::ParseDisplayName(HWND hwndOwner, LPBC pbcReserved, LPOLESTR lpszDisplayName,
        DWORD *pchEaten, PIDLIST_RELATIVE *ppidl, DWORD *pdwAttributes)
{
    WCHAR Root[MAX_PATH], Server[MAX_PATH];
    CStringW FullName;
    PCWSTR Rest;
    HRESULT hr;

    TRACE("(%p)->(HWND=%p,%p,%s,%p,pidl=%p,%p)\n", this, hwndOwner, pbcReserved, debugstr_w(lpszDisplayName),
          pchEaten, ppidl, pdwAttributes);

    if (!ppidl)
        return E_INVALIDARG;
    *ppidl = NULL;
    if (!lpszDisplayName)
        return E_INVALIDARG;
    if (pchEaten)
        *pchEaten = 0;        /* strange but like the original */

    if (m_Server[0] && !PathIsUNCW(lpszDisplayName))
        FullName.Format(L"%s\\%s", m_Server, lpszDisplayName);
    else
        FullName = lpszDisplayName;
    if (!NetSplitName(FullName, Root, _countof(Root), &Rest))
        return E_INVALIDARG;
    StringCchCopyNW(Server, _countof(Server), Root, 2 + wcscspn(Root + 2, L"\\"));
    if (m_Server[0] && (lstrcmpiW(Server, m_Server) || NetIsServerName(Root)))
        return E_INVALIDARG;

    if (SHIsFileSysBindCtx(pbcReserved, NULL) != S_OK)
    {
        if (NetIsServerName(Root))
        {
            DWORD Error = NetFindServer(Root);
            if (Error != NO_ERROR)
                return HRESULT_FROM_WIN32(Error);
        }
        else if (GetFileAttributesW(Root) == INVALID_FILE_ATTRIBUTES)
        {
            DWORD Error = GetLastError();
            return HRESULT_FROM_WIN32(Error == ERROR_BAD_NETPATH ? ERROR_BAD_NET_NAME : Error);
        }
    }

    CComHeapPtr<ITEMIDLIST> pidl(NetItemCreate(m_Server[0] ? Root : Server));
    if (!pidl)
        return E_OUTOFMEMORY;
    if (!m_Server[0] && !NetIsServerName(Root))
    {
        CComHeapPtr<ITEMIDLIST> pidlShare(NetItemCreate(Root));
        if (!pidlShare)
            return E_OUTOFMEMORY;
        hr = SHILAppend(pidlShare.Detach(), &pidl.m_pData);
        if (FAILED(hr))
            return hr;
    }
    if (Rest[0])
    {
        CComPtr<IShellFolder> psfShare;
        CComHeapPtr<ITEMIDLIST> pidlRest;

        hr = BindToObject(pidl, pbcReserved, IID_PPV_ARG(IShellFolder, &psfShare));
        if (SUCCEEDED(hr))
            hr = psfShare->ParseDisplayName(hwndOwner, pbcReserved, const_cast<PWSTR>(Rest), NULL, &pidlRest, pdwAttributes);
        if (SUCCEEDED(hr))
            hr = SHILAppend(pidlRest.Detach(), &pidl.m_pData);
        if (FAILED(hr))
            return hr;
    }
    else if (pdwAttributes)
    {
        PCUITEMID_CHILD pidlLast = ILFindLastID(pidl);
        if (*pdwAttributes)
            GetAttributesOf(1, &pidlLast, pdwAttributes);
    }
    *ppidl = pidl.Detach();
    return S_OK;
}

/**************************************************************************
*        CNetFolder::EnumObjects
*/
HRESULT WINAPI CNetFolder::EnumObjects(HWND hwndOwner, DWORD dwFlags, LPENUMIDLIST *ppEnumIDList)
{
    return ShellObjectCreatorInit<CNetFolderEnum>(hwndOwner, dwFlags, (PCWSTR)m_Server, IID_PPV_ARG(IEnumIDList, ppEnumIDList));
}

/**************************************************************************
*        CNetFolder::BindToObject
*/
HRESULT WINAPI CNetFolder::BindToObject(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut)
{
    PERSIST_FOLDER_TARGET_INFO pfti = {0};
    PCWSTR Name = NetItemName(pidl);

    if (!Name)
        return E_INVALIDARG;
    if (NetIsServerName(Name))
        return SHELL32_BindToSF(pidlRoot, NULL, pidl, &CLSID_NetworkPlaces, riid, ppvOut);
    pfti.dwAttributes = -1;
    pfti.csidl = -1;
    StringCchCopyW(pfti.szTargetParsingName, _countof(pfti.szTargetParsingName), Name);
    return SHELL32_BindToSF(pidlRoot, &pfti, pidl, &CLSID_ShellFSFolder, riid, ppvOut);
}

/**************************************************************************
*    CNetFolder::BindToStorage
*/
HRESULT WINAPI CNetFolder::BindToStorage(PCUIDLIST_RELATIVE pidl, LPBC pbcReserved, REFIID riid, LPVOID *ppvOut)
{
    FIXME("(%p)->(pidl=%p,%p,%s,%p) stub\n", this,
          pidl, pbcReserved, shdebugstr_guid (&riid), ppvOut);

    *ppvOut = NULL;
    return E_NOTIMPL;
}

/**************************************************************************
*     CNetFolder::CompareIDs
*/

HRESULT WINAPI CNetFolder::CompareIDs(LPARAM lParam, PCUIDLIST_RELATIVE pidl1, PCUIDLIST_RELATIVE pidl2)
{
    PCWSTR Name1 = NetItemName(pidl1), Name2 = NetItemName(pidl2);

    if (!Name1 || !Name2)
        return E_INVALIDARG;
    int Result = lstrcmpiW(Name1, Name2);
    if (Result && LOWORD(lParam) == COLUMN_NAME)
        Result = StrCmpLogicalW(Name1, Name2);
    else if (Result && LOWORD(lParam) == COLUMN_COMMENTS)
        Result = StrCmpLogicalW(NetItemComment(pidl1), NetItemComment(pidl2));
    if (Result)
        return MAKE_COMPARE_HRESULT(Result);
    return SHELL32_CompareChildren(this, lParam, pidl1, pidl2);
}

/**************************************************************************
*    CNetFolder::CreateViewObject
*/
HRESULT WINAPI CNetFolder::CreateViewObject(HWND hwndOwner, REFIID riid, LPVOID *ppvOut)
{
    CComPtr<IShellView> pShellView;
    HRESULT hr = E_INVALIDARG;

    TRACE("(%p)->(hwnd=%p,%s,%p)\n", this,
          hwndOwner, shdebugstr_guid (&riid), ppvOut);

    if (!ppvOut)
        return hr;

    *ppvOut = NULL;

    if (IsEqualIID(riid, IID_IDropTarget))
    {
        WARN("IDropTarget not implemented\n");
        hr = E_NOTIMPL;
    }
    else if (IsEqualIID(riid, IID_IContextMenu))
    {
        hr = E_NOINTERFACE;
    }
    else if (IsEqualIID(riid, IID_IShellView))
    {
            CComPtr<CNetFolderViewCB> Callback;
            hr = ShellObjectCreator(Callback);
            if (SUCCEEDED(hr))
            {
                SFV_CREATE sfvparams = {sizeof(SFV_CREATE), this, NULL, Callback};
                hr = SHCreateShellFolderView(&sfvparams, (IShellView**)ppvOut);
            }
    }
    TRACE("-- (%p)->(interface=%p)\n", this, ppvOut);
    return hr;
}

/**************************************************************************
*  CNetFolder::GetAttributesOf
*/
HRESULT WINAPI CNetFolder::GetAttributesOf(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, DWORD *rgfInOut)
{
    static const DWORD dwNetworkAttributes =
        SFGAO_STORAGE | SFGAO_HASPROPSHEET | SFGAO_STORAGEANCESTOR | SFGAO_FILESYSANCESTOR | SFGAO_FOLDER |
        SFGAO_HASSUBFOLDER | SFGAO_CANRENAME | SFGAO_CANDELETE;

    TRACE("(%p)->(cidl=%d apidl=%p mask=%p (0x%08x))\n", this, cidl, apidl, rgfInOut, rgfInOut ? *rgfInOut : 0);

    if (!rgfInOut || (cidl && !apidl))
        return E_INVALIDARG;
    if (*rgfInOut == 0)
        *rgfInOut = ~0;
    if (cidl == 0)
        *rgfInOut &= m_Server[0] ? NET_SERVER_ATTRIBUTES : dwNetworkAttributes;
    for (UINT i = 0; i < cidl; i++)
    {
        PCWSTR Name = NetItemName(apidl[i]);

        if (!Name)
            return E_INVALIDARG;
        *rgfInOut &= NetIsServerName(Name) ? NET_SERVER_ATTRIBUTES : NET_SHARE_ATTRIBUTES;
    }
    *rgfInOut &= ~SFGAO_VALIDATE;   /* some apps depend on that */
    return S_OK;
}

/**************************************************************************
*    CNetFolder::GetUIObjectOf
*
* PARAMETERS
*  hwndOwner [in]  Parent window for any output
*  cidl      [in]  array size
*  apidl     [in]  simple pidl array
*  riid      [in]  Requested Interface
*  prgfInOut [   ] reserved
*  ppvObject [out] Resulting Interface
*
*/
HRESULT WINAPI CNetFolder::GetUIObjectOf(HWND hwndOwner, UINT cidl, PCUITEMID_CHILD_ARRAY apidl, REFIID riid,
        UINT * prgfInOut, LPVOID * ppvOut)
{
    LPVOID pObj = NULL;
    HRESULT hr = E_INVALIDARG;

    TRACE("(%p)->(%p,%u,apidl=%p,%s,%p,%p)\n", this,
          hwndOwner, cidl, apidl, shdebugstr_guid (&riid), prgfInOut, ppvOut);

    if (!ppvOut)
        return hr;

    *ppvOut = NULL;

    if (IsEqualIID(riid, IID_IContextMenu) && (cidl >= 1))
    {
        CRegKeyHandleArray keys;
        IContextMenu * pCm = NULL;
        AddClassKeyToArray(L"Folder", keys, keys);
        hr = CDefFolderMenu_Create2(pidlRoot, hwndOwner, cidl, apidl, this, NetFolderMenuCallback, keys, keys, &pCm);
        pObj = pCm;
    }
    else if (IsEqualIID(riid, IID_IDataObject) && (cidl >= 1))
    {
        IDataObject * pDo = NULL;
        hr = IDataObject_Constructor (hwndOwner, pidlRoot, apidl, cidl, TRUE, &pDo);
        pObj = pDo;
    }
    else if ((IsEqualIID(riid, IID_IExtractIconA) || IsEqualIID(riid, IID_IExtractIconW)) && (cidl == 1))
    {
        hr = CNetFolderExtractIcon_CreateInstance(apidl[0], riid, &pObj);
    }
    else if (IsEqualIID(riid, IID_IDropTarget) && (cidl >= 1))
    {
        IDropTarget * pDt = NULL;
        hr = this->QueryInterface(IID_PPV_ARG(IDropTarget, &pDt));
        pObj = pDt;
    }
    else
        hr = E_NOINTERFACE;

    if (SUCCEEDED(hr) && !pObj)
        hr = E_OUTOFMEMORY;

    *ppvOut = pObj;
    TRACE("(%p)->hr=0x%08x\n", this, hr);
    return hr;
}

/**************************************************************************
*    CNetFolder::GetDisplayNameOf
*
*/
HRESULT WINAPI CNetFolder::GetDisplayNameOf(PCUITEMID_CHILD pidl, DWORD dwFlags, LPSTRRET strRet)
{
    PCWSTR Name = NetItemName(pidl), Leaf;

    if (!strRet || !Name)
        return E_INVALIDARG;
    if (!_ILIsPidlSimple(pidl))
        return SHELL32_GetDisplayNameOfChild(this, pidl, dwFlags, strRet);
    Leaf = NetItemLeaf(Name);
    if (dwFlags & SHGDN_INFOLDER)
        return SHSetStrRet(strRet, NetIsServerName(Name) && (dwFlags & SHGDN_FORPARSING) ? Name : Leaf);
    if (dwFlags & (SHGDN_FORPARSING | SHGDN_FORADDRESSBAR))
        return SHSetStrRet(strRet, Name);
    if ((dwFlags & SHGDN_FOREDITING) || NetIsServerName(Name))
        return SHSetStrRet(strRet, Leaf);

    CStringW Text;
    Text.Format(L"%s (%.*s)", Leaf, (int)(Leaf - Name - 1), Name);
    return SHSetStrRet(strRet, Text);
}

/**************************************************************************
*  CNetFolder::SetNameOf
*  Changes the name of a file object or subfolder, possibly changing its item
*  identifier in the process.
*
* PARAMETERS
*  hwndOwner [in]  Owner window for output
*  pidl      [in]  simple pidl of item to change
*  lpszName  [in]  the items new display name
*  dwFlags   [in]  SHGNO formatting flags
*  ppidlOut  [out] simple pidl returned
*/
HRESULT WINAPI CNetFolder::SetNameOf(HWND hwndOwner, PCUITEMID_CHILD pidl,    /*simple pidl */
                                     LPCOLESTR lpName, DWORD dwFlags, PITEMID_CHILD *pPidlOut)
{
    FIXME("(%p)->(%p,pidl=%p,%s,%u,%p)\n", this,
          hwndOwner, pidl, debugstr_w (lpName), dwFlags, pPidlOut);
    return E_FAIL;
}

HRESULT WINAPI CNetFolder::GetDefaultSearchGUID(GUID *pguid)
{
    FIXME("(%p)\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CNetFolder::EnumSearches(IEnumExtraSearch ** ppenum)
{
    FIXME("(%p)\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CNetFolder::GetDefaultColumn (DWORD dwRes, ULONG *pSort, ULONG *pDisplay)
{
    TRACE("(%p)\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CNetFolder::GetDefaultColumnState(UINT iColumn, SHCOLSTATEF *pcsFlags)
{
    TRACE("(%p)\n", this);

    if (!pcsFlags || iColumn >= NETWORKPLACESSHELLVIEWCOLUMNS)
        return E_INVALIDARG;
    *pcsFlags = NetworkPlacesSFHeader[iColumn].colstate;
    return S_OK;
}

HRESULT WINAPI CNetFolder::GetDetailsEx(PCUITEMID_CHILD pidl, const SHCOLUMNID *pscid, VARIANT *pv)
{
    PCWSTR Name = NetItemName(pidl);
    WCHAR Status[128] = L"";
    NET_STATE State;

    if (!pscid || !pv || !Name)
        return E_INVALIDARG;
    VariantInit(pv);
    if (IsEqualPropertyKey(*pscid, PKEY_Comment))
        return NetTextToVariant(NetItemComment(pidl), pv);
    if (IsEqualPropertyKey(*pscid, PKEY_FreeSpace) || IsEqualPropertyKey(*pscid, PKEY_Capacity))
    {
        if (NetIsServerName(Name) || !NetGetState(Name, &State) || !State.TotalBytes)
            return S_FALSE;
        V_VT(pv) = VT_UI8;
        V_UI8(pv) = IsEqualPropertyKey(*pscid, PKEY_Capacity) ? State.TotalBytes : State.FreeBytes;
        return S_OK;
    }
    if (IsEqualPropertyKey(*pscid, PKEY_Status) && NetIsServerName(Name))
    {
        if (!NetGetState(Name, &State) || State.Reach == NetReachUnknown)
            return S_FALSE;
        LoadStringW(shell32_hInstance, State.Reach == NetReachOnline ? IDS_NETWORK_ONLINE : IDS_NETWORK_NOT_REACHABLE,
                    Status, _countof(Status));
        return NetTextToVariant(Status, pv);
    }
    return E_NOTIMPL;
}

HRESULT WINAPI CNetFolder::GetDetailsOf(PCUITEMID_CHILD pidl, UINT iColumn, SHELLDETAILS *psd)
{
    if (iColumn >= NETWORKPLACESSHELLVIEWCOLUMNS)
        return E_FAIL;

    psd->fmt = NetworkPlacesSFHeader[iColumn].fmt;
    psd->cxChar = NetworkPlacesSFHeader[iColumn].cxChar;
    if (pidl == NULL)
        return SHSetStrRet(&psd->str, NetworkPlacesSFHeader[iColumn].colnameid);

    if (iColumn == COLUMN_NAME)
        return GetDisplayNameOf(pidl, SHGDN_INFOLDER, &psd->str);
    return SHSetStrRet(&psd->str, iColumn == COLUMN_COMMENTS ? NetItemComment(pidl) : L"");
}

HRESULT WINAPI CNetFolder::MapColumnToSCID(UINT column, SHCOLUMNID *pscid)
{
    FIXME("(%p)\n", this);

    return E_NOTIMPL;
}

/************************************************************************
 *    CNetFolder::GetClassID
 */
HRESULT WINAPI CNetFolder::GetClassID(CLSID *lpClassId)
{
    TRACE("(%p)\n", this);

    if (!lpClassId)
        return E_POINTER;

    static const CLSID CLSID_NetworkServer =
        { 0xC0542A90, 0x4BF0, 0x11D1, { 0x83, 0xEE, 0x00, 0xA0, 0xC9, 0x0D, 0xC8, 0x49 } };
    *lpClassId = m_Server[0] ? CLSID_NetworkServer : CLSID_NetworkPlaces;

    return S_OK;
}

/************************************************************************
 *    CNetFolder::Initialize
 *
 * NOTES: it makes no sense to change the pidl
 */
HRESULT WINAPI CNetFolder::Initialize(PCIDLIST_ABSOLUTE pidl)
{
    if (pidlRoot)
        SHFree((LPVOID)pidlRoot);

    pidlRoot = ILClone(pidl);
    if (!pidlRoot)
        return E_OUTOFMEMORY;
    PCWSTR Name = ILIsEmpty(pidlRoot) ? NULL : NetItemName(ILFindLastID(pidlRoot));
    if (Name && NetIsServerName(Name))
        return StringCchCopyW(m_Server, _countof(m_Server), Name);
    m_Server[0] = 0;
    return S_OK;
}

/**************************************************************************
 *    CNetFolder::GetCurFolder
 */
HRESULT WINAPI CNetFolder::GetCurFolder(PIDLIST_ABSOLUTE *pidl)
{
    TRACE("(%p)->(%p)\n", this, pidl);

    if (!pidl)
        return E_POINTER;

    *pidl = ILClone(pidlRoot);

    return S_OK;
}

HRESULT WINAPI CNetFolderViewCB::MessageSFVCB(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == SFVM_BACKGROUNDENUM)
        return S_OK;
    if (uMsg != SFVM_DEFVIEWMODE)
        return E_NOTIMPL;
    *((FOLDERVIEWMODE*)lParam) = FVM_ICON;
    return S_OK;
}
