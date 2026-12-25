/*
 * PROJECT:     LiberNT Desktop Window Manager API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Refresh timing shared inside the library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Blocks until the next vertical blank of the primary display; FALSE when the display reports none */
BOOL DwmpWaitForRefresh(void);
