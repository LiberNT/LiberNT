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

    /* TODO: names and malformed strings are not checked: looking one up never returns on the Windows 11 reference system, which runs no security authority */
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

/* TODO: not run on Windows 11: its reference system has no security authority and never returns from these lookups */
START_TEST(SeStringSidNames2)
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
    Status = pConvert(L"SY", &Sid);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Sid != NULL)
    {
        ok_eq_uint(*RtlSubAuthorityCountSid(Sid), 1);
        ok_eq_ulong(*RtlSubAuthoritySid(Sid, 0), 18UL);
        ExFreePool(Sid);
    }

    Sid = NULL;
    Status = pConvert(L"ba", &Sid);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Sid != NULL)
    {
        ok_eq_uint(*RtlSubAuthorityCountSid(Sid), 2);
        ok_eq_ulong(*RtlSubAuthoritySid(Sid, 0), 32UL);
        ok_eq_ulong(*RtlSubAuthoritySid(Sid, 1), 544UL);
        ExFreePool(Sid);
    }

    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"S-1-5-18x", &Sid), STATUS_INVALID_SID);
    ok_eq_pointer(Sid, NULL);
    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"ZZ", &Sid), STATUS_INVALID_SID);
    ok_eq_pointer(Sid, NULL);
    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"SYX", &Sid), STATUS_INVALID_SID);
    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"", &Sid), STATUS_INVALID_SID);
    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"S-2-5-18", &Sid), STATUS_INVALID_SID);
    Sid = (PSID)1;
    ok_eq_hex(pConvert(L"S-1-5-", &Sid), STATUS_INVALID_SID);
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
