/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Tests for the NtQueryKey API
 * PROGRAMMER:      Jérôme Gardou <jerome.gardou@reactos.org>
 *                  Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static
void
Test_KeyFullInformation(void)
{
    UNICODE_STRING HKLM_Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine");
    UNICODE_STRING Software_Name = RTL_CONSTANT_STRING(L"Software");
    UNICODE_STRING Test_Name = RTL_CONSTANT_STRING(L"NtQueryKey_apitest");
    UNICODE_STRING MyClass = RTL_CONSTANT_STRING(L"MyClass");
    HANDLE HKLM_Key, HKLM_Software_Key, Test_Key;
    ULONG FullInformationLength;
    PKEY_FULL_INFORMATION FullInformation;
    ULONG InfoLength;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    FullInformationLength = FIELD_OFFSET(KEY_FULL_INFORMATION, Class[100]);
    FullInformation = RtlAllocateHeap(RtlGetProcessHeap(), 0, FullInformationLength);
    if (!FullInformation)
    {
        skip("Out of memory\n");
        return;
    }

    InitializeObjectAttributes(&ObjectAttributes,
        &HKLM_Name,
        OBJ_CASE_INSENSITIVE,
        NULL,
        NULL);
    Status = NtOpenKey(&HKLM_Key, KEY_READ, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);

    InfoLength = 0x55555555;
    Status = NtQueryKey(HKLM_Key, KeyFullInformation, NULL, 0, &InfoLength);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "InfoLength = %lu\n", InfoLength);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(HKLM_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class), &InfoLength);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->TitleIndex == 0, "TitleIndex = %lu\n", FullInformation->TitleIndex);
    ok(FullInformation->ClassOffset == 0xffffffff, "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == 0, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->SubKeys >= 5 && FullInformation->SubKeys < 20, "SubKeys = %lu\n", FullInformation->SubKeys);
    ok(FullInformation->MaxNameLen >= 8 * sizeof(WCHAR) && FullInformation->MaxNameLen < 100 * sizeof(WCHAR), "MaxNameLen = %lu\n", FullInformation->MaxNameLen);
    ok(FullInformation->MaxClassLen != 0x55555555 && FullInformation->MaxClassLen % sizeof(WCHAR) == 0, "MaxClassLen = %lu\n", FullInformation->MaxClassLen);
    ok(FullInformation->Values != 0x55555555, "Values = %lu\n", FullInformation->Values);
    ok(FullInformation->MaxValueNameLen != 0x55555555 && FullInformation->MaxValueNameLen % sizeof(WCHAR) == 0, "MaxValueNameLen = %lu\n", FullInformation->MaxValueNameLen);
    ok(FullInformation->MaxValueDataLen != 0x55555555, "MaxValueDataLen = %lu\n", FullInformation->MaxValueDataLen);
    ok(FullInformation->Class[0] == 0x5555, "Class[0] = %u\n", FullInformation->Class[0]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(HKLM_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class) - 1, &InfoLength);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart == 0x5555555555555555, "LastWriteTime changed: %I64d\n", FullInformation->LastWriteTime.QuadPart);

    InitializeObjectAttributes(&ObjectAttributes,
        &Software_Name,
        OBJ_CASE_INSENSITIVE,
        HKLM_Key,
        NULL);
    Status = NtOpenKey(&HKLM_Software_Key, KEY_READ, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(HKLM_Software_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class), &InfoLength);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->TitleIndex == 0, "TitleIndex = %lu\n", FullInformation->TitleIndex);
    ok(FullInformation->ClassOffset == 0xffffffff, "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == 0, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->SubKeys >= 5 && FullInformation->SubKeys < 1000, "SubKeys = %lu\n", FullInformation->SubKeys);
    ok(FullInformation->MaxNameLen >= 8 * sizeof(WCHAR), "MaxNameLen = %lu\n", FullInformation->MaxNameLen);
    ok(FullInformation->MaxClassLen != 0x55555555 && FullInformation->MaxClassLen % sizeof(WCHAR) == 0, "MaxClassLen = %lu\n", FullInformation->MaxClassLen);
    ok(FullInformation->Values != 0x55555555, "Values = %lu\n", FullInformation->Values);
    ok(FullInformation->MaxValueNameLen != 0x55555555 && FullInformation->MaxValueNameLen % sizeof(WCHAR) == 0, "MaxValueNameLen = %lu\n", FullInformation->MaxValueNameLen);
    ok(FullInformation->MaxValueDataLen != 0x55555555, "MaxValueDataLen = %lu\n", FullInformation->MaxValueDataLen);
    ok(FullInformation->Class[0] == 0x5555, "Class[0] = %u\n", FullInformation->Class[0]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(HKLM_Software_Key, KeyNodeInformation, FullInformation, FullInformationLength, &InfoLength);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(((PKEY_NODE_INFORMATION)FullInformation)->ClassLength == 0, "ClassLength = %lu\n", ((PKEY_NODE_INFORMATION)FullInformation)->ClassLength);
    ok(((PKEY_NODE_INFORMATION)FullInformation)->ClassOffset == 0xffffffff, "ClassOffset = %lu\n", ((PKEY_NODE_INFORMATION)FullInformation)->ClassOffset);

    InitializeObjectAttributes(&ObjectAttributes,
        &Test_Name,
        OBJ_CASE_INSENSITIVE,
        HKLM_Software_Key,
        NULL);
    Status = NtCreateKey(&Test_Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, &MyClass, REG_OPTION_VOLATILE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);

    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, NULL, 0, &InfoLength);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class), &InfoLength);
    ok(Status == STATUS_BUFFER_OVERFLOW, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->TitleIndex == 0, "TitleIndex = %lu\n", FullInformation->TitleIndex);
    ok(FullInformation->ClassOffset == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == MyClass.Length, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->SubKeys == 0, "SubKeys = %lu\n", FullInformation->SubKeys);
    ok(FullInformation->MaxNameLen == 0, "MaxNameLen = %lu\n", FullInformation->MaxNameLen);
    ok(FullInformation->MaxClassLen == 0, "MaxClassLen = %lu\n", FullInformation->MaxClassLen);
    ok(FullInformation->Values == 0, "Values = %lu\n", FullInformation->Values);
    ok(FullInformation->MaxValueNameLen == 0, "MaxValueNameLen = %lu\n", FullInformation->MaxValueNameLen);
    ok(FullInformation->MaxValueDataLen == 0, "MaxValueDataLen = %lu\n", FullInformation->MaxValueDataLen);
    ok(FullInformation->Class[0] == 0x5555, "Class[0] = %u\n", FullInformation->Class[0]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class[1]), &InfoLength);
    ok(Status == STATUS_BUFFER_OVERFLOW, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->ClassOffset == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == MyClass.Length, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->Class[0] == L'M', "Class[0] = %u\n", FullInformation->Class[0]);
    ok(FullInformation->Class[1] == 0x5555, "Class[1] = %u\n", FullInformation->Class[1]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length - 1, &InfoLength);
    ok(Status == STATUS_BUFFER_OVERFLOW, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->ClassOffset == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == MyClass.Length, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->Class[0] == L'M', "Class[0] = %u\n", FullInformation->Class[0]);
    ok(FullInformation->Class[1] == L'y', "Class[1] = %u\n", FullInformation->Class[1]);
    ok(FullInformation->Class[6] == (L's' | 0x5500), "Class[6] = %u\n", FullInformation->Class[6]);
    ok(FullInformation->Class[7] == 0x5555, "Class[7] = %u\n", FullInformation->Class[7]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, &InfoLength);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->ClassOffset == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == MyClass.Length, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->Class[0] == L'M', "Class[0] = %u\n", FullInformation->Class[0]);
    ok(FullInformation->Class[1] == L'y', "Class[1] = %u\n", FullInformation->Class[1]);
    ok(FullInformation->Class[6] == L's', "Class[6] = %u\n", FullInformation->Class[6]);
    ok(FullInformation->Class[7] == 0x5555, "Class[7] = %u\n", FullInformation->Class[7]);

    RtlFillMemory(FullInformation, FullInformationLength, 0x55);
    InfoLength = 0x55555555;
    Status = NtQueryKey(Test_Key, KeyFullInformation, FullInformation, FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length + sizeof(UNICODE_NULL), &InfoLength);
    ok(Status == STATUS_SUCCESS, "Status = 0x%lx\n", Status);
    ok(InfoLength == FIELD_OFFSET(KEY_FULL_INFORMATION, Class) + MyClass.Length, "InfoLength = %lu\n", InfoLength);
    ok(FullInformation->LastWriteTime.QuadPart != 0x5555555555555555, "LastWriteTime unchanged\n");
    ok(FullInformation->ClassOffset == FIELD_OFFSET(KEY_FULL_INFORMATION, Class), "ClassOffset = %lu\n", FullInformation->ClassOffset);
    ok(FullInformation->ClassLength == MyClass.Length, "ClassLength = %lu\n", FullInformation->ClassLength);
    ok(FullInformation->Class[0] == L'M', "Class[0] = %u\n", FullInformation->Class[0]);
    ok(FullInformation->Class[1] == L'y', "Class[1] = %u\n", FullInformation->Class[1]);
    ok(FullInformation->Class[6] == L's', "Class[6] = %u\n", FullInformation->Class[6]);
    ok(FullInformation->Class[7] == 0x5555, "Class[7] = %u\n", FullInformation->Class[7]);

    RtlFreeHeap(RtlGetProcessHeap(), 0, FullInformation);

    Status = NtDeleteKey(Test_Key);
    ok_ntstatus(Status, STATUS_SUCCESS);

    NtClose(Test_Key);
    NtClose(HKLM_Software_Key);
    NtClose(HKLM_Key);
}

static
void
Test_KeyNameInformation(void)
{
    UNICODE_STRING HKLM_Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine");
    UNICODE_STRING HKLM_Software_Name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software");
    UNICODE_STRING Software_Name = RTL_CONSTANT_STRING(L"Software");
    UNICODE_STRING InfoName;
    HANDLE HKLM_Key, HKLM_Software_Key;
    PKEY_NAME_INFORMATION NameInformation;
    ULONG InfoLength;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    /* Open the HKCU key */
    InitializeObjectAttributes(&ObjectAttributes,
        &HKLM_Name,
        OBJ_CASE_INSENSITIVE,
        NULL,
        NULL);
    Status = NtOpenKey(&HKLM_Key, KEY_READ, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);

    /* Get the name info length */
    InfoLength = 0;
    Status = NtQueryKey(HKLM_Key, KeyNameInformation, NULL, 0, &InfoLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_size_t(InfoLength, FIELD_OFFSET(KEY_NAME_INFORMATION, Name[HKLM_Name.Length/sizeof(WCHAR)]));

    /* Get it for real */
    NameInformation = RtlAllocateHeap(RtlGetProcessHeap(), 0, InfoLength);
    if (!NameInformation)
    {
        skip("Out of memory\n");
        return;
    }

    Status = NtQueryKey(HKLM_Key, KeyNameInformation, NameInformation, InfoLength, &InfoLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_size_t(InfoLength, FIELD_OFFSET(KEY_NAME_INFORMATION, Name[HKLM_Name.Length/sizeof(WCHAR)]));
    ok_size_t(NameInformation->NameLength, HKLM_Name.Length);

    InfoName.Buffer = NameInformation->Name;
    InfoName.Length = NameInformation->NameLength;
    InfoName.MaximumLength = NameInformation->NameLength;
    ok(RtlCompareUnicodeString(&InfoName, &HKLM_Name, TRUE) == 0, "%.*ls\n",
        (int)(InfoName.Length / sizeof(WCHAR)), InfoName.Buffer);

    RtlFreeHeap(RtlGetProcessHeap(), 0, NameInformation);

    /* Open one subkey */
    InitializeObjectAttributes(&ObjectAttributes,
        &Software_Name,
        OBJ_CASE_INSENSITIVE,
        HKLM_Key,
        NULL);
    Status = NtOpenKey(&HKLM_Software_Key, KEY_READ, &ObjectAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);

    /* Get the name info length */
    InfoLength = 0;
    Status = NtQueryKey(HKLM_Software_Key, KeyNameInformation, NULL, 0, &InfoLength);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_size_t(InfoLength, FIELD_OFFSET(KEY_NAME_INFORMATION, Name[HKLM_Software_Name.Length/sizeof(WCHAR)]));

    /* Get it for real */
    NameInformation = RtlAllocateHeap(RtlGetProcessHeap(), 0, InfoLength);
    ok(NameInformation != NULL, "\n");

    Status = NtQueryKey(HKLM_Software_Key, KeyNameInformation, NameInformation, InfoLength, &InfoLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_size_t(InfoLength, FIELD_OFFSET(KEY_NAME_INFORMATION, Name[HKLM_Software_Name.Length/sizeof(WCHAR)]));
    ok_size_t(NameInformation->NameLength, HKLM_Software_Name.Length);

    InfoName.Buffer = NameInformation->Name;
    InfoName.Length = NameInformation->NameLength;
    InfoName.MaximumLength = NameInformation->NameLength;
    ok(RtlCompareUnicodeString(&InfoName, &HKLM_Software_Name, TRUE) == 0, "%.*ls\n",
        (int)(InfoName.Length / sizeof(WCHAR)), InfoName.Buffer);

    RtlFreeHeap(RtlGetProcessHeap(), 0, NameInformation);

    NtClose(HKLM_Software_Key);
    NtClose(HKLM_Key);
}

#define KEY_PATH_MAX 65534
#define KEY_COMPONENT_SIZE (255 * sizeof(WCHAR))
#define KEY_LEVEL_SIZE (sizeof(WCHAR) + KEY_COMPONENT_SIZE)

static
BOOLEAN
IsLongKeyName(
    _In_ PCWSTR Name,
    _In_ ULONG Length,
    _In_ PCWSTR Base,
    _In_ ULONG BaseLength,
    _In_ ULONG ExpectedLength)
{
    ULONG Index;

    if (Length != ExpectedLength || memcmp(Name, Base, BaseLength))
        return FALSE;
    for (Index = 0; Index < (Length - BaseLength) / sizeof(WCHAR); Index++)
    {
        if (Name[BaseLength / sizeof(WCHAR) + Index] !=
            (Index % (KEY_LEVEL_SIZE / sizeof(WCHAR)) == 0 ? OBJ_NAME_PATH_SEPARATOR : L'k'))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static
NTSTATUS
CreateLongKey(
    _In_ HANDLE Parent,
    _In_ ULONG NameLength,
    _Out_ PHANDLE Key)
{
    static WCHAR Component[KEY_COMPONENT_SIZE / sizeof(WCHAR)];
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Component); Index++)
        Component[Index] = L'k';
    Name.Buffer = Component;
    Name.Length = Name.MaximumLength = (USHORT)NameLength;
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Parent, NULL);
    return NtCreateKey(Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
}

static
NTSTATUS
RenameLongKey(
    _In_ HANDLE Key,
    _In_ ULONG NameLength)
{
    WCHAR Component[KEY_COMPONENT_SIZE / sizeof(WCHAR)];
    UNICODE_STRING Name;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Component); Index++)
        Component[Index] = L'r';
    Name.Buffer = Component;
    Name.Length = Name.MaximumLength = (USHORT)NameLength;
    return NtRenameKey(Key, &Name);
}

static
void
Test_KeyNameLength(void)
{
    static const ULONG Lengths[] = { 32766, 32768, 65000, 65530, 65532, KEY_PATH_MAX, 65536, 65538, 65600 };
    static WCHAR Base[256];
    UNICODE_STRING TestName = RTL_CONSTANT_STRING(L"LiberNTTest_LongName");
    ULONG InfoLength, BaseLength, Size = 0x20000, Index, Level, Levels, NameLength;
    HANDLE Keys[KEY_PATH_MAX / KEY_LEVEL_SIZE + 1], CurrentUser, Key, Child;
    OBJECT_ATTRIBUTES ObjectAttributes;
    POBJECT_NAME_INFORMATION Object;
    PKEY_NAME_INFORMATION Info;
    NTSTATUS Status, Expected;

    Info = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (!Info)
    {
        skip("Out of memory\n");
        return;
    }
    Object = (POBJECT_NAME_INFORMATION)Info;

    Status = RtlOpenCurrentUser(KEY_ALL_ACCESS, &CurrentUser);
    ok_ntstatus(Status, STATUS_SUCCESS);
    InitializeObjectAttributes(&ObjectAttributes, &TestName, OBJ_CASE_INSENSITIVE, CurrentUser, NULL);
    Status = NtCreateKey(&Keys[0], KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(CurrentUser);
    Status = NtQueryKey(Keys[0], KeyNameInformation, Info, sizeof(Base), &InfoLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    BaseLength = Info->NameLength;
    memcpy(Base, Info->Name, BaseLength);

    for (Levels = 1; BaseLength + Levels * KEY_LEVEL_SIZE <= KEY_PATH_MAX; Levels++)
    {
        Status = CreateLongKey(Keys[Levels - 1], KEY_COMPONENT_SIZE, &Keys[Levels]);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Lengths); Index++)
    {
        Level = min((Lengths[Index] - BaseLength - 2 * sizeof(WCHAR)) / KEY_LEVEL_SIZE, Levels - 1);
        NameLength = Lengths[Index] - BaseLength - Level * KEY_LEVEL_SIZE - sizeof(WCHAR);
        Expected = Lengths[Index] <= KEY_PATH_MAX ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
        Status = CreateLongKey(Keys[Level], NameLength, &Key);
        ok(Status == Expected, "%lu bytes: NtCreateKey returned 0x%lx\n", Lengths[Index], Status);
        if (!NT_SUCCESS(Status))
            continue;

        InfoLength = 0x55555555;
        Status = NtQueryKey(Key, KeyNameInformation, NULL, 0, &InfoLength);
        ok(Status == STATUS_BUFFER_TOO_SMALL && InfoLength == FIELD_OFFSET(KEY_NAME_INFORMATION, Name) + Lengths[Index],
           "%lu bytes: the key name takes %lu bytes: 0x%lx\n", Lengths[Index], InfoLength, Status);
        RtlFillMemory(Info, Size, 0x55);
        Status = NtQueryKey(Key, KeyNameInformation, Info, Size, &InfoLength);
        ok(Status == STATUS_SUCCESS && IsLongKeyName(Info->Name, Info->NameLength, Base, BaseLength, Lengths[Index]),
           "%lu bytes: wrong key name of %lu bytes: 0x%lx\n", Lengths[Index], Info->NameLength, Status);

        InfoLength = 0x55555555;
        Status = NtQueryObject(Key, ObjectNameInformation, NULL, 0, &InfoLength);
        ok(Status == STATUS_INFO_LENGTH_MISMATCH && InfoLength == sizeof(*Object) + Lengths[Index] + sizeof(WCHAR),
           "%lu bytes: the object name takes %lu bytes: 0x%lx\n", Lengths[Index], InfoLength, Status);
        RtlFillMemory(Object, Size, 0x55);
        Status = NtQueryObject(Key, ObjectNameInformation, Object, Size, &InfoLength);
        ok(Status == STATUS_SUCCESS &&
           IsLongKeyName(Object->Name.Buffer, Object->Name.Length, Base, BaseLength, Lengths[Index]) &&
           Object->Name.Buffer[Lengths[Index] / sizeof(WCHAR)] == UNICODE_NULL,
           "%lu bytes: wrong object name of %u bytes: 0x%lx\n", Lengths[Index], Object->Name.Length, Status);
        if (NT_SUCCESS(Status))
            ok(Object->Name.MaximumLength == Object->Name.Length, "%lu bytes: MaximumLength is %u\n",
               Lengths[Index], Object->Name.MaximumLength);
        Status = NtDeleteKey(Key);
        ok_ntstatus(Status, STATUS_SUCCESS);
        NtClose(Key);
    }

    Level = min((KEY_PATH_MAX - BaseLength - 103 * sizeof(WCHAR)) / KEY_LEVEL_SIZE, Levels - 1);
    NameLength = KEY_PATH_MAX - BaseLength - Level * KEY_LEVEL_SIZE - 102 * sizeof(WCHAR);
    Status = CreateLongKey(Keys[Level], NameLength, &Key);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = CreateLongKey(Key, 100 * sizeof(WCHAR), &Child);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = RenameLongKey(Key, NameLength);
            ok_ntstatus(Status, STATUS_SUCCESS);
            Status = NtQueryKey(Child, KeyNameInformation, Info, Size, &InfoLength);
            ok(Status == STATUS_SUCCESS && Info->NameLength == KEY_PATH_MAX, "The name has %lu bytes: 0x%lx\n",
               Info->NameLength, Status);
            Status = RenameLongKey(Key, NameLength + sizeof(WCHAR));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Status = NtQueryKey(Child, KeyNameInformation, Info, Size, &InfoLength);
            ok_ntstatus(Status, STATUS_INSUFFICIENT_RESOURCES);
            Status = NtQueryObject(Child, ObjectNameInformation, Object, Size, &InfoLength);
            ok_ntstatus(Status, STATUS_INSUFFICIENT_RESOURCES);
            Status = RenameLongKey(Key, NameLength);
            ok_ntstatus(Status, STATUS_SUCCESS);
            Status = RenameLongKey(Child, 101 * sizeof(WCHAR));
            ok_ntstatus(Status, STATUS_SUCCESS);
            Status = NtQueryKey(Child, KeyNameInformation, Info, Size, &InfoLength);
            ok_ntstatus(Status, STATUS_INSUFFICIENT_RESOURCES);
            Status = NtDeleteKey(Child);
            ok_ntstatus(Status, STATUS_SUCCESS);
            NtClose(Child);
        }
        Status = NtDeleteKey(Key);
        ok_ntstatus(Status, STATUS_SUCCESS);
        NtClose(Key);
    }

    while (Levels--)
    {
        Status = NtDeleteKey(Keys[Levels]);
        ok_ntstatus(Status, STATUS_SUCCESS);
        NtClose(Keys[Levels]);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
}

#ifndef REG_BINARY
#define REG_BINARY 3
#endif

/* WDK KEY_CACHED_INFORMATION; the user-mode NDK headers do not declare it. */
typedef struct _TEST_KEY_CACHED_INFORMATION
{
    LARGE_INTEGER LastWriteTime;
    ULONG TitleIndex;
    ULONG SubKeys;
    ULONG MaxNameLen;
    ULONG Values;
    ULONG MaxValueNameLen;
    ULONG MaxValueDataLen;
    ULONG NameLength;
} TEST_KEY_CACHED_INFORMATION;

static
void
Test_KeyCachedInformationLargeData(void)
{
    UNICODE_STRING SourceName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\LiberNTTest_KcbMaxData");
    UNICODE_STRING HiveName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\LiberNTTest_KcbHive");
    UNICODE_STRING ChildName = RTL_CONSTANT_STRING(L"Child");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Big");
    OBJECT_ATTRIBUTES SourceAttributes, HiveAttributes, FileAttributes, ChildAttributes;
    TEST_KEY_CACHED_INFORMATION CachedInformation;
    KEY_FULL_INFORMATION FullInformation;
    UNICODE_STRING FileName = { 0 };
    WCHAR TempPath[MAX_PATH], HivePath[MAX_PATH];
    HANDLE SourceKey = NULL, ChildKey = NULL, HiveRoot = NULL, HiveKey = NULL, File;
    BOOLEAN OldBackup, OldRestore;
    ULONG InfoLength, DataLength = 0x10010;
    PUCHAR Data;
    NTSTATUS Status;

    if (!NT_SUCCESS(RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, TRUE, FALSE, &OldBackup)) ||
        !NT_SUCCESS(RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, TRUE, FALSE, &OldRestore)))
    {
        skip("backup and restore privileges are not available\n");
        return;
    }

    GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    StringCchPrintfW(HivePath, ARRAYSIZE(HivePath), L"%sntquerykey_kcb.hiv", TempPath);
    DeleteFileW(HivePath);

    InitializeObjectAttributes(&SourceAttributes, &SourceName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateKey(&SourceKey, KEY_ALL_ACCESS, &SourceAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Data = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, DataLength);
    ok(Data != NULL, "allocation failed\n");
    InitializeObjectAttributes(&ChildAttributes, &ChildName, OBJ_CASE_INSENSITIVE, SourceKey, NULL);
    Status = NtCreateKey(&ChildKey, KEY_ALL_ACCESS, &ChildAttributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtSetValueKey(ChildKey, &ValueName, 0, REG_BINARY, Data, DataLength);
    ok_ntstatus(Status, STATUS_SUCCESS);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Data);

    File = CreateFileW(HivePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Status = NtSaveKey(SourceKey, File);
        ok_ntstatus(Status, STATUS_SUCCESS);
        CloseHandle(File);
    }

    ok(RtlDosPathNameToNtPathName_U(HivePath, &FileName, NULL, NULL), "path conversion failed\n");
    InitializeObjectAttributes(&HiveAttributes, &HiveName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    InitializeObjectAttributes(&FileAttributes, &FileName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtLoadKey(&HiveAttributes, &FileAttributes);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        /* The first open of the child builds its KCB from the key node. */
        Status = NtOpenKey(&HiveRoot, KEY_READ, &HiveAttributes);
        ok_ntstatus(Status, STATUS_SUCCESS);
        InitializeObjectAttributes(&ChildAttributes, &ChildName, OBJ_CASE_INSENSITIVE, HiveRoot, NULL);
        Status = NtOpenKey(&HiveKey, KEY_READ, &ChildAttributes);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = NtQueryKey(HiveKey, KeyFullInformation, &FullInformation, sizeof(FullInformation), &InfoLength);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok_long(FullInformation.MaxValueDataLen, DataLength);
            Status = NtQueryKey(HiveKey, KeyCachedInformation, &CachedInformation, sizeof(CachedInformation), &InfoLength);
            ok_ntstatus(Status, STATUS_SUCCESS);
            ok_long(CachedInformation.MaxValueDataLen, DataLength);
            NtClose(HiveKey);
        }
        if (HiveRoot != NULL)
            NtClose(HiveRoot);
        Status = NtUnloadKey(&HiveAttributes);
        ok_ntstatus(Status, STATUS_SUCCESS);
    }

    RtlFreeUnicodeString(&FileName);
    DeleteFileW(HivePath);
    if (ChildKey != NULL)
    {
        NtDeleteKey(ChildKey);
        NtClose(ChildKey);
    }
    NtDeleteKey(SourceKey);
    NtClose(SourceKey);
    RtlAdjustPrivilege(SE_RESTORE_PRIVILEGE, OldRestore, FALSE, &OldRestore);
    RtlAdjustPrivilege(SE_BACKUP_PRIVILEGE, OldBackup, FALSE, &OldBackup);
}

START_TEST(NtQueryKey)
{
    Test_KeyFullInformation();
    Test_KeyNameInformation();
    Test_KeyNameLength();
    Test_KeyCachedInformationLargeData();
}
