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

typedef struct _SMBC_TREE {
    WCHAR Share[SMBC_MAX_NAME + 1];
    UINT32 TreeId;
} SMBC_TREE, *PSMBC_TREE;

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
    BOOL Connected;
    BOOL Sign;
    BOOL Guest;
    BOOL HaveCred;
    SMBC_CRED_RECORD Cred;
    SMBC_CRED_RECORD Refused;
    NTSTATUS RefusedStatus;
    ULONGLONG RefusedUntil;
    ULONG MaxReadSize;
    ULONG TreeCount;
    ULONG TreeCapacity;
    PSMBC_TREE Trees;
    LIST_ENTRY ReadAheads;
    volatile LONG ConnectState;
    ULONG FailedConnects;
    ULONGLONG RetryAt;
    NTSTATUS ConnectStatus;
    SOCKET Wake;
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
    SMB2_CREATE_RESULT Create;
    PUCHAR DirQueue;
    ULONG DirQueueLength;
    PSTR Path;
    struct _SMBC_PIPE *ReadAhead;
    CONDITION_VARIABLE Landed;
    ULONGLONG IndexNumber;
    BOOL IndexKnown;
} SMBC_OPEN, *PSMBC_OPEN;

/* table.c */
VOID SmbcTablesStart(VOID);
VOID SmbcTablesStop(VOID);
PSMBC_SESSION SmbcSessionAcquire(PCWSTR Server, const LUID *LogonId);
VOID SmbcSessionReference(PSMBC_SESSION Session);
VOID SmbcSessionRelease(PSMBC_SESSION Session);
ULONG SmbcSessionsSnapshot(PSMBC_SESSION **Sessions);
PSMBC_OPEN SmbcOpenInsert(PSMBC_SESSION Session, const UCHAR *FileId, UINT32 TreeId, const SMB2_CREATE_RESULT *Create,
                          BOOL IsDirectory, PCSTR Path);
PSMBC_OPEN SmbcOpenAcquire(ULONGLONG Id);
VOID SmbcOpenRelease(PSMBC_OPEN Open);
BOOL SmbcOpenRemove(PSMBC_OPEN Open);

/* connection.c: the opens of an upcall, entered with Session->Lock */
NTSTATUS SmbcOpenEnter(ULONGLONG Handle, PSMBC_OPEN *Open);
VOID SmbcOpenLeave(PSMBC_OPEN Open);
DWORD SmbcCommandBudget(PSMB2_UPCALL_HEADER Upcall);

/* connection.c: the caller holds Session->Lock */
NTSTATUS SmbcConnectionOpen(PSMBC_SESSION Session, PCSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, DWORD WaitMs);
NTSTATUS SmbcConnectionStart(PSMBC_SESSION Session);
VOID SmbcConnectionPeer(PSMBC_SESSION Session, PWSTR Address, ULONG Chars);
VOID SmbcConnectionDrop(PSMBC_SESSION Session, const char *Why);
NTSTATUS SmbcConnectionSelect(PSMBC_OPEN Open);
NTSTATUS SmbcConnectionCommand(PSMBC_SESSION Session, struct smb2_pdu *Pdu, PSMBC_CB Cb, DWORD TimeoutMs,
                               BOOL Cancellable);
BOOL SmbcConnectionFlush(PSMBC_SESSION Session);
VOID SmbcConnectionComplete(PSMBC_CB Cb, int Status);
VOID SmbcConnectionCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData);

#endif /* !_SMBC_SESSION_H_ */
