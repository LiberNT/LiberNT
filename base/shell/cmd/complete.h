/*
 * PROJECT:     LiberNT Command Prompt
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Subcommand and registry key tab-completion helpers
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#pragma once

#define WCMD_COMPLETE_BASE_DELIMS  L",=;~!^&()+{}[]"
#define WCMD_COMPLETE_PATH_DELIMS  L" " WCMD_COMPLETE_BASE_DELIMS

typedef void (*WCMD_COMPLETE_ADD_ENTRY_FN)(void *context, const WCHAR *name, DWORD attributes);

int WCMD_complete_find_command_start(const WCHAR *inputBuffer, int pos);
BOOL WCMD_complete_subcommands(const WCHAR *inputBuffer, int search_pos, BOOL user_specified_quotes,
                               const WCHAR *searchstr, WCMD_COMPLETE_ADD_ENTRY_FN add_fn, void *context);
BOOL WCMD_complete_reg_keys(const WCHAR *inputBuffer, int search_pos, BOOL user_specified_quotes,
                            const WCHAR *searchstr, WCMD_COMPLETE_ADD_ENTRY_FN add_fn, void *context);
