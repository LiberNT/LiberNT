/*
 * PROJECT:     LiberNT wtsapi32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Local session query helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOL wts_session_exists(DWORD SessionId);
BOOL wts_query_session_state(DWORD SessionId, SESSION_STATE_MESSAGE *Message);
WTS_CONNECTSTATE_CLASS WtsDescribeSession(DWORD SessionId, SESSION_STATE_MESSAGE *Message, WCHAR *Station);
BOOL WtsQuerySession(DWORD SessionId, WTS_INFO_CLASS Class, BOOL Wide, void **Buffer, DWORD *Count);
