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
#define ID_TEST       1055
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
static BOOL BoxSeen;
static HWND LastBox;
static INT Answer;
static ULONG Messages;

static BOOL CALLBACK FindSheet(HWND Window, LPARAM Parameter)
{
    if (!IsWindowVisible(Window) || !SendMessageW(Window, PSM_GETCURRENTPAGEHWND, 0, 0))
        return TRUE;
    Sheet = Window;
    return FALSE;
}

static BOOL CALLBACK FindMessage(HWND Window, LPARAM Parameter)
{
    WCHAR Class[16] = L"";

    GetClassNameW(Window, Class, ARRAYSIZE(Class));
    if (!IsWindowVisible(Window) || Window == Sheet || Window == ValueWindow || wcscmp(Class, L"#32770"))
        return TRUE;
    *(HWND *)Parameter = Window;
    return FALSE;
}

static BOOL CancelLateDialog(void)
{
    HWND Box = NULL;

    if (++Ticks <= TIMER_LIMIT)
        return FALSE;
    ok(Ticks > TIMER_LIMIT + 1, "the dialog is still open after step %lu\n", Step);
    Done = TRUE;
    EnumThreadWindows(GetCurrentThreadId(), FindMessage, (LPARAM)&Box);
    if (Box)
        PostMessageW(Box, WM_COMMAND, GetDlgItem(Box, IDNO) ? IDNO : IDCANCEL, 0);
    else if (ValueWindow)
        PostMessageW(ValueWindow, WM_COMMAND, IDCANCEL, 0);
    else
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
    return TRUE;
}

static VOID CALLBACK DriveDialog(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page, Control;

    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet || CancelLateDialog() || Done)
        return;
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
    if (!GetDlgItem(Page, ID_USER))
        return;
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
    HWND Page, Control, Box = NULL;

    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    EnumThreadWindows(GetCurrentThreadId(), FindValueWindow, 0);
    if (!Sheet || CancelLateDialog() || Done)
        return;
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
            EnumThreadWindows(GetCurrentThreadId(), FindMessage, (LPARAM)&Box);
            if (Box)
            {
                BoxSeen = TRUE;
                PostMessageW(Box, WM_CLOSE, 0, 0);
            }
            else if (ValueWindow && BoxSeen)
            {
                PostMessageW(GetDlgItem(ValueWindow, IDCANCEL), BM_CLICK, 0, 0);
            }
            if (Box || ValueWindow)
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
    Ticks = Step = 0;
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

    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet)
        return;
    EnumThreadWindows(GetCurrentThreadId(), FindMessageBox, 0);
    if (CancelLateDialog() || Done)
        return;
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

static VOID CALLBACK DriveConnection(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page, Box = NULL;

    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet)
        return;
    EnumThreadWindows(GetCurrentThreadId(), FindMessage, (LPARAM)&Box);
    if (Box)
    {
        if (Box != LastBox)
            Step++;
        LastBox = Box;
        if (GetDlgItem(Box, IDYES))
            PostMessageW(Box, WM_COMMAND, Answer, 0);
        else
            PostMessageW(Box, WM_CLOSE, 0, 0);
        return;
    }
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
    if (!Done && GetDlgItem(Page, ID_USER))
    {
        Done = TRUE;
        if (Answer)
            SetDlgItemTextW(Page, ID_USER, L"reject");
        PostMessageW(GetDlgItem(Page, ID_TEST), BM_CLICK, 0, 0);
    }
    else if (Step >= Messages || ++Ticks > TIMER_LIMIT)
    {
        PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
    }
}

static void Test_Connection(IDataInitialize *Data, IDBPromptInitialize *Prompt)
{
    static const struct
    {
        INT Answer;
        ULONG Messages;
    } Tests[] = { { 0, 1 }, { IDYES, 2 }, { IDNO, 1 } };
    IUnknown *Source;
    HRESULT Status;
    UINT_PTR Timer;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("connection %lu", i);
        Provider_Reset();
        Provider_AllowSessions(TRUE);
        Source = NULL;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, SOURCE_TEXT, &IID_IDBInitialize,
                                               &Source);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Answer = Tests[i].Answer;
            Messages = Tests[i].Messages;
            LastBox = NULL;
            Ticks = Step = 0;
            Done = FALSE;
            Timer = SetTimer(NULL, 0, TIMER_PERIOD, DriveConnection);
            Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, GetDesktopWindow(),
                                                          DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL,
                                                          &IID_IDBInitialize, &Source);
            KillTimer(NULL, Timer);
            ok(Status == DB_E_CANCELED, "got 0x%08lx\n", Status);
            ok(Step == Tests[i].Messages, "got %lu messages\n", Step);
            ok(!!wcsstr(Provider_Log(), L"session;") == (Tests[i].Answer != IDNO), "got %ls\n", Provider_Log());
            IUnknown_Release(Source);
        }
        Provider_AllowSessions(FALSE);
        winetest_pop_context();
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
        { PAGE_ALL, L"Connect Timeout", L"wrong", L"Password=8:pw;Persist Security Info=11:0;" },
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
            Done = BoxSeen = FALSE;
            Timer = SetTimer(NULL, 0, TIMER_PERIOD,
                             CurrentPage->Page == PAGE_CONNECTION ? DriveRejection : DrivePage);
            Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, GetDesktopWindow(),
                                                          DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL,
                                                          &IID_IDBInitialize, &Source);
            KillTimer(NULL, Timer);
            ok(Done, "no dialog\n");
            ok(BoxSeen == (Tests[i].Text && !wcscmp(Tests[i].Text, L"wrong")), "wrong message state\n");
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            ok(!wcscmp(Provider_Log(), Tests[i].Log), "got %ls\n", Provider_Log());
            IUnknown_Release(Source);
        }
        winetest_pop_context();
    }
}

static const GUID ServicePropertyPages =
    { 0x51740c02, 0x7e8e, 0x11d2, { 0xa0, 0x2d, 0x00, 0xc0, 0x4f, 0xa3, 0x73, 0x48 } };
static const IID IidPropertyBag2 = { 0x22f55882, 0x280b, 0x11d0, { 0xa8, 0xa9, 0x00, 0xa0, 0xc9, 0x0c, 0x20, 0x04 } };
static const CLSID ClsidPages[] =
{
    { 0x7c1f3a71, 0x90be, 0x4d0a, { 0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3 } },
    { 0x7c1f3a72, 0x90be, 0x4d0a, { 0x9d, 0x41, 0x2e, 0x6b, 0x15, 0xc8, 0x70, 0xf3 } },
};

typedef struct
{
    IPropertyPage Page;
    IPersistPropertyBag Persist;
    IClassFactory Factory;
    ULONG Number;
    LONG References;
    IPropertyPageSite *Site;
    HWND Window;
} TEST_PAGE;

typedef struct
{
    ULONG Count;
    BOOL Custom[2];
    const char *Calls;
    const WCHAR *Log;
    BOOL Refuse;
} CUSTOM_TEST;

static const CUSTOM_TEST *CurrentCustom;
static BOOL Refused, Retried;
static char Calls[512];

static void AddCall(const char *Name, ULONG Number)
{
    sprintf(Calls + strlen(Calls), "%s%lu ", Name, Number);
}

static ULONG WINAPI Static_AddRef(IUnknown *iface)
{
    return 2;
}

static ULONG WINAPI Static_Release(IUnknown *iface)
{
    return 1;
}

static HRESULT WINAPI Page_QueryInterface(IPropertyPage *iface, REFIID Iid, void **Out)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Page);

    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IPropertyPage))
        *Out = &Page->Page;
    else if (IsEqualIID(Iid, &IID_IPersistPropertyBag))
        *Out = &Page->Persist;
    else
    {
        *Out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&Page->References);
    return S_OK;
}

static ULONG WINAPI Page_AddRef(IPropertyPage *iface)
{
    return InterlockedIncrement(&CONTAINING_RECORD(iface, TEST_PAGE, Page)->References);
}

static ULONG WINAPI Page_Release(IPropertyPage *iface)
{
    return InterlockedDecrement(&CONTAINING_RECORD(iface, TEST_PAGE, Page)->References);
}

static HRESULT WINAPI Page_SetPageSite(IPropertyPage *iface, IPropertyPageSite *Site)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Page);
    IUnknown *Object = (IUnknown *)1;
    LCID Lcid = 0;
    HRESULT Status;

    AddCall(Site ? "site" : "nosite", Page->Number);
    if (Site)
    {
        Status = IPropertyPageSite_GetLocaleID(Site, &Lcid);
        ok(Status == S_OK && Lcid == GetUserDefaultLCID(), "got 0x%08lx, 0x%lx\n", Status, Lcid);
        Status = IPropertyPageSite_GetPageContainer(Site, &Object);
        ok(Status == E_NOTIMPL && !Object, "got 0x%08lx, %p\n", Status, Object);
        Status = IPropertyPageSite_OnStatusChange(Site, 0);
        ok(Status == E_FAIL, "got 0x%08lx\n", Status);
        IPropertyPageSite_AddRef(Site);
    }
    if (Page->Site)
        IPropertyPageSite_Release(Page->Site);
    Page->Site = Site;
    return S_OK;
}

static HRESULT WINAPI Page_Activate(IPropertyPage *iface, HWND Parent, const RECT *Area, BOOL Modal)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Page);
    RECT Client;

    AddCall("activate", Page->Number);
    GetClientRect(Parent, &Client);
    ok(EqualRect(Area, &Client), "got %s, expected %s\n", wine_dbgstr_rect(Area), wine_dbgstr_rect(&Client));
    ok(!Modal, "the page is modal\n");
    Page->Window = CreateWindowW(L"Edit", NULL, WS_CHILD, 0, 0, Area->right, Area->bottom, Parent,
                                 (HMENU)(ULONG_PTR)(900 + Page->Number), NULL, NULL);
    ok(Page->Window != NULL, "no window\n");
    return S_OK;
}

static HRESULT WINAPI Page_Deactivate(IPropertyPage *iface)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Page);

    AddCall("deactivate", Page->Number);
    DestroyWindow(Page->Window);
    Page->Window = NULL;
    return S_OK;
}

static HRESULT WINAPI Page_GetPageInfo(IPropertyPage *iface, PROPPAGEINFO *Info)
{
    ok(Info->cb == sizeof(*Info), "got %lu\n", Info->cb);
    ZeroMemory(Info, sizeof(*Info));
    Info->cb = sizeof(*Info);
    Info->size.cx = 600;
    Info->size.cy = 450;
    return S_OK;
}

static HRESULT WINAPI Page_SetObjects(IPropertyPage *iface, ULONG Count, IUnknown **Objects)
{
    AddCall("objects", Count);
    return S_OK;
}

static HRESULT WINAPI Page_Show(IPropertyPage *iface, UINT Command)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Page);

    AddCall("show", Page->Number);
    ok(Command == SW_SHOW, "got %u\n", Command);
    ShowWindow(Page->Window, Command);
    return S_OK;
}

static HRESULT WINAPI Page_Move(IPropertyPage *iface, const RECT *Area)
{
    return S_OK;
}

static HRESULT WINAPI Page_IsPageDirty(IPropertyPage *iface)
{
    AddCall("dirty", CONTAINING_RECORD(iface, TEST_PAGE, Page)->Number);
    return S_OK;
}

static HRESULT WINAPI Page_Apply(IPropertyPage *iface)
{
    ULONG Number = CONTAINING_RECORD(iface, TEST_PAGE, Page)->Number;

    AddCall("apply", Number);
    if (!CurrentCustom->Refuse || Number != 2 || Refused)
        return S_OK;
    Refused = TRUE;
    return E_FAIL;
}

static HRESULT WINAPI Page_Help(IPropertyPage *iface, const WCHAR *Directory)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Page_TranslateAccelerator(IPropertyPage *iface, MSG *Message)
{
    return S_FALSE;
}

static const IPropertyPageVtbl PageVtbl =
{
    Page_QueryInterface, Page_AddRef, Page_Release, Page_SetPageSite, Page_Activate, Page_Deactivate, Page_GetPageInfo,
    Page_SetObjects, Page_Show, Page_Move, Page_IsPageDirty, Page_Apply, Page_Help, Page_TranslateAccelerator
};

static HRESULT WINAPI Bag_QueryInterface(IPersistPropertyBag *iface, REFIID Iid, void **Out)
{
    return Page_QueryInterface(&CONTAINING_RECORD(iface, TEST_PAGE, Persist)->Page, Iid, Out);
}

static ULONG WINAPI Bag_AddRef(IPersistPropertyBag *iface)
{
    return Page_AddRef(&CONTAINING_RECORD(iface, TEST_PAGE, Persist)->Page);
}

static ULONG WINAPI Bag_Release(IPersistPropertyBag *iface)
{
    return Page_Release(&CONTAINING_RECORD(iface, TEST_PAGE, Persist)->Page);
}

static HRESULT WINAPI Bag_GetClassID(IPersistPropertyBag *iface, CLSID *Clsid)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Bag_InitNew(IPersistPropertyBag *iface)
{
    return S_OK;
}

static HRESULT WINAPI Bag_Load(IPersistPropertyBag *iface, IPropertyBag *Bag, IErrorLog *ErrorLog)
{
    ULONG Number = CONTAINING_RECORD(iface, TEST_PAGE, Persist)->Number;
    IUnknown *Object;
    VARIANT Value;
    HRESULT Status;

    AddCall("load", Number);
    ok(!ErrorLog, "got %p\n", ErrorLog);
    Status = IPropertyBag_QueryInterface(Bag, &IidPropertyBag2, (void **)&Object);
    ok(Status == E_NOINTERFACE, "got 0x%08lx\n", Status);

    VariantInit(&Value);
    Status = IPropertyBag_Read(Bag, L"data SOURCE", &Value, NULL);
    ok(Status == S_OK && V_VT(&Value) == VT_BSTR, "got 0x%08lx, type %u\n", Status, V_VT(&Value));
    if (V_VT(&Value) == VT_BSTR)
    {
        const WCHAR *Expected = Refused ? L"page 2" : Number == 2 && CurrentCustom->Custom[0] ? L"page 1" : L"abc";

        ok(!wcscmp(V_BSTR(&Value), Expected), "got %ls\n", V_BSTR(&Value));
    }
    VariantClear(&Value);
    V_VT(&Value) = VT_I4;
    Status = IPropertyBag_Read(Bag, L"Data Source", &Value, NULL);
    ok(Status == DISP_E_TYPEMISMATCH, "got 0x%08lx\n", Status);
    V_VT(&Value) = VT_EMPTY;
    Status = IPropertyBag_Read(Bag, L"Password", &Value, NULL);
    ok(Status == S_OK && V_VT(&Value) == VT_BSTR, "got 0x%08lx, type %u\n", Status, V_VT(&Value));
    VariantClear(&Value);
    Status = IPropertyBag_Read(Bag, L"Initial Catalog", &Value, NULL);
    ok(Status == S_OK && V_VT(&Value) == VT_EMPTY, "got 0x%08lx, type %u\n", Status, V_VT(&Value));
    Status = IPropertyBag_Read(Bag, L"Nothing", &Value, NULL);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    return S_OK;
}

static HRESULT WINAPI Bag_Save(IPersistPropertyBag *iface, IPropertyBag *Bag, BOOL ClearDirty, BOOL SaveAll)
{
    ULONG Number = CONTAINING_RECORD(iface, TEST_PAGE, Persist)->Number;
    VARIANT Value;
    HRESULT Status;

    AddCall("save", Number);
    ok(!ClearDirty && !SaveAll, "got %d, %d\n", ClearDirty, SaveAll);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(Number == 1 ? L"page 1" : L"page 2");
    Status = IPropertyBag_Write(Bag, L"Data Source", &Value);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    Status = IPropertyBag_Write(Bag, L"Nothing", &Value);
    ok(Status == E_INVALIDARG, "got 0x%08lx\n", Status);
    Status = IPropertyBag_Write(Bag, L"Persist Security Info", &Value);
    ok(Status == DISP_E_TYPEMISMATCH, "got 0x%08lx\n", Status);
    VariantClear(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"12");
    Status = IPropertyBag_Write(Bag, L"Connect Timeout", &Value);
    ok(Status == S_OK, "got 0x%08lx\n", Status);
    VariantClear(&Value);
    return S_OK;
}

static const IPersistPropertyBagVtbl BagVtbl =
    { Bag_QueryInterface, Bag_AddRef, Bag_Release, Bag_GetClassID, Bag_InitNew, Bag_Load, Bag_Save };

static HRESULT WINAPI PageFactory_QueryInterface(IClassFactory *iface, REFIID Iid, void **Out)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory);

    *Out = Known ? iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI PageFactory_CreateInstance(IClassFactory *iface, IUnknown *Outer, REFIID Iid, void **Out)
{
    TEST_PAGE *Page = CONTAINING_RECORD(iface, TEST_PAGE, Factory);

    ok(!Outer, "got %p\n", Outer);
    return Page_QueryInterface(&Page->Page, Iid, Out);
}

static HRESULT WINAPI PageFactory_LockServer(IClassFactory *iface, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl PageFactoryVtbl =
{
    PageFactory_QueryInterface, (ULONG (WINAPI *)(IClassFactory *))Static_AddRef,
    (ULONG (WINAPI *)(IClassFactory *))Static_Release, PageFactory_CreateInstance, PageFactory_LockServer
};
static TEST_PAGE TestPages[] =
{
    { { &PageVtbl }, { &BagVtbl }, { &PageFactoryVtbl }, 1 },
    { { &PageVtbl }, { &BagVtbl }, { &PageFactoryVtbl }, 2 },
};

static HRESULT WINAPI Specify_QueryInterface(ISpecifyPropertyPages *iface, REFIID Iid, void **Out)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_ISpecifyPropertyPages);

    *Out = Known ? iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI Specify_GetPages(ISpecifyPropertyPages *iface, CAUUID *Pages)
{
    ULONG i;

    Pages->cElems = CurrentCustom->Count;
    Pages->pElems = CoTaskMemAlloc(2 * sizeof(GUID));
    for (i = 0; i < 2; i++)
        Pages->pElems[i] = CurrentCustom->Custom[i] ? ClsidPages[i] : GUID_NULL;
    return S_OK;
}

static const ISpecifyPropertyPagesVtbl SpecifyVtbl =
{
    Specify_QueryInterface, (ULONG (WINAPI *)(ISpecifyPropertyPages *))Static_AddRef,
    (ULONG (WINAPI *)(ISpecifyPropertyPages *))Static_Release, Specify_GetPages
};
static ISpecifyPropertyPages Specify = { &SpecifyVtbl };

static HRESULT WINAPI Services_QueryInterface(IServiceProvider *iface, REFIID Iid, void **Out)
{
    BOOL Known = IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IServiceProvider);

    *Out = Known ? iface : NULL;
    return Known ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI Services_QueryService(IServiceProvider *iface, REFGUID Service, REFIID Iid, void **Out)
{
    ok(IsEqualGUID(Service, &ServicePropertyPages), "got %s\n", wine_dbgstr_guid(Service));
    ok(IsEqualIID(Iid, &IID_ISpecifyPropertyPages), "got %s\n", wine_dbgstr_guid(Iid));
    return Specify_QueryInterface(&Specify, Iid, Out);
}

static const IServiceProviderVtbl ServicesVtbl =
{
    Services_QueryInterface, (ULONG (WINAPI *)(IServiceProvider *))Static_AddRef,
    (ULONG (WINAPI *)(IServiceProvider *))Static_Release, Services_QueryService
};
static IServiceProvider Services = { &ServicesVtbl };

static VOID CALLBACK DriveCustomPages(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    HWND Page, Standard;
    BOOL Custom;

    Sheet = ValueWindow = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindSheet, 0);
    if (!Sheet || CancelLateDialog())
        return;
    if (Done)
    {
        if (Refused && !Retried)
        {
            Retried = TRUE;
            PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
        }
        return;
    }
    Page = (HWND)SendMessageW(Sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
    Standard = GetDlgItem(Page, Step ? ID_TIMEOUT : ID_USER);
    Custom = CurrentCustom->Count == 2 && CurrentCustom->Custom[Step];
    if (!(Custom ? IsWindowVisible(GetDlgItem(Page, 901 + Step)) : IsWindowVisible(Standard)))
        return;
    ok(!Custom || !IsWindowVisible(Standard), "the standard page is visible\n");
    if (!Step++)
    {
        PostMessageW(Sheet, PSM_SETCURSEL, PAGE_ADVANCED, 0);
        return;
    }
    Done = TRUE;
    PostMessageW(Sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
}

static void Test_CustomPages(IDataInitialize *Data, IDBPromptInitialize *Prompt)
{
    static const CUSTOM_TEST Tests[] =
    {
        { 2, { TRUE, TRUE }, "site1 site2 activate1 load1 show1 dirty1 save1 deactivate1 activate2 load2 show2 dirty2 "
          "save2 deactivate2 apply1 apply2 nosite2 nosite1 ",
          L"Data Source=8:page 2;Password=8:pw;Connect Timeout=3:12;" },
        { 2, { FALSE, TRUE }, "site2 activate2 load2 show2 dirty2 save2 deactivate2 apply2 nosite2 ",
          L"Data Source=8:page 2;Password=8:pw;Persist Security Info=11:0;Connect Timeout=3:12;" },
        { 1, { TRUE, TRUE }, "", L"Password=8:pw;Persist Security Info=11:0;" },
        { 2, { TRUE, TRUE }, "site1 site2 activate1 load1 show1 dirty1 save1 deactivate1 activate2 load2 show2 dirty2 "
          "save2 deactivate2 apply1 apply2 ", L"Data Source=8:page 2;Password=8:pw;Connect Timeout=3:12;", TRUE },
    };
    DWORD Cookies[ARRAYSIZE(TestPages)];
    IUnknown *Source;
    HRESULT Status;
    UINT_PTR Timer;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(TestPages); i++)
    {
        Status = CoRegisterClassObject(&ClsidPages[i], (IUnknown *)&TestPages[i].Factory, CLSCTX_INPROC_SERVER,
                                       REGCLS_MULTIPLEUSE, &Cookies[i]);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
    }
    Provider_SetServices((IUnknown *)&Services);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        winetest_push_context("custom %lu", i);
        CurrentCustom = &Tests[i];
        Provider_Reset();
        Source = NULL;
        Status = IDataInitialize_GetDataSource(Data, NULL, CLSCTX_INPROC_SERVER, SOURCE_TEXT, &IID_IDBInitialize,
                                               &Source);
        ok(Status == S_OK, "got 0x%08lx\n", Status);
        if (Status == S_OK)
        {
            Provider_ClearLog();
            *Calls = ANSI_NULL;
            Ticks = Step = 0;
            Done = Refused = Retried = FALSE;
            Timer = SetTimer(NULL, 0, TIMER_PERIOD, DriveCustomPages);
            Status = IDBPromptInitialize_PromptDataSource(Prompt, NULL, GetDesktopWindow(),
                                                          DBPROMPTOPTIONS_PROPERTYSHEET, 0, NULL, NULL,
                                                          &IID_IDBInitialize, &Source);
            KillTimer(NULL, Timer);
            ok(Done, "no dialog\n");
            ok(Status == S_OK, "got 0x%08lx\n", Status);
            ok(!strncmp(Calls, Tests[i].Calls, Tests[i].Refuse ? strlen(Tests[i].Calls) : sizeof(Calls)), "got %s\n",
               Calls);
            ok(Refused == Tests[i].Refuse && Retried == Refused, "got %d, %d\n", Refused, Retried);
            if (Refused && strlen(Calls) > strlen(Tests[i].Calls))
            {
                BOOL Shown = strstr(Calls + strlen(Tests[i].Calls), "activate2") != NULL;

                ok(Shown == is_reactos(), "the page is not shown again\n");
            }
            ok(!wcscmp(Provider_Log(), Tests[i].Log), "got %ls\n", Provider_Log());
            ok(!TestPages[0].References && !TestPages[1].References, "got %ld, %ld references\n",
               TestPages[0].References, TestPages[1].References);
            IUnknown_Release(Source);
        }
        winetest_pop_context();
    }
    Provider_SetServices(NULL);
    for (i = 0; i < ARRAYSIZE(TestPages); i++)
        CoRevokeClassObject(Cookies[i]);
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
            Test_Connection(Data, Prompt);
            Test_Pages(Data, Prompt);
            Test_CustomPages(Data, Prompt);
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
