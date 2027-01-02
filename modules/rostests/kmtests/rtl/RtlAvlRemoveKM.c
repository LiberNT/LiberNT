/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the shape of an AVL tree after a removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

typedef struct _TEST_AVL_TREE
{
    PRTL_BALANCED_NODE Root;
} TEST_AVL_TREE;

NTSYSAPI VOID NTAPI RtlAvlInsertNodeEx(PVOID Tree, PRTL_BALANCED_NODE Parent, BOOLEAN Right, PRTL_BALANCED_NODE Node);
NTSYSAPI VOID NTAPI RtlAvlRemoveNode(PVOID Tree, PRTL_BALANCED_NODE Node);

static RTL_BALANCED_NODE Nodes[8];

static VOID Build(TEST_AVL_TREE *Tree, const UCHAR *Keys, ULONG Count)
{
    PRTL_BALANCED_NODE Parent, Next;
    BOOLEAN Right;
    ULONG i;

    Tree->Root = NULL;
    for (i = 0; i < Count; i++)
    {
        Right = FALSE;
        for (Parent = NULL, Next = Tree->Root; Next != NULL; Next = Next->Children[Right])
        {
            Parent = Next;
            Right = &Nodes[Keys[i]] > Parent;
        }
        RtlAvlInsertNodeEx(Tree, Parent, Right, &Nodes[Keys[i]]);
    }
}

#define ok_node(Node, L, R, Up, Balance) do \
{ \
    ok_eq_pointer((Node)->Left, L); \
    ok_eq_pointer((Node)->Right, R); \
    ok_eq_pointer((PVOID)((Node)->ParentValue & ~(ULONG_PTR)3), Up); \
    ok_eq_ulong((ULONG)((Node)->ParentValue & 3), Balance); \
} while (0)

START_TEST(RtlAvlRemoveKM)
{
    static const UCHAR LeftHeavy[] = { 4, 2, 5, 1, 3 };
    static const UCHAR LeftChild[] = { 4, 2, 5, 1 };
    static const UCHAR Even[] = { 4, 2, 6, 1, 3, 5, 7 };
    static const UCHAR RightHeavy[] = { 2, 1, 5, 4 };
    TEST_AVL_TREE Tree;

    Build(&Tree, LeftHeavy, sizeof(LeftHeavy));
    RtlAvlRemoveNode(&Tree, &Nodes[4]);
    ok_eq_pointer(Tree.Root, &Nodes[3]);
    ok_node(&Nodes[3], &Nodes[2], &Nodes[5], NULL, 3UL);
    ok_node(&Nodes[2], &Nodes[1], NULL, &Nodes[3], 3UL);

    Build(&Tree, LeftChild, sizeof(LeftChild));
    RtlAvlRemoveNode(&Tree, &Nodes[4]);
    ok_eq_pointer(Tree.Root, &Nodes[2]);
    ok_node(&Nodes[2], &Nodes[1], &Nodes[5], NULL, 0UL);

    Build(&Tree, Even, sizeof(Even));
    RtlAvlRemoveNode(&Tree, &Nodes[4]);
    ok_eq_pointer(Tree.Root, &Nodes[5]);
    ok_node(&Nodes[5], &Nodes[2], &Nodes[6], NULL, 0UL);
    ok_node(&Nodes[6], NULL, &Nodes[7], &Nodes[5], 1UL);

    Build(&Tree, RightHeavy, sizeof(RightHeavy));
    RtlAvlRemoveNode(&Tree, &Nodes[2]);
    ok_eq_pointer(Tree.Root, &Nodes[4]);
    ok_node(&Nodes[4], &Nodes[1], &Nodes[5], NULL, 0UL);
}
