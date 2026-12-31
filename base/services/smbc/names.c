/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names of the folders programs look for files in, so that a file that is not there costs no question
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/smb2-errors.h>

#include "smbc.h"
#include "pipeline.h"
#include "cache.h"

#define SMBC_NAMES_REPLY    (64 * 1024)
#define SMBC_FILE_NAMES_INFORMATION 12

typedef struct _SMBC_NAME_ENTRY {
    ULONG NextEntryOffset;
    ULONG FileIndex;
    ULONG FileNameLength;
    WCHAR FileName[1];
} SMBC_NAME_ENTRY;

static size_t
SmbcFolderLength(PCSTR Path)
{
    PCSTR Last = strrchr(Path, '\\');

    return Last != NULL ? (size_t)(Last - Path) : 0;
}

/* A name the list can speak for. A server may find a file under more names than it lists it by: short names, other
 * forms of the same letters, names with trailing dots, streams, snapshots. It refuses one that is too long. */
static BOOL
SmbcNamePlain(PCSTR Name)
{
    size_t Length = strlen(Name), i;

    if (Length == 0 || Length > 255 || Name[Length - 1] == '.' || Name[Length - 1] == ' ' || Name[0] == '@')
        return FALSE;
    for (i = 0; i < Length; i++)
        if ((UCHAR)Name[i] < 0x20 || (UCHAR)Name[i] >= 0x7F || strchr("~:*?\"<>|", Name[i]) != NULL)
            return FALSE;
    return TRUE;
}

static WCHAR
SmbcLower(WCHAR Char)
{
    return Char >= 'A' && Char <= 'Z' ? Char | 0x20 : Char;
}

static BOOL
SmbcNameListed(const SMBC_NAMES *Folder, PCSTR Name)
{
    ULONG Length = (ULONG)strlen(Name), Offset = 0, i;

    while (Offset < Folder->Used)
    {
        const SMBC_NAME_ENTRY *Entry = (const SMBC_NAME_ENTRY *)(Folder->Names + Offset);

        if (Entry->FileNameLength == Length * sizeof(WCHAR))
        {
            for (i = 0; i < Length && SmbcLower(Entry->FileName[i]) == SmbcLower((UCHAR)Name[i]); i++)
                ;
            if (i == Length)
                return TRUE;
        }
        assert(Entry->NextEntryOffset != 0);
        Offset += Entry->NextEntryOffset;
    }
    return FALSE;
}

static PSMBC_NAMES
SmbcNamesFind(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    size_t Length = SmbcFolderLength(Path);
    PSMBC_NAMES Folder;

    for (Folder = Session->Names; Folder != NULL; Folder = Folder->Next)
        if (strlen(Folder->Path) == Length && _strnicmp(Folder->Path, Path, Length) == 0 &&
            _wcsicmp(Folder->Share, Share) == 0)
            return Folder;
    return NULL;
}

static VOID
SmbcNamesFree(PSMBC_SESSION Session, PSMBC_NAMES Folder)
{
    PSMBC_NAMES *Link = &Session->Names;

    while (*Link != Folder)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Folder->Next;
    free(Folder->Names);
    free(Folder->Path);
    free(Folder->Share);
    free(Folder);
}

/* something here made or moved a file: a list that is being read is out of date too */
VOID
SmbcNamesForget(PSMBC_SESSION Session)
{
    while (Session->Names != NULL)
        SmbcNamesFree(Session, Session->Names);
    Session->NamesEpoch++;
}

BOOL
SmbcNamesMissing(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, ULONG Disposition)
{
    size_t Length = SmbcFolderLength(Path);
    PCSTR Name = Path + Length + (Path[Length] == '\\');
    PSMBC_NAMES Folder;

    if ((Disposition != FILE_OPEN && Disposition != FILE_OVERWRITE) || !SmbcNamePlain(Name))
        return FALSE;
    Folder = SmbcNamesFind(Session, Share, Path);
    return Folder != NULL && Folder->Listed && GetTickCount64() < Folder->Until && !SmbcNameListed(Folder, Name);
}

/* adds the entries of one answer, each with the way to the next one */
static BOOL
SmbcNamesAdd(PSMBC_NAMES Folder, const UCHAR *Buffer, ULONG Length)
{
    ULONG Used = (Length + 7) & ~7u, Offset = 0;
    SMBC_NAME_ENTRY *Entry;
    PUCHAR Names;

    if (Length < FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) || Folder->Used + Used > SMBC_NAMES_MAX)
        return FALSE;
    Names = realloc(Folder->Names, Folder->Used + Used);
    if (Names == NULL)
        return FALSE;
    Folder->Names = Names;
    Names += Folder->Used;
    memset(Names, 0, Used);
    memcpy(Names, Buffer, Length);
    for (;;)
    {
        ULONG Room = Length - Offset;

        Entry = (SMBC_NAME_ENTRY *)(Names + Offset);
        if (Room < FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) ||
            Entry->FileNameLength > Room - FIELD_OFFSET(SMBC_NAME_ENTRY, FileName) || (Entry->NextEntryOffset & 7) != 0 ||
            Entry->NextEntryOffset > Room)
            return FALSE;
        if (Entry->NextEntryOffset == 0)
            break;
        Offset += Entry->NextEntryOffset;
    }
    Entry->NextEntryOffset = Used - Offset;
    Folder->Used += Used;
    return TRUE;
}

static NTSTATUS
SmbcNamesRead(PSMBC_SESSION Session, UINT32 TreeId, const UCHAR *FileId, PSMBC_NAMES Folder, DWORD TimeoutMs)
{
    struct smb2_query_directory_request Request;
    LONG Generation = Session->Generation;
    PUCHAR Buffer = malloc(SMBC_NAMES_REPLY);
    NTSTATUS Status = Buffer != NULL ? SMBC_STATUS_SUCCESS : SMBC_STATUS_INSUFFICIENT_RESOURCES;
    SMBC_CB Cb;

    while (Status == SMBC_STATUS_SUCCESS)
    {
        if (!Session->Connected || Session->Generation != Generation || smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        {
            Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
            break;
        }
        RtlZeroMemory(&Request, sizeof(Request));
        Request.file_information_class = SMBC_FILE_NAMES_INFORMATION;
        memcpy(Request.file_id, FileId, sizeof(Request.file_id));
        Request.output_buffer_length = SMBC_NAMES_REPLY;
        Request.name = "*";
        RtlZeroMemory(&Cb, sizeof(Cb));
        Cb.CopyBuffer = Buffer;
        Cb.CopyBufferCapacity = SMBC_NAMES_REPLY;
        Status = SmbcConnectionCommand(Session,
                                       smb2_cmd_query_directory_async(Session->Ctx, &Request, SmbcConnectionCallback,
                                                                      &Cb), &Cb, TimeoutMs, TRUE);
        if (Status == SMBC_STATUS_SUCCESS && !SmbcNamesAdd(Folder, Buffer, Cb.CopyBufferLength))
            Status = SMBC_STATUS_BUFFER_TOO_SMALL;
    }
    free(Buffer);
    return Status;
}

/* A file was not in its folder. The first time that is all; a program that goes on looking gets the folder's list. */
VOID
SmbcNamesLearn(PSMBC_SESSION Session, UINT32 TreeId, PCWSTR Share, PCSTR Path, DWORD TimeoutMs)
{
    size_t Length = SmbcFolderLength(Path);
    ULONG Epoch = Session->NamesEpoch, Count = 0;
    LONG Generation = Session->Generation;
    PSMBC_NAMES Folder = SmbcNamesFind(Session, Share, Path), Last = NULL;
    struct smb2_create_request Request;
    struct smb2_create_reply Reply;
    SMBC_CB Cb;
    NTSTATUS Status;

    if (!SmbcNamePlain(Path + Length + (Path[Length] == '\\')))
        return;
    if (Folder != NULL && GetTickCount64() >= Folder->Until)
    {
        SmbcNamesFree(Session, Folder);
        Folder = NULL;
    }
    if (Folder == NULL)
    {
        for (Folder = Session->Names; Folder != NULL; Folder = Folder->Next)
        {
            Last = Folder;
            Count++;
        }
        if (Count >= SMBC_NAMES_FOLDERS)
            SmbcNamesFree(Session, Last);
        Folder = calloc(1, sizeof(*Folder));
        if (Folder == NULL)
            return;
        Folder->Path = malloc(Length + 1);
        Folder->Share = _wcsdup(Share);
        if (Folder->Path == NULL || Folder->Share == NULL)
        {
            free(Folder->Path);
            free(Folder->Share);
            free(Folder);
            return;
        }
        memcpy(Folder->Path, Path, Length);
        Folder->Path[Length] = 0;
        Folder->Until = GetTickCount64() + SMBC_NAMES_MS;
        Folder->Next = Session->Names;
        Session->Names = Folder;
        return;
    }
    if (Folder->Asked)
        return;
    Folder->Asked = TRUE;

    if (!Session->Connected || smb2_select_tree_id(Session->Ctx, TreeId) != 0)
        return;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.requested_oplock_level = SMB2_OPLOCK_LEVEL_NONE;
    Request.impersonation_level = SecurityImpersonation;
    Request.desired_access = FILE_LIST_DIRECTORY | SYNCHRONIZE;
    Request.share_access = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    Request.create_disposition = FILE_OPEN;
    Request.create_options = FILE_DIRECTORY_FILE;
    Request.name = Folder->Path;
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Copy = &Reply;
    Cb.CopySize = sizeof(Reply);
    Status = SmbcConnectionCommand(Session, smb2_cmd_create_async(Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                   &Cb, TimeoutMs, TRUE);
    if (Status == SMBC_STATUS_SUCCESS && Session->Generation == Generation)
    {
        SMBC_NAMES Read = { 0 };

        Status = SmbcNamesRead(Session, TreeId, Reply.file_id, &Read, TimeoutMs);
        SmbcCloseFile(Session, TreeId, Reply.file_id, TimeoutMs);
        if (Status == SMBC_STATUS_NO_MORE_FILES && Session->Generation == Generation && Session->NamesEpoch == Epoch &&
            (Folder = SmbcNamesFind(Session, Share, Path)) != NULL && !Folder->Listed)
        {
            Folder->Names = Read.Names;
            Folder->Used = Read.Used;
            Folder->Listed = TRUE;
            Folder->Until = GetTickCount64() + SMBC_NAMES_MS;
        }
        else
            free(Read.Names);
    }
}
