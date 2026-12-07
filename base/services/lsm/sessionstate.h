/*
 * PROJECT:     LiberNT Local Session Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the user and the remote connection of each session, as the local session manager does
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#include <windows.h>
#include <remoteconsole.h>

typedef void (*SESSION_STATE_LOG)(const char *fmt, ...);

BOOL SessionStateStart(SESSION_STATE_LOG log);
void SessionStateStop(void);
BOOL ProcessIsSystem(DWORD id, DWORD session, const WCHAR *image);
DWORD WinlogonCall(DWORD session, REMOTE_CONSOLE_MESSAGE *message);
