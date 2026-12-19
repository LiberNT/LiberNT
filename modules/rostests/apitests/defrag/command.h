/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs the defrag command and keeps what it wrote
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The text is kept without carriage returns. */
extern CHAR CommandOutput[64 * 1024];

DWORD RunDefrag(PCWSTR Arguments);
BOOL IsEnglish(VOID);
