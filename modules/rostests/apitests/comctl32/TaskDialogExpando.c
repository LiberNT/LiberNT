/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the default texts of the expando button of a task dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <oleacc.h>

typedef HRESULT (WINAPI *FN_TaskDialogIndirect)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);

typedef struct EXPANDO_RESULT
{
    const WCHAR *Expected;
    BOOL Created;
    BOOL Accessible;
    BOOL FoundOk;
    BOOL Found;
} EXPANDO_RESULT;

static BOOL HasName(IAccessible *Accessible, const WCHAR *Expected, int Depth)
{
    VARIANT Self, Children[64];
    LONG Count = 0, Got = 0, i;
    BSTR Name = NULL;
    BOOL Found = FALSE;

    if (Depth > 8)
        return FALSE;
    V_VT(&Self) = VT_I4;
    V_I4(&Self) = CHILDID_SELF;
    if (IAccessible_get_accName(Accessible, Self, &Name) == S_OK && Name && !wcscmp(Name, Expected))
        Found = TRUE;
    SysFreeString(Name);
    if (FAILED(IAccessible_get_accChildCount(Accessible, &Count)))
        return Found;
    if (Count > ARRAYSIZE(Children))
        Count = ARRAYSIZE(Children);
    if (FAILED(AccessibleChildren(Accessible, 0, Count, Children, &Got)))
        return Found;
    for (i = 0; i < Got; ++i)
    {
        if (V_VT(&Children[i]) == VT_DISPATCH && V_DISPATCH(&Children[i]))
        {
            IAccessible *Child = NULL;
            if (!Found &&
                SUCCEEDED(IDispatch_QueryInterface(V_DISPATCH(&Children[i]), &IID_IAccessible, (void **)&Child)))
            {
                Found = HasName(Child, Expected, Depth + 1);
                IAccessible_Release(Child);
            }
            IDispatch_Release(V_DISPATCH(&Children[i]));
        }
        else if (!Found && V_VT(&Children[i]) == VT_I4)
        {
            Name = NULL;
            if (IAccessible_get_accName(Accessible, Children[i], &Name) == S_OK && Name && !wcscmp(Name, Expected))
                Found = TRUE;
            SysFreeString(Name);
        }
    }
    return Found;
}

static HRESULT CALLBACK
ExpandoCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    EXPANDO_RESULT *Result = (EXPANDO_RESULT *)lpRefData;
    IAccessible *Accessible = NULL;

    if (uNotification == TDN_CREATED)
    {
        Result->Created = TRUE;
        if (SUCCEEDED(AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&Accessible)))
        {
            Result->Accessible = TRUE;
            Result->FoundOk = HasName(Accessible, L"OK", 0);
            Result->Found = HasName(Accessible, Result->Expected, 0);
            IAccessible_Release(Accessible);
        }
        PostMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
    }
    return S_OK;
}

static void TestExpando(FN_TaskDialogIndirect pTaskDialogIndirect, BOOL Expanded, const WCHAR *Expected)
{
    TASKDIALOGCONFIG Config;
    EXPANDO_RESULT Result;
    int Button = 0;
    HRESULT hr;

    ZeroMemory(&Config, sizeof(Config));
    ZeroMemory(&Result, sizeof(Result));
    Result.Expected = Expected;
    Config.cbSize = sizeof(Config);
    Config.dwFlags = TDF_EXPAND_FOOTER_AREA | (Expanded ? TDF_EXPANDED_BY_DEFAULT : 0);
    Config.pszWindowTitle = L"Expando";
    Config.pszContent = L"Content";
    Config.pszExpandedInformation = L"Expanded information";
    Config.dwCommonButtons = TDCBF_OK_BUTTON;
    Config.pfCallback = ExpandoCallback;
    Config.lpCallbackData = (LONG_PTR)&Result;

    hr = pTaskDialogIndirect(&Config, &Button, NULL, NULL);
    ok(hr == S_OK, "TaskDialogIndirect returned 0x%08lx\n", hr);
    ok(Result.Created, "the dialog was not created\n");
    ok(Button == IDOK, "Button = %d\n", Button);
    ok(Result.Accessible, "the dialog has no accessible object\n");
    ok(Result.FoundOk, "no element of the dialog is named 'OK'\n");
    ok(Result.Found, "no element of the dialog is named '%S'\n", Expected);
}

START_TEST(TaskDialogExpando)
{
    FN_TaskDialogIndirect pTaskDialogIndirect;
    HMODULE hComctl32 = LoadLibraryW(L"comctl32.dll");
    LANGID Language = PRIMARYLANGID(GetUserDefaultUILanguage());

    pTaskDialogIndirect = (FN_TaskDialogIndirect)GetProcAddress(hComctl32, "TaskDialogIndirect");
    if (!pTaskDialogIndirect)
    {
        skip("TaskDialogIndirect is not available\n");
        return;
    }
    CoInitialize(NULL);
    if (Language == LANG_JAPANESE)
    {
        TestExpando(pTaskDialogIndirect, FALSE, L"\x8a73\x7d30\x306e\x8868\x793a(D)");
        TestExpando(pTaskDialogIndirect, TRUE, L"\x8a73\x7d30\x306e\x975e\x8868\x793a(D)");
    }
    else if (Language == LANG_ENGLISH)
    {
        TestExpando(pTaskDialogIndirect, FALSE, L"See details");
        TestExpando(pTaskDialogIndirect, TRUE, L"Hide details");
    }
    else
        skip("No expected texts for UI language 0x%x\n", GetUserDefaultUILanguage());
    CoUninitialize();
}
