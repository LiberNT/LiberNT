/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List a folder on a thread of its own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* Next never waits: E_PENDING says that Message will come to Window, with Param as its lParam, once there is more.
 * Releasing the enumerator cancels the listing. */
HRESULT CreateBackgroundEnum(IShellFolder *Folder, DWORD Flags, HWND Window, UINT Message, LPARAM Param, IEnumIDList **Enum);

/* The same for a folder that is not open yet: opening it can wait as well. */
HRESULT CreateBackgroundEnum(PCIDLIST_ABSOLUTE Pidl, DWORD Flags, HWND Window, UINT Message, LPARAM Param, IEnumIDList **Enum);
