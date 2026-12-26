/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One reply of the control channel's SHARES command
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

static inline const WCHAR *
SmbcSharesType(ULONG Type)
{
    switch (Type & ~(SMB2_SHARE_TYPE_TEMPORARY | SMB2_SHARE_TYPE_HIDDEN))
    {
        case SMB2_SHARE_TYPE_DISKTREE:
            return L"Disk";
        case SMB2_SHARE_TYPE_PRINTQ:
            return L"Print";
        case SMB2_SHARE_TYPE_DEVICE:
            return L"Comm";
        case SMB2_SHARE_TYPE_IPC:
            return L"IPC";
        default:
            return L"Unknown";
    }
}

/* "<Win32 error>\n" and "<share>\t<type>\t<remark>\n" for each share from Start on; ERROR_MORE_DATA when the last one
 * is not in this reply. Returns the length with its NUL */
static inline ULONG
SmbcSharesPage(const struct smb2_share_info_1 *Shares, ULONG Count, ULONG Start, DWORD Error, WCHAR *Reply, ULONG ReplyChars)
{
    enum { VerdictChars = 6 };
    WCHAR Line[2 * SMBC_MAX_NAME + 32], Share[SMBC_MAX_NAME + 1], Remark[SMBC_MAX_NAME + 1];
    ULONG Used = VerdictChars;
    size_t Length;

    Reply[Used] = 0;
    for (; Error == ERROR_SUCCESS && Start < Count; Start++)
    {
        const struct smb2_share_info_1 *Info = &Shares[Start];

        Share[0] = Remark[0] = 0;
        MultiByteToWideChar(CP_UTF8, 0, Info->netname != NULL ? Info->netname : "", -1, Share, ARRAYSIZE(Share));
        Share[ARRAYSIZE(Share) - 1] = 0;
        MultiByteToWideChar(CP_UTF8, 0, Info->remark != NULL ? Info->remark : "", -1, Remark, ARRAYSIZE(Remark));
        Remark[ARRAYSIZE(Remark) - 1] = 0;
        _snwprintf(Line, ARRAYSIZE(Line), L"%ls\t%ls\t%ls\n", Share, SmbcSharesType(Info->type), Remark);
        Line[ARRAYSIZE(Line) - 1] = 0;
        Length = wcslen(Line);
        if (Used + Length >= ReplyChars)
        {
            Error = ERROR_MORE_DATA;
            break;
        }
        wcscpy(Reply + Used, Line);
        Used += (ULONG)Length;
    }
    _snwprintf(Line, ARRAYSIZE(Line), L"%lu\n", (ULONG)Error);
    Length = wcslen(Line);
    if (Length > VerdictChars)
        return 0;
    CopyMemory(Reply, Line, Length * sizeof(WCHAR));
    MoveMemory(Reply + Length, Reply + VerdictChars, (Used - VerdictChars + 1) * sizeof(WCHAR));
    return (ULONG)Length + Used - VerdictChars + 1;
}
