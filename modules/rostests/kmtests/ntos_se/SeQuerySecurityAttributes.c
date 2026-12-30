/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SeQuerySecurityAttributesToken behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct _TEST_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PVOID Values;
} TEST_ATTRIBUTE, *PTEST_ATTRIBUTE;

typedef struct _TEST_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    PTEST_ATTRIBUTE Attributes;
} TEST_ATTRIBUTES, *PTEST_ATTRIBUTES;

typedef NTSTATUS (NTAPI *PSE_QUERY_ATTRIBUTES)(PACCESS_TOKEN, PUNICODE_STRING, ULONG, PVOID, ULONG, PULONG);
typedef BOOLEAN (NTAPI *PSE_ATTRIBUTE_PRESENT)(PACCESS_TOKEN, PUNICODE_STRING, ULONG);

START_TEST(SeQuerySecurityAttributes)
{
    static const ULONG SidSets[] = {0, 1, 2, 3, MAXULONG};
    PSE_QUERY_ATTRIBUTES Query;
    PSE_ATTRIBUTE_PRESENT Present;
    ULONG i;
    UNICODE_STRING Name, Names[2];
    PACCESS_TOKEN Token;
    HANDLE TokenHandle;
    PTEST_ATTRIBUTES Mine, Reference;
    ULONG MineLength = 0, ReferenceLength = 0, Length;
    UCHAR Small[8];
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"SeQuerySecurityAttributesToken");
    Query = MmGetSystemRoutineAddress(&Name);
    if (!Query)
    {
        skip(FALSE, "SeQuerySecurityAttributesToken missing\n");
        return;
    }

    Token = PsReferencePrimaryToken(PsGetCurrentProcess());
    Status = ZwOpenProcessTokenEx(NtCurrentProcess(), TOKEN_QUERY, OBJ_KERNEL_HANDLE, &TokenHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        PsDereferencePrimaryToken(Token);
        return;
    }

    RtlInitUnicodeString(&Name, L"SeSecurityAttributePresent");
    Present = MmGetSystemRoutineAddress(&Name);
    ok(Present != NULL, "SeSecurityAttributePresent missing\n");
    for (i = 0; Present != NULL && i < RTL_NUMBER_OF(SidSets); i++)
    {
        RtlInitUnicodeString(&Name, L"TSA://ProcUnique");
        ok_eq_bool(Present(Token, &Name, SidSets[i]), TRUE);
        RtlInitUnicodeString(&Name, L"tsa://procunique");
        ok_eq_bool(Present(Token, &Name, SidSets[i]), TRUE);
        RtlInitUnicodeString(&Name, L"TSA://ProcUniqu");
        ok_eq_bool(Present(Token, &Name, SidSets[i]), FALSE);
        RtlInitUnicodeString(&Name, L"LIBERNT://NoSuchAttribute");
        ok_eq_bool(Present(Token, &Name, SidSets[i]), FALSE);
        RtlInitUnicodeString(&Name, L"");
        ok_eq_bool(Present(Token, &Name, SidSets[i]), FALSE);
    }

    Length = 0x77;
    ok_eq_hex(Query(Token, NULL, 0, NULL, 8, &Length), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Length, 0x77UL);
    ok_eq_hex(Query(Token, NULL, 0, Small, 0, &Length), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(Length, 0x77UL);

    Status = Query(Token, NULL, 0, NULL, 0, &MineLength);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    Status = ZwQueryInformationToken(TokenHandle, TokenSecurityAttributes, NULL, 0, &ReferenceLength);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulong(MineLength, ReferenceLength);

    Mine = ExAllocatePoolWithTag(PagedPool, MineLength + 64, 'tsAK');
    Reference = ExAllocatePoolWithTag(PagedPool, ReferenceLength + 64, 'tsAK');
    if (Mine && Reference && MineLength)
    {
        Length = 0;
        ok_eq_hex(Query(Token, NULL, 0, Mine, MineLength, &Length), STATUS_SUCCESS);
        ok_eq_ulong(Length, MineLength);
        ok_eq_hex(ZwQueryInformationToken(TokenHandle, TokenSecurityAttributes, Reference, ReferenceLength,
                                          &ReferenceLength), STATUS_SUCCESS);
        ok_eq_uint(Mine->Version, Reference->Version);
        ok_eq_ulong(Mine->AttributeCount, Reference->AttributeCount);
        if (Mine->AttributeCount && Reference->AttributeCount)
        {
            ok(RtlEqualUnicodeString(&Mine->Attributes[0].Name,
                                     &Reference->Attributes[0].Name, FALSE),
               "first attribute %wZ, %wZ expected\n", &Mine->Attributes[0].Name,
               &Reference->Attributes[0].Name);
            ok_eq_uint(Mine->Attributes[0].ValueType, Reference->Attributes[0].ValueType);
            ok_eq_ulong(Mine->Attributes[0].ValueCount, Reference->Attributes[0].ValueCount);
            ok((ULONG_PTR)Mine->Attributes >= (ULONG_PTR)Mine &&
               (ULONG_PTR)Mine->Attributes < (ULONG_PTR)Mine + MineLength, "attributes outside the buffer\n");

            Names[0] = Reference->Attributes[0].Name;
            Length = 0;
            Status = Query(Token, Names, 1, Mine, MineLength, &Length);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_ulong(Mine->AttributeCount, 1UL);
        }
        trace("attributes %lu, length %lu\n", Reference->AttributeCount, MineLength);

        RtlInitUnicodeString(&Names[1], L"LIBERNT://NoSuchAttribute");
        Length = 0x77;
        ok_eq_hex(Query(Token, &Names[1], 1, Mine, MineLength, &Length), STATUS_NOT_FOUND);
        ok_eq_ulong(Length, 0UL);
        Length = 0x77;
        ok_eq_hex(Query(Token, NULL, 0, Mine, 8, &Length), STATUS_BUFFER_TOO_SMALL);
        ok_eq_ulong(Length, MineLength);
    }
    if (Mine)
        ExFreePoolWithTag(Mine, 'tsAK');
    if (Reference)
        ExFreePoolWithTag(Reference, 'tsAK');
    ZwClose(TokenHandle);
    PsDereferencePrimaryToken(Token);
}
