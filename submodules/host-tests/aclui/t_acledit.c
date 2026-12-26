/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The check boxes of the security page against what Windows 11 shows and saves
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <rtl.h>
#include <winerror.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>

/* the few Win32 functions that the source needs, on the real access control lists of rtl */
#define _WINBASE_

static ULONG Blocks, FailAfter = MAXULONG, LastError;

VOID CHECK_PAGED_CODE_RTL(char *File, int Line) { }

#define LocalAlloc   TestAlloc
#define LocalFree    TestFree
#define GetLastError TestLastError

static PVOID LocalAlloc(UINT Flags, SIZE_T Size) { if (FailAfter-- == 0) return NULL; Blocks++; return malloc(Size); }
static PVOID LocalFree(PVOID Block) { if (Block != NULL) Blocks--; free(Block); return NULL; }
static ULONG GetLastError(VOID) { return LastError; }
static BOOL Done(NTSTATUS Status) { LastError = NT_SUCCESS(Status) ? 0 : ERROR_INVALID_ACL; return NT_SUCCESS(Status); }

#define GetAce(Acl, Index, Ace)                          Done(RtlGetAce(Acl, Index, Ace))
#define EqualSid                                         RtlEqualSid
#define GetLengthSid                                     RtlLengthSid
#define InitializeAcl(Acl, Size, Revision)               Done(RtlCreateAcl(Acl, Size, Revision))
#define AddAce(Acl, Revision, Index, List, Length)       Done(RtlAddAce(Acl, Revision, Index, List, Length))
#define AddAccessAllowedAceEx(Acl, Rev, Flags, Mask, Sid) Done(RtlAddAccessAllowedAceEx(Acl, Rev, Flags, Mask, Sid))
#define AddAccessDeniedAceEx(Acl, Rev, Flags, Mask, Sid) Done(RtlAddAccessDeniedAceEx(Acl, Rev, Flags, Mask, Sid))
#define MapGenericMask                                   RtlMapGenericMask

#define DeleteAce(Acl, Index)                            Done(RtlDeleteAce(Acl, Index))

#include "dll/win32/aclui/acledit.c"
#include "dll/shellext/rshx32/filerights.c"

static SID Guests = { SID_REVISION, 1, { SECURITY_NT_AUTHORITY }, { 546 } };
static SID World = { SID_REVISION, 1, { SECURITY_WORLD_SID_AUTHORITY }, { 0 } };

/* the lines that Windows 11 shows for a file and for a folder */
static const ACLEDIT_RIGHT FileLines[] = { { 0x1f01ff, 0 }, { 0x1301bf, 0 }, { 0x1200a9, 0 }, { 0x120089, 0 }, { 0x100116, 0 } };
static const ACLEDIT_RIGHT FolderLines[] =
{
    { 0x1f01ff, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE },
    { 0x1301bf, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE },
    { 0x1200a9, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE },
    { 0x1200a9, CONTAINER_INHERIT_ACE },
    { 0x120089, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE },
    { 0x100116, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE },
};
static const ACLEDIT_RIGHTS Kinds[] =
{
    { FileLines, ARRAYSIZE(FileLines), { 0x120089, 0x120116, 0x1200a0, 0x1f01ff } },
    { FolderLines, ARRAYSIZE(FolderLines), { 0x120089, 0x120116, 0x1200a0, 0x1f01ff } },
};

#define REMOVE 99

/* Recorded in Windows 11. Entries of the account as in a security descriptor string, with the rights as a number; the
 * boxes in the order of the page, Allow and Deny of each line: x is checked, g is checked by the parent alone. A click
 * is the number of a box. Saved has what the object itself says of the account afterwards. */
static const struct
{
    ULONG Folder;
    const char *Entries, *Boxes;
    struct { INT Box; const char *Boxes; } Clicks[2];
    const char *Saved;
    BOOL Asks, Refused;
} Cases[] =
{
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 9, "----x-x--x--" } }, "D;;116 A;;1200a9", 1, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 7, "-------xx---" } }, "D;;20089 A;;100116", 1, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 5, "-----x-xx---" } }, "D;;200a9 A;;100116", 1, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 3, "---x-x-x-x--" } }, "D;;301bf", 1, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 1, "-x-x-x-x-x--" } }, "D;;1f01ff", 1, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 9, "----x-x--x--" } }, "D;;116 A;;1200a9", 1, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 8, "----x-x-x---" } }, "A;;1201bf", 0, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 2, "--x-x-x-x---" } }, "A;;1301bf", 0, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 4, "------x-----" }, { 6, "------------" } }, "", 0, 0 },
    { 0, "D;;1f01ff", "-x-x-x-x-x--", { { 0, "x-x-x-x-x---" } }, "A;;1f01ff", 0, 0 },
    { 0, "D;;1f01ff", "-x-x-x-x-x--", { { 8, "-----x-xx---" } }, "D;;200a9 A;;100116", 0, 0 },
    { 0, "D;;1f01ff", "-x-x-x-x-x--", { { 1, "---x-x-x-x--" } }, "D;;301bf", 0, 0 },
    { 0, "D;;301bf", "---x-x-x-x--", { { 6, "------x--x--" } }, "D;;116 A;;120089", 0, 0 },
    { 0, "D;;116 A;;1f01ff", "x-x-x-x--x--", { { 8, "x-x-x-x-x---" } }, "A;;1f01ff", 0, 0 },
    { 0, "D;;116 A;;1f01ff", "x-x-x-x--x--", { { 9, "x-x-x-x-x---" } }, "A;;1f01ff", 0, 0 },
    { 0, "D;;116 A;;1f01ff", "x-x-x-x--x--", { { 0, "--x-x-x--x--" } }, "D;;116 A;;1301bf", 0, 0 },
    { 0, "A;;100116 A;ID;1200a9", "----g-g-x---", { { 8, "----g-g-----" } }, "", 0, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 8, "----g-g-x---" } }, "A;;100116", 0, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 0, "x-x-g-g-x---" } }, "A;;1f01ff", 0, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 7, "----g-gx----" } }, "D;;20089", 1, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 2, "--x-g-g-x---" }, { 2, "----g-g-x---" } }, "A;;100116", 0, 0 },
    { 0, "D;ID;116 A;ID;1f01ff", "g-g-g-g-gg--", { { -1 } }, NULL, 0, 0 },
    { 0, "D;ID;116", "---------g--", { { 8, "--------xg--" } }, "A;;100116", 0, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 1, "-x-xgxgx-x--" } }, "D;;1f01ff", 1, 0 },
    { 0, "A;ID;1200a9", "----g-g-----", { { 99, "" } }, "", 0, 1 },
    { 0, "A;;116 A;ID;1200a9", "----g-g-x---", { { 99, "" } }, "", 0, 0 },
    { 0, "A;;120089", "------x-----", { { 99, "" } }, "", 0, 0 },
    { 0, "D;;116 A;;120089", "------x--x--", { { 99, "" } }, "", 0, 0 },
    { 0, "A;;1", "----------x-", { { 6, "------x-----" }, { 6, "------------" } }, "", 0, 0 },
    { 0, "A;;40000", "----------x-", { { 8, "--------x-x-" } }, "A;;140000 A;;100116", 0, 0 },
    { 0, "A;;40000", "----------x-", { { 8, "--------x-x-" }, { 8, "----------x-" } }, "A;;140000", 0, 0 },
    { 0, "A;;1a9", "----------x-", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;100116 A;;120089", "------x-x---", { { 6, "--------x---" } }, "A;;100116", 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;1201bf", "----x-x-x---", { { 6, "--------x---" } }, "A;;100116", 0, 0 },
    { 0, "A;;1601bf", "----x-x-x-x-", { { 6, "--------x-x-" } }, "A;;100116 A;;140116", 0, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 4, "------x-----" }, { 4, "----x-x-----" } }, "A;;1200a9", 0, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { 5, "-----x-x----" }, { 5, "-------x----" } }, "D;;20089", 1, 0 },
    { 0, "A;;120089", "------x-----", { { 8, "------x-x---" } }, "A;;12019f", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 11, "----x-x-x--x--" } }, "D;OICI;116 A;OICI;1200a9", 1, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 7, "-------x--x---" } }, "D;CI;200a9 A;OICI;100116", 1, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 5, "-----x-x-xx---" } }, "D;OICI;200a9 A;OICI;100116", 1, 0 },
    { 1, "A;OICI;1200a9", "----x-x-x-----", { { 10, "----x-x-x-x---" } }, "A;OICI;1201bf", 0, 0 },
    { 1, "A;OICI;1200a9", "----x-x-x-----", { { 9, "---------x----" } }, "D;OICI;20089", 1, 0 },
    { 1, "A;CI;1200a9", "------x-------", { { -1 } }, NULL, 0, 0 },
    { 1, "A;CI;1200a9", "------x-------", { { 4, "----x-x-x-----" } }, "A;OICI;1200a9", 0, 0 },
    { 1, "A;CI;1200a9", "------x-------", { { 8, "------x-x-----" } }, "A;CI;1200a9 A;OICI;120089", 0, 0 },
    { 1, "A;CI;1200a9", "------x-------", { { 10, "------x---x---" } }, "A;CI;1200a9 A;OICI;100116", 0, 0 },
    { 1, "A;;1f01ff", "------------x-", { { 4, "----x-x-x---x-" } }, "A;;1f01ff A;OICI;1200a9", 0, 0 },
    { 1, "A;;1f01ff", "------------x-", { { 5, "-----x-x-x--x-" } }, "D;OICI;200a9 A;;1f01ff", 1, 0 },
    { 1, "A;;1f01ff", "------------x-", { { 8, "--------x---x-" }, { 8, "------------x-" } }, "A;;1f01ff", 0, 0 },
    { 1, "A;OICIIO;1f01ff", "------------x-", { { 4, "----x-x-x---x-" } }, "A;OICIIO;1f01ff A;OICI;1200a9", 0, 0 },
    { 1, "A;;1f01ff A;OICIIO;10000000", "x-x-x-x-x-x---", { { -1 } }, NULL, 0, 0 },
    { 1, "A;;1301bf A;OICIIO;10000000", "------------x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;;1f01ff A;OICIIO;1f01ff", "x-x-x-x-x-x---", { { -1 } }, NULL, 0, 0 },
    { 1, "A;;1200a9 A;OIIO;1200a9 A;CIIO;1200a9", "----x-x-x-----", { { -1 } }, NULL, 0, 0 },
    { 1, "A;;1200a9 A;OIIO;1200a9 A;CIIO;1200a9", "----x-x-x-----", { { 10, "----x-x-x-x---" } }, "A;OICI;1201bf", 0, 0 },
    { 1, "A;OICINP;1200a9", "----x-x-x-----", { { 10, "----x-x-x-x---" } }, "A;OICI;1201bf A;OICINP;1200a9", 0, 0 },
    { 1, "A;OICINP;1200a9", "----x-x-x-----", { { 6, "--------x-----" } }, "A;OICI;120089", 0, 0 },
    { 1, "A;OI;1200a9", "------------x-", { { 10, "----------x-x-" } }, "A;OI;1200a9 A;OICI;100116", 0, 0 },
    { 1, "A;OI;1200a9 A;CI;1200a9", "----x-x-x-----", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OI;120089 A;CI;1200a9", "------x-----x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICI;1200a9 A;CI;4 A;CI;2", "----x-x-x---x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICI;1200a9 A;CI;4", "----x-x-x---x-", { { 4, "------x-x---x-" } }, "A;CI;1200ad A;OICI;120089", 0, 0 },
    { 1, "A;OICI;1200a9 A;CI;4", "----x-x-x---x-", { { 10, "----x-x-x-x---" } }, "A;OICI;1201bf", 0, 0 },
    { 1, "A;OICIID;1200a9", "----g-g-g-----", { { 10, "----g-g-g-x---" } }, "A;OICI;100116", 0, 0 },
    { 1, "A;ID;1200a9", "------------x-", { { 4, "----x-x-x---x-" } }, "A;OICI;1200a9", 0, 0 },
    { 1, "A;OICIID;1200a9", "----g-g-g-----", { { 7, "----g-gxg-----" } }, "D;CI;200a9", 1, 0 },
    { 1, "A;OICIID;1f01ff", "g-g-g-g-g-g---", { { 11, "g-g-g-g-g-gx--" } }, "D;OICI;116", 1, 0 },
    { 1, "D;OICI;116 A;OICI;1f01ff", "x-x-x-x-x--x--", { { -1 } }, NULL, 0, 0 },
    { 1, "D;CI;200a9 A;OICI;1f01ff", "x-x-x--xx-x---", { { -1 } }, NULL, 0, 0 },
    { 1, "D;OICI;200a9", "-----x-x-x----", { { 9, "-------x------" } }, "D;CI;200a9", 0, 0 },
    { 1, "D;OICI;200a9", "-----x-x-x----", { { 6, "------x-------" } }, "A;CI;1200a9", 0, 0 },
    { 1, "D;OICI;1f01ff", "-x-x-x-x-x-x--", { { 10, "-----x-x-xx---" } }, "D;OICI;200a9 A;OICI;100116", 0, 0 },
    { 0, "A;;100000", NULL, { { 1, "-x-x-x-x-x--" } }, "D;;1f01ff", 1, 0 },
    { 0, "A;;100000", NULL, { { 2, "--x-x-x-x---" } }, "A;;1301bf", 0, 0 },
    { 0, "A;;100000", NULL, { { 3, "---x-x-x-x--" } }, "D;;301bf", 1, 0 },
    { 0, "A;;100000", NULL, { { 4, "----x-x-----" } }, "A;;1200a9", 0, 0 },
    { 0, "A;;100000", NULL, { { 5, "-----x-x----" } }, "D;;200a9", 1, 0 },
    { 0, "A;;100000", NULL, { { 7, "-------x----" } }, "D;;20089", 1, 0 },
    { 0, "A;;100000", NULL, { { 8, "--------x---" } }, "A;;100116", 0, 0 },
    { 0, "A;;100000", NULL, { { 9, "---------x--" } }, "D;;116", 1, 0 },
    { 0, "A;;1200a9", "----x-x-----", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;1301bf", "--x-x-x-x---", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;100116 A;ID;1200a9", "----g-g-x---", { { -1 } }, NULL, 0, 0 },
    { 0, "D;;116 A;;1f01ff", "x-x-x-x--x--", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;100001 A;;120089", "------x-----", { { -1 } }, NULL, 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 0, "--x-x-x-x---" } }, "A;;1301bf", 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 2, "----x-x-x---" } }, "A;;1201bf", 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 4, "------x-x---" } }, "A;;12019f", 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 6, "--------x---" } }, "A;;100116", 0, 0 },
    { 0, "A;;1f01ff", "x-x-x-x-x---", { { 8, "----x-x-----" } }, "A;;1200a9", 0, 0 },
    { 1, "A;OICI;100000", NULL, { { 0, "x-x-x-x-x-x---" } }, "A;OICI;1f01ff", 0, 0 },
    { 1, "A;OICI;100000", NULL, { { 1, "-x-x-x-x-x-x--" } }, "D;OICI;1f01ff", 1, 0 },
    { 1, "A;OICI;100000", NULL, { { 6, "------x-------" } }, "A;CI;1200a9", 0, 0 },
    { 1, "A;OICI;100000", NULL, { { 7, "-------x------" } }, "D;CI;200a9", 1, 0 },
    { 1, "A;OICI;100000", NULL, { { 11, "-----------x--" } }, "D;OICI;116", 1, 0 },
    { 1, "A;;1f01ff", "------------x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICIIO;1f01ff", "------------x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICIID;1200a9", "----g-g-g-----", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OI;1200a9", "------------x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICINP;1200a9", "----x-x-x-----", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICI;1200a9 A;CI;4", "----x-x-x---x-", { { -1 } }, NULL, 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 0, "--x-x-x-x-x---" } }, "A;OICI;1301bf", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 2, "----x-x-x-x---" } }, "A;OICI;1201bf", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 4, "------x-x-x---" } }, "A;CI;1200a9 A;OICI;12019f", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 6, "--------x-x---" } }, "A;OICI;12019f", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 8, "------x---x---" } }, "A;CI;1200a9 A;OICI;100116", 0, 0 },
    { 1, "A;OICI;1f01ff", "x-x-x-x-x-x---", { { 10, "----x-x-x-----" } }, "A;OICI;1200a9", 0, 0 },
    { 0, "A;;120116 A;ID;1200a9", NULL, { { 8, "" } }, "A;;120000", 0, 0 },
    { 0, "A;;120116 A;ID;1200a9", NULL, { { 9, "" } }, "D;;116 A;;120000", 1, 0 },
    { 0, "A;;120116 A;ID;1200a9", NULL, { { 1, "" } }, "D;;1f01ff A;;120000", 1, 0 },
    { 1, "A;CI;1301bf", NULL, { { 1, "" } }, "D;OICI;1f01ff A;CI;110116", 1, 0 },
};

static BYTE FlagsFrom(const char *Text, size_t Length)
{
    static const struct { char Name[3]; BYTE Flag; } Names[] =
        { { "OI", OBJECT_INHERIT_ACE }, { "CI", CONTAINER_INHERIT_ACE }, { "NP", NO_PROPAGATE_INHERIT_ACE },
          { "IO", INHERIT_ONLY_ACE }, { "ID", INHERITED_ACE } };
    BYTE Flags = 0;
    size_t i, j;

    for (i = 0; i + 1 < Length; i += 2)
        for (j = 0; j < ARRAYSIZE(Names); j++)
            if (!strncmp(Text + i, Names[j].Name, 2))
                Flags |= Names[j].Flag;
    return Flags;
}

/* Everyone has full control in all of the recordings, between the denials and the rest */
static PACL AclFrom(const char *Text, BOOL Others)
{
    PACL Acl = calloc(1, 1024);
    const char *Flags, *Mask;
    BOOL Allowed, Placed = !Others;
    BYTE Inherit;

    HOST_CHECK(NT_SUCCESS(RtlCreateAcl(Acl, 1024, ACL_REVISION_DS)));
    for (; *Text != 0; Text = strchr(Text, ' ') != NULL ? strchr(Text, ' ') + 1 : "")
    {
        Allowed = *Text == 'A';
        Flags = Text + 2;
        Mask = strchr(Flags, ';') + 1;
        Inherit = FlagsFrom(Flags, Mask - 1 - Flags);
        if (!Placed && (Allowed || (Inherit & INHERITED_ACE)))
        {
            RtlAddAccessAllowedAceEx(Acl, ACL_REVISION_DS, 0, 0x1f01ff, &World);
            Placed = TRUE;
        }
        HOST_CHECK(NT_SUCCESS((Allowed ? RtlAddAccessAllowedAceEx : RtlAddAccessDeniedAceEx)
                              (Acl, ACL_REVISION_DS, Inherit, strtoul(Mask, NULL, 16), &Guests)));
    }
    if (!Placed)
        RtlAddAccessAllowedAceEx(Acl, ACL_REVISION_DS, 0, 0x1f01ff, &World);
    return Acl;
}

static const char *BoxesOf(PACL Acl, const ACLEDIT_RIGHTS *Rights)
{
    static char Boxes[64];
    ULONG States[16], Special, i;
    PCHAR Box = Boxes;

    HOST_CHECK(AclEditQuery(Acl, &Guests, Rights, States, &Special) == ERROR_SUCCESS);
    for (i = 0; i < Rights->Count; i++)
    {
        *Box++ = (States[i] & ACLEDIT_ALLOW_INHERITED) ? 'g' : (States[i] & ACLEDIT_ALLOW) ? 'x' : '-';
        *Box++ = (States[i] & ACLEDIT_DENY_INHERITED) ? 'g' : (States[i] & ACLEDIT_DENY) ? 'x' : '-';
    }
    *Box++ = (Special & ACLEDIT_ALLOW) ? 'x' : '-';
    *Box++ = (Special & ACLEDIT_DENY) ? 'x' : '-';
    *Box = 0;
    return Boxes;
}

/* What the account has of its own, for one kind and scope of entry. The right to wait alone makes no difference:
 * Windows 11 leaves it behind in an entry of its own in some cases. */
static ACCESS_MASK OwnRights(PACL Acl, UCHAR Type, UCHAR Flags)
{
    PACCESS_ALLOWED_ACE Ace;
    ACCESS_MASK Mask = 0;
    ULONG i;

    for (i = 0; i < Acl->AceCount && NT_SUCCESS(RtlGetAce(Acl, i, (PVOID *)&Ace)); i++)
        if (Ace->Header.AceType == Type && Ace->Header.AceFlags == Flags && RtlEqualSid(&Ace->SidStart, &Guests))
            Mask |= Ace->Mask;
    return Mask == SYNCHRONIZE ? 0 : Mask;
}

/* denials of the object, then what it allows, then what comes from the parent, which no click changes */
static void CheckOrder(ULONG Case, PACL Old, PACL New)
{
    PACCESS_ALLOWED_ACE Ace, Known;
    ULONG Part, Last = 0, Inherited = 0, Worlds = 0, i, j = 0;

    HOST_CHECK(RtlValidAcl(New));
    for (i = 0; i < New->AceCount; i++)
    {
        HOST_CHECK(NT_SUCCESS(RtlGetAce(New, i, (PVOID *)&Ace)));
        Part = (Ace->Header.AceFlags & INHERITED_ACE) ? 2 : Ace->Header.AceType == ACCESS_DENIED_ACE_TYPE ? 0 : 1;
        HOST_CHECK_MSG(Part >= Last, "case %u: entry %u is out of order", Case, i);
        Last = Part;
        Worlds += RtlEqualSid(&Ace->SidStart, &World);
        if (Part != 2)
            continue;
        for (Inherited++; j < Old->AceCount; j++)
        {
            RtlGetAce(Old, j, (PVOID *)&Known);
            if (Known->Header.AceFlags & INHERITED_ACE)
                break;
        }
        HOST_CHECK(j < Old->AceCount && !memcmp(Known, Ace, Known->Header.AceSize));
        j++;
    }
    HOST_CHECK(Worlds == 1);
    for (; j < Old->AceCount; j++)
    {
        RtlGetAce(Old, j, (PVOID *)&Known);
        HOST_CHECK_MSG(!(Known->Header.AceFlags & INHERITED_ACE), "case %u: an inherited entry is lost", Case);
    }
}

static void TestRecorded(void)
{
    PACL First, Acl, New, Wanted;
    ULONG Case, i, Flags;
    const char *Boxes;
    DWORD Error;
    INT Box;

    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        const ACLEDIT_RIGHTS *Rights = &Kinds[Cases[Case].Folder];

        First = AclFrom(Cases[Case].Entries, TRUE);
        FileRightsToPage(First);
        Boxes = BoxesOf(First, Rights);
        HOST_CHECK_MSG(Cases[Case].Boxes == NULL || !strcmp(Boxes, Cases[Case].Boxes), "case %u, %s: %s, not %s", Case,
                       Cases[Case].Entries, Boxes, Cases[Case].Boxes);
        if (Cases[Case].Saved == NULL)
        {
            free(First);
            continue;
        }
        Acl = calloc(1, First->AclSize);
        memcpy(Acl, First, First->AclSize);
        for (i = 0; i < ARRAYSIZE(Cases[Case].Clicks) && Cases[Case].Clicks[i].Boxes != NULL; i++)
        {
            Box = Cases[Case].Clicks[i].Box;
            if (Box == REMOVE)
                Error = AclEditRemove(Acl, &Guests, &New);
            else
            {
                Boxes = BoxesOf(Acl, Rights);
                Error = AclEditSet(Acl, &Guests, Rights, Box / 2, Box & 1, Boxes[Box] == '-', &New);
            }
            HOST_CHECK_MSG(Error == (Cases[Case].Refused ? ERROR_NOT_SUPPORTED : ERROR_SUCCESS), "case %u: %u", Case, Error);
            HOST_CHECK((New == NULL) == (Error != ERROR_SUCCESS));
            if (New == NULL)
                break;
            CheckOrder(Case, First, New);
            free(Acl);
            Acl = New;
            Blocks--;
            if (Box == REMOVE)
                continue;
            Boxes = BoxesOf(Acl, Rights);
            HOST_CHECK_MSG(!*Cases[Case].Clicks[i].Boxes || !strcmp(Boxes, Cases[Case].Clicks[i].Boxes), "case %u, %s, click %d: %s, not %s", Case,
                           Cases[Case].Entries, Box, Boxes, Cases[Case].Clicks[i].Boxes);
        }
        HOST_CHECK_MSG(AclEditDeniesMore(First, Acl) == Cases[Case].Asks, "case %u, %s: asks", Case, Cases[Case].Entries);
        FileRightsFromPage(Acl);
        Wanted = AclFrom(Cases[Case].Saved, FALSE);
        for (Flags = 0; Flags < INHERITED_ACE; Flags++)
            for (i = ACCESS_ALLOWED_ACE_TYPE; i <= ACCESS_DENIED_ACE_TYPE; i++)
                HOST_CHECK_MSG(OwnRights(Acl, i, Flags) == OwnRights(Wanted, i, Flags),
                               "case %u, %s: %s %x has 0x%x, not 0x%x", Case, Cases[Case].Entries,
                               i == ACCESS_DENIED_ACE_TYPE ? "denial" : "grant", Flags, OwnRights(Acl, i, Flags),
                               OwnRights(Wanted, i, Flags));
        free(Wanted);
        free(Acl);
        free(First);
    }
    HOST_CHECK(Blocks == 0);
}

/* an object that is no file: a line shows only what an entry has of all its rights */
static void TestPlain(void)
{
    PACL Acl = AclFrom("D;;116", TRUE), New;

    HOST_CHECK(!strcmp(BoxesOf(Acl, &Kinds[0]), "-----------x"));
    HOST_CHECK(AclEditSet(Acl, &Guests, &Kinds[0], 4, FALSE, TRUE, &New) == ERROR_SUCCESS);
    HOST_CHECK(!strcmp(BoxesOf(New, &Kinds[0]), "--------x--x"));
    HOST_CHECK(OwnRights(New, ACCESS_DENIED_ACE_TYPE, 0) == 0x116 && OwnRights(New, ACCESS_ALLOWED_ACE_TYPE, 0) == 0x100116);
    LocalFree(New);
    free(Acl);

    Acl = AclFrom("A;;f01ff", TRUE);
    HOST_CHECK(!strcmp(BoxesOf(Acl, &Kinds[0]), "----------x-"));
    free(Acl);

    Acl = AclFrom("A;;1200a9", TRUE);
    HOST_CHECK(AclEditSet(Acl, &Guests, &Kinds[0], 4, TRUE, TRUE, &New) == ERROR_SUCCESS);
    HOST_CHECK(!strcmp(BoxesOf(New, &Kinds[0]), "----x-x--x--"));
    HOST_CHECK(OwnRights(New, ACCESS_DENIED_ACE_TYPE, 0) == 0x100116 && OwnRights(New, ACCESS_ALLOWED_ACE_TYPE, 0) == 0x1200a9);
    LocalFree(New);
    free(Acl);
    HOST_CHECK(Blocks == 0);
}

static ULONG UsedBy(PACL Acl)
{
    PUCHAR At = (PUCHAR)(Acl + 1);
    ULONG i;

    for (i = 0; i < Acl->AceCount; i++)
        At += ((PACE_HEADER)At)->AceSize;
    return (ULONG)(At - (PUCHAR)(Acl + 1));
}

/* denials first, then what is allowed, then what comes from the parent; each part stays as it was */
static void TestOrder(void)
{
    static const struct { const char *List, *Ordered; } Cases[] =
    {
        { "", "" },
        { "A;;1", "A;;1" },
        { "D;;1 A;;2 D;ID;4 A;ID;8 D;ID;10", "D;;1 A;;2 D;ID;4 A;ID;8 D;ID;10" },
        { "A;;1 D;;2", "D;;2 A;;1" },
        { "A;ID;1 A;;2", "A;;2 A;ID;1" },
        { "D;ID;1 D;;2", "D;;2 D;ID;1" },
        { "A;;1 D;;2 A;ID;4 A;OICI;8 D;CI;10 D;ID;20", "D;;2 D;CI;10 A;;1 A;OICI;8 A;ID;4 D;ID;20" },
    };
    PACL Acl, Ordered, New;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Acl = AclFrom(Cases[i].List, FALSE);
        Ordered = AclFrom(Cases[i].Ordered, FALSE);
        HOST_CHECK(AclEditIsOrdered(Acl) == !strcmp(Cases[i].List, Cases[i].Ordered));
        HOST_CHECK(AclEditIsOrdered(Ordered));
        FailAfter = 0;
        HOST_CHECK(AclEditReorder(Acl, &New) == ERROR_NOT_ENOUGH_MEMORY && New == NULL);
        FailAfter = MAXULONG;
        HOST_CHECK(AclEditReorder(Acl, &New) == ERROR_SUCCESS && RtlValidAcl(New));
        HOST_CHECK(New->AceCount == Ordered->AceCount && New->AclSize == Acl->AclSize);
        HOST_CHECK(RtlValidAcl(Ordered) && !memcmp(New + 1, Ordered + 1, UsedBy(Ordered)));
        LocalFree(New);
        free(Ordered);
        free(Acl);
    }
    HOST_CHECK(AclEditIsOrdered(NULL));
    HOST_CHECK(Blocks == 0);
}

/* a new account gets a line of its own, whatever kinds of entries the list has */
static void TestAdd(void)
{
    ULONG Audit[] = { 0x00140002, 1, 0x0101, 0x01000000, 0 }, i;
    PACL Acl = AclFrom("", TRUE), New = NULL;
    PACE_HEADER Ace;

    Audit[0] = (sizeof(Audit) << 16) | SYSTEM_AUDIT_ACE_TYPE;
    HOST_CHECK(NT_SUCCESS(RtlAddAce(Acl, ACL_REVISION_DS, MAXULONG, Audit, sizeof(Audit))));
    HOST_CHECK(AclEditSid((PACE_HEADER)Audit) == NULL);
    HOST_CHECK(AclEditAdd(Acl, &Guests, 0x1200a9, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE, &New) == ERROR_SUCCESS);
    HOST_CHECK(!strcmp(BoxesOf(New, &Kinds[1]), "----x-x-x-----") && New->AceCount == 3 && RtlValidAcl(New));
    for (i = 0; i < New->AceCount && NT_SUCCESS(RtlGetAce(New, i, (PVOID *)&Ace)); i++)
        if (Ace->AceType == SYSTEM_AUDIT_ACE_TYPE)
            break;
    HOST_CHECK(i < New->AceCount && !memcmp(Ace, Audit, sizeof(Audit)));
    LocalFree(New);
    free(Acl);

    /* no list at all allows everything to everybody: it has no entry to show, and becomes a list with one */
    HOST_CHECK(!strcmp(BoxesOf(NULL, &Kinds[0]), "------------"));
    HOST_CHECK(AclEditAdd(NULL, &Guests, 0x1200a9, 0, &New) == ERROR_SUCCESS && New->AceCount == 1);
    LocalFree(New);
    HOST_CHECK(AclEditRemove(NULL, &Guests, &New) == ERROR_NOT_SUPPORTED && New == NULL);
    HOST_CHECK(AclEditSet(NULL, &Guests, &Kinds[0], 5, FALSE, TRUE, &New) == ERROR_INVALID_PARAMETER && New == NULL);
    HOST_CHECK(Blocks == 0);
}

/* no memory changes nothing and loses nothing */
static void TestNoMemory(void)
{
    PACL Acl = AclFrom("D;OICI;116 A;OICI;1200a9 A;CI;4", TRUE), New;
    ULONG States[16], Special, i;
    DWORD Error;

    for (i = 0;; i++)
    {
        FailAfter = i;
        Error = AclEditSet(Acl, &Guests, &Kinds[1], 0, FALSE, TRUE, &New);
        FailAfter = MAXULONG;
        if (Error == ERROR_SUCCESS)
            break;
        HOST_CHECK(Error == ERROR_NOT_ENOUGH_MEMORY && New == NULL && Blocks == 0);
    }
    HOST_CHECK(i == 5);
    LocalFree(New);
    for (i = 0; i < 4; i++)
    {
        FailAfter = i;
        HOST_CHECK(AclEditQuery(Acl, &Guests, &Kinds[1], States, &Special) == ERROR_NOT_ENOUGH_MEMORY && Blocks == 0);
    }
    FailAfter = MAXULONG;
    free(Acl);
}

/* a list that has no room for another entry is refused, not cut */
static void TestFull(void)
{
    PACL Acl = malloc(MAXWORD), New;

    HOST_CHECK(NT_SUCCESS(RtlCreateAcl(Acl, 0xfffc, ACL_REVISION_DS)));
    while (NT_SUCCESS(RtlAddAccessAllowedAceEx(Acl, ACL_REVISION_DS, 0, 1, &World)))
        ;
    HOST_CHECK(AclEditAdd(Acl, &Guests, 0x1200a9, 0, &New) == ERROR_INVALID_ACL && New == NULL && Blocks == 0);
    free(Acl);
}

int main(void)
{
    TestRecorded();
    TestPlain();
    TestOrder();
    TestAdd();
    TestNoMemory();
    TestFull();
    return HOST_CHECK_DONE();
}
