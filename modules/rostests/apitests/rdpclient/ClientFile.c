/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the connection files and recent computers of the Remote Desktop client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlobj.h>
#include <freerdp/client/file.h>
#include "store.h"

static BOOL TemporaryFolder(WCHAR *folder, size_t count, const WCHAR *name)
{
    WCHAR temporary[MAX_PATH];
    if (!GetTempPathW(ARRAYSIZE(temporary), temporary))
        return FALSE;
    _snwprintf(folder, count, L"%lsrdpclient-%ls-%lu", temporary, name, GetCurrentProcessId());
    folder[count - 1] = L'\0';
    return CreateDirectoryW(folder, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static void TestDefaultFile(void)
{
    WCHAR path[MAX_PATH], expected[MAX_PATH], *documents = NULL;
    ok(SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Documents, 0, NULL, &documents)), "No Documents folder\n");
    if (!documents)
        return;
    _snwprintf(expected, ARRAYSIZE(expected), L"%ls\\Default.rdp", documents);
    CoTaskMemFree(documents);
    ok(RdpClientDefaultFile(path, ARRAYSIZE(path)), "RdpClientDefaultFile failed\n");
    ok(!lstrcmpiW(path, expected), "The default file is %ls, not %ls\n", path, expected);
}

static void TestWriteToMissingFolder(void)
{
    WCHAR folder[MAX_PATH], path[MAX_PATH];
    rdpFile *file = freerdp_client_rdp_file_new();
    char *name;
    if (!file || !TemporaryFolder(folder, ARRAYSIZE(folder), L"missing"))
    {
        skip("Cannot prepare the file\n");
        freerdp_client_rdp_file_free(file);
        return;
    }
    RemoveDirectoryW(folder);
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\connection.rdp", folder);
    name = RdpClientUtf8(path);
    ok(freerdp_client_rdp_file_set_string_option(file, "full address", "alpha") != 0, "Cannot set the address\n");
    ok(name && !freerdp_client_write_rdp_file(file, name, TRUE), "Writing into a missing folder succeeded\n");
    ok(GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES, "%ls exists\n", path);
    free(name);
    freerdp_client_rdp_file_free(file);
}

static void ExpectAddress(const WCHAR *path, const char *address, BOOL hidden)
{
    rdpFile *file = RdpClientReadFile(path);
    const char *value = file ? freerdp_client_rdp_file_get_string_option(file, "full address") : NULL;
    DWORD attributes = GetFileAttributesW(path);
    ok(value && !strcmp(value, address), "%ls holds the address %s, not %s\n", path, value ? value : "(none)", address);
    ok(attributes != INVALID_FILE_ATTRIBUTES && !!(attributes & FILE_ATTRIBUTE_HIDDEN) == hidden,
       "%ls has the attributes 0x%lx\n", path, attributes);
    freerdp_client_rdp_file_free(file);
}

static void TestWriteFile(void)
{
    WCHAR folder[MAX_PATH], hidden[MAX_PATH], visible[MAX_PATH];
    rdpFile *file = freerdp_client_rdp_file_new();
    if (!file || !TemporaryFolder(folder, ARRAYSIZE(folder), L"file"))
    {
        skip("Cannot prepare the files\n");
        freerdp_client_rdp_file_free(file);
        return;
    }
    _snwprintf(hidden, ARRAYSIZE(hidden), L"%ls\\Default.rdp", folder);
    _snwprintf(visible, ARRAYSIZE(visible), L"%ls\\saved.rdp", folder);
    ok(freerdp_client_rdp_file_set_string_option(file, "full address", "alpha") != 0, "Cannot set the address\n");
    ok(RdpClientWriteFile(file, hidden, TRUE), "The first write failed\n");
    ExpectAddress(hidden, "alpha", TRUE);
    ok(freerdp_client_rdp_file_set_string_option(file, "full address", "beta") != 0, "Cannot set the address\n");
    ok(RdpClientWriteFile(file, hidden, TRUE), "Writing over the hidden file failed\n");
    ExpectAddress(hidden, "beta", TRUE);
    ok(RdpClientWriteFile(file, visible, FALSE), "Writing a visible file failed\n");
    ExpectAddress(visible, "beta", FALSE);
    ok(RdpClientReadFile(NULL) != NULL, "No empty file without a path\n");
    SetFileAttributesW(hidden, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(hidden);
    DeleteFileW(visible);
    RemoveDirectoryW(folder);
    freerdp_client_rdp_file_free(file);
}

static void TestRecent(void)
{
    WCHAR saved[RDPCLIENT_RECENT_MAX][RDPCLIENT_NAME_MAX], names[RDPCLIENT_RECENT_MAX][RDPCLIENT_NAME_MAX];
    WCHAR name[RDPCLIENT_NAME_MAX];
    DWORD count = RdpClientRecent(saved, RDPCLIENT_RECENT_MAX), found, i;
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, RDPCLIENT_RECENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
    {
        skip("Cannot write %ls\n", RDPCLIENT_RECENT_KEY);
        return;
    }
    for (i = 0; i < RDPCLIENT_RECENT_MAX; ++i)
    {
        _snwprintf(name, ARRAYSIZE(name), L"MRU%lu", i);
        RegDeleteValueW(key, name);
    }
    ok(RdpClientRemember(L"alpha") && RdpClientRemember(L"beta") && RdpClientRemember(L"ALPHA"), "Remember failed\n");
    found = RdpClientRecent(names, RDPCLIENT_RECENT_MAX);
    ok(found == 2, "%lu recent computers\n", found);
    ok(found >= 2 && !wcscmp(names[0], L"ALPHA") && !wcscmp(names[1], L"beta"), "The order is %ls, %ls\n",
       found ? names[0] : L"", found > 1 ? names[1] : L"");
    for (i = 0; i <= RDPCLIENT_RECENT_MAX; ++i)
    {
        _snwprintf(name, ARRAYSIZE(name), L"computer%lu", i);
        RdpClientRemember(name);
    }
    found = RdpClientRecent(names, RDPCLIENT_RECENT_MAX);
    ok(found == RDPCLIENT_RECENT_MAX, "%lu recent computers\n", found);
    _snwprintf(name, ARRAYSIZE(name), L"computer%lu", (DWORD)RDPCLIENT_RECENT_MAX);
    ok(found && !wcscmp(names[0], name), "The newest is %ls\n", found ? names[0] : L"");
    ok(found && !wcscmp(names[found - 1], L"computer1"), "The oldest is %ls\n", found ? names[found - 1] : L"");
    ok(!RdpClientRemember(L""), "An empty name was remembered\n");

    for (i = 0; i < RDPCLIENT_RECENT_MAX; ++i)
    {
        _snwprintf(name, ARRAYSIZE(name), L"MRU%lu", i);
        RegDeleteValueW(key, name);
        if (i < count)
            RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)saved[i], (DWORD)((wcslen(saved[i]) + 1) * sizeof(WCHAR)));
    }
    RegCloseKey(key);
}

START_TEST(ClientFile)
{
    TestDefaultFile();
    TestWriteToMissingFolder();
    TestWriteFile();
    TestRecent();
}
