/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Requests between the font engine and the user-mode font driver host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define W32K_UMFD_ESCAPE 0x55464457L
#define W32K_UMFD_VERSION 4
#define W32K_UMFD_NAME_CHARS 256
#define W32K_UMFD_PATH_CHARS 520
#define W32K_UMFD_MAX_DATA (16 * 1024 * 1024)
#define W32K_UMFD_MAX_FACES 64
#define W32K_UMFD_MAX_CHARS 16
#define W32K_UMFD_MAX_INDICES 4096

typedef enum _W32K_UMFD_CODE
{
    W32kUmfdIdle = 0,
    W32kUmfdRegister = 1,
    W32kUmfdAddFont,
    W32kUmfdEnumFamilyFallbacks,
    W32kUmfdLoadFont,
    W32kUmfdDestroyFont,
    W32kUmfdGetFontData,
    W32kUmfdGetAaFlags,
    W32kUmfdGetGlyphIndex,
    W32kUmfdGetDefaultGlyph,
    W32kUmfdGetGlyphOutline,
    W32kUmfdGetUnicodeRanges,
    W32kUmfdGetCharWidthInfo,
    W32kUmfdSetOutlineTextMetrics,
    W32kUmfdSetBitmapTextMetrics,
    W32kUmfdGetKerningPairs,
    W32kUmfdAddMemFont,
    W32kUmfdRemoveMemFont,
    W32kUmfdGetCharMetrics,
    W32kUmfdGetGlyphIndices,
    W32kUmfdCodeMax
} W32K_UMFD_CODE;

#define W32K_UMFD_FONT_CAN_USE_BITMAP 0x01UL
#define W32K_UMFD_FONT_FAKE_ITALIC 0x02UL
#define W32K_UMFD_FONT_FAKE_BOLD 0x04UL
#define W32K_UMFD_FONT_SCALABLE 0x08UL
#define W32K_UMFD_FONT_USE_LOGFONT_NAME 0x10UL

typedef struct _W32K_UMFD_FONT_STATE
{
    ULONG Id;
    ULONG MemoryId;
    ULONG Charset;
    ULONG Codepage;
    FONTSIGNATURE Fs;
    LOGFONTW Lf;
    FLOAT Matrix[4];
    ULONG FaceIndex;
    LONG ScaleY;
    LONG AveWidth;
    LONG Ppem;
    SHORT YMax;
    SHORT YMin;
    ULONG NtmFlags;
    ULONG NtmAvgWidth;
    ULONG AaFlags;
    ULONG TtcItemOffset;
    ULONG Bits;
    FILETIME WriteTime;
    OUTLINETEXTMETRICW Otm;
    WCHAR FamilyName[W32K_UMFD_NAME_CHARS];
    WCHAR StyleName[W32K_UMFD_NAME_CHARS];
    WCHAR FaceName[W32K_UMFD_NAME_CHARS];
    WCHAR FullName[W32K_UMFD_NAME_CHARS];
    WCHAR File[W32K_UMFD_PATH_CHARS];
} W32K_UMFD_FONT_STATE, *PW32K_UMFD_FONT_STATE;

typedef struct _W32K_UMFD_FACE
{
    WCHAR FamilyName[W32K_UMFD_NAME_CHARS];
    WCHAR SecondName[W32K_UMFD_NAME_CHARS];
    WCHAR StyleName[W32K_UMFD_NAME_CHARS];
    WCHAR FullName[W32K_UMFD_NAME_CHARS];
    ULONG Index;
    FONTSIGNATURE Fs;
    ULONG NtmFlags;
    ULONG Weight;
    ULONG Version;
    ULONG Flags;
    BOOLEAN HasBitmapSize;
    LONG BitmapSize[6];
} W32K_UMFD_FACE, *PW32K_UMFD_FACE;

typedef struct _W32K_UMFD_CHAR
{
    ULONG Code;
    ULONG Glyph;
    BOOLEAN Found;
    BOOLEAN HasMetrics;
    GLYPHMETRICS Metrics;
    ABC Abc;
} W32K_UMFD_CHAR, *PW32K_UMFD_CHAR;

typedef struct _W32K_UMFD_INDEX
{
    ULONG Code;
    ULONG Glyph;
    BOOLEAN Found;
} W32K_UMFD_INDEX, *PW32K_UMFD_INDEX;

typedef struct _W32K_UMFD_REQUEST
{
    ULONG Size;
    ULONG Code;
    ULONG Sequence;
    ULONG Flags;
    ULONG DataSize;
    ULONG Arg[6];
    MAT2 Transform;
    BOOLEAN HasFont;
    BOOLEAN HasBase;
    BOOLEAN HasTransform;
    W32K_UMFD_FONT_STATE Font;
    W32K_UMFD_FONT_STATE Base;
    WCHAR File[W32K_UMFD_PATH_CHARS];
} W32K_UMFD_REQUEST, *PW32K_UMFD_REQUEST;

typedef struct _W32K_UMFD_REPLY
{
    ULONG Size;
    ULONG Code;
    ULONG Sequence;
    ULONG Result;
    ULONG Arg[2];
    GLYPHMETRICS GlyphMetrics;
    ABC Abc;
    LONG CharWidthInfo[3];
    BOOLEAN HasFont;
    BOOLEAN HasBase;
    W32K_UMFD_FONT_STATE Font;
    W32K_UMFD_FONT_STATE Base;
    WCHAR Name[LF_FACESIZE];
    ULONG FaceCount;
    ULONG DataSize;
} W32K_UMFD_REPLY, *PW32K_UMFD_REPLY;

#define W32K_UMFD_REPLY_DATA(Reply) ((PUCHAR)(Reply) + sizeof(W32K_UMFD_REPLY))
#define W32K_UMFD_REQUEST_DATA(Request) ((PUCHAR)(Request) + sizeof(W32K_UMFD_REQUEST))
