/*
 * PROJECT:     LiberNT Zip Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drop handler of compressed folders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

HRESULT CZipFolderDropHandler::InitializeFolder(CZipFolder *pZipFolder, PCWSTR zipFile, PCWSTR zipDir, PCIDLIST_ABSOLUTE pidl)
{
    m_pZipFolder = pZipFolder;
    m_pFolder = pZipFolder ? static_cast<IShellFolder *>(pZipFolder) : NULL;
    m_ZipFile = zipFile;
    m_ZipDir = zipDir;
    m_Pidl.Free();
    if (pidl)
    {
        m_Pidl.Attach(ILClone(pidl));
        if (!m_Pidl)
            return E_OUTOFMEMORY;
    }
    return S_OK;
}

STDMETHODIMP CZipFolderDropHandler::Initialize(IShellItem *psi, DWORD grfMode)
{
    CComHeapPtr<WCHAR> path;
    CComHeapPtr<ITEMIDLIST> pidl;
    HRESULT hr;

    if (!psi)
        return E_INVALIDARG;

    hr = psi->GetDisplayName(SIGDN_FILESYSPATH, &path);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = SHGetIDListFromObject(psi, &pidl);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    return InitializeFolder(NULL, path, L"", pidl);
}

STDMETHODIMP CZipFolderDropHandler::DragEnter(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    *pdwEffect &= DROPEFFECT_COPY;
    return S_OK;
}

STDMETHODIMP CZipFolderDropHandler::DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    *pdwEffect &= DROPEFFECT_COPY;
    return S_OK;
}

STDMETHODIMP CZipFolderDropHandler::DragLeave()
{
    return S_OK;
}

STDMETHODIMP CZipFolderDropHandler::Drop(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    FORMATETC FileList = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium;
    HDROP Files;

    if (m_ZipFile.IsEmpty())
        return E_UNEXPECTED;

    HRESULT hr = pDataObj->GetData(&FileList, &Medium);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    Files = static_cast<HDROP>(GlobalLock(Medium.hGlobal));
    if (Files != NULL)
    {
        CZipCreator *Creator;
        WCHAR Path[MAX_PATH];
        UINT Index, Count;

        /* The archive cannot be rewritten while the folder reads it */
        if (m_pZipFolder)
            m_pZipFolder->Close();

        Creator = CZipCreator::DoCreate(m_ZipFile, m_ZipDir);
        Creator->SetNotifyPidl(m_Pidl);

        Count = DragQueryFileW(Files, MAXDWORD, NULL, 0);
        for (Index = 0; Index < Count; ++Index)
        {
            if (DragQueryFileW(Files, Index, Path, _countof(Path)) != 0)
                Creator->DoAddItem(Path);
        }
        GlobalUnlock(Medium.hGlobal);

        /* The thread owns the creator from here on */
        CZipCreator::runThread(Creator);
        *pdwEffect = DROPEFFECT_COPY;
    }

    ReleaseStgMedium(&Medium);
    return S_OK;
}
