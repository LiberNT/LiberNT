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
#define LNK_FILEEXT L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\.lnk"
#define LNK_CLASS   L"Software\\Classes\\.lnk"
#define EVENT_NAME  L"LiberNT.UserChoiceTest."
#define URL_CHOICE  L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" SCHEME L"\\UserChoice"

static WCHAR ExeA[MAX_PATH], ExeB[MAX_PATH];

static BOOL set_string(PCWSTR key, PCWSTR name, PCWSTR value)
{
    LSTATUS err = RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value,
                                  (DWORD)((wcslen(value) + 1) * sizeof(WCHAR)));
    ok(err == ERROR_SUCCESS, "RegSetKeyValueW %ls: %ld\n", key, err);
    return err == ERROR_SUCCESS;
}

static BOOL register_progid(PCWSTR progid, PCWSTR exe)
{
    WCHAR key[MAX_PATH], command[MAX_PATH + 16];

    wsprintfW(key, L"Software\\Classes\\%s\\shell\\open\\command", progid);
    wsprintfW(command, L"\"%s\" \"%%1\"", exe);
    return set_string(key, NULL, command);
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

static BOOL register_handler(PCWSTR name, PCWSTR tag)
{
    WCHAR self[MAX_PATH], key[MAX_PATH], command[MAX_PATH * 2];

    GetModuleFileNameW(NULL, self, _countof(self));
    wsprintfW(key, L"Software\\Classes\\%s\\shell\\open\\command", name);
    wsprintfW(command, L"\"%s\" AssocUserChoice child %s \"%%1\"", self, tag);
    return set_string(key, NULL, command);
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
    wait = (INT_PTR)result > 32 ? WaitForMultipleObjects(2, events, FALSE, 5000) : WAIT_FAILED;
    ok(wait == WAIT_OBJECT_0, "%ls: wait %lu, the target of the shortcut did not start\n", what, wait);
    get_type_name(file, name, _countof(name));
    ok(!lstrcmpW(name, type), "%ls: type '%ls', expected '%ls'\n", what, name, type);
}

static void remove_empty_key(HKEY parent, PCWSTR name)
{
    HKEY key;
    DWORD subkeys, values;
    if (RegOpenKeyExW(parent, name, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return;
    LSTATUS err = RegQueryInfoKeyW(key, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    RegCloseKey(key);
    if (err == ERROR_SUCCESS && !subkeys && !values)
    {
        err = RegDeleteKeyW(parent, name);
        if (err != ERROR_SUCCESS)
            ok(FALSE, "remove empty key %ls: %ld\n", name, err);
    }
}

static void test_shortcut_choice(void)
{
    WCHAR self[MAX_PATH], temp[MAX_PATH], directory[MAX_PATH], file[MAX_PATH], missing[MAX_PATH], type[80];
    WCHAR guid[40], progid[80], classKey[MAX_PATH], tags[2][64], name[128], arguments[112];
    IShellLinkW *link = NULL;
    IPersistFile *persist = NULL;
    HANDLE events[2] = { NULL, NULL };
    HKEY fileExt = NULL, choice = NULL, shortcutClass = NULL, openWith = NULL, key = NULL;
    BOOL ownChoice = FALSE, ownProgId = FALSE, addedHandler = FALSE;
    DWORD extDisposition = 0, classDisposition = 0, openWithDisposition = 0, disposition;
    GUID identity;
    HRESULT hr;
    LSTATUS err;
    UINT i;

    DWORD length = GetTempPathW(_countof(temp), temp);
    DWORD selfLength = GetModuleFileNameW(NULL, self, _countof(self));
    BOOL named = length && length < _countof(temp) && selfLength && selfLength < _countof(self) &&
                 SUCCEEDED(CoCreateGuid(&identity)) && StringFromGUID2(identity, guid, _countof(guid)) &&
                 SUCCEEDED(StringCchPrintfW(directory, _countof(directory), L"%ls%ls", temp, guid)) &&
                 SUCCEEDED(StringCchPrintfW(file, _countof(file), L"%ls\\shortcut.lnk", directory)) &&
                 SUCCEEDED(StringCchPrintfW(missing, _countof(missing), L"%ls\\missing.exe", directory));
    BOOL ownDirectory = named && CreateDirectoryW(directory, NULL);
    ok(ownDirectory, "could not reserve shortcut directory: %lu\n", GetLastError());
    if (!ownDirectory)
        return;

    err = RegCreateKeyExW(HKEY_CURRENT_USER, LNK_FILEEXT, 0, NULL, 0, KEY_READ | KEY_CREATE_SUB_KEY | DELETE,
                          NULL, &fileExt, &extDisposition);
    ok(err == ERROR_SUCCESS, "open shortcut settings: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    err = RegCreateKeyExW(fileExt, L"UserChoice", 0, NULL, 0, KEY_READ | KEY_SET_VALUE, NULL, &choice, &disposition);
    ok(err == ERROR_SUCCESS, "reserve shortcut UserChoice: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    if (disposition != REG_CREATED_NEW_KEY)
    {
        skip("the user already has a choice for shortcuts\n");
        goto cleanup;
    }
    ownChoice = TRUE;

    StringCchPrintfW(progid, _countof(progid), L"LiberNT.UserChoiceTest.%ls", guid);
    StringCchPrintfW(classKey, _countof(classKey), L"Software\\Classes\\%ls", progid);
    err = RegCreateKeyExW(HKEY_CURRENT_USER, classKey, 0, NULL, 0, KEY_READ, NULL, &key, &disposition);
    ok(err == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY, "reserve shortcut ProgID: %ld\n", err);
    if (err != ERROR_SUCCESS || disposition != REG_CREATED_NEW_KEY)
        goto cleanup;
    ownProgId = TRUE;

    StringCchPrintfW(tags[0], _countof(tags[0]), L"shortcut-%ls", guid);
    StringCchPrintfW(tags[1], _countof(tags[1]), L"choice-%ls", guid);
    for (i = 0; i < _countof(events); i++)
    {
        StringCchPrintfW(name, _countof(name), EVENT_NAME L"%ls", tags[i]);
        SetLastError(ERROR_SUCCESS);
        events[i] = CreateEventW(NULL, TRUE, FALSE, name);
        BOOL owned = events[i] && GetLastError() != ERROR_ALREADY_EXISTS;
        ok(owned, "reserve event %u: %lu\n", i, GetLastError());
        if (!owned)
            goto cleanup;
    }

    StringCchPrintfW(arguments, _countof(arguments), L"AssocUserChoice child %ls", tags[0]);
    hr = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void **)&link);
    if (SUCCEEDED(hr))
        hr = link->SetPath(self);
    if (SUCCEEDED(hr))
        hr = link->SetArguments(arguments);
    if (SUCCEEDED(hr))
        hr = link->QueryInterface(IID_IPersistFile, (void **)&persist);
    if (SUCCEEDED(hr))
        hr = persist->Save(file, TRUE);
    ok(hr == S_OK, "create shortcut: 0x%lx\n", hr);
    if (hr != S_OK)
        goto cleanup;

    get_type_name(file, type, _countof(type));
    check_shortcut(L"no shortcut choice", file, events, type);

    if (!register_handler(progid, tags[1]))
        goto cleanup;
    err = RegSetValueExW(choice, L"ProgId", 0, REG_SZ, (const BYTE *)progid, (wcslen(progid) + 1) * sizeof(WCHAR));
    ok(err == ERROR_SUCCESS, "set shortcut UserChoice: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    check_shortcut(L"shortcut choice", file, events, type);

    if (!register_progid(progid, missing))
        goto cleanup;
    check_shortcut(L"shortcut choice without its program", file, events, type);
    err = RegDeleteValueW(choice, L"ProgId");
    ok(err == ERROR_SUCCESS, "clear test shortcut UserChoice: %ld\n", err);
    if (err != ERROR_SUCCESS || !register_progid(progid, ExeB))
        goto cleanup;

    err = RegCreateKeyExW(HKEY_CURRENT_USER, LNK_CLASS, 0, NULL, 0, KEY_READ | KEY_CREATE_SUB_KEY,
                          NULL, &shortcutClass, &classDisposition);
    ok(err == ERROR_SUCCESS, "open shortcut class: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    err = RegCreateKeyExW(shortcutClass, L"OpenWithProgids", 0, NULL, 0, KEY_READ | KEY_SET_VALUE,
                          NULL, &openWith, &openWithDisposition);
    ok(err == ERROR_SUCCESS, "open shortcut handlers: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    err = RegSetValueExW(openWith, progid, 0, REG_NONE, NULL, 0);
    ok(err == ERROR_SUCCESS, "add test shortcut handler: %ld\n", err);
    if (err != ERROR_SUCCESS)
        goto cleanup;
    addedHandler = TRUE;
    make_default(L".lnk");
    err = RegGetValueW(HKEY_CURRENT_USER, LNK_FILEEXT L"\\UserChoice", L"ProgId", RRF_RT_REG_SZ, NULL, NULL, NULL);
    ok(err == ERROR_FILE_NOT_FOUND, "MakeDefault on .lnk: UserChoice %ld\n", err);

cleanup:
    if (persist)
        persist->Release();
    if (link)
        link->Release();
    for (i = 0; i < _countof(events); i++)
        if (events[i])
            CloseHandle(events[i]);
    if (addedHandler)
    {
        err = RegDeleteValueW(openWith, progid);
        if (err != ERROR_SUCCESS)
            ok(FALSE, "remove test shortcut handler: %ld\n", err);
    }
    if (openWith)
        RegCloseKey(openWith);
    if (openWithDisposition == REG_CREATED_NEW_KEY)
        remove_empty_key(shortcutClass, L"OpenWithProgids");
    if (shortcutClass)
        RegCloseKey(shortcutClass);
    if (classDisposition == REG_CREATED_NEW_KEY)
        remove_empty_key(HKEY_CURRENT_USER, LNK_CLASS);
    if (choice)
        RegCloseKey(choice);
    if (ownChoice)
    {
        HKEY current;
        if (RegOpenKeyExW(fileExt, L"UserChoice", 0, KEY_READ | KEY_SET_VALUE, &current) == ERROR_SUCCESS)
        {
            WCHAR registered[80];
            DWORD size = sizeof(registered);
            if (RegGetValueW(current, NULL, L"ProgId", RRF_RT_REG_SZ, NULL, registered, &size) == ERROR_SUCCESS &&
                !lstrcmpW(registered, progid))
            {
                err = RegDeleteValueW(current, L"ProgId");
                if (err != ERROR_SUCCESS)
                    ok(FALSE, "remove test shortcut UserChoice: %ld\n", err);
            }
            RegCloseKey(current);
        }
        remove_empty_key(fileExt, L"UserChoice");
    }
    if (fileExt)
        RegCloseKey(fileExt);
    if (extDisposition == REG_CREATED_NEW_KEY)
        remove_empty_key(HKEY_CURRENT_USER, LNK_FILEEXT);
    if (key)
        RegCloseKey(key);
    if (ownProgId)
    {
        err = RegDeleteTreeW(HKEY_CURRENT_USER, classKey);
        if (err != ERROR_SUCCESS)
            ok(FALSE, "remove test shortcut ProgID: %ld\n", err);
    }
    DeleteFileW(file);
    ok(RemoveDirectoryW(directory), "remove shortcut directory: %lu\n", GetLastError());
}

START_TEST(AssocUserChoice)
{
    WCHAR command[MAX_PATH * 2], progid[MAX_PATH], current[MAX_PATH], key[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc > 3 && !strcmp(argv[2], "child"))
    {
        if (SUCCEEDED(StringCchPrintfW(key, _countof(key), EVENT_NAME L"%S", argv[3])))
        {
            HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, key);
            if (event)
            {
                SetEvent(event);
                CloseHandle(event);
            }
        }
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
