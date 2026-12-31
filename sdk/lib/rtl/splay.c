/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Intrusive splay links and ordered traversal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

/* The caller owns the tree and excludes concurrent edits. A root points
 * to itself, so a walk up the tree never needs a separate sentinel. */
PRTL_SPLAY_LINKS
NTAPI
RtlSubtreePredecessor(PRTL_SPLAY_LINKS Node)
{
    ASSERT(Node != NULL);
    Node = Node->LeftChild;
    if (Node)
        while (Node->RightChild)
            Node = Node->RightChild;
    return Node;
}

PRTL_SPLAY_LINKS
NTAPI
RtlSubtreeSuccessor(PRTL_SPLAY_LINKS Node)
{
    ASSERT(Node != NULL);
    Node = Node->RightChild;
    if (Node)
        while (Node->LeftChild)
            Node = Node->LeftChild;
    return Node;
}

PRTL_SPLAY_LINKS
NTAPI
RtlRealPredecessor(PRTL_SPLAY_LINKS Node)
{
    ASSERT(Node != NULL);
    if (Node->LeftChild)
        return RtlSubtreePredecessor(Node);

    while (!RtlIsRoot(Node))
    {
        if (RtlIsRightChild(Node))
            return Node->Parent;
        ASSERT(RtlIsLeftChild(Node));
        Node = Node->Parent;
    }
    return NULL;
}

PRTL_SPLAY_LINKS
NTAPI
RtlRealSuccessor(PRTL_SPLAY_LINKS Node)
{
    ASSERT(Node != NULL);
    if (Node->RightChild)
        return RtlSubtreeSuccessor(Node);

    while (!RtlIsRoot(Node))
    {
        if (RtlIsLeftChild(Node))
            return Node->Parent;
        ASSERT(RtlIsRightChild(Node));
        Node = Node->Parent;
    }
    return NULL;
}

static VOID
RtlpReplaceBranch(PRTL_SPLAY_LINKS Old, PRTL_SPLAY_LINKS New)
{
    PRTL_SPLAY_LINKS Parent = Old->Parent;

    ASSERT(Parent != NULL);
    ASSERT(Old != New);
    if (Parent == Old)
    {
        if (New)
            New->Parent = New;
        return;
    }

    if (Parent->LeftChild == Old)
        Parent->LeftChild = New;
    else
    {
        ASSERT(Parent->RightChild == Old);
        Parent->RightChild = New;
    }
    if (New)
        New->Parent = Parent;
}

/* Raise Node by one level. The inner subtree changes parents, while the
 * two outer subtrees stay attached to their current nodes. */
static VOID
RtlpRotateUp(PRTL_SPLAY_LINKS Node)
{
    PRTL_SPLAY_LINKS Parent = Node->Parent;
    PRTL_SPLAY_LINKS *Inner, *Slot;

    ASSERT(Parent != Node);
    if (Parent->LeftChild == Node)
    {
        Inner = &Node->RightChild;
        Slot = &Parent->LeftChild;
    }
    else
    {
        ASSERT(Parent->RightChild == Node);
        Inner = &Node->LeftChild;
        Slot = &Parent->RightChild;
    }

    RtlpReplaceBranch(Parent, Node);
    *Slot = *Inner;
    if (*Slot)
    {
        ASSERT((*Slot)->Parent == Node);
        (*Slot)->Parent = Parent;
    }
    *Inner = Parent;
    Parent->Parent = Node;
}

PRTL_SPLAY_LINKS
NTAPI
RtlSplay(PRTL_SPLAY_LINKS Node)
{
    PRTL_SPLAY_LINKS Parent;

    ASSERT(Node != NULL);
    while (!RtlIsRoot(Node))
    {
        Parent = Node->Parent;
        if (!RtlIsRoot(Parent))
        {
            /* Rotate the parent first for a straight path, the child
             * twice for a bent path. Each pair removes two levels. */
            RtlpRotateUp(RtlIsLeftChild(Node) == RtlIsLeftChild(Parent) ? Parent : Node);
        }
        RtlpRotateUp(Node);
    }
    return Node;
}

/* Return the parent of the position vacated by the deletion, or the new
 * root if the tree lost its root and no parent remains. */
static PRTL_SPLAY_LINKS
RtlpUnlinkSplayNode(PRTL_SPLAY_LINKS Node, PRTL_SPLAY_LINKS *Root)
{
    PRTL_SPLAY_LINKS Anchor, Replacement, Child;
    BOOLEAN AtRoot;

    ASSERT(Node != NULL);
    AtRoot = RtlIsRoot(Node);
    ASSERT(!AtRoot || !Root || *Root == Node);

    if (Node->LeftChild && Node->RightChild)
    {
        /* Move the predecessor, never its caller-owned payload. */
        Replacement = RtlSubtreePredecessor(Node);
        ASSERT(Replacement != NULL);
        ASSERT(Replacement->RightChild == NULL);
        Anchor = Replacement->Parent;
        Child = Replacement->LeftChild;
        if (Anchor == Node)
        {
            Anchor = Replacement;
        }
        else
        {
            RtlpReplaceBranch(Replacement, Child);
            Replacement->LeftChild = Node->LeftChild;
            Replacement->LeftChild->Parent = Replacement;
        }
        Replacement->RightChild = Node->RightChild;
        Replacement->RightChild->Parent = Replacement;
        RtlpReplaceBranch(Node, Replacement);

        /* The removed links describe the predecessor's former position. */
        Node->Parent = Anchor;
        Node->LeftChild = Child;
        Node->RightChild = NULL;
    }
    else
    {
        Replacement = Node->LeftChild ? Node->LeftChild : Node->RightChild;
        Anchor = AtRoot ? Replacement : Node->Parent;
        RtlpReplaceBranch(Node, Replacement);
    }

    if (AtRoot && Root)
        *Root = Replacement;
    ASSERT(!Replacement || !AtRoot || RtlIsRoot(Replacement));
    return Anchor;
}

PRTL_SPLAY_LINKS
NTAPI
RtlDelete(PRTL_SPLAY_LINKS Node)
{
    PRTL_SPLAY_LINKS Anchor = RtlpUnlinkSplayNode(Node, NULL);

    return Anchor ? RtlSplay(Anchor) : NULL;
}

VOID
NTAPI
RtlDeleteNoSplay(PRTL_SPLAY_LINKS Node, PRTL_SPLAY_LINKS *Root)
{
    ASSERT(Root != NULL);
    RtlpUnlinkSplayNode(Node, Root);
    ASSERT(!*Root || RtlIsRoot(*Root));
}
