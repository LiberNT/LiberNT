/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A logon window that stays open until the logon succeeded
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define LNT_LOGON_PROMPT_ENTRY "LntCredUIPromptForLogon"
#define LNT_NETWORK_ERROR_ENTRY "LntNetworkErrorText"

/* What the error of a server means to the user, or the system's text for it. The characters, or 0. */
typedef DWORD (WINAPI *PLNT_NETWORK_ERROR)(DWORD Error, PWSTR Text, DWORD Chars);

/* Runs on its own thread; *Retry keeps the window open with the error, for another account */
typedef DWORD (CALLBACK *PLNT_LOGON_ATTEMPT)(PVOID Context, PCWSTR User, PCWSTR Password, BOOL Save, BOOL *Retry);

/* ERROR_CANCELLED when the user gave up, even if the attempt under way then succeeded */
typedef DWORD (WINAPI *PLNT_LOGON_PROMPT)(HWND Owner, PCWSTR Target, PCWSTR User, DWORD Error, BOOL Save,
                                          PLNT_LOGON_ATTEMPT Attempt, PVOID Context);
