/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The LOGON command of the control channel: an account for a server, tried at once
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * "LOGON|<server>[\<share>]|<user length>|<password length>|<user><password>". A length is a decimal number, or "-"
 * when the caller names no user or no password. The share only chooses between the errors for a refusal. The reply is the status reply of mapping_control.h.
 * "CHECK|..." asks the server for the same logon and ends it: the connection in use stays as it is.
 */
#ifndef _SMBC_LOGON_H_
#define _SMBC_LOGON_H_

#include <windef.h>
#include <winbase.h>
#include <stdio.h>
#include <wchar.h>

#define SMBC_LOGON_COMMAND        L"LOGON|"
#define SMBC_LOGON_CHECK_COMMAND  L"CHECK|"
#define SMBC_LOGON_COMMAND_CHARS  6      /* of either */
#define SMBC_LOGON_SERVER_CHARS   256
#define SMBC_LOGON_SHARE_CHARS    81
#define SMBC_LOGON_TARGET_CHARS   (SMBC_LOGON_SERVER_CHARS + SMBC_LOGON_SHARE_CHARS)
#define SMBC_LOGON_USER_CHARS     514
#define SMBC_LOGON_PASSWORD_CHARS 257
#define SMBC_LOGON_TIMEOUT_MS     60000

typedef struct _SMBC_LOGON {
    WCHAR Server[SMBC_LOGON_SERVER_CHARS];
    WCHAR Share[SMBC_LOGON_SHARE_CHARS];
    BOOL Check;
    BOOL HaveUser;
    BOOL HavePassword;
    WCHAR User[SMBC_LOGON_USER_CHARS];
    WCHAR Password[SMBC_LOGON_PASSWORD_CHARS];
} SMBC_LOGON, *PSMBC_LOGON;

static inline BOOL
SmbcLogonIsCommand(PCWSTR Text)
{
    return wcsncmp(Text, SMBC_LOGON_COMMAND, SMBC_LOGON_COMMAND_CHARS) == 0 ||
           wcsncmp(Text, SMBC_LOGON_CHECK_COMMAND, SMBC_LOGON_COMMAND_CHARS) == 0;
}

/* the command's characters with its NUL, or 0 when a field is too long or Text is too small */
static inline ULONG
SmbcLogonEncodeCommand(PCWSTR Command, PCWSTR Target, PCWSTR User, PCWSTR Password, PWSTR Text, ULONG Chars)
{
    WCHAR UserLength[12] = L"-", PasswordLength[12] = L"-";
    PCWSTR Share = wcschr(Target, L'\\');
    size_t ServerLength = Share != NULL ? (size_t)(Share - Target) : wcslen(Target);
    int Length;

    if (ServerLength == 0 || ServerLength >= SMBC_LOGON_SERVER_CHARS || wcschr(Target, L'|') != NULL ||
        (Share != NULL && (Share[1] == 0 || wcslen(Share + 1) >= SMBC_LOGON_SHARE_CHARS || wcschr(Share + 1, L'\\') != NULL)) ||
        (User != NULL && wcslen(User) >= SMBC_LOGON_USER_CHARS) ||
        (Password != NULL && wcslen(Password) >= SMBC_LOGON_PASSWORD_CHARS))
        return 0;
    if (User != NULL)
        _snwprintf(UserLength, 12, L"%u", (ULONG)wcslen(User));
    if (Password != NULL)
        _snwprintf(PasswordLength, 12, L"%u", (ULONG)wcslen(Password));
    Length = _snwprintf(Text, Chars, L"%ls%ls|%ls|%ls|%ls%ls", Command, Target, UserLength, PasswordLength,
                        User != NULL ? User : L"", Password != NULL ? Password : L"");
    return Length < 0 || (ULONG)Length >= Chars ? 0 : (ULONG)Length + 1;
}

static inline ULONG
SmbcLogonEncode(PCWSTR Target, PCWSTR User, PCWSTR Password, PWSTR Text, ULONG Chars)
{
    return SmbcLogonEncodeCommand(SMBC_LOGON_COMMAND, Target, User, Password, Text, Chars);
}

static inline BOOL
SmbcLogonLength(PCWSTR *Text, ULONG Limit, BOOL *Have, PULONG Length)
{
    PCWSTR Next = *Text;

    *Length = 0;
    *Have = *Next != L'-';
    if (!*Have)
        Next++;
    else if (*Next < L'0' || *Next > L'9')
        return FALSE;
    for (; *Next >= L'0' && *Next <= L'9' && *Have; Next++)
    {
        *Length = *Length * 10 + (*Next - L'0');
        if (*Length >= Limit)
            return FALSE;
    }
    if (*Next != L'|')
        return FALSE;
    *Text = Next + 1;
    return TRUE;
}

static inline BOOL
SmbcLogonDecode(PCWSTR Text, PSMBC_LOGON Logon)
{
    ULONG UserLength, PasswordLength;
    PCWSTR End, Share;

    ZeroMemory(Logon, sizeof(*Logon));
    if (!SmbcLogonIsCommand(Text))
        return FALSE;
    Logon->Check = Text[0] == SMBC_LOGON_CHECK_COMMAND[0];
    Text += SMBC_LOGON_COMMAND_CHARS;
    End = wcschr(Text, L'|');
    if (End == NULL)
        return FALSE;
    for (Share = Text; Share < End && *Share != L'\\'; Share++)
        ;
    if (Share == Text || Share - Text >= SMBC_LOGON_SERVER_CHARS || Share + 1 == End ||
        End - Share > SMBC_LOGON_SHARE_CHARS)
        return FALSE;
    CopyMemory(Logon->Server, Text, (Share - Text) * sizeof(WCHAR));
    if (Share < End)
        CopyMemory(Logon->Share, Share + 1, (End - Share - 1) * sizeof(WCHAR));
    Text = End + 1;
    if (!SmbcLogonLength(&Text, SMBC_LOGON_USER_CHARS, &Logon->HaveUser, &UserLength) ||
        !SmbcLogonLength(&Text, SMBC_LOGON_PASSWORD_CHARS, &Logon->HavePassword, &PasswordLength) ||
        wcslen(Text) != UserLength + PasswordLength)
        return FALSE;
    CopyMemory(Logon->User, Text, UserLength * sizeof(WCHAR));
    CopyMemory(Logon->Password, Text + UserLength, PasswordLength * sizeof(WCHAR));
    return TRUE;
}

#endif /* !_SMBC_LOGON_H_ */
