/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the engine keeps of a session: closed files the server still holds open, and the names of folders
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_CACHE_H_
#define _SMBC_CACHE_H_

#include <stdint.h>

struct smb2_context;
struct smb2_create_reply;
struct smb2_oplock_or_lease_break_reply;

#define SMBC_HELD_MAX       64
#define SMBC_HELD_MS        10000
#define SMBC_TRUST_MS       10000               /* a server that was silent for longer is asked again */
#define SMBC_DATA_BLOCK     (32 * 1024)
#define SMBC_DATA_MAX       (32 * 1024 * 1024)  /* of a session */
#define SMBC_DATA_STREAM    (8 * 1024 * 1024)   /* of a longer file that is read from start to end nothing is kept */
#define SMBC_NAMES_FOLDERS  16
#define SMBC_NAMES_MS       10000
#define SMBC_NAMES_MAX      (512 * 1024)

/* held.c: the caller holds Session->Lock */
BOOL SmbcMayChange(const SMB2_CREATE_PARAMS *Params);
BOOL SmbcPathBelow(PCSTR Path, PCSTR Above);
BOOL SmbcSameFile(PCWSTR FirstShare, PCSTR FirstPath, PCWSTR SecondShare, PCSTR SecondPath);
BOOL SmbcLeaseKey(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR Key);
VOID SmbcLeaseNew(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR Key);
BOOL SmbcLeaseEnds(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path);
BOOL SmbcLeaseWanted(PSMBC_SESSION Session, const SMB2_CREATE_PARAMS *Params, PCSTR Path);
ULONG SmbcLeaseGranted(const struct smb2_create_reply *Reply, const UCHAR *Key);
BOOL SmbcDurableGranted(const struct smb2_create_reply *Reply);
BOOL SmbcOnlyReads(const SMB2_CREATE_PARAMS *Params);
VOID SmbcLeaseBroken(struct smb2_context *Ctx, int Status, struct smb2_oplock_or_lease_break_reply *Break,
                     uint8_t *Level, uint32_t *State);
BOOL SmbcHeldKeep(PSMBC_OPEN Open);
BOOL SmbcHeldTake(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params, PSMBC_HELD Taken);
VOID SmbcHeldYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params);
BOOL SmbcHeldInTheWay(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params);
BOOL SmbcHeldWait(PSMBC_SESSION Session, ULONGLONG Until);
PSMBC_DATA SmbcHeldData(PSMBC_SESSION Session, const UCHAR *LeaseKey);
VOID SmbcHeldRelease(PSMBC_HELD Held);
VOID SmbcLostPush(PSMBC_SESSION Session, PSMBC_HELD Lost);
VOID SmbcHeldCloseAll(PSMBC_SESSION Session);
VOID SmbcHeldExpire(PSMBC_SESSION Session);
VOID SmbcHeldForget(PSMBC_SESSION Session, const UINT32 *TreeId);

/* held.c: whether the server would have been able to take a lease back */
BOOL SmbcServerHeard(PSMBC_SESSION Session);

/* data.c: the caller holds Session->Lock */
PSMBC_DATA SmbcDataCreate(PSMBC_SESSION Session);
PSMBC_DATA SmbcDataReference(PSMBC_DATA Data);
VOID SmbcDataDrop(PSMBC_DATA *Link);
BOOL SmbcDataServe(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, PULONG Returned);
BOOL SmbcOpenEndsAt(PSMBC_OPEN Open, ULONGLONG Offset);
VOID SmbcDataKeep(PSMBC_OPEN Open, ULONGLONG Offset, const UCHAR *Bytes, ULONG Asked, ULONG Length);

/* names.c: the caller holds Session->Lock */
BOOL SmbcNamesMissing(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, ULONG Disposition);
VOID SmbcNamesLearn(PSMBC_SESSION Session, UINT32 TreeId, PCWSTR Share, PCSTR Path, DWORD TimeoutMs);
VOID SmbcNamesForget(PSMBC_SESSION Session);

/* dfs.c */
VOID SmbcReferralsForget(PSMBC_SESSION Session);

#endif /* !_SMBC_CACHE_H_ */
