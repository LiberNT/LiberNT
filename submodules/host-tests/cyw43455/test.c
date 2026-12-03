/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CYW43xx SDIO firmware and board NVRAM selection host regression test
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "fwselect.h"

static unsigned Checks, Failures;

#define CHECK(Expression)                                                                   \
    do                                                                                      \
    {                                                                                       \
        ++Checks;                                                                           \
        if (!(Expression))                                                                  \
        {                                                                                   \
            ++Failures;                                                                     \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #Expression);                         \
        }                                                                                   \
    } while (0)

#define CHECK_EQ(Got, Want)                                                                 \
    do                                                                                      \
    {                                                                                       \
        unsigned long long G_ = (unsigned long long)(Got), W_ = (unsigned long long)(Want); \
        ++Checks;                                                                           \
        if (G_ != W_)                                                                       \
        {                                                                                   \
            ++Failures;                                                                     \
            printf("%s:%d: %s = %#llx, want %#llx\n", __FILE__, __LINE__, #Got, G_, W_);    \
        }                                                                                   \
    } while (0)

#define CHECK_WSTR(Got, Want)                                                               \
    do                                                                                      \
    {                                                                                       \
        const wchar_t *G_ = (Got), *W_ = (Want);                                            \
        ++Checks;                                                                           \
        if (G_ == NULL || wcscmp(G_, W_) != 0)                                              \
        {                                                                                   \
            ++Failures;                                                                     \
            printf("%s:%d: %s = '%ls', want '%ls'\n", __FILE__, __LINE__, #Got,             \
                   G_ != NULL ? G_ : L"(null)", W_);                                        \
        }                                                                                   \
    } while (0)

#define BRCM_DIR L"\\SystemRoot\\system32\\drivers\\brcm\\"

static void
TestChipSelection(void)
{
    PCCYW_SDIO_CHIP Chip;
    ULONG Rev;

    Chip = CywFindSdioChip(43430, 1);
    CHECK(Chip != NULL);
    if (Chip != NULL)
    {
        CHECK_EQ(Chip->CpuCoreType, CywCpuCoreArmCm3);
        CHECK_EQ(Chip->RamBase, 0);
        CHECK_EQ(Chip->RamSize, 0);
        CHECK_WSTR(Chip->FirmwarePath, BRCM_DIR L"brcmfmac43430-sdio.bin");
        CHECK_WSTR(Chip->ClmPath, BRCM_DIR L"brcmfmac43430-sdio.clm_blob");
        CHECK_WSTR(Chip->NvramPath, BRCM_DIR L"brcmfmac43430-sdio.txt");
        CHECK_EQ(Chip->F2Watermark, 0x08);
        CHECK_EQ(Chip->UseExtendedWatermark, FALSE);
    }
    CHECK(CywFindSdioChip(43430, 0) == NULL);
    CHECK(CywFindSdioChip(43430, 2) == NULL);

    Chip = CywFindSdioChip(0x4345, 9);
    CHECK(Chip != NULL);
    if (Chip != NULL)
    {
        CHECK_EQ(Chip->CpuCoreType, CywCpuCoreArmCr4);
        CHECK_EQ(Chip->RamBase, 0x198000);
        CHECK_EQ(Chip->RamSize, 0);
        CHECK_WSTR(Chip->FirmwarePath, BRCM_DIR L"brcmfmac43456-sdio.bin");
        CHECK_WSTR(Chip->ClmPath, BRCM_DIR L"brcmfmac43456-sdio.clm_blob");
        CHECK_WSTR(Chip->NvramPath, BRCM_DIR L"brcmfmac43456-sdio.txt");
        CHECK_EQ(Chip->F2Watermark, 0x60);
        CHECK_EQ(Chip->UseExtendedWatermark, TRUE);
    }

    for (Rev = 0; Rev < 16; Rev++)
    {
        if (Rev == 9)
        {
            continue;
        }
        Chip = CywFindSdioChip(0x4345, Rev);
        CHECK(Chip != NULL);
        if (Chip == NULL)
        {
            printf("  4345 revision %u\n", Rev);
            continue;
        }
        CHECK_EQ(Chip->CpuCoreType, CywCpuCoreArmCr4);
        CHECK_EQ(Chip->RamBase, 0x198000);
        CHECK_EQ(Chip->RamSize, 0xC8000);
        CHECK_WSTR(Chip->FirmwarePath, BRCM_DIR L"brcmfmac43455-sdio.bin");
        CHECK_WSTR(Chip->ClmPath, BRCM_DIR L"brcmfmac43455-sdio.clm_blob");
        CHECK_WSTR(Chip->NvramPath, BRCM_DIR L"brcmfmac43455-sdio.txt");
        CHECK_EQ(Chip->F2Watermark, 0x60);
        CHECK_EQ(Chip->UseExtendedWatermark, TRUE);
    }

    CHECK(CywFindSdioChip(0x4345, 32) == NULL);
    CHECK(CywFindSdioChip(0x4345, 0xFFFFFFFF) == NULL);
    CHECK(CywFindSdioChip(0x4339, 2) == NULL);
    CHECK(CywFindSdioChip(0x4356, 2) == NULL);
    CHECK(CywFindSdioChip(0, 0) == NULL);
}

static void
TestBoardPath(void)
{
    static const CHAR Pi4[] = "raspberrypi,4-model-b\0brcm,bcm2711";
    static const CHAR Rv2[] = "spacemit,k1x\0riscv";
    static const CHAR Slash[] = "vendor/board";
    static const CHAR NoNul[] = { 'a', 'b', 'c' };
    WCHAR Path[CYW_FW_PATH_CHARS];
    WCHAR Small[64];
    NTSTATUS Status;
    ULONG Needed;
    CHAR Bad[8];
    static const CHAR BadCharacters[] = { ':', '\\', '*', '?', '"', '<', '>', '|', 0x01, 0x1F, 0x7F, (CHAR)0x80, (CHAR)0xE9 };
    ULONG Index;

    Status = CywBuildBoardFilePath(BRCM_DIR L"brcmfmac43455-sdio.txt", Pi4, sizeof(Pi4), Path, RTL_NUMBER_OF(Path));
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_WSTR(Path, BRCM_DIR L"brcmfmac43455-sdio.raspberrypi,4-model-b.txt");

    Status = CywBuildBoardFilePath(BRCM_DIR L"brcmfmac43456-sdio.txt", Rv2, sizeof(Rv2), Path, RTL_NUMBER_OF(Path));
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_WSTR(Path, BRCM_DIR L"brcmfmac43456-sdio.spacemit,k1x.txt");

    Status = CywBuildBoardFilePath(BRCM_DIR L"brcmfmac43456-sdio.txt", Slash, sizeof(Slash), Path, RTL_NUMBER_OF(Path));
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_WSTR(Path, BRCM_DIR L"brcmfmac43456-sdio.vendor-board.txt");

    Status = CywBuildBoardFilePath(L"\\a.dir\\nvram", Rv2, sizeof(Rv2), Path, RTL_NUMBER_OF(Path));
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_WSTR(Path, L"\\a.dir\\nvram.spacemit,k1x");

    for (Index = 0; Index < RTL_NUMBER_OF(BadCharacters); Index++)
    {
        memcpy(Bad, "ab", 2);
        Bad[2] = BadCharacters[Index];
        memcpy(Bad + 3, "cd", 3);
        Path[0] = L'X';
        Status = CywBuildBoardFilePath(BRCM_DIR L"brcmfmac43456-sdio.txt", Bad, 6, Path, RTL_NUMBER_OF(Path));
        CHECK_EQ(Status, STATUS_OBJECT_NAME_INVALID);
        CHECK_EQ(Path[0], 0);
    }

    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", NoNul, sizeof(NoNul), Path, RTL_NUMBER_OF(Path)),
             STATUS_INVALID_PARAMETER);
    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", "\0riscv", 7, Path, RTL_NUMBER_OF(Path)),
             STATUS_NOT_FOUND);
    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", NULL, 0, Path, RTL_NUMBER_OF(Path)),
             STATUS_NOT_FOUND);
    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", Rv2, 0, Path, RTL_NUMBER_OF(Path)),
             STATUS_NOT_FOUND);
    CHECK_EQ(CywBuildBoardFilePath(NULL, Rv2, sizeof(Rv2), Path, RTL_NUMBER_OF(Path)),
             STATUS_INVALID_PARAMETER);
    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", Rv2, sizeof(Rv2), NULL, 10),
             STATUS_INVALID_PARAMETER);
    CHECK_EQ(CywBuildBoardFilePath(BRCM_DIR L"x.txt", Rv2, sizeof(Rv2), Path, 0),
             STATUS_INVALID_PARAMETER);

    Needed = (ULONG)wcslen(L"\\d\\nvram.spacemit,k1x.txt") + 1;
    CHECK(Needed <= RTL_NUMBER_OF(Small));
    Status = CywBuildBoardFilePath(L"\\d\\nvram.txt", Rv2, sizeof(Rv2), Small, Needed);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_WSTR(Small, L"\\d\\nvram.spacemit,k1x.txt");
    Status = CywBuildBoardFilePath(L"\\d\\nvram.txt", Rv2, sizeof(Rv2), Small, Needed - 1);
    CHECK_EQ(Status, STATUS_BUFFER_TOO_SMALL);
    CHECK_EQ(Small[0], 0);
    Status = CywBuildBoardFilePath(L"\\d\\nvram.txt", Rv2, sizeof(Rv2), Small, 3);
    CHECK_EQ(Status, STATUS_BUFFER_TOO_SMALL);
}

#define FAKE_FILES 4
#define FAKE_CALLS 4

static struct
{
    const wchar_t *Exists[FAKE_FILES];
    NTSTATUS Error[FAKE_FILES];
    ULONG Calls;
    wchar_t Requested[FAKE_CALLS][CYW_FW_PATH_CHARS];
} Fake;

static UCHAR FakeData[4] = { 'n', 'v', '=', '1' };

static void
FakeReset(void)
{
    memset(&Fake, 0, sizeof(Fake));
}

static NTSTATUS
FakeReadFile(
    _In_ PCWSTR Path,
    _Outptr_ PUCHAR *Buffer,
    _Out_ PULONG Size)
{
    ULONG Index;

    *Buffer = NULL;
    *Size = 0;
    if (Fake.Calls < FAKE_CALLS)
    {
        wcsncpy(Fake.Requested[Fake.Calls], Path, CYW_FW_PATH_CHARS - 1);
    }
    Fake.Calls++;
    for (Index = 0; Index < FAKE_FILES; Index++)
    {
        if (Fake.Exists[Index] != NULL && wcscmp(Fake.Exists[Index], Path) == 0)
        {
            if (Fake.Error[Index] != STATUS_SUCCESS)
            {
                return Fake.Error[Index];
            }
            *Buffer = FakeData;
            *Size = sizeof(FakeData);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static void
TestBoardFallback(void)
{
    static const CHAR Rv2[] = "spacemit,k1x\0riscv";
    static const CHAR Bad[] = "spacemit:k1x";
    static const wchar_t Generic[] = BRCM_DIR L"brcmfmac43456-sdio.txt";
    static const wchar_t Board[] = BRCM_DIR L"brcmfmac43456-sdio.spacemit,k1x.txt";
    PUCHAR Buffer;
    ULONG Size;
    BOOLEAN BoardFile;
    NTSTATUS Status;

    FakeReset();
    Fake.Exists[0] = Board;
    Fake.Exists[1] = Generic;
    BoardFile = FALSE;
    Status = CywReadBoardFile(Generic, Rv2, sizeof(Rv2), FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_EQ(BoardFile, TRUE);
    CHECK(Buffer == FakeData);
    CHECK_EQ(Size, sizeof(FakeData));
    CHECK_EQ(Fake.Calls, 1);
    CHECK_WSTR(Fake.Requested[0], Board);

    FakeReset();
    Fake.Exists[0] = Generic;
    BoardFile = TRUE;
    Status = CywReadBoardFile(Generic, Rv2, sizeof(Rv2), FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_EQ(BoardFile, FALSE);
    CHECK(Buffer == FakeData);
    CHECK_EQ(Fake.Calls, 2);
    CHECK_WSTR(Fake.Requested[0], Board);
    CHECK_WSTR(Fake.Requested[1], Generic);

    FakeReset();
    Fake.Exists[0] = Board;
    Fake.Error[0] = STATUS_DEVICE_DATA_ERROR;
    Fake.Exists[1] = Generic;
    Status = CywReadBoardFile(Generic, Rv2, sizeof(Rv2), FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_EQ(BoardFile, FALSE);
    CHECK_EQ(Fake.Calls, 2);
    CHECK_WSTR(Fake.Requested[1], Generic);

    FakeReset();
    Fake.Exists[0] = Board;
    Fake.Exists[1] = Generic;
    Status = CywReadBoardFile(Generic, NULL, 0, FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_EQ(BoardFile, FALSE);
    CHECK_EQ(Fake.Calls, 1);
    CHECK_WSTR(Fake.Requested[0], Generic);

    FakeReset();
    Fake.Exists[0] = Generic;
    Status = CywReadBoardFile(Generic, Bad, sizeof(Bad), FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_SUCCESS);
    CHECK_EQ(BoardFile, FALSE);
    CHECK_EQ(Fake.Calls, 1);
    CHECK_WSTR(Fake.Requested[0], Generic);

    FakeReset();
    Buffer = FakeData;
    Size = 1;
    BoardFile = TRUE;
    Status = CywReadBoardFile(Generic, Rv2, sizeof(Rv2), FakeReadFile, &Buffer, &Size, &BoardFile);
    CHECK_EQ(Status, STATUS_OBJECT_NAME_NOT_FOUND);
    CHECK(Buffer == NULL);
    CHECK_EQ(Size, 0);
    CHECK_EQ(BoardFile, FALSE);
    CHECK_EQ(Fake.Calls, 2);

    FakeReset();
    CHECK_EQ(CywReadBoardFile(Generic, Rv2, sizeof(Rv2), NULL, &Buffer, &Size, &BoardFile),
             STATUS_INVALID_PARAMETER);
    CHECK_EQ(Fake.Calls, 0);
}

static void
TestArmCr4Banks(void)
{
    CHECK_EQ(CywArmCr4BankCount(0x00000000), 0);
    CHECK_EQ(CywArmCr4BankCount(0x00000035), 8);
    CHECK_EQ(CywArmCr4BankCount(0xFFFFFF21), 3);
    CHECK_EQ(CywArmCr4BankCount(0x000000FF), 30);

    CHECK_EQ(CywArmCr4BankBytes(0x00000000), 0x2000);
    CHECK_EQ(CywArmCr4BankBytes(0x0000000F), 0x20000);
    CHECK_EQ(CywArmCr4BankBytes(0x0000007F), 0x100000);
    CHECK_EQ(CywArmCr4BankBytes(0x0000020F), 0x4000);
    CHECK_EQ(CywArmCr4BankBytes(0x00000200), 0x400);
    CHECK_EQ(CywArmCr4BankBytes(0xFFFFFD03), 0x8000);
    CHECK_EQ(CywArmCr4BankBytes(0xFFFFFFFF), 0x20000);
}

static void
TestJoinSupWpa(void)
{
    CHECK_EQ(CywJoinSetsSupWpa(FALSE, FALSE), FALSE);
    CHECK_EQ(CywJoinSetsSupWpa(FALSE, TRUE), TRUE);
    CHECK_EQ(CywJoinSetsSupWpa(TRUE, FALSE), TRUE);
    CHECK_EQ(CywJoinSetsSupWpa(TRUE, TRUE), TRUE);
}

int
main(void)
{
    TestChipSelection();
    TestBoardPath();
    TestBoardFallback();
    TestArmCr4Banks();
    TestJoinSupWpa();

    printf("cyw43455 firmware selection: %u checks, %u failures\n", Checks, Failures);
    return Failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
