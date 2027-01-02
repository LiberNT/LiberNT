/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state of one create request and the steps that carry it out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "openindex.h"
#include "pathname.h"

typedef struct _NTFS_CREATE
{
    PDEVICE_OBJECT VolumeDevice;
    PVolumeContextBlock VolCB;
    PNtfsMasterFileTable Mft;
    PIRP Irp;
    PIO_STACK_LOCATION IrpSp;
    PFILE_OBJECT FileObject;
    PIO_SECURITY_CONTEXT Security;
    PNTFS_TXF_OPEN TxfOpen;

    /* The request */
    ULONG Options;
    ULONG Disposition;
    ULONG FileAttributes;
    KPROCESSOR_MODE AccessMode;
    BOOLEAN Replaces;               /* supersede and both overwrites */
    BOOLEAN TargetDirectory;
    BOOLEAN SharedMetadata;
    USHORT TargetParentLength;      /* in characters */
    USHORT RelatedLength;           /* part of the name that the related file supplied, in characters */
    ULONGLONG RelatedReference;

    /* The file */
    PNtfsFileRecord File;
    PNtfsCachedRecord CachedRecord; /* owns File when it is set */
    LONG Generation;
    BOOLEAN Found;
    BOOLEAN Directory;              /* the open is for the directory itself, not for a stream of it */
    BOOLEAN NamedStream;
    BOOLEAN StreamFound;

    /* The open */
    PFileContextBlock FileCB;
    BOOLEAN Published;
    BOOLEAN StreamCreated;
    BOOLEAN StreamsDeleted;
    BOOLEAN Overwritten;
    BOOLEAN BackingRemoved;
    NTSTATUS OplockStatus;
    ULONG_PTR Information;
} NTFS_CREATE, *PNTFS_CREATE;

static inline
BOOLEAN
NtfsIsNotFound(_In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_NOT_FOUND:
        case STATUS_OBJECT_NAME_NOT_FOUND:
        case STATUS_OBJECT_PATH_NOT_FOUND:
            return TRUE;
        default:
            return FALSE;
    }
}

static inline
BOOLEAN
NtfsIsDirectoryRecord(_In_ PNtfsFileRecord File)
{
    return !!(NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY);
}

static inline
BOOLEAN
NtfsEndsWithSeparator(_In_ PCUNICODE_STRING Name)
{
    return Name->Length != 0 && Name->Buffer[Name->Length / sizeof(WCHAR) - 1] == L'\\';
}

static inline
VOID
NtfsTrimSeparators(_Inout_ PUNICODE_STRING Name)
{
    while (Name->Length > sizeof(WCHAR) && NtfsEndsWithSeparator(Name))
        Name->Length -= sizeof(WCHAR);
}

/* The number of characters in front of the first colon, or in the whole name */
static inline
USHORT
NtfsFindStreamPart(_In_ PCUNICODE_STRING Name)
{
    USHORT Index = 0;

    while (Index < Name->Length / sizeof(WCHAR) && Name->Buffer[Index] != L':')
        ++Index;
    return Index;
}

/* An existing file whose unnamed data the request throws away */
static inline
BOOLEAN
NtfsReplacesFile(_In_ PNTFS_CREATE Create)
{
    return Create->Found && Create->Replaces && !Create->TargetDirectory && !Create->NamedStream &&
           !Create->Directory;
}

/* createname.c */
NTSTATUS
NtfsCompleteCreateName(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsSplitTargetName(_Inout_ PNTFS_CREATE Create);

/* createlookup.c */
VOID
NtfsDropLookupParent(_Inout_ PVolumeContextBlock VolCB);

BOOLEAN
NtfsIsLookupParent(_In_ PVolumeContextBlock VolCB,
                   _In_reads_(Length) PCWSTR Path,
                   _In_ USHORT Length);

VOID
NtfsRememberLookupParent(_Inout_ PVolumeContextBlock VolCB,
                         _In_ PNtfsMasterFileTable Mft,
                         _In_ PUNICODE_STRING Name);

NTSTATUS
NtfsReadRecordAgain(_In_ PVolumeContextBlock VolCB,
                    _In_ ULONGLONG FileReference,
                    _In_ BOOLEAN Directory,
                    _Outptr_ PNtfsFileRecord *File);

BOOLEAN
NtfsIsReservedFile(_In_ PNtfsFileRecord File);

NTSTATUS
NtfsLocateFile(_Inout_ PNTFS_CREATE Create);

/* createnew.c */
NTSTATUS
NtfsCreateNewFile(_Inout_ PNTFS_CREATE Create);

/* createaccess.c */
NTSTATUS
NtfsCheckFileAccess(_In_ PNtfsFileRecord File,
                    _Inout_ PACCESS_STATE AccessState,
                    _In_ ACCESS_MASK DesiredAccess,
                    _In_ ACCESS_MASK PreviouslyGrantedAccess,
                    _In_ KPROCESSOR_MODE AccessMode,
                    _In_ BOOLEAN CachedOnly,
                    _Out_ PACCESS_MASK GrantedAccess);

NTSTATUS
NtfsCheckTraverseAccess(_In_ PNtfsMasterFileTable Mft,
                        _In_ PUNICODE_STRING Name,
                        _In_ ULONGLONG RelatedReference,
                        _In_ USHORT RelatedLength,
                        _In_ BOOLEAN IncludeFinalDirectory,
                        _In_opt_ PACCESS_STATE AccessState,
                        _In_ KPROCESSOR_MODE AccessMode);

NTSTATUS
NtfsCheckOpenAccess(_In_ PNtfsMasterFileTable Mft,
                    _In_ PNtfsFileRecord File,
                    _In_ PUNICODE_STRING Name,
                    _Inout_ PIO_SECURITY_CONTEXT Security,
                    _In_ ULONG Disposition,
                    _In_ BOOLEAN CreateStream,
                    _In_ KPROCESSOR_MODE AccessMode,
                    _In_ BOOLEAN CachedOnly);

BOOLEAN
NtfsCanOpenShared(_In_ PNTFS_CREATE Create);

NTSTATUS
NtfsAuthorizeOpen(_Inout_ PNTFS_CREATE Create);

/* createhandle.c */
PFileContextBlock
NtfsAllocateFileContext(VOID);

VOID
NtfsFreeFileContext(_In_ PFileContextBlock FileCB);

NTSTATUS
NtfsCreateFileContext(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsAttachStream(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsAdmitOpen(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsLoadOpenDirectory(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsPublishHandle(_Inout_ PNTFS_CREATE Create);

VOID
NtfsUndoCreate(_Inout_ PNTFS_CREATE Create);

/* streamopen.c */
NTSTATUS
NtfsQueryStreams(_In_ PNtfsFileRecord File,
                 _Outptr_ PNtfsDataStreamInformation *Streams,
                 _Out_ PULONG Count);

NTSTATUS
NtfsCheckNamedStreamDisposition(_In_ PNtfsFileRecord File,
                                _Inout_ PWSTR StreamName,
                                _In_ ULONG Disposition,
                                _Out_ PBOOLEAN StreamFound);

NTSTATUS
NtfsOpenNamedDataStream(_Inout_ PNTFS_CREATE Create);

/* overwrite.c */
NTSTATUS
NtfsRemoveExternalBacking(_Inout_ PNTFS_CREATE Create);

NTSTATUS
NtfsOverwriteFile(_Inout_ PNTFS_CREATE Create);

/* openlink.c */
BOOLEAN
NtfsIsLinkDeletePending(_In_ PVolumeContextBlock VolCB,
                        _In_ PNtfsFileRecord File,
                        _In_ PUNICODE_STRING Name);

NTSTATUS
NtfsRegisterOpenLink(_In_ PVolumeContextBlock VolCB,
                     _Inout_ PFileContextBlock FileCB,
                     _In_ PFILE_OBJECT FileObject);

/* streamcontext.c */
VOID
NtfsSetupHeader(_Out_ PFSRTL_ADVANCED_FCB_HEADER Header,
                _Out_ PFAST_MUTEX Mutex,
                _In_ PERESOURCE Resource,
                _In_ PERESOURCE PagingIoResource,
                _In_ FAST_IO_POSSIBLE FastIo);

PStreamContextBlock
NtfsFindStreamContext(_In_ PVolumeContextBlock VolCB,
                      _In_ ULONGLONG FileReference,
                      _In_ AttributeType RequestedType,
                      _In_opt_ PCWSTR RequestedStream);

/* volumeopen.c */
NTSTATUS
NtfsOpenVolume(_Inout_ PNTFS_CREATE Create);
