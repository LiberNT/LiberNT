/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A change of token attributes that runs out of memory changes nothing, and a query never reads replaced ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/se/setokenattr.c"
#include <hostrt.h>
#include <stdlib.h>

const LUID SeTcbPrivilege = {SE_TCB_PRIVILEGE, 0};

static LONG Blocks, AllocationsLeft = MAXLONG;
static LONG Holders;
static BOOLEAN Exclusive;
static PTOKEN Raced;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PSIZE_T Block;

    if (AllocationsLeft == 0) return NULL;
    AllocationsLeft--;
    Block = malloc(NumberOfBytes + 2 * sizeof(SIZE_T));
    Block[0] = NumberOfBytes;
    memset(Block + 2, 0xCD, NumberOfBytes);
    Blocks++;
    return Block + 2;
}

/* What is freed is overwritten, so that reading it afterwards gives a wrong answer */
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    PSIZE_T Block = (PSIZE_T)P - 2;

    HOST_CHECK(Tag == TAG_SE_ATTRIBUTE);
    memset(P, 0xDD, Block[0]);
    Blocks--;
    free(Block);
}

VOID NTAPI ExAllocateLocallyUniqueId(PLUID Luid)
{
    static ULONG Last = 100;

    Luid->LowPart = ++Last;
    Luid->HighPart = 0;
}

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    return TRUE;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource)
{
    return Exclusive;
}

ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource)
{
    return Holders;
}

VOID SepAcquireTokenLockExclusive(PTOKEN Token)
{
    HOST_CHECK(Holders == 0);
    Holders++;
    Exclusive = TRUE;
}

VOID SepReleaseTokenLock(PTOKEN Token)
{
    HOST_CHECK(Holders == 1);
    Holders--;
    Exclusive = FALSE;
}

static NTSTATUS Set(PTOKEN Token, PCWSTR Name, ULONG Operation, PULONG64 Values, ULONG Count)
{
    SEP_TOKEN_ATTRIBUTE Attributes[2];
    ULONG Operations[2] = {Operation, Operation};
    SEP_TOKEN_ATTRIBUTES Information = {1, 0, 2, Attributes};
    SEP_TOKEN_ATTRIBUTES_CHANGE Change = {&Information, Operations};

    RtlZeroMemory(Attributes, sizeof(Attributes));
    RtlInitUnicodeString(&Attributes[0].Name, Name);
    Attributes[0].ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64;
    Attributes[0].ValueCount = Count;
    Attributes[0].Values = Values;
    Attributes[1] = Attributes[0];
    RtlInitUnicodeString(&Attributes[1].Name, L"T://SECOND");
    return SepSetSecurityAttributes(Token, &Change, KernelMode);
}

/* Another thread replaces the attribute just before this one gets the lock */
VOID SepAcquireTokenLockShared(PTOKEN Token)
{
    static ULONG64 New[] = {11, 12};

    if (Raced == Token)
    {
        Raced = NULL;
        HOST_CHECK(Set(Token, L"TSA://ProcUnique", SEP_ATTRIBUTES_REPLACE, New, 2) == STATUS_SUCCESS);
    }
    HOST_CHECK(Holders == 0);
    Holders++;
}

/* Every answer is placed at the same address, so that two of them can be compared */
static VOID Answer(PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information, PULONG64 Buffer, ULONG Length)
{
    ULONG Needed;

    RtlZeroMemory(Buffer, Length);
    HOST_CHECK(SepAnswerSecurityAttributes(Information, NULL, 0, Buffer, Length, 0x1000, &Needed) == STATUS_SUCCESS);
}

static BOOLEAN AllPackages(PTOKEN Token)
{
    BOOLEAN Answers;

    SepAcquireTokenLockShared(Token);
    Answers = SepAnswersToAllPackages(Token);
    SepReleaseTokenLock(Token);
    return Answers;
}

static PSEP_SECURITY_ATTRIBUTE_VALUE FirstValue(PSEP_SECURITY_ATTRIBUTE Attribute)
{
    HOST_CHECK(!IsListEmpty(&Attribute->Values));
    return CONTAINING_RECORD(Attribute->Values.Flink, SEP_SECURITY_ATTRIBUTE_VALUE, Link);
}

/* What a dump of a Windows 11 token shows between two changes */
static VOID CheckAtRest(PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information)
{
    PSEP_SECURITY_ATTRIBUTE_VALUE Value;
    PSEP_SECURITY_ATTRIBUTE Attribute;
    PLIST_ENTRY Link, Inner;
    ULONG Attributes = 0, Values;

    HOST_CHECK(Information->WorkingSecurityAttributeCount == 0);
    HOST_CHECK(IsListEmpty(&Information->WorkingSecurityAttributesList));
    for (Link = Information->SecurityAttributesList.Flink; Link != &Information->SecurityAttributesList; Link = Link->Flink)
    {
        Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
        HOST_CHECK(Link->Flink->Blink == Link);
        HOST_CHECK(Attribute->State == SEP_ATTRIBUTE_IN_TOKEN);
        HOST_CHECK(Attribute->Name.Buffer == (PWCH)(Attribute + 1));
        HOST_CHECK(Attribute->Name.MaximumLength == Attribute->Name.Length);
        HOST_CHECK(Attribute->RemovedValueCount == 0);
        HOST_CHECK(Attribute->WorkingValueCount == 0);
        HOST_CHECK(IsListEmpty(&Attribute->WorkingValues));
        for (Inner = Attribute->Values.Flink, Values = 0; Inner != &Attribute->Values; Inner = Inner->Flink, Values++)
        {
            Value = CONTAINING_RECORD(Inner, SEP_SECURITY_ATTRIBUTE_VALUE, Link);
            HOST_CHECK(Inner->Flink->Blink == Inner);
            HOST_CHECK(Value->State == SEP_ATTRIBUTE_IN_TOKEN);
        }
        HOST_CHECK(Values == Attribute->ValueCount);
        Attributes++;
    }
    HOST_CHECK(Attributes == Information->SecurityAttributeCount);
}

static ULONG64 ValueSum(PTOKEN Token, PCUNICODE_STRING Name)
{
    PSEP_SECURITY_ATTRIBUTE Attribute = SepFindAttribute(&Token->pSecurityAttributes->SecurityAttributesList, Name);
    PLIST_ENTRY Link;
    ULONG64 Sum = 0;

    if (Attribute == NULL) return 0;
    for (Link = Attribute->Values.Flink; Link != &Attribute->Values; Link = Link->Flink)
        Sum = Sum * 16 + CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link)->Number;
    return Sum;
}

/* Taking values from the front, the middle and the end leaves the others in order */
static VOID TestValueList(VOID)
{
    static ULONG64 All[] = {1, 2, 3, 4, 5}, Middle[] = {3}, Ends[] = {5, 1}, More[] = {6, 7}, Missing[] = {2, 9}, Rest[] = {4, 2, 7, 6};
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"T://FIRST");
    TOKEN Token = {0};

    HOST_CHECK(SepMakeSecurityAttributes(NULL, &Token.pSecurityAttributes) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_ADD, All, 5) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0x12345);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_DELETE, Middle, 1) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0x1245);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_DELETE, Missing, 2) == STATUS_NOT_FOUND);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0x1245);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_DELETE, Ends, 2) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0x24);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_ADD, More, 2) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0x2467);
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_DELETE, Rest, 4) == STATUS_SUCCESS);
    CheckAtRest(Token.pSecurityAttributes);
    HOST_CHECK(ValueSum(&Token, &Name) == 0);

    SepFreeSecurityAttributes(Token.pSecurityAttributes);
    HOST_CHECK(Blocks == 0);
}

static VOID TestSetFailures(VOID)
{
    static ULONG64 First[] = {1, 2}, Second[] = {3, 4};
    static const ULONG Operations[] = {SEP_ATTRIBUTES_ADD, SEP_ATTRIBUTES_REPLACE, SEP_ATTRIBUTES_REPLACE_ALL};
    ULONG64 Before[64], After[64];
    TOKEN Token = {0};
    LONG Held, Allowed;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Operations); i++)
    {
        HOST_CHECK(SepMakeSecurityAttributes(NULL, &Token.pSecurityAttributes) == STATUS_SUCCESS);
        HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_ADD, First, 2) == STATUS_SUCCESS);
        Answer(Token.pSecurityAttributes, Before, sizeof(Before));
        Held = Blocks;

        for (Allowed = 0; ; Allowed++)
        {
            AllocationsLeft = Allowed;
            Status = Set(&Token, L"T://FIRST", Operations[i], Second, 2);
            AllocationsLeft = MAXLONG;
            HOST_CHECK(Holders == 0);
            if (NT_SUCCESS(Status)) break;

            Answer(Token.pSecurityAttributes, After, sizeof(After));
            HOST_CHECK_MSG(Status == STATUS_NO_MEMORY, "operation %u, allocation %d: %08x", Operations[i], (int)Allowed, Status);
            HOST_CHECK_MSG(Blocks == Held, "operation %u, allocation %d: %d blocks, %d before", Operations[i], (int)Allowed, (int)Blocks, (int)Held);
            HOST_CHECK_MSG(!memcmp(Before, After, sizeof(Before)), "operation %u, allocation %d: the token changed", Operations[i], (int)Allowed);
        }
        HOST_CHECK(Allowed > 4);
        Answer(Token.pSecurityAttributes, After, sizeof(After));
        HOST_CHECK(memcmp(Before, After, sizeof(Before)) != 0);

        SepFreeSecurityAttributes(Token.pSecurityAttributes);
        HOST_CHECK(Blocks == 0);
    }
}

static VOID TestCopyFailures(VOID)
{
    static ULONG64 Values[] = {1, 2};
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Copy, Source;
    ULONG64 Before[64], After[64], Readable[64];
    TOKEN Token = {0};
    NTSTATUS Status;
    ULONG Kind, Needed;
    LONG Allowed;

    HOST_CHECK(SepMakeSecurityAttributes(NULL, &Source) == STATUS_SUCCESS);
    Token.pSecurityAttributes = Source;
    HOST_CHECK(Set(&Token, L"T://FIRST", SEP_ATTRIBUTES_ADD, Values, 2) == STATUS_SUCCESS);
    Answer(Source, Before, sizeof(Before));
    HOST_CHECK(SepAnswerSecurityAttributes(Source, NULL, 0, Readable, sizeof(Readable), (ULONG_PTR)Readable, &Needed) == STATUS_SUCCESS);

    for (Kind = 0; Kind < 3; Kind++)
    {
        for (Allowed = 0; ; Allowed++)
        {
            LONG Held = Blocks;

            AllocationsLeft = Allowed;
            if (Kind == 0) Status = SepMakeSecurityAttributes(Source, &Copy);
            else if (Kind == 1) Status = SepReadSecurityAttributesAnswer(Readable, &Copy);
            else Status = SepMakeSecurityAttributes(NULL, &Copy);
            AllocationsLeft = MAXLONG;
            if (NT_SUCCESS(Status)) break;
            HOST_CHECK(Copy == NULL);
            HOST_CHECK_MSG(Blocks == Held, "kind %u, allocation %d leaks", Kind, (int)Allowed);
        }
        HOST_CHECK(Allowed > 1);
        if (Kind != 2)
        {
            Answer(Copy, After, sizeof(After));
            HOST_CHECK(!memcmp(Before, After, sizeof(Before)));
        }
        SepFreeSecurityAttributes(Copy);
    }

    SepFreeSecurityAttributes(Source);
    HOST_CHECK(Blocks == 0);
}

static VOID TestInheritFailure(VOID)
{
    ULONG64 Old[2], New[2];
    TOKEN Token = {0};

    Token.TokenType = TokenPrimary;
    HOST_CHECK(SepMakeSecurityAttributes(NULL, &Token.pSecurityAttributes) == STATUS_SUCCESS);
    HOST_CHECK(SepQueryProcUnique(&Token, Old));

    AllocationsLeft = 0;
    HOST_CHECK(SepInheritSecurityAttributes(&Token) == STATUS_NO_MEMORY);
    AllocationsLeft = MAXLONG;
    HOST_CHECK(!SepQueryProcUnique(&Token, New));

    HOST_CHECK(SepInheritSecurityAttributes(&Token) == STATUS_SUCCESS);
    HOST_CHECK(SepQueryProcUnique(&Token, New));
    HOST_CHECK(Old[0] != New[0] || Old[1] != New[1]);
    HOST_CHECK(Token.pSecurityAttributes->SecurityAttributeCount == 1);

    SepFreeSecurityAttributes(Token.pSecurityAttributes);
    HOST_CHECK(Blocks == 0);
}

static VOID TestQueryRace(VOID)
{
    ULONG64 Numbers[2];
    TOKEN Token = {0};

    HOST_CHECK(SepMakeSecurityAttributes(NULL, &Token.pSecurityAttributes) == STATUS_SUCCESS);
    Raced = &Token;
    HOST_CHECK(SepQueryProcUnique(&Token, Numbers));
    HOST_CHECK(Raced == NULL);
    HOST_CHECK_MSG(Numbers[0] == 11 && Numbers[1] == 12, "a replaced attribute was read: %llx %llx",
                   (unsigned long long)Numbers[0], (unsigned long long)Numbers[1]);
    HOST_CHECK(Holders == 0);

    SepFreeSecurityAttributes(Token.pSecurityAttributes);
    HOST_CHECK(Blocks == 0);
}

/* The attribute is replaced as NtSetInformationToken would: in place, and refused when it has another type */
static VOID TestMarkLowBox(VOID)
{
    static ULONG64 Zero[] = {0}, Two[] = {2};
    static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"win://noallapppkg");
    PSEP_SECURITY_ATTRIBUTE Attribute;
    TOKEN Token = {0};
    LONG Held, Allowed;
    NTSTATUS Status;

    HOST_CHECK(SepMakeSecurityAttributes(NULL, &Token.pSecurityAttributes) == STATUS_SUCCESS);
    HOST_CHECK(SepMarkLessPrivilegedAppContainer(&Token) == STATUS_SUCCESS);
    HOST_CHECK(Token.pSecurityAttributes->SecurityAttributeCount == 1);
    HOST_CHECK(!SeSecurityAttributePresent(&Token, &Name, 0));

    Token.LowBoxInfo = &Token;
    HOST_CHECK(AllPackages(&Token));
    HOST_CHECK(Set(&Token, L"WIN://NOALLAPPPKG", SEP_ATTRIBUTES_ADD, Zero, 1) == STATUS_SUCCESS);
    HOST_CHECK(AllPackages(&Token));
    HOST_CHECK(SeSecurityAttributePresent(&Token, &Name, 0));
    HOST_CHECK(Set(&Token, L"WIN://NOALLAPPPKG", SEP_ATTRIBUTES_REPLACE, Two, 1) == STATUS_SUCCESS);
    HOST_CHECK(!AllPackages(&Token));

    Held = Blocks;
    for (Allowed = 0; ; Allowed++)
    {
        AllocationsLeft = Allowed;
        Status = SepMarkLessPrivilegedAppContainer(&Token);
        AllocationsLeft = MAXLONG;
        HOST_CHECK(Holders == 0);
        HOST_CHECK_MSG(Blocks == Held, "allocation %d: %d blocks, %d before", (int)Allowed, (int)Blocks, (int)Held);
        Attribute = SepFindAttribute(&Token.pSecurityAttributes->SecurityAttributesList, &Name);
        HOST_CHECK(Attribute != NULL && Attribute->ValueCount == 1);
        if (NT_SUCCESS(Status)) break;
        HOST_CHECK(Status == STATUS_NO_MEMORY);
        HOST_CHECK(FirstValue(Attribute)->Number == 2);
    }
    HOST_CHECK(Allowed > 2);
    HOST_CHECK(FirstValue(Attribute)->Number == 1);
    HOST_CHECK(!AllPackages(&Token));

    Attribute->ValueType = CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64;
    FirstValue(Attribute)->Number = 0;
    HOST_CHECK(SepMarkLessPrivilegedAppContainer(&Token) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(AllPackages(&Token));
    HOST_CHECK(Blocks == Held);

    SepFreeSecurityAttributes(Token.pSecurityAttributes);
    HOST_CHECK(Blocks == 0);
}

int main(void)
{
    TestValueList();
    TestSetFailures();
    TestCopyFailures();
    TestInheritFailure();
    TestQueryRace();
    TestMarkLowBox();
    return HOST_CHECK_DONE();
}
