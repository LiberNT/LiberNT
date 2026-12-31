/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/addin.h>
#include <freerdp/client/channels.h>
#include <freerdp/channels/rdpdr.h>
#include <freerdp/config.h>
#include "client.h"
#include "openh264.h"

static const struct
{
    UINT32 Type;
    FreeRDP_Settings_Keys_Bool Setting;
    const char *Service;
} DeviceServices[] = {
    { RDPDR_DTYP_FILESYSTEM, FreeRDP_RedirectDrives, "drive" },
    { RDPDR_DTYP_PRINT, FreeRDP_RedirectPrinters, "printer" },
    { RDPDR_DTYP_SMARTCARD, FreeRDP_RedirectSmartCards, "smartcard" },
    { RDPDR_DTYP_SERIAL, FreeRDP_RedirectSerialPorts, "serial" },
    { RDPDR_DTYP_PARALLEL, FreeRDP_RedirectParallelPorts, "parallel" },
};

BOOL RdpClientHasWebAccount(void)
{
#if defined(WITH_AAD)
    return TRUE;
#else
    return FALSE;
#endif
}

BOOL RdpClientHasDeviceService(UINT32 type)
{
    size_t i;
    for (i = 0; i < ARRAYSIZE(DeviceServices); ++i)
    {
        if (DeviceServices[i].Type == type)
            return freerdp_channels_load_static_addin_entry(DeviceServices[i].Service, NULL, NULL,
                                                          FREERDP_ADDIN_CHANNEL_DEVICE) != NULL;
    }
    return FALSE;
}

BOOL RdpClientDropDevices(rdpSettings *settings, UINT32 type)
{
    RDPDR_DEVICE *device;
    assert(settings);
    while ((device = freerdp_device_collection_find_type(settings, type)))
    {
        if (!freerdp_device_collection_del(settings, device))
            return FALSE;
        freerdp_device_free(device);
    }
    return TRUE;
}

static BOOL DropMissingDeviceServices(rdpSettings *settings)
{
    size_t i;
    for (i = 0; i < ARRAYSIZE(DeviceServices); ++i)
    {
        if (RdpClientHasDeviceService(DeviceServices[i].Type))
            continue;
        if (!freerdp_settings_set_bool(settings, DeviceServices[i].Setting, FALSE) ||
            !RdpClientDropDevices(settings, DeviceServices[i].Type))
            return FALSE;
    }
    return TRUE;
}

BOOL RdpClientRestrictLibraries(void)
{
    return SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

RDPCLIENT_MODE RdpClientMode(int *argc, char **argv, const char **file)
{
    int i;
    assert(argc);
    assert(argv || *argc == 0);
    assert(file);
    *file = NULL;
    if (*argc <= 1)
        return RdpClientDialog;
    for (i = 1; i < *argc; ++i)
    {
        if (_stricmp(argv[i], "/edit") && _stricmp(argv[i], "-edit"))
            continue;
        char *option = argv[i], *name;
        if (i + 1 >= *argc)
            return RdpClientDialog;
        name = argv[i + 1];
        memmove(&argv[i], &argv[i + 2], (size_t)(*argc - i - 2) * sizeof(*argv));
        *argc -= 2;
        argv[*argc] = option;
        argv[*argc + 1] = name;
        *file = name;
        return RdpClientEdit;
    }
    return RdpClientConnect;
}

BOOL RdpClientHasFile(int argc, char **argv)
{
    size_t length;
    assert(argv || argc == 0);
    if (argc < 2)
        return FALSE;
    length = strlen(argv[1]);
    return length > 4 && !_stricmp(argv[1] + length - 4, ".rdp");
}

BOOL RdpClientApplyFile(rdpSettings *settings, const rdpFile *file)
{
    assert(settings);
    return !file || freerdp_client_populate_settings_from_rdp_file(file, settings);
}

BOOL RdpClientPrepareSettings(rdpSettings *settings)
{
    assert(settings);
    return freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, TRUE) &&
           freerdp_settings_set_bool(settings, FreeRDP_RedirectPrinters, TRUE) &&
           freerdp_settings_set_uint32(settings, FreeRDP_Floatbar, RDPCLIENT_CONNECTION_BAR);
}

BOOL RdpClientCompleteSettings(rdpSettings *settings)
{
    assert(settings);
    if (!DropMissingDeviceServices(settings))
        return FALSE;
    if (freerdp_settings_get_bool(settings, FreeRDP_RemoteConsoleAudio) &&
        !freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, FALSE))
        return FALSE;
    if (freerdp_settings_get_bool(settings, FreeRDP_SupportDisplayControl) &&
        !freerdp_settings_set_bool(settings, FreeRDP_DynamicResolutionUpdate,
                                   !freerdp_settings_get_bool(settings, FreeRDP_SmartSizing)))
        return FALSE;
    if (OpenH264ClientEnabled() && OpenH264Load())
        return TRUE;
    return freerdp_settings_set_bool(settings, FreeRDP_GfxH264, FALSE) &&
           freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444, FALSE) &&
           freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444v2, FALSE);
}

BOOL RdpClientIsAdmin(void)
{
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID admins = NULL;
    BOOL member = FALSE;
    if (!AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0,
                                  0, 0, &admins))
        return FALSE;
    if (!CheckTokenMembership(NULL, admins, &member))
        member = FALSE;
    FreeSid(admins);
    return member;
}

BOOL RdpClientSetTitle(rdpSettings *settings, const char *file, const char *product)
{
    const char *host, *name = NULL, *extension, *next;
    char address[300], *title;
    size_t length, nameLength = 0;
    UINT32 port;
    BOOL result;
    assert(settings);
    assert(product);
    if (freerdp_settings_get_string(settings, FreeRDP_WindowTitle))
        return TRUE;
    host = freerdp_settings_get_string(settings, FreeRDP_ServerHostname);
    if (!host)
        host = "";
    port = freerdp_settings_get_uint32(settings, FreeRDP_ServerPort);
    if (port == 3389)
        _snprintf(address, sizeof(address), "%s", host);
    else if (strchr(host, ':'))
        _snprintf(address, sizeof(address), "[%s]:%u", host, port);
    else
        _snprintf(address, sizeof(address), "%s:%u", host, port);
    address[sizeof(address) - 1] = '\0';
    if (file)
    {
        name = file;
        for (next = file; *next; ++next)
        {
            if (*next == '\\' || *next == '/')
                name = next + 1;
        }
        extension = strrchr(name, '.');
        nameLength = extension ? (size_t)(extension - name) : strlen(name);
    }
    length = nameLength + strlen(address) + strlen(product) + 7;
    title = malloc(length);
    if (!title)
        return FALSE;
    if (name)
        _snprintf(title, length, "%.*s - %s - %s", (int)nameLength, name, address, product);
    else
        _snprintf(title, length, "%s - %s", address, product);
    title[length - 1] = '\0';
    result = freerdp_settings_set_string(settings, FreeRDP_WindowTitle, title);
    free(title);
    return result;
}
