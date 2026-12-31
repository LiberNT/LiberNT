/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keep per-user locale changes out of the default profile and other hives
 */

#include "ntos/ex/exlocale.c"
#include <hostrt.h>

/* The International key of the default user and of two users, and the Language key of the machine */
typedef struct
{
    PCWSTR Name;
    WCHAR Locale[EXP_LOCALE_DIGITS];
} HIVE, *PHIVE;
static HIVE Default = { L"\\Registry\\User\\.Default\\Control Panel\\International", L"00000409" };
static HIVE A = { L"\\REGISTRY\\USER\\A", L"00004409" }, B = { L"\\REGISTRY\\USER\\B", L"00000409" };
static HIVE Machine = { EXP_LOCALE_SYSTEM_KEY, L"0409" };
static PHIVE const Hives[] = { &Default, &A, &B, &Machine };
static PHIVE Current;
static LONG Handles;

static BOOLEAN Same(PCWSTR First, PCWSTR Second)
{
    UNICODE_STRING Left, Right;

    RtlInitUnicodeString(&Left, First);
    RtlInitUnicodeString(&Right, Second);
    return RtlEqualUnicodeString(&Left, &Right, FALSE);
}

const LUID SeTcbPrivilege = { SE_TCB_PRIVILEGE, 0 };
BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode) { return TRUE; }

NTSTATUS NTAPI RtlFormatCurrentUserKeyPath(PUNICODE_STRING Path)
{
    if (!Current)
        return STATUS_NO_TOKEN;
    return RtlCreateUnicodeString(Path, Current->Name) ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    ULONG Index;

    HOST_CHECK(Attributes->Attributes & OBJ_KERNEL_HANDLE);
    if (Attributes->RootDirectory)
    {
        HOST_CHECK(Attributes->RootDirectory == Current && Same(Attributes->ObjectName->Buffer, L"Control Panel\\International"));
        *Key = Attributes->RootDirectory;
        Handles++;
        return STATUS_SUCCESS;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Hives); Index++)
    {
        if (Same(Attributes->ObjectName->Buffer, Hives[Index]->Name))
        {
            *Key = Hives[Index];
            Handles++;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(HANDLE Key) { Handles--; return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Text, ULONG Size)
{
    PHIVE Hive = Key;

    HOST_CHECK(Same(Name->Buffer, Hive == &Machine ? L"Default" : L"Locale") && Type == REG_SZ && Size <= sizeof(Hive->Locale));
    RtlCopyMemory(Hive->Locale, Text, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information,
                               ULONG Size, PULONG Returned)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Information;
    PHIVE Hive = Key;

    HOST_CHECK(Class == KeyValuePartialInformation && Size >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(Hive->Locale));
    Value->Type = REG_SZ;
    Value->DataLength = sizeof(Hive->Locale);
    RtlCopyMemory(Value->Data, Hive->Locale, sizeof(Hive->Locale));
    return STATUS_SUCCESS;
}

int main(void)
{
    LCID Locale;

    PsDefaultThreadLocaleId = PsDefaultSystemLocaleId = 0x409;

    /* Winlogon reapplies the signed-in user's existing value, and the template of new users keeps its own */
    Current = &A;
    HOST_CHECK(NtSetDefaultLocale(TRUE, 0x4409) == STATUS_SUCCESS);
    HOST_CHECK(Same(Default.Locale, L"00000409"));
    HOST_CHECK(NtQueryDefaultLocale(TRUE, &Locale) == STATUS_SUCCESS && Locale == 0x4409);

    Current = &B;
    HOST_CHECK(NtQueryDefaultLocale(TRUE, &Locale) == STATUS_SUCCESS && Locale == 0x409);
    HOST_CHECK(NtSetDefaultLocale(TRUE, 0x411) == STATUS_SUCCESS && Same(B.Locale, L"00000411"));
    HOST_CHECK(Same(A.Locale, L"00004409"));

    /* Without a user hive nothing is written, least of all to the template */
    Current = NULL;
    HOST_CHECK(!NT_SUCCESS(NtSetDefaultLocale(TRUE, 0x410)));
    HOST_CHECK(NtQueryDefaultLocale(TRUE, &Locale) == STATUS_SUCCESS && Locale == 0x409);
    HOST_CHECK(Same(Default.Locale, L"00000409"));

    HOST_CHECK(NtSetDefaultLocale(FALSE, 0x407) == STATUS_SUCCESS && Same(Machine.Locale, L"0407"));
    HOST_CHECK(Handles == 0);
    return HOST_CHECK_DONE();
}
