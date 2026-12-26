/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify regedit LINE_INFO release on root-node selection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "regedit.h"
#include "lineinfo_alloc.h"

#include <apitest.h>

static HWND CreateParentWindow(void)
{
    WNDCLASSW Class;
    ATOM Atom;

    memset(&Class, 0, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"RegeditLineInfoLifetimeTest";

    Atom = RegisterClassW(&Class);
    if (Atom == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;

    return CreateWindowExW(0,
                           Class.lpszClassName,
                           L"Regedit LINE_INFO lifetime test",
                           WS_OVERLAPPEDWINDOW,
                           0,
                           0,
                           640,
                           480,
                           NULL,
                           NULL,
                           Class.hInstance,
                           NULL);
}

static HTREEITEM InsertRootItem(HWND TreeWindow)
{
    TVINSERTSTRUCTW Insert;

    memset(&Insert, 0, sizeof(Insert));
    Insert.hInsertAfter = TVI_ROOT;
    Insert.item.mask = TVIF_TEXT;
    Insert.item.pszText = (LPWSTR)L"My Computer";

    return TreeView_InsertItem(TreeWindow, &Insert);
}

static void DestroyTestWindow(HWND Window)
{
    if (Window != NULL)
        DestroyWindow(Window);
}

static void DestroyTestWindows(HWND ParentWindow, HWND TreeWindow, HWND AddressWindow)
{
    DestroyTestWindow(g_pChildWnd != NULL ? g_pChildWnd->hListWnd : NULL);
    DestroyTestWindow(TreeWindow);
    DestroyTestWindow(AddressWindow);
    DestroyTestWindow(hStatusBar);
    DestroyTestWindow(ParentWindow);
    free(g_pChildWnd);
    g_pChildWnd = NULL;
}

START_TEST(lineinfo_lifetime)
{
    static const WCHAR AlphaData[] = L"first";
    INITCOMMONCONTROLSEX CommonControls;
    WCHAR KeyPath[128];
    HKEY Key;
    HWND ParentWindow;
    HWND TreeWindow;
    HWND AddressWindow;
    HTREEITEM RootItem;
    DWORD DwordValue;
    DWORD Disposition;
    DWORD Attempt;
    LONG Result;
    BOOL KeyCreated;
    INT RowCount;
    UINT ActiveRows;
    UINT ActiveNames;

    LineinfoAllocReset();
    KeyCreated = FALSE;

    CommonControls.dwSize = sizeof(CommonControls);
    CommonControls.dwICC = ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES;
    ok_bool_true(InitCommonControlsEx(&CommonControls), "InitCommonControlsEx");

    hInst = GetModuleHandleW(NULL);
    ParentWindow = CreateParentWindow();
    ok(ParentWindow != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (ParentWindow == NULL)
        return;

    hFrameWnd = ParentWindow;
    hStatusBar = CreateWindowExW(0,
                                 STATUSCLASSNAMEW,
                                 NULL,
                                 WS_CHILD,
                                 0,
                                 0,
                                 0,
                                 0,
                                 ParentWindow,
                                 NULL,
                                 hInst,
                                 NULL);
    ok(hStatusBar != NULL, "status bar creation failed with %lu\n", GetLastError());

    AddressWindow = CreateWindowExW(0,
                                    L"EDIT",
                                    NULL,
                                    WS_CHILD,
                                    0,
                                    0,
                                    0,
                                    0,
                                    ParentWindow,
                                    NULL,
                                    hInst,
                                    NULL);
    ok(AddressWindow != NULL, "address window creation failed with %lu\n", GetLastError());

    TreeWindow = CreateWindowExW(0,
                                 WC_TREEVIEWW,
                                 NULL,
                                 WS_CHILD,
                                 0,
                                 0,
                                 160,
                                 240,
                                 ParentWindow,
                                 NULL,
                                 hInst,
                                 NULL);
    ok(TreeWindow != NULL, "tree window creation failed with %lu\n", GetLastError());

    g_pChildWnd = calloc(1, sizeof(*g_pChildWnd));
    ok(g_pChildWnd != NULL, "failed to allocate ChildWnd\n");
    if (g_pChildWnd == NULL)
    {
        DestroyTestWindows(ParentWindow, TreeWindow, AddressWindow);
        return;
    }

    g_pChildWnd->hWnd = ParentWindow;
    g_pChildWnd->hTreeWnd = TreeWindow;
    g_pChildWnd->hAddressBarWnd = AddressWindow;
    g_pChildWnd->hListWnd = CreateListView(ParentWindow, (HMENU)LIST_WINDOW, 480);
    ok(g_pChildWnd->hListWnd != NULL, "list window creation failed with %lu\n", GetLastError());

    RootItem = NULL;
    if (TreeWindow != NULL)
        RootItem = InsertRootItem(TreeWindow);
    ok(RootItem != NULL, "root item insertion failed with %lu\n", GetLastError());

    /* Create a fresh key this run owns. The PID-derived name alone can
       collide with a leftover key from an earlier process whose PID was
       reused, so retry with a new suffix until the disposition proves
       the key was created now, and never touch a pre-existing key. */
    for (Attempt = 0; Attempt < 16; Attempt++)
    {
        StringCchPrintfW(KeyPath,
                         ARRAY_SIZE(KeyPath),
                         L"Software\\LiberNTRegeditLineInfoTest%lu-%lu",
                         GetCurrentProcessId(),
                         Attempt);
        Result = RegCreateKeyExW(HKEY_CURRENT_USER,
                                 KeyPath,
                                 0,
                                 NULL,
                                 REG_OPTION_NON_VOLATILE,
                                 KEY_SET_VALUE | KEY_READ,
                                 NULL,
                                 &Key,
                                 &Disposition);
        if (Result != ERROR_SUCCESS)
            break;
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            KeyCreated = TRUE;
            break;
        }
        RegCloseKey(Key);
    }
    ok(KeyCreated, "failed to create a fresh test key, last error %ld\n", Result);
    if (!KeyCreated)
    {
        DestroyTestWindows(ParentWindow, TreeWindow, AddressWindow);
        return;
    }

    Result = RegSetValueExW(Key,
                            L"Alpha",
                            0,
                            REG_SZ,
                            (const BYTE *)AlphaData,
                            sizeof(AlphaData));
    ok_eq_long(Result, ERROR_SUCCESS);

    DwordValue = 42;
    Result = RegSetValueExW(Key,
                            L"Beta",
                            0,
                            REG_DWORD,
                            (const BYTE *)&DwordValue,
                            sizeof(DwordValue));
    ok_eq_long(Result, ERROR_SUCCESS);
    RegCloseKey(Key);

    if (g_pChildWnd->hListWnd != NULL)
    {
        ok_bool_true(RefreshListView(g_pChildWnd->hListWnd,
                                     HKEY_CURRENT_USER,
                                     KeyPath,
                                     TRUE),
                     "RefreshListView");
        RowCount = ListView_GetItemCount(g_pChildWnd->hListWnd);
        ok_eq_int(RowCount, 3);

        ActiveRows = LineinfoAllocActiveCount(FALSE);
        ActiveNames = LineinfoAllocActiveCount(TRUE);
        ok_eq_uint(ActiveRows, (UINT)RowCount);
        ok_eq_uint(ActiveNames, (UINT)RowCount);

        if (RootItem != NULL)
            UpdateAddress(RootItem, HKEY_CURRENT_USER, KeyPath, TRUE);

        ok_eq_int(ListView_GetItemCount(g_pChildWnd->hListWnd), 0);
        ok_eq_uint(LineinfoAllocActiveCount(FALSE), 0);
        ok_eq_uint(LineinfoAllocActiveCount(TRUE), 0);
        ok_eq_uint(LineinfoAllocInvalidFrees(), 0);
        ok_eq_uint(LineinfoAllocDoubleFrees(), 0);
        ok_eq_uint(LineinfoAllocWrongAllocatorFrees(), 0);
        ok_eq_uint(LineinfoAllocOverflows(), 0);
        ok_eq_uint(LineinfoAllocFreeCount(FALSE), LineinfoAllocCount(FALSE));
        ok_eq_uint(LineinfoAllocFreeCount(TRUE), LineinfoAllocCount(TRUE));
    }

    if (KeyCreated)
        RegDeleteKeyW(HKEY_CURRENT_USER, KeyPath);
    DestroyTestWindows(ParentWindow, TreeWindow, AddressWindow);
}
