/*
 * PROJECT:     LiberNT Shell Frame
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Fluent UI System Icons for menu items
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>

#ifdef __cplusplus
namespace ShellFrame
{

BOOL SetMenuGlyph(HMENU menu, UINT item, BOOL byPosition, LPCWSTR name);
BOOL SetMenuVerbGlyph(HMENU menu, UINT item, BOOL byPosition, LPCWSTR verb);

}

extern "C"
{
#endif

VOID WINAPI ShellFrameSetWindowMenuGlyphs(HWND window, HMENU menu, BOOL windowMenu);

#ifdef __cplusplus
}
#endif
