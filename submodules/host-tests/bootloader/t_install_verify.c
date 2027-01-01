/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The boot loader accepts a sound update image whatever transfer sizes the firmware gets right
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/winload/install.c"
#include "bootloader/lib/sha256.c"
#include <hostcheck.h>

#define IMAGE_SIZE (3 * OSL_INSTALL_CHUNK + 2048)

static UCHAR Disk[IMAGE_SIZE], Buffer[OSL_INSTALL_CHUNK];
static ULONG Limit;
static BOOLEAN Refuse;

/* Transfers above Limit return wrong data, or fail when Refuse is set */
NTSTATUS NtfsBlReadFileAt(PVOID File, ULONGLONG Offset, PVOID Output, ULONG Length, PULONG Read)
{
    HOST_CHECK(File == Disk && Output == Buffer);
    HOST_CHECK(Offset <= IMAGE_SIZE && Length <= IMAGE_SIZE - Offset && Length <= sizeof(Buffer));
    if (Length > Limit && Refuse)
        return STATUS_IO_DEVICE_ERROR;
    memcpy(Output, Disk + Offset, Length);
    if (Length > Limit)
        ((PUCHAR)Output)[Limit] ^= 0x40;
    *Read = Length;
    return STATUS_SUCCESS;
}

VOID FwPrint(PCWSTR Format, ...) { }

static VOID Check(PCSTR Name, ULONG Works, BOOLEAN Fails, BOOLEAN Damaged, BOOLEAN Expected, ULONG Passes)
{
    static OSL_INSTALL Install;
    BL_SHA256 Context;
    ULONG i;

    for (i = 0; i < IMAGE_SIZE; i++)
        Disk[i] = (UCHAR)(i * 31 + (i >> 11));
    memset(&Install, 0, sizeof(Install));
    Install.Image = Disk;
    Install.ImageSize = IMAGE_SIZE;
    Install.Buffer = Buffer;
    BlSha256Init(&Context);
    BlSha256Update(&Context, Disk, IMAGE_SIZE);
    BlSha256Final(&Context, Install.Hash);
    if (Damaged)
        Disk[IMAGE_SIZE / 2] ^= 1;

    Limit = Works;
    Refuse = Fails;
    HOST_CHECK_MSG(OslVerifyImage(&Install) == Expected, "%s", Name);
    HOST_CHECK_MSG(Install.Passes == Passes, "%s: %u passes", Name, Install.Passes);
}

int main(void)
{
    Check("sound image", OSL_INSTALL_CHUNK, FALSE, FALSE, TRUE, 1);
    Check("wrong data above 64 KB", 0x10000, FALSE, FALSE, TRUE, 2);
    Check("failed reads above 64 KB", 0x10000, TRUE, FALSE, TRUE, 2);
    Check("damaged image", OSL_INSTALL_CHUNK, FALSE, TRUE, FALSE, 2);
    Check("damaged image, wrong data above 64 KB", 0x10000, FALSE, TRUE, FALSE, 2);
    return HOST_CHECK_DONE();
}
