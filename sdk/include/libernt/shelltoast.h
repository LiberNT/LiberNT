/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Messages between the notification platform and the shell that shows its pop-ups
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define SHELL_TOAST_SHOW 0x4C545331
#define SHELL_TOAST_CLOSE 0x4C545332
#define SHELL_TOAST_RESULT 0x4C545333

#define SHELL_TOAST_KEY_LENGTH 33

typedef enum _SHELL_TOAST_OUTCOME
{
    ShellToastTimedOut = 1,
    ShellToastClosed,
    ShellToastActivated
} SHELL_TOAST_OUTCOME;

typedef struct _SHELL_TOAST_SHOW_DATA
{
    ULONG64 Reply;
    WCHAR Key[SHELL_TOAST_KEY_LENGTH];
    INT IconIndex;
    WCHAR IconPath[MAX_PATH];
    WCHAR App[128];
    WCHAR Title[128];
    WCHAR Text[1024];
} SHELL_TOAST_SHOW_DATA;

typedef struct _SHELL_TOAST_KEY_DATA
{
    WCHAR Key[SHELL_TOAST_KEY_LENGTH];
    ULONG Outcome;
} SHELL_TOAST_KEY_DATA;
