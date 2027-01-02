/*
 * PROJECT:     LiberNT Disk Cleanup
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The windows of the program
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cleanmgr.h"

typedef struct _PROGRESS
{
    PCLEANUP Cleanup;
    PCLEANUP_ROUTINE Routine;
    UINT Dialog;
} PROGRESS, *PPROGRESS;

/* The caller frees the text with LocalFree */
PWSTR
FormatResource(UINT Id, ...)
{
    WCHAR Format[512];
    PWSTR Text = NULL;
    va_list Arguments;

    if (!LoadStringW(Instance, Id, Format, _countof(Format)))
        return NULL;
    va_start(Arguments, Id);
    FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ALLOCATE_BUFFER, Format, 0, 0, (PWSTR)&Text, 0,
                   &Arguments);
    va_end(Arguments);
    return Text;
}

static VOID
SetFormattedText(HWND Window, PWSTR Text)
{
    if (!Text)
        return;
    SetWindowTextW(Window, Text);
    LocalFree(Text);
}

BOOL
IsElevated(VOID)
{
    TOKEN_ELEVATION Elevation = { 0 };
    DWORD Size;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (!GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size))
        Elevation.TokenIsElevated = FALSE;
    CloseHandle(Token);
    return Elevation.TokenIsElevated != 0;
}

VOID
GetDriveName(PCWSTR Root, PWSTR Name, UINT Size, HICON *Icon)
{
    UINT Flags = SHGFI_DISPLAYNAME | (Icon ? SHGFI_ICON | SHGFI_LARGEICON : 0);
    SHFILEINFOW Info = { 0 };

    if (!SHGetFileInfoW(Root, 0, &Info, sizeof(Info), Flags) || !Info.szDisplayName[0])
        StringCchCopyW(Info.szDisplayName, _countof(Info.szDisplayName), Root);
    StringCchCopyW(Name, Size, Info.szDisplayName);
    if (Icon)
        *Icon = Info.hIcon;
}

VOID
ShowUsage(VOID)
{
    WCHAR Title[64], Text[256];

    LoadStringW(Instance, IDS_USAGE_TITLE, Title, _countof(Title));
    LoadStringW(Instance, IDS_USAGE, Text, _countof(Text));
    MessageBoxW(NULL, Text, Title, MB_OK);
}

VOID
ShowBadDrive(PCWSTR Root)
{
    PWSTR Text = FormatResource(IDS_BAD_DRIVE, Root);
    WCHAR Title[64];

    LoadStringW(Instance, IDS_TITLE, Title, _countof(Title));
    MessageBoxW(NULL, Text ? Text : Root, Title, MB_OK | MB_ICONERROR);
    LocalFree(Text);
}

static VOID
SetWindowIcons(HWND Window)
{
    INT i;

    for (i = ICON_SMALL; i <= ICON_BIG; i++)
    {
        INT Size = GetSystemMetrics(i == ICON_BIG ? SM_CXICON : SM_CXSMICON);
        HANDLE Icon = LoadImageW(Instance, MAKEINTRESOURCEW(IDI_CLEANMGR), IMAGE_ICON, Size, Size, LR_SHARED);

        SendMessageW(Window, WM_SETICON, i, (LPARAM)Icon);
    }
}

static INT_PTR CALLBACK
ProgressProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PPROGRESS Progress = (PPROGRESS)GetWindowLongPtrW(Window, DWLP_USER);
    BOOL Scan;

    if (Message == WM_INITDIALOG)
    {
        Progress = (PPROGRESS)LParam;
        SetWindowLongPtrW(Window, DWLP_USER, LParam);
        Scan = Progress->Dialog == IDD_SCAN;
        SetWindowIcons(Window);
        SetFormattedText(GetDlgItem(Window, Scan ? IDC_SCAN_TEXT : IDC_CLEAN_TEXT),
                         FormatResource(Scan ? IDS_SCAN : IDS_CLEAN, Progress->Cleanup->DriveName));
        SendDlgItemMessageW(Window, Scan ? IDC_SCAN_PROGRESS : IDC_CLEAN_PROGRESS, PBM_SETRANGE32, 0, 1000);
        Progress->Cleanup->Window = Window;
        if (!QueueToHandlers(Progress->Routine, Progress->Cleanup, NULL))
            EndDialog(Window, FALSE);
        return TRUE;
    }
    if (!Progress)
        return FALSE;

    Scan = Progress->Dialog == IDD_SCAN;
    switch (Message)
    {
        case WM_CLEANUP_HANDLER:
            SetFormattedText(GetDlgItem(Window, Scan ? IDC_SCAN_HANDLER : IDC_CLEAN_HANDLER), (PWSTR)LParam);
            return TRUE;

        case WM_CLEANUP_PROGRESS:
            SendDlgItemMessageW(Window, Scan ? IDC_SCAN_PROGRESS : IDC_CLEAN_PROGRESS, PBM_SETPOS, WParam, 0);
            return TRUE;

        case WM_CLEANUP_DONE:
            EndDialog(Window, !Progress->Cleanup->Cancelled);
            return TRUE;

        case WM_COMMAND:
            /* The dialog stays until the handler at work has returned */
            if (LOWORD(WParam) == IDCANCEL)
            {
                InterlockedExchange(&Progress->Cleanup->Cancelled, TRUE);
                EnableWindow(GetDlgItem(Window, IDCANCEL), FALSE);
            }
            return TRUE;
    }
    return FALSE;
}

BOOL
RunWithProgress(PCLEANUP Cleanup, HWND Parent, UINT Dialog, PCLEANUP_ROUTINE Routine)
{
    PROGRESS Progress = { Cleanup, Routine, Dialog };
    INT_PTR Result;

    Cleanup->Cancelled = FALSE;
    Result = DialogBoxParamW(Instance, MAKEINTRESOURCEW(Dialog), Parent, ProgressProc, (LPARAM)&Progress);
    Cleanup->Window = NULL;
    return Result > 0;
}

static VOID
FillDrives(HWND Combo)
{
    WCHAR Windows[MAX_PATH], Root[] = L"A:\\";
    DWORD Drives = GetLogicalDrives();
    INT Index, Select = 0;

    GetSystemWindowsDirectoryW(Windows, _countof(Windows));
    for (; Root[0] <= L'Z'; Root[0]++)
    {
        WCHAR Name[MAX_PATH];
        SHFILEINFOW Info;
        UINT Type;

        if (!(Drives & (1u << (Root[0] - L'A'))))
            continue;
        Type = GetDriveTypeW(Root);
        if (Type != DRIVE_FIXED && Type != DRIVE_REMOVABLE)
            continue;
        if (!GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, NULL, 0))
            continue;
        GetDriveName(Root, Name, _countof(Name), NULL);
        Index = (INT)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Name);
        if (Index < 0)
            continue;
        ZeroMemory(&Info, sizeof(Info));
        SHGetFileInfoW(Root, 0, &Info, sizeof(Info), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
        SendMessageW(Combo, CB_SETITEMDATA, Index, MAKELPARAM(Root[0], Info.iIcon));
        if (Root[0] == towupper(Windows[0]))
            Select = Index;
    }
    SendMessageW(Combo, CB_SETCURSEL, Select, 0);
}

static VOID
DrawDrive(const DRAWITEMSTRUCT *Item)
{
    BOOL Selected = (Item->itemState & ODS_SELECTED) != 0;
    RECT Rect = Item->rcItem;
    WCHAR Name[MAX_PATH];
    SHFILEINFOW Info;
    HIMAGELIST Images;
    INT Width = GetSystemMetrics(SM_CXSMICON), Height = GetSystemMetrics(SM_CYSMICON);

    FillRect(Item->hDC, &Rect, GetSysColorBrush(Selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
    if (Item->itemID == (UINT)-1 ||
        SendMessageW(Item->hwndItem, CB_GETLBTEXTLEN, Item->itemID, 0) >= (LRESULT)_countof(Name))
    {
        return;
    }
    SendMessageW(Item->hwndItem, CB_GETLBTEXT, Item->itemID, (LPARAM)Name);
    Images = (HIMAGELIST)SHGetFileInfoW(L"C:\\", 0, &Info, sizeof(Info), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
    ImageList_Draw(Images, HIWORD(Item->itemData), Item->hDC, Rect.left + 2,
                   Rect.top + (Rect.bottom - Rect.top - Height) / 2, ILD_TRANSPARENT);
    Rect.left += Width + 6;
    SetBkMode(Item->hDC, TRANSPARENT);
    SetTextColor(Item->hDC, GetSysColor(Selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
    DrawTextW(Item->hDC, Name, -1, &Rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (Item->itemState & ODS_FOCUS)
        DrawFocusRect(Item->hDC, &Item->rcItem);
}

static INT_PTR CALLBACK
DriveProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Window, DWLP_USER, LParam);
            SetWindowIcons(Window);
            FillDrives(GetDlgItem(Window, IDC_DRIVES));
            return TRUE;

        case WM_MEASUREITEM:
        {
            MEASUREITEMSTRUCT *Item = (MEASUREITEMSTRUCT *)LParam;

            if (Item->CtlID != IDC_DRIVES)
                return FALSE;
            Item->itemHeight = GetSystemMetrics(SM_CYSMICON) + 2;
            return TRUE;
        }

        case WM_DRAWITEM:
            if (WParam != IDC_DRIVES)
                return FALSE;
            DrawDrive((const DRAWITEMSTRUCT *)LParam);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDOK)
            {
                HWND Combo = GetDlgItem(Window, IDC_DRIVES);
                LRESULT Index = SendMessageW(Combo, CB_GETCURSEL, 0, 0);

                if (Index >= 0)
                {
                    PWCHAR Root = (PWCHAR)GetWindowLongPtrW(Window, DWLP_USER);

                    Root[0] = LOWORD(SendMessageW(Combo, CB_GETITEMDATA, Index, 0));
                    EndDialog(Window, TRUE);
                }
            }
            else if (LOWORD(WParam) == IDCANCEL)
            {
                EndDialog(Window, FALSE);
            }
            return TRUE;
    }
    return FALSE;
}

BOOL
SelectDrive(PWCHAR Root)
{
    return DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_DRIVES), NULL, DriveProc, (LPARAM)Root) > 0;
}

static VOID
SetSize(HWND Window, INT Id, ULONGLONG Size)
{
    WCHAR Text[64];

    StrFormatByteSizeW(Size, Text, _countof(Text));
    SetDlgItemTextW(Window, Id, Text);
}

static VOID
UpdateTotals(HWND Window, PCLEANUP Cleanup)
{
    ULONGLONG All = 0, Selected = 0;
    WCHAR Text[64];
    ULONG i;

    if (Cleanup->Mode & EVCF_SETTINGSMODE)
        return;
    for (i = 0; i < Cleanup->Count; i++)
    {
        All += Cleanup->Handlers[i].Size;
        if (Cleanup->Handlers[i].Selected)
            Selected += Cleanup->Handlers[i].Size;
    }
    SetSize(Window, IDC_GAIN, Selected);
    StrFormatByteSizeW(All, Text, _countof(Text));
    SetFormattedText(GetDlgItem(Window, IDC_INTRO), FormatResource(IDS_INTRO, Text, Cleanup->DriveName));
}

static PHANDLER
SelectedHandler(HWND Window, PCLEANUP Cleanup)
{
    INT Index = ListView_GetNextItem(GetDlgItem(Window, IDC_LIST), -1, LVNI_SELECTED);

    return Index >= 0 && (ULONG)Index < Cleanup->Count ? &Cleanup->Handlers[Index] : NULL;
}

static VOID
ShowSelectedHandler(HWND Window, PCLEANUP Cleanup)
{
    PHANDLER Handler = SelectedHandler(Window, Cleanup);
    HWND Details = GetDlgItem(Window, IDC_DETAILS);
    BOOL HasDetails = Handler && (Handler->Flags & EVCF_HASSETTINGS) && !(Cleanup->Mode & EVCF_SETTINGSMODE);

    SetDlgItemTextW(Window, IDC_DESCRIPTION, Handler && Handler->Description ? Handler->Description : L"");
    if (HasDetails && Handler->Button)
        SetWindowTextW(Details, Handler->Button);
    ShowWindow(Details, HasDetails ? SW_SHOW : SW_HIDE);
}

static VOID
SetItemSize(HWND List, INT Index, ULONGLONG Size)
{
    WCHAR Text[64];

    StrFormatByteSizeW(Size, Text, _countof(Text));
    ListView_SetItemText(List, Index, 1, Text);
}

static VOID
FillList(HWND Window, PCLEANUP Cleanup)
{
    HWND List = GetDlgItem(Window, IDC_LIST);
    BOOL Settings = (Cleanup->Mode & EVCF_SETTINGSMODE) != 0;
    LVCOLUMNW Column = { LVCF_WIDTH | LVCF_FMT };
    HIMAGELIST Images;
    RECT Rect;
    ULONG i;

    ListView_SetExtendedListViewStyle(List, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    GetClientRect(List, &Rect);
    Rect.right -= GetSystemMetrics(SM_CXVSCROLL);
    Column.fmt = LVCFMT_LEFT;
    Column.cx = Settings ? Rect.right : MulDiv(Rect.right, 3, 4);
    ListView_InsertColumn(List, 0, &Column);
    if (!Settings)
    {
        Column.fmt = LVCFMT_RIGHT;
        Column.cx = Rect.right - Column.cx;
        ListView_InsertColumn(List, 1, &Column);
    }
    Images = ImageList_Create(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                              ILC_COLOR32 | ILC_MASK, Cleanup->Count, 1);
    ListView_SetImageList(List, Images, LVSIL_SMALL);

    for (i = 0; i < Cleanup->Count; i++)
    {
        PHANDLER Handler = &Cleanup->Handlers[i];
        LVITEMW Item = { LVIF_TEXT | LVIF_IMAGE };

        Item.iItem = i;
        Item.pszText = Handler->Name;
        Item.iImage = ImageList_AddIcon(Images, Handler->Icon);
        ListView_InsertItem(List, &Item);
        if (!Settings)
            SetItemSize(List, i, Handler->Size);
        ListView_SetCheckState(List, i, Handler->Selected);
    }
    ListView_SetItemState(List, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

static VOID
CleanSystemFiles(HWND Window, PCLEANUP Cleanup)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    WCHAR Path[MAX_PATH], Arguments[8];

    if (!GetModuleFileNameW(NULL, Path, _countof(Path)))
        return;
    StringCchPrintfW(Arguments, _countof(Arguments), L"/D %c", Cleanup->Root[0]);
    Info.hwnd = Window;
    Info.lpVerb = L"runas";
    Info.lpFile = Path;
    Info.lpParameters = Arguments;
    Info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&Info))
        PropSheet_PressButton(GetParent(Window), PSBTN_CANCEL);
}

static BOOL
ConfirmDelete(HWND Window)
{
    static const TASKDIALOG_BUTTON Buttons[] = { { IDOK, MAKEINTRESOURCEW(IDS_DELETE) } };
    TASKDIALOGCONFIG Config = { sizeof(Config) };
    INT Button = IDCANCEL;

    Config.hwndParent = Window;
    Config.hInstance = Instance;
    Config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    Config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    Config.pszWindowTitle = MAKEINTRESOURCEW(IDS_TITLE);
    Config.pszMainInstruction = MAKEINTRESOURCEW(IDS_CONFIRM);
    Config.cButtons = _countof(Buttons);
    Config.pButtons = Buttons;
    Config.nDefaultButton = IDOK;
    return TaskDialogIndirect(&Config, &Button, NULL, NULL) == S_OK && Button == IDOK;
}

static VOID
InitializePage(HWND Window, PCLEANUP Cleanup)
{
    BOOL Settings = (Cleanup->Mode & EVCF_SETTINGSMODE) != 0;
    WCHAR Text[256];
    HICON Icon = NULL;

    if (Settings)
    {
        LoadStringW(Instance, IDS_INTRO_SETTINGS, Text, _countof(Text));
        SetDlgItemTextW(Window, IDC_INTRO, Text);
        ShowWindow(GetDlgItem(Window, IDC_GAIN), SW_HIDE);
        ShowWindow(GetDlgItem(Window, IDC_GAIN_LABEL), SW_HIDE);
        Icon = LoadIconW(Instance, MAKEINTRESOURCEW(IDI_CLEANMGR));
    }
    else
    {
        GetDriveName(Cleanup->Root, Text, _countof(Text), &Icon);
    }
    SendDlgItemMessageW(Window, IDC_PAGE_ICON, STM_SETICON, (WPARAM)Icon, 0);
    if (Settings || IsElevated())
        ShowWindow(GetDlgItem(Window, IDC_SYSTEM_FILES), SW_HIDE);
    else
        SendDlgItemMessageW(Window, IDC_SYSTEM_FILES, BCM_SETSHIELD, 0, TRUE);
    FillList(Window, Cleanup);
    UpdateTotals(Window, Cleanup);
    ShowSelectedHandler(Window, Cleanup);
}

static INT_PTR CALLBACK
PageProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PCLEANUP Cleanup = (PCLEANUP)GetWindowLongPtrW(Window, DWLP_USER);

    if (Message == WM_INITDIALOG)
    {
        Cleanup = (PCLEANUP)((PROPSHEETPAGEW *)LParam)->lParam;
        InitializePage(Window, Cleanup);
        /* The notifications of the list are ignored until here */
        SetWindowLongPtrW(Window, DWLP_USER, (LONG_PTR)Cleanup);
        return TRUE;
    }
    if (!Cleanup)
        return FALSE;

    switch (Message)
    {
        case WM_NOTIFY:
        {
            const NMHDR *Header = (const NMHDR *)LParam;

            if (Header->idFrom == IDC_LIST && Header->code == LVN_ITEMCHANGED)
            {
                const NMLISTVIEW *Change = (const NMLISTVIEW *)LParam;

                if (Change->iItem < 0 || (ULONG)Change->iItem >= Cleanup->Count || !(Change->uChanged & LVIF_STATE))
                    return TRUE;
                if ((Change->uNewState ^ Change->uOldState) & LVIS_STATEIMAGEMASK)
                {
                    Cleanup->Handlers[Change->iItem].Selected =
                        ListView_GetCheckState(Header->hwndFrom, Change->iItem) != 0;
                    UpdateTotals(Window, Cleanup);
                }
                if ((Change->uNewState ^ Change->uOldState) & LVIS_SELECTED)
                    ShowSelectedHandler(Window, Cleanup);
                return TRUE;
            }
            if (Header->code == PSN_APPLY)
            {
                BOOL Any = FALSE;
                ULONG i;

                for (i = 0; i < Cleanup->Count; i++)
                    Any |= Cleanup->Handlers[i].Selected;
                Cleanup->Accepted = (Cleanup->Mode & EVCF_SETTINGSMODE) || !Any || ConfirmDelete(GetParent(Window));
                SetWindowLongPtrW(Window, DWLP_MSGRESULT,
                                  Cleanup->Accepted ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
                return TRUE;
            }
            break;
        }

        case WM_COMMAND:
            if (LOWORD(WParam) == IDC_SYSTEM_FILES)
            {
                CleanSystemFiles(Window, Cleanup);
            }
            else if (LOWORD(WParam) == IDC_DETAILS)
            {
                PHANDLER Handler = SelectedHandler(Window, Cleanup);

                if (Handler)
                {
                    Cleanup->Window = Window;
                    EnableWindow(GetDlgItem(Window, IDC_DETAILS), FALSE);
                    if (!QueueToHandlers(ShowHandlerFiles, Cleanup, Handler))
                        EnableWindow(GetDlgItem(Window, IDC_DETAILS), TRUE);
                }
            }
            return TRUE;

        case WM_CLEANUP_DONE:
        {
            PHANDLER Handler = (PHANDLER)LParam;

            SetItemSize(GetDlgItem(Window, IDC_LIST), (INT)(Handler - Cleanup->Handlers), Handler->Size);
            UpdateTotals(Window, Cleanup);
            EnableWindow(GetDlgItem(Window, IDC_DETAILS), TRUE);
            return TRUE;
        }
    }
    return FALSE;
}

static INT_PTR CALLBACK
MoreProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_INITDIALOG)
        return TRUE;
    if (Message == WM_COMMAND && LOWORD(WParam) == IDC_PROGRAMS)
    {
        ShellExecuteW(Window, NULL, L"control.exe", L"appwiz.cpl", NULL, SW_SHOWNORMAL);
        return TRUE;
    }
    return FALSE;
}

BOOL
ShowCleanupSheet(PCLEANUP Cleanup)
{
    BOOL Settings = (Cleanup->Mode & EVCF_SETTINGSMODE) != 0;
    PROPSHEETPAGEW Pages[2] = { { 0 } };
    PROPSHEETHEADERW Header = { 0 };
    PWSTR Title;

    Pages[0].dwSize = Pages[1].dwSize = sizeof(Pages[0]);
    Pages[0].hInstance = Pages[1].hInstance = Instance;
    Pages[0].pszTemplate = MAKEINTRESOURCEW(IDD_PAGE);
    Pages[0].pfnDlgProc = PageProc;
    Pages[0].lParam = (LPARAM)Cleanup;
    Pages[1].pszTemplate = MAKEINTRESOURCEW(IDD_MORE);
    Pages[1].pfnDlgProc = MoreProc;

    Title = FormatResource(Settings ? IDS_TITLE_SETTINGS : IDS_TITLE_DRIVE, Cleanup->DriveName);
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP | PSH_USEICONID;
    Header.hInstance = Instance;
    Header.pszIcon = MAKEINTRESOURCEW(IDI_CLEANMGR);
    Header.pszCaption = Title;
    Header.nPages = !Settings && IsElevated() ? 2 : 1;
    Header.ppsp = Pages;
    Cleanup->Accepted = FALSE;
    PropertySheetW(&Header);
    Cleanup->Window = NULL;
    LocalFree(Title);
    return Cleanup->Accepted;
}
