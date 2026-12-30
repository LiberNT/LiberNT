/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of accounts, asked for on a thread of their own because a server may have to answer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

typedef struct _ACCOUNT_LOOKUP ACCOUNT_LOOKUP, *PACCOUNT_LOOKUP;

typedef struct _ACCOUNT_NAME {
    LIST_ENTRY Entry;
    DWORD Error;            /* ERROR_NONE_MAPPED: there is no such account */
    SID_NAME_USE Use;
    PWSTR Name;
    PWSTR Domain;           /* the computer, for the groups that every computer has */
    BYTE Sid[ANYSIZE_ARRAY];
} ACCOUNT_NAME, *PACCOUNT_NAME;

/* Message is posted to the window for each name there is to take */
PACCOUNT_LOOKUP
AccountLookupCreate(HWND Window, UINT Message, PCWSTR Server);

/* no message comes after this; a name that is being looked up is dropped */
VOID
AccountLookupClose(PACCOUNT_LOOKUP Lookup);

BOOL
AccountLookupAsk(PACCOUNT_LOOKUP Lookup, PSID Sid);

/* NULL when there is none; to be freed with AccountNameFree */
PACCOUNT_NAME
AccountLookupTake(PACCOUNT_LOOKUP Lookup);

VOID
AccountNameFree(PACCOUNT_NAME Name);
