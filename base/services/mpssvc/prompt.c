/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The dialog that asks whether a listening program may be reached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdlib.h>

#include "mpssvc_policy.h"
#include "resource.h"

typedef struct _MPS_PROMPT
{
    ULONG Profiles;
    PCWSTR Path;
} MPS_PROMPT;

static INT_PTR CALLBACK
MpsPromptProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    const MPS_PROMPT *Prompt;
    PCWSTR Leaf;
    DWORD Answer;
    HICON Icon;

    switch (Message)
    {
        case WM_INITDIALOG:
            Prompt = (const MPS_PROMPT *)LParam;
            Leaf = wcsrchr(Prompt->Path, L'\\');
            SetDlgItemTextW(Window, IDC_PROMPT_NAME, Leaf != NULL ? Leaf + 1 : Prompt->Path);
            SetDlgItemTextW(Window, IDC_PROMPT_PATH, Prompt->Path);
            Icon = LoadIconW(NULL, (PCWSTR)IDI_SHIELD);
            if (Icon == NULL)
                Icon = LoadIconW(NULL, (PCWSTR)IDI_WARNING);
            SendDlgItemMessageW(Window, IDC_PROMPT_ICON, STM_SETICON, (WPARAM)Icon, 0);
            ShowWindow(GetDlgItem(Window, IDC_PROMPT_DOMAIN),
                       (Prompt->Profiles & MPS_PROFILE_DOMAIN) ? SW_SHOW : SW_HIDE);
            CheckDlgButton(Window, IDC_PROMPT_DOMAIN, (Prompt->Profiles & MPS_PROFILE_DOMAIN) != 0);
            CheckDlgButton(Window, IDC_PROMPT_PRIVATE, (Prompt->Profiles & MPS_PROFILE_PRIVATE) != 0);
            CheckDlgButton(Window, IDC_PROMPT_PUBLIC, (Prompt->Profiles & MPS_PROFILE_PUBLIC) != 0);
            SetForegroundWindow(Window);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(WParam) == IDOK)
            {
                Answer = MPS_PROMPT_ALLOW;
                if (IsDlgButtonChecked(Window, IDC_PROMPT_DOMAIN))
                    Answer |= MPS_PROFILE_DOMAIN;
                if (IsDlgButtonChecked(Window, IDC_PROMPT_PRIVATE))
                    Answer |= MPS_PROFILE_PRIVATE;
                if (IsDlgButtonChecked(Window, IDC_PROMPT_PUBLIC))
                    Answer |= MPS_PROFILE_PUBLIC;
                EndDialog(Window, Answer);
                return TRUE;
            }
            if (LOWORD(WParam) == IDCANCEL)
            {
                EndDialog(Window, MPS_PROMPT_BLOCK);
                return TRUE;
            }
            break;
    }
    return FALSE;
}

int
MpsRunPrompt(
    _In_ ULONG Profiles,
    _In_ PCWSTR Path)
{
    MPS_PROMPT Prompt = { Profiles, Path };
    INT_PTR Answer;

    Answer = DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_PROMPT), NULL,
                             MpsPromptProc, (LPARAM)&Prompt);
    return Answer > 0 ? (int)Answer : 0;
}
