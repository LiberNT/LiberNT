/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The session slots, as the session driver entry uses them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID W32kLockSessions(VOID);
VOID W32kUnlockSessions(VOID);
NTSTATUS W32kCreateSessionState(_Outptr_ PW32K_SESSION_STATE *Created);
BOOLEAN W32kSessionHasState(VOID);
