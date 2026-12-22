/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The account a session logs on with
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_CREDS_H_
#define _SMBC_CREDS_H_

/* UTF-8: 256 characters of three bytes each; the name of a server has one byte for each character */
#define SMBC_CRED_MAX_SERVER    255
#define SMBC_CRED_MAX_USER      768
#define SMBC_CRED_MAX_DOMAIN    768
#define SMBC_CRED_MAX_PASSWORD  768

typedef struct _SMBC_CRED_RECORD {
    char Server[SMBC_CRED_MAX_SERVER + 1];
    char User[SMBC_CRED_MAX_USER + 1];
    char Domain[SMBC_CRED_MAX_DOMAIN + 1];
    unsigned char Password[SMBC_CRED_MAX_PASSWORD + 1];
} SMBC_CRED_RECORD;

/* the account a user typed or a dialog completed ("name", "DOMAIN\\name", "\\\\server\\name") into User and
 * Domain; the server's own name as the domain is dropped. Record->Server is set first; 0 when it names no user */
int SmbcCredSetAccount(SMBC_CRED_RECORD *Record, const char *Name);

#endif /* !_SMBC_CREDS_H_ */
