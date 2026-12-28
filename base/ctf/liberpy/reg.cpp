/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Transactional COM and TSF registration with rollback for LiberPy TIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "tip.h"

struct REG_STR_BACKUP
{
    BOOL bPresent;
    DWORD dwType;
    WCHAR szValue[MAX_PATH];
};

struct REG_DWORD_BACKUP
{
    BOOL bPresent;
    DWORD dwValue;
};

struct COM_SERVER_BACKUP
{
    BOOL bClsidExisted;
    BOOL bInprocExisted;
    REG_STR_BACKUP Desc;
    REG_STR_BACKUP Path;
    REG_STR_BACKUP Threading;
};

struct TIP_STATE_BACKUP
{
    BOOL bTipExisted;
    BOOL bProfileExisted;
    BOOL bHadCatKeyboard;
    BOOL bHadCatDisplayAttr;
    REG_STR_BACKUP Desc;
    REG_STR_BACKUP IconFile;
    REG_DWORD_BACKUP IconIndex;
    REG_DWORD_BACKUP Enable;
};

static BOOL
RegKeyExists(_In_ HKEY hRoot, _In_z_ LPCWSTR pszSubKey)
{
    HKEY hKey = NULL;
    if (RegOpenKeyExW(hRoot, pszSubKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return TRUE;
    }
    return FALSE;
}

static void
BackupRegString(
    _In_ HKEY hKey,
    _In_opt_z_ LPCWSTR pszName,
    _Out_ REG_STR_BACKUP *pOut)
{
    DWORD dwType = 0;
    DWORD cb = sizeof(pOut->szValue) - sizeof(WCHAR);

    ZeroMemory(pOut, sizeof(*pOut));
    if (RegQueryValueExW(hKey, pszName, NULL, &dwType, (LPBYTE)pOut->szValue, &cb) == ERROR_SUCCESS &&
        (dwType == REG_SZ || dwType == REG_EXPAND_SZ))
    {
        SIZE_T cch = cb / sizeof(WCHAR);
        if (cch >= _countof(pOut->szValue))
            cch = _countof(pOut->szValue) - 1;
        pOut->szValue[cch] = UNICODE_NULL;
        pOut->dwType = dwType;
        pOut->bPresent = TRUE;
    }
}

static void
RestoreRegString(
    _In_ HKEY hKey,
    _In_opt_z_ LPCWSTR pszName,
    _In_ const REG_STR_BACKUP *pBackup)
{
    if (pBackup->bPresent)
    {
        DWORD cb = (DWORD)((wcslen(pBackup->szValue) + 1) * sizeof(WCHAR));
        RegSetValueExW(hKey, pszName, 0, pBackup->dwType, (const BYTE *)pBackup->szValue, cb);
    }
    else
    {
        RegDeleteValueW(hKey, pszName);
    }
}

static void
BackupRegDword(
    _In_ HKEY hKey,
    _In_z_ LPCWSTR pszName,
    _Out_ REG_DWORD_BACKUP *pOut)
{
    DWORD dwType = 0;
    DWORD dwVal = 0;
    DWORD cb = sizeof(dwVal);

    ZeroMemory(pOut, sizeof(*pOut));
    if (RegQueryValueExW(hKey, pszName, NULL, &dwType, (LPBYTE)&dwVal, &cb) == ERROR_SUCCESS &&
        dwType == REG_DWORD && cb == sizeof(dwVal))
    {
        pOut->dwValue = dwVal;
        pOut->bPresent = TRUE;
    }
}

static void
RestoreRegDword(
    _In_ HKEY hKey,
    _In_z_ LPCWSTR pszName,
    _In_ const REG_DWORD_BACKUP *pBackup)
{
    if (pBackup->bPresent)
    {
        RegSetValueExW(hKey, pszName, 0, REG_DWORD,
                       (const BYTE *)&pBackup->dwValue, sizeof(pBackup->dwValue));
    }
    else
    {
        RegDeleteValueW(hKey, pszName);
    }
}

static HRESULT
FormatClsidKey(
    _In_ REFCLSID rclsid,
    _Out_writes_(cchKey) PWSTR pszKey,
    _In_ SIZE_T cchKey)
{
    WCHAR szClsid[39];
    if (cchKey > 0)
        pszKey[0] = UNICODE_NULL;
    if (!StringFromGUID2(rclsid, szClsid, _countof(szClsid)))
        return E_FAIL;
    return StringCchPrintfW(pszKey, cchKey, L"Software\\Classes\\CLSID\\%s", szClsid);
}

static HRESULT
FormatTipKey(
    _In_ REFCLSID rclsid,
    _Out_writes_(cchKey) PWSTR pszKey,
    _In_ SIZE_T cchKey)
{
    WCHAR szClsid[39];
    if (cchKey > 0)
        pszKey[0] = UNICODE_NULL;
    if (!StringFromGUID2(rclsid, szClsid, _countof(szClsid)))
        return E_FAIL;
    return StringCchPrintfW(pszKey, cchKey, L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s", szClsid);
}

static HRESULT
FormatProfileKey(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _Out_writes_(cchKey) PWSTR pszKey,
    _In_ SIZE_T cchKey)
{
    WCHAR szClsid[39];
    WCHAR szProfile[39];
    if (cchKey > 0)
        pszKey[0] = UNICODE_NULL;
    if (!StringFromGUID2(rclsid, szClsid, _countof(szClsid)) ||
        !StringFromGUID2(guidProfile, szProfile, _countof(szProfile)))
    {
        return E_FAIL;
    }
    return StringCchPrintfW(pszKey, cchKey,
                            L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\LanguageProfile\\0x%08x\\%s",
                            szClsid, (unsigned)langid, szProfile);
}

static HRESULT
FormatCategoryKey(
    _In_ REFCLSID rclsid,
    _In_ REFGUID rcatid,
    _Out_writes_(cchKey) PWSTR pszKey,
    _In_ SIZE_T cchKey)
{
    WCHAR szClsid[39];
    WCHAR szCatid[39];
    if (cchKey > 0)
        pszKey[0] = UNICODE_NULL;
    if (!StringFromGUID2(rclsid, szClsid, _countof(szClsid)) ||
        !StringFromGUID2(rcatid, szCatid, _countof(szCatid)))
    {
        return E_FAIL;
    }
    return StringCchPrintfW(pszKey, cchKey,
                            L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\Category\\Category\\%s\\%s",
                            szClsid, szCatid, szClsid);
}

static HRESULT
DeleteRegTreeChecked(_In_ HKEY hRoot, _In_z_ LPCWSTR pszSubKey)
{
    LSTATUS err = RegDeleteTreeW(hRoot, pszSubKey);
    if (err != ERROR_SUCCESS && err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND)
        return HRESULT_FROM_WIN32(err);
    return S_OK;
}

static void
BackupComServer(_In_ REFCLSID rclsid, _Out_ COM_SERVER_BACKUP *pBackup)
{
    WCHAR szClsidKey[96];
    WCHAR szInprocKey[128];
    HKEY hKey = NULL;

    ZeroMemory(pBackup, sizeof(*pBackup));
    if (FAILED(FormatClsidKey(rclsid, szClsidKey, _countof(szClsidKey))))
        return;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szClsidKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        pBackup->bClsidExisted = TRUE;
        BackupRegString(hKey, NULL, &pBackup->Desc);
        RegCloseKey(hKey);
    }

    if (SUCCEEDED(StringCchPrintfW(szInprocKey, _countof(szInprocKey), L"%s\\InprocServer32", szClsidKey)) &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, szInprocKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        pBackup->bInprocExisted = TRUE;
        BackupRegString(hKey, NULL, &pBackup->Path);
        BackupRegString(hKey, L"ThreadingModel", &pBackup->Threading);
        RegCloseKey(hKey);
    }
}

static void
RestoreComServer(_In_ REFCLSID rclsid, _In_ const COM_SERVER_BACKUP *pBackup)
{
    WCHAR szClsidKey[96];
    WCHAR szInprocKey[128];
    HKEY hKey = NULL;

    if (FAILED(FormatClsidKey(rclsid, szClsidKey, _countof(szClsidKey))))
        return;

    if (!pBackup->bClsidExisted)
    {
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, szClsidKey);
        return;
    }

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, szClsidKey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        RestoreRegString(hKey, NULL, &pBackup->Desc);
        RegCloseKey(hKey);
    }

    if (SUCCEEDED(StringCchPrintfW(szInprocKey, _countof(szInprocKey), L"%s\\InprocServer32", szClsidKey)))
    {
        if (!pBackup->bInprocExisted)
        {
            RegDeleteTreeW(HKEY_LOCAL_MACHINE, szInprocKey);
        }
        else if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, szInprocKey, 0, NULL, 0,
                                 KEY_READ | KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
        {
            RestoreRegString(hKey, NULL, &pBackup->Path);
            RestoreRegString(hKey, L"ThreadingModel", &pBackup->Threading);
            RegCloseKey(hKey);
        }
    }
}

static void
BackupTipState(_In_ const LIBERPY_REG_CONFIG *pConfig, _Out_ TIP_STATE_BACKUP *pBackup)
{
    WCHAR szTipKey[96];
    WCHAR szProfileKey[192];
    WCHAR szCatKey[192];
    HKEY hKey = NULL;

    ZeroMemory(pBackup, sizeof(*pBackup));
    if (SUCCEEDED(FormatTipKey(pConfig->clsid, szTipKey, _countof(szTipKey))))
        pBackup->bTipExisted = RegKeyExists(HKEY_LOCAL_MACHINE, szTipKey);

    if (SUCCEEDED(FormatProfileKey(pConfig->clsid, pConfig->langid, pConfig->guidProfile,
                                   szProfileKey, _countof(szProfileKey))) &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, szProfileKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        pBackup->bProfileExisted = TRUE;
        BackupRegString(hKey, L"Description", &pBackup->Desc);
        BackupRegString(hKey, L"IconFile", &pBackup->IconFile);
        BackupRegDword(hKey, L"IconIndex", &pBackup->IconIndex);
        BackupRegDword(hKey, L"Enable", &pBackup->Enable);
        RegCloseKey(hKey);
    }

    if (SUCCEEDED(FormatCategoryKey(pConfig->clsid, GUID_TFCAT_TIP_KEYBOARD,
                                    szCatKey, _countof(szCatKey))))
    {
        pBackup->bHadCatKeyboard = RegKeyExists(HKEY_LOCAL_MACHINE, szCatKey);
    }

    if (SUCCEEDED(FormatCategoryKey(pConfig->clsid, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,
                                    szCatKey, _countof(szCatKey))))
    {
        pBackup->bHadCatDisplayAttr = RegKeyExists(HKEY_LOCAL_MACHINE, szCatKey);
    }
}

static void
RestoreTipProfile(_In_ const LIBERPY_REG_CONFIG *pConfig, _In_ const TIP_STATE_BACKUP *pBackup)
{
    WCHAR szProfileKey[192];
    HKEY hKey = NULL;

    if (FAILED(FormatProfileKey(pConfig->clsid, pConfig->langid, pConfig->guidProfile,
                                szProfileKey, _countof(szProfileKey))))
    {
        return;
    }

    if (!pBackup->bProfileExisted)
    {
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, szProfileKey);
        return;
    }

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, szProfileKey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        RestoreRegString(hKey, L"Description", &pBackup->Desc);
        RestoreRegString(hKey, L"IconFile", &pBackup->IconFile);
        RestoreRegDword(hKey, L"IconIndex", &pBackup->IconIndex);
        RestoreRegDword(hKey, L"Enable", &pBackup->Enable);
        RegCloseKey(hKey);
    }
}

static HRESULT
RegisterComServer(
    _In_ REFCLSID rclsid,
    _In_z_ LPCWSTR pszDesc,
    _In_z_ LPCWSTR pszModulePath,
    _In_ const COM_SERVER_BACKUP *pBackup)
{
    WCHAR szClsidKey[96];
    WCHAR szInprocKey[128];
    HKEY hClsidKey = NULL;
    HKEY hInprocKey = NULL;
    LSTATUS err;
    HRESULT hr;

    hr = FormatClsidKey(rclsid, szClsidKey, _countof(szClsidKey));
    if (FAILED(hr))
        return hr;

    hr = StringCchPrintfW(szInprocKey, _countof(szInprocKey), L"%s\\InprocServer32", szClsidKey);
    if (FAILED(hr))
        return hr;

    err = RegCreateKeyExW(HKEY_LOCAL_MACHINE, szClsidKey, 0, NULL, 0,
                          KEY_READ | KEY_WRITE, NULL, &hClsidKey, NULL);
    if (err != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(err);

    err = RegSetValueExW(hClsidKey, NULL, 0, REG_SZ,
                         (const BYTE *)pszDesc, (DWORD)((wcslen(pszDesc) + 1) * sizeof(WCHAR)));
    RegCloseKey(hClsidKey);
    if (err != ERROR_SUCCESS)
    {
        RestoreComServer(rclsid, pBackup);
        return HRESULT_FROM_WIN32(err);
    }

    err = RegCreateKeyExW(HKEY_LOCAL_MACHINE, szInprocKey, 0, NULL, 0,
                          KEY_READ | KEY_WRITE, NULL, &hInprocKey, NULL);
    if (err != ERROR_SUCCESS)
    {
        RestoreComServer(rclsid, pBackup);
        return HRESULT_FROM_WIN32(err);
    }

    err = RegSetValueExW(hInprocKey, NULL, 0, REG_SZ,
                         (const BYTE *)pszModulePath,
                         (DWORD)((wcslen(pszModulePath) + 1) * sizeof(WCHAR)));
    if (err == ERROR_SUCCESS)
    {
        static const WCHAR s_szApartment[] = L"Apartment";
        err = RegSetValueExW(hInprocKey, L"ThreadingModel", 0, REG_SZ,
                             (const BYTE *)s_szApartment, sizeof(s_szApartment));
    }
    RegCloseKey(hInprocKey);

    if (err != ERROR_SUCCESS)
    {
        RestoreComServer(rclsid, pBackup);
        return HRESULT_FROM_WIN32(err);
    }

    return S_OK;
}

static HRESULT
UnregisterComServer(_In_ REFCLSID rclsid)
{
    WCHAR szClsidKey[96];
    HRESULT hr = FormatClsidKey(rclsid, szClsidKey, _countof(szClsidKey));
    if (FAILED(hr))
        return hr;
    return DeleteRegTreeChecked(HKEY_LOCAL_MACHINE, szClsidKey);
}

static HRESULT
EnsureComCoCreate(
    _In_ REFCLSID rclsid,
    _In_ REFIID riid,
    _Outptr_ void **ppv,
    _Inout_ BOOL *pbComInit)
{
    HRESULT hr;

    *ppv = NULL;
    hr = CoCreateInstance(rclsid, NULL, CLSCTX_INPROC_SERVER, riid, ppv);
    if (hr == CO_E_NOTINITIALIZED && !*pbComInit)
    {
        HRESULT hrInit = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(hrInit))
        {
            *pbComInit = TRUE;
            hr = CoCreateInstance(rclsid, NULL, CLSCTX_INPROC_SERVER, riid, ppv);
        }
        else if (hrInit == RPC_E_CHANGED_MODE)
        {
            hr = CoCreateInstance(rclsid, NULL, CLSCTX_INPROC_SERVER, riid, ppv);
        }
        else
        {
            return hrInit;
        }
    }
    return hr;
}

HRESULT
LiberPyRegisterTipWithServices(
    _In_ const LIBERPY_REG_CONFIG *pConfig,
    _In_opt_ ITfInputProcessorProfiles *pProfilesOverride,
    _In_opt_ ITfCategoryMgr *pCatMgrOverride)
{
    ITfInputProcessorProfiles *pProfiles = pProfilesOverride;
    ITfCategoryMgr *pCatMgr = pCatMgrOverride;
    COM_SERVER_BACKUP ComBackup;
    TIP_STATE_BACKUP TipBackup;
    BOOL bOwnProfiles = FALSE;
    BOOL bOwnCatMgr = FALSE;
    BOOL bComInit = FALSE;
    BOOL bComRegistered = FALSE;
    BOOL bTipRegistered = FALSE;
    BOOL bProfileModified = FALSE;
    BOOL bCatKeyboard = FALSE;
    HRESULT hr;

    if (!pConfig || !pConfig->pszModulePath || !pConfig->pszModulePath[0] ||
        !pConfig->pszClsidDesc || !pConfig->pszClsidDesc[0] ||
        !pConfig->pszProfileDesc || !pConfig->pszProfileDesc[0])
    {
        return E_INVALIDARG;
    }

    BackupComServer(pConfig->clsid, &ComBackup);
    BackupTipState(pConfig, &TipBackup);

    hr = RegisterComServer(pConfig->clsid, pConfig->pszClsidDesc, pConfig->pszModulePath, &ComBackup);
    if (FAILED(hr))
        return hr;
    bComRegistered = TRUE;

    if (!pProfiles)
    {
        hr = EnsureComCoCreate(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles,
                               (void **)&pProfiles, &bComInit);
        if (FAILED(hr) || !pProfiles)
        {
            if (SUCCEEDED(hr))
                hr = E_POINTER;
            goto Rollback;
        }
        bOwnProfiles = TRUE;
    }

    hr = pProfiles->Register(pConfig->clsid);
    if (FAILED(hr))
        goto Rollback;
    bTipRegistered = TRUE;

    hr = pProfiles->AddLanguageProfile(pConfig->clsid,
                                       pConfig->langid,
                                       pConfig->guidProfile,
                                       pConfig->pszProfileDesc,
                                       (ULONG)wcslen(pConfig->pszProfileDesc),
                                       pConfig->pszModulePath,
                                       (ULONG)wcslen(pConfig->pszModulePath),
                                       0);
    if (FAILED(hr))
        goto Rollback;
    bProfileModified = TRUE;

    hr = pProfiles->EnableLanguageProfileByDefault(pConfig->clsid,
                                                   pConfig->langid,
                                                   pConfig->guidProfile,
                                                   TRUE);
    if (FAILED(hr))
        goto Rollback;

    if (!pCatMgr)
    {
        hr = EnsureComCoCreate(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr,
                               (void **)&pCatMgr, &bComInit);
        if (FAILED(hr) || !pCatMgr)
        {
            if (SUCCEEDED(hr))
                hr = E_POINTER;
            goto Rollback;
        }
        bOwnCatMgr = TRUE;
    }

    hr = pCatMgr->RegisterCategory(pConfig->clsid, GUID_TFCAT_TIP_KEYBOARD, pConfig->clsid);
    if (FAILED(hr))
        goto Rollback;
    bCatKeyboard = TRUE;

    if (pConfig->bRegisterDisplayAttr)
    {
        hr = pCatMgr->RegisterCategory(pConfig->clsid, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER, pConfig->clsid);
        if (FAILED(hr))
            goto Rollback;
    }

    if (bOwnCatMgr)
        pCatMgr->Release();
    if (bOwnProfiles)
        pProfiles->Release();
    if (bComInit)
        CoUninitialize();
    return S_OK;

Rollback:
    if (pCatMgr)
    {
        if (bCatKeyboard && !TipBackup.bHadCatKeyboard)
            pCatMgr->UnregisterCategory(pConfig->clsid, GUID_TFCAT_TIP_KEYBOARD, pConfig->clsid);
        if (bOwnCatMgr)
            pCatMgr->Release();
    }
    if (TipBackup.bTipExisted)
    {
        if (bProfileModified || (bTipRegistered && TipBackup.bProfileExisted))
            RestoreTipProfile(pConfig, &TipBackup);
        if (bOwnProfiles && pProfiles)
            pProfiles->Release();
    }
    else
    {
        if (pProfiles)
        {
            if (bTipRegistered)
                pProfiles->Unregister(pConfig->clsid);
            if (bOwnProfiles)
                pProfiles->Release();
        }
        if (bTipRegistered)
        {
            WCHAR szTipKey[96];
            if (SUCCEEDED(FormatTipKey(pConfig->clsid, szTipKey, _countof(szTipKey))))
            {
                RegDeleteTreeW(HKEY_CURRENT_USER, szTipKey);
                RegDeleteTreeW(HKEY_LOCAL_MACHINE, szTipKey);
            }
        }
    }
    if (bComRegistered)
        RestoreComServer(pConfig->clsid, &ComBackup);
    if (bComInit)
        CoUninitialize();
    return hr;
}

HRESULT
LiberPyRegisterTip(_In_ const LIBERPY_REG_CONFIG *pConfig)
{
    return LiberPyRegisterTipWithServices(pConfig, NULL, NULL);
}

HRESULT
LiberPyUnregisterTipWithServices(
    _In_ const LIBERPY_REG_CONFIG *pConfig,
    _In_opt_ ITfInputProcessorProfiles *pProfilesOverride,
    _In_opt_ ITfCategoryMgr *pCatMgrOverride)
{
    ITfInputProcessorProfiles *pProfiles = pProfilesOverride;
    ITfCategoryMgr *pCatMgr = pCatMgrOverride;
    BOOL bOwnProfiles = FALSE;
    BOOL bOwnCatMgr = FALSE;
    BOOL bComInit = FALSE;
    WCHAR szTipKey[96];
    BOOL bTipExisted = FALSE;
    HRESULT hrResult = S_OK;
    HRESULT hrStep;

    if (!pConfig)
        return E_INVALIDARG;

    if (SUCCEEDED(FormatTipKey(pConfig->clsid, szTipKey, _countof(szTipKey))))
        bTipExisted = RegKeyExists(HKEY_LOCAL_MACHINE, szTipKey);
    else
        szTipKey[0] = UNICODE_NULL;

    if (!pCatMgr)
    {
        if (SUCCEEDED(EnsureComCoCreate(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr,
                                        (void **)&pCatMgr, &bComInit)) && pCatMgr)
        {
            bOwnCatMgr = TRUE;
        }
    }
    if (pCatMgr)
    {
        if (pConfig->bRegisterDisplayAttr)
        {
            hrStep = pCatMgr->UnregisterCategory(pConfig->clsid, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER, pConfig->clsid);
            if (FAILED(hrStep) && (pCatMgrOverride != NULL || bTipExisted) && SUCCEEDED(hrResult))
                hrResult = hrStep;
        }
        hrStep = pCatMgr->UnregisterCategory(pConfig->clsid, GUID_TFCAT_TIP_KEYBOARD, pConfig->clsid);
        if (FAILED(hrStep) && (pCatMgrOverride != NULL || bTipExisted) && SUCCEEDED(hrResult))
            hrResult = hrStep;
        if (bOwnCatMgr)
            pCatMgr->Release();
    }

    if (!pProfiles)
    {
        if (SUCCEEDED(EnsureComCoCreate(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles,
                                        (void **)&pProfiles, &bComInit)) && pProfiles)
        {
            bOwnProfiles = TRUE;
        }
    }
    if (pProfiles)
    {
        hrStep = pProfiles->Unregister(pConfig->clsid);
        if (FAILED(hrStep) && (pProfilesOverride != NULL || bTipExisted) && SUCCEEDED(hrResult))
            hrResult = hrStep;
        if (bOwnProfiles)
            pProfiles->Release();
    }

    if (szTipKey[0])
    {
        hrStep = DeleteRegTreeChecked(HKEY_CURRENT_USER, szTipKey);
        if (FAILED(hrStep) && SUCCEEDED(hrResult))
            hrResult = hrStep;
        hrStep = DeleteRegTreeChecked(HKEY_LOCAL_MACHINE, szTipKey);
        if (FAILED(hrStep) && SUCCEEDED(hrResult))
            hrResult = hrStep;
    }

    hrStep = UnregisterComServer(pConfig->clsid);
    if (FAILED(hrStep) && SUCCEEDED(hrResult))
        hrResult = hrStep;

    if (bComInit)
        CoUninitialize();
    return hrResult;
}

HRESULT
LiberPyUnregisterTip(_In_ const LIBERPY_REG_CONFIG *pConfig)
{
    return LiberPyUnregisterTipWithServices(pConfig, NULL, NULL);
}

HRESULT
LiberPyRegisterDefault(_In_ HINSTANCE hInst)
{
    WCHAR szPath[MAX_PATH];
    DWORD cch;
    LIBERPY_REG_CONFIG Config;

    if (!hInst)
        return E_HANDLE;

    cch = GetModuleFileNameW(hInst, szPath, _countof(szPath));
    if (cch == 0 || cch >= _countof(szPath))
        return HRESULT_FROM_WIN32(GetLastError() ? GetLastError() : ERROR_INSUFFICIENT_BUFFER);

    Config.clsid = CLSID_LiberPyTextService;
    Config.guidProfile = GUID_LiberPyProfile;
    Config.langid = LIBERPY_LANGID;
    Config.pszClsidDesc = LIBERPY_CLSID_DESC;
    Config.pszProfileDesc = LIBERPY_PROFILE_DESC;
    Config.pszModulePath = szPath;
    Config.bRegisterDisplayAttr = TRUE;
    return LiberPyRegisterTip(&Config);
}

HRESULT
LiberPyUnregisterDefault(void)
{
    LIBERPY_REG_CONFIG Config;

    ZeroMemory(&Config, sizeof(Config));
    Config.clsid = CLSID_LiberPyTextService;
    Config.guidProfile = GUID_LiberPyProfile;
    Config.langid = LIBERPY_LANGID;
    Config.bRegisterDisplayAttr = TRUE;
    return LiberPyUnregisterTip(&Config);
}
