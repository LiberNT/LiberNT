/*
 * PROJECT:         LiberNT SMB client engine
 * FILE:            base/services/smbc/mappings.h
 * PURPOSE:         The drive-letter mappings of the engine (mappings.c): what service.c calls.
 */

#ifndef _SMBC_MAPPINGS_H_
#define _SMBC_MAPPINGS_H_

#include "smbc.h"

/* the ECHO hook of the reader loop: TRUE when the payload was a MAP/UNMAP/GET/LIST command
 * and its reply was completed; FALSE leaves the payload to the plain echo */
BOOL SmbcMappingsControl(PSMB2_UPCALL_HEADER Upcall, PUCHAR Data);

/* service start: the symlink of every letter record is defined again */
VOID SmbcMappingsRestore(VOID);

/* service stop: the symlinks go, the records stay paused for the next start */
VOID SmbcMappingsSuspend(VOID);

#endif /* _SMBC_MAPPINGS_H_ */
