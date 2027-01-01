/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RTL generic tables backed by AVL trees
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* The sentinel's right link owns the tree. Each allocation consists of the
 * WDK link record followed by the caller's data. Only links move on rotation
 * or deletion, so every surviving element keeps its address. */
static PVOID
RtlpAvlData(PRTL_BALANCED_LINKS Node)
{
    return Node ? Node + 1 : NULL;
}

/* Use the sign of the height difference (right minus left) as a direction. */
static PRTL_BALANCED_LINKS
RtlpAvlChild(PRTL_BALANCED_LINKS Node, LONG Side)
{
    ASSERT(Side == -1 || Side == 1);
    return Side < 0 ? Node->LeftChild : Node->RightChild;
}

static LONG
RtlpAvlSide(PRTL_BALANCED_LINKS Node)
{
    ASSERT(Node->Parent != Node);
    ASSERT(Node->Parent->LeftChild == Node || Node->Parent->RightChild == Node);
    return Node->Parent->LeftChild == Node ? -1 : 1;
}

static VOID
RtlpAvlAttach(PRTL_BALANCED_LINKS Parent, LONG Side, PRTL_BALANCED_LINKS Child)
{
    ASSERT(Side == -1 || Side == 1);
    ASSERT(Parent != Child);
    if (Side < 0)
        Parent->LeftChild = Child;
    else
        Parent->RightChild = Child;
    if (Child)
        Child->Parent = Parent;
}

static PRTL_BALANCED_LINKS
RtlpAvlEdge(PRTL_BALANCED_LINKS Node, LONG Side)
{
    while (Node && RtlpAvlChild(Node, Side))
        Node = RtlpAvlChild(Node, Side);
    return Node;
}

static PRTL_BALANCED_LINKS
RtlpAvlStep(PRTL_BALANCED_LINKS Node, LONG Side)
{
    PRTL_BALANCED_LINKS Branch = RtlpAvlChild(Node, Side);

    if (Branch)
        return RtlpAvlEdge(Branch, -Side);
    while (Node->Parent != Node)
    {
        if (RtlpAvlSide(Node) != Side)
        {
            Node = Node->Parent;
            return Node->Parent == Node ? NULL : Node;
        }
        Node = Node->Parent;
    }
    return NULL;
}

static PRTL_BALANCED_LINKS
RtlpAvlRotate(PRTL_BALANCED_LINKS Root, LONG Side)
{
    PRTL_BALANCED_LINKS Pivot = RtlpAvlChild(Root, Side);

    ASSERT(Pivot != NULL);
    RtlpAvlAttach(Root->Parent, RtlpAvlSide(Root), Pivot);
    RtlpAvlAttach(Root, Side, RtlpAvlChild(Pivot, -Side));
    RtlpAvlAttach(Pivot, -Side, Root);
    return Pivot;
}

static PRTL_BALANCED_LINKS
RtlpAvlRestore(PRTL_BALANCED_LINKS Root, LONG Side)
{
    PRTL_BALANCED_LINKS Outer = RtlpAvlChild(Root, Side);
    PRTL_BALANCED_LINKS Middle;
    signed char Balance;

    ASSERT(Outer != NULL);
    Balance = (signed char)Outer->Balance;
    if (Balance == -Side)
    {
        /* The inner grandchild becomes the new root of both branches. */
        Middle = RtlpAvlRotate(Outer, -Side);
        Balance = (signed char)Middle->Balance;
        Root->Balance = (CHAR)(Balance == Side ? -Side : 0);
        Outer->Balance = (CHAR)(Balance == -Side ? Side : 0);
        Middle->Balance = 0;
    }
    else
    {
        /* An equally tall pair of grandchildren occurs only on deletion.
         * In that case the rotation preserves this subtree's height. */
        Root->Balance = (CHAR)(Balance ? 0 : Side);
        Outer->Balance = (CHAR)(Balance ? 0 : -Side);
    }
    return RtlpAvlRotate(Root, Side);
}

static VOID
RtlpAvlResize(PRTL_AVL_TABLE Table, PRTL_BALANCED_LINKS Root, LONG Side, LONG Change)
{
    ASSERT(Change == 1 || Change == -1);
    while (Root != &Table->BalancedRoot)
    {
        LONG Balance = (signed char)Root->Balance + Side * Change;

        ASSERT(Balance >= -2 && Balance <= 2);
        if (Balance == 2 || Balance == -2)
        {
            Root = RtlpAvlRestore(Root, Balance / 2);
            if (Change > 0 || Root->Balance)
                return;
        }
        else
        {
            Root->Balance = (CHAR)Balance;
            if (Change > 0 ? Balance == 0 : Balance != 0)
                return;
        }
        Side = RtlpAvlSide(Root);
        Root = Root->Parent;
    }

    ASSERT(Change > 0 || Table->DepthOfTree != 0);
    Table->DepthOfTree += Change;
}

VOID
NTAPI
RtlInitializeGenericTableAvl(
    _Out_ PRTL_AVL_TABLE Table,
    _In_ PRTL_AVL_COMPARE_ROUTINE CompareRoutine,
    _In_opt_ PRTL_AVL_ALLOCATE_ROUTINE AllocateRoutine,
    _In_opt_ PRTL_AVL_FREE_ROUTINE FreeRoutine,
    _In_opt_ PVOID TableContext)
{
    RtlZeroMemory(Table, sizeof(*Table));
    Table->TableContext = TableContext;
    Table->AllocateRoutine = AllocateRoutine;
    Table->FreeRoutine = FreeRoutine;
    Table->CompareRoutine = CompareRoutine;
    Table->BalancedRoot.Parent = &Table->BalancedRoot;
}

ULONG
NTAPI
RtlNumberGenericTableElementsAvl(_In_ PRTL_AVL_TABLE Table)
{
    return Table->NumberGenericTableElements;
}

BOOLEAN
NTAPI
RtlIsGenericTableEmptyAvl(_In_ PRTL_AVL_TABLE Table)
{
    ASSERT((Table->BalancedRoot.RightChild == NULL) == (Table->NumberGenericTableElements == 0));
    return Table->NumberGenericTableElements == 0;
}

PVOID
NTAPI
RtlLookupElementGenericTableFullAvl(
    _In_ PRTL_AVL_TABLE Table,
    _In_ PVOID Buffer,
    _Out_ PVOID *NodeOrParent,
    _Out_ TABLE_SEARCH_RESULT *SearchResult)
{
    PRTL_BALANCED_LINKS Node = Table->BalancedRoot.RightChild;

    *SearchResult = TableEmptyTree;
    while (Node)
    {
        RTL_GENERIC_COMPARE_RESULTS Order = Table->CompareRoutine(Table, Buffer, RtlpAvlData(Node));

        *NodeOrParent = Node;
        if (Order == GenericEqual)
        {
            *SearchResult = TableFoundNode;
            return RtlpAvlData(Node);
        }
        *SearchResult = Order == GenericLessThan ? TableInsertAsLeft : TableInsertAsRight;
        Node = Order == GenericLessThan ? Node->LeftChild : Node->RightChild;
    }
    return NULL;
}

PVOID
NTAPI
RtlLookupElementGenericTableAvl(_In_ PRTL_AVL_TABLE Table, _In_ PVOID Buffer)
{
    PVOID Parent;
    TABLE_SEARCH_RESULT Result;

    return RtlLookupElementGenericTableFullAvl(Table, Buffer, &Parent, &Result);
}

PVOID
NTAPI
RtlInsertElementGenericTableFullAvl(
    _In_ PRTL_AVL_TABLE Table,
    _In_reads_bytes_(BufferSize) PVOID Buffer,
    _In_ CLONG BufferSize,
    _Out_opt_ PBOOLEAN NewElement,
    _In_ PVOID NodeOrParent,
    _In_ TABLE_SEARCH_RESULT SearchResult)
{
    PRTL_BALANCED_LINKS Node, Parent;
    LONG Side;

    if (NewElement)
        *NewElement = FALSE;
    if (SearchResult == TableFoundNode)
        return RtlpAvlData(NodeOrParent);

    if (BufferSize < 0 || BufferSize > MAXLONG - (LONG)sizeof(*Node) ||
        Table->NumberGenericTableElements == MAXULONG)
        return NULL;

    Parent = SearchResult == TableEmptyTree ? &Table->BalancedRoot : NodeOrParent;
    Side = SearchResult == TableInsertAsLeft ? -1 : 1;
    ASSERT(Parent != NULL);
    ASSERT(RtlpAvlChild(Parent, Side) == NULL);
    Node = Table->AllocateRoutine(Table, (CLONG)sizeof(*Node) + BufferSize);
    if (!Node)
        return NULL;

    RtlZeroMemory(Node, sizeof(*Node));
    RtlCopyMemory(Node + 1, Buffer, BufferSize);
    RtlpAvlAttach(Parent, Side, Node);
    RtlpAvlResize(Table, Parent, Side, 1);
    ++Table->NumberGenericTableElements;
    Table->OrderedPointer = NULL;
    Table->WhichOrderedElement = 0;
    if (NewElement)
        *NewElement = TRUE;
    return RtlpAvlData(Node);
}

PVOID
NTAPI
RtlInsertElementGenericTableAvl(
    _In_ PRTL_AVL_TABLE Table,
    _In_reads_bytes_(BufferSize) PVOID Buffer,
    _In_ CLONG BufferSize,
    _Out_opt_ PBOOLEAN NewElement)
{
    PVOID Parent = NULL;
    TABLE_SEARCH_RESULT Result;

    RtlLookupElementGenericTableFullAvl(Table, Buffer, &Parent, &Result);
    return RtlInsertElementGenericTableFullAvl(Table, Buffer, BufferSize, NewElement, Parent, Result);
}

BOOLEAN
NTAPI
RtlDeleteElementGenericTableAvl(_In_ PRTL_AVL_TABLE Table, _In_ PVOID Buffer)
{
    PVOID Found;
    TABLE_SEARCH_RESULT Result;
    PRTL_BALANCED_LINKS Node, Parent;
    LONG Side;

    if (!RtlLookupElementGenericTableFullAvl(Table, Buffer, &Found, &Result))
        return FALSE;
    Node = Found;
    if (Table->RestartKey == Node)
        Table->RestartKey = RtlpAvlStep(Node, -1);

    if (Node->LeftChild && Node->RightChild)
    {
        /* Detach the adjacent key on the taller side and move its entire
         * record here. Height changes start where that record used to be. */
        LONG Branch = (signed char)Node->Balance < 0 ? -1 : 1;
        PRTL_BALANCED_LINKS Adjacent = RtlpAvlEdge(RtlpAvlChild(Node, Branch), -Branch);

        Parent = Adjacent->Parent;
        Side = RtlpAvlSide(Adjacent);
        RtlpAvlAttach(Parent, Side, RtlpAvlChild(Adjacent, Branch));
        RtlpAvlAttach(Node->Parent, RtlpAvlSide(Node), Adjacent);
        RtlpAvlAttach(Adjacent, -1, Node->LeftChild);
        RtlpAvlAttach(Adjacent, 1, Node->RightChild);
        Adjacent->Balance = Node->Balance;
        if (Parent == Node)
            Parent = Adjacent;
    }
    else
    {
        Parent = Node->Parent;
        Side = RtlpAvlSide(Node);
        RtlpAvlAttach(Parent, Side, Node->LeftChild ? Node->LeftChild : Node->RightChild);
    }

    RtlpAvlResize(Table, Parent, Side, -1);
    ASSERT(Table->NumberGenericTableElements > 0);
    --Table->NumberGenericTableElements;
    ++Table->DeleteCount;
    Table->OrderedPointer = NULL;
    Table->WhichOrderedElement = 0;
    Table->FreeRoutine(Table, Node);
    return TRUE;
}

PVOID
NTAPI
RtlGetElementGenericTableAvl(_In_ PRTL_AVL_TABLE Table, _In_ ULONG I)
{
    ULONG Index = Table->WhichOrderedElement;
    PRTL_BALANCED_LINKS Node = Table->OrderedPointer;
    ULONG Last, Distance;

    if (I >= Table->NumberGenericTableElements)
        return NULL;

    /* Start at the closest of the cached entry and the two ends. */
    Last = Table->NumberGenericTableElements - 1;
    Distance = Index < I ? I - Index : Index - I;
    if (!Node || min(I, Last - I) < Distance)
    {
        LONG Side = I <= Last - I ? -1 : 1;

        Node = RtlpAvlEdge(Table->BalancedRoot.RightChild, Side);
        Index = Side < 0 ? 0 : Last;
    }

    while (Index != I)
    {
        LONG Side = Index < I ? 1 : -1;

        ASSERT(Node != NULL);
        Node = RtlpAvlStep(Node, Side);
        Index += Side;
    }
    ASSERT(Node != NULL);
    Table->OrderedPointer = Node;
    Table->WhichOrderedElement = I;
    return RtlpAvlData(Node);
}

static PRTL_BALANCED_LINKS
RtlpAvlNext(PRTL_AVL_TABLE Table, PRTL_BALANCED_LINKS Previous)
{
    if (!Previous)
        return RtlpAvlEdge(Table->BalancedRoot.RightChild, -1);
    return RtlpAvlStep(Previous, 1);
}

PVOID
NTAPI
RtlEnumerateGenericTableWithoutSplayingAvl(_In_ PRTL_AVL_TABLE Table, _Inout_ PVOID *RestartKey)
{
    PRTL_BALANCED_LINKS Node = RtlpAvlNext(Table, *RestartKey);

    if (Node)
        *RestartKey = Node;
    return RtlpAvlData(Node);
}

PVOID
NTAPI
RtlEnumerateGenericTableAvl(_In_ PRTL_AVL_TABLE Table, _In_ BOOLEAN Restart)
{
    PRTL_BALANCED_LINKS Node = RtlpAvlNext(Table, Restart ? NULL : Table->RestartKey);

    if (Node || Restart)
        Table->RestartKey = Node;
    return RtlpAvlData(Node);
}

PVOID
NTAPI
RtlLookupFirstMatchingElementGenericTableAvl(
    _In_ PRTL_AVL_TABLE Table,
    _In_ PVOID Buffer,
    _Out_ PVOID *RestartKey)
{
    PRTL_BALANCED_LINKS Node = Table->BalancedRoot.RightChild;
    PRTL_BALANCED_LINKS First = NULL;

    while (Node)
    {
        RTL_GENERIC_COMPARE_RESULTS Order = Table->CompareRoutine(Table, Buffer, RtlpAvlData(Node));

        if (Order == GenericEqual)
            First = Node;
        Node = Order == GenericGreaterThan ? Node->RightChild : Node->LeftChild;
    }
    *RestartKey = First;
    return RtlpAvlData(First);
}

PVOID
NTAPI
RtlEnumerateGenericTableLikeADirectory(
    _In_ PRTL_AVL_TABLE Table,
    _In_opt_ PRTL_AVL_MATCH_FUNCTION MatchFunction,
    _In_opt_ PVOID MatchData,
    _In_ ULONG NextFlag,
    _Inout_ PVOID *RestartKey,
    _Inout_ PULONG DeleteCount,
    _In_ PVOID Buffer)
{
    PRTL_BALANCED_LINKS Node = NULL;

    /* A deletion invalidates the cursor. Seek from the saved key before
     * touching the node it used to identify. */
    if (*RestartKey && *DeleteCount == Table->DeleteCount)
    {
        Node = *RestartKey;
        if (NextFlag)
            Node = RtlpAvlStep(Node, 1);
    }
    else
    {
        PRTL_BALANCED_LINKS Candidate = Table->BalancedRoot.RightChild;

        while (Candidate)
        {
            RTL_GENERIC_COMPARE_RESULTS Order = Table->CompareRoutine(Table, Buffer, RtlpAvlData(Candidate));

            if (Order == GenericGreaterThan || (NextFlag && Order == GenericEqual))
            {
                Candidate = Candidate->RightChild;
            }
            else
            {
                Node = Candidate;
                Candidate = Candidate->LeftChild;
            }
        }
    }

    while (Node)
    {
        PVOID Data = RtlpAvlData(Node);
        NTSTATUS Status = MatchFunction ? MatchFunction(Table, Data, MatchData) : STATUS_SUCCESS;

        if (Status != STATUS_NO_MATCH)
        {
            *RestartKey = Node;
            *DeleteCount = Table->DeleteCount;
            return Status == STATUS_SUCCESS ? Data : NULL;
        }
        Node = RtlpAvlStep(Node, 1);
    }
    return NULL;
}
