/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot setup of a preinstalled LiberNT
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"
#include <winnls.h>
#include <tzlib.h>
#include <objbase.h>
#include <lm.h>
#include <ntsam.h>
#include <userenv.h>

#include <libernt/pkgqueue.h>
#include "oobe.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

#define OOBE_SKIPPED            1
#define OOBE_DEFAULT_HIVE       L"LiberNT.FirstBoot.Default"
#define OOBE_APPLY_TIMEOUT      5000
#define PM_APPLY_DONE           (WM_APP + 3)

#define ILOT_DEFPROFILE               0x00000002
#define ILOT_CLEANINSTALL             0x00000040
#define ILOT_NOAPPLYTOCURRENTSESSION  0x00000020
#define KEYBOARD_TIP_CATID            L"{34745C63-B2F0-4784-8B67-5E12C8701A31}"

typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIPUSERREG)(LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, DWORD);

NTSTATUS
WINAPI
SetAccountsDomainSid(
    PSID DomainSid,
    LPCWSTR DomainName);

HANDLE ProcessHeap;
SETUPDATA SetupData;

static INT_PTR CALLBACK FinishPageProc(HWND, UINT, WPARAM, LPARAM);
static INT_PTR CALLBACK StoragePageProc(HWND, UINT, WPARAM, LPARAM);

static const SETUP_PAGE_INFO ComponentPages[] =
{
    { IDD_APPSPAGE,     AppsPageProc,     IDS_APPSTITLE,        IDS_APPSSUBTITLE,        SETUP_PAGE_CLOSE },
    { IDD_PROCESSPAGE,  FinishPageProc,   IDS_OOBE_FINISHTITLE, IDS_OOBE_FINISHSUBTITLE, SETUP_PAGE_CLOSE },
};

static BOOL ComponentsOnly;
/* oobe.exe /unattended: the first logon of an unattended install (target.c ScheduleFirstBootComponents) */
static BOOL UnattendedComponents;
static BOOL FirstBootRun;
static BOOL OobeInProgress;

static const SETUP_PAGE_INFO OobePages[] =
{
    { IDD_STORAGEPAGE,  StoragePageProc,  IDS_OOBE_STORAGETITLE, IDS_OOBE_STORAGESUBTITLE, SETUP_PAGE_CLOSE },
    { IDD_LANGUAGEPAGE, LanguagePageProc, IDS_OOBE_REGIONTITLE, IDS_OOBE_REGIONSUBTITLE, SETUP_PAGE_CLOSE },
    { IDD_ACCOUNTPAGE,  AccountPageProc,  IDS_ACCOUNTTITLE,     IDS_ACCOUNTZONESUBTITLE, SETUP_PAGE_BACK | SETUP_PAGE_CLOSE },
    { IDD_APPSPAGE,     AppsPageProc,     IDS_APPSTITLE,        IDS_APPSSUBTITLE,        SETUP_PAGE_BACK | SETUP_PAGE_CLOSE | SETUP_PAGE_OPTIONAL },
    { IDD_PROCESSPAGE,  FinishPageProc,   IDS_OOBE_FINISHTITLE, IDS_OOBE_FINISHSUBTITLE, SETUP_PAGE_CLOSE },
};

typedef struct _CHOICE_LIST
{
    PSETUP_CHOICE Items;
    ULONG Count;
} CHOICE_LIST, *PCHOICE_LIST;

static CHOICE_LIST LocaleList;

static BOOL
AddChoice(
    _Inout_ PCHOICE_LIST List,
    _In_ PCWSTR Id,
    _In_ PCWSTR Name)
{
    PSETUP_CHOICE Items;

    Items = List->Items ? HeapReAlloc(ProcessHeap, 0, List->Items, (List->Count + 1) * sizeof(*Items))
                        : HeapAlloc(ProcessHeap, 0, sizeof(*Items));
    if (!Items)
        return FALSE;

    StringCchCopyW(Items[List->Count].Id, ARRAYSIZE(Items[List->Count].Id), Id);
    StringCchCopyW(Items[List->Count].Name, ARRAYSIZE(Items[List->Count].Name), Name);
    List->Items = Items;
    List->Count++;
    return TRUE;
}

static BOOL
CALLBACK
AddLocaleChoice(
    LPWSTR LocaleString)
{
    WCHAR Name[192];
    LCID Lcid = wcstoul(LocaleString, NULL, 16);

    if (GetLocaleInfoW(Lcid, LOCALE_SLOCALIZEDDISPLAYNAME, Name, ARRAYSIZE(Name)))
        AddChoice(&LocaleList, LocaleString, Name);
    return TRUE;
}

static BOOL
IsCarrierAliasLayout(
    _In_ HKEY hLayout,
    _In_ PCWSTR Klid)
{
    WCHAR File[64];
    DWORD cbFile = sizeof(File);
    DWORD Value = wcstoul(Klid, NULL, 16);

    if ((Value >> 28) == 0xE)
        return TRUE;
    if (Value == 0x00000409)
        return FALSE;
    if (RegGetValueW(hLayout, NULL, L"Layout File", RRF_RT_REG_SZ, NULL, File, &cbFile) != ERROR_SUCCESS)
        return FALSE;
    return _wcsicmp(File, L"kbdus.dll") == 0;
}

static BOOL
IsTipDllOnDisk(
    _In_ PCWSTR Clsid)
{
    static const DWORD Views[] = { RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY };
    WCHAR KeyPath[128], RawPath[MAX_PATH], Expanded[MAX_PATH];
    DWORD cbRaw, Index;

    if (FAILED(StringCchPrintfW(KeyPath, ARRAYSIZE(KeyPath), L"SOFTWARE\\Classes\\CLSID\\%s\\InprocServer32", Clsid)))
        return FALSE;

    for (Index = 0; Index < ARRAYSIZE(Views); Index++)
    {
        PWSTR Path = Expanded;
        SIZE_T Length;

        cbRaw = sizeof(RawPath);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, KeyPath, NULL,
                         RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND | Views[Index],
                         NULL, RawPath, &cbRaw) != ERROR_SUCCESS)
        {
            continue;
        }
        if (!ExpandEnvironmentStringsW(RawPath, Expanded, ARRAYSIZE(Expanded)))
            continue;
        if (*Path == L'"')
        {
            Path++;
            Length = wcslen(Path);
            if (Length > 0 && Path[Length - 1] == L'"')
                Path[Length - 1] = UNICODE_NULL;
        }
        if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
            return TRUE;
    }
    return FALSE;
}

static BOOL
IsKeyboardCategoryTip(
    _In_ HKEY hTip,
    _In_ PCWSTR Clsid)
{
    WCHAR CatPath[160];
    HKEY hCat;

    if (FAILED(StringCchPrintfW(CatPath, ARRAYSIZE(CatPath), L"Category\\Category\\%s\\%s", KEYBOARD_TIP_CATID, Clsid)))
        return FALSE;
    if (RegOpenKeyExW(hTip, CatPath, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hCat) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(hCat);
    return TRUE;
}

static int __cdecl
CompareChoicesByName(
    const void* Left,
    const void* Right)
{
    return lstrcmpiW(((const SETUP_CHOICE*)Left)->Name, ((const SETUP_CHOICE*)Right)->Name);
}

static VOID
EnumerateRegisteredKeyboardTips(
    _Out_ PCHOICE_LIST OutTips)
{
    HKEY hTips, hTip, hLangs, hLang, hProfile;
    WCHAR Clsid[64], LangKey[32], Profile[64];
    DWORD iTip, iLang, iProf;

    ASSERT(OutTips != NULL);
    OutTips->Items = NULL;
    OutTips->Count = 0;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\CTF\\TIP",
                      0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &hTips) != ERROR_SUCCESS)
    {
        return;
    }

    for (iTip = 0; ; iTip++)
    {
        DWORD cchClsid = ARRAYSIZE(Clsid);

        if (RegEnumKeyExW(hTips, iTip, Clsid, &cchClsid, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hTips, Clsid, 0, KEY_READ | KEY_WOW64_64KEY, &hTip) != ERROR_SUCCESS)
            continue;
        if (!IsKeyboardCategoryTip(hTip, Clsid) || !IsTipDllOnDisk(Clsid) ||
            RegOpenKeyExW(hTip, L"LanguageProfile", 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &hLangs) != ERROR_SUCCESS)
        {
            RegCloseKey(hTip);
            continue;
        }

        for (iLang = 0; ; iLang++)
        {
            DWORD cchLang = ARRAYSIZE(LangKey);
            ULONG ParsedLang;
            LANGID LangId;

            if (RegEnumKeyExW(hLangs, iLang, LangKey, &cchLang, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            ParsedLang = wcstoul(LangKey, NULL, 16);
            LangId = LOWORD(ParsedLang);
            if (!LangId ||
                RegOpenKeyExW(hLangs, LangKey, 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &hLang) != ERROR_SUCCESS)
            {
                continue;
            }

            for (iProf = 0; ; iProf++)
            {
                DWORD cchProf = ARRAYSIZE(Profile), cbLoaded = 0, cbDesc, Enabled = 1, cbEnabled = sizeof(Enabled);
                WCHAR Desc[128] = L"", LangName[128] = L"", Label[192], Id[96];

                if (RegEnumKeyExW(hLang, iProf, Profile, &cchProf, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                    break;
                if (RegOpenKeyExW(hLang, Profile, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hProfile) != ERROR_SUCCESS)
                    continue;

                if (RegGetValueW(hProfile, NULL, L"Enable", RRF_RT_REG_DWORD, NULL, &Enabled, &cbEnabled) == ERROR_SUCCESS &&
                    Enabled == 0)
                {
                    RegCloseKey(hProfile);
                    continue;
                }

                cbDesc = sizeof(Desc);
                if (RegLoadMUIStringW(hProfile, L"Display Description", Desc, sizeof(Desc), &cbLoaded, 0, NULL) != ERROR_SUCCESS &&
                    RegGetValueW(hProfile, NULL, L"Description", RRF_RT_REG_SZ, NULL, Desc, &cbDesc) != ERROR_SUCCESS)
                {
                    Desc[0] = UNICODE_NULL;
                }
                RegCloseKey(hProfile);

                if (!Desc[0] || FAILED(StringCchPrintfW(Id, ARRAYSIZE(Id), L"%04X:%s%s", (UINT)LangId, Clsid, Profile)))
                    continue;
                if (GetLocaleInfoW(MAKELCID(LangId, SORT_DEFAULT), LOCALE_SLOCALIZEDDISPLAYNAME, LangName, ARRAYSIZE(LangName)) &&
                    LangName[0])
                {
                    StringCchPrintfW(Label, ARRAYSIZE(Label), L"%s - %s", LangName, Desc);
                }
                else
                {
                    StringCchCopyW(Label, ARRAYSIZE(Label), Desc);
                }
                AddChoice(OutTips, Id, Label);
            }
            RegCloseKey(hLang);
        }
        RegCloseKey(hLangs);
        RegCloseKey(hTip);
    }
    RegCloseKey(hTips);

    if (OutTips->Count > 1)
        qsort(OutTips->Items, OutTips->Count, sizeof(*OutTips->Items), CompareChoicesByName);
}

VOID
LoadLanguageChoices(
    _Inout_ PSETUPDATA pSetupData)
{
    CHOICE_LIST Layouts = { NULL, 0 };
    CHOICE_LIST RealTips = { NULL, 0 };
    CHOICE_LIST Unified = { NULL, 0 };
    CHOICE_LIST Second = { NULL, 0 };
    WCHAR Klid[KL_NAMELENGTH];
    WCHAR Name[128];
    DWORD cchKlid, cbName, cbLoaded, Index;
    HKEY hLayouts, hLayout;

    if (pSetupData->Locales)
        HeapFree(ProcessHeap, 0, pSetupData->Locales);
    if (pSetupData->Layouts)
        HeapFree(ProcessHeap, 0, pSetupData->Layouts);
    if (pSetupData->SecondLayouts)
        HeapFree(ProcessHeap, 0, pSetupData->SecondLayouts);
    pSetupData->Locales = NULL;
    pSetupData->LocaleCount = 0;
    pSetupData->Layouts = NULL;
    pSetupData->LayoutCount = 0;
    pSetupData->SecondLayouts = NULL;
    pSetupData->SecondLayoutCount = 0;
    LocaleList.Items = NULL;
    LocaleList.Count = 0;

    EnumSystemLocalesW(AddLocaleChoice, LCID_INSTALLED);
    pSetupData->Locales = LocaleList.Items;
    pSetupData->LocaleCount = LocaleList.Count;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts",
                      0, KEY_ENUMERATE_SUB_KEYS, &hLayouts) == ERROR_SUCCESS)
    {
        for (Index = 0; ; Index++)
        {
            cchKlid = ARRAYSIZE(Klid);
            if (RegEnumKeyExW(hLayouts, Index, Klid, &cchKlid, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (RegOpenKeyExW(hLayouts, Klid, 0, KEY_QUERY_VALUE, &hLayout) != ERROR_SUCCESS)
                continue;
            if (!IsCarrierAliasLayout(hLayout, Klid))
            {
                cbName = sizeof(Name);
                if (RegLoadMUIStringW(hLayout, L"Layout Display Name", Name, sizeof(Name), &cbLoaded, 0, NULL) == ERROR_SUCCESS ||
                    RegGetValueW(hLayout, NULL, L"Layout Text", RRF_RT_REG_SZ, NULL, Name, &cbName) == ERROR_SUCCESS)
                {
                    WCHAR LangName[128], Label[192];
                    LANGID LayoutLang = LOWORD(wcstoul(Klid, NULL, 16));

                    if (LayoutLang == 0x081a)
                        LayoutLang = 0x241a;
                    else if (LayoutLang == 0x0c1a)
                        LayoutLang = 0x281a;

                    if (LayoutLang != 0 &&
                        GetLocaleInfoW(MAKELCID(LayoutLang, SORT_DEFAULT),
                                       LOCALE_SLOCALIZEDDISPLAYNAME,
                                       LangName,
                                       ARRAYSIZE(LangName)) &&
                        LangName[0])
                    {
                        StringCchPrintfW(Label, ARRAYSIZE(Label), L"%s - %s", LangName, Name);
                    }
                    else
                    {
                        StringCchCopyW(Label, ARRAYSIZE(Label), Name);
                    }
                    AddChoice(&Layouts, Klid, Label);
                }
            }
            RegCloseKey(hLayout);
        }
        RegCloseKey(hLayouts);
    }

    if (Layouts.Count > 1)
        qsort(Layouts.Items, Layouts.Count, sizeof(*Layouts.Items), CompareChoicesByName);

    EnumerateRegisteredKeyboardTips(&RealTips);
    for (Index = 0; Index < RealTips.Count; Index++)
        AddChoice(&Unified, RealTips.Items[Index].Id, RealTips.Items[Index].Name);
    for (Index = 0; Index < Layouts.Count; Index++)
        AddChoice(&Unified, Layouts.Items[Index].Id, Layouts.Items[Index].Name);
    if (RealTips.Items)
        HeapFree(ProcessHeap, 0, RealTips.Items);
    if (Layouts.Items)
        HeapFree(ProcessHeap, 0, Layouts.Items);

    pSetupData->Layouts = Unified.Items;
    pSetupData->LayoutCount = Unified.Count;

    if (!LoadStringW(pSetupData->hInstance, IDS_OOBE_SECOND_NONE, Name, ARRAYSIZE(Name)))
        StringCchCopyW(Name, ARRAYSIZE(Name), L"None");
    AddChoice(&Second, L"", Name);
    for (Index = 0; Index < Unified.Count; Index++)
        AddChoice(&Second, Unified.Items[Index].Id, Unified.Items[Index].Name);
    pSetupData->SecondLayouts = Second.Items;
    pSetupData->SecondLayoutCount = Second.Count;
}

VOID
ApplyLanguageChoice(
    _Inout_ PSETUPDATA pSetupData,
    _In_ PCWSTR LocaleId,
    _In_ PCWSTR LayoutId,
    _In_opt_ PCWSTR SecondLayoutId)
{
    WCHAR Locale[ARRAYSIZE(pSetupData->DefaultLanguage)];
    WCHAR Layout[ARRAYSIZE(pSetupData->DefaultKBLayout)];
    WCHAR Second[ARRAYSIZE(pSetupData->SecondKBLayout)];

    StringCchCopyW(Locale, ARRAYSIZE(Locale), LocaleId);
    StringCchCopyW(Layout, ARRAYSIZE(Layout), LayoutId);
    StringCchCopyW(Second, ARRAYSIZE(Second), SecondLayoutId ? SecondLayoutId : L"");
    StringCchCopyW(pSetupData->DefaultLanguage, ARRAYSIZE(pSetupData->DefaultLanguage), Locale);
    StringCchCopyW(pSetupData->DefaultKBLayout, ARRAYSIZE(pSetupData->DefaultKBLayout), Layout);
    StringCchCopyW(pSetupData->SecondKBLayout, ARRAYSIZE(pSetupData->SecondKBLayout), Second);
}

static BOOL
EnableTokenPrivilege(
    _In_ PCWSTR Privilege)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE hToken;
    BOOL Success;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &hToken))
        return FALSE;

    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Success = LookupPrivilegeValueW(NULL, Privilege, &Privileges.Privileges[0].Luid) &&
              AdjustTokenPrivileges(hToken, FALSE, &Privileges, 0, NULL, NULL) &&
              GetLastError() == ERROR_SUCCESS;
    CloseHandle(hToken);
    return Success;
}

static VOID
SetStringValue(
    _In_ HKEY hKey,
    _In_ PCWSTR Name,
    _In_ PCWSTR Value)
{
    RegSetValueExW(hKey, Name, 0, REG_SZ, (const BYTE*)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
}

static VOID
WriteUserRegion(
    _In_ HKEY hUser,
    _In_ LCID Lcid)
{
    static const struct
    {
        LCTYPE Type;
        PCWSTR Name;
    } Values[] =
    {
        { LOCALE_SNAME, L"LocaleName" },
        { LOCALE_SDECIMAL, L"sDecimal" },
        { LOCALE_STHOUSAND, L"sThousand" },
        { LOCALE_SNEGATIVESIGN, L"sNegativeSign" },
        { LOCALE_SPOSITIVESIGN, L"sPositiveSign" },
        { LOCALE_SGROUPING, L"sGrouping" },
        { LOCALE_SLIST, L"sList" },
        { LOCALE_SNATIVEDIGITS, L"sNativeDigits" },
        { LOCALE_INEGNUMBER, L"iNegNumber" },
        { LOCALE_IDIGITS, L"iDigits" },
        { LOCALE_ILZERO, L"iLZero" },
        { LOCALE_IMEASURE, L"iMeasure" },
        { LOCALE_IDIGITSUBSTITUTION, L"NumShape" },
        { LOCALE_SCURRENCY, L"sCurrency" },
        { LOCALE_SMONDECIMALSEP, L"sMonDecimalSep" },
        { LOCALE_SMONTHOUSANDSEP, L"sMonThousandSep" },
        { LOCALE_SMONGROUPING, L"sMonGrouping" },
        { LOCALE_ICURRENCY, L"iCurrency" },
        { LOCALE_INEGCURR, L"iNegCurr" },
        { LOCALE_ICURRDIGITS, L"iCurrDigits" },
        { LOCALE_STIMEFORMAT, L"sTimeFormat" },
        { LOCALE_SSHORTTIME, L"sShortTime" },
        { LOCALE_STIME, L"sTime" },
        { LOCALE_S1159, L"s1159" },
        { LOCALE_S2359, L"s2359" },
        { LOCALE_ITIME, L"iTime" },
        { LOCALE_ITIMEMARKPOSN, L"iTimePrefix" },
        { LOCALE_ITLZERO, L"iTLZero" },
        { LOCALE_SLONGDATE, L"sLongDate" },
        { LOCALE_SSHORTDATE, L"sShortDate" },
        { LOCALE_SYEARMONTH, L"sYearMonth" },
        { LOCALE_SDATE, L"sDate" },
        { LOCALE_IFIRSTDAYOFWEEK, L"iFirstDayOfWeek" },
        { LOCALE_IFIRSTWEEKOFYEAR, L"iFirstWeekOfYear" },
        { LOCALE_IDATE, L"iDate" },
        { LOCALE_ICALENDARTYPE, L"iCalendarType" },
        { LOCALE_SCOUNTRY, L"sCountry" },
        { LOCALE_SABBREVLANGNAME, L"sLanguage" },
        { LOCALE_ICOUNTRY, L"iCountry" },
    };
    WCHAR Text[96];
    HKEY hKey;
    ULONG Index;

    if (RegCreateKeyExW(hUser, L"Control Panel\\International", 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        StringCchPrintfW(Text, ARRAYSIZE(Text), L"%08lX", Lcid);
        SetStringValue(hKey, L"Locale", Text);
        StringCchPrintfW(Text, ARRAYSIZE(Text), L"%08lX", (ULONG)LANGIDFROMLCID(Lcid));
        SetStringValue(hKey, L"MultiUILanguageId", Text);
        for (Index = 0; Index < ARRAYSIZE(Values); Index++)
        {
            if (GetLocaleInfoW(Lcid, Values[Index].Type | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text)))
                SetStringValue(hKey, Values[Index].Name, Text);
        }
        RegCloseKey(hKey);
    }

    if (GetLocaleInfoW(Lcid, LOCALE_IGEOID | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text)) &&
        RegCreateKeyExW(hUser, L"Control Panel\\International\\Geo", 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        SetStringValue(hKey, L"Nation", Text);
        RegCloseKey(hKey);
    }
}

static PFN_INSTALLLAYOUTORTIPUSERREG
GetInstallLayoutOrTipUserReg(VOID)
{
    static HMODULE hInput;
    static PFN_INSTALLLAYOUTORTIPUSERREG pInstall;

    if (!hInput)
    {
        hInput = LoadLibraryW(L"input.dll");
        if (hInput)
            pInstall = (PFN_INSTALLLAYOUTORTIPUSERREG)GetProcAddress(hInput, "InstallLayoutOrTipUserReg");
    }
    return pInstall;
}

static VOID
EnsureDisplayLanguageInUserProfile(
    _In_opt_ PCWSTR UserReg,
    _In_ LANGID UiLang)
{
    WCHAR UiTag[LOCALE_NAME_MAX_LENGTH];
    WCHAR SubKey[256];
    WCHAR OldList[1024];
    WCHAR NewList[1152];
    DWORD dwType = 0, cbOld = sizeof(OldList) - 2 * sizeof(WCHAR);
    SIZE_T Used = 0, TagLen;
    HKEY hRoot, hProfile;

    if (!UiLang)
        return;
    if (!GetLocaleInfoW(MAKELCID(UiLang, SORT_DEFAULT), LOCALE_SNAME, UiTag, ARRAYSIZE(UiTag)) || !UiTag[0])
        return;

    if (UserReg && UserReg[0])
    {
        hRoot = HKEY_USERS;
        if (FAILED(StringCchPrintfW(SubKey, ARRAYSIZE(SubKey),
                                    L"%s\\Control Panel\\International\\User Profile", UserReg)))
        {
            return;
        }
    }
    else
    {
        hRoot = HKEY_CURRENT_USER;
        StringCchCopyW(SubKey, ARRAYSIZE(SubKey), L"Control Panel\\International\\User Profile");
    }

    if (RegCreateKeyExW(hRoot, SubKey, 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &hProfile, NULL) != ERROR_SUCCESS)
    {
        return;
    }

    ZeroMemory(OldList, sizeof(OldList));
    ZeroMemory(NewList, sizeof(NewList));

    TagLen = wcslen(UiTag);
    ASSERT(TagLen + 2 < ARRAYSIZE(NewList));
    memcpy(NewList, UiTag, (TagLen + 1) * sizeof(WCHAR));
    Used = TagLen + 1;

    if (RegQueryValueExW(hProfile, L"Languages", NULL, &dwType, (LPBYTE)OldList, &cbOld) == ERROR_SUCCESS &&
        (dwType == REG_MULTI_SZ || dwType == REG_SZ))
    {
        PCWSTR Cursor;

        for (Cursor = OldList; *Cursor; Cursor += wcslen(Cursor) + 1)
        {
            SIZE_T EntryLen = wcslen(Cursor);

            if (_wcsicmp(Cursor, UiTag) == 0)
                continue;
            if (Used + EntryLen + 2 > ARRAYSIZE(NewList))
                break;
            memcpy(NewList + Used, Cursor, (EntryLen + 1) * sizeof(WCHAR));
            Used += EntryLen + 1;
        }
    }

    NewList[Used++] = UNICODE_NULL;
    RegSetValueExW(hProfile, L"Languages", 0, REG_MULTI_SZ,
                   (const BYTE *)NewList, (DWORD)(Used * sizeof(WCHAR)));
    RegCloseKey(hProfile);
}

static VOID
ApplyInputPlanToHive(
    _In_opt_ PCWSTR UserReg,
    _In_ LANGID UiLang,
    _In_ const OOBE_INPUT_PLAN* Plan)
{
    PFN_INSTALLLAYOUTORTIPUSERREG pInstall = GetInstallLayoutOrTipUserReg();

    ASSERT(Plan != NULL);
    if (!pInstall)
        return;

    pInstall(UserReg, NULL, NULL, Plan->PrimaryProfile,
             ILOT_CLEANINSTALL | ILOT_DEFPROFILE | ILOT_NOAPPLYTOCURRENTSESSION);
    if (Plan->SecondaryProfile[0])
        pInstall(UserReg, NULL, NULL, Plan->SecondaryProfile, ILOT_NOAPPLYTOCURRENTSESSION);
    EnsureDisplayLanguageInUserProfile(UserReg, UiLang);
}

static BOOL
ChoiceListContainsId(
    _In_ const CHOICE_LIST* List,
    _In_ PCWSTR Id)
{
    ULONG Index;

    for (Index = 0; Index < List->Count; Index++)
    {
        if (_wcsicmp(List->Items[Index].Id, Id) == 0)
            return TRUE;
    }
    return FALSE;
}

static VOID
SyncNewTipToHive(
    _In_opt_ PCWSTR UserReg,
    _In_ LANGID UiLang,
    _In_ PCWSTR TipId,
    _In_opt_ PCWSTR SecondChoice,
    _In_ BOOL ReplacePrimary)
{
    PFN_INSTALLLAYOUTORTIPUSERREG pInstall = GetInstallLayoutOrTipUserReg();
    OOBE_INPUT_PLAN SubPlan;

    if (ReplacePrimary)
    {
        BuildOobeInputPlan(UiLang, TipId, SecondChoice, &SubPlan);
        ApplyInputPlanToHive(UserReg, UiLang, &SubPlan);
        return;
    }

    if (pInstall)
        pInstall(UserReg, NULL, NULL, TipId, ILOT_NOAPPLYTOCURRENTSESSION);
    EnsureDisplayLanguageInUserProfile(UserReg, UiLang);
}

static VOID
ApplyCurrentSessionInput(VOID);

static VOID
SyncNewlyInstalledTips(
    _In_ PSETUPDATA pSetupData,
    _In_ const CHOICE_LIST* BeforeTips)
{
    CHOICE_LIST AfterTips = { NULL, 0 };
    LANGID UiLang = LANGIDFROMLCID(wcstoul(pSetupData->DefaultLanguage, NULL, 16));
    WCHAR HivePath[MAX_PATH];
    DWORD cchHivePath = ARRAYSIZE(HivePath);
    BOOL HiveLoaded = FALSE, HasNew = FALSE;
    HKEY hDefaultUser = NULL, hDotDefault = NULL;
    ULONG Index;

    EnumerateRegisteredKeyboardTips(&AfterTips);
    for (Index = 0; Index < AfterTips.Count; Index++)
    {
        if (!ChoiceListContainsId(BeforeTips, AfterTips.Items[Index].Id))
        {
            HasNew = TRUE;
            break;
        }
    }
    if (!HasNew)
    {
        if (AfterTips.Items)
            HeapFree(ProcessHeap, 0, AfterTips.Items);
        return;
    }

    RegOpenKeyExW(HKEY_USERS, L".DEFAULT", 0,
                  KEY_CREATE_SUB_KEY | KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS,
                  &hDotDefault);
    if (!ComponentsOnly &&
        GetDefaultUserProfileDirectoryW(HivePath, &cchHivePath) &&
        SUCCEEDED(StringCchCatW(HivePath, ARRAYSIZE(HivePath), L"\\NTUSER.DAT")))
    {
        EnableTokenPrivilege(SE_BACKUP_NAME);
        EnableTokenPrivilege(SE_RESTORE_NAME);
        if (RegLoadKeyW(HKEY_USERS, OOBE_DEFAULT_HIVE, HivePath) == ERROR_SUCCESS)
        {
            HiveLoaded = TRUE;
            RegOpenKeyExW(HKEY_USERS, OOBE_DEFAULT_HIVE, 0,
                          KEY_CREATE_SUB_KEY | KEY_SET_VALUE | DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE,
                          &hDefaultUser);
        }
    }

    for (Index = 0; Index < AfterTips.Count; Index++)
    {
        PCWSTR TipId = AfterTips.Items[Index].Id;
        LANGID TipLang;
        BOOL MakeDefault;

        if (ChoiceListContainsId(BeforeTips, TipId))
            continue;
        TipLang = ParseOobeTipLanguage(TipId);
        MakeDefault = (!ComponentsOnly && TipLang == UiLang &&
                       ParseOobeTipLanguage(pSetupData->DefaultKBLayout) == 0);

        SyncNewTipToHive(NULL, UiLang, TipId, pSetupData->SecondKBLayout, MakeDefault);
        if (hDotDefault)
            SyncNewTipToHive(L".DEFAULT", UiLang, TipId, pSetupData->SecondKBLayout, MakeDefault);
        if (hDefaultUser)
            SyncNewTipToHive(OOBE_DEFAULT_HIVE, UiLang, TipId, pSetupData->SecondKBLayout, MakeDefault);
        if (MakeDefault)
            StringCchCopyW(pSetupData->DefaultKBLayout, ARRAYSIZE(pSetupData->DefaultKBLayout), TipId);
    }

    ApplyCurrentSessionInput();

    if (hDefaultUser)
        RegCloseKey(hDefaultUser);
    if (HiveLoaded)
        RegUnLoadKeyW(HKEY_USERS, OOBE_DEFAULT_HIVE);
    if (hDotDefault)
        RegCloseKey(hDotDefault);
    if (AfterTips.Items)
        HeapFree(ProcessHeap, 0, AfterTips.Items);
}

static VOID
WriteSystemLanguage(
    _In_ LCID Lcid)
{
    static const struct
    {
        LCTYPE Type;
        PCWSTR Name;
    } CodePages[] =
    {
        { LOCALE_IDEFAULTANSICODEPAGE, L"ACP" },
        { LOCALE_IDEFAULTCODEPAGE, L"OEMCP" },
        { LOCALE_IDEFAULTMACCODEPAGE, L"MACCP" },
    };
    WCHAR Text[16];
    BOOL Legacy;
    HKEY hKey;
    ULONG Index;

    Legacy = GetLocaleInfoW(Lcid, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text)) &&
             wcstoul(Text, NULL, 10) != CP_ACP;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Nls\\Language",
                      0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS)
    {
        StringCchPrintfW(Text, ARRAYSIZE(Text), L"%04X", LANGIDFROMLCID(Lcid));
        SetStringValue(hKey, L"InstallLanguage", Text);
        if (Legacy)
            SetStringValue(hKey, L"Default", Text);
        RegCloseKey(hKey);
    }

    if (Legacy &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage",
                      0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < ARRAYSIZE(CodePages); Index++)
        {
            if (GetLocaleInfoW(Lcid, CodePages[Index].Type | LOCALE_NOUSEROVERRIDE, Text, ARRAYSIZE(Text)))
                SetStringValue(hKey, CodePages[Index].Name, Text);
        }
        RegCloseKey(hKey);
    }
}

static VOID
ApplyCurrentSessionInput(VOID)
{
    HKL Keep[32], Loaded[64];
    ULONG KeepCount = 0, Index, Check;
    int LoadedCount, LoadedIndex;
    WCHAR ValueName[16], LogicalText[16];
    HKEY hPreload;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Keyboard Layout\\Preload", 0, KEY_QUERY_VALUE, &hPreload) != ERROR_SUCCESS)
        return;

    for (Index = 1; Index <= ARRAYSIZE(Keep); Index++)
    {
        DWORD cbText = sizeof(LogicalText);
        HKL hKl;

        StringCchPrintfW(ValueName, ARRAYSIZE(ValueName), L"%lu", Index);
        if (RegGetValueW(hPreload, NULL, ValueName, RRF_RT_REG_SZ, NULL, LogicalText, &cbText) != ERROR_SUCCESS)
            break;
        hKl = LoadKeyboardLayoutW(LogicalText, KLF_SUBSTITUTE_OK | (KeepCount == 0 ? KLF_ACTIVATE : KLF_NOTELLSHELL));
        if (hKl)
            Keep[KeepCount++] = hKl;
    }
    RegCloseKey(hPreload);

    if (KeepCount == 0)
        return;

    SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &Keep[0], SPIF_SENDCHANGE);
    ActivateKeyboardLayout(Keep[0], KLF_SETFORPROCESS);
    PostMessageW(HWND_BROADCAST, WM_INPUTLANGCHANGEREQUEST, INPUTLANGCHANGE_SYSCHARSET, (LPARAM)Keep[0]);

    LoadedCount = GetKeyboardLayoutList(ARRAYSIZE(Loaded), Loaded);
    for (LoadedIndex = 0; LoadedIndex < LoadedCount; LoadedIndex++)
    {
        for (Check = 0; Check < KeepCount && Keep[Check] != Loaded[LoadedIndex]; Check++)
            ;
        if (Check == KeepCount)
            UnloadKeyboardLayout(Loaded[LoadedIndex]);
    }

    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"intl", SMTO_ABORTIFHUNG, 1000, NULL);
}

static VOID
ApplyRegion(
    _In_ PSETUPDATA pSetupData)
{
    WCHAR HivePath[MAX_PATH];
    DWORD cchHivePath = ARRAYSIZE(HivePath);
    LCID Lcid = wcstoul(pSetupData->DefaultLanguage, NULL, 16);
    OOBE_INPUT_PLAN Plan;
    HKEY hUser;
    LONG Error;

    BuildOobeInputPlan(LANGIDFROMLCID(Lcid),
                       pSetupData->DefaultKBLayout,
                       pSetupData->SecondKBLayout,
                       &Plan);

    WriteSystemLanguage(Lcid);
    WriteUserRegion(HKEY_CURRENT_USER, Lcid);
    ApplyInputPlanToHive(NULL, LANGIDFROMLCID(Lcid), &Plan);
    NtSetDefaultLocale(TRUE, Lcid);
    NtSetDefaultUILanguage(LANGIDFROMLCID(Lcid));

    if (RegOpenKeyExW(HKEY_USERS, L".DEFAULT", 0,
                      KEY_CREATE_SUB_KEY | KEY_SET_VALUE | DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE,
                      &hUser) == ERROR_SUCCESS)
    {
        WriteUserRegion(hUser, Lcid);
        ApplyInputPlanToHive(L".DEFAULT", LANGIDFROMLCID(Lcid), &Plan);
        RegCloseKey(hUser);
    }
    ApplyCurrentSessionInput();

    if (!GetDefaultUserProfileDirectoryW(HivePath, &cchHivePath) ||
        FAILED(StringCchCatW(HivePath, ARRAYSIZE(HivePath), L"\\NTUSER.DAT")))
    {
        return;
    }

    EnableTokenPrivilege(SE_BACKUP_NAME);
    EnableTokenPrivilege(SE_RESTORE_NAME);
    Error = RegLoadKeyW(HKEY_USERS, OOBE_DEFAULT_HIVE, HivePath);
    if (Error != ERROR_SUCCESS)
    {
        DPRINT1("Could not load %S (error %ld)\n", HivePath, Error);
        return;
    }

    if (RegOpenKeyExW(HKEY_USERS, OOBE_DEFAULT_HIVE, 0,
                      KEY_CREATE_SUB_KEY | KEY_SET_VALUE | DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE,
                      &hUser) == ERROR_SUCCESS)
    {
        WriteUserRegion(hUser, Lcid);
        ApplyInputPlanToHive(OOBE_DEFAULT_HIVE, LANGIDFROMLCID(Lcid), &Plan);
        RegCloseKey(hUser);
    }
    RegUnLoadKeyW(HKEY_USERS, OOBE_DEFAULT_HIVE);
}

static VOID
ApplyTimeZone(
    _In_ PSETUPDATA pSetupData)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    REG_TZI_FORMAT ZoneInfo;
    WCHAR KeyName[128];
    ULONG StandardSize, DaylightSize, ZoneIndex;
    DWORD cchKeyName, Index;
    HKEY hZones, hZone;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones",
                      0, KEY_ENUMERATE_SUB_KEYS, &hZones) != ERROR_SUCCESS)
    {
        return;
    }

    for (Index = 0; !Found; Index++)
    {
        cchKeyName = ARRAYSIZE(KeyName);
        if (RegEnumKeyExW(hZones, Index, KeyName, &cchKeyName, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hZones, KeyName, 0, KEY_QUERY_VALUE, &hZone) != ERROR_SUCCESS)
            continue;

        ZeroMemory(&Zone, sizeof(Zone));
        StandardSize = sizeof(Zone.StandardName);
        DaylightSize = sizeof(Zone.DaylightName);
        if (QueryTimeZoneData(hZone, &ZoneIndex, &ZoneInfo, NULL, NULL,
                              Zone.StandardName, &StandardSize,
                              Zone.DaylightName, &DaylightSize) == ERROR_SUCCESS &&
            ZoneIndex == pSetupData->TimeZoneIndex)
        {
            Found = TRUE;
        }
        RegCloseKey(hZone);
    }
    RegCloseKey(hZones);

    if (!Found)
    {
        DPRINT1("Time zone index %lu not found\n", pSetupData->TimeZoneIndex);
        return;
    }

    Zone.Bias = ZoneInfo.Bias;
    Zone.StandardBias = ZoneInfo.StandardBias;
    Zone.DaylightBias = ZoneInfo.DaylightBias;
    Zone.StandardDate = ZoneInfo.StandardDate;
    Zone.DaylightDate = ZoneInfo.DaylightDate;
    StringCchCopyW(Zone.TimeZoneKeyName, ARRAYSIZE(Zone.TimeZoneKeyName), KeyName);
    Zone.DynamicDaylightTimeDisabled = !pSetupData->AutoDaylight;

    EnableTokenPrivilege(SE_TIME_ZONE_NAME);
    if (!SetDynamicTimeZoneInformation(&Zone))
        DPRINT1("SetDynamicTimeZoneInformation(%S) failed, error %lu\n", KeyName, GetLastError());
    SetAutoDaylight(pSetupData->AutoDaylight);
}

static DWORD
ApplyComputerName(
    _In_ PSETUPDATA pSetupData)
{
    WCHAR Current[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD cchCurrent = ARRAYSIZE(Current);
    NTSTATUS Status;

    if (GetComputerNameExW(ComputerNamePhysicalNetBIOS, Current, &cchCurrent) &&
        _wcsicmp(Current, pSetupData->ComputerName) == 0)
    {
        return ERROR_SUCCESS;
    }

    if (!SetComputerNameExW(ComputerNamePhysicalDnsHostname, pSetupData->ComputerName))
        return GetLastError();

    Status = SetAccountsDomainSid(NULL, pSetupData->ComputerName);
    return NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
}

static DWORD
AddToLocalGroup(
    _In_ WELL_KNOWN_SID_TYPE GroupType,
    _In_ PSID UserSid)
{
    BYTE GroupSid[SECURITY_MAX_SID_SIZE];
    DWORD cbGroupSid = sizeof(GroupSid);
    WCHAR Group[GNLEN + 1], Domain[DNLEN + 1];
    DWORD cchGroup = ARRAYSIZE(Group), cchDomain = ARRAYSIZE(Domain);
    LOCALGROUP_MEMBERS_INFO_0 Member;
    SID_NAME_USE Use;
    NET_API_STATUS Status;

    if (!CreateWellKnownSid(GroupType, NULL, GroupSid, &cbGroupSid) ||
        !LookupAccountSidW(NULL, GroupSid, Group, &cchGroup, Domain, &cchDomain, &Use))
    {
        return GetLastError();
    }

    Member.lgrmi0_sid = UserSid;
    Status = NetLocalGroupAddMembers(NULL, Group, 0, (LPBYTE)&Member, 1);
    return (Status == ERROR_MEMBER_IN_ALIAS) ? NERR_Success : Status;
}

static VOID
SetAccountPasswordHint(
    _In_ PSETUPDATA pSetupData)
{
    UNICODE_STRING DomainName, UserName;
    SAM_HANDLE ServerHandle = NULL, DomainHandle = NULL, UserHandle = NULL;
    USER_EXTENDED_INFORMATION Info;
    PSID DomainSid = NULL;
    PULONG RelativeIds = NULL;
    PSID_NAME_USE Use = NULL;

    if (!pSetupData->PasswordHint[0])
        return;

    RtlInitUnicodeString(&DomainName, pSetupData->ComputerName);
    RtlInitUnicodeString(&UserName, pSetupData->UserName);

    if (NT_SUCCESS(SamConnect(NULL, &ServerHandle, SAM_SERVER_CONNECT | SAM_SERVER_LOOKUP_DOMAIN, NULL)) &&
        NT_SUCCESS(SamLookupDomainInSamServer(ServerHandle, &DomainName, &DomainSid)) &&
        NT_SUCCESS(SamOpenDomain(ServerHandle, DOMAIN_LOOKUP, DomainSid, &DomainHandle)) &&
        NT_SUCCESS(SamLookupNamesInDomain(DomainHandle, 1, &UserName, &RelativeIds, &Use)) &&
        Use[0] == SidTypeUser &&
        NT_SUCCESS(SamOpenUser(DomainHandle, USER_WRITE_PREFERENCES, RelativeIds[0], &UserHandle)))
    {
        ZeroMemory(&Info, sizeof(Info));
        Info.ExtendedWhichFields = USER_EXTENDED_FIELD_PASSWORD_HINT;
        RtlInitUnicodeString(&Info.PasswordHint, pSetupData->PasswordHint);
        SamSetInformationUser(UserHandle, UserExtendedInformation, &Info);
    }

    if (UserHandle != NULL)
        SamCloseHandle(UserHandle);
    if (DomainHandle != NULL)
        SamCloseHandle(DomainHandle);
    if (ServerHandle != NULL)
        SamCloseHandle(ServerHandle);
    if (DomainSid != NULL)
        SamFreeMemory(DomainSid);
    if (RelativeIds != NULL)
        SamFreeMemory(RelativeIds);
    if (Use != NULL)
        SamFreeMemory(Use);
}

static VOID
WriteLogonSettings(
    _In_ PSETUPDATA pSetupData)
{
    HKEY hKey;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
                      0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
    {
        return;
    }

    SetStringValue(hKey, L"DefaultUserName", pSetupData->UserName);
    SetStringValue(hKey, L"DefaultDomainName", pSetupData->ComputerName);
    if (pSetupData->Password[0])
    {
        SetStringValue(hKey, L"AutoAdminLogon", L"0");
        RegDeleteValueW(hKey, L"DefaultPassword");
    }
    else
    {
        SetStringValue(hKey, L"AutoAdminLogon", L"1");
        SetStringValue(hKey, L"DefaultPassword", L"");
    }
    RegCloseKey(hKey);
}

static DWORD
EnableBuiltinAdministrator(
    _Inout_ PSETUPDATA pSetupData)
{
    PUSER_INFO_1 Info;
    USER_INFO_1003 Password;
    USER_INFO_1008 Flags;
    NET_API_STATUS Status;

    if (!GetBuiltinAdministratorName(pSetupData->UserName, ARRAYSIZE(pSetupData->UserName)))
        return GetLastError();

    Status = NetUserGetInfo(NULL, pSetupData->UserName, 1, (LPBYTE *)&Info);
    if (Status != NERR_Success)
        return Status;
    Flags.usri1008_flags = (Info->usri1_flags & ~UF_ACCOUNTDISABLE) | UF_DONT_EXPIRE_PASSWD;
    if (!pSetupData->Password[0])
        Flags.usri1008_flags |= UF_PASSWD_NOTREQD;
    NetApiBufferFree(Info);

    Status = NetUserSetInfo(NULL, pSetupData->UserName, 1008, (LPBYTE)&Flags, NULL);
    if (Status != NERR_Success)
        return Status;

    Password.usri1003_password = pSetupData->Password;
    Status = NetUserSetInfo(NULL, pSetupData->UserName, 1003, (LPBYTE)&Password, NULL);
    if (Status != NERR_Success)
        return Status;

    SetAccountPasswordHint(pSetupData);
    WriteLogonSettings(pSetupData);
    return NERR_Success;
}

static DWORD
CreateAccount(
    _In_ PSETUPDATA pSetupData)
{
    USER_INFO_1 Info;
    BYTE UserSid[SECURITY_MAX_SID_SIZE];
    DWORD cbUserSid = sizeof(UserSid);
    WCHAR Domain[DNLEN + 1];
    DWORD cchDomain = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    NET_API_STATUS Status;

    ZeroMemory(&Info, sizeof(Info));
    Info.usri1_name = pSetupData->UserName;
    Info.usri1_password = pSetupData->Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT | UF_DONT_EXPIRE_PASSWD;
    if (!pSetupData->Password[0])
        Info.usri1_flags |= UF_PASSWD_NOTREQD;

    Status = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Status != NERR_Success)
        return Status;

    SetAccountPasswordHint(pSetupData);

    if (!LookupAccountNameW(NULL, pSetupData->UserName, UserSid, &cbUserSid, Domain, &cchDomain, &Use))
        return GetLastError();

    Status = AddToLocalGroup(WinBuiltinAdministratorsSid, UserSid);
    if (Status != NERR_Success)
        return Status;
    AddToLocalGroup(WinBuiltinUsersSid, UserSid);

    WriteLogonSettings(pSetupData);
    return NERR_Success;
}

static DWORD
DisableSetupAccount(
    _In_ PSETUPDATA pSetupData)
{
    WCHAR Name[UNLEN + 1];
    DWORD cchName = ARRAYSIZE(Name);
    PUSER_INFO_1 Info;
    USER_INFO_1008 Flags;
    NET_API_STATUS Status;

    if (!GetUserNameW(Name, &cchName))
        return GetLastError();
    if (_wcsicmp(Name, pSetupData->UserName) == 0)
        return NERR_Success;

    Status = NetUserGetInfo(NULL, Name, 1, (LPBYTE *)&Info);
    if (Status != NERR_Success)
        return Status;
    Flags.usri1008_flags = Info->usri1_flags | UF_ACCOUNTDISABLE;
    NetApiBufferFree(Info);

    return NetUserSetInfo(NULL, Name, 1008, (LPBYTE)&Flags, NULL);
}

static BOOL
IsOobeInProgress(VOID)
{
    DWORD Value = 0, cbValue = sizeof(Value);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", L"OOBEInProgress", RRF_RT_REG_DWORD,
                     NULL, &Value, &cbValue) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    return Value != 0;
}

static VOID
EndOobeInProgress(VOID)
{
    DWORD Value = 0;
    LONG Error;

    Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\Setup", L"OOBEInProgress", REG_DWORD,
                            &Value, sizeof(Value));
    if (Error != ERROR_SUCCESS)
        DPRINT1("Could not end the OOBE state, error %ld\n", Error);
}

typedef struct _FINISH_CONTEXT
{
    HWND hwndDlg;
    OOBE_PROGRESS Progress;
} FINISH_CONTEXT, *PFINISH_CONTEXT;

static DWORD
WINAPI
FinishThread(
    LPVOID Parameter)
{
    PFINISH_CONTEXT Context = (PFINISH_CONTEXT)Parameter;
    PSETUPDATA pSetupData = &SetupData;
    HRESULT hrCom;
    DWORD Error;

    SetSetupLanguage(pSetupData->DefaultLanguage);
    if (ComponentsOnly)
    {
        pSetupData->bInstalled = TRUE;
        goto Components;
    }

    SetResText(Context->Progress.hwndActivity, IDS_OOBE_APPLY_REGION);
    ApplyRegion(pSetupData);

    SetResText(Context->Progress.hwndActivity, IDS_OOBE_APPLY_TIMEZONE);
    ApplyTimeZone(pSetupData);

    SetResText(Context->Progress.hwndActivity, IDS_OOBE_APPLY_NAME);
    Error = ApplyComputerName(pSetupData);
    if (Error != ERROR_SUCCESS)
        DPRINT1("Could not rename the computer to %S, error %lu\n", pSetupData->ComputerName, Error);

    SetResText(Context->Progress.hwndActivity, IDS_OOBE_APPLY_ACCOUNT);
    if (pSetupData->UserName[0])
        Error = CreateAccount(pSetupData);
    else if (OobeInProgress)
        Error = EnableBuiltinAdministrator(pSetupData);
    else
        Error = NERR_Success;
    SecureZeroMemory(pSetupData->Password, sizeof(pSetupData->Password));
    pSetupData->bInstalled = (Error == NERR_Success);
    DPRINT1("Account %S created with result %lu\n", pSetupData->UserName, Error);
    if (Error != NERR_Success)
    {
        PostMessageW(Context->hwndDlg, PM_INSTALL_DONE, Error, 0);
        return Error;
    }
    if (OobeInProgress)
        EndOobeInProgress();
    if (FirstBootRun)
    {
        Error = DisableSetupAccount(pSetupData);
        DPRINT1("Setup account disabled with result %lu\n", Error);
    }

Components:
    {
        CHOICE_LIST BeforeTips = { NULL, 0 };

        EnumerateRegisteredKeyboardTips(&BeforeTips);
        PostMessageW(Context->hwndDlg, PM_APPLY_DONE, 0, 0);
        hrCom = CoInitializeEx(NULL, COINIT_MULTITHREADED);
        Error = InstallOobeApps(OobeApps, OobeAppCount, FALSE, Context->hwndDlg);
        if (Error != ERROR_SUCCESS)
            DPRINT1("The components could not be queued, error %lu\n", Error);
        else
            SyncNewlyInstalledTips(pSetupData, &BeforeTips);
        if (SUCCEEDED(hrCom))
            CoUninitialize();
        if (BeforeTips.Items)
            HeapFree(ProcessHeap, 0, BeforeTips.Items);
    }

    PostMessageW(Context->hwndDlg, PM_INSTALL_DONE, ERROR_SUCCESS, 0);
    return ERROR_SUCCESS;
}

static VOID
ReportFinish(
    _In_ HWND hwndDlg,
    _In_ DWORD AccountError)
{
    WCHAR Text[2048];
    WCHAR Line[512];
    ULONG Index;

    if (AccountError != NERR_Success)
    {
        LoadPrintfW(Text, ARRAYSIZE(Text), IDS_OOBE_ACCOUNT_FAILED, AccountError);
        SetupMessage(GetParent(hwndDlg), TD_ERROR_ICON, TDCBF_CLOSE_BUTTON, IDCLOSE, NULL, Text);
        return;
    }

    Text[0] = UNICODE_NULL;
    for (Index = 0; Index < OobeAppCount; Index++)
    {
        POOBE_APP Substitute = OobeApps[Index].Substitute;

        if (!OobeApps[Index].Selected || OobeApps[Index].Result == ERROR_SUCCESS)
            continue;
        if (Substitute && Substitute->Result == ERROR_SUCCESS)
        {
            LoadPrintfW(Line, ARRAYSIZE(Line), IDS_OOBE_APP_SUBSTITUTED, OobeApps[Index].Name, Substitute->Name);
        }
        else
        {
            WCHAR Message[256], Code[16];
            OobeResultText(OobeApps[Index].Result, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
            LoadPrintfW(Line, ARRAYSIZE(Line), IDS_OOBE_APP_FAILED, OobeApps[Index].Name, Message, Code);
        }
        StringCchCatW(Text, ARRAYSIZE(Text), Line);
        StringCchCatW(Text, ARRAYSIZE(Text), L"\n");
    }

    if (Text[0])
    {
        SetupMessage(GetParent(hwndDlg), TD_WARNING_ICON, TDCBF_OK_BUTTON, IDOK,
                     MAKEINTRESOURCEW(IDS_OOBE_APPS_FAILED), Text);
    }
}

/* Replaces the single progress bar by the package list: one row per chosen component, in queue order. */
static HWND
ShowComponentTable(
    _In_ HWND hwndDlg)
{
    static const UINT StateText[PkgqStateCount] =
    {
        IDS_PKGQ_QUEUED, IDS_PKGQ_DOWNLOADING, IDS_PKGQ_DOWNLOADED, IDS_PKGQ_INSTALLING,
        IDS_PKGQ_INSTALLED, IDS_PKGQ_FAILED, IDS_PKGQ_CANCELLED
    };
    static const UINT StateIcon[PkgqStateCount] =
    {
        IDI_PKGQ_WAITING, IDI_PKGQ_DOWNLOAD, IDI_PKGQ_WAITING, IDI_PKGQ_INSTALLING, IDI_PKGQ_DONE, IDI_PKGQ_FAILED,
        IDI_PKGQ_WAITING
    };
    static WCHAR Strings[PkgqStateCount + 3][64];
    static PKGQ_VIEW_TEXT Text;
    HWND hwndBar = GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS);
    HWND hwndList;
    RECT Bar, Page, Area;
    ULONG Index;
    int IconSize;

    if (!hwndBar)
        return NULL;
    for (Index = 0; Index < OobeAppCount && !OobeApps[Index].Selected; Index++)
        ;
    if (Index == OobeAppCount)
        return NULL;

    IconSize = GetSystemMetrics(SM_CXSMICON);
    for (Index = 0; Index < PkgqStateCount; Index++)
    {
        LoadStringW(SetupData.hInstance, StateText[Index], Strings[Index], ARRAYSIZE(Strings[Index]));
        Text.State[Index] = Strings[Index];
        if (StateIcon[Index] && !Text.Icons[Index])
            Text.Icons[Index] = (HICON)LoadImageW(SetupData.hInstance, MAKEINTRESOURCEW(StateIcon[Index]), IMAGE_ICON,
                                                  IconSize, IconSize, LR_DEFAULTCOLOR);
    }
    LoadStringW(SetupData.hInstance, IDS_PKGQ_PERCENT, Strings[PkgqStateCount], ARRAYSIZE(Strings[0]));
    LoadStringW(SetupData.hInstance, IDS_PKGQ_SUMMARY, Strings[PkgqStateCount + 1], ARRAYSIZE(Strings[0]));
    LoadStringW(SetupData.hInstance, IDS_PKGQ_ACTIVE, Strings[PkgqStateCount + 2], ARRAYSIZE(Strings[0]));
    Text.PercentFormat = Strings[PkgqStateCount];
    Text.SummaryFormat = Strings[PkgqStateCount + 1];
    Text.ActiveFormat = Strings[PkgqStateCount + 2];

    GetWindowRect(hwndBar, &Bar);
    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&Bar, 2);
    GetClientRect(hwndDlg, &Page);
    ShowWindow(hwndBar, SW_HIDE);
    ShowWindow(GetDlgItem(hwndDlg, IDC_ITEM), SW_HIDE);
    ShowWindow(GetDlgItem(hwndDlg, IDC_ACTIVITY), SW_HIDE);
    SetRect(&Area, Bar.left, Page.top, Bar.right, Page.bottom);
    hwndList = PkgqViewCreate(hwndDlg, IDC_COMPONENTTABLE, &Area, &Text,
                              (HFONT)SendMessageW(hwndDlg, WM_GETFONT, 0, 0));
    if (!hwndList)
        return NULL;
    for (Index = 0; Index < OobeAppCount; Index++)
    {
        if (OobeApps[Index].Selected)
            PkgqViewAddItem(hwndList, OobeApps[Index].Name);
    }
    return hwndList;
}

static INT_PTR
CALLBACK
FinishPageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    static FINISH_CONTEXT Context;
    HANDLE hThread;

    switch (uMsg)
    {
        case WM_INITDIALOG:
            SetDlgItemTextW(hwndDlg, IDC_ACTIVITY, L"");
            SetDlgItemTextW(hwndDlg, IDC_ITEM, L"");
            return FALSE;

        case SPN_SETACTIVE:
            SetupFrameShowButtons(hwndDlg, FALSE, FALSE, TRUE);
            SetTimer(hwndDlg, 1, OOBE_APPLY_TIMEOUT, NULL);
            Context.hwndDlg = hwndDlg;
            Context.Progress.hwndActivity = GetDlgItem(hwndDlg, IDC_ACTIVITY);
            Context.Progress.hwndItem = GetDlgItem(hwndDlg, IDC_ITEM);
            Context.Progress.hwndProgress = GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS);
            hThread = CreateThread(NULL, 0, FinishThread, &Context, 0, NULL);
            if (hThread)
                CloseHandle(hThread);
            else
                PostMessageW(hwndDlg, PM_INSTALL_DONE, GetLastError(), 0);
            return TRUE;

        case SPN_WIZBACK:
        case SPN_WIZNEXT:
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
            return TRUE;

        case PM_APPLY_DONE:
            KillTimer(hwndDlg, 1);
            ShowComponentTable(hwndDlg);
            return TRUE;

        case PM_COMPONENT_CHANGED:
        {
            HWND hwndList = GetDlgItem(hwndDlg, IDC_COMPONENTTABLE);

            if (hwndList)
            {
                ULONG Percent = HIWORD(lParam);

                PkgqViewSetState(hwndList, (int)wParam, (PKGQ_STATE)LOWORD(lParam),
                                 Percent == 0xFFFF ? (ULONG)-1 : Percent, NULL);
            }
            return TRUE;
        }

        case PM_COMPONENT_RENAMED:
        {
            HWND hwndList = GetDlgItem(hwndDlg, IDC_COMPONENTTABLE);

            if (hwndList)
                PkgqViewSetTitle(hwndList, (int)wParam, (PCWSTR)lParam);
            return TRUE;
        }

        case PM_COMPONENT_LICENSE:
            AskLicense(GetParent(hwndDlg), (POOBE_LICENSE)lParam);
            return TRUE;

        case WM_TIMER:
            KillTimer(hwndDlg, 1);
            DPRINT1("First-boot settings are still being applied after %u ms\n", OOBE_APPLY_TIMEOUT);
            return TRUE;

        case PM_INSTALL_DONE:
            KillTimer(hwndDlg, 1);
            ReportFinish(hwndDlg, (DWORD)wParam);
            EndDialog(GetParent(hwndDlg), IDOK);
            return TRUE;
    }

    return FALSE;
}

static BOOL
IsUnattendedFirstBoot(VOID)
{
    WCHAR Path[MAX_PATH];
    WCHAR Value[16];

    if (!GetWindowsDirectoryW(Path, ARRAYSIZE(Path)) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\unattend.inf")))
    {
        return FALSE;
    }

    GetPrivateProfileStringW(L"Unattend", L"UnattendSetupEnabled", L"no", Value, ARRAYSIZE(Value), Path);
    return _wcsicmp(Value, L"yes") == 0;
}

static BOOL
HasAutomationPayload(VOID)
{
    WCHAR SystemDrive[MAX_PATH];
    WCHAR Path[] = L"?:\\launcher.cmd";
    DWORD Drives = GetLogicalDrives();
    WCHAR Letter;

    if (!GetWindowsDirectoryW(SystemDrive, ARRAYSIZE(SystemDrive)))
        SystemDrive[0] = UNICODE_NULL;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        if (!(Drives & (1 << (Letter - L'A'))) || towupper(SystemDrive[0]) == Letter)
            continue;
        Path[0] = Letter;
        if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
        {
            DPRINT1("First-boot setup skipped: %S starts an automated session\n", Path);
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL
EndFirstBootSetup(VOID)
{
    HKEY hKey;
    LONG Error;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    Error = RegDeleteValueW(hKey, L"OOBE");
    RegCloseKey(hKey);
    return Error == ERROR_SUCCESS;
}

static DWORD
RunExpandStorage(
    _In_ PCWSTR Arguments)
{
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 16];
    DWORD ExitCode;

    if (!GetSystemDirectoryW(Path, ARRAYSIZE(Path)) ||
        FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\lntexpandstorage.exe")) ||
        FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" %s", Path, Arguments)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &StartupInfo, &ProcessInfo))
        return GetLastError();

    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
        ExitCode = GetLastError();
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static VOID
ScheduleFirstBootSetup(VOID)
{
    WCHAR Path[MAX_PATH];
    DWORD Length;
    HKEY hKey;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (Length == 0 || Length >= ARRAYSIZE(Path))
        return;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run",
                        0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) != ERROR_SUCCESS)
    {
        return;
    }

    SetStringValue(hKey, L"OOBE", Path);
    RegCloseKey(hKey);
}

static VOID
ExpandStorage(
    _In_ HWND hwndDlg)
{
    WCHAR Text[512];
    HCURSOR hCursor;
    DWORD Error;

    hCursor = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    Error = RunExpandStorage(L"/y");
    SetCursor(hCursor);
    DPRINT1("Storage expansion finished with exit code %lu\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        LoadPrintfW(Text, ARRAYSIZE(Text), IDS_OOBE_EXPAND_FAILED, Error);
        SetupMessage(GetParent(hwndDlg), TD_ERROR_ICON, TDCBF_OK_BUTTON, IDOK, NULL, Text);
    }
}

static INT_PTR
CALLBACK
StoragePageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    WCHAR Text[256];
    ULONGLONG TotalMb, FreeMb;

    switch (uMsg)
    {
        case WM_INITDIALOG:
            if (GetSystemDriveSpace(&TotalMb, &FreeMb))
            {
                LoadPrintfW(Text, ARRAYSIZE(Text), IDS_OOBE_STORAGE_INFO, TotalMb, FreeMb);
                SetDlgItemTextW(hwndDlg, IDC_STORAGEINFO, Text);
            }
            CheckRadioButton(hwndDlg, IDC_EXPANDNOW, IDC_EXPANDLATER, IDC_EXPANDNOW);
            return FALSE;

        case SPN_SETACTIVE:
            SetFocus(GetDlgItem(hwndDlg, IDC_EXPANDNOW));
            return TRUE;

        case SPN_WIZNEXT:
            if (IsDlgButtonChecked(hwndDlg, IDC_EXPANDNOW) == BST_CHECKED)
                ExpandStorage(hwndDlg);
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, 0);
            return TRUE;
    }

    return FALSE;
}

static BOOL
UpgradeInstalledCopy(VOID)
{
    WCHAR SystemDrive[MAX_PATH];
    WCHAR Architecture[32];
    WCHAR Path[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 16];
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode = ERROR_GEN_FAILURE;

    if (!GetEnvironmentVariableW(L"SystemDrive", SystemDrive, ARRAYSIZE(SystemDrive)) ||
        !GetEnvironmentVariableW(L"PROCESSOR_ARCHITECTURE", Architecture, ARRAYSIZE(Architecture)) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s\\libernt.exe", SystemDrive,
                                _wcsicmp(Architecture, L"x86") == 0 ? L"I386" : Architecture)) ||
        GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES ||
        FAILED(StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" /upgrade", Path)))
    {
        return FALSE;
    }

    ScheduleFirstBootSetup();
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
        if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
            ExitCode = GetLastError();
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }
    else
    {
        ExitCode = GetLastError();
    }

    DPRINT1("Upgrade of the installed copy finished with %lu\n", ExitCode);
    if (ExitCode == ERROR_SUCCESS)
        return TRUE;

    EndFirstBootSetup();
    return FALSE;
}

static VOID
InstallUnattendedComponents(VOID)
{
    POOBE_APP Apps;
    ULONG Count;
    DWORD Error;
    HRESULT hrCom;

    Count = LoadOobeApps(&Apps, FALSE);
    hrCom = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Error = InstallOobeApps(Apps, Count, TRUE, NULL);
    if (Error != ERROR_SUCCESS)
        DPRINT1("The unattended components could not be queued, error %lu\n", Error);
    if (SUCCEEDED(hrCom))
        CoUninitialize();
    if (Apps)
        HeapFree(ProcessHeap, 0, Apps);
}

int WINAPI
wWinMain(
    HINSTANCE hInst,
    HINSTANCE hPrevInstance,
    LPWSTR lpszCmdLine,
    int nCmdShow)
{
    INITCOMMONCONTROLSEX iccx;
    HRESULT hrCom;
    ULONG FirstPage, Index;
    DWORD cchName = ARRAYSIZE(SetupData.ComputerName);

    ComponentsOnly = (wcsstr(lpszCmdLine, L"/components") != NULL);
    UnattendedComponents = (wcsstr(lpszCmdLine, L"/unattended") != NULL);
    ProcessHeap = GetProcessHeap();
    SetupData.hInstance = hInst;

    /* An unattended install skips the components page and installs the components marked Unattended silently.
     * The Run entry goes only once they are done, so a restart in the middle tries again at the next logon. */
    if (UnattendedComponents)
    {
        if (!HasAutomationPayload())
            InstallUnattendedComponents();
        EndFirstBootSetup();
        return OOBE_SKIPPED;
    }

    FirstBootRun = EndFirstBootSetup();
    if (!ComponentsOnly)
        DPRINT1("Disk signature check finished with exit code %lu\n", RunExpandStorage(L"/u"));
    /* An automated session's tests own BITS and the network, so no component is downloaded under them */
    if (!ComponentsOnly && HasAutomationPayload())
        return OOBE_SKIPPED;
    if (!ComponentsOnly && IsUnattendedFirstBoot())
    {
        InstallUnattendedComponents();
        return OOBE_SKIPPED;
    }

    iccx.dwSize = sizeof(iccx);
    iccx.dwICC = ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&iccx);
    hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    StringCchPrintfW(SetupData.DefaultLanguage, ARRAYSIZE(SetupData.DefaultLanguage), L"%08lX", GetUserDefaultLCID());
    SetSetupLanguage(SetupData.DefaultLanguage);
    SetupData.DefaultKBLayout[0] = UNICODE_NULL;
    SetupData.SecondKBLayout[0] = UNICODE_NULL;
    OobeInProgress = IsOobeInProgress();
    if (OobeInProgress || !GetComputerNameExW(ComputerNamePhysicalNetBIOS, SetupData.ComputerName, &cchName))
        GenerateComputerName(SetupData.ComputerName);
    SetupData.TimeZoneIndex = (ULONG)-1;
    GetTimeZoneListIndex(&SetupData.TimeZoneIndex);
    SetupData.AutoDaylight = TRUE;
    OobeAppCount = LoadOobeApps(&OobeApps, ComponentsOnly);
    for (Index = 0; !ComponentsOnly && Index < OobeAppCount; Index++)
    {
        if (OobeApps[Index].LanguageCount)
        {
            SetupData.HasOptionalIme = TRUE;
            break;
        }
    }
    DPRINT1("First-boot setup lists %lu components\n", OobeAppCount);

    if (!ComponentsOnly && UpgradeInstalledCopy())
    {
        if (SUCCEEDED(hrCom))
            CoUninitialize();
        return OOBE_SKIPPED;
    }

    if (!ComponentsOnly)
    {
        FirstPage = (RunExpandStorage(L"/n") == ERROR_SUCCESS) ? 0 : 1;
        DPRINT1("Storage expansion %s\n", FirstPage == 0 ? "offered" : "not offered");
        RunSetupFrame(&SetupData, &OobePages[FirstPage], ARRAYSIZE(OobePages) - FirstPage);
    }
    else if (OobeAppCount != 0)
        RunSetupFrame(&SetupData, ComponentPages, ARRAYSIZE(ComponentPages));

    if (SUCCEEDED(hrCom))
        CoUninitialize();
    if (ComponentsOnly)
        return ERROR_SUCCESS;
    return SetupData.bInstalled ? ERROR_SUCCESS : OOBE_SKIPPED;
}
