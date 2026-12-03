/*
 * PROJECT:     LiberNT Broadcom/Cypress CYW43xx Native 802.11 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SDIO chip revision to firmware, RAM and board NVRAM selection
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef UNIT_TEST
#include <ntddk.h>
#endif
#include "fwselect.h"

static const CYW_SDIO_CHIP CywSdioChips[] =
{
    {
        BRCM_CC_43430_CHIP_ID, 0x00000002, CywCpuCoreArmCm3, 0, 0,
        CYW_FW_43430_BIN, CYW_FW_43430_CLM, CYW_FW_43430_NVRAM,
        CY_DEFAULT_F2_WATERMARK, FALSE
    },
    {
        BRCM_CC_4345_CHIP_ID, 0x00000200, CywCpuCoreArmCr4, CYW43455_RAMBASE, 0,
        CYW_FW_43456_BIN, CYW_FW_43456_CLM, CYW_FW_43456_NVRAM,
        CY_43455_F2_WATERMARK, TRUE
    },
    {
        BRCM_CC_4345_CHIP_ID, 0xFFFFFDFF, CywCpuCoreArmCr4, CYW43455_RAMBASE, CYW43455_RAMSIZE,
        CYW_FW_43455_BIN, CYW_FW_43455_CLM, CYW_FW_43455_NVRAM,
        CY_43455_F2_WATERMARK, TRUE
    },
};

PCCYW_SDIO_CHIP
CywFindSdioChip(
    _In_ ULONG ChipId,
    _In_ ULONG ChipRev)
{
    ULONG Index;

    if (ChipRev >= 32)
    {
        return NULL;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(CywSdioChips); Index++)
    {
        if (CywSdioChips[Index].ChipId == ChipId &&
            (CywSdioChips[Index].RevisionMask & (1UL << ChipRev)) != 0)
        {
            ASSERT(CywSdioChips[Index].FirmwarePath != NULL);
            ASSERT(CywSdioChips[Index].NvramPath != NULL);
            ASSERT(CywSdioChips[Index].CpuCoreType == CywCpuCoreArmCm3 ||
                   CywSdioChips[Index].CpuCoreType == CywCpuCoreArmCr4);
            return &CywSdioChips[Index];
        }
    }

    return NULL;
}

static
BOOLEAN
CywIsFileNameCharacter(
    _In_ CHAR Character)
{
    switch (Character)
    {
        case '<':
        case '>':
        case ':':
        case '"':
        case '/':
        case '\\':
        case '|':
        case '?':
        case '*':
            return FALSE;

        default:
            return Character >= 0x20 && Character <= 0x7E;
    }
}

NTSTATUS
CywBuildBoardFilePath(
    _In_z_ PCWSTR GenericPath,
    _In_reads_bytes_opt_(CompatibleLength) const CHAR *Compatible,
    _In_ ULONG CompatibleLength,
    _Out_writes_z_(PathChars) PWSTR Path,
    _In_ ULONG PathChars)
{
    ULONG GenericLength;
    ULONG BoardLength;
    ULONG ExtensionStart;
    ULONG Index;
    ULONG Out;

    if (GenericPath == NULL || Path == NULL || PathChars == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Path[0] = UNICODE_NULL;

    if (Compatible == NULL || CompatibleLength == 0)
    {
        return STATUS_NOT_FOUND;
    }

    for (BoardLength = 0; BoardLength < CompatibleLength; BoardLength++)
    {
        if (Compatible[BoardLength] == '\0')
        {
            break;
        }
    }
    if (BoardLength == CompatibleLength)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (BoardLength == 0)
    {
        return STATUS_NOT_FOUND;
    }
    for (Index = 0; Index < BoardLength; Index++)
    {
        if (Compatible[Index] != '/' && !CywIsFileNameCharacter(Compatible[Index]))
        {
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    for (GenericLength = 0; GenericPath[GenericLength] != UNICODE_NULL; GenericLength++)
    {
        NOTHING;
    }
    ExtensionStart = GenericLength;
    for (Index = GenericLength; Index > 0; Index--)
    {
        if (GenericPath[Index - 1] == L'\\')
        {
            break;
        }
        if (GenericPath[Index - 1] == L'.')
        {
            ExtensionStart = Index - 1;
            break;
        }
    }

    if (GenericLength >= PathChars ||
        BoardLength + 1 >= PathChars - GenericLength)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Out = 0;
    for (Index = 0; Index < ExtensionStart; Index++)
    {
        Path[Out++] = GenericPath[Index];
    }
    Path[Out++] = L'.';
    for (Index = 0; Index < BoardLength; Index++)
    {
        Path[Out++] = (Compatible[Index] == '/') ? L'-' : (WCHAR)Compatible[Index];
    }
    for (Index = ExtensionStart; Index < GenericLength; Index++)
    {
        Path[Out++] = GenericPath[Index];
    }
    Path[Out] = UNICODE_NULL;

    ASSERT(Out == GenericLength + 1 + BoardLength);
    ASSERT(Out < PathChars);
    return STATUS_SUCCESS;
}

NTSTATUS
CywReadBoardFile(
    _In_z_ PCWSTR GenericPath,
    _In_reads_bytes_opt_(CompatibleLength) const CHAR *Compatible,
    _In_ ULONG CompatibleLength,
    _In_ PCYW_READ_FILE ReadFile,
    _Outptr_ PUCHAR *Buffer,
    _Out_ PULONG Size,
    _Out_ PBOOLEAN BoardFile)
{
    WCHAR Path[CYW_FW_PATH_CHARS];
    NTSTATUS Status;

    if (GenericPath == NULL || ReadFile == NULL || Buffer == NULL ||
        Size == NULL || BoardFile == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    *Buffer = NULL;
    *Size = 0;
    *BoardFile = FALSE;

    Status = CywBuildBoardFilePath(GenericPath, Compatible, CompatibleLength,
                                   Path, RTL_NUMBER_OF(Path));
    if (NT_SUCCESS(Status))
    {
        Status = ReadFile(Path, Buffer, Size);
        if (NT_SUCCESS(Status))
        {
            ASSERT(*Buffer != NULL);
            *BoardFile = TRUE;
            return Status;
        }
        ASSERT(*Buffer == NULL);
    }

    Status = ReadFile(GenericPath, Buffer, Size);
    ASSERT(!NT_SUCCESS(Status) || *Buffer != NULL);
    return Status;
}

ULONG
CywArmCr4BankCount(
    _In_ ULONG Capability)
{
    return (Capability & ARMCR4_CAP_TCBANB_MASK) +
           ((Capability & ARMCR4_CAP_TCBBNB_MASK) >> ARMCR4_CAP_TCBBNB_SHIFT);
}

ULONG
CywArmCr4BankBytes(
    _In_ ULONG BankInfo)
{
    ULONG Unit = ARMCR4_BANK_SIZE_UNIT;

    if (BankInfo & ARMCR4_BANK_1K_UNITS)
    {
        Unit /= 8;
    }
    return ((BankInfo & ARMCR4_BANK_SIZE_MASK) + 1) * Unit;
}

BOOLEAN
CywJoinSetsSupWpa(
    _In_ BOOLEAN FirmwareSupplicant,
    _In_ BOOLEAN FirmwareSupplicantSupported)
{
    return FirmwareSupplicant || FirmwareSupplicantSupported;
}
