/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write connection files and the list of recent computers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <freerdp/client/file.h>

#define RDPCLIENT_RECENT_KEY L"Software\\Microsoft\\Terminal Server Client\\Default"
#define RDPCLIENT_RECENT_MAX 10
#define RDPCLIENT_NAME_MAX 256

char *RdpClientUtf8(const WCHAR *text);
WCHAR *RdpClientWide(const char *text);
BOOL RdpClientDefaultFile(WCHAR *path, size_t count);
rdpFile *RdpClientReadFile(const WCHAR *path);
BOOL RdpClientWriteFile(const rdpFile *file, const WCHAR *path, BOOL hidden);
DWORD RdpClientRecent(WCHAR names[][RDPCLIENT_NAME_MAX], DWORD count);
BOOL RdpClientRemember(const WCHAR *computer);
