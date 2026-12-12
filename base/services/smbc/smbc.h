/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Internal declarations of the smbc engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Three parts: the service (service.c: the SCM handshake, the reader on
 * IOCTL_SMB2_READ, one worker thread per upcall), the operations (engine.c: the
 * session and open tables, libsmb2, the ring of the last upcalls) and the console modes
 * (smbc_console.c). Design: M1a-channel-design.md, sections 7 to 19.
 */
#ifndef _SMBC_H_
#define _SMBC_H_

#include <windows.h>
#include <windef.h>
#include <stdio.h>

#include "mrxsmb.h"
#include "creds.h"
#include "policy.h"

struct _SMBC_RESOLVE;   /* servers.h: the LLMNR query on a thread of its own */

/* psdk/ntstatus.h cannot be included next to windows.h here (WIN32_NO_STATUS):
 * the values the engine produces itself, with their ntstatus.h lines */
#define SMBC_STATUS_SUCCESS                    0x00000000 /* :116 */
#define SMBC_STATUS_UNSUCCESSFUL               0xC0000001 /* :331 */
#define SMBC_STATUS_NOT_IMPLEMENTED            0xC0000002 /* :332 */
#define SMBC_STATUS_INVALID_PARAMETER          0xC000000D /* :343 */
#define SMBC_STATUS_END_OF_FILE                0xC0000011 /* :347 */
#define SMBC_STATUS_ACCESS_DENIED              0xC0000022 /* :364 */
#define SMBC_STATUS_BUFFER_TOO_SMALL           0xC0000023 /* :365 */
#define SMBC_STATUS_OBJECT_NAME_NOT_FOUND      0xC0000034 /* :382 */
#define SMBC_STATUS_INSUFFICIENT_RESOURCES     0xC000009A /* :484 */
#define SMBC_STATUS_IO_TIMEOUT                 0xC00000B5 /* :511 */
#define SMBC_STATUS_NOT_SUPPORTED              0xC00000BB /* :517 */
#define SMBC_STATUS_BAD_NETWORK_PATH           0xC00000BE /* :520 */
#define SMBC_STATUS_INVALID_NETWORK_RESPONSE   0xC00000C3 /* :525 */
#define SMBC_STATUS_BAD_NETWORK_NAME           0xC00000CC /* :534 */
#define SMBC_STATUS_CANCELLED                  0xC0000120 /* :618 */
#define SMBC_STATUS_CONNECTION_DISCONNECTED    0xC000020C /* :778 */
#define SMBC_STATUS_CONNECTION_REFUSED         0xC0000236 /* :820 */
#define SMBC_STATUS_NETWORK_UNREACHABLE        0xC000023C /* :826 */
#define SMBC_STATUS_NO_MORE_FILES              0x80000006 /* :267 */
#define SMBC_STATUS_NOTIFY_ENUM_DIR            0x0000010C /* STATUS_NOTIFY_ENUM_DIR: the caller enumerates again */
#define SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT 0xC0000195 /* STATUS_NETWORK_CREDENTIAL_CONFLICT: ERROR_SESSION_CREDENTIAL_CONFLICT */
#define SMBC_STATUS_FILE_CLOSED                 0xC0000128 /* :626 */
#define SMBC_STATUS_LOGON_FAILURE               0xC000006D /* :392: no valid credentials (Win32 1326) */
#define SMBC_STATUS_NETWORK_ACCESS_DENIED       0xC00000CA /* :528: guest refused by policy (Win32 65) */

#define SMBC_MAX_SESSIONS      16
#define SMBC_MAX_OPENS         256
#define SMBC_MAX_TREES          8
#define SMBC_MAX_NAME         255
#define SMBC_RING_SIZE         64
#define SMBC_STATUS_FILE       "\\system32\\smbc-status.log"

/* one engine session: a server and a logon, with the libsmb2 context that serves them */
typedef struct _SMBC_TREE {
    WCHAR Share[SMBC_MAX_NAME + 1];
    UINT32 TreeId;                /* what smb2_select_tree_id takes */
} SMBC_TREE, *PSMBC_TREE;

typedef struct _SMBC_SESSION {
    BOOL InUse;
    WCHAR Server[SMBC_MAX_NAME + 1];
    LUID LogonId;
    ULONGLONG Id;
    struct smb2_context *Ctx;     /* one thread at a time: Lock serializes the workers */
    CRITICAL_SECTION Lock;
    ULONG MaxReadSize;
    ULONG TreeCount;
    SMBC_TREE Trees[SMBC_MAX_TREES];   /* the shares tree-connected on this session */
    /* lane C (creds.c, link.c, power.c): appended at the end, never reordered */
    SMBC_CRED_RECORD Cred;        /* the account this session logged on with (a copy: a reconnect reuses it) */
    BOOL HaveCred;                /* Cred is an account; FALSE is a guest session */
    BOOL Sign;                    /* the policy's signing decision for this session */
    ULONG LinkState;              /* SMBC_LINK_*: the connection between requests */
    ULONG BackOffIndex;           /* the next back-off is 1 << index seconds, up to SMBC_LINK_BACKOFF_MAX_S */
    ULONGLONG ReconnectAt;        /* GetTickCount64() when a reconnect may be tried again */
} SMBC_SESSION, *PSMBC_SESSION;

#define SMBC_LINK_UP            0   /* the context is connected, or never used */
#define SMBC_LINK_DOWN          1   /* the link dropped or the machine slept: the next request reconnects */
#define SMBC_LINK_BACKOFF_MAX_S 60

/* one open: the engine handle the driver stamps on READ, CLOSE and QUERY_* upcalls */
typedef struct _SMBC_OPEN {
    BOOL InUse;
    ULONGLONG Id;
    ULONGLONG SessionId;
    UINT32 TreeId;
    UCHAR FileId[16];
    BOOL IsDirectory;
    SMB2_CREATE_RESULT Create;      /* the create reply: what QUERY_INFO answers from this round */
    PUCHAR DirQueue;                /* QUERY_DIRECTORY: the entries a single-entry call left over */
    ULONG DirQueueLength;           /* bytes in DirQueue */
    CHAR Path[1024];                /* the path within the share, as CREATE was asked (UTF-8) */
    ULONGLONG IndexNumber;          /* FileInternalInformation: the parent entry's file id, once looked up */
    BOOL IndexKnown;                /* IndexNumber was looked up */
} SMBC_OPEN, *PSMBC_OPEN;

/* the last 64 upcall/completion records, dumped by --status and on stop */
typedef struct _SMBC_RING_ENTRY {
    ULONGLONG Xid;
    ULONG Opcode;
    NTSTATUS Status;
    ULONG Information;
    DWORD Tick;                   /* GetTickCount() when the completion went out */
    CHAR Text[64];                /* the library's error text, or the operation's summary */
} SMBC_RING_ENTRY, *PSMBC_RING_ENTRY;

/* the console modes' own connection (smbc_console.c): built-in values, the account the
 * console has (the guest account when it has none); the engine's sessions take theirs from
 * the credential store (creds.c) */
typedef struct _SMBC_SETTINGS {
    CHAR User[64];
    CHAR Password[128];           /* never logged, never dumped */
    CHAR Domain[64];
    ULONG TimeoutS;               /* the per-command timeout handed to libsmb2 */
    BOOL Sign;                    /* signing required (B1 policy) */
} SMBC_SETTINGS, *PSMBC_SETTINGS;

/* service.c: the log of the engine (debug output, stderr and the log file) */
VOID SmbcLog(const char *Format, ...);

/* engine.c */
BOOL SmbcEngineLoadConfig(VOID);
BOOL SmbcEngineStart(VOID);
VOID SmbcEngineStop(VOID);
NTSTATUS SmbcEngineConnect(PSMB2_UPCALL_HEADER Upcall, PSMB2_CONNECT_RESULT Result);
NTSTATUS SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params,
                          PSMB2_CREATE_RESULT Result);
NTSTATUS SmbcEngineClose(PSMB2_UPCALL_HEADER Upcall);
NTSTATUS SmbcEngineRead(PSMB2_UPCALL_HEADER Upcall, const SMB2_READ_PARAMS *Params,
                        PUCHAR Buffer, ULONG Capacity, PULONG Returned);
NTSTATUS SmbcEngineQueryInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_INFO_PARAMS *Params,
                             PUCHAR Buffer, ULONG Capacity, PULONG Returned);
NTSTATUS SmbcEngineQueryDirectory(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_DIRECTORY_PARAMS *Params,
                                  PUCHAR Buffer, ULONG Capacity, PULONG Returned);
VOID SmbcEngineRingAdd(ULONGLONG Xid, ULONG Opcode, NTSTATUS Status, ULONG Information, const char *Text);
ULONG SmbcEngineRingDump(PSTR Buffer, ULONG Size);
VOID SmbcEngineRingWrite(VOID);

/* ---- lane C: the credential store (creds.c), the policy (policy.c), link.c, power.c ------------------ */
struct smb2_context;
/* libsmb2's smb2_command_cb, named here so the hook's line needs no libsmb2 header */
typedef VOID (*SMBC_CRED_CALLBACK)(struct smb2_context *Ctx, int Status, PVOID CommandData, PVOID PrivateData);

/* creds.c: TRUE when the store holds, for this upcall's logon session, an account other than the one
 * the live session logged on with (the caller offered different credentials). */
int SmbcCredsSessionConflict(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session);

/* creds.c: CONNECT's hook. The lookup (stored record > the prompt > guest), the
 * policy, then the logon and its wait; Private is engine.c's SMBC_CB. Returns 0, or negative: an
 * errno for SmbcStatusFromLib, or an NTSTATUS as a negative int (the policy's refusal). Fills
 * Session->Cred/HaveCred/Sign with what it logged on with. Resolve is the LLMNR query engine.c
 * started before the table lock: it is joined before the logon, after the prompt. */
int SmbcCredsConnect(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session, PCSTR Utf8Server,
                     SMBC_CRED_CALLBACK Callback, PVOID Private, struct _SMBC_RESOLVE *Resolve);
/* creds.c: the account Session->Cred on a fresh context, the logon and its wait (link.c's reconnect) */
int SmbcCredsReconnect(PSMBC_SESSION Session, PCSTR Utf8Server, SMBC_CRED_CALLBACK Callback, PVOID Private,
                       DWORD WaitMs);
/* creds.c: why the last CONNECT ended as it did, for the ring's text */
PCSTR SmbcCredsLastReason(VOID);
/* creds.c: --cred-add / --cred-del / --cred-list; -1 when argv is not ours, else the exit code */
int SmbcCredCli(int argc, char **argv);
/* creds.c: at START: the records the command line left pending become protected records */
VOID SmbcCredsStart(VOID);
/* policy.c: the policy values and the server's switch into the decision's input (creds.c fills the rest) */
VOID SmbcPolicyLoad(PCWSTR Server, int ConfigSign, SMBC_POLICY_INPUT *Input);

/* link.c: CREATE's hook, after the session lookup: reconnects a session the link dropped, under
 * its back-off; the READ / QUERY_DIRECTORY hook: an open of a dropped connection is refused */
NTSTATUS SmbcLinkEnsureConnected(PSMB2_UPCALL_HEADER Upcall, PSMBC_SESSION Session);
NTSTATUS SmbcLinkCheckOpen(PSMBC_SESSION Session, UINT32 TreeId);
VOID SmbcLinkCommandFailed(PSMBC_SESSION Session, NTSTATUS Status);
/* creds.c registers each connected session; power.c drops them all */
VOID SmbcLinkWatch(PSMBC_SESSION Session);
VOID SmbcLinkDropAll(const char *Why);
VOID SmbcLinkStart(VOID);
VOID SmbcLinkStop(VOID);

/* power.c: SERVICE_ACCEPT_POWEREVENT; the service's handler passes every power event here */
VOID SmbcPowerStart(VOID);
VOID SmbcPowerStop(VOID);
VOID SmbcPowerEventHandler(DWORD EventType, PVOID EventData);
/* Integration hook (the write path): engine_setinfo.c's dispatcher for the opcodes service.c's
 * switch does not know; SMBC_STATUS_NOT_IMPLEMENTED for one it does not know either. WRITE's
 * data is the bytes the server took (a ULONG); NOTIFY's data is the server's notify list */
NTSTATUS SmbcEngineWritePath(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params, PUCHAR Buffer,
                             ULONG Capacity, PULONG DataLength, PULONG Information, PCHAR Text, ULONG TextSize);

#endif /* _SMBC_H_ */
