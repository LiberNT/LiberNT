/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the user and the remote connection of each session, as the local session manager does
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#include <windows.h>

typedef void (*SESSION_STATE_LOG)(const char *fmt, ...);

BOOL SessionStateStart(SESSION_STATE_LOG log);
void SessionStateStop(void);
BOOL SessionStateUserSid(DWORD session, BYTE *sid);
