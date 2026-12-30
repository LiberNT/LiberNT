/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the data link dialogs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "Provider.h"
#include <commctrl.h>
#include <prsht.h>

#define SOURCE_TEXT L"Provider=" PROVIDER_PROGID L";Data Source=abc;User ID=me;Password=pw;Mode=Read;Connect Timeout=7"

#define ID_SOURCE     1023
#define ID_USER       1027
#define ID_PASSWORD   1029
#define ID_SPECIFIC   1037
#define ID_INTEGRATED 1038
#define ID_BLANK      1056
#define ID_SAVE       236
#define ID_TIMEOUT    1043
#define ID_ACCESS     1012
#define ID_PROPERTIES 215
#define ID_EDIT       231
#define ID_VALUE      217
#define ID_RESET      232

#define PAGE_CONNECTION 1
#define PAGE_ADVANCED   2
#define PAGE_ALL        3

#define TIMER_PERIOD 50
#define TIMER_LIMIT  400

typedef struct
{
    INT Click;
    INT Edit;
    const WCHAR *Text;
    INT Button;
    HRESULT Status;
    const WCHAR *Log;
} DIALOG_TEST;

typedef struct
{
    INT Page;
    const WCHAR *Property;
    const WCHAR *Text;
    const WCHAR *Log;
} PAGE_TEST;

static const DIALOG_TEST *Current;
static const PAGE_TEST *CurrentPage;
static HWND Sheet;
static HWND ValueWindow;
static ULONG Step;
static ULONG Ticks;
static BOOL Done;

static BOOL CALLBACK FindSheet(HWND Window, LPARAM Parameter)
{
    if (!IsWindowVisible(Window) || !SendMessageW(Window, PSM_GETCURRENTPAGEHWND, 0, 0))
        return TRUE;
    Sheet = Window;
    return FALSE;
}

static VOID CALLBACK DriveDialog(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page, Control;

    if (Done)
        return;
    Ticks++;
    Sheet = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet)
        return;
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
    if (!GetDlgItem(Page, ID_USER))
    {
        if (Ticks > TIMER_LIMIT)
        {
            Done = TRUE;
            ok(FALSE, "the connection page is missing\n");
            PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        }
        return;
    }
    Done = TRUE;

    ok(IsWindowEnabled(GetDlgItem(Page, ID_SOURCE)), "the data source is disabled\n");
    ok(IsWindowEnabled(GetDlgItem(Page, ID_USER)), "the user name is disabled\n");
    ok(IsWindowEnabled(GetDlgItem(Page, ID_PASSWORD)), "the password is disabled\n");
    ok(IsDlgButtonChecked(Page, ID_SPECIFIC) == BST_CHECKED, "the logon type is wrong\n");
    ok(IsDlgButtonChecked(Page, ID_BLANK) == BST_UNCHECKED, "the password is blank\n");
    ok(IsDlgButtonChecked(Page, ID_SAVE) == BST_UNCHECKED, "the password is saved\n");
    if (Current->Click)
    {
        Control = GetDlgItem(Page, Current->Click);
        SendMessageW(Control, BM_CLICK, 0, 0);
        ok(IsDlgButtonChecked(Page, Current->Click) == BST_CHECKED, "button %d is not checked\n", Current->Click);
        ok(IsWindowEnabled(GetDlgItem(Page, ID_USER)) == (Current->Click != ID_INTEGRATED), "wrong user name state\n");
        ok(IsWindowEnabled(GetDlgItem(Page, ID_PASSWORD)) == (Current->Click == ID_SAVE), "wrong password state\n");
    }
    if (Current->Edit)
        SetDlgItemTextW(Page, Current->Edit, Current->Text);
    PostMessageW(Sheet, PSM_PRESSBUTTON, Current->Button, 0);
}

static BOOL CALLBACK FindValueWindow(HWND Window, LPARAM Parameter)
{
    if (!IsWindowVisible(Window) || !GetDlgItem(Window, ID_VALUE) || !GetDlgItem(Window, ID_RESET))
        return TRUE;
    ValueWindow = Window;
    return FALSE;
}

static void CheckAccessList(HWND List, const WCHAR *Checked)
{
    INT Count = (INT)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), i;
    WCHAR Text[64];
    LVITEMW Item;

    ok(Count == 7, "got %d\n", Count);
    for (i = 0; i < Count; i++)
    {
        BOOL State = (SendMessageW(List, LVM_GETITEMSTATE, i, LVIS_STATEIMAGEMASK) >> 12) == 2;

        memset(&Item, 0, sizeof(Item));
        Item.pszText = Text;
        Item.cchTextMax = ARRAYSIZE(Text);
        Text[0] = 0;
        SendMessageW(List, LVM_GETITEMTEXTW, i, (LPARAM)&Item);
        ok(State == (Checked && !wcscmp(Text, Checked)), "%ls is %d\n", Text, State);
    }
}

static BOOL SelectProperty(HWND List, const WCHAR *Name)
{
    INT Count = (INT)SendMessageW(List, LVM_GETITEMCOUNT, 0, 0), i;
    WCHAR Text[64];
    LVITEMW Item;

    for (i = 0; i < Count; i++)
    {
        memset(&Item, 0, sizeof(Item));
        Item.pszText = Text;
        Item.cchTextMax = ARRAYSIZE(Text);
        Text[0] = 0;
        SendMessageW(List, LVM_GETITEMTEXTW, i, (LPARAM)&Item);
        if (wcscmp(Text, Name))
            continue;
        Item.stateMask = Item.state = LVIS_SELECTED | LVIS_FOCUSED;
        return (BOOL)SendMessageW(List, LVM_SETITEMSTATE, i, (LPARAM)&Item);
    }
    return FALSE;
}

static VOID CALLBACK DrivePage(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page, Control;

    if (Done)
        return;
    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    EnumThreadWindows(GetCurrentThreadId(), FindValueWindow, 0);
    if (!Sheet)
        return;
    if (++Ticks > TIMER_LIMIT)
    {
        Done = TRUE;
        ok(FALSE, "nothing happens after step %lu\n", Step);
        if (ValueWindow)
            PostMessageW(ValueWindow, WM_COMMAND, IDCANCEL, 0);
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        return;
    }
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);

    switch (Step)
    {
        case 0:
            if (!GetDlgItem(Page, ID_USER))
                return;
            Step++;
            PostMessageW(Sheet, PSM_SETCURSEL, CurrentPage->Page, 0);
            break;

        case 1:
            if (!GetDlgItem(Page, CurrentPage->Page == PAGE_ALL ? ID_PROPERTIES : ID_TIMEOUT))
                return;
            if (CurrentPage->Page == PAGE_ADVANCED)
            {
                CheckAccessList(GetDlgItem(Page, ID_ACCESS), L"Read");
                if (CurrentPage->Text)
                    SetDlgItemTextW(Page, ID_TIMEOUT, CurrentPage->Text);
                Done = TRUE;
                PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
                break;
            }
            Step++;
            ok(SelectProperty(GetDlgItem(Page, ID_PROPERTIES), CurrentPage->Property), "no %ls\n",
               CurrentPage->Property);
            PostMessageW(GetDlgItem(Page, ID_EDIT), BM_CLICK, 0, 0);
            break;

        case 2:
            if (!ValueWindow)
                return;
            Step++;
            Control = GetDlgItem(ValueWindow, ID_VALUE);
            if (CurrentPage->Text)
            {
                SetWindowTextW(Control, CurrentPage->Text);
            }
            else
            {
                SendMessageW(GetDlgItem(ValueWindow, ID_RESET), BM_CLICK, 0, 0);
                ok(IsWindow(ValueWindow), "the window is closed\n");
                if (!wcscmp(CurrentPage->Property, L"Mode"))
                    CheckAccessList(Control, NULL);
                else
                    ok(!GetWindowTextLengthW(Control), "the value is not empty\n");
            }
            PostMessageW(GetDlgItem(ValueWindow, IDOK), BM_CLICK, 0, 0);
            break;

        default:
            if (ValueWindow)
                return;
            Done = TRUE;
            PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
            break;
    }
}

static void Test_Dialog(IDataInitialize *Data, IDBPromptInitialize *Prompt, const DIALOG_TEST *Test)
{
    IUnknown *Source = NULL, *Original;
    HRESULT Status;
    UINT_PTR Timer;

    Provider_Reset();
    Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, SOURCE_TEXT, &IID_IDBInitialize, &Source);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status != S_OK)
        return;
    Original = Source;
    Provider_ClearLog();

    Current = Test;
    Ticks = 0;
    Done = FALSE;
    Timer = SetTimer(NULL, 0, TIMER_PERIOD, DriveDialog);
    Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, GetDesktopWindow(), DBPROMPTOPTIONS_PROPERTYSHEET, 0,
                                                  NULL, NULL, &IID_IDBInitialize, &Source);
    KillTimer(NULL, Timer);
    ok(Done, "no dialog\n");
    ok(Status == Test->Status, "got 0x%08lx\n", Status);
    ok(Source == Original, "got %p\n", Source);
    ok(!wcscmp(Provider_Log(), Test->Log), "got %ls\n", Provider_Log());
    if (Source)
        IUnknown_Release(Source);
}

static void Test_PromptDataSource(IDataInitialize *Data, IDBPromptInitialize *Prompt)
{
    static const DIALOG_TEST Tests[] =
    {
        { 0, 0, NULL, PSBTN_CANCEL, DB_E_CANCELED, L"" },
        { 0, ID_USER, L"you", PSBTN_CANCEL, DB_E_CANCELED, L"" },
        { 0, 0, NULL, PSBTN_OK, S_OK, L"Password=8:pw;Persist Security Info=11:0;" },
        { ID_SAVE, 0, NULL, PSBTN_OK, S_OK, L"Password=8:pw;Persist Security Info=11:-1;" },
        { ID_BLANK, 0, NULL, PSBTN_OK, S_OK, L"Password=8:;Persist Security Info=11:0;" },
        { ID_INTEGRATED, 0, NULL, PSBTN_OK, S_OK,
          L"Password=8:pw;Persist Security Info=11:0;Integrated Security=8:SSPI;" },
        { 0, ID_SOURCE, L"other", PSBTN_OK, S_OK, L"Data Source=8:other;Password=8:pw;Persist Security Info=11:0;" },
        { 0, ID_USER, L"you", PSBTN_OK, S_OK, L"User ID=8:you;Password=8:pw;Persist Security Info=11:0;" },
        { 0, ID_USER, L"", PSBTN_OK, S_OK, L"User ID=0:(none);Password=8:pw;Persist Security Info=11:0;" },
        { 0, ID_PASSWORD, L"secret", PSBTN_OK, S_OK, L"Password=8:secret;Persist Security Info=11:0;" },
        { 0, ID_PASSWORD, L"", PSBTN_OK, S_OK, L"Password=0:(none);Persist Security Info=11:0;" },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("%lu", i);
        Test_Dialog(Data, Prompt, &Tests[i]);
        winetest_pop_context();
    }
}

static BOOL CALLBACK FindMessageBox(HWND Window, LPARAM Parameter)
{
    if (!IsWindowVisible(Window) || Window == Sheet || !GetDlgItem(Window, IDOK) || !GetDlgItem(Window, IDCANCEL))
        return TRUE;
    ValueWindow = Window;
    return FALSE;
}

static VOID CALLBACK DriveRejection(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page;

    if (Done)
        return;
    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet)
        return;
    EnumThreadWindows(GetCurrentThreadId(), FindMessageBox, 0);
    if (++Ticks > TIMER_LIMIT)
    {
        Done = TRUE;
        ok(FALSE, "nothing happens after step %lu\n", Step);
        if (ValueWindow)
            PostMessageW(ValueWindow, WM_COMMAND, IDCANCEL, 0);
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
        return;
    }
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);

    switch (Step)
    {
        case 0:
            if (!GetDlgItem(Page, ID_USER))
                return;
            Step++;
            SetDlgItemTextW(Page, ID_USER, L"reject");
            PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
            break;

        case 1:
            if (!ValueWindow)
                return;
            Step++;
            Done = !CurrentPage->Text;
            PostMessageW(ValueWindow, WM_COMMAND, Done ? IDOK : IDCANCEL, 0);
            break;

        default:
            if (ValueWindow)
                return;
            Done = TRUE;
            SetDlgItemTextW(Page, ID_USER, CurrentPage->Text);
            PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
            break;
    }
}

static void Test_Pages(IDataInitialize *Data, IDBPromptInitialize *Prompt)
{
    static const PAGE_TEST Tests[] =
    {
        { PAGE_CONNECTION, NULL, NULL, L"User ID=8:reject;Password=8:pw;Persist Security Info=11:0;" },
        { PAGE_CONNECTION, NULL, L"good", L"User ID=8:reject;Password=8:pw;Persist Security Info=11:0;"
          L"User ID=8:good;Password=8:pw;Persist Security Info=11:0;" },
        { PAGE_ADVANCED, NULL, NULL, L"Password=8:pw;Persist Security Info=11:0;" },
        { PAGE_ADVANCED, NULL, L"", L"Password=8:pw;Persist Security Info=11:0;Connect Timeout=0:(none);" },
        { PAGE_ALL, L"Data Source", L"other", L"Data Source=8:other;Password=8:pw;Persist Security Info=11:0;" },
        { PAGE_ALL, L"Data Source", NULL, L"Data Source=0:(none);Password=8:pw;Persist Security Info=11:0;" },
        { PAGE_ALL, L"Password", L"secret", L"Password=8:secret;Persist Security Info=11:0;" },
        { PAGE_ALL, L"Mode", NULL, L"Password=8:pw;Persist Security Info=11:0;Mode=0:(none);" },
    };
    IUnknown *Source;
    HRESULT Status;
    UINT_PTR Timer;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("page %lu", i);
        Provider_Reset();
        Source = NULL;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, SOURCE_TEXT, &IID_IDBInitialize,
                                               &Source);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Provider_ClearLog();
            CurrentPage = &Tests[i];
            Ticks = Step = 0;
            Done = FALSE;
            Timer = SetTimer(NULL, 0, TIMER_PERIOD,
                             CurrentPage->Page == PAGE_CONNECTION ? DriveRejection : DrivePage);
            Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, GetDesktopWindow(),
                                                          DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL,
                                                          &IID_IDBInitialize, &Source);
            KillTimer(NULL, Timer);
            ok(Done, "no dialog\n");
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            ok(!wcscmp(Provider_Log(), Tests[i].Log), "got %ls\n", Provider_Log());
            IUnknown_Release(Source);
        }
        winetest_pop_context();
    }
}

static void Test_Arguments(IDataSourceLocator *Locator, IDBPromptInitialize *Prompt)
{
    static const DBPROMPTOPTIONS BadOptions[] = { 0, 4, 8, 10 };
    DBSOURCETYPE Type = DBSOURCETYPE_ENUMERATOR;
    VARIANT_BOOL Success = 0x55;
    IDispatch *Connection = NULL;
    IUnknown *Source = NULL;
    HRESULT Status;
    ULONG i;

    Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, NULL, DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL,
                                                  &IID_IDBInitialize, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, NULL, DBPROMPTOPTIONS_PROPERTYSHEET, 1, NULL, NULL,
                                                  &IID_IDBInitialize, &Source);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDBPromptInitialize_PromptDataSource(Prompt, (IUnknown *)Locator, NULL, DBPROMPTOPTIONS_PROPERTYSHEET, 0,
                                                  NULL, NULL, &IID_IDBInitialize, &Source);
    ok(Status == DB_E_NOAGGREGATION, "got 0x%08lx\n", Status);
    for (i = 0; i < ARRAYSIZE(BadOptions); i++)
    {
        Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, NULL, BadOptions[i], 0, NULL, NULL,
                                                      &IID_IDBInitialize, &Source);
        ok(Status == E_INVALIDARG, "got 0x%08lx for %lu\n", Status, (ULONG)BadOptions[i]);
    }
    Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, NULL, DBPROMPTOPTIONS_PROPERTYSHEET, 1, &Type, NULL,
                                                  &IID_IDBInitialize, &Source);
    ok(Status == (HRESULT)0x80040E74, "got 0x%08lx\n", Status);
    Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, NULL, DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL,
                                                  (WCHAR *)L"Nothing.Here\0", &IID_IDBInitialize, &Source);
    ok(Status == (HRESULT)0x80040E74, "got 0x%08lx\n", Status);
    ok(!Source, "got %p\n", Source);

    Status = IDBPromptInitialize_PromptFileName(Prompt, NULL, 0, NULL, NULL, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);

    Status = IDataSourceLocator_PromptNew(Locator, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataSourceLocator_PromptEdit(Locator, NULL, &Success);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IDataSourceLocator_PromptEdit(Locator, &Connection, &Success);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    ok(Success == 0x55, "got %d\n", Success);
}

START_TEST(Prompt)
{
    IDBPromptInitialize *Prompt = NULL;
    IDataSourceLocator *Locator;
    IDataInitialize *Data = NULL;
    HRESULT Status;

    CoInitialize(NULL);
    Status = CoCreateInstance(&CLSID_DataLinks, NULL, CLSCTX_INPROC_SERVER, &IID_IDataSourceLocator, (void **)&Locator);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Status = IDataSourceLocator_QueryInterface(Locator, &IID_IDBPromptInitialize, (void **)&Prompt);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        Status = IDataSourceLocator_QueryInterface(Locator, &IID_IDataInitialize, (void **)&Data);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Prompt && Data && Provider_Register())
        {
            Test_Arguments(Locator, Prompt);
            Test_PromptDataSource(Data, Prompt);
            Test_Pages(Data, Prompt);
            Provider_Reset();
        }
        else
        {
            skip("The dialogs cannot be tested\n");
        }
        Provider_Unregister();
        if (Data)
            IDataInitialize_Release(Data);
        if (Prompt)
            IDBPromptInitialize_Release(Prompt);
        IDataSourceLocator_Release(Locator);
    }
    CoUninitialize();
}
