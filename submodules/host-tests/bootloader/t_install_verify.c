/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The boot loader accepts a sound update image whatever transfer sizes the firmware gets right
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <bl.h>
#include <sha256.h>

#define _Inout_
#define _In_range_(Low, High)
#define OSL_INSTALL_CHUNK  0x100000
#define OSL_INSTALL_REREAD 0x8000
#define FwPrint(...) ((void)0)
#define IMAGE_SIZE (3 * OSL_INSTALL_CHUNK + 2048)

typedef struct _OSL_INSTALL
{
    ULONGLONG ImageSize, BadOffset;
    UCHAR Hash[BL_SHA256_SIZE], Digest[BL_SHA256_SIZE];
    ULONG Passes;
    PUCHAR Buffer;
} OSL_INSTALL, *POSL_INSTALL;

static UCHAR Disk[IMAGE_SIZE], Buffer[OSL_INSTALL_CHUNK];
static ULONG Limit;
static BOOLEAN Refuse;
static int Checks, Failures;

/* Transfers above Limit return wrong data, or fail when Refuse is set */
static BOOLEAN
OslReadImage(POSL_INSTALL Install, ULONGLONG Offset, PVOID Output, ULONG Length)
{
    assert(Offset <= Install->ImageSize && Length <= Install->ImageSize - Offset);
    if (Length > Limit && Refuse)
        return FALSE;
    memcpy(Output, Disk + Offset, Length);
    if (Length > Limit)
        ((PUCHAR)Output)[Limit] ^= 0x40;
    return TRUE;
}

#include "install_verify.h"

static void
Check(const char* Name, ULONG Works, BOOLEAN Fails, BOOLEAN Damaged, BOOLEAN Expected)
{
    OSL_INSTALL Install = { .ImageSize = IMAGE_SIZE, .Buffer = Buffer };
    BL_SHA256 Context;
    ULONG i;
    BOOLEAN Result;

    for (i = 0; i < IMAGE_SIZE; i++)
        Disk[i] = (UCHAR)(i * 31 + (i >> 11));
    BlSha256Init(&Context);
    BlSha256Update(&Context, Disk, IMAGE_SIZE);
    BlSha256Final(&Context, Install.Hash);
    if (Damaged)
        Disk[IMAGE_SIZE / 2] ^= 1;

    Limit = Works;
    Refuse = Fails;
    Result = OslVerifyImage(&Install);
    Checks++;
    if (Result != Expected)
    {
        printf("FAIL %s: %s\n", Name, Result ? "accepted" : "refused");
        Failures++;
    }
}

int main(void)
{
    Check("sound image", OSL_INSTALL_CHUNK, FALSE, FALSE, TRUE);
    Check("wrong data above 64 KB", 0x10000, FALSE, FALSE, TRUE);
    Check("failed reads above 64 KB", 0x10000, TRUE, FALSE, TRUE);
    Check("damaged image", OSL_INSTALL_CHUNK, FALSE, TRUE, FALSE);
    Check("damaged image, wrong data above 64 KB", 0x10000, FALSE, TRUE, FALSE);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
