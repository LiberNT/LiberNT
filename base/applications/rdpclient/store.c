/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write connection files and the list of recent computers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <wchar.h>
#include <shlobj.h>
#include "store.h"

char *RdpClientUtf8(const WCHAR *text)
{
    int size;
    char *result;
    assert(text);
    size = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (size <= 0)
        return NULL;
    result = malloc((size_t)size);
    if (result && WideCharToMultiByte(CP_UTF8, 0, text, -1, result, size, NULL, NULL) != size)
    {
        free(result);
        result = NULL;
    }
    return result;
}

WCHAR *RdpClientWide(const char *text)
{
    int count;
    WCHAR *result;
    assert(text);
    count = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (count <= 0)
        return NULL;
    result = malloc((size_t)count * sizeof(WCHAR));
    if (result && MultiByteToWideChar(CP_UTF8, 0, text, -1, result, count) != count)
    {
        free(result);
        result = NULL;
    }
    return result;
}

BOOL RdpClientDefaultFile(WCHAR *path, size_t count)
{
    WCHAR *documents = NULL;
    BOOL result;
    assert(path);
    assert(count > 0);
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_Documents, KF_FLAG_CREATE, NULL, &documents)))
        return FALSE;
    result = _snwprintf(path, count, L"%ls\\Default.rdp", documents) > 0 && path[count - 1] == L'\0';
    if (!result)
        path[0] = L'\0';
    CoTaskMemFree(documents);
    return result;
}

rdpFile *RdpClientReadFile(const WCHAR *path)
{
    rdpFile *file = freerdp_client_rdp_file_new();
    char *name;
    BOOL parsed;
    if (!file || !path || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
        return file;
    name = RdpClientUtf8(path);
    parsed = name && freerdp_client_parse_rdp_file(file, name);
    free(name);
    if (parsed)
        return file;
    freerdp_client_rdp_file_free(file);
    return NULL;
}

BOOL RdpClientWriteFile(const rdpFile *file, const WCHAR *path, BOOL hidden)
{
    DWORD attributes;
    char *name;
    BOOL written;
    assert(file);
    assert(path);
    attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES)
        attributes = FILE_ATTRIBUTE_ARCHIVE;
    else if ((attributes & FILE_ATTRIBUTE_HIDDEN) && !SetFileAttributesW(path, attributes & ~FILE_ATTRIBUTE_HIDDEN))
        return FALSE;
    if (hidden)
        attributes |= FILE_ATTRIBUTE_HIDDEN;
    name = RdpClientUtf8(path);
    written = name && freerdp_client_write_rdp_file(file, name, TRUE);
    free(name);
    return SetFileAttributesW(path, attributes) && written;
}

DWORD RdpClientRecent(WCHAR names[][RDPCLIENT_NAME_MAX], DWORD count)
{
    HKEY key;
    WCHAR value[16];
    DWORD found = 0, i, type, size;
    assert(names || !count);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RDPCLIENT_RECENT_KEY, 0, KEY_QUERY_VALUE, &key))
        return 0;
    for (i = 0; i < RDPCLIENT_RECENT_MAX && found < count; ++i)
    {
        _snwprintf(value, ARRAYSIZE(value), L"MRU%lu", i);
        size = sizeof(names[found]) - sizeof(WCHAR);
        ZeroMemory(names[found], sizeof(names[found]));
        if (RegQueryValueExW(key, value, NULL, &type, (BYTE *)names[found], &size) == ERROR_SUCCESS &&
            type == REG_SZ && names[found][0])
            ++found;
    }
    RegCloseKey(key);
    return found;
}

BOOL RdpClientRemember(const WCHAR *computer)
{
    WCHAR names[RDPCLIENT_RECENT_MAX][RDPCLIENT_NAME_MAX], value[16];
    DWORD count, kept = 1, i;
    HKEY key;
    BOOL result = TRUE;
    assert(computer);
    if (!computer[0] || wcslen(computer) >= RDPCLIENT_NAME_MAX)
        return FALSE;
    count = RdpClientRecent(names, RDPCLIENT_RECENT_MAX);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, RDPCLIENT_RECENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
        return FALSE;
    result = !RegSetValueExW(key, L"MRU0", 0, REG_SZ, (const BYTE *)computer,
                             (DWORD)((wcslen(computer) + 1) * sizeof(WCHAR)));
    for (i = 0; result && i < count && kept < RDPCLIENT_RECENT_MAX; ++i)
    {
        if (!_wcsicmp(names[i], computer))
            continue;
        _snwprintf(value, ARRAYSIZE(value), L"MRU%lu", kept++);
        result = !RegSetValueExW(key, value, 0, REG_SZ, (const BYTE *)names[i],
                                 (DWORD)((wcslen(names[i]) + 1) * sizeof(WCHAR)));
    }
    for (i = kept; result && i < RDPCLIENT_RECENT_MAX; ++i)
    {
        _snwprintf(value, ARRAYSIZE(value), L"MRU%lu", i);
        RegDeleteValueW(key, value);
    }
    RegCloseKey(key);
    return result;
}
