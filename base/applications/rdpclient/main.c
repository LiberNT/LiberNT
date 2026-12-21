/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connect to a Remote Desktop server from the command line or the connection dialog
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
#include "certificate.h"
#include "client.h"
#include "dialog.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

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

static void HideOwnConsole(void)
{
    DWORD processes[2];
    HWND console;
    if (GetConsoleProcessList(processes, ARRAYSIZE(processes)) > 1)
        return;
    console = GetConsoleWindow();
    if (console)
        ShowWindow(console, SW_HIDE);
    FreeConsole();
}

static void ShowReadError(HINSTANCE instance, const WCHAR *path)
{
    WCHAR format[512], text[512 + MAX_PATH], title[256];
    LoadStringW(instance, IDS_READ_FAILED, format, ARRAYSIZE(format));
    LoadStringW(instance, IDS_TITLE, title, ARRAYSIZE(title));
    _snwprintf(text, ARRAYSIZE(text), format, path);
    text[ARRAYSIZE(text) - 1] = L'\0';
    MessageBoxW(NULL, text, title, MB_OK | MB_ICONERROR);
}

static BOOL CheckPublisher(HINSTANCE instance, rdpSettings *settings, const char *name)
{
    WCHAR *path = RdpClientWide(name);
    rdpFile *file = path ? RdpClientReadFile(path) : NULL;
    PCCERT_CONTEXT signer = NULL;
    BOOL result = FALSE;
    if (file)
    {
        if (RdpClientReadSignature(path, &signer) == RdpClientCorruptFile)
            RdpClientShowCorrupt(instance, NULL);
        else
            result = RdpClientCheckPublisher(instance, settings, file, signer);
    }
    if (signer)
        CertFreeCertificateContext(signer);
    if (path && !file)
        ShowReadError(instance, path);
    freerdp_client_rdp_file_free(file);
    free(path);
    return result;
}

static rdpFile *EditFile(HINSTANCE instance, const char *name, WCHAR *path, size_t count)
{
    WCHAR *wide = name ? RdpClientWide(name) : NULL;
    WCHAR fallback[MAX_PATH];
    rdpFile *file;
    DWORD length = wide ? GetFullPathNameW(wide, (DWORD)count, path, NULL) : 0;
    free(wide);
    if (name && (!length || length >= count))
    {
        path[0] = L'\0';
        return NULL;
    }
    if (!name)
        path[0] = L'\0';
    file = RdpClientReadFile(path[0] ? path : RdpClientDefaultFile(fallback, ARRAYSIZE(fallback)) ? fallback : NULL);
    if (!file && path[0])
        ShowReadError(instance, path);
    if (!file && !path[0])
        file = RdpClientReadFile(NULL);
    return file;
}

static BOOL SetTitle(HINSTANCE instance, rdpSettings *settings, RDPCLIENT_MODE mode, int argc, char **argv,
                     const WCHAR *path)
{
    WCHAR product[256];
    char *title, *file = NULL;
    const char *name = NULL;
    BOOL result = FALSE;
    if (!LoadStringW(instance, IDS_TITLE, product, ARRAYSIZE(product)))
        return FALSE;
    title = RdpClientUtf8(product);
    if (mode == RdpClientConnect)
    {
        if (RdpClientHasFile(argc, argv))
            name = argv[1];
    }
    else if (path[0])
    {
        file = RdpClientUtf8(path);
        if (!file)
        {
            free(title);
            return FALSE;
        }
        name = file;
    }
    if (title)
        result = RdpClientSetTitle(settings, name, title);
    free(file);
    free(title);
    return result;
}

INT WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR commandLine, int show)
{
    RDP_CLIENT_ENTRY_POINTS entry = {0};
    rdpContext *context = NULL;
    rdpFile *file = NULL;
    WCHAR path[MAX_PATH] = L"";
    RDPCLIENT_MODE mode;
    const char *name;
    char **argv;
    int argc = 0, total, status, result = 1;

    UNREFERENCED_PARAMETER(previous);
    UNREFERENCED_PARAMETER(commandLine);
    UNREFERENCED_PARAMETER(show);

    if (!RdpClientRestrictLibraries()) return 1;
    argv = Utf8Arguments(&argc);
    if (!argv)
        return 1;
    total = argc;
    mode = RdpClientMode(&argc, argv, &name);
    if (mode != RdpClientConnect)
    {
        HideOwnConsole();
        file = EditFile(instance, name, path, ARRAYSIZE(path));
        if (!file || RdpClientConnectDialog(instance, &file, path, ARRAYSIZE(path)) != IDOK)
        {
            result = file ? 0 : 1;
            goto done;
        }
    }
    else if (!RdpClientHasFile(argc, argv) && RdpClientDefaultFile(path, ARRAYSIZE(path)))
        file = RdpClientReadFile(path);
    RdpClientEntry(&entry);
    context = freerdp_client_context_new(&entry);
    if (!context || !RdpClientUseCertificateDialog(context) || !RdpClientPrepareSettings(context->settings) ||
        !RdpClientApplyFile(context->settings, file))
        goto done;
    if (mode == RdpClientConnect)
    {
        freerdp_client_warn_deprecated(argc, argv);
        status = freerdp_client_settings_parse_command_line(context->settings, argc, argv, FALSE);
        if (status)
        {
            result = freerdp_client_settings_command_line_status_print(context->settings, status, argc, argv);
            goto done;
        }
        if (RdpClientHasFile(argc, argv) && !CheckPublisher(instance, context->settings, argv[1]))
            goto done;
    }
    if (RdpClientCompleteSettings(context->settings) && SetTitle(instance, context->settings, mode, argc, argv, path))
    {
        AddDefaultSettings(context->settings);
        result = Connect(context);
    }
done:
    freerdp_client_context_free(context);
    freerdp_client_rdp_file_free(file);
    FreeArguments(argv, total);
    return result;
}

int main(void)
{
    return WinMain(GetModuleHandleW(NULL), NULL, NULL, SW_SHOWDEFAULT);
}
