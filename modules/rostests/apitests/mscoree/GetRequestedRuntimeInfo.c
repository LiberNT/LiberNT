/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the buffer rules of GetRequestedRuntimeInfo
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winerror.h>
#include <strsafe.h>

#ifndef CLR_E_SHIM_RUNTIME
#define CLR_E_SHIM_RUNTIME ((HRESULT)0x80131700)
#endif

typedef HRESULT (WINAPI *PFN_GetRequestedRuntimeInfo)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD, DWORD, LPWSTR, DWORD,
                                                      DWORD *, LPWSTR, DWORD, DWORD *);

static PFN_GetRequestedRuntimeInfo pGetRequestedRuntimeInfo;

#define BUF_FILL 0xffff

static void fill_buffers(WCHAR *path, WCHAR *version)
{
    DWORD i;

    for (i = 0; i < MAX_PATH; i++)
        path[i] = version[i] = BUF_FILL;
}

static BOOL buffer_untouched(const WCHAR *buf, DWORD count)
{
    DWORD i;

    for (i = 0; i < count; i++)
        if (buf[i] != BUF_FILL) return FALSE;
    return TRUE;
}

static BOOL buffer_terminated(const WCHAR *buf, DWORD capacity)
{
    DWORD i;

    for (i = 0; i < capacity; i++)
        if (!buf[i]) return TRUE;
    return FALSE;
}

START_TEST(GetRequestedRuntimeInfo)
{
    static const WCHAR v4_0[] = L"v4.0.30319";
    static const WCHAR v4_0cap[] = L"V4.0.30319";
    WCHAR path[MAX_PATH], version[MAX_PATH], root[MAX_PATH];
    DWORD path_len, size, root_size, root_len, version_len;
    BOOL path_ok, version_ok;
    HRESULT hr;
    LONG res;
    HMODULE mscoree;

    mscoree = LoadLibraryW(L"mscoree.dll");
    ok(mscoree != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (!mscoree)
        return;

    pGetRequestedRuntimeInfo = (PFN_GetRequestedRuntimeInfo)GetProcAddress(mscoree, "GetRequestedRuntimeInfo");
    ok(pGetRequestedRuntimeInfo != NULL, "GetRequestedRuntimeInfo is not exported\n");
    if (!pGetRequestedRuntimeInfo)
        return;

    root_size = sizeof(root);
    res = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\.NETFramework", L"InstallRoot",
                       RRF_RT_REG_SZ, NULL, root, &root_size);
    if (res != ERROR_SUCCESS)
    {
        skip("No .NET install root: %ld\n", res);
        return;
    }
    root_len = lstrlenW(root) + 1;
    version_len = ARRAY_SIZE(v4_0);

    path_len = size = 0xdeadbeef;
    fill_buffers(path, version);
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, path, MAX_PATH, &path_len, version, MAX_PATH, &size);
    if (hr == CLR_E_SHIM_RUNTIME)
    {
        skip(".NET 4.0 runtime is not installed\n");
        return;
    }
    ok(hr == S_OK, "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);
    path_ok = buffer_terminated(path, MAX_PATH);
    version_ok = buffer_terminated(version, MAX_PATH);
    ok(path_ok, "path is not terminated\n");
    ok(version_ok, "version is not terminated\n");
    if (path_ok) ok(!wcscmp(path, root), "path is %s, expected %s\n", wine_dbgstr_w(path), wine_dbgstr_w(root));
    if (version_ok) ok(!wcscmp(version, v4_0), "version is %s\n", wine_dbgstr_w(version));

    path_len = size = 0xdeadbeef;
    fill_buffers(path, version);
    hr = pGetRequestedRuntimeInfo(NULL, v4_0cap, NULL, 0, 0, path, root_len, &path_len, version, version_len, &size);
    ok(hr == S_OK, "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);
    path_ok = buffer_terminated(path, root_len);
    version_ok = buffer_terminated(version, version_len);
    ok(path_ok, "path is not terminated within %lu characters\n", root_len);
    ok(version_ok, "version is not terminated within %lu characters\n", version_len);
    if (path_ok) ok(!wcscmp(path, root), "path is %s, expected %s\n", wine_dbgstr_w(path), wine_dbgstr_w(root));
    /* The case of the returned version depends on the installed runtime */
    if (version_ok) ok(!wcsicmp(version, v4_0), "version is %s\n", wine_dbgstr_w(version));

    path_len = size = 0xdeadbeef;
    fill_buffers(path, version);
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, path, root_len - 1, &path_len, version, version_len - 1, &size);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);
    ok(buffer_untouched(path, MAX_PATH), "path was written\n");
    ok(buffer_untouched(version, MAX_PATH), "version was written\n");

    path_len = size = 0xdeadbeef;
    fill_buffers(path, version);
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, path, 1, &path_len, version, MAX_PATH, &size);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);
    ok(buffer_untouched(path, MAX_PATH), "path was written\n");
    version_ok = buffer_terminated(version, MAX_PATH);
    ok(version_ok, "version is not terminated\n");
    if (version_ok) ok(!wcscmp(version, v4_0), "version is %s\n", wine_dbgstr_w(version));

    path_len = size = 0xdeadbeef;
    fill_buffers(path, version);
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, path, MAX_PATH, &path_len, version, 1, &size);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);
    path_ok = buffer_terminated(path, MAX_PATH);
    ok(path_ok, "path is not terminated\n");
    if (path_ok) ok(!wcscmp(path, root), "path is %s, expected %s\n", wine_dbgstr_w(path), wine_dbgstr_w(root));
    ok(buffer_untouched(version, MAX_PATH), "version was written\n");

    path_len = size = 0xdeadbeef;
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, NULL, MAX_PATH, &path_len, NULL, MAX_PATH, &size);
    ok(hr == S_OK, "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);

    path_len = size = 0xdeadbeef;
    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, NULL, 0, &path_len, NULL, 0, &size);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "GetRequestedRuntimeInfo returned %08lx\n", hr);
    ok(path_len == root_len, "path_len is %lu, expected %lu\n", path_len, root_len);
    ok(size == version_len, "size is %lu, expected %lu\n", size, version_len);

    hr = pGetRequestedRuntimeInfo(NULL, v4_0, NULL, 0, 0, NULL, 0, NULL, NULL, 0, NULL);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "GetRequestedRuntimeInfo returned %08lx\n", hr);
}
