/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Redirection of DLL names by API sets, .local files and activation contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <apisets.h>
#define NDEBUG
#include <debug.h>

#define RTLP_REDIRECT_RESPECT_DOT_LOCAL 0x1
#define RTLP_REDIRECTED_BY_DOT_LOCAL    0x1
#define RTLP_REDIRECT_NAME_TOO_LONG     0x2

typedef struct _RTLP_REDIRECT_PATH
{
    UNICODE_STRING Directory[4];
    UNICODE_STRING FileName;
    PWSTR Allocated;
} RTLP_REDIRECT_PATH, *PRTLP_REDIRECT_PATH;

typedef struct _RTLP_REDIRECT_OUTPUT
{
    PUNICODE_STRING Static;
    PUNICODE_STRING Dynamic;
    PUNICODE_STRING Used;
    ULONG Flags;
    SIZE_T DirectoryChars;
} RTLP_REDIRECT_OUTPUT, *PRTLP_REDIRECT_OUTPUT;

/* actctx.c */
NTSTATUS
RtlpFindSystemDllRedirection(
    _In_ PCUNICODE_STRING Name,
    _Out_ PACTCTX_SECTION_KEYED_DATA Data);

static const UNICODE_STRING RtlpBackslash = RTL_CONSTANT_STRING(L"\\");

static
VOID
RtlpSetSubstring(
    _Out_ PUNICODE_STRING String,
    _In_ PCWSTR Buffer,
    _In_ SIZE_T Bytes)
{
    ASSERT(Bytes <= UNICODE_STRING_MAX_BYTES);
    ASSERT(Bytes % sizeof(WCHAR) == 0);
    String->Buffer = (PWSTR)Buffer;
    String->Length = (USHORT)Bytes;
    String->MaximumLength = (USHORT)Bytes;
}

static
PWSTR
RtlpAppendPart(
    _Out_writes_bytes_all_(Part->Length) PWSTR Target,
    _In_ PCUNICODE_STRING Part)
{
    RtlCopyMemory(Target, Part->Buffer, Part->Length);
    return Target + Part->Length / sizeof(WCHAR);
}

static
PWSTR
RtlpAppendDirectory(
    _Out_ PWSTR Target,
    _In_ const RTLP_REDIRECT_PATH *Path)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Path->Directory); Index++)
        Target = RtlpAppendPart(Target, &Path->Directory[Index]);
    return Target;
}

static
SIZE_T
RtlpDirectoryBytes(
    _In_ const RTLP_REDIRECT_PATH *Path)
{
    SIZE_T Bytes = 0;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Path->Directory); Index++)
        Bytes += Path->Directory[Index].Length;
    return Bytes;
}

/* A static buffer that is too small for the name keeps the directory when a dynamic string takes the name */
static
NTSTATUS
RtlpStoreRedirectedPath(
    _In_ const RTLP_REDIRECT_PATH *Path,
    _Inout_ PRTLP_REDIRECT_OUTPUT Output)
{
    SIZE_T Directory = RtlpDirectoryBytes(Path);
    SIZE_T Bytes = Directory + Path->FileName.Length;
    PUNICODE_STRING Target = Output->Static;
    PWSTR End;

    if (Bytes > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
        return STATUS_NAME_TOO_LONG;

    if (Target == NULL && Output->Dynamic == NULL)
        return STATUS_SUCCESS;

    if (Target == NULL || Target->MaximumLength < Bytes + sizeof(UNICODE_NULL))
    {
        if (Output->Dynamic == NULL)
        {
            if (Target->MaximumLength >= Directory + sizeof(UNICODE_NULL))
            {
                *RtlpAppendDirectory(Target->Buffer, Path) = UNICODE_NULL;
                Target->Buffer[0] = UNICODE_NULL;
            }
            Output->Flags |= RTLP_REDIRECT_NAME_TOO_LONG;
            return STATUS_BUFFER_TOO_SMALL;
        }

        if (Target != NULL && Target->MaximumLength >= Directory + sizeof(UNICODE_NULL))
            *RtlpAppendDirectory(Target->Buffer, Path) = UNICODE_NULL;

        Target = Output->Dynamic;
        Target->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Bytes + sizeof(UNICODE_NULL));
        if (Target->Buffer == NULL)
            return STATUS_NO_MEMORY;
        Target->MaximumLength = (USHORT)(Bytes + sizeof(UNICODE_NULL));
    }

    End = RtlpAppendDirectory(Target->Buffer, Path);
    End = RtlpAppendPart(End, &Path->FileName);
    ASSERT((SIZE_T)(End - Target->Buffer) * sizeof(WCHAR) == Bytes);
    *End = UNICODE_NULL;
    Target->Length = (USHORT)Bytes;
    ASSERT(Target->Length < Target->MaximumLength);

    Output->Used = Target;
    Output->DirectoryChars = Directory / sizeof(WCHAR);
    return STATUS_SUCCESS;
}

static
SIZE_T
RtlpFileNameOffset(
    _In_ PCUNICODE_STRING Path,
    _In_ BOOLEAN AcceptSlash)
{
    SIZE_T Index = Path->Length / sizeof(WCHAR);

    while (Index > 0 && Path->Buffer[Index - 1] != L'\\' && !(AcceptSlash && Path->Buffer[Index - 1] == L'/'))
        Index--;
    return Index;
}

static
BOOLEAN
RtlpHasExtension(
    _In_ PCUNICODE_STRING FileName)
{
    SIZE_T Index;

    for (Index = 0; Index < FileName->Length / sizeof(WCHAR); Index++)
    {
        if (FileName->Buffer[Index] == L'.')
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
RtlpRedirectedFileExists(
    _In_ const RTLP_REDIRECT_PATH *Path)
{
    SIZE_T Bytes = RtlpDirectoryBytes(Path) + Path->FileName.Length + sizeof(UNICODE_NULL);
    SIZE_T Index;
    PWSTR Name;
    BOOLEAN Exists;

    for (Index = 0; Index < Path->FileName.Length / sizeof(WCHAR); Index++)
    {
        if (Path->FileName.Buffer[Index] == UNICODE_NULL)
            return FALSE;
    }

    Name = RtlAllocateHeap(RtlGetProcessHeap(), 0, Bytes);
    if (Name == NULL)
        return FALSE;
    *RtlpAppendPart(RtlpAppendDirectory(Name, Path), &Path->FileName) = UNICODE_NULL;
    Exists = RtlDoesFileExists_U(Name);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Name);
    return Exists;
}

static
BOOLEAN
RtlpFindDotLocal(
    _In_ PCUNICODE_STRING FileName,
    _Out_ PRTLP_REDIRECT_PATH Path)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    static const UNICODE_STRING Local = RTL_CONSTANT_STRING(L".Local\\");

    RtlZeroMemory(Path, sizeof(*Path));
    if (!(Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH) || FileName->Length == 0)
        return FALSE;

    Path->FileName = *FileName;
    Path->Directory[0] = Parameters->ImagePathName;
    Path->Directory[1] = Local;
    if (RtlpRedirectedFileExists(Path))
        return TRUE;

    Path->Directory[0].Length = (USHORT)(RtlpFileNameOffset(&Parameters->ImagePathName, FALSE) * sizeof(WCHAR));
    Path->Directory[1].Length = 0;
    return RtlpRedirectedFileExists(Path);
}

/* The path segments of a file entry name a directory when they end with a separator, otherwise the file itself */
static
NTSTATUS
RtlpUsePathSegments(
    _In_ const ACTCTX_SECTION_KEYED_DATA *Data,
    _In_ const ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION *Entry,
    _In_ PCUNICODE_STRING Manifest,
    _In_ PCUNICODE_STRING FileName,
    _Out_ PRTLP_REDIRECT_PATH Path)
{
    const ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION_PATH_SEGMENT *Segments =
        (const VOID *)((const UCHAR *)Data->lpSectionBase + Entry->PathSegmentOffset);
    UNICODE_STRING Joined, Expanded, Part;
    SIZE_T Bytes = 0, Offset;
    ULONG Index, Needed;
    NTSTATUS Status;

    RtlZeroMemory(Path, sizeof(*Path));
    for (Index = 0; Index < Entry->PathSegmentCount; Index++)
        Bytes += Segments[Index].Length;
    if (Bytes == 0)
        return STATUS_SXS_KEY_NOT_FOUND;
    if (Bytes > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
        return STATUS_NAME_TOO_LONG;

    Joined.Length = 0;
    Joined.MaximumLength = (USHORT)(Bytes + sizeof(UNICODE_NULL));
    Joined.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Joined.MaximumLength);
    if (Joined.Buffer == NULL)
        return STATUS_NO_MEMORY;
    for (Index = 0; Index < Entry->PathSegmentCount; Index++)
    {
        RtlpSetSubstring(&Part, (PCWSTR)((const UCHAR *)Data->lpSectionBase + Segments[Index].Offset),
                         Segments[Index].Length);
        RtlAppendUnicodeStringToString(&Joined, &Part);
    }
    ASSERT(Joined.Length == Bytes);

    if (Entry->Flags & ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION_PATH_EXPAND)
    {
        RtlInitEmptyUnicodeString(&Expanded, NULL, 0);
        Status = RtlExpandEnvironmentStrings_U(NULL, &Joined, &Expanded, &Needed);
        if (Status == STATUS_BUFFER_TOO_SMALL && Needed <= UNICODE_STRING_MAX_BYTES)
        {
            Expanded.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Needed);
            Expanded.MaximumLength = (USHORT)Needed;
            Status = Expanded.Buffer ? RtlExpandEnvironmentStrings_U(NULL, &Joined, &Expanded, &Needed) : STATUS_NO_MEMORY;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Joined.Buffer);
        if (!NT_SUCCESS(Status))
        {
            RtlFreeHeap(RtlGetProcessHeap(), 0, Expanded.Buffer);
            return Status;
        }
        Joined = Expanded;
    }

    Path->Allocated = Joined.Buffer;
    if (RtlDetermineDosPathNameType_U(Joined.Buffer) == RtlPathTypeRelative)
        RtlpSetSubstring(&Path->Directory[0], Manifest->Buffer, RtlpFileNameOffset(Manifest, FALSE) * sizeof(WCHAR));

    Offset = RtlpFileNameOffset(&Joined, TRUE) * sizeof(WCHAR);
    RtlpSetSubstring(&Path->Directory[1], Joined.Buffer, Offset);
    if (Offset == Joined.Length)
        Path->FileName = *FileName;
    else
        RtlpSetSubstring(&Path->FileName, Joined.Buffer + Offset / sizeof(WCHAR), Joined.Length - Offset);
    return STATUS_SUCCESS;
}

/* The manifest of a shared assembly has the name of the directory that holds its files */
static
BOOLEAN
RtlpIsSharedAssembly(
    _In_ PCUNICODE_STRING Manifest,
    _In_ PCUNICODE_STRING Directory)
{
    static const UNICODE_STRING Extension = RTL_CONSTANT_STRING(L".manifest");
    SIZE_T Offset = RtlpFileNameOffset(Manifest, FALSE) * sizeof(WCHAR);
    UNICODE_STRING Name, Tail;

    if (Directory->Length == 0 || Manifest->Length - Offset != (SIZE_T)Directory->Length + Extension.Length)
        return FALSE;

    RtlpSetSubstring(&Name, Manifest->Buffer + Offset / sizeof(WCHAR), Directory->Length);
    RtlpSetSubstring(&Tail, Name.Buffer + Name.Length / sizeof(WCHAR), Extension.Length);
    return RtlEqualUnicodeString(&Name, Directory, TRUE) && RtlEqualUnicodeString(&Tail, &Extension, TRUE);
}

static
NTSTATUS
RtlpUseAssembly(
    _In_ const ACTCTX_SECTION_KEYED_DATA *Data,
    _In_ PCUNICODE_STRING FileName,
    _Out_ PRTLP_REDIRECT_PATH Path)
{
    const ACTIVATION_CONTEXT_DATA_ASSEMBLY_INFORMATION *Information = Data->AssemblyMetadata.lpInformation;
    const ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION *Entry = Data->lpData;
    static const UNICODE_STRING SideBySide = RTL_CONSTANT_STRING(L"\\WinSxS\\");
    UNICODE_STRING Manifest, Directory;

    RtlZeroMemory(Path, sizeof(*Path));
    if (Information == NULL)
        return STATUS_SXS_KEY_NOT_FOUND;

    RtlpSetSubstring(&Manifest, (PCWSTR)((PUCHAR)Data->AssemblyMetadata.lpSectionBase + Information->ManifestPathOffset),
                     Information->ManifestPathLength);
    RtlpSetSubstring(&Directory,
                     (PCWSTR)((PUCHAR)Data->AssemblyMetadata.lpSectionBase + Information->AssemblyDirectoryNameOffset),
                     Information->AssemblyDirectoryNameLength);

    if (Entry != NULL && Entry->PathSegmentCount != 0 &&
        !(Entry->Flags & ACTIVATION_CONTEXT_DATA_DLL_REDIRECTION_PATH_OMITS_ASSEMBLY_ROOT))
    {
        return RtlpUsePathSegments(Data, Entry, &Manifest, FileName, Path);
    }

    if (Manifest.Length == 0)
        return STATUS_SXS_KEY_NOT_FOUND;

    Path->FileName = *FileName;
    if (RtlpIsSharedAssembly(&Manifest, &Directory))
    {
        RtlInitUnicodeString(&Path->Directory[0], SharedUserData->NtSystemRoot);
        Path->Directory[1] = SideBySide;
        Path->Directory[2] = Directory;
        Path->Directory[3] = RtlpBackslash;
    }
    else
    {
        RtlpSetSubstring(&Path->Directory[0], Manifest.Buffer, RtlpFileNameOffset(&Manifest, FALSE) * sizeof(WCHAR));
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtlpIsSystemDirectory(
    _In_ PCUNICODE_STRING Directory)
{
    static const UNICODE_STRING Prefix = RTL_CONSTANT_STRING(L"\\??\\");
    static const UNICODE_STRING System32 = RTL_CONSTANT_STRING(L"\\System32");
    UNICODE_STRING Name, NtName, Root, Rest;
    BOOLEAN Matches = FALSE;

    if (RtlPrefixUnicodeString(&Prefix, Directory, FALSE))
        return FALSE;

    if (!NT_SUCCESS(RtlDuplicateUnicodeString(RTL_DUPLICATE_UNICODE_STRING_NULL_TERMINATE |
                                              RTL_DUPLICATE_UNICODE_STRING_ALLOCATE_NULL_STRING, Directory, &Name)))
    {
        return FALSE;
    }

    if (NT_SUCCESS(RtlDosPathNameToNtPathName_U_WithStatus(Name.Buffer, &NtName, NULL, NULL)))
    {
        Rest = NtName;
        while (Rest.Length != 0 && Rest.Buffer[Rest.Length / sizeof(WCHAR) - 1] == L'\\')
            Rest.Length -= sizeof(WCHAR);

        RtlInitUnicodeString(&Root, SharedUserData->NtSystemRoot);
        if (Rest.Length == Prefix.Length + Root.Length + System32.Length && RtlPrefixUnicodeString(&Prefix, &Rest, FALSE))
        {
            RtlpSetSubstring(&Rest, Rest.Buffer + Prefix.Length / sizeof(WCHAR), Rest.Length - Prefix.Length);
            if (RtlPrefixUnicodeString(&Root, &Rest, TRUE))
            {
                RtlpSetSubstring(&Rest, Rest.Buffer + Root.Length / sizeof(WCHAR), System32.Length);
                Matches = RtlEqualUnicodeString(&Rest, &System32, TRUE);
            }
        }
        RtlFreeUnicodeString(&NtName);
    }
    RtlFreeUnicodeString(&Name);
    return Matches;
}

/* A name with a path is redirected only for the system directory, and only by the system default context */
static
NTSTATUS
RtlpFindAssemblyFile(
    _In_ PCUNICODE_STRING Name,
    _In_opt_ PCUNICODE_STRING Extension,
    _Out_ PRTLP_REDIRECT_PATH Path,
    _Out_ PUNICODE_STRING Extended,
    _Out_ PACTCTX_SECTION_KEYED_DATA Data)
{
    SIZE_T Offset = RtlpFileNameOffset(Name, FALSE);
    UNICODE_STRING Directory, FileName;
    NTSTATUS Status;

    RtlZeroMemory(Path, sizeof(*Path));
    RtlZeroMemory(Data, sizeof(*Data));
    Data->cbSize = sizeof(*Data);
    RtlInitEmptyUnicodeString(Extended, NULL, 0);
    RtlpSetSubstring(&FileName, Name->Buffer + Offset, Name->Length - Offset * sizeof(WCHAR));
    if (FileName.Length == 0)
        return STATUS_SXS_KEY_NOT_FOUND;

    if (Offset != 0)
    {
        RtlpSetSubstring(&Directory, Name->Buffer, Offset * sizeof(WCHAR));
        if (!RtlpIsSystemDirectory(&Directory))
            return STATUS_SXS_KEY_NOT_FOUND;
    }

    if (Extension != NULL && Extension->Length != 0 && !RtlpHasExtension(&FileName))
    {
        if ((SIZE_T)FileName.Length + Extension->Length > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
            return STATUS_NAME_TOO_LONG;
        Extended->MaximumLength = FileName.Length + Extension->Length;
        Extended->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Extended->MaximumLength);
        if (Extended->Buffer == NULL)
            return STATUS_NO_MEMORY;
        RtlAppendUnicodeStringToString(Extended, &FileName);
        RtlAppendUnicodeStringToString(Extended, Extension);
        FileName = *Extended;
    }

    if (Offset != 0)
    {
        Status = RtlpFindSystemDllRedirection(&FileName, Data);
    }
    else
    {
        Status = RtlFindActivationContextSectionString(FIND_ACTCTX_SECTION_KEY_RETURN_HACTCTX |
                                                       FIND_ACTCTX_SECTION_KEY_RETURN_ASSEMBLY_METADATA,
                                                       NULL, ACTIVATION_CONTEXT_SECTION_DLL_REDIRECTION,
                                                       &FileName, Data);
    }
    if (!NT_SUCCESS(Status))
        return STATUS_SXS_KEY_NOT_FOUND;

    return RtlpUseAssembly(Data, &FileName, Path);
}

NTSTATUS
NTAPI
RtlDosApplyFileIsolationRedirection_Ustr(
    _In_ ULONG Flags,
    _In_ PUNICODE_STRING OriginalName,
    _In_ PUNICODE_STRING Extension,
    _Inout_ PUNICODE_STRING StaticString,
    _Inout_ PUNICODE_STRING DynamicString,
    _Inout_ PUNICODE_STRING *NewName,
    _In_ PULONG NewFlags,
    _In_ PSIZE_T FileNameSize,
    _In_ PSIZE_T RequiredLength)
{
    static const UNICODE_STRING DefaultExtension = RTL_CONSTANT_STRING(L".DLL");
    RTLP_REDIRECT_OUTPUT Output = { StaticString, DynamicString };
    PCUNICODE_STRING LocalExtension;
    ACTCTX_SECTION_KEYED_DATA Data;
    UNICODE_STRING Name, FileName, Extended;
    RTLP_REDIRECT_PATH Path;
    SIZE_T Offset;
    NTSTATUS Status;

    if (NewFlags)
        *NewFlags = 0;
    if (FileNameSize)
        *FileNameSize = 0;
    if (RequiredLength)
        *RequiredLength = MAX_PATH * sizeof(WCHAR);
    if (DynamicString)
        RtlInitEmptyUnicodeString(DynamicString, NULL, 0);
    if (StaticString && StaticString->MaximumLength >= sizeof(UNICODE_NULL))
        StaticString->Buffer[0] = UNICODE_NULL;

    if ((Flags & ~RTLP_REDIRECT_RESPECT_DOT_LOCAL) || !OriginalName ||
        (StaticString && DynamicString && !NewName) ||
        (!StaticString && !DynamicString && FileNameSize))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Name = *OriginalName;
    Name.Length &= ~(sizeof(WCHAR) - 1);

    if (Flags & RTLP_REDIRECT_RESPECT_DOT_LOCAL)
    {
        Offset = RtlpFileNameOffset(&Name, TRUE);
        RtlpSetSubstring(&FileName, Name.Buffer + Offset, Name.Length - Offset * sizeof(WCHAR));
        RtlInitEmptyUnicodeString(&Extended, NULL, 0);
        LocalExtension = Extension && Extension->Length ? Extension : &DefaultExtension;
        if (!RtlpHasExtension(&FileName) &&
            (NtCurrentPeb()->ProcessParameters->Flags & RTL_USER_PROCESS_PARAMETERS_PRIVATE_DLL_PATH))
        {
            if ((SIZE_T)FileName.Length + LocalExtension->Length > UNICODE_STRING_MAX_BYTES - sizeof(UNICODE_NULL))
                return STATUS_NAME_TOO_LONG;
            Extended.MaximumLength = FileName.Length + LocalExtension->Length + sizeof(UNICODE_NULL);
            Extended.Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Extended.MaximumLength);
            if (!Extended.Buffer)
                return STATUS_NO_MEMORY;
            RtlAppendUnicodeStringToString(&Extended, &FileName);
            RtlAppendUnicodeStringToString(&Extended, LocalExtension);
            FileName = Extended;
        }

        if (RtlpFindDotLocal(&FileName, &Path))
        {
            Output.Flags = RTLP_REDIRECTED_BY_DOT_LOCAL;
            Status = RtlpStoreRedirectedPath(&Path, &Output);
            RtlFreeHeap(RtlGetProcessHeap(), 0, Extended.Buffer);
            goto Done;
        }
        RtlFreeHeap(RtlGetProcessHeap(), 0, Extended.Buffer);
    }

    Status = RtlpFindAssemblyFile(&Name, Extension, &Path, &Extended, &Data);
    if (NT_SUCCESS(Status))
        Status = RtlpStoreRedirectedPath(&Path, &Output);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Path.Allocated);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Extended.Buffer);
    if (Data.hActCtx)
        RtlReleaseActivationContext(Data.hActCtx);

Done:
    if (NewFlags)
        *NewFlags = Output.Flags;
    if (NT_SUCCESS(Status) && Output.Used)
    {
        if (NewName)
            *NewName = Output.Used;
        if (FileNameSize)
            *FileNameSize = Output.DirectoryChars;
    }
    return Status;
}

NTSTATUS
NTAPI
ApiSetQueryApiSetPresence(
    _In_ PCUNICODE_STRING Namespace,
    _Out_ PBOOLEAN Present)
{
    UNICODE_STRING Host;
    BOOLEAN Resolved = FALSE;

    if (!NT_SUCCESS(ApiSetResolveToHost(APISET_WIN10, Namespace, &Resolved, &Host)))
        Resolved = FALSE;

    *Present = Resolved;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ApiSetQueryApiSetPresenceEx(
    _In_ PCUNICODE_STRING Namespace,
    _Out_ PBOOLEAN InSchema,
    _Out_ PBOOLEAN Present)
{
    return ApiSetQuerySchemaPresence(APISET_WIN10, Namespace, InSchema, Present);
}

/* The host is the module of that name in the process's own system directory, where its known DLLs live */
static
NTSTATUS
LdrpStoreApiSetHost(
    _In_ PCUNICODE_STRING Host,
    _Inout_ PRTLP_REDIRECT_OUTPUT Output)
{
    static const UNICODE_STRING System32 = RTL_CONSTANT_STRING(L"\\System32\\");
    RTLP_REDIRECT_PATH Path;

    RtlZeroMemory(&Path, sizeof(Path));
    Path.FileName = *Host;
    if (LdrpKnownDllPath.Length != 0)
    {
        Path.Directory[0] = LdrpKnownDllPath;
        Path.Directory[1] = RtlpBackslash;
    }
    else
    {
        RtlInitUnicodeString(&Path.Directory[0], SharedUserData->NtSystemRoot);
        Path.Directory[1] = System32;
    }
    return RtlpStoreRedirectedPath(&Path, Output);
}

NTSTATUS
NTAPI
LdrpApplyFileNameRedirection(
    _In_ PUNICODE_STRING OriginalName,
    _In_ PUNICODE_STRING Extension,
    _Inout_opt_ PUNICODE_STRING StaticString,
    _Inout_opt_ PUNICODE_STRING DynamicString,
    _Inout_ PUNICODE_STRING *NewName,
    _Out_ PBOOLEAN RedirectedDll,
    _Out_opt_ PBOOLEAN ApiSetRedirected)
{
    RTLP_REDIRECT_OUTPUT Output = { StaticString, DynamicString };
    PUNICODE_STRING Used = NULL;
    UNICODE_STRING Host;
    BOOLEAN Resolved = FALSE;
    NTSTATUS Status;

    ASSERT(StaticString != NULL || DynamicString != NULL);
    *RedirectedDll = FALSE;
    if (ApiSetRedirected)
        *ApiSetRedirected = FALSE;

    Status = ApiSetResolveToHost(APISET_WIN10, OriginalName, &Resolved, &Host);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Resolved)
    {
        Status = LdrpStoreApiSetHost(&Host, &Output);
        Used = Output.Used;
        if (NT_SUCCESS(Status) && ApiSetRedirected)
            *ApiSetRedirected = TRUE;
    }
    else
    {
        Status = RtlDosApplyFileIsolationRedirection_Ustr(RTLP_REDIRECT_RESPECT_DOT_LOCAL, OriginalName, Extension,
                                                          StaticString, DynamicString, &Used, NULL, NULL, NULL);
        if (Status == STATUS_SXS_KEY_NOT_FOUND)
            return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    ASSERT(Used != NULL);
    *NewName = Used;
    *RedirectedDll = TRUE;
    return STATUS_SUCCESS;
}
