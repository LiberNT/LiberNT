/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a file dialog opens with the given file name selected
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <strsafe.h>

static UINT g_idles;
static PCWSTR g_name;

static LRESULT CALLBACK
OwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ENTERIDLE && wParam == MSGF_DIALOGBOX && !g_idles++)
    {
        HWND Dialog = (HWND)lParam, Focus = GetFocus();
        WCHAR Class[32] = L"", Text[MAX_PATH] = L"";
        DWORD Start = 0xdeadbeef, End = 0xdeadbeef;

        GetClassNameW(Focus, Class, ARRAYSIZE(Class));
        ok(!lstrcmpiW(Class, L"Edit"), "The focus is on %ls\n", Class);
        GetWindowTextW(Focus, Text, ARRAYSIZE(Text));
        ok(!wcscmp(Text, g_name), "The name box holds %ls\n", Text);
        SendMessageW(Focus, EM_GETSEL, (WPARAM)&Start, (LPARAM)&End);
        ok(Start == 0 && End == wcslen(Text), "Selected %lu to %lu of %ls\n", Start, End, Text);
        PostMessageW(Dialog, WM_COMMAND, IDCANCEL, 0);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
TestDialog(HWND Owner, BOOL Save, PCWSTR File)
{
    WCHAR Path[MAX_PATH], Directory[MAX_PATH];
    OPENFILENAMEW Name = { sizeof(Name) };

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchCopyW(Path, ARRAYSIZE(Path), File);
    g_name = File;
    Name.hwndOwner = Owner;
    Name.lpstrFilter = L"All\0*.*\0";
    Name.lpstrFile = Path;
    Name.nMaxFile = ARRAYSIZE(Path);
    Name.lpstrInitialDir = Directory;
    Name.Flags = OFN_EXPLORER | OFN_HIDEREADONLY;

    g_idles = 0;
    ok(!(Save ? GetSaveFileNameW(&Name) : GetOpenFileNameW(&Name)), "The dialog was not cancelled\n");
    ok(g_idles != 0, "The dialog never became idle\n");
}

static void
TestItemDialog(HWND Owner)
{
    IFileSaveDialog *Dialog;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog, (void **)&Dialog);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    g_name = L"Untitled";
    ok(IFileSaveDialog_SetFileName(Dialog, g_name) == S_OK, "SetFileName failed\n");
    g_idles = 0;
    hr = IFileSaveDialog_Show(Dialog, Owner);
    ok(hr == HRESULT_FROM_WIN32(ERROR_CANCELLED), "Show returned 0x%08lx\n", hr);
    ok(g_idles != 0, "The dialog never became idle\n");
    IFileSaveDialog_Release(Dialog);
}

START_TEST(FileNameSelection)
{
    WNDCLASSW Class = { 0 };
    HWND Owner;

    Class.lpfnWndProc = OwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"FileNameSelectionOwner";
    ok(RegisterClassW(&Class), "RegisterClassW failed: %lu\n", GetLastError());
    Owner = CreateWindowW(Class.lpszClassName, L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300,
                          NULL, NULL, Class.hInstance, NULL);
    ok(Owner != NULL, "CreateWindowW failed: %lu\n", GetLastError());

    ok(SUCCEEDED(CoInitialize(NULL)), "CoInitialize failed\n");
    TestDialog(Owner, TRUE, L"Untitled");
    TestDialog(Owner, FALSE, L"Untitled");
    TestItemDialog(Owner);
    CoUninitialize();

    DestroyWindow(Owner);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
