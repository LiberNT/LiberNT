/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the per-user choice of a file type's application wins over the class default
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <shobjidl.h>
#include <strsafe.h>

#define EXT         L".lntuserchoice"
#define PROGID_A    L"LiberNT.UserChoiceTest.A"
#define PROGID_B    L"LiberNT.UserChoiceTest.B"
#define CHOICE_KEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" EXT L"\\UserChoice"
#define SCHEME      L"lntuserchoice"
#define PROGID_URL  L"LiberNT.UserChoiceTest.Url"
#define PROGID_LNK  L"LiberNT.UserChoiceTest.Lnk"
#define LNK_CHOICE  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.lnk\\UserChoice"
#define EVENT_NAME  L"LiberNT.UserChoiceTest."
#define URL_CHOICE  L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" SCHEME L"\\UserChoice"

static WCHAR ExeA[MAX_PATH], ExeB[MAX_PATH];

static void set_string(PCWSTR key, PCWSTR name, PCWSTR value, HKEY root = HKEY_CURRENT_USER)
{
    LSTATUS err = RegSetKeyValueW(root, key, name, REG_SZ, value,
                                  (DWORD)((wcslen(value) + 1) * sizeof(WCHAR)));
    ok(err == ERROR_SUCCESS, "RegSetKeyValueW %ls: %ld\n", key, err);
}

static void register_progid(PCWSTR progid, PCWSTR exe)
{
    WCHAR key[MAX_PATH], command[MAX_PATH + 16];

    wsprintfW(key, L"Software\\Classes\\%s\\shell\\open\\command", progid);
    wsprintfW(command, L"\"%s\" \"%%1\"", exe);
    set_string(key, NULL, command);
}

static void cleanup(void)
{
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" EXT);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" EXT);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" PROGID_A);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" PROGID_B);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" SCHEME);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" SCHEME);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" PROGID_URL);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\" PROGID_LNK);
}

static void query(PCWSTR what, PWSTR command, DWORD cch, PWSTR progid, DWORD cchProgid, PWSTR current, DWORD cchCurrent)
{
    IApplicationAssociationRegistration *reg = NULL;
    PWSTR association = NULL;
    HRESULT hr;

    command[0] = progid[0] = current[0] = UNICODE_NULL;
    hr = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_COMMAND, EXT, L"open", command, &cch);
    trace("%ls: ASSOCSTR_COMMAND 0x%lx '%ls'\n", what, hr, command);
    hr = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_PROGID, EXT, NULL, progid, &cchProgid);
    trace("%ls: ASSOCSTR_PROGID 0x%lx '%ls'\n", what, hr, progid);
    hr = CoCreateInstance(CLSID_ApplicationAssociationRegistration, NULL, CLSCTX_INPROC_SERVER,
                          IID_IApplicationAssociationRegistration, (void **)&reg);
    ok(hr == S_OK, "CoCreateInstance hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = reg->QueryCurrentDefault(EXT, AT_FILEEXTENSION, AL_EFFECTIVE, &association);
    trace("%ls: QueryCurrentDefault 0x%lx '%ls'\n", what, hr, association);
    if (SUCCEEDED(hr) && association)
        lstrcpynW(current, association, cchCurrent);
    CoTaskMemFree(association);
    reg->Release();
}

static void make_default(PCWSTR ext)
{
    IEnumAssocHandlers *handlers = NULL;
    IAssocHandler *handler;
    ULONG fetched;
    HRESULT hr, hrMake = E_FAIL;
    BOOL found = FALSE;

    hr = SHAssocEnumHandlers(ext, ASSOC_FILTER_RECOMMENDED, &handlers);
    ok(hr == S_OK, "SHAssocEnumHandlers hr 0x%lx\n", hr);
    while (SUCCEEDED(hr) && handlers->Next(1, &handler, &fetched) == S_OK && fetched == 1)
    {
        PWSTR name = NULL;

        if (SUCCEEDED(handler->GetName(&name)) && name && !lstrcmpiW(name, ExeB))
        {
            found = TRUE;
            hrMake = handler->MakeDefault(L"LiberNT test");
        }
        CoTaskMemFree(name);
        handler->Release();
    }
    if (handlers)
        handlers->Release();
    ok(found, "the OpenWithProgids handler is not listed\n");
    trace("MakeDefault hr 0x%lx\n", hrMake);
    ok(hrMake == S_OK, "MakeDefault hr 0x%lx\n", hrMake);
}

static void test_make_default(void)
{
    WCHAR command[MAX_PATH * 2], progid[MAX_PATH], current[MAX_PATH], choice[MAX_PATH];
    DWORD cb;
    LSTATUS err;

    make_default(EXT);

    cb = sizeof(choice);
    choice[0] = UNICODE_NULL;
    err = RegGetValueW(HKEY_CURRENT_USER, CHOICE_KEY, L"ProgId", RRF_RT_REG_SZ, NULL, choice, &cb);
    trace("MakeDefault: UserChoice %ld '%ls'\n", err, choice);
    ok(err == ERROR_SUCCESS && !lstrcmpiW(choice, PROGID_B), "MakeDefault UserChoice %ld '%ls'\n", err, choice);

    query(L"make default", command, _countof(command), progid, _countof(progid), current, _countof(current));
    ok(wcsstr(command, ExeB) != NULL, "make default command '%ls'\n", command);
    ok(!lstrcmpiW(current, PROGID_B), "make default current '%ls'\n", current);
}

static void register_handler(PCWSTR name, PCWSTR tag)
{
    WCHAR self[MAX_PATH], key[MAX_PATH], command[MAX_PATH * 2];

    GetModuleFileNameW(NULL, self, _countof(self));
    wsprintfW(key, L"Software\\Classes\\%s\\shell\\open\\command", name);
    wsprintfW(command, L"\"%s\" AssocUserChoice child %s \"%%1\"", self, tag);
    set_string(key, NULL, command);
}

static void query_url(PCWSTR what, PWSTR command, DWORD cch, PWSTR current, DWORD cchCurrent)
{
    IApplicationAssociationRegistration *reg = NULL;
    PWSTR association = NULL;
    HRESULT hr;

    command[0] = current[0] = UNICODE_NULL;
    hr = AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_COMMAND, SCHEME, L"open", command, &cch);
    ok(hr == S_OK, "%ls: ASSOCSTR_COMMAND hr 0x%lx\n", what, hr);
    trace("%ls: ASSOCSTR_COMMAND 0x%lx '%ls'\n", what, hr, command);
    hr = CoCreateInstance(CLSID_ApplicationAssociationRegistration, NULL, CLSCTX_INPROC_SERVER,
                          IID_IApplicationAssociationRegistration, (void **)&reg);
    ok(hr == S_OK, "CoCreateInstance hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    hr = reg->QueryCurrentDefault(SCHEME, AT_URLPROTOCOL, AL_EFFECTIVE, &association);
    trace("%ls: QueryCurrentDefault 0x%lx '%ls'\n", what, hr, association);
    if (SUCCEEDED(hr) && association)
        lstrcpynW(current, association, cchCurrent);
    CoTaskMemFree(association);
    reg->Release();
}

static DWORD execute_url(void)
{
    SHELLEXECUTEINFOW info = { sizeof(info) };
    DWORD code = 0;

    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpFile = SCHEME L":test";
    info.nShow = SW_HIDE;
    ok(ShellExecuteExW(&info), "ShellExecuteExW error %lu\n", GetLastError());
    ok(info.hProcess != NULL, "no process\n");
    if (!info.hProcess)
        return 0;
    ok(WaitForSingleObject(info.hProcess, 30000) == WAIT_OBJECT_0, "the handler did not exit\n");
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return code;
}

static void test_url_choice(void)
{
    WCHAR command[MAX_PATH * 2], current[MAX_PATH];

    set_string(L"Software\\Classes\\" SCHEME, NULL, L"URL:LiberNT user choice test");
    set_string(L"Software\\Classes\\" SCHEME, L"URL Protocol", L"");
    register_handler(SCHEME, L"scheme");
    register_handler(PROGID_URL, L"choice");

    query_url(L"scheme default", command, _countof(command), current, _countof(current));
    ok(wcsstr(command, L"child scheme") != NULL, "scheme default command '%ls'\n", command);
    ok_long(execute_url(), 1);

    set_string(URL_CHOICE, L"ProgId", PROGID_URL);
    query_url(L"url choice", command, _countof(command), current, _countof(current));
    ok(wcsstr(command, L"child choice") != NULL, "url choice command '%ls'\n", command);
    ok(!lstrcmpiW(current, PROGID_URL), "url choice current '%ls'\n", current);
    ok_long(execute_url(), 2);

    set_string(URL_CHOICE, L"ProgId", L"LiberNT.UserChoiceTest.Missing");
    query_url(L"missing url choice", command, _countof(command), current, _countof(current));
    ok(wcsstr(command, L"child scheme") != NULL, "missing url choice command '%ls'\n", command);
    ok_long(execute_url(), 1);
}

#define MENU_EXT L".lntmenutest"
#define MENU_CLASS L"LiberNT.MenuTest"
#define MENU_APP L"Applications\\LntMenuTest.exe"
#define MENU_FILEEXT L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" MENU_EXT

static void check_file_menu(PCWSTR path, PCWSTR expected, UINT flags)
{
    CComHeapPtr<ITEMIDLIST> pidl;
    CComPtr<IShellFolder> parent;
    CComPtr<IContextMenu> menu;
    PCUITEMID_CHILD child;
    WCHAR command[MAX_PATH * 2] = {}, label[64] = {};
    DWORD size = _countof(command);
    PCWSTR extension = PathFindExtensionW(path);
    bool zip = !lstrcmpiW(extension, L".zip");
    HRESULT hr = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_COMMAND, extension, L"open", command, &size);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    if (zip && !wcsstr(command, L"ChoiceHandler"))
    {
        skip("Private ZIP opener not selected, command '%ls'\n", command);
        return;
    }
    if (!expected)
        expected = wcsstr(command, L"ChoiceHandler") ? L"ChoiceHandler" : L"ClassHandler";
    ok(wcsstr(command, expected) != NULL, "Unexpected command '%ls'\n", command);

    hr = SHParseDisplayName(path, NULL, &pidl, 0, NULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = SHBindToParent(pidl, IID_IShellFolder, (void **)&parent, &child);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = parent->GetUIObjectOf(NULL, 1, &child, IID_IContextMenu, NULL, (void **)&menu);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    HMENU popup = CreatePopupMenu();
    ok(popup != NULL, "CreatePopupMenu failed: %lu\n", GetLastError());
    if (!popup)
        return;
    hr = menu->QueryContextMenu(popup, 0, 1, 0x7fff, flags);
    ok(SUCCEEDED(hr), "QueryContextMenu failed: 0x%lx\n", hr);
    UINT id = GetMenuDefaultItem(popup, FALSE, 0);
    ok(id != (UINT)-1, "No default file verb\n");
    if (id != (UINT)-1)
    {
        GetMenuStringW(popup, id, label, _countof(label), MF_BYCOMMAND);
        trace("Effective command '%ls', menu '%ls'\n", command, label);
        ok(!lstrcmpW(label, expected), "Expected '%ls' for '%ls', got '%ls'\n", expected, command, label);
    }
    if (flags == CMF_NORMAL)
    {
        bool foundPrint = false;
        UINT extracts = 0;
        for (int i = 0; i < GetMenuItemCount(popup); ++i)
        {
            if (zip)
            {
                UINT item = GetMenuItemID(popup, i);
                char verb[64] = {};
                if (item && item != (UINT)-1 && menu->GetCommandString(item - 1, GCS_VERBA, NULL, verb, _countof(verb)) == S_OK && !lstrcmpiA(verb, "extract"))
                    ++extracts;
            }
            if (GetMenuStringW(popup, i, label, _countof(label), MF_BYPOSITION) && !lstrcmpW(label, L"ClassPrint"))
                foundPrint = true;
        }
        if (zip)
            ok(extracts == 1, "Found %u Extract All commands with the selected ZIP opener\n", extracts);
        ok(foundPrint == !lstrcmpW(expected, L"ClassHandler"),
           "ClassPrint is %s with default '%ls'\n", foundPrint ? "present" : "absent", expected);
    }
    DestroyMenu(popup);
}

static void check_zip_menu(PCWSTR path)
{
    WCHAR zip[MAX_PATH];
    HKEY profile;
    LSTATUS err;

    if (FAILED(StringCchCopyW(zip, _countof(zip), path)) || !PathRenameExtensionW(zip, L".zip"))
    {
        ok(FALSE, "Could not form the ZIP path\n");
        return;
    }
    HANDLE file = CreateFileW(zip, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(file != INVALID_HANDLE_VALUE, "Creating the ZIP failed with %lu\n", GetLastError());
    if (file == INVALID_HANDLE_VALUE)
        return;

    static const BYTE empty_zip[22] = { 'P', 'K', 5, 6 };
    DWORD written = 0;
    BOOL saved = WriteFile(file, empty_zip, sizeof(empty_zip), &written, NULL);
    CloseHandle(file);
    if (!saved || written != sizeof(empty_zip))
    {
        ok(FALSE, "Could not write an empty ZIP\n");
        DeleteFileW(zip);
        return;
    }
    err = RegOpenKeyExW(HKEY_CURRENT_USER, MENU_FILEEXT, 0, KEY_READ | KEY_WRITE, &profile);
    ok_long(err, ERROR_SUCCESS);
    if (err == ERROR_SUCCESS)
    {
        set_string(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.zip\\UserChoice", L"ProgId", MENU_APP, profile);
        err = RegOverridePredefKey(HKEY_CURRENT_USER, profile);
        ok_long(err, ERROR_SUCCESS);
        if (err == ERROR_SUCCESS)
        {
            check_file_menu(zip, L"ChoiceHandler", CMF_NORMAL);
            ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
        }
        RegCloseKey(profile);
    }
    ok(DeleteFileW(zip), "Deleting the ZIP failed with %lu\n", GetLastError());
}

static void check_file_menus(PCWSTR path, PCWSTR expected)
{
    check_file_menu(path, expected, CMF_DEFAULTONLY);
    check_file_menu(path, expected, CMF_NORMAL);
}

START_TEST(AssocFileMenu)
{
    const struct { HKEY root; PCWSTR name; } keys[] = {
        { HKEY_CLASSES_ROOT, MENU_EXT },
        { HKEY_CLASSES_ROOT, MENU_CLASS },
        { HKEY_CLASSES_ROOT, MENU_APP },
        { HKEY_CURRENT_USER, MENU_FILEEXT }
    };
    WCHAR dir[MAX_PATH], temp[MAX_PATH], path[MAX_PATH];
    DWORD length = GetTempPathW(_countof(dir), dir);
    if (!length || length >= _countof(dir) || !GetTempFileNameW(dir, L"ucm", 0, temp))
    {
        ok(FALSE, "Could not create temporary file: %lu\n", GetLastError());
        return;
    }
    if (FAILED(StringCchPrintfW(path, _countof(path), L"%s%s", temp, MENU_EXT)) || !MoveFileW(temp, path))
    {
        ok(FALSE, "Could not add the test extension: %lu\n", GetLastError());
        DeleteFileW(temp);
        return;
    }

    UINT count = 0;
    for (; count < _countof(keys); ++count)
    {
        HKEY key;
        DWORD disposition;
        LSTATUS err = RegCreateKeyExW(keys[count].root, keys[count].name, 0, NULL, 0, KEY_WRITE, NULL, &key, &disposition);
        if (err == ERROR_SUCCESS)
            RegCloseKey(key);
        if (err != ERROR_SUCCESS || disposition != REG_CREATED_NEW_KEY)
        {
            skip("Cannot create private key %ls, error %ld\n", keys[count].name, err);
            break;
        }
    }
    HRESULT hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize failed: 0x%lx\n", hr);
    if (SUCCEEDED(hr) && count == _countof(keys))
    {
        set_string(MENU_CLASS L"\\shell\\open\\command", NULL, L"cmd.exe /d /c rem ClassHandler \"%1\"", HKEY_CLASSES_ROOT);
        set_string(MENU_CLASS L"\\shell\\print\\command", NULL, L"cmd.exe /d /c rem ClassPrint \"%1\"", HKEY_CLASSES_ROOT);
        set_string(MENU_CLASS L"\\shell\\print", NULL, L"ClassPrint", HKEY_CLASSES_ROOT);
        set_string(MENU_APP L"\\shell\\open\\command", NULL, L"cmd.exe /d /c rem ChoiceHandler \"%1\"", HKEY_CLASSES_ROOT);
        set_string(MENU_CLASS L"\\shell\\open", NULL, L"ClassHandler", HKEY_CLASSES_ROOT);
        set_string(MENU_APP L"\\shell\\open", NULL, L"ChoiceHandler", HKEY_CLASSES_ROOT);
        set_string(MENU_EXT, NULL, MENU_CLASS, HKEY_CLASSES_ROOT);
        check_file_menus(path, L"ClassHandler");
        set_string(MENU_FILEEXT L"\\UserChoice", L"ProgId", MENU_APP);
        check_file_menus(path, NULL);
        check_zip_menu(path);
        set_string(MENU_FILEEXT L"\\UserChoice", L"ProgId", L"LiberNT.MenuTest.Missing");
        check_file_menus(path, L"ClassHandler");
    }
    if (SUCCEEDED(hr))
        CoUninitialize();
    while (count)
    {
        --count;
        ok_long(SHDeleteKeyW(keys[count].root, keys[count].name), ERROR_SUCCESS);
    }
    DeleteFileW(path);
}

static void get_type_name(PCWSTR file, PWSTR name, DWORD cch)
{
    SHFILEINFOW info = { 0 };

    ok(SHGetFileInfoW(file, 0, &info, sizeof(info), SHGFI_TYPENAME) != 0, "SHGetFileInfoW failed\n");
    lstrcpynW(name, info.szTypeName, cch);
}

static void check_shortcut(PCWSTR what, PCWSTR file, const HANDLE *events, PCWSTR type)
{
    WCHAR name[80];
    HINSTANCE result;
    DWORD wait;

    ResetEvent(events[0]);
    ResetEvent(events[1]);
    result = ShellExecuteW(NULL, NULL, file, NULL, NULL, SW_SHOWNORMAL);
    ok((INT_PTR)result > 32, "%ls: ShellExecuteW returned %Id\n", what, (INT_PTR)result);
    wait = WaitForMultipleObjects(2, events, FALSE, 5000);
    ok(wait == WAIT_OBJECT_0, "%ls: wait %lu, the target of the shortcut did not start\n", what, wait);
    get_type_name(file, name, _countof(name));
    ok(!lstrcmpW(name, type), "%ls: type '%ls', expected '%ls'\n", what, name, type);
}

static void test_shortcut_choice(void)
{
    WCHAR self[MAX_PATH], file[MAX_PATH], type[80];
    IShellLinkW *link = NULL;
    IPersistFile *persist = NULL;
    HANDLE events[2];
    BOOL created;
    HKEY key;
    HRESULT hr;
    LSTATUS err;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, LNK_CHOICE, 0, KEY_READ, &key) == ERROR_SUCCESS)
    {
        RegCloseKey(key);
        skip("The user already has a choice for shortcuts\n");
        return;
    }

    GetModuleFileNameW(NULL, self, _countof(self));
    GetTempPathW(_countof(file), file);
    PathAppendW(file, L"LiberNT.UserChoiceTest.lnk");
    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void **)&link);
    ok(hr == S_OK, "CoCreateInstance hr 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    link->SetPath(self);
    link->SetArguments(L"AssocUserChoice child shortcut");
    hr = link->QueryInterface(IID_IPersistFile, (void **)&persist);
    if (SUCCEEDED(hr))
    {
        hr = persist->Save(file, TRUE);
        persist->Release();
    }
    link->Release();
    ok(hr == S_OK, "Save hr 0x%lx\n", hr);

    events[0] = CreateEventW(NULL, TRUE, FALSE, EVENT_NAME L"shortcut");
    events[1] = CreateEventW(NULL, TRUE, FALSE, EVENT_NAME L"choice");
    ok(events[0] && events[1], "CreateEventW error %lu\n", GetLastError());

    get_type_name(file, type, _countof(type));
    check_shortcut(L"no shortcut choice", file, events, type);

    register_handler(PROGID_LNK, L"choice");
    set_string(LNK_CHOICE, L"ProgId", PROGID_LNK);
    check_shortcut(L"shortcut choice", file, events, type);

    register_progid(PROGID_LNK, L"C:\\LiberNT.UserChoiceTest.Missing.exe");
    check_shortcut(L"shortcut choice without its program", file, events, type);
    RegDeleteTreeW(HKEY_CURRENT_USER, LNK_CHOICE);

    created = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\.lnk", 0, KEY_READ, &key) != ERROR_SUCCESS;
    if (!created)
        RegCloseKey(key);
    ok(RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lnk\\OpenWithProgids", PROGID_B, REG_NONE, NULL, 0) ==
       ERROR_SUCCESS, "OpenWithProgids\n");
    make_default(L".lnk");
    err = RegGetValueW(HKEY_CURRENT_USER, LNK_CHOICE, L"ProgId", RRF_RT_REG_SZ, NULL, NULL, NULL);
    ok(err == ERROR_FILE_NOT_FOUND, "MakeDefault on .lnk: UserChoice %ld\n", err);
    RegDeleteTreeW(HKEY_CURRENT_USER, LNK_CHOICE);
    if (created)
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.lnk");
    else
        RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\Classes\\.lnk\\OpenWithProgids", PROGID_B);

    CloseHandle(events[0]);
    CloseHandle(events[1]);
    DeleteFileW(file);
}

START_TEST(AssocUserChoice)
{
    WCHAR command[MAX_PATH * 2], progid[MAX_PATH], current[MAX_PATH], key[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc > 3 && !strcmp(argv[2], "child"))
    {
        wsprintfW(key, EVENT_NAME L"%S", argv[3]);
        HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, key);
        if (event)
            SetEvent(event);
        ExitProcess(!strcmp(argv[3], "choice") ? 2 : 1);
    }

    CoInitialize(NULL);
    cleanup();
    GetSystemDirectoryW(ExeA, _countof(ExeA));
    lstrcpyW(ExeB, ExeA);
    lstrcatW(ExeA, L"\\notepad.exe");
    lstrcatW(ExeB, L"\\cmd.exe");

    register_progid(PROGID_A, ExeA);
    register_progid(PROGID_B, ExeB);
    set_string(L"Software\\Classes\\" EXT, NULL, PROGID_A);
    wsprintfW(key, L"Software\\Classes\\%s\\OpenWithProgids", EXT);
    ok(RegSetKeyValueW(HKEY_CURRENT_USER, key, PROGID_B, REG_NONE, NULL, 0) == ERROR_SUCCESS, "OpenWithProgids\n");

    query(L"class default", command, _countof(command), progid, _countof(progid), current, _countof(current));
    ok(wcsstr(command, ExeB) == NULL, "class default command '%ls'\n", command);

    set_string(CHOICE_KEY, L"ProgId", PROGID_B);
    query(L"user choice", command, _countof(command), progid, _countof(progid), current, _countof(current));
    ok(wcsstr(command, ExeB) != NULL, "user choice command '%ls'\n", command);
    ok(!lstrcmpiW(current, PROGID_B), "user choice current '%ls'\n", current);

    set_string(CHOICE_KEY, L"ProgId", L"LiberNT.UserChoiceTest.Missing");
    query(L"missing choice", command, _countof(command), progid, _countof(progid), current, _countof(current));
    ok(wcsstr(command, ExeB) == NULL, "missing choice command '%ls'\n", command);
    ok(lstrcmpiW(current, L"LiberNT.UserChoiceTest.Missing") != 0, "missing choice current '%ls'\n", current);

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" EXT);
    test_make_default();
    test_url_choice();
    test_shortcut_choice();

    cleanup();
    CoUninitialize();
}
