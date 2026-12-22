/*
 * PROJECT:     LiberNT input.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keyboard layout and text service installation API
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "input.h"

#define NDEBUG
#include <debug.h>

#define SDLOT_NOAPPLYTOCURRENTSESSION   0x00000001
#define SDLOT_APPLYTOCURRENTTHREAD      0x00000002

typedef struct
{
    LANGID langid;
    BOOL fEmpty;
    BOOL fTip;
    CLSID clsid;
    GUID guidProfile;
    DWORD dwKlid;
} LAYOUT_OR_TIP;

typedef struct
{
    DWORD dwLogical;
    DWORD dwPhysical;
} PRELOAD_SLOT;

typedef struct
{
    PRELOAD_SLOT slots[64];
    UINT cKlid;
} PRELOAD_LIST;

typedef HRESULT (WINAPI *FN_TF_CreateInputProcessorProfiles)(ITfInputProcessorProfiles **);

static const struct
{
    LANGID langid;
    LPCWSTR pszTag;
} s_LanguageTags[] =
{
    { 0x0402, L"bg" },
    { 0x0404, L"zh-Hant-TW" },
    { 0x0405, L"cs" },
    { 0x0406, L"da" },
    { 0x0408, L"el" },
    { 0x040B, L"fi" },
    { 0x040D, L"he" },
    { 0x040E, L"hu" },
    { 0x040F, L"is" },
    { 0x0411, L"ja" },
    { 0x0412, L"ko" },
    { 0x0414, L"nb" },
    { 0x0415, L"pl" },
    { 0x0419, L"ru" },
    { 0x041B, L"sk" },
    { 0x041E, L"th" },
    { 0x041F, L"tr" },
    { 0x0422, L"uk" },
    { 0x0423, L"be" },
    { 0x0424, L"sl" },
    { 0x0425, L"et" },
    { 0x0426, L"lv" },
    { 0x0427, L"lt" },
    { 0x0429, L"fa" },
    { 0x042A, L"vi" },
    { 0x0439, L"hi" },
    { 0x043F, L"kk" },
    { 0x0444, L"tt-Cyrl" },
    { 0x0456, L"gl" },
    { 0x0804, L"zh-Hans-CN" },
    { 0x0C04, L"zh-Hant-HK" },
    { 0x1404, L"zh-Hant-MO" },
};

static const WCHAR s_szUserProfileKey[] = L"Control Panel\\International\\User Profile";
static const WCHAR s_szPreloadKey[] = L"Keyboard Layout\\Preload";
static const WCHAR s_szSubstitutesKey[] = L"Keyboard Layout\\Substitutes";
static const WCHAR s_szUserTipKey[] = L"Software\\Microsoft\\CTF\\TIP";
static const WCHAR s_szSortOrderKey[] = L"Software\\Microsoft\\CTF\\SortOrder\\AssemblyItem";
static const WCHAR s_szAssembliesKey[] = L"Software\\Microsoft\\CTF\\Assemblies";
static const WCHAR s_szSoftwareTipKey[] = L"Microsoft\\CTF\\TIP";

static BOOL
OpenRegistryRoot(
    _In_ HKEY hDefaultRoot,
    _In_opt_ LPCWSTR pszDefaultSubKey,
    _In_opt_ LPCWSTR pszOverride,
    _In_ REGSAM samDesired,
    _Out_ HKEY *phKey,
    _Out_ BOOL *pbClose)
{
    static const struct
    {
        LPCWSTR pszPrefix;
        SIZE_T cchPrefix;
        HKEY hRoot;
    } s_Roots[] =
    {
        { L"HKEY_CURRENT_USER", 17, HKEY_CURRENT_USER },
        { L"HKCU",              4,  HKEY_CURRENT_USER },
        { L"HKEY_USERS",        10, HKEY_USERS },
        { L"HKU",               3,  HKEY_USERS },
        { L"HKEY_LOCAL_MACHINE",18, HKEY_LOCAL_MACHINE },
        { L"HKLM",              4,  HKEY_LOCAL_MACHINE },
    };
    HKEY hRoot = (hDefaultRoot == HKEY_LOCAL_MACHINE) ? HKEY_LOCAL_MACHINE : HKEY_USERS;
    LPCWSTR pszSubKey;
    LSTATUS lError;
    UINT i;

    ASSERT(phKey != NULL);
    ASSERT(pbClose != NULL);

    *phKey = NULL;
    *pbClose = FALSE;

    if (!pszOverride)
    {
        if (!pszDefaultSubKey)
        {
            *phKey = hDefaultRoot;
            return TRUE;
        }
        lError = RegOpenKeyExW(hDefaultRoot, pszDefaultSubKey, 0, samDesired, phKey);
        if (lError != ERROR_SUCCESS)
        {
            SetLastError(lError);
            return FALSE;
        }
        *pbClose = TRUE;
        return TRUE;
    }

    if (!pszOverride[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    pszSubKey = pszOverride;
    for (i = 0; i < _countof(s_Roots); ++i)
    {
        SIZE_T cch = s_Roots[i].cchPrefix;
        if (!_wcsnicmp(pszOverride, s_Roots[i].pszPrefix, cch) &&
            (!pszOverride[cch] || pszOverride[cch] == L'\\'))
        {
            hRoot = s_Roots[i].hRoot;
            pszSubKey = pszOverride[cch] ? (pszOverride + cch + 1) : NULL;
            break;
        }
    }

    if (!pszSubKey || !pszSubKey[0])
    {
        if (hRoot == HKEY_USERS)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        *phKey = hRoot;
        return TRUE;
    }

    lError = RegOpenKeyExW(hRoot, pszSubKey, 0, samDesired, phKey);
    if (lError != ERROR_SUCCESS)
    {
        SetLastError(lError);
        return FALSE;
    }
    *pbClose = TRUE;
    return TRUE;
}

static void
CloseRegistryRoot(_In_opt_ HKEY hKey, _In_ BOOL bClose)
{
    if (bClose && hKey)
        RegCloseKey(hKey);
}

static BOOL
ParseGuid(_In_ LPCWSTR psz, _Out_ GUID *pGuid)
{
    WCHAR sz[39];
    if (psz[0] != L'{' || psz[37] != L'}')
        return FALSE;
    CopyMemory(sz, psz, 38 * sizeof(WCHAR));
    sz[38] = UNICODE_NULL;
    return SUCCEEDED(CLSIDFromString(sz, pGuid));
}

static BOOL
IsAtEnd(_In_ LPCWSTR psz)
{
    return !psz[0] || (psz[0] == L';' && !psz[1]);
}

static LPCWSTR
ParseHex(_In_ LPCWSTR psz, _Out_ ULONG *pValue)
{
    ULONGLONG value = 0;
    LPCWSTR pszStart;

    if (psz[0] == L'0' && (psz[1] == L'x' || psz[1] == L'X'))
        psz += 2;
    for (pszStart = psz; iswxdigit(*psz); ++psz)
    {
        value = value * 16 + (iswdigit(*psz) ? *psz - L'0' : (towlower(*psz) - L'a' + 10));
        if (value > ULONG_MAX)
            return NULL;
    }
    if (psz == pszStart)
        return NULL;
    *pValue = (ULONG)value;
    return psz;
}

static LPCWSTR
ParseEntry(_In_ LPCWSTR psz, _Out_ LAYOUT_OR_TIP *pEntry)
{
    LPCWSTR pszEnd;
    ULONG langid;

    ASSERT(psz != NULL);
    ASSERT(pEntry != NULL);

    ZeroMemory(pEntry, sizeof(*pEntry));

    if (*psz == L';')
        ++psz;
    if (!*psz)
        return NULL;

    pszEnd = ParseHex(psz, &langid);
    if (!pszEnd || *pszEnd != L':' || langid == 0 || langid > 0xFFFF)
        return NULL;
    pEntry->langid = (LANGID)langid;
    psz = pszEnd + 1;

    if (!*psz || *psz == L';')
    {
        pEntry->fEmpty = TRUE;
        return psz;
    }

    if (*psz == L'{')
    {
        if (wcslen(psz) < 76 || !ParseGuid(psz, &pEntry->clsid) || !ParseGuid(psz + 38, &pEntry->guidProfile))
            return NULL;
        pEntry->fTip = TRUE;
        psz += 76;
    }
    else
    {
        psz = ParseHex(psz, &pEntry->dwKlid);
        if (!psz)
            return NULL;
    }

    if (*psz && *psz != L';')
        return NULL;
    return psz;
}

static void
FormatEntryName(_In_ const LAYOUT_OR_TIP *pEntry, _In_ BOOL bLower, _Out_writes_(cch) LPWSTR psz, _In_ SIZE_T cch)
{
    WCHAR szClsid[39], szProfile[39];

    ASSERT(pEntry != NULL);
    ASSERT(psz != NULL);

    if (!pEntry->fTip)
    {
        StringCchPrintfW(psz, cch, bLower ? L"%04x:%08x" : L"%04X:%08X", pEntry->langid, pEntry->dwKlid);
        return;
    }

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));
    StringCchPrintfW(psz, cch, bLower ? L"%04x:%s%s" : L"%04X:%s%s", pEntry->langid, szClsid, szProfile);
}

ITfInputProcessorProfiles *
CreateProfiles(_Out_ HMODULE *phMsctf)
{
    FN_TF_CreateInputProcessorProfiles fnCreate;
    ITfInputProcessorProfiles *pProfiles = NULL;

    *phMsctf = LoadLibraryW(L"msctf.dll");
    if (!*phMsctf)
        return NULL;

    fnCreate = (FN_TF_CreateInputProcessorProfiles)GetProcAddress(*phMsctf, "TF_CreateInputProcessorProfiles");
    if (!fnCreate || FAILED(fnCreate(&pProfiles)))
    {
        FreeLibrary(*phMsctf);
        *phMsctf = NULL;
        return NULL;
    }
    return pProfiles;
}

VOID
ReleaseProfiles(_In_opt_ ITfInputProcessorProfiles *pProfiles, _In_opt_ HMODULE hMsctf)
{
    if (pProfiles)
        ITfInputProcessorProfiles_Release(pProfiles);
    if (hMsctf)
        FreeLibrary(hMsctf);
}

static void
ReadPreload(_In_ HKEY hUserRoot, _Out_ PRELOAD_LIST *pList)
{
    HKEY hPreload, hSubst = NULL;
    UINT i;

    ASSERT(pList != NULL);
    pList->cKlid = 0;

    if (RegOpenKeyExW(hUserRoot, s_szPreloadKey, 0, KEY_READ, &hPreload) != ERROR_SUCCESS)
        return;
    RegOpenKeyExW(hUserRoot, s_szSubstitutesKey, 0, KEY_READ, &hSubst);

    for (i = 1; pList->cKlid < _countof(pList->slots); ++i)
    {
        WCHAR szName[CCH_ULONG_DEC + 1], szValue[CCH_LAYOUT_ID + 1], szSubst[CCH_LAYOUT_ID + 1];
        DWORD cbValue = sizeof(szValue), dwType, dwLogical, dwPhysical;
        LONG lError;

        StringCchPrintfW(szName, _countof(szName), L"%u", i);
        ZeroMemory(szValue, sizeof(szValue));
        lError = RegQueryValueExW(hPreload, szName, NULL, &dwType, (LPBYTE)szValue, &cbValue);
        if (lError == ERROR_FILE_NOT_FOUND)
            break;
        if (lError != ERROR_SUCCESS || dwType != REG_SZ)
            continue;

        szValue[_countof(szValue) - 1] = UNICODE_NULL;
        dwLogical = wcstoul(szValue, NULL, 16);
        dwPhysical = dwLogical;

        if (hSubst)
        {
            DWORD cbSubst = sizeof(szSubst), dwSubstType;
            ZeroMemory(szSubst, sizeof(szSubst));
            if (RegQueryValueExW(hSubst, szValue, NULL, &dwSubstType, (LPBYTE)szSubst, &cbSubst) == ERROR_SUCCESS &&
                dwSubstType == REG_SZ)
            {
                szSubst[_countof(szSubst) - 1] = UNICODE_NULL;
                dwPhysical = wcstoul(szSubst, NULL, 16);
            }
        }

        pList->slots[pList->cKlid].dwLogical = dwLogical;
        pList->slots[pList->cKlid].dwPhysical = dwPhysical;
        ++pList->cKlid;
    }

    if (hSubst)
        RegCloseKey(hSubst);
    RegCloseKey(hPreload);
}

static BOOL
HasLogicalKlid(_In_ const PRELOAD_LIST *pList, _In_ DWORD dwLogical)
{
    UINT i;
    for (i = 0; i < pList->cKlid; ++i)
    {
        if (pList->slots[i].dwLogical == dwLogical)
            return TRUE;
    }
    return FALSE;
}

static DWORD
QueryTipSubstituteLayout(_In_ HKEY hSoftwareRoot, _In_ const LAYOUT_OR_TIP *pEntry);

static DWORD
EntryPhysicalKlid(_In_opt_ HKEY hSoftwareRoot, _In_ const LAYOUT_OR_TIP *pEntry)
{
    DWORD dwSubst;

    ASSERT(pEntry != NULL);
    if (!pEntry->fTip)
        return pEntry->dwKlid;

    dwSubst = hSoftwareRoot ? QueryTipSubstituteLayout(hSoftwareRoot, pEntry) : 0;
    if (dwSubst)
    {
        if (!(dwSubst & 0xF0000000UL) && HIWORD(dwSubst) != 0)
            return (DWORD)HIWORD(dwSubst);
        return dwSubst;
    }
    return (DWORD)pEntry->langid;
}

static DWORD
AllocateLogicalKlid(_In_ const PRELOAD_LIST *pList, _In_ LANGID langid)
{
    DWORD dwBase = (DWORD)langid;
    ULONG uCount;

    ASSERT(pList != NULL);
    ASSERT(langid != 0);

    if (!HasLogicalKlid(pList, dwBase))
        return dwBase;

    for (uCount = 1; uCount <= 0x0FFF; ++uCount)
    {
        DWORD dwSubst = SUBST_MASK | (uCount << 16) | (DWORD)langid;
        if (!HasLogicalKlid(pList, dwSubst))
            return dwSubst;
    }
    return dwBase;
}

static INT
FindPreloadForEntry(
    _In_opt_ HKEY hSoftwareRoot,
    _In_ const PRELOAD_LIST *pList,
    _In_ const LAYOUT_OR_TIP *pEntry)
{
    DWORD dwPhysical;
    UINT i;

    ASSERT(pList != NULL);
    ASSERT(pEntry != NULL);

    dwPhysical = EntryPhysicalKlid(hSoftwareRoot, pEntry);
    for (i = 0; i < pList->cKlid; ++i)
    {
        if (LOWORD(pList->slots[i].dwLogical) == pEntry->langid &&
            pList->slots[i].dwPhysical == dwPhysical)
        {
            return (INT)i;
        }
    }
    return -1;
}

static INT
EnsurePreloadForEntry(
    _In_opt_ HKEY hSoftwareRoot,
    _Inout_ PRELOAD_LIST *pList,
    _In_ const LAYOUT_OR_TIP *pEntry)
{
    INT index = FindPreloadForEntry(hSoftwareRoot, pList, pEntry);
    DWORD dwPhysical, dwLogical;

    if (index >= 0)
        return index;
    if (pList->cKlid >= _countof(pList->slots))
        return -1;

    dwPhysical = EntryPhysicalKlid(hSoftwareRoot, pEntry);
    dwLogical = AllocateLogicalKlid(pList, pEntry->langid);
    pList->slots[pList->cKlid].dwLogical = dwLogical;
    pList->slots[pList->cKlid].dwPhysical = dwPhysical;
    return (INT)pList->cKlid++;
}

static void
RemovePreloadAt(
    _Inout_ PRELOAD_LIST *pList,
    _In_ UINT index,
    _Inout_updates_opt_(64) DWORD *pdwRemovedLogical,
    _Inout_opt_ UINT *pcRemoved)
{
    DWORD dwLogical;

    ASSERT(pList != NULL);
    ASSERT(index < pList->cKlid);

    dwLogical = pList->slots[index].dwLogical;
    if (pdwRemovedLogical && pcRemoved && *pcRemoved < 64)
        pdwRemovedLogical[(*pcRemoved)++] = dwLogical;

    MoveMemory(&pList->slots[index], &pList->slots[index + 1],
               (pList->cKlid - index - 1) * sizeof(pList->slots[0]));
    --pList->cKlid;
}

static void
MakePreloadDefault(_Inout_ PRELOAD_LIST *pList, _In_ UINT index)
{
    PRELOAD_SLOT slot;

    ASSERT(pList != NULL);
    ASSERT(index < pList->cKlid);

    slot = pList->slots[index];
    MoveMemory(&pList->slots[1], &pList->slots[0], index * sizeof(pList->slots[0]));
    pList->slots[0] = slot;
}

static BOOL
WritePreload(
    _In_ HKEY hUserRoot,
    _Inout_ PRELOAD_LIST *pList,
    _In_reads_opt_(cRemoved) const DWORD *pdwRemovedLogical,
    _In_ UINT cRemoved,
    _In_ BOOL bCleanSubstitutes)
{
    HKEY hPreload, hSubst = NULL;
    UINT i, j;

    ASSERT(pList != NULL);
    ASSERT(pList->cKlid <= _countof(pList->slots));

    for (i = 2; i < pList->cKlid; ++i)
    {
        PRELOAD_SLOT slot = pList->slots[i];
        for (j = i; j > 1 && pList->slots[j - 1].dwLogical > slot.dwLogical; --j)
            pList->slots[j] = pList->slots[j - 1];
        pList->slots[j] = slot;
    }

    RegDeleteTreeW(hUserRoot, s_szPreloadKey);
    if (RegCreateKeyExW(hUserRoot, s_szPreloadKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hPreload,
                        NULL) != ERROR_SUCCESS)
        return FALSE;

    for (i = 0; i < pList->cKlid; ++i)
    {
        WCHAR szName[CCH_ULONG_DEC + 1], szKlid[CCH_LAYOUT_ID + 1];
        StringCchPrintfW(szName, _countof(szName), L"%u", i + 1);
        StringCchPrintfW(szKlid, _countof(szKlid), L"%08lx", pList->slots[i].dwLogical);
        RegSetValueExW(hPreload, szName, 0, REG_SZ, (const BYTE *)szKlid,
                       (DWORD)(wcslen(szKlid) + 1) * sizeof(WCHAR));
    }
    RegCloseKey(hPreload);

    if (bCleanSubstitutes)
    {
        RegDeleteTreeW(hUserRoot, s_szSubstitutesKey);
    }
    else if (pdwRemovedLogical && cRemoved > 0 &&
             RegOpenKeyExW(hUserRoot, s_szSubstitutesKey, 0, KEY_SET_VALUE, &hSubst) == ERROR_SUCCESS)
    {
        for (i = 0; i < cRemoved; ++i)
        {
            WCHAR szLogical[CCH_LAYOUT_ID + 1];
            StringCchPrintfW(szLogical, _countof(szLogical), L"%08lx", pdwRemovedLogical[i]);
            RegDeleteValueW(hSubst, szLogical);
        }
        RegCloseKey(hSubst);
        hSubst = NULL;
    }

    for (i = 0; i < pList->cKlid; ++i)
    {
        WCHAR szLogical[CCH_LAYOUT_ID + 1], szPhysical[CCH_LAYOUT_ID + 1];
        if (pList->slots[i].dwLogical == pList->slots[i].dwPhysical)
            continue;
        if (!hSubst &&
            RegCreateKeyExW(hUserRoot, s_szSubstitutesKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hSubst,
                            NULL) != ERROR_SUCCESS)
        {
            break;
        }
        StringCchPrintfW(szLogical, _countof(szLogical), L"%08lx", pList->slots[i].dwLogical);
        StringCchPrintfW(szPhysical, _countof(szPhysical), L"%08lx", pList->slots[i].dwPhysical);
        RegSetValueExW(hSubst, szLogical, 0, REG_SZ, (const BYTE *)szPhysical,
                       (DWORD)(wcslen(szPhysical) + 1) * sizeof(WCHAR));
    }
    if (hSubst)
        RegCloseKey(hSubst);

    return TRUE;
}

static BOOL
FindEntryValue(_In_ HKEY hUserProfile, _In_ const LAYOUT_OR_TIP *pEntry, _Out_writes_(cchSubKey) LPWSTR pszSubKey,
               _In_ DWORD cchSubKey)
{
    WCHAR szName[MAX_PATH];
    DWORD dwIndex;

    FormatEntryName(pEntry, FALSE, szName, _countof(szName));
    for (dwIndex = 0;; ++dwIndex)
    {
        HKEY hLang;
        DWORD cch = cchSubKey;
        LSTATUS error;

        if (RegEnumKeyExW(hUserProfile, dwIndex, pszSubKey, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            return FALSE;
        if (RegOpenKeyExW(hUserProfile, pszSubKey, 0, KEY_QUERY_VALUE, &hLang) != ERROR_SUCCESS)
            continue;
        error = RegQueryValueExW(hLang, szName, NULL, NULL, NULL, NULL);
        RegCloseKey(hLang);
        if (error == ERROR_SUCCESS)
            return TRUE;
    }
}

static void
GetLanguageSubKey(_In_ HKEY hUserProfile, _In_ LANGID langid, _Out_writes_(cchSubKey) LPWSTR pszSubKey,
                  _In_ DWORD cchSubKey)
{
    WCHAR szPrefix[6];
    DWORD dwIndex;

    StringCchPrintfW(szPrefix, _countof(szPrefix), L"%04X:", langid);

    for (dwIndex = 0;; ++dwIndex)
    {
        HKEY hLang;
        DWORD cch = cchSubKey, dwValue;
        BOOL bFound = FALSE;

        if (RegEnumKeyExW(hUserProfile, dwIndex, pszSubKey, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hUserProfile, pszSubKey, 0, KEY_QUERY_VALUE, &hLang) != ERROR_SUCCESS)
            continue;
        for (dwValue = 0; !bFound; ++dwValue)
        {
            WCHAR szName[MAX_PATH];
            DWORD cchName = _countof(szName);
            if (RegEnumValueW(hLang, dwValue, szName, &cchName, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            bFound = !_wcsnicmp(szName, szPrefix, 5);
        }
        RegCloseKey(hLang);
        if (bFound)
            return;
    }

    for (dwIndex = 0; dwIndex < _countof(s_LanguageTags); ++dwIndex)
    {
        if (s_LanguageTags[dwIndex].langid == langid)
        {
            StringCchCopyW(pszSubKey, cchSubKey, s_LanguageTags[dwIndex].pszTag);
            return;
        }
    }

    if (!LCIDToLocaleName(MAKELCID(langid, SORT_DEFAULT), pszSubKey, cchSubKey, 0))
        StringCchPrintfW(pszSubKey, cchSubKey, L"%04X", langid);
}

static BOOL
ReadLanguages(_In_ HKEY hUserProfile, _Out_writes_(cch) LPWSTR pszMulti, _In_ DWORD cch)
{
    DWORD cb = (cch - 2) * sizeof(WCHAR), dwType;

    ZeroMemory(pszMulti, cch * sizeof(WCHAR));
    if (RegQueryValueExW(hUserProfile, L"Languages", NULL, &dwType, (LPBYTE)pszMulti, &cb) != ERROR_SUCCESS ||
        dwType != REG_MULTI_SZ)
    {
        ZeroMemory(pszMulti, cch * sizeof(WCHAR));
        return FALSE;
    }
    return TRUE;
}

static void
WriteLanguages(_In_ HKEY hUserProfile, _In_ LPCWSTR pszMulti)
{
    LPCWSTR p = pszMulti;
    while (*p)
        p += wcslen(p) + 1;
    RegSetValueExW(hUserProfile, L"Languages", 0, REG_MULTI_SZ, (const BYTE *)pszMulti,
                   (DWORD)(p - pszMulti + 1) * sizeof(WCHAR));
}

static void
AddLanguage(_In_ HKEY hUserProfile, _In_ LPCWSTR pszTag)
{
    WCHAR szMulti[1024];
    LPWSTR p;

    ReadLanguages(hUserProfile, szMulti, _countof(szMulti));
    for (p = szMulti; *p; p += wcslen(p) + 1)
    {
        if (!_wcsicmp(p, pszTag))
            return;
    }
    if ((SIZE_T)(p - szMulti) + wcslen(pszTag) + 2 > _countof(szMulti))
        return;
    StringCchCopyW(p, _countof(szMulti) - (p - szMulti), pszTag);
    p[wcslen(pszTag) + 1] = UNICODE_NULL;
    WriteLanguages(hUserProfile, szMulti);
}

static void
RemoveLanguage(_In_ HKEY hUserProfile, _In_ LPCWSTR pszTag)
{
    WCHAR szMulti[1024], szNew[1024];
    LPWSTR p, q = szNew;

    if (!ReadLanguages(hUserProfile, szMulti, _countof(szMulti)))
        return;
    ZeroMemory(szNew, sizeof(szNew));
    for (p = szMulti; *p; p += wcslen(p) + 1)
    {
        if (!_wcsicmp(p, pszTag))
            continue;
        StringCchCopyW(q, _countof(szNew) - (q - szNew), p);
        q += wcslen(p) + 1;
    }
    WriteLanguages(hUserProfile, szNew);
}

static BOOL
LanguageHasEntries(_In_ HKEY hUserProfile, _In_ LPCWSTR pszSubKey)
{
    HKEY hLang;
    DWORD cValues = 0;

    if (RegOpenKeyExW(hUserProfile, pszSubKey, 0, KEY_QUERY_VALUE, &hLang) != ERROR_SUCCESS)
        return FALSE;
    RegQueryInfoKeyW(hLang, NULL, NULL, NULL, NULL, NULL, NULL, &cValues, NULL, NULL, NULL, NULL);
    RegCloseKey(hLang);
    return cValues != 0;
}

static BOOL
IsTipRegisteredInSoftware(_In_ HKEY hSoftwareRoot, _In_ const LAYOUT_OR_TIP *pEntry)
{
    WCHAR szClsid[39], szProfile[39], szCatid[39], szKey[MAX_PATH];
    HKEY hKey;

    ASSERT(pEntry != NULL);
    ASSERT(pEntry->fTip);

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));
    StringFromGUID2(&GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));

    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\LanguageProfile\\0x%08x\\%s",
                     s_szSoftwareTipKey, szClsid, pEntry->langid, szProfile);
    if (RegOpenKeyExW(hSoftwareRoot, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);

    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\Category\\Category\\%s\\%s",
                     s_szSoftwareTipKey, szClsid, szCatid, szClsid);
    if (RegOpenKeyExW(hSoftwareRoot, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hKey);
    return TRUE;
}

static BOOL
IsTipRegistered(
    _In_ HKEY hSoftwareRoot,
    _In_opt_ ITfInputProcessorProfiles *pProfiles,
    _In_ const LAYOUT_OR_TIP *pEntry)
{
    IEnumTfLanguageProfiles *pEnum = NULL;
    TF_LANGUAGEPROFILE profile;
    ULONG cFetched;
    BOOL bFound = FALSE;

    if (!pProfiles)
        return IsTipRegisteredInSoftware(hSoftwareRoot, pEntry);

    if (FAILED(ITfInputProcessorProfiles_EnumLanguageProfiles(pProfiles, pEntry->langid, &pEnum)) || !pEnum)
        return FALSE;
    while (!bFound && IEnumTfLanguageProfiles_Next(pEnum, 1, &profile, &cFetched) == S_OK && cFetched)
    {
        bFound = IsEqualCLSID(&profile.clsid, &pEntry->clsid) &&
                 IsEqualGUID(&profile.guidProfile, &pEntry->guidProfile) &&
                 IsEqualGUID(&profile.catid, &GUID_TFCAT_TIP_KEYBOARD);
    }
    IEnumTfLanguageProfiles_Release(pEnum);
    return bFound;
}

static BOOL
IsTipProfileEnabled(
    _In_ HKEY hUserRoot,
    _In_ HKEY hSoftwareRoot,
    _In_ const LAYOUT_OR_TIP *pEntry)
{
    WCHAR szClsid[39], szProfile[39], szKey[MAX_PATH];
    DWORD dwEnable = 1, cbEnable;

    ASSERT(pEntry != NULL);
    ASSERT(pEntry->fTip);

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));

    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\LanguageProfile\\0x%08x\\%s",
                     s_szUserTipKey, szClsid, (UINT)pEntry->langid, szProfile);
    cbEnable = sizeof(dwEnable);
    if (RegGetValueW(hUserRoot, szKey, L"Enable", RRF_RT_REG_DWORD, NULL, &dwEnable, &cbEnable) == ERROR_SUCCESS)
        return dwEnable != 0;

    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\LanguageProfile\\0x%08x\\%s",
                     s_szSoftwareTipKey, szClsid, (UINT)pEntry->langid, szProfile);
    cbEnable = sizeof(dwEnable);
    if (RegGetValueW(hSoftwareRoot, szKey, L"Enable", RRF_RT_REG_DWORD, NULL, &dwEnable, &cbEnable) == ERROR_SUCCESS)
        return dwEnable != 0;

    return TRUE;
}

static BOOL
IsKeyboardCategoryTipKey(_In_ HKEY hTipKey)
{
    WCHAR szCatid[39], szPath[128], szItem[64];
    DWORD cchItem = _countof(szItem);
    BOOL bHasItem = FALSE;
    HKEY hCat;

    StringFromGUID2(&GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szPath, _countof(szPath), L"Category\\Category\\%s", szCatid);
    if (RegOpenKeyExW(hTipKey, szPath, 0, KEY_READ, &hCat) != ERROR_SUCCESS)
        return FALSE;
    if (RegEnumKeyExW(hCat, 0, szItem, &cchItem, NULL, NULL, NULL, NULL) == ERROR_SUCCESS)
        bHasItem = TRUE;
    RegCloseKey(hCat);
    return bHasItem;
}

static void
CollectMachineKeyboardTipsForLanguage(
    _In_ HKEY hSoftwareRoot,
    _In_ LANGID langid,
    _Inout_updates_(cMaxEntries) LAYOUT_OR_TIP *pEntries,
    _Inout_ UINT *pcEntries,
    _In_ UINT cMaxEntries)
{
    HKEY hTipsRoot;
    WCHAR szCatLang[64];
    DWORD dwClsidIndex;

    ASSERT(pEntries != NULL);
    ASSERT(pcEntries != NULL);

    if (!langid || RegOpenKeyExW(hSoftwareRoot, s_szSoftwareTipKey, 0, KEY_READ, &hTipsRoot) != ERROR_SUCCESS)
        return;

    StringCchPrintfW(szCatLang, _countof(szCatLang), L"LanguageProfile\\0x%08x", (UINT)langid);
    for (dwClsidIndex = 0; *pcEntries < cMaxEntries; ++dwClsidIndex)
    {
        WCHAR szClsid[64];
        DWORD cchClsid = _countof(szClsid), dwProfIndex;
        HKEY hTipKey, hLangKey;
        CLSID clsid;

        if (RegEnumKeyExW(hTipsRoot, dwClsidIndex, szClsid, &cchClsid, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (CLSIDFromString(szClsid, &clsid) != S_OK)
            continue;
        if (RegOpenKeyExW(hTipsRoot, szClsid, 0, KEY_READ, &hTipKey) != ERROR_SUCCESS)
            continue;
        if (!IsKeyboardCategoryTipKey(hTipKey))
        {
            RegCloseKey(hTipKey);
            continue;
        }
        if (RegOpenKeyExW(hTipKey, szCatLang, 0, KEY_READ, &hLangKey) != ERROR_SUCCESS)
        {
            RegCloseKey(hTipKey);
            continue;
        }

        for (dwProfIndex = 0; *pcEntries < cMaxEntries; ++dwProfIndex)
        {
            WCHAR szProfile[64];
            DWORD cchProfile = _countof(szProfile);
            LAYOUT_OR_TIP entry;
            GUID guidProfile;
            BOOL bExists = FALSE;
            UINT k, j;

            if (RegEnumKeyExW(hLangKey, dwProfIndex, szProfile, &cchProfile, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (CLSIDFromString(szProfile, &guidProfile) != S_OK)
                continue;

            for (k = 0; k < *pcEntries; ++k)
            {
                if (pEntries[k].fTip && pEntries[k].langid == langid &&
                    IsEqualCLSID(&pEntries[k].clsid, &clsid) &&
                    IsEqualGUID(&pEntries[k].guidProfile, &guidProfile))
                {
                    bExists = TRUE;
                    break;
                }
            }
            if (bExists)
                continue;

            ZeroMemory(&entry, sizeof(entry));
            entry.langid = langid;
            entry.fTip = TRUE;
            entry.clsid = clsid;
            entry.guidProfile = guidProfile;

            for (j = *pcEntries; j > 0 && pEntries[j - 1].langid > entry.langid; --j)
                pEntries[j] = pEntries[j - 1];
            pEntries[j] = entry;
            ++(*pcEntries);
        }

        RegCloseKey(hLangKey);
        RegCloseKey(hTipKey);
    }

    RegCloseKey(hTipsRoot);
}

static BOOL
HasEnabledMachineKeyboardTip(
    _In_ HKEY hUserRoot,
    _In_ HKEY hSoftwareRoot,
    _In_ LANGID langid)
{
    LAYOUT_OR_TIP tips[64];
    UINT cTips = 0, i;

    CollectMachineKeyboardTipsForLanguage(hSoftwareRoot, langid, tips, &cTips, _countof(tips));
    for (i = 0; i < cTips; ++i)
    {
        if (IsTipProfileEnabled(hUserRoot, hSoftwareRoot, &tips[i]))
            return TRUE;
    }
    return FALSE;
}

static void
ClearUserEnable(_In_ HKEY hUserRoot, _In_ const LAYOUT_OR_TIP *pEntry)
{
    WCHAR szClsid[39], szProfile[39], aszKey[4][MAX_PATH];
    INT i;

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));
    StringCchPrintfW(aszKey[0], MAX_PATH, L"%s\\%s", s_szUserTipKey, szClsid);
    StringCchPrintfW(aszKey[1], MAX_PATH, L"%s\\LanguageProfile", aszKey[0]);
    StringCchPrintfW(aszKey[2], MAX_PATH, L"%s\\0x%08x", aszKey[1], pEntry->langid);
    StringCchPrintfW(aszKey[3], MAX_PATH, L"%s\\%s", aszKey[2], szProfile);
    for (i = _countof(aszKey) - 1; i >= 0; --i)
    {
        if (RegDeleteKeyW(hUserRoot, aszKey[i]) != ERROR_SUCCESS)
            break;
    }
}

static BOOL
SetUserTipEnable(_In_ HKEY hUserRoot, _In_ const LAYOUT_OR_TIP *pEntry, _In_ BOOL bEnable)
{
    WCHAR szClsid[39], szProfile[39], szKey[MAX_PATH];
    DWORD dwEnable = bEnable ? 1 : 0;
    HKEY hKey;
    LSTATUS lError;

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\LanguageProfile\\0x%08x\\%s",
                     s_szUserTipKey, szClsid, pEntry->langid, szProfile);
    if (RegCreateKeyExW(hUserRoot, szKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
        return FALSE;
    lError = RegSetValueExW(hKey, L"Enable", 0, REG_DWORD, (const BYTE *)&dwEnable, sizeof(dwEnable));
    RegCloseKey(hKey);
    return lError == ERROR_SUCCESS;
}

static void
SetUserDefaultTip(_In_ HKEY hUserRoot, _In_ LANGID langid, _In_opt_ const LAYOUT_OR_TIP *pEntry)
{
    WCHAR szCatid[39], szGuid[39], szKey[MAX_PATH];
    HKEY hKey;

    StringFromGUID2(&GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\0x%08x\\%s", s_szAssembliesKey, langid, szCatid);

    if (!pEntry || !pEntry->fTip)
    {
        if (RegOpenKeyExW(hUserRoot, szKey, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS)
        {
            RegDeleteValueW(hKey, L"Default");
            RegDeleteValueW(hKey, L"Profile");
            RegCloseKey(hKey);
        }
        return;
    }

    if (RegCreateKeyExW(hUserRoot, szKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
        return;
    StringFromGUID2(&pEntry->clsid, szGuid, _countof(szGuid));
    RegSetValueExW(hKey, L"Default", 0, REG_SZ, (const BYTE *)szGuid, sizeof(szGuid));
    StringFromGUID2(&pEntry->guidProfile, szGuid, _countof(szGuid));
    RegSetValueExW(hKey, L"Profile", 0, REG_SZ, (const BYTE *)szGuid, sizeof(szGuid));
    RegCloseKey(hKey);
}

static BOOL
GetUserDefaultTip(_In_ HKEY hUserRoot, _In_ LANGID langid, _Out_ CLSID *pclsid, _Out_ GUID *pguidProfile)
{
    WCHAR szCatid[39], szGuid[39], szKey[MAX_PATH];
    DWORD cb, dwType;
    HKEY hKey;
    BOOL bOk = FALSE;

    StringFromGUID2(&GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\0x%08x\\%s", s_szAssembliesKey, langid, szCatid);
    if (RegOpenKeyExW(hUserRoot, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    cb = sizeof(szGuid);
    ZeroMemory(szGuid, sizeof(szGuid));
    if (RegQueryValueExW(hKey, L"Default", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
        dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, pclsid)))
    {
        cb = sizeof(szGuid);
        ZeroMemory(szGuid, sizeof(szGuid));
        if (RegQueryValueExW(hKey, L"Profile", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
            dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, pguidProfile)))
        {
            bOk = TRUE;
        }
    }
    RegCloseKey(hKey);
    return bOk;
}

static DWORD
QueryTipSubstituteLayout(_In_ HKEY hSoftwareRoot, _In_ const LAYOUT_OR_TIP *pEntry)
{
    WCHAR szClsid[39], szProfile[39], szKey[MAX_PATH], szVal[32];
    DWORD cb = sizeof(szVal), dwType, dwSubst = 0;
    HKEY hKey;

    StringFromGUID2(&pEntry->clsid, szClsid, _countof(szClsid));
    StringFromGUID2(&pEntry->guidProfile, szProfile, _countof(szProfile));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\%s\\LanguageProfile\\0x%08x\\%s",
                     s_szSoftwareTipKey, szClsid, pEntry->langid, szProfile);
    if (RegOpenKeyExW(hSoftwareRoot, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return 0;
    ZeroMemory(szVal, sizeof(szVal));
    if (RegQueryValueExW(hKey, L"SubstituteLayout", NULL, &dwType, (LPBYTE)szVal, &cb) == ERROR_SUCCESS &&
        dwType == REG_SZ)
    {
        szVal[_countof(szVal) - 1] = UNICODE_NULL;
        dwSubst = wcstoul(szVal, NULL, 16);
        if (dwSubst == MAKELONG(pEntry->langid, pEntry->langid) || dwSubst == (DWORD)pEntry->langid)
            dwSubst = 0;
    }
    RegCloseKey(hKey);
    return dwSubst;
}

static void
UpdateSortOrder(
    _In_ HKEY hUserRoot,
    _In_ HKEY hSoftwareRoot,
    _In_opt_ ITfInputProcessorProfiles *pProfiles,
    _In_ const LAYOUT_OR_TIP *pEntry,
    _In_ BOOL bMoveFirst)
{
    LAYOUT_OR_TIP aItems[64];
    DWORD adwLayout[64];
    WCHAR szKey[MAX_PATH], szCatid[39], szName[16], szGuid[39];
    UINT cItems = 0, i;
    DWORD dwMatchLayout = 0;
    BOOL bFound = FALSE;
    HKEY hKey, hItem;

    StringFromGUID2(&GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\0x%08x\\%s", s_szSortOrderKey, pEntry->langid, szCatid);

    if (bMoveFirst)
    {
        aItems[0] = *pEntry;
        adwLayout[0] = 0;
        cItems = 1;
    }

    if (RegOpenKeyExW(hUserRoot, szKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        for (i = 0; cItems < _countof(aItems) - 1; ++i)
        {
            LAYOUT_OR_TIP item = { 0 };
            DWORD cb, dwLayout = 0;

            StringCchPrintfW(szName, _countof(szName), L"%08u", i);
            if (RegOpenKeyExW(hKey, szName, 0, KEY_QUERY_VALUE, &hItem) != ERROR_SUCCESS)
                break;
            item.langid = pEntry->langid;
            item.fTip = TRUE;
            cb = sizeof(szGuid);
            if (RegQueryValueExW(hItem, L"CLSID", NULL, NULL, (LPBYTE)szGuid, &cb) != ERROR_SUCCESS ||
                FAILED(CLSIDFromString(szGuid, &item.clsid)))
            {
                RegCloseKey(hItem);
                continue;
            }
            cb = sizeof(szGuid);
            if (RegQueryValueExW(hItem, L"Profile", NULL, NULL, (LPBYTE)szGuid, &cb) != ERROR_SUCCESS ||
                FAILED(CLSIDFromString(szGuid, &item.guidProfile)))
            {
                RegCloseKey(hItem);
                continue;
            }
            cb = sizeof(dwLayout);
            RegQueryValueExW(hItem, L"KeyboardLayout", NULL, NULL, (LPBYTE)&dwLayout, &cb);
            RegCloseKey(hItem);
            if (!IsTipRegistered(hSoftwareRoot, pProfiles, &item))
                continue;
            if (IsEqualCLSID(&item.clsid, &pEntry->clsid) && IsEqualGUID(&item.guidProfile, &pEntry->guidProfile))
            {
                bFound = TRUE;
                dwMatchLayout = dwLayout;
                if (bMoveFirst)
                    continue;
            }
            aItems[cItems] = item;
            adwLayout[cItems++] = dwLayout;
        }
        RegCloseKey(hKey);
    }
    if (bMoveFirst)
    {
        if (bFound)
            adwLayout[0] = dwMatchLayout;
    }
    else if (!bFound)
    {
        aItems[cItems] = *pEntry;
        adwLayout[cItems++] = 0;
    }

    RegDeleteTreeW(hUserRoot, szKey);
    if (RegCreateKeyExW(hUserRoot, szKey, 0, NULL, 0, KEY_CREATE_SUB_KEY, NULL, &hKey, NULL) != ERROR_SUCCESS)
        return;
    for (i = 0; i < cItems; ++i)
    {
        StringCchPrintfW(szName, _countof(szName), L"%08u", i);
        if (RegCreateKeyExW(hKey, szName, 0, NULL, 0, KEY_SET_VALUE, NULL, &hItem, NULL) != ERROR_SUCCESS)
            continue;
        StringFromGUID2(&aItems[i].clsid, szGuid, _countof(szGuid));
        RegSetValueExW(hItem, L"CLSID", 0, REG_SZ, (const BYTE *)szGuid, sizeof(szGuid));
        RegSetValueExW(hItem, L"KeyboardLayout", 0, REG_DWORD, (const BYTE *)&adwLayout[i], sizeof(DWORD));
        StringFromGUID2(&aItems[i].guidProfile, szGuid, _countof(szGuid));
        RegSetValueExW(hItem, L"Profile", 0, REG_SZ, (const BYTE *)szGuid, sizeof(szGuid));
        RegCloseKey(hItem);
    }
    RegCloseKey(hKey);
}

static BOOL
InstallEntry(
    _In_ HKEY hUserRoot,
    _In_ HKEY hSoftwareRoot,
    _In_opt_ ITfInputProcessorProfiles *pProfiles,
    _In_ HKEY hUserProfile,
    _Inout_ PRELOAD_LIST *pPreload,
    _Inout_updates_(64) DWORD *pdwRemovedLogical,
    _Inout_ UINT *pcRemoved,
    _In_ const LAYOUT_OR_TIP *pEntry,
    _In_ DWORD dwFlags,
    _In_ BOOL bDefault)
{
    WCHAR szName[MAX_PATH], szSubKey[LOCALE_NAME_MAX_LENGTH + 1];
    BOOL bEnable = !(dwFlags & (ILOT_UNINSTALL | ILOT_DISABLED));
    DWORD dwOne = 1;
    HKEY hLang;
    INT index;

    if (pEntry->fTip)
    {
        if (!pProfiles && hSoftwareRoot == NULL)
            return FALSE;
        if (!IsTipRegistered(hSoftwareRoot, pProfiles, pEntry))
            return TRUE;
        if (bEnable)
        {
            ClearUserEnable(hUserRoot, pEntry);
            UpdateSortOrder(hUserRoot, hSoftwareRoot, pProfiles, pEntry, bDefault);
        }
        else if (!SetUserTipEnable(hUserRoot, pEntry, FALSE))
        {
            return FALSE;
        }
        if (bEnable && bDefault)
            SetUserDefaultTip(hUserRoot, pEntry->langid, pEntry);
    }

    FormatEntryName(pEntry, FALSE, szName, _countof(szName));

    if (dwFlags & ILOT_UNINSTALL)
    {
        BOOL bHasLangEntries = FALSE;

        if (dwFlags & ILOT_CLEANINSTALL)
        {
            GetLanguageSubKey(hUserProfile, pEntry->langid, szSubKey, _countof(szSubKey));
            if (RegCreateKeyExW(hUserProfile, szSubKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hLang, NULL) == ERROR_SUCCESS)
                RegCloseKey(hLang);
            AddLanguage(hUserProfile, szSubKey);
        }
        if (FindEntryValue(hUserProfile, pEntry, szSubKey, _countof(szSubKey)))
        {
            if (RegOpenKeyExW(hUserProfile, szSubKey, 0, KEY_SET_VALUE, &hLang) == ERROR_SUCCESS)
            {
                RegDeleteValueW(hLang, szName);
                RegCloseKey(hLang);
            }
            bHasLangEntries = LanguageHasEntries(hUserProfile, szSubKey);
            if (!(dwFlags & ILOT_CLEANINSTALL) && !bHasLangEntries)
            {
                RegDeleteTreeW(hUserProfile, szSubKey);
                RemoveLanguage(hUserProfile, szSubKey);
            }
        }
        else
        {
            GetLanguageSubKey(hUserProfile, pEntry->langid, szSubKey, _countof(szSubKey));
            bHasLangEntries = LanguageHasEntries(hUserProfile, szSubKey);
        }
        if (!pEntry->fTip ||
            (!bHasLangEntries && !HasEnabledMachineKeyboardTip(hUserRoot, hSoftwareRoot, pEntry->langid)))
        {
            index = FindPreloadForEntry(hSoftwareRoot, pPreload, pEntry);
            if (index >= 0)
                RemovePreloadAt(pPreload, (UINT)index, pdwRemovedLogical, pcRemoved);
        }
        return TRUE;
    }

    if (!FindEntryValue(hUserProfile, pEntry, szSubKey, _countof(szSubKey)))
        GetLanguageSubKey(hUserProfile, pEntry->langid, szSubKey, _countof(szSubKey));
    if (RegCreateKeyExW(hUserProfile, szSubKey, 0, NULL, 0, KEY_SET_VALUE, NULL, &hLang, NULL) != ERROR_SUCCESS)
        return FALSE;
    /* TODO: Windows 11 also writes the ShowAutoCorrection, ShowTextPrediction, ShowCasing and ShowShiftLock values */
    AddLanguage(hUserProfile, szSubKey);

    if (dwFlags & ILOT_DISABLED)
    {
        RegCloseKey(hLang);
        return TRUE;
    }

    if (RegSetValueExW(hLang, szName, 0, REG_DWORD, (const BYTE *)&dwOne, sizeof(dwOne)) != ERROR_SUCCESS)
    {
        RegCloseKey(hLang);
        return FALSE;
    }
    RegCloseKey(hLang);

    index = EnsurePreloadForEntry(hSoftwareRoot, pPreload, pEntry);
    if (bDefault && index >= 0)
        MakePreloadDefault(pPreload, (UINT)index);
    return TRUE;
}

static HKL
LoadLayoutForKlid(_In_ DWORD dwKlid)
{
    WCHAR szKlid[CCH_LAYOUT_ID + 1];

    StringCchPrintfW(szKlid, _countof(szKlid), L"%08lx", dwKlid);
    return LoadKeyboardLayoutW(szKlid, KLF_SUBSTITUTE_OK | KLF_NOTELLSHELL);
}

static void
ApplyToSession(
    _In_ LPCWSTR psz,
    _In_ const PRELOAD_LIST *pPreload,
    _In_reads_(cUnloadedHkls) const HKL *pahklUnload,
    _In_ UINT cUnloadedHkls,
    _In_ DWORD dwFlags)
{
    LAYOUT_OR_TIP entry;
    LPCWSTR pszNext;
    UINT i;

    if (dwFlags & ILOT_UNINSTALL)
    {
        for (i = 0; i < cUnloadedHkls; ++i)
        {
            if (pahklUnload[i])
                UnloadKeyboardLayout(pahklUnload[i]);
        }
        for (pszNext = ParseEntry(psz, &entry); pszNext; pszNext = ParseEntry(pszNext, &entry))
        {
            if (entry.fEmpty || entry.fTip || entry.dwKlid != (DWORD)entry.langid)
                continue;
            {
                HKL hkl = LoadLayoutForKlid(entry.dwKlid);
                if (hkl)
                    UnloadKeyboardLayout(hkl);
            }
        }
        return;
    }

    for (i = 0; i < pPreload->cKlid; ++i)
        LoadLayoutForKlid(pPreload->slots[i].dwLogical);
}

static void
RemoveAllEntries(_In_ HKEY hUserRoot, _In_ HKEY hUserProfile)
{
    WCHAR szSubKey[LOCALE_NAME_MAX_LENGTH + 1];
    DWORD dwIndex = 0;

    for (;;)
    {
        DWORD cch = _countof(szSubKey), dwValue;
        HKEY hLang;

        if (RegEnumKeyExW(hUserProfile, dwIndex, szSubKey, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (!LanguageHasEntries(hUserProfile, szSubKey))
        {
            ++dwIndex;
            continue;
        }
        if (RegOpenKeyExW(hUserProfile, szSubKey, 0, KEY_QUERY_VALUE, &hLang) == ERROR_SUCCESS)
        {
            for (dwValue = 0;; ++dwValue)
            {
                WCHAR szName[MAX_PATH];
                DWORD cchName = _countof(szName);
                LAYOUT_OR_TIP entry;
                if (RegEnumValueW(hLang, dwValue, szName, &cchName, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                    break;
                if (ParseEntry(szName, &entry) && entry.fTip)
                    SetUserTipEnable(hUserRoot, &entry, FALSE);
            }
            RegCloseKey(hLang);
        }
        if (RegDeleteTreeW(hUserProfile, szSubKey) != ERROR_SUCCESS)
            ++dwIndex;
        RemoveLanguage(hUserProfile, szSubKey);
    }
}

BOOL WINAPI
InstallLayoutOrTipUserReg(
    _In_opt_ LPCWSTR pszUserReg,
    _In_opt_ LPCWSTR pszSystemReg,
    _In_opt_ LPCWSTR pszSoftwareReg,
    _In_ LPCWSTR psz,
    _In_ DWORD dwFlags)
{
    ITfInputProcessorProfiles *pProfiles = NULL;
    HMODULE hMsctf = NULL;
    LAYOUT_OR_TIP entry;
    LPCWSTR pszNext;
    PRELOAD_LIST preload;
    DWORD adwRemovedLogical[64];
    HKL ahklUnload[64];
    UINT cRemoved = 0, cUnload = 0, i;
    HKEY hUserRoot = NULL, hSystemRoot = NULL, hSoftwareRoot = NULL, hUserProfile = NULL;
    BOOL bCloseUser = FALSE, bCloseSystem = FALSE, bCloseSoftware = FALSE;
    BOOL bCurrentSession = (pszUserReg == NULL && pszSystemReg == NULL && pszSoftwareReg == NULL);
    BOOL bResult = TRUE, bDefault;

    if (!psz)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    for (pszNext = psz; !IsAtEnd(pszNext);)
    {
        pszNext = ParseEntry(pszNext, &entry);
        if (!pszNext)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    if (!OpenRegistryRoot(HKEY_CURRENT_USER, NULL, pszUserReg, KEY_READ | KEY_WRITE, &hUserRoot, &bCloseUser))
        return FALSE;
    if (pszSystemReg &&
        !OpenRegistryRoot(HKEY_LOCAL_MACHINE, L"SYSTEM", pszSystemReg, KEY_READ, &hSystemRoot, &bCloseSystem))
    {
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return FALSE;
    }
    if (!OpenRegistryRoot(HKEY_LOCAL_MACHINE, L"SOFTWARE", pszSoftwareReg, KEY_READ, &hSoftwareRoot, &bCloseSoftware))
    {
        CloseRegistryRoot(hSystemRoot, bCloseSystem);
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return FALSE;
    }

    if (RegCreateKeyExW(hUserRoot, s_szUserProfileKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL,
                        &hUserProfile, NULL) != ERROR_SUCCESS)
    {
        CloseRegistryRoot(hSoftwareRoot, bCloseSoftware);
        CloseRegistryRoot(hSystemRoot, bCloseSystem);
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return FALSE;
    }

    if (!pszSoftwareReg)
        pProfiles = CreateProfiles(&hMsctf);
    ReadPreload(hUserRoot, &preload);

    if (dwFlags & ILOT_CLEANINSTALL)
    {
        RemoveAllEntries(hUserRoot, hUserProfile);
        preload.cKlid = 0;
    }

    bDefault = !!(dwFlags & ILOT_DEFPROFILE);
    for (pszNext = ParseEntry(psz, &entry); pszNext; pszNext = ParseEntry(pszNext, &entry))
    {
        if (entry.fEmpty)
            continue;
        if (!InstallEntry(hUserRoot, hSoftwareRoot, pProfiles, hUserProfile, &preload,
                          adwRemovedLogical, &cRemoved, &entry, dwFlags, bDefault))
        {
            bResult = FALSE;
        }
        bDefault = FALSE;
    }

    if (bCurrentSession && !(dwFlags & ILOT_NOAPPLYTOCURRENTSESSION) && (dwFlags & ILOT_UNINSTALL))
    {
        for (i = 0; i < cRemoved && cUnload < _countof(ahklUnload); ++i)
            ahklUnload[cUnload++] = LoadLayoutForKlid(adwRemovedLogical[i]);
    }

    WritePreload(hUserRoot, &preload, adwRemovedLogical, cRemoved, !!(dwFlags & ILOT_CLEANINSTALL));
    if (bCurrentSession && !(dwFlags & ILOT_NOAPPLYTOCURRENTSESSION))
        ApplyToSession(psz, &preload, ahklUnload, cUnload, dwFlags);

    RegCloseKey(hUserProfile);
    ReleaseProfiles(pProfiles, hMsctf);
    CloseRegistryRoot(hSoftwareRoot, bCloseSoftware);
    CloseRegistryRoot(hSystemRoot, bCloseSystem);
    CloseRegistryRoot(hUserRoot, bCloseUser);
    return bResult;
}

BOOL WINAPI
InstallLayoutOrTip(_In_ LPCWSTR psz, _In_ DWORD dwFlags)
{
    return InstallLayoutOrTipUserReg(NULL, NULL, NULL, psz, dwFlags);
}

BOOL WINAPI
SetDefaultLayoutOrTip(_In_ LPCWSTR psz, _In_ DWORD dwFlags)
{
    WCHAR szSubKey[LOCALE_NAME_MAX_LENGTH + 1];
    LAYOUT_OR_TIP entry;
    PRELOAD_LIST preload;
    DWORD dwLogicalKlid = 0;
    HKEY hUserProfile;
    BOOL bFound;
    INT index;
    HKL hkl;

    if (!psz || !ParseEntry(psz, &entry) || entry.fEmpty)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (RegOpenKeyExW(HKEY_CURRENT_USER, s_szUserProfileKey, 0, KEY_READ, &hUserProfile) != ERROR_SUCCESS)
        return FALSE;
    bFound = FindEntryValue(hUserProfile, &entry, szSubKey, _countof(szSubKey));
    RegCloseKey(hUserProfile);
    if (!bFound)
    {
        SetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }

    HKEY hSoftwareRoot = NULL;
    RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE", 0, KEY_READ, &hSoftwareRoot);
    ReadPreload(HKEY_CURRENT_USER, &preload);
    index = EnsurePreloadForEntry(hSoftwareRoot, &preload, &entry);
    if (entry.fTip)
        UpdateSortOrder(HKEY_CURRENT_USER, hSoftwareRoot, NULL, &entry, TRUE);
    if (hSoftwareRoot)
        RegCloseKey(hSoftwareRoot);
    if (index >= 0)
    {
        MakePreloadDefault(&preload, (UINT)index);
        dwLogicalKlid = preload.slots[0].dwLogical;
    }
    WritePreload(HKEY_CURRENT_USER, &preload, NULL, 0, FALSE);
    SetUserDefaultTip(HKEY_CURRENT_USER, entry.langid, entry.fTip ? &entry : NULL);

    hkl = LoadLayoutForKlid(dwLogicalKlid ? dwLogicalKlid : (entry.fTip ? (DWORD)entry.langid : entry.dwKlid));
    if (hkl)
    {
        if (!(dwFlags & SDLOT_NOAPPLYTOCURRENTSESSION))
            SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &hkl, 0);
        if (dwFlags & SDLOT_APPLYTOCURRENTTHREAD)
            ActivateKeyboardLayout(hkl, 0);
    }

    return TRUE;
}

UINT WINAPI
EnumEnabledLayoutOrTip(
    _In_opt_ LPCWSTR pszUserReg,
    _In_opt_ LPCWSTR pszSystemReg,
    _In_opt_ LPCWSTR pszSoftwareReg,
    _Out_writes_opt_(uBufLength) LAYOUTORTIPPROFILE *pLayoutOrTipProfile,
    _In_ UINT uBufLength)
{
    WCHAR szSubKey[LOCALE_NAME_MAX_LENGTH + 1];
    LAYOUT_OR_TIP entries[64];
    LANGID userLangs[64];
    PRELOAD_LIST preload;
    DWORD dwSubKey;
    HKEY hUserRoot = NULL, hSystemRoot = NULL, hSoftwareRoot = NULL, hUserProfile = NULL;
    BOOL bCloseUser = FALSE, bCloseSystem = FALSE, bCloseSoftware = FALSE;
    UINT cEntries = 0, cUserLangs = 0, i, j, cCopied;
    INT iDefault = -1;

    if (!OpenRegistryRoot(HKEY_CURRENT_USER, NULL, pszUserReg, KEY_READ, &hUserRoot, &bCloseUser))
        return 0;
    if (pszSystemReg &&
        !OpenRegistryRoot(HKEY_LOCAL_MACHINE, L"SYSTEM", pszSystemReg, KEY_READ, &hSystemRoot, &bCloseSystem))
    {
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return 0;
    }
    if (!OpenRegistryRoot(HKEY_LOCAL_MACHINE, L"SOFTWARE", pszSoftwareReg, KEY_READ, &hSoftwareRoot, &bCloseSoftware))
    {
        CloseRegistryRoot(hSystemRoot, bCloseSystem);
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return 0;
    }

    if (RegOpenKeyExW(hUserRoot, s_szUserProfileKey, 0, KEY_READ, &hUserProfile) != ERROR_SUCCESS)
    {
        CloseRegistryRoot(hSoftwareRoot, bCloseSoftware);
        CloseRegistryRoot(hSystemRoot, bCloseSystem);
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return 0;
    }

    for (dwSubKey = 0; cEntries < _countof(entries); ++dwSubKey)
    {
        DWORD cchSubKey = _countof(szSubKey), dwValue;
        HKEY hLang;

        if (RegEnumKeyExW(hUserProfile, dwSubKey, szSubKey, &cchSubKey, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hUserProfile, szSubKey, 0, KEY_QUERY_VALUE, &hLang) != ERROR_SUCCESS)
            continue;

        for (dwValue = 0; cEntries < _countof(entries); ++dwValue)
        {
            WCHAR szName[MAX_PATH];
            DWORD cchName = _countof(szName), dwType;
            LAYOUT_OR_TIP entry;

            if (RegEnumValueW(hLang, dwValue, szName, &cchName, NULL, &dwType, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (dwType != REG_DWORD || !ParseEntry(szName, &entry) || entry.fEmpty)
                continue;

            for (j = cEntries; j > 0 && entries[j - 1].langid > entry.langid; --j)
                entries[j] = entries[j - 1];
            entries[j] = entry;
            ++cEntries;

            for (j = 0; j < cUserLangs && userLangs[j] != entry.langid; ++j)
                ;
            if (j == cUserLangs && cUserLangs < _countof(userLangs))
                userLangs[cUserLangs++] = entry.langid;
        }
        RegCloseKey(hLang);
    }
    RegCloseKey(hUserProfile);

    for (i = 0; i < cUserLangs; ++i)
        CollectMachineKeyboardTipsForLanguage(hSoftwareRoot, userLangs[i], entries, &cEntries, _countof(entries));

    ReadPreload(hUserRoot, &preload);
    if (preload.cKlid)
    {
        LANGID lang0 = LOWORD(preload.slots[0].dwLogical);
        CLSID defClsid;
        GUID defProfile;

        if (GetUserDefaultTip(hUserRoot, lang0, &defClsid, &defProfile))
        {
            for (i = 0; i < cEntries && iDefault < 0; ++i)
            {
                if (entries[i].fTip && entries[i].langid == lang0 &&
                    IsEqualCLSID(&entries[i].clsid, &defClsid) &&
                    IsEqualGUID(&entries[i].guidProfile, &defProfile) &&
                    IsTipProfileEnabled(hUserRoot, hSoftwareRoot, &entries[i]))
                {
                    iDefault = (INT)i;
                }
            }
        }
        for (i = 0; i < cEntries && iDefault < 0; ++i)
        {
            if (!entries[i].fTip && entries[i].langid == lang0 &&
                entries[i].dwKlid == preload.slots[0].dwPhysical)
            {
                iDefault = (INT)i;
            }
        }
        for (i = 0; i < cEntries && iDefault < 0; ++i)
        {
            if (entries[i].fTip && entries[i].langid == lang0 &&
                IsTipProfileEnabled(hUserRoot, hSoftwareRoot, &entries[i]))
            {
                iDefault = (INT)i;
            }
        }
    }

    if (!pLayoutOrTipProfile)
    {
        CloseRegistryRoot(hSoftwareRoot, bCloseSoftware);
        CloseRegistryRoot(hSystemRoot, bCloseSystem);
        CloseRegistryRoot(hUserRoot, bCloseUser);
        return cEntries;
    }

    cCopied = min(cEntries, uBufLength);
    for (i = 0; i < cCopied; ++i)
    {
        LAYOUTORTIPPROFILE *pProfile = &pLayoutOrTipProfile[i];
        BOOL bEnabled = TRUE;

        ZeroMemory(pProfile, sizeof(*pProfile));
        pProfile->dwProfileType = entries[i].fTip ? LOTP_INPUTPROCESSOR : LOTP_KEYBOARDLAYOUT;
        pProfile->langid = entries[i].langid;
        pProfile->clsid = entries[i].clsid;
        pProfile->guidProfile = entries[i].guidProfile;
        if (entries[i].fTip)
        {
            pProfile->catid = GUID_TFCAT_TIP_KEYBOARD;
            pProfile->dwSubstituteLayout = QueryTipSubstituteLayout(hSoftwareRoot, &entries[i]);
            bEnabled = IsTipProfileEnabled(hUserRoot, hSoftwareRoot, &entries[i]);
        }
        pProfile->dwFlags = !bEnabled ? LOT_DISABLED : (((INT)i == iDefault) ? LOT_DEFAULT : 0);
        FormatEntryName(&entries[i], TRUE, pProfile->szId, _countof(pProfile->szId));
    }

    CloseRegistryRoot(hSoftwareRoot, bCloseSoftware);
    CloseRegistryRoot(hSystemRoot, bCloseSystem);
    CloseRegistryRoot(hUserRoot, bCloseUser);
    return cCopied;
}
