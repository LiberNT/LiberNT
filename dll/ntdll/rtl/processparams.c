/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Building the parameter block of a new process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define RTLP_CURRENT_DIRECTORY_SIZE (MAX_PATH * sizeof(WCHAR))

static const UNICODE_STRING RtlpNoString = { 0, 0, NULL };
static const UNICODE_STRING RtlpBlankString = RTL_CONSTANT_STRING(L"");

static
SIZE_T
RtlpEnvironmentSize(
    _In_ PCWSTR Environment)
{
    PCWSTR Variable = Environment;

    while (*Variable != UNICODE_NULL)
        Variable += wcslen(Variable) + 1;

    return ALIGN_UP_BY((SIZE_T)(Variable + 1 - Environment) * sizeof(WCHAR), sizeof(PVOID));
}

static
VOID
RtlpPlaceString(
    _Inout_ PUCHAR *Cursor,
    _Out_ PUNICODE_STRING Target,
    _In_ PCUNICODE_STRING Source,
    _In_ USHORT MaximumLength,
    _In_ SIZE_T Space)
{
    ASSERT(Space >= Source->Length);

    Target->Length = Source->Length;
    Target->MaximumLength = MaximumLength;
    Target->Buffer = (PWSTR)*Cursor;

    RtlCopyMemory(Target->Buffer, Source->Buffer, Source->Length);

    *Cursor += ALIGN_UP_BY(Space, sizeof(PVOID));
}

static
BOOLEAN
RtlpNeedsPathSeparator(
    _In_ PCUNICODE_STRING Directory)
{
    ASSERT(Directory->Length >= sizeof(WCHAR));

    return Directory->Buffer[Directory->Length / sizeof(WCHAR) - 1] != OBJ_NAME_PATH_SEPARATOR;
}

NTSTATUS
NTAPI
RtlCreateProcessParametersEx(
    _Out_ PRTL_USER_PROCESS_PARAMETERS *ProcessParameters,
    _In_ PUNICODE_STRING ImagePathName,
    _In_opt_ PUNICODE_STRING DllPath,
    _In_opt_ PUNICODE_STRING CurrentDirectory,
    _In_opt_ PUNICODE_STRING CommandLine,
    _In_opt_ PWSTR Environment,
    _In_opt_ PUNICODE_STRING WindowTitle,
    _In_opt_ PUNICODE_STRING DesktopInfo,
    _In_opt_ PUNICODE_STRING ShellInfo,
    _In_opt_ PUNICODE_STRING RuntimeInfo,
    _In_ ULONG Flags)
{
    PCUNICODE_STRING Strings[] =
    {
        ImagePathName, DllPath, CurrentDirectory, CommandLine, WindowTitle, DesktopInfo, ShellInfo, RuntimeInfo
    };
    PRTL_USER_PROCESS_PARAMETERS Parameters = NULL;
    PCUNICODE_STRING Dll, Command, Title, Desktop, Shell, Runtime;
    SIZE_T Size, EnvironmentSize;
    UNICODE_STRING Directory;
    BOOLEAN AddSeparator = FALSE;
    SIZE_T CommandMaximum;
    PUCHAR Cursor;
    ULONG Index;

    if ((Flags & ~RTL_USER_PROCESS_PARAMETERS_NORMALIZED) || ImagePathName == NULL)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; Index < RTL_NUMBER_OF(Strings); Index++)
    {
        if (Strings[Index] != NULL && Strings[Index]->MaximumLength < Strings[Index]->Length)
            return STATUS_INVALID_PARAMETER;
    }

    Dll = DllPath ? DllPath : &RtlpNoString;
    Command = CommandLine ? CommandLine : ImagePathName;
    Title = WindowTitle ? WindowTitle : &RtlpBlankString;
    Desktop = DesktopInfo ? DesktopInfo : &RtlpBlankString;
    Shell = ShellInfo ? ShellInfo : &RtlpBlankString;
    Runtime = RuntimeInfo && RuntimeInfo->Length ? RuntimeInfo : &RtlpNoString;

    if (CurrentDirectory != NULL)
    {
        if (CurrentDirectory->Length < sizeof(WCHAR)) return STATUS_INVALID_PARAMETER;
        AddSeparator = RtlpNeedsPathSeparator(CurrentDirectory);
        Directory = *CurrentDirectory;
        if (Directory.Length + (AddSeparator ? sizeof(WCHAR) : 0) > RTLP_CURRENT_DIRECTORY_SIZE)
            return STATUS_INVALID_PARAMETER;
    }

    CommandMaximum = Command->Length;
    if (Command->MaximumLength != Command->Length) CommandMaximum += sizeof(UNICODE_NULL);

    RtlAcquirePebLock();
    _SEH2_TRY
    {
        if (CurrentDirectory == NULL)
        {
            Directory = NtCurrentPeb()->ProcessParameters->CurrentDirectory.DosPath;
            if (Directory.Length > RTLP_CURRENT_DIRECTORY_SIZE)
                _SEH2_YIELD(return STATUS_INVALID_PARAMETER);
        }

        if (Environment == NULL) Environment = NtCurrentPeb()->ProcessParameters->Environment;
        EnvironmentSize = RtlpEnvironmentSize(Environment);

        Size = sizeof(*Parameters) + RTLP_CURRENT_DIRECTORY_SIZE;
        Size += ALIGN_UP_BY((SIZE_T)Dll->MaximumLength, sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)ImagePathName->Length + sizeof(UNICODE_NULL), sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)Command->Length + sizeof(UNICODE_NULL), sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)Title->MaximumLength, sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)Desktop->MaximumLength, sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)Shell->MaximumLength, sizeof(PVOID));
        Size += ALIGN_UP_BY((SIZE_T)Runtime->MaximumLength, sizeof(PVOID));

        Parameters = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Size + EnvironmentSize);
        if (Parameters == NULL) _SEH2_YIELD(return STATUS_INSUFFICIENT_RESOURCES);

        Parameters->MaximumLength = (ULONG)Size;
        Parameters->Length = (ULONG)Size;
        Parameters->Flags = RTL_USER_PROCESS_PARAMETERS_NORMALIZED;

        Cursor = (PUCHAR)(Parameters + 1);
        RtlpPlaceString(&Cursor,
                        &Parameters->CurrentDirectory.DosPath,
                        &Directory,
                        RTLP_CURRENT_DIRECTORY_SIZE,
                        RTLP_CURRENT_DIRECTORY_SIZE);
        if (AddSeparator)
        {
            Parameters->CurrentDirectory.DosPath.Buffer[Directory.Length / sizeof(WCHAR)] = OBJ_NAME_PATH_SEPARATOR;
            Parameters->CurrentDirectory.DosPath.Length += sizeof(WCHAR);
        }

        RtlpPlaceString(&Cursor, &Parameters->DllPath, Dll, Dll->MaximumLength, Dll->MaximumLength);
        RtlpPlaceString(&Cursor,
                        &Parameters->ImagePathName,
                        ImagePathName,
                        ImagePathName->Length + sizeof(UNICODE_NULL),
                        (SIZE_T)ImagePathName->Length + sizeof(UNICODE_NULL));
        RtlpPlaceString(&Cursor,
                        &Parameters->CommandLine,
                        Command,
                        (USHORT)CommandMaximum,
                        CommandMaximum);
        RtlpPlaceString(&Cursor, &Parameters->WindowTitle, Title, Title->MaximumLength, Title->MaximumLength);
        RtlpPlaceString(&Cursor, &Parameters->DesktopInfo, Desktop, Desktop->MaximumLength, Desktop->MaximumLength);
        RtlpPlaceString(&Cursor, &Parameters->ShellInfo, Shell, Shell->MaximumLength, Shell->MaximumLength);
        RtlpPlaceString(&Cursor, &Parameters->RuntimeData, Runtime, Runtime->MaximumLength, Runtime->MaximumLength);
        ASSERT(Cursor <= (PUCHAR)Parameters + Size);

        if (Dll == &RtlpNoString) Parameters->DllPath.Buffer = NULL;
        if (Runtime == &RtlpNoString) Parameters->RuntimeData.Buffer = NULL;

        Parameters->Environment = (PWSTR)((PUCHAR)Parameters + Size);
        Parameters->EnvironmentSize = EnvironmentSize;
        RtlCopyMemory(Parameters->Environment, Environment, EnvironmentSize);
    }
    _SEH2_FINALLY
    {
        if (_SEH2_AbnormalTermination() && Parameters != NULL)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Parameters);

        RtlReleasePebLock();
    }
    _SEH2_END;

    if (!(Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED)) RtlDeNormalizeProcessParams(Parameters);

    *ProcessParameters = Parameters;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCreateProcessParameters(
    _Out_ PRTL_USER_PROCESS_PARAMETERS *ProcessParameters,
    _In_ PUNICODE_STRING ImagePathName,
    _In_opt_ PUNICODE_STRING DllPath,
    _In_opt_ PUNICODE_STRING CurrentDirectory,
    _In_opt_ PUNICODE_STRING CommandLine,
    _In_opt_ PWSTR Environment,
    _In_opt_ PUNICODE_STRING WindowTitle,
    _In_opt_ PUNICODE_STRING DesktopInfo,
    _In_opt_ PUNICODE_STRING ShellInfo,
    _In_opt_ PUNICODE_STRING RuntimeInfo)
{
    return RtlCreateProcessParametersEx(ProcessParameters,
                                        ImagePathName,
                                        DllPath,
                                        CurrentDirectory,
                                        CommandLine,
                                        Environment,
                                        WindowTitle,
                                        DesktopInfo,
                                        ShellInfo,
                                        RuntimeInfo,
                                        0);
}

NTSTATUS
NTAPI
RtlDestroyProcessParameters(
    _In_ PRTL_USER_PROCESS_PARAMETERS ProcessParameters)
{
    return RtlFreeHeap(RtlGetProcessHeap(), 0, ProcessParameters) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}
