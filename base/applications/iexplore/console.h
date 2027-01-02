/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The console: messages and errors of the page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WM_WB_CONSOLE (WM_APP + 4)

HWND ConsoleCreate(HINSTANCE Module, HWND Main, int Id, HFONT Font, int Dpi);
void ConsoleAdd(ULONG Level, PCWSTR Text);
void ConsoleClear(void);
int ConsoleHeight(void);
void ConsoleToggle(void);
BOOL ConsoleFilter(const MSG *Message);
