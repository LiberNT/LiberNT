/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the security descriptor routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HAS_OWNER 1
#define HAS_GROUP 2
#define HAS_SACL 4
#define HAS_DACL 8
#define PRESENT (SE_DACL_PRESENT | SE_SACL_PRESENT)
#define OWNER_BYTES 16
#define GROUP_BYTES 12
#define SACL_BYTES 28
#define DACL_BYTES 48
#define NONE ((PVOID)(ULONG_PTR)0x55)

typedef struct _TEST_SID
{
    UCHAR Revision;
    UCHAR Count;
    SID_IDENTIFIER_AUTHORITY Authority;
    ULONG Rids[2];
} TEST_SID;

static TEST_SID Owner = { 1, 2, { SECURITY_NT_AUTHORITY }, { 32, 545 } };
static TEST_SID Group = { 1, 1, { SECURITY_NT_AUTHORITY }, { 18 } };
static ULONG Sacl[SACL_BYTES / sizeof(ULONG)];
static ULONG Dacl[DACL_BYTES / sizeof(ULONG)];

static
VOID
SetAbsolute(
    _Out_ PSECURITY_DESCRIPTOR Descriptor,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ ULONG Parts)
{
    PISECURITY_DESCRIPTOR Target = Descriptor;

    memset(Target, 0, sizeof(*Target));
    Target->Revision = SECURITY_DESCRIPTOR_REVISION;
    Target->Control = Control;
    Target->Owner = Parts & HAS_OWNER ? &Owner : NULL;
    Target->Group = Parts & HAS_GROUP ? &Group : NULL;
    Target->Sacl = Parts & HAS_SACL ? (PACL)Sacl : NULL;
    Target->Dacl = Parts & HAS_DACL ? (PACL)Dacl : NULL;
}

static
ULONG
SetRelative(
    _Out_ PVOID Buffer,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ ULONG Parts)
{
    PISECURITY_DESCRIPTOR_RELATIVE Target = Buffer;
    ULONG Offset = sizeof(*Target);

    memset(Target, 0, sizeof(*Target) + OWNER_BYTES + GROUP_BYTES + SACL_BYTES + DACL_BYTES);
    Target->Revision = SECURITY_DESCRIPTOR_REVISION;
    Target->Control = Control | SE_SELF_RELATIVE;
#define ADD(Flag, Field, Source, Size) \
    if (Parts & Flag) { Target->Field = Offset; memcpy((PUCHAR)Buffer + Offset, Source, Size); Offset += Size; }
    ADD(HAS_OWNER, Owner, &Owner, OWNER_BYTES)
    ADD(HAS_GROUP, Group, &Group, GROUP_BYTES)
    ADD(HAS_SACL, Sacl, Sacl, SACL_BYTES)
    ADD(HAS_DACL, Dacl, Dacl, DACL_BYTES)
#undef ADD
    return Offset;
}

static
ULONG
PartBytes(
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ ULONG Parts)
{
    return (Parts & HAS_OWNER ? OWNER_BYTES : 0) + (Parts & HAS_GROUP ? GROUP_BYTES : 0) +
           (Parts & HAS_SACL && Control & SE_SACL_PRESENT ? SACL_BYTES : 0) +
           (Parts & HAS_DACL && Control & SE_DACL_PRESENT ? DACL_BYTES : 0);
}

static
VOID
CheckParts(
    _In_ PSECURITY_DESCRIPTOR Descriptor,
    _In_ SECURITY_DESCRIPTOR_CONTROL Control,
    _In_ ULONG Parts,
    _In_ PCSTR Name)
{
    PVOID Part;
    BOOLEAN Present, Defaulted;

    Defaulted = 9;
    ok_ntstatus(RtlGetOwnerSecurityDescriptor(Descriptor, &Part, &Defaulted), STATUS_SUCCESS);
    ok(Parts & HAS_OWNER ? Part && !memcmp(Part, &Owner, OWNER_BYTES) : !Part, "%s %lx: owner %p\n", Name, Parts, Part);
    ok(Defaulted == ((Control & SE_OWNER_DEFAULTED) != 0), "%s %lx: owner defaulted %d\n", Name, Parts, Defaulted);
    ok_ntstatus(RtlGetGroupSecurityDescriptor(Descriptor, &Part, &Defaulted), STATUS_SUCCESS);
    ok(Parts & HAS_GROUP ? Part && !memcmp(Part, &Group, GROUP_BYTES) : !Part, "%s %lx: group %p\n", Name, Parts, Part);
    ok(Defaulted == ((Control & SE_GROUP_DEFAULTED) != 0), "%s %lx: group defaulted %d\n", Name, Parts, Defaulted);

    Part = NONE;
    Present = Defaulted = 9;
    ok_ntstatus(RtlGetSaclSecurityDescriptor(Descriptor, &Present, (PACL *)&Part, &Defaulted), STATUS_SUCCESS);
    ok(Present == ((Control & SE_SACL_PRESENT) != 0), "%s %lx: SACL present %d\n", Name, Parts, Present);
    if (Control & SE_SACL_PRESENT)
        ok(Parts & HAS_SACL ? Part && !memcmp(Part, Sacl, SACL_BYTES) : !Part, "%s %lx: SACL %p\n", Name, Parts, Part);
    else
        ok(Part == NONE && Defaulted == 9, "%s %lx: SACL %p\n", Name, Parts, Part);

    Part = NONE;
    Present = Defaulted = 9;
    ok_ntstatus(RtlGetDaclSecurityDescriptor(Descriptor, &Present, (PACL *)&Part, &Defaulted), STATUS_SUCCESS);
    ok(Present == ((Control & SE_DACL_PRESENT) != 0), "%s %lx: DACL present %d\n", Name, Parts, Present);
    if (Control & SE_DACL_PRESENT)
        ok(Parts & HAS_DACL ? Part && !memcmp(Part, Dacl, DACL_BYTES) : !Part, "%s %lx: DACL %p\n", Name, Parts, Part);
    else
        ok(Part == NONE && Defaulted == 9, "%s %lx: DACL %p\n", Name, Parts, Part);
}

static
VOID
TestConversions(VOID)
{
    static const SECURITY_DESCRIPTOR_CONTROL Controls[] = { 0, PRESENT, 0x3F7F };
    ULONGLONG Relative[32], Made[32], Large[32], Sizes64[64];
    ULONG Parts, Index, Bytes, Size, Needed[5], Sizes[5], Short;
    SECURITY_DESCRIPTOR Absolute, Result;
    ULONGLONG Buffers[4][8];
    SECURITY_DESCRIPTOR_CONTROL Control;
    PSECURITY_DESCRIPTOR Copy;
    NTSTATUS Status;

    for (Parts = 0; Parts < 16; Parts++)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Controls); Index++)
        {
            Control = Controls[Index];
            Bytes = PartBytes(Control, Parts);
            SetAbsolute(&Absolute, Control, Parts);
            Absolute.Sbz1 = 0x5A;
            CheckParts(&Absolute, Control, Parts, "absolute");
            ok(RtlValidSecurityDescriptor(&Absolute), "%lx: not valid\n", Parts);
            ok_eq_ulong(RtlLengthSecurityDescriptor(&Absolute), (ULONG)sizeof(Absolute) + Bytes);

            Size = 0;
            ok_ntstatus(RtlAbsoluteToSelfRelativeSD(&Absolute, NULL, &Size), STATUS_BUFFER_TOO_SMALL);
            ok_eq_ulong(Size, 20 + Bytes);
            Size--;
            memset(Made, 0xCC, sizeof(Made));
            ok_ntstatus(RtlMakeSelfRelativeSD(&Absolute, Made, &Size), STATUS_BUFFER_TOO_SMALL);
            ok_eq_ulong(Size, 20 + Bytes);
            ok(((PUCHAR)Made)[0] == 0xCC, "%lx: written\n", Parts);
            Size = sizeof(Made);
            ok_ntstatus(RtlAbsoluteToSelfRelativeSD(&Absolute, Made, &Size), STATUS_SUCCESS);
            ok_eq_ulong(Size, (ULONG)sizeof(Made));
            ok(((PUCHAR)Made)[1] == 0x5A && ((PISECURITY_DESCRIPTOR)Made)->Control == (Control | SE_SELF_RELATIVE),
               "%lx: wrong header\n", Parts);
            ok(((PUCHAR)Made)[20 + Bytes] == 0xCC, "%lx: written behind the end\n", Parts);
            CheckParts(Made, Control, Parts, "made");
            ok(RtlValidRelativeSecurityDescriptor(Made, 20 + Bytes, 0), "%lx: not valid\n", Parts);
            if (Bytes)
                ok(!RtlValidRelativeSecurityDescriptor(Made, 20 + Bytes - 1, 0), "%lx: valid when cut\n", Parts);
            Size = 7;
            ok_ntstatus(RtlAbsoluteToSelfRelativeSD(Made, NULL, &Size), STATUS_BAD_DESCRIPTOR_FORMAT);
            ok_eq_ulong(Size, 7UL);

            Copy = NULL;
            ok_ntstatus(RtlCopySecurityDescriptor(Made, &Copy), STATUS_SUCCESS);
            ok(Copy && !memcmp(Copy, Made, 20 + Bytes), "%lx: wrong copy\n", Parts);
            ok_size_t(RtlSizeHeap(RtlGetProcessHeap(), 0, Copy), 20 + Bytes);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Copy);

            memset(Needed, 0, sizeof(Needed));
            ok_ntstatus(RtlSelfRelativeToAbsoluteSD(Made, NULL, &Needed[0], NULL, &Needed[1], NULL, &Needed[2], NULL, &Needed[3],
                                                    NULL, &Needed[4]), STATUS_BUFFER_TOO_SMALL);
            ok(Needed[0] == sizeof(Absolute) && Needed[1] + Needed[2] + Needed[3] + Needed[4] == Bytes &&
               Needed[3] == (Parts & HAS_OWNER ? OWNER_BYTES : 0) && Needed[4] == (Parts & HAS_GROUP ? GROUP_BYTES : 0),
               "%lx: sizes %lu %lu %lu %lu %lu\n", Parts, Needed[0], Needed[1], Needed[2], Needed[3], Needed[4]);
            for (Short = 0; Short < 5; Short++)
            {
                memcpy(Sizes, Needed, sizeof(Sizes));
                if (!Sizes[Short])
                    continue;
                Sizes[Short]--;
                Status = RtlSelfRelativeToAbsoluteSD(Made, &Result, &Sizes[0], (PACL)Buffers[0], &Sizes[1], (PACL)Buffers[1],
                                                     &Sizes[2], Buffers[2], &Sizes[3], Buffers[3], &Sizes[4]);
                ok(Status == STATUS_BUFFER_TOO_SMALL, "%lx, part %lu: %lx\n", Parts, Short, Status);
                ok(!memcmp(Sizes, Needed, sizeof(Sizes)), "%lx, part %lu: wrong sizes\n", Parts, Short);
            }
            ok_ntstatus(RtlSelfRelativeToAbsoluteSD(Made, &Result, &Needed[0], (PACL)Buffers[0], &Needed[1], (PACL)Buffers[1],
                                                    &Needed[2], Buffers[2], &Needed[3], Buffers[3], &Needed[4]), STATUS_SUCCESS);
            ok(Result.Control == Control && Result.Sbz1 == 0x5A, "%lx: control %x\n", Parts, Result.Control);
            CheckParts(&Result, Control, Parts, "result");
            ok_ntstatus(RtlSelfRelativeToAbsoluteSD(&Absolute, &Result, &Needed[0], NULL, &Needed[1], NULL, &Needed[2], NULL,
                                                    &Needed[3], NULL, &Needed[4]), STATUS_BAD_DESCRIPTOR_FORMAT);

            memcpy(Large, Made, sizeof(Made));
            Size = 19;
            ok_ntstatus(RtlSelfRelativeToAbsoluteSD2(Large, &Size), STATUS_INVALID_PARAMETER);
            ok_eq_ulong(Size, 19UL);
            Size = 20;
            Status = RtlSelfRelativeToAbsoluteSD2(Large, &Size);
            if (sizeof(Absolute) > 20)
            {
                ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
                ok_eq_ulong(Size, (ULONG)ALIGN_UP_BY(sizeof(Absolute) + Bytes, sizeof(PVOID)));
                ok_ntstatus(RtlSelfRelativeToAbsoluteSD2(Large, &Size), STATUS_SUCCESS);
                ok(((PISECURITY_DESCRIPTOR)Large)->Control == Control, "%lx: control %x\n", Parts,
                   ((PISECURITY_DESCRIPTOR)Large)->Control);
                CheckParts(Large, Control, Parts, "in place");
            }
            Size = sizeof(Sizes64);
            ok_ntstatus(RtlSelfRelativeToAbsoluteSD2(&Absolute, &Size), STATUS_BAD_DESCRIPTOR_FORMAT);

            Size = SetRelative(Relative, Control, Parts);
            CheckParts(Relative, Control, Parts, "relative");
            ok_eq_ulong(RtlLengthSecurityDescriptor(Relative), 20 + Bytes);
        }
    }
    ok_ntstatus(RtlSelfRelativeToAbsoluteSD2(NULL, &Size), STATUS_INVALID_PARAMETER_1);
    ok_ntstatus(RtlSelfRelativeToAbsoluteSD2(Relative, NULL), STATUS_INVALID_PARAMETER_2);
}

static
VOID
TestControl(VOID)
{
    SECURITY_DESCRIPTOR Absolute;
    ULONGLONG Relative[32];
    PISECURITY_DESCRIPTOR Header = (PISECURITY_DESCRIPTOR)Relative;
    SECURITY_DESCRIPTOR_CONTROL Control;
    ULONG Index, Revision, Start;
    NTSTATUS Status;
    UCHAR Manager;

    for (Index = 0; Index < 3; Index++)
    {
        memset(&Absolute, 0xCC, sizeof(Absolute));
        Status = RtlCreateSecurityDescriptor(&Absolute, Index);
        ok(Status == (Index == 1 ? STATUS_SUCCESS : STATUS_UNKNOWN_REVISION), "Revision %lu: %lx\n", Index, Status);
        ok(Absolute.Revision == (Index == 1 ? 1 : 0xCC), "Revision %lu: stored %x\n", Index, Absolute.Revision);
    }

    for (Start = 0; Start < 0x40; Start += 0x3F)
    {
        for (Index = 0; Index < 4; Index++)
        {
            BOOLEAN Present = Index & 1, Defaulted = (Index & 2) != 0;
            SECURITY_DESCRIPTOR_CONTROL Expected;

            SetAbsolute(&Absolute, (SECURITY_DESCRIPTOR_CONTROL)Start, 0);
            ok_ntstatus(RtlSetDaclSecurityDescriptor(&Absolute, Present, (PACL)Dacl, Defaulted), STATUS_SUCCESS);
            Expected = (Start & ~SE_DACL_PRESENT) | (Present ? SE_DACL_PRESENT : 0);
            if (Present)
                Expected = (Expected & ~SE_DACL_DEFAULTED) | (Defaulted ? SE_DACL_DEFAULTED : 0);
            ok(Absolute.Control == Expected, "%lx, %lu: DACL control %x\n", Start, Index, Absolute.Control);
            ok(Absolute.Dacl == (Present ? (PACL)Dacl : NULL), "%lx, %lu: DACL %p\n", Start, Index, Absolute.Dacl);

            SetAbsolute(&Absolute, (SECURITY_DESCRIPTOR_CONTROL)Start, 0);
            ok_ntstatus(RtlSetSaclSecurityDescriptor(&Absolute, Present, (PACL)Sacl, Defaulted), STATUS_SUCCESS);
            Expected = (Start & ~SE_SACL_PRESENT) | (Present ? SE_SACL_PRESENT : 0);
            if (Present)
                Expected = (Expected & ~SE_SACL_DEFAULTED) | (Defaulted ? SE_SACL_DEFAULTED : 0);
            ok(Absolute.Control == Expected, "%lx, %lu: SACL control %x\n", Start, Index, Absolute.Control);

            SetAbsolute(&Absolute, (SECURITY_DESCRIPTOR_CONTROL)Start, 0);
            ok_ntstatus(RtlSetOwnerSecurityDescriptor(&Absolute, &Owner, Present), STATUS_SUCCESS);
            ok_ntstatus(RtlSetGroupSecurityDescriptor(&Absolute, &Group, Defaulted), STATUS_SUCCESS);
            Expected = (Start & ~3) | (Present ? SE_OWNER_DEFAULTED : 0) | (Defaulted ? SE_GROUP_DEFAULTED : 0);
            ok(Absolute.Control == Expected && Absolute.Owner == &Owner && Absolute.Group == &Group,
               "%lx, %lu: control %x\n", Start, Index, Absolute.Control);
        }
    }

    SetRelative(Relative, 0, 0);
    ok_ntstatus(RtlSetOwnerSecurityDescriptor(Relative, &Owner, FALSE), STATUS_INVALID_SECURITY_DESCR);
    ok_ntstatus(RtlSetGroupSecurityDescriptor(Relative, &Group, FALSE), STATUS_INVALID_SECURITY_DESCR);
    ok_ntstatus(RtlSetDaclSecurityDescriptor(Relative, TRUE, (PACL)Dacl, FALSE), STATUS_INVALID_SECURITY_DESCR);
    ok_ntstatus(RtlSetSaclSecurityDescriptor(Relative, TRUE, (PACL)Sacl, FALSE), STATUS_INVALID_SECURITY_DESCR);
    Header->Revision = 2;
    ok_ntstatus(RtlSetOwnerSecurityDescriptor(Relative, &Owner, FALSE), STATUS_UNKNOWN_REVISION);

    SetAbsolute(&Absolute, 0x14, 0);
    Absolute.Revision = 7;
    Control = 0x7777;
    Revision = 0;
    ok_ntstatus(RtlGetControlSecurityDescriptor(&Absolute, &Control, &Revision), STATUS_UNKNOWN_REVISION);
    ok(Control == 0x7777 && Revision == 7, "Control %x, revision %lu\n", Control, Revision);
    Absolute.Revision = 1;
    ok_ntstatus(RtlGetControlSecurityDescriptor(&Absolute, &Control, &Revision), STATUS_SUCCESS);
    ok(Control == 0x14 && Revision == 1, "Control %x, revision %lu\n", Control, Revision);

    for (Index = 0; Index < 16; Index++)
    {
        BOOLEAN Settable = Index >= 6 && Index <= 13;

        SetAbsolute(&Absolute, 0, 0);
        Status = RtlSetControlSecurityDescriptor(&Absolute, 1 << Index, 1 << Index);
        ok(Status == (Settable ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "Bit %lu: %lx\n", Index, Status);
        ok(Absolute.Control == (Settable ? 1 << Index : 0), "Bit %lu: control %x\n", Index, Absolute.Control);
        Absolute.Control = 0xFFFF;
        RtlSetControlSecurityDescriptor(&Absolute, 1 << Index, 0);
        ok(Absolute.Control == (Settable ? 0xFFFF & ~(1 << Index) : 0xFFFF), "Bit %lu: control %x\n", Index, Absolute.Control);

        SetAbsolute(&Absolute, 0x14, 0);
        ok_ntstatus(RtlSetAttributesSecurityDescriptor(&Absolute, 1 << Index, &Revision), STATUS_SUCCESS);
        ok(Absolute.Control == (0x14 | (Settable ? 1 << Index : 0)), "Bit %lu: control %x\n", Index, Absolute.Control);
    }
    ok_ntstatus(RtlSetControlSecurityDescriptor(&Absolute, 0x100, 0x300), STATUS_INVALID_PARAMETER);

    SetAbsolute(&Absolute, 0, 0);
    Absolute.Sbz1 = 0x55;
    Manager = 9;
    ok(!RtlGetSecurityDescriptorRMControl(&Absolute, &Manager) && Manager == 0, "Resource manager control %x\n", Manager);
    Manager = 0x66;
    RtlSetSecurityDescriptorRMControl(&Absolute, &Manager);
    ok(Absolute.Sbz1 == 0x66 && Absolute.Control == SE_RM_CONTROL_VALID, "%x, control %x\n", Absolute.Sbz1, Absolute.Control);
    Manager = 9;
    ok(RtlGetSecurityDescriptorRMControl(&Absolute, &Manager) && Manager == 0x66, "Resource manager control %x\n", Manager);
    RtlSetSecurityDescriptorRMControl(&Absolute, NULL);
    ok(Absolute.Sbz1 == 0 && Absolute.Control == 0, "%x, control %x\n", Absolute.Sbz1, Absolute.Control);
}

static
VOID
TestValid(VOID)
{
    ULONGLONG Buffer[32], Moved[33];
    PISECURITY_DESCRIPTOR_RELATIVE Relative = (PISECURITY_DESCRIPTOR_RELATIVE)Buffer;
    ULONG Size, Index, Parts;
    PULONG Offsets = &Relative->Owner;
    SECURITY_DESCRIPTOR Absolute;
    ULONG Saved;
    BOOLEAN Valid;

    ok(!RtlValidSecurityDescriptor(NULL), "NULL is valid\n");
    ok(!RtlValidSecurityDescriptor((PSECURITY_DESCRIPTOR)8), "8 is valid\n");

    for (Parts = 0; Parts < 16; Parts++)
    {
        Size = SetRelative(Buffer, PRESENT, Parts);
        for (Index = 0; Index < 32; Index++)
        {
            Valid = RtlValidRelativeSecurityDescriptor(Buffer, Size, 1UL << Index);
            ok(Valid == (Index > 1 || (Parts & (1 << Index)) != 0), "Parts %lx, required %lx: valid %d\n", Parts, 1UL << Index, Valid);
        }
    }

    Size = SetRelative(Buffer, PRESENT, 15);
    for (Index = 0; Index < 4; Index++)
    {
        static const ULONG Bad[] = { 4, 16, 1000, 0xFFFFFFF0 };
        ULONG Inner;

        Saved = Offsets[Index];
        for (Inner = 0; Inner < RTL_NUMBER_OF(Bad); Inner++)
        {
            Offsets[Index] = Bad[Inner];
            ok(!RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "Part %lu at %lx is valid\n", Index, Bad[Inner]);
        }
        Offsets[Index] = Saved + 1;
        ok(!RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "Part %lu at an odd offset is valid\n", Index);
        Offsets[Index] = Saved;
        ((PUCHAR)Buffer)[Saved] ^= 0x40;
        ok(!RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "Part %lu with a bad revision is valid\n", Index);
        ((PUCHAR)Buffer)[Saved] ^= 0x40;
    }
    ok(RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "Not valid any more\n");
    ((PUCHAR)Buffer)[Relative->Owner] = 0x11;
    ok(!RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "An owner of revision 0x11 is valid in a buffer\n");
    ok(RtlValidSecurityDescriptor(Buffer), "An owner of revision 0x11 is not valid\n");
    ((PUCHAR)Buffer)[Relative->Owner] = 1;
    Relative->Control &= ~SE_SELF_RELATIVE;
    ok(!RtlValidRelativeSecurityDescriptor(Buffer, Size, 0), "An absolute descriptor is valid\n");

    Size = SetRelative(Buffer, PRESENT, HAS_OWNER);
    for (Index = 1; Index < 4; Index++)
    {
        memcpy((PUCHAR)Moved + Index, Buffer, Size);
        ok(RtlValidRelativeSecurityDescriptor((PUCHAR)Moved + Index, Size, 0), "Not valid at offset %lu\n", Index);
    }

    SetRelative(Buffer, 0, 0);
    Relative->Dacl = Relative->Sacl = 9;
    ok(RtlValidRelativeSecurityDescriptor(Buffer, 20, 0), "A list that is not present is checked\n");
    ok(RtlValidSecurityDescriptor(Buffer), "A list that is not present is checked\n");
    SetAbsolute(&Absolute, 0, 0);
    Absolute.Dacl = (PACL)8;
    ok(RtlValidSecurityDescriptor(&Absolute), "A list that is not present is checked\n");
    Absolute.Control = SE_DACL_PRESENT;
    ok(!RtlValidSecurityDescriptor(&Absolute), "A list at 8 is valid\n");
}

static
VOID
TestCreate(VOID)
{
    SECURITY_DESCRIPTOR Descriptor, Empty;
    NTSTATUS Status;

    RtlZeroMemory(&Empty, sizeof(Empty));
    Empty.Revision = SECURITY_DESCRIPTOR_REVISION;
    RtlFillMemory(&Descriptor, sizeof(Descriptor), 0xCC);
    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    ok(Status == STATUS_SUCCESS, "Got %lx\n", Status);
    ok(!memcmp(&Descriptor, &Empty, sizeof(Descriptor)), "The descriptor is not clear\n");
}

START_TEST(RtlSecurityDescriptor)
{
    RtlCreateAcl((PACL)Sacl, SACL_BYTES, ACL_REVISION);
    RtlAddAccessAllowedAce((PACL)Sacl, ACL_REVISION, 1, &Group);
    RtlCreateAcl((PACL)Dacl, DACL_BYTES, ACL_REVISION);
    RtlAddAccessAllowedAce((PACL)Dacl, ACL_REVISION, 1, &Group);
    RtlAddAccessAllowedAce((PACL)Dacl, ACL_REVISION, 2, &Group);

    TestCreate();
    TestControl();
    TestConversions();
    TestValid();
}
