/*
 * PROJECT:     LiberNT Cabinet API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     XPRESS codecs behind the Compression API
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _CABINET_COMPRESSION_H
#define _CABINET_COMPRESSION_H

#include <stdarg.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>

typedef struct _XPRESS_COMPRESSOR XPRESS_COMPRESSOR;
typedef struct _XPRESS_HUFF_DECODER XPRESS_HUFF_DECODER;

SIZE_T XpressCompressorSize(BOOL Huffman);
SIZE_T XpressHuffDecoderSize(VOID);

/* The compressors return 0 when the result does not fit in OutSize bytes */
SIZE_T XpressCompress(XPRESS_COMPRESSOR *Compressor, DWORD Level, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize);
SIZE_T XpressHuffCompress(XPRESS_COMPRESSOR *Compressor, DWORD Level, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize);

BOOL XpressDecompress(const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize, SIZE_T *Written);
BOOL XpressHuffDecompress(XPRESS_HUFF_DECODER *Decoder, const BYTE *In, SIZE_T InSize, BYTE *Out, SIZE_T OutSize);

#endif /* _CABINET_COMPRESSION_H */
