/*
 * PROJECT:     LiberNT Broadcom/Cypress CYW43xx Native 802.11 Miniport
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     SDIO chip revision to firmware, RAM and board NVRAM selection
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef _CYW43455_FWSELECT_H_
#define _CYW43455_FWSELECT_H_

#define BRCM_CC_4345_CHIP_ID            0x4345
#define BRCM_CC_43430_CHIP_ID           43430

#define CY_43455_F2_WATERMARK           0x60
#define CY_DEFAULT_F2_WATERMARK         0x08

#define CYW43455_RAMBASE                0x198000
#define CYW43455_RAMSIZE                0x0C8000

#define ARMCR4_REG_CAP                  0x04
#define ARMCR4_REG_BANKIDX              0x40
#define ARMCR4_REG_BANKINFO             0x44
#define ARMCR4_CAP_TCBANB_MASK          0x0000000F
#define ARMCR4_CAP_TCBBNB_MASK          0x000000F0
#define ARMCR4_CAP_TCBBNB_SHIFT         4
#define ARMCR4_BANK_SIZE_MASK           0x0000007F
#define ARMCR4_BANK_SIZE_UNIT           8192
#define ARMCR4_BANK_1K_UNITS            0x00000200

#define CYW_FW_DIR                      L"\\SystemRoot\\system32\\drivers\\brcm\\"
#define CYW_FW_43430_BIN                CYW_FW_DIR L"brcmfmac43430-sdio.bin"
#define CYW_FW_43430_CLM                CYW_FW_DIR L"brcmfmac43430-sdio.clm_blob"
#define CYW_FW_43430_NVRAM              CYW_FW_DIR L"brcmfmac43430-sdio.txt"
#define CYW_FW_43455_BIN                CYW_FW_DIR L"brcmfmac43455-sdio.bin"
#define CYW_FW_43455_CLM                CYW_FW_DIR L"brcmfmac43455-sdio.clm_blob"
#define CYW_FW_43455_NVRAM              CYW_FW_DIR L"brcmfmac43455-sdio.txt"
#define CYW_FW_43456_BIN                CYW_FW_DIR L"brcmfmac43456-sdio.bin"
#define CYW_FW_43456_CLM                CYW_FW_DIR L"brcmfmac43456-sdio.clm_blob"
#define CYW_FW_43456_NVRAM              CYW_FW_DIR L"brcmfmac43456-sdio.txt"

#define CYW_FW_PATH_CHARS               260

typedef enum _CYW_CPU_CORE_TYPE
{
    CywCpuCoreUnknown = 0,
    CywCpuCoreArmCm3,
    CywCpuCoreArmCr4,
    CywCpuCoreArmCa7
} CYW_CPU_CORE_TYPE;

typedef struct _CYW_SDIO_CHIP
{
    ULONG ChipId;
    ULONG RevisionMask;
    CYW_CPU_CORE_TYPE CpuCoreType;
    ULONG RamBase;
    ULONG RamSize;
    PCWSTR FirmwarePath;
    PCWSTR ClmPath;
    PCWSTR NvramPath;
    UCHAR F2Watermark;
    BOOLEAN UseExtendedWatermark;
} CYW_SDIO_CHIP;

typedef const CYW_SDIO_CHIP *PCCYW_SDIO_CHIP;

typedef NTSTATUS (*PCYW_READ_FILE)(_In_ PCWSTR Path, _Outptr_ PUCHAR *Buffer, _Out_ PULONG Size);

PCCYW_SDIO_CHIP
CywFindSdioChip(
    _In_ ULONG ChipId,
    _In_ ULONG ChipRev);

NTSTATUS
CywBuildBoardFilePath(
    _In_z_ PCWSTR GenericPath,
    _In_reads_bytes_opt_(CompatibleLength) const CHAR *Compatible,
    _In_ ULONG CompatibleLength,
    _Out_writes_z_(PathChars) PWSTR Path,
    _In_ ULONG PathChars);

NTSTATUS
CywReadBoardFile(
    _In_z_ PCWSTR GenericPath,
    _In_reads_bytes_opt_(CompatibleLength) const CHAR *Compatible,
    _In_ ULONG CompatibleLength,
    _In_ PCYW_READ_FILE ReadFile,
    _Outptr_ PUCHAR *Buffer,
    _Out_ PULONG Size,
    _Out_ PBOOLEAN BoardFile);

ULONG
CywArmCr4BankCount(
    _In_ ULONG Capability);

ULONG
CywArmCr4BankBytes(
    _In_ ULONG BankInfo);

BOOLEAN
CywJoinSetsSupWpa(
    _In_ BOOLEAN FirmwareSupplicant,
    _In_ BOOLEAN FirmwareSupplicantSupported);

#endif /* _CYW43455_FWSELECT_H_ */
