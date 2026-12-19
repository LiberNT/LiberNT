/*
 * PROJECT:     LiberNT kernel debugger
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells the desktop that the remote assistance key has come
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Synchronization event, set after the key is in the registry. The window manager lives in session space, so the
 * debugger cannot call it */
#define KD_ASSIST_KEY_EVENT         L"\\KernelObjects\\KdAssistKey"
