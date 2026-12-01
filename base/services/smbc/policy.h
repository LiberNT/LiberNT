/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The B1 policy: the decision over plain values (no Windows headers,
 *              so the host compiles and tests it)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_POLICY_H_
#define _SMBC_POLICY_H_

/* what the lookup found before the policy decides */
#define SMBC_PROMPT_NONE        0   /* nobody could be asked (no interactive logon) */
#define SMBC_PROMPT_ANSWERED    1   /* the helper returned an account */
#define SMBC_PROMPT_CANCELLED   2   /* the user dismissed the dialog */
#define SMBC_PROMPT_TIMEOUT     3   /* no answer within the connect budget */
#define SMBC_PROMPT_GUEST       4   /* the user chose to continue as guest */

typedef struct _SMBC_POLICY_INPUT {
    int ConfigSign;              /* the engine's default: signing required unless a server says otherwise */
    int PolicySign;              /* HKLM policy RequireSecuritySignature: -1 unset, 0 no, 1 yes */
    int PolicyGuest;             /* HKLM policy AllowInsecureGuestAuth: 0 refused, 1 allowed */
    int ServerSign;              /* the server's switch SigningRequired: -1 unset, 0 no, 1 yes */
    int ServerGuest;             /* the server's switch AllowGuest: 0 no, 1 yes */
    int NtlmV2Only;              /* HKLM policy NtlmV2Only: 1 refuses NTLMv1 (there is no NTLMv1 path here) */
    int HaveCredentials;         /* an account and a password came from the store, the prompt or the file */
    int PromptResult;            /* SMBC_PROMPT_*: how the prompt step ended */
} SMBC_POLICY_INPUT;

typedef struct _SMBC_POLICY_DECISION {
    int Sign;                    /* what smb2_set_sign gets: 1 required, 0 not */
    int UseNtlmV2;               /* the only NTLM dialect this client speaks */
    int UseCredentials;          /* an account is applied to the context */
    int AllowGuest;              /* an anonymous session is attempted */
    unsigned long Deny;          /* 0, or the NTSTATUS the CONNECT is answered with, no network */
} SMBC_POLICY_DECISION;

/* the decision; returns 0 and fills Out, or -1 when In is inconsistent (NULL, PromptResult out of range) */
int SmbcPolicyDecide(const SMBC_POLICY_INPUT *In, SMBC_POLICY_DECISION *Out);

/* the statuses the policy answers with, as plain values (psdk/ntstatus.h cannot sit next to windows.h) */
#define SMBC_POLICY_STATUS_SUCCESS                 0x00000000u
#define SMBC_POLICY_STATUS_LOGON_FAILURE           0xC000006Du  /* ntstatus.h: no valid credentials: Win32 1326 */
#define SMBC_POLICY_STATUS_CANCELLED               0xC0000120u  /* the user dismissed the dialog: Win32 1223 */
#define SMBC_POLICY_STATUS_NETWORK_ACCESS_DENIED   0xC00000CAu  /* guest refused by policy: Win32 65 */
#define SMBC_POLICY_STATUS_NOT_SUPPORTED           0xC00000BBu  /* NTLMv1 would be needed: Win32 50 */

#endif /* _SMBC_POLICY_H_ */
