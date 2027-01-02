/*
 * PROJECT:     LiberNT Windows Storage API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the items of a file system folder, one search result at a time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>
#include "FSFolder.h"

#define OFFERS(Interface) COM_INTERFACE_ENTRY_IID(IID_##Interface, Interface)

class CFileSysEnum :
    public CEnumIDListBase
{
    WCHAR m_sFindPattern[MAX_PATH];
    DWORD m_dwFlags;
    HANDLE m_hFind;
    WIN32_FIND_DATAW m_FindData;
    BOOL m_FirstResultPending;
    BOOL m_EnumerationComplete;

    BOOL IsWanted() const
    {
        const DWORD Hidden = m_FindData.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
        const DWORD Both = SHCONTF_FOLDERS | SHCONTF_NONFOLDERS;
        SFGAOF Attributes;
        BOOL Folder;

        if (PathIsDotOrDotDotW(m_FindData.cFileName) ||
            (Hidden == FILE_ATTRIBUTE_HIDDEN && !(m_dwFlags & SHCONTF_INCLUDEHIDDEN)) ||
            (Hidden == (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM) && !(m_dwFlags & SHCONTF_INCLUDESUPERHIDDEN)))
        {
            return FALSE;
        }
        if ((m_dwFlags & Both) == Both)
            return TRUE;
        Folder = (m_FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || FsTypeIsFolder(m_FindData.cFileName, &Attributes);
        return (m_dwFlags & (Folder ? SHCONTF_FOLDERS : SHCONTF_NONFOLDERS)) != 0;
    }

    HRESULT AddFound()
    {
        LPITEMIDLIST Item = _ILCreateFromFindDataW(&m_FindData);

        if (Item && AddToEnumList(Item))
            return S_OK;
        ILFree(Item);
        return E_OUTOFMEMORY;
    }

    HRESULT AddNextResult()
    {
        ENUMLIST *PreviousLast;
        BOOL HaveResult;
        DWORD Error;
        HRESULT hr;

        while (!m_EnumerationComplete)
        {
            if (m_hFind == INVALID_HANDLE_VALUE)
            {
                m_hFind = FindFirstFileW(m_sFindPattern, &m_FindData);
                if (m_hFind == INVALID_HANDLE_VALUE)
                {
                    Error = GetLastError();
                    m_EnumerationComplete = TRUE;
                    return Error == ERROR_FILE_NOT_FOUND ? S_FALSE : HRESULT_FROM_WIN32(Error);
                }
                m_FirstResultPending = TRUE;
            }

            if (m_FirstResultPending)
            {
                m_FirstResultPending = FALSE;
                HaveResult = TRUE;
            }
            else
            {
                HaveResult = FindNextFileW(m_hFind, &m_FindData);
            }

            if (!HaveResult)
            {
                Error = GetLastError();
                FindClose(m_hFind);
                m_hFind = INVALID_HANDLE_VALUE;
                m_EnumerationComplete = TRUE;
                return Error == ERROR_NO_MORE_FILES ? S_FALSE : HRESULT_FROM_WIN32(Error);
            }

            if (!IsWanted())
                continue;
            PreviousLast = mpLast;
            hr = AddFound();
            if (SUCCEEDED(hr) && !mpCurrent)
                mpCurrent = PreviousLast ? PreviousLast->pNext : mpFirst;
            return hr;
        }

        return S_FALSE;
    }

public:
    CFileSysEnum() :
        m_dwFlags(0),
        m_hFind(INVALID_HANDLE_VALUE),
        m_FindData(),
        m_FirstResultPending(FALSE),
        m_EnumerationComplete(FALSE)
    {
        m_sFindPattern[0] = UNICODE_NULL;
    }

    ~CFileSysEnum()
    {
        if (m_hFind != INVALID_HANDLE_VALUE)
            FindClose(m_hFind);
    }

    HRESULT WINAPI Initialize(PCWSTR Directory, DWORD dwFlags)
    {
        SIZE_T Length;
        HRESULT hr = StringCchCopyW(m_sFindPattern, _countof(m_sFindPattern), Directory);

        if (FAILED(hr))
            return hr;
        Length = wcslen(m_sFindPattern);
        if (Length && m_sFindPattern[Length - 1] != L'\\' && m_sFindPattern[Length - 1] != L'/')
            hr = StringCchCatW(m_sFindPattern, _countof(m_sFindPattern), L"\\");
        if (SUCCEEDED(hr))
            hr = StringCchCatW(m_sFindPattern, _countof(m_sFindPattern), L"*.*");
        m_dwFlags = dwFlags;
        m_EnumerationComplete = !Length;
        return hr;
    }

    STDMETHOD(Next)(ULONG celt, LPITEMIDLIST *rgelt, ULONG *pceltFetched) override
    {
        ULONG Fetched = 0;
        HRESULT hr = S_OK;

        if (!rgelt || (celt > 1 && !pceltFetched))
            return E_INVALIDARG;
        if (pceltFetched)
            *pceltFetched = 0;

        while (Fetched < celt)
        {
            if (!mpCurrent)
            {
                hr = AddNextResult();
                if (hr != S_OK)
                    break;
            }

            rgelt[Fetched] = ILClone(mpCurrent->pidl);
            if (!rgelt[Fetched])
            {
                hr = E_OUTOFMEMORY;
                break;
            }

            mpCurrent = mpCurrent->pNext;
            ++Fetched;
        }

        if (pceltFetched)
            *pceltFetched = Fetched;
        if (Fetched == celt || (Fetched && SUCCEEDED(hr)))
            return S_OK;
        return Fetched ? S_FALSE : hr;
    }

    STDMETHOD(Skip)(ULONG celt) override
    {
        ULONG Skipped;

        for (Skipped = 0; Skipped < celt; ++Skipped)
        {
            CComHeapPtr<ITEMIDLIST> Item;
            HRESULT hr = Next(1, &Item, NULL);
            if (hr != S_OK)
                return hr;
        }
        return S_OK;
    }

    STDMETHOD(Reset)() override
    {
        mpCurrent = mpFirst;
        return S_OK;
    }

    STDMETHOD(Clone)(IEnumIDList **ppEnum) override
    {
        UNREFERENCED_PARAMETER(ppEnum);
        return E_NOTIMPL;
    }

    BEGIN_COM_MAP(CFileSysEnum)
        OFFERS(IEnumIDList)
    END_COM_MAP()
};

HRESULT FsCreateEnumerator(PCWSTR Directory, SHCONTF Flags, IEnumIDList **Enumerator)
{
    return ShellObjectCreatorInit<CFileSysEnum>(Directory, Flags, IID_PPV_ARG(IEnumIDList, Enumerator));
}
