/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list for riched20
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_CallerDC(void);
extern void func_CharFormatUndo(void);
extern void func_ClipboardLifetime(void);
extern void func_ContextMenu(void);
extern void func_EditStyle(void);
extern void func_ExtendedClasses(void);
extern void func_FontTable(void);
extern void func_SelectionLimit(void);
extern void func_SelectionScroll(void);
extern void func_Zoom(void);

const struct test winetest_testlist[] =
{
    { "CallerDC", func_CallerDC },
    { "CharFormatUndo", func_CharFormatUndo },
    { "ClipboardLifetime", func_ClipboardLifetime },
    { "ContextMenu", func_ContextMenu },
    { "EditStyle", func_EditStyle },
    { "ExtendedClasses", func_ExtendedClasses },
    { "FontTable", func_FontTable },
    { "SelectionLimit", func_SelectionLimit },
    { "SelectionScroll", func_SelectionScroll },
    { "Zoom", func_Zoom },

    { 0, 0 }
};
