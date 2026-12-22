/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the engine's files of the write path share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_ENGINE_CORE_H_
#define _SMBC_ENGINE_CORE_H_

#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>

#include "smbc.h"
#include "wait.h"
#include "mrxsmb_write.h"
#include "pipeline.h"

NTSTATUS SmbcRecordUtf8(PSMB2_UPCALL_HEADER Upcall, const SMB2_REGION *Region, PSTR *Utf8);

/* engine_write.c: the WRITE upcall; the bytes the server took */
NTSTATUS SmbcEngineWrite(PSMB2_UPCALL_HEADER Upcall, const SMB2_WRITE_PARAMS *Params, PULONG Written);

#endif /* !_SMBC_ENGINE_CORE_H_ */
