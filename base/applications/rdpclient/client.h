/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings the Remote Desktop client applies around the command line
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <freerdp/settings.h>

BOOL RdpClientRestrictLibraries(void);
BOOL RdpClientPrepareSettings(rdpSettings *settings);
BOOL RdpClientCompleteSettings(rdpSettings *settings);
