/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the security identifier routines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define AUTHORITY(a) { { 0, 0, 0, 0, 0, a } }

typedef struct _TEST_SID
{
    UCHAR Revision;
    UCHAR Count;
    SID_IDENTIFIER_AUTHORITY Authority;
    ULONG Rids[16];
} TEST_SID;

C_ASSERT(FIELD_OFFSET(TEST_SID, Rids) == FIELD_OFFSET(SID, SubAuthority));

typedef BOOLEAN (NTAPI *PFN_ISPACKAGE)(PSID);
typedef NTSTATUS (NTAPI *PFN_LENGTHSTRING)(PSID, PULONG);
typedef NTSTATUS (NTAPI *PFN_ALLOCATEEX)(PSID_IDENTIFIER_AUTHORITY, UCHAR, PULONG, PSID *);
typedef NTSTATUS (__cdecl *PFN_INITIALIZEEX)(PSID, PSID_IDENTIFIER_AUTHORITY, UCHAR, ...);
typedef NTSTATUS (NTAPI *PFN_TYPE)(PSID, PULONG);
typedef NTSTATUS (NTAPI *PFN_PARENT)(PSID, PSID *);
typedef BOOLEAN (NTAPI *PFN_ISPARENT)(PSID, PSID);

static SID_IDENTIFIER_AUTHORITY NtAuthority = AUTHORITY(5);

static
VOID
TestShape(VOID)
{
    static const UCHAR Revisions[] = { 0, 1, 2, 0x11, 0xF1, 0xFF };
    static const UCHAR Counts[] = { 0, 1, 15, 16, 255 };
    TEST_SID First = { 1, 2, AUTHORITY(5), { 32, 544 } }, Second;
    UCHAR Buffer[80], Fill[80];
    ULONG Index, Inner;
    BOOLEAN Expected;
    NTSTATUS Status;

    memset(Fill, 0xCC, sizeof(Fill));
    for (Index = 0; Index < RTL_NUMBER_OF(Revisions); Index++)
    {
        for (Inner = 0; Inner < RTL_NUMBER_OF(Counts); Inner++)
        {
            Second = First;
            Second.Revision = Revisions[Index];
            Second.Count = Counts[Inner];
            Expected = (Revisions[Index] & 0xF) == 1 && Counts[Inner] <= 15;
            ok(RtlValidSid(&Second) == Expected, "Revision %x, count %u: valid %d\n", Second.Revision, Second.Count, !Expected);
            ok(RtlLengthSid(&Second) == 8 + 4UL * Counts[Inner], "Count %u: length %lu\n", Second.Count, RtlLengthSid(&Second));
        }
    }
    ok(!RtlValidSid(NULL), "NULL is valid\n");
    ok(!RtlValidSid((PSID)8), "8 is valid\n");

    ok_eq_ulong(RtlLengthRequiredSid(0), 8UL);
    ok_eq_ulong(RtlLengthRequiredSid(16), 72UL);
    ok_eq_ulong(RtlLengthRequiredSid(255), 1028UL);
    ok_eq_ulong(RtlLengthRequiredSid(0x40000001), MAXULONG);

    for (Index = 0; Index < RTL_NUMBER_OF(Counts); Index++)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        Status = RtlInitializeSid(Buffer, &NtAuthority, Counts[Index]);
        ok(Status == (Counts[Index] <= 15 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "Count %u: %lx\n", Counts[Index], Status);
        ok(!memcmp(Buffer + 8, Fill, sizeof(Buffer) - 8), "Count %u: subauthorities written\n", Counts[Index]);
        ok(Buffer[0] == (Counts[Index] <= 15 ? 1 : 0xCC), "Count %u: revision %x\n", Counts[Index], Buffer[0]);
    }

    Second = First;
    ok(RtlEqualSid(&First, &Second), "Not equal\n");
    ok(RtlEqualPrefixSid(&First, &Second), "Prefix not equal\n");
    Second.Rids[1]++;
    ok(!RtlEqualSid(&First, &Second), "Equal\n");
    ok(RtlEqualPrefixSid(&First, &Second), "Prefix not equal\n");
    Second.Rids[0]++;
    ok(!RtlEqualPrefixSid(&First, &Second), "Prefix equal\n");
    Second = First;
    Second.Revision = 0x11;
    ok(!RtlEqualSid(&First, &Second), "Equal\n");
    ok(!RtlEqualPrefixSid(&First, &Second), "Prefix equal\n");
    First.Revision = Second.Revision = 7;
    ok(RtlEqualSid(&First, &Second), "Not equal\n");
    ok(RtlEqualPrefixSid(&First, &Second), "Prefix not equal\n");
    First.Count = Second.Count = 16;
    ok(RtlEqualSid(&First, &Second), "16 subauthorities are not equal\n");
    ok(RtlEqualPrefixSid(&First, &Second), "16 subauthorities have no equal prefix\n");
    First.Count = Second.Count = 0;
    ok(RtlEqualSid(&First, &Second), "Not equal\n");
    ok(RtlEqualPrefixSid(&First, &Second), "Prefix not equal\n");
    Second.Authority.Value[5]++;
    ok(!RtlEqualSid(&First, &Second), "Equal\n");
    ok(!RtlEqualPrefixSid(&First, &Second), "Prefix equal\n");
}

static
VOID
TestCopies(VOID)
{
    TEST_SID Sid = { 3, 2, AUTHORITY(5), { 32, 544 } }, One = { 1, 1, AUTHORITY(5), { 18 } }, None = { 1, 0, AUTHORITY(5) };
    SID_AND_ATTRIBUTES Source[3] = { { &One, 1 }, { &Sid, 2 }, { &None, 3 } }, Target[3];
    static const ULONG Areas[] = { 0, 11, 12, 27, 28, 35, 36, 40 };
    static const ULONG Copied[] = { 0, 0, 1, 1, 2, 2, 3, 3 };
    static const ULONG Offsets[] = { 0, 12, 28 };
    UCHAR Buffer[64], Fill[64];
    ULONG Index, Inner, Left;
    NTSTATUS Status;
    PSID Next;

    memset(Fill, 0xCC, sizeof(Fill));
    memset(Buffer, 0xCC, sizeof(Buffer));
    ok_ntstatus(RtlCopySid(15, Buffer, &Sid), STATUS_BUFFER_TOO_SMALL);
    ok(!memcmp(Buffer, Fill, sizeof(Fill)), "The buffer changed\n");
    ok_ntstatus(RtlCopySid(16, Buffer, &Sid), STATUS_SUCCESS);
    ok(!memcmp(Buffer, &Sid, 16) && Buffer[16] == 0xCC, "Wrong copy\n");

    for (Index = 0; Index < RTL_NUMBER_OF(Areas); Index++)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        memset(Target, 0xCC, sizeof(Target));
        Next = (PSID)7;
        Left = 7;
        Status = RtlCopySidAndAttributesArray(3, Source, Areas[Index], Target, Buffer, &Next, &Left);
        ok(Status == (Areas[Index] >= 36 ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL), "%lu bytes: %lx\n", Areas[Index], Status);
        if (Areas[Index] >= 36)
            ok(Next == Buffer + 36 && Left == Areas[Index] - 36, "%lu bytes: next %p, left %lu\n", Areas[Index], Next, Left);
        else
            ok(Next == (PSID)7 && Left == 7, "%lu bytes: next %p, left %lu\n", Areas[Index], Next, Left);
        for (Inner = 0; Inner < 3; Inner++)
        {
            if (Inner < Copied[Index])
            {
                ok(Target[Inner].Sid == Buffer + Offsets[Inner] && Target[Inner].Attributes == Inner + 1, "%lu bytes: entry %lu\n",
                   Areas[Index], Inner);
                ok(!memcmp(Target[Inner].Sid, Source[Inner].Sid, RtlLengthSid(Source[Inner].Sid)), "%lu bytes: SID %lu\n",
                   Areas[Index], Inner);
            }
            else
            {
                ok(!memcmp(&Target[Inner], Fill, sizeof(Target[Inner])), "%lu bytes: entry %lu written\n", Areas[Index], Inner);
            }
        }
    }
}

static
VOID
TestAllocation(VOID)
{
    PFN_ALLOCATEEX AllocateEx = (PFN_ALLOCATEEX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlAllocateAndInitializeSidEx");
    PFN_INITIALIZEEX InitializeEx = (PFN_INITIALIZEEX)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlInitializeSidEx");
    TEST_SID Expected = { 1, 0, AUTHORITY(5) }, Direct;
    ULONG Rids[16];
    ULONG Index;
    NTSTATUS Status;
    PSID Sid;

    ok(AllocateEx != NULL, "RtlAllocateAndInitializeSidEx is missing\n");
    ok(InitializeEx != NULL, "RtlInitializeSidEx is missing\n");
    for (Index = 0; Index < 16; Index++)
        Expected.Rids[Index] = Rids[Index] = Index + 1;

    for (Index = 0; Index <= 16; Index++)
    {
        Expected.Count = (UCHAR)Index;
        Sid = (PSID)7;
        Status = RtlAllocateAndInitializeSid(&NtAuthority, (UCHAR)Index, 1, 2, 3, 4, 5, 6, 7, 8, &Sid);
        ok(Status == (Index <= 8 ? STATUS_SUCCESS : STATUS_INVALID_SID), "Count %lu: %lx\n", Index, Status);
        if (NT_SUCCESS(Status))
        {
            ok(!memcmp(Sid, &Expected, 8 + 4 * Index), "Count %lu: wrong SID\n", Index);
            ok(RtlFreeSid(Sid) == NULL, "Count %lu: not freed\n", Index);
        }
        else
        {
            ok(Sid == (PSID)7, "Count %lu: SID %p\n", Index, Sid);
        }

        if (AllocateEx)
        {
            Sid = (PSID)7;
            Status = AllocateEx(&NtAuthority, (UCHAR)Index, Rids, &Sid);
            ok(Status == (Index <= 15 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "Ex, count %lu: %lx\n", Index, Status);
            if (NT_SUCCESS(Status))
            {
                ok(!memcmp(Sid, &Expected, 8 + 4 * Index), "Ex, count %lu: wrong SID\n", Index);
                RtlFreeSid(Sid);
            }
            else
            {
                ok(Sid == (PSID)7, "Ex, count %lu: SID %p\n", Index, Sid);
            }
        }

        if (InitializeEx)
        {
            memset(&Direct, 0xCC, sizeof(Direct));
            Status = InitializeEx(&Direct, &NtAuthority, (UCHAR)Index, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16);
            ok(Status == (Index <= 15 ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "Initialize, count %lu: %lx\n", Index, Status);
            if (NT_SUCCESS(Status))
                ok(!memcmp(&Direct, &Expected, 8 + 4 * Index) && Direct.Rids[Index] == 0xCCCCCCCC, "Initialize, count %lu: wrong SID\n", Index);
            else
                ok(Direct.Revision == 0xCC, "Initialize, count %lu: revision %x\n", Index, Direct.Revision);
        }
    }
}

static
VOID
TestStrings(VOID)
{
    static const struct
    {
        TEST_SID Sid;
        NTSTATUS Status;
        PCWSTR String;
        ULONG Length;
    } Tests[] =
    {
        { { 1, 2, AUTHORITY(5), { 32, 544 } }, STATUS_SUCCESS, L"S-1-5-32-544", 72 },
        { { 1, 0, AUTHORITY(5) }, STATUS_SUCCESS, L"S-1-5", 28 },
        { { 1, 1, AUTHORITY(0), { 0 } }, STATUS_SUCCESS, L"S-1-0-0", 50 },
        { { 1, 1, AUTHORITY(5), { MAXULONG } }, STATUS_SUCCESS, L"S-1-5-4294967295", 50 },
        { { 1, 1, { { 1, 2, 3, 4, 5, 6 } }, { 7 } }, STATUS_SUCCESS, L"S-1-0x10203040506-7", 58 },
        { { 1, 1, { { 0, 1, 0, 0, 0, 0 } }, { 7 } }, STATUS_SUCCESS, L"S-1-0x100000000-7", 58 },
        { { 1, 1, { { 0, 0, 0xFF, 0xFF, 0xFF, 0xFF } }, { 7 } }, STATUS_SUCCESS, L"S-1-4294967295-7", 50 },
        { { 1, 1, { { 0xAB, 0xCD, 0xEF, 0, 0, 1 } }, { 7 } }, STATUS_SUCCESS, L"S-1-0xABCDEF000001-7", 58 },
        { { 0x11, 1, AUTHORITY(5), { 7 } }, STATUS_INVALID_SID, NULL, 50 },
        { { 2, 1, AUTHORITY(5), { 7 } }, STATUS_INVALID_SID, NULL, 0 },
        { { 1, 16, AUTHORITY(5), { 7 } }, STATUS_INVALID_SID, NULL, 0 },
    };
    PFN_LENGTHSTRING LengthString = (PFN_LENGTHSTRING)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlLengthSidAsUnicodeString");
    TEST_SID Longest;
    WCHAR Buffer[40];
    UNICODE_STRING String;
    ULONG Index, Length;
    NTSTATUS Status;

    ok(LengthString != NULL, "RtlLengthSidAsUnicodeString is missing\n");
    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        RtlInitEmptyUnicodeString(&String, NULL, 0);
        Status = RtlConvertSidToUnicodeString(&String, (PSID)&Tests[Index].Sid, TRUE);
        ok(Status == Tests[Index].Status, "%lu: %lx\n", Index, Status);
        if (Tests[Index].String)
        {
            ok(String.Buffer && !wcscmp(String.Buffer, Tests[Index].String), "%lu: %S\n", Index, String.Buffer);
            ok(String.Length == wcslen(Tests[Index].String) * sizeof(WCHAR), "%lu: length %u\n", Index, String.Length);
            ok(String.MaximumLength == String.Length + sizeof(WCHAR), "%lu: maximum length %u\n", Index, String.MaximumLength);
            RtlFreeUnicodeString(&String);
        }
        else
        {
            ok(String.Buffer == NULL, "%lu: buffer %p\n", Index, String.Buffer);
        }

        if (!LengthString)
            continue;
        Length = 0;
        Status = LengthString((PSID)&Tests[Index].Sid, &Length);
        ok(Status == (Tests[Index].Length ? STATUS_SUCCESS : STATUS_INVALID_SID), "%lu: length status %lx\n", Index, Status);
        ok(Length == Tests[Index].Length, "%lu: %lu bytes\n", Index, Length);
    }

    memset(&Longest, 0xFF, sizeof(Longest));
    Longest.Revision = 1;
    Longest.Count = 15;
    ok_ntstatus(RtlConvertSidToUnicodeString(&String, &Longest, TRUE), STATUS_SUCCESS);
    ok_int(String.Length, 366);
    RtlFreeUnicodeString(&String);
    if (LengthString)
    {
        ok_ntstatus(LengthString(&Longest, &Length), STATUS_SUCCESS);
        ok_eq_ulong(Length, 366UL);
    }

    for (Index = 0; Index <= 28; Index++)
    {
        memset(Buffer, 0xCC, sizeof(Buffer));
        String.Buffer = Buffer;
        String.Length = 7;
        String.MaximumLength = (USHORT)Index;
        Status = RtlConvertSidToUnicodeString(&String, (PSID)&Tests[0].Sid, FALSE);
        ok(Status == (Index > 24 ? STATUS_SUCCESS : STATUS_BUFFER_OVERFLOW), "%lu bytes: %lx\n", Index, Status);
        ok(String.Length == (Index > 24 ? 24 : 7) && String.MaximumLength == Index, "%lu bytes: %u/%u\n", Index, String.Length,
           String.MaximumLength);
        ok(Buffer[0] == (Index > 24 ? L'S' : 0xCCCC), "%lu bytes: starts with %x\n", Index, Buffer[0]);
        ok(Buffer[12] == (Index > 25 ? UNICODE_NULL : 0xCCCC), "%lu bytes: ends with %x\n", Index, Buffer[12]);
    }
}

static
VOID
TestAppContainers(VOID)
{
    static const struct
    {
        TEST_SID Sid;
        BOOLEAN Package;
        BOOLEAN Capability;
        ULONG Type;
    } Tests[] =
    {
        { { 1, 8, AUTHORITY(15), { 2, 1, 2, 3, 4, 5, 6, 7 } }, TRUE, FALSE, ParentAppContainerSidType },
        { { 1, 12, AUTHORITY(15), { 2, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } }, TRUE, FALSE, ChildAppContainerSidType },
        { { 1, 9, AUTHORITY(15), { 2, 1, 2, 3, 4, 5, 6, 7, 8 } }, TRUE, FALSE, InvalidAppContainerSidType },
        { { 1, 15, AUTHORITY(15), { 2, 1 } }, TRUE, FALSE, InvalidAppContainerSidType },
        { { 1, 2, AUTHORITY(15), { 2, 1 } }, TRUE, FALSE, InvalidAppContainerSidType },
        { { 1, 1, AUTHORITY(15), { 2 } }, FALSE, FALSE, NotAppContainerSidType },
        { { 1, 0, AUTHORITY(15), { 2, 1 } }, FALSE, FALSE, NotAppContainerSidType },
        { { 1, 2, AUTHORITY(15), { 3, 1 } }, FALSE, TRUE, NotAppContainerSidType },
        { { 1, 1, AUTHORITY(15), { 3 } }, FALSE, FALSE, NotAppContainerSidType },
        { { 1, 10, AUTHORITY(15), { 3, 1024 } }, FALSE, TRUE, NotAppContainerSidType },
        { { 1, 8, AUTHORITY(5), { 2, 1, 2, 3, 4, 5, 6, 7 } }, FALSE, FALSE, NotAppContainerSidType },
        { { 1, 8, AUTHORITY(15), { 4, 1, 2, 3, 4, 5, 6, 7 } }, FALSE, FALSE, NotAppContainerSidType },
        { { 2, 8, AUTHORITY(15), { 2, 1, 2, 3, 4, 5, 6, 7 } }, FALSE, FALSE, NotAppContainerSidType },
    };
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PFN_ISPACKAGE IsPackage = (PFN_ISPACKAGE)GetProcAddress(Ntdll, "RtlIsPackageSid");
    PFN_ISPACKAGE IsCapability = (PFN_ISPACKAGE)GetProcAddress(Ntdll, "RtlIsCapabilitySid");
    PFN_TYPE GetType = (PFN_TYPE)GetProcAddress(Ntdll, "RtlGetAppContainerSidType");
    PFN_PARENT GetParentSid = (PFN_PARENT)GetProcAddress(Ntdll, "RtlGetAppContainerParent");
    PFN_ISPARENT IsParent = (PFN_ISPARENT)GetProcAddress(Ntdll, "RtlIsParentOfChildAppContainer");
    TEST_SID Other;
    ULONG Index, Type;
    BOOLEAN Usable;
    NTSTATUS Status;
    PSID Parent;

    ok(IsPackage && IsCapability && GetType && GetParentSid && IsParent, "A function is missing\n");
    if (!IsCapability || !GetType || !GetParentSid || !IsParent)
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        PSID Sid = (PSID)&Tests[Index].Sid;

        if (IsPackage)
            ok(IsPackage(Sid) == Tests[Index].Package, "%lu: package %d\n", Index, !Tests[Index].Package);
        ok(IsCapability(Sid) == Tests[Index].Capability, "%lu: capability %d\n", Index, !Tests[Index].Capability);

        Type = 99;
        Usable = Tests[Index].Type == ParentAppContainerSidType || Tests[Index].Type == ChildAppContainerSidType;
        Status = GetType(Sid, &Type);
        ok(Status == (Usable ? STATUS_SUCCESS : STATUS_NOT_APPCONTAINER), "%lu: type status %lx\n", Index, Status);
        ok(Type == Tests[Index].Type, "%lu: type %lu\n", Index, Type);

        Parent = (PSID)7;
        Status = GetParentSid(Sid, &Parent);
        if (Tests[Index].Type == ChildAppContainerSidType)
        {
            ok(Status == STATUS_SUCCESS, "%lu: parent status %lx\n", Index, Status);
            ok(Parent && RtlEqualSid(Parent, (PSID)&Tests[0].Sid), "%lu: wrong parent\n", Index);
            RtlFreeSid(Parent);
        }
        else
        {
            ok(Status == STATUS_INVALID_PARAMETER, "%lu: parent status %lx\n", Index, Status);
            ok(Parent == NULL, "%lu: parent %p\n", Index, Parent);
        }
        ok(IsParent((PSID)&Tests[0].Sid, Sid) == (Index == 1), "%lu: child of the first\n", Index);
        ok(IsParent(Sid, (PSID)&Tests[1].Sid) == (Index == 0), "%lu: parent of the second\n", Index);
    }

    Other = Tests[0].Sid;
    Other.Rids[7]++;
    ok(!IsParent(&Other, (PSID)&Tests[1].Sid), "Another package is the parent\n");
}

START_TEST(RtlSid)
{
    TestShape();
    TestCopies();
    TestAllocation();
    TestStrings();
    TestAppContainers();
}
