/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test that one LsaFreeMemory call frees everything an LSA lookup returns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ntsecapi.h>
#include <sddl.h>

typedef struct
{
    ULONG Entries;
    PLSA_TRUST_INFORMATION Domains;
    ULONG MaxEntries;
} REFERENCED_DOMAIN_BLOCK;

typedef NTSTATUS NTAPI FN_LsaLookupSids2(LSA_HANDLE, ULONG, ULONG, PSID *, PLSA_REFERENCED_DOMAIN_LIST *, PLSA_TRANSLATED_NAME *);

static
VOID
CheckInside(
    _In_ PCSTR Name,
    _In_ PVOID Block,
    _In_ PVOID Data,
    _In_ SIZE_T Length)
{
    SIZE_T Size = HeapSize(GetProcessHeap(), 0, Block);

    ok(Size != (SIZE_T)-1, "%s: %p is not a heap block\n", Name, Block);
    ok((ULONG_PTR)Data >= (ULONG_PTR)Block, "%s: %p is before the block %p\n", Name, Data, Block);
    ok((ULONG_PTR)Data + Length <= (ULONG_PTR)Block + Size, "%s: %p + %lu is after the block %p + %lu\n", Name, Data, (ULONG)Length, Block, (ULONG)Size);
}

static
VOID
CheckDomains(
    _In_ PLSA_REFERENCED_DOMAIN_LIST Domains,
    _In_ ULONG Entries)
{
    ULONG i;

    ok_int(Domains->Entries, Entries);
    if (Domains->Entries == 0)
        return;
    ok((PVOID)Domains->Domains == (PVOID)((REFERENCED_DOMAIN_BLOCK *)Domains + 1), "Domains at %p, list at %p\n", Domains->Domains, Domains);
    CheckInside("domains", Domains, Domains->Domains, Domains->Entries * sizeof(*Domains->Domains));
    for (i = 0; i < Domains->Entries; i++)
    {
        CheckInside("domain name", Domains, Domains->Domains[i].Name.Buffer, Domains->Domains[i].Name.Length);
        CheckInside("domain sid", Domains, Domains->Domains[i].Sid, GetLengthSid(Domains->Domains[i].Sid));
    }
}

static
VOID
CheckSids(
    _In_ LSA_HANDLE Policy,
    _In_ ULONG Count,
    _In_ PSID *Sids,
    _In_opt_ FN_LsaLookupSids2 *LookupSids2)
{
    PLSA_REFERENCED_DOMAIN_LIST Domains = NULL;
    PLSA_TRANSLATED_NAME Names = NULL;
    NTSTATUS Status;
    ULONG i;

    if (LookupSids2)
        Status = LookupSids2(Policy, 0, Count, Sids, &Domains, &Names);
    else
        Status = LsaLookupSids(Policy, Count, Sids, &Domains, &Names);
    ok_ntstatus(Status, Count < 5 ? STATUS_SUCCESS : STATUS_SOME_NOT_MAPPED);
    if (!Domains || !Names)
        return;
    CheckDomains(Domains, min(Count, 3));
    for (i = 0; i < Count; i++)
        if (Names[i].Name.Buffer)
            CheckInside("name", Names, Names[i].Name.Buffer, Names[i].Name.Length);
    ok_ntstatus(LsaFreeMemory(Domains), STATUS_SUCCESS);
    ok_ntstatus(LsaFreeMemory(Names), STATUS_SUCCESS);
}

START_TEST(LsaLookupMemory)
{
    static const PCWSTR SidStrings[] = { L"S-1-5-18", L"S-1-5-32-544", L"S-1-1-0", L"S-1-5-32-545", L"S-1-5-99-1-2-3" };
    static WCHAR System[] = L"SYSTEM", Users[] = L"Users", Missing[] = L"NoSuchAccountName";
    LSA_OBJECT_ATTRIBUTES Attributes = { sizeof(Attributes) };
    LSA_UNICODE_STRING Strings[3];
    PSID Sids[RTL_NUMBER_OF(SidStrings)];
    PLSA_REFERENCED_DOMAIN_LIST Domains;
    PLSA_TRANSLATED_SID2 Translated;
    PLSA_TRANSLATED_SID OldTranslated;
    FN_LsaLookupSids2 *pLsaLookupSids2 = (FN_LsaLookupSids2 *)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "LsaLookupSids2");
    LSA_HANDLE Policy;
    NTSTATUS Status;
    ULONG Count, i;

    ok(pLsaLookupSids2 != NULL, "no LsaLookupSids2\n");
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    for (i = 0; i < RTL_NUMBER_OF(Sids); i++)
        ok(ConvertStringSidToSidW(SidStrings[i], &Sids[i]), "%ls: %lu\n", SidStrings[i], GetLastError());

    for (i = 0; i < 2 * RTL_NUMBER_OF(Sids); i++)
        CheckSids(Policy, i / 2 + 1, Sids, i % 2 ? pLsaLookupSids2 : NULL);

    RtlInitUnicodeString((PUNICODE_STRING)&Strings[0], System);
    RtlInitUnicodeString((PUNICODE_STRING)&Strings[1], Users);
    RtlInitUnicodeString((PUNICODE_STRING)&Strings[2], Missing);
    for (Count = 1; Count <= RTL_NUMBER_OF(Strings); Count++)
    {
        Domains = NULL;
        Translated = NULL;
        Status = LsaLookupNames2(Policy, 0, Count, Strings, &Domains, &Translated);
        ok_ntstatus(Status, Count < 3 ? STATUS_SUCCESS : STATUS_SOME_NOT_MAPPED);
        if (Domains && Translated)
        {
            CheckDomains(Domains, Count < 3 ? Count : 2);
            for (i = 0; i < Count; i++)
                if (Translated[i].Sid)
                    CheckInside("sid", Translated, Translated[i].Sid, GetLengthSid(Translated[i].Sid));
            ok_ntstatus(LsaFreeMemory(Domains), STATUS_SUCCESS);
            ok_ntstatus(LsaFreeMemory(Translated), STATUS_SUCCESS);
        }

        Domains = NULL;
        OldTranslated = NULL;
        Status = LsaLookupNames(Policy, Count, Strings, &Domains, &OldTranslated);
        ok_ntstatus(Status, Count < 3 ? STATUS_SUCCESS : STATUS_SOME_NOT_MAPPED);
        if (Domains && OldTranslated)
        {
            CheckDomains(Domains, Count < 3 ? Count : 2);
            ok_ntstatus(LsaFreeMemory(Domains), STATUS_SUCCESS);
            ok_ntstatus(LsaFreeMemory(OldTranslated), STATUS_SUCCESS);
        }
    }

    for (i = 0; i < RTL_NUMBER_OF(Sids); i++)
        LocalFree(Sids[i]);
    LsaClose(Policy);
}
