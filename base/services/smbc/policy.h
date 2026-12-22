/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the administrator allows for a server: unsigned sessions and guest logons
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_POLICY_H_
#define _SMBC_POLICY_H_

typedef struct _SMBC_POLICY {
    BOOL Sign;            /* the session has to be signed */
    BOOL Guest;           /* a server may answer a logon with its guest account */
    BOOL GuestUnsigned;   /* and does so without signing, which a guest session cannot have */
} SMBC_POLICY, *PSMBC_POLICY;

VOID SmbcPolicyLoad(PCWSTR Server, PSMBC_POLICY Policy);

#endif /* !_SMBC_POLICY_H_ */
