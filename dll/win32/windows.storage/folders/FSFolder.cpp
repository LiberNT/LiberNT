/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The file system folder object: the folder it stands for and where that comes from
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

CFSFolder::CFSFolder() :
    m_pclsid(&CLSID_ShellFSFolder),
    m_sPathTarget(NULL),
    m_pidlRoot(NULL),
    m_bGroupPolicyActive(0),
    m_cBackReferences(0),
    m_bTargetFromBag(FALSE),
    m_bHasTargetInfo(FALSE),
    m_TargetInfo()
{
}

CFSFolder::~CFSFolder()
{
    ILFree(m_pidlRoot);
    SHFree(m_sPathTarget);
    ILFree(m_TargetInfo.pidlTargetFolder);
}

HRESULT WINAPI CFSFolder::GetClassID(CLSID *lpClassId)
{
    if (!lpClassId)
        return E_POINTER;
    *lpClassId = *m_pclsid;
    return S_OK;
}

HRESULT WINAPI CFSFolder::Initialize(PCIDLIST_ABSOLUTE pidl)
{
    WCHAR Path[MAX_PATH];
    CComHeapPtr<ITEMIDLIST> Root;
    CComHeapPtr<WCHAR> Target;
    const BOOL KeepTarget = m_bTargetFromBag && m_sPathTarget;
    HRESULT hr = S_OK;

    if (pidl)
        hr = SHILClone(pidl, &Root);
    if (SUCCEEDED(hr) && pidl && !KeepTarget && SHGetPathFromIDListW(pidl, Path))
        hr = SHStrDupW(Path, &Target);
    if (FAILED(hr))
        return hr;

    ILFree(m_pidlRoot);
    m_pidlRoot = Root.Detach();
    if (!KeepTarget)
    {
        SHFree(m_sPathTarget);
        m_sPathTarget = Target.Detach();
    }
    return S_OK;
}

/* A target without a directory is not an error: the desktop of a new user has none yet */
static HRESULT TargetPath(const PERSIST_FOLDER_TARGET_INFO *Info, PWSTR *Target)
{
    WCHAR Path[MAX_PATH];

    if (Info->csidl != -1 && Info->csidl != 0)
    {
        if (!SHGetSpecialFolderPathW(NULL, Path, Info->csidl, (Info->csidl & CSIDL_FLAG_CREATE) != 0))
            return S_OK;
        return SHStrDupW(Path, Target);
    }
    if (Info->szTargetParsingName[0])
        return SHStrDupW(Info->szTargetParsingName, Target);
    if (!Info->pidlTargetFolder || !SHGetPathFromIDListW(Info->pidlTargetFolder, Path))
        return S_OK;
    return SHStrDupW(Path, Target);
}

HRESULT WINAPI CFSFolder::InitializeEx(IBindCtx *pbc, LPCITEMIDLIST pidlRoot, const PERSIST_FOLDER_TARGET_INFO *ppfti)
{
    CComHeapPtr<ITEMIDLIST> Root, TargetFolder;
    HRESULT hr;

    if (!pidlRoot)
        return E_INVALIDARG;
    hr = SHILClone(pidlRoot, &Root);
    if (SUCCEEDED(hr) && ppfti && ppfti->pidlTargetFolder)
        hr = SHILClone(ppfti->pidlTargetFolder, &TargetFolder);
    if (FAILED(hr))
        return hr;

    ILFree(m_pidlRoot);
    m_pidlRoot = Root.Detach();
    SHFree(m_sPathTarget);
    m_sPathTarget = NULL;
    ILFree(m_TargetInfo.pidlTargetFolder);
    ZeroMemory(&m_TargetInfo, sizeof(m_TargetInfo));
    m_bHasTargetInfo = ppfti != NULL;
    if (!ppfti)
        return S_OK;

    m_TargetInfo = *ppfti;
    m_TargetInfo.pidlTargetFolder = TargetFolder.Detach();
    return TargetPath(ppfti, &m_sPathTarget);
}

HRESULT WINAPI CFSFolder::GetCurFolder(PIDLIST_ABSOLUTE *pidl)
{
    if (!pidl)
        return E_POINTER;
    *pidl = NULL;
    return m_pidlRoot ? SHILClone(m_pidlRoot, pidl) : S_OK;
}

HRESULT WINAPI CFSFolder::GetFolderTargetInfo(PERSIST_FOLDER_TARGET_INFO *ppfti)
{
    if (!ppfti)
        return E_INVALIDARG;
    ZeroMemory(ppfti, sizeof(*ppfti));
    if (!m_bHasTargetInfo)
        return E_FAIL;
    *ppfti = m_TargetInfo;
    if (!m_TargetInfo.pidlTargetFolder)
        return S_OK;
    return SHILClone(m_TargetInfo.pidlTargetFolder, &ppfti->pidlTargetFolder);
}

HRESULT WINAPI CFSFolder::GetDefaultSearchGUID(GUID *pguid)
{
    return E_NOTIMPL;
}

HRESULT WINAPI CFSFolder::EnumSearches(IEnumExtraSearch **ppenum)
{
    return E_NOTIMPL;
}

HRESULT WINAPI CFSFolder::QueryStatus(const GUID *pguidCmdGroup, ULONG cCmds, OLECMD prgCmds[], OLECMDTEXT *pCmdText)
{
    if (pguidCmdGroup)
        return OLECMDERR_E_UNKNOWNGROUP;
    if (!prgCmds)
        return E_INVALIDARG;
    for (ULONG i = 0; i < cCmds; i++)
        prgCmds[i].cmdf = 0;
    return OLECMDERR_E_NOTSUPPORTED;
}

HRESULT WINAPI CFSFolder::Exec(const GUID *pguidCmdGroup, DWORD nCmdID, DWORD nCmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut)
{
    if (pguidCmdGroup)
        return OLECMDERR_E_UNKNOWNGROUP;
    return OLECMDERR_E_NOTSUPPORTED;
}

HRESULT WINAPI CFSFolder::InitNew()
{
    return S_OK;
}

static HRESULT BagTarget(IPropertyBag *Bag, PWSTR *Target)
{
    WCHAR Value[MAX_PATH], Path[MAX_PATH];
    KNOWNFOLDERID Known;
    DWORD Special, Length;
    HRESULT hr;

    if (SUCCEEDED(SHPropertyBag_ReadStr(Bag, L"Target", Value, _countof(Value))) && Value[0])
    {
        Length = ExpandEnvironmentStringsW(Value, Path, _countof(Path));
        if (!Length)
            return HRESULT_FROM_WIN32(GetLastError());
        return Length > _countof(Path) ? FS_E_PATH_TOO_LONG : SHStrDupW(Path, Target);
    }
    if (SUCCEEDED(SHPropertyBag_ReadStr(Bag, L"TargetKnownFolder", Value, _countof(Value))) && Value[0])
    {
        hr = CLSIDFromString(Value, &Known);
        return SUCCEEDED(hr) ? SHGetKnownFolderPath(Known, KF_FLAG_DEFAULT, NULL, Target) : hr;
    }
    if (FAILED(SHPropertyBag_ReadDWORD(Bag, L"TargetSpecialFolder", &Special)))
        return S_FALSE;
    return SHGetSpecialFolderPathW(NULL, Path, (int)Special, FALSE) ? SHStrDupW(Path, Target) : E_FAIL;
}

HRESULT WINAPI CFSFolder::Load(IPropertyBag *pPropBag, IErrorLog *pErrorLog)
{
    CComHeapPtr<WCHAR> Target;
    HRESULT hr;

    if (!pPropBag)
        return E_INVALIDARG;
    hr = BagTarget(pPropBag, &Target);
    if (hr != S_OK)
        return FAILED(hr) ? hr : S_OK;
    SHFree(m_sPathTarget);
    m_sPathTarget = Target.Detach();
    m_bTargetFromBag = TRUE;
    return S_OK;
}

HRESULT WINAPI CFSFolder::Save(IPropertyBag *pPropBag, BOOL fClearDirty, BOOL fSaveAllProperties)
{
    if (!pPropBag)
        return E_INVALIDARG;
    if (!m_sPathTarget)
        return E_UNEXPECTED;
    return SHPropertyBag_WriteStr(pPropBag, L"Target", m_sPathTarget);
}

HRESULT WINAPI CFSFolder::RemoveBackReferences()
{
    SetSite(NULL);
    return S_OK;
}

HRESULT WINAPI CFSFolder::Initialize(LPCWSTR pszMachine, BOOL bEnumerating)
{
    m_pszRemoteComputer.Free();
    if (pszMachine)
        return SHStrDupW(pszMachine, &m_pszRemoteComputer);
    return S_OK;
}

HRESULT WINAPI CFSFolder::AddRefBackReference()
{
    InterlockedIncrement(&m_cBackReferences);
    return S_OK;
}

HRESULT WINAPI CFSFolder::ReleaseBackReference()
{
    LONG cRefs = m_cBackReferences;
    while (cRefs > 0)
    {
        LONG cPrev = InterlockedCompareExchange(&m_cBackReferences, cRefs - 1, cRefs);
        if (cPrev == cRefs)
            break;
        cRefs = cPrev;
    }
    return S_OK;
}

HRESULT WINAPI CFSFolder::SetParentAndItem(PCIDLIST_ABSOLUTE pidlParent, IShellFolder *psf, PCUITEMID_CHILD pidlChild)
{
    return E_NOTIMPL;
}

HRESULT WINAPI CFSFolder::GetParentAndItem(PIDLIST_ABSOLUTE *ppidlParent, IShellFolder **ppsf, PITEMID_CHILD *ppidlChild)
{
    PCUIDLIST_RELATIVE pidlLast;
    CComHeapPtr<ITEMIDLIST> pidlParent;
    CComPtr<IShellFolder> psfParent;
    HRESULT hr;

    if (ppidlParent)
        *ppidlParent = NULL;
    if (ppsf)
        *ppsf = NULL;
    if (ppidlChild)
        *ppidlChild = NULL;
    if (!m_pidlRoot || ILIsEmpty(m_pidlRoot))
        return E_FAIL;

    hr = SHBindToParent(m_pidlRoot, IID_PPV_ARG(IShellFolder, &psfParent), (LPCITEMIDLIST *)&pidlLast);
    if (FAILED(hr))
        return hr;
    pidlParent.Attach(ILClone(m_pidlRoot));
    if (!pidlParent || !ILRemoveLastID(pidlParent))
        return E_OUTOFMEMORY;

    if (ppidlChild)
    {
        *ppidlChild = ILClone(pidlLast);
        if (!*ppidlChild)
            return E_OUTOFMEMORY;
    }
    if (ppsf)
        *ppsf = psfParent.Detach();
    if (ppidlParent)
        *ppidlParent = pidlParent.Detach();
    return S_OK;
}
