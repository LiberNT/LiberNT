/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Broadcom H4 Bluetooth controller table host regression test
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "bcmchip.h"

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

#define FW_DIR L"\\SystemRoot\\System32\\drivers\\broadcom\\"

static void
CheckChip(USHORT Subversion, const wchar_t *Name, const wchar_t *PatchPath, const wchar_t *HardwareId,
          const wchar_t *Description, const UCHAR *DefaultAddress)
{
    const BCMH4_CHIP *Chip = BcmH4FindChip(Subversion);

    CHECK(Chip != NULL);
    if (Chip == NULL)
    {
        printf("  LMP subversion 0x%04x (%ls) not found\n", Subversion, Name);
        return;
    }
    CHECK(Chip->LmpSubversion == Subversion);
    CHECK_WSTR(Chip->PatchPath, PatchPath);
    CHECK_WSTR(Chip->HardwareId, HardwareId);
    CHECK_WSTR(Chip->Description, Description);
    CHECK(memcmp(Chip->DefaultAddress, DefaultAddress, BCMH4_BD_ADDR_LENGTH) == 0);
}

static void
TestKnownChips(void)
{
    static const UCHAR Bcm43430A1[BCMH4_BD_ADDR_LENGTH] = { 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA };
    static const UCHAR Bcm4345C0[BCMH4_BD_ADDR_LENGTH] = { 0xAC, 0x1F, 0x00, 0xC0, 0x45, 0x43 };
    static const UCHAR Bcm4345C5[BCMH4_BD_ADDR_LENGTH] = { 0xAC, 0x1F, 0x00, 0xC5, 0x45, 0x43 };

    CheckChip(0x2209, L"BCM43430A1", FW_DIR L"BCM43430A1.hcd", L"BCMH4BT\\BCM43430A1",
              L"Broadcom BCM43430A1 Bluetooth Radio", Bcm43430A1);
    CheckChip(0x6119, L"BCM4345C0", FW_DIR L"BCM4345C0.hcd", L"BCMH4BT\\BCM4345C0",
              L"Broadcom BCM4345C0 Bluetooth Radio", Bcm4345C0);
    CheckChip(0x6606, L"BCM4345C5", FW_DIR L"BCM4345C5.hcd", L"BCMH4BT\\BCM4345C5",
              L"Broadcom BCM4345C5 Bluetooth Radio", Bcm4345C5);
}

static void
TestUnknownChips(void)
{
    static const USHORT Unknown[] = { 0x0000, 0x2208, 0x220A, 0x6118, 0x611A, 0x6605, 0x6607, 0x6106, 0x4106, 0xFFFF };
    size_t Index;

    for (Index = 0; Index < sizeof(Unknown) / sizeof(Unknown[0]); Index++)
    {
        CHECK(BcmH4FindChip(Unknown[Index]) == NULL);
    }
}

int
main(void)
{
    TestKnownChips();
    TestUnknownChips();

    printf("bcmh4bt controller table: %u checks, %u failures\n", Checks, Failures);
    return Failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
