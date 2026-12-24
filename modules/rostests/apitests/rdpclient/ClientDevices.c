/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Remote Desktop client only announces devices it can serve
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/addin.h>
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/client/file.h>
#include <freerdp/channels/rdpdr.h>
#include <freerdp/settings.h>
#include "client.h"

static const char *ServiceName(UINT32 type)
{
    switch (type)
    {
    case RDPDR_DTYP_FILESYSTEM:
        return "drive";
    case RDPDR_DTYP_PRINT:
        return "printer";
    case RDPDR_DTYP_SMARTCARD:
        return "smartcard";
    case RDPDR_DTYP_SERIAL:
        return "serial";
    case RDPDR_DTYP_PARALLEL:
        return "parallel";
    }
    return NULL;
}

static void ExpectServedDevices(const rdpFile *file, int argc, char **argv, const char *drive)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    rdpSettings *settings;
    UINT32 count, i;
    BOOL drives = FALSE;

    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    if (!context)
    {
        skip("Cannot create a client context\n");
        return;
    }
    settings = context->settings;
    ok(RdpClientPrepareSettings(settings) && RdpClientApplyFile(settings, file), "%s: cannot prepare the settings\n",
       argv[argc - 1]);
    ok(freerdp_client_settings_parse_command_line(settings, argc, argv, FALSE) == 0, "%s: the command line failed\n",
       argv[argc - 1]);
    ok(RdpClientCompleteSettings(settings), "%s: RdpClientCompleteSettings failed\n", argv[argc - 1]);
    ok(freerdp_client_load_addins(context->channels, settings), "%s: freerdp_client_load_addins failed\n",
       argv[argc - 1]);
    count = freerdp_settings_get_uint32(settings, FreeRDP_DeviceCount);
    for (i = 0; i < count; ++i)
    {
        const RDPDR_DEVICE *device = freerdp_settings_get_pointer_array(settings, FreeRDP_DeviceArray, i);
        const char *service = device ? ServiceName(device->Type) : NULL;
        ok(service && freerdp_load_channel_addin_entry(service, NULL, "DeviceServiceEntry", 0) != NULL,
           "%s: device %u (%s) has no service\n", argv[argc - 1], i, service ? service : "unknown");
        if (device && device->Type == RDPDR_DTYP_FILESYSTEM && (!drive || (device->Name && !strcmp(device->Name, drive))))
            drives = TRUE;
    }
    ok(drives, "%s: the drive %s is not redirected\n", argv[argc - 1], drive ? drive : "C:\\");
    ok(!freerdp_settings_get_bool(settings, FreeRDP_RedirectPrinters) ||
       freerdp_load_channel_addin_entry("printer", NULL, "DeviceServiceEntry", 0) != NULL,
       "%s: printers are asked for without a printer service\n", argv[argc - 1]);
    freerdp_client_context_free(context);
}

static void TestConnectionFile(void)
{
    static const char text[] = "full address:s:localhost\r\nredirectprinters:i:1\r\nredirectsmartcards:i:1\r\n"
                               "redirectcomports:i:1\r\ndrivestoredirect:s:C:\\;\r\n";
    char *argv[] = { "rdpclient", "/cert:ignore" };
    rdpFile *file = freerdp_client_rdp_file_new();
    if (!file || !freerdp_client_parse_rdp_file_buffer(file, (const BYTE *)text, sizeof(text) - 1))
        skip("Cannot parse the connection file\n");
    else
        ExpectServedDevices(file, ARRAYSIZE(argv), argv, NULL);
    freerdp_client_rdp_file_free(file);
}

static void TestCommandLine(void)
{
    char *argv[] = { "rdpclient", "/v:localhost", "/printer", "/smartcard", "/drive:shared,C:" };
    ExpectServedDevices(NULL, ARRAYSIZE(argv), argv, "shared");
}

START_TEST(ClientDevices)
{
    TestConnectionFile();
    TestCommandLine();
}
