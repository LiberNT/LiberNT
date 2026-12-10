/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the initial selection of ChooseFont for face names missing from its list
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>

#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <stdio.h>

#define WM_READ_STATE (WM_APP + 1)

typedef struct
{
    LPCWSTR request;
    WCHAR substitute[LF_FACESIZE];
    WCHAR face[LF_FACESIZE + 16];
    WCHAR style[64];
    WCHAR size[16];
    WCHAR script[64];
    LRESULT face_sel;
    LRESULT request_index;
    LRESULT substitute_index;
    LRESULT style_sel;
    LRESULT script_sel;
    BOOL read;
} FONT_DIALOG_STATE;

static FONT_DIALOG_STATE g_state;

static const char *esc(LPCWSTR str)
{
    static char buf[8][256];
    static int n;
    char *out = buf[n++ % 8], *p = out;

    for (; *str && p < out + 240; str++)
    {
        if (*str >= 0x20 && *str < 0x7f)
            *p++ = (char)*str;
        else
            p += sprintf(p, "\\x%04x", *str);
    }
    *p = 0;
    return out;
}

static UINT_PTR CALLBACK hook_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_INITDIALOG)
    {
        PostMessageW(dlg, WM_READ_STATE, 0, 0);
    }
    else if (msg == WM_READ_STATE)
    {
        GetDlgItemTextW(dlg, cmb1, g_state.face, ARRAYSIZE(g_state.face));
        GetDlgItemTextW(dlg, cmb2, g_state.style, ARRAYSIZE(g_state.style));
        GetDlgItemTextW(dlg, cmb3, g_state.size, ARRAYSIZE(g_state.size));
        GetDlgItemTextW(dlg, cmb5, g_state.script, ARRAYSIZE(g_state.script));
        g_state.face_sel = SendDlgItemMessageW(dlg, cmb1, CB_GETCURSEL, 0, 0);
        g_state.request_index = SendDlgItemMessageW(dlg, cmb1, CB_FINDSTRINGEXACT, -1, (LPARAM)g_state.request);
        g_state.substitute_index = g_state.substitute[0] ?
            SendDlgItemMessageW(dlg, cmb1, CB_FINDSTRINGEXACT, -1, (LPARAM)g_state.substitute) : CB_ERR;
        g_state.style_sel = SendDlgItemMessageW(dlg, cmb2, CB_GETCURSEL, 0, 0);
        g_state.script_sel = SendDlgItemMessageW(dlg, cmb5, CB_GETCURSEL, 0, 0);
        g_state.read = TRUE;
        PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
    }
    return 0;
}

typedef struct
{
    BYTE CharSet;
    WCHAR Script[LF_FACESIZE];
} SCRIPT_LOOKUP;

static int CALLBACK find_script(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM param)
{
    SCRIPT_LOOKUP *lookup = (SCRIPT_LOOKUP *)param;
    const ENUMLOGFONTEXW *elf = (const ENUMLOGFONTEXW *)lf;

    if (lookup->CharSet == DEFAULT_CHARSET || lookup->CharSet == lf->lfCharSet)
    {
        lstrcpynW(lookup->Script, elf->elfScript, LF_FACESIZE);
        return 0;
    }
    return 1;
}

static void expected_script(LPCWSTR face, BYTE charset, WCHAR *script)
{
    SCRIPT_LOOKUP lookup = { charset };
    LOGFONTW lf = { 0 };
    HDC hdc = GetDC(NULL);

    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    EnumFontFamiliesExW(hdc, &lf, find_script, (LPARAM)&lookup, 0);
    ReleaseDC(NULL, hdc);
    lstrcpynW(script, lookup.Script, LF_FACESIZE);
}

static void check_dialog(int line, LPCWSTR face, int points, BYTE charset)
{
    CHOOSEFONTW cf = { sizeof(cf) };
    LOGFONTW lf = { 0 };
    HDC hdc = GetDC(NULL);
    LONG height = -MulDiv(points, GetDeviceCaps(hdc, LOGPIXELSY), 72);
    DWORD size;
    LRESULT expect_index;
    WCHAR expect_face[LF_FACESIZE], expect_size[16];

    ReleaseDC(NULL, hdc);
    ZeroMemory(&g_state, sizeof(g_state));
    g_state.request = face;
    size = sizeof(g_state.substitute);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes",
                     face, RRF_RT_REG_SZ, NULL, g_state.substitute, &size) != ERROR_SUCCESS)
        g_state.substitute[0] = 0;

    lf.lfHeight = height;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = charset;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    cf.lpLogFont = &lf;
    cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_ENABLEHOOK;
    cf.lpfnHook = hook_proc;
    ok_(__FILE__, line)(!ChooseFontW(&cf), "%s: ChooseFontW returned TRUE\n", esc(face));
    ok_(__FILE__, line)(CommDlgExtendedError() == 0, "%s: CommDlgExtendedError %lu\n", esc(face), CommDlgExtendedError());
    ok_(__FILE__, line)(g_state.read, "%s: dialog state was not read\n", esc(face));
    if (!g_state.read)
        return;

    expect_index = g_state.request_index != CB_ERR ? g_state.request_index : g_state.substitute_index;
    if (expect_index != CB_ERR && expect_index == g_state.request_index)
        lstrcpynW(expect_face, face, LF_FACESIZE);
    else if (expect_index != CB_ERR)
        lstrcpynW(expect_face, g_state.substitute, LF_FACESIZE);
    else
        expect_face[0] = 0;
    swprintf(expect_size, ARRAYSIZE(expect_size), L"%d", points);

    trace("%s: substitute '%s', face '%s', style '%s', size '%s', script '%s'\n", esc(face), esc(g_state.substitute),
          esc(g_state.face), esc(g_state.style), esc(g_state.size), esc(g_state.script));
    ok_(__FILE__, line)(g_state.face_sel == expect_index, "%s: face selection %Id, expected %Id\n",
                        esc(face), (ptrdiff_t)g_state.face_sel, (ptrdiff_t)expect_index);
    ok_(__FILE__, line)(!lstrcmpW(g_state.face, expect_face), "%s: face '%s', expected '%s'\n",
                        esc(face), esc(g_state.face), esc(expect_face));
    ok_(__FILE__, line)(g_state.style_sel == 0, "%s: style selection %Id\n", esc(face), (ptrdiff_t)g_state.style_sel);
    ok_(__FILE__, line)(g_state.style[0] != 0, "%s: style is empty\n", esc(face));
    ok_(__FILE__, line)(!lstrcmpW(g_state.size, expect_size), "%s: size '%s', expected '%s'\n",
                        esc(face), esc(g_state.size), esc(expect_size));
    if (expect_index == CB_ERR)
    {
        ok_(__FILE__, line)(g_state.script_sel == CB_ERR, "%s: script selection %Id\n", esc(face), (ptrdiff_t)g_state.script_sel);
        ok_(__FILE__, line)(!g_state.script[0], "%s: script '%s'\n", esc(face), esc(g_state.script));
    }
    else
    {
        WCHAR expect_script[LF_FACESIZE];

        expected_script(expect_face, charset, expect_script);
        ok_(__FILE__, line)(expect_script[0] && !lstrcmpW(g_state.script, expect_script), "%s: script '%s', expected '%s'\n",
                            esc(face), esc(g_state.script), esc(expect_script));
    }
    ok_(__FILE__, line)(!lstrcmpW(lf.lfFaceName, face), "%s: lfFaceName changed to '%s'\n",
                        esc(face), esc(lf.lfFaceName));
}

START_TEST(ChooseFont)
{
    check_dialog(__LINE__, L"Arial", 11, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"Arial", 14, ANSI_CHARSET);
    check_dialog(__LINE__, L"LiberNT No Such Font", 11, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"LiberNT No Such Font", 14, SHIFTJIS_CHARSET);
    check_dialog(__LINE__, L"Helv", 11, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"MS Shell Dlg", 11, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"MS Shell Dlg 2", 11, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"MS Gothic", 14, DEFAULT_CHARSET);
    check_dialog(__LINE__, L"\xff2d\xff33 \x30b4\x30b7\x30c3\x30af", 11, SHIFTJIS_CHARSET);
}
