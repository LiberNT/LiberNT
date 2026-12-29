/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise native process parameter relocation through NTDLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/kefuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <string.h>

BOOLEAN
CheckNativeClocks(PLARGE_INTEGER Samples)
{
    LARGE_INTEGER Counter;
    PLARGE_INTEGER ReadOnly = RtlGetCurrentPeb()->AnsiCodePageData;

    if (NtQueryPerformanceCounter(NULL, NULL) != STATUS_ACCESS_VIOLATION ||
        NtQueryPerformanceCounter(NULL, &Counter) != STATUS_ACCESS_VIOLATION ||
        NtQueryPerformanceCounter(&Counter, ReadOnly) != STATUS_ACCESS_VIOLATION ||
        NtQueryPerformanceCounter(ReadOnly, &Counter) != STATUS_ACCESS_VIOLATION)
    {
        return FALSE;
    }

    return NT_SUCCESS(NtQueryPerformanceCounter(&Samples[0], NULL)) &&
           NT_SUCCESS(NtQuerySystemTime(&Samples[1])) &&
           NT_SUCCESS(NtQueryPerformanceCounter(&Samples[2], &Samples[3])) &&
           Samples[0].QuadPart > 0 && Samples[2].QuadPart >= Samples[0].QuadPart &&
           Samples[1].QuadPart > 0 && Samples[3].QuadPart > 0;
}

static BOOLEAN
CheckNativeNls(PPEB Peb)
{
    NLSTABLEINFO Tables;
    UNICODE_STRING Lower, Upper;

    if (!Peb->AnsiCodePageData || !Peb->OemCodePageData || !Peb->UnicodeCaseTableData)
        return FALSE;
    RtlInitNlsTables(Peb->AnsiCodePageData,
                     Peb->OemCodePageData,
                     Peb->UnicodeCaseTableData,
                     &Tables);
    if (Tables.AnsiTableInfo.CodePage != 1252 || Tables.OemTableInfo.CodePage != 437)
        return FALSE;
    RtlResetRtlTranslations(&Tables);
    RtlInitUnicodeString(&Lower, L"\x00e9");
    RtlInitUnicodeString(&Upper, L"\x00c9");
    return RtlUpcaseUnicodeChar(L'\x00e9') == L'\x00c9' &&
           RtlEqualUnicodeString(&Lower, &Upper, TRUE) &&
           !RtlEqualUnicodeString(&Lower, &Upper, FALSE) &&
           RtlCompareUnicodeString(&Lower, &Upper, FALSE) > 0 &&
           RtlCompareUnicodeString(&Lower, &Upper, TRUE) == 0 &&
           RtlPrefixUnicodeString(&Peb->ProcessParameters->ImagePathName,
                                  &Peb->ProcessParameters->CommandLine,
                                  FALSE) &&
           !RtlPrefixUnicodeString(&Lower, &Upper, FALSE);
}

static BOOLEAN
CheckNativeStrings(PCUNICODE_STRING Path)
{
    ANSI_STRING Library;
    UNICODE_STRING Number;
    CHAR Name[sizeof("ntdll.dll")];
    WCHAR File[RTL_NUMBER_OF(L"native.exe")];
    ULONG Value;

    RtlInitAnsiString(&Library, "ntdll.dll");
    if (Library.Length != sizeof(Name) - 1 || Library.MaximumLength != sizeof(Name) ||
        memset(Name, 0, sizeof(Name)) != Name || memcpy(Name, Library.Buffer, Library.Length) != Name ||
        Name[Library.Length] || _stricmp(Name, "NTDLL.DLL") != 0)
    {
        return FALSE;
    }

    if (Path->MaximumLength < sizeof(File) || wcslen(Path->Buffer) * sizeof(WCHAR) != Path->Length ||
        wcscpy(File, Path->Buffer + (Path->MaximumLength - sizeof(File)) / sizeof(WCHAR)) != File ||
        _wcsicmp(File, L"NATIVE.EXE") != 0 || wcsstr(File, L".exe") != File + 6 ||
        _wcsupr(File) != File || wcsstr(File, L"NATIVE.EXE") != File)
    {
        return FALSE;
    }

    RtlInitUnicodeString(&Number, L"0x6264");
    return NT_SUCCESS(RtlUnicodeStringToInteger(&Number, 0, &Value)) && Value == IMAGE_FILE_MACHINE_LOONGARCH64;
}

ULONG
CheckProcessParameters(VOID)
{
    PPEB Peb = RtlGetCurrentPeb();
    PRTL_USER_PROCESS_PARAMETERS Params = Peb->ProcessParameters;
    WCHAR Buffer[RTL_NUMBER_OF(L"\\SystemRoot\\System32\\native.exe /test")];
    UNICODE_STRING Directory = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\");
    UNICODE_STRING Library = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32");
    UNICODE_STRING Command, Image;
    SIZE_T Index;

    if (!Params || Params->Flags || Params->Length > Params->MaximumLength ||
        Params->Length < sizeof(*Params) || Params->MaximumLength > PAGE_SIZE ||
        (ULONG_PTR)Params->ImagePathName.Buffer != sizeof(*Params) ||
        (ULONG_PTR)Params->CommandLine.Buffer != sizeof(*Params) + Params->ImagePathName.MaximumLength ||
        (ULONG_PTR)Params->CurrentDirectory.DosPath.Buffer !=
            (ULONG_PTR)Params->CommandLine.Buffer + Params->CommandLine.MaximumLength ||
        (ULONG_PTR)Params->DllPath.Buffer !=
            (ULONG_PTR)Params->CurrentDirectory.DosPath.Buffer + Params->CurrentDirectory.DosPath.MaximumLength ||
        Params->Length != sizeof(*Params) + Params->ImagePathName.MaximumLength + sizeof(Buffer) +
                          MAX_PATH * sizeof(WCHAR) + Library.MaximumLength)
    {
        return 0;
    }

    if (RtlNormalizeProcessParams(Params) != Params || Params->Flags != RTL_USER_PROCESS_PARAMETERS_NORMALIZED ||
        RtlNormalizeProcessParams(Params) != Params || Params->ImagePathName.Buffer != (PWSTR)(Params + 1) ||
        Params->CommandLine.Buffer != (PWSTR)((PUCHAR)(Params + 1) + Params->ImagePathName.MaximumLength) ||
        Params->CurrentDirectory.Handle || Params->CurrentDirectory.DosPath.MaximumLength != MAX_PATH * sizeof(WCHAR) ||
        !RtlEqualUnicodeString(&Params->CurrentDirectory.DosPath, &Directory, FALSE) ||
        Params->CurrentDirectory.DosPath.Buffer[Directory.Length / sizeof(WCHAR)] ||
        Params->DllPath.MaximumLength != Library.MaximumLength ||
        !RtlEqualUnicodeString(&Params->DllPath, &Library, FALSE) ||
        Params->DllPath.Buffer[Library.Length / sizeof(WCHAR)])
    {
        return 0;
    }

    RtlInitUnicodeString(&Image, L"\\SystemRoot\\System32\\native.exe");
    if (Params->ImagePathName.Length != Image.Length || Params->ImagePathName.MaximumLength != Image.MaximumLength ||
        Params->CommandLine.MaximumLength != sizeof(Buffer) || Params->CommandLine.Length != sizeof(Buffer) - sizeof(WCHAR))
    {
        return 0;
    }
    for (Index = 0; Index < Image.MaximumLength / sizeof(WCHAR); ++Index)
    {
        if (Params->ImagePathName.Buffer[Index] != Image.Buffer[Index])
            return 0;
    }

    Command = (UNICODE_STRING){0, sizeof(Buffer), Buffer};
    if (!NT_SUCCESS(RtlAppendUnicodeStringToString(&Command, &Image)) ||
        !NT_SUCCESS(RtlAppendUnicodeToString(&Command, L" /test")) || Command.Length != Params->CommandLine.Length)
    {
        return 0;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Buffer); ++Index)
    {
        if (Params->CommandLine.Buffer[Index] != Buffer[Index])
            return 0;
    }
    return CheckNativeNls(Peb) && CheckNativeStrings(&Params->ImagePathName);
}

static BOOLEAN
CheckDosPath(PCWSTR Path, PCWSTR Expected)
{
    UNICODE_STRING Name = {0}, Reference, File;
    PCWSTR Part = NULL;
    BOOLEAN Passed;

    RtlInitUnicodeString(&Reference, Expected);
    RtlInitUnicodeString(&File, L"smss.exe");
    if (!RtlDosPathNameToNtPathName_U(Path, &Name, &Part, NULL))
        return FALSE;
    Passed = Name.Buffer && Name.MaximumLength >= Reference.MaximumLength &&
             RtlEqualUnicodeString(&Name, &Reference, FALSE) &&
             !Name.Buffer[Name.Length / sizeof(WCHAR)] &&
             Part == Name.Buffer + (Reference.Length - File.Length) / sizeof(WCHAR);
    RtlFreeUnicodeString(&Name);
    return Passed;
}

BOOLEAN
CheckChildParameters(VOID)
{
    RTL_USER_PROCESS_PARAMETERS *Parent = RtlGetCurrentPeb()->ProcessParameters, *Child = NULL;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"LIBERNT_TEST");
    UNICODE_STRING ParentValue = RTL_CONSTANT_STRING(L"LA64");
    UNICODE_STRING ChildValue = RTL_CONSTANT_STRING(L"LA64 child");
    UNICODE_STRING Template = RTL_CONSTANT_STRING(L"native %LIBERNT_TEST%");
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(L"native LA64 child");
    WCHAR Buffer[32];
    UNICODE_STRING Output = {0, sizeof(Buffer), Buffer};
    PWSTR Environment;
    ULONG Length;
    BOOLEAN Passed = FALSE;
    NTSTATUS Status;

    if (!CheckDosPath(L"C:\\LiberNT\\temp\\..\\System32\\smss.exe", L"\\??\\C:\\LiberNT\\System32\\smss.exe") ||
        !CheckDosPath(L"\\\\?\\C:\\LiberNT\\System32\\smss.exe", L"\\??\\C:\\LiberNT\\System32\\smss.exe") ||
        !CheckDosPath(L"\\\\server\\share\\smss.exe", L"\\??\\UNC\\server\\share\\smss.exe"))
    {
        return FALSE;
    }
    if (!NT_SUCCESS(RtlCreateEnvironment(TRUE, &Environment)))
        return FALSE;
    if (!Environment || Environment == Parent->Environment ||
        !NT_SUCCESS(RtlQueryEnvironmentVariable_U(Environment, &Name, &Output)) ||
        !RtlEqualUnicodeString(&Output, &ParentValue, FALSE) ||
        !NT_SUCCESS(RtlSetEnvironmentVariable(&Environment, &Name, &ChildValue)) ||
        !NT_SUCCESS(RtlQueryEnvironmentVariable_U(NULL, &Name, &Output)) ||
        !RtlEqualUnicodeString(&Output, &ParentValue, FALSE))
    {
        goto Exit;
    }
    Status = RtlExpandEnvironmentStrings_U(Environment,
                                           &Template,
                                           &Output,
                                           &Length);
    if (!NT_SUCCESS(Status) || Length != Expected.MaximumLength ||
        !RtlEqualUnicodeString(&Output, &Expected, FALSE) || Buffer[Output.Length / sizeof(WCHAR)])
    {
        goto Exit;
    }
    Status = RtlCreateProcessParameters(&Child,
                                        &Parent->ImagePathName,
                                        NULL,
                                        NULL,
                                        &Output,
                                        Environment,
                                        NULL,
                                        NULL,
                                        NULL,
                                        NULL);
    if (!NT_SUCCESS(Status) || !Child || Child == Parent || Child->Environment == Environment ||
        Child->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED ||
        (ULONG_PTR)Child->CommandLine.Buffer >= Child->Length || RtlNormalizeProcessParams(Child) != Child ||
        !RtlEqualUnicodeString(&Child->ImagePathName, &Parent->ImagePathName, FALSE) ||
        !RtlEqualUnicodeString(&Child->CommandLine, &Expected, FALSE))
    {
        goto Exit;
    }
    Passed = NT_SUCCESS(RtlSetEnvironmentVariable(&Environment, &Name, NULL)) &&
             RtlQueryEnvironmentVariable_U(Environment, &Name, &Output) == STATUS_VARIABLE_NOT_FOUND &&
             NT_SUCCESS(RtlQueryEnvironmentVariable_U(Child->Environment, &Name, &Output)) &&
             RtlEqualUnicodeString(&Output, &ChildValue, FALSE);

Exit:
    if (Child && !NT_SUCCESS(RtlDestroyProcessParameters(Child)))
        Passed = FALSE;
    return NT_SUCCESS(RtlDestroyEnvironment(Environment)) && Passed;
}
