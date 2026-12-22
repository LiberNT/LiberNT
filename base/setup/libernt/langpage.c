/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Language and keyboard page
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"

#include "imehint.h"
#include "resource.h"

#define NDEBUG
#include <debug.h>

#define LANGUAGE_TIMER  1
#define LANGUAGE_DELAY  500

typedef HKL (WINAPI *PFN_LOADKEYBOARDLAYOUTEX)(HKL, LPCWSTR, UINT);

static LANGID
ParseChoiceTipLang(
    _In_opt_ PCWSTR ChoiceId)
{
    ULONG Value = 0, Index;

    if (!ChoiceId || !ChoiceId[0])
        return 0;
    for (Index = 0; Index < 4; Index++)
    {
        WCHAR Ch = ChoiceId[Index];
        if (Ch >= L'0' && Ch <= L'9')
            Value = (Value << 4) | (ULONG)(Ch - L'0');
        else if (Ch >= L'a' && Ch <= L'f')
            Value = (Value << 4) | (10 + (ULONG)(Ch - L'a'));
        else if (Ch >= L'A' && Ch <= L'F')
            Value = (Value << 4) | (10 + (ULONG)(Ch - L'A'));
        else
            return 0;
    }
    if (ChoiceId[4] != L':' || ChoiceId[5] != L'{')
        return 0;
    return (LANGID)Value;
}

static BOOL
IsRealNonCarrierKlid(
    _In_ PCWSTR Klid)
{
    WCHAR KeyPath[128], File[64];
    DWORD cbFile = sizeof(File);
    DWORD Value = wcstoul(Klid, NULL, 16);
    HKEY hLayout;
    BOOL Valid = TRUE;

    if (Value == 0 || (Value >> 28) == 0xE)
        return FALSE;
    if (FAILED(StringCchPrintfW(KeyPath, ARRAYSIZE(KeyPath),
                                L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%s", Klid)))
    {
        return FALSE;
    }
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE, &hLayout) != ERROR_SUCCESS)
        return FALSE;
    if (Value != 0x00000409 &&
        RegGetValueW(hLayout, NULL, L"Layout File", RRF_RT_REG_SZ, NULL, File, &cbFile) == ERROR_SUCCESS &&
        _wcsicmp(File, L"kbdus.dll") == 0)
    {
        Valid = FALSE;
    }
    RegCloseKey(hLayout);
    return Valid;
}

static VOID
ResolvePreviewKlid(
    _In_ PCWSTR ChoiceId,
    _Out_writes_(cchPreviewKlid) PWSTR PreviewKlid,
    _In_ SIZE_T cchPreviewKlid)
{
    WCHAR Clsid[39], Profile[39], KeyPath[256], SubstVal[32], Candidate[KL_NAMELENGTH];
    DWORD cbVal = sizeof(SubstVal), dwType, dwSubst;
    LANGID TipLang;
    HKEY hProfile;

    ASSERT(ChoiceId != NULL);
    ASSERT(PreviewKlid != NULL);
    ASSERT(cchPreviewKlid >= KL_NAMELENGTH);

    TipLang = ParseChoiceTipLang(ChoiceId);
    if (TipLang == 0)
    {
        StringCchCopyW(PreviewKlid, cchPreviewKlid, ChoiceId[0] ? ChoiceId : L"00000409");
        return;
    }

    if (wcslen(ChoiceId) >= 5 + 38 + 38)
    {
        StringCchCopyNW(Clsid, ARRAYSIZE(Clsid), ChoiceId + 5, 38);
        StringCchCopyNW(Profile, ARRAYSIZE(Profile), ChoiceId + 5 + 38, 38);
        if (SUCCEEDED(StringCchPrintfW(KeyPath, ARRAYSIZE(KeyPath),
                                       L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\LanguageProfile\\0x%08x\\%s",
                                       Clsid, (UINT)TipLang, Profile)) &&
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hProfile) == ERROR_SUCCESS)
        {
            ZeroMemory(SubstVal, sizeof(SubstVal));
            if (RegQueryValueExW(hProfile, L"SubstituteLayout", NULL, &dwType, (LPBYTE)SubstVal, &cbVal) == ERROR_SUCCESS &&
                dwType == REG_SZ)
            {
                SubstVal[ARRAYSIZE(SubstVal) - 1] = UNICODE_NULL;
                dwSubst = wcstoul(SubstVal, NULL, 16);
                if (dwSubst != 0)
                {
                    StringCchPrintfW(Candidate, ARRAYSIZE(Candidate), L"%08lX", dwSubst);
                    if (IsRealNonCarrierKlid(Candidate))
                    {
                        RegCloseKey(hProfile);
                        StringCchCopyW(PreviewKlid, cchPreviewKlid, Candidate);
                        return;
                    }
                    if (HIWORD(dwSubst) == LOWORD(dwSubst))
                    {
                        StringCchPrintfW(Candidate, ARRAYSIZE(Candidate), L"%08lX", (ULONG)LOWORD(dwSubst));
                        if (IsRealNonCarrierKlid(Candidate))
                        {
                            RegCloseKey(hProfile);
                            StringCchCopyW(PreviewKlid, cchPreviewKlid, Candidate);
                            return;
                        }
                    }
                }
            }
            RegCloseKey(hProfile);
        }
    }

    StringCchPrintfW(Candidate, ARRAYSIZE(Candidate), L"%08lX", (ULONG)TipLang);
    if (IsRealNonCarrierKlid(Candidate))
    {
        StringCchCopyW(PreviewKlid, cchPreviewKlid, Candidate);
        return;
    }

    StringCchCopyW(PreviewKlid, cchPreviewKlid, L"00000409");
}

BOOL
ReplacePreviewKeyboardLayout(
    _In_ PCWSTR PreviewKlid)
{
    static PFN_LOADKEYBOARDLAYOUTEX pLoadEx;
    static BOOL Resolved;
    HKL Loaded[64];
    HKL hklOld, hklNew = NULL;
    int Count, Index;

    if (!PreviewKlid || !PreviewKlid[0])
        return FALSE;

    if (!Resolved)
    {
        HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
        if (hUser32)
            pLoadEx = (PFN_LOADKEYBOARDLAYOUTEX)GetProcAddress(hUser32, "LoadKeyboardLayoutEx");
        Resolved = TRUE;
    }

    hklOld = GetKeyboardLayout(0);
    if (!hklOld && GetKeyboardLayoutList(1, Loaded) > 0)
        hklOld = Loaded[0];

    if (pLoadEx && hklOld)
        hklNew = pLoadEx(hklOld, PreviewKlid, KLF_ACTIVATE | KLF_SETFORPROCESS | KLF_REORDER);
    if (!hklNew)
        hklNew = LoadKeyboardLayoutW(PreviewKlid, KLF_ACTIVATE | KLF_SETFORPROCESS | KLF_REORDER);
    if (!hklNew)
    {
        DPRINT1("LoadKeyboardLayoutW(%S) failed, error %lu\n", PreviewKlid, GetLastError());
        return FALSE;
    }

    SystemParametersInfoW(SPI_SETDEFAULTINPUTLANG, 0, &hklNew, 0);
    ActivateKeyboardLayout(hklNew, KLF_SETFORPROCESS);

    Count = GetKeyboardLayoutList(ARRAYSIZE(Loaded), Loaded);
    for (Index = 0; Index < Count; Index++)
    {
        if (Loaded[Index] != hklNew)
            UnloadKeyboardLayout(Loaded[Index]);
    }
    return TRUE;
}

static VOID
FillChoiceList(
    _In_ HWND hCombo,
    _In_reads_(Count) const SETUP_CHOICE* Choices,
    _In_ ULONG Count,
    _In_ PCWSTR Selected)
{
    ULONG Index;
    INT iItem, Items, Current = 0;

    SendMessageW(hCombo, CB_RESETCONTENT, 0, 0);
    for (Index = 0; Index < Count; Index++)
    {
        iItem = (INT)SendMessageW(hCombo, CB_ADDSTRING, 0, (LPARAM)Choices[Index].Name);
        if (iItem >= 0)
            SendMessageW(hCombo, CB_SETITEMDATA, iItem, Index);
    }

    Items = (INT)SendMessageW(hCombo, CB_GETCOUNT, 0, 0);
    for (iItem = 0; iItem < Items; iItem++)
    {
        Index = (ULONG)SendMessageW(hCombo, CB_GETITEMDATA, iItem, 0);
        if (Index < Count && _wcsicmp(Choices[Index].Id, Selected) == 0)
        {
            Current = iItem;
            break;
        }
    }
    SendMessageW(hCombo, CB_SETCURSEL, Current, 0);
}

static const SETUP_CHOICE*
GetSelectedChoice(
    _In_ HWND hCombo,
    _In_reads_(Count) const SETUP_CHOICE* Choices,
    _In_ ULONG Count)
{
    INT iItem = (INT)SendMessageW(hCombo, CB_GETCURSEL, 0, 0);
    ULONG Index;

    if (iItem < 0)
        return NULL;
    Index = (ULONG)SendMessageW(hCombo, CB_GETITEMDATA, iItem, 0);
    return (Index < Count) ? &Choices[Index] : NULL;
}

static BOOL
SelectChoiceById(
    _In_ HWND hCombo,
    _In_reads_(Count) const SETUP_CHOICE* Choices,
    _In_ ULONG Count,
    _In_ PCWSTR Id)
{
    INT iItem, Items = (INT)SendMessageW(hCombo, CB_GETCOUNT, 0, 0);
    ULONG Index;

    for (iItem = 0; iItem < Items; iItem++)
    {
        Index = (ULONG)SendMessageW(hCombo, CB_GETITEMDATA, iItem, 0);
        if (Index < Count && _wcsicmp(Choices[Index].Id, Id) == 0)
        {
            SendMessageW(hCombo, CB_SETCURSEL, iItem, 0);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
ActivateLayout(
    _In_ HWND hwndDlg,
    _In_ PSETUPDATA pSetupData)
{
    const SETUP_CHOICE* Locale;
    WCHAR PreviewKlid[KL_NAMELENGTH];
    const SETUP_CHOICE* Layout = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                                   pSetupData->Layouts,
                                                   pSetupData->LayoutCount);

    if (!Layout)
        return;

    ResolvePreviewKlid(Layout->Id, PreviewKlid, ARRAYSIZE(PreviewKlid));
    if (!ReplacePreviewKeyboardLayout(PreviewKlid))
        return;

    Locale = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LANGUAGELIST),
                               pSetupData->Locales,
                               pSetupData->LocaleCount);
    if (Locale)
        DPRINT1("Setup preview language %S, keyboard %S\n", Locale->Id, PreviewKlid);
}

static VOID
SelectLayoutForLocale(
    _In_ HWND hwndDlg,
    _In_ PSETUPDATA pSetupData)
{
    HWND hLayouts = GetDlgItem(hwndDlg, IDC_LAYOUTLIST);
    const SETUP_CHOICE* Locale;
    WCHAR Keyboards[256];
    WCHAR LayoutId[KL_NAMELENGTH];
    PWSTR Entry, Colon, End;
    LANGID TargetLang;
    ULONG Index;
    LCID Lcid;

    Locale = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LANGUAGELIST),
                               pSetupData->Locales,
                               pSetupData->LocaleCount);
    if (!Locale)
        return;

    Lcid = wcstoul(Locale->Id, NULL, 16);
    TargetLang = LANGIDFROMLCID(Lcid);

    for (Index = 0; Index < pSetupData->LayoutCount; Index++)
    {
        if (ParseChoiceTipLang(pSetupData->Layouts[Index].Id) == TargetLang &&
            SelectChoiceById(hLayouts, pSetupData->Layouts, pSetupData->LayoutCount, pSetupData->Layouts[Index].Id))
        {
            return;
        }
    }

    if (GetLocaleInfoW(Lcid, LOCALE_SKEYBOARDSTOINSTALL, Keyboards, ARRAYSIZE(Keyboards)))
    {
        for (Entry = Keyboards; Entry && *Entry; Entry = End)
        {
            End = wcspbrk(Entry, L";,");
            if (End)
                *End++ = UNICODE_NULL;
            Colon = wcschr(Entry, L':');
            if (Colon &&
                (LANGID)wcstoul(Entry, NULL, 16) == TargetLang &&
                SelectChoiceById(hLayouts, pSetupData->Layouts, pSetupData->LayoutCount, Colon + 1))
            {
                return;
            }
        }
    }

    StringCchPrintfW(LayoutId, ARRAYSIZE(LayoutId), L"%08lX", (ULONG)TargetLang);
    if (SelectChoiceById(hLayouts, pSetupData->Layouts, pSetupData->LayoutCount, LayoutId))
        return;

    if (GetLocaleInfoW(Lcid, LOCALE_SKEYBOARDSTOINSTALL, Keyboards, ARRAYSIZE(Keyboards)))
    {
        for (Entry = Keyboards; Entry && *Entry; Entry = End)
        {
            End = wcspbrk(Entry, L";,");
            if (End)
                *End++ = UNICODE_NULL;
            Colon = wcschr(Entry, L':');
            if (Colon &&
                SelectChoiceById(hLayouts, pSetupData->Layouts, pSetupData->LayoutCount, Colon + 1))
            {
                return;
            }
        }
    }

    SelectChoiceById(hLayouts, pSetupData->Layouts, pSetupData->LayoutCount, L"00000409");
}

static PCWSTR
GetSelectedSecondLayoutId(
    _In_ HWND hwndDlg,
    _In_ PSETUPDATA pSetupData)
{
    const SETUP_CHOICE* Second;

    if (pSetupData->SecondLayoutCount == 0)
        return L"";
    Second = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_SECONDLAYOUTLIST),
                               pSetupData->SecondLayouts,
                               pSetupData->SecondLayoutCount);
    return Second ? Second->Id : pSetupData->SecondKBLayout;
}

static VOID
UpdateLanguageHints(
    _In_ HWND hwndDlg,
    _In_ PSETUPDATA pSetupData)
{
    HWND hSecondHint = GetDlgItem(hwndDlg, IDC_SECONDHINT);
    HWND hImeHint = GetDlgItem(hwndDlg, IDC_IMEHINT);
    const SETUP_CHOICE* Locale;
    PCWSTR SecondId;
    LANGID TargetLang;
    LONG Top;
    RECT Rect;

    ASSERT(pSetupData != NULL);

    Top = (pSetupData->SecondLayoutCount > 0) ? 60 : 44;
    SecondId = GetSelectedSecondLayoutId(hwndDlg, pSetupData);
    if (hSecondHint)
    {
        if (ShouldShowOobeSecondLayoutHint(pSetupData->SecondLayoutCount, SecondId))
        {
            Rect.left = 0;
            Rect.top = Top;
            Rect.right = 290;
            Rect.bottom = Rect.top + 18;
            MapDialogRect(hwndDlg, &Rect);
            SetWindowPos(hSecondHint, NULL,
                         Rect.left, Rect.top,
                         Rect.right - Rect.left, Rect.bottom - Rect.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            ShowWindow(hSecondHint, SW_SHOW);
            Top += 20;
        }
        else
        {
            ShowWindow(hSecondHint, SW_HIDE);
            if (pSetupData->SecondLayoutCount > 0)
                Top = 62;
        }
    }

    if (!hImeHint)
        return;

    Locale = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LANGUAGELIST),
                               pSetupData->Locales,
                               pSetupData->LocaleCount);
    TargetLang = Locale ? LANGIDFROMLCID(wcstoul(Locale->Id, NULL, 16))
                        : LANGIDFROMLCID(wcstoul(pSetupData->DefaultLanguage, NULL, 16));

    if (!ShouldShowOobeImeHint(pSetupData->HasOptionalApps, TargetLang, pSetupData->Layouts, pSetupData->LayoutCount))
    {
        ShowWindow(hImeHint, SW_HIDE);
        return;
    }

    Rect.left = 0;
    Rect.top = Top;
    Rect.right = 290;
    Rect.bottom = Rect.top + 38;
    MapDialogRect(hwndDlg, &Rect);
    SetWindowPos(hImeHint, NULL,
                 Rect.left, Rect.top,
                 Rect.right - Rect.left, Rect.bottom - Rect.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hImeHint, SW_SHOW);
}

static VOID
SwitchSetupLanguage(
    _In_ HWND hwndDlg,
    _In_ PSETUPDATA pSetupData)
{
    HWND hLanguages = GetDlgItem(hwndDlg, IDC_LANGUAGELIST);
    const SETUP_CHOICE* Locale;
    const SETUP_CHOICE* Layout;

    KillTimer(hwndDlg, LANGUAGE_TIMER);
    if (SendMessageW(hLanguages, CB_GETDROPPEDSTATE, 0, 0))
        return;

    Locale = GetSelectedChoice(hLanguages, pSetupData->Locales, pSetupData->LocaleCount);
    if (!Locale || _wcsicmp(Locale->Id, pSetupData->DefaultLanguage) == 0)
        return;

    Layout = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST), pSetupData->Layouts, pSetupData->LayoutCount);
    ApplyLanguageChoice(pSetupData,
                        Locale->Id,
                        Layout ? Layout->Id : pSetupData->DefaultKBLayout,
                        GetSelectedSecondLayoutId(hwndDlg, pSetupData));
    SetSetupLanguage(pSetupData->DefaultLanguage);
    SetupFrameReload(hwndDlg);
}

INT_PTR
CALLBACK
LanguagePageProc(
    _In_ HWND hwndDlg,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    PSETUPDATA pSetupData = (PSETUPDATA)GetWindowLongPtrW(hwndDlg, GWLP_USERDATA);

    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            const SETUP_CHOICE* Selected;

            pSetupData = (PSETUPDATA)lParam;
            SetWindowLongPtrW(hwndDlg, GWLP_USERDATA, (LONG_PTR)pSetupData);
            LoadLanguageChoices(pSetupData);
            FillChoiceList(GetDlgItem(hwndDlg, IDC_LANGUAGELIST),
                           pSetupData->Locales, pSetupData->LocaleCount,
                           pSetupData->DefaultLanguage);
            FillChoiceList(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                           pSetupData->Layouts, pSetupData->LayoutCount,
                           pSetupData->DefaultKBLayout);
            if (!pSetupData->DefaultKBLayout[0] ||
                !SelectChoiceById(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                  pSetupData->Layouts, pSetupData->LayoutCount,
                                  pSetupData->DefaultKBLayout))
            {
                SelectLayoutForLocale(hwndDlg, pSetupData);
                Selected = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                             pSetupData->Layouts,
                                             pSetupData->LayoutCount);
                if (Selected)
                {
                    StringCchCopyW(pSetupData->DefaultKBLayout,
                                   ARRAYSIZE(pSetupData->DefaultKBLayout),
                                   Selected->Id);
                }
                ActivateLayout(hwndDlg, pSetupData);
            }
            if (pSetupData->SecondLayoutCount > 0)
            {
                ShowDlgItem(hwndDlg, IDC_SECONDLAYOUTLABEL, SW_SHOW);
                ShowDlgItem(hwndDlg, IDC_SECONDLAYOUTLIST, SW_SHOW);
                FillChoiceList(GetDlgItem(hwndDlg, IDC_SECONDLAYOUTLIST),
                               pSetupData->SecondLayouts, pSetupData->SecondLayoutCount,
                               pSetupData->SecondKBLayout);
            }
            else
            {
                ShowDlgItem(hwndDlg, IDC_SECONDLAYOUTLABEL, SW_HIDE);
                ShowDlgItem(hwndDlg, IDC_SECONDLAYOUTLIST, SW_HIDE);
            }
            UpdateLanguageHints(hwndDlg, pSetupData);
            return FALSE;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_LANGUAGELIST && HIWORD(wParam) == CBN_CLOSEUP)
            {
                SetTimer(hwndDlg, LANGUAGE_TIMER, USER_TIMER_MINIMUM, NULL);
                break;
            }
            if (HIWORD(wParam) != CBN_SELCHANGE)
                break;
            if (LOWORD(wParam) == IDC_LANGUAGELIST)
            {
                const SETUP_CHOICE* Selected;

                SelectLayoutForLocale(hwndDlg, pSetupData);
                Selected = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                             pSetupData->Layouts,
                                             pSetupData->LayoutCount);
                if (Selected)
                {
                    StringCchCopyW(pSetupData->DefaultKBLayout,
                                   ARRAYSIZE(pSetupData->DefaultKBLayout),
                                   Selected->Id);
                }
                UpdateLanguageHints(hwndDlg, pSetupData);
                ActivateLayout(hwndDlg, pSetupData);
                SetTimer(hwndDlg, LANGUAGE_TIMER, LANGUAGE_DELAY, NULL);
            }
            else if (LOWORD(wParam) == IDC_LAYOUTLIST)
            {
                const SETUP_CHOICE* Selected = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                                                 pSetupData->Layouts,
                                                                 pSetupData->LayoutCount);
                if (Selected)
                {
                    StringCchCopyW(pSetupData->DefaultKBLayout,
                                   ARRAYSIZE(pSetupData->DefaultKBLayout),
                                   Selected->Id);
                }
                ActivateLayout(hwndDlg, pSetupData);
            }
            else if (LOWORD(wParam) == IDC_SECONDLAYOUTLIST)
            {
                StringCchCopyW(pSetupData->SecondKBLayout,
                               ARRAYSIZE(pSetupData->SecondKBLayout),
                               GetSelectedSecondLayoutId(hwndDlg, pSetupData));
                UpdateLanguageHints(hwndDlg, pSetupData);
            }
            break;

        case WM_TIMER:
            if (wParam != LANGUAGE_TIMER)
                break;
            SwitchSetupLanguage(hwndDlg, pSetupData);
            return TRUE;

        case SPN_SETACTIVE:
            SetFocus(GetDlgItem(hwndDlg, IDC_LANGUAGELIST));
            return TRUE;

        case SPN_KILLACTIVE:
            KillTimer(hwndDlg, LANGUAGE_TIMER);
            return TRUE;

        case SPN_WIZNEXT:
        {
            const SETUP_CHOICE* Locale = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LANGUAGELIST),
                                                           pSetupData->Locales,
                                                           pSetupData->LocaleCount);
            const SETUP_CHOICE* Layout = GetSelectedChoice(GetDlgItem(hwndDlg, IDC_LAYOUTLIST),
                                                           pSetupData->Layouts,
                                                           pSetupData->LayoutCount);

            if (Locale && _wcsicmp(Locale->Id, pSetupData->DefaultLanguage) != 0)
            {
                SwitchSetupLanguage(hwndDlg, pSetupData);
                SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, -1);
                return TRUE;
            }

            ApplyLanguageChoice(pSetupData,
                                Locale ? Locale->Id : pSetupData->DefaultLanguage,
                                Layout ? Layout->Id : pSetupData->DefaultKBLayout,
                                GetSelectedSecondLayoutId(hwndDlg, pSetupData));
            SetWindowLongPtrW(hwndDlg, DWLP_MSGRESULT, 0);
            return TRUE;
        }
    }

    return FALSE;
}
