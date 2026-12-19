/*
 * PROJECT:     LiberNT Volume Mixer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shows and changes the volume of the sound device and of each application
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sessions.h"

#include <stdlib.h>
#include <wchar.h>
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include "resource.h"

#define INSTANCE_CLASS  L"Windows Volume App Window"
#define INSTANCE_MUTEX  L"Local\\LiberNT.VolumeMixer"
#define WM_APP_ACTIVATE (WM_APP + 1)

#define TIMER_METER     1
#define METER_PERIOD    50
#define TICKS_PER_READ  4
#define TICKS_PER_CHECK 20

#define METER_COLOR     RGB(51, 153, 51)
#define FLOOD_COLOR     RGB(153, 201, 239)

typedef struct _MIXER MIXER, *PMIXER;

typedef struct _TILE
{
    PMIXER Mixer;
    HWND Window;
    PMIXER_SESSION Sessions;
    ULONG SessionCount;
    BOOL SystemSounds;
    BOOL Seen;
    DWORD Process;
    WCHAR Name[128];
    float Volume;
    int Muted;
    int Meter;
    HIMAGELIST Images;
} TILE, *PTILE;

struct _MIXER
{
    HWND Window;
    HWND List;
    HWND Sled;
    HWND Flood;
    BOOL Flyout;
    BOOL OpenMixer;
    BOOL DeviceOpen;
    MIXER_DEVICE Device;
    PTILE *Tiles;
    ULONG TileCount;
    float Master;
    int MasterMuted;
    int Meter;
    ULONG Tick;
    HIMAGELIST DeviceImages;
    HIMAGELIST MuteImages;
    SIZE Initial;
    SIZE Minimum;
    RECT FloodRect;
    int FloodScroll;
    RECT GroupRect;
    RECT ListRect;
    SIZE TileSize;
    POINT Anchor;
};

static HINSTANCE Instance;

static VOID
FormatText(_In_ UINT Id, _In_ PCWSTR Name, _Out_writes_(Count) PWSTR Text, _In_ ULONG Count)
{
    DWORD_PTR Arguments[] = { (DWORD_PTR)Name };
    WCHAR Format[128];

    LoadStringW(Instance, Id, Format, ARRAYSIZE(Format));
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, Format, 0, 0, Text, Count,
                        (va_list *)Arguments))
        Text[0] = UNICODE_NULL;
}

static VOID
SetText(_In_ HWND Window, _In_ UINT Id, _In_ PCWSTR Text)
{
    WCHAR Current[256];

    GetDlgItemTextW(Window, Id, Current, ARRAYSIZE(Current));
    if (wcscmp(Current, Text))
        SetDlgItemTextW(Window, Id, Text);
}

static int
ToPercent(_In_ float Volume)
{
    return (int)(Volume * 100.0f + 0.5f);
}

static VOID
ShowLevel(_In_ HWND Window, _In_ float Volume)
{
    HWND Slider = GetDlgItem(Window, IDC_VOLUME);
    LRESULT Position = 100 - ToPercent(Volume);

    if (GetCapture() != Slider && SendMessageW(Slider, TBM_GETPOS, 0, 0) != Position)
        SendMessageW(Slider, TBM_SETPOS, TRUE, Position);
}

static BOOL
IsDark(VOID)
{
    COLORREF Color = GetSysColor(COLOR_WINDOW);

    return GetRValue(Color) + GetGValue(Color) + GetBValue(Color) < 3 * 128;
}

static HIMAGELIST
CreateMuteImages(VOID)
{
    int Size = GetSystemMetrics(SM_CXSMICON);
    UINT Ids[] = { IsDark() ? IDI_SOUND : IDI_SOUND_LIGHT, IsDark() ? IDI_MUTED : IDI_MUTED_LIGHT };
    HIMAGELIST Images = ImageList_Create(Size, Size, ILC_COLOR32 | ILC_MASK, ARRAYSIZE(Ids), 0);
    ULONG Index;
    HICON Icon;

    for (Index = 0; Images && Index < ARRAYSIZE(Ids); ++Index)
    {
        Icon = LoadImageW(Instance, MAKEINTRESOURCEW(Ids[Index]), IMAGE_ICON, Size, Size, 0);
        ImageList_ReplaceIcon(Images, -1, Icon);
        DestroyIcon(Icon);
    }
    return Images;
}

static HIMAGELIST
CreateIconImages(_In_opt_ HICON Icon)
{
    int Size = GetSystemMetrics(SM_CXICON);
    HIMAGELIST Images = ImageList_Create(Size, Size, ILC_COLOR32 | ILC_MASK, 1, 0);

    if (Images && Icon)
        ImageList_ReplaceIcon(Images, -1, Icon);
    if (Icon)
        DestroyIcon(Icon);
    return Images;
}

static VOID
SetButton(_In_ HWND Window, _In_ UINT Id, _In_opt_ HIMAGELIST Images)
{
    HWND Toolbar = GetDlgItem(Window, Id);
    TBBUTTON Button = { 0, Id, TBSTATE_ENABLED, BTNS_BUTTON };
    RECT Client;

    GetClientRect(Toolbar, &Client);
    SendMessageW(Toolbar, TB_BUTTONSTRUCTSIZE, sizeof(Button), 0);
    SendMessageW(Toolbar, TB_SETIMAGELIST, 0, (LPARAM)Images);
    if (!SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0))
        SendMessageW(Toolbar, TB_ADDBUTTONSW, 1, (LPARAM)&Button);
    SendMessageW(Toolbar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Client.right, Client.bottom));
}

static VOID
ShowMute(_In_ HWND Window, _Inout_ int *Shown, _In_ BOOL Muted)
{
    if (*Shown == Muted)
        return;
    *Shown = Muted;
    SendDlgItemMessageW(Window, IDC_MUTE, TB_CHANGEBITMAP, IDC_MUTE, Muted);
}

static VOID
PlaceFlood(_Inout_ PMIXER Mixer)
{
    HWND Slider = GetDlgItem(Mixer->Window, IDC_VOLUME);
    int Scroll = GetScrollPos(Mixer->List, SB_HORZ);
    RECT Flood, List, Hole;
    HRGN Region, Cut;
    ULONG Index;

    if (Mixer->Flyout)
        return;
    SendMessageW(Slider, TBM_GETTHUMBRECT, 0, (LPARAM)&Flood);
    MapWindowPoints(Slider, Mixer->Window, (POINT *)&Flood, 2);
    GetWindowRect(Mixer->List, &List);
    MapWindowPoints(NULL, Mixer->Window, (POINT *)&List, 2);
    Flood.left = Flood.right;
    Flood.top = (Flood.top + Flood.bottom) / 2 - 1;
    Flood.bottom = Flood.top + 3;
    Flood.right = min(List.right, List.left + (int)Mixer->TileCount * Mixer->TileSize.cx - Mixer->TileSize.cx / 2 - Scroll);
    Flood.right = max(Flood.left, Flood.right);
    if (EqualRect(&Flood, &Mixer->FloodRect) && Scroll == Mixer->FloodScroll)
        return;
    Mixer->FloodRect = Flood;
    Mixer->FloodScroll = Scroll;
    Region = CreateRectRgn(0, 0, Flood.right - Flood.left, Flood.bottom - Flood.top);
    for (Index = 0; Index < Mixer->TileCount; ++Index)
    {
        GetWindowRect(GetDlgItem(Mixer->Tiles[Index]->Window, IDC_VOLUME), &Hole);
        MapWindowPoints(NULL, Mixer->Window, (POINT *)&Hole, 2);
        OffsetRect(&Hole, -Flood.left, -Flood.top);
        Cut = CreateRectRgnIndirect(&Hole);
        CombineRgn(Region, Region, Cut, RGN_DIFF);
        DeleteObject(Cut);
    }
    SetWindowPos(Mixer->Flood, HWND_TOP, Flood.left, Flood.top, Flood.right - Flood.left, Flood.bottom - Flood.top,
                 SWP_NOACTIVATE | (Mixer->DeviceOpen && Mixer->TileCount ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    SetWindowRgn(Mixer->Flood, Region, TRUE);
}

static VOID
ScrollTiles(_Inout_ PMIXER Mixer, _In_ int Position)
{
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };
    RECT Client;

    GetClientRect(Mixer->List, &Client);
    Info.nMax = (int)Mixer->TileCount * Mixer->TileSize.cx - 1;
    Info.nPage = Client.right;
    Info.nPos = max(0, min(Position, Info.nMax + 1 - Client.right));
    SetScrollInfo(Mixer->List, SB_HORZ, &Info, TRUE);
    SetWindowPos(Mixer->Sled, NULL, -Info.nPos, 0, (int)Mixer->TileCount * Mixer->TileSize.cx + 2, Mixer->TileSize.cy + 2,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    PlaceFlood(Mixer);
}

static VOID
PlaceTiles(_Inout_ PMIXER Mixer)
{
    ULONG Index;

    for (Index = 0; Index < Mixer->TileCount; ++Index)
        SetWindowPos(Mixer->Tiles[Index]->Window, Index ? Mixer->Tiles[Index - 1]->Window : HWND_TOP,
                     (int)Index * Mixer->TileSize.cx, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ScrollTiles(Mixer, GetScrollPos(Mixer->List, SB_HORZ));
}

static VOID
ReleaseSessions(_Inout_ PTILE Tile)
{
    while (Tile->SessionCount)
        SessionRelease(&Tile->Sessions[--Tile->SessionCount]);
    free(Tile->Sessions);
    Tile->Sessions = NULL;
}

static VOID
RemoveTile(_Inout_ PMIXER Mixer, _In_ ULONG Index)
{
    PTILE Tile = Mixer->Tiles[Index];

    DestroyWindow(Tile->Window);
    ReleaseSessions(Tile);
    if (Tile->Images)
        ImageList_Destroy(Tile->Images);
    free(Tile);
    --Mixer->TileCount;
    MoveMemory(&Mixer->Tiles[Index], &Mixer->Tiles[Index + 1], (Mixer->TileCount - Index) * sizeof(*Mixer->Tiles));
}

static PTILE
FindTile(_In_ const MIXER *Mixer, _In_ const MIXER_SESSION *Session)
{
    ULONG Index;

    for (Index = 0; Index < Mixer->TileCount; ++Index)
    {
        if (Mixer->Tiles[Index]->SystemSounds == Session->SystemSounds && Mixer->Tiles[Index]->Process == Session->Process)
            return Mixer->Tiles[Index];
    }
    return NULL;
}

static VOID
ShowMeter(_In_ HWND Window, _Inout_ int *Shown, _In_opt_ IAudioMeterInformation *Meter, _In_ float Volume)
{
    HWND Slider = GetDlgItem(Window, IDC_VOLUME);
    float Peak = 0.0f;
    int Percent;

    if (!Meter || FAILED(IAudioMeterInformation_GetPeakValue(Meter, &Peak)))
        Peak = 0.0f;
    Percent = min(100, ToPercent(Peak * Volume));
    if (*Shown == Percent)
        return;
    *Shown = Percent;
    InvalidateRect(Slider, NULL, FALSE);
}

static VOID
ShowTileName(_Inout_ PTILE Tile)
{
    WCHAR Name[ARRAYSIZE(Tile->Name)], Text[256];

    SessionGetName(&Tile->Sessions[0], Name, ARRAYSIZE(Name));
    if (!wcscmp(Name, Tile->Name))
        return;
    lstrcpynW(Tile->Name, Name, ARRAYSIZE(Tile->Name));
    FormatText(IDS_VOLUME_FOR, Name, Text, ARRAYSIZE(Text));
    SetText(Tile->Window, IDC_LABEL, Text);
    FormatText(IDS_MUTE_FOR, Name, Text, ARRAYSIZE(Text));
    SetText(Tile->Window, IDC_MUTE, Text);
    SetText(Tile->Window, IDC_NAME, Name);
    SetText(Tile->Window, IDC_APP, Name);
}

static VOID
ShowTile(_Inout_ PTILE Tile)
{
    BOOL Muted = FALSE;

    ShowTileName(Tile);
    ISimpleAudioVolume_GetMasterVolume(Tile->Sessions[0].Volume, &Tile->Volume);
    ISimpleAudioVolume_GetMute(Tile->Sessions[0].Volume, &Muted);
    ShowLevel(Tile->Window, Tile->Volume * Tile->Mixer->Master);
    ShowMute(Tile->Window, &Tile->Muted, Muted || Tile->Mixer->MasterMuted);
}

static VOID
ShowDeviceLevel(_Inout_ PMIXER Mixer)
{
    WCHAR Text[256];
    BOOL Muted = FALSE;
    float Volume;

    if (FAILED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(Mixer->Device.Volume, &Volume)))
        return;
    IAudioEndpointVolume_GetMute(Mixer->Device.Volume, &Muted);
    Mixer->Master = Volume;
    ShowLevel(Mixer->Window, Volume);
    ShowMute(Mixer->Window, &Mixer->MasterMuted, Muted);
    FormatText(Muted ? IDS_UNMUTE : IDS_MUTE, Mixer->Device.ShortName, Text, ARRAYSIZE(Text));
    SetText(Mixer->Window, IDC_MUTE, Text);
}

static VOID
ChangeDeviceLevel(_Inout_ PMIXER Mixer, _In_ float Volume)
{
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(Mixer->Device.Volume, Volume, NULL);
    IAudioEndpointVolume_SetMute(Mixer->Device.Volume, Volume == 0.0f, NULL);
    Mixer->Master = Volume;
}

static VOID
SetTileVolume(_Inout_ PTILE Tile, _In_ float Volume)
{
    ULONG Index;

    for (Index = 0; Index < Tile->SessionCount; ++Index)
        ISimpleAudioVolume_SetMasterVolume(Tile->Sessions[Index].Volume, Volume, NULL);
    Tile->Volume = Volume;
}

static VOID
ShowLevels(_Inout_ PMIXER Mixer)
{
    ULONG Index;

    ShowDeviceLevel(Mixer);
    for (Index = 0; Index < Mixer->TileCount; ++Index)
        ShowTile(Mixer->Tiles[Index]);
    PlaceFlood(Mixer);
}

/* A slider shows the loudness that is heard, so an application above the device takes the device along,
   and the other applications stay where they are. */
static VOID
ChangeTileLevel(_Inout_ PTILE Tile, _In_ float Level)
{
    PMIXER Mixer = Tile->Mixer;
    float Old = Mixer->Master;
    ULONG Index;

    if (Level > Old)
    {
        for (Index = 0; Index < Mixer->TileCount; ++Index)
        {
            if (Mixer->Tiles[Index] != Tile)
                SetTileVolume(Mixer->Tiles[Index], Mixer->Tiles[Index]->Volume * Old / Level);
        }
        ChangeDeviceLevel(Mixer, Level);
        SetTileVolume(Tile, 1.0f);
    }
    else if (Old > 0.0f)
        SetTileVolume(Tile, Level / Old);
    if (Level > 0.0f)
        IAudioEndpointVolume_SetMute(Mixer->Device.Volume, FALSE, NULL);
    for (Index = 0; Index < Tile->SessionCount; ++Index)
        ISimpleAudioVolume_SetMute(Tile->Sessions[Index].Volume, FALSE, NULL);
    ShowLevels(Mixer);
}

static VOID
ToggleTileMute(_Inout_ PTILE Tile)
{
    BOOL Muted = FALSE;
    ULONG Index;

    ISimpleAudioVolume_GetMute(Tile->Sessions[0].Volume, &Muted);
    for (Index = 0; Index < Tile->SessionCount; ++Index)
        ISimpleAudioVolume_SetMute(Tile->Sessions[Index].Volume, !Muted, NULL);
    ShowLevels(Tile->Mixer);
}

static BOOL CALLBACK
ActivateProgram(HWND Window, LPARAM Parameter)
{
    DWORD Process;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != (DWORD)Parameter || !IsWindowVisible(Window) || GetWindow(Window, GW_OWNER))
        return TRUE;
    if (IsIconic(Window))
        ShowWindow(Window, SW_RESTORE);
    SetForegroundWindow(Window);
    return FALSE;
}

static VOID
PaintChannel(_In_ const NMCUSTOMDRAW *Draw, _In_ int Meter)
{
    RECT Channel = Draw->rc;

    SetDCBrushColor(Draw->hdc, IsDark() ? RGB(120, 120, 120) : RGB(200, 200, 200));
    FillRect(Draw->hdc, &Channel, GetStockObject(DC_BRUSH));
    InflateRect(&Channel, -1, -1);
    SetDCBrushColor(Draw->hdc, IsDark() ? RGB(64, 64, 64) : RGB(231, 234, 234));
    FillRect(Draw->hdc, &Channel, GetStockObject(DC_BRUSH));
    Channel.top = Channel.bottom - MulDiv(Channel.bottom - Channel.top, Meter, 100);
    SetDCBrushColor(Draw->hdc, METER_COLOR);
    FillRect(Draw->hdc, &Channel, GetStockObject(DC_BRUSH));
}

static INT_PTR
HandleNotify(_In_ HWND Window, _In_ LPARAM LParam, _In_ int Meter)
{
    NMTTDISPINFOW *Tip = (NMTTDISPINFOW *)LParam;
    NMCUSTOMDRAW *Draw = (NMCUSTOMDRAW *)LParam;
    LRESULT Result = CDRF_DODEFAULT;

    if (Draw->hdr.code == TTN_GETDISPINFOW)
    {
        if (Tip->hdr.idFrom)
            GetDlgItemTextW(Window, (int)Tip->hdr.idFrom, Tip->szText, ARRAYSIZE(Tip->szText));
        return TRUE;
    }
    if (Draw->hdr.code != NM_CUSTOMDRAW || Draw->hdr.idFrom != IDC_VOLUME)
        return FALSE;
    if (Draw->dwDrawStage == CDDS_PREPAINT)
        Result = CDRF_NOTIFYITEMDRAW;
    else if (Draw->dwDrawStage == CDDS_ITEMPREPAINT && Draw->dwItemSpec == TBCD_CHANNEL)
    {
        PaintChannel(Draw, Meter);
        Result = CDRF_SKIPDEFAULT;
    }
    SetWindowLongPtrW(Window, DWLP_MSGRESULT, Result);
    return TRUE;
}

static INT_PTR
PaintWindowColor(_In_ HDC Context)
{
    SetTextColor(Context, GetSysColor(COLOR_WINDOWTEXT));
    SetBkColor(Context, GetSysColor(COLOR_WINDOW));
    return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
}

static BOOL
ReadSlider(_In_ WPARAM WParam, _In_ LPARAM LParam, _Out_ float *Level)
{
    *Level = 0.0f;
    if (LOWORD(WParam) == TB_ENDTRACK || !LParam)
        return FALSE;
    *Level = (100 - (int)SendMessageW((HWND)LParam, TBM_GETPOS, 0, 0)) / 100.0f;
    return TRUE;
}

static VOID
ShowFocusedTile(_In_ const TILE *Tile)
{
    PMIXER Mixer = Tile->Mixer;
    int Position = GetScrollPos(Mixer->List, SB_HORZ);
    RECT Rect, Client;

    GetWindowRect(Tile->Window, &Rect);
    MapWindowPoints(NULL, Mixer->List, (POINT *)&Rect, 2);
    GetClientRect(Mixer->List, &Client);
    if (Rect.left < 0)
        ScrollTiles(Mixer, Position + Rect.left);
    else if (Rect.right > Client.right)
        ScrollTiles(Mixer, Position + Rect.right - Client.right);
}

static INT_PTR CALLBACK
TileProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PTILE Tile = (PTILE)GetWindowLongPtrW(Window, DWLP_USER);
    float Level;

    if (Message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(Window, DWLP_USER, LParam);
        return FALSE;
    }
    if (!Tile)
        return FALSE;
    switch (Message)
    {
        case WM_VSCROLL:
            if (ReadSlider(WParam, LParam, &Level))
                ChangeTileLevel(Tile, Level);
            return TRUE;
        case WM_COMMAND:
            if (LOWORD(WParam) == IDC_MUTE)
                ToggleTileMute(Tile);
            else if (LOWORD(WParam) == IDC_APP && Tile->Process)
                EnumWindows(ActivateProgram, Tile->Process);
            return TRUE;
        case WM_NOTIFY:
            if (((NMHDR *)LParam)->code == NM_SETFOCUS)
                ShowFocusedTile(Tile);
            return HandleNotify(Window, LParam, Tile->Meter);
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
            return PaintWindowColor((HDC)WParam);
    }
    return FALSE;
}

static PTILE
AddTile(_Inout_ PMIXER Mixer, _In_ const MIXER_SESSION *Session)
{
    PTILE Tile = calloc(1, sizeof(*Tile));
    PTILE *Tiles = realloc(Mixer->Tiles, (Mixer->TileCount + 1) * sizeof(*Tiles));
    ULONG Index = Session->SystemSounds ? 0 : Mixer->TileCount;

    if (Tiles)
        Mixer->Tiles = Tiles;
    if (!Tile || !Tiles)
    {
        free(Tile);
        return NULL;
    }
    Tile->Mixer = Mixer;
    Tile->SystemSounds = Session->SystemSounds;
    Tile->Process = Session->Process;
    Tile->Muted = -1;
    Tile->Window = CreateDialogParamW(Instance, MAKEINTRESOURCEW(IDD_TILE), Mixer->Sled, TileProcedure, (LPARAM)Tile);
    if (!Tile->Window)
    {
        free(Tile);
        return NULL;
    }
    Tile->Images = CreateIconImages(SessionLoadIcon(Session, GetSystemMetrics(SM_CXICON)));
    SetButton(Tile->Window, IDC_APP, Tile->Images);
    SetButton(Tile->Window, IDC_MUTE, Mixer->MuteImages);
    SendDlgItemMessageW(Tile->Window, IDC_VOLUME, TBM_SETPAGESIZE, 0, 20);
    MoveMemory(&Mixer->Tiles[Index + 1], &Mixer->Tiles[Index], (Mixer->TileCount - Index) * sizeof(*Tiles));
    Mixer->Tiles[Index] = Tile;
    ++Mixer->TileCount;
    return Tile;
}

static VOID
RefreshTiles(_Inout_ PMIXER Mixer)
{
    PMIXER_SESSION Sessions, Grown;
    ULONG Count, Index;
    BOOL Changed = FALSE;
    PTILE Tile;

    for (Index = 0; Index < Mixer->TileCount; ++Index)
        Mixer->Tiles[Index]->Seen = FALSE;
    Count = SessionsCollect(&Mixer->Device, &Sessions);
    for (Index = 0; Index < Count; ++Index)
    {
        Tile = FindTile(Mixer, &Sessions[Index]);
        if (!Tile && (Tile = AddTile(Mixer, &Sessions[Index])) != NULL)
            Changed = TRUE;
        if (Tile && !Tile->Seen)
        {
            ReleaseSessions(Tile);
            Tile->Seen = TRUE;
        }
        Grown = Tile ? realloc(Tile->Sessions, (Tile->SessionCount + 1) * sizeof(*Grown)) : NULL;
        if (!Grown)
        {
            SessionRelease(&Sessions[Index]);
            continue;
        }
        Tile->Sessions = Grown;
        Tile->Sessions[Tile->SessionCount++] = Sessions[Index];
    }
    free(Sessions);
    for (Index = Mixer->TileCount; Index-- > 0;)
    {
        if (!Mixer->Tiles[Index]->SessionCount || !Mixer->Tiles[Index]->Seen)
        {
            RemoveTile(Mixer, Index);
            Changed = TRUE;
        }
    }
    ShowLevels(Mixer);
    if (Changed)
        PlaceTiles(Mixer);
}

static VOID
ShowDevice(_Inout_ PMIXER Mixer)
{
    static const UINT Controls[] = { IDC_DEVICE, IDC_DEVICE_NAME, IDC_VOLUME, IDC_MUTE, IDC_DEVICE_GROUP, IDC_APP_GROUP, IDC_APP_LIST };
    WCHAR Text[320];
    HWND Control;
    ULONG Index;

    while (Mixer->TileCount)
        RemoveTile(Mixer, Mixer->TileCount - 1);
    Mixer->MasterMuted = -1;
    if (Mixer->DeviceOpen)
        DeviceClose(&Mixer->Device);
    Mixer->DeviceOpen = SUCCEEDED(DeviceOpen(&Mixer->Device));
    for (Index = 0; Index < ARRAYSIZE(Controls); ++Index)
    {
        Control = GetDlgItem(Mixer->Window, Controls[Index]);
        if (Control)
            ShowWindow(Control, Mixer->DeviceOpen ? SW_SHOWNA : SW_HIDE);
    }
    ShowWindow(GetDlgItem(Mixer->Window, IDC_NO_DEVICE), Mixer->DeviceOpen ? SW_HIDE : SW_SHOWNA);
    if (Mixer->DeviceOpen)
    {
        SetText(Mixer->Window, IDC_DEVICE, Mixer->Device.ShortName);
        ShowDeviceLevel(Mixer);
    }
    if (Mixer->Flyout)
        return;
    if (Mixer->DeviceOpen)
    {
        SetText(Mixer->Window, IDC_DEVICE_NAME, Mixer->Device.ShortName);
        FormatText(IDS_MIXER_TITLE, Mixer->Device.FriendlyName, Text, ARRAYSIZE(Text));
        RefreshTiles(Mixer);
    }
    else
        LoadStringW(Instance, IDS_VOLUME, Text, ARRAYSIZE(Text));
    SetWindowTextW(Mixer->Window, Text);
    PlaceTiles(Mixer);
}

static VOID
HandleTimer(_Inout_ PMIXER Mixer)
{
    ULONG Index;

    ++Mixer->Tick;
    if (!(Mixer->Tick % TICKS_PER_CHECK) && (!Mixer->DeviceOpen || !DeviceIsCurrent(&Mixer->Device)))
        ShowDevice(Mixer);
    if (!Mixer->DeviceOpen || IsIconic(Mixer->Window))
        return;
    if (!(Mixer->Tick % TICKS_PER_READ))
    {
        if (Mixer->Flyout)
            ShowDeviceLevel(Mixer);
        else
            RefreshTiles(Mixer);
    }
    ShowMeter(Mixer->Window, &Mixer->Meter, Mixer->Device.Meter, Mixer->Master);
    for (Index = 0; Index < Mixer->TileCount; ++Index)
        ShowMeter(Mixer->Tiles[Index]->Window, &Mixer->Tiles[Index]->Meter, Mixer->Tiles[Index]->Sessions[0].Meter,
                  Mixer->Tiles[Index]->Volume * Mixer->Master);
}

static VOID
MeasureWindow(_Inout_ PMIXER Mixer)
{
    RECT Window, Tile = { 0, 0, 63, 131 };

    GetWindowRect(Mixer->Window, &Window);
    GetWindowRect(Mixer->List, &Mixer->ListRect);
    GetWindowRect(GetDlgItem(Mixer->Window, IDC_APP_GROUP), &Mixer->GroupRect);
    MapWindowPoints(NULL, Mixer->Window, (POINT *)&Mixer->ListRect, 2);
    MapWindowPoints(NULL, Mixer->Window, (POINT *)&Mixer->GroupRect, 2);
    MapDialogRect(Mixer->Window, &Tile);
    Mixer->TileSize.cx = Tile.right;
    Mixer->TileSize.cy = Tile.bottom;
    Mixer->Minimum.cx = Window.right - Window.left - (Mixer->ListRect.right - Mixer->ListRect.left) + Tile.right + 2;
    Mixer->Minimum.cy = Window.bottom - Window.top;
    GetClientRect(Mixer->Window, &Window);
    Mixer->Initial.cx = Window.right;
}

static VOID
PlaceWindow(_In_ const MIXER *Mixer)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Window;
    int Left, Top, Width, Height;

    GetMonitorInfoW(MonitorFromPoint(Mixer->Anchor, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    GetWindowRect(Mixer->Window, &Window);
    Width = Window.right - Window.left;
    Height = Window.bottom - Window.top;
    Left = Mixer->Flyout ? Mixer->Anchor.x - Width / 2 : Monitor.rcWork.right - Width;
    Top = Mixer->Flyout ? Mixer->Anchor.y - Height : Monitor.rcWork.bottom - Height;
    Left = max(Monitor.rcWork.left, min(Left, Monitor.rcWork.right - Width));
    Top = max(Monitor.rcWork.top, min(Top, Monitor.rcWork.bottom - Height));
    SetWindowPos(Mixer->Window, NULL, Left, Top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

static VOID
InitializeWindow(_Inout_ PMIXER Mixer)
{
    int Size = GetSystemMetrics(SM_CXICON);

    SendMessageW(Mixer->Window, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(Instance, MAKEINTRESOURCEW(IDI_MAIN)));
    SendMessageW(Mixer->Window, WM_SETICON, ICON_SMALL,
                 (LPARAM)LoadImageW(Instance, MAKEINTRESOURCEW(IDI_MAIN), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                    GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    Mixer->MuteImages = CreateMuteImages();
    Mixer->DeviceImages = CreateIconImages(LoadImageW(Instance, MAKEINTRESOURCEW(IDI_DEVICE), IMAGE_ICON, Size, Size, 0));
    SetButton(Mixer->Window, IDC_DEVICE, Mixer->DeviceImages);
    SetButton(Mixer->Window, IDC_MUTE, Mixer->MuteImages);
    SendDlgItemMessageW(Mixer->Window, IDC_VOLUME, TBM_SETPAGESIZE, 0, 20);
    if (!Mixer->Flyout)
    {
        Mixer->List = GetDlgItem(Mixer->Window, IDC_APP_LIST);
        SetWindowLongPtrW(Mixer->List, GWLP_USERDATA, (LONG_PTR)Mixer);
        MeasureWindow(Mixer);
        Mixer->Sled = CreateWindowExW(WS_EX_CONTROLPARENT, L"TileSled Window", NULL,
                                      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, Mixer->List, NULL,
                                      Instance, NULL);
        Mixer->Flood = CreateWindowExW(0, L"Volume Flood", NULL, WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, Mixer->Window,
                                       (HMENU)IDC_FLOOD, Instance, NULL);
    }
    ShowDevice(Mixer);
    PlaceWindow(Mixer);
    SetTimer(Mixer->Window, TIMER_METER, METER_PERIOD, NULL);
}

static VOID
ResizeWindow(_Inout_ PMIXER Mixer, _In_ int Width)
{
    int Extra = Width - Mixer->Initial.cx;

    SetWindowPos(GetDlgItem(Mixer->Window, IDC_APP_GROUP), NULL, 0, 0, Mixer->GroupRect.right - Mixer->GroupRect.left + Extra,
                 Mixer->GroupRect.bottom - Mixer->GroupRect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(Mixer->List, NULL, 0, 0, Mixer->ListRect.right - Mixer->ListRect.left + Extra,
                 Mixer->ListRect.bottom - Mixer->ListRect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    PlaceTiles(Mixer);
}

static VOID
HandleCommand(_Inout_ PMIXER Mixer, _In_ UINT Id)
{
    BOOL Muted = FALSE;

    switch (Id)
    {
        case IDC_MUTE:
            IAudioEndpointVolume_GetMute(Mixer->Device.Volume, &Muted);
            IAudioEndpointVolume_SetMute(Mixer->Device.Volume, !Muted, NULL);
            ShowLevels(Mixer);
            break;
        case IDC_DEVICE:
            ShellExecuteW(Mixer->Window, NULL, L"control.exe", L"mmsys.cpl", NULL, SW_SHOWNORMAL);
            break;
        case IDC_OPEN_MIXER:
            Mixer->OpenMixer = TRUE;
            EndDialog(Mixer->Window, 0);
            break;
        case IDCANCEL:
            EndDialog(Mixer->Window, 0);
            break;
    }
}

static VOID
DestroyMixer(_Inout_ PMIXER Mixer)
{
    KillTimer(Mixer->Window, TIMER_METER);
    while (Mixer->TileCount)
        RemoveTile(Mixer, Mixer->TileCount - 1);
    free(Mixer->Tiles);
    Mixer->Tiles = NULL;
    if (Mixer->DeviceOpen)
        DeviceClose(&Mixer->Device);
    Mixer->DeviceOpen = FALSE;
    if (Mixer->DeviceImages)
        ImageList_Destroy(Mixer->DeviceImages);
    if (Mixer->MuteImages)
        ImageList_Destroy(Mixer->MuteImages);
    Mixer->DeviceImages = Mixer->MuteImages = NULL;
}

static VOID
ReloadColors(_Inout_ PMIXER Mixer)
{
    HIMAGELIST Old = Mixer->MuteImages;
    ULONG Index;

    Mixer->MuteImages = CreateMuteImages();
    SetButton(Mixer->Window, IDC_MUTE, Mixer->MuteImages);
    for (Index = 0; Index < Mixer->TileCount; ++Index)
        SetButton(Mixer->Tiles[Index]->Window, IDC_MUTE, Mixer->MuteImages);
    if (Old)
        ImageList_Destroy(Old);
}

static INT_PTR CALLBACK
MixerProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PMIXER Mixer = (PMIXER)GetWindowLongPtrW(Window, DWLP_USER);
    float Level;

    if (Message == WM_INITDIALOG)
    {
        Mixer = (PMIXER)LParam;
        Mixer->Window = Window;
        InitializeWindow(Mixer);
        SetWindowLongPtrW(Window, DWLP_USER, (LONG_PTR)Mixer);
        SetFocus(GetDlgItem(Window, IDC_VOLUME));
        return FALSE;
    }
    if (!Mixer)
        return FALSE;
    switch (Message)
    {
        case WM_TIMER:
            HandleTimer(Mixer);
            return TRUE;
        case WM_VSCROLL:
            if (Mixer->DeviceOpen && ReadSlider(WParam, LParam, &Level))
            {
                ChangeDeviceLevel(Mixer, Level);
                ShowLevels(Mixer);
            }
            return TRUE;
        case WM_COMMAND:
            if (Mixer->DeviceOpen || LOWORD(WParam) != IDC_MUTE)
                HandleCommand(Mixer, LOWORD(WParam));
            return TRUE;
        case WM_NOTIFY:
            return HandleNotify(Window, LParam, Mixer->Meter);
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
            return PaintWindowColor((HDC)WParam);
        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
            ReloadColors(Mixer);
            return FALSE;
        case WM_ACTIVATE:
            if (Mixer->Flyout && LOWORD(WParam) == WA_INACTIVE)
                EndDialog(Window, 0);
            return FALSE;
        case WM_GETMINMAXINFO:
            if (Mixer->Flyout)
                return FALSE;
            ((MINMAXINFO *)LParam)->ptMinTrackSize.x = Mixer->Minimum.cx;
            ((MINMAXINFO *)LParam)->ptMinTrackSize.y = Mixer->Minimum.cy;
            ((MINMAXINFO *)LParam)->ptMaxTrackSize.y = Mixer->Minimum.cy;
            return TRUE;
        case WM_SIZE:
            if (!Mixer->Flyout && WParam != SIZE_MINIMIZED)
                ResizeWindow(Mixer, LOWORD(LParam));
            return TRUE;
        case WM_DESTROY:
            DestroyMixer(Mixer);
            return TRUE;
    }
    return FALSE;
}

static LRESULT CALLBACK
ListProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PMIXER Mixer = (PMIXER)GetWindowLongPtrW(Window, GWLP_USERDATA);
    SCROLLINFO Info = { sizeof(Info), SIF_ALL };

    if (Message == WM_HSCROLL && Mixer)
    {
        GetScrollInfo(Window, SB_HORZ, &Info);
        switch (LOWORD(WParam))
        {
            case SB_LINELEFT:
                Info.nPos -= Mixer->TileSize.cx;
                break;
            case SB_LINERIGHT:
                Info.nPos += Mixer->TileSize.cx;
                break;
            case SB_PAGELEFT:
                Info.nPos -= Info.nPage;
                break;
            case SB_PAGERIGHT:
                Info.nPos += Info.nPage;
                break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                Info.nPos = Info.nTrackPos;
                break;
        }
        ScrollTiles(Mixer, Info.nPos);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static LRESULT CALLBACK
InstanceProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    PMIXER Mixer = (PMIXER)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_APP_ACTIVATE && Mixer && Mixer->Window)
    {
        if (IsIconic(Mixer->Window))
            ShowWindow(Mixer->Window, SW_RESTORE);
        SetForegroundWindow(Mixer->Window);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
RegisterWindowClass(_In_ PCWSTR Name, _In_ WNDPROC Procedure, _In_ HBRUSH Background)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = Procedure;
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    Class.hbrBackground = Background;
    Class.lpszClassName = Name;
    RegisterClassW(&Class);
}

static INT_PTR
RunMixer(_Inout_ PMIXER Mixer)
{
    HANDLE Mutex = CreateMutexW(NULL, FALSE, INSTANCE_MUTEX);
    BOOL Running = GetLastError() == ERROR_ALREADY_EXISTS;
    INT_PTR Result = 0;
    DWORD Process;
    HWND Hidden;

    if (Running)
    {
        Hidden = FindWindowW(INSTANCE_CLASS, NULL);
        if (Hidden)
        {
            GetWindowThreadProcessId(Hidden, &Process);
            AllowSetForegroundWindow(Process);
            SendMessageW(Hidden, WM_APP_ACTIVATE, 0, 0);
        }
    }
    else
    {
        Hidden = CreateWindowExW(0, INSTANCE_CLASS, INSTANCE_CLASS, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, Instance, NULL);
        if (Hidden)
            SetWindowLongPtrW(Hidden, GWLP_USERDATA, (LONG_PTR)Mixer);
        Result = DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_MIXER), NULL, MixerProcedure, (LPARAM)Mixer);
        if (Hidden)
            DestroyWindow(Hidden);
    }
    if (Mutex)
        CloseHandle(Mutex);
    return Result;
}

int WINAPI
wWinMain(HINSTANCE Module, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    MIXER Mixer = { 0 };
    INT_PTR Result = 0;
    HBRUSH FloodBrush;
    DWORD Anchor;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    Instance = Module;
    InitCommonControlsEx(&Controls);
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        return 1;
    FloodBrush = CreateSolidBrush(FLOOD_COLOR);
    RegisterWindowClass(L"TileListView", ListProcedure, (HBRUSH)(COLOR_WINDOW + 1));
    RegisterWindowClass(L"TileSled Window", DefWindowProcW, (HBRUSH)(COLOR_WINDOW + 1));
    RegisterWindowClass(L"Volume Flood", DefWindowProcW, FloodBrush);
    RegisterWindowClass(INSTANCE_CLASS, InstanceProcedure, NULL);

    Mixer.Flyout = CommandLine[0] == L'-' && (CommandLine[1] == L'f' || CommandLine[1] == L'F');
    Anchor = Mixer.Flyout ? wcstoul(CommandLine + 2, NULL, 10) : 0;
    Mixer.Anchor.x = GET_X_LPARAM(Anchor);
    Mixer.Anchor.y = GET_Y_LPARAM(Anchor);
    if (Mixer.Flyout)
    {
        if (!Anchor)
            GetCursorPos(&Mixer.Anchor);
        Result = DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_FLYOUT), NULL, MixerProcedure, (LPARAM)&Mixer);
    }
    if (!Mixer.Flyout || Mixer.OpenMixer)
    {
        ZeroMemory(&Mixer, sizeof(Mixer));
        Result = RunMixer(&Mixer);
    }
    DeleteObject(FloodBrush);
    CoUninitialize();
    return Result == -1;
}
