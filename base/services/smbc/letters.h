/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive letters in the DOS devices of one logon session
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <windef.h>
#include <winbase.h>

typedef VOID (*PSMBC_LETTER_FOUND)(const LUID *LogonId, PCWSTR Local, PCWSTR Target);

DWORD SmbcLetterDefine(const LUID *LogonId, PCWSTR Local, PCWSTR Target);
/* removes the letter only while it has this target */
DWORD SmbcLetterRemove(const LUID *LogonId, PCWSTR Local, PCWSTR Target);
/* whatever the letter is to this logon: its own device or one that everybody has */
BOOL SmbcLetterIsUsed(const LUID *LogonId, PCWSTR Local);
/* the letters of every logon, without those that everybody has */
VOID SmbcLettersEnumerate(PSMBC_LETTER_FOUND Found);
