/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the check boxes of the security page mean for an access control list
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windef.h>
#include <winbase.h>
#include "acledit.h"

/* whom an entry is for */
#define FOR_OBJECT      0x1
#define FOR_CONTAINERS  0x2
#define FOR_FILES       0x4
#define FOR_NO_FURTHER  0x8
#define FOR_SCOPE       (FOR_OBJECT | FOR_CONTAINERS | FOR_FILES)

typedef struct _GRANT
{
    ACCESS_MASK Mask;
    BYTE For;
} GRANT, *PGRANT;

/* what an account is allowed or denied, by itself or by the parent, with the entries that say the same joined */
typedef struct _GRANTS
{
    ULONG Count;
    GRANT Items[ANYSIZE_ARRAY];
} GRANTS, *PGRANTS;

C_ASSERT(FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) == FIELD_OFFSET(ACCESS_DENIED_ACE, SidStart));
C_ASSERT(FIELD_OFFSET(ACCESS_ALLOWED_ACE, Mask) == FIELD_OFFSET(ACCESS_DENIED_ACE, Mask));

PSID
AclEditSid(
    _In_ PACE_HEADER Ace)
{
    if (Ace->AceType != ACCESS_ALLOWED_ACE_TYPE && Ace->AceType != ACCESS_DENIED_ACE_TYPE)
        return NULL;
    return (PSID)&((PACCESS_ALLOWED_ACE)Ace)->SidStart;
}

static BOOL
IsOf(
    _In_ PACE_HEADER Ace,
    _In_ PSID Sid)
{
    PSID Owner = AclEditSid(Ace);

    return Owner != NULL && EqualSid(Owner, Sid);
}

static PACE_HEADER
AceAt(
    _In_opt_ PACL Acl,
    _In_ ULONG Index)
{
    PVOID Ace;

    return Acl != NULL && Index < Acl->AceCount && GetAce(Acl, Index, &Ace) ? Ace : NULL;
}

static BYTE
ScopeOf(
    _In_ BYTE AceFlags)
{
    return ((AceFlags & INHERIT_ONLY_ACE) ? 0 : FOR_OBJECT) |
           ((AceFlags & CONTAINER_INHERIT_ACE) ? FOR_CONTAINERS : 0) |
           ((AceFlags & OBJECT_INHERIT_ACE) ? FOR_FILES : 0) |
           ((AceFlags & NO_PROPAGATE_INHERIT_ACE) ? FOR_NO_FURTHER : 0);
}

static BYTE
FlagsOf(
    _In_ BYTE For)
{
    return ((For & FOR_OBJECT) ? 0 : INHERIT_ONLY_ACE) |
           ((For & FOR_CONTAINERS) ? CONTAINER_INHERIT_ACE : 0) |
           ((For & FOR_FILES) ? OBJECT_INHERIT_ACE : 0) |
           ((For & FOR_NO_FURTHER) ? NO_PROPAGATE_INHERIT_ACE : 0);
}

static BOOL
Has(
    _In_ ULONG Whole,
    _In_ ULONG Part)
{
    return (Whole & Part) == Part;
}

static BOOL
LineWithin(
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ ULONG Line,
    _In_ const GRANT *Grant)
{
    ACCESS_MASK Mask = Rights->Lines[Line].Mask;

    return Mask != 0 && Has(Grant->Mask, Mask) && Has(Grant->For, ScopeOf(Rights->Lines[Line].Inherit));
}

static BOOL
GrantWithin(
    _In_ const GRANT *Part,
    _In_ const GRANT *Whole)
{
    return Has(Whole->Mask, Part->Mask) && Has(Whole->For, Part->For);
}

/* Entries for the same objects are one, and so are entries with the same rights. Room for one more is the caller's. */
static VOID
Join(
    _Inout_ PGRANTS Grants)
{
    PGRANT One, Other;
    ULONG i, j;
    BOOL Again;

    do
    {
        Again = FALSE;
        for (i = 0; i < Grants->Count; i++)
        {
            for (j = Grants->Count; j-- > i + 1;)
            {
                One = &Grants->Items[i];
                Other = &Grants->Items[j];
                if (One->For == Other->For)
                    One->Mask |= Other->Mask;
                else if (One->Mask == Other->Mask && ((One->For ^ Other->For) & FOR_NO_FURTHER) == 0)
                    One->For |= Other->For;
                else
                    continue;
                *Other = Grants->Items[--Grants->Count];
                Again = TRUE;
            }
        }
    } while (Again);
}

static PGRANTS
Collect(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ BOOL Deny,
    _In_ BOOL Inherited)
{
    ULONG Room = (Acl != NULL ? Acl->AceCount : 0) + Rights->Count, i;
    GENERIC_MAPPING Mapping = Rights->Mapping;
    PACE_HEADER Ace;
    PGRANTS Grants;
    PGRANT Grant;

    Grants = LocalAlloc(LMEM_FIXED, FIELD_OFFSET(GRANTS, Items) + Room * sizeof(GRANT));
    if (Grants == NULL)
        return NULL;
    Grants->Count = 0;
    for (i = 0; (Ace = AceAt(Acl, i)) != NULL; i++)
    {
        if (!IsOf(Ace, Sid) || (Ace->AceType == ACCESS_DENIED_ACE_TYPE) != (Deny != FALSE) ||
            ((Ace->AceFlags & INHERITED_ACE) != 0) != (Inherited != FALSE))
            continue;
        Grant = &Grants->Items[Grants->Count++];
        Grant->Mask = ((PACCESS_ALLOWED_ACE)Ace)->Mask;
        MapGenericMask(&Grant->Mask, &Mapping);
        Grant->For = ScopeOf(Ace->AceFlags);
    }
    Join(Grants);
    return Grants;
}

static BOOL
IsShown(
    _In_ const GRANTS *Grants,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ ULONG Line,
    _In_ BOOL Deny)
{
    ULONG i;

    for (i = 0; i < Grants->Count; i++)
        if (LineWithin(Rights, Line, &Grants->Items[i]))
            return TRUE;
    return FALSE;
}

/* TRUE when the lines that are shown do not tell all of it */
static BOOL
HasMore(
    _In_ const GRANTS *Grants,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ BOOL Deny)
{
    ACCESS_MASK Left;
    ULONG i, Line;

    for (i = 0; i < Grants->Count; i++)
    {
        Left = Grants->Items[i].Mask;
        for (Line = 0; Line < Rights->Count; Line++)
            if (Has(ScopeOf(Rights->Lines[Line].Inherit), Grants->Items[i].For & FOR_SCOPE) &&
                IsShown(Grants, Rights, Line, Deny))
                Left &= ~Rights->Lines[Line].Mask;
        if (Left != 0)
            return TRUE;
    }
    return FALSE;
}

DWORD
AclEditQuery(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _Out_writes_(Rights->Count) PULONG States,
    _Out_ PULONG Special)
{
    static const ULONG Bits[2][2] = { { ACLEDIT_ALLOW, ACLEDIT_ALLOW | ACLEDIT_ALLOW_INHERITED },
                                      { ACLEDIT_DENY, ACLEDIT_DENY | ACLEDIT_DENY_INHERITED } };
    ULONG Deny, Inherited, Line;
    PGRANTS Grants;

    ZeroMemory(States, Rights->Count * sizeof(*States));
    *Special = 0;
    for (Deny = 0; Deny < 2; Deny++)
    {
        for (Inherited = 0; Inherited < 2; Inherited++)
        {
            Grants = Collect(Acl, Sid, Rights, Deny, Inherited);
            if (Grants == NULL)
                return ERROR_NOT_ENOUGH_MEMORY;
            for (Line = 0; Line < Rights->Count; Line++)
            {
                if (!IsShown(Grants, Rights, Line, Deny))
                    continue;
                /* what the object denies hides what it allows itself, not what the parent says */
                if (Deny && !Inherited && !(States[Line] & ACLEDIT_ALLOW_INHERITED))
                    States[Line] &= ~ACLEDIT_ALLOW;
                States[Line] |= Bits[Deny][Inherited];
            }
            if (HasMore(Grants, Rights, Deny))
                *Special |= Bits[Deny][Inherited];
            LocalFree(Grants);
        }
    }
    return ERROR_SUCCESS;
}

static BOOL
IsDenial(
    _In_ PACE_HEADER Ace)
{
    switch (Ace->AceType)
    {
        case ACCESS_DENIED_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL
AppendGrants(
    _Inout_ PACL Acl,
    _In_opt_ const GRANTS *Grants,
    _In_ BOOL Deny,
    _In_ PSID Sid)
{
    const GRANT *Grant;
    BYTE Flags;
    ULONG i;

    for (i = 0; Grants != NULL && i < Grants->Count; i++)
    {
        Grant = &Grants->Items[i];
        Flags = FlagsOf(Grant->For);
        if (!(Deny ? AddAccessDeniedAceEx(Acl, ACL_REVISION_DS, Flags, Grant->Mask, Sid) :
                     AddAccessAllowedAceEx(Acl, ACL_REVISION_DS, Flags, Grant->Mask, Sid)))
            return FALSE;
    }
    return TRUE;
}

/* The order that Windows documents: what the object denies, what it allows, then what it has from its parents as it was.
 * What the object itself says of the account gives way to Allow and Deny. */
static DWORD
Rebuild(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_opt_ const GRANTS *Allow,
    _In_opt_ const GRANTS *Deny,
    _Outptr_ PACL *NewAcl)
{
    ULONG Grants = (Allow != NULL ? Allow->Count : 0) + (Deny != NULL ? Deny->Count : 0);
    ULONG Size = sizeof(ACL) + Grants * (FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + GetLengthSid(Sid));
    BOOL Ok, Placed;
    PACE_HEADER Ace;
    ULONG Part, i;
    DWORD Error;
    PACL New;

    *NewAcl = NULL;
    for (i = 0; (Ace = AceAt(Acl, i)) != NULL; i++)
        if ((Ace->AceFlags & INHERITED_ACE) || !IsOf(Ace, Sid))
            Size += Ace->AceSize;
    if (Size > MAXWORD)
        return ERROR_INVALID_ACL;
    New = LocalAlloc(LMEM_FIXED, Size);
    if (New == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Ok = InitializeAcl(New, Size, ACL_REVISION_DS);
    for (Part = 0; Ok && Part < 3; Part++)
    {
        Placed = Part == 2;
        for (i = 0; Ok && (Ace = AceAt(Acl, i)) != NULL; i++)
        {
            if (((Ace->AceFlags & INHERITED_ACE) ? 2 : IsDenial(Ace) ? 0 : 1) != Part)
                continue;
            if (Part == 2 || !IsOf(Ace, Sid))
            {
                Ok = AddAce(New, ACL_REVISION_DS, MAXDWORD, Ace, Ace->AceSize);
            }
            else if (!Placed)
            {
                Ok = AppendGrants(New, Part == 0 ? Deny : Allow, Part == 0, Sid);
                Placed = TRUE;
            }
        }
        if (Ok && !Placed)
            Ok = AppendGrants(New, Part == 0 ? Deny : Allow, Part == 0, Sid);
    }
    if (!Ok)
    {
        Error = GetLastError();
        LocalFree(New);
        return Error;
    }
    if (Acl == NULL || Acl->AclRevision < ACL_REVISION_DS)
        New->AclRevision = ACL_REVISION;
    *NewAcl = New;
    return ERROR_SUCCESS;
}

/* Take the lines of Drop away and leave the others that were shown; Add, if any, is a line to show from now on.
 * A line that the parent gives as well is the parent's. */
static VOID
Change(
    _Inout_ PGRANTS Grants,
    _In_ const GRANTS *Inherited,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ BOOL Deny,
    _In_ ULONGLONG Drop,
    _In_ ULONG Add)
{
    /* without the right to wait, what is left of an entry could not be used */
    ACCESS_MASK Stays = Deny ? 0 : SYNCHRONIZE;
    ULONGLONG Shown = 0;
    PGRANT Grant;
    ULONG Line, i, j, Kept;

    for (Line = 0; Line < Rights->Count; Line++)
        if (IsShown(Grants, Rights, Line, Deny))
            Shown |= 1ull << Line;
    Drop &= Shown;
    for (Line = 0; Line < Rights->Count; Line++)
    {
        if (!(Drop & (1ull << Line)))
            continue;
        for (i = 0; i < Grants->Count; i++)
            if (Has(Grants->Items[i].For, ScopeOf(Rights->Lines[Line].Inherit)))
                Grants->Items[i].Mask &= ~Rights->Lines[Line].Mask | (Grants->Items[i].Mask & Stays);
    }
    for (Line = 0; Line < Rights->Count; Line++)
    {
        if (Line != Add && ((Drop & (1ull << Line)) || !(Shown & (1ull << Line)) ||
                            (Drop != 0 && IsShown(Inherited, Rights, Line, Deny))))
            continue;
        Grant = &Grants->Items[Grants->Count++];
        Grant->Mask = Rights->Lines[Line].Mask;
        Grant->For = ScopeOf(Rights->Lines[Line].Inherit);
    }
    /* entries with the same rights stay apart here: they are joined when they are read */
    for (i = 0; i < Grants->Count; i++)
        for (j = Grants->Count; j-- > i + 1;)
            if (Grants->Items[i].For == Grants->Items[j].For)
            {
                Grants->Items[i].Mask |= Grants->Items[j].Mask;
                Grants->Items[j] = Grants->Items[--Grants->Count];
            }
    /* an entry that another one covers, and the right to wait alone, say nothing */
    for (i = 0, Kept = 0; i < Grants->Count; i++)
    {
        for (j = 0; j < Grants->Count; j++)
            if (i != j && GrantWithin(&Grants->Items[i], &Grants->Items[j]))
                break;
        if (j != Grants->Count || (Grants->Items[i].Mask & ~Stays) == 0)
            Grants->Items[i].Mask = 0;
    }
    for (i = 0; i < Grants->Count; i++)
        if (Grants->Items[i].Mask != 0)
            Grants->Items[Kept++] = Grants->Items[i];
    Grants->Count = Kept;
}

DWORD
AclEditSet(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ ULONG Line,
    _In_ BOOL Deny,
    _In_ BOOL Check,
    _Outptr_ PACL *NewAcl)
{
    PGRANTS Own[2] = { NULL, NULL }, Inherited[2] = { NULL, NULL };
    ULONGLONG Holding = 0, Touching = 0;
    DWORD Error = ERROR_NOT_ENOUGH_MEMORY;
    GRANT Whole;
    ULONG i;

    *NewAcl = NULL;
    Deny = Deny != FALSE;
    /* one bit for each line */
    if (Line >= Rights->Count || Rights->Count > 64)
        return ERROR_INVALID_PARAMETER;
    for (i = 0; i < Rights->Count; i++)
    {
        Whole.Mask = Rights->Lines[i].Mask;
        Whole.For = ScopeOf(Rights->Lines[i].Inherit);
        if (LineWithin(Rights, Line, &Whole))
            Holding |= 1ull << i;
        if ((Rights->Lines[i].Mask & Rights->Lines[Line].Mask & ~SYNCHRONIZE) != 0)
            Touching |= 1ull << i;
    }
    for (i = 0; i < 2; i++)
    {
        Own[i] = Collect(Acl, Sid, Rights, i, FALSE);
        Inherited[i] = Collect(Acl, Sid, Rights, i, TRUE);
        if (Own[i] == NULL || Inherited[i] == NULL)
            goto Exit;
    }
    if (Check)
    {
        Change(Own[Deny], Inherited[Deny], Rights, Deny, 0, Line);
        Change(Own[!Deny], Inherited[!Deny], Rights, !Deny, Touching, MAXDWORD);
    }
    else
    {
        Change(Own[Deny], Inherited[Deny], Rights, Deny, Holding, MAXDWORD);
    }
    Error = Rebuild(Acl, Sid, Own[0], Own[1], NewAcl);

Exit:
    for (i = 0; i < 2; i++)
    {
        LocalFree(Own[i]);
        LocalFree(Inherited[i]);
    }
    return Error;
}

DWORD
AclEditAdd(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ ACCESS_MASK Mask,
    _In_ BYTE Inherit,
    _Outptr_ PACL *NewAcl)
{
    ACLEDIT_RIGHT Line = { Mask, Inherit };
    ACLEDIT_RIGHTS Rights = { &Line, 1, { 0 } };

    return AclEditSet(Acl, Sid, &Rights, 0, FALSE, TRUE, NewAcl);
}

DWORD
AclEditRemove(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _Outptr_ PACL *NewAcl)
{
    PACE_HEADER Ace;
    ULONG i;

    *NewAcl = NULL;
    for (i = 0; (Ace = AceAt(Acl, i)) != NULL; i++)
        if (!(Ace->AceFlags & INHERITED_ACE) && IsOf(Ace, Sid))
            return Rebuild(Acl, Sid, NULL, NULL, NewAcl);
    return ERROR_NOT_SUPPORTED;
}

BOOL
AclEditDeniesMore(
    _In_opt_ PACL Old,
    _In_opt_ PACL New)
{
    ACCESS_MASK Left;
    PACE_HEADER Ace, Known;
    ULONG i, j;

    for (i = 0; (Ace = AceAt(New, i)) != NULL; i++)
    {
        if (Ace->AceType != ACCESS_DENIED_ACE_TYPE || (Ace->AceFlags & INHERITED_ACE))
            continue;
        Left = ((PACCESS_DENIED_ACE)Ace)->Mask;
        for (j = 0; (Known = AceAt(Old, j)) != NULL; j++)
            if (Known->AceType == ACCESS_DENIED_ACE_TYPE && IsOf(Known, AclEditSid(Ace)) &&
                Has(ScopeOf(Known->AceFlags), ScopeOf(Ace->AceFlags)))
                Left &= ~((PACCESS_DENIED_ACE)Known)->Mask;
        if (Left != 0)
            return TRUE;
    }
    return FALSE;
}

/* what the object denies comes first, then what it allows, and last what it has from its parent */
static ULONG
OrderOf(PACE_HEADER Ace)
{
    if (Ace->AceFlags & INHERITED_ACE)
        return 2;
    switch (Ace->AceType)
    {
        case ACCESS_DENIED_ACE_TYPE:
        case ACCESS_DENIED_OBJECT_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_ACE_TYPE:
        case ACCESS_DENIED_CALLBACK_OBJECT_ACE_TYPE:
            return 0;
    }
    return 1;
}

BOOL
AclEditIsOrdered(
    _In_opt_ PACL Acl)
{
    ULONG Order = 0, i;
    PACE_HEADER Ace;

    for (i = 0; (Ace = AceAt(Acl, i)) != NULL; i++)
    {
        if (OrderOf(Ace) < Order)
            return FALSE;
        Order = OrderOf(Ace);
    }
    return TRUE;
}

DWORD
AclEditReorder(
    _In_ PACL Acl,
    _Outptr_ PACL *NewAcl)
{
    PACE_HEADER Ace;
    ULONG Order, i;
    PUCHAR To;
    PACL New;

    *NewAcl = NULL;
    New = LocalAlloc(LMEM_FIXED, Acl->AclSize);
    if (New == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    memcpy(New, Acl, Acl->AclSize);
    To = (PUCHAR)(New + 1);
    for (Order = 0; Order <= 2; Order++)
    {
        for (i = 0; (Ace = AceAt(Acl, i)) != NULL; i++)
        {
            if (OrderOf(Ace) != Order)
                continue;
            memcpy(To, Ace, Ace->AceSize);
            To += Ace->AceSize;
        }
    }
    *NewAcl = New;
    return ERROR_SUCCESS;
}
