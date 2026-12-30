/*
 * PROJECT:     LiberNT Access Control List Editor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the check boxes of the security page mean for an access control list
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define ACLEDIT_MAX_LINES 64

/* the state of one line; the object cannot change what it has from its parent */
#define ACLEDIT_ALLOW            0x1
#define ACLEDIT_DENY             0x2
#define ACLEDIT_ALLOW_INHERITED  0x4
#define ACLEDIT_DENY_INHERITED   0x8

/* a line of the page: Inherit has the OBJECT_INHERIT_ACE and CONTAINER_INHERIT_ACE of an entry that gives it */
typedef struct _ACLEDIT_RIGHT
{
    ACCESS_MASK Mask;
    BYTE Inherit;
} ACLEDIT_RIGHT, *PACLEDIT_RIGHT;

typedef struct _ACLEDIT_RIGHTS
{
    const ACLEDIT_RIGHT *Lines;
    ULONG Count;
    GENERIC_MAPPING Mapping;
} ACLEDIT_RIGHTS, *PACLEDIT_RIGHTS;

/* The state of each line for the account, and in Special that of the rights that no line shows */
DWORD
AclEditQuery(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _Out_writes_(Rights->Count) PULONG States,
    _Out_ PULONG Special);

/* The functions below return a new list, to be freed with LocalFree, or an error */
DWORD
AclEditSet(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ const ACLEDIT_RIGHTS *Rights,
    _In_ ULONG Line,
    _In_ BOOL Deny,
    _In_ BOOL Check,
    _Outptr_ PACL *NewAcl);

DWORD
AclEditAdd(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _In_ ACCESS_MASK Mask,
    _In_ BYTE Inherit,
    _Outptr_ PACL *NewAcl);

/* ERROR_NOT_SUPPORTED when the account has nothing but what comes from the parent */
DWORD
AclEditRemove(
    _In_opt_ PACL Acl,
    _In_ PSID Sid,
    _Outptr_ PACL *NewAcl);

/* TRUE when New denies the account something that Old did not */
BOOL
AclEditDeniesMore(
    _In_opt_ PACL Old,
    _In_opt_ PACL New);

/* FALSE when an entry stands before one that has to be asked first */
BOOL
AclEditIsOrdered(
    _In_opt_ PACL Acl);

DWORD
AclEditReorder(
    _In_ PACL Acl,
    _Outptr_ PACL *NewAcl);

/* the account of an entry, or NULL for a kind of entry that this editor only carries along */
PSID
AclEditSid(
    _In_ PACE_HEADER Ace);
