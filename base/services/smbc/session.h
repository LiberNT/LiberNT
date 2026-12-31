/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sessions and the opens of the engine: how long they live and who may use their connection
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_SESSION_H_
#define _SMBC_SESSION_H_

struct smb2_context;
struct smb2_pdu;

#define SMBC_LOCKS_HERE 64          /* of an open; with more of them the server looks after all */

typedef struct _SMBC_TREE {
    WCHAR Share[SMBC_MAX_NAME + 1];
    UINT32 TreeId;
    ULONG Capabilities;             /* SMB2_SHARE_CAP_* */
    ULONG Flags;                    /* SMB2_SHAREFLAG_* */
    BOOL Dfs;                       /* the share is part of a namespace: its files go by their full names */
} SMBC_TREE, *PSMBC_TREE;

/* what a server said about the paths below Prefix, which are on other servers (dfs.c) */
typedef struct _SMBC_REFERRAL {
    struct _SMBC_REFERRAL *Next;
    PWSTR Prefix;
    PUCHAR Reply;
    ULONG Length;
    ULONGLONG Until;
} SMBC_REFERRAL, *PSMBC_REFERRAL;

/* contents of a file (data.c) */
typedef struct _SMBC_DATA SMBC_DATA, *PSMBC_DATA;

/* the lease of a CREATE that nobody has taken the answer of yet */
typedef struct _SMBC_LEASING {
    struct _SMBC_LEASING *Next;
    PCWSTR Share;
    PCSTR Path;
    BOOL Asked;
    UCHAR Key[16];
    ULONG State;
} SMBC_LEASING, *PSMBC_LEASING;

/* an open with a lease that nobody uses any more, until the server has answered its CLOSE */
typedef struct _SMBC_ENDING {
    struct _SMBC_ENDING *Next;
    struct _SMBC_OPEN *Open;
} SMBC_ENDING, *PSMBC_ENDING;

/* a file nobody has open here and the server keeps open (held.c) */
typedef struct _SMBC_HELD {
    struct _SMBC_HELD *Next;
    struct _SMBC_SESSION *Session;      /* while its CLOSE is under way */
    PSTR Path;
    PWSTR Share;
    UINT32 TreeId;
    UCHAR FileId[16];
    UCHAR LeaseKey[16];
    SMB2_CREATE_PARAMS Params;
    SMB2_CREATE_RESULT Create;
    ULONGLONG CreatedAt;
    ULONGLONG Until;
    PSMBC_DATA Data;
    BOOL Durable;
    BOOL Alone;
    ULONG Losses;                       /* claims that ended the connection */
    UCHAR CreateGuid[16];
    struct _SMBC_YIELD *Yield;          /* what the server is told when this and others are closed */
} SMBC_HELD, *PSMBC_HELD;

/* a folder a file was missing in (names.c) */
typedef struct _SMBC_NAMES {
    struct _SMBC_NAMES *Next;
    PSTR Path;
    PWSTR Share;
    BOOL Asked;
    BOOL Listed;
    ULONGLONG Until;
    PUCHAR Names;
    ULONG Used;
} SMBC_NAMES, *PSMBC_NAMES;

struct _SMB2_LOCK_ELEMENT;

/* a byte range an open has locked */
typedef struct _SMBC_LOCK {
    struct _SMBC_LOCK *Next;
    ULONGLONG Offset;
    ULONGLONG Length;
    BOOL Exclusive;
    BOOL There;                     /* the server knows it, or may know it */
} SMBC_LOCK, *PSMBC_LOCK;

/* a share a file was asked for on or a folder was listed of since the logon session began */
typedef struct _SMBC_USED {
    struct _SMBC_USED *Next;
    WCHAR Share[ANYSIZE_ARRAY];
} SMBC_USED, *PSMBC_USED;

/* Link, Listed and References belong to the table; what follows Lock belongs to Lock */
typedef struct _SMBC_SESSION {
    LIST_ENTRY Link;
    BOOL Listed;
    volatile LONG References;
    volatile LONG OpenCount;
    WCHAR Server[SMBC_MAX_NAME + 1];
    LUID LogonId;
    ULONGLONG Id;
    CRITICAL_SECTION Lock;
    struct smb2_context *Ctx;
    volatile LONG Generation;
    volatile BOOL Connected;
    BOOL Sign;
    BOOL Guest;
    BOOL HaveCred;
    struct _SMBC_USED *UsedShares;  /* belongs to the table */
    SMBC_CRED_RECORD Cred;
    SMBC_CRED_RECORD Refused;
    NTSTATUS RefusedStatus;
    ULONGLONG RefusedUntil;
    SMBC_CRED_RECORD Lent;          /* of the server whose link leads here, until LentUntil */
    ULONGLONG LentUntil;
    ULONGLONG AwaitedUntil;         /* the open that the logon was made for has not come yet */
    ULONG MaxReadSize;
    ULONG TreeCount;
    ULONG TreeCapacity;
    PSMBC_TREE Trees;
    LIST_ENTRY ReadAheads;
    volatile LONG ConnectState;
    BOOL Reached;                   /* a computer took the connection of the last logon */
    ULONG FailedConnects;
    ULONGLONG RetryAt;
    NTSTATUS ConnectStatus;
    SOCKET Wake;
    ULONG Commands;
    ULONG Watches;                  /* of the commands: the server answers them when something happens */
    BOOL Asking;                    /* a thread waits for a sign of life */
    ULONGLONG UsedAt;
    PSMBC_HELD Held;
    ULONG HeldCount;
    PSMBC_HELD Closing;             /* files that were kept, until the server has answered their CLOSE */
    PSMBC_LEASING Leasings;
    PSMBC_ENDING Endings;
    ULONGLONG LeaseNumber;          /* makes each lease key a new one */
    ULONGLONG HeardAt;              /* when the last command was asked that the server has answered */
    ULONGLONG ReceivedAt;           /* the last bytes of the server */
    LIST_ENTRY DataRecent;          /* the blocks of data.c, the one that was not used for the longest time first */
    SIZE_T DataBytes;
    PSMBC_NAMES Names;
    ULONG NamesEpoch;
    PSMBC_REFERRAL Referrals;
    /* what the server keeps for the next connection (durable.c) */
    UCHAR ClientGuid[16];
    BOOL Known;                     /* the server has seen ClientGuid */
    UINT64 PreviousId;
    SOCKET Old;                     /* the lost connection, until the server has ended its session */
    PSMBC_HELD Lost;                /* files of a lost connection that nobody uses here */
    BOOL LostBusy;                  /* one of them is being closed */
    BOOL Restorer;                  /* a thread asks for the files */
    ULONGLONG LostAt;
    CONDITION_VARIABLE Restored;
    volatile LONG64 Received;       /* bytes on the wire, of every connection of the session */
    volatile LONG64 Sent;
} SMBC_SESSION, *PSMBC_SESSION;

typedef struct _SMBC_OPEN {
    LIST_ENTRY Link;
    BOOL Listed;
    volatile LONG References;
    ULONGLONG Id;
    PSMBC_SESSION Session;
    LONG Generation;
    BOOL Closing;
    UINT32 TreeId;
    UCHAR FileId[16];
    BOOL IsDirectory;
    BOOL Pipe;                      /* answers may take forever, and nothing of it is kept */
    SMB2_CREATE_RESULT Create;
    PUCHAR DirQueue;
    ULONG DirQueueLength;
    PSTR Path;
    struct _SMBC_PIPE *ReadAhead;
    CONDITION_VARIABLE Landed;
    ULONGLONG CreatedAt;
    BOOL Changed;
    PWSTR Share;
    WCHAR Drive;                    /* the letter it was opened through, or 0 */
    volatile LONG Revoked;
    SMB2_CREATE_PARAMS Params;
    BOOL Leased;
    BOOL ReadCaching;               /* the server says when another client writes: reading ahead is safe */
    ULONG Losses;                   /* claims that ended the connection */
    UCHAR LeaseKey[16];
    BOOL LeaseAsked;                /* the server knows the open by the key */
    BOOL Durable;                   /* the server keeps it for a minute when the connection is lost */
    BOOL Restoring;
    UCHAR CreateGuid[16];
    PSMBC_DATA Data;                /* only while it is leased */
    BOOL Direct;                    /* the caller wants the data of the server */
    BOOL Locked;                    /* a byte range of it was locked: closing it is what unlocks */
    PSMBC_LOCK Locks;               /* under the lock of the tables */
    BOOL Alone;                     /* the only open of a file that no other client writes: its locks stay here */
    ULONG Locking;                  /* requests for locks that the server has not answered */
} SMBC_OPEN, *PSMBC_OPEN;

/* one upcall of the driver, from the reader loop to its completion: the driver may call it off at any time */
typedef struct _SMBC_CALL {
    LIST_ENTRY Link;
    ULONGLONG Xid;
    BOOL Cancelled;
    PSMBC_SESSION Session;          /* a command that waits for the server, NULL without one */
    UINT64 MessageId;
    HANDLE Wake;                    /* set once the server was told that the call is over, NULL if it waits for the answer */
} SMBC_CALL, *PSMBC_CALL;

/* connection.c */
VOID SmbcCallBegin(PSMBC_CALL Call, ULONGLONG Xid);
VOID SmbcCallEnd(PSMBC_CALL Call);
VOID SmbcCallCancel(ULONGLONG Xid);

/* service.c: the call of the running thread, and the word to the driver that the server has been asked */
PSMBC_CALL SmbcCallCurrent(VOID);
VOID SmbcCallSent(ULONGLONG Xid);

/* table.c */
VOID SmbcTablesStart(VOID);
VOID SmbcTablesStop(VOID);
BOOL SmbcSessionIsConnected(PCWSTR Remote, const LUID *LogonId);
BOOL SmbcSessionAccount(PCWSTR Server, const LUID *LogonId, PWSTR Account, ULONG Chars);
BOOL SmbcSessionTraffic(PCWSTR Server, const LUID *LogonId, ULONGLONG *Received, ULONGLONG *Sent);
PSMBC_SESSION SmbcSessionCreate(PCWSTR Server, const LUID *LogonId);
PSMBC_SESSION SmbcSessionAcquire(PCWSTR Server, const LUID *LogonId);
VOID SmbcSessionReference(PSMBC_SESSION Session);
VOID SmbcSessionRelease(PSMBC_SESSION Session);
ULONG SmbcSessionsSnapshot(PSMBC_SESSION **Sessions);
VOID SmbcSessionUnlist(PSMBC_SESSION Session);
VOID SmbcShareUse(PSMBC_SESSION Session, PCWSTR Share);
BOOL SmbcShareWasUsed(PSMBC_SESSION Session, PCWSTR Share);
PSMBC_OPEN SmbcOpenInsert(PSMBC_SESSION Session, const UCHAR *FileId, UINT32 TreeId, const SMB2_CREATE_RESULT *Create,
                          BOOL IsDirectory, PCSTR Path, PCWSTR Share, WCHAR Drive);
VOID SmbcHeldInsert(PSMBC_SESSION Session, PSMBC_HELD Held);
VOID SmbcHeldUnlink(PSMBC_SESSION Session, PSMBC_HELD Held);
PSMBC_HELD SmbcHeldUnlinkAll(PSMBC_SESSION Session);
ULONG SmbcFilesCount(const LUID *LogonId, PCWSTR Remote);
ULONG SmbcOpensSnapshot(const LUID *LogonId, WCHAR Drive, PSMBC_OPEN *Opens, ULONG Max);
PSMBC_OPEN SmbcOpenAcquire(ULONGLONG Id);
VOID SmbcOpenRelease(PSMBC_OPEN Open);
BOOL SmbcOpenRemove(PSMBC_OPEN Open);
PSTR SmbcOpenRename(PSMBC_OPEN Open, PSTR Path);
PSMBC_DATA SmbcOpensData(PSMBC_SESSION Session, const UCHAR *LeaseKey);
VOID SmbcOpensUnlease(PSMBC_SESSION Session, const UCHAR *LeaseKey, ULONG State, PUINT32 TreeId);
PSMBC_OPEN SmbcOpensStale(PSMBC_SESSION Session);
BOOL SmbcOpenRangeLocked(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, BOOL Write);
VOID SmbcOpenLocksFree(PSMBC_LOCK Locks);
VOID SmbcOpenLocksDone(PSMBC_OPEN Open, const struct _SMB2_LOCK_ELEMENT *Elements, ULONG Count, PSMBC_LOCK *Spare);
BOOL SmbcOpenLocksHere(PSMBC_OPEN Open, const struct _SMB2_LOCK_ELEMENT *Elements, ULONG Count, PSMBC_LOCK *Spare);
ULONG SmbcOpenLocksTake(PSMBC_OPEN Open, struct _SMB2_LOCK_ELEMENT *Elements);
ULONG SmbcOpenLocksGive(PSMBC_OPEN Open, struct _SMB2_LOCK_ELEMENT *Elements);
PSMBC_OPEN SmbcOpensAlone(PSMBC_SESSION Session, const UCHAR *LeaseKey, PCWSTR Share, PCSTR Path);
BOOL SmbcOpensLeaseKey(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR LeaseKey);
BOOL SmbcOpensOthers(PSMBC_OPEN Open);
VOID SmbcOpensGiveUp(PSMBC_SESSION Session);
VOID SmbcOpensChange(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path);
BOOL SmbcOpensMayChange(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path);

/* engine.c */
NTSTATUS SmbcCloseFile(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId, DWORD TimeoutMs);
ULONG SmbcOpensCount(const LUID *LogonId, WCHAR Drive);
VOID SmbcOpensRevoke(const LUID *LogonId, WCHAR Drive);

/* connection.c: the opens of an upcall, entered with Session->Lock */
NTSTATUS SmbcOpenEnter(PSMB2_UPCALL_HEADER Upcall, PSMBC_OPEN *Open);
VOID SmbcOpenLeave(PSMBC_OPEN Open);
VOID SmbcConnectionLeave(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb);
DWORD SmbcCommandBudget(PSMB2_UPCALL_HEADER Upcall);

/* locks.c: the caller holds Session->Lock */
struct smb2_lease_break_acknowledgement;
NTSTATUS SmbcLocksSend(PSMBC_OPEN Open, DWORD TimeoutMs);
VOID SmbcLocksReturn(PSMBC_OPEN Open);
NTSTATUS SmbcLocksYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, DWORD TimeoutMs);
BOOL SmbcLocksBreak(PSMBC_OPEN Open, const struct smb2_lease_break_acknowledgement *Answer);
VOID SmbcLeaseAnswer(PSMBC_SESSION Session, UINT32 TreeId, const struct smb2_lease_break_acknowledgement *Answer);

/* durable.c: files that outlive their connection; the caller holds Session->Lock */
NTSTATUS SmbcOpenRestore(PSMBC_OPEN Open, DWORD TimeoutMs);
VOID SmbcOpenSettle(PSMBC_OPEN Open);
BOOL SmbcOpenAgain(PSMBC_OPEN Open, NTSTATUS Status, PBOOL Retried);
VOID SmbcLostKeep(PSMBC_SESSION Session);
VOID SmbcLostAdd(PSMBC_OPEN Open, DWORD TimeoutMs);
VOID SmbcLostYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, DWORD TimeoutMs);
VOID SmbcLostForget(PSMBC_SESSION Session);
VOID SmbcRestoreLater(PSMBC_SESSION Session);
BOOL SmbcLostAny(PSMBC_SESSION Session);

/* connection.c: the caller holds Session->Lock */
NTSTATUS SmbcConnectionOpen(PSMBC_SESSION Session, PCSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, DWORD WaitMs,
                            DWORD ReachMs);
NTSTATUS SmbcConnectionStart(PSMBC_SESSION Session);
VOID SmbcConnectionPeer(PSMBC_SESSION Session, PWSTR Address, ULONG Chars);
VOID SmbcConnectionDrop(PSMBC_SESSION Session, const char *Why);
VOID SmbcConnectionForget(PSMBC_SESSION Session);
NTSTATUS SmbcConnectionSelect(PSMBC_OPEN Open);
NTSTATUS SmbcConnectionCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs,
                               BOOL Cancellable);
BOOL SmbcConnectionFlush(PSMBC_SESSION Session);
NTSTATUS SmbcConnectionAwake(PSMBC_SESSION Session, DWORD TimeoutMs);
BOOL SmbcRestoredWait(PSMBC_SESSION Session, ULONGLONG Until);
VOID SmbcConnectionComplete(PSMBC_CB Cb, int Status);
VOID SmbcConnectionCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData);

#endif /* !_SMBC_SESSION_H_ */
