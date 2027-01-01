/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the access control list routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ACL_BYTES 400
#define ACE_OFFSET sizeof(ACL)

typedef struct _TEST_SID
{
    UCHAR Revision;
    UCHAR Count;
    SID_IDENTIFIER_AUTHORITY Authority;
    ULONG Rids[2];
} TEST_SID;

typedef union _TEST_ACL
{
    ACL Header;
    UCHAR Bytes[ACL_BYTES];
    ULONG Longs[ACL_BYTES / sizeof(ULONG)];
} TEST_ACL;

static TEST_SID Users = { 1, 2, { SECURITY_NT_AUTHORITY }, { 32, 545 } };
static TEST_SID System = { 1, 1, { SECURITY_NT_AUTHORITY }, { 18 } };
static GUID Object = { 1, 2, 3, { 4, 5, 6, 7, 8, 9, 10, 11 } };
static GUID Inherited = { 17, 18, 19, { 4, 5, 6, 7, 8, 9, 10, 11 } };

static
VOID
SetAcl(
    _Out_ TEST_ACL *Acl,
    _In_ UCHAR Revision,
    _In_ USHORT Size,
    _In_ USHORT Count)
{
    memset(Acl, 0, sizeof(*Acl));
    Acl->Header.AclRevision = Revision;
    Acl->Header.AclSize = Size;
    Acl->Header.AceCount = Count;
}

static
PUCHAR
SetAce(
    _Inout_ TEST_ACL *Acl,
    _In_ UCHAR Type,
    _In_ USHORT Size)
{
    PACE_HEADER Ace = (PACE_HEADER)(Acl->Bytes + ACE_OFFSET);

    Ace->AceType = Type;
    Ace->AceSize = Size;
    return (PUCHAR)Ace;
}

static
VOID
TestCreate(VOID)
{
    static const struct
    {
        ULONG Size;
        ULONG Revision;
        NTSTATUS Status;
        USHORT Stored;
    } Tests[] =
    {
        { 7, 2, STATUS_BUFFER_TOO_SMALL }, { 7, 9, STATUS_BUFFER_TOO_SMALL }, { 8, 1, STATUS_INVALID_PARAMETER },
        { 8, 5, STATUS_INVALID_PARAMETER }, { 8, 2, STATUS_SUCCESS, 8 }, { 11, 3, STATUS_SUCCESS, 8 },
        { 13, 4, STATUS_SUCCESS, 12 }, { 0xFFFC, 2, STATUS_SUCCESS, 0xFFFC }, { 0xFFFD, 2, STATUS_INVALID_PARAMETER },
        { 0x10008, 2, STATUS_INVALID_PARAMETER },
    };
    TEST_ACL Acl;
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        memset(&Acl, 0xCC, sizeof(Acl));
        Status = RtlCreateAcl(&Acl.Header, Tests[Index].Size, Tests[Index].Revision);
        ok(Status == Tests[Index].Status, "%lu: %lx\n", Index, Status);
        if (NT_SUCCESS(Tests[Index].Status))
        {
            ok(Acl.Header.AclRevision == Tests[Index].Revision && Acl.Header.Sbz1 == 0 && Acl.Header.AceCount == 0 &&
               Acl.Header.Sbz2 == 0, "%lu: wrong header\n", Index);
            ok(Acl.Header.AclSize == Tests[Index].Stored, "%lu: size %x\n", Index, Acl.Header.AclSize);
        }
        else
        {
            ok(Acl.Longs[0] == 0xCCCCCCCC, "%lu: header written\n", Index);
        }
        ok(Acl.Longs[2] == 0xCCCCCCCC, "%lu: written behind the header\n", Index);
    }
}

static
VOID
TestValidSizes(VOID)
{
    static const struct
    {
        UCHAR Type;
        UCHAR Revision;
        UCHAR SidOffset;
        UCHAR MinimumSid;
        ULONG ObjectFlags;
    } Types[] =
    {
        { 0, 2, 8, 8 }, { 1, 2, 8, 8 }, { 2, 2, 8, 8 }, { 3, 2, 8, 8 }, { 9, 2, 8, 8 }, { 0xA, 2, 8, 8 }, { 0xD, 2, 8, 8 },
        { 0xE, 2, 8, 8 }, { 0x11, 2, 8, 8 }, { 0x13, 2, 8, 8 }, { 0x14, 2, 8, 8 },
        { 5, 4, 12, 12, 0 }, { 6, 4, 28, 12, 1 }, { 7, 4, 28, 12, 2 }, { 8, 4, 44, 12, 3 }, { 0xB, 4, 12, 12, 0 },
        { 0xC, 4, 28, 12, 1 }, { 0xF, 4, 28, 12, 2 }, { 0x10, 4, 44, 12, 0xFFFFFFFF },
    };
    ULONG Index, Count, Size, Revision, Needed;
    BOOLEAN Expected, Valid;
    TEST_ACL Acl;
    PUCHAR Ace;

    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        for (Count = 0; Count < 4; Count++)
        {
            Needed = Types[Index].SidOffset + max(8 + 4 * Count, Types[Index].MinimumSid);
            for (Size = Needed - 5; Size < Needed + 6; Size++)
            {
                SetAcl(&Acl, 4, 200, 1);
                Ace = SetAce(&Acl, Types[Index].Type, (USHORT)Size);
                if (Types[Index].SidOffset != 8)
                    *(PULONG)(Ace + 8) = Types[Index].ObjectFlags;
                Ace[Types[Index].SidOffset] = SID_REVISION;
                Ace[Types[Index].SidOffset + 1] = (UCHAR)Count;
                Expected = Size >= Needed && Size % 4 == 0;
                Valid = RtlValidAcl(&Acl.Header);
                ok(Valid == Expected, "Type %x, %lu subauthorities, %lu bytes: valid %d\n", Types[Index].Type, Count, Size, Valid);
            }
        }

        for (Revision = 1; Revision < 6; Revision++)
        {
            SetAcl(&Acl, (UCHAR)Revision, 200, 1);
            Ace = SetAce(&Acl, Types[Index].Type, 80);
            if (Types[Index].SidOffset != 8)
                *(PULONG)(Ace + 8) = Types[Index].ObjectFlags;
            Ace[Types[Index].SidOffset] = SID_REVISION;
            Valid = RtlValidAcl(&Acl.Header);
            ok(Valid == (Revision >= Types[Index].Revision && Revision <= 4), "Type %x, revision %lu: valid %d\n",
               Types[Index].Type, Revision, Valid);
        }
    }

    for (Index = 0x16; Index < 0x100; Index += 0x33)
    {
        for (Size = 0; Size < 7; Size++)
        {
            SetAcl(&Acl, 2, 200, 1);
            SetAce(&Acl, (UCHAR)Index, (USHORT)Size);
            Valid = RtlValidAcl(&Acl.Header);
            ok(Valid == (Size >= 4), "Type %lx, %lu bytes: valid %d\n", Index, Size, Valid);
        }
    }

    for (Size = 0; Size < 12; Size++)
    {
        SetAcl(&Acl, 2, (USHORT)Size, 0);
        ok(RtlValidAcl(&Acl.Header) == (Size >= 8), "%lu bytes: valid %d\n", Size, Size < 8);
    }
    ok(!RtlValidAcl(NULL), "NULL is valid\n");
    memset(&Acl, 0, sizeof(Acl));
    Acl.Bytes[1] = Acl.Bytes[34] = 2;
    Acl.Bytes[3] = Acl.Bytes[36] = 8;
    ok(!RtlValidAcl((PACL)(Acl.Bytes + 1)), "An odd address is valid\n");
    ok(RtlValidAcl((PACL)(Acl.Bytes + 34)), "An even address is not valid\n");
}

static
VOID
TestSpecialEntries(VOID)
{
    static const UCHAR Values[] = { 1, 2, 3, 5, 6, 0x10 };
    TEST_ACL Acl;
    PUCHAR Ace, Attribute;
    ULONG Index, Bit;

    for (Index = 0; Index < 4; Index++)
    {
        SetAcl(&Acl, 3, 200, 1);
        Ace = SetAce(&Acl, ACCESS_ALLOWED_COMPOUND_ACE_TYPE, 36);
        *(PUSHORT)(Ace + 8) = (USHORT)Index;
        memcpy(Ace + 12, &System, 12);
        memcpy(Ace + 24, &System, 12);
        ok(RtlValidAcl(&Acl.Header) == (Index == 1), "Compound type %lu\n", Index);
    }
    *(PUSHORT)(Ace + 8) = 1;
    Ace[24] = 2;
    ok(!RtlValidAcl(&Acl.Header), "The second SID is not checked\n");
    Ace[24] = 1;
    Acl.Header.AclRevision = 2;
    ok(!RtlValidAcl(&Acl.Header), "A compound entry is valid in revision 2\n");
    Acl.Header.AclRevision = 3;
    *(PUSHORT)(Ace + 2) = 32;
    ok(!RtlValidAcl(&Acl.Header), "A cut compound entry is valid\n");

    SetAcl(&Acl, 2, 200, 1);
    Ace = SetAce(&Acl, SYSTEM_ACCESS_FILTER_ACE_TYPE, 28);
    memcpy(Ace + 8, &System, 12);
    memcpy(Ace + 20, "artx", 4);
    ok(RtlValidAcl(&Acl.Header), "A filter is not valid\n");
    Ace[23] = 'y';
    ok(!RtlValidAcl(&Acl.Header), "A filter without signature is valid\n");
    Ace[23] = 'x';
    *(PUSHORT)(Ace + 2) = 24;
    ok(!RtlValidAcl(&Acl.Header), "A filter without condition is valid\n");

    for (Index = 0; Index < 0x12; Index++)
    {
        SetAcl(&Acl, 2, 200, 1);
        Ace = SetAce(&Acl, SYSTEM_RESOURCE_ATTRIBUTE_ACE_TYPE, 20 + 0x28);
        memcpy(Ace + 8, &System, 12);
        Attribute = Ace + 20;
        *(PULONG)Attribute = 0x20;
        *(PUSHORT)(Attribute + 4) = (USHORT)Index;
        *(PULONG)(Attribute + 12) = 1;
        *(PULONG)(Attribute + 16) = 0x18;
        *(PULONG)(Attribute + 0x18) = 1;
        memcpy(Attribute + 0x20, L"abc", 8);
        ok(RtlValidAcl(&Acl.Header) == (memchr(Values, Index, sizeof(Values)) && Index), "Attribute of type %lx\n", Index);
        if (Index != 1)
            continue;

        for (Bit = 0; Bit < 32; Bit++)
        {
            *(PULONG)(Attribute + 8) = 1UL << Bit;
            ok(RtlValidAcl(&Acl.Header) == (Bit < 6 || Bit >= 16), "Attribute flag %lu\n", Bit);
        }
        *(PULONG)(Attribute + 8) = 0;
        *(PUSHORT)(Attribute + 6) = 1;
        ok(!RtlValidAcl(&Acl.Header), "The reserved field is not checked\n");
        *(PUSHORT)(Attribute + 6) = 0;
        *(PULONG)(Attribute + 12) = 0;
        ok(!RtlValidAcl(&Acl.Header), "No value is valid\n");
        *(PULONG)(Attribute + 12) = 0x40000001;
        ok(!RtlValidAcl(&Acl.Header), "Too many values are valid\n");
        *(PULONG)(Attribute + 12) = 1;
        *(PULONG)(Attribute + 16) = 0x20;
        ok(RtlValidAcl(&Acl.Header), "A value at the end is not valid\n");
        *(PULONG)(Attribute + 16) = 0x21;
        ok(!RtlValidAcl(&Acl.Header), "A cut value is valid\n");
        *(PULONG)(Attribute + 16) = 0x18;
        *(PULONG)Attribute = 0x24;
        ok(RtlValidAcl(&Acl.Header), "A name at the end is not valid\n");
        *(PULONG)Attribute = 0x26;
        ok(!RtlValidAcl(&Acl.Header), "A name behind the end is valid\n");
        *(PULONG)Attribute = 0x20;
        *(PUSHORT)(Attribute + 0x26) = L'd';
        ok(!RtlValidAcl(&Acl.Header), "A name without end is valid\n");
    }
}

static
NTSTATUS
Add(
    _In_ ULONG Kind,
    _Inout_ PACL Acl,
    _In_ ULONG Revision,
    _In_ ULONG Flags,
    _In_ PSID Sid)
{
    switch (Kind)
    {
        case 0: return RtlAddAccessAllowedAceEx(Acl, Revision, Flags, 0x12345678, Sid);
        case 1: return RtlAddAccessDeniedAceEx(Acl, Revision, Flags, 0x12345678, Sid);
        case 2: return RtlAddAuditAccessAceEx(Acl, Revision, Flags, 0x12345678, Sid, FALSE, FALSE);
        case 3: return RtlAddAccessAllowedObjectAce(Acl, Revision, Flags, 0x12345678, &Object, NULL, Sid);
        case 4: return RtlAddAccessDeniedObjectAce(Acl, Revision, Flags, 0x12345678, NULL, &Inherited, Sid);
        case 5: return RtlAddAuditAccessObjectAce(Acl, Revision, Flags, 0x12345678, &Object, &Inherited, Sid, FALSE, FALSE);
        case 6: return RtlAddAccessAllowedObjectAce(Acl, Revision, Flags, 0x12345678, NULL, NULL, Sid);
        case 7: return RtlAddAccessDeniedObjectAce(Acl, Revision, Flags, 0x12345678, NULL, NULL, Sid);
        default: return RtlAddAuditAccessObjectAce(Acl, Revision, Flags, 0x12345678, NULL, NULL, Sid, FALSE, FALSE);
    }
}

static
VOID
TestAdd(VOID)
{
    static const struct
    {
        ULONG ValidFlags;
        UCHAR Type;
        UCHAR SidOffset;
        UCHAR ObjectFlags;
    } Kinds[] =
    {
        { 0x3F, 0, 8 }, { 0x1F, 1, 8 }, { 0xDF, 2, 8 }, { 0x1F, 5, 28, 1 }, { 0x1F, 6, 28, 2 }, { 0xDF, 7, 44, 3 },
        { 0x3F, 0, 8 }, { 0x1F, 1, 8 }, { 0xDF, 2, 8 },
    };
    TEST_SID BadSid = { 2, 1, { SECURITY_NT_AUTHORITY }, { 18 } };
    ULONG Kind, Flags, AclRevision, Revision, Size;
    PACCESS_ALLOWED_ACE Ace;
    NTSTATUS Status, Expected;
    TEST_ACL Acl;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
    {
        BOOLEAN IsObject = Kinds[Kind].SidOffset != 8;

        for (Flags = 0; Flags < 0x200; Flags += Flags < 0x20 ? 1 : 0x10)
        {
            SetAcl(&Acl, 2, 200, 0);
            Status = Add(Kind, &Acl.Header, 4, Flags, &Users);
            Expected = (Flags & ~Kinds[Kind].ValidFlags) ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
            ok(Status == Expected, "Kind %lu, flags %lx: %lx\n", Kind, Flags, Status);
            if (NT_SUCCESS(Status))
            {
                Ace = (PACCESS_ALLOWED_ACE)(&Acl.Header + 1);
                ok(Ace->Header.AceFlags == Flags && Ace->Header.AceType == Kinds[Kind].Type &&
                   Ace->Header.AceSize == Kinds[Kind].SidOffset + 16 && Ace->Mask == 0x12345678, "Kind %lu: wrong entry\n", Kind);
                ok(!memcmp((PUCHAR)Ace + Kinds[Kind].SidOffset, &Users, 16), "Kind %lu: wrong SID\n", Kind);
                if (IsObject)
                    ok(Ace->SidStart == Kinds[Kind].ObjectFlags, "Kind %lu: object flags %lx\n", Kind, Ace->SidStart);
                ok(Acl.Header.AceCount == 1 && Acl.Header.AclRevision == 4, "Kind %lu: wrong header\n", Kind);
            }
            else
            {
                ok(Acl.Header.AceCount == 0 && Acl.Header.AclRevision == 2, "Kind %lu: header changed\n", Kind);
            }
        }

        for (AclRevision = 0; AclRevision < 6; AclRevision++)
        {
            for (Revision = 0; Revision < 7; Revision++)
            {
                SetAcl(&Acl, (UCHAR)AclRevision, 200, 0);
                Status = Add(Kind, &Acl.Header, Revision, 0, &Users);
                if (AclRevision > 4 || Revision > 4 || (IsObject && Revision < 4))
                    Expected = STATUS_REVISION_MISMATCH;
                else
                    Expected = AclRevision < 2 ? STATUS_INVALID_ACL : STATUS_SUCCESS;
                ok(Status == Expected, "Kind %lu, revisions %lu and %lu: %lx\n", Kind, AclRevision, Revision, Status);
                if (NT_SUCCESS(Expected))
                    ok(Acl.Header.AclRevision == max(AclRevision, Revision), "Kind %lu, revisions %lu and %lu: %u\n", Kind,
                       AclRevision, Revision, Acl.Header.AclRevision);
            }
        }

        for (Size = 8 + Kinds[Kind].SidOffset + 14; Size < 8UL + Kinds[Kind].SidOffset + 18; Size++)
        {
            SetAcl(&Acl, 4, (USHORT)Size, 0);
            Status = Add(Kind, &Acl.Header, 4, 0, &Users);
            Expected = Size < 8UL + Kinds[Kind].SidOffset + 16 ? STATUS_ALLOTTED_SPACE_EXCEEDED : STATUS_SUCCESS;
            ok(Status == Expected, "Kind %lu, %lu bytes: %lx\n", Kind, Size, Status);
        }

        SetAcl(&Acl, 9, 200, 0);
        ok(Add(Kind, &Acl.Header, 9, 0xFFFF, &BadSid) == STATUS_INVALID_SID, "Kind %lu: the SID is not checked first\n", Kind);
        ok(Add(Kind, &Acl.Header, 4, 0xFFFF, &Users) == STATUS_REVISION_MISMATCH, "Kind %lu: the revision is not second\n", Kind);
        SetAcl(&Acl, 2, 200, 1);
        ok(Add(Kind, &Acl.Header, 4, 0xFFFF, &Users) == STATUS_INVALID_PARAMETER, "Kind %lu: the flags are not third\n", Kind);
        ok(Add(Kind, &Acl.Header, 4, 0, &Users) == STATUS_INVALID_ACL, "Kind %lu: a damaged list is used\n", Kind);
    }

    for (Flags = 0; Flags < 4; Flags++)
    {
        SetAcl(&Acl, 2, 200, 0);
        ok_ntstatus(RtlAddAuditAccessAce(&Acl.Header, 2, 1, &System, Flags & 1, Flags & 2), STATUS_SUCCESS);
        ok(Acl.Bytes[9] == Flags << 6, "Audit %lu: flags %x\n", Flags, Acl.Bytes[9]);
    }
}

static
VOID
TestList(VOID)
{
    ULONG Index, Length, Expected;
    ACL_SIZE_INFORMATION Sizes;
    ULONG Revision;
    TEST_ACL Acl, List;
    NTSTATUS Status;
    PVOID Ace;

    memset(&List, 0, sizeof(List));
    for (Index = 0; Index < 2; Index++)
    {
        List.Bytes[20 * Index] = ACCESS_DENIED_ACE_TYPE;
        List.Bytes[20 * Index + 2] = 20;
        memcpy(&List.Bytes[20 * Index + 8], &System, 12);
    }

    for (Length = 0; Length <= 40; Length++)
    {
        SetAcl(&Acl, 2, 200, 0);
        Status = RtlAddAce(&Acl.Header, 3, 0, &List, Length);
        ok(Status == (Length % 20 ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS), "%lu bytes: %lx\n", Length, Status);
        ok(Acl.Header.AceCount == (Length % 20 ? 0 : Length / 20), "%lu bytes: %u entries\n", Length, Acl.Header.AceCount);
        ok(Acl.Header.AclRevision == (Length % 20 ? 2 : 3), "%lu bytes: revision %u\n", Length, Acl.Header.AclRevision);
    }

    for (Index = 0; Index < 6; Index++)
    {
        SetAcl(&Acl, 2, 200, 0);
        RtlAddAccessAllowedAce(&Acl.Header, 2, 0x10, &System);
        RtlAddAccessAllowedAce(&Acl.Header, 2, 0x11, &Users);
        Status = RtlAddAce(&Acl.Header, 2, Index == 5 ? MAXULONG : Index, &List, 20);
        ok(Status == STATUS_SUCCESS, "Index %lu: %lx\n", Index, Status);
        Expected = min(Index, 2);
        Ace = NULL;
        ok_ntstatus(RtlGetAce(&Acl.Header, Expected, &Ace), STATUS_SUCCESS);
        ok(Ace && !memcmp(Ace, &List, 20), "Index %lu: wrong entry at %lu\n", Index, Expected);

        ok_ntstatus(RtlDeleteAce(&Acl.Header, Expected), STATUS_SUCCESS);
        ok(Acl.Header.AceCount == 2 && Acl.Longs[3] == 0x10 && Acl.Longs[8] == 0x11, "Index %lu: wrong rest\n", Index);
        ok(Acl.Longs[13] == 0 && Acl.Longs[15] == 0, "Index %lu: the freed space is not cleared\n", Index);
    }
    ok_ntstatus(RtlDeleteAce(&Acl.Header, 2), STATUS_INVALID_PARAMETER);

    for (Index = 0; Index < 0x18; Index++)
    {
        for (Revision = 2; Revision < 5; Revision++)
        {
            SetAcl(&Acl, 4, 200, 0);
            List.Bytes[0] = (UCHAR)Index;
            Status = RtlAddAce(&Acl.Header, Revision, 0, &List, 20);
            Expected = Index == 4 ? 3 : Index >= 5 && Index <= 8 ? 4 : 2;
            ok(Status == (Revision < Expected ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS), "Type %lx, revision %lu: %lx\n",
               Index, Revision, Status);
        }
    }
    List.Bytes[0] = 0;
    SetAcl(&Acl, 2, 27, 0);
    ok_ntstatus(RtlAddAce(&Acl.Header, 2, 0, &List, 20), STATUS_BUFFER_TOO_SMALL);
    SetAcl(&Acl, 1, 200, 0);
    ok_ntstatus(RtlAddAce(&Acl.Header, 2, 0, &List, 20), STATUS_INVALID_PARAMETER);

    SetAcl(&Acl, 2, 28, 2);
    memcpy(Acl.Bytes + 8, &List, 20);
    Ace = NULL;
    ok_ntstatus(RtlGetAce(&Acl.Header, 1, &Ace), STATUS_INVALID_PARAMETER);
    ok(Ace == Acl.Bytes + 28, "Entry behind the end at %p\n", Ace);
    Ace = NULL;
    ok_ntstatus(RtlGetAce(&Acl.Header, 2, &Ace), STATUS_INVALID_PARAMETER);
    ok(Ace == NULL, "Entry %p\n", Ace);

    SetAcl(&Acl, 3, 100, 0);
    RtlAddAccessAllowedAce(&Acl.Header, 2, 1, &System);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Sizes, 0, 0), STATUS_INVALID_INFO_CLASS);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Sizes, 11, AclSizeInformation), STATUS_BUFFER_TOO_SMALL);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Sizes, 12, AclSizeInformation), STATUS_SUCCESS);
    ok(Sizes.AceCount == 1 && Sizes.AclBytesInUse == 28 && Sizes.AclBytesFree == 72, "%lu entries, %lu used, %lu free\n",
       Sizes.AceCount, Sizes.AclBytesInUse, Sizes.AclBytesFree);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Revision, 3, AclRevisionInformation), STATUS_BUFFER_TOO_SMALL);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Revision, 4, AclRevisionInformation), STATUS_SUCCESS);
    ok_eq_ulong(Revision, 3UL);
    Acl.Header.AclRevision = 1;
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Sizes, 0, 0), STATUS_INVALID_PARAMETER);
    Acl.Header.AclRevision = 3;
    ok_ntstatus(RtlSetInformationAcl(&Acl.Header, &Revision, 4, AclSizeInformation), STATUS_INVALID_INFO_CLASS);
    ok_ntstatus(RtlSetInformationAcl(&Acl.Header, &Revision, 3, AclRevisionInformation), STATUS_BUFFER_TOO_SMALL);
    Revision = 2;
    ok_ntstatus(RtlSetInformationAcl(&Acl.Header, &Revision, 4, AclRevisionInformation), STATUS_INVALID_PARAMETER);
    Revision = 5;
    ok_ntstatus(RtlSetInformationAcl(&Acl.Header, &Revision, 4, AclRevisionInformation), STATUS_SUCCESS);
    ok_int(Acl.Header.AclRevision, 5);
    SetAcl(&Acl, 2, 28, 1);
    SetAce(&Acl, 0, 24);
    ok_ntstatus(RtlQueryInformationAcl(&Acl.Header, &Sizes, 12, AclSizeInformation), STATUS_SUCCESS);
    ok(Sizes.AclBytesInUse == 28 && Sizes.AclBytesFree == 0, "%lu used, %lu free\n", Sizes.AclBytesInUse, Sizes.AclBytesFree);
}

START_TEST(RtlAcl)
{
    TestCreate();
    TestValidSizes();
    TestSpecialEntries();
    TestAdd();
    TestList();
}
