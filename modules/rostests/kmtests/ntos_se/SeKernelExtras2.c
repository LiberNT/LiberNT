/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     String SIDs, linked tokens, signing levels and a token's gathered access information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef NTSTATUS (NTAPI *PSTRING_TO_SID)(PCWSTR, PSID *);
typedef NTSTATUS (NTAPI *PGET_LINKED)(ULONG, PACCESS_TOKEN, PACCESS_TOKEN *);
typedef BOOLEAN (NTAPI *PCOMPARE_LEVELS)(UCHAR, UCHAR);
typedef NTSTATUS (NTAPI *PSET_SESSION)(HANDLE, ULONG);
typedef NTSTATUS (NTAPI *PQUERY_ATTRIBUTES)(PTOKEN_ACCESS_INFORMATION, PUNICODE_STRING, ULONG, PVOID, ULONG, PULONG);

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
TestStringSid(VOID)
{
    PSTRING_TO_SID pConvert = Routine(L"SeConvertStringSidToSid");
    PSID Sid;
    NTSTATUS Status;

    if (!pConvert)
    {
        skip(FALSE, "SeConvertStringSidToSid missing\n");
        return;
    }

    Sid = NULL;
    Status = pConvert(L"S-1-5-21-1-2-3-500", &Sid);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Sid != NULL)
    {
        ok_eq_uint(*RtlSubAuthorityCountSid(Sid), 5);
        ok_eq_ulong(*RtlSubAuthoritySid(Sid, 0), 21UL);
        ok_eq_ulong(*RtlSubAuthoritySid(Sid, 4), 500UL);
        ok_eq_uint(((PISID)Sid)->IdentifierAuthority.Value[5], 5);
        ExFreePool(Sid);
    }

    Sid = (PSID)1;
    ok_eq_hex(pConvert(NULL, &Sid), STATUS_INVALID_PARAMETER);
    ok_eq_hex(pConvert(L"S-1-5-18", NULL), STATUS_INVALID_PARAMETER);
}

static
VOID
TestLinkedToken(VOID)
{
    PGET_LINKED pGetLinked = Routine(L"SeGetLinkedToken");
    PACCESS_TOKEN Token = PsReferencePrimaryToken(PsGetCurrentProcess());
    PACCESS_TOKEN Linked;
    NTSTATUS Status;

    if (!pGetLinked)
    {
        skip(FALSE, "SeGetLinkedToken missing\n");
        PsDereferencePrimaryToken(Token);
        return;
    }

    Linked = (PACCESS_TOKEN)1;
    ok_eq_hex(pGetLinked(1, Token, &Linked), STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Linked, NULL);
    Linked = (PACCESS_TOKEN)1;
    ok_eq_hex(pGetLinked(4, Token, &Linked), STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Linked, NULL);

    Linked = NULL;
    Status = pGetLinked(2, Token, &Linked);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Linked != NULL)
    {
        ok(Linked != Token, "the token itself came back\n");
        ok_eq_uint(SeTokenType(Linked), TokenPrimary);
        ObDereferenceObject(Linked);
    }

    Linked = NULL;
    Status = pGetLinked(3, Token, &Linked);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Linked != NULL)
        ObDereferenceObject(Linked);

    PsDereferencePrimaryToken(Token);
}

static
VOID
TestAccessInformation(VOID)
{
    PQUERY_ATTRIBUTES pQuery = Routine(L"SeQuerySecurityAttributesTokenAccessInformation");
    PACCESS_TOKEN Token = PsReferencePrimaryToken(PsGetCurrentProcess());
    PTOKEN_ACCESS_INFORMATION Information = NULL;
    UCHAR Buffer[512];
    ULONG Length;
    NTSTATUS Status;

    Status = SeQueryInformationToken(Token, TokenAccessInformation, (PVOID *)&Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Information != NULL)
    {
        LUID Id;

        ok(Information->SidHash != NULL, "no SID hash\n");
        ok(Information->RestrictedSidHash != NULL, "no restricted SID hash\n");
        ok(Information->Privileges != NULL, "no privileges\n");
        ok_eq_uint(Information->TokenType, TokenPrimary);
        SeQueryAuthenticationIdToken(Token, &Id);
        ok_eq_hex(Information->AuthenticationId.LowPart, Id.LowPart);
        if (Information->SidHash != NULL)
        {
            ok(Information->SidHash->SidCount != 0, "no SIDs hashed\n");
            ok(Information->SidHash->SidAttr != NULL, "no SID array\n");
        }
        if (Information->RestrictedSidHash != NULL)
            ok_eq_ulong(Information->RestrictedSidHash->SidCount, 0UL);
        ok(Information->CapabilitiesHash != NULL, "no capabilities hash\n");
        ok_eq_ulong(Information->AppContainerNumber, 0UL);
        ok_eq_pointer(Information->PackageSid, NULL);

        if (pQuery)
        {
            Length = 0xDEADBEEF;
            ok_eq_hex(pQuery(Information, NULL, 0, Buffer, 0, &Length), STATUS_INVALID_PARAMETER);
            ok_eq_hex(pQuery(Information, NULL, 0, NULL, sizeof(Buffer), &Length), STATUS_INVALID_PARAMETER);

            Length = 0;
            Status = pQuery(Information, NULL, 0, NULL, 0, &Length);
            ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
            ok(Length != 0 && Length <= sizeof(Buffer), "needs %lu bytes\n", Length);

            if (Length != 0 && Length <= sizeof(Buffer))
            {
                ULONG Needed = Length;

                Status = pQuery(Information, NULL, 0, Buffer, sizeof(Buffer), &Length);
                ok_eq_hex(Status, STATUS_SUCCESS);
                ok_eq_ulong(Length, Needed);
            }
        }
        else
        {
            skip(FALSE, "SeQuerySecurityAttributesTokenAccessInformation missing\n");
        }

        ExFreePool(Information);
    }

    PsDereferencePrimaryToken(Token);
}

START_TEST(SeStringSidNames2)
{
    static const struct
    {
        PCWSTR String;
        NTSTATUS Status;
        UCHAR Revision;
        UCHAR Count;
        ULONGLONG Authority;
        ULONG First;
        ULONG Last;
    } Cases[] =
    {
        { L"SY", STATUS_INVALID_SID },
        { L"ba", STATUS_INVALID_SID },
        { L"WD", STATUS_INVALID_SID },
        { L"ZZ", STATUS_INVALID_SID },
        { L"SYX", STATUS_INVALID_SID },
        { L"", STATUS_INVALID_SID },
        { L"S", STATUS_INVALID_SID },
        { L"S-", STATUS_INVALID_SID },
        { L"S-1", STATUS_INVALID_SID },
        { L"S-1-5", STATUS_INVALID_SID },
        { L"S-1-5-", STATUS_INVALID_SID },
        { L"S-1-5-18-", STATUS_INVALID_SID },
        { L"S-1-5-18x", STATUS_INVALID_SID },
        { L"S-1-5--18", STATUS_INVALID_SID },
        { L"S-1-5-+18", STATUS_INVALID_SID },
        { L" S-1-5-18", STATUS_INVALID_SID },
        { L"S-1-5-18 ", STATUS_INVALID_SID },
        { L"S-256-5-18", STATUS_INVALID_SID },
        { L"S-1-281474976710656-7", STATUS_INVALID_SID },
        { L"S-1-5-18", STATUS_SUCCESS, 1, 1, 5, 18, 18 },
        { L"s-1-5-18", STATUS_SUCCESS, 1, 1, 5, 18, 18 },
        { L"S-01-05-018", STATUS_SUCCESS, 1, 1, 5, 18, 18 },
        { L"S-1-0x5-0x12", STATUS_SUCCESS, 1, 1, 5, 18, 18 },
        { L"S-1-0X5-0XaB", STATUS_SUCCESS, 1, 1, 5, 171, 171 },
        { L"S-0-5-18", STATUS_SUCCESS, 0, 1, 5, 18, 18 },
        { L"S-2-5-18", STATUS_SUCCESS, 2, 1, 5, 18, 18 },
        { L"S-255-5-18", STATUS_SUCCESS, 255, 1, 5, 18, 18 },
        { L"S-1-5-4294967295", STATUS_SUCCESS, 1, 1, 5, 4294967295UL, 4294967295UL },
        { L"S-1-5-4294967296", STATUS_SUCCESS, 1, 1, 5, 4294967295UL, 4294967295UL },
        { L"S-1-281474976710655-7", STATUS_SUCCESS, 1, 1, 0xFFFFFFFFFFFFULL, 7, 7 },
        { L"S-1-5-32-544", STATUS_SUCCESS, 1, 2, 5, 32, 544 },
        { L"S-1-5-1-2-3-4-5-6-7-8-9-10-11-12-13-14-15", STATUS_SUCCESS, 1, 15, 5, 1, 15 },
    };
    PSTRING_TO_SID pConvert = Routine(L"SeConvertStringSidToSid");
    ULONGLONG Authority;
    NTSTATUS Status;
    ULONG Index, Byte;
    PISID Sid;

    if (!pConvert)
    {
        skip(FALSE, "SeConvertStringSidToSid missing\n");
        return;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        /* The output starts as NULL every time: Windows 11 releases what it finds there when it refuses the string */
        Sid = NULL;
        Status = pConvert(Cases[Index].String, (PSID *)&Sid);
        ok(Status == Cases[Index].Status, "[%ls] returned 0x%lx, expected 0x%lx\n", Cases[Index].String, Status, Cases[Index].Status);
        if (!NT_SUCCESS(Status) || Sid == NULL)
        {
            ok(Sid == NULL, "[%ls] left %p\n", Cases[Index].String, Sid);
            continue;
        }

        Authority = 0;
        for (Byte = 0; Byte < sizeof(Sid->IdentifierAuthority.Value); Byte++)
            Authority = (Authority << 8) | Sid->IdentifierAuthority.Value[Byte];

        ok(Sid->Revision == Cases[Index].Revision, "[%ls] revision %u\n", Cases[Index].String, Sid->Revision);
        ok(Sid->SubAuthorityCount == Cases[Index].Count, "[%ls] count %u\n", Cases[Index].String, Sid->SubAuthorityCount);
        ok(Authority == Cases[Index].Authority, "[%ls] authority 0x%I64x\n", Cases[Index].String, Authority);
        if (Sid->SubAuthorityCount != 0)
        {
            ok(*RtlSubAuthoritySid(Sid, 0) == Cases[Index].First, "[%ls] first %lu\n", Cases[Index].String, *RtlSubAuthoritySid(Sid, 0));
            ok(*RtlSubAuthoritySid(Sid, Sid->SubAuthorityCount - 1) == Cases[Index].Last, "[%ls] last %lu\n",
               Cases[Index].String, *RtlSubAuthoritySid(Sid, Sid->SubAuthorityCount - 1));
        }
        ExFreePool(Sid);
    }
}

START_TEST(SeStringSid2)
{
    TestStringSid();
}

START_TEST(SeLinkedToken2)
{
    TestLinkedToken();
}

START_TEST(SeAccessInformation2)
{
    TestAccessInformation();
}

START_TEST(SeKernelExtras2)
{
    PCOMPARE_LEVELS pCompare = Routine(L"SeCompareSigningLevels");
    PSET_SESSION pSetSession = Routine(L"SeSetSessionIdTokenWithLinked");

    if (pCompare)
    {
        static const USHORT Dominated[16] =
        {
            0x0001, 0x0003, 0x020F, 0x000B, 0x021F, 0x027B, 0x025B, 0x028F,
            0x037F, 0x0003, 0x0003, 0x0B7F, 0x13FF, 0x0003, 0x53FF, 0x0003,
        };
        UCHAR First, Second;

        for (First = 0; First < 16; First++)
        {
            ULONG Row = 0;

            for (Second = 0; Second < 16; Second++)
                if (pCompare(First, Second)) Row |= 1UL << Second;

            ok(Row == Dominated[First], "signing level %u dominates 0x%04lx, expected 0x%04x\n", First, Row, Dominated[First]);
        }
    }
    else
    {
        skip(FALSE, "SeCompareSigningLevels missing\n");
    }

    if (pSetSession)
        ok_eq_hex(pSetSession((HANDLE)(ULONG_PTR)0x7FFFFFF0, 0), STATUS_INVALID_HANDLE);
    else
        skip(FALSE, "SeSetSessionIdTokenWithLinked missing\n");
}
