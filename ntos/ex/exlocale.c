/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The locale and the language the system and its users read in
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

LCID PsDefaultSystemLocaleId = MAKELCID(LANG_ENGLISH, SORT_DEFAULT);
LCID PsDefaultThreadLocaleId = MAKELCID(LANG_ENGLISH, SORT_DEFAULT);
LANGID PsDefaultUILanguageId = LANG_ENGLISH;
LANGID PsInstallUILanguageId = LANG_ENGLISH;

/* PRIVATE DATA ***************************************************************/

#define EXP_LOCALE_TAG 'colL'

/* Where a user's own choice of locale and language is kept */
#define EXP_LOCALE_USER_KEY L"Control Panel\\International"

#define EXP_LOCALE_USER_VALUE L"Locale"
#define EXP_LOCALE_USER_UI_VALUE L"MultiUILanguageId"

/* Where the system's own choice is kept, which applies when no user has one */
#define EXP_LOCALE_SYSTEM_KEY \
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Nls\\Language"

#define EXP_LOCALE_SYSTEM_VALUE L"Default"
#define EXP_LOCALE_INSTALL_VALUE L"InstallLanguage"

/* How many characters the hexadecimal form of a locale takes, with its zero */
#define EXP_LOCALE_DIGITS 9

/* The NLS files a caller can ask for a section of */
#define EXP_NLS_SECTION_CODEPAGE 11
#define EXP_NLS_SECTION_NORMALIZATION 12
#define EXP_NLS_SECTION_CASING 14

/* How many characters a section or file name of an NLS file can take */
#define EXP_NLS_NAME_LENGTH 64

#define EXP_NLS_NORMALIZATION_KEY \
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Nls\\Normalization"

/* Room for the file name a normalization form is registered under */
#define EXP_NLS_NORMALIZATION_INFO_SIZE 0x120

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * The locale is kept as the characters of its hexadecimal form rather than as a
 * number, because that is the form the rest of the system reads it in.
 */
static
NTSTATUS
ExpOpenLocaleKey(
    _Out_ PHANDLE Key,
    _In_ PCWSTR Path,
    _In_ BOOLEAN Write)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING KeyName;
    HANDLE UserKey = NULL;
    NTSTATUS Status;

    /* Winlogon impersonates the user. Never redirect a missing user hive
     * to .Default, which is also the template for future profiles. */
    if (Path[0] != L'\\')
    {
        Status = RtlFormatCurrentUserKeyPath(&KeyName);
        if (!NT_SUCCESS(Status))
            return Status;

        InitializeObjectAttributes(&ObjectAttributes,
                                   &KeyName,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL,
                                   NULL);
        Status = ZwOpenKey(&UserKey, KEY_READ, &ObjectAttributes);
        RtlFreeUnicodeString(&KeyName);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    RtlInitUnicodeString(&KeyName, Path);
    InitializeObjectAttributes(&ObjectAttributes,
                               &KeyName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               UserKey,
                               NULL);

    Status = ZwOpenKey(Key, Write ? (KEY_READ | KEY_WRITE) : KEY_READ, &ObjectAttributes);
    if (UserKey)
        ZwClose(UserKey);

    return Status;
}

static
NTSTATUS
ExpReadLocaleValue(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _Out_ PULONG Result)
{
    UNICODE_STRING Name;
    UNICODE_STRING Text;
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    HANDLE Key;
    ULONG Size = (ULONG)sizeof(KEY_VALUE_PARTIAL_INFORMATION) +
                 EXP_LOCALE_DIGITS * (ULONG)sizeof(WCHAR);
    ULONG Returned;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ExpOpenLocaleKey(&Key, Path, FALSE);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Value = ExAllocatePoolZero(PagedPool, Size, EXP_LOCALE_TAG);
    if (Value == NULL)
    {
        ZwClose(Key);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlInitUnicodeString(&Name, ValueName);

    Status = ZwQueryValueKey(Key,
                             &Name,
                             KeyValuePartialInformation,
                             Value,
                             Size,
                             &Returned);

    ZwClose(Key);

    if (NT_SUCCESS(Status))
    {
        if (Value->Type == REG_DWORD)
        {
            *Result = *(PULONG)Value->Data;
        }
        else
        {
            Text.Buffer = (PWCHAR)Value->Data;
            Text.Length = (USHORT)Value->DataLength;
            Text.MaximumLength = Text.Length;

            /* The stored form may carry its terminator; the parse must not. */
            while ((Text.Length >= sizeof(WCHAR)) &&
                   (Text.Buffer[Text.Length / sizeof(WCHAR) - 1] ==
                    UNICODE_NULL))
            {
                Text.Length -= sizeof(WCHAR);
            }

            Status = RtlUnicodeStringToInteger(&Text, 16, Result);
        }
    }

    ExFreePoolWithTag(Value, EXP_LOCALE_TAG);

    return Status;
}

static
NTSTATUS
ExpWriteLocaleValue(
    _In_ PCWSTR Path,
    _In_ PCWSTR ValueName,
    _In_ ULONG Value,
    _In_ ULONG Digits)
{
    WCHAR Text[EXP_LOCALE_DIGITS];
    UNICODE_STRING Name;
    HANDLE Key;
    ULONG Digit;
    ULONG Index = 0;
    NTSTATUS Status;

    PAGED_CODE();

    for (Digit = Digits; Digit > 0; Digit--)
    {
        ULONG Nibble = (Value >> ((Digit - 1) * 4)) & 0xF;

        Text[Index++] = (WCHAR)((Nibble < 10) ? (L'0' + Nibble) :
                                                (L'0' + Nibble + 7));
    }

    Text[Index] = UNICODE_NULL;

    Status = ExpOpenLocaleKey(&Key, Path, TRUE);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlInitUnicodeString(&Name, ValueName);

    Status = ZwSetValueKey(Key,
                           &Name,
                           0,
                           REG_SZ,
                           Text,
                           (Index + 1) * (ULONG)sizeof(WCHAR));

    ZwClose(Key);

    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * The language a user reads in belongs to that user, not to the system, so it
 * is kept with the thread that is acting for them.
 */
NTSTATUS
NTAPI
ExpGetCurrentUserUILanguage(
    _In_ PCWSTR MuiName,
    _Out_ LANGID *LanguageId)
{
    ULONG Value;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(MuiName);

    if (NT_SUCCESS(ExpReadLocaleValue(EXP_LOCALE_USER_KEY,
                                      EXP_LOCALE_USER_UI_VALUE,
                                      &Value)))
    {
        *LanguageId = (LANGID)Value;
        return STATUS_SUCCESS;
    }

    /* No choice of their own leaves the one the system was installed with. */
    *LanguageId = PsDefaultUILanguageId;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpSetCurrentUserUILanguage(
    _In_ PCWSTR MuiName,
    _In_ LANGID LanguageId)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(MuiName);

    return ExpWriteLocaleValue(EXP_LOCALE_USER_KEY,
                               EXP_LOCALE_USER_UI_VALUE,
                               LanguageId,
                               8);
}

NTSTATUS
NTAPI
NtQueryDefaultLocale(
    _In_ BOOLEAN UserProfile,
    _Out_ PLCID DefaultLocaleId)
{
    LCID Locale;
    ULONG Value;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (UserProfile)
    {
        if (!NT_SUCCESS(ExpReadLocaleValue(EXP_LOCALE_USER_KEY,
                                           EXP_LOCALE_USER_VALUE,
                                           &Value)))
        {
            Value = PsDefaultThreadLocaleId;
        }
    }
    else if (!NT_SUCCESS(ExpReadLocaleValue(EXP_LOCALE_SYSTEM_KEY,
                                            EXP_LOCALE_SYSTEM_VALUE,
                                            &Value)))
    {
        Value = PsDefaultSystemLocaleId;
    }

    Locale = (LCID)Value;

    if (ExGetPreviousMode() == KernelMode)
    {
        *DefaultLocaleId = Locale;
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        ProbeForWriteUlong(DefaultLocaleId);
        *DefaultLocaleId = Locale;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtSetDefaultLocale(
    _In_ BOOLEAN UserProfile,
    _In_ LCID DefaultLocaleId)
{
    PAGED_CODE();

    if (!UserProfile &&
        !SeSinglePrivilegeCheck(SeTcbPrivilege, ExGetPreviousMode()))
    {
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    if (UserProfile)
    {
        return ExpWriteLocaleValue(EXP_LOCALE_USER_KEY,
                                   EXP_LOCALE_USER_VALUE,
                                   DefaultLocaleId,
                                   8);
    }

    PsDefaultSystemLocaleId = DefaultLocaleId;

    return ExpWriteLocaleValue(EXP_LOCALE_SYSTEM_KEY,
                               EXP_LOCALE_SYSTEM_VALUE,
                               LANGIDFROMLCID(DefaultLocaleId),
                               4);
}

NTSTATUS
NTAPI
NtQueryDefaultUILanguage(
    _Out_ LANGID *LanguageId)
{
    LANGID Language;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!NT_SUCCESS(ExpGetCurrentUserUILanguage(NULL, &Language)))
    {
        Language = PsInstallUILanguageId;
    }

    if (ExGetPreviousMode() == KernelMode)
    {
        *LanguageId = Language;
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        ProbeForWriteUshort(LanguageId);
        *LanguageId = Language;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

NTSTATUS
NTAPI
NtSetDefaultUILanguage(
    _In_ LANGID LanguageId)
{
    PAGED_CODE();

    return ExpSetCurrentUserUILanguage(NULL, LanguageId);
}

NTSTATUS
NTAPI
NtQueryInstallUILanguage(
    _Out_ LANGID *LanguageId)
{
    LANGID Language = PsInstallUILanguageId;
    ULONG Value;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (NT_SUCCESS(ExpReadLocaleValue(EXP_LOCALE_SYSTEM_KEY,
                                      EXP_LOCALE_INSTALL_VALUE,
                                      &Value)))
    {
        Language = (LANGID)Value;
    }

    if (ExGetPreviousMode() == KernelMode)
    {
        *LanguageId = Language;
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        ProbeForWriteUshort(LanguageId);
        *LanguageId = Language;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* NLS SECTIONS ***************************************************************/

static
NTSTATUS
ExpInitNlsSectionName(
    _In_ ULONG SectionType,
    _In_ ULONG SectionData,
    _Out_writes_(EXP_NLS_NAME_LENGTH) PWCHAR Buffer,
    _Out_ PUNICODE_STRING Name)
{
    NTSTATUS Status;

    PAGED_CODE();

    switch (SectionType)
    {
        case EXP_NLS_SECTION_CODEPAGE:
            Status = RtlStringCchPrintfW(Buffer, EXP_NLS_NAME_LENGTH, L"\\NLS\\NlsSectionCP%d", SectionData);
            break;

        case EXP_NLS_SECTION_NORMALIZATION:
            Status = RtlStringCchPrintfW(Buffer, EXP_NLS_NAME_LENGTH, L"\\NLS\\NlsSectionNORM%.8x", SectionData);
            break;

        case EXP_NLS_SECTION_CASING:
            Status = RtlStringCchCopyW(Buffer, EXP_NLS_NAME_LENGTH, L"\\NLS\\NlsSectionCASE");
            break;

        default:
            return STATUS_INVALID_PARAMETER_1;
    }

    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(Name, Buffer);
    ASSERT(Name->Length < EXP_NLS_NAME_LENGTH * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
NTSTATUS
ExpReadNormalizationFileName(
    _In_ ULONG Form,
    _Out_writes_(EXP_NLS_NAME_LENGTH) PWCHAR Buffer)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(EXP_NLS_NORMALIZATION_KEY);
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR ValueNameBuffer[EXP_LOCALE_DIGITS];
    UNICODE_STRING ValueName;
    ULONG InfoBuffer[EXP_NLS_NORMALIZATION_INFO_SIZE / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)InfoBuffer;
    HANDLE KeyHandle;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&KeyHandle, GENERIC_READ, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitEmptyUnicodeString(&ValueName, ValueNameBuffer, sizeof(ValueNameBuffer));
    Status = RtlIntegerToUnicodeString(Form, 16, &ValueName);
    if (NT_SUCCESS(Status))
    {
        Status = ZwQueryValueKey(KeyHandle,
                                 &ValueName,
                                 KeyValuePartialInformation,
                                 Info,
                                 sizeof(InfoBuffer),
                                 &Length);
    }
    ZwClose(KeyHandle);

    if (!NT_SUCCESS(Status))
        return Status;

    if (Info->Type != REG_SZ)
        return STATUS_UNSUCCESSFUL;

    ASSERT(Info->DataLength <= sizeof(InfoBuffer) - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data));
    return RtlStringCchPrintfW(Buffer,
                               EXP_NLS_NAME_LENGTH,
                               L"\\SystemRoot\\System32\\%.*s",
                               (int)(Info->DataLength / sizeof(WCHAR)),
                               (PCWSTR)Info->Data);
}

static
NTSTATUS
ExpInitNlsFileName(
    _In_ ULONG SectionType,
    _In_ ULONG SectionData,
    _Out_writes_(EXP_NLS_NAME_LENGTH) PWCHAR Buffer,
    _Out_ PUNICODE_STRING Name)
{
    NTSTATUS Status;

    PAGED_CODE();

    switch (SectionType)
    {
        case EXP_NLS_SECTION_CODEPAGE:
            Status = RtlStringCchPrintfW(Buffer, EXP_NLS_NAME_LENGTH, L"\\SystemRoot\\System32\\c_%.3d.nls", SectionData);
            break;

        case EXP_NLS_SECTION_NORMALIZATION:
            Status = ExpReadNormalizationFileName(SectionData, Buffer);
            break;

        case EXP_NLS_SECTION_CASING:
            Status = RtlStringCchCopyW(Buffer, EXP_NLS_NAME_LENGTH, L"\\SystemRoot\\System32\\l_intl.nls");
            break;

        default:
            return STATUS_INVALID_PARAMETER_1;
    }

    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(Name, Buffer);
    ASSERT(Name->Length < EXP_NLS_NAME_LENGTH * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

/*
 * Creates the permanent section an NLS file is shared through, or opens the
 * one a concurrent caller created first.
 */
static
NTSTATUS
ExpCreateNlsSection(
    _In_ ULONG SectionType,
    _In_ ULONG SectionData,
    _In_ POBJECT_ATTRIBUTES SectionAttributes,
    _Out_ PHANDLE SectionHandle)
{
    WCHAR FileBuffer[EXP_NLS_NAME_LENGTH];
    UNICODE_STRING FileName;
    OBJECT_ATTRIBUTES FileAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE FileHandle;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ExpInitNlsFileName(SectionType, SectionData, FileBuffer, &FileName);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&FileAttributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&FileHandle, SYNCHRONIZE, &FileAttributes, &IoStatusBlock, FILE_SHARE_READ, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwCreateSection(SectionHandle,
                             SECTION_MAP_READ,
                             SectionAttributes,
                             NULL,
                             PAGE_READONLY,
                             SEC_COMMIT,
                             FileHandle);
    ZwClose(FileHandle);
    return Status;
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpCreateNlsDirectory(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\NLS");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE DirectoryHandle;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateDirectoryObject(&DirectoryHandle, DIRECTORY_ALL_ACCESS, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return FALSE;

    ZwClose(DirectoryHandle);
    return TRUE;
}

NTSTATUS
NTAPI
NtGetNlsSectionPtr(
    _In_ ULONG SectionType,
    _In_ ULONG SectionData,
    _Out_opt_ PVOID *SectionObject,
    _Out_opt_ PVOID *BaseAddress,
    _Out_opt_ PSIZE_T ViewSize)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    WCHAR NameBuffer[EXP_NLS_NAME_LENGTH];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE SectionHandle;
    PVOID Section;
    PVOID Base = NULL;
    SIZE_T Size = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (BaseAddress == NULL && SectionObject == NULL)
        return STATUS_INVALID_PARAMETER;

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            if (BaseAddress != NULL)
                ProbeForWritePointer(BaseAddress);
            if (ViewSize != NULL)
                ProbeForWriteSize_t(ViewSize);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;

        /* Only kernel callers can be handed the section object itself */
        if (SectionObject != NULL)
            return STATUS_INVALID_PARAMETER_3;
    }

    Status = ExpInitNlsSectionName(SectionType, SectionData, NameBuffer, &Name);
    if (!NT_SUCCESS(Status))
        return Status;

    InitializeObjectAttributes(&ObjectAttributes,
                               &Name,
                               OBJ_CASE_INSENSITIVE | OBJ_OPENIF | OBJ_PERMANENT | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwOpenSection(&SectionHandle, SECTION_MAP_READ, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
    {
        Status = ExpCreateNlsSection(SectionType, SectionData, &ObjectAttributes, &SectionHandle);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = ObReferenceObjectByHandle(SectionHandle,
                                       SECTION_ALL_ACCESS,
                                       MmSectionObjectType,
                                       KernelMode,
                                       &Section,
                                       NULL);
    ZwClose(SectionHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Section != NULL);

    if (BaseAddress != NULL)
    {
        if (PreviousMode != KernelMode)
        {
            /* TODO: allocation type 0x400000 is not passed to the view mapping */
            Status = MmMapViewOfSection(Section,
                                        PsGetCurrentProcess(),
                                        &Base,
                                        0,
                                        0,
                                        NULL,
                                        &Size,
                                        ViewShare,
                                        0,
                                        PAGE_READONLY);
        }
        else
        {
            Status = MmMapViewInSystemSpace(Section, &Base, &Size);
        }
    }

    if (!NT_SUCCESS(Status) || SectionObject == NULL)
        ObDereferenceObject(Section);

    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(BaseAddress == NULL || Base != NULL);
    ASSERT(BaseAddress == NULL || Size != 0);

    if (PreviousMode == KernelMode)
    {
        if (BaseAddress != NULL)
            *BaseAddress = Base;
        if (ViewSize != NULL)
            *ViewSize = Size;
        if (SectionObject != NULL)
            *SectionObject = Section;
        return Status;
    }

    ASSERT(SectionObject == NULL);
    ASSERT(BaseAddress != NULL);

    _SEH2_TRY
    {
        *BaseAddress = Base;
        if (ViewSize != NULL)
            *ViewSize = Size;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* EOF */
