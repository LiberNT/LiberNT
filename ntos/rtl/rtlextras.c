/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Correlation vector, placeholder, non-volatile memory, persisted state and deployment state routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <ci.h>

#define NDEBUG
#include <debug.h>

/* The 32-bit headers map the non-volatile memory routines to macros; these definitions back the 64-bit exports */
#undef RtlGetNonVolatileToken
#undef RtlFreeNonVolatileToken
#undef RtlDrainNonVolatileFlush
#undef RtlFlushNonVolatileMemory
#undef RtlFlushNonVolatileMemoryRanges
#undef RtlFillNonVolatileMemory
#undef RtlWriteNonVolatileMemory

#define TAG_RTL_REG 'gRtR'

NTSTATUS
NTAPI
RtlQueryPackageIdentity(
    _In_opt_ PVOID TokenObject,
    _Out_writes_bytes_to_opt_(*PackageSize, *PackageSize) PWSTR PackageFullName,
    _Inout_ PSIZE_T PackageSize,
    _Out_writes_bytes_to_opt_(*AppIdSize, *AppIdSize) PWSTR AppId,
    _Inout_opt_ PSIZE_T AppIdSize,
    _Out_opt_ PBOOLEAN Packaged);

static const CHAR RtlpBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static
BOOLEAN
RtlpIsBase64Char(
    _In_ CHAR Char)
{
    return (Char >= 'A' && Char <= 'Z') || (Char >= 'a' && Char <= 'z') ||
           (Char >= '0' && Char <= '9') || Char == '+' || Char == '/';
}

static
ULONG
RtlpCorrelationPrefixLength(
    _In_ CHAR Version)
{
    return Version == RTL_CORRELATION_VECTOR_VERSION_1 ? RTL_CORRELATION_VECTOR_V1_PREFIX_LENGTH :
           RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH;
}

static
ULONG
RtlpCorrelationMaxLength(
    _In_ CHAR Version)
{
    return Version == RTL_CORRELATION_VECTOR_VERSION_1 ? RTL_CORRELATION_VECTOR_V1_LENGTH - 1 :
           RTL_CORRELATION_VECTOR_V2_LENGTH - 1;
}

NTSTATUS
NTAPI
RtlInitializeCorrelationVector(
    _Out_ PCORRELATION_VECTOR CorrelationVector,
    _In_ int Version,
    _In_opt_ const GUID *Guid)
{
    UCHAR Bytes[18];
    ULONG Prefix, Index, Bits = 0, Bit = 0, Out = 0;

    if (CorrelationVector == NULL || Guid == NULL ||
        (Version != RTL_CORRELATION_VECTOR_VERSION_1 && Version != RTL_CORRELATION_VECTOR_VERSION_2))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(CorrelationVector, sizeof(*CorrelationVector));
    RtlZeroMemory(Bytes, sizeof(Bytes));
    RtlCopyMemory(Bytes, Guid, sizeof(GUID));

    Prefix = RtlpCorrelationPrefixLength((CHAR)Version);
    for (Index = 0; Out < Prefix; )
    {
        if (Bit < 6)
        {
            Bits = (Bits << 8) | Bytes[Index++];
            Bit += 8;
        }
        CorrelationVector->Vector[Out++] = RtlpBase64[(Bits >> (Bit - 6)) & 0x3F];
        Bit -= 6;
    }
    CorrelationVector->Vector[Prefix] = '.';
    CorrelationVector->Vector[Prefix + 1] = '0';
    CorrelationVector->Vector[Prefix + 2] = ANSI_NULL;
    CorrelationVector->Version = (CHAR)Version;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlValidateCorrelationVector(
    _In_ PCORRELATION_VECTOR Vector)
{
    ULONG Prefix, Length, Index;
    BOOLEAN InNumber = FALSE;

    if (Vector == NULL ||
        (Vector->Version != RTL_CORRELATION_VECTOR_VERSION_1 && Vector->Version != RTL_CORRELATION_VECTOR_VERSION_2))
        return STATUS_INVALID_PARAMETER;

    Prefix = RtlpCorrelationPrefixLength(Vector->Version);
    Length = (ULONG)strnlen(Vector->Vector, RTL_CORRELATION_VECTOR_STRING_LENGTH);
    if (Length >= RTL_CORRELATION_VECTOR_STRING_LENGTH || Length > RtlpCorrelationMaxLength(Vector->Version) ||
        Length < Prefix + 2)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < Prefix; Index++)
        if (!RtlpIsBase64Char(Vector->Vector[Index])) return STATUS_INVALID_PARAMETER;
    if (Vector->Vector[Prefix] != '.')
        return STATUS_INVALID_PARAMETER;
    for (Index = Prefix + 1; Index < Length; Index++)
    {
        CHAR Char = Vector->Vector[Index];

        if (Char == '.')
        {
            if (!InNumber) return STATUS_INVALID_PARAMETER;
            InNumber = FALSE;
        }
        else if (Char >= '0' && Char <= '9')
            InNumber = TRUE;
        else
            return STATUS_INVALID_PARAMETER;
    }
    return InNumber ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
RtlIncrementCorrelationVector(
    _Inout_ PCORRELATION_VECTOR CorrelationVector)
{
    CHAR Digits[12];
    ULONG Length, Start, Count = 0, Index;
    ULONG Magnitude;
    LONG Value = 0;
    NTSTATUS Status = RtlValidateCorrelationVector(CorrelationVector);

    if (!NT_SUCCESS(Status))
        return Status;
    Length = (ULONG)strlen(CorrelationVector->Vector);
    Start = Length;
    while (Start > 0 && CorrelationVector->Vector[Start - 1] != '.')
        Start--;
    if (Start == 0)
        return STATUS_BUFFER_OVERFLOW;
    for (Index = Start; Index < Length; Index++)
        Value = (LONG)((ULONG)Value * 10 + (ULONG)(CorrelationVector->Vector[Index] - '0'));
    Value = (LONG)((ULONG)Value + 1);

    Magnitude = (Value < 0) ? (ULONG)0 - (ULONG)Value : (ULONG)Value;
    do
    {
        Digits[Count++] = (CHAR)('0' + Magnitude % 10);
        Magnitude /= 10;
    } while (Magnitude != 0);
    if (Value < 0)
        Digits[Count++] = '-';
    if (Start + Count > RtlpCorrelationMaxLength(CorrelationVector->Version))
        return STATUS_BUFFER_OVERFLOW;
    for (Index = 0; Index < Count; Index++)
        CorrelationVector->Vector[Start + Index] = Digits[Count - 1 - Index];
    CorrelationVector->Vector[Start + Count] = ANSI_NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlExtendCorrelationVector(
    _Inout_ PCORRELATION_VECTOR CorrelationVector)
{
    ULONG Length;
    NTSTATUS Status = RtlValidateCorrelationVector(CorrelationVector);

    if (!NT_SUCCESS(Status))
        return Status;

    Length = (ULONG)strlen(CorrelationVector->Vector);
    if (Length + 2 > RtlpCorrelationMaxLength(CorrelationVector->Version))
        return STATUS_BUFFER_OVERFLOW;
    CorrelationVector->Vector[Length] = '.';
    CorrelationVector->Vector[Length + 1] = '0';
    CorrelationVector->Vector[Length + 2] = ANSI_NULL;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
RtlIsCloudFilesPlaceholder(
    _In_ ULONG FileAttributes,
    _In_ ULONG ReparseTag)
{
    return (FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
           (ReparseTag & ~IO_REPARSE_TAG_CLOUD_MASK) == IO_REPARSE_TAG_CLOUD;
}

BOOLEAN
NTAPI
RtlIsPartialPlaceholder(
    _In_ ULONG FileAttributes,
    _In_ ULONG ReparseTag)
{
    UNREFERENCED_PARAMETER(ReparseTag);
    return (FileAttributes & (FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) != 0;
}

NTSTATUS
NTAPI
RtlIsPartialPlaceholderFileInfo(
    _In_ CONST VOID *InfoBuffer,
    _In_ FILE_INFORMATION_CLASS InfoClass,
    _Out_ PBOOLEAN IsPartialPlaceholder)
{
    ULONG Attributes;

    ASSERT(InfoBuffer != NULL && IsPartialPlaceholder != NULL);
    switch (InfoClass)
    {
        case FileAttributeTagInformation:
            Attributes = ((PFILE_ATTRIBUTE_TAG_INFORMATION)InfoBuffer)->FileAttributes;
            break;
        case FileFullDirectoryInformation:
        case FileBothDirectoryInformation:
        case FileIdBothDirectoryInformation:
        case FileIdFullDirectoryInformation:
        case FileIdExtdDirectoryInformation:
        case FileIdExtdBothDirectoryInformation:
        case FileId64ExtdDirectoryInformation:
        case FileId64ExtdBothDirectoryInformation:
        case FileIdAllExtdDirectoryInformation:
        case FileIdAllExtdBothDirectoryInformation:
            Attributes = ((PFILE_FULL_DIR_INFORMATION)InfoBuffer)->FileAttributes;
            break;
        default:
            return (InfoClass >= FileMaximumInformation) ? STATUS_INVALID_INFO_CLASS : STATUS_NOT_SUPPORTED;
    }
    *IsPartialPlaceholder = (Attributes & (FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) != 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlIsPartialPlaceholderFileHandle(
    _In_ HANDLE FileHandle,
    _Out_ PBOOLEAN IsPartialPlaceholder)
{
    FILE_ATTRIBUTE_TAG_INFORMATION Info;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    ASSERT(IsPartialPlaceholder != NULL);
    Status = ZwQueryInformationFile(FileHandle, &IoStatus, &Info, sizeof(Info), FileAttributeTagInformation);
    if (Status == STATUS_INVALID_PARAMETER)
    {
        *IsPartialPlaceholder = FALSE;
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    *IsPartialPlaceholder = RtlIsPartialPlaceholder(Info.FileAttributes, Info.ReparseTag);
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlFillMemoryNonTemporal(
    _Out_writes_bytes_all_(Length) VOID UNALIGNED *Destination,
    _In_ SIZE_T Length,
    _In_ CONST UCHAR Value)
{
    RtlFillMemory(Destination, Length, Value);
}

#define RTLP_NV_TOKEN_VALID 0x1
#define RTLP_NV_TOKEN_FLUSH_CACHES 0x2

static
VOID
RtlpNvWriteBack(
    _In_ PVOID Address,
    _In_ SIZE_T Size)
{
    PUCHAR Base = Address;
    ULONG Chunk;

    while (Size != 0)
    {
        Chunk = (Size > MAXULONG) ? MAXULONG : (ULONG)Size;
        KeInvalidateRangeAllCaches(Base, Chunk);
        Base += Chunk;
        Size -= Chunk;
    }
}

NTSTATUS
NTAPI
RtlGetNonVolatileToken(
    _In_reads_bytes_(Size) PVOID NvBuffer,
    _In_ SIZE_T Size,
    _Outptr_ PVOID *NvToken)
{
    UNREFERENCED_PARAMETER(NvBuffer);
    UNREFERENCED_PARAMETER(Size);
    ASSERT(NvToken != NULL);

    *NvToken = (PVOID)(ULONG_PTR)(RTLP_NV_TOKEN_VALID | RTLP_NV_TOKEN_FLUSH_CACHES);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFreeNonVolatileToken(
    _In_ PVOID NvToken)
{
    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDrainNonVolatileFlush(
    _In_ PVOID NvToken)
{
    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    if ((ULONG_PTR)NvToken & RTLP_NV_TOKEN_FLUSH_CACHES)
        MemoryBarrier();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFlushNonVolatileMemory(
    _In_ PVOID NvToken,
    _In_reads_bytes_(Size) PVOID NvBuffer,
    _In_ SIZE_T Size,
    _In_ ULONG Flags)
{
    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    if ((ULONG_PTR)NvToken & RTLP_NV_TOKEN_FLUSH_CACHES)
    {
        RtlpNvWriteBack(NvBuffer, Size);
        if (!(Flags & FLUSH_NV_MEMORY_IN_FLAG_NO_DRAIN))
            RtlDrainNonVolatileFlush(NvToken);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFlushNonVolatileMemoryRanges(
    _In_ PVOID NvToken,
    _In_reads_(NumRanges) PNV_MEMORY_RANGE NvRanges,
    _In_ SIZE_T NumRanges,
    _In_ ULONG Flags)
{
    SIZE_T Index;

    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    if ((ULONG_PTR)NvToken & RTLP_NV_TOKEN_FLUSH_CACHES)
    {
        for (Index = 0; Index < NumRanges; Index++)
        {
            RtlFlushNonVolatileMemory(NvToken, NvRanges[Index].BaseAddress, NvRanges[Index].Length,
                                      Flags | FLUSH_NV_MEMORY_IN_FLAG_NO_DRAIN);
        }
        if (!(Flags & FLUSH_NV_MEMORY_IN_FLAG_NO_DRAIN))
            RtlDrainNonVolatileFlush(NvToken);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFillNonVolatileMemory(
    _In_ PVOID NvToken,
    _Out_writes_bytes_(Size) VOID UNALIGNED *NvDestination,
    _In_ SIZE_T Size,
    _In_ CONST UCHAR Value,
    _In_ ULONG Flags)
{
    ULONG Mode = Flags & (FILL_NV_MEMORY_FLAG_FLUSH | FILL_NV_MEMORY_FLAG_NON_TEMPORAL);

    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    if (Mode != FILL_NV_MEMORY_FLAG_FLUSH)
    {
        if (!(Mode & FILL_NV_MEMORY_FLAG_NON_TEMPORAL))
        {
            RtlFillMemory(NvDestination, Size, Value);
            return STATUS_SUCCESS;
        }
        if (Size >= sizeof(ULONG64))
        {
            RtlFillMemoryNonTemporal(NvDestination, Size, Value);
            return STATUS_SUCCESS;
        }
    }
    RtlFillMemory(NvDestination, Size, Value);
    return RtlFlushNonVolatileMemory(NvToken, NvDestination, Size,
                                     (Mode == FILL_NV_MEMORY_FLAG_FLUSH && (Flags & FILL_NV_MEMORY_FLAG_NO_DRAIN)) ?
                                     FLUSH_NV_MEMORY_IN_FLAG_NO_DRAIN : 0);
}

NTSTATUS
NTAPI
RtlWriteNonVolatileMemory(
    _In_ PVOID NvToken,
    _Out_writes_bytes_(Size) VOID UNALIGNED *NvDestination,
    _In_reads_bytes_(Size) CONST VOID UNALIGNED *Source,
    _In_ SIZE_T Size,
    _In_ ULONG Flags)
{
    ULONG Mode = Flags & (WRITE_NV_MEMORY_FLAG_FLUSH | WRITE_NV_MEMORY_FLAG_NON_TEMPORAL);

    if (!((ULONG_PTR)NvToken & RTLP_NV_TOKEN_VALID))
        return STATUS_INVALID_PARAMETER;
    if (Mode != WRITE_NV_MEMORY_FLAG_FLUSH)
    {
        if (!(Mode & WRITE_NV_MEMORY_FLAG_NON_TEMPORAL))
        {
            RtlCopyMemory(NvDestination, Source, Size);
            return STATUS_SUCCESS;
        }
        if (Size >= sizeof(ULONG64))
        {
            RtlCopyMemory(NvDestination, Source, Size);
            return STATUS_SUCCESS;
        }
    }
    RtlCopyMemory(NvDestination, Source, Size);
    return RtlFlushNonVolatileMemory(NvToken, NvDestination, Size,
                                     (Mode == WRITE_NV_MEMORY_FLAG_FLUSH && (Flags & WRITE_NV_MEMORY_FLAG_NO_DRAIN)) ?
                                     FLUSH_NV_MEMORY_IN_FLAG_NO_DRAIN : 0);
}

NTSTATUS
NTAPI
RtlGetPersistedStateLocation(
    _In_ PCWSTR SourceID,
    _In_opt_ PCWSTR CustomValue,
    _In_opt_ PCWSTR DefaultPath,
    _In_ STATE_LOCATION_TYPE StateLocationType,
    _Out_writes_bytes_to_opt_(BufferLengthIn, *BufferLengthOut) PWCHAR TargetPath,
    _In_ ULONG BufferLengthIn,
    _Out_opt_ PULONG BufferLengthOut)
{
    PCWSTR Path = DefaultPath;
    SIZE_T Bytes;

    UNREFERENCED_PARAMETER(SourceID);
    UNREFERENCED_PARAMETER(CustomValue);

    if (BufferLengthOut != NULL)
        *BufferLengthOut = 0;
    if (StateLocationType != LocationTypeRegistry && StateLocationType != LocationTypeFileSystem)
        return STATUS_INVALID_PARAMETER;
    if (Path == NULL)
        return STATUS_NOT_FOUND;
    /* TODO: the state separation redirection map is not consulted; the default location is returned */
    Bytes = (wcslen(Path) + 1) * sizeof(WCHAR);
    if (Bytes > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    if (BufferLengthOut != NULL)
        *BufferLengthOut = (ULONG)Bytes;
    if (TargetPath == NULL || BufferLengthIn < Bytes)
        return STATUS_BUFFER_OVERFLOW;
    RtlCopyMemory(TargetPath, Path, Bytes);
    return STATUS_SUCCESS;
}

OS_DEPLOYEMENT_STATE_VALUES
NTAPI
RtlOsDeploymentState(
    _In_ ULONG Flags)
{
    static UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\Setup");
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Compact");
    OBJECT_ATTRIBUTES Attributes;
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OS_DEPLOYEMENT_STATE_VALUES State = OS_DEPLOYMENT_STANDARD;
    HANDLE Key;
    ULONG Length;

    UNREFERENCED_PARAMETER(Flags);
    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_READ, &Attributes)))
        return State;
    if (NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, sizeof(Buffer), &Length)) &&
        Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG) && *(PULONG)Info->Data != 0)
    {
        State = OS_DEPLOYMENT_COMPACT;
    }
    ZwClose(Key);
    return State;
}

ULONG
NTAPI
RtlQueryValidationRunlevel(
    _In_opt_ PCUNICODE_STRING ComponentName)
{
    static UNICODE_STRING KeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ValidationRunlevels");
    OBJECT_ATTRIBUTES Attributes;
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    ULONG Global = SharedUserData->GlobalValidationRunlevel;
    ULONG Value = 0, Length;
    HANDLE Key;

    PAGED_CODE();

    if (ComponentName == NULL || Global == MAXULONG)
        return Global;
    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return Global;
    if (NT_SUCCESS(ZwQueryValueKey(Key, (PUNICODE_STRING)ComponentName, KeyValuePartialInformation, Info,
                                   sizeof(Buffer), &Length)) &&
        Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
    {
        Value = *(PULONG)Info->Data;
    }
    ZwClose(Key);
    return Global | Value;
}

static
BOOLEAN
RtlpIsAsciiString(
    _In_reads_(Length) PCWSTR String,
    _In_ LONG Length)
{
    LONG Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (String[Index] >= 0x80)
            return FALSE;
    }
    return TRUE;
}

static
LONG
RtlpStringLength(
    _In_ PCWSTR String,
    _In_ LONG Length)
{
    return Length < 0 ? (LONG)wcslen(String) + 1 : Length;
}

NTSTATUS
NTAPI
RtlNormalizeString(
    _In_ ULONG NormForm,
    _In_ PCWSTR SourceString,
    _In_ LONG SourceStringLength,
    _Out_writes_to_(*DestinationStringLength, *DestinationStringLength) PWSTR DestinationString,
    _Inout_ PLONG DestinationStringLength)
{
    LONG Length;

    if (SourceString == NULL || SourceStringLength < -1 || NormForm == 0 ||
        DestinationStringLength == NULL || *DestinationStringLength < 0)
        return STATUS_INVALID_PARAMETER;
    if (NormForm != 1 && NormForm != 2 && NormForm != 5 && NormForm != 6 && NormForm != 13)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Length = RtlpStringLength(SourceString, SourceStringLength);
    if (NormForm == 13 || !RtlpIsAsciiString(SourceString, Length))
    {
        /* FIXME: the kernel has no normalization tables; only ASCII text in the C, D, KC and KD forms is handled */
        return STATUS_NOT_IMPLEMENTED;
    }
    if (*DestinationStringLength == 0 || DestinationString == NULL)
    {
        *DestinationStringLength = Length * 3;
        return STATUS_SUCCESS;
    }
    if (!(SourceString + Length <= DestinationString || DestinationString + *DestinationStringLength <= SourceString))
        return STATUS_INVALID_PARAMETER;
    if (*DestinationStringLength < Length)
    {
        *DestinationStringLength = Length;
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlCopyMemory(DestinationString, SourceString, Length * sizeof(WCHAR));
    *DestinationStringLength = Length;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlIsNormalizedString(
    _In_ ULONG NormForm,
    _In_ PCWSTR SourceString,
    _In_ LONG SourceStringLength,
    _Out_ PBOOLEAN Normalized)
{
    LONG Length;

    if (SourceString == NULL || Normalized == NULL || SourceStringLength < -1 || NormForm == 0)
        return STATUS_INVALID_PARAMETER;
    if (NormForm != 1 && NormForm != 2 && NormForm != 5 && NormForm != 6 && NormForm != 13)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Length = RtlpStringLength(SourceString, SourceStringLength);
    if (NormForm == 13 || !RtlpIsAsciiString(SourceString, Length))
        return STATUS_NOT_IMPLEMENTED;
    *Normalized = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlIdnToNameprepUnicode(
    _In_ ULONG Flags,
    _In_ PCWSTR SourceString,
    _In_ LONG SourceStringLength,
    _Out_writes_to_(*DestinationStringLength, *DestinationStringLength) PWSTR DestinationString,
    _Inout_ PLONG DestinationStringLength)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(SourceStringLength);
    UNREFERENCED_PARAMETER(DestinationString);
    if (SourceString == NULL || DestinationStringLength == NULL)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: IDNA mapping needs the normalization tables the kernel does not load */
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS
NTAPI
RtlIdnToAscii(
    _In_ ULONG Flags,
    _In_ PCWSTR SourceString,
    _In_ LONG SourceStringLength,
    _Out_writes_to_(*DestinationStringLength, *DestinationStringLength) PWSTR DestinationString,
    _Inout_ PLONG DestinationStringLength)
{
    return RtlIdnToNameprepUnicode(Flags, SourceString, SourceStringLength, DestinationString, DestinationStringLength);
}

NTSTATUS
NTAPI
RtlIdnToUnicode(
    _In_ ULONG Flags,
    _In_ PCWSTR SourceString,
    _In_ LONG SourceStringLength,
    _Out_writes_to_(*DestinationStringLength, *DestinationStringLength) PWSTR DestinationString,
    _Inout_ PLONG DestinationStringLength)
{
    return RtlIdnToNameprepUnicode(Flags, SourceString, SourceStringLength, DestinationString, DestinationStringLength);
}

static
BOOLEAN
RtlpIsTokenSandboxed(
    _In_ PACCESS_TOKEN AccessToken)
{
    PTOKEN Token = (PTOKEN)AccessToken;
    PTOKEN_MANDATORY_LABEL Label = NULL;
    BOOLEAN Sandboxed = FALSE;

    if (Token->TokenFlags & (TOKEN_LOWBOX | TOKEN_SANDBOX_INERT))
        return TRUE;
    if (NT_SUCCESS(SeQueryInformationToken(AccessToken, TokenIntegrityLevel, (PVOID *)&Label)))
    {
        PSID Sid = Label->Label.Sid;

        if (Sid != NULL && *RtlSubAuthorityCountSid(Sid) > 0)
            Sandboxed = *RtlSubAuthoritySid(Sid, *RtlSubAuthorityCountSid(Sid) - 1) < SECURITY_MANDATORY_MEDIUM_RID;
        ExFreePool(Label);
    }
    return Sandboxed;
}

BOOLEAN
NTAPI
RtlIsSandboxedToken(
    _In_opt_ PSECURITY_SUBJECT_CONTEXT Context,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    SECURITY_SUBJECT_CONTEXT Captured;
    BOOLEAN Sandboxed;

    PAGED_CODE();

    if (PreviousMode == KernelMode)
        return FALSE;
    if (Context != NULL)
        return RtlpIsTokenSandboxed(SeQuerySubjectContextToken(Context));

    SeCaptureSubjectContext(&Captured);
    Sandboxed = RtlpIsTokenSandboxed(SeQuerySubjectContextToken(&Captured));
    SeReleaseSubjectContext(&Captured);
    return Sandboxed;
}

#define RTLP_RES_SEARCH_REFUSED_FLAGS 0xFFF00C00
#define RTLP_RES_SEARCH_SHORT_PATH    0x00000002

NTSTATUS
NTAPI
LdrResSearchResource(
    _In_ PVOID File,
    _In_reads_(ResourceIdPathLength) PULONG_PTR ResourceIdPath,
    _In_ ULONG ResourceIdPathLength,
    _In_ ULONG Flags,
    _Out_ PVOID *Resource,
    _Out_ PULONG_PTR Size,
    _Out_writes_bytes_opt_(*FoundLanguageLength) PVOID FoundLanguage,
    _Inout_opt_ PULONG FoundLanguageLength)
{
    PIMAGE_RESOURCE_DATA_ENTRY DataEntry;
    LDR_RESOURCE_INFO Info;
    ULONG Length = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (File == NULL || ResourceIdPath == NULL)
        return STATUS_INVALID_PARAMETER;
    if (FoundLanguage != NULL && FoundLanguageLength == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Flags & RTLP_RES_SEARCH_REFUSED_FLAGS)
        return STATUS_INVALID_PARAMETER_4;
    if ((ResourceIdPathLength < 3 && !(Flags & RTLP_RES_SEARCH_SHORT_PATH)) || ResourceIdPathLength > 4)
        return STATUS_INVALID_PARAMETER_3;

    RtlZeroMemory(&Info, sizeof(Info));
    if (ResourceIdPathLength > 0) Info.Type = ResourceIdPath[0];
    if (ResourceIdPathLength > 1) Info.Name = ResourceIdPath[1];
    if (ResourceIdPathLength > 2) Info.Language = ResourceIdPath[2];

    /* TODO: the language fallback and satellite file flags are not honoured, and the language found is not named */
    Status = LdrFindResource_U(File, &Info, RESOURCE_DATA_LEVEL, &DataEntry);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = LdrAccessResource(File, DataEntry, Resource, &Length);
    if (NT_SUCCESS(Status))
        *Size = Length;

    return Status;
}

NTSTATUS
NTAPI
RtlDeriveCapabilitySidsFromName(
    _In_ PUNICODE_STRING CapabilityName,
    _Out_ PSID CapabilityGroupSid,
    _Out_ PSID CapabilitySid)
{
    static const SID_IDENTIFIER_AUTHORITY AppAuthority = {SECURITY_APP_PACKAGE_AUTHORITY};
    static const SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    /* The capabilities that have a SID of their own in winnt.h, in the order of their RIDs */
    static const PCWSTR WellKnown[] =
    {
        L"INTERNETCLIENT", L"INTERNETCLIENTSERVER", L"PRIVATENETWORKCLIENTSERVER", L"PICTURESLIBRARY",
        L"VIDEOSLIBRARY", L"MUSICLIBRARY", L"DOCUMENTSLIBRARY", L"ENTERPRISEAUTHENTICATION",
        L"SHAREDUSERCERTIFICATES", L"REMOVABLESTORAGE", L"APPOINTMENTS", L"CONTACTS",
    };
    UNICODE_STRING UppercaseName, Known;
    ULONG WellKnownRid = 0;
    NTSTATUS Status;
    ULONG Hash[8];
    PISID Sid;
    ULONG i;

    PAGED_CODE();

    Status = RtlUpcaseUnicodeString(&UppercaseName, CapabilityName, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    for (i = 0; i < RTL_NUMBER_OF(WellKnown); i++)
    {
        RtlInitUnicodeString(&Known, WellKnown[i]);
        if (RtlEqualUnicodeString(&UppercaseName, &Known, FALSE))
        {
            WellKnownRid = SECURITY_CAPABILITY_INTERNET_CLIENT + i;
            break;
        }
    }

    if (!CiSha256((const unsigned char *)UppercaseName.Buffer, UppercaseName.Length, (unsigned char *)Hash))
        Status = STATUS_INTERNAL_ERROR;
    RtlFreeUnicodeString(&UppercaseName);
    if (!NT_SUCCESS(Status))
        return Status;

    Sid = CapabilitySid;
    Sid->Revision = SID_REVISION;
    Sid->IdentifierAuthority = AppAuthority;
    *RtlSubAuthoritySid(Sid, 0) = SECURITY_CAPABILITY_BASE_RID;
    if (WellKnownRid != 0)
    {
        Sid->SubAuthorityCount = 2;
        *RtlSubAuthoritySid(Sid, 1) = WellKnownRid;
    }
    else
    {
        Sid->SubAuthorityCount = 2 + RTL_NUMBER_OF(Hash);
        *RtlSubAuthoritySid(Sid, 1) = SECURITY_CAPABILITY_APP_RID;
        RtlCopyMemory(Sid->SubAuthority + 2, Hash, sizeof(Hash));
    }

    Sid = CapabilityGroupSid;
    Sid->Revision = SID_REVISION;
    Sid->IdentifierAuthority = NtAuthority;
    Sid->SubAuthorityCount = 1 + RTL_NUMBER_OF(Hash);
    *RtlSubAuthoritySid(Sid, 0) = SECURITY_BUILTIN_DOMAIN_RID;
    RtlCopyMemory(Sid->SubAuthority + 1, Hash, sizeof(Hash));

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCheckTokenCapability(
    _In_opt_ HANDLE TokenHandle,
    _In_ PSID CapabilitySidToCheck,
    _Out_ PBOOLEAN HasCapability)
{
    static GENERIC_MAPPING Mapping = {STANDARD_RIGHTS_READ | 1, STANDARD_RIGHTS_WRITE, STANDARD_RIGHTS_EXECUTE, STANDARD_RIGHTS_ALL | 1};
    const ACCESS_MASK Wanted = DELETE | 1;
    SECURITY_SUBJECT_CONTEXT Context;
    SECURITY_DESCRIPTOR Descriptor;
    UCHAR AclBuffer[0xA0];
    PACL Dacl = (PACL)AclBuffer;
    PTOKEN Token = NULL;
    PSID User;
    ACCESS_MASK Granted = 0;
    NTSTATUS AccessStatus = STATUS_ACCESS_DENIED;
    NTSTATUS Status;

    PAGED_CODE();

    *HasCapability = FALSE;

    if (!RtlValidSid(CapabilitySidToCheck))
        return STATUS_INVALID_PARAMETER;

    SeCaptureSubjectContext(&Context);

    if (TokenHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(TokenHandle,
                                           TOKEN_QUERY,
                                           SeTokenObjectType,
                                           ExGetPreviousMode(),
                                           (PVOID *)&Token,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            SeReleaseSubjectContext(&Context);
            return Status;
        }

        User = Token->UserAndGroups[0].Sid;
    }
    else
    {
        User = ((PTOKEN)SeQuerySubjectContextToken(&Context))->UserAndGroups[0].Sid;
    }

    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status)) Status = RtlSetOwnerSecurityDescriptor(&Descriptor, User, FALSE);
    if (NT_SUCCESS(Status)) Status = RtlSetGroupSecurityDescriptor(&Descriptor, User, FALSE);
    if (NT_SUCCESS(Status)) Status = RtlCreateAcl(Dacl, sizeof(AclBuffer), ACL_REVISION);
    if (NT_SUCCESS(Status)) Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, Wanted, User);
    if (NT_SUCCESS(Status)) Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, Wanted, CapabilitySidToCheck);
    if (NT_SUCCESS(Status)) Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Dacl, FALSE);

    if (NT_SUCCESS(Status))
    {
        if (Token != NULL)
        {
            SECURITY_SUBJECT_CONTEXT Asked = Context;

            Asked.ClientToken = Token;
            Asked.ImpersonationLevel = SecurityImpersonation;
            if (SeAccessCheck(&Descriptor, &Asked, FALSE, Wanted, 0, NULL, &Mapping, ExGetPreviousMode(), &Granted, &AccessStatus))
                *HasCapability = (BOOLEAN)(Granted == Wanted);
        }
        else if (SeAccessCheck(&Descriptor, &Context, FALSE, Wanted, 0, NULL, &Mapping, ExGetPreviousMode(), &Granted, &AccessStatus))
        {
            *HasCapability = (BOOLEAN)(Granted == Wanted);
        }
    }

    if (Token != NULL) ObDereferenceObject(Token);
    SeReleaseSubjectContext(&Context);
    return Status;
}

BOOLEAN
NTAPI
RtlIsFunctionalityAvailable(
    _In_ ULONG Functionality)
{
    /* TODO: the bits are the ones the reference system reports; nothing here computes them */
    static const ULONG Available[4] = {0x0000003E, 0, 0, 0};

    if (Functionality >= 0x80)
        return FALSE;

    return (BOOLEAN)((Available[Functionality / 32] >> (Functionality % 32)) & 1);
}

NTSTATUS
NTAPI
RtlIsUntrustedObject(
    _In_opt_ HANDLE Handle,
    _In_opt_ PVOID Object,
    _Out_ PBOOLEAN UntrustedObject)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BOOLEAN MemoryAllocated = FALSE, Present, Defaulted;
    PVOID Referenced = NULL;
    PACL Sacl = NULL;
    ULONG Index;
    NTSTATUS Status;

    ASSERT(UntrustedObject != NULL);
    *UntrustedObject = TRUE;
    if ((Handle == NULL) == (Object == NULL))
        return STATUS_INVALID_PARAMETER;
    if (Object == NULL)
    {
        Status = ObReferenceObjectByHandle(Handle, 0, NULL, KernelMode, &Referenced, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        Object = Referenced;
    }
    Status = ObGetObjectSecurity(Object, &Descriptor, &MemoryAllocated);
    if (NT_SUCCESS(Status))
    {
        BOOLEAN Untrusted = FALSE;

        if (Descriptor != NULL &&
            NT_SUCCESS(RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Sacl, &Defaulted)) && Present && Sacl != NULL)
        {
            for (Index = 0; Index < Sacl->AceCount; Index++)
            {
                PSYSTEM_MANDATORY_LABEL_ACE Ace;
                PSID Sid;

                if (!NT_SUCCESS(RtlGetAce(Sacl, Index, (PVOID *)&Ace)) ||
                    Ace->Header.AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE || (Ace->Header.AceFlags & INHERIT_ONLY_ACE))
                    continue;
                Sid = (PSID)&Ace->SidStart;
                Untrusted = *RtlSubAuthorityCountSid(Sid) == 0 ||
                            *RtlSubAuthoritySid(Sid, *RtlSubAuthorityCountSid(Sid) - 1) < SECURITY_MANDATORY_MEDIUM_RID;
                break;
            }
        }
        *UntrustedObject = Untrusted;
    }
    if (Descriptor != NULL)
        ObReleaseObjectSecurity(Descriptor, MemoryAllocated);
    if (Referenced != NULL)
        ObDereferenceObject(Referenced);
    return Status;
}

static
ULONG
RtlpRemoveDuplicateAces(
    _Inout_opt_ PACL Acl,
    _In_ BOOLEAN CheckOnly)
{
    ULONG Index, Other, Removed = 0;
    PACE_HEADER Ace, Previous;

    if (Acl == NULL)
        return 0;
    for (Index = 1; Index < Acl->AceCount; )
    {
        BOOLEAN Duplicate = FALSE;

        if (!NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace)))
            break;
        for (Other = 0; Other < Index; Other++)
        {
            if (NT_SUCCESS(RtlGetAce(Acl, Other, (PVOID *)&Previous)) && Previous->AceSize == Ace->AceSize &&
                RtlEqualMemory(Previous, Ace, Ace->AceSize))
            {
                Duplicate = TRUE;
                break;
            }
        }
        if (!Duplicate)
        {
            Index++;
            continue;
        }
        Removed++;
        if (CheckOnly)
        {
            Index++;
            continue;
        }
        RtlDeleteAce(Acl, Index);
    }
    return Removed;
}

BOOLEAN
NTAPI
RtlNormalizeSecurityDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR *SecurityDescriptor,
    _In_ ULONG SecurityDescriptorLength,
    _Out_opt_ PSECURITY_DESCRIPTOR *NewSecurityDescriptor,
    _Out_opt_ PULONG NewSecurityDescriptorLength,
    _In_ BOOLEAN CheckOnly)
{
    PSECURITY_DESCRIPTOR Work;
    PACL Dacl = NULL, Sacl = NULL;
    BOOLEAN Present, Defaulted;
    ULONG Removed = 0, Length;

    PAGED_CODE();

    if (NewSecurityDescriptor != NULL)
        *NewSecurityDescriptor = NULL;
    if (NewSecurityDescriptorLength != NULL)
        *NewSecurityDescriptorLength = 0;
    if (SecurityDescriptor == NULL || *SecurityDescriptor == NULL ||
        !RtlValidRelativeSecurityDescriptor(*SecurityDescriptor, SecurityDescriptorLength, 0))
        return FALSE;

    Work = ExAllocatePoolWithTag(PagedPool, SecurityDescriptorLength, TAG_SE);
    if (Work == NULL)
        return FALSE;
    RtlCopyMemory(Work, *SecurityDescriptor, SecurityDescriptorLength);

    if (NT_SUCCESS(RtlGetDaclSecurityDescriptor(Work, &Present, &Dacl, &Defaulted)) && Present)
        Removed += RtlpRemoveDuplicateAces(Dacl, CheckOnly);
    if (NT_SUCCESS(RtlGetSaclSecurityDescriptor(Work, &Present, &Sacl, &Defaulted)) && Present)
        Removed += RtlpRemoveDuplicateAces(Sacl, CheckOnly);

    if (Removed == 0 || CheckOnly)
    {
        ExFreePoolWithTag(Work, TAG_SE);
        return Removed != 0;
    }

    Length = RtlLengthSecurityDescriptor(Work);
    ASSERT(Length <= SecurityDescriptorLength);
    if (NewSecurityDescriptor != NULL)
    {
        *NewSecurityDescriptor = Work;
        if (NewSecurityDescriptorLength != NULL)
            *NewSecurityDescriptorLength = SecurityDescriptorLength;
        return TRUE;
    }
    RtlCopyMemory(*SecurityDescriptor, Work, SecurityDescriptorLength);
    ExFreePoolWithTag(Work, TAG_SE);
    return TRUE;
}

NTSTATUS
NTAPI
RtlQueryPackageClaims(
    _In_opt_ PVOID TokenObject,
    _Out_writes_bytes_to_opt_(*PackageSize, *PackageSize) PWSTR PackageFullName,
    _Inout_opt_ PSIZE_T PackageSize,
    _Out_writes_bytes_to_opt_(*AppIdSize, *AppIdSize) PWSTR AppId,
    _Inout_opt_ PSIZE_T AppIdSize,
    _Out_opt_ PGUID DynamicId,
    _Out_opt_ PVOID PackageClaim);

NTSTATUS
NTAPI
RtlQueryPackageIdentityEx(
    _In_ PVOID TokenObject,
    _Out_writes_bytes_to_(*PackageSize, *PackageSize) PWSTR PackageFullName,
    _Inout_ PSIZE_T PackageSize,
    _Out_writes_bytes_to_opt_(*AppIdSize, *AppIdSize) PWSTR AppId,
    _Inout_opt_ PSIZE_T AppIdSize,
    _Out_opt_ LPGUID DynamicId,
    _Out_opt_ PULONG64 Flags)
{
    NTSTATUS Status;

    Status = RtlQueryPackageClaims(TokenObject, PackageFullName, PackageSize, AppId, AppIdSize, DynamicId, NULL);
    if (NT_SUCCESS(Status) && Flags != NULL)
        *Flags = 0;
    return Status;
}

static
NTSTATUS
RtlpQueryRegistryValue(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _In_ ULONG ValueLength,
    _Out_opt_ PULONG ValueType,
    _Out_writes_bytes_to_(ValueLength, *ResultLength) PVOID ValueData,
    _Out_ PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    ULONG Size = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + ValueLength, Needed = 0;
    NTSTATUS Status;

    if (Size < ValueLength)
        return STATUS_INTEGER_OVERFLOW;
    Info = ExAllocatePoolWithTag(PagedPool, Size, TAG_RTL_REG);
    if (Info == NULL)
        return STATUS_NO_MEMORY;
    Status = ZwQueryValueKey(KeyHandle, ValueName, KeyValuePartialInformation, Info, Size, &Needed);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(ValueData, Info->Data, Info->DataLength);
        *ResultLength = Info->DataLength;
        if (ValueType != NULL)
            *ValueType = Info->Type;
    }
    else if (Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL)
    {
        *ResultLength = Needed - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
        if (ValueType != NULL)
            *ValueType = Info->Type;
        Status = STATUS_BUFFER_OVERFLOW;
    }
    ExFreePoolWithTag(Info, TAG_RTL_REG);
    return Status;
}

NTSTATUS
NTAPI
RtlQueryRegistryValueWithFallback(
    _In_opt_ HANDLE PrimaryHandle,
    _In_opt_ HANDLE FallbackHandle,
    _In_ PUNICODE_STRING ValueName,
    _In_ ULONG ValueLength,
    _Out_opt_ PULONG ValueType,
    _Out_writes_bytes_to_(ValueLength, *ResultLength) PVOID ValueData,
    _Out_range_(<=, ValueLength) PULONG ResultLength)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    PAGED_CODE();

    if (ValueName == NULL || ResultLength == NULL || (ValueData == NULL && ValueLength != 0) ||
        (PrimaryHandle == NULL && FallbackHandle == NULL))
        return STATUS_INVALID_PARAMETER;
    *ResultLength = 0;

    if (PrimaryHandle != NULL)
    {
        Status = RtlpQueryRegistryValue(PrimaryHandle, ValueName, ValueLength, ValueType, ValueData, ResultLength);
        if (Status != STATUS_OBJECT_NAME_NOT_FOUND || FallbackHandle == NULL)
            return Status;
    }
    return RtlpQueryRegistryValue(FallbackHandle, ValueName, ValueLength, ValueType, ValueData, ResultLength);
}

NTSTATUS
NTAPI
RtlRaiseCustomSystemEventTrigger(
    _In_ PCUSTOM_SYSTEM_EVENT_TRIGGER_CONFIG TriggerConfig)
{
    if (TriggerConfig == NULL || TriggerConfig->Size != sizeof(*TriggerConfig) || TriggerConfig->TriggerId == NULL)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: no service trigger consumer exists to receive custom system event triggers */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
RtlSetSystemGlobalData(
    _In_ RTL_SYSTEM_GLOBAL_DATA_ID DataId,
    _In_ PVOID Buffer,
    _In_ ULONG Size)
{
    volatile KUSER_SHARED_DATA *Shared = MmWriteableSharedUserData;
    ULONG Bit;

    if (Buffer == NULL)
        return STATUS_INVALID_PARAMETER;

#define RTLP_REQUIRE_SIZE(Wanted) if (Size != (Wanted)) return STATUS_INVALID_BUFFER_SIZE
    switch (DataId)
    {
        case GlobalDataIdRngSeedVersion:
            RTLP_REQUIRE_SIZE(sizeof(ULONGLONG));
            Shared->RNGSeedVersion = *(PULONGLONG)Buffer;
            break;
        case GlobalDataIdImageNumberLow:
            RTLP_REQUIRE_SIZE(sizeof(USHORT));
            Shared->ImageNumberLow = *(PUSHORT)Buffer;
            break;
        case GlobalDataIdImageNumberHigh:
            RTLP_REQUIRE_SIZE(sizeof(USHORT));
            Shared->ImageNumberHigh = *(PUSHORT)Buffer;
            break;
        case GlobalDataIdTimeZoneId:
            RTLP_REQUIRE_SIZE(sizeof(ULONG));
            InterlockedExchange((volatile LONG *)&Shared->TimeZoneId, *(PLONG)Buffer);
            break;
        case GlobalDataIdKdDebuggerEnabled:
            RTLP_REQUIRE_SIZE(sizeof(UCHAR));
            Shared->KdDebuggerEnabled = *(PUCHAR)Buffer;
            break;
        case GlobalDataIdLastSystemRITEventTickCount:
            RTLP_REQUIRE_SIZE(sizeof(ULONG));
            InterlockedExchange((volatile LONG *)&Shared->LastSystemRITEventTickCount, *(PLONG)Buffer);
            break;
        case GlobalDataIdConsoleSharedDataFlags:
            RTLP_REQUIRE_SIZE(sizeof(ULONG));
            Bit = *(PULONG)Buffer & ~0x40000000UL;
            if (Bit >= 32)
                return STATUS_INVALID_PARAMETER;
            if (*(PULONG)Buffer & 0x40000000UL)
                InterlockedOr((volatile LONG *)&Shared->SharedDataFlags, (LONG)(1UL << Bit));
            else
                InterlockedAnd((volatile LONG *)&Shared->SharedDataFlags, (LONG)~(1UL << Bit));
            break;
        case GlobalDataIdNtSystemRootDrive:
            RTLP_REQUIRE_SIZE(sizeof(WCHAR));
            Shared->NtSystemRoot[0] = *(PWCHAR)Buffer;
            break;
        case GlobalDataIdQpcBypassEnabled:
            RTLP_REQUIRE_SIZE(sizeof(UCHAR));
            Shared->QpcBypassEnabled = *(PUCHAR)Buffer;
            break;
        case GlobalDataIdQpcData:
            RTLP_REQUIRE_SIZE(sizeof(USHORT));
            Shared->QpcData = *(PUSHORT)Buffer;
            break;
        case GlobalDataIdQpcBias:
            RTLP_REQUIRE_SIZE(sizeof(ULONGLONG));
            Shared->QpcBias = *(PULONGLONG)Buffer;
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }
#undef RTLP_REQUIRE_SIZE
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
RtlIsMultiUsersInSessionSku(VOID)
{
    return SharedUserData->DbgMultiUsersInSessionSku != 0;
}

CHAR
NTAPI
RtlQueryProcessPlaceholderCompatibilityMode(VOID)
{
    PPEB Peb = PsGetCurrentProcess()->Peb;
    CHAR Mode = PHCM_ERROR_NO_PEB;

    if (Peb == NULL)
        return PHCM_ERROR_NO_PEB;
    _SEH2_TRY
    {
        Mode = ReadNoFence8((volatile CHAR *)&Peb->PlaceholderCompatibilityMode);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Mode = PHCM_ERROR_NO_PEB;
    }
    _SEH2_END;
    return Mode;
}

CHAR
NTAPI
RtlSetProcessPlaceholderCompatibilityMode(
    _In_ CHAR Mode)
{
    PPEB Peb = PsGetCurrentProcess()->Peb;
    CHAR Previous = PHCM_ERROR_NO_PEB;

    if (Mode < PHCM_APPLICATION_DEFAULT || Mode > PHCM_MAX)
        return PHCM_ERROR_INVALID_PARAMETER;
    if (Peb == NULL)
        return PHCM_ERROR_NO_PEB;
    _SEH2_TRY
    {
        Previous = InterlockedExchange8((volatile CHAR *)&Peb->PlaceholderCompatibilityMode, Mode);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Previous = PHCM_ERROR_NO_PEB;
    }
    _SEH2_END;
    return Previous;
}

CHAR
NTAPI
RtlQueryThreadPlaceholderCompatibilityMode(VOID)
{
    PTEB Teb = (PTEB)PsGetCurrentThread()->Tcb.Teb;
    CHAR Mode = PHCM_ERROR_NO_TEB;

    if (Teb == NULL)
        return PHCM_ERROR_NO_TEB;
    _SEH2_TRY
    {
        Mode = Teb->PlaceholderCompatibilityMode;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Mode = PHCM_ERROR_NO_TEB;
    }
    _SEH2_END;
    return Mode;
}

CHAR
NTAPI
RtlSetThreadPlaceholderCompatibilityMode(
    _In_ CHAR Mode)
{
    PTEB Teb = (PTEB)PsGetCurrentThread()->Tcb.Teb;
    CHAR Previous = PHCM_ERROR_NO_TEB;

    if (Mode < PHCM_APPLICATION_DEFAULT || Mode > PHCM_MAX)
        return PHCM_ERROR_INVALID_PARAMETER;
    if (Teb == NULL)
        return PHCM_ERROR_NO_TEB;
    _SEH2_TRY
    {
        Previous = Teb->PlaceholderCompatibilityMode;
        Teb->PlaceholderCompatibilityMode = Mode;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Previous = PHCM_ERROR_NO_TEB;
    }
    _SEH2_END;
    return Previous;
}
