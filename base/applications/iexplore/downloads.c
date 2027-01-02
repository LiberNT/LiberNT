/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Downloads and the panel that lists them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <winhttp.h>
#include <stdlib.h>

#include "browser.h"
#include "downloads.h"
#include "glyph.h"
#include "resource.h"

#define DL_CLASS_NAME L"LiberNTWebBrowserDownloads"
#define DL_WIDTH 380
#define DL_HEADER 44
#define DL_ROW 68
#define DL_ROWS 5
#define DL_PART 30
#define DL_CHUNK (64 * 1024)
#define DL_TIMER 1
#define DL_COLOR_TEXT RGB(33, 33, 33)
#define DL_COLOR_DETAIL RGB(96, 96, 96)
#define DL_COLOR_LINE RGB(222, 222, 222)
#define DL_COLOR_BORDER RGB(200, 200, 200)
#define DL_COLOR_HOT RGB(240, 240, 240)
#define DL_COLOR_BAR RGB(96, 96, 96)

typedef enum _DL_PART_ID
{
    PartNone,
    PartRow,
    PartFolder,
    PartClose
} DL_PART_ID;

static HINSTANCE Instance;
static HWND MainWindow, Button, Panel, Tip;
static HFONT Font;
static int Dpi = 96;
static HICON FolderIcon, CloseIcon;
static CRITICAL_SECTION Lock;
static DOWNLOAD *List;
static int First, Selected = -1, HotRow = -1;
static DL_PART_ID HotPart;
static BOOL Keys, Tracking, ComReady;

static int
Scale(int Value)
{
    return MulDiv(Value, Dpi, 96);
}

static void
LoadText(UINT Id, PWSTR Text, int Size)
{
    if (!LoadStringW(Instance, Id, Text, Size))
        Text[0] = 0;
}

static int
Count(void)
{
    int Number = 0;

    for (DOWNLOAD *Download = List; Download; Download = Download->Next)
        Number++;
    return Number;
}

static DOWNLOAD *
At(int Row)
{
    DOWNLOAD *Download = List;

    while (Download && Row-- > 0)
        Download = Download->Next;
    return Download;
}

static int
Shown(void)
{
    return min(Count(), DL_ROWS);
}

/* Runs on the thread of the request */
void
DownloadReceive(DOWNLOAD *Download)
{
    WCHAR Folder[MAX_PATH];
    HANDLE File = INVALID_HANDLE_VALUE;
    char *Buffer = malloc(DL_CHUNK);
    DWORD Error = NO_ERROR;
    BOOL Owned;

    if (!Buffer)
        Error = ERROR_NOT_ENOUGH_MEMORY;
    else if (!GetTempPathW(ARRAYSIZE(Folder), Folder) || !GetTempFileNameW(Folder, L"web", 0, Download->TempFile))
        Error = GetLastError();
    else if ((File = CreateFileW(Download->TempFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                 NULL)) == INVALID_HANDLE_VALUE)
        Error = GetLastError();
    while (Error == NO_ERROR)
    {
        DWORD Read = 0, Written = 0;

        if (!WinHttpReadData(Download->Request, Buffer, DL_CHUNK, &Read))
            Error = GetLastError();
        else if (!Read)
            break;
        else if (!WriteFile(File, Buffer, Read, &Written, NULL))
            Error = GetLastError();
        else if (Written != Read)
            Error = ERROR_DISK_FULL;
        else
            InterlockedExchangeAdd64(&Download->Received, Read);
    }
    if (Error == NO_ERROR && !BrowserDownloadComplete((ULONG64)Download->Received, Download->Total))
        Error = ERROR_HANDLE_EOF;
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    free(Buffer);
    EnterCriticalSection(&Lock);
    Owned = Download->Request != NULL;
    if (Owned)
        WinHttpCloseHandle(Download->Request);
    Download->Request = NULL;
    LeaveCriticalSection(&Lock);
    if (Error != NO_ERROR && Download->TempFile[0])
    {
        DeleteFileW(Download->TempFile);
        Download->TempFile[0] = 0;
    }
    Download->Error = Error;
}

BOOL
DownloadsRunning(void)
{
    for (DOWNLOAD *Download = List; Download; Download = Download->Next)
    {
        if (Download->State == DownloadRunning)
            return TRUE;
    }
    return FALSE;
}

/* The progress of all running downloads together; -1 while one of them has no known size */
BOOL
DownloadsProgress(int *Percent)
{
    ULONG64 Received = 0, Total = 0;
    BOOL Running = FALSE, Known = TRUE;

    for (DOWNLOAD *Download = List; Download; Download = Download->Next)
    {
        if (Download->State != DownloadRunning)
            continue;
        Running = TRUE;
        if (BrowserDownloadPercent((ULONG64)Download->Received, Download->Total) < 0)
            Known = FALSE;
        Received += (ULONG64)Download->Received;
        Total += Download->Total;
    }
    *Percent = Known ? BrowserDownloadPercent(Received, Total) : -1;
    return Running;
}

static void
Refresh(void)
{
    InvalidateRect(Panel, NULL, FALSE);
    InvalidateRect(Button, NULL, FALSE);
    if (DownloadsRunning())
        SetTimer(Panel, DL_TIMER, 250, NULL);
    else
        KillTimer(Panel, DL_TIMER);
}

void
DownloadsPlace(void)
{
    RECT Place;
    int Width = Scale(DL_WIDTH), Height = Scale(DL_HEADER) + Scale(DL_ROW) * max(Shown(), 1) + 1;

    First = max(min(First, Count() - Shown()), 0);
    if (!IsWindowVisible(Panel))
        return;
    GetWindowRect(Button, &Place);
    SetWindowPos(Panel, HWND_TOP, Place.right - Width, Place.bottom + Scale(4), Width, Height, SWP_NOACTIVATE);
}

static void
Hide(void)
{
    ShowWindow(Panel, SW_HIDE);
    Keys = FALSE;
    Selected = HotRow = -1;
    HotPart = PartNone;
}

static void
Show(void)
{
    ShowWindow(Panel, SW_SHOWNOACTIVATE);
    DownloadsPlace();
    Refresh();
}

void
DownloadsToggle(BOOL Keyboard)
{
    if (IsWindowVisible(Panel))
    {
        Hide();
        return;
    }
    First = 0;
    Keys = TRUE;
    Selected = Keyboard && List ? 0 : -1;
    Show();
}

static BOOL
AskTarget(DOWNLOAD *Download)
{
    WCHAR Filter[128 + 8], Target[MAX_PATH];
    OPENFILENAMEW Dialog = { sizeof(Dialog) };
    size_t Length;

    StringCchCopyW(Target, ARRAYSIZE(Target), Download->Name);
    ZeroMemory(Filter, sizeof(Filter));
    LoadText(IDS_ALL_FILES, Filter, 128);
    Length = wcslen(Filter);
    StringCchCopyW(Filter + Length + 1, ARRAYSIZE(Filter) - Length - 2, L"*.*");
    Dialog.hwndOwner = MainWindow;
    Dialog.lpstrFilter = Filter;
    Dialog.lpstrFile = Target;
    Dialog.nMaxFile = ARRAYSIZE(Target);
    Dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&Dialog))
        return FALSE;
    StringCchCopyW(Download->Target, ARRAYSIZE(Download->Target), Target);
    return TRUE;
}

/* Takes a free name in the Downloads folder with an empty file, so that two downloads never share one */
static BOOL
ReserveTarget(DOWNLOAD *Download)
{
    PWSTR Folder = NULL;
    char Name[MAX_PATH], Numbered[MAX_PATH];
    WCHAR Wide[MAX_PATH], Target[MAX_PATH];
    BOOL Reserved = FALSE;

    if (FAILED(SHGetKnownFolderPath(&FOLDERID_Downloads, KF_FLAG_CREATE, NULL, &Folder)))
        return FALSE;
    if (!WideCharToMultiByte(CP_UTF8, 0, Download->Name, -1, Name, sizeof(Name), NULL, NULL))
        StringCchCopyA(Name, sizeof(Name), "download");
    for (unsigned Number = 0; Number < 1000 && !Reserved; Number++)
    {
        HANDLE File;

        if (!BrowserNumberedName(Name, Number, Numbered, sizeof(Numbered)) ||
            !MultiByteToWideChar(CP_UTF8, 0, Numbered, -1, Wide, ARRAYSIZE(Wide)) ||
            FAILED(StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\%s", Folder, Wide)))
        {
            break;
        }
        File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            CloseHandle(File);
            StringCchCopyW(Download->Target, ARRAYSIZE(Download->Target), Target);
            Reserved = TRUE;
        }
        else if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
        {
            break;
        }
    }
    CoTaskMemFree(Folder);
    Download->Reserved = Reserved;
    return Reserved;
}

static void
Discard(DOWNLOAD *Download)
{
    if (Download->TempFile[0])
        DeleteFileW(Download->TempFile);
    Download->TempFile[0] = 0;
    if (Download->Reserved)
        DeleteFileW(Download->Target);
    Download->Reserved = FALSE;
}

/* The file is saved once it has arrived and its place is known, whichever comes last */
static void
Finish(DOWNLOAD *Download)
{
    if (!Download->Arrived)
        return;
    if (Download->State == DownloadRunning)
    {
        if (Download->Error != NO_ERROR)
        {
            Download->State = DownloadFailed;
        }
        else if (!Download->Target[0])
        {
            return;
        }
        else if (MoveFileExW(Download->TempFile, Download->Target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
        {
            Download->State = DownloadDone;
            Download->TempFile[0] = 0;
            Download->Reserved = FALSE;
        }
        else
        {
            Download->State = DownloadFailed;
        }
    }
    if (Download->State != DownloadDone)
        Discard(Download);
    Refresh();
}

static void
Cancel(DOWNLOAD *Download)
{
    if (Download->State != DownloadRunning)
        return;
    Download->State = DownloadCancelled;
    EnterCriticalSection(&Lock);
    if (Download->Request)
        WinHttpCloseHandle(Download->Request);
    Download->Request = NULL;
    LeaveCriticalSection(&Lock);
    Finish(Download);
    Refresh();
}

void
DownloadStarted(DOWNLOAD *Download)
{
    SHFILEINFOW Info = { 0 };
    PWSTR Name;

    Download->Next = List;
    List = Download;
    if (Selected >= 0)
        Selected++;
    if (SHGetFileInfoW(Download->Name, FILE_ATTRIBUTE_NORMAL, &Info, sizeof(Info),
                       SHGFI_ICON | SHGFI_LARGEICON | SHGFI_USEFILEATTRIBUTES))
    {
        Download->Icon = Info.hIcon;
    }
    if (Download->Ask ? !AskTarget(Download) : (!ReserveTarget(Download) && !AskTarget(Download)))
    {
        Cancel(Download);
        return;
    }
    Name = PathFindFileNameW(Download->Target);
    StringCchCopyW(Download->Name, ARRAYSIZE(Download->Name), Name);
    First = 0;
    Show();
    Finish(Download);
}

void
DownloadArrived(DOWNLOAD *Download)
{
    Download->Arrived = TRUE;
    if (Download->Thread)
        CloseHandle(Download->Thread);
    Download->Thread = NULL;
    Finish(Download);
}

static void
Remove(int Row)
{
    DOWNLOAD **Link = &List, *Download;

    while (*Link && Row-- > 0)
        Link = &(*Link)->Next;
    Download = *Link;
    if (!Download || !Download->Arrived)
        return;
    *Link = Download->Next;
    if (Download->Icon)
        DestroyIcon(Download->Icon);
    free(Download);
    Selected = min(Selected, Count() - 1);
    HotRow = -1;
    HotPart = PartNone;
    DownloadsPlace();
    Refresh();
}

static void
Open(DOWNLOAD *Download)
{
    if (Download->State != DownloadDone)
        return;
    Hide();
    ShellExecuteW(MainWindow, NULL, Download->Target, NULL, NULL, SW_SHOWNORMAL);
}

static void
ShowInFolder(DOWNLOAD *Download)
{
    WCHAR Folder[MAX_PATH];
    LPITEMIDLIST Item;
    HRESULT Result = E_FAIL;

    if (Download->State != DownloadDone)
        return;
    Hide();
    StringCchCopyW(Folder, ARRAYSIZE(Folder), Download->Target);
    PathRemoveFileSpecW(Folder);
    Item = ILCreateFromPathW(Download->Target);
    if (Item)
    {
        LPITEMIDLIST Parent = ILClone(Item);

        if (Parent)
        {
            LPCITEMIDLIST Child = ILFindLastID(Item);

            ILRemoveLastID(Parent);
            Result = SHOpenFolderAndSelectItems(Parent, 1, &Child, 0);
            ILFree(Parent);
        }
        ILFree(Item);
    }
    if (FAILED(Result))
        ShellExecuteW(MainWindow, NULL, Folder, NULL, NULL, SW_SHOWNORMAL);
}

static void
RowRect(int Row, RECT *Rect)
{
    GetClientRect(Panel, Rect);
    Rect->top = Scale(DL_HEADER) + (Row - First) * Scale(DL_ROW);
    Rect->bottom = Rect->top + Scale(DL_ROW);
}

static void
PartRect(int Row, DL_PART_ID Part, RECT *Rect)
{
    int Size = Scale(DL_PART), Right;

    RowRect(Row, Rect);
    if (Part == PartRow)
        return;
    Right = Rect->right - Scale(10) - (Part == PartFolder ? Size + Scale(2) : 0);
    SetRect(Rect, Right - Size, (Rect->top + Rect->bottom - Size) / 2, Right, (Rect->top + Rect->bottom + Size) / 2);
}

static DL_PART_ID
Hit(int X, int Y, int *Row)
{
    POINT Point = { X, Y };
    RECT Rect;

    for (*Row = First; *Row < First + Shown(); (*Row)++)
    {
        RowRect(*Row, &Rect);
        if (!PtInRect(&Rect, Point))
            continue;
        PartRect(*Row, PartClose, &Rect);
        if (PtInRect(&Rect, Point))
            return PartClose;
        PartRect(*Row, PartFolder, &Rect);
        if (At(*Row)->State == DownloadDone && PtInRect(&Rect, Point))
            return PartFolder;
        return PartRow;
    }
    *Row = -1;
    return PartNone;
}

static void
Detail(const DOWNLOAD *Download, PWSTR Text, int Size)
{
    static const UINT Ids[] = { IDS_RECEIVED, IDS_DOWNLOAD_DONE, IDS_DOWNLOAD_FAILED, IDS_DOWNLOAD_CANCELLED };
    WCHAR Format[128], Read[32], Total[32];

    StrFormatByteSizeW(Download->Received, Read, ARRAYSIZE(Read));
    if (Download->State == DownloadRunning && BrowserDownloadPercent((ULONG64)Download->Received, Download->Total) >= 0)
    {
        StrFormatByteSizeW((LONGLONG)Download->Total, Total, ARRAYSIZE(Total));
        LoadText(IDS_RECEIVED_OF, Format, ARRAYSIZE(Format));
        StringCchPrintfW(Text, Size, Format, Read, Total);
        return;
    }
    LoadText(Ids[Download->State], Format, ARRAYSIZE(Format));
    if (Download->State == DownloadRunning || Download->State == DownloadDone)
        StringCchPrintfW(Text, Size, Format, Read);
    else
        StringCchCopyW(Text, Size, Format);
}

static void
Fill(HDC Dc, const RECT *Rect, COLORREF Color)
{
    SetDCBrushColor(Dc, Color);
    FillRect(Dc, Rect, GetStockObject(DC_BRUSH));
}

static void
DrawPart(HDC Dc, int Row, DL_PART_ID Part, HICON Icon)
{
    int Size = Scale(16);
    RECT Rect;

    PartRect(Row, Part, &Rect);
    if (HotRow == Row && HotPart == Part)
        Fill(Dc, &Rect, DL_COLOR_LINE);
    if (Icon)
    {
        DrawIconEx(Dc, (Rect.left + Rect.right - Size) / 2, (Rect.top + Rect.bottom - Size) / 2, Icon, Size, Size, 0,
                   NULL, DI_NORMAL);
    }
}

static void
DrawRow(HDC Dc, int Row, const DOWNLOAD *Download)
{
    int Size = Scale(32), Line = Scale(20), Percent;
    BOOL Running = Download->State == DownloadRunning;
    WCHAR Text[256];
    RECT Rect, Part;

    RowRect(Row, &Rect);
    if (Row == HotRow || Row == Selected)
        Fill(Dc, &Rect, DL_COLOR_HOT);
    if (Download->Icon)
        DrawIconEx(Dc, Scale(14), (Rect.top + Rect.bottom - Size) / 2, Download->Icon, Size, Size, 0, NULL, DI_NORMAL);
    SetRect(&Part, Scale(58), Rect.top + Scale(Running ? 9 : 14), 0, 0);
    Part.right = Rect.right - Scale(18) - Scale(DL_PART) * (Download->State == DownloadDone ? 2 : 1);
    Part.bottom = Part.top + Line;
    SetTextColor(Dc, DL_COLOR_TEXT);
    DrawTextW(Dc, Download->Name, -1, &Part, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    OffsetRect(&Part, 0, Line);
    Detail(Download, Text, ARRAYSIZE(Text));
    SetTextColor(Dc, DL_COLOR_DETAIL);
    DrawTextW(Dc, Text, -1, &Part, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (Running)
    {
        Part.top = Part.bottom + Scale(4);
        Part.bottom = Part.top + Scale(4);
        Fill(Dc, &Part, DL_COLOR_LINE);
        Percent = BrowserDownloadPercent((ULONG64)Download->Received, Download->Total);
        if (Percent < 0)
        {
            int Width = (Part.right - Part.left) / 4, Span = Part.right - Part.left - Width;
            Part.left += (int)(GetTickCount64() / 8 % max(Span, 1));
            Part.right = Part.left + Width;
        }
        else
        {
            Part.right = Part.left + MulDiv(Part.right - Part.left, Percent, 100);
        }
        Fill(Dc, &Part, DL_COLOR_BAR);
    }
    if (Download->State == DownloadDone)
        DrawPart(Dc, Row, PartFolder, FolderIcon);
    DrawPart(Dc, Row, PartClose, CloseIcon);
}

static void
Draw(HDC Dc)
{
    WCHAR Text[128];
    RECT Client, Rect;
    HGDIOBJ Old = SelectObject(Dc, Font ? Font : GetStockObject(DEFAULT_GUI_FONT));

    GetClientRect(Panel, &Client);
    Fill(Dc, &Client, RGB(255, 255, 255));
    SetBkMode(Dc, TRANSPARENT);
    SetRect(&Rect, Scale(16), 0, Client.right - Scale(16), Scale(DL_HEADER) - 1);
    LoadText(IDS_DOWNLOADS, Text, ARRAYSIZE(Text));
    SetTextColor(Dc, DL_COLOR_TEXT);
    DrawTextW(Dc, Text, -1, &Rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SetRect(&Rect, 0, Scale(DL_HEADER) - 1, Client.right, Scale(DL_HEADER));
    Fill(Dc, &Rect, DL_COLOR_LINE);
    if (!List)
    {
        SetRect(&Rect, Scale(16), Scale(DL_HEADER), Client.right - Scale(16), Client.bottom);
        LoadText(IDS_NO_DOWNLOADS, Text, ARRAYSIZE(Text));
        SetTextColor(Dc, DL_COLOR_DETAIL);
        DrawTextW(Dc, Text, -1, &Rect, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }
    for (int Row = First; Row < First + Shown(); Row++)
        DrawRow(Dc, Row, At(Row));
    SetDCBrushColor(Dc, DL_COLOR_BORDER);
    FrameRect(Dc, &Client, GetStockObject(DC_BRUSH));
    SelectObject(Dc, Old);
}

static void
Press(int Row, DL_PART_ID Part)
{
    DOWNLOAD *Download = At(Row);

    if (Row < 0 || !Download || !IsWindowEnabled(MainWindow))
        return;
    if (Part == PartClose && Download->State == DownloadRunning)
        Cancel(Download);
    else if (Part == PartClose)
        Remove(Row);
    else if (Part == PartFolder)
        ShowInFolder(Download);
    else if (Part == PartRow)
        Open(Download);
}

static void
TipText(NMTTDISPINFOW *Info)
{
    DOWNLOAD *Download = HotRow >= 0 ? At(HotRow) : NULL;

    Info->szText[0] = 0;
    if (!Download)
        return;
    if (HotPart == PartFolder)
        LoadText(IDS_SHOW_IN_FOLDER, Info->szText, ARRAYSIZE(Info->szText));
    else if (HotPart == PartClose)
        LoadText(Download->State == DownloadRunning ? IDS_CANCEL_DOWNLOAD : IDS_REMOVE_DOWNLOAD, Info->szText,
                 ARRAYSIZE(Info->szText));
    else if (HotPart == PartRow && Download->State == DownloadDone)
        LoadText(IDS_OPEN_DOWNLOAD, Info->szText, ARRAYSIZE(Info->szText));
}

static LRESULT CALLBACK
PanelProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;

        case WM_ERASEBKGND:
            return TRUE;

        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            RECT Client;
            HDC Dc = BeginPaint(Hwnd, &Paint), Memory;
            HBITMAP Bitmap;

            GetClientRect(Hwnd, &Client);
            Memory = CreateCompatibleDC(Dc);
            Bitmap = Memory ? CreateCompatibleBitmap(Dc, Client.right, Client.bottom) : NULL;
            if (Bitmap)
            {
                HGDIOBJ Old = SelectObject(Memory, Bitmap);
                Draw(Memory);
                BitBlt(Dc, 0, 0, Client.right, Client.bottom, Memory, 0, 0, SRCCOPY);
                SelectObject(Memory, Old);
                DeleteObject(Bitmap);
            }
            if (Memory)
                DeleteDC(Memory);
            EndPaint(Hwnd, &Paint);
            return 0;
        }

        case WM_TIMER:
            Refresh();
            return 0;

        case WM_MOUSEMOVE:
        {
            int Row;
            DL_PART_ID Part = Hit(GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam), &Row);

            if (!Tracking)
            {
                TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Hwnd, 0 };
                Tracking = TrackMouseEvent(&Track);
            }
            if (Row != HotRow || Part != HotPart)
            {
                HotRow = Row;
                HotPart = Part;
                if (Tip)
                    SendMessageW(Tip, TTM_POP, 0, 0);
                InvalidateRect(Hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            Tracking = FALSE;
            HotRow = -1;
            HotPart = PartNone;
            InvalidateRect(Hwnd, NULL, FALSE);
            return 0;

        case WM_LBUTTONUP:
        {
            int Row;
            DL_PART_ID Part = Hit(GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam), &Row);

            Press(Row, Part);
            return 0;
        }

        case WM_MOUSEWHEEL:
            First = max(min(First - GET_WHEEL_DELTA_WPARAM(WParam) / WHEEL_DELTA, Count() - Shown()), 0);
            InvalidateRect(Hwnd, NULL, FALSE);
            return 0;

        case WM_NOTIFY:
            if (((NMHDR *)LParam)->code == TTN_GETDISPINFOW)
                TipText((NMTTDISPINFOW *)LParam);
            return 0;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

static void
Select(int Row)
{
    Selected = max(min(Row, Count() - 1), 0);
    if (Selected < First)
        First = Selected;
    else if (Selected >= First + DL_ROWS)
        First = Selected - DL_ROWS + 1;
    InvalidateRect(Panel, NULL, FALSE);
}

/* The panel never takes the focus, so it sees the keys and the clicks elsewhere before they are sent on */
BOOL
DownloadsFilter(const MSG *Message)
{
    if (!Panel || !IsWindowVisible(Panel))
        return FALSE;
    if ((Message->message == WM_LBUTTONDOWN || Message->message == WM_RBUTTONDOWN ||
         Message->message == WM_NCLBUTTONDOWN) && Message->hwnd != Panel && Message->hwnd != Button)
    {
        Hide();
        return FALSE;
    }
    if (Message->message != WM_KEYDOWN || (!Keys && Message->wParam != VK_ESCAPE))
        return FALSE;
    switch (Message->wParam)
    {
        case VK_ESCAPE: Hide(); return TRUE;
        case VK_DOWN: Select(Selected + 1); return TRUE;
        case VK_UP: Select(Selected - 1); return TRUE;
        case VK_RETURN:
            if (Selected < 0)
                return FALSE;
            Press(Selected, PartRow);
            return TRUE;
        case VK_DELETE:
            if (Selected < 0)
                return FALSE;
            Press(Selected, PartClose);
            return TRUE;
    }
    return FALSE;
}

BOOL
DownloadsStartup(HINSTANCE Module, HWND Main, HWND ToolButton, HFONT UiFont, int ScreenDpi)
{
    WNDCLASSEXW Class = { sizeof(Class) };
    TTTOOLINFOW Tool = { sizeof(Tool) };

    Instance = Module;
    MainWindow = Main;
    Button = ToolButton;
    Font = UiFont;
    Dpi = ScreenDpi;
    InitializeCriticalSection(&Lock);
    ComReady = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    Class.style = CS_DROPSHADOW;
    Class.lpfnWndProc = PanelProc;
    Class.hInstance = Module;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = DL_CLASS_NAME;
    if (!RegisterClassExW(&Class))
        return FALSE;
    Panel = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, DL_CLASS_NAME, NULL, WS_POPUP, 0, 0, 0, 0,
                            Main, NULL, Module, NULL);
    if (!Panel)
        return FALSE;
    FolderIcon = GlyphCreate(L"folder_open_16_regular", Scale(16), DL_COLOR_TEXT);
    CloseIcon = GlyphCreate(L"dismiss_16_regular", Scale(16), DL_COLOR_TEXT);
    Tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0,
                          Panel, NULL, Module, NULL);
    if (Tip)
    {
        Tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        Tool.hwnd = Panel;
        Tool.uId = (UINT_PTR)Panel;
        Tool.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(Tip, TTM_ADDTOOLW, 0, (LPARAM)&Tool);
    }
    return TRUE;
}

/* Stops what still runs and waits for the threads, so that no half of a file is left behind */
void
DownloadsShutdown(void)
{
    for (DOWNLOAD *Download = List; Download; Download = Download->Next)
        Cancel(Download);
    for (DOWNLOAD *Download = List; Download; Download = Download->Next)
    {
        if (!Download->Thread || WaitForSingleObject(Download->Thread, 5000) == WAIT_OBJECT_0)
            Discard(Download);
    }
    if (ComReady)
        CoUninitialize();
}
