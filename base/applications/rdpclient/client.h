/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <freerdp/settings.h>
#include <freerdp/client/file.h>

#define RDPCLIENT_CONNECTION_BAR 0x17

typedef enum RDPCLIENT_MODE
{
    RdpClientConnect,
    RdpClientDialog,
    RdpClientEdit
} RDPCLIENT_MODE;

BOOL RdpClientRestrictLibraries(void);
RDPCLIENT_MODE RdpClientMode(int *argc, char **argv, const char **file);
BOOL RdpClientHasFile(int argc, char **argv);
BOOL RdpClientHasDeviceService(UINT32 type);
BOOL RdpClientDropDevices(rdpSettings *settings, UINT32 type);
BOOL RdpClientHasWebAccount(void);
BOOL RdpClientApplyFile(rdpSettings *settings, const rdpFile *file);
BOOL RdpClientPrepareSettings(rdpSettings *settings);
BOOL RdpClientCompleteSettings(rdpSettings *settings);
BOOL RdpClientIsAdmin(void);
BOOL RdpClientSetTitle(rdpSettings *settings, const char *file, const char *product);
