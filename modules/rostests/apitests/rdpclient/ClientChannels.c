/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the FreeRDP client loads every channel it is built with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/addin.h>
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/settings.h>

static const char *const StaticChannels[] = { "cliprdr", "drdynvc", "rdpdr", "rdpsnd" };
static const char *const DynamicChannels[] = { "ainput", "audin", "disp", "rdpei", "rdpgfx", "rdpsnd" };

static BOOL HasChannelDef(rdpSettings *settings, const char *name)
{
    UINT32 count = freerdp_settings_get_uint32(settings, FreeRDP_ChannelCount);
    for (UINT32 i = 0; i < count; i++)
    {
        const CHANNEL_DEF *channel = freerdp_settings_get_pointer_array(settings, FreeRDP_ChannelDefArray, i);
        if (channel && !strcmp(channel->name, name))
            return TRUE;
    }
    return FALSE;
}

static void TestStaticTable(void)
{
    for (size_t i = 0; i < ARRAYSIZE(StaticChannels); i++)
    {
        PVIRTUALCHANNELENTRY entry = freerdp_channels_load_static_addin_entry(
            StaticChannels[i], NULL, NULL, FREERDP_ADDIN_CHANNEL_STATIC | FREERDP_ADDIN_CHANNEL_ENTRYEX);
        ok(entry != NULL, "%s: no static VirtualChannelEntryEx\n", StaticChannels[i]);
    }
    for (size_t i = 0; i < ARRAYSIZE(DynamicChannels); i++)
    {
        PVIRTUALCHANNELENTRY entry = freerdp_channels_load_static_addin_entry(
            DynamicChannels[i], NULL, NULL, FREERDP_ADDIN_CHANNEL_DYNAMIC);
        ok(entry != NULL, "%s: no static DVCPluginEntry\n", DynamicChannels[i]);
    }
    ok(freerdp_channels_load_static_addin_entry("drive", NULL, NULL, FREERDP_ADDIN_CHANNEL_DEVICE) != NULL,
       "drive: no static DeviceServiceEntry\n");
    ok(freerdp_channels_load_static_addin_entry("rdpsnd", "winmm", NULL, 0) != NULL, "rdpsnd: no winmm backend\n");
    ok(freerdp_channels_load_static_addin_entry("audin", "winmm", NULL, 0) != NULL, "audin: no winmm backend\n");
    ok(freerdp_channels_load_static_addin_entry("rdpgfx", NULL, NULL,
                                                FREERDP_ADDIN_CHANNEL_STATIC | FREERDP_ADDIN_CHANNEL_ENTRYEX) == NULL,
       "rdpgfx resolved as a static channel\n");
    ok(freerdp_channels_load_static_addin_entry("nosuchchannel", NULL, NULL, FREERDP_ADDIN_CHANNEL_DYNAMIC) == NULL,
       "an unknown channel resolved\n");
}

static void TestCommandLine(void)
{
    char *argv[] = { "rdpclient", "/v:localhost", "/gfx", "/sound", "/microphone", "+clipboard", "/drive:root,C:\\\\",
                     "/dynamic-resolution", "/multitouch" };
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    rdpSettings *settings;
    int status;

    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
        return;
    settings = context->settings;

    status = freerdp_client_settings_parse_command_line(settings, ARRAYSIZE(argv), argv, FALSE);
    ok(status == 0, "freerdp_client_settings_parse_command_line returned %d\n", status);
    if (status == 0)
    {
        ok(freerdp_client_load_addins(context->channels, settings), "freerdp_client_load_addins failed\n");
        for (size_t i = 0; i < ARRAYSIZE(StaticChannels); i++)
            ok(HasChannelDef(settings, StaticChannels[i]), "%s is not announced\n", StaticChannels[i]);
        for (size_t i = 0; i < ARRAYSIZE(DynamicChannels); i++)
            ok(freerdp_dynamic_channel_collection_find(settings, DynamicChannels[i]) != NULL,
               "%s is not requested\n", DynamicChannels[i]);
        ok(freerdp_device_collection_find(settings, "root") != NULL, "the drive is not redirected\n");
        ok(freerdp_settings_get_bool(settings, FreeRDP_SupportDynamicChannels), "dynamic channels are off\n");
    }
    freerdp_client_context_free(context);
}

START_TEST(ClientChannels)
{
    TestStaticTable();
    TestCommandLine();
}
