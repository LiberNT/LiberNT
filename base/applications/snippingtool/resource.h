/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Resource, command, menu, dialog, hotkey, and public icon IDs
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * NOTE ON PUBLIC ICON RESOURCES:
 *   All Papirus multi-resolution .ico assets below are embedded as standard
 *   public Win32 RT_GROUP_ICON / RT_ICON resources inside snippingtool.exe
 *   so external tools (such as ResourceExtractor) and other LiberNT utilities
 *   can inspect or reuse them directly.
 */

#pragma once

/* Application icon (Papirus applets-screenshooter: 16, 22, 24, 32, 48, 64) */
#define IDI_SNIPPINGTOOL        100

/* Toolbar commands */
#define CMD_NEW                 101
#define CMD_MODE                102
#define CMD_DELAY               103
#define CMD_PEN                 104
#define CMD_HIGHLIGHTER         105
#define CMD_ERASER              106
#define CMD_UNDO                107
#define CMD_CLEAR               108
#define CMD_OPTIONS             109
#define CMD_COPY                110
#define CMD_SAVE                111

/* Mode popup menu items */
#define IDM_MODE_RECT           201
#define IDM_MODE_FREEFORM       202
#define IDM_MODE_WINDOW         203

/* Delay popup menu items */
#define IDM_DELAY_NONE          300
#define IDM_DELAY_1S            301
#define IDM_DELAY_2S            302
#define IDM_DELAY_3S            303
#define IDM_DELAY_4S            304
#define IDM_DELAY_5S            305
#define IDM_DELAY_CUSTOM        310

/* Dialog controls */
#define IDC_DELAY_EDIT          401

/* Global system-wide hotkey IDs (passed to RegisterHotKey / WM_HOTKEY) */
#define HOTKEY_IMAGE_SNIP       1   /* Win + Shift + S : Capture image snip          */
#define HOTKEY_VIDEO_SNIP       2   /* Win + Shift + R : Capture video snip (stub)   */
#define HOTKEY_PRINTSCREEN      3   /* Print Screen    : Full screen to clipboard    */

/* Public Light-mode Papirus icon resources (dark glyphs for light surfaces) */
#define IDI_LIGHT_BASE          1000
#define IDI_LIGHT_SCISSORS      1001
#define IDI_LIGHT_MODE_RECT     1002
#define IDI_LIGHT_MODE_FREEFORM 1003
#define IDI_LIGHT_MODE_WINDOW   1004
#define IDI_LIGHT_CLOCK         1005
#define IDI_LIGHT_PEN           1006
#define IDI_LIGHT_HIGHLIGHTER   1007
#define IDI_LIGHT_ERASER        1008
#define IDI_LIGHT_UNDO          1009
#define IDI_LIGHT_TRASH         1010
#define IDI_LIGHT_OPTIONS       1011
#define IDI_LIGHT_COPY          1012
#define IDI_LIGHT_SAVE          1013
#define IDI_LIGHT_CHEV_D        1014
#define IDI_LIGHT_CHECK         1015
#define IDI_LIGHT_CLOSE         1016
#define IDI_LIGHT_BACK          1017

/* Public Dark-mode Papirus icon resources (light glyphs for dark surfaces) */
#define IDI_DARK_BASE           2000
#define IDI_DARK_SCISSORS       2001
#define IDI_DARK_MODE_RECT      2002
#define IDI_DARK_MODE_FREEFORM  2003
#define IDI_DARK_MODE_WINDOW    2004
#define IDI_DARK_CLOCK          2005
#define IDI_DARK_PEN            2006
#define IDI_DARK_HIGHLIGHTER    2007
#define IDI_DARK_ERASER         2008
#define IDI_DARK_UNDO           2009
#define IDI_DARK_TRASH          2010
#define IDI_DARK_OPTIONS        2011
#define IDI_DARK_COPY           2012
#define IDI_DARK_SAVE           2013
#define IDI_DARK_CHEV_D         2014
#define IDI_DARK_CHECK          2015
#define IDI_DARK_CLOSE          2016
#define IDI_DARK_BACK           2017
