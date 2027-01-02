/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up the icons of a folder's items away from its window's thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

class CIconLoader;

/* Message is posted to Window whenever TakeLoadedIcon has something new to give */
CIconLoader *CreateIconLoader(PCIDLIST_ABSOLUTE Folder, HWND Window, UINT Message);
/* Cookie comes back with the answer; FALSE if no thread can do it. An item already on its way is not asked for twice */
BOOL RequestIcon(CIconLoader *Loader, PCUITEMID_CHILD Item, LPARAM Cookie);
/* the caller frees Item with ILFree; Image is -1 if there is no icon */
BOOL TakeLoadedIcon(CIconLoader *Loader, PITEMID_CHILD *Item, LPARAM *Cookie, INT *Image);
/* the item of Cookie changed: an icon on its way for it may be the old one */
void ForgetIcon(CIconLoader *Loader, LPARAM Cookie);
/* never waits: a lookup that still runs ends by itself, and its answer is dropped */
void CloseIconLoader(CIconLoader *Loader);
void ApplyLoadedIcon(HWND List, INT Item, INT Current, INT Image);
