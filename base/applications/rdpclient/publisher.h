/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Warn about a connection file whose publisher cannot be identified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <wincrypt.h>
#include <freerdp/settings.h>
#include <freerdp/client/file.h>
#include "signature.h"

#define RDPCLIENT_RESOURCE_DRIVES 0x1
#define RDPCLIENT_RESOURCE_PORTS 0x2
#define RDPCLIENT_RESOURCE_CLIPBOARD 0x4
#define RDPCLIENT_RESOURCE_DEVICES 0x20
#define RDPCLIENT_RESOURCE_PRINTERS 0x40
#define RDPCLIENT_RESOURCE_MICROPHONE 0x80
#define RDPCLIENT_RESOURCE_LOCATION 0x800

DWORD RdpClientFileResources(const rdpFile *file);
BOOL RdpClientFileTrusted(const char *host, DWORD resources);
BOOL RdpClientTrustFile(const char *host, DWORD resources);
BOOL RdpClientPublisherTrusted(PCCERT_CONTEXT signer, DWORD resources);
BOOL RdpClientTrustPublisher(PCCERT_CONTEXT signer, DWORD resources);
BOOL RdpClientPublisherPrompt(HINSTANCE instance, HWND owner, const char *host, PCCERT_CONTEXT signer, DWORD *resources,
                              BOOL *remember);
BOOL RdpClientDropResources(rdpSettings *settings, DWORD resources);
RDPCLIENT_SIGNATURE RdpClientReadSignature(const WCHAR *path, PCCERT_CONTEXT *signer);
void RdpClientShowCorrupt(HINSTANCE instance, HWND owner);
BOOL RdpClientCheckPublisher(HINSTANCE instance, rdpSettings *settings, const rdpFile *file, PCCERT_CONTEXT signer);
