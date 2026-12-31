/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internal declarations of the smbc engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Three parts: the service (service.c: the SCM handshake, the reader on
 * IOCTL_SMB2_READ, one worker thread per upcall), the operations (engine.c: the
 * session and open tables, libsmb2, the ring of the last upcalls) and the console modes
 * (smbc_console.c).
 */
#ifndef _SMBC_H_
#define _SMBC_H_

#include <windows.h>
#include <windef.h>
#include <stdio.h>

#include "mrxsmb.h"
#include "creds.h"
#include "policy.h"
#include "wait.h"

/* psdk/ntstatus.h cannot be included next to windows.h here (WIN32_NO_STATUS):
 * the values the engine produces itself, with their ntstatus.h lines */
#define SMBC_STATUS_SUCCESS                    0x00000000 /* :116 */
#define SMBC_STATUS_UNSUCCESSFUL               0xC0000001 /* :331 */
#define SMBC_STATUS_NOT_IMPLEMENTED            0xC0000002 /* :332 */
#define SMBC_STATUS_INFO_LENGTH_MISMATCH      0xC0000004
#define SMBC_STATUS_INVALID_PARAMETER          0xC000000D /* :343 */
#define SMBC_STATUS_END_OF_FILE                0xC0000011 /* :347 */
#define SMBC_STATUS_ACCESS_DENIED              0xC0000022 /* :364 */
#define SMBC_STATUS_BUFFER_TOO_SMALL           0xC0000023 /* :365 */
#define SMBC_STATUS_OBJECT_NAME_INVALID        0xC0000033
#define SMBC_STATUS_OBJECT_NAME_NOT_FOUND      0xC0000034 /* :382 */
#define SMBC_STATUS_INSUFFICIENT_RESOURCES     0xC000009A /* :484 */
#define SMBC_STATUS_IO_TIMEOUT                 0xC00000B5 /* :511 */
#define SMBC_STATUS_NOT_SUPPORTED              0xC00000BB /* :517 */
#define SMBC_STATUS_BAD_NETWORK_PATH           0xC00000BE /* :520 */
#define SMBC_STATUS_UNEXPECTED_NETWORK_ERROR   0xC00000C4 /* :526 */
#define SMBC_STATUS_INVALID_NETWORK_RESPONSE   0xC00000C3 /* :525 */
#define SMBC_STATUS_BAD_NETWORK_NAME           0xC00000CC /* :534 */
#define SMBC_STATUS_CANCELLED                  0xC0000120 /* :618 */
#define SMBC_STATUS_CONNECTION_DISCONNECTED    0xC000020C /* :778 */
#define SMBC_STATUS_CONNECTION_REFUSED         0xC0000236 /* :820 */
#define SMBC_STATUS_NETWORK_UNREACHABLE        0xC000023C /* :826 */
#define SMBC_STATUS_BUFFER_OVERFLOW            0x80000005
#define SMBC_STATUS_STOPPED_ON_SYMLINK         0x8000002D
#define SMBC_STATUS_PATH_NOT_COVERED           0xC0000257
#define SMBC_STATUS_NETWORK_ACCESS_DENIED      0xC00000CA
#define SMBC_STATUS_SYMLINK_CLASS_DISABLED     0xC0000715
#define SMBC_STATUS_NO_MORE_FILES              0x80000006 /* :267 */
#define SMBC_STATUS_PENDING                    0x00000103 /* a completion with it: the server has been asked */
#define SMBC_STATUS_NOTIFY_ENUM_DIR            0x0000010C /* STATUS_NOTIFY_ENUM_DIR: the caller enumerates again */
#define SMBC_STATUS_NETWORK_CREDENTIAL_CONFLICT 0xC0000195 /* STATUS_NETWORK_CREDENTIAL_CONFLICT: ERROR_SESSION_CREDENTIAL_CONFLICT */
#define SMBC_STATUS_FILE_LOCK_CONFLICT          0xC0000054
#define SMBC_STATUS_FILE_CLOSED                 0xC0000128 /* :626 */
#define SMBC_STATUS_LOGON_FAILURE               0xC000006D /* :392: no valid credentials (Win32 1326) */
#define SMBC_STATUS_NO_SUCH_FILE                0xC000000F
#define SMBC_STATUS_NETWORK_NAME_DELETED        0xC00000C9
#define SMBC_STATUS_USER_SESSION_DELETED        0xC0000203
#define SMBC_STATUS_NETWORK_SESSION_EXPIRED     0xC000035C
#define SMBC_STATUS_WRONG_PASSWORD              0xC000006A
#define SMBC_STATUS_BAD_USER_NAME               0xC0000062 /* STATUS_INVALID_ACCOUNT_NAME: ERROR_BAD_USERNAME for the caller */
#define SMBC_STATUS_GUEST_BLOCKED               0xC05D0002 /* STATUS_SMB_GUEST_LOGON_BLOCKED */
#define SMBC_STATUS_GUEST_BLOCKED_SIGNING       0xC05D0006 /* STATUS_SMB_GUEST_LOGON_BLOCKED_SIGNING_REQUIRED */

ULONG NTAPI RtlNtStatusToDosError(NTSTATUS Status);

#define SMBC_MAX_NAME         255
#define SMBC_RING_SIZE         64
#define SMBC_STATUS_FILE       L"\\smbc-status.log"

#include "session.h"

/* the last 64 upcall/completion records, dumped by --status and on stop */
typedef struct _SMBC_RING_ENTRY {
    ULONGLONG Xid;
    ULONG Opcode;
    NTSTATUS Status;
    ULONG Information;
    DWORD Tick;                   /* GetTickCount() when the completion went out */
    LUID LogonId;                 /* who asked */
    CHAR Text[64];                /* the library's error text, or the operation's summary */
} SMBC_RING_ENTRY, *PSMBC_RING_ENTRY;

/* service.c: the log of the engine (debug output, stderr and the log file) */
VOID SmbcLogOpen(VOID);
VOID SmbcLogClose(VOID);
VOID SmbcLog(const char *Format, ...);
VOID SmbcLogToConsole(VOID);
/* service.c: nobody waits for what the running thread does any more */
BOOL SmbcCallOver(VOID);
HANDLE SmbcLogCreateFile(PCWSTR Path, DWORD Access, DWORD Disposition);
VOID SmbcWorkerEnter(VOID);
VOID SmbcWorkerLeave(VOID);

/* engine.c */
BOOL SmbcEngineLoadConfig(VOID);
BOOL SmbcEngineStart(VOID);
VOID SmbcEngineStop(VOID);
NTSTATUS SmbcEngineConnect(PSMB2_UPCALL_HEADER Upcall, PSMB2_CONNECT_RESULT Result);
/* Buffer receives the SMB2_CREATE_RESULT, or for STATUS_STOPPED_ON_SYMLINK the reparse data of the link; *Length is
 * what that takes, more than Capacity when it did not fit */
NTSTATUS SmbcEngineCreate(PSMB2_UPCALL_HEADER Upcall, const SMB2_CREATE_PARAMS *Params, PUCHAR Buffer,
                          ULONG Capacity, PULONG Length);
NTSTATUS SmbcEngineClose(PSMB2_UPCALL_HEADER Upcall);
NTSTATUS SmbcEngineCloseHandle(ULONGLONG Handle);
NTSTATUS SmbcEngineRead(PSMB2_UPCALL_HEADER Upcall, const SMB2_READ_PARAMS *Params,
                        PUCHAR Buffer, ULONG Capacity, PULONG Returned);
NTSTATUS SmbcEngineQueryInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_INFO_PARAMS *Params,
                             PUCHAR Buffer, ULONG Capacity, PULONG Returned);
NTSTATUS SmbcEngineQueryDirectory(PSMB2_UPCALL_HEADER Upcall, const SMB2_QUERY_DIRECTORY_PARAMS *Params,
                                  PUCHAR Buffer, ULONG Capacity, PULONG Returned);
VOID SmbcEngineRingAdd(PSMB2_UPCALL_HEADER Upcall, NTSTATUS Status, ULONG Information, const char *Text);
/* what the logon asked for, or without one what everybody did */
ULONG SmbcEngineRingDump(const LUID *LogonId, PSTR Buffer, ULONG Size);
VOID SmbcEngineRingWrite(VOID);

/* logon.c: the caller of SmbcLogonConnect holds Session->Lock */
NTSTATUS SmbcLogonConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs);
NTSTATUS SmbcLogonCommand(const LUID *LogonId, PCWSTR Command);
BOOL SmbcLogonRefused(NTSTATUS Status);
BOOL SmbcLogonExpire(PSMBC_SESSION Session);
VOID SmbcLogonArrived(PSMBC_SESSION Session);
VOID SmbcLogonTend(VOID);
VOID SmbcLogonLend(PCWSTR Server, const LUID *LogonId, const SMBC_CRED_RECORD *Account);

/* credstore.c */
BOOL SmbcStoreSetRecord(PCWSTR Server, PCWSTR User, PCWSTR Password, int PasswordChars, SMBC_CRED_RECORD *Record);
BOOL SmbcStoreOwnAccount(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record);
BOOL SmbcStoreFind(const LUID *LogonId, PCWSTR Server, SMBC_CRED_RECORD *Record);
BOOL SmbcStoreLogonEnded(const LUID *LogonId);

/* link.c: the caller of SmbcLinkConnect holds Session->Lock */
NTSTATUS SmbcLinkConnect(PSMBC_SESSION Session, const SMBC_CRED_RECORD *Offered, DWORD WaitMs);
BOOL SmbcLinkStopping(VOID);
BOOL SmbcLinkUnreachable(NTSTATUS Status);
VOID SmbcLinkStart(VOID);
VOID SmbcLinkStop(VOID);

/* The write path: engine_setinfo.c's dispatcher for the opcodes service.c's
 * switch does not know; SMBC_STATUS_NOT_IMPLEMENTED for one it does not know either. WRITE's
 * data is the bytes the server took (a ULONG); NOTIFY's data is the server's notify list */
NTSTATUS SmbcEngineWritePath(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params, PUCHAR Buffer,
                             ULONG Capacity, PULONG DataLength, PULONG Information, PCHAR Text, ULONG TextSize);
/* a success of the write path that no caller waited for */
VOID SmbcEngineTooLate(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params);

#endif /* _SMBC_H_ */
