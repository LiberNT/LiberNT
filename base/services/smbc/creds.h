/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The credential record of the store: the layout on disk, plain C (the host
 *              compiles and tests it with SMBC_CREDS_HOST_TEST defined)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * One record per (server, user). The encoded bytes are what DPAPI protects; the registry
 * keeps the protected blob (creds.c). Strings are UTF-8 without terminators inside the
 * encoding; the password is a byte string of PasswordLength bytes.
 */
#ifndef _SMBC_CREDS_H_
#define _SMBC_CREDS_H_

#include <stddef.h>

#define SMBC_CRED_MAX_SERVER    255
#define SMBC_CRED_MAX_USER      768   /* 256 characters in UTF-8 */
#define SMBC_CRED_MAX_DOMAIN    768
#define SMBC_CRED_MAX_PASSWORD  768

#define SMBC_CRED_VERSION        1
#define SMBC_CRED_HEADER_SIZE    32   /* magic, version, flags, failures, last failure time, four lengths */

#define SMBC_CRED_FLAG_REMEMBER  0x00000001u   /* written to the store: the "remember me" box was ticked */
#define SMBC_CRED_FLAG_SESSION   0x00000002u   /* kept for the service's lifetime only (net use without /persistent) */

/* a refused logon is not retried for 15 minutes (plan A5.3: the quarantine) */
#define SMBC_CRED_QUARANTINE_100NS (15ULL * 60ULL * 10000000ULL)

/* the logon keeps at least this much of a CONNECT's budget whatever the prompt took: the redirector's
 * command budget (SMB2_RDR_COMMAND_BUDGET_MS in drivers/filesystems/mrxsmb/mrxsmb.h, checked in creds.c) */
#define SMBC_CRED_LOGON_RESERVE_MS 30000
/* a prompt shorter than this is not worth launching beside the reserve */
#define SMBC_CRED_PROMPT_MIN_MS     1000

typedef struct _SMBC_CRED_RECORD {
    char Server[SMBC_CRED_MAX_SERVER + 1];
    char User[SMBC_CRED_MAX_USER + 1];
    char Domain[SMBC_CRED_MAX_DOMAIN + 1];
    unsigned char Password[SMBC_CRED_MAX_PASSWORD + 1];
    unsigned long PasswordLength;
    unsigned long Flags;
    unsigned long Failures;              /* refused logons since the last success */
    unsigned long long LastFailureTime;  /* FILETIME of the last refused logon */
} SMBC_CRED_RECORD;

/* the size SmbcCredEncode needs, or 0 when a field does not fit */
size_t SmbcCredEncodedSize(const SMBC_CRED_RECORD *Record);
/* the record as bytes: the size written, or 0 (a field does not fit, or Size is too small) */
size_t SmbcCredEncode(const SMBC_CRED_RECORD *Record, unsigned char *Buffer, size_t Size);
/* the bytes as a record: 1 when every field was in range, else 0 and Record is zeroed */
int SmbcCredDecode(const unsigned char *Buffer, size_t Size, SMBC_CRED_RECORD *Record);
/* the server as the store names it: leading separators dropped, ASCII upper case; the length, or 0 */
size_t SmbcCredKeyName(const char *Server, char *Name, size_t Size);
/* the account a user typed or a dialog completed ("name", "DOMAIN\\name", "\\\\server\\name") into User and
 * Domain; the server's own name as the domain is dropped. Record->Server is set first; 0 when it names no user */
int SmbcCredSetAccount(SMBC_CRED_RECORD *Record, const char *Name);
/* 1 while the record is quarantined at Now (a FILETIME) */
int SmbcCredQuarantined(const SMBC_CRED_RECORD *Record, unsigned long long Now);
/* the prompt's share of a connect whose budget is BudgetMs of which ElapsedMs are gone: what is left less
 * the logon's reserve, half of what is left when the reserve cannot be kept */
unsigned long SmbcCredPromptWait(unsigned long BudgetMs, unsigned long ElapsedMs);

/* ---- the prompt helper's answer, as it travels over the pipe ---------------------------------- */

#define SMBC_CRED_ANSWER_MAGIC   0x41524353u   /* "SCRA" */
#define SMBC_CRED_ANSWER_SIZE    24            /* magic, result, remember, three lengths */
#define SMBC_CRED_ANSWER_ANSWERED  1
#define SMBC_CRED_ANSWER_CANCELLED 2
#define SMBC_CRED_ANSWER_GUEST     3

typedef struct _SMBC_CRED_ANSWER {
    int Result;                                   /* SMBC_CRED_ANSWER_* */
    int Remember;                                 /* 1: store the record ("remember me") */
    char User[SMBC_CRED_MAX_USER + 1];
    char Domain[SMBC_CRED_MAX_DOMAIN + 1];
    unsigned char Password[SMBC_CRED_MAX_PASSWORD + 1];
    unsigned long PasswordLength;
} SMBC_CRED_ANSWER, *PSMBC_CRED_ANSWER;

size_t SmbcCredAnswerEncode(const SMBC_CRED_ANSWER *Answer, unsigned char *Buffer, size_t Size);
/* the answer as the record its logon uses; 0 when it names no account */
int SmbcCredFromAnswer(const char *Server, const SMBC_CRED_ANSWER *Answer, SMBC_CRED_RECORD *Record);
int SmbcCredAnswerDecode(const unsigned char *Buffer, size_t Size, SMBC_CRED_ANSWER *Answer);

/* ---- the store's entry point for other programs (the command line, `net use /user:`) ----------------- */

/* One account for a server, as `smbc --cred-add` stores it. Strings are UTF-8; Domain may be "".
 * Persistent == 0 keeps the account for the lifetime of the smbc service (gone at its next
 * restart); Persistent != 0 keeps it across restarts. The engine's CONNECT consults the store
 * first. Returns 0, or EACCES when the caller cannot write the store
 * (not an administrator), EINVAL when a field does not fit, EIO when the registry refused. */
int SmbcCredsPut(const char *Server, const char *User, const char *Domain, const char *Password,
                 int Persistent);

/* The account the engine's CONNECT would use for Server (UTF-8; a console mode takes it first): 1
 * with *Record filled (zero it when done), 0 when there is none (round 4b, item b). */
int SmbcCredsLookup(const char *Server, SMBC_CRED_RECORD *Record);

/* The prompt for Server (UTF-8) in the calling process' own session (a console, not the service),
 * bounded by PromptMs: the prompt's result (policy.h SMBC_PROMPT_*); with SMBC_PROMPT_ANSWERED
 * *Record holds the account (zero it when done). */
int SmbcCredsPromptSelf(const char *Server, unsigned long PromptMs, SMBC_CRED_RECORD *Record);

#endif /* _SMBC_CREDS_H_ */
