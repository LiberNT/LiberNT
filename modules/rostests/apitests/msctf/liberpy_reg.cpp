/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System registration and isolated profile persistence tests for LiberPy TIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <sddl.h>
#include "../../../../base/ctf/liberpy/liberpy_guids.h"

#define ILOT_UNINSTALL               0x00000001
#define ILOT_DEFPROFILE              0x00000002
#define ILOT_NOAPPLYTOCURRENTSESSION 0x00000020
#define ILOT_CLEANINSTALL            0x00000040

typedef struct
{
    DWORD dwProfileType;
    LANGID langid;
    CLSID clsid;
    GUID guidProfile;
    GUID catid;
    DWORD dwSubstituteLayout;
    DWORD dwFlags;
    WCHAR szId[MAX_PATH];
} LAYOUTORTIPPROFILE;

typedef BOOL (WINAPI *FN_InstallLayoutOrTipUserReg)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, DWORD);
typedef UINT (WINAPI *FN_EnumEnabledLayoutOrTip)(LPCWSTR, LPCWSTR, LPCWSTR, LAYOUTORTIPPROFILE *, UINT);

static const CLSID s_ClsidLiberPyProd =
    { 0x5e025536, 0xef92, 0x4a42, { 0xb0, 0x2e, 0x54, 0x96, 0x17, 0xcd, 0x07, 0x6d } };
static const GUID s_GuidLiberPyProdProfile =
    { 0x279d4d2c, 0x1be1, 0x4fb6, { 0x98, 0xbf, 0x52, 0x20, 0xe8, 0x07, 0x67, 0xb2 } };

static const WCHAR s_szLiberPyTipSpec[] =
    L"0804:" LIBERPY_PROD_CLSID_STR LIBERPY_PROD_PROFILE_STR;

static BOOL
KeyExists(
    _In_ HKEY hRoot,
    _In_ LPCWSTR pszSubKey)
{
    HKEY hKey = NULL;
    if (RegOpenKeyExW(hRoot, pszSubKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    return TRUE;
}

static BOOL
FileExistsExpanded(_In_ LPCWSTR pszRawPath)
{
    WCHAR szExpanded[MAX_PATH];
    DWORD cch;

    if (!pszRawPath || !pszRawPath[0])
        return FALSE;
    cch = ExpandEnvironmentStringsW(pszRawPath, szExpanded, _countof(szExpanded));
    if (cch == 0 || cch > _countof(szExpanded))
        return FALSE;
    return GetFileAttributesW(szExpanded) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
BuildIsolatedUserRegRoot(
    _Out_writes_(cchOut) PWSTR pszUserReg,
    _In_ SIZE_T cchOut)
{
    HANDLE hToken = NULL;
    DWORD cbNeeded = 0;
    WCHAR szPrefix[128] = L".DEFAULT";

    if (!pszUserReg || cchOut == 0)
        return FALSE;
    pszUserReg[0] = UNICODE_NULL;

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
    {
        GetTokenInformation(hToken, TokenUser, NULL, 0, &cbNeeded);
        if (cbNeeded > 0 && cbNeeded <= 4096)
        {
            PTOKEN_USER pUser = (PTOKEN_USER)HeapAlloc(GetProcessHeap(), 0, cbNeeded);
            if (pUser)
            {
                if (GetTokenInformation(hToken, TokenUser, pUser, cbNeeded, &cbNeeded))
                {
                    LPWSTR pszSid = NULL;
                    if (ConvertSidToStringSidW(pUser->User.Sid, &pszSid) && pszSid)
                    {
                        HKEY hSidKey = NULL;
                        if (RegOpenKeyExW(HKEY_USERS, pszSid, 0, KEY_CREATE_SUB_KEY, &hSidKey) == ERROR_SUCCESS)
                        {
                            RegCloseKey(hSidKey);
                            StringCchCopyW(szPrefix, _countof(szPrefix), pszSid);
                        }
                        LocalFree(pszSid);
                    }
                }
                HeapFree(GetProcessHeap(), 0, pUser);
            }
        }
        CloseHandle(hToken);
    }

    return SUCCEEDED(StringCchPrintfW(pszUserReg, cchOut,
                                      L"%s\\Software\\LiberNTLiberPyRegTest_%lu_Profile",
                                      szPrefix, GetCurrentProcessId()));
}

static void
TestSystemRegistration(void)
{
    WCHAR szKey[256];
    WCHAR szVal[MAX_PATH];
    DWORD cb, dwEnable = 0;
    ITfInputProcessorProfiles *pProfiles = NULL;
    ITfCategoryMgr *pCatMgr = NULL;
    ITfTextInputProcessor *pTip = NULL;
    HRESULT hr;

    StringCchPrintfW(szKey, _countof(szKey), L"CLSID\\%s\\InprocServer32", LIBERPY_PROD_CLSID_STR);
    cb = sizeof(szVal);
    ZeroMemory(szVal, sizeof(szVal));
    ok_long(RegGetValueW(HKEY_CLASSES_ROOT, szKey, NULL,
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                         NULL, szVal, &cb), ERROR_SUCCESS);
    ok(FileExistsExpanded(szVal), "LiberPy InprocServer32 target '%ls' missing on disk\n", szVal);

    cb = sizeof(szVal);
    ZeroMemory(szVal, sizeof(szVal));
    ok_long(RegGetValueW(HKEY_CLASSES_ROOT, szKey, L"ThreadingModel", RRF_RT_REG_SZ, NULL, szVal, &cb), ERROR_SUCCESS);
    ok_wstr(szVal, L"Apartment");

    StringCchPrintfW(szKey, _countof(szKey),
                     L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\LanguageProfile\\0x00000804\\%s",
                     LIBERPY_PROD_CLSID_STR, LIBERPY_PROD_PROFILE_STR);
    cb = sizeof(szVal);
    ZeroMemory(szVal, sizeof(szVal));
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, szKey, L"Description",
                         RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, NULL, szVal, &cb), ERROR_SUCCESS);
    ok(szVal[0] != UNICODE_NULL, "LiberPy profile Description is empty\n");

    cb = sizeof(szVal);
    ZeroMemory(szVal, sizeof(szVal));
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, szKey, L"IconFile",
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND | RRF_SUBKEY_WOW6464KEY,
                         NULL, szVal, &cb), ERROR_SUCCESS);
    ok(FileExistsExpanded(szVal), "LiberPy IconFile '%ls' missing on disk\n", szVal);

    cb = sizeof(dwEnable);
    ok_long(RegGetValueW(HKEY_LOCAL_MACHINE, szKey, L"Enable",
                         RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &dwEnable, &cb), ERROR_SUCCESS);
    ok_long(dwEnable, 1);

    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfInputProcessorProfiles, (void **)&pProfiles);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && pProfiles)
    {
        IEnumTfLanguageProfiles *pEnum = NULL;
        BOOL bFound = FALSE;

        hr = pProfiles->EnumLanguageProfiles(LIBERPY_LANGID, &pEnum);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr) && pEnum)
        {
            TF_LANGUAGEPROFILE prof;
            ULONG cFetched = 0;

            while (pEnum->Next(1, &prof, &cFetched) == S_OK && cFetched == 1)
            {
                if (IsEqualCLSID(prof.clsid, s_ClsidLiberPyProd) &&
                    IsEqualGUID(prof.guidProfile, s_GuidLiberPyProdProfile))
                {
                    bFound = TRUE;
                    ok(IsEqualGUID(prof.catid, GUID_TFCAT_TIP_KEYBOARD), "Unexpected LiberPy catid\n");
                    break;
                }
            }
            pEnum->Release();
        }
        ok(bFound, "LiberPy not enumerated under 0x0804 language profiles\n");

        {
            BSTR bstrDesc = NULL;
            hr = pProfiles->GetLanguageProfileDescription(s_ClsidLiberPyProd, LIBERPY_LANGID,
                                                          s_GuidLiberPyProdProfile, &bstrDesc);
            ok_hr(hr, S_OK);
            ok(bstrDesc != NULL && bstrDesc[0] != UNICODE_NULL, "GetLanguageProfileDescription returned empty\n");
            if (bstrDesc)
                SysFreeString(bstrDesc);
        }

        pProfiles->Release();
    }

    hr = CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfCategoryMgr, (void **)&pCatMgr);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && pCatMgr)
    {
        const GUID *pCatKb = &GUID_TFCAT_TIP_KEYBOARD;
        const GUID *pCatDa = &GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER;
        GUID outCat;

        ZeroMemory(&outCat, sizeof(outCat));
        ok_hr(pCatMgr->FindClosestCategory(s_ClsidLiberPyProd, &outCat, &pCatKb, 1), S_OK);
        ok(IsEqualGUID(outCat, GUID_TFCAT_TIP_KEYBOARD), "LiberPy missing GUID_TFCAT_TIP_KEYBOARD category\n");

        ZeroMemory(&outCat, sizeof(outCat));
        ok_hr(pCatMgr->FindClosestCategory(s_ClsidLiberPyProd, &outCat, &pCatDa, 1), S_OK);
        ok(IsEqualGUID(outCat, GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER),
           "LiberPy missing GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER category\n");

        pCatMgr->Release();
    }

    hr = CoCreateInstance(s_ClsidLiberPyProd, NULL, CLSCTX_INPROC_SERVER,
                          IID_ITfTextInputProcessor, (void **)&pTip);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && pTip)
        pTip->Release();
}

static void
TestIsolatedInputDllPersistence(void)
{
    HMODULE hInput = LoadLibraryW(L"input.dll");
    FN_InstallLayoutOrTipUserReg pInstallUserReg;
    FN_EnumEnabledLayoutOrTip pEnum;
    WCHAR szUserReg[256];
    int Round;

    ok(hInput != NULL, "LoadLibraryW(input.dll) failed (%lu)\n", GetLastError());
    if (!hInput)
        return;

    pInstallUserReg = (FN_InstallLayoutOrTipUserReg)GetProcAddress(hInput, "InstallLayoutOrTipUserReg");
    pEnum = (FN_EnumEnabledLayoutOrTip)GetProcAddress(hInput, "EnumEnabledLayoutOrTip");
    if (!pInstallUserReg || !pEnum)
    {
        ok(FALSE, "Missing input.dll UserReg exports\n");
        FreeLibrary(hInput);
        return;
    }

    if (!BuildIsolatedUserRegRoot(szUserReg, _countof(szUserReg)))
    {
        ok(FALSE, "BuildIsolatedUserRegRoot failed\n");
        FreeLibrary(hInput);
        return;
    }

    for (Round = 0; Round < 2; ++Round)
    {
        HKEY hRoot = NULL;
        LAYOUTORTIPPROFILE items[16];
        UINT c, i;
        BOOL bFound;

        RegDeleteTreeW(HKEY_USERS, szUserReg);
        if (RegCreateKeyExW(HKEY_USERS, szUserReg, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hRoot, NULL) != ERROR_SUCCESS)
        {
            ok(FALSE, "Could not create isolated profile key '%ls'\n", szUserReg);
            break;
        }
        RegCloseKey(hRoot);

        ok_int(pInstallUserReg(szUserReg, NULL, NULL, L"0409:00000409",
                               ILOT_CLEANINSTALL | ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);

        ok_int(pInstallUserReg(szUserReg, NULL, NULL, s_szLiberPyTipSpec,
                               ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
        ok_int(pInstallUserReg(szUserReg, NULL, NULL, s_szLiberPyTipSpec,
                               ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);

        bFound = FALSE;
        ZeroMemory(items, sizeof(items));
        c = pEnum(szUserReg, NULL, NULL, items, _countof(items));
        for (i = 0; i < c && i < _countof(items); ++i)
        {
            if (items[i].dwProfileType == 1 &&
                items[i].langid == LIBERPY_LANGID &&
                IsEqualCLSID(items[i].clsid, s_ClsidLiberPyProd) &&
                IsEqualGUID(items[i].guidProfile, s_GuidLiberPyProdProfile))
            {
                bFound = TRUE;
                ok_long(items[i].dwFlags & 1, 1);
            }
        }
        ok(bFound, "Round %d: LiberPy not returned as default by EnumEnabledLayoutOrTip\n", Round);

        ok_int(pInstallUserReg(szUserReg, NULL, NULL, s_szLiberPyTipSpec,
                               ILOT_UNINSTALL | ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
        bFound = FALSE;
        ZeroMemory(items, sizeof(items));
        c = pEnum(szUserReg, NULL, NULL, items, _countof(items));
        for (i = 0; i < c && i < _countof(items); ++i)
        {
            if (items[i].dwProfileType == 1 &&
                IsEqualCLSID(items[i].clsid, s_ClsidLiberPyProd) &&
                IsEqualGUID(items[i].guidProfile, s_GuidLiberPyProdProfile) &&
                !(items[i].dwFlags & 2))
            {
                bFound = TRUE;
            }
        }
        ok(!bFound, "Round %d: LiberPy remained enabled after ILOT_UNINSTALL\n", Round);

        ok_int(pInstallUserReg(szUserReg, NULL, NULL, s_szLiberPyTipSpec,
                               ILOT_NOAPPLYTOCURRENTSESSION), TRUE);
        bFound = FALSE;
        ZeroMemory(items, sizeof(items));
        c = pEnum(szUserReg, NULL, NULL, items, _countof(items));
        for (i = 0; i < c && i < _countof(items); ++i)
        {
            if (items[i].dwProfileType == 1 &&
                IsEqualCLSID(items[i].clsid, s_ClsidLiberPyProd) &&
                IsEqualGUID(items[i].guidProfile, s_GuidLiberPyProdProfile) &&
                !(items[i].dwFlags & 2))
            {
                bFound = TRUE;
            }
        }
        ok(bFound, "Round %d: LiberPy not re-enabled after re-add\n", Round);

        ok_long(RegDeleteTreeW(HKEY_USERS, szUserReg), ERROR_SUCCESS);
        ok(!KeyExists(HKEY_USERS, szUserReg), "Round %d: isolated profile root left behind\n", Round);
    }

    FreeLibrary(hInput);
}

START_TEST(liberpy_reg)
{
    CoInitialize(NULL);
    TestSystemRegistration();
    TestIsolatedInputDllPersistence();
    CoUninitialize();
}
