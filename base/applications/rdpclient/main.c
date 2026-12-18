/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connect to a Remote Desktop server as the command line says
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <freerdp/config.h>
#include <winpr/windows.h>
#include <freerdp/freerdp.h>
#include <freerdp/client/cmdline.h>
#include <shellapi.h>
#include <stdlib.h>
#include <wf_client.h>
#include <wf_defaults.h>
#include "client.h"

static void FreeArguments(char **argv, int argc)
{
    int i;
    if (!argv) return;
    for (i = 0; i < argc; ++i) free(argv[i]);
    free(argv);
}

static char **Utf8Arguments(int *argc)
{
    LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), argc);
    char **argv = NULL;
    int i, size;
    if (!wide) return NULL;
    if (*argc > 0) argv = calloc((size_t)*argc, sizeof(*argv));
    for (i = 0; argv && i < *argc; ++i)
    {
        size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, NULL, 0, NULL, NULL);
        if (size > 0) argv[i] = malloc((size_t)size);
        if (!argv[i] || WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, argv[i], size, NULL, NULL) != size)
        {
            FreeArguments(argv, *argc);
            argv = NULL;
        }
    }
    LocalFree(wide);
    return argv;
}

static int Connect(rdpContext *context)
{
    DWORD code = 1;
    HANDLE thread;
    if (freerdp_client_start(context) != 0) return 1;
    thread = freerdp_client_get_thread(context);
    if (thread && WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0 && !GetExitCodeThread(thread, &code))
        code = 1;
    if (freerdp_client_stop(context) != 0) return 1;
    return (int)code;
}

INT WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR commandLine, int show)
{
    RDP_CLIENT_ENTRY_POINTS entry = {0};
    rdpContext *context;
    char **argv;
    int argc = 0, status, result = 1;

    UNREFERENCED_PARAMETER(instance);
    UNREFERENCED_PARAMETER(previous);
    UNREFERENCED_PARAMETER(commandLine);
    UNREFERENCED_PARAMETER(show);

    if (!RdpClientRestrictLibraries()) return 1;
    RdpClientEntry(&entry);
    context = freerdp_client_context_new(&entry);
    if (!context) return 1;
    argv = Utf8Arguments(&argc);
    if (argv && RdpClientPrepareSettings(context->settings))
    {
        freerdp_client_warn_deprecated(argc, argv);
        status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
        if (status)
            result = freerdp_client_settings_command_line_status_print(context->settings, status, argc, argv);
        else if (RdpClientCompleteSettings(context->settings))
        {
            AddDefaultSettings(context->settings);
            result = Connect(context);
        }
    }
    freerdp_client_context_free(context);
    FreeArguments(argv, argc);
    return result;
}

int main(void)
{
    return WinMain(GetModuleHandleW(NULL), NULL, NULL, SW_SHOWDEFAULT);
}
