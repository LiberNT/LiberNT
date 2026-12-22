/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NT status of what the SMB library reported
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_STATUS_H_
#define _SMBC_STATUS_H_

int SmbcStatusFromLibrary(int Status, unsigned int NtError);

#endif /* !_SMBC_STATUS_H_ */
