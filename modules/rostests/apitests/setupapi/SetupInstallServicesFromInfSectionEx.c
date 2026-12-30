/*
 * SetupAPI device class-related functions tests
 *
 * Copyright 2015 Víctor Martínez (victor.martinez@reactos.org)
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public Licence as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this library; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <apitest.h>
#include <stdio.h>
#include <assert.h>
#include <winuser.h>
#include <winreg.h>
#include <winsvc.h>
#include <setupapi.h>
#include <strsafe.h>

static const char inffile[] = "test.inf";
static char CURR_DIR[MAX_PATH];

/* Helpers */

static void create_inf_file(LPCSTR filename, const char *data)
{
    DWORD res;
    BOOL ret;
    HANDLE handle = CreateFileA(filename, GENERIC_WRITE, 0, NULL,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    assert(handle != INVALID_HANDLE_VALUE);
    ret = WriteFile(handle, data, lstrlenA(data), &res, NULL);
    assert(ret != 0);
    CloseHandle(handle);
}

/* CBT hook to ensure a window (e.g., MessageBox) cannot be created */
static HHOOK hhook;
static LRESULT CALLBACK cbt_hook_proc(int nCode, WPARAM wParam, LPARAM lParam)
{
    return nCode == HCBT_CREATEWND ? 1: CallNextHookEx(hhook, nCode, wParam, lParam);
}

static void test_SetupInstallServicesFromInfSectionExA(void)
{
    char inf[2048];
    char path[MAX_PATH];
    HINF infhandle;
    BOOL ret;
    SC_HANDLE scm_handle, svc_handle;

    /* Bail out if we are on win98 */
    SetLastError(0xdeadbeef);
    scm_handle = OpenSCManagerA(NULL, NULL, GENERIC_ALL);

    if (!scm_handle && (GetLastError() == ERROR_CALL_NOT_IMPLEMENTED))
    {
        win_skip("OpenSCManagerA is not implemented, we are most likely on win9x\n");
        return;
    }
    CloseServiceHandle(scm_handle);

    /* Basic inf file to satisfy SetupOpenInfFileA */
    strcpy(inf, "[Version]\nSignature=\"$Chicago$\"\n");
    create_inf_file(inffile, inf);
    StringCbPrintfA(path, sizeof(path), "%s\\%s", CURR_DIR, inffile);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);

    /* Nothing but the Version section */
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "trolololo", 0, NULL, NULL, NULL,NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_SECTION_NOT_FOUND,
       "Expected ERROR_SECTION_NOT_FOUND, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);


    /* Add the section */
    strcat(inf, "[Winetest.Services]\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_SECTION_NOT_FOUND,
       "Expected ERROR_SECTION_NOT_FOUND, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add a reference */
    strcat(inf, "AddService=Winetest,,Winetest.Service\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the section */
    strcat(inf, "[Winetest.Service]\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Just the ServiceBinary */
    strcat(inf, "ServiceBinary=%12%\\winetest.sys\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the ServiceType */
    strcat(inf, "ServiceType=1\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the StartType */
    strcat(inf, "StartType=4\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* This should be it, the minimal entries to install a service */
    strcat(inf, "ErrorControl=1");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "Winetest.Services", 0, NULL, NULL, NULL, NULL);
    if (!ret && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Not enough rights to install the service\n");
        SetupCloseInfFile(infhandle);
        DeleteFileA(inffile);
        return;
    }
    ok(ret, "Expected success\n");
    ok(GetLastError() == ERROR_SUCCESS,
       "Expected ERROR_SUCCESS, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    scm_handle = OpenSCManagerA(NULL, NULL, GENERIC_ALL);

    /* Open the service to see if it's really there */
    svc_handle = OpenServiceA(scm_handle, "Winetest", DELETE);
    ok(svc_handle != NULL, "Service was not created\n");

    SetLastError(0xdeadbeef);
    ret = DeleteService(svc_handle);
    ok(ret, "Service could not be deleted : %d\n", (int)GetLastError());

    CloseServiceHandle(svc_handle);
    CloseServiceHandle(scm_handle);

    strcpy(inf, "[Version]\nSignature=\"$Chicago$\"\n");
    strcat(inf, "[XSP.InstallPerVer]\n");
    strcat(inf, "AddReg=AspEventlogMsg.Reg,Perf.Reg,AspVersions.Reg,FreeADO.Reg,IndexServer.Reg\n");
    create_inf_file(inffile, inf);
    StringCbPrintfA(path, sizeof(path), "%s\\%s", CURR_DIR, inffile);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);

    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExA(infhandle, "XSP.InstallPerVer", 0, NULL, NULL, NULL,NULL);
    ok(ret, "Expected success\n");
    ok(GetLastError() == ERROR_SUCCESS, "Expected ERROR_SUCCESS, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* TODO: Test the Flags */
}
static void test_SetupInstallServicesFromInfSectionExW(void)
{
    char inf[2048];
    char path[MAX_PATH];
    HINF infhandle;
    BOOL ret;
    SC_HANDLE scm_handle, svc_handle;

    /* Bail out if we are on win98 */
    SetLastError(0xdeadbeef);
    scm_handle = OpenSCManagerW(NULL, NULL, GENERIC_ALL);

    if (!scm_handle && (GetLastError() == ERROR_CALL_NOT_IMPLEMENTED))
    {
        win_skip("OpenSCManagerW is not implemented, we are most likely on win9x\n");
        return;
    }
    CloseServiceHandle(scm_handle);

    /* Basic inf file to satisfy SetupOpenInfFileA */
    strcpy(inf, "[Version]\nSignature=\"$Chicago$\"\n");
    create_inf_file(inffile, inf);
    StringCbPrintfA(path, sizeof(path), "%s\\%s", CURR_DIR, inffile);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);

    /* Nothing but the Version section */
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"trolololo", 0, NULL, NULL, NULL,NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_SECTION_NOT_FOUND,
       "Expected ERROR_SECTION_NOT_FOUND, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);


    /* Add the section */
    strcat(inf, "[Winetest.Services]\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_SECTION_NOT_FOUND,
       "Expected ERROR_SECTION_NOT_FOUND, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add a reference */
    strcat(inf, "AddService=Winetest,,Winetest.Service\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the section */
    strcat(inf, "[Winetest.Service]\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Just the ServiceBinary */
    strcat(inf, "ServiceBinary=%12%\\winetest.sys\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the ServiceType */
    strcat(inf, "ServiceType=1\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* Add the StartType */
    strcat(inf, "StartType=4\n");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    ok(!ret, "Expected failure\n");
    ok(GetLastError() == ERROR_BAD_SERVICE_INSTALLSECT,
       "Expected ERROR_BAD_SERVICE_INSTALLSECT, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* This should be it, the minimal entries to install a service */
    strcat(inf, "ErrorControl=1");
    create_inf_file(inffile, inf);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"Winetest.Services", 0, NULL, NULL, NULL, NULL);
    if (!ret && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Not enough rights to install the service\n");
        SetupCloseInfFile(infhandle);
        DeleteFileA(inffile);
        return;
    }
    ok(ret, "Expected success\n");
    ok(GetLastError() == ERROR_SUCCESS,
       "Expected ERROR_SUCCESS, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    scm_handle = OpenSCManagerW(NULL, NULL, GENERIC_ALL);

    /* Open the service to see if it's really there */
    svc_handle = OpenServiceW(scm_handle, L"Winetest", DELETE);
    ok(svc_handle != NULL, "Service was not created\n");

    SetLastError(0xdeadbeef);
    ret = DeleteService(svc_handle);
    ok(ret, "Service could not be deleted : %d\n", (int)GetLastError());

    CloseServiceHandle(svc_handle);
    CloseServiceHandle(scm_handle);

    strcpy(inf, "[Version]\nSignature=\"$Chicago$\"\n");
    strcat(inf, "[XSP.InstallPerVer]\n");
    strcat(inf, "AddReg=AspEventlogMsg.Reg,Perf.Reg,AspVersions.Reg,FreeADO.Reg,IndexServer.Reg\n");
    create_inf_file(inffile, inf);
    StringCbPrintfA(path, sizeof(path), "%s\\%s", CURR_DIR, inffile);
    infhandle = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);

    SetLastError(0xdeadbeef);
    ret = SetupInstallServicesFromInfSectionExW(infhandle, L"XSP.InstallPerVer", 0, NULL, NULL, NULL, NULL);
    ok(ret, "Expected success\n");
    ok(GetLastError() == ERROR_SUCCESS, "Expected ERROR_SUCCESS, got %08d\n", (int)GetLastError());
    SetupCloseInfFile(infhandle);
    DeleteFileA(inffile);

    /* TODO: Test the Flags */
}


START_TEST(SetupInstallServicesFromInfSectionEx)
{
    char temp_path[MAX_PATH], prev_path[MAX_PATH];

    GetCurrentDirectoryA(MAX_PATH, prev_path);
    GetTempPathA(MAX_PATH, temp_path);
    SetCurrentDirectoryA(temp_path);

    strcpy(CURR_DIR, temp_path);

    /* Set CBT hook to disallow MessageBox creation in current thread */
    hhook = SetWindowsHookExA(WH_CBT, cbt_hook_proc, 0, GetCurrentThreadId());
    assert(hhook != 0);

    test_SetupInstallServicesFromInfSectionExA();
    test_SetupInstallServicesFromInfSectionExW();

    UnhookWindowsHookEx(hhook);
    SetCurrentDirectoryA(prev_path);
}

static DWORD WINAPI del_service_control(DWORD control, DWORD type, void *data, void *context)
{
    if (control == SERVICE_CONTROL_STOP)
        SetEvent(context);
    return ERROR_SUCCESS;
}

static void WINAPI del_service_main(DWORD argc, WCHAR **argv)
{
    SERVICE_STATUS status = {SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING, SERVICE_ACCEPT_STOP};
    SERVICE_STATUS_HANDLE handle;
    HANDLE ready, stop;

    if (argc != 3)
        return;
    ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, argv[1]);
    stop = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, argv[2]);
    handle = RegisterServiceCtrlHandlerExW(argv[0], del_service_control, stop);
    if (ready && stop && handle && SetServiceStatus(handle, &status))
    {
        SetEvent(ready);
        WaitForSingleObject(stop, INFINITE);
        status.dwCurrentState = SERVICE_STOPPED;
        status.dwControlsAccepted = 0;
        SetServiceStatus(handle, &status);
    }
    else if (ready)
        SetEvent(ready);
    if (ready) CloseHandle(ready);
    if (stop) CloseHandle(stop);
}

static HINF open_del_inf(const char *text, WCHAR *path)
{
    WCHAR temp[MAX_PATH];
    HANDLE file;
    DWORD length, written;
    BOOL result;
    HINF inf;

    length = GetTempPathW(ARRAYSIZE(temp), temp);
    if (!length || length >= ARRAYSIZE(temp) ||
        FAILED(StringCchPrintfW(path, MAX_PATH, L"%sLntDel%lu.inf", temp, GetCurrentProcessId())))
        return INVALID_HANDLE_VALUE;
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    length = lstrlenA(text);
    result = WriteFile(file, text, length, &written, NULL);
    CloseHandle(file);
    inf = result && written == length ? SetupOpenInfFileW(path, NULL, INF_STYLE_WIN4, NULL) : INVALID_HANDLE_VALUE;
    if (inf == INVALID_HANDLE_VALUE)
        DeleteFileW(path);
    return inf;
}

enum service_state { missing, stopped, held, running, stop_requested, replace, held_replace };

static void check_del_service(SC_HANDLE manager, DWORD index, const char *line, DWORD flags,
                              enum service_state state, const WCHAR *log, BOOL remove_log)
{
    static const char format[] =
        "[Version]\r\nSignature=\"$Windows NT$\"\r\n"
        "[DefaultUninstall]\r\n[DefaultUninstall.Services]\r\n%s\r\n"
        "[Install]\r\nServiceType=16\r\nStartType=3\r\nErrorControl=1\r\nServiceBinary=%%11%%\\cmd.exe\r\n";
    WCHAR name[64], module[MAX_PATH], command[MAX_PATH + 64], path[MAX_PATH], key[MAX_PATH], event[96];
    WCHAR ready_name[96], stop_name[96];
    const WCHAR *args[] = {ready_name, stop_name};
    char lines[512], text[1024];
    DWORD disposition, error;
    SC_HANDLE service, other;
    SERVICE_STATUS status;
    HANDLE ready = NULL, stop = NULL;
    BOOL ret, created = FALSE;
    HKEY source;
    LONG rc;
    HINF inf;

    StringCchPrintfW(name, ARRAYSIZE(name), L"LntDel%luX%lu", GetCurrentProcessId(), index);
    StringCchPrintfA(lines, ARRAYSIZE(lines), line, name, name);
    StringCchPrintfA(text, ARRAYSIZE(text), format, lines);
    inf = open_del_inf(text, path);
    ok(inf != INVALID_HANDLE_VALUE, "%lu: opening INF failed %lu\n", index, GetLastError());
    if (inf == INVALID_HANDLE_VALUE)
        return;
    if (state == missing)
    {
        service = OpenServiceW(manager, name, SERVICE_QUERY_STATUS);
        error = GetLastError();
        ret = !service && error == ERROR_SERVICE_DOES_NOT_EXIST;
        ok(ret, "%lu: service already present or inaccessible, error %lu\n", index, error);
        if (service) CloseServiceHandle(service);
    }
    else
    {
        GetModuleFileNameW(NULL, module, ARRAYSIZE(module));
        StringCchPrintfW(command, ARRAYSIZE(command), L"\"%s\" DelService service", module);
        service = CreateServiceW(manager, name, NULL, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                                 SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, command, NULL, NULL, NULL, NULL, NULL);
        ret = service != NULL;
        ok(ret, "%lu: CreateService failed %lu\n", index, GetLastError());
        if (service && (state == stopped || state == replace))
        {
            CloseServiceHandle(service);
            service = NULL;
        }
    }
    if (ret)
    {
        if (state == running || state == stop_requested)
        {
            StringCchPrintfW(ready_name, ARRAYSIZE(ready_name), L"Global\\%sReady", name);
            StringCchPrintfW(stop_name, ARRAYSIZE(stop_name), L"Global\\%sStop", name);
            ready = CreateEventW(NULL, TRUE, FALSE, ready_name);
            stop = CreateEventW(NULL, TRUE, FALSE, stop_name);
            ret = ready && stop && StartServiceW(service, 2, args);
            ok(ret, "%lu: start failed %lu\n", index, GetLastError());
            if (ret)
            {
                WaitForSingleObject(ready, INFINITE);
                ok(QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_RUNNING,
                   "%lu: service did not run\n", index);
            }
        }
        if (log)
        {
            StringCchPrintfW(event, ARRAYSIZE(event), log, name);
            StringCchPrintfW(key, ARRAYSIZE(key), L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\%s", event);
            rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_READ, NULL, &source, &disposition);
            created = rc == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY;
            if (rc == ERROR_SUCCESS) RegCloseKey(source);
            ok(created, "%lu: create source %ld\n", index, rc);
        }
        if (!log || created)
        {
            SetLastError(0xdeadbeef);
            if (index & 1)
                ret = SetupInstallServicesFromInfSectionExW(inf, L"DefaultUninstall.Services", flags, NULL, NULL, NULL, NULL);
            else
                ret = SetupInstallServicesFromInfSectionW(inf, L"DefaultUninstall.Services", flags);
            error = GetLastError();
            if (state == held_replace)
                ok(!ret && error == ERROR_SERVICE_MARKED_FOR_DELETE,
                   "%lu: reinstall with open handle returned %d, error %lu\n", index, ret, error);
            else
                ok(ret && error == ERROR_SUCCESS, "%lu: DelService returned %d, error %lu\n", index, ret, error);
            if (created)
            {
                rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &source);
                if (rc == ERROR_SUCCESS) RegCloseKey(source);
                ok(rc == (remove_log ? ERROR_FILE_NOT_FOUND : ERROR_SUCCESS), "%lu: log %ld\n", index, rc);
                if (rc == ERROR_SUCCESS)
                    ok_long(RegDeleteKeyW(HKEY_LOCAL_MACHINE, key), ERROR_SUCCESS);
            }
        }
        if (stop)
        {
            BOOL signalled = WaitForSingleObject(stop, 0) == WAIT_OBJECT_0;
            ok(signalled == (state == stop_requested), "%lu: stop delivered %d\n", index, signalled);
            if (state == running)
                ok(QueryServiceStatus(service, &status) && status.dwCurrentState == SERVICE_RUNNING,
                   "%lu: delete unexpectedly stopped the service\n", index);
            SetEvent(stop);
            CloseHandle(stop);
        }
        if (ready) CloseHandle(ready);
        if (service)
        {
            ret = DeleteService(service);
            error = GetLastError();
            ok(!ret && error == ERROR_SERVICE_MARKED_FOR_DELETE, "%lu: delete again %d, error %lu\n", index, ret, error);
            CloseServiceHandle(service);
        }
        else
        {
            other = OpenServiceW(manager, name, DELETE);
            error = GetLastError();
            if (state == replace)
                ok(other != NULL, "%lu: service not reinstalled, error %lu\n", index, error);
            if (other)
            {
                ret = DeleteService(other);
                error = GetLastError();
                if (state == replace)
                    ok(ret, "%lu: reinstalled service marked for deletion, error %lu\n", index, error);
                else
                    ok(!ret && error == ERROR_SERVICE_MARKED_FOR_DELETE, "%lu: still installed, error %lu\n", index, error);
                CloseServiceHandle(other);
            }
            else
                ok(error == ERROR_SERVICE_DOES_NOT_EXIST, "%lu: reopen failed %lu\n", index, error);
        }
    }
    SetupCloseInfFile(inf);
    ok(DeleteFileW(path), "cannot remove test INF %lu\n", GetLastError());
}

START_TEST(DelService)
{
    SC_HANDLE manager;
    char **argv;
    SERVICE_TABLE_ENTRYW table[] = {{L"LntDel", del_service_main}, {NULL, NULL}};

    if (winetest_get_mainargs(&argv) == 3 && !strcmp(argv[2], "service"))
    {
        StartServiceCtrlDispatcherW(table);
        return;
    }
    manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!manager)
    {
        skip("service creation requires elevation, error %lu\n", GetLastError());
        return;
    }
    check_del_service(manager, 0, "DelService=%S", 0, missing, NULL, FALSE);
    check_del_service(manager, 1, "DelService=%S", 0, stopped, L"System\\%s", FALSE);
    check_del_service(manager, 2, "DelService=%S,4", 0, stopped, L"System\\%s", TRUE);
    check_del_service(manager, 3, "DelService=%S,4,Application,%SSource", 0, stopped, L"Application\\%sSource", TRUE);
    check_del_service(manager, 4, "DelService=%S,,Application,%SSource", 0, stopped, L"Application\\%sSource", FALSE);
    check_del_service(manager, 5, "DelService=%S", SPSVCINST_DELETEEVENTLOGENTRY, stopped, L"System\\%s", TRUE);
    check_del_service(manager, 6, "DelService=%S,4", 0, missing, L"System\\%s", TRUE);
    check_del_service(manager, 7, "AddService=%S,0,Install\r\nDelService=%S", 0, replace, NULL, FALSE);
    check_del_service(manager, 8, "DelService=%S\r\nAddService=%S,0,Install", 0, replace, NULL, FALSE);
    check_del_service(manager, 9, "DelService=%S", 0, running, NULL, FALSE);
    check_del_service(manager, 10, "DelService=%S,0x200", 0, stop_requested, NULL, FALSE);
    check_del_service(manager, 11, "DelService=%S", SPSVCINST_STOPSERVICE, stop_requested, NULL, FALSE);
    check_del_service(manager, 12, "DelService=%S", 0, held, NULL, FALSE);
    check_del_service(manager, 13, "DelService=%S\r\nDelService=%S", 0, held, NULL, FALSE);
    check_del_service(manager, 14, "DelService=%S,0x204,,%SSource", 0, stopped, L"System\\%sSource", TRUE);
    check_del_service(manager, 15, "DelService=%S,4,Application", 0, held, L"Application\\%s", TRUE);
    check_del_service(manager, 16, "DelService=%S,4,,%SSource", 0, held, L"System\\%sSource", TRUE);
    check_del_service(manager, 17, "DelService=%S,4,Application,%SSource", 0, held, L"System\\%s", FALSE);
    check_del_service(manager, 18, "DelService=%S,4", 0, held, NULL, FALSE);
    check_del_service(manager, 19, "DelService=%S,0x200", 0, held, NULL, FALSE);
    check_del_service(manager, 20, "DelService=%S,0x200", SPSVCINST_DELETEEVENTLOGENTRY, held, L"System\\%s", TRUE);
    check_del_service(manager, 21, "AddService=%S,0,Install", SPSVCINST_DELETEEVENTLOGENTRY, replace, L"System\\%s", FALSE);
    check_del_service(manager, 22, "AddService=%S,0,Install\r\nDelService=%S", 0, held_replace, NULL, FALSE);
    check_del_service(manager, 23, "DelService=%S\r\nAddService=%S,0,Install", 0, held_replace, NULL, FALSE);
    check_del_service(manager, 24, "DelService=%S,4,Application,", 0, held, L"Application\\%s", TRUE);
    check_del_service(manager, 25, "DelService=%S,4,,", 0, held, L"System\\%s", TRUE);
    check_del_service(manager, 26, "DelService=%S,4,Security", 0, held, L"Security\\%s", TRUE);
    CloseServiceHandle(manager);
}
