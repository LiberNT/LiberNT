/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the recently viewed sites and their icons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Runs on a thread of its own; the caller frees the data */
typedef BOOL (*RECENT_FETCH)(PCWSTR Url, PSTR *Data, SIZE_T *Length);

void RecentStartup(RECENT_FETCH Fetch);
void RecentAdd(const char *Url, const char *Title, const char *Html, SIZE_T Length);
void RecentRemove(const char *Url);
void RecentClear(void);
char *RecentPage(const char *Logo, const char *Hint, const char *Heading, const char *Clear, SIZE_T *Length);
