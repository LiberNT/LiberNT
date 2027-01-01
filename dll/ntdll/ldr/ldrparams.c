/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process parameters: the copy on the heap, the search path and the current directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

/* The image load policy that puts the system directory in front of the search path */
#define LDRP_IMAGE_LOAD_POLICY 10
#define LDRP_PREFER_SYSTEM32 0x4

UNICODE_STRING LdrpDefaultPath;

static const USHORT LdrpParameterStrings[] =
{
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DllPath),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ImagePathName),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CommandLine),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, WindowTitle),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DesktopInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ShellInfo),
    FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, RuntimeData)
};

static
PUNICODE_STRING
LdrpParameterString(
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters,
    _In_ ULONG Index)
{
    return (PUNICODE_STRING)((PUCHAR)Parameters + LdrpParameterStrings[Index]);
}

static
SIZE_T
LdrpEnvironmentSize(
    _In_ PCWSTR Environment)
{
    PCWSTR End = Environment;

    while (*End != UNICODE_NULL)
        End += wcslen(End) + 1;
    return (End + 1 - Environment) * sizeof(WCHAR);
}

/* The creator of the process can put the environment into memory of its own, which nobody needs after the copy */
static
VOID
LdrpReleaseEnvironment(
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters)
{
    MEMORY_BASIC_INFORMATION ParametersInfo, EnvironmentInfo;
    PVOID Base = Parameters->Environment;
    SIZE_T Size = 0;

    if (!NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(), Parameters, MemoryBasicInformation, &ParametersInfo,
                                         sizeof(ParametersInfo), NULL)) ||
        !NT_SUCCESS(NtQueryVirtualMemory(NtCurrentProcess(), Base, MemoryBasicInformation, &EnvironmentInfo,
                                         sizeof(EnvironmentInfo), NULL)))
    {
        return;
    }
    if (EnvironmentInfo.AllocationBase == Base && EnvironmentInfo.AllocationBase != ParametersInfo.AllocationBase &&
        EnvironmentInfo.Type == MEM_PRIVATE)
    {
        NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
    }
}

/* The current directory and the environment can be replaced later, so each has a heap block of its own */
PRTL_USER_PROCESS_PARAMETERS
LdrpCopyProcessParameters(
    _In_ PPEB Peb,
    _In_ PRTL_USER_PROCESS_PARAMETERS Parameters)
{
    PUNICODE_STRING Directory = &Parameters->CurrentDirectory.DosPath, Source, Target;
    SIZE_T Size = sizeof(*Parameters), EnvironmentSize = 0;
    PVOID NewDirectory = NULL, NewEnvironment = NULL;
    PRTL_USER_PROCESS_PARAMETERS Copy;
    PUCHAR Free;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(LdrpParameterStrings); i++)
    {
        Source = LdrpParameterString(Parameters, i);
        if (Source->Buffer != NULL)
            Size += Source->MaximumLength;
    }

    Copy = RtlAllocateHeap(Peb->ProcessHeap, 0, Size);
    if (Directory->Buffer != NULL && Directory->MaximumLength != 0)
        NewDirectory = RtlAllocateHeap(Peb->ProcessHeap, 0, Directory->MaximumLength);
    if (Parameters->Environment != NULL)
    {
        EnvironmentSize = LdrpEnvironmentSize(Parameters->Environment);
        NewEnvironment = RtlAllocateHeap(Peb->ProcessHeap, 0, EnvironmentSize);
    }
    if (Copy == NULL || (NewDirectory == NULL && Directory->Buffer != NULL && Directory->MaximumLength != 0) ||
        (NewEnvironment == NULL && Parameters->Environment != NULL))
    {
        if (NewEnvironment != NULL)
            RtlFreeHeap(Peb->ProcessHeap, 0, NewEnvironment);
        if (NewDirectory != NULL)
            RtlFreeHeap(Peb->ProcessHeap, 0, NewDirectory);
        if (Copy != NULL)
            RtlFreeHeap(Peb->ProcessHeap, 0, Copy);
        return NULL;
    }

    RtlCopyMemory(Copy, Parameters, sizeof(*Parameters));
    Copy->MaximumLength = (ULONG)Size;
    Copy->Length = (ULONG)Size;
    Free = (PUCHAR)(Copy + 1);
    for (i = 0; i < RTL_NUMBER_OF(LdrpParameterStrings); i++)
    {
        Source = LdrpParameterString(Parameters, i);
        Target = LdrpParameterString(Copy, i);
        if (Source->Buffer == NULL)
            continue;
        RtlCopyMemory(Free, Source->Buffer, Source->MaximumLength);
        Target->Buffer = (PWSTR)Free;
        Free += Source->MaximumLength;
    }
    if (NewDirectory != NULL)
    {
        RtlCopyMemory(NewDirectory, Directory->Buffer, Directory->MaximumLength);
        Copy->CurrentDirectory.DosPath.Buffer = NewDirectory;
    }
    if (NewEnvironment != NULL)
    {
        RtlCopyMemory(NewEnvironment, Parameters->Environment, EnvironmentSize);
        LdrpReleaseEnvironment(Parameters);
    }
    Copy->Environment = NewEnvironment;
    Copy->EnvironmentSize = EnvironmentSize;
    Peb->ProcessParameters = Copy;
    return Copy;
}

static
BOOLEAN
LdrpIsSystem32Preferred(VOID)
{
    struct
    {
        ULONG Policy;
        ULONG Flags;
    } Mitigation = { LDRP_IMAGE_LOAD_POLICY, 0 };

    return NT_SUCCESS(NtQueryInformationProcess(NtCurrentProcess(), ProcessMitigationPolicy, &Mitigation,
                                                sizeof(Mitigation), NULL)) &&
           (Mitigation.Flags & LDRP_PREFER_SYSTEM32);
}

/* The path stays for the life of the process, so its buffer is never freed */
VOID
LdrpInitializeDefaultPath(
    _In_ PCUNICODE_STRING DllPath)
{
    static const WCHAR System32[] = L"\\system32;";
    PCWSTR Root = SharedUserData->NtSystemRoot;
    SIZE_T RootLength = wcslen(Root) * sizeof(WCHAR);
    SIZE_T Length = RootLength + sizeof(System32) - sizeof(UNICODE_NULL) + DllPath->Length;
    PUCHAR Buffer;

    LdrpDefaultPath = *DllPath;
    if (!LdrpIsSystem32Preferred() || Length > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
        return;
    Buffer = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, Length + sizeof(UNICODE_NULL));
    if (Buffer == NULL)
        return;

    RtlCopyMemory(Buffer, Root, RootLength);
    RtlCopyMemory(Buffer + RootLength, System32, sizeof(System32) - sizeof(UNICODE_NULL));
    RtlCopyMemory(Buffer + Length - DllPath->Length, DllPath->Buffer, DllPath->Length);
    LdrpDefaultPath.Buffer = (PWSTR)Buffer;
    LdrpDefaultPath.Length = (USHORT)Length;
    LdrpDefaultPath.MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));
}

/* Without a directory the process starts in the root of the system drive. One that cannot be opened stays as it is. */
VOID
LdrpInitializeCurrentDirectory(
    _In_opt_ PCUNICODE_STRING Directory)
{
    WCHAR Root[] = { SharedUserData->NtSystemRoot[0], SharedUserData->NtSystemRoot[1], SharedUserData->NtSystemRoot[2], UNICODE_NULL };
    UNICODE_STRING Path;
    NTSTATUS Status;

    if (Directory != NULL && Directory->Buffer != NULL && Directory->Length != 0 && Directory->Buffer[0] != UNICODE_NULL)
        Path = *Directory;
    else
        RtlInitUnicodeString(&Path, Root);

    Status = RtlSetCurrentDirectory_U(&Path);
    if (!NT_SUCCESS(Status))
        DPRINT1("LDR: The current directory %wZ is not opened, status 0x%08lx\n", &Path, Status);
}
