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
TestJapaneseLabels(HWND Owner)
{
    HMODULE Module = GetModuleHandleW(NULL);
    HRSRC Resource = FindResourceExW(Module, RT_DIALOG, MAKEINTRESOURCEW(IDD_LANGUAGEPAGE),
                                     MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT));
    HGLOBAL Template = Resource ? LoadResource(Module, Resource) : NULL;
    HWND Page, Label;
    HDC Dc;
    HFONT Font, Previous;
    RECT Bounds, Text = { 0 };
    WCHAR Caption[256];

    if (!Template)
    {
        skip("Japanese language page not included\n");
        return;
    }
    Page = CreateDialogIndirectParamW(Module, LockResource(Template), Owner, NULL, 0);
    ok(Page != NULL, "Creating Japanese language page failed with %lu\n", GetLastError());
    if (!Page)
        return;
    Dc = GetDC(Page);
    Font = CreateFontW(-MulDiv(8, GetDeviceCaps(Dc, LOGPIXELSY), 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Yu Gothic UI");
    ok(Font != NULL, "Creating setup font failed with %lu\n", GetLastError());
    Previous = SelectObject(Dc, Font);
    Label = GetDlgItem(Page, IDC_SECONDLAYOUTLABEL);
    GetClientRect(Label, &Bounds);
    GetWindowTextW(Label, Caption, ARRAYSIZE(Caption));
    DrawTextW(Dc, Caption, -1, &Text, DT_SINGLELINE | DT_CALCRECT);
    ok(Text.right > 0 && Text.right <= Bounds.right, "Second keyboard label needs %ld pixels, has %ld\n",
       Text.right, Bounds.right);
    Label = GetDlgItem(Page, IDC_IMEHINT);
    GetClientRect(Label, &Bounds);
    Text = Bounds;
    GetWindowTextW(Label, Caption, ARRAYSIZE(Caption));
    DrawTextW(Dc, Caption, -1, &Text, DT_WORDBREAK | DT_CALCRECT);
    ok(Text.bottom > 0 && Text.bottom <= Bounds.bottom, "IME hint needs %ld pixels, has %ld\n",
       Text.bottom, Bounds.bottom);
    SelectObject(Dc, Previous);
    DeleteObject(Font);
    ReleaseDC(Page, Dc);
    DestroyWindow(Page);
}

static VOID
TestLanguageChoice(HWND Owner)
{
    static OOBE_APP Apps[3];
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
        { L"00000411", L"", L"", TRUE },
        { L"00000411", L"00000411", L"", TRUE },
    };

    StringCchCopyW(Apps[0].Section, ARRAYSIZE(Apps[0].Section), L"GJI.x64");
    StringCchCopyW(Apps[1].Section, ARRAYSIZE(Apps[1].Section), L"ICU.amd64");
    StringCchCopyW(Apps[2].Section, ARRAYSIZE(Apps[2].Section), L"PowerShell.x64");
    StringCchCopyW(Apps[2].Requires, ARRAYSIZE(Apps[2].Requires), Apps[1].Section);
    Apps[0].LanguageCount = 1;
    Apps[0].Languages[0] = 0x0411;
    Apps[1].Selected = TRUE;
    OobeApps = Apps;
    OobeAppCount = ARRAYSIZE(Apps);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Data.HasOptionalIme = Cases[Index].Primary[0] != 0;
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
            ListView_SetCheckState(List, 1, FALSE);
            ListView_SetCheckState(List, 2, TRUE);
            ok(ListView_GetCheckState(List, 1), "Selecting PowerShell did not select ICU\n");
            ok(ListView_GetCheckState(List, 0), "Selecting PowerShell cleared the IME\n");
            ListView_SetCheckState(List, 0, FALSE);
            ListView_SetCheckState(List, 1, FALSE);
            ok(!ListView_GetCheckState(List, 2), "Clearing ICU left PowerShell selected\n");
            ok(!ListView_GetCheckState(List, 0), "Clearing ICU restored the IME\n");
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
    TestJapaneseLabels(hwndOwner);
    DestroyWindow(hwndOwner);
}
