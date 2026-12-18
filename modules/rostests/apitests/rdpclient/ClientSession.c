/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the session window settings of the Remote Desktop client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/settings.h>
#include "client.h"

#define PRODUCT "Remote Desktop Connection"

static rdpContext *Parse(const char *text, int argc, char **argv)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpFile *file = NULL;
    rdpContext *context;
    int status;

    if (text)
    {
        file = freerdp_client_rdp_file_new();
        ok(file && freerdp_client_parse_rdp_file_buffer(file, (const BYTE *)text, strlen(text)),
           "Cannot parse %s\n", text);
    }
    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
    {
        freerdp_client_rdp_file_free(file);
        return NULL;
    }
    ok(RdpClientPrepareSettings(context->settings), "RdpClientPrepareSettings failed\n");
    ok(RdpClientApplyFile(context->settings, file), "RdpClientApplyFile failed\n");
    freerdp_client_rdp_file_free(file);
    status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
    ok(status == 0, "%s: the command line returned %d\n", argv[argc - 1], status);
    ok(RdpClientCompleteSettings(context->settings), "%s: RdpClientCompleteSettings failed\n", argv[argc - 1]);
    if (status == 0)
        return context;
    freerdp_client_context_free(context);
    return NULL;
}

static void ExpectTitle(const char *file, int argc, char **argv, const char *expected)
{
    rdpContext *context = Parse(NULL, argc, argv);
    const char *title;

    if (!context)
        return;
    ok(RdpClientSetTitle(context->settings, file, PRODUCT), "RdpClientSetTitle failed\n");
    title = freerdp_settings_get_string(context->settings, FreeRDP_WindowTitle);
    ok(title && !strcmp(title, expected), "%s: the title is %s, not %s\n", argv[argc - 1], title ? title : "(none)",
       expected);
    freerdp_client_context_free(context);
}

static void TestTitle(void)
{
    char *host[] = { "rdpclient", "/v:alpha" };
    char *port[] = { "rdpclient", "/v:alpha:13390" };
    char *named[] = { "rdpclient", "/title:Named session", "/v:alpha" };

    ExpectTitle(NULL, ARRAYSIZE(host), host, "alpha - " PRODUCT);
    ExpectTitle(NULL, ARRAYSIZE(port), port, "alpha:13390 - " PRODUCT);
    ExpectTitle("C:\\Users\\tester\\Documents\\t2.rdp", ARRAYSIZE(port), port, "t2 - alpha:13390 - " PRODUCT);
    ExpectTitle("work.session.rdp", ARRAYSIZE(host), host, "work.session - alpha - " PRODUCT);
    ExpectTitle(NULL, ARRAYSIZE(named), named, "Named session");
}

START_TEST(ClientSession)
{
    TestTitle();
}
