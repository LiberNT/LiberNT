/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: directories and the other indexes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "ntfsvol.h"

#define NV_TREE_DEPTH         24
#define NV_ROOT_VCN           (~0ULL)
#define NV_ROOT_HEAD          0x10
#define NV_NODE_HEAD          0x10
#define NV_BLOCK_NODE         0x18
#define NV_BLOCK_TABLE        0x28
#define NV_ROOT_KEEP          0x130
#define NV_GROW_LIMIT         16

#define NV_RULE_NAME          1
#define NV_RULE_ULONG         0x10
#define NV_RULE_HASH          0x12
#define NV_RULE_ULONGS        0x13
#define NV_HASH_PADDING       0x00490049

#define NV_ENTRY_LENGTH       0x08
#define NV_ENTRY_KEY_LENGTH   0x0A
#define NV_ENTRY_FLAGS        0x0C
#define NV_ENTRY_KEY          0x10
#define NV_ENTRY_CHILD        0x0001
#define NV_ENTRY_END          0x0002

typedef struct _NV_NODE
{
    struct _NV_NODE* Next;
    ULONGLONG Vcn;
    BOOLEAN Dirty;
    BOOLEAN Inner;
    ULONG Used;
    UCHAR Data[1];
} NV_NODE, *PNV_NODE;

typedef struct _NV_STEP
{
    PNV_NODE Node;
    ULONG Offset;
} NV_STEP, *PNV_STEP;

struct _NV_TREE
{
    PNV_FILE File;
    PCSTR Name;
    PNV_ATTR Root;
    PNV_NODE Nodes;
    PUCHAR Bits;
    ULONG BitBytes;
    ULONG BlockSize;
    ULONG Room;
    ULONG Unit;
    ULONG Rule;
    ULONG NodeLimit;
    ULONGLONG OldClusters;
    BOOLEAN Changed;
    BOOLEAN BitsChanged;
    NTSTATUS Status;
    ULONG Depth;
    NV_STEP Path[NV_TREE_DEPTH];
};

static
ULONG
NvEntryLength(
    _In_ const UCHAR* Entry)
{
    return (ULONG)NvGet(Entry + NV_ENTRY_LENGTH, 2);
}

static
ULONG
NvEntryFlags(
    _In_ const UCHAR* Entry)
{
    return (ULONG)NvGet(Entry + NV_ENTRY_FLAGS, 2);
}

static
ULONGLONG
NvEntryChild(
    _In_ const UCHAR* Entry)
{
    ASSERT((NvEntryFlags(Entry) & NV_ENTRY_CHILD) != 0);
    return NvGet(Entry + NvEntryLength(Entry) - 8, 8);
}

static
VOID
NvSetEntryChild(
    _Inout_ PUCHAR Entry,
    _In_ ULONGLONG Child)
{
    ASSERT((NvEntryFlags(Entry) & NV_ENTRY_CHILD) != 0);
    NvPut(Entry + NvEntryLength(Entry) - 8, 8, Child);
}

static
ULONG
NvPutEnd(
    _Out_ PUCHAR Entry,
    _In_ BOOLEAN Inner,
    _In_ ULONGLONG Child)
{
    ULONG Length = Inner ? NV_ENTRY_KEY + 8 : NV_ENTRY_KEY;

    RtlZeroMemory(Entry, Length);
    NvPut(Entry + NV_ENTRY_LENGTH, 2, Length);
    NvPut(Entry + NV_ENTRY_FLAGS, 2, NV_ENTRY_END | (Inner ? NV_ENTRY_CHILD : 0));
    if (Inner)
        NvSetEntryChild(Entry, Child);
    return Length;
}

static
LONG
NvCompareKeys(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Left,
    _In_ ULONG LeftLength,
    _In_ const UCHAR* Right,
    _In_ ULONG RightLength,
    _In_ BOOLEAN Exact)
{
    const WCHAR* UpCase = Tree->File->Volume->UpCase;
    ULONG LeftUnits, RightUnits, First, Second, Pass, i;

    if (Tree->Rule != NV_RULE_NAME)
    {
        for (i = 0; i + 4 <= LeftLength && i + 4 <= RightLength; i += 4)
        {
            First = (ULONG)NvGet(Left + i, 4);
            Second = (ULONG)NvGet(Right + i, 4);
            if (First != Second)
                return First < Second ? -1 : 1;
        }
        return (LONG)LeftLength - (LONG)RightLength;
    }

    LeftUnits = Left[NV_NAME_LENGTH];
    RightUnits = Right[NV_NAME_LENGTH];
    for (Pass = 0; Pass < (Exact ? 2u : 1u); Pass++)
    {
        for (i = 0; i < LeftUnits && i < RightUnits; i++)
        {
            First = (ULONG)NvGet(Left + NV_NAME_FIXED + i * 2, 2);
            Second = (ULONG)NvGet(Right + NV_NAME_FIXED + i * 2, 2);
            if (Pass == 0)
            {
                First = UpCase[First];
                Second = UpCase[Second];
            }
            if (First != Second)
                return First < Second ? -1 : 1;
        }
        if (LeftUnits != RightUnits)
            return LeftUnits < RightUnits ? -1 : 1;
    }
    return 0;
}

/* Every later walk over the node relies on what is checked here */
static
BOOLEAN
NvCheckNode(
    _In_ PNV_TREE Tree,
    _In_ const NV_NODE* Node)
{
    ULONG Offset, Length, Flags, KeyLength;
    const UCHAR* Entry;

    for (Offset = 0;; Offset += Length)
    {
        if (Offset > Node->Used || Node->Used - Offset < NV_ENTRY_KEY)
            return FALSE;

        Entry = Node->Data + Offset;
        Length = NvEntryLength(Entry);
        Flags = NvEntryFlags(Entry);
        KeyLength = (ULONG)NvGet(Entry + NV_ENTRY_KEY_LENGTH, 2);
        if (Length % 8 != 0 ||
            Length > Node->Used - Offset ||
            Length < NV_ENTRY_KEY + ((Flags & NV_ENTRY_CHILD) ? 8u : 0u) ||
            ((Flags & NV_ENTRY_CHILD) != 0) != Node->Inner)
        {
            return FALSE;
        }
        if ((Flags & NV_ENTRY_END) != 0)
            return Offset + Length == Node->Used;

        if (KeyLength > Length - NV_ENTRY_KEY - (Node->Inner ? 8 : 0) ||
            (Tree->Rule == NV_RULE_NAME &&
             (KeyLength < NV_NAME_FIXED ||
              Entry[NV_ENTRY_KEY + NV_NAME_LENGTH] * 2u > KeyLength - NV_NAME_FIXED)))
        {
            return FALSE;
        }
    }
}

static
PNV_NODE
NvAllocateNode(
    _In_ PNV_TREE Tree,
    _In_ ULONGLONG Vcn)
{
    PNV_NODE Node = NvAllocate(sizeof(*Node) + Tree->NodeLimit);

    if (!Node)
    {
        Tree->Status = STATUS_NO_MEMORY;
        return NULL;
    }
    Node->Vcn = Vcn;
    Node->Next = Tree->Nodes;
    Tree->Nodes = Node;
    return Node;
}

static
PNV_NODE
NvLoadNode(
    _In_ PNV_TREE Tree,
    _In_ ULONGLONG Vcn)
{
    PNV_VOLUME Volume = Tree->File->Volume;
    PNV_ATTR Blocks;
    PUCHAR Block, Head;
    ULONG First, Used;
    PNV_NODE Node;

    for (Node = Tree->Nodes; Node; Node = Node->Next)
    {
        if (Node->Vcn == Vcn)
            return Node;
    }

    Blocks = NvFindAttr(Tree->File, NV_TYPE_BLOCKS, Tree->Name);
    if (!Blocks || Vcn > Blocks->DataSize / Tree->Unit || Vcn * Tree->Unit % Tree->BlockSize != 0)
    {
        Tree->Status = STATUS_FILE_CORRUPT_ERROR;
        return NULL;
    }

    Block = NvAllocate(Tree->BlockSize);
    if (!Block)
    {
        Tree->Status = STATUS_NO_MEMORY;
        return NULL;
    }

    Node = NULL;
    Tree->Status = NvReadAttr(Tree->File, Blocks, Vcn * Tree->Unit, Block, Tree->BlockSize);
    if (!NT_SUCCESS(Tree->Status))
        goto Done;

    Tree->Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NvUnprotect(Volume, Block, Tree->BlockSize, "INDX") || NvGet(Block + 0x10, 8) != Vcn)
        goto Done;

    Head = Block + NV_BLOCK_NODE;
    First = (ULONG)NvGet(Head, 4);
    Used = (ULONG)NvGet(Head + 4, 4);
    if (Used > Tree->BlockSize - NV_BLOCK_NODE || First > Used || First < NV_NODE_HEAD)
        goto Done;

    Node = NvAllocateNode(Tree, Vcn);
    if (!Node)
        goto Done;
    Node->Inner = Head[0x0C] & 1;
    Node->Used = Used - First;
    RtlCopyMemory(Node->Data, Head + First, Node->Used);
    if (NvCheckNode(Tree, Node))
        Tree->Status = STATUS_SUCCESS;
    else
        Node = NULL;

Done:
    NvFree(Block);
    return Node;
}

/* Leaves the whole way down in Path; the last step is the first entry that is not below the key */
static
PUCHAR
NvDescend(
    _In_ PNV_TREE Tree,
    _In_opt_ const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_ BOOLEAN Exact)
{
    ULONGLONG Vcn = NV_ROOT_VCN;
    PNV_NODE Node;
    PUCHAR Entry;
    LONG Order;

    for (Tree->Depth = 0; Tree->Depth < NV_TREE_DEPTH; Tree->Depth++)
    {
        Node = NvLoadNode(Tree, Vcn);
        if (!Node)
            return NULL;

        Tree->Path[Tree->Depth].Node = Node;
        for (Entry = Node->Data;; Entry += NvEntryLength(Entry))
        {
            Tree->Path[Tree->Depth].Offset = (ULONG)(Entry - Node->Data);
            if ((NvEntryFlags(Entry) & NV_ENTRY_END) != 0)
                break;
            if (!Key)
                continue;
            Order = NvCompareKeys(Tree,
                                  Key,
                                  KeyLength,
                                  Entry + NV_ENTRY_KEY,
                                  (ULONG)NvGet(Entry + NV_ENTRY_KEY_LENGTH, 2),
                                  Exact);
            if (Order == 0)
            {
                Tree->Depth++;
                return Entry;
            }
            if (Order < 0)
                break;
        }

        if (!Node->Inner)
        {
            Tree->Depth++;
            return NULL;
        }
        Vcn = NvEntryChild(Entry);
    }

    Tree->Status = STATUS_FILE_CORRUPT_ERROR;
    return NULL;
}

NTSTATUS
NvTreeStatus(
    _In_ PNV_TREE Tree)
{
    return Tree->Status;
}

PUCHAR
NvTreeFind(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_ BOOLEAN Exact)
{
    return NT_SUCCESS(Tree->Status) ? NvDescend(Tree, Key, KeyLength, Exact) : NULL;
}

PUCHAR
NvTreeAtLeast(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength)
{
    PUCHAR Entry = NvTreeFind(Tree, Key, KeyLength, TRUE);
    ULONG Level;

    if (Entry || !NT_SUCCESS(Tree->Status))
        return Entry;

    for (Level = Tree->Depth; Level-- != 0;)
    {
        Entry = Tree->Path[Level].Node->Data + Tree->Path[Level].Offset;
        if ((NvEntryFlags(Entry) & NV_ENTRY_END) == 0)
            return Entry;
    }
    return NULL;
}

static
PUCHAR
NvLastEntryBefore(
    _In_ PNV_NODE Node,
    _In_ ULONG Limit)
{
    PUCHAR Entry, Last = NULL;

    for (Entry = Node->Data; (ULONG)(Entry - Node->Data) < Limit; Entry += NvEntryLength(Entry))
    {
        if ((NvEntryFlags(Entry) & NV_ENTRY_END) != 0)
            break;
        Last = Entry;
    }
    return Last;
}

PUCHAR
NvTreeLast(
    _In_ PNV_TREE Tree)
{
    PUCHAR Entry = NULL;
    ULONG Level;

    if (!NT_SUCCESS(Tree->Status))
        return NULL;
    (VOID)NvDescend(Tree, NULL, 0, TRUE);
    if (!NT_SUCCESS(Tree->Status))
        return NULL;
    for (Level = Tree->Depth; !Entry && Level-- != 0;)
        Entry = NvLastEntryBefore(Tree->Path[Level].Node, MAXULONG);
    return Entry;
}

BOOLEAN
NvTreeIsEmpty(
    _In_ PNV_TREE Tree)
{
    return NvTreeLast(Tree) == NULL && NT_SUCCESS(Tree->Status);
}

static
VOID
NvSplice(
    _In_ PNV_TREE Tree,
    _Inout_ PNV_NODE Node,
    _In_ ULONG Offset,
    _In_ ULONG Remove,
    _In_reads_bytes_opt_(Insert) const UCHAR* Source,
    _In_ ULONG Insert)
{
    ASSERT(Offset + Remove <= Node->Used);
    ASSERT(Node->Used - Remove + Insert <= Tree->NodeLimit);

    RtlMoveMemory(Node->Data + Offset + Insert, Node->Data + Offset + Remove, Node->Used - Offset - Remove);
    if (Insert != 0)
        RtlCopyMemory(Node->Data + Offset, Source, Insert);
    Node->Used = Node->Used - Remove + Insert;
    Node->Dirty = TRUE;
    Tree->Changed = TRUE;
}

/* Copies an entry with a child pointer added, replaced or dropped, whichever the target node needs */
static
PUCHAR
NvCopyEntry(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Entry,
    _In_ BOOLEAN Inner,
    _In_ ULONGLONG Child,
    _Out_ PULONG Length)
{
    ULONG Bare = NvEntryLength(Entry) - ((NvEntryFlags(Entry) & NV_ENTRY_CHILD) ? 8 : 0);
    ULONG Flags = NvEntryFlags(Entry) & ~NV_ENTRY_CHILD;
    PUCHAR Copy;

    *Length = Bare + (Inner ? 8 : 0);
    Copy = NvAllocate(*Length);
    if (!Copy)
    {
        Tree->Status = STATUS_NO_MEMORY;
        return NULL;
    }
    RtlCopyMemory(Copy, Entry, Bare);
    NvPut(Copy + NV_ENTRY_LENGTH, 2, *Length);
    NvPut(Copy + NV_ENTRY_FLAGS, 2, Flags | (Inner ? NV_ENTRY_CHILD : 0));
    if (Inner)
        NvSetEntryChild(Copy, Child);
    return Copy;
}

/* ---- Index blocks ---- */

static
BOOLEAN
NvGrowBlocks(
    _In_ PNV_TREE Tree,
    _In_ ULONG Needed)
{
    PNV_FILE File = Tree->File;
    PNV_VOLUME Volume = File->Volume;
    PNV_ATTR Blocks = NvFindAttr(File, NV_TYPE_BLOCKS, Tree->Name);
    ULONGLONG Bytes, Old, Hint = 0;
    ULONG Extra;
    NTSTATUS Status;

    if (!Blocks)
    {
        Blocks = NvAddAttr(File, NV_TYPE_BLOCKS, Tree->Name, NULL, 0);
        if (!Blocks)
        {
            Tree->Status = STATUS_NO_MEMORY;
            return FALSE;
        }
        NvFree(Blocks->Value);
        Blocks->Value = NULL;
        Blocks->Resident = FALSE;
    }
    if (Blocks->Resident || (Blocks->Flags & (NV_FLAG_COMPRESSED | NV_FLAG_SPARSE | NV_FLAG_ENCRYPTED)) != 0)
    {
        Tree->Status = STATUS_FILE_CORRUPT_ERROR;
        return FALSE;
    }

    Old = Blocks->Runs.Clusters;
    Extra = min(Needed / 4, (ULONG)NV_GROW_LIMIT);
    if (Blocks->Runs.Count != 0)
        Hint = Blocks->Runs.Run[Blocks->Runs.Count - 1].Lcn + Blocks->Runs.Run[Blocks->Runs.Count - 1].Count;

    for (;;)
    {
        Bytes = NV_ALIGN((ULONGLONG)(Needed + Extra) * Tree->BlockSize, (ULONGLONG)Volume->ClusterSize);
        Status = STATUS_SUCCESS;
        if (Bytes >> Volume->ClusterShift > Old)
            Status = NvClaimClusters(Volume, (Bytes >> Volume->ClusterShift) - Old, Hint, &Blocks->Runs);
        if (NT_SUCCESS(Status) || Extra == 0)
            break;
        Extra = 0;
    }
    if (NT_SUCCESS(Status))
    {
        Status = NvZeroRange(Volume,
                             &Blocks->Runs,
                             Old << Volume->ClusterShift,
                             (Blocks->Runs.Clusters - Old) << Volume->ClusterShift);
    }
    if (!NT_SUCCESS(Status))
    {
        Tree->Status = Status;
        return FALSE;
    }
    Blocks->DataSize = (Blocks->Runs.Clusters << Volume->ClusterShift) / Tree->BlockSize * Tree->BlockSize;
    Blocks->ValidSize = Blocks->DataSize;
    return TRUE;
}

static
PNV_NODE
NvNewNode(
    _In_ PNV_TREE Tree,
    _In_ BOOLEAN Inner)
{
    PNV_ATTR Blocks;
    PNV_NODE Node;
    ULONG Index, Bytes;
    PUCHAR Larger;

    for (Index = 0; Index < Tree->BitBytes * 8; Index++)
    {
        if (((Tree->Bits[Index / 8] >> (Index % 8)) & 1) == 0)
            break;
    }

    if (Index == Tree->BitBytes * 8)
    {
        Bytes = Tree->BitBytes + 8;
        Larger = NvAllocate(Bytes);
        if (!Larger)
        {
            Tree->Status = STATUS_NO_MEMORY;
            return NULL;
        }
        if (Tree->BitBytes != 0)
            RtlCopyMemory(Larger, Tree->Bits, Tree->BitBytes);
        NvFree(Tree->Bits);
        Tree->Bits = Larger;
        Tree->BitBytes = Bytes;
    }

    Blocks = NvFindAttr(Tree->File, NV_TYPE_BLOCKS, Tree->Name);
    if ((!Blocks || Blocks->DataSize / Tree->BlockSize <= Index) && !NvGrowBlocks(Tree, Index + 1))
        return NULL;

    Node = NvAllocateNode(Tree, (ULONGLONG)Index * (Tree->BlockSize / Tree->Unit));
    if (!Node)
        return NULL;
    Tree->Bits[Index / 8] |= (UCHAR)(1 << (Index % 8));
    Tree->BitsChanged = TRUE;
    Tree->Changed = TRUE;
    Node->Inner = Inner;
    Node->Dirty = TRUE;
    return Node;
}

static
VOID
NvDropNode(
    _In_ PNV_TREE Tree,
    _In_ PNV_NODE Node)
{
    ULONG Index = (ULONG)(Node->Vcn * Tree->Unit / Tree->BlockSize);
    PNV_NODE* Link = &Tree->Nodes;

    ASSERT(Node->Vcn != NV_ROOT_VCN);

    if (Index < Tree->BitBytes * 8)
        Tree->Bits[Index / 8] &= (UCHAR)~(1 << (Index % 8));
    Tree->BitsChanged = TRUE;
    Tree->Changed = TRUE;

    while (*Link != Node)
    {
        ASSERT(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Node->Next;
    NvFree(Node);
}

/* ---- Changes ---- */

/* A leaf root moves out as soon as it no longer fits next to the other attributes, any root once it is large */
static
BOOLEAN
NvRootFits(
    _In_ PNV_TREE Tree,
    _In_ PNV_NODE Root)
{
    ULONG Old = Tree->Root->ValueLength;
    ULONG New = NV_ROOT_HEAD + NV_NODE_HEAD + Root->Used;
    BOOLEAN Fits;

    if (New <= Old)
        return TRUE;
    if (New > Tree->File->Volume->RecordSize - NV_ROOT_KEEP)
        return FALSE;
    if (Root->Inner)
        return TRUE;

    Tree->Root->ValueLength = New;
    Fits = NvFitsOneRecord(Tree->File, 0);
    Tree->Root->ValueLength = Old;
    return Fits;
}

static
BOOLEAN
NvBalance(
    _In_ PNV_TREE Tree,
    _In_ ULONG Level)
{
    PNV_NODE Node, Lower;
    PUCHAR Entry, Middle, Parent;
    ULONG Length, Size, i;

    for (;; Level--)
    {
        Node = Tree->Path[Level].Node;
        if (Node->Vcn == NV_ROOT_VCN)
        {
            ASSERT(Level == 0);
            if (NvRootFits(Tree, Node))
                return TRUE;
            if (Tree->Depth == NV_TREE_DEPTH)
            {
                Tree->Status = STATUS_DISK_FULL;
                return FALSE;
            }

            Lower = NvNewNode(Tree, Node->Inner);
            if (!Lower)
                return FALSE;
            RtlCopyMemory(Lower->Data, Node->Data, Node->Used);
            Lower->Used = Node->Used;
            Node->Inner = TRUE;
            Node->Used = NvPutEnd(Node->Data, TRUE, Lower->Vcn);
            Node->Dirty = TRUE;
            for (i = Tree->Depth; i > 0; i--)
                Tree->Path[i] = Tree->Path[i - 1];
            Tree->Depth++;
            Tree->Path[0].Offset = 0;
            Tree->Path[1].Node = Lower;
            Level = 2;
            continue;
        }
        if (Node->Used <= Tree->Room)
            return TRUE;

        /* The lower half moves to a new block and the entry between the halves moves up */
        ASSERT(Level != 0);
        Middle = Node->Data;
        for (Entry = Node->Data; (NvEntryFlags(Entry) & NV_ENTRY_END) == 0; Entry += NvEntryLength(Entry))
        {
            Middle = Entry;
            if ((ULONG)(Entry - Node->Data) + NvEntryLength(Entry) > Node->Used / 2)
                break;
        }
        Size = (ULONG)(Middle - Node->Data);

        Lower = NvNewNode(Tree, Node->Inner);
        if (!Lower)
            return FALSE;
        RtlCopyMemory(Lower->Data, Node->Data, Size);
        Lower->Used = Size + NvPutEnd(Lower->Data + Size, Node->Inner, Node->Inner ? NvEntryChild(Middle) : 0);

        Parent = NvCopyEntry(Tree, Middle, TRUE, Lower->Vcn, &Length);
        if (!Parent)
            return FALSE;
        NvSplice(Tree, Node, 0, Size + NvEntryLength(Middle), NULL, 0);
        NvSplice(Tree, Tree->Path[Level - 1].Node, Tree->Path[Level - 1].Offset, 0, Parent, Length);
        NvFree(Parent);

        if (Lower->Used > Tree->Room || Node->Used > Tree->Room)
        {
            Tree->Status = STATUS_FILE_CORRUPT_ERROR;
            return FALSE;
        }
    }
}

static
NTSTATUS
NvInsertEntry(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Entry)
{
    PNV_STEP Leaf;

    if (NvDescend(Tree,
                  Entry + NV_ENTRY_KEY,
                  (ULONG)NvGet(Entry + NV_ENTRY_KEY_LENGTH, 2),
                  TRUE))
    {
        return STATUS_OBJECT_NAME_COLLISION;
    }
    if (!NT_SUCCESS(Tree->Status))
        return Tree->Status;

    ASSERT((NvEntryFlags(Entry) & NV_ENTRY_CHILD) == 0);
    Leaf = &Tree->Path[Tree->Depth - 1];
    ASSERT(!Leaf->Node->Inner);
    NvSplice(Tree, Leaf->Node, Leaf->Offset, 0, Entry, NvEntryLength(Entry));
    (VOID)NvBalance(Tree, Tree->Depth - 1);
    return Tree->Status;
}

NTSTATUS
NvTreeInsert(
    _In_ PNV_TREE Tree,
    _In_ ULONGLONG Head,
    _In_reads_bytes_(KeyLength) const UCHAR* Key,
    _In_ ULONG KeyLength,
    _In_reads_bytes_opt_(DataLength) const UCHAR* Data,
    _In_ ULONG DataLength)
{
    ULONG DataOffset = NV_ENTRY_KEY + (Tree->Rule == NV_RULE_NAME ? KeyLength : NV_ALIGN(KeyLength, 4));
    ULONG Length = NV_ALIGN(DataOffset + DataLength, 8);
    PUCHAR Entry;
    NTSTATUS Status;

    if (!NT_SUCCESS(Tree->Status))
        return Tree->Status;

    Entry = NvAllocate(Length);
    if (!Entry)
        return STATUS_NO_MEMORY;
    if (Tree->Rule == NV_RULE_NAME)
    {
        NvPut(Entry, 8, Head);
    }
    else
    {
        NvPut(Entry, 2, DataOffset);
        NvPut(Entry + 2, 2, DataLength);
        if (DataLength != 0)
            RtlCopyMemory(Entry + DataOffset, Data, DataLength);
        if (Tree->Rule == NV_RULE_HASH && Length - DataOffset - DataLength >= 4)
            NvPut(Entry + DataOffset + DataLength, 4, NV_HASH_PADDING);
    }
    NvPut(Entry + NV_ENTRY_LENGTH, 2, Length);
    NvPut(Entry + NV_ENTRY_KEY_LENGTH, 2, KeyLength);
    RtlCopyMemory(Entry + NV_ENTRY_KEY, Key, KeyLength);
    Status = NvInsertEntry(Tree, Entry);
    NvFree(Entry);
    return Status;
}

/* Takes an empty leaf out of the tree. The key beside it loses its place and is inserted again from the top */
static
NTSTATUS
NvPruneLeaf(
    _In_ PNV_TREE Tree)
{
    ULONG Level = Tree->Depth - 1, Length;
    PNV_NODE Node, Parent;
    PUCHAR Entry, Before, Orphan;
    NTSTATUS Status;

    for (;; Level--)
    {
        Node = Tree->Path[Level].Node;
        if (Node->Vcn == NV_ROOT_VCN)
        {
            Node->Inner = FALSE;
            Node->Used = NvPutEnd(Node->Data, FALSE, 0);
            Node->Dirty = TRUE;
            return STATUS_SUCCESS;
        }

        Parent = Tree->Path[Level - 1].Node;
        Entry = Parent->Data + Tree->Path[Level - 1].Offset;
        ASSERT(NvEntryChild(Entry) == Node->Vcn);
        NvDropNode(Tree, Node);

        if ((NvEntryFlags(Entry) & NV_ENTRY_END) == 0)
            break;

        Before = NvLastEntryBefore(Parent, Tree->Path[Level - 1].Offset);
        if (Before)
        {
            NvSetEntryChild(Entry, NvEntryChild(Before));
            Entry = Before;
            break;
        }
    }

    Orphan = NvCopyEntry(Tree, Entry, FALSE, 0, &Length);
    if (!Orphan)
        return Tree->Status;
    NvSplice(Tree, Parent, (ULONG)(Entry - Parent->Data), NvEntryLength(Entry), NULL, 0);
    Status = NvInsertEntry(Tree, Orphan);
    NvFree(Orphan);
    if (NT_SUCCESS(Tree->Status))
        Tree->Status = Status;
    return Tree->Status;
}

NTSTATUS
NvTreeRemove(
    _In_ PNV_TREE Tree,
    _In_ const UCHAR* Key,
    _In_ ULONG KeyLength)
{
    ULONG Level, Length, NextLength, Steps;
    PUCHAR Entry, Next, Copy, Bare;
    ULONGLONG Child;
    PNV_NODE Node, Leaf;

    Entry = NvTreeFind(Tree, Key, KeyLength, TRUE);
    if (!Entry)
        return NT_SUCCESS(Tree->Status) ? STATUS_NOT_FOUND : Tree->Status;

    Level = Tree->Depth - 1;
    Node = Tree->Path[Level].Node;
    if (!Node->Inner)
    {
        NvSplice(Tree, Node, Tree->Path[Level].Offset, NvEntryLength(Entry), NULL, 0);
        if ((NvEntryFlags(Node->Data) & NV_ENTRY_END) != 0)
            (VOID)NvPruneLeaf(Tree);
        return Tree->Status;
    }

    /* The largest key below the entry takes its place */
    Child = NvEntryChild(Entry);
    for (Steps = Tree->Depth;; Steps++)
    {
        Leaf = Steps < NV_TREE_DEPTH ? NvLoadNode(Tree, Child) : NULL;
        if (!Leaf)
        {
            if (NT_SUCCESS(Tree->Status))
                Tree->Status = STATUS_FILE_CORRUPT_ERROR;
            return Tree->Status;
        }
        Next = NvLastEntryBefore(Leaf, MAXULONG);
        if (!Leaf->Inner)
            break;
        Child = NvEntryChild(Next ? Next + NvEntryLength(Next) : Leaf->Data);
    }

    if (!Next)
    {
        Tree->Status = STATUS_FILE_CORRUPT_ERROR;
        return Tree->Status;
    }

    Bare = NvCopyEntry(Tree, Next, FALSE, 0, &NextLength);
    Copy = NvCopyEntry(Tree, Next, TRUE, NvEntryChild(Entry), &Length);
    if (Bare && Copy)
    {
        NvSplice(Tree, Leaf, (ULONG)(Next - Leaf->Data), NextLength, NULL, 0);
        NvSplice(Tree, Node, (ULONG)(Entry - Node->Data), NvEntryLength(Entry), Copy, Length);

        /* A longer key can overflow the node, so the way back to the leaf is searched again */
        if (NvBalance(Tree, Level) && (NvEntryFlags(Leaf->Data) & NV_ENTRY_END) != 0)
        {
            Entry = NvDescend(Tree, Bare + NV_ENTRY_KEY, (ULONG)NvGet(Bare + NV_ENTRY_KEY_LENGTH, 2), TRUE);
            while (Entry && (NvEntryFlags(Entry) & NV_ENTRY_CHILD) != 0)
            {
                Node = Tree->Depth < NV_TREE_DEPTH ? NvLoadNode(Tree, NvEntryChild(Entry)) : NULL;
                if (!Node)
                    break;
                Next = NvLastEntryBefore(Node, MAXULONG);
                Entry = Next ? Next + NvEntryLength(Next) : Node->Data;
                Tree->Path[Tree->Depth].Node = Node;
                Tree->Path[Tree->Depth++].Offset = (ULONG)(Entry - Node->Data);
            }
            if (NT_SUCCESS(Tree->Status))
            {
                ASSERT(Tree->Path[Tree->Depth - 1].Node == Leaf);
                (VOID)NvPruneLeaf(Tree);
            }
        }
    }
    NvFree(Bare);
    NvFree(Copy);
    return Tree->Status;
}

/* The caller changed the entry it found last, in place */
VOID
NvTreeTouch(
    _In_ PNV_TREE Tree)
{
    ASSERT(Tree->Depth != 0);
    Tree->Path[Tree->Depth - 1].Node->Dirty = TRUE;
    Tree->Changed = TRUE;
}

/* ---- Loading and storing ---- */

static
VOID
NvPutNodeHead(
    _Out_ PUCHAR Head,
    _In_ ULONG First,
    _In_ ULONG Used,
    _In_ ULONG Allocated,
    _In_ BOOLEAN Inner)
{
    NvPut(Head, 4, First);
    NvPut(Head + 4, 4, First + Used);
    NvPut(Head + 8, 4, Allocated);
    NvPut(Head + 0x0C, 4, Inner ? 1 : 0);
}

static
ULONG
NvBlockFirst(
    _In_ PNV_TREE Tree)
{
    return NV_ALIGN(NV_BLOCK_TABLE + (Tree->BlockSize / Tree->File->Volume->Stride + 1) * 2, 8) - NV_BLOCK_NODE;
}

NTSTATUS
NvTreeOpen(
    _In_ PNV_FILE File,
    _In_ PCSTR Name,
    _Out_ PNV_TREE* Result)
{
    PNV_VOLUME Volume = File->Volume;
    PNV_ATTR Root = NvFindAttr(File, NV_TYPE_ROOT, Name);
    PNV_ATTR Bits, Blocks;
    ULONG First, Used, Shift;
    PNV_TREE Tree;
    PNV_NODE Node;
    PUCHAR Head;
    NTSTATUS Status = STATUS_FILE_CORRUPT_ERROR;

    *Result = NULL;
    if (!Root || !Root->Resident || Root->ValueLength < NV_ROOT_HEAD + NV_NODE_HEAD + NV_ENTRY_KEY)
        return STATUS_FILE_CORRUPT_ERROR;

    Tree = NvAllocate(sizeof(*Tree));
    if (!Tree)
        return STATUS_NO_MEMORY;
    Tree->File = File;
    Tree->Name = Name;
    Tree->Root = Root;
    Tree->Rule = (ULONG)NvGet(Root->Value + 4, 4);
    Tree->BlockSize = (ULONG)NvGet(Root->Value + 8, 4);

    if ((Tree->Rule != NV_RULE_NAME && Tree->Rule != NV_RULE_ULONG &&
         Tree->Rule != NV_RULE_HASH && Tree->Rule != NV_RULE_ULONGS) ||
        !NvShiftOf(Tree->BlockSize, &Shift) || Shift < 11 || Shift > 16 ||
        Tree->BlockSize % Volume->Stride != 0)
    {
        goto Failed;
    }
    Tree->Unit = Tree->BlockSize < Volume->ClusterSize ? 512 : Volume->ClusterSize;
    Tree->Room = Tree->BlockSize - NV_BLOCK_NODE - NvBlockFirst(Tree);
    Tree->NodeLimit = 2 * max(Tree->BlockSize, Volume->RecordSize);

    Head = Root->Value + NV_ROOT_HEAD;
    First = (ULONG)NvGet(Head, 4);
    Used = (ULONG)NvGet(Head + 4, 4);
    if (Used > Root->ValueLength - NV_ROOT_HEAD || First > Used || First < NV_NODE_HEAD)
        goto Failed;

    Status = STATUS_NO_MEMORY;
    Node = NvAllocateNode(Tree, NV_ROOT_VCN);
    if (!Node)
        goto Failed;
    Node->Used = Used - First;
    RtlCopyMemory(Node->Data, Head + First, Node->Used);
    Node->Inner = Node->Used >= NV_ENTRY_KEY && (NvEntryFlags(Node->Data) & NV_ENTRY_CHILD) != 0;
    Status = STATUS_FILE_CORRUPT_ERROR;
    if (!NvCheckNode(Tree, Node))
        goto Failed;

    Blocks = NvFindAttr(File, NV_TYPE_BLOCKS, Name);
    Tree->OldClusters = Blocks ? Blocks->Runs.Clusters : 0;
    Bits = NvFindAttr(File, NV_TYPE_BITMAP, Name);
    if ((Blocks != NULL) != (Bits != NULL) || (Bits && Bits->DataSize > 0x10000))
        goto Failed;
    if (Bits)
    {
        Tree->BitBytes = (ULONG)Bits->DataSize;
        Tree->Bits = NvAllocate(Tree->BitBytes);
        Status = Tree->Bits ? NvReadAttr(File, Bits, 0, Tree->Bits, Tree->BitBytes) : STATUS_NO_MEMORY;
        if (!NT_SUCCESS(Status))
            goto Failed;
    }

    Tree->Status = STATUS_SUCCESS;
    *Result = Tree;
    return STATUS_SUCCESS;

Failed:
    NvTreeClose(Tree);
    return Status;
}

/* Without a commit nothing on the disk changed; what the model gained is given back and the file loads anew */
VOID
NvTreeClose(
    _In_opt_ PNV_TREE Tree)
{
    PNV_ATTR Blocks;
    PNV_NODE Node;

    if (!Tree)
        return;

    if (Tree->Changed)
    {
        Blocks = NvFindAttr(Tree->File, NV_TYPE_BLOCKS, Tree->Name);
        if (Blocks)
            NvReleaseRuns(Tree->File->Volume, &Blocks->Runs, Tree->OldClusters);
        NvForgetFile(Tree->File);
    }
    while ((Node = Tree->Nodes) != NULL)
    {
        Tree->Nodes = Node->Next;
        NvFree(Node);
    }
    NvFree(Tree->Bits);
    NvFree(Tree);
}

static
NTSTATUS
NvStoreNode(
    _In_ PNV_TREE Tree,
    _In_ PNV_NODE Node,
    _In_ PNV_ATTR Blocks,
    _Out_ PUCHAR Block)
{
    PNV_VOLUME Volume = Tree->File->Volume;
    ULONG First = NvBlockFirst(Tree);

    ASSERT(Node->Used <= Tree->Room);
    ASSERT(NvCheckNode(Tree, Node));

    RtlZeroMemory(Block, Tree->BlockSize);
    RtlCopyMemory(Block, "INDX", 4);
    NvPut(Block + 4, 2, NV_BLOCK_TABLE);
    NvPut(Block + 6, 2, Tree->BlockSize / Volume->Stride + 1);
    NvPut(Block + 0x10, 8, Node->Vcn);
    NvPutNodeHead(Block + NV_BLOCK_NODE, First, Node->Used, Tree->BlockSize - NV_BLOCK_NODE, Node->Inner);
    RtlCopyMemory(Block + NV_BLOCK_NODE + First, Node->Data, Node->Used);
    NvProtect(Volume, Block, Tree->BlockSize);
    return NvTransfer(Volume, &Blocks->Runs, Node->Vcn * Tree->Unit, Block, Tree->BlockSize, TRUE);
}

NTSTATUS
NvTreeCommit(
    _In_ PNV_TREE Tree)
{
    PNV_FILE File = Tree->File;
    PNV_ATTR Blocks, Bits;
    NV_RUNS Unused = {0};
    PNV_NODE Node, Root = NULL;
    PUCHAR Block = NULL, Value;
    ULONG Length;
    NTSTATUS Status = Tree->Status;

    if (!NT_SUCCESS(Status) || !Tree->Changed)
        return Status;

    Block = NvAllocate(Tree->BlockSize);
    if (!Block)
        return STATUS_NO_MEMORY;

    Blocks = NvFindAttr(File, NV_TYPE_BLOCKS, Tree->Name);
    for (Node = Tree->Nodes; NT_SUCCESS(Status) && Node; Node = Node->Next)
    {
        if (Node->Vcn == NV_ROOT_VCN)
            Root = Node;
        else if (Node->Dirty)
            Status = NvStoreNode(Tree, Node, Blocks, Block);
    }
    NvFree(Block);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Root != NULL);
    ASSERT(NvCheckNode(Tree, Root));
    if (Root->Dirty)
    {
        Length = NV_ROOT_HEAD + NV_NODE_HEAD + Root->Used;
        Value = NvAllocate(Length);
        if (!Value)
            return STATUS_NO_MEMORY;
        RtlCopyMemory(Value, Tree->Root->Value, NV_ROOT_HEAD);
        NvPutNodeHead(Value + NV_ROOT_HEAD, NV_NODE_HEAD, Root->Used, NV_NODE_HEAD + Root->Used, Root->Inner);
        RtlCopyMemory(Value + NV_ROOT_HEAD + NV_NODE_HEAD, Root->Data, Root->Used);
        Status = NvSetValue(File, Tree->Root, Value, Length);
        NvFree(Value);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Bits = NvFindAttr(File, NV_TYPE_BITMAP, Tree->Name);
    if (!Root->Inner && Blocks)
    {
        Unused = Blocks->Runs;
        RtlZeroMemory(&Blocks->Runs, sizeof(Blocks->Runs));
        NvRemoveAttr(File, Blocks);
        if (Bits)
            NvRemoveAttr(File, Bits);
    }
    else if (Tree->BitsChanged)
    {
        if (!Bits)
            Bits = NvAddAttr(File, NV_TYPE_BITMAP, Tree->Name, NULL, 0);
        Status = Bits ? NvSetValue(File, Bits, Tree->Bits, Tree->BitBytes) : STATUS_NO_MEMORY;
    }

    if (NT_SUCCESS(Status))
        Status = NvStoreFile(File);
    if (NT_SUCCESS(Status))
    {
        NvReleaseRuns(File->Volume, &Unused, 0);
        Tree->Changed = FALSE;
    }
    NvClearRuns(&Unused);
    return Status;
}

NTSTATUS
NvTreeCreate(
    _In_ PNV_FILE File,
    _In_ PCSTR Name,
    _In_ ULONG KeyType,
    _In_ ULONG Rule)
{
    PNV_VOLUME Volume = File->Volume;
    UCHAR Value[NV_ROOT_HEAD + NV_NODE_HEAD + NV_ENTRY_KEY] = {0};
    ULONG Unit = Volume->IndexSize < Volume->ClusterSize ? 512 : Volume->ClusterSize;

    NvPut(Value, 4, KeyType);
    NvPut(Value + 4, 4, Rule);
    NvPut(Value + 8, 4, Volume->IndexSize);
    Value[0x0C] = (UCHAR)(Volume->IndexSize / Unit);
    NvPutNodeHead(Value + NV_ROOT_HEAD, NV_NODE_HEAD, NV_ENTRY_KEY, NV_NODE_HEAD + NV_ENTRY_KEY, FALSE);
    (VOID)NvPutEnd(Value + NV_ROOT_HEAD + NV_NODE_HEAD, FALSE, 0);
    return NvAddAttr(File, NV_TYPE_ROOT, Name, Value, sizeof(Value)) ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}
