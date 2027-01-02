/*
 * PROJECT:     LiberNT Direct3D 11 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     When the display may still read the next buffer of a primary chain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define NATIVE_DEFAULT_LATENCY 3
#define NATIVE_SCANOUT_BUFFERS (NATIVE_DEFAULT_LATENCY + 2)

/* A present returns once at most QueuedLimit flips wait for the display. The display
 * then reads one more buffer, and a chain without a further one hands that out next. */
static inline BOOL NativePrimaryMayBeShown(UINT BufferCount, UINT QueuedLimit)
{
    return BufferCount < QueuedLimit + 2;
}
