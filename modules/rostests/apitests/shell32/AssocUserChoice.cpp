/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the per-user choice of a file type's application wins over the class default
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "shelltest.h"
#include <shobjidl.h>

#define EXT         L".lntuserchoice"
#define PROGID_A    L"LiberNT.UserChoiceTest.A"
#define PROGID_B    L"LiberNT.UserChoiceTest.B"
#define CHOICE_KEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" EXT L"\\UserChoice"
#define SCHEME      L"lntuserchoice"
#define PROGID_URL  L"LiberNT.UserChoiceTest.Url"
#define URL_CHOICE  L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" SCHEME L"\\UserChoice"

static WCHAR ExeA[MAX_PATH], ExeB[MAX_PATH];

static void set_string(PCWSTR key, PCWSTR name, PCWSTR value)
{
    LSTATUS err = RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, value,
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

static void test_make_default(void)
{
    WCHAR command[MAX_PATH * 2], progid[MAX_PATH], current[MAX_PATH], choice[MAX_PATH];
    IEnumAssocHandlers *handlers = NULL;
    IAssocHandler *handler;
    ULONG fetched;
    HRESULT hr, hrMake = E_FAIL;
    DWORD cb;
    LSTATUS err;
    BOOL found = FALSE;

    hr = SHAssocEnumHandlers(EXT, ASSOC_FILTER_RECOMMENDED, &handlers);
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

START_TEST(AssocUserChoice)
{
    WCHAR command[MAX_PATH * 2], progid[MAX_PATH], current[MAX_PATH], key[MAX_PATH];
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc > 3 && !strcmp(argv[2], "child"))
        ExitProcess(!strcmp(argv[3], "choice") ? 2 : 1);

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

    cleanup();
    CoUninitialize();
}
