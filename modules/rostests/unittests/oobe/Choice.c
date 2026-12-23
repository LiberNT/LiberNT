/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot component recommendations and mutually exclusive choices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include "libernt.h"
#include "oobe.h"
#include "resource.h"

HANDLE ProcessHeap;

INT
SetupMessage(HWND hwndOwner, PCWSTR Icon, TASKDIALOG_COMMON_BUTTON_FLAGS Buttons, INT DefaultButton,
             PCWSTR Instruction, PCWSTR Content)
{
    ok(FALSE, "The page shows a message\n");
    return DefaultButton;
}

static VOID
Expect(HWND hwndList, BOOL Other, BOOL Replaced, BOOL Replacing)
{
    ok(ListView_GetCheckState(hwndList, 0) == Other, "The unrelated component is %u\n", !Other);
    ok(ListView_GetCheckState(hwndList, 1) == Replaced, "The replaced component is %u\n", !Replaced);
    ok(ListView_GetCheckState(hwndList, 2) == Replacing, "The replacing component is %u\n", !Replacing);
}

static VOID
TestLanguageChoice(HWND Owner)
{
    static OOBE_APP Apps[2];
    SETUPDATA Data = { 0 };
    HWND Page, List;
    UINT Index;
    static const struct
    {
        PCWSTR Language, Primary, Secondary;
        BOOL Selected;
    } Cases[] =
    {
        { L"00000409", L"00000411", L"", FALSE },
        { L"00000409", L"00000409", L"00000411", FALSE },
        { L"00000411", L"00000409", L"00000407", TRUE },
        { L"00000804", L"00000409", L"00000411", FALSE },
        { L"00000411", L"00000411", L"", TRUE },
    };

    StringCchCopyW(Apps[0].Section, ARRAYSIZE(Apps[0].Section), L"GJI.x64");
    StringCchCopyW(Apps[1].Section, ARRAYSIZE(Apps[1].Section), L"Other");
    Apps[0].LanguageCount = 1;
    Apps[0].Languages[0] = 0x0411;
    Apps[1].Selected = TRUE;
    OobeApps = Apps;
    OobeAppCount = ARRAYSIZE(Apps);
    Data.HasOptionalIme = TRUE;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        StringCchCopyW(Data.DefaultLanguage, ARRAYSIZE(Data.DefaultLanguage), Cases[Index].Language);
        StringCchCopyW(Data.DefaultKBLayout, ARRAYSIZE(Data.DefaultKBLayout), Cases[Index].Primary);
        StringCchCopyW(Data.SecondKBLayout, ARRAYSIZE(Data.SecondKBLayout), Cases[Index].Secondary);
        Page = CreateDialogParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_APPSPAGE),
                                  Owner, AppsPageProc, (LPARAM)&Data);
        ok(Page != NULL, "Case %u: CreateDialogParamW failed, error %lu\n", Index, GetLastError());
        if (!Page)
            return;
        List = GetDlgItem(Page, IDC_APPLIST);
        SendMessageW(Page, SPN_SETACTIVE, 0, 0);
        ok(ListView_GetCheckState(List, 0) == Cases[Index].Selected, "Case %u: wrong IME default\n", Index);
        ok(ListView_GetCheckState(List, 1), "Case %u: unrelated component cleared\n", Index);
        if (Index + 1 == ARRAYSIZE(Cases))
        {
            ListView_SetCheckState(List, 0, FALSE);
            SendMessageW(Page, SPN_WIZBACK, 0, 0);
            SendMessageW(Page, SPN_SETACTIVE, 0, 0);
            ok(!ListView_GetCheckState(List, 0), "Going back lost the opt-out\n");
        }
        DestroyWindow(Page);
    }
    Page = CreateDialogParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_APPSPAGE),
                              Owner, AppsPageProc, (LPARAM)&Data);
    ok(Page != NULL, "Recreating the page failed, error %lu\n", GetLastError());
    if (Page)
    {
        ok(!ListView_GetCheckState(GetDlgItem(Page, IDC_APPLIST), 0), "Reloading lost the opt-out\n");
        DestroyWindow(Page);
    }
}

START_TEST(Choice)
{
    static OOBE_APP Apps[3];
    SETUPDATA Data = { 0 };
    HWND hwndOwner, hwndDlg, hwndList;

    ProcessHeap = GetProcessHeap();
    InitCommonControls();
    StringCchCopyW(Apps[0].Section, ARRAYSIZE(Apps[0].Section), L"Other");
    StringCchCopyW(Apps[1].Section, ARRAYSIZE(Apps[1].Section), L"Replaced");
    StringCchCopyW(Apps[1].ReplacedBy, ARRAYSIZE(Apps[1].ReplacedBy), L"Replacing");
    StringCchCopyW(Apps[2].Section, ARRAYSIZE(Apps[2].Section), L"Replacing");
    Apps[0].Selected = Apps[1].Selected = TRUE;
    OobeApps = Apps;
    OobeAppCount = ARRAYSIZE(Apps);

    hwndOwner = CreateWindowW(L"Static", L"", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    ok(hwndOwner != NULL, "CreateWindowW failed, error %lu\n", GetLastError());
    hwndDlg = CreateDialogParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_APPSPAGE), hwndOwner, AppsPageProc,
                                 (LPARAM)&Data);
    ok(hwndDlg != NULL, "CreateDialogParamW failed, error %lu\n", GetLastError());
    if (!hwndDlg)
        return;
    hwndList = GetDlgItem(hwndDlg, IDC_APPLIST);
    ok(ListView_GetItemCount(hwndList) == 3, "The page lists %d components\n", ListView_GetItemCount(hwndList));
    Expect(hwndList, TRUE, TRUE, FALSE);

    ListView_SetCheckState(hwndList, 2, TRUE);
    Expect(hwndList, TRUE, FALSE, TRUE);
    ListView_SetCheckState(hwndList, 1, TRUE);
    Expect(hwndList, TRUE, TRUE, FALSE);
    ListView_SetCheckState(hwndList, 1, FALSE);
    Expect(hwndList, TRUE, FALSE, FALSE);

    DestroyWindow(hwndDlg);
    TestLanguageChoice(hwndOwner);
    DestroyWindow(hwndOwner);
}
