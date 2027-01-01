/*
 * Copyright 2014 Dmitry Timoshkov
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <assert.h>
#include <math.h>

#define COBJMACROS

#include "windef.h"
#ifndef __LIBERNT__
#include "winternl.h"
#endif
#include "winbase.h"
#include "initguid.h"
#include "objbase.h"
#include "taskschd.h"

#include <wine/test.h>

static BOOL is_process_elevated(void)
{
    HANDLE token;
    if (OpenProcessToken( GetCurrentProcess(), TOKEN_QUERY, &token ))
    {
        TOKEN_ELEVATION_TYPE type;
        DWORD size;
        BOOL ret;

        ret = GetTokenInformation( token, TokenElevationType, &type, sizeof(type), &size );
        CloseHandle( token );
        return (ret && type == TokenElevationTypeFull);
    }
    return FALSE;
}

static void test_Connect(void)
{
    WCHAR comp_name[MAX_COMPUTERNAME_LENGTH + 1];
    WCHAR user_name[256];
    WCHAR domain_name[256];
    DWORD len;
    HRESULT hr;
    BSTR bstr;
    VARIANT v_null, v_comp;
    VARIANT_BOOL vbool;
    BOOL was_connected;
    ITaskService *service;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    hr = ITaskService_get_Connected(service, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    vbool = 0xdead;
    hr = ITaskService_get_Connected(service, &vbool);
    ok(hr == S_OK, "get_Connected error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "expected VARIANT_FALSE, got %d\n", vbool);

    hr = ITaskService_get_TargetServer(service, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskService_get_TargetServer(service, &bstr);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ONLY_IF_CONNECTED), "expected ERROR_ONLY_IF_CONNECTED, got %#lx\n", hr);

    hr = ITaskService_get_ConnectedUser(service, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskService_get_ConnectedUser(service, &bstr);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ONLY_IF_CONNECTED), "expected ERROR_ONLY_IF_CONNECTED, got %#lx\n", hr);

    hr = ITaskService_get_ConnectedDomain(service, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskService_get_ConnectedDomain(service, &bstr);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ONLY_IF_CONNECTED), "expected ERROR_ONLY_IF_CONNECTED, got %#lx\n", hr);

    /* Win7 doesn't support UNC \\ prefix, but according to a user
     * comment on MSDN Win8 supports both ways.
     */
    len = ARRAY_SIZE(comp_name);
    GetComputerNameW(comp_name, &len);

    V_VT(&v_null) = VT_NULL;

    V_VT(&v_comp) = VT_BSTR;
    V_BSTR(&v_comp) = SysAllocString(comp_name);

    hr = ITaskService_Connect(service, v_comp, v_null, v_null, v_null);
    ok(hr == S_OK || (hr == E_ACCESSDENIED && !is_process_elevated()),
       "Connect error %#lx\n", hr);
    was_connected = hr == S_OK;
    SysFreeString(V_BSTR(&v_comp));

    V_BSTR(&v_comp) = SysAllocString(L"0.0.0.0");
    hr = ITaskService_Connect(service, v_comp, v_null, v_null, v_null);
    ok(hr == HRESULT_FROM_WIN32(RPC_S_INVALID_NET_ADDR) || hr == HRESULT_FROM_WIN32(ERROR_BAD_NETPATH) /* VM */,
       "expected RPC_S_INVALID_NET_ADDR, got %#lx\n", hr);
    SysFreeString(V_BSTR(&v_comp));

    vbool = 0xdead;
    hr = ITaskService_get_Connected(service, &vbool);
    ok(hr == S_OK, "get_Connected error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE || (was_connected && vbool == VARIANT_TRUE),
       "Connect shouldn't trash an existing connection, got %d (was connected %d)\n", vbool, was_connected);

    V_BSTR(&v_comp) = SysAllocString(L"");
    hr = ITaskService_Connect(service, v_comp, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);
    SysFreeString(V_BSTR(&v_comp));

    V_BSTR(&v_comp) = NULL;
    hr = ITaskService_Connect(service, v_comp, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    vbool = 0xdead;
    hr = ITaskService_get_Connected(service, &vbool);
    ok(hr == S_OK, "get_Connected error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "expected VARIANT_TRUE, got %d\n", vbool);

    hr = ITaskService_get_TargetServer(service, &bstr);
    ok(hr == S_OK, "get_TargetServer error %#lx\n", hr);
    ok(!lstrcmpW(comp_name, bstr), "compname %s != server name %s\n", wine_dbgstr_w(comp_name), wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    len = ARRAY_SIZE(user_name);
    GetUserNameW(user_name, &len);

    hr = ITaskService_get_ConnectedUser(service, &bstr);
    ok(hr == S_OK, "get_ConnectedUser error %#lx\n", hr);
    ok(!lstrcmpW(user_name, bstr), "username %s != user name %s\n", wine_dbgstr_w(user_name), wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    len = ARRAY_SIZE(domain_name);
    if (!GetEnvironmentVariableW(L"USERDOMAIN", domain_name, len))
    {
         GetComputerNameExW(ComputerNameDnsHostname, domain_name, &len);
    }

    hr = ITaskService_get_ConnectedDomain(service, &bstr);
    ok(hr == S_OK, "get_ConnectedDomain error %#lx\n", hr);
    ok(!lstrcmpiW(domain_name, bstr), "domainname %s != domain name %s\n", wine_dbgstr_w(domain_name), wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    ITaskService_Release(service);
}

static void test_GetFolder(void)
{
    static WCHAR dot[] = L".";
    static WCHAR empty[] = L"";
    static WCHAR slash[] = L"/";
    static WCHAR bslash[] = L"\\";
    static WCHAR Wine[] = L"\\Wine";
    static WCHAR Wine_Folder1[] = L"\\Wine\\Folder1";
    static WCHAR Wine_Folder1_[] = L"\\Wine\\Folder1\\";
    static WCHAR Wine_Folder1_Folder2[] = L"\\Wine\\Folder1\\Folder2";
    static WCHAR Folder1_Folder2[] = L"\\Folder1\\Folder2";
    HRESULT hr;
    BSTR bstr;
    VARIANT v_null;
    ITaskService *service;
    ITaskFolder *folder, *subfolder, *subfolder2;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    hr = ITaskService_GetFolder(service, NULL, &folder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ONLY_IF_CONNECTED), "expected ERROR_ONLY_IF_CONNECTED, got %#lx\n", hr);

    V_VT(&v_null) = VT_NULL;

    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    hr = ITaskService_GetFolder(service, slash, &folder);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, dot, &folder);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) /* win7 */,
       "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, bslash, &folder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    ITaskFolder_Release(folder);

    hr = ITaskService_GetFolder(service, NULL, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, empty, &folder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    ITaskFolder_Release(folder);

    hr = ITaskService_GetFolder(service, NULL, &folder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    hr = ITaskFolder_get_Name(folder, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskFolder_get_Name(folder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, bslash), "expected '\\', got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    hr = ITaskFolder_get_Path(folder, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskFolder_get_Path(folder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, bslash), "expected '\\', got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    hr = ITaskFolder_CreateFolder(folder, NULL, v_null, &subfolder);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    /* Just in case something was left from previous runs */
    ITaskFolder_DeleteFolder(folder, Wine_Folder1_Folder2, 0);
    ITaskFolder_DeleteFolder(folder, Wine_Folder1, 0);
    ITaskFolder_DeleteFolder(folder, Wine, 0);

    hr = ITaskFolder_CreateFolder(folder, slash, v_null, &subfolder);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, Wine_Folder1_Folder2, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) /* win7 */,
       "expected ERROR_PATH_NOT_FOUND, got %#lx\n", hr);

    hr = ITaskFolder_CreateFolder(folder, bslash, v_null, &subfolder);
    todo_wine
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1_Folder2, v_null, &subfolder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);
    ITaskFolder_Release(subfolder);

    hr = ITaskFolder_CreateFolder(folder, Wine, v_null, NULL);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);

    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1_, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    hr = ITaskFolder_CreateFolder(folder, Wine, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);
    hr = ITaskFolder_CreateFolder(folder, Wine+1, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);
    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);
    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1+1, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);
    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1_Folder2, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);
    hr = ITaskFolder_CreateFolder(folder, Wine_Folder1_Folder2+1, v_null, &subfolder);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, Wine_Folder1_Folder2, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskService_GetFolder(service, Wine_Folder1_Folder2, &subfolder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    hr = ITaskFolder_get_Name(subfolder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Folder1_Folder2), "expected \\Wine\\Folder1\\Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder);

    hr = ITaskService_GetFolder(service, Wine_Folder1_Folder2+1, &subfolder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Folder1_Folder2+1), "expected Wine\\Folder1\\Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder);

    hr = ITaskService_GetFolder(service, Wine_Folder1, &subfolder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"Folder1"), "expected Folder1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Folder1), "expected \\Wine\\Folder1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder);

    hr = ITaskService_GetFolder(service, Wine, &subfolder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine+1), "expected Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine), "expected \\Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder);

    hr = ITaskService_GetFolder(service, Wine+1, &subfolder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine+1), "expected Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine+1), "expected Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    hr = ITaskFolder_GetFolder(subfolder, bslash, &subfolder2);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    hr = ITaskFolder_GetFolder(subfolder, NULL, &subfolder2);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    hr = ITaskFolder_GetFolder(subfolder, empty, &subfolder2);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder2, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine+1), "expected Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder2, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine+1), "expected Wine, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder2);

    hr = ITaskFolder_GetFolder(subfolder, Folder1_Folder2, &subfolder2);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    hr = ITaskFolder_get_Name(subfolder2, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder2, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Folder1_Folder2+1), "expected Wine\\Folder1\\Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder2);

    hr = ITaskFolder_GetFolder(subfolder, Folder1_Folder2+1, &subfolder2);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    hr = ITaskFolder_get_Name(subfolder2, &bstr);
    ok (hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Path(subfolder2, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Folder1_Folder2+1), "expected Wine\\Folder1\\Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    ITaskFolder_Release(subfolder2);

    ITaskFolder_Release(subfolder);

    hr = ITaskFolder_DeleteFolder(folder, Wine, 0);
    ok(hr == HRESULT_FROM_WIN32(ERROR_DIR_NOT_EMPTY), "expected ERROR_DIR_NOT_EMPTY, got %#lx\n", hr);

    hr = ITaskFolder_DeleteFolder(folder, Wine_Folder1_Folder2, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);
    hr = ITaskFolder_DeleteFolder(folder, Wine_Folder1+1, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);
    hr = ITaskFolder_DeleteFolder(folder, Wine+1, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);

    hr = ITaskFolder_DeleteFolder(folder, Wine, 0);
    ok(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == S_OK /* win7 */, "expected ERROR_FILE_NOT_FOUND, got %#lx\n", hr);

    hr = ITaskFolder_DeleteFolder(folder, NULL, 0);
    ok(hr == E_ACCESSDENIED || hr == E_INVALIDARG /* Vista */, "expected E_ACCESSDENIED, got %#lx\n", hr);

    hr = ITaskFolder_DeleteFolder(folder, empty, 0);
    ok(hr == E_ACCESSDENIED || hr == E_INVALIDARG /* Vista */, "expected E_ACCESSDENIED, got %#lx\n", hr);

    hr = ITaskFolder_DeleteFolder(folder, slash, 0);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "expected ERROR_INVALID_NAME, got %#lx\n", hr);

    ITaskFolder_Release(folder);
    ITaskService_Release(service);
}

static void set_var(int vt, VARIANT *var, LONG val)
{
    V_VT(var) = vt;

    switch(vt)
    {
    case VT_I1:
    case VT_UI1:
        V_UI1(var) = (BYTE)val;
        break;

    case VT_I2:
    case VT_UI2:
        V_UI2(var) = (USHORT)val;
        break;

    case VT_I4:
    case VT_UI4:
        V_UI4(var) = val;
        break;

    case VT_I8:
    case VT_UI8:
        V_UI8(var) = val;
        break;

    case VT_INT:
    case VT_UINT:
        V_UINT(var) = val;
        break;

    default:
        assert(0);
        break;
    }
}

static void test_FolderCollection(void)
{
    static WCHAR Wine[] = L"\\Wine";
    static WCHAR Wine_Folder1[] = L"\\Wine\\Folder1";
    static WCHAR Wine_Folder2[] = L"\\Wine\\Folder2";
    static WCHAR Wine_Folder3[] = L"\\Wine\\Folder3";
    HRESULT hr;
    BSTR bstr;
    VARIANT v_null, var[3];
    ITaskService *service;
    ITaskFolder *root, *folder, *subfolder;
    ITaskFolderCollection *folders;
    IUnknown *unknown;
    IEnumVARIANT *enumvar;
    ULONG count, i;
    BOOL is_first;
    VARIANT idx;
    static const int vt[] = { VT_I1, VT_I2, VT_I4, VT_I8, VT_UI1, VT_UI2, VT_UI4, VT_UI8, VT_INT, VT_UINT };

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    V_VT(&v_null) = VT_NULL;

    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    hr = ITaskService_GetFolder(service, NULL, &root);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    /* Just in case something was left from previous runs */
    ITaskFolder_DeleteFolder(root, Wine_Folder1, 0);
    ITaskFolder_DeleteFolder(root, Wine_Folder2, 0);
    ITaskFolder_DeleteFolder(root, Wine_Folder3, 0);
    ITaskFolder_DeleteFolder(root, Wine, 0);

    hr = ITaskFolder_CreateFolder(root, Wine_Folder1, v_null, &subfolder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);
    ITaskFolder_Release(subfolder);

    hr = ITaskFolder_CreateFolder(root, Wine_Folder2, v_null, &subfolder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);
    ITaskFolder_Release(subfolder);

    hr = ITaskFolder_GetFolder(root, Wine, &folder);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    hr = ITaskFolder_GetFolders(folder, 0, NULL);
    ok (hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskFolder_GetFolders(folder, 0, &folders);
    ok(hr == S_OK, "GetFolders error %#lx\n", hr);

    ITaskFolder_Release(folder);

    hr = ITaskFolderCollection_get_Count(folders, NULL);
    ok (hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    count = 0;
    hr = ITaskFolderCollection_get_Count(folders, (LONG *)&count);
    ok(hr == S_OK, "get_Count error %#lx\n", hr);
    ok(count == 2, "expected 2, got %ld\n", count);

    hr = ITaskFolder_CreateFolder(root, Wine_Folder3, v_null, &subfolder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);
    ITaskFolder_Release(subfolder);

    count = 0;
    hr = ITaskFolderCollection_get_Count(folders, (LONG *)&count);
    ok(hr == S_OK, "get_Count error %#lx\n", hr);
    ok(count == 2, "expected 2, got %ld\n", count);

    set_var(VT_INT, &idx, 0);
    hr = ITaskFolderCollection_get_Item(folders, idx, NULL);
    ok (hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    for (i = 0; i < ARRAY_SIZE(vt); i++)
    {
        set_var(vt[i], &idx, 1);
        hr = ITaskFolderCollection_get_Item(folders, idx, &subfolder);
        ok(hr == S_OK, "get_Item(vt = %d) error %#lx\n", vt[i], hr);
        ITaskFolder_Release(subfolder);
    }

    for (i = 0; i <= count; i++)
    {
        V_VT(&idx) = VT_I4;
        V_UI4(&idx) = i;
        hr = ITaskFolderCollection_get_Item(folders, idx, &subfolder);
        if (i == 0)
        {
            ok (hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);
            continue;
        }
        ok(hr == S_OK, "get_Item error %#lx\n", hr);

        hr = ITaskFolder_get_Path(subfolder, &bstr);
        ok(hr == S_OK, "get_Path error %#lx\n", hr);
        is_first = !lstrcmpW(bstr, Wine_Folder1);
        if (is_first)
            ok(!lstrcmpW(bstr, Wine_Folder1), "expected \\Wine\\Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, Wine_Folder2), "expected \\Wine\\Folder2, got %s\n", wine_dbgstr_w(bstr));
        SysFreeString(bstr);

        hr = ITaskFolder_get_Name(subfolder, &bstr);
        ok(hr == S_OK, "get_Name error %#lx\n", hr);
        if (is_first)
            ok(!lstrcmpW(bstr, L"Folder1"), "expected Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));

        ITaskFolder_Release(subfolder);

        V_VT(&idx) = VT_BSTR;
        V_BSTR(&idx) = bstr;
        hr = ITaskFolderCollection_get_Item(folders, idx, &subfolder);
        ok(hr == S_OK, "get_Item error %#lx\n", hr);
        SysFreeString(bstr);

        hr = ITaskFolder_get_Path(subfolder, &bstr);
        ok(hr == S_OK, "get_Path error %#lx\n", hr);
        if (is_first)
            ok(!lstrcmpW(bstr, Wine_Folder1), "expected \\Wine\\Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, Wine_Folder2), "expected \\Wine\\Folder2, got %s\n", wine_dbgstr_w(bstr));
        SysFreeString(bstr);

        hr = ITaskFolder_get_Name(subfolder, &bstr);
        ok(hr == S_OK, "get_Name error %#lx\n", hr);
        if (is_first)
            ok(!lstrcmpW(bstr, L"Folder1"), "expected Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
        SysFreeString(bstr);

        ITaskFolder_Release(subfolder);
    }

    V_VT(&idx) = VT_I4;
    V_UI4(&idx) = 3;
    hr = ITaskFolderCollection_get_Item(folders, idx, &subfolder);
    ok (hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    hr = ITaskFolderCollection_QueryInterface(folders, &IID_IEnumVARIANT, (void **)&enumvar);
    ok(hr == E_NOINTERFACE, "expected E_NOINTERFACE, got %#lx\n", hr);
    hr = ITaskFolderCollection_QueryInterface(folders, &IID_IEnumUnknown, (void **)&enumvar);
    ok(hr == E_NOINTERFACE, "expected E_NOINTERFACE, got %#lx\n", hr);

    hr = ITaskFolderCollection_get__NewEnum(folders, NULL);
    ok (hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskFolderCollection_get__NewEnum(folders, &unknown);
    ok(hr == S_OK, "get__NewEnum error %#lx\n", hr);
    hr = IUnknown_QueryInterface(unknown, &IID_IEnumUnknown, (void **)&enumvar);
    ok(hr == E_NOINTERFACE, "expected E_NOINTERFACE, got %#lx\n", hr);
    hr = IUnknown_QueryInterface(unknown, &IID_IEnumVARIANT, (void **)&enumvar);
    ok(hr == S_OK, "QueryInterface error %#lx\n", hr);
    IEnumVARIANT_Release(enumvar);

    hr = IUnknown_QueryInterface(unknown, &IID_IUnknown, (void **)&enumvar);
    ok(hr == S_OK, "QueryInterface error %#lx\n", hr);
    IUnknown_Release(unknown);

    hr = IEnumVARIANT_Skip(enumvar, 0);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    hr = IEnumVARIANT_Skip(enumvar, 2);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    hr = IEnumVARIANT_Skip(enumvar, 1);
    ok(hr == S_FALSE, "expected S_FALSE, got %#lx\n", hr);

    hr = IEnumVARIANT_Reset(enumvar);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    count = -1;
    hr = IEnumVARIANT_Next(enumvar, 1, NULL, &count);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    memset(var, 0, sizeof(var));
    count = -1;
    hr = IEnumVARIANT_Next(enumvar, 1, var, &count);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(count == 1, "expected 1, got %ld\n", count);
    hr = ITaskFolder_get_Path((ITaskFolder *)V_DISPATCH(&var[0]), &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    is_first = !lstrcmpW(bstr, Wine_Folder1);
    if (is_first)
        ok(!lstrcmpW(bstr, Wine_Folder1), "expected \\Wine\\Folder1, got %s\n", wine_dbgstr_w(bstr));
    else
        ok(!lstrcmpW(bstr, Wine_Folder2), "expected \\Wine\\Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = ITaskFolder_get_Name((ITaskFolder *)V_DISPATCH(&var[0]), &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    if (is_first)
        ok(!lstrcmpW(bstr, L"Folder1"), "expected Folder1, got %s\n", wine_dbgstr_w(bstr));
    else
        ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    IDispatch_Release(V_DISPATCH(&var[0]));

    memset(var, 0, sizeof(var));
    count = -1;
    hr = IEnumVARIANT_Next(enumvar, 1, var, &count);
    ok(hr == S_FALSE, "expected S_FALSE, got %#lx\n", hr);
    ok(count == 0, "expected 0, got %ld\n", count);

    count = -1;
    hr = IEnumVARIANT_Next(enumvar, 1, NULL, &count);
    ok(hr == S_FALSE, "expected S_FALSE, got %#lx\n", hr);
    ok(count == 0, "expected 0, got %ld\n", count);

    hr = IEnumVARIANT_Reset(enumvar);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    memset(var, 0, sizeof(var));
    count = -1;
    hr = IEnumVARIANT_Next(enumvar, 3, var, &count);
    ok(hr == S_FALSE, "expected S_FALSE, got %#lx\n", hr);
    ok(count == 2, "expected 2, got %ld\n", count);
    ok(V_VT(&var[0]) == VT_DISPATCH, "expected VT_DISPATCH, got %d\n", V_VT(&var[0]));
    ok(V_VT(&var[1]) == VT_DISPATCH, "expected VT_DISPATCH, got %d\n", V_VT(&var[1]));
    IEnumVARIANT_Release(enumvar);

    for (i = 0; i < count; i++)
    {
        hr = IDispatch_QueryInterface(V_DISPATCH(&var[i]), &IID_ITaskFolder, (void **)&subfolder);
        ok(hr == S_OK, "QueryInterface error %#lx\n", hr);

        hr = ITaskFolder_get_Path(subfolder, &bstr);
        ok(hr == S_OK, "get_Path error %#lx\n", hr);
        is_first = !lstrcmpW(bstr, Wine_Folder1);
        if (is_first)
            ok(!lstrcmpW(bstr, Wine_Folder1), "expected \\Wine\\Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, Wine_Folder2), "expected \\Wine\\Folder2, got %s\n", wine_dbgstr_w(bstr));
        SysFreeString(bstr);

        hr = ITaskFolder_get_Name(subfolder, &bstr);
        ok(hr == S_OK, "get_Name error %#lx\n", hr);
        if (is_first)
            ok(!lstrcmpW(bstr, L"Folder1"), "expected Folder1, got %s\n", wine_dbgstr_w(bstr));
        else
            ok(!lstrcmpW(bstr, L"Folder2"), "expected Folder2, got %s\n", wine_dbgstr_w(bstr));
        SysFreeString(bstr);

        ITaskFolder_Release(subfolder);
    }

    IDispatch_Release(V_DISPATCH(&var[0]));
    IDispatch_Release(V_DISPATCH(&var[1]));

    ITaskFolderCollection_Release(folders);

    hr = ITaskFolder_DeleteFolder(root, Wine_Folder1, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);
    hr = ITaskFolder_DeleteFolder(root, Wine_Folder2, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);
    hr = ITaskFolder_DeleteFolder(root, Wine_Folder3, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);
    hr = ITaskFolder_DeleteFolder(root, Wine, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);

    ITaskFolder_Release(root);
    ITaskService_Release(service);
}

static void test_GetTask(void)
{
    static WCHAR Wine[] = L"\\Wine";
    static WCHAR Wine_Task1[] = L"\\Wine\\Task1";
    static WCHAR Wine_Task2[] = L"\\Wine\\Task2";
    static WCHAR Task1[] = L"Task1";
    static WCHAR Task2[] = L"Task2";
    static WCHAR xml1[] =
        L"<?xml version=\"1.0\"?>\n"
        "<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo>\n"
        "    <Description>\"Task1\"</Description>\n"
        "  </RegistrationInfo>\n"
        "  <Settings>\n"
        "    <Enabled>false</Enabled>\n"
        "    <Hidden>false</Hidden>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</Task>\n";
    static WCHAR xml2[] =
        L"<?xml version=\"1.0\"?>\n"
        "<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo>\n"
        "    <Description>\"Task2\"</Description>\n"
        "  </RegistrationInfo>\n"
        "  <Settings>\n"
        "    <Enabled>true</Enabled>\n"
        "    <Hidden>true</Hidden>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task2.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</Task>\n";
    static const struct
    {
        DWORD flags, hr;
    } create_new_task[] =
    {
        { 0, S_OK },
        { TASK_CREATE, S_OK },
        { TASK_UPDATE, __HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
        { TASK_CREATE | TASK_UPDATE, S_OK }
    };
    static const struct
    {
        DWORD flags, hr;
    } open_existing_task[] =
    {
        { 0, __HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) },
        { TASK_CREATE, __HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) },
        { TASK_UPDATE, S_OK },
        { TASK_CREATE | TASK_UPDATE, S_OK }
    };
    HRESULT hr;
    BSTR bstr;
    TASK_STATE state;
    VARIANT_BOOL vbool;
    VARIANT v_null;
    ITaskService *service;
    ITaskFolder *root, *folder;
    IRegisteredTask *task1, *task2;
    DATE date;
    IID iid;
    int i;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    V_VT(&v_null) = VT_NULL;

    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    hr = ITaskService_GetFolder(service, NULL, &root);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);

    /* Just in case something was left from previous runs */
    ITaskFolder_DeleteTask(root, Wine_Task1, 0);
    ITaskFolder_DeleteTask(root, Wine_Task2, 0);
    ITaskFolder_DeleteFolder(root, Wine, 0);

    hr = ITaskFolder_GetTask(root, Wine_Task1, &task1);
    ok(hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) /* win7 */,
       "expected ERROR_PATH_NOT_FOUND, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine, xml1, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    /* Without elevated privileges this fails on Windows 7 */
    hr = ITaskFolder_DeleteTask(root, Wine, 0);
    ok(hr == S_OK, "DeleteTask error %#lx\n", hr);

    hr = ITaskFolder_CreateFolder(root, Wine, v_null, &folder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine, xml1, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) || broken(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) /* Vista */, "expected ERROR_ACCESS_DENIED, got %#lx\n", hr);

    /* Delete the folder and recreate it to prevent a crash on w1064v1507 */
    hr = ITaskFolder_DeleteFolder(root, Wine, 0);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || broken(hr == S_OK) /* w1064v1507 */,
       "expected ERROR_FILE_NOT_FOUND, got %#lx\n", hr);
    ITaskFolder_Release(folder);

    hr = ITaskFolder_CreateFolder(root, Wine, v_null, &folder);
    ok(hr == S_OK, "CreateFolder error %#lx\n", hr);

    hr = ITaskFolder_GetTask(root, Wine, &task1);
    ok(hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) /* win7 */,
       "expected ERROR_PATH_NOT_FOUND, got %#lx\n", hr);

    for (i = 0; i < ARRAY_SIZE(create_new_task); i++)
    {
        winetest_push_context("%d", i);
        hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, create_new_task[i].flags, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
        ok(hr == create_new_task[i].hr, "expected %#lx, got %#lx\n", create_new_task[i].hr, hr);
        if (hr == S_OK)
        {
            hr = ITaskFolder_DeleteTask(root, Wine_Task1, 0);
            ok(hr == S_OK, "DeleteTask error %#lx\n", hr);
            IRegisteredTask_Release(task1);
        }
        winetest_pop_context();
    }

    hr = ITaskFolder_RegisterTask(root, Wine_Task1, NULL, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    ok(hr == HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER), "expected RPC_X_NULL_REF_POINTER, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine, xml1, TASK_VALIDATE_ONLY, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, 0, v_null, v_null, TASK_LOGON_NONE, v_null, NULL);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, TASK_CREATE_OR_UPDATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    for (i = 0; i < ARRAY_SIZE(open_existing_task); i++)
    {
        hr = ITaskFolder_RegisterTask(root, Wine_Task1, xml1, open_existing_task[i].flags, v_null, v_null, TASK_LOGON_NONE, v_null, &task2);
        ok(hr == open_existing_task[i].hr, "%d: expected %#lx, got %#lx\n", i, open_existing_task[i].hr, hr);
        if (hr == S_OK)
            IRegisteredTask_Release(task2);
    }

    hr = IRegisteredTask_get_Name(task1, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = IRegisteredTask_get_Name(task1, &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Task1), "expected Task1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_Path(task1, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Task1), "expected \\Wine\\Task1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_State(task1, &state);
    ok(hr == S_OK, "get_State error %#lx\n", hr);
    ok(state == TASK_STATE_DISABLED, "expected TASK_STATE_DISABLED, got %d\n", state);
    hr = IRegisteredTask_get_Enabled(task1, &vbool);
    ok(hr == S_OK, "get_Enabled error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "expected VARIANT_FALSE, got %d\n", vbool);

    hr = IRegisteredTask_get_LastRunTime(task1, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);

    IRegisteredTask_Release(task1);

    hr = ITaskFolder_RegisterTask(folder, Task1, xml1, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task2);
    ok(hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "expected ERROR_ALREADY_EXISTS, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(folder, Task2, xml2, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task2);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    hr = IRegisteredTask_get_Name(task2, &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Task2), "expected Task2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_Path(task2, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Task2), "expected \\Wine\\Task2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_State(task2, &state);
    ok(hr == S_OK, "get_State error %#lx\n", hr);
    ok(state == TASK_STATE_READY, "expected TASK_STATE_READY, got %d\n", state);
    hr = IRegisteredTask_get_Enabled(task2, &vbool);
    ok(hr == S_OK, "get_Enabled error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "expected VARIANT_TRUE, got %d\n", vbool);

    hr = IRegisteredTask_get_LastRunTime(task2, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);

    IRegisteredTask_Release(task2);

    hr = ITaskFolder_GetTask(root, NULL, &task1);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    hr = ITaskFolder_GetTask(root, Wine_Task1, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = ITaskFolder_GetTask(root, Wine_Task1, &task1);
    ok(hr == S_OK, "GetTask error %#lx\n", hr);

    hr = IRegisteredTask_get_Name(task1, &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Task1), "expected Task1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_Path(task1, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Task1), "expected \\Wine\\Task1, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_State(task1, &state);
    ok(hr == S_OK, "get_State error %#lx\n", hr);
    ok(state == TASK_STATE_DISABLED, "expected TASK_STATE_DISABLED, got %d\n", state);
    hr = IRegisteredTask_get_Enabled(task1, &vbool);
    ok(hr == S_OK, "get_Enabled error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "expected VARIANT_FALSE, got %d\n", vbool);

    hr = IRegisteredTask_get_LastRunTime(task1, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);

    hr = IRegisteredTask_put_Enabled(task1, VARIANT_TRUE);
    ok(hr == S_OK, "put_Enabled error %#lx\n", hr);
    hr = IRegisteredTask_get_State(task1, &state);
    ok(hr == S_OK, "get_State error %#lx\n", hr);
    todo_wine
    ok(state == TASK_STATE_READY, "expected TASK_STATE_READY, got %d\n", state);
    hr = IRegisteredTask_get_Enabled(task1, &vbool);
    ok(hr == S_OK, "get_Enabled error %#lx\n", hr);
    todo_wine
    ok(vbool == VARIANT_TRUE, "expected VARIANT_TRUE, got %d\n", vbool);

    hr = IRegisteredTask_get_LastRunTime(task1, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);

    IRegisteredTask_Release(task1);

    hr = ITaskFolder_GetTask(folder, Task2, &task2);
    ok(hr == S_OK, "GetTask error %#lx\n", hr);

    hr = IRegisteredTask_get_Name(task2, &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Task2), "expected Task2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_Path(task2, &bstr);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(!lstrcmpW(bstr, Wine_Task2), "expected \\Wine\\Task2, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegisteredTask_get_State(task2, &state);
    ok(hr == S_OK, "get_State error %#lx\n", hr);
    ok(state == TASK_STATE_READY, "expected TASK_STATE_READY, got %d\n", state);
    hr = IRegisteredTask_get_Enabled(task2, &vbool);
    ok(hr == S_OK, "get_Enabled error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "expected VARIANT_TRUE, got %d\n", vbool);

    hr = IRegisteredTask_get_LastRunTime(task2, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);

    hr = IRegisteredTask_get_State(task2, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);
    hr = IRegisteredTask_get_Enabled(task2, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    IRegisteredTask_Release(task2);

    hr = ITaskFolder_DeleteTask(folder, NULL, 0);
    todo_wine
    ok(hr == HRESULT_FROM_WIN32(ERROR_DIR_NOT_EMPTY), "expected ERROR_DIR_NOT_EMPTY, got %#lx\n", hr);

    hr = ITaskFolder_DeleteTask(root, Wine_Task1, 0);
    ok(hr == S_OK, "DeleteTask error %#lx\n", hr);
    hr = ITaskFolder_DeleteTask(folder, Task2, 0);
    ok(hr == S_OK, "DeleteTask error %#lx\n", hr);

    hr = ITaskFolder_DeleteTask(folder, Task2, 0);
    ok(hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == S_OK /* win7 */, "expected ERROR_FILE_NOT_FOUND, got %#lx\n", hr);

    hr = ITaskFolder_RegisterTask(root, NULL, xml2, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
    if(hr == E_ACCESSDENIED)
    {
        skip("Access denied\n");
        goto no_access;
    }
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);

    hr = IRegisteredTask_get_Name(task1, &bstr);
    ok(hr == S_OK, "get_Name error %#lx\n", hr);
    hr = IIDFromString(bstr, &iid);
    ok(hr == S_OK, "IIDFromString error %#lx\n", hr);

    IRegisteredTask_Release(task1);

    hr = ITaskFolder_DeleteTask(root, bstr, 0);
    ok(hr == S_OK, "DeleteTask error %#lx\n", hr);
    SysFreeString(bstr);

    hr = ITaskFolder_RegisterTask(folder, NULL, xml2, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

no_access:
    ITaskFolder_Release(folder);

    hr = ITaskFolder_DeleteFolder(root, Wine, 0);
    ok(hr == S_OK, "DeleteFolder error %#lx\n", hr);

    ITaskFolder_Release(root);
    ITaskService_Release(service);
}

struct settings
{
    WCHAR restart_interval[20];
    WCHAR execution_time_limit[20];
    WCHAR delete_expired_task_after[20];
    int restart_count;
    int priority;
    TASK_INSTANCES_POLICY policy;
    TASK_COMPATIBILITY compatibility;
    VARIANT_BOOL allow_on_demand_start;
    VARIANT_BOOL stop_if_going_on_batteries;
    VARIANT_BOOL disallow_start_if_on_batteries;
    VARIANT_BOOL allow_hard_terminate;
    VARIANT_BOOL start_when_available;
    VARIANT_BOOL run_only_if_network_available;
    VARIANT_BOOL enabled;
    VARIANT_BOOL hidden;
    VARIANT_BOOL run_only_if_idle;
    VARIANT_BOOL wake_to_run;
};

/* test the version 1 compatibility settings */
static void test_settings_v1(ITaskDefinition *taskdef, struct settings *test, struct settings *def)
{
    HRESULT hr;
    ITaskSettings *set;
    int vint;
    VARIANT_BOOL vbool;
    BSTR bstr;
    TASK_INSTANCES_POLICY policy;
    TASK_COMPATIBILITY compat;

    hr = ITaskDefinition_get_Settings(taskdef, &set);
    ok(hr == S_OK, "get_Settings error %#lx\n", hr);

    hr = ITaskSettings_get_AllowDemandStart(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == def->allow_on_demand_start, "expected %d, got %d\n", def->allow_on_demand_start, vbool);

    hr = ITaskSettings_get_RestartInterval(set, &bstr);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (!def->restart_interval[0])
        ok(bstr == NULL, "expected NULL, got %s\n", wine_dbgstr_w(bstr));
    else
    {
        ok(!lstrcmpW(bstr, def->restart_interval), "expected %s, got %s\n", wine_dbgstr_w(def->restart_interval), wine_dbgstr_w(bstr));
        SysFreeString(bstr);
    }

    hr = ITaskSettings_get_RestartCount(set, &vint);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vint == def->restart_count, "expected %d, got %d\n", def->restart_count, vint);

    hr = ITaskSettings_get_MultipleInstances(set, &policy);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(policy == def->policy, "expected %d, got %d\n", def->policy, policy);

    hr = ITaskSettings_get_StopIfGoingOnBatteries(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->stop_if_going_on_batteries, "expected %d, got %d\n", test->stop_if_going_on_batteries, vbool);

    hr = ITaskSettings_get_DisallowStartIfOnBatteries(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->disallow_start_if_on_batteries, "expected %d, got %d\n", test->disallow_start_if_on_batteries, vbool);

    hr = ITaskSettings_get_AllowHardTerminate(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == def->allow_hard_terminate, "expected %d, got %d\n", def->allow_hard_terminate, vbool);

    hr = ITaskSettings_get_StartWhenAvailable(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == def->start_when_available, "expected %d, got %d\n", def->start_when_available, vbool);

    hr = ITaskSettings_get_RunOnlyIfNetworkAvailable(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == def->run_only_if_network_available, "expected %d, got %d\n", def->run_only_if_network_available, vbool);

    hr = ITaskSettings_get_ExecutionTimeLimit(set, &bstr);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (!test->execution_time_limit[0])
        ok(bstr == NULL, "expected NULL, got %s\n", wine_dbgstr_w(bstr));
    else
    {
        ok(!lstrcmpW(bstr, test->execution_time_limit), "expected %s, got %s\n", wine_dbgstr_w(test->execution_time_limit), wine_dbgstr_w(bstr));
        SysFreeString(bstr);
    }

    hr = ITaskSettings_get_Enabled(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->enabled, "expected %d, got %d\n", test->enabled, vbool);

    hr = ITaskSettings_get_DeleteExpiredTaskAfter(set, &bstr);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (!test->delete_expired_task_after[0])
        ok(bstr == NULL, "expected NULL, got %s\n", wine_dbgstr_w(bstr));
    else
    {
        ok(!lstrcmpW(bstr, test->delete_expired_task_after), "expected %s, got %s\n", wine_dbgstr_w(test->delete_expired_task_after), wine_dbgstr_w(bstr));
        SysFreeString(bstr);
    }

    hr = ITaskSettings_get_Priority(set, &vint);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vint == test->priority, "expected %d, got %d\n", test->priority, vint);

    hr = ITaskSettings_get_Compatibility(set, &compat);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(compat == test->compatibility, "expected %d, got %d\n", test->compatibility, compat);

    hr = ITaskSettings_get_Hidden(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->hidden, "expected %d, got %d\n", test->hidden, vbool);

    hr = ITaskSettings_get_RunOnlyIfIdle(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->run_only_if_idle, "expected %d, got %d\n", test->run_only_if_idle, vbool);

    hr = ITaskSettings_get_WakeToRun(set, &vbool);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(vbool == test->wake_to_run, "expected %d, got %d\n", test->wake_to_run, vbool);

    /* FIXME: test IIdleSettings and INetworkSettings */

    ITaskSettings_Release(set);
}

static void change_settings(ITaskDefinition *taskdef, struct settings *test)
{
    HRESULT hr;
    ITaskSettings *set;
    ITriggerCollection *triggers;
    IPrincipal *principal;
    IActionCollection *actions;

    hr = ITaskDefinition_get_Settings(taskdef, &set);
    ok(hr == S_OK, "get_Settings error %#lx\n", hr);

    if (!test->restart_interval[0])
        hr = ITaskSettings_put_RestartInterval(set, NULL);
    else
        hr = ITaskSettings_put_RestartInterval(set, test->restart_interval);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_RestartCount(set, test->restart_count);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_MultipleInstances(set, test->policy);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_StopIfGoingOnBatteries(set, test->stop_if_going_on_batteries);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_DisallowStartIfOnBatteries(set, test->disallow_start_if_on_batteries);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_AllowHardTerminate(set, test->allow_hard_terminate);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_StartWhenAvailable(set, test->start_when_available);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_RunOnlyIfNetworkAvailable(set, test->run_only_if_network_available);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    if (!test->execution_time_limit[0])
        hr = ITaskSettings_put_ExecutionTimeLimit(set, NULL);
    else
        hr = ITaskSettings_put_ExecutionTimeLimit(set, test->execution_time_limit);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_Enabled(set, test->enabled);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    if (!test->delete_expired_task_after[0])
        hr = ITaskSettings_put_DeleteExpiredTaskAfter(set, NULL);
    else
        hr = ITaskSettings_put_DeleteExpiredTaskAfter(set, test->delete_expired_task_after);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_Priority(set, test->priority);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_Compatibility(set, test->compatibility);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_Hidden(set, test->hidden);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_RunOnlyIfIdle(set, test->run_only_if_idle);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_WakeToRun(set, test->wake_to_run);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    hr = ITaskSettings_put_AllowDemandStart(set, test->allow_on_demand_start);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);

    triggers = NULL;
    hr = ITaskDefinition_get_Triggers(taskdef, &triggers);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(triggers != NULL, "triggers not set\n");

    hr = ITaskDefinition_put_Triggers(taskdef, triggers);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (triggers) ITriggerCollection_Release(triggers);

    principal = NULL;
    hr = ITaskDefinition_get_Principal(taskdef, &principal);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(principal != NULL, "principal not set\n");

    hr = ITaskDefinition_put_Principal(taskdef, principal);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (principal) IPrincipal_Release(principal);

    actions = NULL;
    hr = ITaskDefinition_get_Actions(taskdef, &actions);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(actions != NULL, "actions not set\n");

    hr = ITaskDefinition_put_Actions(taskdef, actions);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    if (actions) IActionCollection_Release(actions);

    /* FIXME: set IIdleSettings and INetworkSettings */

    ITaskSettings_Release(set);
}

static void test_daily_trigger(ITrigger *trigger)
{
    static const struct
    {
        const WCHAR *str;
        const WCHAR *end;
        HRESULT      hr;
    }
    start_test[] =
    {
        {L"2004-01-01T00:00:00", L"2004-01-02T00:00:00", S_OK},
        {L"2004-01-01T00:00:00Z", L"2004-01-02T00:00:00Z", S_OK},
        {L"2004-01-01T00:00:00+01:00", L"2004-01-02T00:00:00+01:00", S_OK},
        {L"2004.01.01T00.00.00", L"2004.01.02T00.00.00", S_OK},
        {L"9999-99-99T99:99:99", L"9999-99-99T99:99:99", S_OK},
        {L"invalid", L"invalid", S_OK},
    };
    IDailyTrigger *daily_trigger;
    BSTR start_boundary, end_boundary;
    VARIANT_BOOL enabled;
    short interval;
    HRESULT hr;
    ULONG i;

    hr = ITrigger_QueryInterface(trigger, &IID_IDailyTrigger, (void**)&daily_trigger);
    ok(hr == S_OK, "Could not get IDailyTrigger iface: %08lx\n", hr);

    interval = -1;
    hr = IDailyTrigger_get_DaysInterval(daily_trigger, &interval);
    ok(hr == S_OK, "get_DaysInterval failed: %08lx\n", hr);
    ok(interval == 1, "interval = %d\n", interval);

    hr = IDailyTrigger_put_DaysInterval(daily_trigger, -2);
    ok(hr == E_INVALIDARG, "put_DaysInterval failed: %08lx\n", hr);
    hr = IDailyTrigger_put_DaysInterval(daily_trigger, 0);
    ok(hr == E_INVALIDARG, "put_DaysInterval failed: %08lx\n", hr);

    interval = -1;
    hr = IDailyTrigger_get_DaysInterval(daily_trigger, &interval);
    ok(hr == S_OK, "get_DaysInterval failed: %08lx\n", hr);
    ok(interval == 1, "interval = %d\n", interval);

    hr = IDailyTrigger_put_DaysInterval(daily_trigger, 2);
    ok(hr == S_OK, "put_DaysInterval failed: %08lx\n", hr);

    interval = -1;
    hr = IDailyTrigger_get_DaysInterval(daily_trigger, &interval);
    ok(hr == S_OK, "get_DaysInterval failed: %08lx\n", hr);
    ok(interval == 2, "interval = %d\n", interval);

    hr = IDailyTrigger_get_StartBoundary(daily_trigger, NULL);
    ok(hr == E_POINTER, "get_StartBoundary failed: %08lx\n", hr);

    hr = IDailyTrigger_get_EndBoundary(daily_trigger, NULL);
    ok(hr == E_POINTER, "get_EndBoundary failed: %08lx\n", hr);

    start_boundary = (BSTR)0xdeadbeef;
    hr = IDailyTrigger_get_StartBoundary(daily_trigger, &start_boundary);
    ok(hr == S_OK, "get_StartBoundary failed: %08lx\n", hr);
    ok(start_boundary == NULL, "start_boundary not set\n");

    end_boundary = (BSTR)0xdeadbeef;
    hr = IDailyTrigger_get_EndBoundary(daily_trigger, &end_boundary);
    ok(hr == S_OK, "get_EndBoundary failed: %08lx\n", hr);
    ok(end_boundary == NULL, "end_boundary not set\n");

    for (i = 0; i < ARRAY_SIZE(start_test); i++)
    {
        winetest_push_context("%lu", i);
        start_boundary = SysAllocString(start_test[i].str);
        hr = IDailyTrigger_put_StartBoundary(daily_trigger, start_boundary);
        ok(hr == start_test[i].hr, "got %08lx expected %08lx\n", hr, start_test[i].hr);
        SysFreeString(start_boundary);
        if (hr == S_OK)
        {
            start_boundary = NULL;
            hr = IDailyTrigger_get_StartBoundary(daily_trigger, &start_boundary);
            ok(hr == S_OK, "got %08lx\n", hr);
            ok(start_boundary != NULL, "start_boundary not set\n");
            ok(!lstrcmpW(start_boundary, start_test[i].str), "got %s\n", wine_dbgstr_w(start_boundary));
            SysFreeString(start_boundary);
        }

        end_boundary = SysAllocString(start_test[i].end);
        hr = IDailyTrigger_put_EndBoundary(daily_trigger, end_boundary);
        ok(hr == start_test[i].hr, "got %08lx expected %08lx\n", hr, start_test[i].hr);
        SysFreeString(end_boundary);
        if (hr == S_OK)
        {
            end_boundary = NULL;
            hr = IDailyTrigger_get_EndBoundary(daily_trigger, &end_boundary);
            ok(hr == S_OK, "got %08lx\n", hr);
            ok(end_boundary != NULL, "end_boundary not set\n");
            ok(!lstrcmpW(end_boundary, start_test[i].end), "got %s\n", wine_dbgstr_w(end_boundary));
            SysFreeString(end_boundary);
        }
        winetest_pop_context();
    }

    hr = IDailyTrigger_put_StartBoundary(daily_trigger, NULL);
    ok(hr == S_OK, "put_StartBoundary failed: %08lx\n", hr);

    hr = IDailyTrigger_put_EndBoundary(daily_trigger, NULL);
    ok(hr == S_OK, "put_EndBoundary failed: %08lx\n", hr);

    hr = IDailyTrigger_get_Enabled(daily_trigger, NULL);
    ok(hr == E_POINTER, "get_Enabled failed: %08lx\n", hr);

    enabled = VARIANT_FALSE;
    hr = IDailyTrigger_get_Enabled(daily_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_TRUE, "got %d\n", enabled);

    hr = IDailyTrigger_put_Enabled(daily_trigger, VARIANT_FALSE);
    ok(hr == S_OK, "put_Enabled failed: %08lx\n", hr);

    enabled = VARIANT_TRUE;
    hr = IDailyTrigger_get_Enabled(daily_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_FALSE, "got %d\n", enabled);

    IDailyTrigger_Release(daily_trigger);
}

static void test_registration_trigger(ITrigger *trigger)
{
    IRegistrationTrigger *reg_trigger;
    VARIANT_BOOL enabled;
    HRESULT hr;

    hr = ITrigger_QueryInterface(trigger, &IID_IRegistrationTrigger, (void**)&reg_trigger);
    ok(hr == S_OK, "Could not get IRegistrationTrigger iface: %08lx\n", hr);

    enabled = VARIANT_FALSE;
    hr = IRegistrationTrigger_get_Enabled(reg_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_TRUE, "got %d\n", enabled);

    hr = IRegistrationTrigger_put_Enabled(reg_trigger, VARIANT_FALSE);
    ok(hr == S_OK, "put_Enabled failed: %08lx\n", hr);

    enabled = VARIANT_TRUE;
    hr = IRegistrationTrigger_get_Enabled(reg_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_FALSE, "got %d\n", enabled);

    IRegistrationTrigger_Release(reg_trigger);
}

static void test_logon_trigger(ITrigger *trigger)
{
    ILogonTrigger *log_trigger;
    HRESULT hr;
    TASK_TRIGGER_TYPE2 type;
    BSTR id, exc_time_limit, start_boundary, end_boundary, delay, user_id;
    VARIANT_BOOL enabled;
    static WCHAR id_str[] = L"Trigger_id_test";
    static WCHAR exc_time_limit_str[] = L"Time_limit_test";
    static WCHAR start_boundary_str[] = L"2023-01-01T00:00:00";
    static WCHAR end_boundary_str[] = L"2026-01-01T01:00:00";
    static WCHAR delay_str[] = L"10H";
    static WCHAR user_id_str[] = L"User_id_test";

    hr = ITrigger_QueryInterface(trigger, &IID_ILogonTrigger, (void**)&log_trigger);
    ok(hr == S_OK, "Could not get IRegistrationTrigger iface: %08lx\n", hr);

    hr = ILogonTrigger_get_Type(log_trigger, &type);
    ok(hr == S_OK, "get_Type failed: %08lx\n", hr);
    ok(type == TASK_TRIGGER_LOGON, "got %u\n", type);

    hr = ILogonTrigger_get_Id(log_trigger, &id);
    ok(hr == S_OK, "get_Id failed: %08lx\n", hr);
    ok(id == NULL, "test ok!\n");

    hr = ILogonTrigger_put_Id(log_trigger, id_str);
    ok(hr == S_OK, "put_Id failed: %08lx\n", hr);
    hr = ILogonTrigger_get_Id(log_trigger, &id);
    ok(hr == S_OK, "get_Id failed: %08lx\n", hr);
    ok(!lstrcmpW(id, id_str), "got %s\n", wine_dbgstr_w(id));

    hr = ILogonTrigger_get_ExecutionTimeLimit(log_trigger, &exc_time_limit);
    ok(hr == S_OK, "get_ExecutionTimeLimit failed: %08lx\n", hr);
    ok(exc_time_limit == NULL, "test ok!\n");

    hr = ILogonTrigger_put_ExecutionTimeLimit(log_trigger, exc_time_limit_str);
    ok(hr == S_OK, "put_ExecutionTimeLimit failed: %08lx\n", hr);
    hr = ILogonTrigger_get_ExecutionTimeLimit(log_trigger, &exc_time_limit);
    ok(hr == S_OK, "get_ExecutionTimeLimit failed: %08lx\n", hr);
    ok(!lstrcmpW(exc_time_limit, exc_time_limit_str), "got %s\n", wine_dbgstr_w(exc_time_limit));

    hr = ILogonTrigger_get_StartBoundary(log_trigger, &start_boundary);
    ok(hr == S_OK, "get_StartBoundary failed: %08lx\n", hr);
    ok(start_boundary == NULL, "test ok!\n");

    hr = ILogonTrigger_put_StartBoundary(log_trigger, start_boundary_str);
    ok(hr == S_OK, "put_StartBoundary failed: %08lx\n", hr);
    hr = ILogonTrigger_get_StartBoundary(log_trigger, &start_boundary);
    ok(hr == S_OK, "get_StartBoundary failed: %08lx\n", hr);
    ok(!lstrcmpW(start_boundary, start_boundary_str), "got %s\n", wine_dbgstr_w(start_boundary));

    hr = ILogonTrigger_get_EndBoundary(log_trigger, &end_boundary);
    ok(hr == S_OK, "get_EndBoundary failed: %08lx\n", hr);
    ok(end_boundary == NULL, "test ok!\n");

    hr = ILogonTrigger_put_EndBoundary(log_trigger, end_boundary_str);
    ok(hr == S_OK, "put_EndBoundary failed: %08lx\n", hr);
    hr = ILogonTrigger_get_EndBoundary(log_trigger, &end_boundary);
    ok(hr == S_OK, "get_EndBoundary failed: %08lx\n", hr);
    ok(!lstrcmpW(end_boundary, end_boundary_str), "got %s\n", wine_dbgstr_w(end_boundary));

    enabled = VARIANT_FALSE;
    hr = ILogonTrigger_get_Enabled(log_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_TRUE, "got %d\n", enabled);

    hr = ILogonTrigger_put_Enabled(log_trigger, VARIANT_FALSE);
    ok(hr == S_OK, "put_Enabled failed: %08lx\n", hr);

    enabled = VARIANT_TRUE;
    hr = ILogonTrigger_get_Enabled(log_trigger, &enabled);
    ok(hr == S_OK, "get_Enabled failed: %08lx\n", hr);
    ok(enabled == VARIANT_FALSE, "got %d\n", enabled);

    hr = ILogonTrigger_get_Delay(log_trigger, &delay);
    ok(hr == S_OK, "get_Delay failed: %08lx\n", hr);
    ok(delay == NULL, "test ok!\n");

    hr = ILogonTrigger_put_Delay(log_trigger, delay_str);
    ok(hr == S_OK, "put_Delay failed: %08lx\n", hr);
    hr = ILogonTrigger_get_Delay(log_trigger, &delay);
    ok(hr == S_OK, "get_EndBoundary failed: %08lx\n", hr);
    ok(!lstrcmpW(delay, delay_str), "got %s\n", wine_dbgstr_w(delay));

    hr = ILogonTrigger_get_UserId(log_trigger, &user_id);
    ok(hr == S_OK, "get_UserId failed: %08lx\n", hr);
    ok(user_id == NULL, "test ok!\n");

    hr = ILogonTrigger_put_UserId(log_trigger, user_id_str);
    ok(hr == S_OK, "put_UserId failed: %08lx\n", hr);
    hr = ILogonTrigger_get_UserId(log_trigger, &user_id);
    ok(hr == S_OK, "get_UserId failed: %08lx\n", hr);
    ok(!lstrcmpW(user_id, user_id_str), "got %s\n", wine_dbgstr_w(user_id));

    ILogonTrigger_Release(log_trigger);
}

static void create_action(ITaskDefinition *taskdef)
{
    static WCHAR task1_exe[] = L"task1.exe";
    static WCHAR workdir[] = L"workdir";
    static WCHAR args[] = L"arguments";
    static WCHAR comment[] = L"comment";
    HRESULT hr;
    IActionCollection *actions;
    IAction *action;
    IExecAction *exec_action;
    TASK_ACTION_TYPE type;
    BSTR path, str;

    hr = ITaskDefinition_get_Actions(taskdef, NULL);
    ok(hr == E_POINTER, "got %#lx\n", hr);

    hr = ITaskDefinition_get_Actions(taskdef, &actions);
    ok(hr == S_OK, "get_Actions error %#lx\n", hr);

    hr = IActionCollection_Create(actions, TASK_ACTION_EXEC, &action);
    ok(hr == S_OK, "Create action error %#lx\n", hr);

    hr = IAction_QueryInterface(action, &IID_IExecAction, (void **)&exec_action);
    ok(hr == S_OK, "QueryInterface error %#lx\n", hr);

    type = 0xdeadbeef;
    hr = IExecAction_get_Type(exec_action, &type);
    ok(hr == S_OK, "get_Type error %#lx\n", hr);
    ok(type == TASK_ACTION_EXEC, "got %u\n", type );

    hr = IExecAction_get_Path(exec_action, NULL);
    ok(hr == E_POINTER, "got %#lx\n", hr);

    path = (BSTR)0xdeadbeef;
    hr = IExecAction_get_Path(exec_action, &path);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(path == NULL, "path not set\n");

    hr = IExecAction_put_Path(exec_action, NULL);
    ok(hr == S_OK, "put_Path error %#lx\n", hr);

    hr = IExecAction_put_Path(exec_action, task1_exe);
    ok(hr == S_OK, "put_Path error %#lx\n", hr);

    path = NULL;
    hr = IExecAction_get_Path(exec_action, &path);
    ok(hr == S_OK, "get_Path error %#lx\n", hr);
    ok(path != NULL, "path not set\n");
    ok(!lstrcmpW(path, task1_exe), "got %s\n", wine_dbgstr_w(path));
    SysFreeString(path);

    hr = IExecAction_get_WorkingDirectory(exec_action, NULL);
    ok(hr == E_POINTER, "got %#lx\n", hr);

    path = (BSTR)0xdeadbeef;
    hr = IExecAction_get_WorkingDirectory(exec_action, &path);
    ok(hr == S_OK, "get_WorkingDirectory error %#lx\n", hr);
    ok(path == NULL, "workdir not set\n");

    hr = IExecAction_put_WorkingDirectory(exec_action, NULL);
    ok(hr == S_OK, "put_WorkingDirectory error %#lx\n", hr);

    hr = IExecAction_put_WorkingDirectory(exec_action, workdir);
    ok(hr == S_OK, "put_WorkingDirectory error %#lx\n", hr);

    path = NULL;
    hr = IExecAction_get_WorkingDirectory(exec_action, &path);
    ok(hr == S_OK, "get_WorkingDirectory error %#lx\n", hr);
    ok(path != NULL, "workdir not set\n");
    ok(!lstrcmpW(path, workdir), "got %s\n", wine_dbgstr_w(path));
    SysFreeString(path);

    hr = IExecAction_get_Arguments(exec_action, NULL);
    ok(hr == E_POINTER, "got %#lx\n", hr);

    path = (BSTR)0xdeadbeef;
    hr = IExecAction_get_Arguments(exec_action, &path);
    ok(hr == S_OK, "get_Arguments error %#lx\n", hr);
    ok(path == NULL, "args not set\n");

    hr = IExecAction_put_Arguments(exec_action, NULL);
    ok(hr == S_OK, "put_Arguments error %#lx\n", hr);

    hr = IExecAction_put_Arguments(exec_action, args);
    ok(hr == S_OK, "put_Arguments error %#lx\n", hr);

    path = NULL;
    hr = IExecAction_get_Arguments(exec_action, &path);
    ok(hr == S_OK, "get_Arguments error %#lx\n", hr);
    ok(path != NULL, "args not set\n");
    ok(!lstrcmpW(path, args), "got %s\n", wine_dbgstr_w(path));
    SysFreeString(path);


    str = (BSTR)0xdeadbeef;
    hr = IExecAction_get_Id(exec_action, &str);
    ok(hr == S_OK, "get_Id error %#lx\n", hr);
    ok(str == NULL, "id should be NULL\n");

    hr = IExecAction_put_Id(exec_action, NULL);
    ok(hr == S_OK, "put_Id error %#lx\n", hr);

    hr = IExecAction_put_Id(exec_action, comment);
    ok(hr == S_OK, "put_Id error %#lx\n", hr);

    str = NULL;
    hr = IExecAction_get_Id(exec_action, &str);
    ok(hr == S_OK, "get_Id error %#lx\n", hr);
    ok(str != NULL, "should not be NULL\n");
    ok(!lstrcmpW(str, comment), "got %s\n", wine_dbgstr_w(str));
    SysFreeString(str);

    IExecAction_Release(exec_action);
    IAction_Release(action);
    IActionCollection_Release(actions);
}

static void test_TaskDefinition(void)
{
    static WCHAR xml0[] = L"";
    static WCHAR xml1[] =
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo>\n"
        "    <Description>\"Task1\"</Description>\n"
        "    <Author>author</Author>\n"
        "    <Version>1.0</Version>\n"
        "    <Date>2018-04-02T11:22:33</Date>\n"
        "    <Documentation>doc</Documentation>\n"
        "    <URI>uri</URI>\n"
        "    <Source>source</Source>\n"
        "  </RegistrationInfo>\n"
        "  <Settings>\n"
        "    <Enabled>false</Enabled>\n"
        "    <Hidden>false</Hidden>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "  <Data>MyTestData</Data>\n"
        "</Task>\n";
    static WCHAR xml2[] =
        L"<Task>\n"
        "  <RegistrationInfo>\n"
        "    <Description>\"Task1\"</Description>\n"
        "  </RegistrationInfo>\n"
        "  <Settings>\n"
        "    <Enabled>false</Enabled>\n"
        "    <Hidden>false</Hidden>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</Task>\n";
    static WCHAR xml3[] =
        L"<TASK>\n"
        "  <RegistrationInfo>\n"
        "    <Description>\"Task1\"</Description>\n"
        "  </RegistrationInfo>\n"
        "  <Settings>\n"
        "    <Enabled>false</Enabled>\n"
        "    <Hidden>false</Hidden>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</TASK>\n";
    static WCHAR xml4[] =
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo/>\n"
        "  <Settings/>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</Task>\n";
    static WCHAR xml5[] =
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo/>\n"
        "  <Settings/>\n"
        "  <Actions/>\n"
        "</Task>\n";
    static WCHAR xml6[] =
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo/>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "  <Settings>\n"
        "</Task>\n";
    static WCHAR xml7[] =
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        "  <RegistrationInfo/>\n"
        "  <Settings>\n"
        "    <Enabled>FALSE</Enabled>\n"
        "  </Settings>\n"
        "  <Actions>\n"
        "    <Exec>\n"
        "      <Command>\"task1.exe\"</Command>\n"
        "    </Exec>\n"
        "  </Actions>\n"
        "</Task>\n";
    static struct settings def_settings = { L"", L"PT72H", L"",
        0, 7, TASK_INSTANCES_IGNORE_NEW, TASK_COMPATIBILITY_V2, VARIANT_TRUE, VARIANT_TRUE,
        VARIANT_TRUE, VARIANT_TRUE, VARIANT_FALSE, VARIANT_FALSE, VARIANT_TRUE, VARIANT_FALSE,
        VARIANT_FALSE, VARIANT_FALSE };
    static struct settings new_settings = { L"P1Y", L"PT10M", L"",
        100, 1, TASK_INSTANCES_STOP_EXISTING, TASK_COMPATIBILITY_V1, VARIANT_FALSE, VARIANT_FALSE,
        VARIANT_FALSE, VARIANT_FALSE, VARIANT_TRUE, VARIANT_TRUE, VARIANT_FALSE, VARIANT_TRUE,
        VARIANT_TRUE, VARIANT_TRUE };
    ITriggerCollection *trigger_col, *trigger_col2;
    HRESULT hr;
    ITaskService *service;
    ITaskDefinition *taskdef;
    IRegistrationInfo *reginfo;
    ITrigger *trigger;
    BSTR xml, bstr;
    VARIANT var;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    hr = ITaskService_NewTask(service, 0, &taskdef);
    ok(hr == S_OK, "NewTask error %#lx\n", hr);

    test_settings_v1(taskdef, &def_settings, &def_settings);
    change_settings(taskdef, &new_settings);

    /* Action is mandatory for v1 compatibility */
    create_action(taskdef);

    hr = ITaskDefinition_get_XmlText(taskdef, &xml);
    ok(hr == S_OK, "get_XmlText error %#lx\n", hr);

    ITaskDefinition_Release(taskdef);

    hr = ITaskService_NewTask(service, 0, &taskdef);
    ok(hr == S_OK, "NewTask error %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);
    SysFreeString(xml);

    /* FIXME: uncomment once changing settings is implemented
    test_settings_v1(taskdef, &new_settings, &def_settings);
    */

    hr = ITaskDefinition_put_XmlText(taskdef, NULL);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml1);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml2);
    ok(hr == SCHED_E_NAMESPACE, "expected SCHED_E_NAMESPACE, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml3);
    todo_wine
    ok(hr == SCHED_E_UNEXPECTEDNODE, "expected SCHED_E_UNEXPECTEDNODE, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml4);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml5);
    todo_wine
    ok(hr == SCHED_E_MISSINGNODE, "expected SCHED_E_MISSINGNODE, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml6);
    ok(hr == SCHED_E_MALFORMEDXML, "expected SCHED_E_MALFORMEDXML, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml7);
    ok(hr == SCHED_E_INVALIDVALUE, "expected SCHED_E_INVALIDVALUE, got %#lx\n", hr);

    hr = ITaskDefinition_put_XmlText(taskdef, xml0);
    ok(hr == SCHED_E_MALFORMEDXML, "expected SCHED_E_MALFORMEDXML, got %#lx\n", hr);

    /* test registration info */
    hr = ITaskDefinition_put_XmlText(taskdef, xml1);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);
    hr = ITaskDefinition_get_RegistrationInfo(taskdef, &reginfo);
    ok(hr == S_OK, "get_RegistrationInfo error %#lx\n", hr);

    hr = IRegistrationInfo_get_Description(reginfo, &bstr);
    ok(hr == S_OK, "get_Description error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"\"Task1\""), "expected \"Task1\", got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Description(reginfo, NULL);
    ok(hr == S_OK, "put_Description error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Description(reginfo, &bstr);
    ok(hr == S_OK, "get_Description error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_Author(reginfo, &bstr);
    ok(hr == S_OK, "get_Author error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"author"), "expected author, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Author(reginfo, NULL);
    ok(hr == S_OK, "put_Author error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Author(reginfo, &bstr);
    ok(hr == S_OK, "get_Author error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_Version(reginfo, &bstr);
    ok(hr == S_OK, "get_Version error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"1.0"), "expected 1.0, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Version(reginfo, NULL);
    ok(hr == S_OK, "put_Version error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Version(reginfo, &bstr);
    ok(hr == S_OK, "get_Version error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_Date(reginfo, &bstr);
    ok(hr == S_OK, "get_Date error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"2018-04-02T11:22:33"), "expected 2018-04-02T11:22:33, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Date(reginfo, NULL);
    ok(hr == S_OK, "put_Date error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Date(reginfo, &bstr);
    ok(hr == S_OK, "get_Date error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_Documentation(reginfo, &bstr);
    ok(hr == S_OK, "get_Documentation error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"doc"), "expected doc, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Documentation(reginfo, NULL);
    ok(hr == S_OK, "put_Documentation error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Documentation(reginfo, &bstr);
    ok(hr == S_OK, "get_Documentation error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_URI(reginfo, &bstr);
    ok(hr == S_OK, "get_URI error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"uri"), "expected uri, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_URI(reginfo, NULL);
    ok(hr == S_OK, "put_URI error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_URI(reginfo, &bstr);
    ok(hr == S_OK, "get_URI error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = IRegistrationInfo_get_Source(reginfo, &bstr);
    ok(hr == S_OK, "get_Source error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"source"), "expected source, got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);
    hr = IRegistrationInfo_put_Source(reginfo, NULL);
    ok(hr == S_OK, "put_Source error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = IRegistrationInfo_get_Source(reginfo, &bstr);
    ok(hr == S_OK, "get_Source error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = NULL;
    hr = IRegistrationInfo_get_SecurityDescriptor(reginfo, &var);
    todo_wine
    ok(hr == S_OK, "get_SecurityDescriptor error %#lx\n", hr);
    if (hr == S_OK)
        ok(V_VT(&var) == VT_EMPTY, "expected VT_EMPTY, got %u\n", V_VT(&var));

    IRegistrationInfo_Release(reginfo);

    hr = ITaskDefinition_get_Data(taskdef, &bstr);
    ok(hr == S_OK, "get_Data error %#lx\n", hr);
    ok(!lstrcmpW(bstr, L"MyTestData"), "expected \"MyTestData\", got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    hr = ITaskDefinition_put_Data(taskdef, (BSTR) L"NewTest");
    ok(hr == S_OK, "put_Data error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = ITaskDefinition_get_Data(taskdef, &bstr);
    ok(!lstrcmpW(bstr, L"NewTest"), "expected \"NewTest\", got %s\n", wine_dbgstr_w(bstr));
    SysFreeString(bstr);

    hr = ITaskDefinition_put_Data(taskdef, NULL);
    ok(hr == S_OK, "put_Data error %#lx\n", hr);
    bstr = (BSTR)0xdeadbeef;
    hr = ITaskDefinition_get_Data(taskdef, &bstr);
    ok(hr == S_OK, "get_Data error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = ITaskDefinition_put_XmlText(taskdef, xml4);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);
    hr = ITaskDefinition_get_RegistrationInfo(taskdef, &reginfo);
    ok(hr == S_OK, "get_RegistrationInfo error %#lx\n", hr);

    hr = IRegistrationInfo_get_Description(reginfo, &bstr);
    ok(hr == S_OK, "get_Description error %#lx\n", hr);
    ok(!bstr, "expected NULL, got %s\n", wine_dbgstr_w(bstr));

    hr = ITaskDefinition_get_Triggers(taskdef, &trigger_col);
    ok(hr == S_OK, "get_Triggers failed: %08lx\n", hr);
    ok(trigger_col != NULL, "Triggers = NULL\n");

    hr = ITriggerCollection_Create(trigger_col, TASK_TRIGGER_DAILY, &trigger);
    ok(hr == S_OK, "Create failed: %08lx\n", hr);
    ok(trigger != NULL, "trigger = NULL\n");
    test_daily_trigger(trigger);
    ITrigger_Release(trigger);

    hr = ITriggerCollection_Create(trigger_col, TASK_TRIGGER_REGISTRATION, &trigger);
    ok(hr == S_OK, "Create failed: %08lx\n", hr);
    ok(trigger != NULL, "trigger = NULL\n");
    test_registration_trigger(trigger);
    ITrigger_Release(trigger);

    hr = ITriggerCollection_Create(trigger_col, TASK_TRIGGER_LOGON, &trigger);
    ok(hr == S_OK, "Create failed: %08lx\n", hr);
    ok(trigger != NULL, "trigger = NULL\n");
    test_logon_trigger(trigger);
    ITrigger_Release(trigger);
    ITriggerCollection_Release(trigger_col);

    hr = ITaskDefinition_get_Triggers(taskdef, &trigger_col2);
    ok(hr == S_OK, "get_Triggers failed: %08lx\n", hr);
    ok(trigger_col == trigger_col2, "Mismatched triggers\n");
    ITriggerCollection_Release(trigger_col2);

    IRegistrationInfo_Release(reginfo);
    ITaskDefinition_Release(taskdef);
    ITaskService_Release(service);
}

static void test_get_Count_and_Item(void)
{
    HRESULT hr;
    LONG num_tasks;
    VARIANT v_null, index;
    ITaskService *service;
    ITaskFolder *folder, *root;
    ITaskDefinition *task_def;
    IRegistrationInfo *reg_info;
    IActionCollection *actions;
    IAction *action;
    IExecAction *exec_action;
    IRegisteredTask *task1, *ret_task1;
    IRegisteredTaskCollection *tasks;
    BSTR ret_task1_name = NULL;

    V_VT(&v_null) = VT_NULL;

    CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void**)&service);
    ITaskService_Connect(service, v_null, v_null, v_null, v_null);

    ITaskService_GetFolder(service, (BSTR)L"\\", &root);
    ITaskFolder_CreateFolder(root,(BSTR)L"\\Wine", v_null, &folder);

    ITaskService_NewTask(service, 0, &task_def);
    ITaskDefinition_get_RegistrationInfo(task_def, &reg_info);
    IRegistrationInfo_put_Author(reg_info, (BSTR)L"Wine Test");

    ITaskDefinition_get_Actions(task_def, &actions);
    IActionCollection_Create(actions, TASK_ACTION_EXEC, &action);
    IAction_QueryInterface(action, &IID_IExecAction, (void**)&exec_action);
    IExecAction_put_Path(exec_action, (BSTR)L"task1.exe");

    ITaskFolder_RegisterTaskDefinition(folder, (BSTR)L"Task1", task_def, TASK_CREATE, v_null, v_null, TASK_LOGON_NONE, v_null, &task1);
    ITaskFolder_GetTasks(folder, TASK_ENUM_HIDDEN, &tasks);

    /* Test get_Count */
    hr = IRegisteredTaskCollection_get_Count(tasks, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    hr = IRegisteredTaskCollection_get_Count(tasks, &num_tasks);
    ok(hr == S_OK, "expected S_OK, got %#lx\n", hr);
    ok(num_tasks == 1, "expected 1 task, got %ld\n", num_tasks);

    /* Test get_Item */
    VariantInit(&index);
    index.vt = VT_UI4;
    index.uiVal = 1;

    hr = IRegisteredTaskCollection_get_Item(tasks, index, NULL);
    ok(hr == E_POINTER, "expected E_POINTER, got %#lx\n", hr);

    index.uiVal = 0;
    hr = IRegisteredTaskCollection_get_Item(tasks, index, &ret_task1);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    index.uiVal = 2;
    hr = IRegisteredTaskCollection_get_Item(tasks, index, &ret_task1);
    ok(hr == E_INVALIDARG, "expected E_INVALIDARG, got %#lx\n", hr);

    index.uiVal = 1;
    hr = IRegisteredTaskCollection_get_Item(tasks, index, &ret_task1);
    ok(hr == S_OK || broken(hr == E_INVALIDARG) /* Win7 */, "expected S_OK, got %#lx\n", hr);

    if (hr == S_OK)
    {
        IRegisteredTask_get_Name(ret_task1, &ret_task1_name);
        ok(!lstrcmpW(L"Task1", ret_task1_name), "expected name \"Task1\", got %ls\n", ret_task1_name);
    }

    ITaskFolder_DeleteTask(folder, (BSTR)L"Task1", 0);
    ITaskFolder_DeleteFolder(root, (BSTR)L"\\Wine", 0);
    IRegisteredTask_Release(task1);
    ITaskFolder_Release(folder);
    ITaskFolder_Release(root);
    IExecAction_Release(exec_action);
    IRegistrationInfo_Release(reg_info);
    ITaskDefinition_Release(task_def);
    ITaskService_Release(service);
}

static const IID iid_null;

static void check_typeinfo(IDispatch *disp, const IID *iid)
{
    ITypeInfo *typeinfo;
    TYPEATTR *attr;
    UINT count;
    HRESULT hr;

    count = 0xdeadbeef;
    hr = IDispatch_GetTypeInfoCount(disp, &count);
    ok(hr == S_OK, "GetTypeInfoCount error %#lx\n", hr);
    ok(count == 1, "got %u type infos\n", count);

    hr = IDispatch_GetTypeInfo(disp, 0, LOCALE_SYSTEM_DEFAULT, &typeinfo);
    ok(hr == S_OK, "GetTypeInfo error %#lx\n", hr);
    if (hr != S_OK) return;

    hr = ITypeInfo_GetTypeAttr(typeinfo, &attr);
    ok(hr == S_OK, "GetTypeAttr error %#lx\n", hr);
    ok(IsEqualGUID(&attr->guid, iid), "got type info of %s\n", wine_dbgstr_guid(&attr->guid));
    ok(attr->typekind == TKIND_DISPATCH, "got type kind %d\n", attr->typekind);
    ok((attr->wTypeFlags & (TYPEFLAG_FDUAL | TYPEFLAG_FNONEXTENSIBLE)) == (TYPEFLAG_FDUAL | TYPEFLAG_FNONEXTENSIBLE),
       "got type flags %#x\n", attr->wTypeFlags);
    ITypeInfo_ReleaseTypeAttr(typeinfo, attr);
    ITypeInfo_Release(typeinfo);
}

static FUNCDESC *find_funcdesc(ITypeInfo *typeinfo, MEMBERID memid, INVOKEKIND invkind)
{
    FUNCDESC *desc;
    TYPEATTR *attr;
    UINT i, count;

    if (ITypeInfo_GetTypeAttr(typeinfo, &attr) != S_OK) return NULL;
    count = attr->cFuncs;
    ITypeInfo_ReleaseTypeAttr(typeinfo, attr);

    for (i = 0; i < count; i++)
    {
        if (ITypeInfo_GetFuncDesc(typeinfo, i, &desc) != S_OK) continue;
        if (desc->memid == memid && desc->invkind == invkind) return desc;
        ITypeInfo_ReleaseFuncDesc(typeinfo, desc);
    }
    return NULL;
}

static void check_last_param_optional(ITypeInfo *typeinfo, MEMBERID memid, SHORT params)
{
    FUNCDESC *desc = find_funcdesc(typeinfo, memid, INVOKE_FUNC);

    ok(desc != NULL, "no function with DISPID %ld\n", memid);
    if (!desc) return;
    ok(desc->cParams == params, "DISPID %ld: got %d parameters\n", memid, desc->cParams);
    ok(desc->cParamsOpt == 1, "DISPID %ld: got %d optional parameters\n", memid, desc->cParamsOpt);
    if (desc->cParams == params)
    {
        ok(desc->lprgelemdescParam[params - 1].tdesc.vt == VT_VARIANT, "DISPID %ld: got vt %d\n",
           memid, desc->lprgelemdescParam[params - 1].tdesc.vt);
        ok(desc->lprgelemdescParam[params - 1].paramdesc.wParamFlags == (PARAMFLAG_FIN | PARAMFLAG_FOPT),
           "DISPID %ld: got flags %#x\n", memid, desc->lprgelemdescParam[params - 1].paramdesc.wParamFlags);
    }
    ITypeInfo_ReleaseFuncDesc(typeinfo, desc);
}

static void format_local_time(LONGLONG offset_minutes, WCHAR *buffer, DATE *date)
{
    ULARGE_INTEGER value;
    SYSTEMTIME st;
    FILETIME ft;

    GetLocalTime(&st);
    st.wSecond = 0;
    st.wMilliseconds = 0;
    SystemTimeToFileTime(&st, &ft);
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    value.QuadPart += offset_minutes * 60 * 10000000;
    ft.dwLowDateTime = value.LowPart;
    ft.dwHighDateTime = value.HighPart;
    FileTimeToSystemTime(&ft, &st);
    swprintf(buffer, 32, L"%04u-%02u-%02uT%02u:%02u:00", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    if (date) SystemTimeToVariantTime(&st, date);
}

static IRegisteredTask *register_run_info_task(ITaskFolder *root, const WCHAR *triggers, BOOL enabled)
{
    static const WCHAR name[] = L"winetest_run_info";
    IRegisteredTask *task = NULL;
    WCHAR *xml;
    VARIANT v_null;
    HRESULT hr;

    xml = malloc(4096 * sizeof(WCHAR));
    swprintf(xml, 4096,
             L"<?xml version=\"1.0\"?>\n"
             L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
             L"  <Triggers>%s</Triggers>\n"
             L"  <Settings><Enabled>%s</Enabled></Settings>\n"
             L"  <Actions><Exec><Command>\"task1.exe\"</Command></Exec></Actions>\n"
             L"</Task>\n", triggers, enabled ? L"true" : L"false");
    V_VT(&v_null) = VT_NULL;
    hr = ITaskFolder_RegisterTask(root, (BSTR)name, xml, TASK_CREATE_OR_UPDATE, v_null, v_null,
                                  TASK_LOGON_NONE, v_null, &task);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);
    free(xml);
    return task;
}

static void check_next_run(ITaskFolder *root, BOOL todo, const WCHAR *triggers, BOOL enabled, HRESULT expected_hr,
                           DATE expected)
{
    IRegisteredTask *task = register_run_info_task(root, triggers, enabled);
    HRESULT hr;
    DATE date;

    if (!task) return;
    date = 12345.0;
    hr = IRegisteredTask_get_NextRunTime(task, &date);
    todo_ros_if(todo)
    ok(hr == expected_hr, "%s: got %#lx, expected %#lx\n", wine_dbgstr_w(triggers), hr, expected_hr);
    todo_ros_if(todo && expected != 0.0)
    ok(fabs(date - expected) < 1.0 / (24 * 60 * 2), "%s: got date %f, expected %f\n",
       wine_dbgstr_w(triggers), date, expected);
    IRegisteredTask_Release(task);
    ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_info", 0);
}

static void test_run_info(void)
{
    WCHAR triggers[1024], future[32], past[32], soon[32];
    ITaskService *service;
    IRegisteredTask *task;
    ITaskFolder *root;
    DATE date, expected, future_date, past_date, soon_date;
    VARIANT v_null;
    LONG value;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    ok(hr == S_OK, "CoCreateInstance error %#lx\n", hr);
    if (hr != S_OK) return;
    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);
    hr = ITaskService_GetFolder(service, (BSTR)L"\\", &root);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    if (hr != S_OK)
    {
        ITaskService_Release(service);
        return;
    }

    task = register_run_info_task(root, L"", TRUE);
    if (task)
    {
        hr = IRegisteredTask_get_NextRunTime(task, NULL);
        ok(hr == E_POINTER, "got %#lx\n", hr);
        hr = IRegisteredTask_get_NumberOfMissedRuns(task, NULL);
        ok(hr == E_POINTER, "got %#lx\n", hr);

        value = 0xdead;
        hr = IRegisteredTask_get_NumberOfMissedRuns(task, &value);
        ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);
        ok(value == 0, "got %ld missed runs\n", value);

        date = 12345.0;
        hr = IRegisteredTask_get_LastRunTime(task, &date);
        ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);
        ok(date == 36494.0, "got date %f\n", date);

        value = 0xdead;
        hr = IRegisteredTask_get_LastTaskResult(task, &value);
        ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "got %#lx\n", hr);
        ok(value == SCHED_S_TASK_HAS_NOT_RUN, "got result %#lx\n", value);

        date = 12345.0;
        hr = IRegisteredTask_get_NextRunTime(task, &date);
        ok(hr == SCHED_S_TASK_NOT_SCHEDULED, "got %#lx\n", hr);
        ok(date == 0.0, "got date %f\n", date);

        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_info", 0);
    }

    format_local_time(120, future, &future_date);
    format_local_time(-50 * 60, past, &past_date);
    format_local_time(10, soon, &soon_date);

    swprintf(triggers, ARRAY_SIZE(triggers), L"<TimeTrigger><StartBoundary>%s</StartBoundary></TimeTrigger>", future);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, future_date);
    check_next_run(root, FALSE, triggers, FALSE, S_OK, future_date);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<TimeTrigger><StartBoundary>%s</StartBoundary><Enabled>false</Enabled></TimeTrigger>", future);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, future_date);

    swprintf(triggers, ARRAY_SIZE(triggers), L"<TimeTrigger><StartBoundary>%s</StartBoundary></TimeTrigger>", past);
    check_next_run(root, FALSE, triggers, TRUE, SCHED_S_TASK_NO_MORE_RUNS, 0.0);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<TimeTrigger><StartBoundary>%s</StartBoundary></TimeTrigger>"
             L"<TimeTrigger><StartBoundary>%s</StartBoundary></TimeTrigger>", future, soon);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, soon_date);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary><EndBoundary>%s</EndBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", past, soon);
    check_next_run(root, FALSE, triggers, TRUE, SCHED_S_TASK_NO_MORE_RUNS, 0.0);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary><EndBoundary>%s</EndBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", soon, future);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, soon_date);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", past);
    expected = past_date + 3.0;
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>2</DaysInterval></ScheduleByDay></CalendarTrigger>", past);
    expected = past_date + 4.0;
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary><Repetition><Interval>PT7H</Interval>"
             L"<Duration>P1D</Duration></Repetition>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", past);
    expected = past_date + 2.0 + 7.0 / 24;
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>"
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", past, soon);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, soon_date);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", future);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, future_date);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<TimeTrigger><StartBoundary>%s</StartBoundary>"
             L"<Repetition><Interval>PT7H</Interval></Repetition></TimeTrigger>", past);
    expected = past_date + 7.0 * 8 / 24;
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<TimeTrigger><StartBoundary>%s</StartBoundary>"
             L"<Repetition><Interval>PT7H</Interval><Duration>P1D</Duration></Repetition></TimeTrigger>", past);
    check_next_run(root, FALSE, triggers, TRUE, SCHED_S_TASK_NO_MORE_RUNS, 0.0);

    check_next_run(root, FALSE, L"<IdleTrigger/>", TRUE, SCHED_S_TASK_NOT_SCHEDULED, 0.0);

    swprintf(triggers, ARRAY_SIZE(triggers), L"<IdleTrigger/><TimeTrigger><StartBoundary>%s</StartBoundary></TimeTrigger>",
             past);
    check_next_run(root, FALSE, triggers, TRUE, SCHED_S_TASK_NO_MORE_RUNS, 0.0);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByWeek><WeeksInterval>1</WeeksInterval><DaysOfWeek><Sunday/><Monday/><Tuesday/><Wednesday/>"
             L"<Thursday/><Friday/><Saturday/></DaysOfWeek></ScheduleByWeek></CalendarTrigger>", past);
    expected = past_date + 3.0;
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByMonth><DaysOfMonth><Day>1</Day><Day>2</Day><Day>3</Day><Day>4</Day><Day>5</Day><Day>6</Day>"
             L"<Day>7</Day><Day>8</Day><Day>9</Day><Day>10</Day><Day>11</Day><Day>12</Day><Day>13</Day><Day>14</Day>"
             L"<Day>15</Day><Day>16</Day><Day>17</Day><Day>18</Day><Day>19</Day><Day>20</Day><Day>21</Day>"
             L"<Day>22</Day><Day>23</Day><Day>24</Day><Day>25</Day><Day>26</Day><Day>27</Day><Day>28</Day>"
             L"<Day>29</Day><Day>30</Day><Day>31</Day></DaysOfMonth><Months><January/><February/><March/><April/>"
             L"<May/><June/><July/><August/><September/><October/><November/><December/></Months>"
             L"</ScheduleByMonth></CalendarTrigger>", past);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByMonthDayOfWeek><Weeks><Week>1</Week><Week>2</Week><Week>3</Week><Week>4</Week>"
             L"<Week>Last</Week></Weeks><DaysOfWeek><Sunday/><Monday/><Tuesday/><Wednesday/><Thursday/><Friday/>"
             L"<Saturday/></DaysOfWeek><Months><January/><February/><March/><April/><May/><June/><July/><August/>"
             L"<September/><October/><November/><December/></Months></ScheduleByMonthDayOfWeek>"
             L"</CalendarTrigger>", past);
    check_next_run(root, FALSE, triggers, TRUE, S_OK, expected);

    ITaskFolder_Release(root);
    ITaskService_Release(service);
}

static void shift_local_time(SYSTEMTIME *st, LONGLONG minutes)
{
    ULARGE_INTEGER value;
    FILETIME ft;

    SystemTimeToFileTime(st, &ft);
    value.LowPart = ft.dwLowDateTime;
    value.HighPart = ft.dwHighDateTime;
    value.QuadPart += minutes * 60 * 10000000;
    ft.dwLowDateTime = value.LowPart;
    ft.dwHighDateTime = value.HighPart;
    FileTimeToSystemTime(&ft, st);
}

static void check_run_times(IRegisteredTask *task, SYSTEMTIME *start, SYSTEMTIME *end, DWORD requested,
                            HRESULT expected_hr, const SYSTEMTIME *first, DWORD expected_count, int line)
{
    SYSTEMTIME *times = (SYSTEMTIME *)0xdeadbeef, expected;
    DWORD count = requested, i;
    HRESULT hr;

    hr = IRegisteredTask_GetRunTimes(task, start, end, &count, &times);
    ok_(__FILE__, line)(hr == expected_hr, "got %#lx, expected %#lx\n", hr, expected_hr);
    ok_(__FILE__, line)(count == expected_count, "got %lu run times, expected %lu\n", count, expected_count);
    if (!expected_count)
    {
        ok_(__FILE__, line)(times == NULL, "got %p\n", times);
        return;
    }
    if (FAILED(hr) || times == (SYSTEMTIME *)0xdeadbeef || !times) return;
    for (i = 0; i < count && i < expected_count; i++)
    {
        expected = *first;
        shift_local_time(&expected, i * 24 * 60);
        ok_(__FILE__, line)(times[i].wYear == expected.wYear && times[i].wMonth == expected.wMonth &&
                            times[i].wDay == expected.wDay && times[i].wHour == expected.wHour &&
                            times[i].wMinute == expected.wMinute && times[i].wSecond == 0,
                            "run %lu: got %04u-%02u-%02u %02u:%02u:%02u, expected %04u-%02u-%02u %02u:%02u\n", i,
                            times[i].wYear, times[i].wMonth, times[i].wDay, times[i].wHour, times[i].wMinute,
                            times[i].wSecond, expected.wYear, expected.wMonth, expected.wDay, expected.wHour,
                            expected.wMinute);
    }
    CoTaskMemFree(times);
}

static void test_run_times(void)
{
    static const WCHAR name[] = L"winetest_run_times";
    SYSTEMTIME now, start, end, past, next;
    WCHAR triggers[512], past_text[32], *xml;
    IRegisteredTask *task;
    ITaskService *service;
    ITaskFolder *root;
    VARIANT v_null;
    DWORD count;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    ok(hr == S_OK, "CoCreateInstance error %#lx\n", hr);
    if (hr != S_OK) return;
    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);
    hr = ITaskService_GetFolder(service, (BSTR)L"\\", &root);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    if (hr != S_OK)
    {
        ITaskService_Release(service);
        return;
    }

    format_local_time(-50 * 60, past_text, NULL);
    GetLocalTime(&now);
    past = now;
    past.wSecond = past.wMilliseconds = 0;
    shift_local_time(&past, -50 * 60);
    next = past;
    shift_local_time(&next, 3 * 24 * 60);
    start = now;
    end = now;
    shift_local_time(&end, 5 * 24 * 60);

    task = register_run_info_task(root, L"", TRUE);
    if (task)
    {
        check_run_times(task, &start, &end, 3, SCHED_S_TASK_NOT_SCHEDULED, NULL, 0, __LINE__);
        check_run_times(task, NULL, NULL, 1, SCHED_S_TASK_NOT_SCHEDULED, NULL, 0, __LINE__);
        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_info", 0);
    }

    swprintf(triggers, ARRAY_SIZE(triggers),
             L"<CalendarTrigger><StartBoundary>%s</StartBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", past_text);
    task = register_run_info_task(root, triggers, TRUE);
    if (task)
    {
        check_run_times(task, &start, &end, 3, S_FALSE, &next, 3, __LINE__);
        check_run_times(task, &start, &end, 10, S_OK, &next, 5, __LINE__);
        check_run_times(task, &start, &end, 0, S_OK, &next, 5, __LINE__);
        check_run_times(task, NULL, &end, 1, S_FALSE, &past, 1, __LINE__);
        check_run_times(task, &start, NULL, 1, S_FALSE, &next, 1, __LINE__);

        count = 1;
        hr = IRegisteredTask_GetRunTimes(task, &start, &end, NULL, NULL);
        ok(hr == E_POINTER, "got %#lx\n", hr);
        hr = IRegisteredTask_GetRunTimes(task, &start, &end, &count, NULL);
        ok(hr == E_POINTER, "got %#lx\n", hr);

        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_info", 0);
    }

    xml = malloc(4096 * sizeof(WCHAR));
    swprintf(xml, 4096,
             L"<?xml version=\"1.0\"?>\n"
             L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
             L"  <Triggers><CalendarTrigger><StartBoundary>%s</StartBoundary><EndBoundary>%s</EndBoundary>"
             L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger></Triggers>\n"
             L"  <Actions><Exec><Command>\"task1.exe\"</Command></Exec></Actions>\n"
             L"</Task>\n", past_text, past_text);
    task = NULL;
    hr = ITaskFolder_RegisterTask(root, (BSTR)name, xml, TASK_CREATE_OR_UPDATE, v_null, v_null,
                                  TASK_LOGON_NONE, v_null, &task);
    todo_ros
    ok(hr == SCHED_S_SOME_TRIGGERS_FAILED, "RegisterTask error %#lx\n", hr);
    free(xml);
    if (task)
    {
        check_run_times(task, &start, &end, 3, SCHED_S_TASK_NO_MORE_RUNS, NULL, 0, __LINE__);
        check_run_times(task, NULL, NULL, 3, S_OK, &past, 1, __LINE__);
        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)name, 0);
    }

    ITaskFolder_Release(root);
    ITaskService_Release(service);
}

static void test_typelib(void)
{
    ITypeInfo *typeinfo;
    FUNCDESC *desc;
    ITypeLib *typelib;
    HRESULT hr;

    hr = LoadRegTypeLib(&LIBID_TaskScheduler, 1, 0, LOCALE_SYSTEM_DEFAULT, &typelib);
    ok(hr == S_OK, "LoadRegTypeLib error %#lx\n", hr);
    if (hr != S_OK) return;

    hr = ITypeLib_GetTypeInfoOfGuid(typelib, &IID_ITaskFolder, &typeinfo);
    ok(hr == S_OK, "GetTypeInfoOfGuid(ITaskFolder) error %#lx\n", hr);
    if (hr == S_OK)
    {
        check_last_param_optional(typeinfo, 5, 2);
        check_last_param_optional(typeinfo, 10, 7);
        check_last_param_optional(typeinfo, 11, 7);
        ITypeInfo_Release(typeinfo);
    }

    hr = ITypeLib_GetTypeInfoOfGuid(typelib, &IID_IMonthlyTrigger, &typeinfo);
    ok(hr == S_OK, "GetTypeInfoOfGuid(IMonthlyTrigger) error %#lx\n", hr);
    if (hr == S_OK)
    {
        desc = find_funcdesc(typeinfo, 25, INVOKE_PROPERTYGET);
        ok(desc != NULL, "no DaysOfMonth getter\n");
        if (desc)
        {
            ok(desc->elemdescFunc.tdesc.vt == VT_I4, "DaysOfMonth: got vt %d\n", desc->elemdescFunc.tdesc.vt);
            ITypeInfo_ReleaseFuncDesc(typeinfo, desc);
        }
        desc = find_funcdesc(typeinfo, 25, INVOKE_PROPERTYPUT);
        ok(desc != NULL, "no DaysOfMonth setter\n");
        if (desc)
        {
            ok(desc->cParams == 1 && desc->lprgelemdescParam[0].tdesc.vt == VT_I4, "DaysOfMonth: got vt %d\n",
               desc->cParams ? desc->lprgelemdescParam[0].tdesc.vt : -1);
            ITypeInfo_ReleaseFuncDesc(typeinfo, desc);
        }
        ITypeInfo_Release(typeinfo);
    }

    hr = ITypeLib_GetTypeInfoOfGuid(typelib, &IID_ITaskNamedValueCollection, &typeinfo);
    ok(hr == S_OK, "GetTypeInfoOfGuid(ITaskNamedValueCollection) error %#lx\n", hr);
    if (hr == S_OK)
    {
        desc = find_funcdesc(typeinfo, DISPID_VALUE, INVOKE_PROPERTYGET);
        ok(desc != NULL, "no Item getter\n");
        if (desc)
        {
            ok(desc->cParams == 1 && desc->lprgelemdescParam[0].tdesc.vt == VT_I4, "Item: got vt %d\n",
               desc->cParams ? desc->lprgelemdescParam[0].tdesc.vt : -1);
            ITypeInfo_ReleaseFuncDesc(typeinfo, desc);
        }
        ITypeInfo_Release(typeinfo);
    }

    ITypeLib_Release(typelib);
}

static void check_dispid(IDispatch *disp, const WCHAR *name, DISPID expected)
{
    DISPID dispid = 0xdeadbeef;
    LPOLESTR names[1] = { (LPOLESTR)name };
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(disp, &iid_null, names, 1, LOCALE_SYSTEM_DEFAULT, &dispid);
    ok(hr == S_OK, "GetIDsOfNames(%s) error %#lx\n", wine_dbgstr_w(name), hr);
    ok(dispid == expected, "%s: got DISPID %ld, expected %ld\n", wine_dbgstr_w(name), dispid, expected);
}

static HRESULT get_property(IDispatch *disp, DISPID dispid, VARIANT *result)
{
    DISPPARAMS params = { NULL, NULL, 0, 0 };

    VariantInit(result);
    return IDispatch_Invoke(disp, dispid, &iid_null, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYGET,
                            &params, result, NULL, NULL);
}

static void test_dispatch(void)
{
    static const WCHAR *unknown_name = L"NoSuchMember";
    DISPID put_dispid = DISPID_PROPERTYPUT, dispid;
    DISPPARAMS params;
    VARIANT v_null, arg, result;
    ITaskService *service;
    ITaskDefinition *taskdef;
    IActionCollection *actions;
    IAction *action;
    IExecAction *exec_action;
    IDispatch *disp;
    LPOLESTR names[1];
    BSTR str;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }

    disp = (IDispatch *)service;
    check_typeinfo(disp, &IID_ITaskService);
    check_dispid(disp, L"GetFolder", 1);
    check_dispid(disp, L"Connect", 4);
    check_dispid(disp, L"Connected", 5);
    check_dispid(disp, L"TargetServer", DISPID_VALUE);
    check_dispid(disp, L"HighestVersion", 8);

    names[0] = (LPOLESTR)unknown_name;
    dispid = 0xdeadbeef;
    hr = IDispatch_GetIDsOfNames(disp, &iid_null, names, 1, LOCALE_SYSTEM_DEFAULT, &dispid);
    ok(hr == DISP_E_UNKNOWNNAME, "GetIDsOfNames error %#lx\n", hr);
    ok(dispid == DISPID_UNKNOWN, "got DISPID %ld\n", dispid);

    hr = get_property(disp, 5, &result);
    ok(hr == S_OK, "Invoke(Connected) error %#lx\n", hr);
    ok(V_VT(&result) == VT_BOOL, "got type %d\n", V_VT(&result));
    ok(V_BOOL(&result) == VARIANT_FALSE, "got %d\n", V_BOOL(&result));

    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    hr = get_property(disp, 5, &result);
    ok(hr == S_OK, "Invoke(Connected) error %#lx\n", hr);
    ok(V_VT(&result) == VT_BOOL, "got type %d\n", V_VT(&result));
    ok(V_BOOL(&result) == VARIANT_TRUE, "got %d\n", V_BOOL(&result));

    hr = ITaskService_NewTask(service, 0, &taskdef);
    ok(hr == S_OK, "NewTask error %#lx\n", hr);

    disp = (IDispatch *)taskdef;
    check_typeinfo(disp, &IID_ITaskDefinition);
    check_dispid(disp, L"Actions", 13);
    check_dispid(disp, L"XmlText", 14);

    hr = get_property(disp, 13, &result);
    ok(hr == S_OK, "Invoke(Actions) error %#lx\n", hr);
    ok(V_VT(&result) == VT_DISPATCH, "got type %d\n", V_VT(&result));
    hr = IDispatch_QueryInterface(V_DISPATCH(&result), &IID_IActionCollection, (void **)&actions);
    ok(hr == S_OK, "QueryInterface(IActionCollection) error %#lx\n", hr);
    VariantClear(&result);

    hr = IActionCollection_Create(actions, TASK_ACTION_EXEC, &action);
    ok(hr == S_OK, "Create error %#lx\n", hr);
    hr = IAction_QueryInterface(action, &IID_IExecAction, (void **)&exec_action);
    ok(hr == S_OK, "QueryInterface(IExecAction) error %#lx\n", hr);
    hr = IExecAction_put_Path(exec_action, (BSTR)L"task1.exe");
    ok(hr == S_OK, "put_Path error %#lx\n", hr);

    disp = (IDispatch *)exec_action;
    check_typeinfo(disp, &IID_IExecAction2);
    check_dispid(disp, L"Id", 1);
    check_dispid(disp, L"Type", 2);
    check_dispid(disp, L"Path", 10);
    check_dispid(disp, L"Arguments", 11);
    check_dispid(disp, L"WorkingDirectory", 12);
    check_dispid(disp, L"path", 10);

    hr = get_property(disp, 10, &result);
    ok(hr == S_OK, "Invoke(Path) error %#lx\n", hr);
    ok(V_VT(&result) == VT_BSTR, "got type %d\n", V_VT(&result));
    if (V_VT(&result) == VT_BSTR)
        ok(!lstrcmpW(V_BSTR(&result), L"task1.exe"), "got %s\n", wine_dbgstr_w(V_BSTR(&result)));
    VariantClear(&result);

    hr = get_property(disp, 2, &result);
    ok(hr == S_OK, "Invoke(Type) error %#lx\n", hr);
    ok(V_VT(&result) == VT_I4, "got type %d\n", V_VT(&result));
    ok(V_I4(&result) == TASK_ACTION_EXEC, "got %ld\n", V_I4(&result));

    V_VT(&arg) = VT_BSTR;
    V_BSTR(&arg) = SysAllocString(L"/a b");
    params.rgvarg = &arg;
    params.rgdispidNamedArgs = &put_dispid;
    params.cArgs = 1;
    params.cNamedArgs = 1;
    hr = IDispatch_Invoke(disp, 11, &iid_null, LOCALE_SYSTEM_DEFAULT, DISPATCH_PROPERTYPUT, &params, NULL, NULL, NULL);
    ok(hr == S_OK, "Invoke(Arguments) error %#lx\n", hr);
    VariantClear(&arg);

    str = NULL;
    hr = IExecAction_get_Arguments(exec_action, &str);
    ok(hr == S_OK, "get_Arguments error %#lx\n", hr);
    ok(str && !lstrcmpW(str, L"/a b"), "got %s\n", wine_dbgstr_w(str));
    SysFreeString(str);

    hr = get_property(disp, 0x7777, &result);
    ok(hr == DISP_E_MEMBERNOTFOUND, "Invoke error %#lx\n", hr);

    IExecAction_Release(exec_action);
    IAction_Release(action);
    IActionCollection_Release(actions);
    ITaskDefinition_Release(taskdef);
    ITaskService_Release(service);
}

static BOOL xml_contains(ITaskDefinition *taskdef, const WCHAR *text)
{
    BSTR xml = NULL;
    BOOL ret;
    HRESULT hr;

    hr = ITaskDefinition_get_XmlText(taskdef, &xml);
    ok(hr == S_OK, "get_XmlText error %#lx\n", hr);
    ret = xml && wcsstr(xml, text);
    SysFreeString(xml);
    return ret;
}

static ITaskDefinition *new_task(ITaskService *service, ITaskSettings3 **settings, IPrincipal **principal,
                                 IExecAction2 **exec_action)
{
    ITaskDefinition *taskdef;
    ITaskSettings *settings1;
    IActionCollection *actions;
    IAction *action;
    HRESULT hr;

    hr = ITaskService_NewTask(service, 0, &taskdef);
    ok(hr == S_OK, "NewTask error %#lx\n", hr);

    hr = ITaskDefinition_get_Settings(taskdef, &settings1);
    ok(hr == S_OK, "get_Settings error %#lx\n", hr);
    hr = ITaskSettings_QueryInterface(settings1, &IID_ITaskSettings3, (void **)settings);
    ok(hr == S_OK, "QueryInterface(ITaskSettings3) error %#lx\n", hr);
    ok((void *)*settings == (void *)settings1, "ITaskSettings3 is a different object\n");
    ITaskSettings_Release(settings1);

    hr = ITaskDefinition_get_Principal(taskdef, principal);
    ok(hr == S_OK, "get_Principal error %#lx\n", hr);
    hr = IPrincipal_put_UserId(*principal, (BSTR)L"S-1-5-18");
    ok(hr == S_OK, "put_UserId error %#lx\n", hr);

    hr = ITaskDefinition_get_Actions(taskdef, &actions);
    ok(hr == S_OK, "get_Actions error %#lx\n", hr);
    hr = IActionCollection_Create(actions, TASK_ACTION_EXEC, &action);
    ok(hr == S_OK, "Create error %#lx\n", hr);
    hr = IAction_QueryInterface(action, &IID_IExecAction2, (void **)exec_action);
    ok(hr == S_OK, "QueryInterface(IExecAction2) error %#lx\n", hr);
    ok((void *)*exec_action == (void *)action, "IExecAction2 is a different object\n");
    hr = IExecAction2_put_Path(*exec_action, (BSTR)L"task1.exe");
    ok(hr == S_OK, "put_Path error %#lx\n", hr);
    IAction_Release(action);
    IActionCollection_Release(actions);

    return taskdef;
}

static const WCHAR xml_v2_interfaces[] =
    L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\n"
    L"<Task version=\"1.6\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
    L"  <Principals>\n"
    L"    <Principal>\n"
    L"      <UserId>S-1-5-19</UserId>\n"
    L"      <RunLevel>LeastPrivilege</RunLevel>\n"
    L"      <ProcessTokenSidType>Unrestricted</ProcessTokenSidType>\n"
    L"      <RequiredPrivileges>\n"
    L"        <Privilege>SeBackupPrivilege</Privilege>\n"
    L"        <Privilege>SeRestorePrivilege</Privilege>\n"
    L"      </RequiredPrivileges>\n"
    L"    </Principal>\n"
    L"  </Principals>\n"
    L"  <Settings>\n"
    L"    <DisallowStartOnRemoteAppSession>true</DisallowStartOnRemoteAppSession>\n"
    L"    <UseUnifiedSchedulingEngine>true</UseUnifiedSchedulingEngine>\n"
    L"    <MaintenanceSettings>\n"
    L"      <Period>P2D</Period>\n"
    L"      <Deadline>P14D</Deadline>\n"
    L"      <Exclusive>true</Exclusive>\n"
    L"    </MaintenanceSettings>\n"
    L"    <Volatile>true</Volatile>\n"
    L"  </Settings>\n"
    L"  <Actions>\n"
    L"    <Exec>\n"
    L"      <Command>task1.exe</Command>\n"
    L"      <HideAppWindow>true</HideAppWindow>\n"
    L"    </Exec>\n"
    L"  </Actions>\n"
    L"</Task>\n";

static void test_v2_interfaces(void)
{
    ITaskService *service;
    ITaskDefinition *taskdef, *taskdef2;
    ITaskSettings3 *settings, *settings2;
    ITaskSettings2 *settings_v2;
    IMaintenanceSettings *maintenance, *maintenance2;
    IPrincipal *principal, *principal_2;
    IPrincipal2 *principal2, *principal2_2;
    IExecAction2 *exec_action, *exec_action2;
    IActionCollection *actions;
    IAction *action;
    TASK_COMPATIBILITY compat;
    TASK_PROCESSTOKENSID_TYPE sid_type;
    VARIANT_BOOL vbool;
    VARIANT v_null;
    LONG count;
    BSTR str, xml;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    if (hr != S_OK)
    {
        win_skip("CoCreateInstance(CLSID_TaskScheduler) error %#lx\n", hr);
        return;
    }
    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    taskdef = new_task(service, &settings, &principal, &exec_action);
    check_typeinfo((IDispatch *)settings, &IID_ITaskSettings3);
    check_typeinfo((IDispatch *)principal, &IID_IPrincipal);
    check_typeinfo((IDispatch *)exec_action, &IID_IExecAction2);

    hr = ITaskSettings3_QueryInterface(settings, &IID_ITaskSettings2, (void **)&settings_v2);
    ok(hr == S_OK, "QueryInterface(ITaskSettings2) error %#lx\n", hr);
    check_typeinfo((IDispatch *)settings_v2, &IID_ITaskSettings2);

    hr = ITaskSettings3_get_Compatibility(settings, &compat);
    ok(hr == S_OK, "get_Compatibility error %#lx\n", hr);
    ok(compat == TASK_COMPATIBILITY_V2, "got compatibility %d\n", compat);
    ok(xml_contains(taskdef, L"<Task version=\"1.2\""), "wrong task version\n");

    vbool = 0xdead;
    hr = ITaskSettings3_get_DisallowStartOnRemoteAppSession(settings, &vbool);
    ok(hr == S_OK, "get_DisallowStartOnRemoteAppSession error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "got %d\n", vbool);
    vbool = 0xdead;
    hr = ITaskSettings2_get_UseUnifiedSchedulingEngine(settings_v2, &vbool);
    ok(hr == S_OK, "get_UseUnifiedSchedulingEngine error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "got %d\n", vbool);
    vbool = 0xdead;
    hr = ITaskSettings3_get_Volatile(settings, &vbool);
    ok(hr == S_OK, "get_Volatile error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "got %d\n", vbool);
    maintenance = (IMaintenanceSettings *)0xdeadbeef;
    hr = ITaskSettings3_get_MaintenanceSettings(settings, &maintenance);
    ok(hr == S_OK, "get_MaintenanceSettings error %#lx\n", hr);
    ok(maintenance == NULL, "got %p\n", maintenance);

    hr = ITaskSettings2_put_DisallowStartOnRemoteAppSession(settings_v2, VARIANT_TRUE);
    ok(hr == S_OK, "put_DisallowStartOnRemoteAppSession error %#lx\n", hr);
    vbool = VARIANT_FALSE;
    hr = ITaskSettings3_get_DisallowStartOnRemoteAppSession(settings, &vbool);
    ok(hr == S_OK, "get_DisallowStartOnRemoteAppSession error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "got %d\n", vbool);
    hr = ITaskSettings3_get_Compatibility(settings, &compat);
    ok(hr == S_OK, "get_Compatibility error %#lx\n", hr);
    ok(compat == TASK_COMPATIBILITY_V2_1, "got compatibility %d\n", compat);
    ok(xml_contains(taskdef, L"<Task version=\"1.3\""), "wrong task version\n");
    ok(xml_contains(taskdef, L"<DisallowStartOnRemoteAppSession>true</DisallowStartOnRemoteAppSession>"),
       "DisallowStartOnRemoteAppSession is not in the XML\n");

    hr = ITaskSettings3_put_UseUnifiedSchedulingEngine(settings, VARIANT_TRUE);
    ok(hr == S_OK, "put_UseUnifiedSchedulingEngine error %#lx\n", hr);
    ok(xml_contains(taskdef, L"<UseUnifiedSchedulingEngine>true</UseUnifiedSchedulingEngine>"),
       "UseUnifiedSchedulingEngine is not in the XML\n");

    hr = ITaskSettings3_put_Volatile(settings, VARIANT_FALSE);
    ok(hr == S_OK, "put_Volatile error %#lx\n", hr);
    hr = ITaskSettings3_get_Compatibility(settings, &compat);
    ok(hr == S_OK, "get_Compatibility error %#lx\n", hr);
    ok(compat == TASK_COMPATIBILITY_V2_2, "got compatibility %d\n", compat);
    ok(xml_contains(taskdef, L"<Task version=\"1.4\""), "wrong task version\n");
    hr = ITaskSettings3_put_Volatile(settings, VARIANT_TRUE);
    ok(hr == S_OK, "put_Volatile error %#lx\n", hr);
    ok(xml_contains(taskdef, L"<Volatile>true</Volatile>"), "Volatile is not in the XML\n");

    hr = ITaskSettings3_CreateMaintenanceSettings(settings, &maintenance);
    ok(hr == S_OK, "CreateMaintenanceSettings error %#lx\n", hr);
    check_typeinfo((IDispatch *)maintenance, &IID_IMaintenanceSettings);
    hr = ITaskSettings3_get_MaintenanceSettings(settings, &maintenance2);
    ok(hr == S_OK, "get_MaintenanceSettings error %#lx\n", hr);
    ok(maintenance2 == maintenance, "got %p, expected %p\n", maintenance2, maintenance);
    IMaintenanceSettings_Release(maintenance2);
    str = (BSTR)0xdeadbeef;
    hr = IMaintenanceSettings_get_Period(maintenance, &str);
    ok(hr == S_OK, "get_Period error %#lx\n", hr);
    ok(str == NULL, "got %s\n", wine_dbgstr_w(str));
    str = (BSTR)0xdeadbeef;
    hr = IMaintenanceSettings_get_Deadline(maintenance, &str);
    ok(hr == S_OK, "get_Deadline error %#lx\n", hr);
    ok(str == NULL, "got %s\n", wine_dbgstr_w(str));
    vbool = 0xdead;
    hr = IMaintenanceSettings_get_Exclusive(maintenance, &vbool);
    ok(hr == S_OK, "get_Exclusive error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "got %d\n", vbool);
    ok(xml_contains(taskdef, L"<Exclusive>false</Exclusive>"), "Exclusive is not in the XML\n");
    hr = IMaintenanceSettings_put_Period(maintenance, (BSTR)L"P2D");
    ok(hr == S_OK, "put_Period error %#lx\n", hr);
    hr = IMaintenanceSettings_put_Deadline(maintenance, (BSTR)L"P14D");
    ok(hr == S_OK, "put_Deadline error %#lx\n", hr);
    hr = IMaintenanceSettings_put_Exclusive(maintenance, VARIANT_TRUE);
    ok(hr == S_OK, "put_Exclusive error %#lx\n", hr);
    ok(xml_contains(taskdef, L"<Period>P2D</Period>"), "Period is not in the XML\n");
    ok(xml_contains(taskdef, L"<Deadline>P14D</Deadline>"), "Deadline is not in the XML\n");
    ok(xml_contains(taskdef, L"<Exclusive>true</Exclusive>"), "Exclusive is not in the XML\n");

    hr = IPrincipal_QueryInterface(principal, &IID_IPrincipal2, (void **)&principal2);
    ok(hr == S_OK, "QueryInterface(IPrincipal2) error %#lx\n", hr);
    check_typeinfo((IDispatch *)principal2, &IID_IPrincipal2);
    hr = IPrincipal2_get_ProcessTokenSidType(principal2, NULL);
    ok(hr == E_POINTER, "get_ProcessTokenSidType error %#lx\n", hr);
    sid_type = 0xdead;
    hr = IPrincipal2_get_ProcessTokenSidType(principal2, &sid_type);
    ok(hr == S_OK, "get_ProcessTokenSidType error %#lx\n", hr);
    ok(sid_type == TASK_PROCESSTOKENSID_DEFAULT, "got %d\n", sid_type);
    hr = IPrincipal2_get_RequiredPrivilegeCount(principal2, NULL);
    ok(hr == E_POINTER, "get_RequiredPrivilegeCount error %#lx\n", hr);
    count = 0xdead;
    hr = IPrincipal2_get_RequiredPrivilegeCount(principal2, &count);
    ok(hr == S_OK, "get_RequiredPrivilegeCount error %#lx\n", hr);
    ok(count == 0, "got %ld\n", count);
    hr = IPrincipal2_get_RequiredPrivilege(principal2, 1, &str);
    ok(hr == E_INVALIDARG, "get_RequiredPrivilege error %#lx\n", hr);

    hr = IPrincipal2_AddRequiredPrivilege(principal2, NULL);
    ok(hr == E_POINTER, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"");
    ok(hr == E_INVALIDARG, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"NotAPrivilege");
    ok(hr == E_INVALIDARG, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"sebackupprivilege");
    ok(hr == E_INVALIDARG, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"SeBackupPrivilege");
    ok(hr == S_OK, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"SeRestorePrivilege");
    ok(hr == S_OK, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_AddRequiredPrivilege(principal2, (BSTR)L"SeBackupPrivilege");
    ok(hr == S_OK, "AddRequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_get_RequiredPrivilegeCount(principal2, &count);
    ok(hr == S_OK, "get_RequiredPrivilegeCount error %#lx\n", hr);
    ok(count == 3, "got %ld\n", count);
    hr = IPrincipal2_get_RequiredPrivilege(principal2, 0, &str);
    ok(hr == E_INVALIDARG, "get_RequiredPrivilege error %#lx\n", hr);
    hr = IPrincipal2_get_RequiredPrivilege(principal2, 4, &str);
    ok(hr == E_INVALIDARG, "get_RequiredPrivilege error %#lx\n", hr);
    str = NULL;
    hr = IPrincipal2_get_RequiredPrivilege(principal2, 2, &str);
    ok(hr == S_OK, "get_RequiredPrivilege error %#lx\n", hr);
    ok(str && !lstrcmpW(str, L"SeRestorePrivilege"), "got %s\n", wine_dbgstr_w(str));
    SysFreeString(str);
    ok(xml_contains(taskdef, L"<Privilege>SeBackupPrivilege</Privilege>"), "RequiredPrivileges is not in the XML\n");

    hr = IPrincipal2_put_ProcessTokenSidType(principal2, 7);
    ok(hr == S_OK, "put_ProcessTokenSidType error %#lx\n", hr);
    hr = IPrincipal2_get_ProcessTokenSidType(principal2, &sid_type);
    ok(hr == S_OK, "get_ProcessTokenSidType error %#lx\n", hr);
    ok(sid_type == 7, "got %d\n", sid_type);
    xml = (BSTR)0xdeadbeef;
    hr = ITaskDefinition_get_XmlText(taskdef, &xml);
    ok(hr == E_INVALIDARG, "get_XmlText error %#lx\n", hr);
    hr = IPrincipal2_put_ProcessTokenSidType(principal2, TASK_PROCESSTOKENSID_DEFAULT);
    ok(hr == S_OK, "put_ProcessTokenSidType error %#lx\n", hr);
    ok(!xml_contains(taskdef, L"<ProcessTokenSidType>"), "ProcessTokenSidType is in the XML\n");
    hr = IPrincipal2_put_ProcessTokenSidType(principal2, TASK_PROCESSTOKENSID_UNRESTRICTED);
    ok(hr == S_OK, "put_ProcessTokenSidType error %#lx\n", hr);
    ok(xml_contains(taskdef, L"<ProcessTokenSidType>Unrestricted</ProcessTokenSidType>"),
       "ProcessTokenSidType is not in the XML\n");

    vbool = 0xdead;
    hr = IExecAction2_get_HideAppWindow(exec_action, &vbool);
    ok(hr == S_OK, "get_HideAppWindow error %#lx\n", hr);
    ok(vbool == VARIANT_FALSE, "got %d\n", vbool);
    hr = IExecAction2_put_HideAppWindow(exec_action, VARIANT_TRUE);
    ok(hr == S_OK, "put_HideAppWindow error %#lx\n", hr);
    ok(xml_contains(taskdef, L"<HideAppWindow>true</HideAppWindow>"), "HideAppWindow is not in the XML\n");
    ok(xml_contains(taskdef, L"<Task version=\"1.6\""), "wrong task version\n");

    taskdef2 = new_task(service, &settings2, &principal_2, &exec_action2);
    IExecAction2_Release(exec_action2);
    IPrincipal_Release(principal_2);
    hr = ITaskSettings3_put_Compatibility(settings2, TASK_COMPATIBILITY_V2_3);
    ok(hr == S_OK, "put_Compatibility error %#lx\n", hr);
    ok(xml_contains(taskdef2, L"<Task version=\"1.5\""), "wrong task version\n");
    ITaskSettings3_Release(settings2);

    xml = SysAllocString(xml_v2_interfaces);
    hr = ITaskDefinition_put_XmlText(taskdef2, xml);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);
    SysFreeString(xml);

    hr = ITaskDefinition_get_Settings(taskdef2, (ITaskSettings **)&settings2);
    ok(hr == S_OK, "get_Settings error %#lx\n", hr);
    vbool = VARIANT_FALSE;
    hr = ITaskSettings3_get_Volatile(settings2, &vbool);
    ok(hr == S_OK, "get_Volatile error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "got %d\n", vbool);
    vbool = VARIANT_FALSE;
    hr = ITaskSettings3_get_DisallowStartOnRemoteAppSession(settings2, &vbool);
    ok(hr == S_OK, "get_DisallowStartOnRemoteAppSession error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "got %d\n", vbool);
    maintenance2 = NULL;
    hr = ITaskSettings3_get_MaintenanceSettings(settings2, &maintenance2);
    ok(hr == S_OK, "get_MaintenanceSettings error %#lx\n", hr);
    ok(maintenance2 != NULL, "got NULL maintenance settings\n");
    if (maintenance2)
    {
        str = NULL;
        hr = IMaintenanceSettings_get_Deadline(maintenance2, &str);
        ok(hr == S_OK, "get_Deadline error %#lx\n", hr);
        ok(str && !lstrcmpW(str, L"P14D"), "got %s\n", wine_dbgstr_w(str));
        SysFreeString(str);
        IMaintenanceSettings_Release(maintenance2);
    }
    hr = ITaskSettings3_get_Compatibility(settings2, &compat);
    ok(hr == S_OK, "get_Compatibility error %#lx\n", hr);
    ok(compat == TASK_COMPATIBILITY_V2_4, "got compatibility %d\n", compat);
    ITaskSettings3_Release(settings2);

    hr = ITaskDefinition_get_Principal(taskdef2, &principal_2);
    ok(hr == S_OK, "get_Principal error %#lx\n", hr);
    hr = IPrincipal_QueryInterface(principal_2, &IID_IPrincipal2, (void **)&principal2_2);
    ok(hr == S_OK, "QueryInterface(IPrincipal2) error %#lx\n", hr);
    hr = IPrincipal2_get_ProcessTokenSidType(principal2_2, &sid_type);
    ok(hr == S_OK, "get_ProcessTokenSidType error %#lx\n", hr);
    ok(sid_type == TASK_PROCESSTOKENSID_UNRESTRICTED, "got %d\n", sid_type);
    hr = IPrincipal2_get_RequiredPrivilegeCount(principal2_2, &count);
    ok(hr == S_OK, "get_RequiredPrivilegeCount error %#lx\n", hr);
    ok(count == 2, "got %ld\n", count);
    IPrincipal2_Release(principal2_2);
    IPrincipal_Release(principal_2);

    hr = ITaskDefinition_get_Actions(taskdef2, &actions);
    ok(hr == S_OK, "get_Actions error %#lx\n", hr);
    hr = IActionCollection_get_Item(actions, 1, &action);
    ok(hr == S_OK, "get_Item error %#lx\n", hr);
    hr = IAction_QueryInterface(action, &IID_IExecAction2, (void **)&exec_action2);
    ok(hr == S_OK, "QueryInterface(IExecAction2) error %#lx\n", hr);
    vbool = VARIANT_FALSE;
    hr = IExecAction2_get_HideAppWindow(exec_action2, &vbool);
    ok(hr == S_OK, "get_HideAppWindow error %#lx\n", hr);
    ok(vbool == VARIANT_TRUE, "got %d\n", vbool);
    IExecAction2_Release(exec_action2);
    IAction_Release(action);
    IActionCollection_Release(actions);
    ITaskDefinition_Release(taskdef2);

    IMaintenanceSettings_Release(maintenance);
    IPrincipal2_Release(principal2);
    IExecAction2_Release(exec_action);
    ITaskSettings2_Release(settings_v2);
    ITaskSettings3_Release(settings);
    IPrincipal_Release(principal);
    ITaskDefinition_Release(taskdef);
    ITaskService_Release(service);
}

static ITaskDefinition *new_trigger_task(ITaskService *service)
{
    ITaskSettings3 *settings;
    IExecAction2 *exec_action;
    IPrincipal *principal;
    ITaskDefinition *taskdef;

    taskdef = new_task(service, &settings, &principal, &exec_action);
    ITaskSettings3_Release(settings);
    IPrincipal_Release(principal);
    IExecAction2_Release(exec_action);
    return taskdef;
}

static ITrigger *create_trigger(ITaskDefinition *taskdef, TASK_TRIGGER_TYPE2 type, const IID *iid, void **specific)
{
    ITriggerCollection *triggers;
    TASK_TRIGGER_TYPE2 got;
    ITrigger *trigger = NULL;
    HRESULT hr;

    *specific = NULL;
    hr = ITaskDefinition_get_Triggers(taskdef, &triggers);
    ok(hr == S_OK, "get_Triggers error %#lx\n", hr);
    if (hr != S_OK) return NULL;
    hr = ITriggerCollection_Create(triggers, type, &trigger);
    ok(hr == S_OK, "Create(%d) error %#lx\n", type, hr);
    ITriggerCollection_Release(triggers);
    if (hr != S_OK) return NULL;

    got = 0xdead;
    hr = ITrigger_get_Type(trigger, &got);
    ok(hr == S_OK, "get_Type error %#lx\n", hr);
    ok(got == type, "got type %d, expected %d\n", got, type);
    hr = ITrigger_QueryInterface(trigger, iid, specific);
    ok(hr == S_OK, "type %d: QueryInterface(%s) error %#lx\n", type, wine_dbgstr_guid(iid), hr);
    if (hr == S_OK)
        ok(*specific == (void *)trigger, "type %d: the specific interface is a different object\n", type);
    return trigger;
}

static BOOL get_trigger(ITaskDefinition *taskdef, LONG index, TASK_TRIGGER_TYPE2 type, const IID *iid,
                       void **specific)
{
    ITriggerCollection *triggers;
    TASK_TRIGGER_TYPE2 got;
    ITrigger *trigger = NULL;
    HRESULT hr;

    *specific = NULL;
    hr = ITaskDefinition_get_Triggers(taskdef, &triggers);
    ok(hr == S_OK, "get_Triggers error %#lx\n", hr);
    if (hr != S_OK) return FALSE;
    hr = ITriggerCollection_get_Item(triggers, index, &trigger);
    ok(hr == S_OK, "get_Item(%ld) error %#lx\n", index, hr);
    ITriggerCollection_Release(triggers);
    if (hr != S_OK) return FALSE;

    got = 0xdead;
    hr = ITrigger_get_Type(trigger, &got);
    ok(hr == S_OK, "get_Type error %#lx\n", hr);
    ok(got == type, "trigger %ld: got type %d, expected %d\n", index, got, type);
    hr = ITrigger_QueryInterface(trigger, iid, specific);
    ok(hr == S_OK, "trigger %ld: QueryInterface(%s) error %#lx\n", index, wine_dbgstr_guid(iid), hr);
    ITrigger_Release(trigger);
    return hr == S_OK;
}

static void check_bstr(HRESULT hr, BSTR value, const WCHAR *expected, const char *name)
{
    ok(hr == S_OK, "%s: error %#lx\n", name, hr);
    if (!expected)
        ok(value == NULL, "%s: got %s, expected NULL\n", name, wine_dbgstr_w(value));
    else
        ok(value && !wcscmp(value, expected), "%s: got %s, expected %s\n", name, wine_dbgstr_w(value),
           wine_dbgstr_w(expected));
    SysFreeString(value);
}

static const WCHAR trigger_start[] = L"2030-01-02T03:04:05";
static const WCHAR event_query[] =
    L"<QueryList><Query Id=\"0\" Path=\"System\"><Select Path=\"System\">*</Select></Query></QueryList>";

static void check_trigger_values(ITaskDefinition *taskdef)
{
    ISessionStateChangeTrigger *session;
    ITaskNamedValueCollection *values;
    IMonthlyDOWTrigger *monthly_dow;
    ITaskNamedValuePair *pair;
    IMonthlyTrigger *monthly;
    IWeeklyTrigger *weekly;
    IEventTrigger *event;
    IBootTrigger *boot;
    IIdleTrigger *idle;
    ITimeTrigger *time;
    TASK_SESSION_STATE_CHANGE_TYPE state;
    VARIANT_BOOL bval;
    LONG lval;
    short sval;
    HRESULT hr;
    BSTR str;

    if (get_trigger(taskdef, 1, TASK_TRIGGER_TIME, &IID_ITimeTrigger, (void **)&time))
    {
        str = NULL;
        hr = ITimeTrigger_get_StartBoundary(time, &str);
        check_bstr(hr, str, trigger_start, "ITimeTrigger StartBoundary");
        str = NULL;
        hr = ITimeTrigger_get_RandomDelay(time, &str);
        check_bstr(hr, str, L"PT5M", "ITimeTrigger RandomDelay");
        ITimeTrigger_Release(time);
    }

    if (get_trigger(taskdef, 2, TASK_TRIGGER_WEEKLY, &IID_IWeeklyTrigger, (void **)&weekly))
    {
        sval = 0;
        hr = IWeeklyTrigger_get_DaysOfWeek(weekly, &sval);
        ok(hr == S_OK && sval == 0x22, "IWeeklyTrigger DaysOfWeek: %#lx, %#x\n", hr, sval);
        sval = 0;
        hr = IWeeklyTrigger_get_WeeksInterval(weekly, &sval);
        ok(hr == S_OK && sval == 2, "IWeeklyTrigger WeeksInterval: %#lx, %d\n", hr, sval);
        str = NULL;
        hr = IWeeklyTrigger_get_RandomDelay(weekly, &str);
        check_bstr(hr, str, L"PT1H", "IWeeklyTrigger RandomDelay");
        IWeeklyTrigger_Release(weekly);
    }

    if (get_trigger(taskdef, 3, TASK_TRIGGER_MONTHLY, &IID_IMonthlyTrigger, (void **)&monthly))
    {
        lval = 0;
        hr = IMonthlyTrigger_get_DaysOfMonth(monthly, &lval);
        ok(hr == S_OK && lval == 0x4001, "IMonthlyTrigger DaysOfMonth: %#lx, %#lx\n", hr, lval);
        sval = 0;
        hr = IMonthlyTrigger_get_MonthsOfYear(monthly, &sval);
        ok(hr == S_OK && sval == 0x81, "IMonthlyTrigger MonthsOfYear: %#lx, %#x\n", hr, sval);
        bval = VARIANT_FALSE;
        hr = IMonthlyTrigger_get_RunOnLastDayOfMonth(monthly, &bval);
        ok(hr == S_OK && bval == VARIANT_TRUE, "IMonthlyTrigger RunOnLastDayOfMonth: %#lx, %d\n", hr, bval);
        IMonthlyTrigger_Release(monthly);
    }

    if (get_trigger(taskdef, 4, TASK_TRIGGER_MONTHLYDOW, &IID_IMonthlyDOWTrigger, (void **)&monthly_dow))
    {
        sval = 0;
        hr = IMonthlyDOWTrigger_get_DaysOfWeek(monthly_dow, &sval);
        ok(hr == S_OK && sval == 0x4, "IMonthlyDOWTrigger DaysOfWeek: %#lx, %#x\n", hr, sval);
        sval = 0;
        hr = IMonthlyDOWTrigger_get_WeeksOfMonth(monthly_dow, &sval);
        ok(hr == S_OK && sval == 0x3, "IMonthlyDOWTrigger WeeksOfMonth: %#lx, %#x\n", hr, sval);
        sval = 0;
        hr = IMonthlyDOWTrigger_get_MonthsOfYear(monthly_dow, &sval);
        ok(hr == S_OK && sval == 0xfff, "IMonthlyDOWTrigger MonthsOfYear: %#lx, %#x\n", hr, sval);
        bval = VARIANT_FALSE;
        hr = IMonthlyDOWTrigger_get_RunOnLastWeekOfMonth(monthly_dow, &bval);
        ok(hr == S_OK && bval == VARIANT_TRUE, "IMonthlyDOWTrigger RunOnLastWeekOfMonth: %#lx, %d\n", hr, bval);
        IMonthlyDOWTrigger_Release(monthly_dow);
    }

    if (get_trigger(taskdef, 5, TASK_TRIGGER_IDLE, &IID_IIdleTrigger, (void **)&idle))
    {
        bval = VARIANT_TRUE;
        hr = IIdleTrigger_get_Enabled(idle, &bval);
        ok(hr == S_OK && bval == VARIANT_FALSE, "IIdleTrigger Enabled: %#lx, %d\n", hr, bval);
        IIdleTrigger_Release(idle);
    }

    if (get_trigger(taskdef, 6, TASK_TRIGGER_BOOT, &IID_IBootTrigger, (void **)&boot))
    {
        str = NULL;
        hr = IBootTrigger_get_Delay(boot, &str);
        check_bstr(hr, str, L"PT30S", "IBootTrigger Delay");
        IBootTrigger_Release(boot);
    }

    if (get_trigger(taskdef, 7, TASK_TRIGGER_EVENT, &IID_IEventTrigger, (void **)&event))
    {
        str = NULL;
        hr = IEventTrigger_get_Subscription(event, &str);
        check_bstr(hr, str, event_query, "IEventTrigger Subscription");
        str = NULL;
        hr = IEventTrigger_get_Delay(event, &str);
        check_bstr(hr, str, L"PT1M", "IEventTrigger Delay");
        values = NULL;
        hr = IEventTrigger_get_ValueQueries(event, &values);
        ok(hr == S_OK && values != NULL, "IEventTrigger ValueQueries: %#lx, %p\n", hr, values);
        if (values)
        {
            lval = 0;
            hr = ITaskNamedValueCollection_get_Count(values, &lval);
            ok(hr == S_OK && lval == 1, "ValueQueries Count: %#lx, %ld\n", hr, lval);
            pair = NULL;
            hr = ITaskNamedValueCollection_get_Item(values, 1, &pair);
            ok(hr == S_OK, "ValueQueries get_Item error %#lx\n", hr);
            if (pair)
            {
                str = NULL;
                hr = ITaskNamedValuePair_get_Name(pair, &str);
                check_bstr(hr, str, L"EventId", "ValueQueries Name");
                str = NULL;
                hr = ITaskNamedValuePair_get_Value(pair, &str);
                check_bstr(hr, str, L"Event/System/EventID", "ValueQueries Value");
                ITaskNamedValuePair_Release(pair);
            }
            ITaskNamedValueCollection_Release(values);
        }
        IEventTrigger_Release(event);
    }

    if (get_trigger(taskdef, 8, TASK_TRIGGER_SESSION_STATE_CHANGE, &IID_ISessionStateChangeTrigger,
                    (void **)&session))
    {
        str = NULL;
        hr = ISessionStateChangeTrigger_get_Delay(session, &str);
        check_bstr(hr, str, L"PT2M", "ISessionStateChangeTrigger Delay");
        state = 0;
        hr = ISessionStateChangeTrigger_get_StateChange(session, &state);
        ok(hr == S_OK && state == TASK_SESSION_LOCK, "ISessionStateChangeTrigger StateChange: %#lx, %d\n", hr,
           state);
        ISessionStateChangeTrigger_Release(session);
    }
}

static void test_trigger_types(void)
{
    ISessionStateChangeTrigger *session;
    ITaskNamedValueCollection *values;
    IMonthlyDOWTrigger *monthly_dow;
    ITaskDefinition *taskdef, *taskdef2;
    ITaskNamedValuePair *pair;
    IMonthlyTrigger *monthly;
    IWeeklyTrigger *weekly;
    IEventTrigger *event;
    IBootTrigger *boot;
    IIdleTrigger *idle;
    ITimeTrigger *time;
    ITaskService *service;
    ITrigger *trigger;
    TASK_SESSION_STATE_CHANGE_TYPE state;
    VARIANT v_null;
    VARIANT_BOOL bval;
    LONG lval;
    short sval;
    HRESULT hr;
    BSTR str, xml;

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    ok(hr == S_OK, "CoCreateInstance error %#lx\n", hr);
    if (hr != S_OK) return;
    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);

    taskdef = new_trigger_task(service);

    trigger = create_trigger(taskdef, TASK_TRIGGER_TIME, &IID_ITimeTrigger, (void **)&time);
    if (time)
    {
        str = (BSTR)0xdead;
        hr = ITimeTrigger_get_RandomDelay(time, &str);
        check_bstr(hr, str, NULL, "default ITimeTrigger RandomDelay");
        hr = ITimeTrigger_put_StartBoundary(time, (BSTR)trigger_start);
        ok(hr == S_OK, "put_StartBoundary error %#lx\n", hr);
        hr = ITimeTrigger_put_RandomDelay(time, (BSTR)L"PT5M");
        ok(hr == S_OK, "put_RandomDelay error %#lx\n", hr);
        ITimeTrigger_Release(time);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_WEEKLY, &IID_IWeeklyTrigger, (void **)&weekly);
    if (weekly)
    {
        sval = 0x7ead;
        hr = IWeeklyTrigger_get_DaysOfWeek(weekly, &sval);
        ok(hr == S_OK && sval == 0, "default IWeeklyTrigger DaysOfWeek: %#lx, %#x\n", hr, sval);
        sval = 0x7ead;
        hr = IWeeklyTrigger_get_WeeksInterval(weekly, &sval);
        ok(hr == S_OK && sval == 1, "default IWeeklyTrigger WeeksInterval: %#lx, %d\n", hr, sval);
        hr = IWeeklyTrigger_put_StartBoundary(weekly, (BSTR)trigger_start);
        ok(hr == S_OK, "put_StartBoundary error %#lx\n", hr);
        hr = IWeeklyTrigger_put_DaysOfWeek(weekly, 0x22);
        ok(hr == S_OK, "put_DaysOfWeek error %#lx\n", hr);
        hr = IWeeklyTrigger_put_WeeksInterval(weekly, 2);
        ok(hr == S_OK, "put_WeeksInterval error %#lx\n", hr);
        hr = IWeeklyTrigger_put_RandomDelay(weekly, (BSTR)L"PT1H");
        ok(hr == S_OK, "put_RandomDelay error %#lx\n", hr);
        IWeeklyTrigger_Release(weekly);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_MONTHLY, &IID_IMonthlyTrigger, (void **)&monthly);
    if (monthly)
    {
        lval = 0xdead;
        hr = IMonthlyTrigger_get_DaysOfMonth(monthly, &lval);
        ok(hr == S_OK && lval == 0, "default IMonthlyTrigger DaysOfMonth: %#lx, %#lx\n", hr, lval);
        sval = 0x7ead;
        hr = IMonthlyTrigger_get_MonthsOfYear(monthly, &sval);
        ok(hr == S_OK && sval == 0xfff, "default IMonthlyTrigger MonthsOfYear: %#lx, %#x\n", hr, sval);
        bval = 0x7ead;
        hr = IMonthlyTrigger_get_RunOnLastDayOfMonth(monthly, &bval);
        ok(hr == S_OK && bval == VARIANT_FALSE, "default IMonthlyTrigger RunOnLastDayOfMonth: %#lx, %d\n", hr, bval);
        hr = IMonthlyTrigger_put_StartBoundary(monthly, (BSTR)trigger_start);
        ok(hr == S_OK, "put_StartBoundary error %#lx\n", hr);
        hr = IMonthlyTrigger_put_DaysOfMonth(monthly, 0x4001);
        ok(hr == S_OK, "put_DaysOfMonth error %#lx\n", hr);
        hr = IMonthlyTrigger_put_MonthsOfYear(monthly, 0x81);
        ok(hr == S_OK, "put_MonthsOfYear error %#lx\n", hr);
        hr = IMonthlyTrigger_put_RunOnLastDayOfMonth(monthly, VARIANT_TRUE);
        ok(hr == S_OK, "put_RunOnLastDayOfMonth error %#lx\n", hr);
        IMonthlyTrigger_Release(monthly);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_MONTHLYDOW, &IID_IMonthlyDOWTrigger, (void **)&monthly_dow);
    if (monthly_dow)
    {
        sval = 0x7ead;
        hr = IMonthlyDOWTrigger_get_DaysOfWeek(monthly_dow, &sval);
        ok(hr == S_OK && sval == 1, "default IMonthlyDOWTrigger DaysOfWeek: %#lx, %#x\n", hr, sval);
        sval = 0x7ead;
        hr = IMonthlyDOWTrigger_get_WeeksOfMonth(monthly_dow, &sval);
        ok(hr == S_OK && sval == 1, "default IMonthlyDOWTrigger WeeksOfMonth: %#lx, %#x\n", hr, sval);
        sval = 0x7ead;
        hr = IMonthlyDOWTrigger_get_MonthsOfYear(monthly_dow, &sval);
        ok(hr == S_OK && sval == 1, "default IMonthlyDOWTrigger MonthsOfYear: %#lx, %#x\n", hr, sval);
        bval = 0x7ead;
        hr = IMonthlyDOWTrigger_get_RunOnLastWeekOfMonth(monthly_dow, &bval);
        ok(hr == S_OK && bval == VARIANT_FALSE, "default IMonthlyDOWTrigger RunOnLastWeekOfMonth: %#lx, %d\n",
           hr, bval);
        hr = IMonthlyDOWTrigger_put_StartBoundary(monthly_dow, (BSTR)trigger_start);
        ok(hr == S_OK, "put_StartBoundary error %#lx\n", hr);
        hr = IMonthlyDOWTrigger_put_DaysOfWeek(monthly_dow, 0x4);
        ok(hr == S_OK, "put_DaysOfWeek error %#lx\n", hr);
        hr = IMonthlyDOWTrigger_put_WeeksOfMonth(monthly_dow, 0x3);
        ok(hr == S_OK, "put_WeeksOfMonth error %#lx\n", hr);
        hr = IMonthlyDOWTrigger_put_MonthsOfYear(monthly_dow, 0xfff);
        ok(hr == S_OK, "put_MonthsOfYear error %#lx\n", hr);
        hr = IMonthlyDOWTrigger_put_RunOnLastWeekOfMonth(monthly_dow, VARIANT_TRUE);
        ok(hr == S_OK, "put_RunOnLastWeekOfMonth error %#lx\n", hr);
        IMonthlyDOWTrigger_Release(monthly_dow);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_IDLE, &IID_IIdleTrigger, (void **)&idle);
    if (idle)
    {
        bval = 0x7ead;
        hr = IIdleTrigger_get_Enabled(idle, &bval);
        ok(hr == S_OK && bval == VARIANT_TRUE, "default IIdleTrigger Enabled: %#lx, %d\n", hr, bval);
        hr = IIdleTrigger_put_Enabled(idle, VARIANT_FALSE);
        ok(hr == S_OK, "put_Enabled error %#lx\n", hr);
        IIdleTrigger_Release(idle);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_BOOT, &IID_IBootTrigger, (void **)&boot);
    if (boot)
    {
        str = (BSTR)0xdead;
        hr = IBootTrigger_get_Delay(boot, &str);
        check_bstr(hr, str, NULL, "default IBootTrigger Delay");
        hr = IBootTrigger_put_Delay(boot, (BSTR)L"PT30S");
        ok(hr == S_OK, "put_Delay error %#lx\n", hr);
        IBootTrigger_Release(boot);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_EVENT, &IID_IEventTrigger, (void **)&event);
    if (event)
    {
        str = (BSTR)0xdead;
        hr = IEventTrigger_get_Subscription(event, &str);
        check_bstr(hr, str, NULL, "default IEventTrigger Subscription");
        str = (BSTR)0xdead;
        hr = IEventTrigger_get_Delay(event, &str);
        check_bstr(hr, str, NULL, "default IEventTrigger Delay");
        hr = IEventTrigger_put_Subscription(event, (BSTR)event_query);
        ok(hr == S_OK, "put_Subscription error %#lx\n", hr);
        hr = IEventTrigger_put_Delay(event, (BSTR)L"PT1M");
        ok(hr == S_OK, "put_Delay error %#lx\n", hr);
        values = NULL;
        hr = IEventTrigger_get_ValueQueries(event, &values);
        ok(hr == S_OK && values != NULL, "default IEventTrigger ValueQueries: %#lx, %p\n", hr, values);
        if (values)
        {
            lval = 0xdead;
            hr = ITaskNamedValueCollection_get_Count(values, &lval);
            ok(hr == S_OK && lval == 0, "default ValueQueries Count: %#lx, %ld\n", hr, lval);
            pair = NULL;
            hr = ITaskNamedValueCollection_Create(values, (BSTR)L"EventId", (BSTR)L"Event/System/EventID", &pair);
            ok(hr == S_OK, "ValueQueries Create error %#lx\n", hr);
            if (pair) ITaskNamedValuePair_Release(pair);
            ITaskNamedValueCollection_Release(values);
        }
        IEventTrigger_Release(event);
    }
    if (trigger) ITrigger_Release(trigger);

    trigger = create_trigger(taskdef, TASK_TRIGGER_SESSION_STATE_CHANGE, &IID_ISessionStateChangeTrigger,
                             (void **)&session);
    if (session)
    {
        str = (BSTR)0xdead;
        hr = ISessionStateChangeTrigger_get_Delay(session, &str);
        check_bstr(hr, str, NULL, "default ISessionStateChangeTrigger Delay");
        str = (BSTR)0xdead;
        hr = ISessionStateChangeTrigger_get_UserId(session, &str);
        check_bstr(hr, str, NULL, "default ISessionStateChangeTrigger UserId");
        state = 0xdead;
        hr = ISessionStateChangeTrigger_get_StateChange(session, &state);
        ok(hr == S_OK && state == TASK_CONSOLE_CONNECT, "default ISessionStateChangeTrigger StateChange: %#lx, %d\n", hr, state);
        hr = ISessionStateChangeTrigger_put_Delay(session, (BSTR)L"PT2M");
        ok(hr == S_OK, "put_Delay error %#lx\n", hr);
        hr = ISessionStateChangeTrigger_put_StateChange(session, TASK_SESSION_LOCK);
        ok(hr == S_OK, "put_StateChange error %#lx\n", hr);
        ISessionStateChangeTrigger_Release(session);
    }
    if (trigger) ITrigger_Release(trigger);

    winetest_push_context("created");
    check_trigger_values(taskdef);
    winetest_pop_context();

    ok(xml_contains(taskdef, L"<TimeTrigger>"), "TimeTrigger is not in the XML\n");
    ok(xml_contains(taskdef, L"<RandomDelay>PT5M</RandomDelay>"), "the time RandomDelay is not in the XML\n");
    ok(xml_contains(taskdef, L"<ScheduleByWeek>"), "ScheduleByWeek is not in the XML\n");
    ok(xml_contains(taskdef, L"<WeeksInterval>2</WeeksInterval>"), "WeeksInterval is not in the XML\n");
    ok(xml_contains(taskdef, L"<ScheduleByMonth>"), "ScheduleByMonth is not in the XML\n");
    ok(xml_contains(taskdef, L"<Day>15</Day>"), "the day of month is not in the XML\n");
    ok(xml_contains(taskdef, L"<Day>Last</Day>"), "the last day of month is not in the XML\n");
    ok(xml_contains(taskdef, L"<ScheduleByMonthDayOfWeek>"), "ScheduleByMonthDayOfWeek is not in the XML\n");
    ok(xml_contains(taskdef, L"<Week>Last</Week>"), "the last week is not in the XML\n");
    ok(xml_contains(taskdef, L"<IdleTrigger>"), "IdleTrigger is not in the XML\n");
    ok(xml_contains(taskdef, L"<BootTrigger>"), "BootTrigger is not in the XML\n");
    ok(xml_contains(taskdef, L"<Delay>PT30S</Delay>"), "the boot Delay is not in the XML\n");
    ok(xml_contains(taskdef, L"<EventTrigger>"), "EventTrigger is not in the XML\n");
    ok(xml_contains(taskdef, L"<Value name=\"EventId\">Event/System/EventID</Value>"),
       "the value query is not in the XML\n");
    ok(xml_contains(taskdef, L"<SessionStateChangeTrigger>"), "SessionStateChangeTrigger is not in the XML\n");
    ok(xml_contains(taskdef, L"<StateChange>SessionLock</StateChange>"), "StateChange is not in the XML\n");

    xml = NULL;
    hr = ITaskDefinition_get_XmlText(taskdef, &xml);
    ok(hr == S_OK, "get_XmlText error %#lx\n", hr);
    hr = ITaskService_NewTask(service, 0, &taskdef2);
    ok(hr == S_OK, "NewTask error %#lx\n", hr);
    hr = ITaskDefinition_put_XmlText(taskdef2, xml);
    ok(hr == S_OK, "put_XmlText error %#lx\n", hr);
    if (xml && (hr != S_OK || winetest_debug > 1))
    {
        UINT i, len = SysStringLen(xml);

        for (i = 0; i < len; i += 100)
            trace("%s\n", wine_dbgstr_wn(xml + i, min(100, len - i)));
    }
    SysFreeString(xml);

    winetest_push_context("reloaded");
    check_trigger_values(taskdef2);
    winetest_pop_context();

    ITaskDefinition_Release(taskdef2);
    ITaskDefinition_Release(taskdef);
    ITaskService_Release(service);
}

#define HISTORY_CHILD_EXIT_CODE 3

typedef struct
{
    HANDLE mapping;
    DWORD *pid;
    HANDLE started;
    HANDLE release;
} history_sync;

static void run_history_child(void)
{
    HANDLE mapping, started, release;
    DWORD *pid;

    mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, L"winetest_run_history_pid");
    started = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"winetest_run_history_started");
    release = OpenEventW(SYNCHRONIZE, FALSE, L"winetest_run_history_release");
    if (!mapping || !started || !release)
        ExitProcess(GetLastError());
    pid = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(*pid));
    if (!pid)
        ExitProcess(GetLastError());
    *pid = GetCurrentProcessId();
    SetEvent(started);
    WaitForSingleObject(release, INFINITE);
    ExitProcess(HISTORY_CHILD_EXIT_CODE);
}

static BOOL init_history_sync(history_sync *sync)
{
    sync->mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(DWORD),
                                       L"winetest_run_history_pid");
    ok(sync->mapping != NULL, "CreateFileMapping error %lu\n", GetLastError());
    sync->pid = sync->mapping ? MapViewOfFile(sync->mapping, FILE_MAP_WRITE, 0, 0, sizeof(DWORD)) : NULL;
    sync->started = CreateEventW(NULL, TRUE, FALSE, L"winetest_run_history_started");
    ok(sync->started != NULL, "CreateEvent error %lu\n", GetLastError());
    sync->release = CreateEventW(NULL, TRUE, FALSE, L"winetest_run_history_release");
    ok(sync->release != NULL, "CreateEvent error %lu\n", GetLastError());
    return sync->pid && sync->started && sync->release;
}

static void free_history_sync(history_sync *sync)
{
    if (sync->pid) UnmapViewOfFile(sync->pid);
    if (sync->mapping) CloseHandle(sync->mapping);
    if (sync->started) CloseHandle(sync->started);
    if (sync->release) CloseHandle(sync->release);
}

static IRegisteredTask *register_history_task(ITaskFolder *root, const WCHAR *triggers)
{
    static const WCHAR head[] =
        L"<?xml version=\"1.0\"?>\n"
        L"<Task xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        L"  <Settings><MultipleInstancesPolicy>Parallel</MultipleInstancesPolicy></Settings>\n"
        L"  <Triggers>";
    IRegisteredTask *task = NULL;
    WCHAR xml[2048], self[MAX_PATH];
    VARIANT v_null;
    HRESULT hr;

    GetModuleFileNameW(NULL, self, ARRAY_SIZE(self));
    swprintf(xml, ARRAY_SIZE(xml),
             L"%s%s</Triggers>\n"
             L"  <Actions><Exec><Command>%s</Command><Arguments>scheduler history_child</Arguments></Exec></Actions>\n"
             L"</Task>\n", head, triggers, self);
    V_VT(&v_null) = VT_NULL;
    hr = ITaskFolder_RegisterTask(root, (BSTR)L"winetest_run_history", xml, TASK_CREATE_OR_UPDATE, v_null, v_null,
                                  TASK_LOGON_INTERACTIVE_TOKEN, v_null, &task);
    ok(hr == S_OK, "RegisterTask error %#lx\n", hr);
    return task;
}

static void check_not_run(IRegisteredTask *task)
{
    LONG value;
    DATE date;
    HRESULT hr;

    value = 0xdead;
    hr = IRegisteredTask_get_LastTaskResult(task, &value);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "get_LastTaskResult returned %#lx\n", hr);
    ok(value == SCHED_S_TASK_HAS_NOT_RUN, "got last result %#lx\n", value);
    hr = IRegisteredTask_get_LastRunTime(task, &date);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "get_LastRunTime returned %#lx\n", hr);
    value = 0xdead;
    hr = IRegisteredTask_get_NumberOfMissedRuns(task, &value);
    ok(hr == SCHED_S_TASK_HAS_NOT_RUN, "get_NumberOfMissedRuns returned %#lx\n", hr);
    ok(value == 0, "got %ld missed runs\n", value);
}

static void test_run_history_case(ITaskFolder *root, history_sync *sync, const WCHAR *triggers, HRESULT missed_hr)
{
    IRunningTask *running;
    IRegisteredTask *task;
    VARIANT v_null;
    DATE before, after, date;
    SYSTEMTIME st;
    HANDLE child;
    DWORD code, i;
    LONG value;
    HRESULT hr;

    winetest_push_context("%s", wine_dbgstr_w(triggers));
    V_VT(&v_null) = VT_NULL;
    task = register_history_task(root, triggers);
    if (!task)
    {
        winetest_pop_context();
        return;
    }
    check_not_run(task);

    ResetEvent(sync->started);
    ResetEvent(sync->release);
    *sync->pid = 0;
    GetLocalTime(&st);
    SystemTimeToVariantTime(&st, &before);
    running = NULL;
    hr = IRegisteredTask_Run(task, v_null, &running);
    ok(hr == S_OK, "Run error %#lx\n", hr);
    if (running) IRunningTask_Release(running);
    if (hr != S_OK)
    {
        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_history", 0);
        winetest_pop_context();
        return;
    }

    WaitForSingleObject(sync->started, INFINITE);
    child = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, *sync->pid);
    ok(child != NULL, "OpenProcess(%lu) error %lu\n", *sync->pid, GetLastError());

    value = 0xdead;
    hr = IRegisteredTask_get_LastTaskResult(task, &value);
    ok(hr == S_OK, "get_LastTaskResult while running returned %#lx\n", hr);
    ok(value == SCHED_S_TASK_RUNNING, "got last result while running %#lx\n", value);

    SetEvent(sync->release);
    if (child)
    {
        WaitForSingleObject(child, INFINITE);
        ok(GetExitCodeProcess(child, &code), "GetExitCodeProcess error %lu\n", GetLastError());
        ok(code == HISTORY_CHILD_EXIT_CODE, "child exited with %lu\n", code);
        CloseHandle(child);
    }

    /* Windows 11 reports SCHED_S_TASK_RUNNING or 0 until its service has recorded the exit code */
    value = 0xdead;
    hr = IRegisteredTask_get_LastTaskResult(task, &value);
    for (i = 0; i < 1000 && hr == S_OK && value != HISTORY_CHILD_EXIT_CODE; i++)
    {
        Sleep(10);
        hr = IRegisteredTask_get_LastTaskResult(task, &value);
    }
    ok(hr == S_OK, "get_LastTaskResult error %#lx\n", hr);
    ok(value == HISTORY_CHILD_EXIT_CODE, "got last result %#lx\n", value);

    GetLocalTime(&st);
    SystemTimeToVariantTime(&st, &after);
    date = 0.0;
    hr = IRegisteredTask_get_LastRunTime(task, &date);
    ok(hr == S_OK, "get_LastRunTime error %#lx\n", hr);
    ok(date >= before - 2.0 / (24 * 3600) && date <= after + 2.0 / (24 * 3600),
       "got last run time %f, expected between %f and %f\n", date, before, after);

    value = 0xdead;
    hr = IRegisteredTask_get_NumberOfMissedRuns(task, &value);
    ok(hr == missed_hr, "get_NumberOfMissedRuns returned %#lx\n", hr);
    ok(value == 0, "got %ld missed runs\n", value);
    IRegisteredTask_Release(task);

    task = register_history_task(root, triggers);
    if (task)
    {
        value = 0xdead;
        hr = IRegisteredTask_get_LastTaskResult(task, &value);
        ok(hr == S_OK, "updated task: get_LastTaskResult returned %#lx\n", hr);
        ok(value == HISTORY_CHILD_EXIT_CODE, "updated task: got last result %#lx\n", value);
        IRegisteredTask_Release(task);
    }

    hr = ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_history", 0);
    ok(hr == S_OK, "DeleteTask error %#lx\n", hr);
    task = register_history_task(root, triggers);
    if (task)
    {
        check_not_run(task);
        IRegisteredTask_Release(task);
        ITaskFolder_DeleteTask(root, (BSTR)L"winetest_run_history", 0);
    }
    winetest_pop_context();
}

static void test_run_history(void)
{
    history_sync sync = { 0 };
    ITaskService *service;
    ITaskFolder *root;
    VARIANT v_null;
    HRESULT hr;

    if (!init_history_sync(&sync))
    {
        free_history_sync(&sync);
        return;
    }

    hr = CoCreateInstance(&CLSID_TaskScheduler, NULL, CLSCTX_INPROC_SERVER, &IID_ITaskService, (void **)&service);
    ok(hr == S_OK, "CoCreateInstance error %#lx\n", hr);
    if (hr != S_OK)
    {
        free_history_sync(&sync);
        return;
    }
    V_VT(&v_null) = VT_NULL;
    hr = ITaskService_Connect(service, v_null, v_null, v_null, v_null);
    ok(hr == S_OK, "Connect error %#lx\n", hr);
    hr = ITaskService_GetFolder(service, (BSTR)L"\\", &root);
    ok(hr == S_OK, "GetFolder error %#lx\n", hr);
    if (hr == S_OK)
    {
        test_run_history_case(root, &sync, L"", SCHED_S_TASK_NOT_SCHEDULED);
        test_run_history_case(root, &sync, L"<IdleTrigger/>", SCHED_S_TASK_NOT_SCHEDULED);
        test_run_history_case(root, &sync, L"<TimeTrigger><StartBoundary>2035-01-01T10:00:00</StartBoundary>"
                              L"<Enabled>false</Enabled></TimeTrigger>", S_OK);
        test_run_history_case(root, &sync, L"<CalendarTrigger><StartBoundary>2035-01-01T10:00:00</StartBoundary>"
                              L"<ScheduleByDay><DaysInterval>1</DaysInterval></ScheduleByDay></CalendarTrigger>", S_OK);
        ITaskFolder_Release(root);
    }
    ITaskService_Release(service);
    free_history_sync(&sync);
}

START_TEST(scheduler)
{
    char **argv;
    int argc;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3 && !strcmp(argv[2], "history_child"))
    {
        run_history_child();
        return;
    }

    OleInitialize(NULL);

    test_Connect();
    test_GetFolder();
    test_FolderCollection();
    test_GetTask();
    test_TaskDefinition();
    test_get_Count_and_Item();
    test_dispatch();
    test_typelib();
    test_run_info();
    test_run_times();
    test_v2_interfaces();
    test_trigger_types();
    test_run_history();

    OleUninitialize();
}
