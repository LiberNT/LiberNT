/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connections of every logon to shares
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_MAPPINGS_H_
#define _SMBC_MAPPINGS_H_

#include "smbc.h"

BOOL SmbcMappingsControl(PSMB2_UPCALL_HEADER Upcall, PUCHAR Data);
BOOL SmbcMappingsIsSlow(const UCHAR *Data, ULONG Length);
BOOL SmbcMappingsUseServer(PCWSTR Server, const LUID *LogonId);
VOID SmbcMappingsTend(VOID);
VOID SmbcMappingsRestore(VOID);

#endif /* !_SMBC_MAPPINGS_H_ */
