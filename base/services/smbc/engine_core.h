/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the engine's files of the write path share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_ENGINE_CORE_H_
#define _SMBC_ENGINE_CORE_H_

#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>

#include "smbc.h"
#include "wait.h"
#include "mrxsmb_write.h"
#include "pipeline.h"

NTSTATUS SmbcRecordUtf8(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, PSTR *Utf8);

/* engine_write.c: the WRITE upcall; the bytes the server took */
NTSTATUS SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written);

/* engine.c */
NTSTATUS SmbcConnectTree(PSMBC_SESSION Session, PCWSTR Share, DWORD TimeoutMs, PUINT32 TreeId);

/* a file that the server kept for the client when their connection was lost */
typedef struct _SMBC_CLAIM {
    UCHAR FileId[16];
    UCHAR CreateGuid[16];
    UCHAR LeaseKey[16];
} SMBC_CLAIM;

NTSTATUS SmbcClaimFile(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params,
                       const SMBC_CLAIM *Claim, DWORD TimeoutMs, PSMB2_CREATE_RESULT Facts, PUINT32 TreeId,
                       PULONG LeaseState, PBOOL Refused);

/* the data of a symbolic link, MS-FSCC 2.1.2.4 */
typedef struct _SMBC_LINK_DATA {
    ULONG Tag;
    USHORT DataLength, Unparsed;
    USHORT NameOffset, NameLength, PrintNameOffset, PrintNameLength;
    ULONG Flags;
    WCHAR Names[ANYSIZE_ARRAY];
} SMBC_LINK_DATA, *PSMBC_LINK_DATA;
C_ASSERT(FIELD_OFFSET(SMBC_LINK_DATA, Names) == 20);

/* dfs.c */
BOOL SmbcReferralFind(PSMBC_SESSION Session, PCWSTR Path, PUCHAR *Reply, PULONG Length);
NTSTATUS SmbcReferralAsk(PSMBC_SESSION Session, PCWSTR Path, DWORD TimeoutMs, PUCHAR *Reply, PULONG Length);
NTSTATUS SmbcReferralLink(const UCHAR *Reply, ULONG ReplyLength, PCWSTR Path, const LUID *LogonId,
                          const SMBC_CRED_RECORD *Account, DWORD TimeoutMs, PUCHAR Buffer, ULONG Capacity, PULONG Length);

/* engine_control.c */
typedef struct _SMBC_CONTROL_CB {
    SMBC_CB Core;                 /* first: the connection completes it */
    PUCHAR Buffer;
    ULONG Capacity, Length;
} SMBC_CONTROL_CB;

void SmbcControlCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData);
NTSTATUS SmbcLinkData(const struct smb2_error_reply *Error, PUCHAR Buffer, ULONG Capacity, PULONG Length);
NTSTATUS SmbcEngineControl(PSMB2_UPCALL_HEADER Upcall, const SMB2_FSCTL_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                           PULONG Returned);

#endif /* !_SMBC_ENGINE_CORE_H_ */
