/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window that reaches a slow folder while the user waits in the place of the folder
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LNT_CREATE_FOLDER_GATE_ENTRY "LntCreateFolderGate"

/* The folder answers. The window is hidden again. */
typedef void (WINAPI *PLNT_FOLDER_REACHED)(PVOID Context, PCIDLIST_ABSOLUTE Folder);

/* A hidden child of explorerframe.dll. It shows itself where the folder takes long or fails, and is placed by its owner. */
EXTERN_C HWND WINAPI LntCreateFolderGate(HWND Parent, PLNT_FOLDER_REACHED Reached, PVOID Context);
typedef HWND (WINAPI *PLNT_CREATE_FOLDER_GATE)(HWND Parent, PLNT_FOLDER_REACHED Reached, PVOID Context);

/* wParam: a PCIDLIST_ABSOLUTE or NULL, lParam: otherwise the path of the folder; TRUE where the callback will follow */
#define LNT_GATE_REACH (WM_USER + 1)
/* nobody waits for the folder any more; TRUE where somebody did */
#define LNT_GATE_LEAVE (WM_USER + 2)
/* TRUE while a folder is awaited, or could not be reached and is still shown as such */
#define LNT_GATE_BUSY (WM_USER + 3)
