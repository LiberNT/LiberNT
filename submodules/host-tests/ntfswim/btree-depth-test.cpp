/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loading a directory index stops at a depth the stack can hold
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define private public
#define protected public
#include <ntfslib_new.h>
#include <ntfslib_new_internal.h>
#undef private
#undef protected

#define RECORD_SIZE 4096
#define SECTOR_SIZE 512
#define ENTRY_OFFSET 0x28

static UCHAR RootEntry[0x18];

/* An index buffer at VCN Vcn holding only its END entry, which points at Vcn + 1 unless it is the last */
static void
BuildNode(PUCHAR Record, ULONGLONG Vcn, BOOLEAN Last)
{
    PIndexBuffer Buffer = (PIndexBuffer)Record;
    PIndexEntry Entry;
    PUSHORT Usa;
    ULONG Sectors = RECORD_SIZE / SECTOR_SIZE;

    memset(Record, 0, RECORD_SIZE);
    memcpy(Buffer->RecordHeader.TypeID, "INDX", 4);
    Buffer->RecordHeader.UpdateSequenceOffset = (UINT16)sizeof(IndexBuffer);
    Buffer->RecordHeader.SizeOfUpdateSequence = (UINT16)(Sectors + 1);
    Buffer->VCN = Vcn;
    Buffer->IndexHeader.IndexOffset = ENTRY_OFFSET;
    Entry = (PIndexEntry)((PUCHAR)&Buffer->IndexHeader + ENTRY_OFFSET);
    Entry->EntryLength = Last ? 0x10 : 0x18;
    Entry->Flags = Last ? INDEX_ENTRY_END : (INDEX_ENTRY_END | INDEX_ENTRY_NODE);
    if (!Last)
        *(PULONGLONG)((PUCHAR)Entry + 0x10) = Vcn + 1;
    Buffer->IndexHeader.TotalIndexSize = ENTRY_OFFSET + Entry->EntryLength;
    Buffer->IndexHeader.AllocatedSize = RECORD_SIZE - (ULONG)FIELD_OFFSET(IndexBuffer, IndexHeader);
    Buffer->IndexHeader.Flags = Last ? 0 : 1;

    Usa = (PUSHORT)(Record + Buffer->RecordHeader.UpdateSequenceOffset);
    Usa[0] = 0x1234;
    for (ULONG Sector = 0; Sector < Sectors; Sector++)
    {
        PUSHORT Tail = (PUSHORT)(Record + (Sector + 1) * SECTOR_SIZE - sizeof(USHORT));
        Usa[Sector + 1] = *Tail;
        *Tail = Usa[0];
    }
}

/* The fixed code takes the depth of the node it builds; the unfixed one does not */
template <class D>
static auto
CallCreateNode(D* Dir, PUCHAR Bitmap, ULONG Length, PBTreeKey Key, int) -> decltype(Dir->CreateNode(Bitmap, Length, Key, 0))
{
    return Dir->CreateNode(Bitmap, Length, Key, 0);
}

template <class D>
static NTSTATUS
CallCreateNode(D* Dir, PUCHAR Bitmap, ULONG Length, PBTreeKey Key, long)
{
    return Dir->CreateNode(Bitmap, Length, Key);
}

struct Load
{
    ULONG Nodes;
    NTSTATUS Status;
};

/* Build a chain of Nodes index buffers below the root and load it */
static void*
LoadChain(void* Context)
{
    Load* Request = (Load*)Context;
    Volume* Vol = new Volume();
    Directory* Dir;
    PIndexEntry Entry = (PIndexEntry)RootEntry;
    PBTreeKey Key;
    PUCHAR Bitmap;
    ULONG BitmapLength = (Request->Nodes + 7) / 8;

    Vol->BytesPerSector = SECTOR_SIZE;
    Vol->SectorsPerCluster = RECORD_SIZE / SECTOR_SIZE;
    Vol->ClustersPerIndexRecord = 1;
    Dir = new Directory(Vol);
    Dir->IndexAllocationLength = Request->Nodes * RECORD_SIZE;
    Dir->IndexAllocationData = new UCHAR[Dir->IndexAllocationLength];
    for (ULONG Node = 0; Node < Request->Nodes; Node++)
        BuildNode(Dir->IndexAllocationData + Node * RECORD_SIZE, Node, Node + 1 == Request->Nodes);
    Bitmap = (PUCHAR)malloc(BitmapLength);
    memset(Bitmap, 0xFF, BitmapLength);

    Entry->EntryLength = 0x18;
    Entry->Flags = INDEX_ENTRY_END | INDEX_ENTRY_NODE;
    *(PULONGLONG)(RootEntry + 0x10) = 0;
    Key = Dir->AllocateKey();
    Key->Entry = Entry;
    Key->Flags |= BTREE_KEY_BORROWED_ENTRY;

    Request->Status = CallCreateNode(Dir, Bitmap, BitmapLength, Key, 0);
    return NULL;
}

/* Run the load on a thread whose stack is as small as a kernel stack */
static int
Run(ULONG Nodes, NTSTATUS* Status)
{
    pid_t Child = fork();
    int Result;

    if (Child == 0)
    {
        pthread_attr_t Attributes;
        pthread_t Thread;
        Load Request = { Nodes, 0 };

        pthread_attr_init(&Attributes);
        pthread_attr_setstacksize(&Attributes, 256 * 1024);
        if (pthread_create(&Thread, &Attributes, LoadChain, &Request) || pthread_join(Thread, NULL))
            _exit(2);
        _exit(Request.Status == STATUS_SUCCESS ? 0 : Request.Status == STATUS_FILE_CORRUPT_ERROR ? 3 : 4);
    }
    if (Child < 0 || waitpid(Child, &Result, 0) != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    if (WIFSIGNALED(Result))
        return 0;
    if (WEXITSTATUS(Result) == 2)
    {
        printf("a case could not start its thread\n");
        exit(2);
    }
    *Status = WEXITSTATUS(Result) == 0 ? STATUS_SUCCESS : WEXITSTATUS(Result) == 3 ? STATUS_FILE_CORRUPT_ERROR : -1;
    return 1;
}

static int Failures;

static void
Expect(const char* What, ULONG Nodes, NTSTATUS Expected)
{
    NTSTATUS Status = 0;

    if (!Run(Nodes, &Status))
    {
        printf("FAIL %s: the stack overflows\n", What);
        Failures++;
    }
    else if (Status != Expected)
    {
        printf("FAIL %s: status %08x\n", What, (unsigned)Status);
        Failures++;
    }
}

int
main()
{
    Expect("a chain of 65 index buffers, the deepest at depth 64", 65, STATUS_SUCCESS);
    Expect("a chain of 66 index buffers, the deepest at depth 65", 66, STATUS_FILE_CORRUPT_ERROR);
    Expect("a chain of 4096 index buffers", 4096, STATUS_FILE_CORRUPT_ERROR);
    printf("3 cases, %d failed\n", Failures);
    return Failures != 0;
}
