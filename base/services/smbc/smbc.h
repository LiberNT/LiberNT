/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Internal declarations of the smbc engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Three parts: the service (service.c: the SCM handshake, the reader on
 * IOCTL_SMB2_READ, one worker thread per upcall), the operations (engine.c: the
 * session and open tables, libsmb2, the ring of the last upcalls) and the
 * configuration (config.c). Design: M1a-channel-design.md, sections 7 to 19.
 */
#ifndef _SMBC_H_
#define _SMBC_H_

#include <windows.h>
#include <windef.h>
#include <stdio.h>

#include "mrxsmb.h"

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
#define SMBC_STATUS_FILE_CLOSED                 0xC0000128 /* :626 */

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
} SMBC_SESSION, *PSMBC_SESSION;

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

typedef struct _SMBC_CONFIG {
    CHAR User[64];
    CHAR Password[128];           /* never logged, never dumped */
    CHAR Domain[64];
    WCHAR Server[SMBC_MAX_NAME + 1]; /* when set, the one server this engine serves */
    ULONG TimeoutS;               /* the per-command timeout handed to libsmb2 */
    BOOL Sign;                    /* signing required (B1 policy) */
} SMBC_CONFIG, *PSMBC_CONFIG;

/* service.c: the log of the engine (debug output, stderr and the log file) */
VOID SmbcLog(const char *Format, ...);

/* config.c: reads \SystemRoot\system32\smbc.conf at START; FALSE when no user is configured */
BOOL SmbcConfigLoad(SMBC_CONFIG *Config);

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

#endif /* _SMBC_H_ */
