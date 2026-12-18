/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the command line forms the Remote Desktop client takes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/client/file.h>
#include <freerdp/settings.h>
#include "client.h"

static void TestMode(void)
{
    char *none[] = { "rdpclient", NULL };
    char *edit[] = { "rdpclient", "/f", "/EDIT", "work.rdp", "/w:800", NULL };
    char *missing[] = { "rdpclient", "/v:alpha", "-edit", NULL };
    char *connect[] = { "rdpclient", "/v:alpha", NULL };
    const char *file;
    int argc;

    argc = 1;
    ok(RdpClientMode(&argc, none, &file) == RdpClientDialog && !file, "No argument does not open the dialog\n");
    argc = 5;
    ok(RdpClientMode(&argc, edit, &file) == RdpClientEdit, "/EDIT does not edit\n");
    ok(file && !strcmp(file, "work.rdp"), "/EDIT edits %s\n", file ? file : "(none)");
    ok(argc == 3 && !strcmp(edit[1], "/f") && !strcmp(edit[2], "/w:800"), "%d arguments are left\n", argc);
    ok(!strcmp(edit[3], "/EDIT") && edit[4] == file, "The removed arguments are not kept\n");
    argc = 3;
    ok(RdpClientMode(&argc, missing, &file) == RdpClientDialog && !file, "-edit without a file does not open the dialog\n");
    argc = 2;
    ok(RdpClientMode(&argc, connect, &file) == RdpClientConnect && !file && argc == 2, "/v: does not connect\n");
    ok(RdpClientHasFile(3, (char *[]){ "rdpclient", "Work.RDP", "/f" }), "Work.RDP is no connection file\n");
    ok(!RdpClientHasFile(2, connect), "/v: is a connection file\n");
    ok(!RdpClientHasFile(2, (char *[]){ "rdpclient", ".rdp" }), ".rdp alone is a connection file\n");
}

static rdpContext *Parse(const rdpFile *file, int argc, char **argv)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    int status;

    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    if (!context)
        return NULL;
    ok(RdpClientPrepareSettings(context->settings) && RdpClientApplyFile(context->settings, file),
       "Cannot prepare the settings\n");
    status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
    ok(status == 0, "%s: the command line returned %d\n", argv[argc - 1], status);
    return context;
}

static void TestMstscForms(void)
{
    char *full[] = { "rdpclient", "/v:alpha", "/f" };
    char *size[] = { "rdpclient", "/v:alpha", "/w:800", "/h:600" };
    char *admin[] = { "rdpclient", "/v:alpha", "/admin" };
    rdpContext *context;

    context = Parse(NULL, ARRAYSIZE(full), full);
    ok(context && freerdp_settings_get_bool(context->settings, FreeRDP_Fullscreen), "/f is not full screen\n");
    freerdp_client_context_free(context);
    context = Parse(NULL, ARRAYSIZE(size), size);
    ok(context && freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopWidth) == 800 &&
       freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopHeight) == 600, "/w: /h: do not size\n");
    freerdp_client_context_free(context);
    context = Parse(NULL, ARRAYSIZE(admin), admin);
    ok(context && freerdp_settings_get_bool(context->settings, FreeRDP_ConsoleSession), "/admin is no console session\n");
    freerdp_client_context_free(context);
}

static void TestDefaultBase(void)
{
    static const char text[] = "full address:s:alpha\r\nscreen mode id:i:1\r\ndesktopwidth:i:1024\r\ndesktopheight:i:768\r\n";
    char *host[] = { "rdpclient", "/v:beta" };
    char *none[] = { "rdpclient", "/f" };
    rdpFile *file = freerdp_client_rdp_file_new();
    rdpContext *context;
    const char *name;

    if (!file || !freerdp_client_parse_rdp_file_buffer(file, (const BYTE *)text, sizeof(text) - 1))
    {
        skip("Cannot parse the connection file\n");
        freerdp_client_rdp_file_free(file);
        return;
    }
    context = Parse(file, ARRAYSIZE(host), host);
    name = context ? freerdp_settings_get_string(context->settings, FreeRDP_ServerHostname) : NULL;
    ok(name && !strcmp(name, "beta"), "/v: connects to %s\n", name ? name : "(none)");
    ok(context && freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopWidth) == 1024,
       "The file does not give the width\n");
    freerdp_client_context_free(context);
    context = Parse(file, ARRAYSIZE(none), none);
    name = context ? freerdp_settings_get_string(context->settings, FreeRDP_ServerHostname) : NULL;
    ok(name && !strcmp(name, "alpha"), "The file connects to %s\n", name ? name : "(none)");
    ok(context && freerdp_settings_get_bool(context->settings, FreeRDP_Fullscreen), "/f does not override the file\n");
    freerdp_client_context_free(context);
    freerdp_client_rdp_file_free(file);
}

START_TEST(ClientCommandLine)
{
    TestMode();
    TestMstscForms();
    TestDefaultBase();
}
