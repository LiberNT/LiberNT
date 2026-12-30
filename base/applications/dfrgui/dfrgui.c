/*
 * PROJECT:     LiberNT Optimize Drives
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows the drives, analyzes and optimizes them and sets the schedule
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <shellapi.h>
#include <objbase.h>

#include <defrag.h>
#include <volume.h>

#include "resource.h"
#include "schedule.h"

#define WM_APP_PROGRESS (WM_APP + 1)
#define WM_APP_FINISHED (WM_APP + 2)
#define WM_APP_DONE     (WM_APP + 3)

typedef struct _DRIVE
{
    WCHAR Root[MAX_PATH + 2];
    DEFRAG_MEDIA Media;
    BOOL Supported;
    BOOL Selected;
    ULONG Shown;
} DRIVE, *PDRIVE;

typedef struct _MAIN_WINDOW
{
    HWND Window;
    HWND List;
    PDRIVE Drives;
    ULONG DriveCount;
    HANDLE Worker;
    BOOL AnalyzeOnly;
    BOOL Closing;
    ULONG Current;
    volatile LONG Stop;
    HFONT BoldFont;
} MAIN_WINDOW, *PMAIN_WINDOW;

static HINSTANCE Instance;

static PCWSTR
LoadText(_In_ UINT Id, _Out_writes_(160) PWSTR Text)
{
    if (!LoadStringW(Instance, Id, Text, 160))
        Text[0] = UNICODE_NULL;
    return Text;
}

static VOID
SetCell(_In_ PMAIN_WINDOW Main, _In_ ULONG Row, _In_ int Column, _In_ PCWSTR Text)
{
    LVITEMW Item = { 0 };

    Item.iSubItem = Column;
    Item.pszText = (PWSTR)Text;
    SendMessageW(Main->List, LVM_SETITEMTEXTW, Row, (LPARAM)&Item);
}

static VOID
SetStatus(_In_ PMAIN_WINDOW Main, _In_ ULONG Row, _In_ UINT Id, _In_ ULONG Value)
{
    WCHAR Format[160], Text[192];

    _snwprintf(Text, ARRAYSIZE(Text), LoadText(Id, Format), Value);
    Text[ARRAYSIZE(Text) - 1] = UNICODE_NULL;
    SetCell(Main, Row, 3, Text);
}

static VOID
ShowHistory(_In_ PMAIN_WINDOW Main, _In_ ULONG Row, _In_ const DEFRAG_VOLUME *Volume)
{
    WCHAR Date[64], Clock[64], Text[160];
    DEFRAG_HISTORY History;
    SYSTEMTIME Utc, Local;

    if (!DefragReadHistory(Volume, &History) || !FileTimeToSystemTime(&History.Time, &Utc) ||
        !SystemTimeToTzSpecificLocalTime(NULL, &Utc, &Local))
    {
        SetCell(Main, Row, 2, LoadText(IDS_NEVER, Text));
        SetStatus(Main, Row, Main->Drives[Row].Supported ? IDS_STATUS_UNKNOWN : IDS_STATUS_NONE, 0);
        return;
    }
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Local, NULL, Date, ARRAYSIZE(Date));
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &Local, NULL, Clock, ARRAYSIZE(Clock));
    _snwprintf(Text, ARRAYSIZE(Text), L"%s %s", Date, Clock);
    Text[ARRAYSIZE(Text) - 1] = UNICODE_NULL;
    SetCell(Main, Row, 2, Text);
    SetStatus(Main, Row, !Main->Drives[Row].Supported ? IDS_STATUS_NONE :
                         History.Percent >= DEFRAG_RECOMMENDED_PERCENT ? IDS_STATUS_NEEDED : IDS_STATUS_OK, History.Percent);
}

static VOID
AddDrive(_In_ PMAIN_WINDOW Main, _In_ PCWSTR Root)
{
    static const UINT Media[] = { IDS_MEDIA_HDD, IDS_MEDIA_SSD, IDS_MEDIA_REMOVABLE };
    WCHAR Name[2 * MAX_PATH + 8], Short[MAX_PATH + 2], Text[160];
    LVITEMW Item = { 0 };
    SHFILEINFOW Info = { 0 };
    DEFRAG_VOLUME Volume;
    HIMAGELIST Images;
    PDRIVE Drives, Drive;
    UINT Type = GetDriveTypeW(Root);
    ULONG Row = Main->DriveCount;

    if ((Type != DRIVE_FIXED && Type != DRIVE_REMOVABLE) || DefragOpenVolume(Root, FALSE, &Volume) != ERROR_SUCCESS)
        return;
    Drives = realloc(Main->Drives, (Row + 1) * sizeof(*Drives));
    if (!Drives)
        return;
    Main->Drives = Drives;
    Drive = &Drives[Row];
    memset(Drive, 0, sizeof(*Drive));
    wcscpy(Drive->Root, Volume.Root);
    Drive->Media = DefragQueryMedia(&Volume);
    /* TODO: optimize solid state drives once free space can be handed back to them */
    Drive->Supported = Drive->Media != DefragMediaSolidState &&
                       (!_wcsicmp(Volume.FileSystem, L"NTFS") || !_wcsnicmp(Volume.FileSystem, L"FAT", 3));

    wcscpy(Short, Root);
    if (wcslen(Short) == 3)
        Short[2] = UNICODE_NULL;
    if (wcsncmp(Root, L"\\\\?\\", 4))
        _snwprintf(Name, ARRAYSIZE(Name), L"%s%s(%s)", Volume.Label, Volume.Label[0] ? L" " : L"", Short);
    else
        _snwprintf(Name, ARRAYSIZE(Name), L"%s", Volume.Label[0] ? Volume.Label : Short);
    Name[ARRAYSIZE(Name) - 1] = UNICODE_NULL;
    Images = (HIMAGELIST)SHGetFileInfoW(Root, 0, &Info, sizeof(Info), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
    if (Images)
        SendMessageW(Main->List, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)Images);
    Item.mask = LVIF_TEXT | (Images ? LVIF_IMAGE : 0);
    Item.iItem = Row;
    Item.iImage = Info.iIcon;
    Item.pszText = Name;
    if (SendMessageW(Main->List, LVM_INSERTITEMW, 0, (LPARAM)&Item) < 0)
        return;
    ++Main->DriveCount;
    SetCell(Main, Row, 1, LoadText(Media[Drive->Media], Text));
    ShowHistory(Main, Row, &Volume);
}

static BOOL
IsMounted(_In_ PCWSTR Name)
{
    WCHAR Paths[4 * MAX_PATH];
    DWORD Size;

    return GetVolumePathNamesForVolumeNameW(Name, Paths, ARRAYSIZE(Paths), &Size) && Paths[0];
}

static VOID
FillDrives(_In_ PMAIN_WINDOW Main)
{
    WCHAR Root[] = L"A:\\", Name[MAX_PATH];
    DWORD Drives = GetLogicalDrives();
    LVITEMW State = { 0 };
    HANDLE Find;

    SendMessageW(Main->List, LVM_DELETEALLITEMS, 0, 0);
    Main->DriveCount = 0;
    for (; Root[0] <= L'Z'; ++Root[0], Drives >>= 1)
    {
        if (Drives & 1)
            AddDrive(Main, Root);
    }
    if (IsDlgButtonChecked(Main->Window, IDC_ADVANCED) == BST_CHECKED)
    {
        Find = FindFirstVolumeW(Name, ARRAYSIZE(Name));
        if (Find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!IsMounted(Name))
                    AddDrive(Main, Name);
            } while (FindNextVolumeW(Find, Name, ARRAYSIZE(Name)));
            FindVolumeClose(Find);
        }
    }
    State.state = State.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    SendMessageW(Main->List, LVM_SETITEMSTATE, 0, (LPARAM)&State);
}

static VOID
UpdateButtons(_In_ PMAIN_WINDOW Main)
{
    WCHAR Text[160];
    ULONG Row, Selected = 0, Supported = 0;

    for (Row = 0; Row < Main->DriveCount; ++Row)
    {
        Main->Drives[Row].Selected = (SendMessageW(Main->List, LVM_GETITEMSTATE, Row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
        Selected += Main->Drives[Row].Selected;
        Supported += Main->Drives[Row].Selected && Main->Drives[Row].Supported;
    }
    SetDlgItemTextW(Main->Window, IDC_ANALYZE, LoadText(Selected > 1 ? IDS_ANALYZE_ALL : IDS_ANALYZE, Text));
    SetDlgItemTextW(Main->Window, IDC_OPTIMIZE,
                    LoadText(Main->Worker ? IDS_STOP : Selected > 1 ? IDS_OPTIMIZE_ALL : IDS_OPTIMIZE, Text));
    EnableWindow(GetDlgItem(Main->Window, IDC_ANALYZE), !Main->Worker && Supported);
    EnableWindow(GetDlgItem(Main->Window, IDC_OPTIMIZE), Main->Worker ? !Main->Stop : Supported != 0);
    EnableWindow(GetDlgItem(Main->Window, IDC_ADVANCED), !Main->Worker);
    EnableWindow(Main->List, !Main->Worker);
}

static VOID
UpdateSchedule(_In_ PMAIN_WINDOW Main)
{
    static const UINT Names[] = { IDS_DAILY, IDS_WEEKLY, IDS_MONTHLY };
    SCHEDULE_FREQUENCY Frequency = ScheduleQuery();
    BOOL On = Frequency != ScheduleOff;
    WCHAR Text[160], Name[160], Line[320] = L"";

    SetDlgItemTextW(Main->Window, IDC_SCHEDULE_STATE, LoadText(On ? IDS_ON : IDS_OFF, Text));
    SetDlgItemTextW(Main->Window, IDC_SCHEDULE_TEXT, LoadText(On ? IDS_SCHEDULE_ON : IDS_SCHEDULE_OFF, Text));
    SetDlgItemTextW(Main->Window, IDC_CHANGE, LoadText(On ? IDS_CHANGE : IDS_TURN_ON, Text));
    if (On)
    {
        _snwprintf(Line, ARRAYSIZE(Line), LoadText(IDS_FREQUENCY, Text), LoadText(Names[Frequency], Name));
        Line[ARRAYSIZE(Line) - 1] = UNICODE_NULL;
    }
    SetDlgItemTextW(Main->Window, IDC_FREQUENCY_TEXT, Line);
}

static BOOL
HandleProgress(_In_opt_ PVOID Context, _In_ DEFRAG_PHASE Phase, _In_ ULONG Percent)
{
    PMAIN_WINDOW Main = Context;
    ULONG Value = MAKELONG(Percent, Phase + 1);

    if (Main->Drives[Main->Current].Shown != Value)
    {
        Main->Drives[Main->Current].Shown = Value;
        PostMessageW(Main->Window, WM_APP_PROGRESS, Main->Current, Value);
    }
    return !Main->Stop;
}

static DWORD
RunDrive(_In_ PMAIN_WINDOW Main, _In_ PCWSTR Root)
{
    DEFRAG_OPERATION Operation = Main->AnalyzeOnly ? DefragOperationAnalyze : DefragOperationDefragment;
    DEFRAG_STATISTICS Statistics;
    DEFRAG_BACKEND Backend;
    DEFRAG_VOLUME Volume;
    DWORD Error;

    Error = DefragOpenVolume(Root, TRUE, &Volume);
    if (Error == ERROR_SUCCESS)
        Error = DefragClaimVolume(&Volume, Operation);
    if (Error == ERROR_SUCCESS)
    {
        Volume.Progress = HandleProgress;
        Volume.ProgressContext = Main;
        DefragInitializeBackend(&Volume, &Backend);
        if (!Main->AnalyzeOnly)
            Error = DefragDefragment(&Backend);
        if (Error == ERROR_SUCCESS)
            Error = DefragAnalyze(&Backend, &Statistics);
        if (Error == ERROR_SUCCESS)
            DefragWriteHistory(&Volume, Operation, Statistics.FragmentedPercent);
    }
    DefragCloseVolume(&Volume);
    return Error;
}

static DWORD WINAPI
RunWorker(PVOID Context)
{
    PMAIN_WINDOW Main = Context;
    ULONG Row;

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (Row = 0; Row < Main->DriveCount; ++Row)
    {
        if (!Main->Drives[Row].Selected || !Main->Drives[Row].Supported)
            continue;
        Main->Current = Row;
        PostMessageW(Main->Window, WM_APP_FINISHED, Row,
                     Main->Stop ? ERROR_CANCELLED : RunDrive(Main, Main->Drives[Row].Root));
    }
    PostMessageW(Main->Window, WM_APP_DONE, 0, 0);
    return 0;
}

static VOID
StartWorker(_In_ PMAIN_WINDOW Main, _In_ BOOL AnalyzeOnly)
{
    ULONG Row;

    UpdateButtons(Main);
    Main->AnalyzeOnly = AnalyzeOnly;
    Main->Stop = FALSE;
    for (Row = 0; Row < Main->DriveCount; ++Row)
    {
        Main->Drives[Row].Shown = 0;
        if (Main->Drives[Row].Selected && Main->Drives[Row].Supported)
            SetStatus(Main, Row, IDS_STATUS_WAITING, 0);
    }
    Main->Worker = CreateThread(NULL, 0, RunWorker, Main, 0, NULL);
    UpdateButtons(Main);
}

static VOID
FinishDrive(_In_ PMAIN_WINDOW Main, _In_ ULONG Row, _In_ DWORD Error)
{
    DEFRAG_VOLUME Volume;

    switch (Error)
    {
        case ERROR_SUCCESS:
            if (DefragOpenVolume(Main->Drives[Row].Root, FALSE, &Volume) == ERROR_SUCCESS)
                ShowHistory(Main, Row, &Volume);
            break;
        case ERROR_ACCESS_DENIED:
            SetStatus(Main, Row, IDS_STATUS_DENIED, 0);
            break;
        case ERROR_BUSY:
            SetStatus(Main, Row, IDS_STATUS_BUSY, 0);
            break;
        case ERROR_CANCELLED:
            SetStatus(Main, Row, IDS_STATUS_STOPPED, 0);
            break;
        default:
            SetStatus(Main, Row, IDS_STATUS_FAILED, Error);
            break;
    }
}

static INT_PTR CALLBACK
ScheduleProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    SCHEDULE_FREQUENCY Frequency;
    WCHAR Text[160], Line[200];
    HRESULT Result;
    UINT Id;

    UNREFERENCED_PARAMETER(LParam);
    if (Message == WM_INITDIALOG)
    {
        Frequency = ScheduleQuery();
        for (Id = IDS_DAILY; Id <= IDS_MONTHLY; ++Id)
            SendDlgItemMessageW(Window, IDC_FREQUENCY, CB_ADDSTRING, 0, (LPARAM)LoadText(Id, Text));
        CheckDlgButton(Window, IDC_SCHEDULE_ON, BST_CHECKED);
        SendDlgItemMessageW(Window, IDC_FREQUENCY, CB_SETCURSEL, Frequency == ScheduleOff ? ScheduleWeekly : Frequency, 0);
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    switch (LOWORD(WParam))
    {
        case IDC_SCHEDULE_ON:
            EnableWindow(GetDlgItem(Window, IDC_FREQUENCY), IsDlgButtonChecked(Window, IDC_SCHEDULE_ON) == BST_CHECKED);
            return TRUE;
        case IDOK:
            Frequency = IsDlgButtonChecked(Window, IDC_SCHEDULE_ON) == BST_CHECKED
                            ? (SCHEDULE_FREQUENCY)SendDlgItemMessageW(Window, IDC_FREQUENCY, CB_GETCURSEL, 0, 0)
                            : ScheduleOff;
            Result = ScheduleSet(Frequency);
            if (FAILED(Result))
            {
                _snwprintf(Line, ARRAYSIZE(Line), LoadText(IDS_SCHEDULE_FAILED, Text), Result);
                Line[ARRAYSIZE(Line) - 1] = UNICODE_NULL;
                MessageBoxW(Window, Line, LoadText(IDS_TITLE, Text), MB_OK | MB_ICONERROR);
                return TRUE;
            }
            EndDialog(Window, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(Window, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

static VOID
InitializeWindow(_In_ PMAIN_WINDOW Main)
{
    static const struct { UINT Id; int Width; } Columns[] =
    {
        { IDS_COLUMN_DRIVE, 98 }, { IDS_COLUMN_MEDIA, 70 }, { IDS_COLUMN_LAST, 95 }, { IDS_COLUMN_STATUS, 118 }
    };
    LVCOLUMNW Column = { LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM };
    WCHAR Text[160];
    LOGFONTW Font;
    RECT Width;
    int Index;

    Main->List = GetDlgItem(Main->Window, IDC_DRIVES);
    SendMessageW(Main->Window, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(Instance, MAKEINTRESOURCEW(IDI_MAIN)));
    SendMessageW(Main->Window, WM_SETICON, ICON_SMALL,
                 (LPARAM)LoadImageW(Instance, MAKEINTRESOURCEW(IDI_MAIN), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                    GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    SendMessageW(Main->List, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER,
                 LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    for (Index = 0; Index < (int)ARRAYSIZE(Columns); ++Index)
    {
        SetRect(&Width, 0, 0, Columns[Index].Width, 0);
        MapDialogRect(Main->Window, &Width);
        Column.cx = Width.right;
        Column.iSubItem = Index;
        Column.pszText = (PWSTR)LoadText(Columns[Index].Id, Text);
        SendMessageW(Main->List, LVM_INSERTCOLUMNW, Index, (LPARAM)&Column);
    }
    if (GetObjectW((HFONT)SendMessageW(Main->Window, WM_GETFONT, 0, 0), sizeof(Font), &Font))
    {
        Font.lfWeight = FW_BOLD;
        Main->BoldFont = CreateFontIndirectW(&Font);
        SendDlgItemMessageW(Main->Window, IDC_SCHEDULE_STATE, WM_SETFONT, (WPARAM)Main->BoldFont, FALSE);
    }
    FillDrives(Main);
    UpdateButtons(Main);
    UpdateSchedule(Main);
}

static VOID
PaintBackground(_In_ PMAIN_WINDOW Main, _In_ HDC Context)
{
    RECT Client, Line, Band;

    GetClientRect(Main->Window, &Client);
    GetWindowRect(GetDlgItem(Main->Window, IDC_LINE_BOTTOM), &Line);
    MapWindowPoints(NULL, Main->Window, (POINT *)&Line, 2);
    Band = Client;
    Client.bottom = Band.top = Line.top;
    FillRect(Context, &Client, GetSysColorBrush(COLOR_WINDOW));
    FillRect(Context, &Band, GetSysColorBrush(COLOR_3DFACE));
}

static VOID
HandleCommand(_In_ PMAIN_WINDOW Main, _In_ UINT Id)
{
    switch (Id)
    {
        case IDC_ANALYZE:
            if (!Main->Worker)
                StartWorker(Main, TRUE);
            break;
        case IDC_OPTIMIZE:
            if (!Main->Worker)
            {
                StartWorker(Main, FALSE);
                break;
            }
            InterlockedExchange(&Main->Stop, TRUE);
            UpdateButtons(Main);
            break;
        case IDC_ADVANCED:
            FillDrives(Main);
            UpdateButtons(Main);
            break;
        case IDC_CHANGE:
            if (DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_SCHEDULE), Main->Window, ScheduleProcedure, 0) == IDOK)
                UpdateSchedule(Main);
            break;
        case IDC_CLOSE:
        case IDCANCEL:
            InterlockedExchange(&Main->Stop, TRUE);
            Main->Closing = TRUE;
            if (!Main->Worker)
                EndDialog(Main->Window, 0);
            break;
    }
}

static INT_PTR CALLBACK
MainProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    static const UINT Phases[] = { IDS_STATUS_ANALYSIS, IDS_STATUS_ANALYSIS, IDS_STATUS_DEFRAG, IDS_STATUS_JOIN };
    PMAIN_WINDOW Main = (PMAIN_WINDOW)GetWindowLongPtrW(Window, DWLP_USER);

    if (Message == WM_INITDIALOG)
    {
        Main = (PMAIN_WINDOW)LParam;
        Main->Window = Window;
        SetWindowLongPtrW(Window, DWLP_USER, (LONG_PTR)Main);
        InitializeWindow(Main);
        return TRUE;
    }
    if (!Main)
        return FALSE;
    switch (Message)
    {
        case WM_COMMAND:
            HandleCommand(Main, LOWORD(WParam));
            return TRUE;
        case WM_ERASEBKGND:
            PaintBackground(Main, (HDC)WParam);
            SetWindowLongPtrW(Window, DWLP_MSGRESULT, TRUE);
            return TRUE;
        case WM_CTLCOLORSTATIC:
            SetTextColor((HDC)WParam, GetSysColor(COLOR_WINDOWTEXT));
            SetBkColor((HDC)WParam, GetSysColor(COLOR_WINDOW));
            return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
        case WM_NOTIFY:
            if (((LPNMHDR)LParam)->idFrom == IDC_DRIVES && ((LPNMHDR)LParam)->code == LVN_ITEMCHANGED && !Main->Worker)
                UpdateButtons(Main);
            return FALSE;
        case WM_APP_PROGRESS:
            SetStatus(Main, (ULONG)WParam, Phases[HIWORD(LParam)], LOWORD(LParam));
            return TRUE;
        case WM_APP_FINISHED:
            FinishDrive(Main, (ULONG)WParam, (DWORD)LParam);
            return TRUE;
        case WM_APP_DONE:
            WaitForSingleObject(Main->Worker, INFINITE);
            CloseHandle(Main->Worker);
            Main->Worker = NULL;
            if (Main->Closing)
                EndDialog(Window, 0);
            else
                UpdateButtons(Main);
            return TRUE;
    }
    return FALSE;
}

int WINAPI
wWinMain(HINSTANCE Module, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    MAIN_WINDOW Main = { 0 };
    INT_PTR Result;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(CommandLine);
    UNREFERENCED_PARAMETER(Show);
    Instance = Module;
    InitCommonControlsEx(&Controls);
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        return 1;
    Result = DialogBoxParamW(Module, MAKEINTRESOURCEW(IDD_MAIN), NULL, MainProcedure, (LPARAM)&Main);
    free(Main.Drives);
    if (Main.BoldFont)
        DeleteObject(Main.BoldFont);
    CoUninitialize();
    return Result == -1;
}
