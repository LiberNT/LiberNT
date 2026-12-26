/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which dialog GetOpenFileName and GetSaveFileName show and what they return
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>

#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <cderr.h>
#include <strsafe.h>
#include <shlobj.h>
#include <shobjidl.h>

static HHOOK g_hook;
static UINT g_activations;
static BOOL g_look_in;
static WPARAM g_command;

static LRESULT CALLBACK cbt_proc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE)
    {
        HWND hwnd = (HWND)wParam;
        WCHAR name[16];

        if (GetClassNameW(hwnd, name, ARRAYSIZE(name)) && !wcscmp(name, L"#32770") && GetDlgItem(hwnd, IDOK))
        {
            g_activations++;
            if (GetDlgItem(hwnd, cmb2))
                g_look_in = TRUE;
            PostMessageW(hwnd, WM_COMMAND, g_command, 0);
        }
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

static WCHAR g_dir[MAX_PATH];
static const WCHAR g_filter[] = L"Text\0*.txt\0All\0*.*\0";

static void init_ofn(OPENFILENAMEW *ofn, PWSTR file, DWORD size, PWSTR title, PCWSTR name, DWORD flags)
{
    ZeroMemory(ofn, sizeof(*ofn));
    StringCchCopyW(file, size, name);
    title[0] = 0;
    ofn->lStructSize = sizeof(*ofn);
    ofn->lpstrFile = file;
    ofn->nMaxFile = size;
    ofn->lpstrFileTitle = title;
    ofn->nMaxFileTitle = MAX_PATH;
    ofn->lpstrInitialDir = g_dir;
    ofn->lpstrFilter = g_filter;
    ofn->nFilterIndex = 1;
    ofn->Flags = flags;
}

static BOOL run(BOOL save, OPENFILENAMEW *ofn, WPARAM command)
{
    BOOL ret;

    g_activations = 0;
    g_look_in = FALSE;
    g_command = command;
    SetCurrentDirectoryW(L"C:\\");
    ret = save ? GetSaveFileNameW(ofn) : GetOpenFileNameW(ofn);
    ok(g_activations != 0, "The dialog was never activated\n");
    return ret;
}

static UINT_PTR CALLBACK hook_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    return 0;
}

static void test_kind(void)
{
    WCHAR file[MAX_PATH], title[MAX_PATH];
    OPENFILENAMEW ofn;

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok_hex(CommDlgExtendedError(), 0);
    ok(!g_look_in, "The save dialog without a hook has the Save in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", 0);
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok(!g_look_in, "The save dialog without flags has the Save in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER | OFN_ENABLEHOOK);
    ofn.lpfnHook = hook_proc;
    ok_int(run(TRUE, &ofn, IDCANCEL), FALSE);
    ok(g_look_in, "The save dialog with a hook has no Save in box\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER | OFN_FILEMUSTEXIST);
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_hex(CommDlgExtendedError(), 0);
    ok(!g_look_in, "The open dialog without a hook has the Look in box of the old dialog\n");

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ofn.nFilterIndex = 0;
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_int(ofn.nFilterIndex, 1);

    init_ofn(&ofn, file, ARRAYSIZE(file), title, L"", OFN_EXPLORER);
    ofn.nFilterIndex = 9;
    ok_int(run(FALSE, &ofn, IDCANCEL), FALSE);
    ok_int(ofn.nFilterIndex, 2);
}

static void test_save(PCWSTR name, PCWSTR defext, DWORD index, DWORD flags, PCWSTR expected, int line)
{
    WCHAR file[MAX_PATH], title[MAX_PATH], want[MAX_PATH], cwd[MAX_PATH];
    OPENFILENAMEW ofn;
    PCWSTR dot;
    BOOL ret;

    init_ofn(&ofn, file, ARRAYSIZE(file), title, name, OFN_EXPLORER | flags);
    ofn.lpstrDefExt = defext;
    ofn.nFilterIndex = index;
    ret = run(TRUE, &ofn, IDOK);
    GetCurrentDirectoryW(ARRAYSIZE(cwd), cwd);

    StringCchPrintfW(want, ARRAYSIZE(want), L"%s\\%s", g_dir, expected);
    dot = wcsrchr(expected, L'.');
    ok_(__FILE__, line)(ret == TRUE, "GetSaveFileNameW returned %d, error 0x%lx\n", ret, CommDlgExtendedError());
    ok_(__FILE__, line)(!lstrcmpiW(file, want), "Got \"%ls\", expected \"%ls\"\n", file, want);
    ok_(__FILE__, line)(ofn.nFileOffset == lstrlenW(g_dir) + 1, "nFileOffset %u\n", ofn.nFileOffset);
    ok_(__FILE__, line)(ofn.nFileExtension == (dot ? lstrlenW(g_dir) + 1 + (dot - expected) + 1 : 0),
                        "nFileExtension %u\n", ofn.nFileExtension);
    ok_(__FILE__, line)(ofn.nFilterIndex == index, "nFilterIndex %lu\n", ofn.nFilterIndex);
    ok_(__FILE__, line)(!lstrcmpiW(title, expected), "lpstrFileTitle \"%ls\"\n", title);
    ok_(__FILE__, line)(ofn.Flags == (OFN_EXPLORER | flags), "Flags 0x%lx\n", ofn.Flags);
    ok_(__FILE__, line)(!lstrcmpiW(cwd, (flags & OFN_NOCHANGEDIR) ? L"C:\\" : g_dir), "Current directory \"%ls\"\n", cwd);
    ok_(__FILE__, line)(!g_look_in, "The save dialog has the Save in box of the old dialog\n");
}

static void test_results(void)
{
    WCHAR title[MAX_PATH], shortbuf[8];
    OPENFILENAMEW ofn;
    OPENFILENAMEA ofna;
    CHAR filea[MAX_PATH], dira[MAX_PATH];
    BOOL ret;

    test_save(L"x.txt", NULL, 1, 0, L"x.txt", __LINE__);
    test_save(L"x", L"txt", 1, 0, L"x.txt", __LINE__);
    test_save(L"x", NULL, 1, 0, L"x", __LINE__);
    test_save(L"x", L"log", 2, 0, L"x.log", __LINE__);
    test_save(L"x.txt", NULL, 1, OFN_NOCHANGEDIR, L"x.txt", __LINE__);

    init_ofn(&ofn, shortbuf, ARRAYSIZE(shortbuf), title, L"x.txt", OFN_EXPLORER);
    ret = run(TRUE, &ofn, IDOK);
    ok_int(ret, FALSE);
    ok_hex(CommDlgExtendedError(), FNERR_BUFFERTOOSMALL);
    ok_int(*(WORD *)shortbuf, lstrlenW(g_dir) + 1 + 5 + 1);

    WideCharToMultiByte(CP_ACP, 0, g_dir, -1, dira, ARRAYSIZE(dira), NULL, NULL);
    ZeroMemory(&ofna, sizeof(ofna));
    lstrcpyA(filea, "x.txt");
    ofna.lStructSize = sizeof(ofna);
    ofna.lpstrFile = filea;
    ofna.nMaxFile = ARRAYSIZE(filea);
    ofna.lpstrInitialDir = dira;
    ofna.lpstrFilter = "Text\0*.txt\0All\0*.*\0";
    ofna.nFilterIndex = 1;
    ofna.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR;
    g_activations = 0;
    g_look_in = FALSE;
    g_command = IDOK;
    ret = GetSaveFileNameA(&ofna);
    ok_int(ret, TRUE);
    ok(!g_look_in, "The ANSI save dialog has the Save in box of the old dialog\n");
    ok(!lstrcmpiA(filea + ofna.nFileOffset, "x.txt"), "Got \"%s\" at offset %u\n", filea, ofna.nFileOffset);
    ok_int(ofna.nFileExtension, ofna.nFileOffset + 2);
    ok(!_strnicmp(filea, dira, lstrlenA(dira)), "Got \"%s\"\n", filea);
}

START_TEST(FileNameDialog)
{
    WCHAR temp[MAX_PATH], path[MAX_PATH];
    HANDLE file;

    GetTempPathW(ARRAYSIZE(temp), temp);
    StringCchCatW(temp, ARRAYSIZE(temp), L"comdlg32_FileNameDialog");
    CreateDirectoryW(temp, NULL);
    ok(GetLongPathNameW(temp, g_dir, ARRAYSIZE(g_dir)) != 0, "GetLongPathNameW failed: %lu\n", GetLastError());
    StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\y.txt", g_dir);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(file != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    CloseHandle(file);

    g_hook = SetWindowsHookExW(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
    ok(g_hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());

    test_kind();
    test_results();

    UnhookWindowsHookEx(g_hook);
    DeleteFileW(path);
    RemoveDirectoryW(g_dir);
    SetCurrentDirectoryW(temp);
    SetCurrentDirectoryW(L"C:\\");
}

#define WM_DRIVE_KEY (WM_APP + 1)
#define WM_CHECK_KEY (WM_APP + 2)
#define WM_CHECK_SELECTION (WM_APP + 3)

static IFileDialog *dialog;
static HWND dialog_window;
static WNDPROC previous_proc;
static HHOOK key_hook;
static WCHAR root[MAX_PATH], start[MAX_PATH], leaf[MAX_PATH], sibling[MAX_PATH];
static PCWSTR expected;
static WORD shortcut;
static BOOL sent_key, consumed_key, system_key_without_alt;
static unsigned int folder_changes;
static BOOL drive_posted, navigation_started, checked_key;
static BOOL focus_retained, selecting_file, checked_selection;
static WCHAR selected_file[MAX_PATH];

static HRESULT read_folder(IShellItem *folder, WCHAR *path)
{
    PWSTR name;
    HRESULT hr = IShellItem_GetDisplayName(folder, SIGDN_FILESYSPATH, &name);

    if (SUCCEEDED(hr))
    {
        hr = StringCchCopyW(path, MAX_PATH, name);
        CoTaskMemFree(name);
    }
    return hr;
}

static HRESULT current_folder(WCHAR *path)
{
    IShellItem *folder;
    HRESULT hr = IFileDialog_GetFolder(dialog, &folder);

    if (SUCCEEDED(hr))
    {
        hr = read_folder(folder, path);
        IShellItem_Release(folder);
    }
    return hr;
}

struct find_data
{
    PCWSTR class_name;
    HWND result;
};

static BOOL CALLBACK find_class(HWND window, LPARAM data)
{
    struct find_data *find = (void *)data;
    WCHAR name[32];

    if (GetClassNameW(window, name, ARRAYSIZE(name)) && !lstrcmpiW(name, find->class_name))
    {
        find->result = window;
        return FALSE;
    }
    return TRUE;
}

static HWND find_child(HWND parent, PCWSTR class_name)
{
    struct find_data find = {class_name, NULL};

    EnumChildWindows(parent, find_class, (LPARAM)&find);
    return find.result;
}

static BOOL send_shortcut(HWND hwnd)
{
    INPUT input[4] = {0};
    HWND field, target, focus;
    COMBOBOXINFO combo = {sizeof(combo)};
    UINT count = 0, sent;

    if (system_key_without_alt)
    {
        BOOL posted;

        SetFocus(NULL);
        ok(!GetFocus(), "The dialog still has keyboard focus\n");
        if (GetFocus())
            return FALSE;
        posted = PostMessageW(hwnd, WM_SYSKEYDOWN, VK_UP, 1);
        ok(posted, "Failed to post Up with the ALT context bit clear\n");
        return posted;
    }

    if (shortcut == VK_UP)
    {
        field = GetDlgItem(hwnd, cmb13);
        if (!field)
            field = GetDlgItem(hwnd, edt1);
        target = field;
        if (field && GetComboBoxInfo(field, &combo) && combo.hwndItem)
            target = combo.hwndItem;
    }
    else
    {
        field = find_child(hwnd, L"SHELLDLL_DefView");
        target = field ? find_child(field, L"SysListView32") : NULL;
        if (field && !target)
            target = find_child(field, L"DirectUIHWND");
    }

    ok(target != NULL, "No target for key %u\n", shortcut);
    if (!target)
        return FALSE;

    SetForegroundWindow(hwnd);
    ok(GetForegroundWindow() == hwnd, "The test dialog is not in the foreground\n");
    if (GetForegroundWindow() != hwnd)
        return FALSE;
    SetFocus(target);
    focus = GetFocus();
    ok(focus == target || IsChild(field, focus),
       "Control %p did not gain focus for key %u (focus %p)\n", field, shortcut, focus);
    if (focus != target && !IsChild(field, focus))
        return FALSE;

    if (shortcut != VK_BACK)
    {
        input[count].type = INPUT_KEYBOARD;
        input[count++].ki.wVk = shortcut == VK_UP ? VK_MENU : VK_HOME;
        if (shortcut == VK_RETURN)
        {
            input[count].type = INPUT_KEYBOARD;
            input[count].ki.wVk = VK_HOME;
            input[count++].ki.dwFlags = KEYEVENTF_KEYUP;
        }
    }
    input[count].type = INPUT_KEYBOARD;
    input[count++].ki.wVk = shortcut;
    input[count].type = INPUT_KEYBOARD;
    input[count].ki.wVk = shortcut;
    input[count++].ki.dwFlags = KEYEVENTF_KEYUP;
    if (shortcut == VK_UP)
    {
        input[count].type = INPUT_KEYBOARD;
        input[count].ki.wVk = VK_MENU;
        input[count++].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    sent = SendInput(count, input, sizeof(*input));
    ok(sent == count, "SendInput accepted %u of %u events\n", sent, count);
    return sent == count;
}

static LRESULT CALLBACK key_proc(int code, WPARAM wparam, LPARAM lparam)
{
    const MSG *message = (const MSG *)lparam;

    if (code != HC_ACTION || wparam != PM_REMOVE || !sent_key)
        return CallNextHookEx(key_hook, code, wparam, lparam);

    if (selecting_file && message->message == WM_KEYUP && message->wParam == VK_DOWN &&
        (message->hwnd == dialog_window || IsChild(dialog_window, message->hwnd)))
    {
        selecting_file = FALSE;
        PostMessageW(dialog_window, WM_CHECK_SELECTION, 0, 0);
    }
    if (consumed_key)
        return CallNextHookEx(key_hook, code, wparam, lparam);

    if (system_key_without_alt)
    {
        if (message->hwnd == dialog_window && message->message == WM_SYSKEYDOWN && message->wParam == VK_UP &&
            !(HIWORD(message->lParam) & KF_ALTDOWN))
        {
            consumed_key = TRUE;
            PostMessageW(dialog_window, WM_CHECK_KEY, 0, 0);
        }
    }
    else if ((message->message == WM_SYSKEYUP || message->message == WM_KEYUP) &&
             message->wParam == (shortcut == VK_UP ? VK_MENU : shortcut) &&
             (message->hwnd == dialog_window || IsChild(dialog_window, message->hwnd)))
    {
        consumed_key = TRUE;
        PostMessageW(dialog_window, WM_CHECK_KEY, 0, 0);
    }
    return CallNextHookEx(key_hook, code, wparam, lparam);
}

static BOOL select_next_file(HWND hwnd)
{
    INPUT input[4] = {0};
    HWND view = find_child(hwnd, L"SHELLDLL_DefView"), focus = GetFocus();
    UINT sent;

    focus_retained = view && (focus == view || IsChild(view, focus));
    ok(focus_retained, "Focus left the folder view after navigation (%p)\n", focus);
    if (!focus_retained)
        return FALSE;
    input[0].type = input[1].type = input[2].type = input[3].type = INPUT_KEYBOARD;
    input[0].ki.wVk = input[1].ki.wVk = VK_HOME;
    input[2].ki.wVk = input[3].ki.wVk = VK_DOWN;
    input[1].ki.dwFlags = input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    selecting_file = TRUE;
    sent = SendInput(ARRAYSIZE(input), input, sizeof(*input));
    ok_int(sent, ARRAYSIZE(input));
    return sent == ARRAYSIZE(input);
}

static LRESULT CALLBACK dialog_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    WCHAR path[MAX_PATH] = L"";
    IShellItem *selection;
    HRESULT hr;
    unsigned int expected_changes = shortcut == VK_BACK ? 3 : 2;

    if (system_key_without_alt)
        expected_changes = 1;

    switch (message)
    {
        case WM_DRIVE_KEY:
            if (shortcut == VK_BACK && folder_changes == 1)
            {
                hr = IFileDialog_SetFileName(dialog, sibling);
                ok_hex(hr, S_OK);
                if (SUCCEEDED(hr))
                {
                    SendMessageW(hwnd, WM_COMMAND, IDOK, 0);
                    return 0;
                }
                PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
                return 0;
            }
            sent_key = send_shortcut(hwnd);
            if (!sent_key)
                PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
            return 0;
        case WM_CHECK_KEY:
            if (checked_key || (!system_key_without_alt && navigation_started && folder_changes < expected_changes))
                return 0;
            checked_key = TRUE;
            hr = current_folder(path);
            ok_hex(hr, S_OK);
            ok(!lstrcmpiW(path, expected), "Key %u: current folder %ls, expected %ls\n",
               shortcut, path, expected);
            ok_int(folder_changes, expected_changes);
            if (system_key_without_alt)
                ok(!navigation_started, "Up without Alt started navigation\n");
            if (shortcut == VK_RETURN && SUCCEEDED(hr) && !lstrcmpiW(path, expected) && select_next_file(hwnd))
                return 0;
            PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
            return 0;
        case WM_CHECK_SELECTION:
            checked_selection = TRUE;
            hr = IFileDialog_GetCurrentSelection(dialog, &selection);
            ok_hex(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                hr = read_folder(selection, path);
                ok_hex(hr, S_OK);
                ok(!lstrcmpiW(path, selected_file), "Arrow Down selected %ls, expected %ls\n", path, selected_file);
                IShellItem_Release(selection);
            }
            PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
            return 0;
        default:
            return CallWindowProcW(previous_proc, hwnd, message, wparam, lparam);
    }
}

static LRESULT CALLBACK owner_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_ENTERIDLE && wparam == MSGF_DIALOGBOX && (HWND)lparam == dialog_window &&
        previous_proc && !drive_posted)
    {
        drive_posted = PostMessageW(dialog_window, WM_DRIVE_KEY, 0, 0);
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static HRESULT WINAPI events_QueryInterface(IFileDialogEvents *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IFileDialogEvents))
    {
        *out = iface;
        IFileDialogEvents_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI events_AddRef(IFileDialogEvents *iface) { return 2; }
static ULONG WINAPI events_Release(IFileDialogEvents *iface) { return 1; }
static HRESULT WINAPI events_OnFileOk(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnFolderChanging(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *folder)
{
    if (sent_key)
        navigation_started = TRUE;
    return S_OK;
}

static HRESULT WINAPI events_OnFolderChange(IFileDialogEvents *iface, IFileDialog *pfd)
{
    IOleWindow *window;
    HRESULT hr;
    WCHAR path[MAX_PATH] = L"";

    ++folder_changes;
    if (folder_changes != 1)
    {
        if (shortcut == VK_BACK && folder_changes == 2)
        {
            hr = current_folder(path);
            ok_hex(hr, S_OK);
            ok(!lstrcmpiW(path, sibling), "History setup folder %ls, expected %ls\n", path, sibling);
            PostMessageW(dialog_window, WM_DRIVE_KEY, 0, 0);
        }
        else if (consumed_key)
            PostMessageW(dialog_window, WM_CHECK_KEY, 0, 0);
        return S_OK;
    }
    hr = current_folder(path);
    ok_hex(hr, S_OK);
    ok(!lstrcmpiW(path, start), "Initial folder %ls, expected %ls\n", path, start);

    hr = IFileDialog_QueryInterface(pfd, &IID_IOleWindow, (void **)&window);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        hr = IOleWindow_GetWindow(window, &dialog_window);
        ok_hex(hr, S_OK);
        IOleWindow_Release(window);
    }
    if (FAILED(hr) || !dialog_window)
    {
        IFileDialog_Close(pfd, HRESULT_FROM_WIN32(ERROR_CANCELLED));
        return S_OK;
    }
    previous_proc = (WNDPROC)SetWindowLongPtrW(dialog_window, GWLP_WNDPROC, (LONG_PTR)dialog_proc);
    ok(previous_proc != NULL, "Failed to subclass the dialog\n");
    if (!previous_proc)
        IFileDialog_Close(pfd, HRESULT_FROM_WIN32(ERROR_CANCELLED));
    return S_OK;
}

static HRESULT WINAPI events_OnSelectionChange(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnShareViolation(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *folder,
                                               FDE_SHAREVIOLATION_RESPONSE *response)
{
    *response = FDESVR_DEFAULT;
    return S_OK;
}
static HRESULT WINAPI events_OnTypeChange(IFileDialogEvents *iface, IFileDialog *pfd) { return S_OK; }
static HRESULT WINAPI events_OnOverwrite(IFileDialogEvents *iface, IFileDialog *pfd, IShellItem *item,
                                          FDE_OVERWRITE_RESPONSE *response)
{
    *response = FDEOR_DEFAULT;
    return S_OK;
}

static IFileDialogEventsVtbl events_vtbl =
{
    events_QueryInterface,
    events_AddRef,
    events_Release,
    events_OnFileOk,
    events_OnFolderChanging,
    events_OnFolderChange,
    events_OnSelectionChange,
    events_OnShareViolation,
    events_OnTypeChange,
    events_OnOverwrite,
};

static void test_keyboard(WORD key, BOOL without_alt, PCWSTR destination, BOOL save)
{
    IFileDialogEvents events = {&events_vtbl};
    IShellItem *folder;
    DWORD cookie;
    HRESULT hr;
    HWND owner;
    WNDCLASSW owner_class = {0};

    dialog_window = NULL;
    previous_proc = NULL;
    folder_changes = 0;
    drive_posted = sent_key = consumed_key = navigation_started = checked_key = FALSE;
    focus_retained = selecting_file = checked_selection = FALSE;
    expected = destination;
    shortcut = key;
    system_key_without_alt = without_alt;

    owner_class.lpfnWndProc = owner_proc;
    owner_class.hInstance = GetModuleHandleW(NULL);
    owner_class.lpszClassName = L"ListKeyboardTestOwner";
    if (!RegisterClassW(&owner_class))
    {
        ok(0, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    owner = CreateWindowExW(0, owner_class.lpszClassName, L"ListKeyboardTestOwner", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 320, 200, NULL, NULL, owner_class.hInstance, NULL);
    if (!owner)
    {
        ok(0, "CreateWindowExW failed: %lu\n", GetLastError());
        goto unregister;
    }
    ShowWindow(owner, SW_SHOW);
    hr = CoCreateInstance(save ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IFileDialog, (void **)&dialog);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto destroy;

    hr = SHCreateItemFromParsingName(start, NULL, &IID_IShellItem, (void **)&folder);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto release;
    hr = IFileDialog_SetFolder(dialog, folder);
    ok_hex(hr, S_OK);
    IShellItem_Release(folder);
    if (FAILED(hr))
        goto release;

    hr = IFileDialog_Advise(dialog, &events, &cookie);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto release;
    key_hook = SetWindowsHookExW(WH_GETMESSAGE, key_proc, NULL, GetCurrentThreadId());
    ok(key_hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());
    if (key_hook)
    {
        hr = IFileDialog_Show(dialog, owner);
        ok_hex(hr, HRESULT_FROM_WIN32(ERROR_CANCELLED));
        ok(drive_posted, "The initialized dialog did not reach idle\n");
        ok(sent_key, "Key %u was not sent\n", shortcut);
        ok(consumed_key, "Key %u did not reach the dialog message loop\n", shortcut);
        ok(checked_key, "Key %u did not reach the navigation assertion\n", shortcut);
        if (focus_retained)
            ok(checked_selection, "Arrow Down did not reach the selection assertion\n");
        ok(UnhookWindowsHookEx(key_hook), "UnhookWindowsHookEx failed: %lu\n", GetLastError());
    }
    hr = IFileDialog_Unadvise(dialog, cookie);
    ok_hex(hr, S_OK);
release:
    IFileDialog_Release(dialog);
destroy:
    DestroyWindow(owner);
unregister:
    UnregisterClassW(owner_class.lpszClassName, owner_class.hInstance);
}

static void test_folder_focus(void)
{
    WCHAR files[2][MAX_PATH];
    HANDLE file;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(files); ++i)
    {
        hr = StringCchPrintfW(files[i], ARRAYSIZE(files[i]), L"%ls\\0%u.txt", leaf, i + 1);
        ok_hex(hr, S_OK);
        if (FAILED(hr))
            break;
        file = CreateFileW(files[i], GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        ok(file != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", files[i], GetLastError());
        if (file == INVALID_HANDLE_VALUE)
            break;
        CloseHandle(file);
    }
    if (i == ARRAYSIZE(files))
    {
        StringCchCopyW(selected_file, ARRAYSIZE(selected_file), files[1]);
        winetest_push_context("Open dialog folder activation");
        test_keyboard(VK_RETURN, FALSE, leaf, FALSE);
        winetest_pop_context();
        winetest_push_context("Save dialog folder activation");
        test_keyboard(VK_RETURN, FALSE, leaf, TRUE);
        winetest_pop_context();
    }
    while (i)
    {
        --i;
        ok(DeleteFileW(files[i]), "Removing the test file failed: %lu\n", GetLastError());
    }
}

static void remove_keyboard_directory(PCWSTR path)
{
    DWORD error, started = GetTickCount();

    for (;;)
    {
        if (RemoveDirectoryW(path))
        {
            error = ERROR_SUCCESS;
            break;
        }
        error = GetLastError();
        if (error != ERROR_DIR_NOT_EMPTY || GetTickCount() - started >= 1000)
            break;
        Sleep(20);
    }
    ok(error == ERROR_SUCCESS, "Removing %ls failed: %lu\n", path, error);
}

START_TEST(ListKeyboard)
{
    WCHAR temp[MAX_PATH], long_temp[MAX_PATH], suffix[40];
    GUID id;
    HRESULT hr;
    DWORD length;
    BOOL created, leaf_created = FALSE, sibling_created = FALSE;
    int converted;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    length = GetTempPathW(ARRAYSIZE(temp), temp);
    ok(length && length < ARRAYSIZE(temp), "GetTempPathW returned %lu\n", length);
    if (!length || length >= ARRAYSIZE(temp))
        goto uninitialize;
    length = GetLongPathNameW(temp, long_temp, ARRAYSIZE(long_temp));
    ok(length && length < ARRAYSIZE(long_temp), "GetLongPathNameW returned %lu\n", length);
    if (!length || length >= ARRAYSIZE(long_temp))
        goto uninitialize;
    hr = CoCreateGuid(&id);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto uninitialize;
    converted = StringFromGUID2(&id, suffix, ARRAYSIZE(suffix));
    ok(converted != 0, "StringFromGUID2 failed\n");
    if (!converted)
        goto uninitialize;
    hr = StringCchPrintfW(root, ARRAYSIZE(root), L"%ls%ls", long_temp, suffix);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto uninitialize;
    hr = StringCchPrintfW(start, ARRAYSIZE(start), L"%ls\\child", root);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto uninitialize;
    hr = StringCchPrintfW(leaf, ARRAYSIZE(leaf), L"%ls\\leaf", start);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto uninitialize;
    hr = StringCchPrintfW(sibling, ARRAYSIZE(sibling), L"%ls\\sibling", root);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        goto uninitialize;
    created = CreateDirectoryW(root, NULL);
    ok(created, "Creating the owned temp directory failed: %lu\n", GetLastError());
    if (!created)
        goto uninitialize;
    created = CreateDirectoryW(start, NULL);
    ok(created, "Creating the test folder failed: %lu\n", GetLastError());
    if (created)
    {
        leaf_created = CreateDirectoryW(leaf, NULL);
        ok(leaf_created, "Creating the leaf failed: %lu\n", GetLastError());
        if (leaf_created)
            test_folder_focus();
        sibling_created = CreateDirectoryW(sibling, NULL);
        ok(sibling_created, "Creating the sibling failed: %lu\n", GetLastError());
        test_keyboard(VK_UP, FALSE, root, FALSE);
        test_keyboard(VK_UP, TRUE, start, FALSE);
        if (sibling_created)
            test_keyboard(VK_BACK, FALSE, root, FALSE);
    }
    CoUninitialize();
    if (leaf_created)
        remove_keyboard_directory(leaf);
    if (sibling_created)
        remove_keyboard_directory(sibling);
    if (created)
        remove_keyboard_directory(start);
    remove_keyboard_directory(root);
    return;
uninitialize:
    CoUninitialize();
}
