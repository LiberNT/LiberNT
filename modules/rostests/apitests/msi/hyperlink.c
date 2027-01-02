/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Actions that open the address of a Hyperlink control in an installer dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <msi.h>
#include <msiquery.h>
#include <strsafe.h>

#define TITLE L"msi_apitest hyperlink"

static const PCWSTR Queries[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest hyperlink')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{B1E07C5D-3A94-4F2E-8D61-7C0F5E92A4B8}')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('DefaultUIFont', 'Default')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `DefaultDir`) VALUES ('TARGETDIR', 'SourceDir')",
    L"CREATE TABLE `TextStyle` (`TextStyle` CHAR(72) NOT NULL, `FaceName` CHAR(32) NOT NULL, `Size` SHORT NOT NULL, `Color` LONG, `StyleBits` SHORT PRIMARY KEY `TextStyle`)",
    L"INSERT INTO `TextStyle` (`TextStyle`, `FaceName`, `Size`) VALUES ('Default', 'Segoe UI', 12)",
    L"CREATE TABLE `Dialog` (`Dialog` CHAR(72) NOT NULL, `HCentering` SHORT NOT NULL, `VCentering` SHORT NOT NULL, `Width` SHORT NOT NULL, `Height` SHORT NOT NULL, `Attributes` LONG, `Title` CHAR(128), `Control_First` CHAR(50) NOT NULL, `Control_Default` CHAR(50), `Control_Cancel` CHAR(50) PRIMARY KEY `Dialog`)",
    L"INSERT INTO `Dialog` (`Dialog`, `HCentering`, `VCentering`, `Width`, `Height`, `Attributes`, `Title`, `Control_First`, `Control_Default`, `Control_Cancel`) VALUES ('Probe', 50, 50, 360, 100, 3, 'msi_apitest hyperlink', 'Cancel', 'Cancel', 'Cancel')",
    L"CREATE TABLE `Control` (`Dialog_` CHAR(72) NOT NULL, `Control` CHAR(50) NOT NULL, `Type` CHAR(20) NOT NULL, `X` SHORT NOT NULL, `Y` SHORT NOT NULL, `Width` SHORT NOT NULL, `Height` SHORT NOT NULL, `Attributes` LONG, `Property` CHAR(50), `Text` CHAR(0), `Control_Next` CHAR(50), `Help` CHAR(255) PRIMARY KEY `Dialog_`, `Control`)",
    L"INSERT INTO `Control` (`Dialog_`, `Control`, `Type`, `X`, `Y`, `Width`, `Height`, `Attributes`, `Text`, `Control_Next`) VALUES ('Probe', 'Cancel', 'PushButton', 280, 72, 70, 18, 3, 'Cancel', 'Link')",
    L"CREATE TABLE `ControlEvent` (`Dialog_` CHAR(72) NOT NULL, `Control_` CHAR(50) NOT NULL, `Event` CHAR(50) NOT NULL, `Argument` CHAR(255) NOT NULL, `Condition` CHAR(255), `Ordering` SHORT PRIMARY KEY `Dialog_`, `Control_`, `Event`, `Argument`, `Condition`)",
    L"INSERT INTO `ControlEvent` (`Dialog_`, `Control_`, `Event`, `Argument`, `Condition`, `Ordering`) VALUES ('Probe', 'Cancel', 'EndDialog', 'Exit', '1', 1)"
};

static const struct
{
    PCSTR Name;
    LONG Opened;
} Actions[] =
{
    { "draw", 0 },
    { "focus", 0 },
    { "click", 1 },
    { "enter", 1 }
};

struct setup
{
    WCHAR key[64];
    BOOL created;
    HANDLE counter;
};

static HWND Dialog;

static UINT run_query(MSIHANDLE db, PCWSTR query)
{
    MSIHANDLE view;
    UINT r;

    r = MsiDatabaseOpenViewW(db, query, &view);
    if (r == ERROR_SUCCESS)
    {
        r = MsiViewExecute(view, 0);
        MsiCloseHandle(view);
    }
    return r;
}

static UINT create_package(PCWSTR path, PCWSTR scheme)
{
    WCHAR query[400];
    MSIHANDLE db, summary;
    UINT i, r;

    r = MsiOpenDatabaseW(path, (LPCWSTR)MSIDBOPEN_CREATE, &db);
    if (r != ERROR_SUCCESS)
        return r;
    for (i = 0; i < ARRAYSIZE(Queries) && r == ERROR_SUCCESS; i++)
        r = run_query(db, Queries[i]);
    if (r == ERROR_SUCCESS && FAILED(StringCchPrintfW(query, ARRAYSIZE(query),
        L"INSERT INTO `Control` (`Dialog_`, `Control`, `Type`, `X`, `Y`, `Width`, `Height`, `Attributes`, `Text`, `Control_Next`)"
        L" VALUES ('Probe', 'Link', 'Hyperlink', 12, 8, 260, 20, 3, '<a href=\"%ls:open\">MMMMMMMMMMMM</a>', 'Cancel')", scheme)))
    {
        r = ERROR_INSUFFICIENT_BUFFER;
    }
    if (r == ERROR_SUCCESS)
        r = run_query(db, query);
    if (r == ERROR_SUCCESS)
        r = MsiGetSummaryInformationW(db, NULL, 3, &summary);
    if (r == ERROR_SUCCESS)
    {
        r = MsiSummaryInfoSetPropertyW(summary, 7, VT_LPSTR, 0, NULL, L";1033");
        if (r == ERROR_SUCCESS)
            r = MsiSummaryInfoSetPropertyW(summary, 9, VT_LPSTR, 0, NULL, L"{E4A85B27-60DC-4C13-9F7B-25D8B3C61F0A}");
        if (r == ERROR_SUCCESS)
            r = MsiSummaryInfoSetPropertyW(summary, 14, VT_I4, 500, NULL, NULL);
        if (r == ERROR_SUCCESS)
            r = MsiSummaryInfoPersist(summary);
        MsiCloseHandle(summary);
    }
    if (r == ERROR_SUCCESS)
        r = MsiDatabaseCommit(db);
    MsiCloseHandle(db);
    return r;
}

static BOOL activate_msiexec_controls(void)
{
    ACTCTXW activation = { sizeof(activation) };
    WCHAR path[MAX_PATH];
    ULONG_PTR cookie;
    HANDLE context;

    if (!GetSystemDirectoryW(path, ARRAYSIZE(path)) || FAILED(StringCchCatW(path, ARRAYSIZE(path), L"\\msiexec.exe")))
        return FALSE;
    activation.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
    activation.lpSource = path;
    activation.lpResourceName = MAKEINTRESOURCEW(1);
    context = CreateActCtxW(&activation);
    return context != INVALID_HANDLE_VALUE && ActivateActCtx(context, &cookie);
}

static DWORD WINAPI dialog_thread(LPVOID context)
{
    MSIHANDLE package;
    UINT r;

    if (!activate_msiexec_controls())
        return ERROR_SXS_CANT_GEN_ACTCTX;
    MsiSetInternalUI(INSTALLUILEVEL_FULL, NULL);
    r = MsiOpenPackageW(context, &package);
    if (r == ERROR_SUCCESS)
    {
        r = MsiDoActionW(package, L"Probe");
        MsiCloseHandle(package);
    }
    return r;
}

static VOID CALLBACK window_shown(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD thread, DWORD time)
{
    WCHAR title[64];

    if (object == OBJID_WINDOW && GetWindowTextW(hwnd, title, ARRAYSIZE(title)) && !wcscmp(title, TITLE))
        Dialog = hwnd;
}

static void act(PCSTR action, HWND link)
{
    const LPARAM point = MAKELPARAM(12, 8);

    RedrawWindow(link, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    if (!strcmp(action, "focus") || !strcmp(action, "enter"))
        SendMessageW(link, WM_SETFOCUS, 0, 0);
    if (!strcmp(action, "enter"))
        SendMessageW(link, WM_KEYDOWN, VK_RETURN, 0x1c0001);
    if (!strcmp(action, "click"))
    {
        SendMessageW(link, WM_LBUTTONDOWN, MK_LBUTTON, point);
        SendMessageW(link, WM_LBUTTONUP, 0, point);
    }
}

static void run_dialog(PCSTR action, PCSTR path)
{
    WCHAR package[MAX_PATH];
    DWORD result = ERROR_GEN_FAILURE;
    HWND link, cancel;
    HWINEVENTHOOK hook;
    HANDLE thread;
    MSG msg;

    MultiByteToWideChar(CP_ACP, 0, path, -1, package, ARRAYSIZE(package));
    hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, window_shown, GetCurrentProcessId(), 0,
                           WINEVENT_OUTOFCONTEXT);
    if (!hook)
        ExitProcess(ERROR_GEN_FAILURE);
    thread = CreateThread(NULL, 0, dialog_thread, package, 0, NULL);
    if (!thread)
        ExitProcess(ERROR_GEN_FAILURE);
    while (!Dialog && MsgWaitForMultipleObjects(1, &thread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
    }
    UnhookWinEvent(hook);
    if (Dialog)
    {
        link = FindWindowExW(Dialog, NULL, WC_LINK, NULL);
        cancel = FindWindowExW(Dialog, NULL, WC_BUTTONW, NULL);
        if (!link || !cancel)
            ExitProcess(ERROR_NOT_FOUND);
        act(action, link);
        if (!PostMessageW(cancel, BM_CLICK, 0, 0))
            ExitProcess(GetLastError());
    }
    WaitForSingleObject(thread, INFINITE);
    GetExitCodeThread(thread, &result);
    ExitProcess(result);
}

static void count_opening(PCSTR name)
{
    HANDLE counter = OpenSemaphoreA(SEMAPHORE_MODIFY_STATE, FALSE, name);

    ExitProcess(counter && ReleaseSemaphore(counter, 1, NULL) ? 0 : 1);
}

static BOOL create_name(PWSTR name, UINT size)
{
    GUID guid;

    return SUCCEEDED(CoCreateGuid(&guid)) &&
           SUCCEEDED(StringCchPrintfW(name, size, L"msiapitest%08lx%02x%02x%02x%02x%02x%02x", guid.Data1, guid.Data4[2],
                                      guid.Data4[3], guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]));
}

static BOOL create_setup(struct setup *setup, PCWSTR executable, PCWSTR scheme, PCWSTR counter)
{
    WCHAR command[MAX_PATH + 80];
    DWORD disposition;
    HKEY key;
    BOOL ret;

    ZeroMemory(setup, sizeof(*setup));
    if (FAILED(StringCchPrintfW(setup->key, ARRAYSIZE(setup->key), L"Software\\Classes\\%ls", scheme)) ||
        FAILED(StringCchPrintfW(command, ARRAYSIZE(command), L"\"%ls\" hyperlink opened %ls", executable, counter)) ||
        RegCreateKeyExW(HKEY_CURRENT_USER, setup->key, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &key, &disposition) != ERROR_SUCCESS)
    {
        return FALSE;
    }
    setup->created = disposition == REG_CREATED_NEW_KEY;
    ret = setup->created &&
          RegSetValueExW(key, L"URL Protocol", 0, REG_SZ, (const BYTE *)L"", sizeof(WCHAR)) == ERROR_SUCCESS &&
          RegSetKeyValueW(key, L"shell\\open\\command", NULL, REG_SZ, command,
                          (lstrlenW(command) + 1) * sizeof(WCHAR)) == ERROR_SUCCESS;
    RegCloseKey(key);
    if (!ret)
        return FALSE;
    SetLastError(ERROR_SUCCESS);
    setup->counter = CreateSemaphoreW(NULL, 0, MAXLONG, counter);
    if (setup->counter && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(setup->counter);
        setup->counter = NULL;
    }
    return setup->counter != NULL;
}

static void delete_setup(struct setup *setup)
{
    LONG error;

    if (setup->created)
    {
        error = RegDeleteTreeW(HKEY_CURRENT_USER, setup->key);
        ok(error == ERROR_SUCCESS, "Cannot delete %ls: %ld\n", setup->key, error);
    }
    if (setup->counter)
        CloseHandle(setup->counter);
}

static void check_existing(PCSTR step, HKEY key)
{
    DWORD size, keys = 1, values = 0;
    WCHAR value[16] = L"";
    LONG error;

    size = sizeof(value);
    error = RegGetValueW(key, NULL, L"URL Protocol", RRF_RT_REG_SZ, NULL, value, &size);
    ok(error == ERROR_SUCCESS && !wcscmp(value, L"existing"), "%s: error %ld, value '%ls'\n", step, error, value);
    error = RegQueryInfoKeyW(key, NULL, NULL, NULL, &keys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    ok(error == ERROR_SUCCESS && keys == 0 && values == 1, "%s: error %ld, %lu keys, %lu values\n", step, error, keys, values);
}

static void test_existing(PCWSTR executable)
{
    WCHAR existing[32], fresh[32], path[64];
    struct setup setup;
    DWORD disposition;
    HANDLE counter;
    LONG error;
    HKEY key;
    BOOL ret;

    ret = create_name(existing, ARRAYSIZE(existing)) && create_name(fresh, ARRAYSIZE(fresh)) &&
          SUCCEEDED(StringCchPrintfW(path, ARRAYSIZE(path), L"Software\\Classes\\%ls", existing));
    ok(ret, "Cannot create the names\n");
    if (!ret)
        return;
    error = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &key, &disposition);
    ok(error == ERROR_SUCCESS, "Cannot create the existing key: %ld\n", error);
    if (error != ERROR_SUCCESS)
        return;
    ok(disposition == REG_CREATED_NEW_KEY, "The key is not new\n");
    if (disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(key);
        return;
    }
    error = RegSetValueExW(key, L"URL Protocol", 0, REG_SZ, (const BYTE *)L"existing", sizeof(L"existing"));
    ok(error == ERROR_SUCCESS, "Cannot set the existing value: %ld\n", error);
    SetLastError(ERROR_SUCCESS);
    counter = CreateSemaphoreW(NULL, 0, MAXLONG, existing);
    ret = counter && GetLastError() != ERROR_ALREADY_EXISTS;
    ok(ret, "Cannot create the existing counter: %lu\n", GetLastError());
    if (error == ERROR_SUCCESS && ret)
    {
        ret = create_setup(&setup, executable, existing, fresh);
        ok(!ret && !setup.created, "The existing key was accepted\n");
        delete_setup(&setup);
        check_existing("existing key", key);

        ret = create_setup(&setup, executable, fresh, existing);
        ok(!ret && setup.created && !setup.counter, "The existing counter was accepted\n");
        delete_setup(&setup);
        check_existing("existing counter", key);
        error = RegGetValueW(HKEY_CURRENT_USER, setup.key, L"URL Protocol", RRF_RT_ANY, NULL, NULL, NULL);
        ok(error == ERROR_FILE_NOT_FOUND, "The new key was left behind: %ld\n", error);
        ok(WaitForSingleObject(counter, 0) == WAIT_TIMEOUT, "The existing counter changed\n");
    }
    if (counter)
        CloseHandle(counter);
    RegCloseKey(key);
    error = RegDeleteTreeW(HKEY_CURRENT_USER, path);
    ok(error == ERROR_SUCCESS, "Cannot delete the existing key: %ld\n", error);
}

static void test_action(PCWSTR executable, PCWSTR package, HANDLE counter, PCSTR action, LONG expected)
{
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT association;
    WCHAR command[MAX_PATH * 2 + 40];
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;
    HANDLE job, port;
    OVERLAPPED *overlapped;
    ULONG_PTR key;
    DWORD message, count, result = 0;
    LONG opened = 0;
    BOOL ret;

    job = CreateJobObjectW(NULL, NULL);
    ok(job != NULL, "%s: CreateJobObjectW failed with %lu\n", action, GetLastError());
    if (!job)
        return;
    port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    ok(port != NULL, "%s: CreateIoCompletionPort failed with %lu\n", action, GetLastError());
    if (!port)
    {
        CloseHandle(job);
        return;
    }
    association.CompletionKey = job;
    association.CompletionPort = port;
    ret = SetInformationJobObject(job, JobObjectAssociateCompletionPortInformation, &association, sizeof(association));
    ok(ret, "%s: SetInformationJobObject failed with %lu\n", action, GetLastError());
    if (!ret)
        goto done;
    StringCchPrintfW(command, ARRAYSIZE(command), L"\"%ls\" hyperlink %hs \"%ls\"", executable, action, package);
    ret = CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &startup, &process);
    ok(ret, "%s: CreateProcessW failed with %lu\n", action, GetLastError());
    if (!ret)
        goto done;
    ret = AssignProcessToJobObject(job, process.hProcess);
    ok(ret, "%s: AssignProcessToJobObject failed with %lu\n", action, GetLastError());
    if (ret)
    {
        count = ResumeThread(process.hThread);
        ret = count != (DWORD)-1;
        ok(ret, "%s: ResumeThread failed with %lu\n", action, GetLastError());
    }
    if (!ret)
    {
        TerminateProcess(process.hProcess, ERROR_GEN_FAILURE);
    }
    else
    {
        do
            ret = GetQueuedCompletionStatus(port, &message, &key, &overlapped, INFINITE);
        while (ret && message != JOB_OBJECT_MSG_ACTIVE_PROCESS_ZERO);
        ok(ret, "%s: GetQueuedCompletionStatus failed with %lu\n", action, GetLastError());
        ret = GetExitCodeProcess(process.hProcess, &result);
        ok(ret, "%s: GetExitCodeProcess failed with %lu\n", action, GetLastError());
        ok(result == ERROR_INSTALL_USEREXIT, "%s: the dialog returned %lu\n", action, result);
        while (WaitForSingleObject(counter, 0) == WAIT_OBJECT_0)
            opened++;
        ok(opened == expected, "%s: the address was opened %ld times, expected %ld\n", action, opened, expected);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
done:
    CloseHandle(port);
    CloseHandle(job);
}

START_TEST(hyperlink)
{
    WCHAR executable[MAX_PATH], temp[MAX_PATH], package[MAX_PATH], name[32];
    struct setup setup;
    char **argv;
    int argc;
    UINT i, r;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 4 && !strcmp(argv[2], "opened"))
        count_opening(argv[3]);
    if (argc >= 4)
        run_dialog(argv[2], argv[3]);

    r = GetModuleFileNameW(NULL, executable, ARRAYSIZE(executable));
    ok(r && r < ARRAYSIZE(executable), "GetModuleFileNameW returned %u\n", r);
    if (!r || r >= ARRAYSIZE(executable))
        return;
    test_existing(executable);

    r = create_name(name, ARRAYSIZE(name));
    ok(r, "Cannot create the name\n");
    if (!r)
        return;
    r = GetTempPathW(ARRAYSIZE(temp), temp) && GetTempFileNameW(temp, L"mhl", 0, package);
    ok(r, "Cannot create a temporary file: %lu\n", GetLastError());
    if (!r)
        return;
    r = create_package(package, name);
    ok(r == ERROR_SUCCESS, "Cannot create the package: %u\n", r);
    if (r == ERROR_SUCCESS)
    {
        r = create_setup(&setup, executable, name, name);
        ok(r, "Cannot create the address scheme and the counter\n");
        if (r)
        {
            for (i = 0; i < ARRAYSIZE(Actions); i++)
                test_action(executable, package, setup.counter, Actions[i].Name, Actions[i].Opened);
        }
        delete_setup(&setup);
    }
    DeleteFileW(package);
}
