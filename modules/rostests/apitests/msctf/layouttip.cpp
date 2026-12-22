/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for installing a text service through the input.dll layout or TIP functions
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include "testtip.h"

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

typedef BOOL (WINAPI *FN_InstallLayoutOrTip)(LPCWSTR, DWORD);
typedef BOOL (WINAPI *FN_SetDefaultLayoutOrTip)(LPCWSTR, DWORD);
typedef UINT (WINAPI *FN_EnumEnabledLayoutOrTip)(LPCWSTR, LPCWSTR, LPCWSTR, LAYOUTORTIPPROFILE *, UINT);

static const WCHAR s_szUserProfile[] = L"Control Panel\\International\\User Profile";
static const WCHAR s_szPreload[] = L"Keyboard Layout\\Preload";
static const WCHAR s_szSubstitutes[] = L"Keyboard Layout\\Substitutes";
static const WCHAR s_szAssembliesRoot[] = L"Software\\Microsoft\\CTF\\Assemblies";
static const WCHAR s_szSortOrderRoot[] = L"Software\\Microsoft\\CTF\\SortOrder";
static const WCHAR s_szUserTipRoot[] = L"Software\\Microsoft\\CTF\\TIP";
static const WCHAR s_szBackup[] = L"Software\\LiberNTMsctfLayoutTest";
static const GUID GUID_TestTipProfile2 = {0x6b3a3f42, 0x51d2, 0x4c1e, {0x9a, 0x37, 0x1f, 0x52, 0x8c, 0x0e, 0x4d, 0x71}};

static FN_InstallLayoutOrTip pInstallLayoutOrTip;
static FN_SetDefaultLayoutOrTip pSetDefaultLayoutOrTip;
static FN_EnumEnabledLayoutOrTip pEnumEnabledLayoutOrTip;

static void BackupKey(LPCWSTR pszKey, LPCWSTR pszName)
{
    WCHAR szDest[MAX_PATH];
    HKEY hSrc, hDest;

    StringCchPrintfW(szDest, _countof(szDest), L"%s\\%s", s_szBackup, pszName);
    RegDeleteTreeW(HKEY_CURRENT_USER, szDest);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, pszKey, 0, KEY_READ, &hSrc))
        return;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, szDest, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hDest, NULL))
    {
        RegCopyTreeW(hSrc, NULL, hDest);
        RegCloseKey(hDest);
    }
    RegCloseKey(hSrc);
}

static void RestoreKey(LPCWSTR pszKey, LPCWSTR pszName)
{
    WCHAR szSrc[MAX_PATH];
    HKEY hSrc, hDest;

    StringCchPrintfW(szSrc, _countof(szSrc), L"%s\\%s", s_szBackup, pszName);
    RegDeleteTreeW(HKEY_CURRENT_USER, pszKey);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, szSrc, 0, KEY_READ, &hSrc))
        return;
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, pszKey, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hDest, NULL))
    {
        RegCopyTreeW(hSrc, NULL, hDest);
        RegCloseKey(hDest);
    }
    RegCloseKey(hSrc);
}

static void SetEnglishOnly(void)
{
    static const WCHAR szLanguages[] = L"en-US\0";
    DWORD dwOne = 1;
    HKEY hKey;

    RegDeleteTreeW(HKEY_CURRENT_USER, s_szUserProfile);
    RegDeleteTreeW(HKEY_CURRENT_USER, s_szPreload);
    RegDeleteTreeW(HKEY_CURRENT_USER, s_szSubstitutes);
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile\\en-US", 0, NULL, 0,
                         KEY_ALL_ACCESS, NULL, &hKey, NULL))
    {
        RegSetValueExW(hKey, L"0409:00000409", 0, REG_DWORD, (const BYTE *)&dwOne, sizeof(dwOne));
        RegCloseKey(hKey);
    }
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, s_szUserProfile, 0, KEY_ALL_ACCESS, &hKey))
    {
        RegSetValueExW(hKey, L"Languages", 0, REG_MULTI_SZ, (const BYTE *)szLanguages, sizeof(szLanguages));
        RegCloseKey(hKey);
    }
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, s_szPreload, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &hKey, NULL))
    {
        RegSetValueExW(hKey, L"1", 0, REG_SZ, (const BYTE *)L"00000409", sizeof(L"00000409"));
        RegCloseKey(hKey);
    }
}

static void GetLanguages(char *psz, SIZE_T cch)
{
    WCHAR data[512];
    DWORD cb = sizeof(data) - 4;
    WCHAR *p;

    psz[0] = 0;
    ZeroMemory(data, sizeof(data));
    if (RegGetValueW(HKEY_CURRENT_USER, s_szUserProfile, L"Languages", RRF_RT_REG_MULTI_SZ, NULL, data, &cb))
        return;
    for (p = data; *p; p += wcslen(p) + 1)
    {
        char sz[64];
        StringCchPrintfA(sz, _countof(sz), "%s%ls", psz[0] ? "|" : "", p);
        StringCchCatA(psz, cch, sz);
    }
}

static void GetEntries(LPCWSTR pszLanguage, char *psz, SIZE_T cch)
{
    WCHAR szKey[MAX_PATH];
    HKEY hKey;
    DWORD i;

    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s", s_szUserProfile, pszLanguage);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, szKey, 0, KEY_READ, &hKey))
    {
        StringCchCopyA(psz, cch, "(none)");
        return;
    }
    psz[0] = 0;
    for (i = 0;; i++)
    {
        WCHAR szName[MAX_PATH];
        DWORD cchName = _countof(szName), dwType, dwData = 0, cbData = sizeof(dwData);
        char sz[MAX_PATH];
        if (RegEnumValueW(hKey, i, szName, &cchName, NULL, &dwType, (LPBYTE)&dwData, &cbData))
            break;
        StringCchPrintfA(sz, _countof(sz), "%s%ls=%lu", psz[0] ? "|" : "", szName, dwType == REG_DWORD ? dwData : 0xffff);
        StringCchCatA(psz, cch, sz);
    }
    RegCloseKey(hKey);
}

static void GetPreload(char *psz, SIZE_T cch)
{
    DWORD i;

    psz[0] = 0;
    for (i = 1; i < 32; i++)
    {
        WCHAR szName[16], szValue[16];
        DWORD cb = sizeof(szValue);
        LANGID lid;
        char sz[32];
        StringCchPrintfW(szName, _countof(szName), L"%lu", i);
        if (RegGetValueW(HKEY_CURRENT_USER, s_szPreload, szName, RRF_RT_REG_SZ, NULL, szValue, &cb))
            break;
        lid = LOWORD(wcstoul(szValue, NULL, 16));
        if (lid != 0x0409 && lid != 0x0411)
            continue;
        StringCchPrintfA(sz, _countof(sz), "%s%ls", psz[0] ? "|" : "", szValue);
        StringCchCatA(psz, cch, sz);
    }
}

static BOOL FindEnumEntry(LPCWSTR pszId, LAYOUTORTIPPROFILE *pFound)
{
    LAYOUTORTIPPROFILE profiles[32];
    UINT c, i;

    c = pEnumEnabledLayoutOrTip(NULL, NULL, NULL, profiles, _countof(profiles));
    for (i = 0; i < c && i < _countof(profiles); i++)
    {
        if (!_wcsicmp(profiles[i].szId, pszId))
        {
            *pFound = profiles[i];
            return TRUE;
        }
    }
    return FALSE;
}

#define check_state(get, expected) check_state_(__LINE__, #get, get, expected)
static void check_state_(int line, const char *pszName, void (*pfn)(char *, SIZE_T), const char *pszExpected)
{
    char sz[1024];
    pfn(sz, sizeof(sz));
    ok_(__FILE__, line)(!strcmp(sz, pszExpected), "%s is \"%s\", expected \"%s\"\n", pszName, sz, pszExpected);
}

static void GetJaEntries(char *psz, SIZE_T cch)
{
    GetEntries(L"ja", psz, cch);
}

static BOOL HasEnabledMachineTip(LANGID langid)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    ITfCategoryMgr *pCategoryMgr = NULL;
    IEnumTfLanguageProfiles *pEnum = NULL;
    TF_LANGUAGEPROFILE profile;
    ULONG cFetched = 0;
    BOOL bFound = FALSE;

    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfiles, (void **)&pProfiles)))
    {
        CoCreateInstance(CLSID_TF_CategoryMgr, NULL, CLSCTX_INPROC_SERVER,
                         IID_ITfCategoryMgr, (void **)&pCategoryMgr);
        if (pCategoryMgr && SUCCEEDED(pProfiles->EnumLanguageProfiles(langid, &pEnum)) && pEnum)
        {
            while (!bFound && pEnum->Next(1, &profile, &cFetched) == S_OK && cFetched == 1)
            {
                const GUID *pCat = &GUID_TFCAT_TIP_KEYBOARD;
                GUID cat = { 0 };
                BOOL fEnabled = FALSE;

                if (pCategoryMgr->FindClosestCategory(profile.clsid, &cat, &pCat, 1) == S_OK &&
                    IsEqualGUID(cat, GUID_TFCAT_TIP_KEYBOARD) &&
                    SUCCEEDED(pProfiles->IsEnabledLanguageProfile(profile.clsid, langid,
                                                                  profile.guidProfile, &fEnabled)) &&
                    fEnabled)
                {
                    bFound = TRUE;
                }
            }
            pEnum->Release();
        }
        if (pCategoryMgr)
            pCategoryMgr->Release();
        pProfiles->Release();
    }
    return bFound;
}

static void CheckRegGuidValue(LPCWSTR pszSubKey, LPCWSTR pszValue, LPCWSTR pszExpected)
{
    WCHAR szBuf[64];
    DWORD cb = sizeof(szBuf);
    LSTATUS err;

    ZeroMemory(szBuf, sizeof(szBuf));
    err = RegGetValueW(HKEY_CURRENT_USER, pszSubKey, pszValue, RRF_RT_REG_SZ, NULL, szBuf, &cb);
    ok_long(err, ERROR_SUCCESS);
    ok(!_wcsicmp(szBuf, pszExpected), "%ls\\%ls is \"%ls\", expected \"%ls\"\n",
       pszSubKey, pszValue, szBuf, pszExpected);
}

static void CheckDeDefaultRegistry(LPCWSTR pszExpectedProfile)
{
    static const WCHAR szAsm[] =
        L"Software\\Microsoft\\CTF\\Assemblies\\0x00000407\\{34745C63-B2F0-4784-8B67-5E12C8701A31}";
    static const WCHAR szSort0[] =
        L"Software\\Microsoft\\CTF\\SortOrder\\AssemblyItem\\0x00000407\\{34745C63-B2F0-4784-8B67-5E12C8701A31}\\00000000";
    static const WCHAR szClsid[] = L"{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}";

    CheckRegGuidValue(szAsm, L"Default", szClsid);
    CheckRegGuidValue(szAsm, L"Profile", pszExpectedProfile);
    CheckRegGuidValue(szSort0, L"CLSID", szClsid);
    CheckRegGuidValue(szSort0, L"Profile", pszExpectedProfile);
}

static void UnloadNewLayouts(const HKL *ahklOld, int cOld, HKL hklDefaultOrig, HKL hklThreadOrig)
{
    HKL ahkl[64];
    DWORD k;
    int c, i, j;

    for (k = 1; k < 32; k++)
    {
        WCHAR szName[16], szValue[16];
        DWORD cb = sizeof(szValue);

        StringCchPrintfW(szName, _countof(szName), L"%lu", k);
        if (RegGetValueW(HKEY_CURRENT_USER, s_szPreload, szName, RRF_RT_REG_SZ, NULL, szValue, &cb))
            break;
        LoadKeyboardLayoutW(szValue, KLF_SUBSTITUTE_OK | KLF_NOTELLSHELL);
    }
    if (hklDefaultOrig)
        SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &hklDefaultOrig, 0);
    if (hklThreadOrig)
        ActivateKeyboardLayout(hklThreadOrig, 0);

    c = GetKeyboardLayoutList(_countof(ahkl), ahkl);
    for (i = 0; i < c; i++)
    {
        BOOL fOld = FALSE;
        for (j = 0; j < cOld; j++)
        {
            if (ahkl[i] == ahklOld[j])
                fOld = TRUE;
        }
        if (!fOld)
            UnloadKeyboardLayout(ahkl[i]);
    }
}

START_TEST(layouttip)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    HMODULE hInput;
    WCHAR szTip[128];
    HKL ahklOld[64], hklDefaultOrig = NULL, hklThreadOrig = GetKeyboardLayout(0);
    int cOld;

    SystemParametersInfoW(SPI_GETDEFAULTINPUTLANG, 0, &hklDefaultOrig, 0);
    CoInitialize(NULL);
    hInput = LoadLibraryW(L"input.dll");
    pInstallLayoutOrTip = (FN_InstallLayoutOrTip)GetProcAddress(hInput, "InstallLayoutOrTip");
    pSetDefaultLayoutOrTip = (FN_SetDefaultLayoutOrTip)GetProcAddress(hInput, "SetDefaultLayoutOrTip");
    pEnumEnabledLayoutOrTip = (FN_EnumEnabledLayoutOrTip)GetProcAddress(hInput, "EnumEnabledLayoutOrTip");
    if (!pInstallLayoutOrTip || !pSetDefaultLayoutOrTip || !pEnumEnabledLayoutOrTip)
    {
        skip("input.dll layout functions are missing\n");
        CoUninitialize();
        return;
    }
    cOld = GetKeyboardLayoutList(_countof(ahklOld), ahklOld);
    BackupKey(s_szUserProfile, L"UserProfile");
    BackupKey(s_szPreload, L"Preload");
    BackupKey(s_szSubstitutes, L"Substitutes");
    BackupKey(s_szAssembliesRoot, L"Assemblies");
    BackupKey(s_szSortOrderRoot, L"SortOrder");
    BackupKey(s_szUserTipRoot, L"UserTip");
    if (!TestTip_Register())
    {
        skip("Cannot register the test text service; run as administrator\n");
        TestTip_Unregister();
        RestoreKey(s_szUserProfile, L"UserProfile");
        RestoreKey(s_szPreload, L"Preload");
        RestoreKey(s_szSubstitutes, L"Substitutes");
        RestoreKey(s_szAssembliesRoot, L"Assemblies");
        RestoreKey(s_szSortOrderRoot, L"SortOrder");
        RestoreKey(s_szUserTipRoot, L"UserTip");
        RegDeleteTreeW(HKEY_CURRENT_USER, s_szBackup);
        CoUninitialize();
        return;
    }
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, NULL, CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfiles, (void **)&pProfiles)))
    {
        pProfiles->AddLanguageProfile(CLSID_TestTip, 0x0411, GUID_TestTipProfile, L"Test TIP", 8, NULL, 0, 0);
        pProfiles->EnableLanguageProfile(CLSID_TestTip, 0x0411, GUID_TestTipProfile, TRUE);
        pProfiles->AddLanguageProfile(CLSID_TestTip, 0x0407, GUID_TestTipProfile, L"Test TIP DE", 11, NULL, 0, 0);
        pProfiles->EnableLanguageProfile(CLSID_TestTip, 0x0407, GUID_TestTipProfile, TRUE);
        pProfiles->AddLanguageProfile(CLSID_TestTip, 0x0407, GUID_TestTipProfile2, L"Test TIP DE 2", 13, NULL, 0, 0);
        pProfiles->EnableLanguageProfile(CLSID_TestTip, 0x0407, GUID_TestTipProfile2, TRUE);
        pProfiles->Release();
        pProfiles = NULL;
    }

    StringCchPrintfW(szTip, _countof(szTip),
                     L"0411:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}");
    SetEnglishOnly();
    ok_int(pInstallLayoutOrTip(szTip, 0), TRUE);
    check_state(GetLanguages, "en-US|ja");
    check_state(GetJaEntries, "0411:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}=1");
    check_state(GetPreload, "00000409|00000411");

    ok_int(pInstallLayoutOrTip(szTip, 0x2), TRUE);
    check_state(GetLanguages, "en-US|ja");
    check_state(GetPreload, "00000411|00000409");
    {
        LAYOUTORTIPPROFILE entry;
        ZeroMemory(&entry, sizeof(entry));
        ok(FindEnumEntry(szTip, &entry), "the text service is not enumerated\n");
        ok_long(entry.dwProfileType, 1);
        ok_long(entry.dwFlags, 1);
        ok(entry.langid == 0x0411, "langid 0x%04x\n", entry.langid);
        ok(IsEqualGUID(entry.clsid, CLSID_TestTip), "wrong CLSID\n");
        ok(IsEqualGUID(entry.guidProfile, GUID_TestTipProfile), "wrong profile\n");
        ok(IsEqualGUID(entry.catid, GUID_TFCAT_TIP_KEYBOARD), "wrong category\n");
        ok_long(entry.dwSubstituteLayout, 0);
    }

    ok_int(pInstallLayoutOrTip(szTip, 0x1), TRUE);
    check_state(GetLanguages, "en-US");
    check_state(GetJaEntries, "(none)");
    {
        const char *pszExpectedPreload = HasEnabledMachineTip(0x0411) ? "00000411|00000409" : "00000409";
        check_state(GetPreload, pszExpectedPreload);

        SetLastError(0xdeadbeef);
        ok_int(pInstallLayoutOrTip(L"0411:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}", 0), FALSE);
        trace("a CLSID without a profile sets error %lu\n", GetLastError());
        SetLastError(0xdeadbeef);
        ok_int(pInstallLayoutOrTip(L"0411:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{bad}", 0), FALSE);
        trace("a malformed profile sets error %lu\n", GetLastError());
        ok_int(pInstallLayoutOrTip(L"0411:{6B3A3F4F-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}", 0), TRUE);
        check_state(GetLanguages, "en-US");
        check_state(GetPreload, pszExpectedPreload);
    }

    {
        static const WCHAR szDeTip1[] = L"0407:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}";
        static const WCHAR szDeTip2[] = L"0407:{6B3A3F40-51D2-4C1E-9A37-1F528C0E4D71}{6B3A3F42-51D2-4C1E-9A37-1F528C0E4D71}";
        LAYOUTORTIPPROFILE entry;

        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\CTF\\Assemblies\\0x00000407");
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\CTF\\SortOrder\\AssemblyItem\\0x00000407");
        SetEnglishOnly();
        LoadKeyboardLayoutW(L"00000407", 0);
        ok_int(pInstallLayoutOrTip(szDeTip1, 0x2), TRUE);
        ok_int(pInstallLayoutOrTip(szDeTip2, 0), TRUE);
        ok_int(pSetDefaultLayoutOrTip(szDeTip1, 0x2), TRUE);

        /*
         * On Windows 11 26H2 (10.0.26300.10251), SetDefaultLayoutOrTip(..., SDLOT_NOAPPLYTOCURRENTSESSION)
         * immediately updates Assemblies and SortOrder\00000000 in the registry, while
         * ITfInputProcessorProfiles::GetDefaultLanguageProfile lags one update behind (returning
         * GUID_NULL after step 1 and tip1 after step 2). Verify the persisted contract directly.
         */
        CheckDeDefaultRegistry(L"{6B3A3F41-51D2-4C1E-9A37-1F528C0E4D71}");
        ZeroMemory(&entry, sizeof(entry));
        ok(FindEnumEntry(szDeTip1, &entry), "first profile not enumerated\n");
        ok_long(entry.dwFlags, 1);

        ok_int(pSetDefaultLayoutOrTip(szDeTip2, 0x2), TRUE);
        CheckDeDefaultRegistry(L"{6B3A3F42-51D2-4C1E-9A37-1F528C0E4D71}");
        ZeroMemory(&entry, sizeof(entry));
        ok(FindEnumEntry(szDeTip2, &entry), "second profile not enumerated\n");
        ok_long(entry.dwFlags, 1);

        pInstallLayoutOrTip(szDeTip1, 0x1);
        pInstallLayoutOrTip(szDeTip2, 0x1);
    }

    TestTip_Unregister();
    RestoreKey(s_szUserProfile, L"UserProfile");
    RestoreKey(s_szPreload, L"Preload");
    RestoreKey(s_szSubstitutes, L"Substitutes");
    RestoreKey(s_szAssembliesRoot, L"Assemblies");
    RestoreKey(s_szSortOrderRoot, L"SortOrder");
    RestoreKey(s_szUserTipRoot, L"UserTip");
    RegDeleteTreeW(HKEY_CURRENT_USER, s_szBackup);
    UnloadNewLayouts(ahklOld, cOld, hklDefaultOrig, hklThreadOrig);
    CoUninitialize();
}
