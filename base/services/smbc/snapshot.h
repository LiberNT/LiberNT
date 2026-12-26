/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths that lead to a previous version of a file
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#ifndef _SMBC_SNAPSHOT_H_
#define _SMBC_SNAPSHOT_H_

BOOL SmbcSnapshotSplit(PCSTR Path, PSTR *Plain, PULONGLONG Time);

#endif /* !_SMBC_SNAPSHOT_H_ */
