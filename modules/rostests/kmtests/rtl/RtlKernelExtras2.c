/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SID lookup hash, bitmap, range list, capability and resource search runtime routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct { ULONG SidCount; PSID_AND_ATTRIBUTES SidAttr; ULONG_PTR Hash[32]; } TEST_SID_HASH;
typedef struct { ULONG64 SizeOfBitMap; PULONG64 Buffer; } TEST_BITMAP_EX;

typedef NTSTATUS (NTAPI *PHASH_INIT)(PSID_AND_ATTRIBUTES, ULONG, TEST_SID_HASH *);
typedef PSID_AND_ATTRIBUTES (NTAPI *PHASH_LOOKUP)(TEST_SID_HASH *, PSID);
typedef BOOLEAN (NTAPI *PBITS_SET_EX)(TEST_BITMAP_EX *, ULONG64, ULONG64);
typedef NTSTATUS (NTAPI *PINVERT_EX)(PRTL_RANGE_LIST, PRTL_RANGE_LIST, UCHAR, PVOID, PVOID);
typedef NTSTATUS (NTAPI *PCHECK_CAPABILITY)(HANDLE, PSID, PBOOLEAN);
typedef BOOLEAN (NTAPI *PIS_AVAILABLE)(ULONG);
typedef NTSTATUS (NTAPI *PDERIVE)(PUNICODE_STRING, PSID, PSID);
typedef NTSTATUS (NTAPI *PRES_SEARCH)(PVOID, PULONG_PTR, ULONG, ULONG, PVOID *, PULONG_PTR, PVOID, PULONG);
typedef PVOID (NTAPI *PPC_TO_FILE_HEADER)(PVOID, PVOID *);

NTSYSAPI VOID NTAPI RtlInitializeRangeList(_Out_ PRTL_RANGE_LIST RangeList);
NTSYSAPI VOID NTAPI RtlFreeRangeList(_In_ PRTL_RANGE_LIST RangeList);
NTSYSAPI NTSTATUS NTAPI RtlAddRange(_Inout_ PRTL_RANGE_LIST RangeList, _In_ ULONGLONG Start, _In_ ULONGLONG End, _In_ UCHAR Attributes, _In_ ULONG Flags, _In_opt_ PVOID UserData, _In_opt_ PVOID Owner);
NTSYSAPI NTSTATUS NTAPI RtlGetFirstRange(_In_ PRTL_RANGE_LIST RangeList, _Out_ PRTL_RANGE_LIST_ITERATOR Iterator, _Outptr_ PRTL_RANGE *Range);
NTSYSAPI NTSTATUS NTAPI RtlGetNextRange(_Inout_ PRTL_RANGE_LIST_ITERATOR Iterator, _Outptr_ PRTL_RANGE *Range, _In_ BOOLEAN MoveForwards);

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
TestSidHash(VOID)
{
    static SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    PHASH_INIT pInit = Routine(L"RtlSidHashInitialize");
    PHASH_LOOKUP pLookup = Routine(L"RtlSidHashLookup");
    struct { SID Sid; ULONG More[1]; } Sids[70], Absent;
    SID_AND_ATTRIBUTES Holders[70];
    TEST_SID_HASH Hash;
    ULONG i;

    if (!pInit || !pLookup)
    {
        skip(FALSE, "RtlSidHashInitialize or RtlSidHashLookup missing\n");
        return;
    }

    for (i = 0; i < 70; i++)
    {
        RtlInitializeSid(&Sids[i].Sid, &NtAuthority, 2);
        *RtlSubAuthoritySid(&Sids[i].Sid, 0) = 21;
        *RtlSubAuthoritySid(&Sids[i].Sid, 1) = 0x1000 + i * 0x11;
        Holders[i].Sid = &Sids[i].Sid;
        Holders[i].Attributes = i;
    }

    RtlInitializeSid(&Absent.Sid, &NtAuthority, 2);
    *RtlSubAuthoritySid(&Absent.Sid, 0) = 22;
    *RtlSubAuthoritySid(&Absent.Sid, 1) = 0x1000;

    ok_eq_hex(pInit(Holders, 3, NULL), STATUS_INVALID_PARAMETER);

    RtlFillMemory(&Hash, sizeof(Hash), 0xA5);
    ok_eq_hex(pInit(NULL, 3, &Hash), STATUS_SUCCESS);
    ok_eq_ulong(Hash.SidCount, 0UL);
    ok_eq_pointer(Hash.SidAttr, NULL);
    ok_eq_hex64((ULONG64)Hash.Hash[0], 0ULL);

    RtlFillMemory(&Hash, sizeof(Hash), 0xA5);
    ok_eq_hex(pInit(Holders, 0, &Hash), STATUS_SUCCESS);
    ok_eq_ulong(Hash.SidCount, 0UL);
    ok_eq_pointer(Hash.SidAttr, NULL);

    ok_eq_hex(pInit(Holders, 3, &Hash), STATUS_SUCCESS);
    ok_eq_ulong(Hash.SidCount, 3UL);
    ok_eq_pointer(Hash.SidAttr, Holders);
    ok_eq_hex64((ULONG64)Hash.Hash[0x0], 1ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[0x1], 2ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[0x2], 4ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[0x3], 0ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[16 + 0x0], 1ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[16 + 0x1], 2ULL);
    ok_eq_hex64((ULONG64)Hash.Hash[16 + 0x2], 4ULL);

    ok_eq_pointer(pLookup(&Hash, &Sids[1].Sid), &Holders[1]);
    ok_eq_pointer(pLookup(&Hash, &Sids[3].Sid), NULL);
    ok_eq_pointer(pLookup(&Hash, &Absent.Sid), NULL);
    ok_eq_pointer(pLookup(NULL, &Sids[1].Sid), NULL);
    ok_eq_pointer(pLookup(&Hash, NULL), NULL);

    ok_eq_hex(pInit(Holders, 70, &Hash), STATUS_SUCCESS);
    ok_eq_ulong(Hash.SidCount, 70UL);
    ok_eq_pointer(pLookup(&Hash, &Sids[63].Sid), &Holders[63]);
    ok_eq_pointer(pLookup(&Hash, &Sids[64].Sid), &Holders[64]);
    ok_eq_pointer(pLookup(&Hash, &Sids[69].Sid), &Holders[69]);
    ok_eq_pointer(pLookup(&Hash, &Absent.Sid), NULL);
}

static
VOID
TestBitsSetEx(VOID)
{
    PBITS_SET_EX pBitsSet = Routine(L"RtlAreBitsSetEx");
    ULONG64 Bits[3] = {0xFFFFFFFFFFFFFFF0ULL, 0xFFFFFFFFFFFFFFFFULL, 0x00000000000000FFULL};
    TEST_BITMAP_EX Map = {150, Bits};

    if (!pBitsSet)
    {
        skip(FALSE, "RtlAreBitsSetEx missing\n");
        return;
    }

    ok_eq_bool(pBitsSet(&Map, 4, 1), TRUE);
    ok_eq_bool(pBitsSet(&Map, 3, 1), FALSE);
    ok_eq_bool(pBitsSet(&Map, 4, 60), TRUE);
    ok_eq_bool(pBitsSet(&Map, 4, 132), TRUE);
    ok_eq_bool(pBitsSet(&Map, 4, 133), FALSE);
    ok_eq_bool(pBitsSet(&Map, 3, 2), FALSE);
    ok_eq_bool(pBitsSet(&Map, 4, 0), FALSE);
    ok_eq_bool(pBitsSet(&Map, 150, 1), FALSE);
    ok_eq_bool(pBitsSet(&Map, 100, 51), FALSE);
    ok_eq_bool(pBitsSet(&Map, 64, 64), TRUE);
}

static
VOID
TestInvertEx(VOID)
{
    PINVERT_EX pInvert = Routine(L"RtlInvertRangeListEx");
    RTL_RANGE_LIST Source, Inverted;
    RTL_RANGE_LIST_ITERATOR Iterator;
    PRTL_RANGE Range;
    NTSTATUS Status;

    if (!pInvert)
    {
        skip(FALSE, "RtlInvertRangeListEx missing\n");
        return;
    }

    RtlInitializeRangeList(&Source);
    RtlInitializeRangeList(&Inverted);
    Status = pInvert(&Inverted, &Source, 0x5A, (PVOID)0x1234, (PVOID)0x5678);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Inverted.Count, 1UL);
    Status = RtlGetFirstRange(&Inverted, &Iterator, &Range);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex64(Range->Start, 0ULL);
        ok_eq_hex64(Range->End, 0xFFFFFFFFFFFFFFFFULL);
        ok_eq_hex(Range->Attributes, 0x5A);
        ok_eq_pointer(Range->UserData, (PVOID)0x1234);
        ok_eq_pointer(Range->Owner, (PVOID)0x5678);
    }
    RtlFreeRangeList(&Inverted);

    RtlInitializeRangeList(&Inverted);
    ok_eq_hex(RtlAddRange(&Source, 0x100, 0x1FF, 0, 0, NULL, NULL), STATUS_SUCCESS);
    ok_eq_hex(RtlAddRange(&Source, 0x200, 0x2FF, 0, 0, NULL, NULL), STATUS_SUCCESS);
    ok_eq_hex(RtlAddRange(&Source, 0x1000, 0xFFFFFFFFFFFFFFFFULL, 0, 0, NULL, NULL), STATUS_SUCCESS);
    Status = pInvert(&Inverted, &Source, 7, NULL, (PVOID)1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Inverted.Count, 2UL);
    Status = RtlGetFirstRange(&Inverted, &Iterator, &Range);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex64(Range->Start, 0ULL);
        ok_eq_hex64(Range->End, 0xFFULL);
        ok_eq_hex(Range->Attributes, 7);
        ok_eq_pointer(Range->Owner, (PVOID)1);

        Status = RtlGetNextRange(&Iterator, &Range, TRUE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_hex64(Range->Start, 0x300ULL);
            ok_eq_hex64(Range->End, 0xFFFULL);
        }
    }

    RtlFreeRangeList(&Inverted);
    RtlFreeRangeList(&Source);
}

static
VOID
TestCapability(VOID)
{
    static SID_IDENTIFIER_AUTHORITY AppAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    PCHECK_CAPABILITY pCheck = Routine(L"RtlCheckTokenCapability");
    PIS_AVAILABLE pIsAvailable = Routine(L"RtlIsFunctionalityAvailable");
    PDERIVE pDerive = Routine(L"RtlDeriveCapabilitySidsFromName");
    struct { SID Sid; ULONG More[10]; } Capability, Group;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"internetClient");
    BOOLEAN Has;
    NTSTATUS Status;

    if (pCheck)
    {
        RtlInitializeSid(&Capability.Sid, &AppAuthority, 2);
        *RtlSubAuthoritySid(&Capability.Sid, 0) = SECURITY_CAPABILITY_BASE_RID;
        *RtlSubAuthoritySid(&Capability.Sid, 1) = SECURITY_CAPABILITY_INTERNET_CLIENT;

        Has = 2;
        Status = pCheck(NULL, &Capability.Sid, &Has);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_uint(Has, TRUE);

        Capability.Sid.Revision = 9;
        Has = 2;
        Status = pCheck(NULL, &Capability.Sid, &Has);
        ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
        ok_eq_uint(Has, FALSE);
    }
    else
    {
        skip(FALSE, "RtlCheckTokenCapability missing\n");
    }

    if (pIsAvailable)
    {
        ok_eq_bool(pIsAvailable(0x80), FALSE);
        ok_eq_bool(pIsAvailable(0xFFFFFFFF), FALSE);
        {
            ULONG Words[4] = {0, 0, 0, 0};
            ULONG Id;

            for (Id = 0; Id < 0x80; Id++)
                if (pIsAvailable(Id)) Words[Id / 32] |= 1UL << (Id % 32);

            ok_eq_hex(Words[0], 0x0000003EUL);
            ok_eq_hex(Words[1], 0UL);
            ok_eq_hex(Words[2], 0UL);
            ok_eq_hex(Words[3], 0UL);
        }
    }
    else
    {
        skip(FALSE, "RtlIsFunctionalityAvailable missing\n");
    }

    if (pDerive)
    {
        UNICODE_STRING Custom = RTL_CONSTANT_STRING(L"kmtCustomCapability");
        UNICODE_STRING CustomUpper = RTL_CONSTANT_STRING(L"KMTCUSTOMCAPABILITY");
        struct { SID Sid; ULONG More[10]; } Upper, UpperGroup;

        RtlZeroMemory(&Capability, sizeof(Capability));
        RtlZeroMemory(&Group, sizeof(Group));
        Status = pDerive(&Name, &Group.Sid, &Capability.Sid);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_uint(Capability.Sid.SubAuthorityCount, 2);
        ok_eq_uint(Capability.Sid.IdentifierAuthority.Value[5], 15);
        ok_eq_ulong(Capability.Sid.SubAuthority[0], 3UL);
        ok_eq_ulong(*RtlSubAuthoritySid(&Capability.Sid, 1), 1UL);
        ok_eq_uint(Group.Sid.SubAuthorityCount, 9);
        ok_eq_uint(Group.Sid.IdentifierAuthority.Value[5], 5);
        ok_eq_ulong(Group.Sid.SubAuthority[0], 32UL);
        ok_eq_hex(*RtlSubAuthoritySid(&Group.Sid, 1), 0xA5AEEF55UL);

        RtlZeroMemory(&Capability, sizeof(Capability));
        RtlZeroMemory(&Group, sizeof(Group));
        Status = pDerive(&Custom, &Group.Sid, &Capability.Sid);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_uint(Capability.Sid.SubAuthorityCount, 10);
        ok_eq_ulong(Capability.Sid.SubAuthority[0], 3UL);
        ok_eq_ulong(*RtlSubAuthoritySid(&Capability.Sid, 1), 1024UL);
        ok_eq_uint(Group.Sid.SubAuthorityCount, 9);
        ok(RtlEqualMemory(RtlSubAuthoritySid(&Capability.Sid, 2), RtlSubAuthoritySid(&Group.Sid, 1), 8 * sizeof(ULONG)),
           "the two SIDs carry different hashes\n");
        ok_eq_hex(*RtlSubAuthoritySid(&Group.Sid, 1), 0xE9AB6745UL);

        RtlZeroMemory(&Upper, sizeof(Upper));
        RtlZeroMemory(&UpperGroup, sizeof(UpperGroup));
        Status = pDerive(&CustomUpper, &UpperGroup.Sid, &Upper.Sid);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(RtlEqualMemory(&Upper, &Capability, sizeof(SID) + 9 * sizeof(ULONG)), "case changed the capability SID\n");
    }
    else
    {
        skip(FALSE, "RtlDeriveCapabilitySidsFromName missing\n");
    }
}

static
VOID
TestResourceSearch(VOID)
{
    PRES_SEARCH pSearch = Routine(L"LdrResSearchResource");
    PPC_TO_FILE_HEADER pPcToFileHeader = Routine(L"RtlPcToFileHeader");
    ULONG_PTR Path[3] = {16, 1, 0x409};
    ULONG_PTR Size = 0;
    PVOID Resource = NULL;
    PVOID Kernel;
    ULONG Language;

    if (!pSearch || !pPcToFileHeader)
    {
        skip(FALSE, "LdrResSearchResource or RtlPcToFileHeader missing\n");
        return;
    }

    pPcToFileHeader(pSearch, &Kernel);
    ok(Kernel != NULL, "the kernel's base was not found\n");
    if (Kernel == NULL)
        return;

    ok_eq_hex(pSearch(NULL, Path, 3, 0, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(pSearch(Kernel, NULL, 3, 0, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(pSearch(Kernel, Path, 3, 0, &Resource, &Size, &Language, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(pSearch(Kernel, Path, 2, 0, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(pSearch(Kernel, Path, 5, 0, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER_3);
    ok_eq_hex(pSearch(Kernel, Path, 3, 0x400, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER_4);
    ok_eq_hex(pSearch(Kernel, Path, 3, 0x100000, &Resource, &Size, NULL, NULL), STATUS_INVALID_PARAMETER_4);

    /* TODO: finding a resource is not checked: the loaded kernel image answers STATUS_INVALID_IMAGE_FORMAT on Windows 11 */
}

START_TEST(RtlKernelExtras2)
{
    TestSidHash();
    TestBitsSetEx();
    TestInvertEx();
    TestCapability();
    TestResourceSearch();
}
