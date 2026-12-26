/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The contents of files, kept while the server promises to say when somebody else changes them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "smbc.h"
#include "mrxsmb_write.h"
#include "cache.h"

#define SMBC_DATA_BUCKETS 64

/* Length bytes from Index * SMBC_DATA_BLOCK on; the file ends in a block that is not full */
typedef struct _SMBC_BLOCK {
    LIST_ENTRY Recent;
    struct _SMBC_BLOCK *Next;
    PSMBC_DATA Data;
    ULONGLONG Index;
    ULONG Length;
    UCHAR Bytes[ANYSIZE_ARRAY];
} SMBC_BLOCK, *PSMBC_BLOCK;

/* of one file; every open and every kept file that may use it has a reference */
struct _SMBC_DATA {
    ULONG References;
    PSMBC_SESSION Session;
    PSMBC_BLOCK Buckets[SMBC_DATA_BUCKETS];
};

static PSMBC_BLOCK
SmbcBlockFind(PSMBC_DATA Data, ULONGLONG Index)
{
    PSMBC_BLOCK Block = Data->Buckets[Index % SMBC_DATA_BUCKETS];

    while (Block != NULL && Block->Index != Index)
        Block = Block->Next;
    return Block;
}

static VOID
SmbcBlockUsed(PSMBC_SESSION Session, PSMBC_BLOCK Block)
{
    Block->Recent.Flink = &Session->DataRecent;
    Block->Recent.Blink = Session->DataRecent.Blink;
    Session->DataRecent.Blink->Flink = &Block->Recent;
    Session->DataRecent.Blink = &Block->Recent;
}

static VOID
SmbcBlockUnlist(PSMBC_BLOCK Block)
{
    assert(Block->Recent.Flink->Blink == &Block->Recent && Block->Recent.Blink->Flink == &Block->Recent);
    Block->Recent.Flink->Blink = Block->Recent.Blink;
    Block->Recent.Blink->Flink = Block->Recent.Flink;
}

static VOID
SmbcBlockFree(PSMBC_BLOCK Block)
{
    PSMBC_BLOCK *Link = &Block->Data->Buckets[Block->Index % SMBC_DATA_BUCKETS];
    PSMBC_SESSION Session = Block->Data->Session;

    while (*Link != Block)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Block->Next;
    SmbcBlockUnlist(Block);
    assert(Session->DataBytes >= Block->Length);
    Session->DataBytes -= Block->Length;
    free(Block);
}

PSMBC_DATA
SmbcDataCreate(PSMBC_SESSION Session)
{
    PSMBC_DATA Data = calloc(1, sizeof(*Data));

    if (Data != NULL)
    {
        Data->References = 1;
        Data->Session = Session;
    }
    return Data;
}

PSMBC_DATA
SmbcDataReference(PSMBC_DATA Data)
{
    assert(Data->References != 0);
    Data->References++;
    return Data;
}

VOID
SmbcDataDrop(PSMBC_DATA *Link)
{
    PSMBC_DATA Data = *Link;
    ULONG i;

    *Link = NULL;
    if (Data == NULL)
        return;
    assert(Data->References != 0);
    if (--Data->References != 0)
        return;
    for (i = 0; i < SMBC_DATA_BUCKETS; i++)
        while (Data->Buckets[i] != NULL)
            SmbcBlockFree(Data->Buckets[i]);
    free(Data);
}

/* TRUE when all of the range that the file has is here */
BOOL
SmbcDataServe(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, PUCHAR Buffer, PULONG Returned)
{
    ULONG Done = 0, Within, Part;
    PSMBC_BLOCK Block;

    if (Open->Data == NULL || Open->Direct || Length == 0 || !SmbcServerHeard(Open->Session))
        return FALSE;
    assert(Open->Leased);
    while (Done < Length)
    {
        Block = SmbcBlockFind(Open->Data, (Offset + Done) / SMBC_DATA_BLOCK);
        if (Block == NULL)
            return FALSE;
        SmbcBlockUnlist(Block);
        SmbcBlockUsed(Open->Session, Block);
        Within = (ULONG)((Offset + Done) % SMBC_DATA_BLOCK);
        Part = Within < Block->Length ? min(Block->Length - Within, Length - Done) : 0;
        memcpy(Buffer + Done, Block->Bytes + Within, Part);
        Done += Part;
        if (Done < Length && Within + Part < SMBC_DATA_BLOCK)
            break;
    }
    *Returned = Done;
    return TRUE;
}

/* the file ended there when it was opened */
BOOL
SmbcOpenEndsAt(PSMBC_OPEN Open, ULONGLONG Offset)
{
    return Offset == (ULONGLONG)Open->Create.EndOfFile.QuadPart;
}

/* the server's answer to a question for Asked bytes: with fewer the file ends there */
VOID
SmbcDataKeep(PSMBC_OPEN Open, ULONGLONG Offset, const UCHAR *Bytes, ULONG Asked, ULONG Length)
{
    PSMBC_SESSION Session = Open->Session;
    ULONG At = (ULONG)(-(LONGLONG)Offset & (SMBC_DATA_BLOCK - 1)), Part;
    PSMBC_BLOCK Block, *Bucket;
    ULONGLONG Index;

    assert(Length <= Asked);
    if (Open->Data == NULL || Open->Direct)
        return;
    assert(Open->Leased);
    for (; At < Asked && At <= Length; At += SMBC_DATA_BLOCK)
    {
        Part = min(Length - At, SMBC_DATA_BLOCK);
        if (Part < SMBC_DATA_BLOCK && Length == Asked)
            break;
        Index = (Offset + At) / SMBC_DATA_BLOCK;
        if (SmbcBlockFind(Open->Data, Index) != NULL)
            continue;
        while (Session->DataBytes + Part > SMBC_DATA_MAX)
            SmbcBlockFree(CONTAINING_RECORD(Session->DataRecent.Flink, SMBC_BLOCK, Recent));
        Block = malloc(FIELD_OFFSET(SMBC_BLOCK, Bytes) + Part);
        if (Block == NULL)
            return;
        Block->Data = Open->Data;
        Block->Index = Index;
        Block->Length = Part;
        memcpy(Block->Bytes, Bytes + At, Part);
        Bucket = &Open->Data->Buckets[Index % SMBC_DATA_BUCKETS];
        Block->Next = *Bucket;
        *Bucket = Block;
        SmbcBlockUsed(Session, Block);
        Session->DataBytes += Part;
    }
}
