/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Splay rotations, traversal and root selection on removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static PRTL_SPLAY_LINKS
BuildTree(PRTL_SPLAY_LINKS Nodes)
{
    ULONG Index;

    for (Index = 0; Index < 7; ++Index)
        RtlInitializeSplayLinks(&Nodes[Index]);

    RtlInsertAsLeftChild(&Nodes[3], &Nodes[1]);
    RtlInsertAsRightChild(&Nodes[3], &Nodes[5]);
    RtlInsertAsLeftChild(&Nodes[1], &Nodes[0]);
    RtlInsertAsRightChild(&Nodes[1], &Nodes[2]);
    RtlInsertAsLeftChild(&Nodes[5], &Nodes[4]);
    RtlInsertAsRightChild(&Nodes[5], &Nodes[6]);
    return &Nodes[3];
}

static void
CheckOrder(PRTL_SPLAY_LINKS Nodes, PRTL_SPLAY_LINKS Root, PRTL_SPLAY_LINKS Removed)
{
    PRTL_SPLAY_LINKS Node, Previous = NULL;
    ULONG Index;

    ok_eq_pointer(Root->Parent, Root);
    for (Index = 0; Index < 7; ++Index)
    {
        Node = &Nodes[Index];
        if (Node == Removed)
            continue;
        if (Node->LeftChild)
        {
            ok(Node->LeftChild < Node, "Wrong left child of %lu\n", Index);
            ok_eq_pointer(Node->LeftChild->Parent, Node);
        }
        if (Node->RightChild)
        {
            ok(Node->RightChild > Node, "Wrong right child of %lu\n", Index);
            ok_eq_pointer(Node->RightChild->Parent, Node);
        }
        ok_eq_pointer(RtlRealPredecessor(Node), Previous);
        if (Previous)
            ok_eq_pointer(RtlRealSuccessor(Previous), Node);
        Previous = Node;
    }
    ok_eq_pointer(RtlRealSuccessor(Previous), NULL);
}

START_TEST(RtlSplayLinks)
{
    static const UCHAR AfterDelete[] = { 1, 0, 1, 1, 5, 4, 5 };
    RTL_SPLAY_LINKS Nodes[7];
    PRTL_SPLAY_LINKS Node, Root;
    ULONG Index;

    Root = BuildTree(Nodes);
    ok_eq_pointer(RtlSubtreePredecessor(Root), &Nodes[2]);
    ok_eq_pointer(RtlSubtreeSuccessor(Root), &Nodes[4]);
    ok_eq_pointer(RtlSubtreePredecessor(&Nodes[2]), NULL);
    ok_eq_pointer(RtlSubtreeSuccessor(&Nodes[4]), NULL);

    for (Index = 0; Index < ARRAYSIZE(Nodes); ++Index)
    {
        Node = &Nodes[Index];
        BuildTree(Nodes);
        Root = RtlSplay(Node);
        ok_eq_pointer(Root, Node);
        CheckOrder(Nodes, Root, NULL);

        BuildTree(Nodes);
        Root = RtlDelete(Node);
        ok_eq_pointer(Root, &Nodes[AfterDelete[Index]]);
        CheckOrder(Nodes, Root, Node);

        Root = BuildTree(Nodes);
        RtlDeleteNoSplay(Node, &Root);
        ok_eq_pointer(Root, &Nodes[Index == 3 ? 2 : 3]);
        CheckOrder(Nodes, Root, Node);
    }

    /* A predecessor with a left child leaves that child in its old place. */
    Root = BuildTree(Nodes);
    RtlDeleteNoSplay(&Nodes[2], &Root);
    RtlDeleteNoSplay(&Nodes[3], &Root);
    ok_eq_pointer(Root, &Nodes[1]);
    ok_eq_pointer(Root->LeftChild, &Nodes[0]);
    ok_eq_pointer(Root->RightChild, &Nodes[5]);
    ok_eq_pointer(Root->Parent, Root);

    RtlInitializeSplayLinks(&Nodes[0]);
    Root = &Nodes[0];
    RtlDeleteNoSplay(Root, &Root);
    ok_eq_pointer(Root, NULL);
    RtlInitializeSplayLinks(&Nodes[0]);
    ok_eq_pointer(RtlDelete(&Nodes[0]), NULL);
}
