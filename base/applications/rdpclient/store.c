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
    int written;
    assert(path);
    assert(count > 0);
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_Documents, KF_FLAG_CREATE, NULL, &documents)))
        return FALSE;
    written = _snwprintf(path, count, L"%ls\\Default.rdp", documents);
    result = written > 0 && (size_t)written < count;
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
    if (file && !freerdp_client_rdp_file_set_integer_option(file, "gatewayprofileusagemethod", 0))
    {
        freerdp_client_rdp_file_free(file);
        return NULL;
    }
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

static const char *const RdpClientFileKeys[] =
{
    "screen mode id:i:2",
    "use multimon:i:0",
    "desktopwidth:i:800",
    "desktopheight:i:600",
    "session bpp:i:32",
    "winposstr:s:0,3,0,0,800,600",
    "compression:i:1",
    "keyboardhook:i:2",
    "audiocapturemode:i:0",
    "videoplaybackmode:i:1",
    "connection type:i:7",
    "networkautodetect:i:1",
    "bandwidthautodetect:i:1",
    "displayconnectionbar:i:1",
    "enableworkspacereconnect:i:0",
    "remoteappmousemoveinject:i:1",
    "disable wallpaper:i:0",
    "allow font smoothing:i:0",
    "allow desktop composition:i:0",
    "disable full window drag:i:1",
    "disable menu anims:i:1",
    "disable themes:i:0",
    "disable cursor setting:i:0",
    "bitmapcachepersistenable:i:1",
    "full address:s:",
    "audiomode:i:0",
    "redirectprinters:i:1",
    "redirectlocation:i:0",
    "redirectcomports:i:0",
    "redirectsmartcards:i:1",
    "redirectwebauthn:i:1",
    "redirectclipboard:i:1",
    "redirectposdevices:i:0",
    "autoreconnection enabled:i:1",
    "authentication level:i:2",
    "prompt for credentials:i:0",
    "negotiate security layer:i:1",
    "remoteapplicationmode:i:0",
    "alternate shell:s:",
    "shell working directory:s:",
    "gatewayhostname:s:",
    "gatewayusagemethod:i:4",
    "gatewaycredentialssource:i:4",
    "gatewayprofileusagemethod:i:0",
    "promptcredentialonce:i:0",
    "gatewaybrokeringtype:i:0",
    "use redirection server name:i:0",
    "rdgiskdcproxy:i:0",
    "kdcproxyname:s:",
    "enablerdsaadauth:i:0",
};

static size_t RdpClientKeyLength(const char *line, size_t length)
{
    const char *colon = memchr(line, ':', length);
    size_t key;
    if (!colon)
        return 0;
    key = (size_t)(colon - line) + 1;
    if (key + 2 > length || line[key + 1] != ':')
        return 0;
    return key + 2;
}

static BOOL RdpClientAppend(char **text, size_t *used, size_t *capacity, const char *line, size_t length)
{
    char *grown;
    size_t needed;
    assert(text && used && capacity);
    assert(*used <= *capacity);
    needed = *used + length + 3;
    if (needed > *capacity)
    {
        size_t size = max(needed, *capacity * 2);
        grown = realloc(*text, size);
        if (!grown)
            return FALSE;
        *text = grown;
        *capacity = size;
    }
    assert(*text);
    memcpy(*text + *used, line, length);
    *used += length;
    (*text)[(*used)++] = '\r';
    (*text)[(*used)++] = '\n';
    (*text)[*used] = '\0';
    assert(*used < *capacity);
    return TRUE;
}

static char *RdpClientFileText(const rdpFile *file)
{
    const size_t size = freerdp_client_write_rdp_file_buffer(file, NULL, 0);
    char *buffer = calloc(size + 1, 1);
    char *text = NULL;
    BYTE *used = NULL;
    size_t length = 0, capacity = 0, lines = 0, number, offset;
    BOOL result = FALSE;
    if (!buffer || (size && freerdp_client_write_rdp_file_buffer(file, buffer, size + 1) != size))
        goto done;
    for (offset = 0; offset < size; offset++)
    {
        if (buffer[offset] == '\n')
        {
            buffer[offset] = '\0';
            lines++;
        }
    }
    used = calloc(lines + 1, 1);
    if (!used)
        goto done;
    for (size_t index = 0; index < ARRAYSIZE(RdpClientFileKeys); index++)
    {
        const char *entry = RdpClientFileKeys[index];
        const size_t key = RdpClientKeyLength(entry, strlen(entry));
        const char *line = entry;
        assert(key);
        for (offset = 0, number = 0; offset < size; offset += strlen(buffer + offset) + 1, number++)
        {
            assert(number <= lines);
            if (!used[number] && !_strnicmp(buffer + offset, entry, key))
            {
                used[number] = 1;
                line = buffer + offset;
                break;
            }
        }
        if (!RdpClientAppend(&text, &length, &capacity, line, strlen(line)))
            goto done;
    }
    for (offset = 0, number = 0; offset < size; offset += strlen(buffer + offset) + 1, number++)
    {
        assert(number <= lines);
        if (!used[number] && buffer[offset] &&
            !RdpClientAppend(&text, &length, &capacity, buffer + offset, strlen(buffer + offset)))
            goto done;
    }
    result = TRUE;
done:
    free(used);
    free(buffer);
    if (result)
        return text;
    free(text);
    return NULL;
}

static BOOL RdpClientSaveText(const char *text, const WCHAR *path, DWORD attributes)
{
    static const BYTE Mark[] = { 0xFF, 0xFE };
    WCHAR *wide = RdpClientWide(text);
    HANDLE handle;
    DWORD bytes, written;
    BOOL result;
    assert(text);
    assert(path);
    if (!wide)
        return FALSE;
    bytes = (DWORD)(wcslen(wide) * sizeof(WCHAR));
    handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, attributes, NULL);
    result = handle != INVALID_HANDLE_VALUE &&
             WriteFile(handle, Mark, sizeof(Mark), &written, NULL) && written == sizeof(Mark) &&
             WriteFile(handle, wide, bytes, &written, NULL) && written == bytes;
    if (handle != INVALID_HANDLE_VALUE && !CloseHandle(handle))
        result = FALSE;
    free(wide);
    return result;
}

BOOL RdpClientWriteFile(const rdpFile *file, const WCHAR *path, BOOL hidden)
{
    DWORD attributes;
    char *text;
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
    text = RdpClientFileText(file);
    written = text && RdpClientSaveText(text, path, attributes & ~FILE_ATTRIBUTE_HIDDEN);
    free(text);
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
