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
    wmemset(path, L'x', ARRAYSIZE(path));
    ok(RdpClientDefaultFile(path, ARRAYSIZE(path)), "RdpClientDefaultFile failed\n");
    ok(!lstrcmpiW(path, expected), "The default file is %ls, not %ls\n", path, expected);
    wmemset(path, L'x', ARRAYSIZE(path));
    ok(RdpClientDefaultFile(path, wcslen(expected) + 1), "RdpClientDefaultFile failed with room for the path\n");
    ok(!lstrcmpiW(path, expected), "The default file is %ls, not %ls\n", path, expected);
    wmemset(path, L'x', ARRAYSIZE(path));
    ok(!RdpClientDefaultFile(path, wcslen(expected)), "RdpClientDefaultFile succeeded without room for the NUL\n");
    ok(path[0] == L'\0', "A failed call left %.8ls in the buffer\n", path);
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

static BOOL WriteText(const WCHAR *path, const char *text)
{
    DWORD written = 0, length = (DWORD)strlen(text);
    HANDLE handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL result;
    if (handle == INVALID_HANDLE_VALUE)
        return FALSE;
    result = WriteFile(handle, text, length, &written, NULL) && written == length;
    CloseHandle(handle);
    return result;
}

static void TestLongValues(void)
{
    static const char *const keys[] = { "full address", "username", "alternate shell", "drivestoredirect" };
    static const size_t lengths[] = { 1, 255, 256, 257, 1024, 5000 };
    WCHAR folder[MAX_PATH], path[MAX_PATH];
    char value[5001], text[5100];
    size_t i, j;
    if (!TemporaryFolder(folder, ARRAYSIZE(folder), L"long"))
    {
        skip("Cannot prepare the file\n");
        return;
    }
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\long.rdp", folder);
    for (i = 0; i < ARRAYSIZE(keys); ++i)
    {
        for (j = 0; j < ARRAYSIZE(lengths); ++j)
        {
            rdpFile *file;
            const char *found;
            memset(value, 'x', lengths[j]);
            value[lengths[j]] = '\0';
            _snprintf(text, sizeof(text), "%s:s:%s\r\nsession bpp:i:24\r\n", keys[i], value);
            ok(WriteText(path, text), "Cannot write %ls\n", path);
            file = RdpClientReadFile(path);
            found = file ? freerdp_client_rdp_file_get_string_option(file, keys[i]) : NULL;
            ok(found && !strcmp(found, value), "%s with %Iu characters came back with %Iu\n", keys[i], lengths[j],
               found ? strlen(found) : 0);
            ok(file && freerdp_client_rdp_file_get_integer_option(file, "session bpp") == 24,
               "The line after %s with %Iu characters was lost\n", keys[i], lengths[j]);
            freerdp_client_rdp_file_free(file);
        }
    }
    DeleteFileW(path);
    RemoveDirectoryW(folder);
}

static void TestDamagedLines(void)
{
    static const char *const lines[] =
    {
        "", ":", "::", ":s:", "full address", "full address:", "full address:s", "full address:s:", "session bpp:i",
        "session bpp:i:", "session bpp:i:text", "session bpp:i:99999999999999999999", "full address:x:alpha",
    };
    static const char *const ends[] = { "", "\r\n", "\n", "\r" };
    WCHAR folder[MAX_PATH], path[MAX_PATH];
    char text[100];
    size_t i, j;
    if (!TemporaryFolder(folder, ARRAYSIZE(folder), L"damaged"))
    {
        skip("Cannot prepare the file\n");
        return;
    }
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\damaged.rdp", folder);
    for (i = 0; i < ARRAYSIZE(lines); ++i)
    {
        for (j = 0; j < ARRAYSIZE(ends); ++j)
        {
            rdpFile *file;
            const char *address;
            _snprintf(text, sizeof(text), "%s%s", lines[i], ends[j]);
            ok(WriteText(path, text), "Cannot write %ls\n", path);
            file = RdpClientReadFile(path);
            address = file ? freerdp_client_rdp_file_get_string_option(file, "full address") : NULL;
            ok(!address || !address[0], "\"%s\" gave the address %s\n", lines[i], address);
            freerdp_client_rdp_file_free(file);
        }
    }
    DeleteFileW(path);
    RemoveDirectoryW(folder);
}

static void TestWriteAllKeys(void)
{
    static const char Expected[] =
        "screen mode id:i:2\r\n"
        "use multimon:i:0\r\n"
        "desktopwidth:i:800\r\n"
        "desktopheight:i:600\r\n"
        "session bpp:i:32\r\n"
        "winposstr:s:0,3,0,0,800,600\r\n"
        "compression:i:1\r\n"
        "keyboardhook:i:2\r\n"
        "audiocapturemode:i:0\r\n"
        "videoplaybackmode:i:1\r\n"
        "connection type:i:7\r\n"
        "networkautodetect:i:1\r\n"
        "bandwidthautodetect:i:1\r\n"
        "displayconnectionbar:i:1\r\n"
        "enableworkspacereconnect:i:0\r\n"
        "remoteappmousemoveinject:i:1\r\n"
        "disable wallpaper:i:0\r\n"
        "allow font smoothing:i:0\r\n"
        "allow desktop composition:i:0\r\n"
        "disable full window drag:i:1\r\n"
        "disable menu anims:i:1\r\n"
        "disable themes:i:0\r\n"
        "disable cursor setting:i:0\r\n"
        "bitmapcachepersistenable:i:1\r\n"
        "full address:s:alpha\r\n"
        "audiomode:i:2\r\n"
        "redirectprinters:i:1\r\n"
        "redirectlocation:i:0\r\n"
        "redirectcomports:i:0\r\n"
        "redirectsmartcards:i:1\r\n"
        "redirectwebauthn:i:1\r\n"
        "redirectclipboard:i:1\r\n"
        "redirectposdevices:i:0\r\n"
        "autoreconnection enabled:i:1\r\n"
        "authentication level:i:2\r\n"
        "prompt for credentials:i:0\r\n"
        "negotiate security layer:i:1\r\n"
        "remoteapplicationmode:i:0\r\n"
        "alternate shell:s:\r\n"
        "shell working directory:s:\r\n"
        "gatewayhostname:s:\r\n"
        "gatewayusagemethod:i:4\r\n"
        "gatewaycredentialssource:i:4\r\n"
        "gatewayprofileusagemethod:i:0\r\n"
        "promptcredentialonce:i:0\r\n"
        "gatewaybrokeringtype:i:0\r\n"
        "use redirection server name:i:0\r\n"
        "rdgiskdcproxy:i:0\r\n"
        "kdcproxyname:s:\r\n"
        "enablerdsaadauth:i:0\r\n";
    WCHAR folder[MAX_PATH], path[MAX_PATH];
    rdpFile *file = RdpClientReadFile(NULL);
    char *text = NULL;
    BYTE *data = NULL;
    DWORD size = 0, read = 0;
    HANDLE handle;
    if (!file || !TemporaryFolder(folder, ARRAYSIZE(folder), L"keys"))
    {
        skip("Cannot prepare the file\n");
        freerdp_client_rdp_file_free(file);
        return;
    }
    _snwprintf(path, ARRAYSIZE(path), L"%ls\\saved.rdp", folder);
    ok(freerdp_client_rdp_file_set_string_option(file, "full address", "alpha") != 0, "Cannot set the address\n");
    ok(freerdp_client_rdp_file_set_integer_option(file, "audiomode", 2) != 0, "Cannot set the audio mode\n");
    ok(RdpClientWriteFile(file, path, FALSE), "Writing the file failed\n");
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (handle != INVALID_HANDLE_VALUE)
    {
        size = GetFileSize(handle, NULL);
        data = size != INVALID_FILE_SIZE ? malloc(size + sizeof(WCHAR)) : NULL;
        if (!data || !ReadFile(handle, data, size, &read, NULL))
            read = 0;
        CloseHandle(handle);
    }
    ok(read == size && size > 2 && data[0] == 0xFF && data[1] == 0xFE, "The file does not start with a UTF-16 mark\n");
    if (read == size && size > 2 && !(size % sizeof(WCHAR)))
    {
        ((WCHAR *)data)[size / sizeof(WCHAR)] = L'\0';
        text = RdpClientUtf8((const WCHAR *)data + 1);
    }
    ok(text && !strcmp(text, Expected), "The file holds:\n%s\n", text ? text : "(nothing)");
    free(text);
    free(data);
    DeleteFileW(path);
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
    TestLongValues();
    TestDamagedLines();
    TestWriteAllKeys();
    TestRecent();
}
