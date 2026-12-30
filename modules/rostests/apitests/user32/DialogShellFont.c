/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the typeface a dialog uses for DS_SHELLFONT templates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#pragma pack(push, 2)
typedef struct _FONT_TEMPLATE
{
    DLGTEMPLATE Template;
    WORD Menu;
    WORD Class;
    WORD Title;
    WORD PointSize;
    WCHAR FaceName[32];
} FONT_TEMPLATE;

typedef struct _FONT_TEMPLATE_EX
{
    WORD DlgVer;
    WORD Signature;
    DWORD HelpId;
    DWORD ExStyle;
    DWORD Style;
    WORD Items;
    short x, y, cx, cy;
    WORD Menu;
    WORD Class;
    WORD Title;
    WORD PointSize;
    WORD Weight;
    BYTE Italic;
    BYTE CharSet;
    WCHAR FaceName[32];
} FONT_TEMPLATE_EX;
#pragma pack(pop)

static
INT_PTR
CALLBACK
DialogProc(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    return FALSE;
}

static
VOID
CheckFace(
    _In_ HWND Dialog,
    _In_ PCWSTR Expected,
    _In_ DWORD Style,
    _In_ PCWSTR Requested,
    _In_ BOOL Extended)
{
    LOGFONTW Font = { 0 };
    HFONT Handle;

    ok(Dialog != NULL, "Creating the dialog failed with %lu\n", GetLastError());
    if (!Dialog)
        return;
    Handle = (HFONT)SendMessageW(Dialog, WM_GETFONT, 0, 0);
    ok(Handle != NULL, "The dialog has no font\n");
    if (Handle)
    {
        ok(GetObjectW(Handle, sizeof(Font), &Font) != 0, "GetObjectW failed\n");
        ok(!wcscmp(Font.lfFaceName, Expected), "Style 0x%lx with '%ls' (extended %d) uses '%ls', expected '%ls'\n",
           Style, Requested, Extended, Font.lfFaceName, Expected);
    }
    DestroyWindow(Dialog);
}

static
VOID
TestFace(
    _In_ DWORD Style,
    _In_ PCWSTR Requested,
    _In_ PCWSTR Expected)
{
    FONT_TEMPLATE Template = { { WS_POPUP | Style, 0, 0, 0, 0, 100, 50 }, 0, 0, 0, 8 };
    FONT_TEMPLATE_EX TemplateEx = { 1, 0xFFFF, 0, 0, WS_POPUP | Style, 0, 0, 0, 100, 50, 0, 0, 0, 8, FW_NORMAL,
                                    FALSE, DEFAULT_CHARSET };

    wcscpy(Template.FaceName, Requested);
    wcscpy(TemplateEx.FaceName, Requested);
    CheckFace(CreateDialogIndirectParamW(GetModuleHandleW(NULL), &Template.Template, NULL, DialogProc, 0), Requested,
              Style, Requested, FALSE);
    CheckFace(CreateDialogIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)&TemplateEx, NULL, DialogProc, 0),
              Expected, Style, Requested, TRUE);
}

START_TEST(DialogShellFont)
{
    TestFace(DS_SHELLFONT, L"MS Shell Dlg", L"MS Shell Dlg 2");
    TestFace(DS_SETFONT, L"MS Shell Dlg", L"MS Shell Dlg");
    TestFace(DS_SHELLFONT, L"Tahoma", L"Tahoma");
    TestFace(DS_SHELLFONT, L"ms shell dlg", L"MS Shell Dlg 2");
}
