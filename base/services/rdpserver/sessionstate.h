/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ask the local session manager for the user of a session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

#include <windows.h>

BOOL SessionStateUserSidAndFlags(DWORD session, BYTE *sid, ULONG *flags);
BOOL SessionStateUserSid(DWORD session, BYTE *sid);
