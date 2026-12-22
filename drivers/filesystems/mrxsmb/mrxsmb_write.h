/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The write path's upcalls (design section 20): the opcodes, the
 *              parameter structs and the callbacks of the mini-redirector
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Integration hook: the opcodes and the parameter structs below belong at the END of
 * mrxsmb.h's SMB2_OPCODE enum and SMB2_UPCALL_PARAMS union (after SMB2_OP_CANCEL and
 * SMB2_CANCEL_PARAMS). Until they are moved there this header is their one definition,
 * included after mrxsmb.h by both sides of the channel. Every struct fits in
 * sizeof(SMB2_UPCALL_PARAMS) as it is (40 bytes), which the file checks.
 */
#ifndef _MRXSMB_WRITE_H_
#define _MRXSMB_WRITE_H_

#include "mrxsmb.h"

#pragma pack(push, 1)

/* appended after SMB2_OP_CANCEL */
enum
{
    SMB2_OP_WRITE = 8,      /* MRxLowIOSubmit[LOWIO_OP_WRITE]: the data section carries the bytes */
    SMB2_OP_SET_INFO = 9,   /* MRxSetFileInfo: Data = the class's NT buffer; Path = a rename target */
    SMB2_OP_LOCK = 10,      /* MRxLowIOSubmit[LOCK/UNLOCK]: one element, or the UNLOCK_MULTIPLE list */
    SMB2_OP_FLUSH = 11,     /* MRxFlush */
    SMB2_OP_NOTIFY = 12,    /* MRxLowIOSubmit[NOTIFY_CHANGE_DIRECTORY]: Data receives the changes */
    SMB2_OP_FSCTL = 13      /* MRxLowIOSubmit[LOWIO_OP_FSCTL]: Data = the input, and receives the output */
};

typedef struct _SMB2_WRITE_PARAMS {
    LARGE_INTEGER ByteOffset;
    ULONG Length;              /* bytes in the data section */
    ULONG Key;
    ULONG Flags;               /* SMB2_WRITE_FLAG_WRITE_THROUGH */
    ULONG Reserved;
} SMB2_WRITE_PARAMS, *PSMB2_WRITE_PARAMS;   /* 20 bytes; the completion's data: a ULONG, the bytes written */

#define SMB2_WRITE_FLAG_WRITE_THROUGH 0x00000001

typedef struct _SMB2_SET_INFO_PARAMS {
    ULONG FileInformationClass;  /* the NT class; the SMB2 FILE_* value is the same number */
    ULONG Flags;                 /* SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS (rename) */
    ULONG InfoType;              /* SMB2_INFO_FILE, or SMB2_INFO_SECURITY: Data = a self-relative descriptor */
    ULONG SecurityInformation;   /* the parts of it to set */
} SMB2_SET_INFO_PARAMS, *PSMB2_SET_INFO_PARAMS;   /* 16 bytes */

#define SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS 0x00000001
#define SMB2_SET_INFO_FLAG_SAME_FOLDER       0x00000002   /* the name goes into the folder that the file is in now */

typedef struct _SMB2_LOCK_PARAMS {
    LARGE_INTEGER ByteOffset;   /* the element of the single-element operations */
    LONGLONG Length;
    ULONG Key;
    ULONG Flags;                /* SMB2_LOCK_FLAG_* */
    ULONG Count;                /* UNLOCK_MULTIPLE: the SMB2_LOCK_ELEMENT entries in the data section */
    ULONG Reserved;
} SMB2_LOCK_PARAMS, *PSMB2_LOCK_PARAMS;   /* 32 bytes */

/* [MS-SMB2] 2.2.26.1 LockElement.Flags: SHARED 0x01, EXCLUSIVE 0x02, UNLOCK 0x04, FAIL_IMMEDIATELY 0x10 */
#define SMB2_LOCK_FLAG_SHARED           0x00000001
#define SMB2_LOCK_FLAG_EXCLUSIVE        0x00000002
#define SMB2_LOCK_FLAG_UNLOCK           0x00000004
#define SMB2_LOCK_FLAG_FAIL_IMMEDIATELY 0x00000010
#define SMB2_LOCK_FLAG_KNOWN            0x00000017

/* the wire LockElement ([MS-SMB2] 2.2.26.1), 24 bytes: the data section of UNLOCK_MULTIPLE */
typedef struct _SMB2_LOCK_ELEMENT {
    ULONGLONG Offset;
    ULONGLONG Length;
    ULONG Flags;
    ULONG Reserved;
} SMB2_LOCK_ELEMENT, *PSMB2_LOCK_ELEMENT;

typedef struct _SMB2_NOTIFY_PARAMS {
    ULONG CompletionFilter;     /* FILE_NOTIFY_CHANGE_* */
    ULONG WatchTree;            /* the whole subtree, not the directory alone */
    ULONG Reserved[2];
} SMB2_NOTIFY_PARAMS, *PSMB2_NOTIFY_PARAMS;   /* 16 bytes */

typedef struct _SMB2_FSCTL_PARAMS {
    ULONG ControlCode;
    ULONG OutputLength;         /* bytes the caller has room for */
    ULONG Reserved[2];
} SMB2_FSCTL_PARAMS, *PSMB2_FSCTL_PARAMS;   /* 16 bytes */

#pragma pack(pop)

/* every parameter struct fits the record's parameter section (a negative size does not compile) */
typedef char SMB2_WRITE_PARAMS_FITS[sizeof(SMB2_WRITE_PARAMS) <= sizeof(SMB2_UPCALL_PARAMS) ? 1 : -1];
typedef char SMB2_SET_INFO_PARAMS_FITS[sizeof(SMB2_SET_INFO_PARAMS) <= sizeof(SMB2_UPCALL_PARAMS) ? 1 : -1];
typedef char SMB2_LOCK_PARAMS_FITS[sizeof(SMB2_LOCK_PARAMS) <= sizeof(SMB2_UPCALL_PARAMS) ? 1 : -1];
typedef char SMB2_FSCTL_PARAMS_FITS[sizeof(SMB2_FSCTL_PARAMS) <= sizeof(SMB2_UPCALL_PARAMS) ? 1 : -1];
typedef char SMB2_NOTIFY_PARAMS_FITS[sizeof(SMB2_NOTIFY_PARAMS) <= sizeof(SMB2_UPCALL_PARAMS) ? 1 : -1];

#ifdef MRXSMB_KERNEL

/* ops_core.inc (the tail of ops.c): an upcall record started for an open that holds an
 * engine handle, as MrxsmbRead gets it */
BOOLEAN
MrxsmbUpcallForOpen(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode,
                    PVOID Params, ULONG ParamsLength);

/* ops.c */
BOOLEAN MrxsmbIsPipeName(PUNICODE_STRING Share);

/* ops_write.c */
NTSTATUS NTAPI MrxsmbWrite(PRX_CONTEXT RxContext);
ULONG NTAPI MrxsmbExtendForNonCache(PRX_CONTEXT RxContext, PLARGE_INTEGER NewFileSize, PLARGE_INTEGER NewAllocationSize);

/* ops_setinfo.c */
NTSTATUS NTAPI MrxsmbSetFileInfo(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbSetFileInfoAtCleanup(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbTruncate(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbZeroExtend(PRX_CONTEXT RxContext);

/* ops_security.c */
NTSTATUS NTAPI MrxsmbQuerySdInfo(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbSetSdInfo(PRX_CONTEXT RxContext);
NTSTATUS MrxsmbCopyDescriptor(PSECURITY_DESCRIPTOR Descriptor, PVOID *Copy, PULONG Length);
VOID MrxsmbFreeDescriptor(PVOID Copy);

/* ops_lock.c */
NTSTATUS NTAPI MrxsmbLock(PRX_CONTEXT RxContext);

/* ops_flush.c */
NTSTATUS NTAPI MrxsmbFlush(PRX_CONTEXT RxContext);

/* ops_fsctl.c */
NTSTATUS NTAPI MrxsmbFsCtl(PRX_CONTEXT RxContext);
NTSTATUS MrxsmbFollowLink(PRX_CONTEXT RxContext, const VOID *Data, ULONG Length);
NTSTATUS MrxsmbCaptureInput(PRX_CONTEXT RxContext, PVOID Input, ULONG Length, PVOID Copy, BOOLEAN Probe);

/* ops_pipe.c */
VOID MrxsmbPipeStart(VOID);
BOOLEAN MrxsmbIsPipe(PRX_CONTEXT RxContext);
NTSTATUS MrxsmbPipeIo(PRX_CONTEXT RxContext);

/* ops_notify.c */
NTSTATUS NTAPI MrxsmbNotifyChangeDirectory(PRX_CONTEXT RxContext);

/* driver.c (the tail): the dispatch table entries of the write path */
VOID MrxsmbInitWritePathDispatch(VOID);

#endif /* MRXSMB_KERNEL */

#endif /* !_MRXSMB_WRITE_H_ */
