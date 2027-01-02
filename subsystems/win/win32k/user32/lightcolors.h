/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The light system colors inside user32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

void LightColorsProcessAttach(void);
BOOL SetSystemColorTable(INT Count, const INT *Indices, const COLORREF *Colors);
