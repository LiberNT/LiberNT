/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The list of windows one SetWindowPos places: the window and its owner tree
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _W32K_PLACEMENT
{
    PW32K_WINDOW Window;
    W32K_THREAD_LOCK Lock;
    WINDOWPOS Pos;
    RECT NewWindow;
    RECT NewClient;
    /* The part of the window that keeps its pixels: its new place, then its old one, relative to the parent */
    RECT Valid[2];
    RECT OldClient;
    POINT OldPosition;
    UINT AskedFlags;
    /* HWND_TOPMOST or HWND_NOTOPMOST for a window the move takes to that band, NULL for one that stays in its own */
    HWND Band;
    /* Where the window goes; the messages name ToldAfter instead */
    HWND PlaceAfter;
    HWND ToldAfter;
    BOOLEAN Requested;
    BOOLEAN Chained;
    BOOLEAN TellTop;
    BOOLEAN Active;
    BOOLEAN Reordered;
    BOOLEAN KeepsBits;
    /* The move does not activate the window, whatever its flags say */
    BOOLEAN Passive;
    /* The frame is calculated and painted once more after the window heard of the change */
    BOOLEAN RefreshFrame;
    /* The DPI of the monitor the move takes the window to, 0 when it stays at its own, and its size at that DPI */
    ULONG NewDpi;
    SIZE DpiSize;
} W32K_PLACEMENT, *PW32K_PLACEMENT;

ULONG W32kPlacementDpi(_In_ PW32K_WINDOW Window, _In_ const RECT *Rect);
SIZE W32kAskDpiScaledSize(_In_ PW32K_WINDOW Window, _In_ ULONG Dpi, _In_ LONG Width, _In_ LONG Height);

typedef enum _W32K_DPI_CHANGE
{
    W32K_DPI_KEEP_SIZE,
    W32K_DPI_RESIZE,
    W32K_DPI_MINIMIZED
} W32K_DPI_CHANGE;

VOID W32kChangeWindowDpi(_Inout_ PW32K_WINDOW Window, _In_ ULONG Dpi, _In_ const SIZE *Size, _In_ W32K_DPI_CHANGE Change);
ULONG W32kPlacementLimit(_In_ PW32K_WINDOW Window, _In_ UINT Flags);
ULONG W32kPlanPlacement(_Out_writes_(Capacity) PW32K_PLACEMENT List, _In_ ULONG Capacity, _In_ PW32K_WINDOW Window, _In_ const WINDOWPOS *Pos,
                        _In_ BOOLEAN Passive);
HWND W32kToldInsertAfter(_In_ PW32K_WINDOW Window, _In_opt_ HWND After, _In_ UINT Flags);
BOOLEAN W32kIsActiveWindow(_In_ PW32K_WINDOW Window);
BOOLEAN W32kPlacementActivates(_In_ PW32K_WINDOW Window, _In_ UINT Flags);
BOOLEAN W32kIsImeLikeWindow(_In_ PW32K_WINDOW Window);
PW32K_WINDOW W32kImeOwner(_In_ PW32K_WINDOW Window);
VOID W32kBringImeWindows(_In_ PW32K_WINDOW Window);
