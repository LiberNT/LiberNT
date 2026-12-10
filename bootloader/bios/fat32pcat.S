/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FAT32 volume boot record that loads \BOOTPCAT, run by \bootmgr when a standard boot record started it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define VBR_FILE_NAME BIOS_PCAT_IMAGE_NAME
#include "fat32.S"
