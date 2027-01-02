/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Graphical boot menu interface and the firmware services it uses
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <bmui.h>

#define KEY_VOLUME_UP   0x100
#define KEY_VOLUME_DOWN 0x101

#define GUI_MAX_ENTRIES 16

/* A mouse, a pen or a finger, in pixels of the screen */
typedef struct _GUI_POINTER
{
    ULONG X;
    ULONG Y;
    LONG Wheel;
    BOOLEAN LeftButton;
    BOOLEAN RightButton;
    BOOLEAN Absolute;
} GUI_POINTER, *PGUI_POINTER;

typedef enum
{
    GuiIconNone,
    GuiIconLiberNT,
    GuiIconDesktop,
    GuiIconImage
} GUI_ICON;

typedef struct _UI_IMAGE
{
    ULONG Width;
    ULONG Height;
    PULONG Pixels;
} UI_IMAGE, *PUI_IMAGE;

typedef struct _GUI_MENU GUI_MENU, *PGUI_MENU;

/* Sees the extended keys first. TRUE when it has used the key, and may have drawn over the menu. */
typedef BOOLEAN GUI_MENU_KEY(_In_ PGUI_MENU Menu, _In_ ULONG Key);

/* Does one step of background work. TRUE while there is more to do; Changed when the items are others now. */
typedef BOOLEAN GUI_MENU_WORK(_Inout_ PGUI_MENU Menu, _Out_ PBOOLEAN Changed);

struct _GUI_MENU
{
    PCSTR Title;
    PCSTR Hint;

    /* The arrays have Count elements each and all but Names are optional. An item without a name is left out. */
    PCSTR *Names;
    PCSTR const *Descriptions;
    const GUI_ICON *Icons;
    const UI_IMAGE *const *Images;
    ULONG Count;

    /* The item to start on, and afterwards the one that was chosen */
    ULONG Selected;

    /* Seconds until the selected item is chosen, or -1 to wait for the user */
    LONG TimeOut;

    /* Whether the user can leave the menu without choosing */
    BOOLEAN CanLeave;

    GUI_MENU_KEY *OnKey;
    GUI_MENU_WORK *OnIdle;
};

/* Set while the logo of the firmware is on the screen, with only a countdown drawn over it */
extern BOOLEAN GuiKeepFirmwareScreen;

BOOLEAN
GuiOpen(VOID);

VOID
GuiClose(VOID);

VOID
GuiShowFirmwareLogo(VOID);

BOOLEAN
GuiRunMenu(
    _Inout_ PGUI_MENU Menu);

VOID
GuiShowMessage(
    _In_ PCSTR Message);

BOOLEAN
GuiEditText(
    _In_ PCSTR Prompt,
    _Inout_updates_z_(Size) PCHAR Text,
    _In_ ULONG Size);

ULONG
GuiClockSecond(VOID);

VOID
FwVideoSync(VOID);

VOID
FwIdle(VOID);

BOOLEAN
FwGetPointerState(
    ULONG Width,
    ULONG Height,
    PGUI_POINTER State);

BOOLEAN
FwSetInputTimer(
    ULONG Milliseconds);

BOOLEAN
FwInputTimerExpired(VOID);

BOOLEAN
FwFirmwareSetupSupported(VOID);

VOID
FwBootToFirmware(VOID);

VOID
Reboot(VOID);
