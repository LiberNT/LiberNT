/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ANSI and Unicode name prefix tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

extern PUSHORT NlsLeadByteInfo;

/* Node types that Windows 11 stores in the public NodeTypeCode fields. */
#define PFX_TABLE           0x0200
#define PFX_ROOT            0x0201
#define PFX_CHILD           0x0202
#define UNICODE_PFX_TABLE   0x0800
#define UNICODE_PFX_ROOT    0x0801
#define UNICODE_PFX_CHILD   0x0802
#define UNICODE_PFX_VARIANT 0x0803

/*
 * A table is a circular list of splay trees, longest names first. One tree holds the names of one component count.
 * The table and every tree root start with these fields.
 */
typedef struct _RTLP_PREFIX_NODE
{
    CSHORT Type;
    CSHORT Components;
    struct _RTLP_PREFIX_NODE *Next;
} RTLP_PREFIX_NODE, *PRTLP_PREFIX_NODE;

C_ASSERT(FIELD_OFFSET(PREFIX_TABLE, NextPrefixTree) == FIELD_OFFSET(RTLP_PREFIX_NODE, Next));
C_ASSERT(FIELD_OFFSET(PREFIX_TABLE_ENTRY, NextPrefixTree) == FIELD_OFFSET(RTLP_PREFIX_NODE, Next));
C_ASSERT(FIELD_OFFSET(UNICODE_PREFIX_TABLE, NextPrefixTree) == FIELD_OFFSET(RTLP_PREFIX_NODE, Next));
C_ASSERT(FIELD_OFFSET(UNICODE_PREFIX_TABLE_ENTRY, NextPrefixTree) == FIELD_OFFSET(RTLP_PREFIX_NODE, Next));

#define ANSI_ENTRY(Link)    CONTAINING_RECORD(Link, PREFIX_TABLE_ENTRY, Links)
#define UNICODE_ENTRY(Link) CONTAINING_RECORD(Link, UNICODE_PREFIX_TABLE_ENTRY, Links)

static PRTLP_PREFIX_NODE
RtlpPreviousTree(PRTLP_PREFIX_NODE Node)
{
    PRTLP_PREFIX_NODE Previous = Node;

    while (Previous->Next != Node)
        Previous = Previous->Next;

    return Previous;
}

/* The last list element whose names are longer than Components, or the table itself. */
static PRTLP_PREFIX_NODE
RtlpFindTree(PRTLP_PREFIX_NODE Table, CSHORT Components)
{
    PRTLP_PREFIX_NODE Previous = Table;

    while (Previous->Next != Table && Previous->Next->Components > Components)
        Previous = Previous->Next;

    return Previous;
}

static VOID
RtlpReplaceTreeRoot(PRTLP_PREFIX_NODE Old, PRTLP_PREFIX_NODE New, CSHORT RootType, CSHORT OldType)
{
    if (Old == New)
        return;

    ASSERT(Old->Type == RootType);
    ASSERT(Old->Components == New->Components);
    RtlpPreviousTree(Old)->Next = New;
    New->Next = Old->Next;
    New->Type = RootType;
    Old->Next = NULL;
    Old->Type = OldType;
}

static VOID
RtlpInsertTree(PRTLP_PREFIX_NODE Previous, PRTLP_PREFIX_NODE Root)
{
    Root->Next = Previous->Next;
    Previous->Next = Root;
}

static VOID
RtlpRemoveTree(PRTLP_PREFIX_NODE Root)
{
    RtlpPreviousTree(Root)->Next = Root->Next;
    Root->Next = NULL;
}

static PRTL_SPLAY_LINKS
RtlpTreeTop(PRTL_SPLAY_LINKS Links)
{
    while (!RtlIsRoot(Links))
        Links = RtlParent(Links);

    return Links;
}

/*
 * A separator sorts before every other character, so in a tree a name directly follows the entry that covers it.
 * An entry covers the names below it, but one that ends in a separator covers only itself, except for the root.
 * Such an entry sorts after the names below it, which leaves them next to the same entry without the separator.
 */
static LONG
RtlpOrderCharacters(ULONG First, ULONG Second)
{
    First = First == '\\' ? 0 : First + 1;
    Second = Second == '\\' ? 0 : Second + 1;
    return First < Second ? -1 : First > Second;
}

static USHORT
RtlpAnsiCharacterLength(PSTRING Name, USHORT Offset)
{
    return NLS_MB_CODE_PAGE_TAG && NlsLeadByteInfo[(UCHAR)Name->Buffer[Offset]] && Offset + 1 < Name->Length ? 2 : 1;
}

/* A separator at the end of a name does not start another component. */
static CSHORT
RtlpCountAnsiComponents(PSTRING Name, PBOOLEAN EndsInSeparator)
{
    USHORT Offset, Length;
    CSHORT Count = 1;

    *EndsInSeparator = FALSE;
    for (Offset = 0; Offset < Name->Length; Offset += Length)
    {
        Length = RtlpAnsiCharacterLength(Name, Offset);
        if (Length != 1 || Name->Buffer[Offset] != '\\')
            continue;

        if (Offset + 1 == Name->Length)
            *EndsInSeparator = TRUE;
        else
            ++Count;
    }

    return Count;
}

static LONG
RtlpOrderAnsiNames(PSTRING Entry, PSTRING Name, PBOOLEAN Covers)
{
    USHORT Index, Common = min(Entry->Length, Name->Length);
    BOOLEAN EndsInSeparator;

    *Covers = FALSE;
    for (Index = 0; Index < Common; ++Index)
    {
        if (Entry->Buffer[Index] != Name->Buffer[Index])
            return RtlpOrderCharacters((UCHAR)Entry->Buffer[Index], (UCHAR)Name->Buffer[Index]);
    }

    if (Entry->Length > Name->Length)
        return 1;

    if (Entry->Length == Name->Length)
    {
        *Covers = TRUE;
        return 0;
    }

    if (Entry->Length > 1)
    {
        RtlpCountAnsiComponents(Entry, &EndsInSeparator);
        if (EndsInSeparator)
            return 1;
    }

    *Covers = Entry->Length && (Name->Buffer[Entry->Length] == '\\' || (Entry->Length == 1 && Entry->Buffer[0] == '\\'));
    return -1;
}

VOID
NTAPI
PfxInitialize(PPREFIX_TABLE Table)
{
    PAGED_CODE_RTL();

    Table->NodeTypeCode = PFX_TABLE;
    Table->NameLength = 0;
    Table->NextPrefixTree = (PPREFIX_TABLE_ENTRY)Table;
}

BOOLEAN
NTAPI
PfxInsertPrefix(PPREFIX_TABLE Table, PSTRING Prefix, PPREFIX_TABLE_ENTRY Entry)
{
    PRTLP_PREFIX_NODE Previous;
    PPREFIX_TABLE_ENTRY Root, Current;
    PRTL_SPLAY_LINKS Child;
    BOOLEAN Ignored;
    LONG Order;

    PAGED_CODE_RTL();
    ASSERT(Table->NodeTypeCode == PFX_TABLE);

    Entry->NameLength = RtlpCountAnsiComponents(Prefix, &Ignored);
    Entry->Prefix = Prefix;
    Entry->NextPrefixTree = NULL;
    RtlInitializeSplayLinks(&Entry->Links);

    Previous = RtlpFindTree((PRTLP_PREFIX_NODE)Table, Entry->NameLength);
    Root = (PPREFIX_TABLE_ENTRY)Previous->Next;
    if (Root == (PPREFIX_TABLE_ENTRY)Table || Root->NameLength != Entry->NameLength)
    {
        Entry->NodeTypeCode = PFX_ROOT;
        RtlpInsertTree(Previous, (PRTLP_PREFIX_NODE)Entry);
        return TRUE;
    }

    ASSERT(Root->NodeTypeCode == PFX_ROOT);
    for (Current = Root;; Current = ANSI_ENTRY(Child))
    {
        Order = RtlpOrderAnsiNames(Current->Prefix, Prefix, &Ignored);
        if (!Order)
            return FALSE;

        Child = Order > 0 ? RtlLeftChild(&Current->Links) : RtlRightChild(&Current->Links);
        if (!Child)
            break;
    }

    Entry->NodeTypeCode = PFX_CHILD;
    if (Order > 0)
    {
        RtlInsertAsLeftChild(&Current->Links, &Entry->Links);
    }
    else
    {
        RtlInsertAsRightChild(&Current->Links, &Entry->Links);
    }

    RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)ANSI_ENTRY(RtlSplay(&Current->Links)), PFX_ROOT, PFX_CHILD);
    return TRUE;
}

VOID
NTAPI
PfxRemovePrefix(PPREFIX_TABLE Table, PPREFIX_TABLE_ENTRY Entry)
{
    PPREFIX_TABLE_ENTRY Root;
    PRTL_SPLAY_LINKS Top;

    PAGED_CODE_RTL();
    ASSERT(Table->NodeTypeCode == PFX_TABLE);
    ASSERT(Entry->NodeTypeCode == PFX_ROOT || Entry->NodeTypeCode == PFX_CHILD);
    UNREFERENCED_PARAMETER(Table);

    Root = ANSI_ENTRY(RtlpTreeTop(&Entry->Links));
    Top = RtlDelete(&Entry->Links);
    if (Top)
        RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)ANSI_ENTRY(Top), PFX_ROOT, PFX_CHILD);
    else
        RtlpRemoveTree((PRTLP_PREFIX_NODE)Root);
}

PPREFIX_TABLE_ENTRY
NTAPI
PfxFindPrefix(PPREFIX_TABLE Table, PSTRING FullName)
{
    PPREFIX_TABLE_ENTRY Root, Current;
    PRTL_SPLAY_LINKS Links;
    BOOLEAN Covers;
    LONG Order;

    PAGED_CODE_RTL();
    ASSERT(Table->NodeTypeCode == PFX_TABLE);

    Root = (PPREFIX_TABLE_ENTRY)RtlpFindTree((PRTLP_PREFIX_NODE)Table, RtlpCountAnsiComponents(FullName, &Covers))->Next;
    for (; Root != (PPREFIX_TABLE_ENTRY)Table; Root = Root->NextPrefixTree)
    {
        ASSERT(Root->NodeTypeCode == PFX_ROOT);
        for (Links = &Root->Links; Links; Links = Order > 0 ? RtlLeftChild(Links) : RtlRightChild(Links))
        {
            Current = ANSI_ENTRY(Links);
            Order = RtlpOrderAnsiNames(Current->Prefix, FullName, &Covers);
            if (Covers)
            {
                RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)ANSI_ENTRY(RtlSplay(Links)), PFX_ROOT, PFX_CHILD);
                ASSERT(Current->NodeTypeCode == PFX_ROOT);
                return Current;
            }
        }
    }

    return NULL;
}

static CSHORT
RtlpCountUnicodeComponents(PUNICODE_STRING Name)
{
    USHORT Index, Characters = Name->Length / sizeof(WCHAR);
    CSHORT Count = 1;

    for (Index = 0; Index + 1 < Characters; ++Index)
    {
        if (Name->Buffer[Index] == L'\\')
            ++Count;
    }

    return Count;
}

/* Characters from FoldFrom on are compared without case. */
static LONG
RtlpOrderUnicodeNames(PUNICODE_STRING Entry, PUNICODE_STRING Name, ULONG FoldFrom, PBOOLEAN Covers)
{
    ULONG EntryLength = Entry->Length / sizeof(WCHAR), NameLength = Name->Length / sizeof(WCHAR);
    ULONG Index, Common = min(EntryLength, NameLength);
    WCHAR First, Second;

    *Covers = FALSE;
    for (Index = 0; Index < Common; ++Index)
    {
        First = Entry->Buffer[Index];
        Second = Name->Buffer[Index];
        if (First != Second && Index >= FoldFrom)
        {
            First = RtlpUpcaseUnicodeChar(First);
            Second = RtlpUpcaseUnicodeChar(Second);
        }

        if (First != Second)
            return RtlpOrderCharacters(First, Second);
    }

    if (EntryLength > NameLength)
        return 1;

    if (EntryLength == NameLength)
    {
        *Covers = TRUE;
        return 0;
    }

    if (EntryLength > 1 && Entry->Buffer[EntryLength - 1] == L'\\')
        return 1;

    *Covers = EntryLength && (Name->Buffer[EntryLength] == L'\\' || (EntryLength == 1 && Entry->Buffer[0] == L'\\'));
    return -1;
}

static PUNICODE_PREFIX_TABLE_ENTRY
RtlpPreviousVariant(PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    PUNICODE_PREFIX_TABLE_ENTRY Previous = Entry;

    while (Previous->CaseMatch != Entry)
        Previous = Previous->CaseMatch;

    return Previous;
}

VOID
NTAPI
RtlInitializeUnicodePrefix(PUNICODE_PREFIX_TABLE Table)
{
    Table->NodeTypeCode = UNICODE_PFX_TABLE;
    Table->NameLength = 0;
    Table->NextPrefixTree = (PUNICODE_PREFIX_TABLE_ENTRY)Table;
    Table->LastNextEntry = NULL;
}

BOOLEAN
NTAPI
RtlInsertUnicodePrefix(PUNICODE_PREFIX_TABLE Table, PUNICODE_STRING Prefix, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    PUNICODE_PREFIX_TABLE_ENTRY Root, Current, Variant;
    PRTLP_PREFIX_NODE Previous;
    PRTL_SPLAY_LINKS Child;
    BOOLEAN Ignored;
    LONG Order;

    ASSERT(Table->NodeTypeCode == UNICODE_PFX_TABLE);
    ASSERT(!(Prefix->Length & 1));

    Entry->NameLength = RtlpCountUnicodeComponents(Prefix);
    Entry->Prefix = Prefix;
    Entry->NextPrefixTree = NULL;
    Entry->CaseMatch = Entry;
    RtlInitializeSplayLinks(&Entry->Links);

    Previous = RtlpFindTree((PRTLP_PREFIX_NODE)Table, Entry->NameLength);
    Root = (PUNICODE_PREFIX_TABLE_ENTRY)Previous->Next;
    if (Root == (PUNICODE_PREFIX_TABLE_ENTRY)Table || Root->NameLength != Entry->NameLength)
    {
        Entry->NodeTypeCode = UNICODE_PFX_ROOT;
        RtlpInsertTree(Previous, (PRTLP_PREFIX_NODE)Entry);
        return TRUE;
    }

    ASSERT(Root->NodeTypeCode == UNICODE_PFX_ROOT);
    for (Current = Root;; Current = UNICODE_ENTRY(Child))
    {
        Order = RtlpOrderUnicodeNames(Current->Prefix, Prefix, 0, &Ignored);
        if (!Order)
            break;

        Child = Order > 0 ? RtlLeftChild(&Current->Links) : RtlRightChild(&Current->Links);
        if (!Child)
            break;
    }

    if (Order)
    {
        Entry->NodeTypeCode = UNICODE_PFX_CHILD;
        if (Order > 0)
        {
            RtlInsertAsLeftChild(&Current->Links, &Entry->Links);
        }
        else
        {
            RtlInsertAsRightChild(&Current->Links, &Entry->Links);
        }

        RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)UNICODE_ENTRY(RtlSplay(&Current->Links)), UNICODE_PFX_ROOT, UNICODE_PFX_CHILD);
        return TRUE;
    }

    Variant = Current;
    do
    {
        if (!RtlpOrderUnicodeNames(Variant->Prefix, Prefix, MAXULONG, &Ignored))
            return FALSE;

        Variant = Variant->CaseMatch;
    } while (Variant != Current);

    Entry->NodeTypeCode = UNICODE_PFX_VARIANT;
    Entry->CaseMatch = Current->CaseMatch;
    Current->CaseMatch = Entry;
    return TRUE;
}

VOID
NTAPI
RtlRemoveUnicodePrefix(PUNICODE_PREFIX_TABLE Table, PUNICODE_PREFIX_TABLE_ENTRY Entry)
{
    PUNICODE_PREFIX_TABLE_ENTRY Root, Heir;
    PRTL_SPLAY_LINKS Top;

    ASSERT(Table->NodeTypeCode == UNICODE_PFX_TABLE);
    ASSERT(Entry->NodeTypeCode >= UNICODE_PFX_ROOT && Entry->NodeTypeCode <= UNICODE_PFX_VARIANT);

    Table->LastNextEntry = NULL;

    Heir = RtlpPreviousVariant(Entry);
    Heir->CaseMatch = Entry->CaseMatch;
    Entry->CaseMatch = Entry;
    if (Entry->NodeTypeCode == UNICODE_PFX_VARIANT)
        return;

    if (Heir != Entry)
    {
        ASSERT(Heir->NodeTypeCode == UNICODE_PFX_VARIANT);
        ASSERT(Heir->NameLength == Entry->NameLength);
        Heir->Links = Entry->Links;
        if (RtlLeftChild(&Heir->Links))
            RtlParent(RtlLeftChild(&Heir->Links)) = &Heir->Links;
        if (RtlRightChild(&Heir->Links))
            RtlParent(RtlRightChild(&Heir->Links)) = &Heir->Links;

        if (Entry->NodeTypeCode == UNICODE_PFX_ROOT)
        {
            RtlParent(&Heir->Links) = &Heir->Links;
            RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Entry, (PRTLP_PREFIX_NODE)Heir, UNICODE_PFX_ROOT, UNICODE_PFX_CHILD);
            return;
        }

        Heir->NodeTypeCode = UNICODE_PFX_CHILD;
        if (RtlIsLeftChild(&Entry->Links))
            RtlLeftChild(RtlParent(&Entry->Links)) = &Heir->Links;
        else
            RtlRightChild(RtlParent(&Entry->Links)) = &Heir->Links;

        return;
    }

    Root = UNICODE_ENTRY(RtlpTreeTop(&Entry->Links));
    Top = RtlDelete(&Entry->Links);
    if (Top)
        RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)UNICODE_ENTRY(Top), UNICODE_PFX_ROOT, UNICODE_PFX_CHILD);
    else
        RtlpRemoveTree((PRTLP_PREFIX_NODE)Root);
}

/* Only a lookup without case rearranges the tree, so callers may share the table for the other lookups. */
PUNICODE_PREFIX_TABLE_ENTRY
NTAPI
RtlFindUnicodePrefix(PUNICODE_PREFIX_TABLE Table, PUNICODE_STRING FullName, ULONG CaseInsensitiveIndex)
{
    PUNICODE_PREFIX_TABLE_ENTRY Root, Current, Variant;
    PRTL_SPLAY_LINKS Links;
    BOOLEAN Covers;
    LONG Order;

    ASSERT(Table->NodeTypeCode == UNICODE_PFX_TABLE);
    ASSERT(!(FullName->Length & 1));

    Root = (PUNICODE_PREFIX_TABLE_ENTRY)RtlpFindTree((PRTLP_PREFIX_NODE)Table, RtlpCountUnicodeComponents(FullName))->Next;
    for (; Root != (PUNICODE_PREFIX_TABLE_ENTRY)Table; Root = Root->NextPrefixTree)
    {
        ASSERT(Root->NodeTypeCode == UNICODE_PFX_ROOT);
        for (Links = &Root->Links; Links; Links = Order > 0 ? RtlLeftChild(Links) : RtlRightChild(Links))
        {
            Current = UNICODE_ENTRY(Links);
            Order = RtlpOrderUnicodeNames(Current->Prefix, FullName, 0, &Covers);
            if (!Covers)
                continue;

            if (!CaseInsensitiveIndex)
            {
                RtlpReplaceTreeRoot((PRTLP_PREFIX_NODE)Root, (PRTLP_PREFIX_NODE)UNICODE_ENTRY(RtlSplay(Links)), UNICODE_PFX_ROOT, UNICODE_PFX_CHILD);
                ASSERT(Current->NodeTypeCode == UNICODE_PFX_ROOT);
                return Current;
            }

            Variant = Current;
            do
            {
                RtlpOrderUnicodeNames(Variant->Prefix, FullName, CaseInsensitiveIndex, &Covers);
                if (Covers)
                    return Variant;

                Variant = Variant->CaseMatch;
            } while (Variant != Current);

            break;
        }
    }

    return NULL;
}

PUNICODE_PREFIX_TABLE_ENTRY
NTAPI
RtlNextUnicodePrefix(PUNICODE_PREFIX_TABLE Table, BOOLEAN Restart)
{
    PUNICODE_PREFIX_TABLE_ENTRY Last = Restart ? NULL : Table->LastNextEntry;
    PRTLP_PREFIX_NODE Root;
    PRTL_SPLAY_LINKS Links;

    ASSERT(Table->NodeTypeCode == UNICODE_PFX_TABLE);

    if (Last)
    {
        if (Last->CaseMatch->NodeTypeCode == UNICODE_PFX_VARIANT)
            return Table->LastNextEntry = Last->CaseMatch;

        /* The end of a ring leads back to the entry that is in the tree. */
        Last = Last->CaseMatch;
        Links = RtlRealSuccessor(&Last->Links);
        if (Links)
            return Table->LastNextEntry = UNICODE_ENTRY(Links);

        Root = (PRTLP_PREFIX_NODE)UNICODE_ENTRY(RtlpTreeTop(&Last->Links));
        ASSERT(Root->Type == UNICODE_PFX_ROOT);
    }
    else
    {
        Root = (PRTLP_PREFIX_NODE)Table;
    }

    Root = Root->Next;
    if (Root == (PRTLP_PREFIX_NODE)Table)
        return NULL;

    Links = &((PUNICODE_PREFIX_TABLE_ENTRY)Root)->Links;
    while (RtlLeftChild(Links))
        Links = RtlLeftChild(Links);

    return Table->LastNextEntry = UNICODE_ENTRY(Links);
}
