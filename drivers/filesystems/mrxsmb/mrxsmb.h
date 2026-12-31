/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Channel protocol between the SMB mini-redirector and the smbc engine
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * First half: the wire protocol, shared by mrxsmb.sys, smbc.exe and the tools.
 * Second half (MRXSMB_KERNEL): the driver's own declarations.
 * Include <windows.h> (user mode) or <rx.h> (kernel) before this file.
 */

#ifndef _MRXSMB_H_
#define _MRXSMB_H_

#pragma pack(push, 1)

/* the control device, as the plan names it */
#define SMB2_RDR_DEVICE_NAME          L"\\Device\\LanmanRedirector"
#define SMB2_RDR_SHADOW_DEVICE_NAME  L"\\??\\smb2_rdr"
#define SMB2_RDR_USER_DEVICE_NAME     L"\\\\.\\smb2_rdr"
#define SMB2_RDR_USER_DEVICE_NAME_A   "\\\\.\\smb2_rdr"
#define SMB2_RDR_PROVIDER_NAME        L"Microsoft Windows Network"

#define SMB2_RDR_PROTOCOL_VERSION     1

/* the driver's wait: connect + command + slack, in milliseconds; the connect share is the prompt's (creds.c SmbcCredPromptWait) */
#define SMB2_RDR_CONNECT_BUDGET_MS    60000
#define SMB2_RDR_COMMAND_BUDGET_MS    30000
#define SMB2_RDR_SLACK_MS              5000
#define SMB2_RDR_NO_TIMEOUT           0xFFFFFFFF  /* the answer comes when the server has one */
#define SMB2_RDR_BUDGET_MS \
    (SMB2_RDR_CONNECT_BUDGET_MS + SMB2_RDR_COMMAND_BUDGET_MS + SMB2_RDR_SLACK_MS)

/* the data section of an upcall record */
#define SMB2_RDR_MAX_DATA             (64 * 1024)
/* room for the reparse data of a link that stops a CREATE; a longer one is asked for again */
#define SMB2_RDR_LINK_DATA            1024
#define SMB2_RDR_MAX_ECHO_PAYLOAD     4096

/* private IOCTLs on the control device; same macro as nfs41_driver.h */
#define _SMB2_CTL_CODE(code, method) \
    CTL_CODE(FILE_DEVICE_NETWORK_REDIRECTOR, 0x800 | (code), method, FILE_ANY_ACCESS)

#define IOCTL_SMB2_VERSION       _SMB2_CTL_CODE(0, METHOD_BUFFERED)
#define IOCTL_SMB2_START         _SMB2_CTL_CODE(1, METHOD_BUFFERED)
#define IOCTL_SMB2_STOP          _SMB2_CTL_CODE(2, METHOD_BUFFERED)
#define IOCTL_SMB2_READ          _SMB2_CTL_CODE(3, METHOD_BUFFERED)
#define IOCTL_SMB2_WRITE         _SMB2_CTL_CODE(4, METHOD_BUFFERED)
#define IOCTL_SMB2_CANCEL        _SMB2_CTL_CODE(5, METHOD_BUFFERED)
#define IOCTL_SMB2_ECHO          _SMB2_CTL_CODE(6, METHOD_BUFFERED)
#define IOCTL_SMB2_FLUSH         _SMB2_CTL_CODE(7, METHOD_BUFFERED)

/* driver state, as IOCTL_SMB2_VERSION reports it */
#define SMB2_RDR_STATE_NOT_STARTED   0
#define SMB2_RDR_STATE_STARTING      1
#define SMB2_RDR_STATE_STARTED       2

/* SMB2_VERSION_INFO.Flags */
#define SMB2_VERSION_FLAG_ENGINE_ATTACHED  0x00000001

typedef struct _SMB2_VERSION_QUERY {
    ULONG Size;            /* sizeof(SMB2_VERSION_QUERY) */
    ULONG Reserved;
} SMB2_VERSION_QUERY, *PSMB2_VERSION_QUERY;

typedef struct _SMB2_VERSION_INFO {
    ULONG Size;            /* sizeof(SMB2_VERSION_INFO) */
    ULONG Version;         /* SMB2_RDR_PROTOCOL_VERSION the driver speaks */
    ULONG State;           /* SMB2_RDR_STATE_* */
    ULONG Flags;           /* SMB2_VERSION_FLAG_* */
} SMB2_VERSION_INFO, *PSMB2_VERSION_INFO;

typedef struct _SMB2_ECHO_REQUEST {
    ULONG Size;            /* sizeof(SMB2_ECHO_REQUEST) + PayloadLength */
    ULONG TimeoutMs;       /* 0 = SMB2_RDR_BUDGET_MS */
    ULONG PayloadLength;   /* bytes in Payload[] */
    ULONG Reserved;
    /* WCHAR Payload[]; */
} SMB2_ECHO_REQUEST, *PSMB2_ECHO_REQUEST;

typedef struct _SMB2_ECHO_REPLY {
    ULONG Size;            /* sizeof(SMB2_ECHO_REPLY) + PayloadLength */
    ULONG PayloadLength;   /* bytes in Payload[] the engine sent back */
    ULONGLONG Xid;         /* the upcall the engine completed */
    /* WCHAR Payload[]; */
} SMB2_ECHO_REPLY, *PSMB2_ECHO_REPLY;

typedef struct _SMB2_CANCEL_REQUEST {
    ULONG Size;            /* sizeof(SMB2_CANCEL_REQUEST) */
    ULONGLONG Xid;         /* the upcall the engine will not complete */
    NTSTATUS Status;       /* what its waiter receives */
    ULONG Reserved;
} SMB2_CANCEL_REQUEST, *PSMB2_CANCEL_REQUEST;

typedef struct _SMB2_FLUSH_REQUEST {
    ULONG Size;            /* sizeof(SMB2_FLUSH_REQUEST) */
    ULONG Drive;           /* the letter, in upper case */
    LUID LogonId;          /* whose letter it is */
} SMB2_FLUSH_REQUEST, *PSMB2_FLUSH_REQUEST;

typedef enum _SMB2_OPCODE {
    SMB2_OP_ECHO = 0,          /* test: the engine sends the data back */
    SMB2_OP_CONNECT = 1,       /* MRxCreateSrvCall: the session for (server, LUID) */
    SMB2_OP_CREATE = 2,
    SMB2_OP_CLOSE = 3,
    SMB2_OP_READ = 4,
    SMB2_OP_QUERY_DIRECTORY = 5,
    SMB2_OP_QUERY_INFO = 6,
    SMB2_OP_CANCEL = 7,        /* driver to engine: the waiter for Xid is gone */
    SMB2_OP_MAXIMUM
} SMB2_OPCODE;

/* a byte range inside a record: offset from the record start, length in bytes */
typedef struct _SMB2_REGION {
    ULONG Offset;
    ULONG Length;
} SMB2_REGION, *PSMB2_REGION;

/* the upcall record: what IOCTL_SMB2_READ hands to the engine (96 bytes + sections) */
typedef struct _SMB2_UPCALL_HEADER {
    ULONG Size;            /* the whole record, header included */
    ULONG Version;         /* SMB2_RDR_PROTOCOL_VERSION */
    ULONGLONG Xid;         /* driver-assigned; the completion echoes it */
    ULONG Opcode;          /* SMB2_OPCODE */
    ULONG Flags;           /* SMB2_UPCALL_FLAG_* (none defined yet) */
    LUID LogonId;          /* the caller's logon LUID */
    ULONGLONG Session;     /* engine session handle from a CONNECT completion; 0 until then */
    ULONGLONG Handle;      /* engine open handle from a CREATE completion; 0 for none */
    SMB2_REGION Server;    /* UTF-16, no terminator */
    SMB2_REGION Share;     /* UTF-16, no terminator */
    SMB2_REGION Path;      /* UTF-16, no terminator, relative to the share */
    SMB2_REGION Params;    /* SMB2_UPCALL_PARAMS for the opcode */
    SMB2_REGION Data;      /* payload that goes with the request */
    ULONG TimeoutMs;       /* the budget the driver gave this upcall */
    ULONG DataCapacity;    /* bytes a completion may copy back into Data */
} SMB2_UPCALL_HEADER, *PSMB2_UPCALL_HEADER;

/* the NT parameters of the request, one struct per opcode */
typedef struct _SMB2_CREATE_PARAMS {
    ULONG DesiredAccess;
    ULONG FileAttributes;
    ULONG ShareAccess;
    ULONG CreateDisposition;
    ULONG CreateOptions;
    ULONG ImpersonationLevel;   /* SECURITY_IMPERSONATION_LEVEL of the create */
    LARGE_INTEGER AllocationSize;
    ULONG EaLength;
    ULONG EaErrorOffset;        /* completed by the engine */
    ULONG Drive;                /* the letter the name came through, or 0 */
    ULONG Reserved;
} SMB2_CREATE_PARAMS, *PSMB2_CREATE_PARAMS;

typedef struct _SMB2_CLOSE_PARAMS {
    ULONG Reserved;
} SMB2_CLOSE_PARAMS, *PSMB2_CLOSE_PARAMS;

typedef struct _SMB2_READ_PARAMS {
    LARGE_INTEGER ByteOffset;
    ULONG Length;               /* the caller asked for; Data receives the bytes */
    ULONG Key;
} SMB2_READ_PARAMS, *PSMB2_READ_PARAMS;

typedef struct _SMB2_QUERY_DIRECTORY_PARAMS {
    ULONG FileInformationClass;
    ULONG Flags;                /* SL_RESTART_SCAN, SL_RETURN_SINGLE_ENTRY, SL_INDEX_SPECIFIED */
    ULONG FileIndex;
    ULONG Reserved;             /* Path = the filter, Data receives the entries */
} SMB2_QUERY_DIRECTORY_PARAMS, *PSMB2_QUERY_DIRECTORY_PARAMS;

#define SMB2_INFO_FILE       0
#define SMB2_INFO_FILESYSTEM 2
#define SMB2_INFO_SECURITY   3

typedef struct _SMB2_QUERY_INFO_PARAMS {
    ULONG FileInformationClass;
    ULONG InfoType;             /* SMB2_INFO_*; Data receives the information */
    ULONG SecurityInformation;  /* SMB2_INFO_SECURITY: the parts of the descriptor, and no class */
    ULONG Reserved;
} SMB2_QUERY_INFO_PARAMS, *PSMB2_QUERY_INFO_PARAMS;

typedef struct _SMB2_CANCEL_PARAMS {
    ULONGLONG Xid;              /* the upcall the driver abandoned */
} SMB2_CANCEL_PARAMS, *PSMB2_CANCEL_PARAMS;

typedef union _SMB2_UPCALL_PARAMS {
    SMB2_CREATE_PARAMS Create;
    SMB2_CLOSE_PARAMS Close;
    SMB2_READ_PARAMS Read;
    SMB2_QUERY_DIRECTORY_PARAMS QueryDirectory;
    SMB2_QUERY_INFO_PARAMS QueryInfo;
    SMB2_CANCEL_PARAMS Cancel;
    ULONGLONG Alignment[6];     /* 48 bytes, every member 8-byte aligned */
} SMB2_UPCALL_PARAMS, *PSMB2_UPCALL_PARAMS;

/* the completion record: what IOCTL_SMB2_WRITE carries (40 bytes + data) */
typedef struct _SMB2_COMPLETION {
    ULONG Size;            /* sizeof(SMB2_COMPLETION) + Data.Length */
    ULONG Version;         /* SMB2_RDR_PROTOCOL_VERSION */
    ULONGLONG Xid;
    NTSTATUS Status;       /* NTSTATUS of the operation */
    ULONG Information;     /* IO_STATUS_BLOCK.Information for the caller */
    SMB2_REGION Data;      /* relative to this record; copied into the upcall's data section */
    ULONG Reserved;
    ULONG Reserved2;
} SMB2_COMPLETION, *PSMB2_COMPLETION;

/* the data of a CONNECT completion: the engine's session */
typedef struct _SMB2_CONNECT_RESULT {
    ULONGLONG Session;     /* the engine session for (server, logon LUID); never 0 */
    ULONG ShareCapabilities; /* SMB2 share capabilities of the server's negotiate, informational */
    ULONG MaxReadSize;     /* bytes the server accepts in one READ */
} SMB2_CONNECT_RESULT, *PSMB2_CONNECT_RESULT;

/* the data of a CREATE completion: what the driver puts into the FCB and the SRV_OPEN */
typedef struct _SMB2_CREATE_RESULT {
    ULONGLONG Session;     /* the engine session the handle belongs to */
    ULONGLONG Handle;      /* the engine open handle; never 0 on success */
    ULONG CreateAction;    /* FILE_OPENED, FILE_CREATED, FILE_OVERWRITTEN, FILE_SUPERSEDED */
    ULONG FileAttributes;  /* FILE_ATTRIBUTE_* as the server reports them */
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;   /* all four in NT FILETIME (100 ns since 1601) */
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    UCHAR FileId[16];      /* SMB2 file id, opaque to the driver (kept for diagnostics) */
    UCHAR IsDirectory;     /* 1 when the server opened a directory */
    UCHAR Reserved[15];
} SMB2_CREATE_RESULT, *PSMB2_CREATE_RESULT;

#pragma pack(pop)

#define SMB2_RDR_MAX_RECORD  (sizeof(SMB2_UPCALL_HEADER) + sizeof(SMB2_UPCALL_PARAMS) + SMB2_RDR_MAX_DATA)
/* a record with the longest names: READ answers STATUS_BUFFER_TOO_SMALL when the engine has less room */
#define SMB2_RDR_MAX_LONG_RECORD (SMB2_RDR_MAX_RECORD + 3 * 0x10000)

#ifdef MRXSMB_KERNEL

/* the state of one upcall, as seen under SMB2_CHANNEL::Lock */
typedef enum _SMB2_ENTRY_STATE {
    Smb2EntryQueued,       /* in Queue, not fetched */
    Smb2EntryFetched,      /* handed to the engine by READ, in InFlight */
    Smb2EntryCompleted,    /* the engine or the drain completed it; the waiter has not picked it up */
    Smb2EntryAbandoned     /* the waiter gave up; the entry is being freed */
} SMB2_ENTRY_STATE;

/* the answer to an upcall nobody waits for, below DISPATCH_LEVEL and without a lock of the channel */
typedef VOID (*PSMB2_UPCALL_COMPLETION)(PVOID Context, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength);

typedef struct _SMB2_UPCALL_ENTRY {
    LIST_ENTRY ListEntry;
    KEVENT Done;
    SMB2_ENTRY_STATE State;
    BOOLEAN WaiterPresent;  /* FALSE for a notice nobody waits for (SMB2_OP_CANCEL) */
    ULONG Opcode;
    ULONGLONG Xid;
    NTSTATUS Status;        /* the completion status */
    ULONG Information;      /* the completion's Information */
    PVOID Buffer;           /* NonPagedPool: the record, SMB2_UPCALL_HEADER first */
    ULONG RecordSize;       /* bytes READ hands out: header, params, initial data */
    ULONG DataOffset;       /* where the data section starts in Buffer */
    ULONG DataCapacity;     /* bytes at DataOffset a completion may fill */
    ULONG DataLength;       /* in: initial data; out: what the completion copied */
    PVOID Owner;            /* the request's owner (a cancel from the driver's side finds the entry by it) */
    PSMB2_UPCALL_COMPLETION Completion;
    PVOID CompletionContext;
    BOOLEAN EngineCancels;  /* a cancel ends the entry when the engine has told the server */
    PKEVENT Started;        /* the sender's, which waits until the engine passed the request on; NULL once it is set */
} SMB2_UPCALL_ENTRY, *PSMB2_UPCALL_ENTRY;

typedef struct _SMB2_CHANNEL {
    FAST_MUTEX Lock;
    LIST_ENTRY Queue;       /* SMB2_UPCALL_ENTRY, Smb2EntryQueued */
    LIST_ENTRY InFlight;    /* SMB2_UPCALL_ENTRY, Smb2EntryFetched */
    KEVENT UpcallEvent;     /* an entry is queued, or the channel stopped */
    ULONG QueuedCount;
    ULONGLONG NextXid;
    BOOLEAN Stopping;       /* STOP seen: READ returns STATUS_DEVICE_NOT_READY until START */
    /* the engine gone and its reader's IRP (IOCTL_SMB2_READ): appended, the wire structs above do not move */
    BOOLEAN Gone;           /* the engine is gone: upcalls are refused, READ answers STATUS_CANCELLED, until START */
    BOOLEAN Down;           /* the system shuts down: upcalls are refused for good */
    struct _RX_CONTEXT *ReaderContext;   /* the reader's context while its IRP can be cancelled */
} SMB2_CHANNEL, *PSMB2_CHANNEL;

/* the device extension RxRegisterMinirdr allocates after RDBSS_DEVICE_OBJECT */
typedef struct _SMB2_DEVICE_EXTENSION {
    NODE_TYPE_CODE NodeTypeCode;
    NODE_BYTE_SIZE NodeByteSize;
    PRDBSS_DEVICE_OBJECT DeviceObject;
    SMB2_CHANNEL Channel;
    PFILE_OBJECT EngineFileObject;  /* the file object that sent IOCTL_SMB2_START */
    LONG State;                     /* SMB2_RDR_STATE_* */
} SMB2_DEVICE_EXTENSION, *PSMB2_DEVICE_EXTENSION;

#define MrxsmbGetDeviceExtension(RxContext, pExt) \
    PSMB2_DEVICE_EXTENSION pExt = (PSMB2_DEVICE_EXTENSION) \
    ((PBYTE)(RxContext)->RxDeviceObject + sizeof(RDBSS_DEVICE_OBJECT))

#define MrxsmbGetDeviceExtensionOf(DeviceObject, pExt) \
    PSMB2_DEVICE_EXTENSION pExt = (PSMB2_DEVICE_EXTENSION) \
    ((PBYTE)(DeviceObject) + sizeof(RDBSS_DEVICE_OBJECT))

/* the longest server or share name the driver keeps (UTF-16, no separator) */
#define SMB2_MAX_NAME           255

/* what MRxCreateSrvCall keeps per server (SrvCall->Context): the CONNECT result */
typedef struct _SMB2_SRVCALL {
    LUID LogonId;                 /* the logon the session was built for */
    ULONGLONG Session;            /* the engine session handle, 0 until CONNECT completed */
    UNICODE_STRING Server;        /* UTF-16, separators dropped, not terminated */
    WCHAR ServerBuffer[SMB2_MAX_NAME];
} SMB2_SRVCALL, *PSMB2_SRVCALL;

/* what each V_NET_ROOT keeps (MRxVNetRootSize): the session its opens use */
typedef struct _SMB2_V_NET_ROOT {
    ULONGLONG Session;            /* copied from the SRVCALL at construction */
} SMB2_V_NET_ROOT, *PSMB2_V_NET_ROOT;

/* what each SRV_OPEN keeps (MRxSrvOpenSize): the engine open handle */
typedef struct _SMB2_SRV_OPEN {
    ULONGLONG Session;
    ULONGLONG Handle;             /* 0 once CLOSE went through */
    UCHAR IsDirectory;
    LIST_ENTRY PipeReads;         /* what waits for a pipe of the server, in the order it came */
    LIST_ENTRY PipeWrites;
} SMB2_SRV_OPEN, *PSMB2_SRV_OPEN;

/* one upcall raised from a mini-redirector callback: channel.c builds the record */
typedef struct _SMB2_UPCALL_REQUEST {
    ULONG Opcode;                 /* SMB2_OP_* (not ECHO, not CANCEL) */
    const LUID *LogonId;          /* the logon the operation is for; NULL = the calling thread's */
    ULONGLONG Session;            /* Header.Session */
    ULONGLONG Handle;             /* Header.Handle */
    PCUNICODE_STRING Server;      /* optional, UTF-16 without separators */
    PCUNICODE_STRING Share;       /* optional, UTF-16 without separators */
    PCUNICODE_STRING Path;        /* optional, relative to the share, no leading separator */
    const VOID *Params;           /* the opcode's parameters, at most sizeof(SMB2_UPCALL_PARAMS) */
    ULONG ParamsLength;
    const VOID *Data;             /* initial data, optional */
    ULONG DataLength;
    ULONG DataCapacity;           /* bytes the completion may copy back */
    ULONG TimeoutMs;              /* 0 = SMB2_RDR_BUDGET_MS */
    BOOLEAN PagingIo;
    PVOID Owner;                  /* the request's owner, kept on the entry for a cancel (NULL = none) */
    const volatile ULONG *OwnerFlags;   /* set to OwnerCancelled before Smb2ChannelCancelOwner is called */
    ULONG OwnerCancelled;
    BOOLEAN EngineCancels;        /* a cancel waits until the engine has told the server */
    PKEVENT Started;              /* set when the server has been asked, or when the request ends before that */
} SMB2_UPCALL_REQUEST, *PSMB2_UPCALL_REQUEST;

#define MrxsmbGetSrvCall(SrvCall, pSrv) PSMB2_SRVCALL pSrv = (PSMB2_SRVCALL)((SrvCall)->Context)
#define MrxsmbGetVNetRoot(VNetRoot, pVNet) PSMB2_V_NET_ROOT pVNet = (PSMB2_V_NET_ROOT)((VNetRoot)->Context)
#define MrxsmbGetSrvOpen(SrvOpen, pOpen) PSMB2_SRV_OPEN pOpen = (PSMB2_SRV_OPEN)((SrvOpen)->Context)

extern PRDBSS_DEVICE_OBJECT MrxsmbDevice;

/* \;X:<logon>\server\share came through a letter, \;:<session>\server\share by its network name */
FORCEINLINE ULONG
MrxsmbGetDrive(PCUNICODE_STRING Prefix)
{
    if (Prefix->Length > 4 * sizeof(WCHAR) && Prefix->Buffer[1] == L';' && Prefix->Buffer[3] == L':')
        return RtlUpcaseUnicodeChar(Prefix->Buffer[2]);
    return 0;
}

/* channel.c */
#define SMB2_POOL_TAG 0x32626D73UL /* 'smb2' */

NTSTATUS Smb2ChannelInitialize(PSMB2_CHANNEL Channel);
NTSTATUS Smb2GetLogonId(PLUID LogonId);
NTSTATUS NTAPI MrxsmbDeviceControl(PRX_CONTEXT RxContext);
VOID Smb2ChannelEngineGone(PSMB2_CHANNEL Channel);
VOID Smb2ChannelShutdown(PSMB2_CHANNEL Channel);
NTSTATUS Smb2ChannelUpcall(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Request,
                           PVOID Output, ULONG OutputSize, PULONG OutputLength);
NTSTATUS Smb2ChannelSend(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Request, PSMB2_UPCALL_COMPLETION Completion,
                         PVOID Context);
ULONG Smb2ChannelCancelOwner(PSMB2_CHANNEL Channel, PVOID Owner, NTSTATUS Status);
VOID MrxsmbCancelWithCaller(PSMB2_UPCALL_REQUEST Request, PRX_CONTEXT RxContext);

/* driver.c */
VOID MrxsmbFlushDrive(PRDBSS_DEVICE_OBJECT Device, const SMB2_FLUSH_REQUEST *Drive);

/* ops.c */
NTSTATUS MrxsmbCopyName(PCUNICODE_STRING Name, PUNICODE_STRING Copy, PWCH Buffer, ULONG BufferChars);
NTSTATUS NTAPI MrxsmbCreate(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbCloseSrvOpen(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbRead(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbQueryFileInfo(PRX_CONTEXT RxContext);
NTSTATUS NTAPI MrxsmbQueryDirectory(PRX_CONTEXT RxContext);

#endif /* MRXSMB_KERNEL */

#endif /* _MRXSMB_H_ */
