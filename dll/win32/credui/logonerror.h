/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the errors of a server mean to the user
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* the string that explains Error, or 0 for the system's own text */
static inline UINT
LogonErrorText(DWORD Error)
{
    switch (Error)
    {
        case ERROR_INVALID_PASSWORD:
        case ERROR_LOGON_FAILURE:
        case ERROR_NO_SUCH_USER:
            return IDS_WHY_PASSWORD;
        case ERROR_ACCESS_DENIED:
        case ERROR_NETWORK_ACCESS_DENIED:
            return IDS_WHY_DENIED;
        case ERROR_SMB_GUEST_LOGON_BLOCKED:
            return IDS_WHY_GUEST;
        case ERROR_INVALID_LOGON_HOURS:
        case ERROR_INVALID_WORKSTATION:
        case ERROR_LOGON_TYPE_NOT_GRANTED:
            return IDS_WHY_RESTRICTED;
        case ERROR_ACCOUNT_RESTRICTION:
            return IDS_WHY_BLANK;
        case ERROR_PASSWORD_EXPIRED:
        case ERROR_PASSWORD_MUST_CHANGE:
            return IDS_WHY_EXPIRED;
        case ERROR_ACCOUNT_DISABLED:
        case ERROR_ACCOUNT_EXPIRED:
            return IDS_WHY_DISABLED;
        case ERROR_ACCOUNT_LOCKED_OUT:
            return IDS_WHY_LOCKED;
        case ERROR_BAD_USERNAME:
            return IDS_WHY_NAME;
        case ERROR_BAD_NETPATH:
        case ERROR_REM_NOT_LIST:
        case ERROR_SEM_TIMEOUT:
        case ERROR_NETWORK_UNREACHABLE:
        case ERROR_HOST_UNREACHABLE:
        case ERROR_CONNECTION_REFUSED:
            return IDS_WHY_NO_ANSWER;
        case ERROR_NETNAME_DELETED:
        case ERROR_UNEXP_NET_ERR:
        case ERROR_CONNECTION_ABORTED:
            return IDS_WHY_LOST;
        case ERROR_SESSION_CREDENTIAL_CONFLICT:
            return IDS_WHY_CONFLICT;
        case ERROR_BAD_NET_NAME:
            return IDS_WHY_NO_SHARE;
        default:
            return 0;
    }
}
