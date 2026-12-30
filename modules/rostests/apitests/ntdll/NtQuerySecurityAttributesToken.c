/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test for NtQuerySecurityAttributesToken and the TokenSecurityAttributes layout
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define UNTOUCHED 0xdeadbeef

typedef struct _TEST_TOKEN_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PULONG64 Values;
} TEST_TOKEN_ATTRIBUTE, *PTEST_TOKEN_ATTRIBUTE;

typedef struct _TEST_TOKEN_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    PTEST_TOKEN_ATTRIBUTE Attributes;
} TEST_TOKEN_ATTRIBUTES, *PTEST_TOKEN_ATTRIBUTES;

static
VOID
CheckProcUnique(
    _In_ const char *Tag,
    _In_ PUCHAR Buffer,
    _In_ ULONG Length)
{
    PTEST_TOKEN_ATTRIBUTES Info = (PTEST_TOKEN_ATTRIBUTES)Buffer;
    PTEST_TOKEN_ATTRIBUTE Attribute;

    ok(Info->Version == 1, "%s: version %u\n", Tag, Info->Version);
    ok(Info->AttributeCount == 1, "%s: %lu attributes\n", Tag, Info->AttributeCount);
    if (Info->AttributeCount != 1) return;

    Attribute = Info->Attributes;
    ok((PUCHAR)Attribute >= Buffer && (PUCHAR)(Attribute + 1) <= Buffer + Length, "%s: attribute outside the answer\n", Tag);
    ok(Attribute->Name.Length == 32, "%s: name length %u\n", Tag, Attribute->Name.Length);
    ok(Attribute->Name.MaximumLength == Attribute->Name.Length, "%s: name maximum length %u\n", Tag, Attribute->Name.MaximumLength);
    ok(Attribute->Name.Length == 32 && !_wcsnicmp(Attribute->Name.Buffer, L"TSA://ProcUnique", 16), "%s: name %.*ls\n", Tag, (int)(Attribute->Name.Length / sizeof(WCHAR)), Attribute->Name.Buffer);
    ok(Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64, "%s: value type %u\n", Tag, Attribute->ValueType);
    ok(Attribute->Flags == 0x41, "%s: flags 0x%lx\n", Tag, Attribute->Flags);
    ok((PUCHAR)Attribute->Values >= Buffer && (PUCHAR)(Attribute->Values + 2) <= Buffer + Length, "%s: values outside the answer\n", Tag);
    ok(Attribute->ValueCount == 2, "%s: %lu values\n", Tag, Attribute->ValueCount);
    if (sizeof(PVOID) == 8)
        ok(Length == 104, "%s: %lu bytes\n", Tag, Length);
}

typedef struct _TEST_TOKEN_CHANGE
{
    PTEST_TOKEN_ATTRIBUTES Attributes;
    PULONG Operations;
} TEST_TOKEN_CHANGE, *PTEST_TOKEN_CHANGE;

typedef struct _TEST_FQBN
{
    ULONG64 Version;
    UNICODE_STRING Name;
} TEST_FQBN;

typedef struct _TEST_OCTETS
{
    PVOID Data;
    ULONG Length;
} TEST_OCTETS;

#define NONE        0
#define REPLACE_ALL 1
#define ADD         2
#define DELETE_     3
#define REPLACE     4

#define INT64_   CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64
#define UINT64_  CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64
#define STRING_  CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING
#define FQBN_    CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN
#define SID_     CLAIM_SECURITY_ATTRIBUTE_TYPE_SID
#define BOOLEAN_ CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN
#define OCTETS_  CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING

static ULONG64 One = 1, Two = 2, Many[] = {7, 8, 9}, Mixed[] = {8, 5}, Same[] = {5, 5}, Negative = MAXULONG64;
static UNICODE_STRING Texts[] = {RTL_CONSTANT_STRING(L"full"), RTL_CONSTANT_STRING(L"App"), RTL_CONSTANT_STRING(L"family")};
static UNICODE_STRING CaseTexts[] = {RTL_CONSTANT_STRING(L"x"), RTL_CONSTANT_STRING(L"X")};
static UNICODE_STRING UpperText = RTL_CONSTANT_STRING(L"FULL");
static UNICODE_STRING EmptyText = {0, 0, NULL};
static UNICODE_STRING OddText = {5, 6, (PWCH)L"abc"};
static UNICODE_STRING NullText = {4, 4, NULL};
static UCHAR Bytes[] = {1, 2, 3, 4, 5};
static TEST_OCTETS Octets[] = {{Bytes, 3}, {Bytes, 5}}, SameOctets[] = {{Bytes, 3}, {Bytes, 3}};
static TEST_OCTETS EmptyOctets = {NULL, 0}, NullOctets = {NULL, 3};
static TEST_FQBN Names1[] = {{1, RTL_CONSTANT_STRING(L"O=X")}, {2, RTL_CONSTANT_STRING(L"O=X")}};
static TEST_FQBN CaseNames[] = {{1, RTL_CONSTANT_STRING(L"O=X")}, {1, RTL_CONSTANT_STRING(L"o=x")}};

/* Rows whose Status is PENDING belong to the same call as the row after them */
#define PENDING STATUS_PENDING

typedef struct _CHANGE_TEST
{
    ULONG Operation;
    PCWSTR Name;
    USHORT ValueType;
    USHORT Flags;
    PVOID Values;
    ULONG ValueCount;
    NTSTATUS Status;
    PCSTR After;
} CHANGE_TEST;

static const CHANGE_TEST ChangeTests[] =
{
    {NONE,        L"T://A",    UINT64_,  0,      &One,         1, STATUS_SUCCESS, ""},
    {ADD,         L"T://A",    UINT64_,  0,      &One,         1, STATUS_SUCCESS, "T://A/2/0:1"},
    {ADD,         L"T://A",    UINT64_,  0,      &One,         1, STATUS_OBJECT_NAME_COLLISION, "T://A/2/0:1"},
    {ADD,         L"t://a",    UINT64_,  4,      &Two,         1, STATUS_SUCCESS, "T://A/2/0:1,2"},
    {REPLACE,     L"t://a",    UINT64_,  8,      Many,         3, STATUS_SUCCESS, "T://A/2/0:7,8,9"},
    {ADD,         L"T://A",    INT64_,   0,      &One,         1, STATUS_INVALID_PARAMETER, "T://A/2/0:7,8,9"},
    {REPLACE,     L"T://A",    STRING_,  0,      Texts,        2, STATUS_INVALID_PARAMETER, "T://A/2/0:7,8,9"},
    {DELETE_,     L"T://A",    INT64_,   0,      Many,         1, STATUS_INVALID_PARAMETER, "T://A/2/0:7,8,9"},
    {DELETE_,     L"T://A",    0,        0,      NULL,         0, STATUS_INVALID_PARAMETER, "T://A/2/0:7,8,9"},
    {DELETE_,     L"T://A",    UINT64_,  0,      Mixed,        2, STATUS_NOT_FOUND, "T://A/2/0:7,8,9"},
    {DELETE_,     L"T://A",    UINT64_,  4,      Mixed,        1, STATUS_SUCCESS, "T://A/2/0:7,9"},
    {DELETE_,     L"T://NONE", UINT64_,  0,      &One,         1, STATUS_NOT_FOUND, "T://A/2/0:7,9"},
    {REPLACE,     L"T://B",    UINT64_,  0x20,   &One,         1, STATUS_SUCCESS, "T://A/2/0:7,9|T://B/2/20:1"},
    {REPLACE,     L"T://A",    UINT64_,  0,      Many,         0, STATUS_SUCCESS, "T://B/2/20:1"},
    {DELETE_,     L"T://B",    UINT64_,  0,      &One,         1, STATUS_SUCCESS, ""},
    {ADD,         L"T://A",    UINT64_,  0,      Many,         3, STATUS_SUCCESS, "T://A/2/0:7,8,9"},
    {DELETE_,     L"T://A",    UINT64_,  0,      NULL,         0, STATUS_SUCCESS, ""},
    {ADD,         L"T://A",    UINT64_,  0,      Same,         2, STATUS_OBJECT_NAME_COLLISION, ""},
    {NONE,        L"T://A",    UINT64_,  0,      Same,         2, STATUS_SUCCESS, ""},
    {ADD,         L"T://A",    UINT64_,  0,      Many,         0, STATUS_INVALID_PARAMETER, ""},
    {NONE,        L"T://A",    UINT64_,  0,      Many,         0, STATUS_SUCCESS, ""},
    {REPLACE_ALL, L"T://A",    UINT64_,  0,      Many,         0, STATUS_INVALID_PARAMETER, ""},
    {ADD,         L"T://A",    UINT64_,  0x100,  &One,         1, STATUS_INVALID_PARAMETER, ""},
    {NONE,        L"T://A",    UINT64_,  0x8000, &One,         1, STATUS_INVALID_PARAMETER, ""},
    {ADD,         L"T://A",    UINT64_,  0xFF,   &One,         1, STATUS_SUCCESS, "T://A/2/ff:1"},
    {REPLACE,     L"T://A",    UINT64_,  0,      &Two,         1, STATUS_SUCCESS, "T://A/2/ff:2"},
    {REPLACE,     L"T://A",    UINT64_,  0,      NULL,         0, STATUS_SUCCESS, ""},
    {5,           L"T://A",    UINT64_,  0,      &One,         1, STATUS_INVALID_PARAMETER, ""},
    {MAXULONG,    L"T://A",    UINT64_,  0,      &One,         1, STATUS_INVALID_PARAMETER, ""},
    {ADD,         L"T://A",    0,        0,      &One,         1, STATUS_NOT_SUPPORTED, ""},
    {NONE,        L"T://A",    7,        0,      &One,         1, STATUS_NOT_SUPPORTED, ""},
    {ADD,         L"T://A",    15,       0,      &One,         1, STATUS_NOT_SUPPORTED, ""},
    {ADD,         L"T://A",    17,       0,      &One,         1, STATUS_NOT_SUPPORTED, ""},
    {ADD,         L"",         UINT64_,  0,      &One,         1, STATUS_INVALID_PARAMETER, ""},
    {ADD,         L"T://A",    UINT64_,  0,      NULL,         1, STATUS_ACCESS_VIOLATION, ""},
    {ADD,         L"T://A",    UINT64_,  0,      (PVOID)16,    1, STATUS_ACCESS_VIOLATION, ""},
    {ADD,         L"T://I",    INT64_,   0,      &Negative,    1, STATUS_SUCCESS, "T://I/1/0:ffffffffffffffff"},
    {ADD,         L"T://S",    STRING_,  0,      Texts,        3, STATUS_SUCCESS, "T://I/1/0:ffffffffffffffff|T://S/3/0:full,App,family"},
    {DELETE_,     L"T://I",    INT64_,   0,      &Negative,    1, STATUS_SUCCESS, "T://S/3/0:full,App,family"},
    {DELETE_,     L"T://S",    STRING_,  0,      &UpperText,   1, STATUS_SUCCESS, "T://S/3/0:App,family"},
    {ADD,         L"T://S",    STRING_,  0,      Texts,        2, STATUS_OBJECT_NAME_COLLISION, "T://S/3/0:App,family"},
    {REPLACE,     L"T://S",    STRING_,  0,      &OddText,     1, STATUS_SUCCESS, "T://S/3/0:ab"},
    {REPLACE,     L"T://S",    STRING_,  2,      CaseTexts,    2, STATUS_OBJECT_NAME_COLLISION, "T://S/3/0:ab"},
    {ADD,         L"T://S",    STRING_,  0,      &EmptyText,   1, STATUS_INVALID_PARAMETER, "T://S/3/0:ab"},
    {ADD,         L"T://S",    STRING_,  0,      &NullText,    1, STATUS_ACCESS_VIOLATION, "T://S/3/0:ab"},
    {REPLACE_ALL, L"T://F",    FQBN_,    0,      Names1,       2, STATUS_SUCCESS, "T://F/4/0:1-O=X,2-O=X"},
    {ADD,         L"T://F2",   FQBN_,    0,      CaseNames,    2, STATUS_OBJECT_NAME_COLLISION, "T://F/4/0:1-O=X,2-O=X"},
    {REPLACE_ALL, L"T://O",    OCTETS_,  0,      Octets,       2, STATUS_SUCCESS, "T://O/16/0:010203,0102030405"},
    {ADD,         L"T://SID",  SID_,     0,      Octets,       2, STATUS_SUCCESS, "T://O/16/0:010203,0102030405|T://SID/5/0:010203,0102030405"},
    {DELETE_,     L"T://O",    OCTETS_,  0,      Octets,       1, STATUS_SUCCESS, "T://O/16/0:0102030405|T://SID/5/0:010203,0102030405"},
    {ADD,         L"T://O2",   OCTETS_,  0,      SameOctets,   2, STATUS_OBJECT_NAME_COLLISION, "T://O/16/0:0102030405|T://SID/5/0:010203,0102030405"},
    {ADD,         L"T://O2",   OCTETS_,  0,      &EmptyOctets, 1, STATUS_INVALID_PARAMETER, "T://O/16/0:0102030405|T://SID/5/0:010203,0102030405"},
    {ADD,         L"T://O2",   OCTETS_,  0,      &NullOctets,  1, STATUS_ACCESS_VIOLATION, "T://O/16/0:0102030405|T://SID/5/0:010203,0102030405"},
    {REPLACE_ALL, L"T://B",    BOOLEAN_, 0,      &One,         1, STATUS_SUCCESS, "T://B/6/0:1"},
    {ADD,         L"T://B2",   BOOLEAN_, 0,      &Two,         1, STATUS_INVALID_PARAMETER, "T://B/6/0:1"},

    {REPLACE_ALL, L"T://K",    UINT64_,  0,      Many,         3, STATUS_SUCCESS, "T://K/2/0:7,8,9"},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {ADD,         L"T://2",    UINT64_,  0,      &Two,         1, PENDING},
    {DELETE_,     L"T://NONE", UINT64_,  0,      &One,         1, STATUS_NOT_FOUND, "T://K/2/0:7,8,9"},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {5,           L"T://2",    UINT64_,  0,      &Two,         1, STATUS_INVALID_PARAMETER, "T://K/2/0:7,8,9"},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, STATUS_OBJECT_NAME_COLLISION, "T://K/2/0:7,8,9"},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {DELETE_,     L"T://1",    UINT64_,  0,      &One,         1, STATUS_SUCCESS, "T://K/2/0:7,8,9"},
    {ADD,         L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {ADD,         L"T://1",    UINT64_,  0,      &Two,         1, PENDING},
    {DELETE_,     L"T://K",    UINT64_,  0,      Many,         3, STATUS_SUCCESS, "T://1/2/0:1,2"},
    {ADD,         L"T://2",    UINT64_,  0,      &One,         1, PENDING},
    {REPLACE_ALL, L"T://3",    UINT64_,  0,      &One,         1, STATUS_INVALID_PARAMETER, "T://1/2/0:1,2"},
    {NONE,        L"T://2",    UINT64_,  0,      &One,         1, PENDING},
    {REPLACE_ALL, L"T://3",    UINT64_,  0,      &One,         1, STATUS_INVALID_PARAMETER, "T://1/2/0:1,2"},
    {REPLACE_ALL, L"T://2",    UINT64_,  0,      &One,         1, PENDING},
    {DELETE_,     L"T://1",    UINT64_,  0,      &One,         1, PENDING},
    {NONE,        L"T://3",    UINT64_,  0,      &One,         1, PENDING},
    {5,           L"T://2",    UINT64_,  0,      &Two,         1, STATUS_SUCCESS, "T://1/2/0:1|T://3/2/0:1|T://2/2/0:2"},
    {REPLACE_ALL, L"T://A",    UINT64_,  0,      &One,         1, PENDING},
    {NONE,        L"T://B",    UINT64_,  0,      &One,         1, PENDING},
    {NONE,        L"t://a",    UINT64_,  4,      &Two,         1, STATUS_SUCCESS, "T://B/2/0:1|t://a/2/4:2"},
    {REPLACE_ALL, L"T://A",    UINT64_,  0,      &One,         1, PENDING},
    {NONE,        L"T://A",    STRING_,  0,      Texts,        1, STATUS_INVALID_PARAMETER, "T://B/2/0:1|t://a/2/4:2"},
};

static
PCSTR
PrintAttributes(
    _In_ HANDLE Token,
    _In_ BOOLEAN WithProcUnique)
{
    static ULONG64 Answer[1024];
    static CHAR Text[2048];
    PTEST_TOKEN_ATTRIBUTES Info = (PTEST_TOKEN_ATTRIBUTES)Answer;
    PTEST_TOKEN_ATTRIBUTE Attribute;
    PUNICODE_STRING String;
    TEST_OCTETS *Data;
    ULONG Length, i, j, k;
    PSTR End = Text;
    NTSTATUS Status;

    Text[0] = ANSI_NULL;
    Status = NtQueryInformationToken(Token, TokenSecurityAttributes, Answer, sizeof(Answer), &Length);
    if (!NT_SUCCESS(Status))
    {
        sprintf(Text, "query failed: %08lx", Status);
        return Text;
    }

    for (i = 0; i < Info->AttributeCount; i++)
    {
        Attribute = &Info->Attributes[i];
        if (!WithProcUnique && Attribute->Name.Length == 32 && !_wcsnicmp(Attribute->Name.Buffer, L"TSA://ProcUnique", 16)) continue;

        End += sprintf(End, "%s%.*ls/%u/%lx:", End == Text ? "" : "|", Attribute->Name.Length / 2, Attribute->Name.Buffer,
                       Attribute->ValueType, Attribute->Flags);
        for (j = 0; j < Attribute->ValueCount; j++)
        {
            if (j != 0) *End++ = ',';
            switch (Attribute->ValueType)
            {
                case STRING_:
                    String = &((PUNICODE_STRING)Attribute->Values)[j];
                    End += sprintf(End, "%.*ls", String->Length / 2, String->Buffer);
                    break;
                case FQBN_:
                    String = &((TEST_FQBN *)Attribute->Values)[j].Name;
                    End += sprintf(End, "%I64x-%.*ls", ((TEST_FQBN *)Attribute->Values)[j].Version, String->Length / 2, String->Buffer);
                    break;
                case SID_:
                case OCTETS_:
                    Data = &((TEST_OCTETS *)Attribute->Values)[j];
                    for (k = 0; k < Data->Length; k++) End += sprintf(End, "%02x", ((PUCHAR)Data->Data)[k]);
                    break;
                default:
                    End += sprintf(End, "%I64x", Attribute->Values[j]);
                    break;
            }
        }
        *End = ANSI_NULL;
    }

    return Text;
}

static
HANDLE
CopyToken(
    _In_ HANDLE Token,
    _In_ ACCESS_MASK Access,
    _In_ TOKEN_TYPE Type)
{
    SECURITY_QUALITY_OF_SERVICE Qos = {sizeof(Qos), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE};
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Copy = NULL;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Attributes.SecurityQualityOfService = &Qos;
    Status = NtDuplicateToken(Token, Access, &Attributes, FALSE, Type, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Copy : NULL;
}

static
NTSTATUS
Change(
    _In_ HANDLE Token,
    _In_ PTEST_TOKEN_ATTRIBUTE Attributes,
    _In_ ULONG Count,
    _In_ PULONG Operations)
{
    TEST_TOKEN_ATTRIBUTES Info = {1, 0, Count, Attributes};
    TEST_TOKEN_CHANGE Given = {&Info, Operations};

    return NtSetInformationToken(Token, TokenSecurityAttributes, &Given, sizeof(Given));
}

static
NTSTATUS
ChangeOne(
    _In_ HANDLE Token,
    _In_ ULONG Operation,
    _In_ PCWSTR Name,
    _In_ USHORT ValueType,
    _In_ ULONG Flags,
    _In_ PVOID Values,
    _In_ ULONG ValueCount)
{
    TEST_TOKEN_ATTRIBUTE Attribute = {{0}, ValueType, 0, Flags, ValueCount, Values};

    RtlInitUnicodeString(&Attribute.Name, Name);
    return Change(Token, &Attribute, 1, &Operation);
}

static
LUID
ModifiedId(
    _In_ HANDLE Token)
{
    TOKEN_STATISTICS Statistics = {0};
    ULONG Length;

    ok_ntstatus(NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length), STATUS_SUCCESS);
    return Statistics.ModifiedId;
}

static
VOID
TestWithoutPrivilege(
    _In_ HANDLE Token)
{
    TEST_TOKEN_ATTRIBUTE Attribute = {RTL_CONSTANT_STRING(L"T://A"), UINT64_, 0, 0, 1, &One};
    TEST_TOKEN_ATTRIBUTES Info = {1, 0, 1, &Attribute};
    ULONG Operation = ADD;
    TEST_TOKEN_CHANGE Given = {&Info, &Operation};
    HANDLE Limited;
    LUID Before, After;

    Before = ModifiedId(Token);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", UINT64_, 0, &One, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, 9, L"T://A", UINT64_, 0, &One, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, DELETE_, L"T://A", UINT64_, 0, &One, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, NONE, L"T://A", UINT64_, 0, &One, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", UINT64_, 0x100, &One, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", UINT64_, 0, Same, 2), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", UINT64_, 0, Many, 0), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", BOOLEAN_, 0, &Two, 1), STATUS_PRIVILEGE_NOT_HELD);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", 0, 0, &One, 1), STATUS_NOT_SUPPORTED);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://A", UINT64_, 0, NULL, 1), STATUS_ACCESS_VIOLATION);
    ok_ntstatus(ChangeOne(Token, ADD, L"", UINT64_, 0, &One, 1), STATUS_INVALID_PARAMETER);

    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, NULL, 0), STATUS_INFO_LENGTH_MISMATCH);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, NULL, sizeof(Given)), STATUS_INFO_LENGTH_MISMATCH);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, &Given, sizeof(Given) - 4), STATUS_INFO_LENGTH_MISMATCH);
    ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, (PVOID)16, sizeof(Given)), STATUS_ACCESS_VIOLATION);

    Limited = CopyToken(Token, TOKEN_QUERY, TokenPrimary);
    ok_ntstatus(ChangeOne(Limited, ADD, L"T://A", UINT64_, 0, &One, 1), STATUS_ACCESS_DENIED);
    NtClose(Limited);

    After = ModifiedId(Token);
    ok(RtlEqualLuid(&Before, &After), "a refused change renewed the modified id\n");
    ok_str(PrintAttributes(Token, FALSE), "");
}

static
VOID
TestRecord(
    _In_ HANDLE Token)
{
    TEST_TOKEN_ATTRIBUTE Attribute = {RTL_CONSTANT_STRING(L"T://A"), UINT64_, 0, 0, 1, &One};
    TEST_TOKEN_ATTRIBUTES Info = {1, 0, 1, &Attribute};
    ULONG Operation = ADD;
    TEST_TOKEN_CHANGE Given = {&Info, &Operation};
    NTSTATUS NoPointer = ProbeIsWow64() ? STATUS_INFO_LENGTH_MISMATCH : STATUS_INVALID_PARAMETER;
    ULONG64 Room[8];
    ULONG Shift;

#define SET_GIVEN() NtSetInformationToken(Token, TokenSecurityAttributes, &Given, sizeof(Given))
    Given.Attributes = NULL;
    ok_ntstatus(SET_GIVEN(), NoPointer);
    Given.Attributes = (PVOID)16;
    ok_ntstatus(SET_GIVEN(), STATUS_ACCESS_VIOLATION);
    Given.Attributes = &Info;
    Given.Operations = NULL;
    ok_ntstatus(SET_GIVEN(), NoPointer);
    Given.Operations = (PVOID)16;
    ok_ntstatus(SET_GIVEN(), STATUS_ACCESS_VIOLATION);
    Given.Operations = &Operation;

    Info.Attributes = NULL;
    ok_ntstatus(SET_GIVEN(), ProbeIsWow64() ? STATUS_INFO_LENGTH_MISMATCH : STATUS_ACCESS_VIOLATION);
    Info.Attributes = (PVOID)16;
    ok_ntstatus(SET_GIVEN(), STATUS_ACCESS_VIOLATION);
    Info.Attributes = &Attribute;
    Info.Version = 0;
    ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Info.Version = 2;
    ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Info.Version = 1;
    Info.Reserved = 5;
    ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Info.Reserved = 0;
    Info.AttributeCount = MAXULONG;
    ok_ntstatus(SET_GIVEN(), STATUS_NO_MEMORY);
    Info.AttributeCount = 0;
    for (Operation = 0; Operation <= 5; Operation++)
        if (Operation != REPLACE_ALL) ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Info.AttributeCount = 1;
    Operation = ADD;

    Attribute.Reserved = 7;
    ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Attribute.Reserved = 0;
    Attribute.Name.MaximumLength = 0;
    ok_ntstatus(SET_GIVEN(), STATUS_INVALID_PARAMETER);
    Attribute.Name.MaximumLength = Attribute.Name.Length;
    Attribute.Name.Buffer = (PVOID)16;
    ok_ntstatus(SET_GIVEN(), STATUS_ACCESS_VIOLATION);
    Attribute.Name.Buffer = (PWCH)L"T://A";
    ok_str(PrintAttributes(Token, FALSE), "");

    Operation = REPLACE;
    for (Shift = 1; Shift <= 4; Shift *= 2)
    {
        NTSTATUS Expected = Shift == 4 ? STATUS_SUCCESS : STATUS_DATATYPE_MISALIGNMENT;
        NTSTATUS Converted = ProbeIsWow64() ? STATUS_SUCCESS : Expected;
        PUCHAR Spot = (PUCHAR)Room + Shift;

        memcpy(Spot, &Given, sizeof(Given));
        ok_ntstatus(NtSetInformationToken(Token, TokenSecurityAttributes, Spot, sizeof(Given)), Converted);
        memcpy(Spot, &Info, sizeof(Info));
        Given.Attributes = (PVOID)Spot;
        ok_ntstatus(SET_GIVEN(), Converted);
        Given.Attributes = &Info;
        memcpy(Spot, &Operation, sizeof(Operation));
        Given.Operations = (PVOID)Spot;
        ok_ntstatus(SET_GIVEN(), Expected);
        Given.Operations = &Operation;
        memcpy(Spot, &Attribute, sizeof(Attribute));
        Info.Attributes = (PVOID)Spot;
        ok_ntstatus(SET_GIVEN(), Converted);
        Info.Attributes = &Attribute;
        memcpy(Spot, &One, sizeof(One));
        Attribute.Values = (PVOID)Spot;
        ok_ntstatus(SET_GIVEN(), Expected);
        Attribute.Values = &One;
        memcpy(Spot, &Texts[0], sizeof(Texts[0]));
        ok_ntstatus(ChangeOne(Token, REPLACE, L"T://S", STRING_, 0, Spot, 1), Converted);
        ok_ntstatus(ChangeOne(Token, REPLACE, L"T://S", STRING_, 0, NULL, 0), STATUS_SUCCESS);
    }
    ok_str(PrintAttributes(Token, FALSE), "T://A/2/0:1");

    Info.AttributeCount = 0;
    Info.Attributes = NULL;
    Operation = REPLACE_ALL;
    ok_ntstatus(SET_GIVEN(), STATUS_SUCCESS);
    ok_str(PrintAttributes(Token, TRUE), "");
#undef SET_GIVEN
}

static
VOID
TestChanges(
    _In_ HANDLE Token)
{
    TEST_TOKEN_ATTRIBUTE Attributes[8];
    ULONG Operations[8];
    LUID Before, After;
    ULONG Count = 0;
    NTSTATUS Status;
    PCSTR Found;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(ChangeTests); i++)
    {
        const CHANGE_TEST *Test = &ChangeTests[i];

        RtlInitUnicodeString(&Attributes[Count].Name, Test->Name);
        Attributes[Count].ValueType = Test->ValueType;
        Attributes[Count].Reserved = 0;
        Attributes[Count].Flags = Test->Flags;
        Attributes[Count].ValueCount = Test->ValueCount;
        Attributes[Count].Values = Test->Values;
        Operations[Count++] = Test->Operation;
        if (Test->Status == PENDING) continue;

        Before = ModifiedId(Token);
        Status = Change(Token, Attributes, Count, Operations);
        After = ModifiedId(Token);
        Count = 0;
        ok(Status == Test->Status, "change %lu: status %08lx, expected %08lx\n", i, Status, Test->Status);
        Found = PrintAttributes(Token, FALSE);
        ok(!strcmp(Found, Test->After), "change %lu: '%s', expected '%s'\n", i, Found, Test->After);
        if (Test->Status == STATUS_SUCCESS || Test->Status == STATUS_NOT_FOUND || Test->Status == STATUS_OBJECT_NAME_COLLISION)
            ok(!RtlEqualLuid(&Before, &After), "change %lu: the modified id stayed\n", i);
    }
}

static
VOID
TestCopies(
    _In_ HANDLE Token)
{
    static const CHAR Expected[] = "T://KEEP/2/0:7,8,9|T://STR/3/0:full,App,family|T://NOINH/2/1:2";
    PTEST_TOKEN_ATTRIBUTES Info;
    UNICODE_STRING Names[3];
    HANDLE Copy, Filtered;
    ULONG64 Buffer[64];
    CHAR All[256];
    ULONG Length;

    ok_ntstatus(ChangeOne(Token, ADD, L"T://KEEP", UINT64_, 0, Many, 3), STATUS_SUCCESS);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://STR", STRING_, 0, Texts, 3), STATUS_SUCCESS);
    ok_ntstatus(ChangeOne(Token, ADD, L"T://NOINH", UINT64_, 1, &Two, 1), STATUS_SUCCESS);
    strcpy(All, PrintAttributes(Token, TRUE));
    ok_str(PrintAttributes(Token, FALSE), Expected);

    Copy = CopyToken(Token, TOKEN_ALL_ACCESS, TokenPrimary);
    ok_str(PrintAttributes(Copy, TRUE), All);
    NtClose(Copy);

    Copy = CopyToken(Token, TOKEN_ALL_ACCESS, TokenImpersonation);
    ok_str(PrintAttributes(Copy, TRUE), All);
    ok_ntstatus(ChangeOne(Copy, DELETE_, L"T://KEEP", UINT64_, 0, NULL, 0), STATUS_SUCCESS);
    ok_str(PrintAttributes(Copy, FALSE), "T://STR/3/0:full,App,family|T://NOINH/2/1:2");
    ok_str(PrintAttributes(Token, TRUE), All);
    NtClose(Copy);

    Filtered = NULL;
    ok_ntstatus(NtFilterToken(Token, DISABLE_MAX_PRIVILEGE, NULL, NULL, NULL, &Filtered), STATUS_SUCCESS);
    ok_str(PrintAttributes(Filtered, TRUE), All);
    NtClose(Filtered);

    RtlInitUnicodeString(&Names[0], L"t://str");
    RtlInitUnicodeString(&Names[1], L"T://KEEP");
    RtlInitUnicodeString(&Names[2], L"T://NONE");
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 2, Buffer, sizeof(Buffer), &Length), STATUS_SUCCESS);
    ok_long(Length, sizeof(PVOID) == 8 ? 232 : 168);
    Info = (PTEST_TOKEN_ATTRIBUTES)Buffer;
    ok_long(Info->AttributeCount, 2);
    if (Info->AttributeCount == 2)
    {
        ok(!_wcsnicmp(Info->Attributes[0].Name.Buffer, L"T://STR", 7), "first %.7ls\n", Info->Attributes[0].Name.Buffer);
        ok(!_wcsnicmp(Info->Attributes[1].Name.Buffer, L"T://KEEP", 8), "second %.8ls\n", Info->Attributes[1].Name.Buffer);
    }
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 3, Buffer, sizeof(Buffer), &Length), STATUS_NOT_FOUND);
    ok_long(Length, 0);
}

static
VOID
TestProcUnique(
    _In_ HANDLE Token)
{
    PCSTR Found;

    ok_ntstatus(ChangeOne(Token, REPLACE, L"TSA://ProcUnique", UINT64_, 0, Many, 2), STATUS_SUCCESS);
    ok_str(PrintAttributes(Token, TRUE), "TSA://ProcUnique/2/41:7,8");
    ok_ntstatus(ChangeOne(Token, ADD, L"TSA://ProcUnique", UINT64_, 0, &One, 1), STATUS_SUCCESS);
    ok_str(PrintAttributes(Token, TRUE), "TSA://ProcUnique/2/41:7,8,1");
    ok_ntstatus(ChangeOne(Token, DELETE_, L"TSA://ProcUnique", UINT64_, 0, NULL, 0), STATUS_SUCCESS);
    Found = PrintAttributes(Token, TRUE);
    ok_str(Found, "");
}

typedef struct _PACKAGES_TEST
{
    PCWSTR Name;
    USHORT ValueType;
    ULONG Flags;
    PVOID Values;
    ULONG ValueCount;
    BOOLEAN Allowed;
} PACKAGES_TEST;

static ULONG64 Zero = 0, ZeroOne[] = {0, 1}, OneZero[] = {1, 0}, HighBit = 0x100000000ULL;
static UCHAR ZeroBytes[4];
static TEST_OCTETS ZeroOctets = {ZeroBytes, sizeof(ZeroBytes)};
static TEST_FQBN ZeroVersion = {0, RTL_CONSTANT_STRING(L"O=X")};

/* Only the first eight bytes of the first value count, whatever its type and flags */
static const PACKAGES_TEST PackagesTests[] =
{
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       &One,         1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       &Zero,        1, TRUE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       &Two,         1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       &HighBit,     1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       ZeroOne,      2, TRUE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0,       OneZero,      2, FALSE},
    {L"WIN://NOALLAPPPKG",  INT64_,   0,       &Negative,    1, FALSE},
    {L"WIN://NOALLAPPPKG",  INT64_,   0,       &Zero,        1, TRUE},
    {L"WIN://NOALLAPPPKG",  BOOLEAN_, 0,       &One,         1, FALSE},
    {L"WIN://NOALLAPPPKG",  BOOLEAN_, 0,       &Zero,        1, TRUE},
    {L"WIN://NOALLAPPPKG",  STRING_,  0,       Texts,        1, FALSE},
    {L"WIN://NOALLAPPPKG",  FQBN_,    0,       Names1,       1, FALSE},
    {L"WIN://NOALLAPPPKG",  FQBN_,    0,       &ZeroVersion, 1, TRUE},
    {L"WIN://NOALLAPPPKG",  SID_,     0,       &ZeroOctets,  1, FALSE},
    {L"WIN://NOALLAPPPKG",  OCTETS_,  0,       &ZeroOctets,  1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0x1,     &One,         1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0x4,     &One,         1, FALSE},
    {L"WIN://NOALLAPPPKG",  UINT64_,  0x10,    &One,         1, FALSE},
    {L"win://noallapppkg",  UINT64_,  0,       &One,         1, FALSE},
    {L"WIN://NOALLAPPPKGS", UINT64_,  0,       &One,         1, TRUE},
    {L"WIN://NOALLAPPPK",   UINT64_,  0,       &One,         1, TRUE},
};

/* Whether a token may do what an object allows everyone and one kind of package */
static
BOOLEAN
PackageAllowed(
    _In_ HANDLE Token,
    _In_ ULONG Kind)
{
    SID_IDENTIFIER_AUTHORITY PackageAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    SID Everyone = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
    GENERIC_MAPPING Mapping = {1, 2, 4, 7};
    ULONG AclBuffer[32], PackagesBuffer[4], PrivilegesBuffer[32];
    PACL Dacl = (PACL)AclBuffer;
    PSID Packages = (PSID)PackagesBuffer;
    SECURITY_DESCRIPTOR Descriptor;
    ACCESS_MASK Granted = 0;
    NTSTATUS Status, Answer = STATUS_UNSUCCESSFUL;
    ULONG Length = sizeof(PrivilegesBuffer);
    HANDLE Thread;

    RtlInitializeSid(Packages, &PackageAuthority, 2);
    *RtlSubAuthoritySid(Packages, 0) = SECURITY_APP_PACKAGE_BASE_RID;
    *RtlSubAuthoritySid(Packages, 1) = Kind;
    RtlCreateAcl(Dacl, sizeof(AclBuffer), ACL_REVISION);
    RtlAddAccessAllowedAce(Dacl, ACL_REVISION, 1, &Everyone);
    RtlAddAccessAllowedAce(Dacl, ACL_REVISION, 1, Packages);
    RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    RtlSetOwnerSecurityDescriptor(&Descriptor, &Everyone, FALSE);
    RtlSetGroupSecurityDescriptor(&Descriptor, &Everyone, FALSE);
    RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Dacl, FALSE);

    Thread = CopyToken(Token, TOKEN_QUERY, TokenImpersonation);
    Status = NtAccessCheck(&Descriptor, Thread, 1, &Mapping, (PPRIVILEGE_SET)PrivilegesBuffer, &Length, &Granted, &Answer);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(Thread);
    return NT_SUCCESS(Status) && NT_SUCCESS(Answer) && Granted == 1;
}

#define ALL_PACKAGES SECURITY_BUILTIN_PACKAGE_ANY_PACKAGE
#define RESTRICTED_PACKAGES SECURITY_BUILTIN_PACKAGE_ANY_RESTRICTED_PACKAGE

static
HANDLE
CreateLowBox(
    _In_ HANDLE Token)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_APP_PACKAGE_AUTHORITY};
    ULONG PackageBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    HANDLE LowBox = NULL;
    ULONG i;

    RtlInitializeSid(PackageBuffer, &Authority, SECURITY_APP_PACKAGE_RID_COUNT);
    *RtlSubAuthoritySid(PackageBuffer, 0) = SECURITY_APP_PACKAGE_BASE_RID;
    for (i = 1; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(PackageBuffer, i) = i;

    ok_ntstatus(NtCreateLowBoxToken(&LowBox, Token, TOKEN_ALL_ACCESS, NULL, PackageBuffer, 0, NULL, 0, NULL), STATUS_SUCCESS);
    ok(LowBox != NULL, "no low box token\n");
    return LowBox;
}

static
VOID
TestAllPackages(
    _In_ HANDLE Token)
{
    static const PCWSTR Name = L"WIN://NOALLAPPPKG";
    const PACKAGES_TEST *Test;
    HANDLE LowBox, Marked, Copy;
    BOOLEAN Allowed;
    ULONG i;

    LowBox = CreateLowBox(Token);
    if (LowBox == NULL) return;
    ok(PackageAllowed(LowBox, ALL_PACKAGES), "a low box is not one of all packages\n");
    ok(PackageAllowed(LowBox, RESTRICTED_PACKAGES), "a low box is not one of all restricted packages\n");

    for (i = 0; i < RTL_NUMBER_OF(PackagesTests); i++)
    {
        Test = &PackagesTests[i];
        Marked = CopyToken(LowBox, TOKEN_ALL_ACCESS, TokenPrimary);
        ok_ntstatus(ChangeOne(Marked, ADD, Test->Name, Test->ValueType, Test->Flags, Test->Values, Test->ValueCount), STATUS_SUCCESS);
        Allowed = PackageAllowed(Marked, ALL_PACKAGES);
        ok(Allowed == Test->Allowed, "%lu: all packages %u, expected %u\n", i, Allowed, Test->Allowed);
        ok(PackageAllowed(Marked, RESTRICTED_PACKAGES), "%lu: not one of all restricted packages\n", i);
        NtClose(Marked);
    }

    Marked = CopyToken(LowBox, TOKEN_ALL_ACCESS, TokenPrimary);
    ok_ntstatus(ChangeOne(Marked, ADD, Name, UINT64_, 0, &One, 1), STATUS_SUCCESS);
    Copy = CopyToken(Marked, TOKEN_ALL_ACCESS, TokenPrimary);
    ok_ntstatus(ChangeOne(Marked, REPLACE, Name, UINT64_, 0, &Zero, 1), STATUS_SUCCESS);
    ok(PackageAllowed(Marked, ALL_PACKAGES), "replaced with 0: not one of all packages\n");
    ok_ntstatus(ChangeOne(Marked, REPLACE, Name, UINT64_, 0, &One, 1), STATUS_SUCCESS);
    ok(!PackageAllowed(Marked, ALL_PACKAGES), "replaced with 1: one of all packages\n");
    ok_ntstatus(ChangeOne(Marked, DELETE_, Name, UINT64_, 0, NULL, 0), STATUS_SUCCESS);
    ok(PackageAllowed(Marked, ALL_PACKAGES), "deleted: not one of all packages\n");
    ok(!PackageAllowed(Copy, ALL_PACKAGES), "a copy made before: one of all packages\n");
    NtClose(Copy);
    NtClose(Marked);
    NtClose(LowBox);

    ok_ntstatus(ChangeOne(Token, ADD, Name, UINT64_, 0, &One, 1), STATUS_SUCCESS);
    ok(PackageAllowed(Token, ALL_PACKAGES), "the mark counts without a low box\n");
    LowBox = CreateLowBox(Token);
    if (LowBox == NULL) return;
    ok(!PackageAllowed(LowBox, ALL_PACKAGES), "a low box made from a marked token is one of all packages\n");
    NtClose(LowBox);
}

static
VOID
TestSet(VOID)
{
    static VOID (*const Tests[])(HANDLE) = {TestRecord, TestChanges, TestCopies, TestProcUnique, TestAllPackages};
    HANDLE Own, Token;
    BOOLEAN Enabled;
    NTSTATUS Status;
    ULONG i;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Own);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    RtlAdjustPrivilege(SE_TCB_PRIVILEGE, FALSE, FALSE, &Enabled);
    Token = CopyToken(Own, TOKEN_ALL_ACCESS, TokenPrimary);
    TestWithoutPrivilege(Token);
    NtClose(Token);

    Status = RtlAdjustPrivilege(SE_TCB_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("SeTcbPrivilege is not held\n");
        NtClose(Own);
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Token = CopyToken(Own, TOKEN_ALL_ACCESS, TokenPrimary);
        Tests[i](Token);
        NtClose(Token);
    }

    RtlAdjustPrivilege(SE_TCB_PRIVILEGE, FALSE, FALSE, &Enabled);
    NtClose(Own);
}

START_TEST(NtQuerySecurityAttributesToken)
{
    UNICODE_STRING Names[2];
    HANDLE Token = NULL, Limited = NULL;
    UCHAR Buffer[512];
    ULONG Length;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, NULL, 0, NULL, 0, &Length), STATUS_BUFFER_TOO_SMALL);
    if (sizeof(PVOID) == 8) ok_long(Length, 104);
    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, NULL, 0, Buffer, 8, &Length), STATUS_BUFFER_TOO_SMALL);
    if (sizeof(PVOID) == 8) ok_long(Length, 104);
    Length = UNTOUCHED;
    Status = NtQuerySecurityAttributesToken(Token, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckProcUnique("all", Buffer, Length);

    RtlInitUnicodeString(&Names[0], L"TSA://ProcUnique");
    RtlInitUnicodeString(&Names[1], L"NoSuchAttribute");
    Length = UNTOUCHED;
    Status = NtQuerySecurityAttributesToken(Token, Names, 1, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckProcUnique("named", Buffer, Length);
    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 1, NULL, 0, &Length), STATUS_BUFFER_TOO_SMALL);
    if (sizeof(PVOID) == 8) ok_long(Length, 104);
    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names + 1, 1, Buffer, sizeof(Buffer), &Length), STATUS_NOT_FOUND);
    ok_long(Length, 0);
    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 2, Buffer, sizeof(Buffer), &Length), STATUS_NOT_FOUND);
    ok_long(Length, 0);
    RtlInitUnicodeString(&Names[1], L"tsa://procunique");
    Length = UNTOUCHED;
    Status = NtQuerySecurityAttributesToken(Token, Names + 1, 1, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckProcUnique("lowercase", Buffer, Length);

    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, NULL, 1, Buffer, sizeof(Buffer), &Length), STATUS_INVALID_PARAMETER);
    ok_long(Length, UNTOUCHED);
    ok_ntstatus(NtQuerySecurityAttributesToken(Token, Names, 1, Buffer, sizeof(Buffer), NULL), STATUS_ACCESS_VIOLATION);
    Length = UNTOUCHED;
    ok_ntstatus(NtQuerySecurityAttributesToken(NtCurrentProcess(), NULL, 0, Buffer, sizeof(Buffer), &Length), STATUS_OBJECT_TYPE_MISMATCH);
    Length = UNTOUCHED;
    Status = NtQuerySecurityAttributesToken((HANDLE)(LONG_PTR)-4, NULL, 0, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckProcUnique("pseudo", Buffer, Length);

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY_SOURCE, &Limited);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Length = UNTOUCHED;
        ok_ntstatus(NtQuerySecurityAttributesToken(Limited, NULL, 0, Buffer, sizeof(Buffer), &Length), STATUS_ACCESS_DENIED);
        ok_long(Length, UNTOUCHED);
        NtClose(Limited);
    }

    Length = UNTOUCHED;
    Status = NtQueryInformationToken(Token, TokenSecurityAttributes, Buffer, sizeof(Buffer), &Length);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) CheckProcUnique("information", Buffer, Length);
    Length = UNTOUCHED;
    ok_ntstatus(NtQueryInformationToken(Token, TokenSecurityAttributes, Buffer, 50, &Length), STATUS_BUFFER_TOO_SMALL);
    if (sizeof(PVOID) == 8) ok_long(Length, 104);

    NtClose(Token);

    TestSet();
}
