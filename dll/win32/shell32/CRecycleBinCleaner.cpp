/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Disk Cleanup handler of the Recycle Bin
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const CLSID CLSID_RecycleBinCleaner =
    { 0x5ef4af3a, 0xf726, 0x11d0, { 0xb8, 0xa2, 0x00, 0xc0, 0x4f, 0xc3, 0x09, 0xa4 } };

class CRecycleBinCleaner :
    public CComCoClass<CRecycleBinCleaner, &CLSID_RecycleBinCleaner>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IEmptyVolumeCache2
{
    WCHAR m_Volume[MAX_PATH];

    static HRESULT CopyText(UINT Id, LPWSTR *Text)
    {
        CStringW String;

        if (!String.LoadString(Id))
            return HRESULT_FROM_WIN32(GetLastError());
        return SHStrDupW(String, Text);
    }

    HRESULT Query(ULONGLONG *Size)
    {
        SHQUERYRBINFO Info = { sizeof(Info) };
        HRESULT hr = SHQueryRecycleBinW(m_Volume, &Info);

        *Size = SUCCEEDED(hr) ? Info.i64Size : 0;
        return hr;
    }

public:
    CRecycleBinCleaner()
    {
        m_Volume[0] = UNICODE_NULL;
    }

    STDMETHODIMP Initialize(HKEY Key, LPCWSTR Volume, LPWSTR *Name, LPWSTR *Description, DWORD *Flags) override
    {
        HRESULT hr;

        if (!Volume || !Name || !Description || !Flags)
            return E_POINTER;
        *Name = *Description = NULL;
        *Flags = EVCF_HASSETTINGS;
        hr = StringCchCopyW(m_Volume, _countof(m_Volume), Volume);
        if (SUCCEEDED(hr))
            hr = CopyText(IDS_RECYCLE_CLEANER_DISPLAYNAME, Name);
        if (SUCCEEDED(hr))
            hr = CopyText(IDS_RECYCLE_CLEANER_DESCRIPTION, Description);
        return hr;
    }

    STDMETHODIMP InitializeEx(HKEY Key, LPCWSTR Volume, LPCWSTR KeyName, LPWSTR *Name, LPWSTR *Description,
                              LPWSTR *Button, DWORD *Flags) override
    {
        HRESULT hr;

        if (!Button)
            return E_POINTER;
        *Button = NULL;
        hr = Initialize(Key, Volume, Name, Description, Flags);
        if (SUCCEEDED(hr))
            hr = CopyText(IDS_RECYCLE_CLEANER_BUTTON_TEXT, Button);
        return hr;
    }

    STDMETHODIMP GetSpaceUsed(DWORDLONG *Used, IEmptyVolumeCacheCallBack *Callback) override
    {
        HRESULT hr;

        if (!Used)
            return E_POINTER;
        hr = Query(Used);
        if (Callback)
            Callback->ScanProgress(*Used, EVCCBF_LASTNOTIFICATION, NULL);
        return hr;
    }

    STDMETHODIMP Purge(DWORDLONG ToFree, IEmptyVolumeCacheCallBack *Callback) override
    {
        ULONGLONG Before, After = 0;
        HRESULT hr = Query(&Before);

        if (SUCCEEDED(hr) && Before)
            hr = SHEmptyRecycleBinW(NULL, m_Volume, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND);
        Query(&After);
        if (Callback)
            Callback->PurgeProgress(Before > After ? Before - After : 0, After, EVCCBF_LASTNOTIFICATION, NULL);
        return hr;
    }

    STDMETHODIMP ShowProperties(HWND Window) override
    {
        SHELLEXECUTEINFOW Info = { sizeof(Info) };

        Info.hwnd = Window;
        Info.lpFile = L"shell:RecycleBinFolder";
        Info.nShow = SW_SHOWNORMAL;
        return ShellExecuteExW(&Info) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }

    STDMETHODIMP Deactivate(DWORD *Flags) override
    {
        if (!Flags)
            return E_POINTER;
        *Flags = 0;
        return S_OK;
    }

    DECLARE_REGISTRY_RESOURCEID(IDR_RECYCLEBINCLEANER)
    DECLARE_NOT_AGGREGATABLE(CRecycleBinCleaner)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CRecycleBinCleaner)
        COM_INTERFACE_ENTRY_IID(IID_IEmptyVolumeCache2, IEmptyVolumeCache2)
        COM_INTERFACE_ENTRY_IID(IID_IEmptyVolumeCache, IEmptyVolumeCache)
    END_COM_MAP()
};

OBJECT_ENTRY_AUTO(CLSID_RecycleBinCleaner, CRecycleBinCleaner)
