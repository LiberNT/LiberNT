/*
 * PROJECT:     LiberNT network API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shares of a server as the SMB client engine lists them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define ENGINE_SHARES_TIMEOUT_MS 60000

static DWORD
EngineShareType(PCWSTR Text)
{
    if (!wcscmp(Text, L"Print"))
        return STYPE_PRINTQ;
    if (!wcscmp(Text, L"Comm"))
        return STYPE_DEVICE;
    if (!wcscmp(Text, L"IPC"))
        return STYPE_IPC;
    return wcscmp(Text, L"Disk") ? STYPE_SPECIAL : STYPE_DISKTREE;
}

/* Windows 11 knows only two failures here: the account, and everything else */
static NET_API_STATUS
EngineShareError(DWORD Error)
{
    switch (Error)
    {
        case ERROR_ACCESS_DENIED:
        case ERROR_INVALID_PASSWORD:
        case ERROR_LOGON_FAILURE:
        case ERROR_ACCOUNT_RESTRICTION:
        case ERROR_INVALID_LOGON_HOURS:
        case ERROR_INVALID_WORKSTATION:
        case ERROR_PASSWORD_EXPIRED:
        case ERROR_ACCOUNT_DISABLED:
            return ERROR_ACCESS_DENIED;
        case ERROR_NOT_ENOUGH_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        default:
            return ERROR_BAD_NETPATH;
    }
}

static BOOL
EngineShareLine(PWSTR *Cursor, PWSTR Fields[3])
{
    PWSTR Line = *Cursor, End = wcschr(Line, L'\n'), Tab;
    ULONG i;

    if (End == NULL)
        return FALSE;
    *End = 0;
    *Cursor = End + 1;
    for (i = 0; i < 3; i++)
    {
        Fields[i] = Line;
        Tab = wcschr(Line, L'\t');
        Line = Tab != NULL ? Tab + 1 : End;
        if (Tab != NULL)
            *Tab = 0;
    }
    return TRUE;
}

/* the text of all shares, a page at a time; ERROR_GEN_FAILURE when there is no engine to ask */
static NET_API_STATUS
EngineShareText(PCWSTR Server, PWSTR *Text, PDWORD Lines)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[SMBC_CTL_PAYLOAD_CHARS], *Page, *End;
    ULONG ReplyChars, PageLines, Verdict;
    DWORD Error;
    size_t Used = 0;
    PWSTR Whole = NULL, Larger;
    INT Length;

    *Lines = 0;
    do
    {
        Length = _snwprintf(Request, ARRAYSIZE(Request) - 1, L"SHARES|%s|%lu", Server, *Lines);
        Request[ARRAYSIZE(Request) - 1] = 0;
        Error = Length < 0 ? ERROR_INVALID_PARAMETER
                           : SmbcCtlExecuteWait(Request, Reply, ARRAYSIZE(Reply), &ReplyChars, ENGINE_SHARES_TIMEOUT_MS);
        if (Error != NO_ERROR)
        {
            LocalFree(Whole);
            return ERROR_GEN_FAILURE;
        }
        Reply[ARRAYSIZE(Reply) - 1] = 0;
        End = wcschr(Reply, L'\n');
        if (End != NULL)
            *End = 0;
        if (End == NULL || !SmbcMappingGetDecimal(Reply, &Verdict))
        {
            LocalFree(Whole);
            return ERROR_GEN_FAILURE;
        }
        Error = Verdict;
        Page = End + 1;
        for (PageLines = 0, End = Page; (End = wcschr(End, L'\n')) != NULL; End++)
            PageLines++;
        if ((Error != NO_ERROR && Error != ERROR_MORE_DATA) || (Error == ERROR_MORE_DATA && PageLines == 0))
        {
            LocalFree(Whole);
            return EngineShareError(Error);
        }
        Larger = LocalAlloc(LMEM_FIXED, (Used + wcslen(Page) + 1) * sizeof(WCHAR));
        if (Larger == NULL)
        {
            LocalFree(Whole);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        if (Whole != NULL)
            CopyMemory(Larger, Whole, Used * sizeof(WCHAR));
        wcscpy(Larger + Used, Page);
        LocalFree(Whole);
        Whole = Larger;
        Used += wcslen(Page);
        *Lines += PageLines;
    } while (Error == ERROR_MORE_DATA);
    *Text = Whole;
    return NERR_Success;
}

/* SHARE_INFO_0 or SHARE_INFO_1 records and their strings in one buffer. Without MAX_PREFERRED_LENGTH, the records that
 * fit in prefmaxlen from *resume_handle on, and ERROR_MORE_DATA while there are more */
static NET_API_STATUS
NetShareEnumFromEngine(PCWSTR servername, DWORD level, LPBYTE *bufptr, DWORD prefmaxlen, LPDWORD entriesread,
                       LPDWORD totalentries, LPDWORD resume_handle)
{
    DWORD Lines, Index, First = resume_handle != NULL ? *resume_handle : 0, Fitted = 0;
    DWORD RecordSize = level == 0 ? sizeof(SHARE_INFO_0) : sizeof(SHARE_INFO_1);
    size_t Bytes = 0, NameBytes, RemarkBytes;
    PWSTR Text = NULL, Cursor, Strings, Fields[3];
    NET_API_STATUS Status;
    LPBYTE Buffer;

    Status = EngineShareText(servername, &Text, &Lines);
    if (Status != NERR_Success)
        return Status;
    *totalentries = First < Lines ? Lines - First : 0;
    if (*totalentries == 0)
    {
        LocalFree(Text);
        return NERR_Success;
    }
    Status = NetApiBufferAllocate((DWORD)(*totalentries * RecordSize + (wcslen(Text) + Lines) * sizeof(WCHAR)), (PVOID *)&Buffer);
    if (Status != NERR_Success)
    {
        LocalFree(Text);
        return Status;
    }
    Strings = (PWSTR)(Buffer + *totalentries * RecordSize);
    for (Index = 0, Cursor = Text; EngineShareLine(&Cursor, Fields); Index++)
    {
        if (Index < First)
            continue;
        NameBytes = (wcslen(Fields[0]) + 1) * sizeof(WCHAR);
        RemarkBytes = level == 0 ? 0 : (wcslen(Fields[2]) + 1) * sizeof(WCHAR);
        Bytes += RecordSize + NameBytes + RemarkBytes;
        if (prefmaxlen != MAX_PREFERRED_LENGTH && Bytes > prefmaxlen)
            break;
        if (level == 0)
        {
            ((PSHARE_INFO_0)Buffer)[Fitted].shi0_netname = Strings;
        }
        else
        {
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_netname = Strings;
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_type = EngineShareType(Fields[1]);
            ((PSHARE_INFO_1)Buffer)[Fitted].shi1_remark = (PWSTR)((LPBYTE)Strings + NameBytes);
            CopyMemory((LPBYTE)Strings + NameBytes, Fields[2], RemarkBytes);
        }
        CopyMemory(Strings, Fields[0], NameBytes);
        Strings = (PWSTR)((LPBYTE)Strings + NameBytes + RemarkBytes);
        Fitted++;
    }
    LocalFree(Text);
    *entriesread = Fitted;
    if (Fitted == 0)
    {
        NetApiBufferFree(Buffer);
        return NERR_BufTooSmall;
    }
    *bufptr = Buffer;
    if (resume_handle != NULL)
        *resume_handle = Fitted == *totalentries ? 0 : First + Fitted;
    return Fitted == *totalentries ? NERR_Success : ERROR_MORE_DATA;
}
