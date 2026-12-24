/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connection dialog shown when the client starts without a connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL RdpClientGlyphsStart(void);
void RdpClientGlyphsStop(void);
HICON RdpClientGlyph(LPCWSTR name, int size);
HICON RdpClientGlyphColor(LPCWSTR name, int size, COLORREF color);

#ifndef __cplusplus
#include <freerdp/client/file.h>
#include "disconnect.h"
INT_PTR RdpClientConnectDialog(HINSTANCE instance, rdpFile **file, WCHAR *path, size_t count,
                               const RDPCLIENT_DISCONNECT *disconnect);
#endif

#ifdef __cplusplus
}
#endif
