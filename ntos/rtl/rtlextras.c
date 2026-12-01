/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Correlation vector, placeholder, non-volatile memory, persisted state and deployment state routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define TAG_RTL_NV 'vNtR'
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
    CHAR Digits[16];
    ULONG Length, Start, Count = 0, Index;
    ULONG64 Value = 0;
    NTSTATUS Status = RtlValidateCorrelationVector(CorrelationVector);

    if (!NT_SUCCESS(Status))
        return Status;

    Length = (ULONG)strlen(CorrelationVector->Vector);
    Start = Length;
    while (Start > 0 && CorrelationVector->Vector[Start - 1] != '.')
        Start--;
    for (Index = Start; Index < Length; Index++)
    {
        Value = Value * 10 + (CorrelationVector->Vector[Index] - '0');
        if (Value > MAXULONG)
            return STATUS_INTEGER_OVERFLOW;
    }
    Value++;
    if (Value > MAXULONG)
        return STATUS_INTEGER_OVERFLOW;
    do
    {
        Digits[Count++] = (CHAR)('0' + Value % 10);
        Value /= 10;
    } while (Value != 0);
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
    return RtlIsCloudFilesPlaceholder(FileAttributes, ReparseTag) &&
           (FileAttributes & (FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) != 0;
}

NTSTATUS
NTAPI
RtlIsPartialPlaceholderFileInfo(
    _In_ CONST VOID *InfoBuffer,
    _In_ FILE_INFORMATION_CLASS InfoClass,
    _Out_ PBOOLEAN IsPartialPlaceholder)
{
    ULONG Attributes, Tag;

    if (InfoBuffer == NULL || IsPartialPlaceholder == NULL)
        return STATUS_INVALID_PARAMETER;

    switch (InfoClass)
    {
        case FileAttributeTagInformation:
            Attributes = ((PFILE_ATTRIBUTE_TAG_INFORMATION)InfoBuffer)->FileAttributes;
            Tag = ((PFILE_ATTRIBUTE_TAG_INFORMATION)InfoBuffer)->ReparseTag;
            break;
        case FileFullDirectoryInformation:
            Attributes = ((PFILE_FULL_DIR_INFORMATION)InfoBuffer)->FileAttributes;
            Tag = ((PFILE_FULL_DIR_INFORMATION)InfoBuffer)->EaSize;
            break;
        case FileBothDirectoryInformation:
            Attributes = ((PFILE_BOTH_DIR_INFORMATION)InfoBuffer)->FileAttributes;
            Tag = ((PFILE_BOTH_DIR_INFORMATION)InfoBuffer)->EaSize;
            break;
        case FileIdBothDirectoryInformation:
            Attributes = ((PFILE_ID_BOTH_DIR_INFORMATION)InfoBuffer)->FileAttributes;
            Tag = ((PFILE_ID_BOTH_DIR_INFORMATION)InfoBuffer)->EaSize;
            break;
        case FileIdFullDirectoryInformation:
            Attributes = ((PFILE_ID_FULL_DIR_INFORMATION)InfoBuffer)->FileAttributes;
            Tag = ((PFILE_ID_FULL_DIR_INFORMATION)InfoBuffer)->EaSize;
            break;
        default:
            return STATUS_NOT_SUPPORTED;
    }

    *IsPartialPlaceholder = RtlIsPartialPlaceholder(Attributes, Tag);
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

    if (IsPartialPlaceholder == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = ZwQueryInformationFile(FileHandle, &IoStatus, &Info, sizeof(Info), FileAttributeTagInformation);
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

typedef struct _RTLP_NV_TOKEN
{
    ULONG Signature;
    PVOID Base;
    SIZE_T Size;
} RTLP_NV_TOKEN, *PRTLP_NV_TOKEN;

#define RTLP_NV_SIGNATURE 0x4B54564E

static
BOOLEAN
RtlpNvTokenCovers(
    _In_ PVOID NvToken,
    _In_ PVOID Address,
    _In_ SIZE_T Size)
{
    PRTLP_NV_TOKEN Token = NvToken;

    UNREFERENCED_PARAMETER(Address);
    UNREFERENCED_PARAMETER(Size);
    if ((ULONG_PTR)NvToken == FLUSH_NV_MEMORY_DEFAULT_TOKEN)
        return TRUE;
    return Token != NULL && Token->Signature == RTLP_NV_SIGNATURE;
}

NTSTATUS
NTAPI
RtlGetNonVolatileToken(
    _In_reads_bytes_(Size) PVOID NvBuffer,
    _In_ SIZE_T Size,
    _Outptr_ PVOID *NvToken)
{
    PRTLP_NV_TOKEN Token;

    if (NvToken == NULL)
        return STATUS_INVALID_PARAMETER;
    *NvToken = NULL;
    Token = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Token), TAG_RTL_NV);
    if (Token == NULL)
        return STATUS_NO_MEMORY;
    Token->Signature = RTLP_NV_SIGNATURE;
    Token->Base = NvBuffer;
    Token->Size = Size;
    *NvToken = Token;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlFreeNonVolatileToken(
    _In_ PVOID NvToken)
{
    PRTLP_NV_TOKEN Token = NvToken;

    if (Token == NULL || Token->Signature != RTLP_NV_SIGNATURE)
        return STATUS_INVALID_PARAMETER;
    Token->Signature = 0;
    ExFreePoolWithTag(Token, TAG_RTL_NV);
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
    UNREFERENCED_PARAMETER(Flags);
    if (!RtlpNvTokenCovers(NvToken, NvBuffer, Size))
        return STATUS_INVALID_PARAMETER;
    /* TODO: no persistent-memory cache write-back is issued; the range is ordinary memory here */
    MemoryBarrier();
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

    if (NvRanges == NULL || NumRanges == 0)
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < NumRanges; Index++)
    {
        if (!RtlpNvTokenCovers(NvToken, NvRanges[Index].BaseAddress, NvRanges[Index].Length))
            return STATUS_INVALID_PARAMETER;
    }
    return RtlFlushNonVolatileMemory(NvToken, NvRanges[0].BaseAddress, NvRanges[0].Length, Flags);
}

NTSTATUS
NTAPI
RtlDrainNonVolatileFlush(
    _In_ PVOID NvToken)
{
    PRTLP_NV_TOKEN Token = NvToken;

    if ((ULONG_PTR)NvToken != FLUSH_NV_MEMORY_DEFAULT_TOKEN && (Token == NULL || Token->Signature != RTLP_NV_SIGNATURE))
        return STATUS_INVALID_PARAMETER;
    MemoryBarrier();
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
    if (!RtlpNvTokenCovers(NvToken, NvDestination, Size))
        return STATUS_INVALID_PARAMETER;
    RtlFillMemory(NvDestination, Size, Value);
    if (!(Flags & FILL_NV_MEMORY_FLAG_NO_DRAIN))
        MemoryBarrier();
    return STATUS_SUCCESS;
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
    UNREFERENCED_PARAMETER(Flags);
    if (!RtlpNvTokenCovers(NvToken, NvDestination, Size) || Source == NULL)
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(NvDestination, Source, Size);
    MemoryBarrier();
    return STATUS_SUCCESS;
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
    UNREFERENCED_PARAMETER(Flags);
    return OS_DEPLOYMENT_STANDARD;
}

ULONG
NTAPI
RtlQueryValidationRunlevel(
    _In_opt_ PCUNICODE_STRING ComponentName)
{
    UNREFERENCED_PARAMETER(ComponentName);
    return 0;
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

    if (SourceString == NULL || DestinationStringLength == NULL || *DestinationStringLength < 0)
        return STATUS_INVALID_PARAMETER;
    if (NormForm != 1 && NormForm != 2 && NormForm != 5 && NormForm != 6 && NormForm != 13)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Length = RtlpStringLength(SourceString, SourceStringLength);
    if (NormForm == 13 || !RtlpIsAsciiString(SourceString, Length))
    {
        /* FIXME: the kernel has no normalization tables; only ASCII text in the C, D, KC and KD forms is handled */
        return STATUS_NOT_IMPLEMENTED;
    }
    if (*DestinationStringLength == 0)
    {
        *DestinationStringLength = Length * 3;
        return STATUS_SUCCESS;
    }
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

    if (SourceString == NULL || Normalized == NULL)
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

    PAGED_CODE();

    if (UntrustedObject == NULL || (Handle == NULL && Object == NULL))
        return STATUS_INVALID_PARAMETER;
    *UntrustedObject = FALSE;

    if (Object == NULL)
    {
        Status = ObReferenceObjectByHandle(Handle, 0, NULL, KernelMode, &Referenced, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        Object = Referenced;
    }

    Status = ObGetObjectSecurity(Object, &Descriptor, &MemoryAllocated);
    if (NT_SUCCESS(Status) && Descriptor != NULL &&
        NT_SUCCESS(RtlGetSaclSecurityDescriptor(Descriptor, &Present, &Sacl, &Defaulted)) && Present && Sacl != NULL)
    {
        for (Index = 0; Index < Sacl->AceCount; Index++)
        {
            PSYSTEM_MANDATORY_LABEL_ACE Ace;
            PSID Sid;

            if (!NT_SUCCESS(RtlGetAce(Sacl, Index, (PVOID *)&Ace)) ||
                Ace->Header.AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE)
                continue;
            Sid = (PSID)&Ace->SidStart;
            if (*RtlSubAuthorityCountSid(Sid) > 0)
                *UntrustedObject = *RtlSubAuthoritySid(Sid, *RtlSubAuthorityCountSid(Sid) - 1) < SECURITY_MANDATORY_MEDIUM_RID;
            break;
        }
    }
    if (Descriptor != NULL)
        ObReleaseObjectSecurity(Descriptor, MemoryAllocated);
    if (Referenced != NULL)
        ObDereferenceObject(Referenced);
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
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
RtlQueryPackageIdentityEx(
    _In_ PVOID TokenObject,
    _Out_writes_bytes_to_(*PackageSize, *PackageSize) PWSTR PackageFullName,
    _Inout_ PSIZE_T PackageSize,
    _Out_writes_bytes_to_opt_(*AppIdSize, *AppIdSize) PWSTR AppId,
    _Inout_opt_ PSIZE_T AppIdSize,
    _Out_opt_ LPGUID DynamicId,
    _Out_opt_ PULONG64 Flags)
{
    if (DynamicId != NULL)
        RtlZeroMemory(DynamicId, sizeof(*DynamicId));
    if (Flags != NULL)
        *Flags = 0;
    return RtlQueryPackageIdentity(TokenObject, PackageFullName, PackageSize, AppId, AppIdSize, NULL);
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
        return STATUS_INVALID_PARAMETER;
    Info = ExAllocatePoolWithTag(PagedPool, Size, TAG_RTL_REG);
    if (Info == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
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
    if (Buffer == NULL || DataId <= GlobalDataIdUnknown || DataId > GlobalDataIdQpcBias)
        return STATUS_INVALID_PARAMETER;

    switch (DataId)
    {
        case GlobalDataIdLastSystemRITEventTickCount:
            if (Size != sizeof(ULONG))
                return STATUS_INVALID_BUFFER_SIZE;
            InterlockedExchange((volatile LONG *)&MmWriteableSharedUserData->LastSystemRITEventTickCount, *(PLONG)Buffer);
            return STATUS_SUCCESS;
        default:
            return STATUS_NOT_SUPPORTED;
    }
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
