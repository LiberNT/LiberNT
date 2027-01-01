/*
 * PROJECT:     LiberNT regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Standard-control gallery and UI Automation tree dumper
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <initguid.h>
#include <uiautomation.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const WCHAR gallery_title[] = L"LiberNT UIA Control Gallery";
static const WCHAR gallery_class[] = L"LiberNTUIAControlGallery";
static const WCHAR gallery_selftest_class[] = L"LiberNTUIAControlGallerySelftest";

static HWND add_control(HWND parent, const WCHAR *class_name, const WCHAR *text, DWORD style,
        int x, int y, int width, int height, int id, DWORD exstyle)
{
    HWND control = CreateWindowExW(exstyle, class_name, text, WS_CHILD | WS_VISIBLE | style,
            x, y, width, height, parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);

    if (control)
        SendMessageW(control, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return control;
}

static void populate_listview(HWND listview)
{
    static const WCHAR *columns[] = {L"Name", L"State", L"Value"};
    static const WCHAR *rows[][3] = {
        {L"Alpha", L"Ready", L"10"},
        {L"Beta", L"Selected", L"20"},
        {L"Gamma", L"Disabled", L"30"},
    };
    LVCOLUMNW column;
    LVITEMW item;
    unsigned int i;

    memset(&column, 0, sizeof(column));
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    column.cx = 86;
    for (i = 0; i < ARRAYSIZE(columns); i++)
    {
        column.pszText = (WCHAR *)columns[i];
        column.iSubItem = i;
        SendMessageW(listview, LVM_INSERTCOLUMNW, i, (LPARAM)&column);
    }

    memset(&item, 0, sizeof(item));
    item.mask = LVIF_TEXT | LVIF_STATE;
    for (i = 0; i < ARRAYSIZE(rows); i++)
    {
        item.iItem = i;
        item.iSubItem = 0;
        item.pszText = (WCHAR *)rows[i][0];
        item.state = i == 1 ? LVIS_SELECTED : 0;
        item.stateMask = LVIS_SELECTED;
        SendMessageW(listview, LVM_INSERTITEMW, 0, (LPARAM)&item);
        SendMessageW(listview, LVM_SETITEMTEXTW, i, (LPARAM)&(LVITEMW){
                .iSubItem = 1, .pszText = (WCHAR *)rows[i][1]});
        SendMessageW(listview, LVM_SETITEMTEXTW, i, (LPARAM)&(LVITEMW){
                .iSubItem = 2, .pszText = (WCHAR *)rows[i][2]});
    }
}

static void populate_treeview(HWND treeview)
{
    TVINSERTSTRUCTW insert;
    HTREEITEM root, child;

    memset(&insert, 0, sizeof(insert));
    insert.hParent = TVI_ROOT;
    insert.hInsertAfter = TVI_LAST;
    insert.item.mask = TVIF_TEXT | TVIF_STATE;
    insert.item.stateMask = TVIS_EXPANDED;
    insert.item.state = TVIS_EXPANDED;
    insert.item.pszText = L"Gallery root";
    root = (HTREEITEM)SendMessageW(treeview, TVM_INSERTITEMW, 0, (LPARAM)&insert);

    insert.hParent = root;
    insert.item.state = 0;
    insert.item.pszText = L"First branch";
    child = (HTREEITEM)SendMessageW(treeview, TVM_INSERTITEMW, 0, (LPARAM)&insert);
    insert.hParent = child;
    insert.item.pszText = L"Leaf";
    SendMessageW(treeview, TVM_INSERTITEMW, 0, (LPARAM)&insert);
    insert.hParent = root;
    insert.item.pszText = L"Second branch";
    SendMessageW(treeview, TVM_INSERTITEMW, 0, (LPARAM)&insert);
}

static void populate_toolbar(HWND toolbar)
{
    TBBUTTON buttons[3];
    int bitmap;

    SendMessageW(toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    bitmap = (int)SendMessageW(toolbar, TB_ADDBITMAP, 0, (LPARAM)&(TBADDBITMAP){HINST_COMMCTRL, IDB_STD_SMALL_COLOR});
    memset(buttons, 0, sizeof(buttons));
    buttons[0].iBitmap = bitmap + STD_FILENEW;
    buttons[0].idCommand = 4001;
    buttons[0].fsState = TBSTATE_ENABLED;
    buttons[0].fsStyle = BTNS_BUTTON;
    buttons[1].iBitmap = bitmap + STD_FILEOPEN;
    buttons[1].idCommand = 4002;
    buttons[1].fsState = TBSTATE_ENABLED;
    buttons[1].fsStyle = BTNS_BUTTON;
    buttons[2].iBitmap = bitmap + STD_HELP;
    buttons[2].idCommand = 4003;
    buttons[2].fsState = TBSTATE_ENABLED;
    buttons[2].fsStyle = BTNS_BUTTON;
    SendMessageW(toolbar, TB_ADDBUTTONSW, ARRAYSIZE(buttons), (LPARAM)buttons);
    SendMessageW(toolbar, TB_AUTOSIZE, 0, 0);
}

static unsigned int create_gallery_controls(HWND parent)
{
    static const WCHAR *list_items[] = {L"Alpha", L"Beta", L"Gamma", L"Delta"};
    INITCOMMONCONTROLSEX classes = {sizeof(classes), ICC_WIN95_CLASSES | ICC_USEREX_CLASSES |
            ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_TAB_CLASSES | ICC_UPDOWN_CLASS |
            ICC_BAR_CLASSES | ICC_PROGRESS_CLASS | ICC_DATE_CLASSES | ICC_HOTKEY_CLASS |
            ICC_INTERNET_CLASSES | ICC_LINK_CLASS | ICC_STANDARD_CLASSES};
    SCROLLINFO scroll = {sizeof(scroll)};
    SYSTEMTIME fixed_time = {0};
    HMODULE rich_edit;
    unsigned int failures = 0;
    HWND control, listview, treeview, status;
    int parts[2] = {150, -1};
    int i;

    InitCommonControlsEx(&classes);
    rich_edit = LoadLibraryW(L"riched20.dll");

#define REQUIRE(control) do { if (!(control)) failures++; } while (0)
    REQUIRE(add_control(parent, L"Static", L"Static label", SS_LEFT, 10, 10, 170, 22, 1001, 0));
    REQUIRE(add_control(parent, L"Button", L"Push button", BS_PUSHBUTTON, 10, 40, 110, 28, 1002, 0));
    control = add_control(parent, L"Button", L"Check box", BS_AUTOCHECKBOX, 10, 74, 110, 24, 1003, 0);
    REQUIRE(control);
    SendMessageW(control, BM_SETCHECK, BST_CHECKED, 0);
    control = add_control(parent, L"Button", L"Radio one", BS_AUTORADIOBUTTON | WS_GROUP, 10, 104, 110, 24, 1004, 0);
    REQUIRE(control);
    SendMessageW(control, BM_SETCHECK, BST_CHECKED, 0);
    REQUIRE(add_control(parent, L"Button", L"Radio two", BS_AUTORADIOBUTTON, 10, 130, 110, 24, 1005, 0));
    REQUIRE(add_control(parent, L"Button", L"Group box", BS_GROUPBOX, 10, 162, 190, 66, 1006, 0));
    REQUIRE(add_control(parent, L"Button", L"Split button", BS_SPLITBUTTON, 24, 184, 130, 28, 1007, 0));

    control = add_control(parent, L"Edit", L"Editable text", ES_AUTOHSCROLL, 10, 244, 190, 24, 1008, WS_EX_CLIENTEDGE);
    REQUIRE(control);
    control = add_control(parent, L"Edit", L"Read only text", ES_AUTOHSCROLL | ES_READONLY, 10, 274, 190, 24, 1009, WS_EX_CLIENTEDGE);
    REQUIRE(control);
    control = add_control(parent, L"Edit", L"secret", ES_PASSWORD, 10, 304, 190, 24, 1010, WS_EX_CLIENTEDGE);
    REQUIRE(control);
    control = add_control(parent, L"Edit", L"Line one\r\nLine two\r\nLine three", ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
            10, 334, 190, 78, 1011, WS_EX_CLIENTEDGE);
    REQUIRE(control);

    control = add_control(parent, L"ScrollBar", L"", SBS_HORZ, 10, 424, 190, 18, 1012, 0);
    REQUIRE(control);
    scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    scroll.nMin = -20;
    scroll.nMax = 100;
    scroll.nPage = 20;
    scroll.nPos = 27;
    SendMessageW(control, SBM_SETSCROLLINFO, TRUE, (LPARAM)&scroll);
    REQUIRE(add_control(parent, HOTKEY_CLASSW, L"", 0, 10, 452, 190, 24, 1013, 0));

    control = add_control(parent, L"ListBox", L"", LBS_NOTIFY | WS_VSCROLL | WS_BORDER, 230, 10, 160, 100, 1014, 0);
    REQUIRE(control);
    for (i = 0; i < ARRAYSIZE(list_items); i++)
        SendMessageW(control, LB_ADDSTRING, 0, (LPARAM)list_items[i]);
    SendMessageW(control, LB_SETCURSEL, 1, 0);

    control = add_control(parent, L"ListBox", L"", LBS_NOTIFY | LBS_MULTIPLESEL | WS_VSCROLL | WS_BORDER,
            230, 122, 160, 100, 1015, 0);
    REQUIRE(control);
    for (i = 0; i < ARRAYSIZE(list_items); i++)
        SendMessageW(control, LB_ADDSTRING, 0, (LPARAM)list_items[i]);
    SendMessageW(control, LB_SETSEL, TRUE, 1);
    SendMessageW(control, LB_SETSEL, TRUE, 2);

    control = add_control(parent, L"ComboBox", L"", CBS_DROPDOWN | WS_VSCROLL, 230, 236, 160, 120, 1016, 0);
    REQUIRE(control);
    for (i = 0; i < ARRAYSIZE(list_items); i++)
        SendMessageW(control, CB_ADDSTRING, 0, (LPARAM)list_items[i]);
    SendMessageW(control, CB_SETCURSEL, 1, 0);

    control = add_control(parent, L"ComboBox", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 230, 266, 160, 120, 1017, 0);
    REQUIRE(control);
    for (i = 0; i < ARRAYSIZE(list_items); i++)
        SendMessageW(control, CB_ADDSTRING, 0, (LPARAM)list_items[i]);
    SendMessageW(control, CB_SETCURSEL, 2, 0);

    REQUIRE(add_control(parent, L"Edit", L"42", ES_AUTOHSCROLL, 230, 302, 90, 24, 1032, WS_EX_CLIENTEDGE));
    control = add_control(parent, UPDOWN_CLASSW, L"", UDS_AUTOBUDDY | UDS_SETBUDDYINT | UDS_ALIGNRIGHT,
            320, 302, 24, 24, 1018, 0);
    REQUIRE(control);
    SendMessageW(control, UDM_SETRANGE32, -20, 100);
    SendMessageW(control, UDM_SETPOS32, 0, 27);

    control = add_control(parent, TRACKBAR_CLASSW, L"", TBS_AUTOTICKS, 230, 336, 160, 32, 1019, 0);
    REQUIRE(control);
    SendMessageW(control, TBM_SETRANGEMIN, FALSE, -20);
    SendMessageW(control, TBM_SETRANGEMAX, FALSE, 100);
    SendMessageW(control, TBM_SETPOS, TRUE, 27);

    control = add_control(parent, PROGRESS_CLASSW, L"", 0, 230, 376, 160, 22, 1020, 0);
    REQUIRE(control);
    SendMessageW(control, PBM_SETRANGE32, -20, 100);
    SendMessageW(control, PBM_SETPOS, 32, 0);

    control = add_control(parent, DATETIMEPICK_CLASSW, L"", DTS_SHORTDATEFORMAT, 230, 410, 160, 24, 1021, 0);
    REQUIRE(control);
    fixed_time.wYear = 2020;
    fixed_time.wMonth = 5;
    fixed_time.wDay = 6;
    fixed_time.wHour = 7;
    fixed_time.wMinute = 8;
    fixed_time.wSecond = 9;
    SendMessageW(control, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&fixed_time);

    control = add_control(parent, WC_IPADDRESSW, L"", 0, 230, 444, 160, 24, 1022, 0);
    REQUIRE(control);
    SendMessageW(control, IPM_SETADDRESS, 0, MAKEIPADDRESS(192, 168, 1, 42));
    REQUIRE(add_control(parent, WC_LINK, L"<a href=\"https://www.libernt.org\">LiberNT link</a>", 0,
            230, 478, 180, 22, 1023, 0));

    listview = add_control(parent, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | WS_BORDER,
            430, 10, 280, 134, 1024, 0);
    REQUIRE(listview);
    if (listview)
        populate_listview(listview);

    treeview = add_control(parent, WC_TREEVIEWW, L"", TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | WS_BORDER,
            430, 156, 280, 134, 1025, 0);
    REQUIRE(treeview);
    if (treeview)
        populate_treeview(treeview);

    control = add_control(parent, WC_TABCONTROLW, L"", 0, 430, 304, 280, 82, 1026, 0);
    REQUIRE(control);
    for (i = 0; i < 2; i++)
    {
        TCITEMW tab = {0};
        tab.mask = TCIF_TEXT;
        tab.pszText = i ? L"Second tab" : L"First tab";
        SendMessageW(control, TCM_INSERTITEMW, i, (LPARAM)&tab);
    }

    control = add_control(parent, WC_HEADERW, L"", 0, 430, 398, 280, 24, 1027, 0);
    REQUIRE(control);
    for (i = 0; i < 2; i++)
    {
        HDITEMW header = {0};
        header.mask = HDI_TEXT | HDI_WIDTH;
        header.cxy = 120;
        header.pszText = i ? L"Right" : L"Left";
        SendMessageW(control, HDM_INSERTITEMW, i, (LPARAM)&header);
    }

    control = add_control(parent, TOOLBARCLASSNAMEW, L"", TBSTYLE_FLAT | TBSTYLE_TOOLTIPS,
            430, 432, 280, 30, 1028, 0);
    REQUIRE(control);
    if (control)
        populate_toolbar(control);

    control = add_control(parent, MONTHCAL_CLASSW, L"", 0, 430, 474, 225, 170, 1029, 0);
    REQUIRE(control);
    SendMessageW(control, MCM_SETCURSEL, 0, (LPARAM)&fixed_time);

    if (rich_edit)
    {
        control = add_control(parent, L"RichEdit20W", L"Rich text", ES_MULTILINE | WS_VSCROLL,
                10, 486, 380, 70, 1030, WS_EX_CLIENTEDGE);
        REQUIRE(control);
    }

    status = add_control(parent, STATUSCLASSNAMEW, L"", SBARS_SIZEGRIP, 0, 0, 0, 0, 1031, 0);
    REQUIRE(status);
    if (status)
    {
        SendMessageW(status, SB_SETPARTS, ARRAYSIZE(parts), (LPARAM)parts);
        SendMessageW(status, SB_SETTEXTW, 0, (LPARAM)L"Gallery ready");
        SendMessageW(status, SB_SETTEXTW, 1, (LPARAM)L"UIA");
    }
#undef REQUIRE
    return failures;
}

static LRESULT CALLBACK gallery_wndproc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_DESTROY)
    {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static int write_marker(const WCHAR *path, const WCHAR *text)
{
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written;

    if (file == INVALID_HANDLE_VALUE)
        return 0;
    WriteFile(file, text, lstrlenW(text) * sizeof(WCHAR), &written, NULL);
    CloseHandle(file);
    return 1;
}

static HWND create_gallery_window(const WCHAR *class_name, int *failures)
{
    WNDCLASSW cls = {0};
    HWND window;

    cls.lpfnWndProc = gallery_wndproc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = class_name;
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        fprintf(stderr, "gallery RegisterClass failed %lu\n", GetLastError());
        return NULL;
    }

    window = CreateWindowExW(0, class_name, gallery_title, WS_OVERLAPPEDWINDOW,
            80, 80, 740, 720, NULL, NULL, cls.hInstance, NULL);
    if (!window)
    {
        fprintf(stderr, "gallery CreateWindow failed %lu\n", GetLastError());
        return NULL;
    }
    *failures = create_gallery_controls(window);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    return window;
}

static int spawn_detached(int argc, LPWSTR *argv)
{
    WCHAR module[MAX_PATH];
    WCHAR command[2048];
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    size_t used, i;

    if (!GetModuleFileNameW(NULL, module, ARRAYSIZE(module)))
    {
        fprintf(stderr, "detached GetModuleFileName failed %lu\n", GetLastError());
        return 2;
    }
    if (swprintf(command, ARRAYSIZE(command), L"\"%s\"", module) < 0)
        return 2;
    used = lstrlenW(command);
    for (i = 2; i < (size_t)argc; i++)
    {
        size_t arglen = lstrlenW(argv[i]);

        if (used + arglen + 4 >= ARRAYSIZE(command))
        {
            fprintf(stderr, "detached command line too long\n");
            return 2;
        }
        command[used++] = ' ';
        command[used++] = '"';
        lstrcpyW(command + used, argv[i]);
        used += arglen;
        command[used++] = '"';
        command[used] = 0;
    }

    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    memset(&process, 0, sizeof(process));
    if (!CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        fprintf(stderr, "detached CreateProcess failed %lu\n", GetLastError());
        return 5;
    }
    printf("DETACHED_PID=%lu\n", process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

static int serve_gallery(const WCHAR *ready_path)
{
    HWND window;
    MSG msg;
    int failures = 0;

    window = create_gallery_window(gallery_class, &failures);
    if (!window)
        return 3;
    if (ready_path)
        write_marker(ready_path, failures ? L"partial" : L"ready");

    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return failures ? 1 : 0;
}

static void json_utf8(FILE *out, const WCHAR *text)
{
    int length, i;
    char *utf8;

    fputc('"', out);
    if (text)
    {
        length = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
        if (length > 1 && (utf8 = malloc(length)))
        {
            WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, length, NULL, NULL);
            for (i = 0; utf8[i]; i++)
            {
                unsigned char c = utf8[i];
                if (c == '"' || c == '\\')
                    fprintf(out, "\\%c", c);
                else if (c == '\b')
                    fputs("\\b", out);
                else if (c == '\f')
                    fputs("\\f", out);
                else if (c == '\n')
                    fputs("\\n", out);
                else if (c == '\r')
                    fputs("\\r", out);
                else if (c == '\t')
                    fputs("\\t", out);
                else if (c < 0x20)
                    fprintf(out, "\\u%04x", c);
                else
                    fputc(c, out);
            }
            free(utf8);
        }
    }
    fputc('"', out);
}

static void json_double(FILE *out, double value)
{
    if (isnan(value))
        fputs("\"NaN\"", out);
    else if (!isfinite(value))
        fprintf(out, "\"%sInfinity\"", value < 0 ? "-" : "");
    else
        fprintf(out, "%.17g", value);
}

static void json_bool(FILE *out, BOOL value)
{
    fputs(value ? "true" : "false", out);
}

static void json_hresult(FILE *out, HRESULT hr)
{
    fprintf(out, "\"0x%08lx\"", (unsigned long)hr);
}

static void json_bstr_property(FILE *out, const char *name, BSTR value, int *first)
{
    if (!*first)
        fputc(',', out);
    fprintf(out, "\"%s\":", name);
    json_utf8(out, value ? value : L"");
    *first = 0;
}

static void dump_common_properties(FILE *out, IUIAutomationElement *element, BOOL diagnostics)
{
    BSTR text = NULL;
    BOOL boolean = FALSE;
    CONTROLTYPEID control_type = 0;
    RECT rect = {0};
    UIA_HWND hwnd = NULL;
    int first = 1;

    fputs("\"properties\":{", out);
    if (SUCCEEDED(IUIAutomationElement_get_CurrentName(element, &text)))
    {
        json_bstr_property(out, "name", text, &first);
        SysFreeString(text);
    }
    text = NULL;
    if (SUCCEEDED(IUIAutomationElement_get_CurrentClassName(element, &text)))
    {
        json_bstr_property(out, "className", text, &first);
        SysFreeString(text);
    }
    text = NULL;
    if (SUCCEEDED(IUIAutomationElement_get_CurrentAutomationId(element, &text)))
    {
        json_bstr_property(out, "automationId", text, &first);
        SysFreeString(text);
    }
    text = NULL;
    if (SUCCEEDED(IUIAutomationElement_get_CurrentLocalizedControlType(element, &text)))
    {
        json_bstr_property(out, "localizedControlType", text, &first);
        SysFreeString(text);
    }
    if (SUCCEEDED(IUIAutomationElement_get_CurrentControlType(element, &control_type)))
    {
        if (!first) fputc(',', out);
        fprintf(out, "\"controlType\":%ld", (long)control_type);
        first = 0;
    }
    if (SUCCEEDED(IUIAutomationElement_get_CurrentNativeWindowHandle(element, &hwnd)))
    {
        if (!first) fputc(',', out);
        fprintf(out, "\"hwnd\":%llu", (unsigned long long)(UINT_PTR)hwnd);
        first = 0;
    }
    if (SUCCEEDED(IUIAutomationElement_get_CurrentBoundingRectangle(element, &rect)))
    {
        if (!first) fputc(',', out);
        fprintf(out, "\"rect\":[%ld,%ld,%ld,%ld]", (long)rect.left, (long)rect.top,
                (long)(rect.right - rect.left), (long)(rect.bottom - rect.top));
        first = 0;
    }
    if (SUCCEEDED(IUIAutomationElement_get_CurrentIsEnabled(element, &boolean)))
    {
        if (!first) fputc(',', out);
        fputs("\"enabled\":", out);
        json_bool(out, boolean);
        first = 0;
    }
    if (SUCCEEDED(IUIAutomationElement_get_CurrentIsOffscreen(element, &boolean)))
    {
        if (!first) fputc(',', out);
        fputs("\"offscreen\":", out);
        json_bool(out, boolean);
        first = 0;
    }
    if (diagnostics)
    {
        if (SUCCEEDED(IUIAutomationElement_get_CurrentIsControlElement(element, &boolean)))
        {
            if (!first) fputc(',', out);
            fputs("\"isControlElement\":", out);
            json_bool(out, boolean);
            first = 0;
        }
        text = NULL;
        if (SUCCEEDED(IUIAutomationElement_get_CurrentProviderDescription(element, &text)))
        {
            json_bstr_property(out, "providerDescription", text, &first);
            SysFreeString(text);
        }
    }
    fputc('}', out);
}

enum pattern_kind
{
    PATTERN_PLAIN,
    PATTERN_VALUE,
    PATTERN_RANGE_VALUE,
    PATTERN_TOGGLE,
    PATTERN_EXPAND_COLLAPSE,
    PATTERN_SELECTION_ITEM,
    PATTERN_SELECTION,
    PATTERN_SCROLL,
    PATTERN_GRID,
    PATTERN_GRID_ITEM,
    PATTERN_TABLE,
    PATTERN_MULTIPLE_VIEW,
    PATTERN_WINDOW,
    PATTERN_TRANSFORM,
    PATTERN_LEGACY,
    PATTERN_TEXT,
};

struct pattern_info
{
    PATTERNID id;
    const char *name;
    enum pattern_kind kind;
};

static const struct pattern_info pattern_infos[] = {
    {UIA_InvokePatternId, "invoke", PATTERN_PLAIN},
    {UIA_SelectionPatternId, "selection", PATTERN_SELECTION},
    {UIA_SelectionItemPatternId, "selectionItem", PATTERN_SELECTION_ITEM},
    {UIA_DockPatternId, "dock", PATTERN_PLAIN},
    {UIA_ExpandCollapsePatternId, "expandCollapse", PATTERN_EXPAND_COLLAPSE},
    {UIA_GridPatternId, "grid", PATTERN_GRID},
    {UIA_GridItemPatternId, "gridItem", PATTERN_GRID_ITEM},
    {UIA_MultipleViewPatternId, "multipleView", PATTERN_MULTIPLE_VIEW},
    {UIA_RangeValuePatternId, "rangeValue", PATTERN_RANGE_VALUE},
    {UIA_ScrollPatternId, "scroll", PATTERN_SCROLL},
    {UIA_ScrollItemPatternId, "scrollItem", PATTERN_PLAIN},
    {UIA_TablePatternId, "table", PATTERN_TABLE},
    {UIA_TableItemPatternId, "tableItem", PATTERN_PLAIN},
    {UIA_TextPatternId, "text", PATTERN_TEXT},
    {UIA_TogglePatternId, "toggle", PATTERN_TOGGLE},
    {UIA_TransformPatternId, "transform", PATTERN_TRANSFORM},
    {UIA_ValuePatternId, "value", PATTERN_VALUE},
    {UIA_WindowPatternId, "window", PATTERN_WINDOW},
    {UIA_LegacyIAccessiblePatternId, "legacyIAccessible", PATTERN_LEGACY},
    {UIA_ItemContainerPatternId, "itemContainer", PATTERN_PLAIN},
    {UIA_VirtualizedItemPatternId, "virtualizedItem", PATTERN_PLAIN},
    {UIA_SynchronizedInputPatternId, "synchronizedInput", PATTERN_PLAIN},
    {UIA_TextEditPatternId, "textEdit", PATTERN_TEXT},
};

static void dump_value_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationValuePattern *pattern = NULL;
    BSTR value = NULL;
    BOOL readonly = FALSE;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationValuePattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationValuePattern_get_CurrentValue(pattern, &value)))
    {
        fputs(",\"value\":", out);
        json_utf8(out, value ? value : L"");
    }
    SysFreeString(value);
    if (SUCCEEDED(IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &readonly)))
    {
        fputs(",\"readOnly\":", out);
        json_bool(out, readonly);
    }
    IUIAutomationValuePattern_Release(pattern);
}

static void dump_range_value_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationRangeValuePattern *pattern = NULL;
    double value;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationRangeValuePattern, (void **)&pattern)) || !pattern)
        return;
#define RANGE_PROP(method, name) \
    do { \
        if (SUCCEEDED(IUIAutomationRangeValuePattern_##method(pattern, &value))) \
        { \
            fprintf(out, ",\"%s\":", name); \
            json_double(out, value); \
        } \
    } while (0)
    RANGE_PROP(get_CurrentValue, "value");
    RANGE_PROP(get_CurrentMinimum, "minimum");
    RANGE_PROP(get_CurrentMaximum, "maximum");
    RANGE_PROP(get_CurrentSmallChange, "smallChange");
    RANGE_PROP(get_CurrentLargeChange, "largeChange");
#undef RANGE_PROP
    {
        BOOL readonly = FALSE;
        if (SUCCEEDED(IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(pattern, &readonly)))
        {
            fputs(",\"readOnly\":", out);
            json_bool(out, readonly);
        }
    }
    IUIAutomationRangeValuePattern_Release(pattern);
}

static void dump_toggle_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationTogglePattern *pattern = NULL;
    enum ToggleState state;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationTogglePattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &state)))
        fprintf(out, ",\"toggleState\":%d", (int)state);
    IUIAutomationTogglePattern_Release(pattern);
}

static void dump_expand_collapse_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationExpandCollapsePattern *pattern = NULL;
    enum ExpandCollapseState state;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationExpandCollapsePattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state)))
        fprintf(out, ",\"state\":%d", (int)state);
    IUIAutomationExpandCollapsePattern_Release(pattern);
}

static void dump_selection_item_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationSelectionItemPattern *pattern = NULL;
    IUIAutomationElement *container = NULL;
    BOOL selected = FALSE;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationSelectionItemPattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationSelectionItemPattern_get_CurrentIsSelected(pattern, &selected)))
    {
        fputs(",\"selected\":", out);
        json_bool(out, selected);
    }
    if (SUCCEEDED(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(pattern, &container)))
    {
        fputs(",\"hasSelectionContainer\":", out);
        json_bool(out, !!container);
    }
    if (container)
        IUIAutomationElement_Release(container);
    IUIAutomationSelectionItemPattern_Release(pattern);
}

static void dump_selection_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationSelectionPattern *pattern = NULL;
    IUIAutomationElementArray *selection = NULL;
    BOOL boolean = FALSE;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationSelectionPattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(pattern, &boolean)))
    {
        fputs(",\"canSelectMultiple\":", out);
        json_bool(out, boolean);
    }
    if (SUCCEEDED(IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(pattern, &boolean)))
    {
        fputs(",\"selectionRequired\":", out);
        json_bool(out, boolean);
    }
    if (SUCCEEDED(IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &selection)) && selection)
    {
        int length = 0;
        if (SUCCEEDED(IUIAutomationElementArray_get_Length(selection, &length)))
            fprintf(out, ",\"selectionCount\":%d", length);
        IUIAutomationElementArray_Release(selection);
    }
    IUIAutomationSelectionPattern_Release(pattern);
}

static void dump_scroll_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationScrollPattern *pattern = NULL;
    double number;
    BOOL boolean;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationScrollPattern, (void **)&pattern)) || !pattern)
        return;
#define SCROLL_PROP(method, name) \
    if (SUCCEEDED(IUIAutomationScrollPattern_##method(pattern, &number))) \
        fprintf(out, ",\"%s\":%.12g", name, number)
    SCROLL_PROP(get_CurrentHorizontalScrollPercent, "horizontalPercent");
    SCROLL_PROP(get_CurrentVerticalScrollPercent, "verticalPercent");
    SCROLL_PROP(get_CurrentHorizontalViewSize, "horizontalViewSize");
    SCROLL_PROP(get_CurrentVerticalViewSize, "verticalViewSize");
#undef SCROLL_PROP
    if (SUCCEEDED(IUIAutomationScrollPattern_get_CurrentHorizontallyScrollable(pattern, &boolean)))
    {
        fputs(",\"horizontallyScrollable\":", out);
        json_bool(out, boolean);
    }
    if (SUCCEEDED(IUIAutomationScrollPattern_get_CurrentVerticallyScrollable(pattern, &boolean)))
    {
        fputs(",\"verticallyScrollable\":", out);
        json_bool(out, boolean);
    }
    IUIAutomationScrollPattern_Release(pattern);
}

static void dump_grid_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationGridPattern *pattern = NULL;
    int number;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationGridPattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationGridPattern_get_CurrentRowCount(pattern, &number)))
        fprintf(out, ",\"rowCount\":%d", number);
    if (SUCCEEDED(IUIAutomationGridPattern_get_CurrentColumnCount(pattern, &number)))
        fprintf(out, ",\"columnCount\":%d", number);
    IUIAutomationGridPattern_Release(pattern);
}

static void dump_grid_item_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationGridItemPattern *pattern = NULL;
    int number;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationGridItemPattern, (void **)&pattern)) || !pattern)
        return;
#define GRID_ITEM_PROP(method, name) \
    if (SUCCEEDED(IUIAutomationGridItemPattern_##method(pattern, &number))) \
        fprintf(out, ",\"%s\":%d", name, number)
    GRID_ITEM_PROP(get_CurrentRow, "row");
    GRID_ITEM_PROP(get_CurrentColumn, "column");
    GRID_ITEM_PROP(get_CurrentRowSpan, "rowSpan");
    GRID_ITEM_PROP(get_CurrentColumnSpan, "columnSpan");
#undef GRID_ITEM_PROP
    IUIAutomationGridItemPattern_Release(pattern);
}

static void dump_table_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationTablePattern *pattern = NULL;
    enum RowOrColumnMajor major;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationTablePattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationTablePattern_get_CurrentRowOrColumnMajor(pattern, &major)))
        fprintf(out, ",\"rowOrColumnMajor\":%d", (int)major);
    IUIAutomationTablePattern_Release(pattern);
}

static void dump_multiple_view_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationMultipleViewPattern *pattern = NULL;
    SAFEARRAY *views = NULL;
    LONG lower = 0, upper = -1;
    int view;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationMultipleViewPattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationMultipleViewPattern_get_CurrentCurrentView(pattern, &view)))
        fprintf(out, ",\"currentView\":%d", view);
    if (SUCCEEDED(IUIAutomationMultipleViewPattern_GetCurrentSupportedViews(pattern, &views)) && views)
    {
        SafeArrayGetLBound(views, 1, &lower);
        SafeArrayGetUBound(views, 1, &upper);
        fprintf(out, ",\"supportedViewCount\":%ld", (long)(upper - lower + 1));
        SafeArrayDestroy(views);
    }
    IUIAutomationMultipleViewPattern_Release(pattern);
}

static void dump_window_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationWindowPattern *pattern = NULL;
    enum WindowVisualState visual;
    enum WindowInteractionState interaction;
    BOOL boolean;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationWindowPattern, (void **)&pattern)) || !pattern)
        return;
#define WINDOW_BOOL(method, name) \
    if (SUCCEEDED(IUIAutomationWindowPattern_##method(pattern, &boolean))) \
        { fputs(",\"" name "\":", out); json_bool(out, boolean); }
    WINDOW_BOOL(get_CurrentCanMaximize, "canMaximize")
    WINDOW_BOOL(get_CurrentCanMinimize, "canMinimize")
    WINDOW_BOOL(get_CurrentIsModal, "modal")
    WINDOW_BOOL(get_CurrentIsTopmost, "topmost")
#undef WINDOW_BOOL
    if (SUCCEEDED(IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern, &visual)))
        fprintf(out, ",\"visualState\":%d", (int)visual);
    if (SUCCEEDED(IUIAutomationWindowPattern_get_CurrentWindowInteractionState(pattern, &interaction)))
        fprintf(out, ",\"interactionState\":%d", (int)interaction);
    IUIAutomationWindowPattern_Release(pattern);
}

static void dump_transform_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationTransformPattern *pattern = NULL;
    BOOL boolean;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationTransformPattern, (void **)&pattern)) || !pattern)
        return;
#define TRANSFORM_BOOL(method, name) \
    if (SUCCEEDED(IUIAutomationTransformPattern_##method(pattern, &boolean))) \
        { fputs(",\"" name "\":", out); json_bool(out, boolean); }
    TRANSFORM_BOOL(get_CurrentCanMove, "canMove")
    TRANSFORM_BOOL(get_CurrentCanResize, "canResize")
    TRANSFORM_BOOL(get_CurrentCanRotate, "canRotate")
#undef TRANSFORM_BOOL
    IUIAutomationTransformPattern_Release(pattern);
}

static void dump_legacy_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationLegacyIAccessiblePattern *pattern = NULL;
    BSTR text;
    DWORD number;
    int child;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentChildId(pattern, &child)))
        fprintf(out, ",\"legacyChildId\":%d", child);
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentRole(pattern, &number)))
        fprintf(out, ",\"legacyRole\":%lu", (unsigned long)number);
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentState(pattern, &number)))
        fprintf(out, ",\"legacyState\":%lu", (unsigned long)number);
    text = NULL;
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentName(pattern, &text)))
    {
        fputs(",\"legacyName\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);
    text = NULL;
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentValue(pattern, &text)))
    {
        fputs(",\"legacyValue\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);
    text = NULL;
    if (SUCCEEDED(IUIAutomationLegacyIAccessiblePattern_get_CurrentDefaultAction(pattern, &text)))
    {
        fputs(",\"legacyDefaultAction\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);
    IUIAutomationLegacyIAccessiblePattern_Release(pattern);
}

static void dump_text_pattern(FILE *out, IUnknown *object)
{
    IUIAutomationTextPattern *pattern = NULL;
    IUIAutomationTextRange *range = NULL;
    BSTR text = NULL;

    if (FAILED(IUnknown_QueryInterface(object, &IID_IUIAutomationTextPattern, (void **)&pattern)) || !pattern)
        return;
    if (SUCCEEDED(IUIAutomationTextPattern_get_DocumentRange(pattern, &range)) && range)
    {
        if (SUCCEEDED(IUIAutomationTextRange_GetText(range, -1, &text)))
        {
            fputs(",\"text\":", out);
            json_utf8(out, text ? text : L"");
        }
        IUIAutomationTextRange_Release(range);
    }
    SysFreeString(text);
    IUIAutomationTextPattern_Release(pattern);
}

static void dump_pattern_details(FILE *out, enum pattern_kind kind, IUnknown *object)
{
    switch (kind)
    {
    case PATTERN_VALUE: dump_value_pattern(out, object); break;
    case PATTERN_RANGE_VALUE: dump_range_value_pattern(out, object); break;
    case PATTERN_TOGGLE: dump_toggle_pattern(out, object); break;
    case PATTERN_EXPAND_COLLAPSE: dump_expand_collapse_pattern(out, object); break;
    case PATTERN_SELECTION_ITEM: dump_selection_item_pattern(out, object); break;
    case PATTERN_SELECTION: dump_selection_pattern(out, object); break;
    case PATTERN_SCROLL: dump_scroll_pattern(out, object); break;
    case PATTERN_GRID: dump_grid_pattern(out, object); break;
    case PATTERN_GRID_ITEM: dump_grid_item_pattern(out, object); break;
    case PATTERN_TABLE: dump_table_pattern(out, object); break;
    case PATTERN_MULTIPLE_VIEW: dump_multiple_view_pattern(out, object); break;
    case PATTERN_WINDOW: dump_window_pattern(out, object); break;
    case PATTERN_TRANSFORM: dump_transform_pattern(out, object); break;
    case PATTERN_LEGACY: dump_legacy_pattern(out, object); break;
    case PATTERN_TEXT: dump_text_pattern(out, object); break;
    default: break;
    }
}

static void dump_patterns(FILE *out, IUIAutomationElement *element)
{
    unsigned int i;
    int first = 1;

    fputs(",\"patterns\":{", out);
    for (i = 0; i < ARRAYSIZE(pattern_infos); i++)
    {
        IUnknown *pattern = NULL;
        HRESULT hr = IUIAutomationElement_GetCurrentPattern(element, pattern_infos[i].id, &pattern);

        if (!first)
            fputc(',', out);
        fprintf(out, "\"%s\":{\"available\":", pattern_infos[i].name);
        json_bool(out, !!pattern);
        if (FAILED(hr))
        {
            fputs(",\"error\":", out);
            json_hresult(out, hr);
        }
        if (pattern)
        {
            dump_pattern_details(out, pattern_infos[i].kind, pattern);
            IUnknown_Release(pattern);
        }
        fputc('}', out);
        first = 0;
    }
    fputc('}', out);
}

static void dump_element(FILE *out, IUIAutomationTreeWalker *walker, IUIAutomationElement *element,
        unsigned int depth, unsigned int *count, BOOL diagnostics)
{
    IUIAutomationElement *child = NULL;

    if (*count >= 2048)
        return;
    (*count)++;
    fputc('{', out);
    dump_common_properties(out, element, diagnostics);
    dump_patterns(out, element);
    fputs(",\"children\":[", out);
    if (depth < 32 && SUCCEEDED(IUIAutomationTreeWalker_GetFirstChildElement(walker, element, &child)) && child)
    {
        int first = 1;
        while (child && *count < 2048)
        {
            IUIAutomationElement *next = NULL;
            if (!first)
                fputc(',', out);
            dump_element(out, walker, child, depth + 1, count, diagnostics);
            first = 0;
            if (FAILED(IUIAutomationTreeWalker_GetNextSiblingElement(walker, child, &next)))
                next = NULL;
            IUIAutomationElement_Release(child);
            child = next;
        }
        if (child)
            IUIAutomationElement_Release(child);
    }
    fputs("]}", out);
}

static int close_output(FILE *out)
{
    int failed = ferror(out);
    return fclose(out) || failed;
}

static int dump_gallery_hwnd_view(HWND hwnd, const WCHAR *output_path, BOOL raw_view)
{
    IUIAutomationTreeWalker *walker = NULL;
    IUIAutomationElement *root = NULL;
    IUIAutomation *uia = NULL;
    unsigned int count = 0;
    FILE *out = NULL;
    HRESULT hr;
    int rc = 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 3;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    if (FAILED(hr) || !uia)
        goto done;
    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)hwnd, &root);
    if (FAILED(hr) || !root)
        goto done;
    hr = raw_view ? IUIAutomation_get_RawViewWalker(uia, &walker) :
            IUIAutomation_get_ControlViewWalker(uia, &walker);
    if (FAILED(hr) || !walker)
        goto done;

    out = _wfopen(output_path, L"wb");
    if (!out)
        goto done;
    fputs("{\"format\":1,\"root\":", out);
    dump_element(out, walker, root, 0, &count, raw_view);
    fprintf(out, ",\"count\":%u}\n", count);
    rc = 0;

done:
    if (out && close_output(out))
        rc = 1;
    if (walker)
        IUIAutomationTreeWalker_Release(walker);
    if (root)
        IUIAutomationElement_Release(root);
    if (uia)
        IUIAutomation_Release(uia);
    CoUninitialize();
    return rc;
}

static int dump_gallery_hwnd(HWND hwnd, const WCHAR *output_path)
{
    return dump_gallery_hwnd_view(hwnd, output_path, FALSE);
}

static void dump_msaa_selection(FILE *out, IAccessible *acc)
{
    IEnumVARIANT *enumerator = NULL;
    unsigned int count = 0, first_item = 1;
    VARIANT selection, item;
    HRESULT hr;

    VariantInit(&selection);
    hr = IAccessible_get_accSelection(acc, &selection);
    if (FAILED(hr))
        return;
    fputs(",\"selection\":{\"vt\":", out);
    fprintf(out, "%u", (unsigned int)V_VT(&selection));
    fputs(",\"items\":[", out);

    if (V_VT(&selection) == VT_I4)
    {
        fprintf(out, "%ld", (long)V_I4(&selection));
        count = 1;
    }
    else if (V_VT(&selection) == VT_UNKNOWN && V_UNKNOWN(&selection) &&
            SUCCEEDED(IUnknown_QueryInterface(V_UNKNOWN(&selection), &IID_IEnumVARIANT, (void **)&enumerator)))
    {
        VariantInit(&item);
        while (IEnumVARIANT_Next(enumerator, 1, &item, NULL) == S_OK)
        {
            if (!first_item)
                fputc(',', out);
            if (V_VT(&item) == VT_I4)
                fprintf(out, "%ld", (long)V_I4(&item));
            else
                fputs("0", out);
            first_item = 0;
            count++;
            VariantClear(&item);
        }
        VariantClear(&item);
        IEnumVARIANT_Release(enumerator);
    }
    fputs("],\"count\":", out);
    fprintf(out, "%u", count);
    fputc('}', out);
    VariantClear(&selection);
}

static void dump_msaa_properties(FILE *out, IAccessible *acc, LONG child_id)
{
    VARIANT cid, value;
    BSTR text;
    LONG left = 0, top = 0, width = 0, height = 0;
    HRESULT hr;

    VariantInit(&cid);
    V_VT(&cid) = VT_I4;
    V_I4(&cid) = child_id;
    fputs("\"msaa\":{\"childId\":", out);
    fprintf(out, "%ld", (long)child_id);

    text = NULL;
    if (SUCCEEDED(IAccessible_get_accName(acc, cid, &text)))
    {
        fputs(",\"name\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);
    text = NULL;
    if (SUCCEEDED(IAccessible_get_accValue(acc, cid, &text)))
    {
        fputs(",\"value\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);
    text = NULL;
    if (SUCCEEDED(IAccessible_get_accDefaultAction(acc, cid, &text)))
    {
        fputs(",\"defaultAction\":", out);
        json_utf8(out, text ? text : L"");
    }
    SysFreeString(text);

    VariantInit(&value);
    if (SUCCEEDED(IAccessible_get_accRole(acc, cid, &value)) && V_VT(&value) == VT_I4)
        fprintf(out, ",\"role\":%ld", (long)V_I4(&value));
    VariantClear(&value);
    VariantInit(&value);
    if (SUCCEEDED(IAccessible_get_accState(acc, cid, &value)) && V_VT(&value) == VT_I4)
        fprintf(out, ",\"state\":%ld", (long)V_I4(&value));
    VariantClear(&value);

    hr = IAccessible_accLocation(acc, &left, &top, &width, &height, cid);
    if (SUCCEEDED(hr))
        fprintf(out, ",\"rect\":[%ld,%ld,%ld,%ld]", (long)left, (long)top, (long)width, (long)height);
    if (child_id == CHILDID_SELF)
    {
        LONG child_count = 0;

        if (SUCCEEDED(IAccessible_get_accChildCount(acc, &child_count)))
            fprintf(out, ",\"childCount\":%ld", (long)child_count);
        dump_msaa_selection(out, acc);
    }
    fputc('}', out);
}

static void dump_msaa_node(FILE *out, IAccessible *acc, LONG child_id, unsigned int depth, unsigned int *count)
{
    LONG child_count = 0;
    LONG index;

    if (*count >= 2048)
        return;
    (*count)++;
    fputc('{', out);
    dump_msaa_properties(out, acc, child_id);
    fputs(",\"children\":[", out);
    if (child_id == CHILDID_SELF && depth < 24 &&
            SUCCEEDED(IAccessible_get_accChildCount(acc, &child_count)) && child_count > 0)
    {
        VARIANT *children = calloc((SIZE_T)child_count, sizeof(*children));
        LONG obtained = 0;
        HRESULT enum_hr = E_FAIL;
        int first = 1;

        if (children)
            enum_hr = AccessibleChildren(acc, 0, child_count, children, &obtained);
        if (SUCCEEDED(enum_hr) && obtained > 0)
        {
            for (index = 0; index < obtained && *count < 2048; index++)
            {
                IAccessible *child_acc = NULL;

                if (!first)
                    fputc(',', out);
                first = 0;
                if (V_VT(&children[index]) == VT_I4)
                {
                    dump_msaa_node(out, acc, V_I4(&children[index]), depth + 1, count);
                }
                else if (V_VT(&children[index]) == VT_DISPATCH && V_DISPATCH(&children[index]) &&
                         SUCCEEDED(IDispatch_QueryInterface(V_DISPATCH(&children[index]), &IID_IAccessible, (void **)&child_acc)) && child_acc)
                {
                    dump_msaa_node(out, child_acc, CHILDID_SELF, depth + 1, count);
                    IAccessible_Release(child_acc);
                }
                else
                    fputs("{\"msaa\":{\"childId\":0},\"children\":[]}", out);
            }
        }
        else
        {
            for (index = 1; index <= child_count && *count < 2048; index++)
            {
                IDispatch *dispatch = NULL;
                IAccessible *child_acc = NULL;
                VARIANT child_var;
                HRESULT hr;

                VariantInit(&child_var);
                V_VT(&child_var) = VT_I4;
                V_I4(&child_var) = index;
                hr = IAccessible_get_accChild(acc, child_var, &dispatch);
                if (FAILED(hr))
                    continue;
                if (!first)
                    fputc(',', out);
                first = 0;
                if (hr == S_FALSE || !dispatch)
                {
                    dump_msaa_node(out, acc, index, depth + 1, count);
                }
                else if (SUCCEEDED(IDispatch_QueryInterface(dispatch, &IID_IAccessible, (void **)&child_acc)) && child_acc)
                {
                    dump_msaa_node(out, child_acc, CHILDID_SELF, depth + 1, count);
                    IAccessible_Release(child_acc);
                }
                else
                    fputs("{\"msaa\":{\"childId\":0},\"children\":[]}", out);
                if (dispatch)
                    IDispatch_Release(dispatch);
            }
        }
        if (children)
        {
            for (index = 0; index < child_count; index++)
                VariantClear(&children[index]);
            free(children);
        }
    }
    fputs("]}", out);
}

static int dump_msaa_hwnd(HWND hwnd, const WCHAR *output_path)
{
    IAccessible *acc = NULL;
    unsigned int count = 0;
    FILE *out = NULL;
    HRESULT hr;
    int rc = 1;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return 3;
    hr = AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr) || !acc)
        goto done;
    out = _wfopen(output_path, L"wb");
    if (!out)
        goto done;
    fputs("{\"format\":1,\"root\":", out);
    dump_msaa_node(out, acc, CHILDID_SELF, 0, &count);
    fprintf(out, ",\"count\":%u}\n", count);
    rc = 0;

done:
    if (out && close_output(out))
        rc = 1;
    if (acc)
        IAccessible_Release(acc);
    CoUninitialize();
    return rc;
}

static int dump_gallery(const WCHAR *title, const WCHAR *output_path, const WCHAR *msaa_path, const WCHAR *raw_path)
{
    HWND hwnd = FindWindowW(NULL, title);
    int rc;

    if (!hwnd)
        return 2;
    rc = dump_gallery_hwnd(hwnd, output_path);
    if (raw_path)
    {
        int raw_rc = dump_gallery_hwnd_view(hwnd, raw_path, TRUE);
        if (!rc)
            rc = raw_rc;
    }
    if (msaa_path)
    {
        int msaa_rc = dump_msaa_hwnd(hwnd, msaa_path);
        if (!rc)
            rc = msaa_rc;
    }
    return rc;
}


static void monthcal_probe_systemtime(FILE *out, const char *name, const SYSTEMTIME *st)
{
    fprintf(out, ",\"%s\":[%u,%u,%u,%u,%u,%u,%u,%u]", name,
            (unsigned int)st->wYear, (unsigned int)st->wMonth, (unsigned int)st->wDay,
            (unsigned int)st->wDayOfWeek, (unsigned int)st->wHour, (unsigned int)st->wMinute,
            (unsigned int)st->wSecond, (unsigned int)st->wMilliseconds);
}

static void monthcal_probe_grid_entry(FILE *out, HWND control, const char *label,
        DWORD part, int calendar, int row, int col)
{
    WCHAR name[256];
    MCGRIDINFO info;
    DWORD error;
    BOOL result;
    int i;

    memset(&info, 0, sizeof(info));
    memset(name, 0x55, sizeof(name));
    info.cbSize = sizeof(info);
    info.dwPart = part;
    info.dwFlags = MCGIF_DATE | MCGIF_RECT | MCGIF_NAME;
    info.iCalendar = calendar;
    info.iRow = row;
    info.iCol = col;
    info.pszName = name;
    info.cchName = ARRAYSIZE(name);
    SetLastError(0);
    result = (BOOL)SendMessageW(control, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info);
    error = GetLastError();

    {
        static int first_entry = 1;

        if (!first_entry)
            fputc(',', out);
        first_entry = 0;
    }
    if (label)
    {
        fprintf(out, "\"%s\":{", label);
    }
    else
    {
        fprintf(out, "\"p%u_c%d_r%d_x%d\":{", (unsigned int)part, calendar, row, col);
    }
    fprintf(out, "\"part\":%u,\"calendar\":%d,\"row\":%d,\"col\":%d,\"result\":",
            (unsigned int)part, calendar, row, col);
    json_bool(out, result);
    fprintf(out, ",\"lastError\":%lu,\"flags\":%lu,\"selected\":", (unsigned long)error, (unsigned long)info.dwFlags);
    json_bool(out, info.bSelected);
    monthcal_probe_systemtime(out, "start", &info.stStart);
    monthcal_probe_systemtime(out, "end", &info.stEnd);
    fprintf(out, ",\"rect\":[%ld,%ld,%ld,%ld],\"cchName\":%llu,\"name\":",
            (long)info.rc.left, (long)info.rc.top, (long)info.rc.right, (long)info.rc.bottom,
            (unsigned long long)info.cchName);
    for (i = 0; i < ARRAYSIZE(name); i++)
    {
        if (!name[i])
            break;
    }
    if (i < ARRAYSIZE(name))
        json_utf8(out, name);
    else
        fputs("\"<unterminated>\"", out);
    fputc('}', out);
}

static void monthcal_measure_text(HWND control, const WCHAR *text, int *width, int *bold_width)
{
    HFONT font = (HFONT)SendMessageW(control, WM_GETFONT, 0, 0);
    HFONT old_font = NULL, bold_font = NULL;
    LOGFONTW logfont;
    SIZE size;
    HDC dc;

    *width = 0;
    *bold_width = 0;
    dc = GetDC(control);
    if (!dc)
        return;
    if (font)
        old_font = SelectObject(dc, font);
    if (GetTextExtentPoint32W(dc, text, lstrlenW(text), &size))
        *width = size.cx;
    if (font && GetObjectW(font, sizeof(logfont), &logfont))
    {
        logfont.lfWeight = FW_BOLD;
        bold_font = CreateFontIndirectW(&logfont);
        if (bold_font)
        {
            SelectObject(dc, bold_font);
            if (GetTextExtentPoint32W(dc, text, lstrlenW(text), &size))
                *bold_width = size.cx;
            SelectObject(dc, font);
            DeleteObject(bold_font);
        }
    }
    if (old_font)
        SelectObject(dc, old_font);
    ReleaseDC(control, dc);
}

static void monthcal_measure_draw_text(HWND control, const WCHAR *text, int *width, int *bold_width)
{
    HFONT font = (HFONT)SendMessageW(control, WM_GETFONT, 0, 0);
    HFONT old_font = NULL, bold_font = NULL;
    LOGFONTW logfont;
    RECT rect;
    HDC dc;

    *width = 0;
    *bold_width = 0;
    dc = GetDC(control);
    if (!dc)
        return;
    if (font)
        old_font = SelectObject(dc, font);
    SetRectEmpty(&rect);
    if (DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_LEFT | DT_VCENTER | DT_SINGLELINE))
        *width = rect.right - rect.left;
    if (font && GetObjectW(font, sizeof(logfont), &logfont))
    {
        logfont.lfWeight = FW_BOLD;
        bold_font = CreateFontIndirectW(&logfont);
        if (bold_font)
        {
            SelectObject(dc, bold_font);
            SetRectEmpty(&rect);
            if (DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_LEFT | DT_VCENTER | DT_SINGLELINE))
                *bold_width = rect.right - rect.left;
            SelectObject(dc, font);
            DeleteObject(bold_font);
        }
    }
    if (old_font)
        SelectObject(dc, old_font);
    ReleaseDC(control, dc);
}

static void monthcal_measure_today_text(HWND control, const SYSTEMTIME *today, int *width, int *bold_width)
{
    WCHAR date_text[80], today_text[160];

    *width = 0;
    *bold_width = 0;
    if (!GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, today, NULL,
            date_text, ARRAYSIZE(date_text)))
        return;
    wsprintfW(today_text, L"%s %s", L"Today:", date_text);
    monthcal_measure_text(control, today_text, width, bold_width);
}

static BOOL monthcal_query_part_rect(HWND control, DWORD part, RECT *rect)
{
    MCGRIDINFO info;

    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.dwPart = part;
    info.dwFlags = MCGIF_RECT;
    if (!SendMessageW(control, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info))
        return FALSE;
    *rect = info.rc;
    return TRUE;
}

static BOOL monthcal_query_cell_rect(HWND control, int row, int col, RECT *rect)
{
    MCGRIDINFO info;

    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.dwPart = MCGIP_CALENDARCELL;
    info.dwFlags = MCGIF_RECT;
    info.iRow = row;
    info.iCol = col;
    if (!SendMessageW(control, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&info))
        return FALSE;
    *rect = info.rc;
    return TRUE;
}

static void monthcal_probe_rect(FILE *out, const char *name, const RECT *rect)
{
    fprintf(out, ",\"%s\":[%ld,%ld,%ld,%ld]", name,
            (long)rect->left, (long)rect->top, (long)rect->right, (long)rect->bottom);
}

static void monthcal_probe_hittest(FILE *out, HWND control, const char *region, int x, int y, int *first)
{
    MCHITTESTINFO hit;
    LRESULT result;

    memset(&hit, 0, sizeof(hit));
    hit.cbSize = sizeof(hit);
    hit.pt.x = x;
    hit.pt.y = y;
    result = SendMessageW(control, MCM_HITTEST, 0, (LPARAM)&hit);
    if (!*first)
        fputc(',', out);
    *first = 0;
    fprintf(out, "{\"region\":\"%s\",\"point\":[%d,%d],\"result\":%ld,\"hit\":%lu",
            region, x, y, (long)result, (unsigned long)hit.uHit);
    monthcal_probe_systemtime(out, "date", &hit.st);
    fprintf(out, ",\"rect\":[%ld,%ld,%ld,%ld]}",
            (long)hit.rc.left, (long)hit.rc.top, (long)hit.rc.right, (long)hit.rc.bottom);
}

static void monthcal_probe_font_object(FILE *out, HWND parent, const char *name, HFONT font, int *first)
{
    HDC dc = GetDC(parent);
    HFONT old_font = NULL, bold_font = NULL;
    TEXTMETRICW metrics;
    LOGFONTW logfont;
    WCHAR face_name[LF_FACESIZE] = {0};
    SIZE size;
    int day, max_day_width = 0, pair_width = 0, bold_today_width = 0, font_weight = 0;

    if (!font || !dc)
        return;
    memset(&metrics, 0, sizeof(metrics));
    memset(&logfont, 0, sizeof(logfont));
    old_font = SelectObject(dc, font);
    GetTextMetricsW(dc, &metrics);
    GetTextFaceW(dc, ARRAYSIZE(face_name), face_name);
    for (day = 0; day < 7; day++)
    {
        WCHAR day_name[40];

        if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVDAYNAME1 + day,
                day_name, ARRAYSIZE(day_name)) &&
                GetTextExtentPoint32W(dc, day_name, lstrlenW(day_name), &size) &&
                size.cx > max_day_width)
            max_day_width = size.cx;
    }
    if (GetTextExtentPoint32W(dc, L"00", 2, &size))
        pair_width = size.cx;
    if (GetObjectW(font, sizeof(logfont), &logfont) == sizeof(logfont))
    {
        font_weight = logfont.lfWeight;
        logfont.lfWeight = FW_BOLD;
        bold_font = CreateFontIndirectW(&logfont);
    }
    if (bold_font)
    {
        SelectObject(dc, bold_font);
        if (GetTextExtentPoint32W(dc, L"Today: 12/31/9999", lstrlenW(L"Today: 12/31/9999"), &size))
            bold_today_width = size.cx;
        SelectObject(dc, font);
    }
    if (old_font)
        SelectObject(dc, old_font);
    ReleaseDC(parent, dc);
    if (bold_font)
        DeleteObject(bold_font);

    if (!*first)
        fputc(',', out);
    *first = 0;
    fprintf(out, "\"%s\":{\"height\":%ld,\"weight\":%ld,\"textHeight\":%u,\"maxAbbrevDayWidth\":%d,\"digitPairWidth\":%d,\"boldTodayWidth\":%d,\"face\":",
            name, (long)logfont.lfHeight, (long)font_weight,
            (unsigned int)(metrics.tmHeight + metrics.tmExternalLeading + metrics.tmInternalLeading),
            max_day_width, pair_width, bold_today_width);
    json_utf8(out, face_name);
    fputs(",\"objectFace\":", out);
    json_utf8(out, logfont.lfFaceName);
    fputc('}', out);
}

static void monthcal_probe_created_control(FILE *out, HWND parent, const char *name, HFONT parent_font)
{
    HFONT old_parent_font = (HFONT)SendMessageW(parent, WM_GETFONT, 0, 0);
    HWND created;
    RECT rect, min_rect = {0, 0, 0, 0};

    if (parent_font)
        SendMessageW(parent, WM_SETFONT, (WPARAM)parent_font, TRUE);
    created = CreateWindowExW(0, MONTHCAL_CLASSW, L"", WS_CHILD, 10, 190, 225, 170,
            parent, (HMENU)(INT_PTR)2101, GetModuleHandleW(NULL), NULL);
    if (!created)
        return;
    {
        HFONT created_font = (HFONT)SendMessageW(created, WM_GETFONT, 0, 0);
        LOGFONTW created_logfont;
        BOOL has_logfont = created_font &&
            GetObjectW(created_font, sizeof(created_logfont), &created_logfont) == sizeof(created_logfont);

        fprintf(out, ",\"%s\":{\"fontHandleNonzero\":%s,\"usesParentFont\":%s,\"isDefaultGuiFont\":%s,\"isSystemFont\":%s",
                name, created_font ? "true" : "false",
                parent_font && created_font == parent_font ? "true" : "false",
                created_font == GetStockObject(DEFAULT_GUI_FONT) ? "true" : "false",
                created_font == GetStockObject(SYSTEM_FONT) ? "true" : "false");
        if (has_logfont)
            fprintf(out, ",\"fontHeight\":%ld,\"fontWeight\":%ld",
                    (long)created_logfont.lfHeight, (long)created_logfont.lfWeight);
        fprintf(out, ",\"maxTodayWidth\":%ld",
                (long)SendMessageW(created, MCM_GETMAXTODAYWIDTH, 0, 0));
    }
    SendMessageW(created, MCM_GETMINREQRECT, 0, (LPARAM)&min_rect);
    monthcal_probe_rect(out, "minReqRect", &min_rect);
    if (monthcal_query_part_rect(created, MCGIP_CALENDARCONTROL, &rect))
        monthcal_probe_rect(out, "calendarControlRect", &rect);
    if (monthcal_query_part_rect(created, MCGIP_FOOTER, &rect))
        monthcal_probe_rect(out, "footerRect", &rect);
    if (monthcal_query_cell_rect(created, 0, 0, &rect))
        monthcal_probe_rect(out, "cellRect", &rect);
    fputc('}', out);
    DestroyWindow(created);
    if (parent_font)
        SendMessageW(parent, WM_SETFONT, (WPARAM)old_parent_font, TRUE);
}

static int probe_monthcal(const WCHAR *output_path)
{
    static const DWORD simple_parts[] = {
        MCGIP_CALENDARCONTROL, MCGIP_NEXT, MCGIP_PREV, MCGIP_FOOTER,
        MCGIP_CALENDAR, MCGIP_CALENDARHEADER, MCGIP_CALENDARBODY,
    };
    static const char *simple_names[] = {
        "calendarControl", "next", "prev", "footer", "calendar", "calendarHeader", "calendarBody",
    };
    static const int probe_rows[] = {-1, 0, 1, 2, 5, 6, 7};
    static const int probe_cols[] = {-1, 0, 1, 2, 3, 4, 5, 6, 7};
    INITCOMMONCONTROLSEX classes = {sizeof(classes), ICC_DATE_CLASSES};
    SYSTEMTIME fixed_time = {0};
    SYSTEMTIME fixed_today = {0};
    SYSTEMTIME month_range[2] = {{0}};
    WNDCLASSW cls = {0};
    FILE *out = NULL;
    HWND parent, control;
    LCID thread_locale;
    WCHAR locale_text[128];
    unsigned int i, row_index, col_index;
    int rc = 1;
    MSG msg;

    InitCommonControlsEx(&classes);
    cls.lpfnWndProc = gallery_wndproc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"LiberNTUIAMonthCalProbe";
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 3;
    parent = CreateWindowExW(0, cls.lpszClassName, L"LiberNT UIA MonthCal Probe", WS_OVERLAPPEDWINDOW,
            100, 100, 300, 260, NULL, NULL, cls.hInstance, NULL);
    if (!parent)
        return 3;
    control = add_control(parent, MONTHCAL_CLASSW, L"", 0, 10, 10, 225, 170, 2100, 0);
    if (!control)
    {
        DestroyWindow(parent);
        return 3;
    }
    fixed_time.wYear = 2020;
    fixed_time.wMonth = 5;
    fixed_time.wDay = 6;
    fixed_time.wHour = 7;
    fixed_time.wMinute = 8;
    fixed_time.wSecond = 9;
    SendMessageW(control, MCM_SETCURSEL, 0, (LPARAM)&fixed_time);
    fixed_today.wYear = 2020;
    fixed_today.wMonth = 12;
    fixed_today.wDay = 31;
    fixed_today.wDayOfWeek = 4;
    fixed_today.wHour = 13;
    fixed_today.wMinute = 14;
    fixed_today.wSecond = 15;
    fixed_today.wMilliseconds = 987;
    SendMessageW(control, MCM_SETTODAY, 0, (LPARAM)&fixed_today);
    ShowWindow(parent, SW_SHOW);
    UpdateWindow(parent);
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    out = _wfopen(output_path, L"wb");
    if (!out)
        goto done;
    thread_locale = GetThreadLocale();
    fputs("{\"format\":1,\"locale\":{\"thread\":", out);
    fprintf(out, "%lu", (unsigned long)thread_locale);
    fprintf(out, ",\"uiLanguage\":%lu", (unsigned long)GetThreadUILanguage());
    fputs(",\"shortDate\":", out);
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, locale_text, ARRAYSIZE(locale_text));
    json_utf8(out, locale_text);
    fputs(",\"longDate\":", out);
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SLONGDATE, locale_text, ARRAYSIZE(locale_text));
    json_utf8(out, locale_text);
    fputs(",\"day1\":", out);
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVDAYNAME1, locale_text, ARRAYSIZE(locale_text));
    json_utf8(out, locale_text);
    fputs(",\"month5\":", out);
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SMONTHNAME5, locale_text, ARRAYSIZE(locale_text));
    json_utf8(out, locale_text);
    {
        SYSTEMTIME format_date = {0};

        format_date.wYear = 2020;
        format_date.wMonth = 5;
        format_date.wDay = 6;
        format_date.wDayOfWeek = 3;
        fputs(",\"formatLong\":", out);
        if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, &format_date, NULL,
                locale_text, ARRAYSIZE(locale_text)))
            json_utf8(out, locale_text);
        else
            fputs("null", out);
        fputs(",\"formatYearMonth\":", out);
        if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_YEARMONTH, &format_date, NULL,
                locale_text, ARRAYSIZE(locale_text)))
            json_utf8(out, locale_text);
        else
            fputs("null", out);
        fputs(",\"formatLongLtr\":", out);
        if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE | DATE_LTRREADING, &format_date, NULL,
                locale_text, ARRAYSIZE(locale_text)))
            json_utf8(out, locale_text);
        else
            fputs("null", out);
        fputs(",\"formatYearMonthLtr\":", out);
        if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_YEARMONTH | DATE_LTRREADING, &format_date, NULL,
                locale_text, ARRAYSIZE(locale_text)))
            json_utf8(out, locale_text);
        else
            fputs("null", out);
    }
    fputc('}', out);

    fprintf(out, ",\"calendarCount\":%ld,\"currentView\":%ld,\"firstDayOfWeek\":%ld",
            (long)SendMessageW(control, MCM_GETCALENDARCOUNT, 0, 0),
            (long)SendMessageW(control, MCM_GETCURRENTVIEW, 0, 0),
            (long)SendMessageW(control, MCM_GETFIRSTDAYOFWEEK, 0, 0));
    {
        RECT window_rect, client_rect;

        GetWindowRect(control, &window_rect);
        GetClientRect(control, &client_rect);
        fprintf(out, ",\"windowRect\":[%ld,%ld,%ld,%ld],\"clientRect\":[%ld,%ld,%ld,%ld],\"maxTodayWidth\":%ld",
                (long)window_rect.left, (long)window_rect.top, (long)window_rect.right, (long)window_rect.bottom,
                (long)client_rect.left, (long)client_rect.top, (long)client_rect.right, (long)client_rect.bottom,
                (long)SendMessageW(control, MCM_GETMAXTODAYWIDTH, 0, 0));
    }
    SendMessageW(control, MCM_GETMONTHRANGE, GMR_DAYSTATE, (LPARAM)month_range);
    monthcal_probe_systemtime(out, "visibleStart", &month_range[0]);
    monthcal_probe_systemtime(out, "visibleEnd", &month_range[1]);

    {
        HFONT font = (HFONT)SendMessageW(control, WM_GETFONT, 0, 0);
        HFONT old_font = NULL, bold_font = NULL;
        TEXTMETRICW metrics;
        LOGFONTW logfont;
        SYSTEMTIME today;
        WCHAR date_text[80] = {0}, today_text[160] = {0}, day_name[40];
        SIZE size;
        HDC dc;
        int day;
        int max_day_width = 0, pair_width = 0, today_width = 0, today_bold_width = 0;

        dc = GetDC(control);
        if (dc)
        {
            if (font)
                old_font = SelectObject(dc, font);
            if (GetTextMetricsW(dc, &metrics))
            {
                for (day = 0; day < 7; day++)
                {
                    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVDAYNAME1 + day,
                            day_name, ARRAYSIZE(day_name)) &&
                            GetTextExtentPoint32W(dc, day_name, lstrlenW(day_name), &size) &&
                            size.cx > max_day_width)
                        max_day_width = size.cx;
                }
                if (GetTextExtentPoint32W(dc, L"00", 2, &size))
                    pair_width = size.cx;
                SendMessageW(control, MCM_GETTODAY, 0, (LPARAM)&today);
                if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &today, NULL,
                        date_text, ARRAYSIZE(date_text)))
                {
                    wsprintfW(today_text, L"%s %s", L"Today:", date_text);
                    if (GetTextExtentPoint32W(dc, today_text, lstrlenW(today_text), &size))
                        today_width = size.cx;
                }
                if (font && GetObjectW(font, sizeof(logfont), &logfont))
                {
                    logfont.lfWeight = FW_BOLD;
                    bold_font = CreateFontIndirectW(&logfont);
                    if (bold_font)
                    {
                        SelectObject(dc, bold_font);
                        if (today_text[0] && GetTextExtentPoint32W(dc, today_text,
                                lstrlenW(today_text), &size))
                            today_bold_width = size.cx;
                        SelectObject(dc, font);
                        DeleteObject(bold_font);
                    }
                }
                fprintf(out, ",\"fontMetrics\":{\"height\":%u,\"externalLeading\":%u,\"internalLeading\":%u,\"textHeight\":%u,\"maxAbbrevDayWidth\":%d,\"digitPairWidth\":%d,\"todayWidth\":%d,\"todayBoldWidth\":%d}",
                        (unsigned int)metrics.tmHeight, (unsigned int)metrics.tmExternalLeading,
                        (unsigned int)metrics.tmInternalLeading,
                        (unsigned int)(metrics.tmHeight + metrics.tmExternalLeading + metrics.tmInternalLeading),
                        max_day_width, pair_width, today_width, today_bold_width);
            }
            if (old_font)
                SelectObject(dc, old_font);
            ReleaseDC(control, dc);
        }
    }

    {
        static const SYSTEMTIME test_dates[] =
        {
            {2020, 1, 3, 1, 0, 0, 0, 0},
            {2020, 11, 3, 11, 0, 0, 0, 0},
            {2020, 12, 4, 31, 0, 0, 0, 0},
            {2022, 2, 2, 22, 0, 0, 0, 0},
        };
        unsigned int test_index;
        int first_test = 1;

        fputs(",\"todayWidthTests\":[", out);
        for (test_index = 0; test_index < ARRAYSIZE(test_dates); test_index++)
        {
            SYSTEMTIME test_date = test_dates[test_index];
            SYSTEMTIME retrieved = {0};
            MCGRIDINFO footer_info;
            BOOL set_result, get_result, footer_result;
            int width = 0, bold_width = 0;

            set_result = (BOOL)SendMessageW(control, MCM_SETTODAY, 0, (LPARAM)&test_date);
            get_result = (BOOL)SendMessageW(control, MCM_GETTODAY, 0, (LPARAM)&retrieved);
            memset(&footer_info, 0, sizeof(footer_info));
            footer_info.cbSize = sizeof(footer_info);
            footer_info.dwPart = MCGIP_FOOTER;
            footer_info.dwFlags = MCGIF_DATE | MCGIF_RECT;
            footer_result = (BOOL)SendMessageW(control, MCM_GETCALENDARGRIDINFO, 0, (LPARAM)&footer_info);
            monthcal_measure_today_text(control, &test_date, &width, &bold_width);

            if (!first_test)
                fputc(',', out);
            first_test = 0;
            fprintf(out, "{\"date\":[%u,%u,%u],\"setResult\":",
                    (unsigned int)test_date.wYear, (unsigned int)test_date.wMonth,
                    (unsigned int)test_date.wDay);
            json_bool(out, set_result);
            fputs(",\"getResult\":", out);
            json_bool(out, get_result);
            monthcal_probe_systemtime(out, "retrieved", &retrieved);
            fprintf(out, ",\"measuredWidth\":%d,\"measuredBoldWidth\":%d,\"maxTodayWidth\":%ld,\"footerResult\":",
                    width, bold_width, (long)SendMessageW(control, MCM_GETMAXTODAYWIDTH, 0, 0));
            json_bool(out, footer_result);
            fprintf(out, ",\"footerRect\":[%ld,%ld,%ld,%ld]",
                    (long)footer_info.rc.left, (long)footer_info.rc.top,
                    (long)footer_info.rc.right, (long)footer_info.rc.bottom);
            monthcal_probe_systemtime(out, "footerStart", &footer_info.stStart);
            monthcal_probe_systemtime(out, "footerEnd", &footer_info.stEnd);
            fputc('}', out);
        }
        fputc(']', out);
        SendMessageW(control, MCM_SETTODAY, 0, (LPARAM)&fixed_today);
    }

    {
        static const SYSTEMTIME candidate_dates[] =
        {
            {2020, 1, 3, 1, 0, 0, 0, 0},
            {2020, 11, 3, 11, 0, 0, 0, 0},
            {2020, 12, 4, 31, 0, 0, 0, 0},
            {2026, 12, 4, 31, 0, 0, 0, 0},
            {9999, 12, 5, 31, 0, 0, 0, 0},
            {9999, 9, 3, 9, 0, 0, 0, 0},
        };
        unsigned int candidate_index;
        int width = 0, bold_width = 0;

        int draw_width = 0, draw_bold_width = 0;

        fputs(",\"todayTextParts\":{", out);
        monthcal_measure_text(control, L"Today:", &width, &bold_width);
        monthcal_measure_draw_text(control, L"Today:", &draw_width, &draw_bold_width);
        fprintf(out, "\"labelWidth\":%d,\"labelBoldWidth\":%d,\"labelDrawWidth\":%d,\"labelDrawBoldWidth\":%d,",
                width, bold_width, draw_width, draw_bold_width);
        monthcal_measure_text(control, L"12/31/2020", &width, &bold_width);
        monthcal_measure_draw_text(control, L"12/31/2020", &draw_width, &draw_bold_width);
        fprintf(out, "\"dateWidth\":%d,\"dateBoldWidth\":%d,\"dateDrawWidth\":%d,\"dateDrawBoldWidth\":%d}",
                width, bold_width, draw_width, draw_bold_width);
        fputs(",\"todayWidthCandidates\":[", out);
        for (candidate_index = 0; candidate_index < ARRAYSIZE(candidate_dates); candidate_index++)
        {
            WCHAR date_text[80], today_text[160];

            monthcal_measure_today_text(control, &candidate_dates[candidate_index], &width, &bold_width);
            today_text[0] = 0;
            if (GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &candidate_dates[candidate_index], NULL,
                    date_text, ARRAYSIZE(date_text)))
                wsprintfW(today_text, L"%s %s", L"Today:", date_text);
            monthcal_measure_draw_text(control, today_text, &draw_width, &draw_bold_width);
            if (candidate_index)
                fputc(',', out);
            fprintf(out, "{\"date\":[%u,%u,%u],\"width\":%d,\"boldWidth\":%d,\"drawWidth\":%d,\"drawBoldWidth\":%d}",
                    (unsigned int)candidate_dates[candidate_index].wYear,
                    (unsigned int)candidate_dates[candidate_index].wMonth,
                    (unsigned int)candidate_dates[candidate_index].wDay,
                    width, bold_width, draw_width, draw_bold_width);
        }
        fputc(']', out);
    }

    {
        SYSTEMTIME now = {0}, retrieved = {0};
        BOOL set_result, get_result;
        int restored;

        GetLocalTime(&now);
        set_result = (BOOL)SendMessageW(control, MCM_SETTODAY, 0, 0);
        get_result = (BOOL)SendMessageW(control, MCM_GETTODAY, 0, (LPARAM)&retrieved);
        restored = retrieved.wYear == now.wYear && retrieved.wMonth == now.wMonth &&
                retrieved.wDay == now.wDay;
        fputs(",\"nullTodayTest\":{\"setResult\":", out);
        json_bool(out, set_result);
        fputs(",\"getResult\":", out);
        json_bool(out, get_result);
        fprintf(out, ",\"restoredDate\":%s", restored ? "true" : "false");
        fputc('}', out);
        SendMessageW(control, MCM_SETTODAY, 0, (LPARAM)&fixed_today);
    }

    {
        static const int font_heights[] = {-9, -11, -13, -16, -20};
        HFONT original_font = (HFONT)SendMessageW(control, WM_GETFONT, 0, 0);
        unsigned int font_index;
        int first_font_case = 1;

        {
            static const struct
            {
                const char *name;
                const WCHAR *face;
            } logical_fonts[] =
            {
                {"createdMsShellDlg", L"MS Shell Dlg"},
                {"createdMicrosoftSansSerif", L"Microsoft Sans Serif"},
                {"createdTahoma", L"Tahoma"},
                {"createdMissing", L"LiberNTDefinitelyMissingFont"},
            };
            unsigned int logical_index;
            int first_stock_font = 1;

            fputs(",\"stockFonts\":{", out);
            monthcal_probe_font_object(out, control, "system", GetStockObject(SYSTEM_FONT), &first_stock_font);
            monthcal_probe_font_object(out, control, "defaultGui", GetStockObject(DEFAULT_GUI_FONT), &first_stock_font);
            for (logical_index = 0; logical_index < ARRAYSIZE(logical_fonts); logical_index++)
            {
                HFONT logical_font = CreateFontW(-11, 0, 0, 0, FW_NORMAL,
                        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                        logical_fonts[logical_index].face);

                if (!logical_font)
                    continue;
                monthcal_probe_font_object(out, control, logical_fonts[logical_index].name,
                        logical_font, &first_stock_font);
                DeleteObject(logical_font);
            }
            fputc('}', out);
        }

        fputs(",\"fontCases\":[", out);
        for (font_index = 0; font_index < ARRAYSIZE(font_heights); font_index++)
        {
            HFONT font = CreateFontW(font_heights[font_index], 0, 0, 0, FW_NORMAL,
                    FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                    CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                    L"Tahoma");
            HFONT old_font = NULL;
            TEXTMETRICW metrics;
            RECT rect, min_rect = {0, 0, 0, 0}, cell_rect = {0, 0, 0, 0};
            HDC dc;
            HFONT control_font;
            LOGFONTW control_logfont;
            BOOL has_control_logfont;
            int day, max_day_width = 0, pair_width = 0;

            if (!font)
                continue;
            SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
            control_font = (HFONT)SendMessageW(control, WM_GETFONT, 0, 0);
            has_control_logfont = control_font &&
                GetObjectW(control_font, sizeof(control_logfont), &control_logfont) == sizeof(control_logfont);
            dc = GetDC(control);
            memset(&metrics, 0, sizeof(metrics));
            if (dc)
            {
                old_font = SelectObject(dc, font);
                GetTextMetricsW(dc, &metrics);
                for (day = 0; day < 7; day++)
                {
                    WCHAR day_name[40];
                    SIZE size;

                    if (GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVDAYNAME1 + day,
                            day_name, ARRAYSIZE(day_name)) &&
                            GetTextExtentPoint32W(dc, day_name, lstrlenW(day_name), &size) &&
                            size.cx > max_day_width)
                        max_day_width = size.cx;
                }
                if (old_font)
                    SelectObject(dc, old_font);
                ReleaseDC(control, dc);
            }
            if (dc)
            {
                SIZE size;

                dc = GetDC(control);
                old_font = SelectObject(dc, font);
                if (GetTextExtentPoint32W(dc, L"00", 2, &size))
                    pair_width = size.cx;
                SelectObject(dc, old_font);
                ReleaseDC(control, dc);
            }
            SendMessageW(control, MCM_GETMINREQRECT, 0, (LPARAM)&min_rect);
            if (!first_font_case)
                fputc(',', out);
            first_font_case = 0;
            fprintf(out, "{\"height\":%d,\"fontMatches\":%s",
                    font_heights[font_index], control_font == font ? "true" : "false");
            if (has_control_logfont)
                fprintf(out, ",\"controlFontHeight\":%ld,\"controlFontWeight\":%ld",
                        (long)control_logfont.lfHeight, (long)control_logfont.lfWeight);
            fprintf(out, ",\"textHeight\":%u,\"maxAbbrevDayWidth\":%d,\"digitPairWidth\":%d,\"maxTodayWidth\":%ld",
                    (unsigned int)(metrics.tmHeight + metrics.tmExternalLeading + metrics.tmInternalLeading),
                    max_day_width, pair_width,
                    (long)SendMessageW(control, MCM_GETMAXTODAYWIDTH, 0, 0));
            monthcal_probe_rect(out, "minReqRect", &min_rect);
            if (monthcal_query_part_rect(control, MCGIP_CALENDARCONTROL, &rect))
                monthcal_probe_rect(out, "calendarControlRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_PREV, &rect))
                monthcal_probe_rect(out, "prevRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_NEXT, &rect))
                monthcal_probe_rect(out, "nextRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_FOOTER, &rect))
                monthcal_probe_rect(out, "footerRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_CALENDAR, &rect))
                monthcal_probe_rect(out, "calendarRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_CALENDARHEADER, &rect))
                monthcal_probe_rect(out, "calendarHeaderRect", &rect);
            if (monthcal_query_part_rect(control, MCGIP_CALENDARBODY, &rect))
                monthcal_probe_rect(out, "calendarBodyRect", &rect);
            if (monthcal_query_cell_rect(control, 0, 0, &cell_rect))
                monthcal_probe_rect(out, "cellRect", &cell_rect);
            if (monthcal_query_cell_rect(control, -1, 0, &cell_rect))
                monthcal_probe_rect(out, "weekdayCellRect", &cell_rect);
            fputc('}', out);
            SendMessageW(control, WM_SETFONT, (WPARAM)original_font, TRUE);
            DeleteObject(font);
        }
        fputc(']', out);
        SendMessageW(control, MCM_SETTODAY, 0, (LPARAM)&fixed_today);
    }

    {
        /* Hit-test points are derived from the control's own layout rectangles so
         * that each probe lands in the same semantic region on every OS regardless
         * of the realized font metrics.  The echoed point coordinates are probe
         * inputs, not product behavior. */
        RECT footer_rect = {0}, control_rect = {0}, cell_rect = {0};
        RECT prev_rect = {0}, next_rect = {0}, client_rect = {0};
        int first_hit = 1;
        HFONT parent_font;
        BOOL have_cell;
        int cx, cy;

        GetClientRect(control, &client_rect);
        monthcal_query_part_rect(control, MCGIP_FOOTER, &footer_rect);
        monthcal_query_part_rect(control, MCGIP_CALENDARCONTROL, &control_rect);
        monthcal_query_part_rect(control, MCGIP_PREV, &prev_rect);
        monthcal_query_part_rect(control, MCGIP_NEXT, &next_rect);

        fputs(",\"hitTests\":[", out);

        cx = (int)((footer_rect.left + footer_rect.right) / 2);
        cy = (int)((footer_rect.top + footer_rect.bottom) / 2);
        monthcal_probe_hittest(out, control, "footerCenter", cx, cy, &first_hit);
        monthcal_probe_hittest(out, control, "footerLeft", (int)footer_rect.left + 1, cy, &first_hit);
        monthcal_probe_hittest(out, control, "footerRight", (int)footer_rect.right - 1, cy, &first_hit);
        monthcal_probe_hittest(out, control, "footerBottom", cx, (int)footer_rect.bottom - 1, &first_hit);
        monthcal_probe_hittest(out, control, "footerMarginLeft", (int)footer_rect.left - 2, cy, &first_hit);
        monthcal_probe_hittest(out, control, "footerMarginRight", (int)footer_rect.right + 2, cy, &first_hit);

        /* Entries are emitted unconditionally so that both sides always produce
         * the same sequence; a failed rectangle query degenerates to (-1,-1),
         * which the comparison then reports as a product difference. */
        have_cell = monthcal_query_cell_rect(control, 3, 3, &cell_rect);
        monthcal_probe_hittest(out, control, "cellCenterR3C3",
                have_cell ? (int)((cell_rect.left + cell_rect.right) / 2) : -1,
                have_cell ? (int)((cell_rect.top + cell_rect.bottom) / 2) : -1, &first_hit);
        have_cell = monthcal_query_cell_rect(control, 0, 0, &cell_rect);
        monthcal_probe_hittest(out, control, "cellCenterR0C0",
                have_cell ? (int)((cell_rect.left + cell_rect.right) / 2) : -1,
                have_cell ? (int)((cell_rect.top + cell_rect.bottom) / 2) : -1, &first_hit);
        have_cell = monthcal_query_cell_rect(control, -1, 3, &cell_rect);
        monthcal_probe_hittest(out, control, "weekdayCenterC3",
                have_cell ? (int)((cell_rect.left + cell_rect.right) / 2) : -1,
                have_cell ? (int)((cell_rect.top + cell_rect.bottom) / 2) : -1, &first_hit);

        monthcal_probe_hittest(out, control, "prevCenter",
                (int)((prev_rect.left + prev_rect.right) / 2),
                (int)((prev_rect.top + prev_rect.bottom) / 2), &first_hit);
        monthcal_probe_hittest(out, control, "nextCenter",
                (int)((next_rect.left + next_rect.right) / 2),
                (int)((next_rect.top + next_rect.bottom) / 2), &first_hit);
        monthcal_probe_hittest(out, control, "titleEmpty",
                (int)prev_rect.right + 2,
                (int)((prev_rect.top + prev_rect.bottom) / 2), &first_hit);

        monthcal_probe_hittest(out, control, "outsideLeft",
                (int)(control_rect.left / 2), (int)(client_rect.bottom / 2), &first_hit);
        monthcal_probe_hittest(out, control, "cornerTopLeft", 1, 1, &first_hit);
        monthcal_probe_hittest(out, control, "cornerBottomRight",
                (int)client_rect.right - 1, (int)client_rect.bottom - 1, &first_hit);
        monthcal_probe_hittest(out, control, "beyondClient",
                (int)client_rect.right + 5, (int)client_rect.bottom + 5, &first_hit);
        fputc(']', out);

        monthcal_probe_created_control(out, parent, "noFontCreate", NULL);
        parent_font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Tahoma");
        if (parent_font)
        {
            monthcal_probe_created_control(out, parent, "parentFontCreate", parent_font);
            DeleteObject(parent_font);
        }
    }

    fputs(",\"entries\":{", out);
    for (i = 0; i < ARRAYSIZE(simple_parts); i++)
    {
        int calendar = 0;
        monthcal_probe_grid_entry(out, control, simple_names[i], simple_parts[i], calendar, 0, 0);
    }
    for (row_index = 0; row_index < ARRAYSIZE(probe_rows); row_index++)
    {
        char label[64];
        sprintf(label, "row%d", probe_rows[row_index]);
        monthcal_probe_grid_entry(out, control, label, MCGIP_CALENDARROW, 0, probe_rows[row_index], 0);
    }
    for (row_index = 0; row_index < ARRAYSIZE(probe_rows); row_index++)
        for (col_index = 0; col_index < ARRAYSIZE(probe_cols); col_index++)
            monthcal_probe_grid_entry(out, control, NULL, MCGIP_CALENDARCELL, 0,
                    probe_rows[row_index], probe_cols[col_index]);
    fputs("}}\n", out);
    rc = 0;

done:
    if (out && close_output(out))
        rc = 1;
    DestroyWindow(parent);
    return rc;
}

enum range_probe_kind
{
    RANGE_PROBE_TRACKBAR,
    RANGE_PROBE_PROGRESS,
    RANGE_PROBE_UPDOWN,
    RANGE_PROBE_SCROLLBAR,
};

struct range_probe_def
{
    const WCHAR *name;
    const WCHAR *class_name;
    DWORD style;
    enum range_probe_kind kind;
};

static LRESULT range_probe_reset(HWND control, enum range_probe_kind kind)
{
    SCROLLINFO scroll = {sizeof(scroll)};

    switch (kind)
    {
    case RANGE_PROBE_TRACKBAR:
        return SendMessageW(control, TBM_SETPOS, TRUE, 27);
    case RANGE_PROBE_PROGRESS:
        return SendMessageW(control, PBM_SETPOS, 27, 0);
    case RANGE_PROBE_UPDOWN:
        return SendMessageW(control, UDM_SETPOS32, 0, 27);
    case RANGE_PROBE_SCROLLBAR:
        scroll.fMask = SIF_POS;
        scroll.nPos = 27;
        return SetScrollInfo(control, SB_CTL, &scroll, TRUE);
    }
    return 0;
}

static long range_probe_raw_position(HWND control, enum range_probe_kind kind)
{
    SCROLLINFO scroll = {sizeof(scroll)};

    switch (kind)
    {
    case RANGE_PROBE_TRACKBAR:
        return (long)SendMessageW(control, TBM_GETPOS, 0, 0);
    case RANGE_PROBE_PROGRESS:
        return (long)SendMessageW(control, PBM_GETPOS, 0, 0);
    case RANGE_PROBE_UPDOWN:
        return (long)(short)LOWORD(SendMessageW(control, UDM_GETPOS32, 0, 0));
    case RANGE_PROBE_SCROLLBAR:
        scroll.fMask = SIF_POS;
        if (GetScrollInfo(control, SB_CTL, &scroll))
            return scroll.nPos;
        return -9999;
    }
    return -9999;
}

static void range_probe_pattern_properties(FILE *out, IUIAutomationRangeValuePattern *pattern, const char *prefix)
{
    double number = 0.0;
    BOOL boolean = FALSE;
    HRESULT hr;

    fprintf(out, ",\"%s\":{\"available\":true", prefix);
    hr = IUIAutomationRangeValuePattern_get_CurrentValue(pattern, &number);
    fprintf(out, ",\"value\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_double(out, number); fputc('}', out);
    number = 0.0;
    hr = IUIAutomationRangeValuePattern_get_CurrentMinimum(pattern, &number);
    fprintf(out, ",\"minimum\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_double(out, number); fputc('}', out);
    number = 0.0;
    hr = IUIAutomationRangeValuePattern_get_CurrentMaximum(pattern, &number);
    fprintf(out, ",\"maximum\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_double(out, number); fputc('}', out);
    number = 0.0;
    hr = IUIAutomationRangeValuePattern_get_CurrentSmallChange(pattern, &number);
    fprintf(out, ",\"smallChange\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_double(out, number); fputc('}', out);
    number = 0.0;
    hr = IUIAutomationRangeValuePattern_get_CurrentLargeChange(pattern, &number);
    fprintf(out, ",\"largeChange\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_double(out, number); fputc('}', out);
    hr = IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(pattern, &boolean);
    fprintf(out, ",\"isReadOnly\":{\"hr\":"); json_hresult(out, hr); fputs(",\"v\":", out); json_bool(out, boolean); fputc('}', out);
    fputc('}', out);
}

static LRESULT range_probe_reset_scrollbar_full(HWND control)
{
    SCROLLINFO scroll = {sizeof(scroll)};

    scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    scroll.nMin = -20;
    scroll.nMax = 100;
    scroll.nPage = 20;
    scroll.nPos = 27;
    return SetScrollInfo(control, SB_CTL, &scroll, TRUE);
}

static void range_probe_scroll_capture_reset(void);

struct range_probe_operation_state
{
    LRESULT resetResult;
    DWORD resetLastError;
    long prePosition;
};

static void range_probe_begin_scrollbar_operation(HWND control, struct range_probe_operation_state *state)
{
    SetLastError(0);
    state->resetResult = range_probe_reset_scrollbar_full(control);
    state->resetLastError = GetLastError();
    state->prePosition = range_probe_raw_position(control, RANGE_PROBE_SCROLLBAR);
    range_probe_scroll_capture_reset();
}

static void range_probe_window_facts(FILE *out, HWND control, IUIAutomationElement *element)
{
    WCHAR class_name[128] = {0};
    UIA_HWND uia_hwnd = NULL;
    HRESULT hwnd_hr = E_POINTER;
    LONG_PTR class_extra = -1;
    LONG style = 0, exstyle = 0;

    GetClassNameW(control, class_name, ARRAYSIZE(class_name));
    if (IsWindow(control))
    {
        class_extra = GetClassLongPtrW(control, GCL_CBWNDEXTRA);
        style = GetWindowLongW(control, GWL_STYLE);
        exstyle = GetWindowLongW(control, GWL_EXSTYLE);
    }
    if (element)
        hwnd_hr = IUIAutomationElement_get_CurrentNativeWindowHandle(element, &uia_hwnd);

    fputs(",\"windowFacts\":{\"className\":", out);
    json_utf8(out, class_name);
    fprintf(out, ",\"hwnd\":\"%llx\",\"classExtra\":%lld,\"style\":\"0x%lx\",\"exStyle\":\"0x%lx\",\"isWindow\":",
            (unsigned long long)(ULONG_PTR)control, (long long)class_extra,
            (unsigned long)style, (unsigned long)exstyle);
    json_bool(out, IsWindow(control));
    fputs(",\"isEnabled\":", out);
    json_bool(out, IsWindowEnabled(control));
    fputs(",\"uiaHwndHr\":", out);
    json_hresult(out, hwnd_hr);
    fprintf(out, ",\"uiaNativeWindowHandle\":\"%llx\",\"uiaMatchesControl\":",
            (unsigned long long)(ULONG_PTR)uia_hwnd);
    json_bool(out, SUCCEEDED(hwnd_hr) && (HWND)uia_hwnd == control);
    fputc('}', out);
}

struct range_probe_scroll_capture
{
    unsigned int messages;
    UINT mask;
    UINT cbSize;
    int pos;
    int trackPos;
    WPARAM wparam;
    LRESULT procResult;
};

static struct range_probe_scroll_capture range_probe_scroll_capture_data;
static WNDPROC range_probe_scrollbar_old_proc;

static LRESULT CALLBACK range_probe_scrollbar_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    LRESULT result;

    if (message == SBM_SETSCROLLINFO)
    {
        SCROLLINFO *info = (SCROLLINFO *)lparam;

        range_probe_scroll_capture_data.messages++;
        range_probe_scroll_capture_data.wparam = wparam;
        range_probe_scroll_capture_data.mask = info ? info->fMask : 0;
        range_probe_scroll_capture_data.cbSize = info ? info->cbSize : 0;
        range_probe_scroll_capture_data.pos = info ? info->nPos : 0;
        range_probe_scroll_capture_data.trackPos = info ? info->nTrackPos : 0;
    }
    result = CallWindowProcW(range_probe_scrollbar_old_proc, hwnd, message, wparam, lparam);
    if (message == SBM_SETSCROLLINFO)
        range_probe_scroll_capture_data.procResult = result;
    return result;
}

static void range_probe_scroll_capture_reset(void)
{
    memset(&range_probe_scroll_capture_data, 0, sizeof(range_probe_scroll_capture_data));
}

static void range_probe_direct_scrollbar_result(FILE *out, HWND control, const char *name, LRESULT result,
        const struct range_probe_operation_state *state, DWORD operation_error)
{
    fprintf(out, ",\"%s\":{\"result\":%ld,\"resetResult\":%ld,\"resetLastError\":%lu,\"prePosition\":%ld,\"rawPosition\":%ld,\"messagePos\":%ld,\"lastError\":%lu", name,
            (long)result, (long)state->resetResult, (unsigned long)state->resetLastError, state->prePosition,
            range_probe_raw_position(control, RANGE_PROBE_SCROLLBAR),
            (long)SendMessageW(control, SBM_GETPOS, 0, 0), (unsigned long)operation_error);
    fprintf(out, ",\"subclass\":{\"messages\":%u,\"mask\":%u,\"cbSize\":%u,\"pos\":%d,\"trackPos\":%d,\"wparam\":%llu,\"procResult\":%ld}}",
            range_probe_scroll_capture_data.messages, range_probe_scroll_capture_data.mask,
            range_probe_scroll_capture_data.cbSize, range_probe_scroll_capture_data.pos,
            range_probe_scroll_capture_data.trackPos,
            (unsigned long long)range_probe_scroll_capture_data.wparam,
            (long)range_probe_scroll_capture_data.procResult);
}

static void range_probe_direct_scrollbar(FILE *out, HWND control)
{
    struct range_probe_operation_state state;
    SCROLLINFO scroll = {sizeof(scroll)};
    DWORD operation_error;
    LRESULT result;

    fputs(",\"directScrollbar\":{", out);
    fputs("\"target\":7", out);
    range_probe_scroll_capture_reset();
    range_probe_scrollbar_old_proc = (WNDPROC)SetWindowLongPtrW(control, GWLP_WNDPROC,
            (LONG_PTR)range_probe_scrollbar_proc);
    fprintf(out, ",\"subclassInstalled\":");
    json_bool(out, range_probe_scrollbar_old_proc != NULL);

    range_probe_begin_scrollbar_operation(control, &state);
    scroll.fMask = SIF_POS;
    scroll.nPos = 7;
    SetLastError(0);
    result = SetScrollInfo(control, SB_CTL, &scroll, TRUE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "setScrollInfoPos", result, &state, operation_error);

    range_probe_begin_scrollbar_operation(control, &state);
    SetLastError(0);
    result = SendMessageW(control, SBM_SETPOS, 7, TRUE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "sendMessageSetPos", result, &state, operation_error);

    {
        typedef INT (WINAPI *NtUserSetScrollInfoFn)(HWND, INT, LPCSCROLLINFO, BOOL);
        HMODULE win32u = GetModuleHandleW(L"win32u.dll");
        NtUserSetScrollInfoFn nt_set_scroll_info = win32u ?
                (NtUserSetScrollInfoFn)GetProcAddress(win32u, "NtUserSetScrollInfo") : NULL;

        range_probe_begin_scrollbar_operation(control, &state);
        memset(&scroll, 0, sizeof(scroll));
        scroll.cbSize = sizeof(scroll);
        scroll.fMask = SIF_POS;
        scroll.nPos = 7;
        SetLastError(0);
        result = nt_set_scroll_info ? nt_set_scroll_info(control, SB_CTL, &scroll, TRUE) : -1;
        operation_error = GetLastError();
        range_probe_direct_scrollbar_result(out, control, "ntUserSetScrollInfoPos", result, &state, operation_error);

        range_probe_begin_scrollbar_operation(control, &state);
        memset(&scroll, 0, sizeof(scroll));
        scroll.cbSize = sizeof(scroll);
        scroll.fMask = SIF_POS | 0x1000;
        scroll.nPos = 7;
        SetLastError(0);
        result = nt_set_scroll_info ? nt_set_scroll_info(control, SB_CTL, &scroll, TRUE) : -1;
        operation_error = GetLastError();
        range_probe_direct_scrollbar_result(out, control, "ntUserSetScrollInfoPosPrev", result, &state, operation_error);
    }

    range_probe_begin_scrollbar_operation(control, &state);
    memset(&scroll, 0, sizeof(scroll));
    scroll.cbSize = sizeof(scroll);
    scroll.fMask = SIF_POS | 0x1000;
    scroll.nPos = 7;
    SetLastError(0);
    result = SetScrollInfo(control, SB_CTL, &scroll, TRUE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "setScrollInfoPosPrevZero", result, &state, operation_error);

    range_probe_begin_scrollbar_operation(control, &state);
    memset(&scroll, 0, sizeof(scroll));
    scroll.cbSize = sizeof(scroll);
    scroll.fMask = SIF_POS | 0x1000;
    scroll.nMin = 12345;
    scroll.nMax = -12345;
    scroll.nPage = 999;
    scroll.nPos = 7;
    scroll.nTrackPos = 321;
    SetLastError(0);
    result = SetScrollInfo(control, SB_CTL, &scroll, TRUE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "setScrollInfoPosPrevGarbage", result, &state, operation_error);

    range_probe_begin_scrollbar_operation(control, &state);
    SetLastError(0);
    result = SetScrollPos(control, SB_CTL, 7, TRUE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "setScrollPos", result, &state, operation_error);

    range_probe_begin_scrollbar_operation(control, &state);
    SetLastError(0);
    result = SetScrollPos(control, SB_CTL, 7, FALSE);
    operation_error = GetLastError();
    range_probe_direct_scrollbar_result(out, control, "setScrollPosNoRedraw", result, &state, operation_error);

    range_probe_reset_scrollbar_full(control);
    if (range_probe_scrollbar_old_proc)
        SetWindowLongPtrW(control, GWLP_WNDPROC, (LONG_PTR)range_probe_scrollbar_old_proc);
    range_probe_scrollbar_old_proc = NULL;
    fputc('}', out);
}

static HWND create_range_probe_control(HWND parent, const struct range_probe_def *def, int y)
{
    INITCOMMONCONTROLSEX classes = {sizeof(classes), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS | ICC_UPDOWN_CLASS};
    HWND buddy, control;

    InitCommonControlsEx(&classes);
    if (def->kind == RANGE_PROBE_UPDOWN)
    {
        buddy = add_control(parent, L"Edit", L"27", ES_AUTOHSCROLL, 10, y, 90, 24, 2000, WS_EX_CLIENTEDGE);
        (void)buddy;
    }
    control = add_control(parent, def->class_name, L"", def->style, 110, y, 140, 28, 2001, 0);
    if (!control)
        return NULL;
    switch (def->kind)
    {
    case RANGE_PROBE_TRACKBAR:
        SendMessageW(control, TBM_SETRANGEMIN, FALSE, -20);
        SendMessageW(control, TBM_SETRANGEMAX, FALSE, 100);
        SendMessageW(control, TBM_SETLINESIZE, 0, 3);
        SendMessageW(control, TBM_SETPAGESIZE, 0, 12);
        SendMessageW(control, TBM_SETPOS, TRUE, 27);
        break;
    case RANGE_PROBE_PROGRESS:
        SendMessageW(control, PBM_SETRANGE32, -20, 100);
        SendMessageW(control, PBM_SETPOS, 27, 0);
        break;
    case RANGE_PROBE_UPDOWN:
        SendMessageW(control, UDM_SETRANGE32, -20, 100);
        SendMessageW(control, UDM_SETPOS32, 0, 27);
        break;
    case RANGE_PROBE_SCROLLBAR:
    {
        SCROLLINFO scroll = {sizeof(scroll)};
        scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        scroll.nMin = -20;
        scroll.nMax = 100;
        scroll.nPage = 20;
        scroll.nPos = 27;
        SetScrollInfo(control, SB_CTL, &scroll, TRUE);
        break;
    }
    }
    return control;
}

static int probe_range_patterns(const WCHAR *output_path)
{
    static const struct range_probe_def defs[] = {
        {L"trackbar", TRACKBAR_CLASSW, TBS_AUTOTICKS, RANGE_PROBE_TRACKBAR},
        {L"progress", PROGRESS_CLASSW, 0, RANGE_PROBE_PROGRESS},
        {L"updown", UPDOWN_CLASSW, UDS_AUTOBUDDY | UDS_SETBUDDYINT | UDS_ALIGNRIGHT, RANGE_PROBE_UPDOWN},
        {L"scrollbar", L"ScrollBar", SBS_HORZ, RANGE_PROBE_SCROLLBAR},
    };
    static const double inputs[] = {-30.0, -20.0, -1.0, -0.9, 0.0, 27.0, 39.0, 40.5, 40.9, 50.0, 100.0, 100.3, 101.0, 120.0, NAN};
    WNDCLASSW cls = {0};
    IUIAutomationElement *element = NULL;
    IUIAutomation *uia = NULL;
    HWND parent, control;
    unsigned int i, j;
    FILE *out = NULL;
    HRESULT hr;
    int rc = 1;
    MSG msg;

    cls.lpfnWndProc = gallery_wndproc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"LiberNTUIARangeProbe";
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return 3;
    parent = CreateWindowExW(0, cls.lpszClassName, L"LiberNT UIA Range Probe", WS_OVERLAPPEDWINDOW,
            100, 100, 300, 260, NULL, NULL, cls.hInstance, NULL);
    if (!parent)
        return 3;
    ShowWindow(parent, SW_SHOW);
    UpdateWindow(parent);
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    {
        DestroyWindow(parent);
        return 3;
    }
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    if (FAILED(hr) || !uia)
        goto done;
    out = _wfopen(output_path, L"wb");
    if (!out)
        goto done;
    fputs("{\"format\":1,\"range\":-20,\"rangeMax\":100,\"initialRawPosition\":27,\"controls\":{", out);

    for (i = 0; i < ARRAYSIZE(defs); i++)
    {
        IUIAutomationRangeValuePattern *pattern = NULL;

        if (i)
            fputc(',', out);
        control = create_range_probe_control(parent, &defs[i], 10 + (int)i * 45);
        json_utf8(out, defs[i].name);
        fprintf(out, ":{\"created\":");
        json_bool(out, control != NULL);
        if (!control)
        {
            fputc('}', out);
            continue;
        }
        element = NULL;
        hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)control, &element);
        fprintf(out, ",\"elementHr\":"); json_hresult(out, hr);
        if (SUCCEEDED(hr) && element)
        {
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_RangeValuePatternId,
                    &IID_IUIAutomationRangeValuePattern, (void **)&pattern);
            fprintf(out, ",\"patternHr\":"); json_hresult(out, hr);
        }
        range_probe_window_facts(out, control, element);
        fputs(",\"initial\":{", out);
        fprintf(out, "\"rawPosition\":%ld", range_probe_raw_position(control, defs[i].kind));
        if (pattern)
            range_probe_pattern_properties(out, pattern, "pattern");
        else
            fputs(",\"pattern\":{\"available\":false}", out);
        fputs("}", out);

        fputs(",\"cases\":[", out);
        if (pattern)
        {
            for (j = 0; j < ARRAYSIZE(inputs); j++)
            {
                double before = 0.0, after = 12345.0;
                HRESULT read_hr, set_hr;
                LRESULT reset_result;
                long pre_position;

                reset_result = range_probe_reset(control, defs[i].kind);
                pre_position = range_probe_raw_position(control, defs[i].kind);
                if (j)
                    fputc(',', out);
                set_hr = IUIAutomationRangeValuePattern_SetValue(pattern, inputs[j]);
                read_hr = IUIAutomationRangeValuePattern_get_CurrentValue(pattern, &after);
                fprintf(out, "{\"input\":");
                if (isnan(inputs[j]))
                    fputs("\"NaN\"", out);
                else
                    fprintf(out, "%.17g", inputs[j]);
                fprintf(out, ",\"setHr\":"); json_hresult(out, set_hr);
                fprintf(out, ",\"resetResult\":%ld,\"prePosition\":%ld", (long)reset_result, pre_position);
                fprintf(out, ",\"rawPosition\":%ld", range_probe_raw_position(control, defs[i].kind));
                fprintf(out, ",\"valueHr\":"); json_hresult(out, read_hr);
                fputs(",\"uiaValue\":", out); json_double(out, after); fputc('}', out);
                (void)before;
            }
        }
        fputc(']', out);
        if (defs[i].kind == RANGE_PROBE_SCROLLBAR)
            range_probe_direct_scrollbar(out, control);
        fputc('}', out);
        if (pattern)
            IUIAutomationRangeValuePattern_Release(pattern);
        if (element)
            IUIAutomationElement_Release(element);
        DestroyWindow(control);
    }
    fputs("}}\n", out);
    rc = 0;

done:
    if (out && close_output(out))
        rc = 1;
    if (uia)
        IUIAutomation_Release(uia);
    CoUninitialize();
    DestroyWindow(parent);
    return rc;
}

static int selftest_gallery(const WCHAR *output_path, const WCHAR *msaa_path, const WCHAR *raw_path)
{
    DWORD end = GetTickCount() + 500;
    int failures = 0;
    HWND window;
    MSG msg;
    int rc;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
    {
        fprintf(stderr, "selftest CoInitialize failed %#lx\n", hr);
        return 3;
    }
    window = create_gallery_window(gallery_selftest_class, &failures);
    if (!window)
    {
        CoUninitialize();
        return 3;
    }
    SetFocus(window);
    while ((int)(end - GetTickCount()) > 0 && PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    rc = dump_gallery_hwnd(window, output_path);
    if (raw_path)
    {
        int raw_rc = dump_gallery_hwnd_view(window, raw_path, TRUE);
        if (!rc)
            rc = raw_rc;
    }
    if (msaa_path)
    {
        int msaa_rc = dump_msaa_hwnd(window, msaa_path);
        if (!rc)
            rc = msaa_rc;
    }
    if (!rc && failures)
        rc = 4;
    DestroyWindow(window);
    CoUninitialize();
    return rc;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command_line, int show)
{
    LPWSTR *argv;
    int argc = 0, i;
    const WCHAR *dump_path = NULL, *msaa_path = NULL, *raw_path = NULL, *ready_path = NULL, *title = gallery_title;
    const WCHAR *probe_range_path = NULL, *probe_monthcal_path = NULL;
    int serve = 1;

    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 2;
    /* Pin NLS-dependent control text to the same user locale on both test systems. */
    SetThreadLocale(0x0409);
    SetThreadUILanguage(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    if (argc > 1 && !lstrcmpW(argv[1], L"--detached"))
    {
        i = spawn_detached(argc, argv);
        LocalFree(argv);
        return i;
    }
    for (i = 1; i < argc; i++)
    {
        if (!lstrcmpW(argv[i], L"--serve"))
            serve = 1;
        else if (!lstrcmpW(argv[i], L"--dump") && i + 1 < argc)
        {
            dump_path = argv[++i];
            serve = 0;
        }
        else if (!lstrcmpW(argv[i], L"--selftest") && i + 1 < argc)
        {
            dump_path = argv[++i];
            serve = 2;
        }
        else if (!lstrcmpW(argv[i], L"--probe-range") && i + 1 < argc)
        {
            probe_range_path = argv[++i];
            serve = 3;
        }
        else if (!lstrcmpW(argv[i], L"--probe-monthcal") && i + 1 < argc)
        {
            probe_monthcal_path = argv[++i];
            serve = 4;
        }
        else if (!lstrcmpW(argv[i], L"--msaa") && i + 1 < argc)
            msaa_path = argv[++i];
        else if (!lstrcmpW(argv[i], L"--raw-dump") && i + 1 < argc)
            raw_path = argv[++i];
        else if (!lstrcmpW(argv[i], L"--ready") && i + 1 < argc)
            ready_path = argv[++i];
        else if (!lstrcmpW(argv[i], L"--title") && i + 1 < argc)
            title = argv[++i];
    }

    if (serve == 1)
        i = serve_gallery(ready_path);
    else if (serve == 2)
        i = selftest_gallery(dump_path, msaa_path, raw_path);
    else if (serve == 3)
        i = probe_range_patterns(probe_range_path);
    else if (serve == 4)
        i = probe_monthcal(probe_monthcal_path);
    else if (dump_path)
        i = dump_gallery(title, dump_path, msaa_path, raw_path);
    else
        i = 2;
    LocalFree(argv);
    return i;
}
