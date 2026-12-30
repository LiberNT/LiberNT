/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a device without real message interrupts gets on each architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _KMT_MESSAGE_SUPPORT
{
    BOOLEAN StartsWithManyMessages;
    BOOLEAN MayConnectNoMessages;
} KMT_MESSAGE_SUPPORT;

extern const KMT_MESSAGE_SUPPORT KmtMessageSupport;
