/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The logon window
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <wincred.h>
#include <libernt/logonprompt.h>

typedef struct _LOGON_PROMPT
{
    HWND Owner;
    PCWSTR Target;
    PCWSTR Heading;
    PCWSTR Message;
    DWORD Error;
    BOOL KeepUser;
    BOOL ShowSave;
    BOOL Save;
    PLNT_LOGON_ATTEMPT Attempt;
    PVOID Context;
    WCHAR User[CREDUI_MAX_USERNAME_LENGTH + 1];
    WCHAR Password[CREDUI_MAX_PASSWORD_LENGTH + 1];
} LOGON_PROMPT, *PLOGON_PROMPT;

#ifdef __cplusplus
extern "C"
#endif
DWORD ShowLogonPrompt(PLOGON_PROMPT Prompt);
