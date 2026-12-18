/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include "client.h"

BOOL RdpClientPrepareSettings(rdpSettings *settings)
{
    assert(settings);
    return freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, TRUE);
}

BOOL RdpClientCompleteSettings(rdpSettings *settings)
{
    assert(settings);
    if (freerdp_settings_get_bool(settings, FreeRDP_RemoteConsoleAudio))
        return freerdp_settings_set_bool(settings, FreeRDP_AudioPlayback, FALSE);
    return TRUE;
}
