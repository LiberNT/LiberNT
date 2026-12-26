/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Minimal regedit dependencies for the LINE_INFO lifetime test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "regedit.h"

HINSTANCE hInst;
HWND hFrameWnd;
HWND hStatusBar;
HMENU hMenuFrame;
HMENU hPopupMenus;
HFONT hFont;
enum OPTION_FLAGS Options;
WCHAR szTitle[100];
WCHAR szFrameClass[100];
WCHAR szChildClass[100];
const WCHAR g_szGeneralRegKey[] = L"Software\\LiberNT\\RegeditTest";
const WCHAR *reg_class_namesW[] =
{
    L"HKEY_LOCAL_MACHINE",
    L"HKEY_USERS",
    L"HKEY_CLASSES_ROOT",
    L"HKEY_CURRENT_CONFIG",
    L"HKEY_CURRENT_USER",
    L"HKEY_DYN_DATA"
};

LPCWSTR GetItemPath(HWND hwndTV, HTREEITEM hItem, HKEY *phRootKey)
{
    UNREFERENCED_PARAMETER(hwndTV);
    UNREFERENCED_PARAMETER(hItem);
    if (phRootKey)
        *phRootKey = NULL;
    return L"";
}

BOOL SelectNode(HWND hwndTV, LPCWSTR keyPath)
{
    UNREFERENCED_PARAMETER(hwndTV);
    UNREFERENCED_PARAMETER(keyPath);
    return FALSE;
}

void DestroyTreeView(HWND hwndTV)
{
    UNREFERENCED_PARAMETER(hwndTV);
}

void DestroyMainMenu(void)
{
}

HWND CreateTreeView(HWND hwndParent, LPWSTR pHostName, HMENU id)
{
    UNREFERENCED_PARAMETER(hwndParent);
    UNREFERENCED_PARAMETER(pHostName);
    UNREFERENCED_PARAMETER(id);
    return NULL;
}

BOOL TreeWndNotifyProc(HWND hWnd, WPARAM wParam, LPARAM lParam, BOOL *Result)
{
    UNREFERENCED_PARAMETER(hWnd);
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    *Result = FALSE;
    return FALSE;
}

LONG RenameValue(HKEY hKey, LPCWSTR lpSubKey, LPCWSTR lpDestValue, LPCWSTR lpSrcValue)
{
    UNREFERENCED_PARAMETER(hKey);
    UNREFERENCED_PARAMETER(lpSubKey);
    UNREFERENCED_PARAMETER(lpDestValue);
    UNREFERENCED_PARAMETER(lpSrcValue);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

LONG QueryStringValue(HKEY hKey, LPCWSTR lpSubKey, LPCWSTR lpValueName, LPWSTR pszBuffer, DWORD dwBufferLen)
{
    UNREFERENCED_PARAMETER(hKey);
    UNREFERENCED_PARAMETER(lpSubKey);
    UNREFERENCED_PARAMETER(lpValueName);
    if (pszBuffer != NULL && dwBufferLen != 0)
        pszBuffer[0] = UNICODE_NULL;
    return ERROR_FILE_NOT_FOUND;
}

BOOL GetKeyName(LPWSTR pszDest, size_t iDestLength, HKEY hRootKey, LPCWSTR lpSubKey)
{
    UNREFERENCED_PARAMETER(pszDest);
    UNREFERENCED_PARAMETER(iDestLength);
    UNREFERENCED_PARAMETER(hRootKey);
    UNREFERENCED_PARAMETER(lpSubKey);
    return FALSE;
}
