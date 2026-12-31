/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS Display Control Panel
 * PURPOSE:         Settings property page
 * PROGRAMMERS:     Trevor McCort (lycan359@gmail.com)
 *                  Hervé Poussineau (hpoussin@reactos.org)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include "desk.h"

#define CONFIRM_TIMER   1
#define CONFIRM_SECONDS 15

#define IDS_COLOR_BASE  2900

typedef struct _SPECTRUM
{
    HBITMAP Bitmap;
    INT Width;
    INT Height;
} SPECTRUM, *PSPECTRUM;

typedef struct _SETTINGS_PAGE
{
    PDISPLAY_DEVICE_ENTRY Devices;
    PDISPLAY_DEVICE_ENTRY Device;
    SPECTRUM Spectrum[NUM_SPECTRUM_BITMAPS];
} SETTINGS_PAGE, *PSETTINGS_PAGE;

typedef struct _CONFIRMATION
{
    WCHAR Format[256];
    INT SecondsLeft;
} CONFIRMATION, *PCONFIRMATION;

static VOID
CopyMode(_Out_ PSETTINGS_ENTRY Entry, _In_ const DEVMODEW *Mode)
{
    Entry->dmBitsPerPel = Mode->dmBitsPerPel;
    Entry->dmPelsWidth = Mode->dmPelsWidth;
    Entry->dmPelsHeight = Mode->dmPelsHeight;
    Entry->dmDisplayFrequency = Mode->dmDisplayFrequency;
}

static BOOL
SameResolution(_In_ const SETTINGS_ENTRY *First, _In_ const SETTINGS_ENTRY *Second)
{
    return First->dmPelsWidth == Second->dmPelsWidth && First->dmPelsHeight == Second->dmPelsHeight;
}

static BOOL
SamePicture(_In_ const SETTINGS_ENTRY *First, _In_ const SETTINGS_ENTRY *Second)
{
    return SameResolution(First, Second) && First->dmBitsPerPel == Second->dmBitsPerPel;
}

static BOOL
SortsBefore(_In_ const SETTINGS_ENTRY *First, _In_ const SETTINGS_ENTRY *Second)
{
    if (First->dmPelsWidth != Second->dmPelsWidth)
        return First->dmPelsWidth < Second->dmPelsWidth;
    if (First->dmPelsHeight != Second->dmPelsHeight)
        return First->dmPelsHeight < Second->dmPelsHeight;
    return First->dmBitsPerPel < Second->dmBitsPerPel;
}

static BOOL
IsOfferedMode(_In_ const SETTINGS_ENTRY *Mode, _In_ const SETTINGS_ENTRY *Current)
{
    if (Mode->dmPelsWidth < 640 || Mode->dmPelsHeight < 480)
        return FALSE;

    if (Mode->dmDisplayFrequency != Current->dmDisplayFrequency)
        return FALSE;

    switch (Mode->dmBitsPerPel)
    {
        case 4:
        case 8:
        case 16:
        case 24:
        case 32:
            return TRUE;
        default:
            return FALSE;
    }
}

static VOID
InsertMode(_Inout_ PDISPLAY_DEVICE_ENTRY Device, _Inout_ PSETTINGS_ENTRY Entry)
{
    PSETTINGS_ENTRY Before = NULL, Behind = Device->Settings;

    while (Behind != NULL && SortsBefore(Behind, Entry))
    {
        Before = Behind;
        Behind = Behind->Flink;
    }

    Entry->Blink = Before;
    Entry->Flink = Behind;

    if (Before != NULL)
        Before->Flink = Entry;
    else
        Device->Settings = Entry;

    if (Behind != NULL)
        Behind->Blink = Entry;

    Device->SettingsCount++;
}

static BOOL
ReadModes(_Inout_ PDISPLAY_DEVICE_ENTRY Device)
{
    PSETTINGS_ENTRY Entry, First = NULL;
    SETTINGS_ENTRY Mode = { 0 };
    DEVMODEW DevMode;
    DWORD Index;

    ZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = (WORD)sizeof(DevMode);
    if (!EnumDisplaySettingsExW(Device->DeviceName, ENUM_CURRENT_SETTINGS, &DevMode, 0))
        return FALSE;

    CopyMode(&Device->InitialSettings, &DevMode);

    for (Index = 0; ; Index++)
    {
        DevMode.dmDriverExtra = 0;
        if (!EnumDisplaySettingsExW(Device->DeviceName, Index, &DevMode, 0))
            break;

        CopyMode(&Mode, &DevMode);
        if (!IsOfferedMode(&Mode, &Device->InitialSettings))
            continue;

        Entry = HeapAlloc(GetProcessHeap(), 0, sizeof(*Entry));
        if (Entry == NULL)
            return FALSE;

        *Entry = Mode;
        InsertMode(Device, Entry);

        if (First == NULL)
            First = Entry;
        if (SamePicture(Entry, &Device->InitialSettings))
            Device->CurrentSettings = Entry;
    }

    if (Device->CurrentSettings == NULL)
        Device->CurrentSettings = First;

    return Device->CurrentSettings != NULL;
}

static BOOL
ReadResolutions(_Inout_ PDISPLAY_DEVICE_ENTRY Device)
{
    PSETTINGS_ENTRY Entry;
    DWORD Count = 0;

    Device->Resolutions = HeapAlloc(GetProcessHeap(), 0, Device->SettingsCount * sizeof(*Device->Resolutions));
    if (Device->Resolutions == NULL)
        return FALSE;

    for (Entry = Device->Settings; Entry != NULL; Entry = Entry->Flink)
    {
        if (Entry->Blink != NULL && SameResolution(Entry, Entry->Blink))
            continue;

        Device->Resolutions[Count].dmPelsWidth = Entry->dmPelsWidth;
        Device->Resolutions[Count].dmPelsHeight = Entry->dmPelsHeight;
        Count++;
    }

    Device->ResolutionsCount = Count;
    return TRUE;
}

static PWSTR
CopyText(_In_ PCWSTR Text)
{
    SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    PWSTR Copy = HeapAlloc(GetProcessHeap(), 0, Size);

    if (Copy != NULL)
        memcpy(Copy, Text, Size);

    return Copy;
}

static VOID
FreeDevice(_In_ PDISPLAY_DEVICE_ENTRY Device)
{
    PSETTINGS_ENTRY Entry, Next;

    for (Entry = Device->Settings; Entry != NULL; Entry = Next)
    {
        Next = Entry->Flink;
        HeapFree(GetProcessHeap(), 0, Entry);
    }

    HeapFree(GetProcessHeap(), 0, Device->Resolutions);
    HeapFree(GetProcessHeap(), 0, Device->DeviceDescription);
    HeapFree(GetProcessHeap(), 0, Device->DeviceName);
    HeapFree(GetProcessHeap(), 0, Device->DeviceKey);
    HeapFree(GetProcessHeap(), 0, Device->DeviceID);
    HeapFree(GetProcessHeap(), 0, Device);
}

static PDISPLAY_DEVICE_ENTRY
CreateDevice(_In_ const DISPLAY_DEVICEW *Info)
{
    PDISPLAY_DEVICE_ENTRY Device;

    Device = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Device));
    if (Device == NULL)
        return NULL;

    Device->DeviceStateFlags = Info->StateFlags;
    Device->DeviceDescription = CopyText(Info->DeviceString);
    Device->DeviceName = CopyText(Info->DeviceName);
    Device->DeviceKey = CopyText(Info->DeviceKey);
    Device->DeviceID = CopyText(Info->DeviceID);

    if (Device->DeviceDescription != NULL && Device->DeviceName != NULL &&
        Device->DeviceKey != NULL && Device->DeviceID != NULL &&
        ReadModes(Device) && ReadResolutions(Device))
    {
        return Device;
    }

    FreeDevice(Device);
    return NULL;
}

static DWORD
CreateDevices(_Inout_ PSETTINGS_PAGE Page)
{
    PDISPLAY_DEVICE_ENTRY Device;
    DISPLAY_DEVICEW Info;
    DWORD Index, Count = 0;

    Info.cb = sizeof(Info);
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Info, EDD_GET_DEVICE_INTERFACE_NAME); Index++)
    {
        if (!(Info.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;

        Device = CreateDevice(&Info);
        if (Device == NULL)
            continue;

        Device->Flink = Page->Devices;
        Page->Devices = Device;
        Count++;
    }

    return Count;
}

static VOID
ShowMode(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ BOOL MoveSlider)
{
    PDISPLAY_DEVICE_ENTRY Device = Page->Device;
    PSETTINGS_ENTRY Mode = Device->CurrentSettings;
    HWND Monitors = GetDlgItem(Dialog, IDC_SETTINGS_MONSEL);
    WCHAR Format[64], Text[64];
    MONSL_MONINFO Monitor;
    DWORD Position;
    INT Index;

    if (LoadStringW(hApplet, IDS_PIXEL, Format, _countof(Format)) &&
        SUCCEEDED(StringCchPrintfW(Text, _countof(Text), Format, Mode->dmPelsWidth, Mode->dmPelsHeight)))
    {
        SendDlgItemMessageW(Dialog, IDC_SETTINGS_RESOLUTION_TEXT, WM_SETTEXT, 0, (LPARAM)Text);
    }

    for (Position = 0; MoveSlider && Position < Device->ResolutionsCount; Position++)
    {
        if (Device->Resolutions[Position].dmPelsWidth == Mode->dmPelsWidth &&
            Device->Resolutions[Position].dmPelsHeight == Mode->dmPelsHeight)
        {
            SendDlgItemMessageW(Dialog, IDC_SETTINGS_RESOLUTION, TBM_SETPOS, TRUE, Position);
            break;
        }
    }

    if (LoadStringW(hApplet, IDS_COLOR_BASE + Mode->dmBitsPerPel, Text, _countof(Text)))
        SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)Text);

    Index = (INT)SendMessageW(Monitors, MSLM_GETCURSEL, 0, 0);
    if (Index >= 0 && SendMessageW(Monitors, MSLM_GETMONITORINFO, Index, (LPARAM)&Monitor))
    {
        Monitor.Size.cx = Mode->dmPelsWidth;
        Monitor.Size.cy = Mode->dmPelsHeight;
        SendMessageW(Monitors, MSLM_SETMONITORINFO, Index, (LPARAM)&Monitor);
    }
}

static VOID
SelectMode(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ PSETTINGS_ENTRY Mode, _In_ BOOL MoveSlider)
{
    Page->Device->CurrentSettings = Mode;
    ShowMode(Dialog, Page, MoveSlider);
}

static VOID
SelectDevice(_In_ HWND Dialog, _Inout_ PSETTINGS_PAGE Page, _In_ PDISPLAY_DEVICE_ENTRY Device)
{
    PSETTINGS_ENTRY Entry;
    WCHAR Text[64];
    LRESULT Item;

    Page->Device = Device;

    SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_RESETCONTENT, 0, 0);
    for (Entry = Device->Settings; Entry != NULL; Entry = Entry->Flink)
    {
        if (!LoadStringW(hApplet, IDS_COLOR_BASE + Entry->dmBitsPerPel, Text, _countof(Text)))
            continue;

        if (SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)Text) != CB_ERR)
            continue;

        Item = SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_ADDSTRING, 0, (LPARAM)Text);
        if (Item >= 0)
            SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_SETITEMDATA, Item, Entry->dmBitsPerPel);
    }

    SendDlgItemMessageW(Dialog, IDC_SETTINGS_DEVICE, WM_SETTEXT, 0, (LPARAM)Device->DeviceDescription);
    SendDlgItemMessageW(Dialog, IDC_SETTINGS_RESOLUTION, TBM_CLEARTICS, TRUE, 0);
    SendDlgItemMessageW(Dialog, IDC_SETTINGS_RESOLUTION, TBM_SETRANGE, TRUE,
                        MAKELONG(0, Device->ResolutionsCount - 1));

    ShowMode(Dialog, Page, TRUE);
}

static VOID
ShowMonitors(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ DWORD Count)
{
    PDISPLAY_DEVICE_ENTRY Device;
    PMONSL_MONINFO Monitors;
    DWORD Index = 0;

    Monitors = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Count * sizeof(*Monitors));
    if (Monitors == NULL)
        return;

    for (Device = Page->Devices; Device != NULL && Index < Count; Device = Device->Flink)
    {
        /* FIXME: The monitors are drawn side by side, not where they are on the desktop */
        Monitors[Index].Position.x = 1280 * Index;
        Monitors[Index].Size.cx = Device->CurrentSettings->dmPelsWidth;
        Monitors[Index].Size.cy = Device->CurrentSettings->dmPelsHeight;
        Index++;
    }

    SendDlgItemMessageW(Dialog, IDC_SETTINGS_MONSEL, MSLM_SETMONITORSINFO, Index, (LPARAM)Monitors);
    HeapFree(GetProcessHeap(), 0, Monitors);
}

static VOID
LoadSpectrum(_Inout_ PSETTINGS_PAGE Page)
{
    PSPECTRUM Spectrum;
    BITMAP Info;
    INT Index;

    for (Index = 0; Index < NUM_SPECTRUM_BITMAPS; Index++)
    {
        Spectrum = &Page->Spectrum[Index];
        Spectrum->Bitmap = LoadImageW(hApplet, MAKEINTRESOURCEW(IDB_SPECTRUM_4 + Index),
                                      IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR);
        if (Spectrum->Bitmap != NULL && GetObjectW(Spectrum->Bitmap, sizeof(Info), &Info) != 0)
        {
            Spectrum->Width = Info.bmWidth;
            Spectrum->Height = Info.bmHeight;
        }
    }
}

static VOID
DisablePage(_In_ HWND Dialog)
{
    EnableWindow(GetDlgItem(Dialog, IDC_SETTINGS_BPP), FALSE);
    EnableWindow(GetDlgItem(Dialog, IDC_SETTINGS_RESOLUTION), FALSE);
    EnableWindow(GetDlgItem(Dialog, IDC_SETTINGS_RESOLUTION_TEXT), FALSE);
    EnableWindow(GetDlgItem(Dialog, IDC_SETTINGS_ADVANCED), FALSE);
    ShowWindow(GetDlgItem(Dialog, IDC_SETTINGS_SPECTRUM), SW_HIDE);
}

static VOID
InitializePage(_In_ HWND Dialog)
{
    PSETTINGS_PAGE Page;
    DWORD Count = 0;

    Page = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Page));
    SetWindowLongPtrW(Dialog, DWLP_USER, (LONG_PTR)Page);

    if (Page != NULL)
        Count = CreateDevices(Page);

    if (Count == 0)
    {
        DisablePage(Dialog);
        return;
    }

    SelectDevice(Dialog, Page, Page->Devices);

    if (Count == 1)
    {
        ShowWindow(GetDlgItem(Dialog, IDC_SETTINGS_MONTEXT), SW_HIDE);
        ShowWindow(GetDlgItem(Dialog, IDC_SETTINGS_MONSEL), SW_HIDE);
    }
    else
    {
        ShowWindow(GetDlgItem(Dialog, IDC_RESOLUTION_PREVIEW), SW_HIDE);
    }

    ShowMonitors(Dialog, Page, Count);
    LoadSpectrum(Page);
}

static VOID
DestroyPage(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page)
{
    PDISPLAY_DEVICE_ENTRY Device, Next;
    INT Index;

    SetWindowLongPtrW(Dialog, DWLP_USER, 0);

    for (Device = Page->Devices; Device != NULL; Device = Next)
    {
        Next = Device->Flink;
        FreeDevice(Device);
    }

    for (Index = 0; Index < NUM_SPECTRUM_BITMAPS; Index++)
    {
        if (Page->Spectrum[Index].Bitmap != NULL)
            DeleteObject(Page->Spectrum[Index].Bitmap);
    }

    HeapFree(GetProcessHeap(), 0, Page);
}

static VOID
DrawPreview(_In_ const DRAWITEMSTRUCT *Draw)
{
    RECT Screen = { MONITOR_LEFT, MONITOR_TOP, MONITOR_RIGHT, MONITOR_BOTTOM };
    HGDIOBJ Previous;
    HBRUSH Brush;
    HDC Memory;

    Memory = CreateCompatibleDC(Draw->hDC);
    if (Memory == NULL)
        return;

    Previous = SelectObject(Memory, g_GlobalData.hMonitorBitmap);

    /* TODO: Draw the desktop in its resolution inside the monitor */
    Brush = CreateSolidBrush(g_GlobalData.desktop_color);
    if (Brush != NULL)
    {
        FillRect(Memory, &Screen, Brush);
        DeleteObject(Brush);
    }

    GdiTransparentBlt(Draw->hDC,
                      Draw->rcItem.left,
                      Draw->rcItem.top,
                      Draw->rcItem.right - Draw->rcItem.left + 1,
                      Draw->rcItem.bottom - Draw->rcItem.top + 1,
                      Memory,
                      0,
                      0,
                      g_GlobalData.bmMonWidth,
                      g_GlobalData.bmMonHeight,
                      MONITOR_ALPHA);

    SelectObject(Memory, Previous);
    DeleteDC(Memory);
}

static VOID
DrawSpectrum(_In_ HDC Target, _In_ const RECT *Area, _In_ DWORD BitsPerPel, _In_ PSETTINGS_PAGE Page)
{
    PSPECTRUM Spectrum = &Page->Spectrum[BitsPerPel == 4 ? 0 : (BitsPerPel == 8 ? 1 : 2)];
    HGDIOBJ Previous;
    HDC Memory;

    if (Spectrum->Bitmap == NULL)
        return;

    Memory = CreateCompatibleDC(Target);
    if (Memory == NULL)
        return;

    Previous = SelectObject(Memory, Spectrum->Bitmap);
    if (Previous != NULL)
    {
        StretchBlt(Target,
                   Area->left,
                   Area->top,
                   Area->right - Area->left,
                   Area->bottom - Area->top,
                   Memory,
                   0,
                   0,
                   Spectrum->Width,
                   Spectrum->Height,
                   SRCCOPY);
        SelectObject(Memory, Previous);
    }

    DeleteDC(Memory);
}

static PSETTINGS_ENTRY
FindMode(_In_ PSETTINGS_ENTRY Start, _In_ BOOL Bigger, _In_ const SETTINGS_ENTRY *Wanted)
{
    PSETTINGS_ENTRY Entry;

    for (Entry = Start; Entry != NULL; Entry = Bigger ? Entry->Flink : Entry->Blink)
    {
        if ((Wanted->dmPelsWidth == 0 || SameResolution(Entry, Wanted)) &&
            (Wanted->dmBitsPerPel == 0 || Entry->dmBitsPerPel == Wanted->dmBitsPerPel))
        {
            break;
        }
    }

    return Entry;
}

static VOID
ChangeColorDepth(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page)
{
    PSETTINGS_ENTRY Current = Page->Device->CurrentSettings, Found;
    HWND Control = GetDlgItem(Dialog, IDC_SETTINGS_SPECTRUM);
    SETTINGS_ENTRY Wanted = *Current;
    LRESULT Item;
    RECT Area;
    HDC Dc;

    Item = SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_GETCURSEL, 0, 0);
    if (Item == CB_ERR)
        return;

    Wanted.dmBitsPerPel = (DWORD)SendDlgItemMessageW(Dialog, IDC_SETTINGS_BPP, CB_GETITEMDATA, Item, 0);

    Dc = GetDC(Control);
    if (Dc != NULL)
    {
        GetClientRect(Control, &Area);
        DrawSpectrum(Dc, &Area, Wanted.dmBitsPerPel, Page);
        ReleaseDC(Control, Dc);
    }

    if (Wanted.dmBitsPerPel == Current->dmBitsPerPel)
        return;

    PropSheet_Changed(GetParent(Dialog), Dialog);

    Found = FindMode(Current, FALSE, &Wanted);
    if (Found == NULL)
        Found = FindMode(Current, TRUE, &Wanted);

    Wanted.dmPelsWidth = 0;
    if (Found == NULL)
        Found = FindMode(Current, FALSE, &Wanted);
    if (Found == NULL)
        Found = FindMode(Current, TRUE, &Wanted);

    if (Found != NULL)
        SelectMode(Dialog, Page, Found, TRUE);
}

static VOID
ChangeResolution(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ DWORD Position, _In_ BOOL MoveSlider)
{
    PDISPLAY_DEVICE_ENTRY Device = Page->Device;
    PSETTINGS_ENTRY Current = Device->CurrentSettings, Found;
    SETTINGS_ENTRY Wanted = *Current;

    if (Position >= Device->ResolutionsCount)
        return;

    Wanted.dmPelsWidth = Device->Resolutions[Position].dmPelsWidth;
    Wanted.dmPelsHeight = Device->Resolutions[Position].dmPelsHeight;
    if (SameResolution(&Wanted, Current))
        return;

    PropSheet_Changed(GetParent(Dialog), Dialog);
    InvalidateRect(GetDlgItem(Dialog, IDC_RESOLUTION_PREVIEW), NULL, TRUE);

    Found = FindMode(Current, FALSE, &Wanted);
    if (Found == NULL)
        Found = FindMode(Current, TRUE, &Wanted);

    Wanted.dmBitsPerPel = 0;
    if (Found == NULL)
        Found = FindMode(Current, TRUE, &Wanted);
    if (Found == NULL)
        Found = FindMode(Current, FALSE, &Wanted);

    if (Found != NULL)
        SelectMode(Dialog, Page, Found, MoveSlider);
}

static PSETTINGS_ENTRY
FindNearestMode(_In_ PDISPLAY_DEVICE_ENTRY Device)
{
    const SETTINGS_ENTRY *Wanted = &Device->InitialSettings;
    PSETTINGS_ENTRY Entry, Nearest = Device->CurrentSettings;
    LONGLONG Distance, Smallest = MAXLONGLONG;

    for (Entry = Device->Settings; Entry != NULL; Entry = Entry->Flink)
    {
        Distance = labs((LONG)Entry->dmPelsWidth - (LONG)Wanted->dmPelsWidth);
        Distance += labs((LONG)Entry->dmPelsHeight - (LONG)Wanted->dmPelsHeight);
        Distance += (LONGLONG)labs((LONG)Entry->dmBitsPerPel - (LONG)Wanted->dmBitsPerPel) << 20;
        if (Distance < Smallest)
        {
            Smallest = Distance;
            Nearest = Entry;
        }
    }

    return Nearest;
}

UINT CALLBACK
SettingsPageCallbackProc(HWND hwnd, UINT uMsg, LPPROPSHEETPAGE ppsp)
{
    HINSTANCE Module = hApplet;

    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(ppsp);

    /* The control lives as long as the page */
    if (uMsg == PSPCB_CREATE)
        return RegisterMonitorSelectionControl(Module);

    if (uMsg == PSPCB_RELEASE)
        UnregisterMonitorSelectionControl(Module);

    return 0;
}

static VOID
ShowSecondsLeft(_In_ HWND Dialog, _In_ PCONFIRMATION Confirmation)
{
    WCHAR Text[256];

    if (SUCCEEDED(StringCchPrintfW(Text, _countof(Text), Confirmation->Format, Confirmation->SecondsLeft)))
        SetDlgItemTextW(Dialog, IDC_TIMEOUTTEXT, Text);
}

static INT_PTR CALLBACK
ConfirmDialogProc(HWND Dialog, UINT Message, WPARAM First, LPARAM Second)
{
    PCONFIRMATION Confirmation = (PCONFIRMATION)GetWindowLongPtrW(Dialog, DWLP_USER);

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, Second);
            ShowSecondsLeft(Dialog, (PCONFIRMATION)Second);
            SetTimer(Dialog, CONFIRM_TIMER, 1000, NULL);
            break;

        case WM_TIMER:
            Confirmation->SecondsLeft--;
            ShowSecondsLeft(Dialog, Confirmation);
            if (Confirmation->SecondsLeft == 0)
            {
                KillTimer(Dialog, CONFIRM_TIMER);
                EndDialog(Dialog, IDNO);
            }
            break;

        case WM_COMMAND:
            KillTimer(Dialog, CONFIRM_TIMER);
            EndDialog(Dialog, LOWORD(First));
            break;

        default:
            break;
    }

    return FALSE;
}

static BOOL
ConfirmMode(_In_ HWND Parent)
{
    CONFIRMATION Confirmation = { .SecondsLeft = CONFIRM_SECONDS };

    LoadStringW(hApplet, IDS_TIMEOUTTEXT, Confirmation.Format, _countof(Confirmation.Format));

    return DialogBoxParamW(hApplet, MAKEINTRESOURCEW(IDD_CONFIRMSETTINGS), Parent,
                           ConfirmDialogProc, (LPARAM)&Confirmation) == IDYES;
}

static LONG
SetMode(_In_ HWND Parent, _In_ PCWSTR DeviceName, _In_ const SETTINGS_ENTRY *Mode)
{
    WCHAR Title[256] = L"", Text[1024] = L"";
    DEVMODEW DevMode;
    BOOL Restart;
    LONG Result;

    ZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = (WORD)sizeof(DevMode);
    DevMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    DevMode.dmPelsWidth = Mode->dmPelsWidth;
    DevMode.dmPelsHeight = Mode->dmPelsHeight;
    DevMode.dmBitsPerPel = Mode->dmBitsPerPel;
    DevMode.dmDisplayFrequency = Mode->dmDisplayFrequency;

    Result = ChangeDisplaySettingsExW(DeviceName, &DevMode, NULL, CDS_UPDATEREGISTRY, NULL);
    if (Result == DISP_CHANGE_SUCCESSFUL)
        return Result;

    Restart = (Result == DISP_CHANGE_RESTART);
    LoadStringW(hApplet, IDS_DISPLAY_SETTINGS, Title, _countof(Title));
    LoadStringW(hApplet, Restart ? IDS_APPLY_NEEDS_RESTART : IDS_APPLY_FAILED, Text, _countof(Text));
    MessageBoxW(Parent, Text, Title, MB_OK | (Restart ? MB_ICONINFORMATION : MB_ICONSTOP));

    return Result;
}

BOOL
SwitchDisplayMode(HWND hwndDlg, PWSTR DeviceName, PSETTINGS_ENTRY seInit, PSETTINGS_ENTRY seNew, OUT PLONG rc)
{
    *rc = SetMode(hwndDlg, DeviceName, seNew);
    if (*rc != DISP_CHANGE_SUCCESSFUL)
        return FALSE;

    if (ConfirmMode(hwndDlg))
        return TRUE;

    *rc = SetMode(hwndDlg, DeviceName, seInit);
    return FALSE;
}

static VOID
ApplyMode(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page)
{
    PDISPLAY_DEVICE_ENTRY Device = Page->Device;
    LONG Result;
    BOOL Kept;

    if (SamePicture(Device->CurrentSettings, &Device->InitialSettings))
        return;

    Kept = SwitchDisplayMode(Dialog, Device->DeviceName, &Device->InitialSettings, Device->CurrentSettings, &Result);
    if (Result != DISP_CHANGE_SUCCESSFUL)
        return;

    if (Kept)
        Device->InitialSettings = *Device->CurrentSettings;
    else
        SelectMode(Dialog, Page, FindNearestMode(Device), TRUE);
}

static VOID
ShowAdvancedSettings(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page)
{
    PDISPLAY_DEVICE_ENTRY Device = Page->Device;
    DEVMODEW DevMode;

    if (!DisplayAdvancedSettings(Dialog, Device))
        return;

    ZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = (WORD)sizeof(DevMode);
    if (!EnumDisplaySettingsExW(Device->DeviceName, ENUM_CURRENT_SETTINGS, &DevMode, 0))
        return;

    CopyMode(&Device->InitialSettings, &DevMode);
    SelectMode(Dialog, Page, FindNearestMode(Device), TRUE);
}

static VOID
ChangeMonitor(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ INT Index)
{
    PDISPLAY_DEVICE_ENTRY Device = Page->Devices;

    if (Index < 0)
        return;

    while (Device != NULL && Index-- > 0)
        Device = Device->Flink;

    if (Device != NULL)
        SelectDevice(Dialog, Page, Device);
}

static VOID
ShowMonitorMenu(_In_ HWND Dialog, _In_ HWND Monitors, _In_ LPARAM Location)
{
    static const UINT Items[] = { ID_MENU_ATTACHED, ID_MENU_PRIMARY, ID_MENU_IDENTIFY, ID_MENU_PROPERTIES };
    POINT Point = { (SHORT)LOWORD(Location), (SHORT)HIWORD(Location) }, Client;
    RECT Monitor;
    HMENU Menu;
    INT Index;

    if (Point.x == -1 && Point.y == -1)
    {
        Point.x = Point.y = 0;
        Index = (INT)SendMessageW(Monitors, MSLM_GETCURSEL, 0, 0);
        if (Index >= 0 && (INT)SendMessageW(Monitors, MSLM_GETMONITORRECT, Index, (LPARAM)&Monitor) > 0)
        {
            Point.x = (Monitor.left + Monitor.right) / 2;
            Point.y = (Monitor.top + Monitor.bottom) / 2;
        }
        MapWindowPoints(Monitors, NULL, &Point, 1);
    }
    else
    {
        Client = Point;
        MapWindowPoints(NULL, Monitors, &Client, 1);
        Index = (INT)SendMessageW(Monitors, MSLM_HITTEST, (WPARAM)&Client, 0);
    }

    if (Index < 0)
        return;

    Menu = LoadPopupMenu(hApplet, MAKEINTRESOURCEW(IDM_MONITOR_MENU));
    if (Menu == NULL)
        return;

    /* TODO: Attach, make primary, identify and show the properties of a monitor */
    for (Index = 0; Index < (INT)_countof(Items); Index++)
        EnableMenuItem(Menu, Items[Index], MF_BYCOMMAND | MF_DISABLED | MF_GRAYED);

    TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, Point.x, Point.y, 0, Dialog, NULL);
    DestroyMenu(Menu);
}

static VOID
OnDrawItem(_In_ PSETTINGS_PAGE Page, _In_ const DRAWITEMSTRUCT *Draw)
{
    if (Draw->CtlID == IDC_RESOLUTION_PREVIEW)
        DrawPreview(Draw);
    else if (Draw->CtlID == IDC_SETTINGS_SPECTRUM && Page->Device != NULL)
        DrawSpectrum(Draw->hDC, &Draw->rcItem, Page->Device->CurrentSettings->dmBitsPerPel, Page);
}

static VOID
OnSlider(_In_ HWND Dialog, _In_ PSETTINGS_PAGE Page, _In_ WPARAM Request)
{
    switch (LOWORD(Request))
    {
        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
        case TB_ENDTRACK:
            ChangeResolution(Dialog, Page,
                             (DWORD)SendDlgItemMessageW(Dialog, IDC_SETTINGS_RESOLUTION, TBM_GETPOS, 0, 0), TRUE);
            break;

        case TB_THUMBTRACK:
            ChangeResolution(Dialog, Page, HIWORD(Request), FALSE);
            break;

        default:
            break;
    }
}

INT_PTR CALLBACK
SettingsPageProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    PSETTINGS_PAGE Page;

    if (uMsg == WM_INITDIALOG)
    {
        InitializePage(hwndDlg);
        return FALSE;
    }

    Page = (PSETTINGS_PAGE)GetWindowLongPtrW(hwndDlg, DWLP_USER);
    if (Page == NULL)
        return FALSE;

    switch (uMsg)
    {
        case WM_DRAWITEM:
            OnDrawItem(Page, (const DRAWITEMSTRUCT *)lParam);
            break;

        case WM_COMMAND:
            if (Page->Device == NULL)
                break;
            if (LOWORD(wParam) == IDC_SETTINGS_ADVANCED && HIWORD(wParam) == BN_CLICKED)
                ShowAdvancedSettings(hwndDlg, Page);
            else if (LOWORD(wParam) == IDC_SETTINGS_BPP && HIWORD(wParam) == CBN_SELCHANGE)
                ChangeColorDepth(hwndDlg, Page);
            break;

        case WM_HSCROLL:
            if (Page->Device != NULL)
                OnSlider(hwndDlg, Page, wParam);
            break;

        case WM_NOTIFY:
            if (Page->Device == NULL)
                break;
            if (((LPNMHDR)lParam)->code == (UINT)PSN_APPLY)
                ApplyMode(hwndDlg, Page);
            else if (((LPNMHDR)lParam)->code == MSLN_MONITORCHANGED)
                ChangeMonitor(hwndDlg, Page, ((PMONSL_MONNMHDR)lParam)->Index);
            break;

        case WM_CONTEXTMENU:
            if ((HWND)wParam == GetDlgItem(hwndDlg, IDC_SETTINGS_MONSEL))
                ShowMonitorMenu(hwndDlg, (HWND)wParam, lParam);
            break;

        case WM_DESTROY:
            DestroyPage(hwndDlg, Page);
            break;

        default:
            break;
    }

    return FALSE;
}
