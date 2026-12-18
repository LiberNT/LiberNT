/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include "client.h"
#include "openh264.h"

BOOL RdpClientRestrictLibraries(void)
{
    return SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

BOOL RdpClientPrepareSettings(rdpSettings *settings)
{
    assert(settings);
    return freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, TRUE);
}

BOOL RdpClientCompleteSettings(rdpSettings *settings)
{
    assert(settings);
    if (freerdp_settings_get_bool(settings, FreeRDP_RemoteConsoleAudio) &&
        !freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, FALSE))
        return FALSE;
    if (OpenH264ClientEnabled() && OpenH264Load()) return TRUE;
    return freerdp_settings_set_bool(settings, FreeRDP_GfxH264, FALSE) &&
           freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444, FALSE) &&
           freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444v2, FALSE);
}
