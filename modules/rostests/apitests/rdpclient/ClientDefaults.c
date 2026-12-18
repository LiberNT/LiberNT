/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/settings.h>
#include "client.h"

static rdpContext *ParseCommandLine(int argc, char **argv)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    int status;

    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.ContextSize = sizeof(rdpClientContext);
    context = freerdp_client_context_new(&entryPoints);
    ok(context != NULL, "freerdp_client_context_new failed\n");
    if (!context)
        return NULL;
    ok(RdpClientPrepareSettings(context->settings), "RdpClientPrepareSettings failed\n");
    status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
    ok(status == 0, "%s: freerdp_client_settings_parse_command_line returned %d\n", argv[argc - 1], status);
    ok(RdpClientCompleteSettings(context->settings), "%s: RdpClientCompleteSettings failed\n", argv[argc - 1]);
    if (status == 0)
        return context;
    freerdp_client_context_free(context);
    return NULL;
}

static BOOL PlaysLocally(const ADDIN_ARGV *channel)
{
    if (!channel)
        return FALSE;
    for (int i = 0; i < channel->argc; i++)
    {
        if (!strcmp(channel->argv[i], "sys:fake"))
            return FALSE;
    }
    return TRUE;
}

static void TestAudioMode(const char *option, BOOL playback, BOOL remote)
{
    char *argv[] = { "rdpclient", "/v:localhost", (char *)option };
    rdpContext *context = ParseCommandLine(option ? 3 : 2, argv);
    rdpSettings *settings;

    if (!context)
        return;
    settings = context->settings;
    ok(freerdp_client_load_addins(context->channels, settings), "%s: freerdp_client_load_addins failed\n",
       option ? option : "no option");
    ok(freerdp_settings_get_bool(settings, FreeRDP_AudioPlayback) == playback, "%s: AudioPlayback is %d\n",
       option ? option : "no option", freerdp_settings_get_bool(settings, FreeRDP_AudioPlayback));
    ok(freerdp_settings_get_bool(settings, FreeRDP_RemoteConsoleAudio) == remote, "%s: RemoteConsoleAudio is %d\n",
       option ? option : "no option", freerdp_settings_get_bool(settings, FreeRDP_RemoteConsoleAudio));
    ok(PlaysLocally(freerdp_static_channel_collection_find(settings, "rdpsnd")) == playback,
       "%s: the static rdpsnd channel does not match\n", option ? option : "no option");
    ok(PlaysLocally(freerdp_dynamic_channel_collection_find(settings, "rdpsnd")) == playback,
       "%s: the dynamic rdpsnd channel does not match\n", option ? option : "no option");
    freerdp_client_context_free(context);
}

static void TestAlias(const WCHAR *name)
{
    WCHAR system[MAX_PATH], client[MAX_PATH], script[MAX_PATH], key[MAX_PATH], value[MAX_PATH], expanded[MAX_PATH];
    DWORD size = sizeof(value), type;
    LONG error;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(client, ARRAYSIZE(client), L"%ls\\rdpclient.exe", system);
    _snwprintf(script, ARRAYSIZE(script), L"%ls\\%ls.cmd", system, name);
    _snwprintf(key, ARRAYSIZE(key), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%ls.exe", name);
    if (GetFileAttributesW(client) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is not installed\n", client);
        return;
    }
    ok(GetFileAttributesW(script) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", script);
    error = RegGetValueW(HKEY_LOCAL_MACHINE, key, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, &type, value,
                         &size);
    ok(error == ERROR_SUCCESS, "App Paths has no %ls.exe: %ld\n", name, error);
    if (error != ERROR_SUCCESS)
        return;
    ok(type == REG_EXPAND_SZ, "%ls.exe has type %lu\n", name, type);
    ExpandEnvironmentStringsW(value, expanded, ARRAYSIZE(expanded));
    ok(!lstrcmpiW(expanded, client), "%ls.exe starts %ls\n", name, expanded);
}

static void TestFileType(void)
{
    static const WCHAR *const Verbs[] = { L"rdpfile\\shell\\open\\command", L"rdpfile\\shell\\edit\\command" };
    static const WCHAR *const Arguments[] = { L"\"%1\"", L"/edit \"%1\"" };
    WCHAR system[MAX_PATH], expected[MAX_PATH * 2], value[MAX_PATH * 2], expanded[MAX_PATH * 2];
    DWORD size, i;
    LONG error;

    GetSystemDirectoryW(system, ARRAYSIZE(system));
    _snwprintf(expected, ARRAYSIZE(expected), L"%ls\\rdpclient.exe", system);
    if (GetFileAttributesW(expected) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is not installed\n", expected);
        return;
    }
    size = sizeof(value);
    error = RegGetValueW(HKEY_CLASSES_ROOT, L".rdp", NULL, RRF_RT_REG_SZ, NULL, value, &size);
    ok(error == ERROR_SUCCESS && !wcscmp(value, L"rdpfile"), ".rdp is %ls (%ld)\n", error ? L"" : value, error);
    for (i = 0; i < ARRAYSIZE(Verbs); ++i)
    {
        size = sizeof(value);
        error = RegGetValueW(HKEY_CLASSES_ROOT, Verbs[i], NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                             NULL, value, &size);
        ok(error == ERROR_SUCCESS, "%ls is missing: %ld\n", Verbs[i], error);
        if (error)
            continue;
        ExpandEnvironmentStringsW(value, expanded, ARRAYSIZE(expanded));
        _snwprintf(expected, ARRAYSIZE(expected), L"%ls\\rdpclient.exe %ls", system, Arguments[i]);
        ok(!lstrcmpiW(expanded, expected), "%ls runs %ls\n", Verbs[i], expanded);
    }
}

START_TEST(ClientDefaults)
{
    TestAudioMode(NULL, TRUE, FALSE);
    TestAudioMode("/sound", TRUE, FALSE);
    TestAudioMode("/audio-mode:redirect", TRUE, FALSE);
    TestAudioMode("/audio-mode:server", FALSE, TRUE);
    TestAudioMode("/audio-mode:none", FALSE, FALSE);
    TestAlias(L"rdcl");
    TestAlias(L"mstsc");
    TestFileType();
}
