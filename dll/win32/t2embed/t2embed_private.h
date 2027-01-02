/*
 * PROJECT:     LiberNT Embedded font library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Private declarations
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <stdarg.h>

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <t2embapi.h>

#define MAX_FONT_SIZE 0x10000000

#define SFNT_TAG(a, b, c, d) (((ULONG)(a) << 24) | ((ULONG)(b) << 16) | ((ULONG)(c) << 8) | (ULONG)(d))

#define TAG_HEAD SFNT_TAG('h', 'e', 'a', 'd')
#define TAG_NAME SFNT_TAG('n', 'a', 'm', 'e')
#define TAG_OS2  SFNT_TAG('O', 'S', '/', '2')
#define TAG_TTC  SFNT_TAG('t', 't', 'c', 'f')

#define NAME_ID_FAMILY  1
#define NAME_ID_FULL    4
#define NAME_ID_VERSION 5

static inline USHORT GetBe16(const BYTE *Data)
{
    return (USHORT)((Data[0] << 8) | Data[1]);
}

static inline ULONG GetBe32(const BYTE *Data)
{
    return ((ULONG)GetBe16(Data) << 16) | GetBe16(Data + 2);
}

ULONG GetEmbeddingPrivileges(USHORT Type);
BYTE *GetFontTable(HDC Dc, ULONG Tag, ULONG *Size);

BOOL SfntCheckDirectory(const BYTE *Font, ULONG FontSize);
BOOL SfntCheckTables(const BYTE *Font, ULONG FontSize);
const BYTE *SfntFindTable(const BYTE *Font, ULONG FontSize, ULONG Tag, ULONG MinimumSize, ULONG *TableSize);
BOOL SfntIsCollection(const BYTE *Font, ULONG FontSize);
BOOL SfntFindFace(const BYTE *Font, ULONG FontSize, const BYTE *Head, ULONG HeadSize, const BYTE *Name, ULONG NameSize, ULONG *Index);
LONG SfntExtractFace(const BYTE *Font, ULONG FontSize, ULONG Index, BYTE **Face, ULONG *FaceSize);
const BYTE *SfntFindWinName(const BYTE *Font, ULONG FontSize, USHORT NameId, USHORT *Length);
const BYTE *SfntFindMacName(const BYTE *Font, ULONG FontSize, USHORT NameId, USHORT *Length);
BOOL SfntHasFaceName(const BYTE *Font, ULONG FontSize, LPCWSTR FaceName);
LONG SfntRename(BYTE **Font, ULONG *FontSize, LPCWSTR WinName, LPCSTR MacName);
