/*
 * PROJECT:     LiberNT Setup unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first-boot component page never leaves two components checked of which one replaces the other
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

    DestroyWindow(hwndOwner);
}
