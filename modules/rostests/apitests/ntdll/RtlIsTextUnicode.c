/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RtlIsTextUnicode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winnls.h>

typedef struct _ITU_CASE
{
    PCSTR Input;
    PCSTR Expected;
} ITU_CASE;

typedef struct _ITU_BUILT
{
    INT Length;
    INT Offset;
    INT Count;
    BYTE First;
    BYTE Second;
    PCSTR Expected;
} ITU_BUILT;

typedef struct _ITU_SWEEP
{
    PCSTR Name;
    PCSTR Pattern;
    INT PatternLength;
    INT Flag;
    INT Offset;
    INT Count;
    BYTE First;
    BYTE Second;
    BOOLEAN ByOffset;
    INT Length;
    PCSTR Expected;
} ITU_SWEEP;

static const INT Inputs[] =
{
    0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0040, 0x0080, 0x0100, 0x0200, 0x0400, 0x1000,
    0x0000, 0xFFFF, 0x000F, 0x00F0, 0x0F00, 0xF000, 0x0005, 0x0106,
};

static const ITU_CASE Cases[] =
{
    { "", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "00", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "7a", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "0000", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1101 1:1 0:0 0:100 1:1000 1:1 0:100" },
    { "0d00", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "7a00", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "007a", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 0:1030 0:0 0:30 0:0 1:1000 0:0 0:0" },
    { "7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "000000", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1301 1:1 0:0 0:300 1:1000 1:1 0:100" },
    { "7a7a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "7a0000", "0 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:203 1:3 0:0 0:200 0:0 1:1 1:2" },
    { "00007a", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1301 1:1 0:0 0:300 1:1000 1:1 0:100" },
    { "00000000", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1101 1:1 0:0 0:100 1:1000 1:1 0:100" },
    { "7a7a0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a000000", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:3 1:3 0:0 0:0 0:0 1:1 1:2" },
    { "00007a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1100 0:0 0:0 0:100 1:1000 0:0 0:100" },
    { "7a7a7a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a007a00", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:3 1:3 0:0 0:0 0:0 1:1 1:2" },
    { "7a7a7a7a0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a00000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1100 0:0 0:0 0:100 1:1000 0:0 0:100" },
    { "7a7a7a7a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "0000000000", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1301 1:1 0:0 0:300 1:1000 1:1 0:100" },
    { "7a007a007a00", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "7a007a007a007a", "0 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 1:1000 0:0 0:1203 1:3 0:0 0:200 1:1000 1:1 1:2" },
    { "7a007a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a7a7a007a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a7a007a7a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "007a7a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a7a7a7a7a007a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a007a007a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a7a7a007a007a7a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "41004200430044004500", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "4100420043004400450046", "0 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 1:1000 0:0 0:1203 1:3 0:0 0:200 1:1000 1:1 1:2" },
    { "41004200", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:3 1:3 0:0 0:0 0:0 1:1 1:2" },
    { "410042004300", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "00410042", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 0:1030 0:0 0:30 0:0 1:1000 0:0 0:0" },
    { "7a7a7a7a7a7a7a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a7a7a7a7a007a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "410042004300440045004600", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "4100420043004400450046004700", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "7a7a0a0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a7a7a0a0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a0a0d7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a0d0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a0a0a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a0d1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a1a0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a1a1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a7a1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a1a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a7a1a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 0:0 0:0 0:300 0:0 0:0 0:300 0:0 0:0 0:100" },
    { "7a7a7a1a0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a0a0d00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 0:0 0:0 0:300 0:0 0:0 0:300 0:0 0:0 0:100" },
    { "7a7a0a0d0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a7a0d0a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "7a7a7a0a0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "7a0d0a", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:202 1:2 0:0 0:200 0:0 0:0 1:2" },
    { "7a0a0d", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:202 1:2 0:0 0:200 0:0 0:0 1:2" },
    { "1a", "0 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5 0:5" },
    { "1a1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "0a0d", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a1a", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:102 1:2 0:0 0:100 0:0 0:0 0:102" },
    { "7a7a1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "7a7a7a7a1a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "1a7a7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a1a7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a7a0d0a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a7a0a0d7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a0d0a7a7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a7a7a7a0d0a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a0a0d7a7a7a7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "0d0a7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "0a0d7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "fffe", "1 0:0 0:0 0:0 1:8 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:8 1:8 0:0 0:0 0:0 0:0 0:0" },
    { "feff", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:80 0:100 0:0 0:0 0:0 0:0 0:180 0:0 0:80 0:100 0:0 0:0 0:100" },
    { "feff7a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:80 0:100 0:0 0:0 0:0 0:0 0:180 0:0 0:80 0:100 0:0 0:0 0:100" },
    { "fffe007a", "1 0:0 0:0 0:0 1:8 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1008 1:8 0:0 0:0 1:1000 0:0 0:0" },
    { "feff0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:80 0:100 0:0 0:0 0:0 0:0 0:180 0:0 0:80 0:100 0:0 0:0 0:100" },
    { "fffe0d000a00", "1 0:0 0:0 1:4 1:8 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:c 1:c 0:0 0:0 0:0 1:4 1:4" },
    { "feff000d000a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:40 0:80 0:100 0:0 0:0 1:1000 0:0 0:11c0 0:0 0:c0 0:100 1:1000 0:0 0:100" },
    { "fffe7a7a", "1 0:0 0:0 0:0 1:8 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:8 1:8 0:0 0:0 0:0 0:0 0:0" },
    { "feff7a7a", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:80 0:100 0:0 0:0 0:0 0:0 0:180 0:0 0:80 0:100 0:0 0:0 0:100" },
    { "0d000a00", "1 1:1 1:2 1:4 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:7 1:7 0:0 0:0 0:0 1:5 1:6" },
    { "000d000a", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:40 0:0 0:0 0:0 0:0 1:1000 0:0 0:1070 0:0 0:70 0:0 1:1000 0:0 0:0" },
    { "20002000", "1 1:1 1:2 1:4 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:7 1:7 0:0 0:0 0:0 1:5 1:6" },
    { "00200020", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:40 0:0 0:0 0:0 0:0 1:1000 0:0 0:1070 0:0 0:70 0:0 1:1000 0:0 0:0" },
    { "0030", "0 0:0 0:0 1:4 0:0 0:10 0:20 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 0:1034 1:4 0:30 0:0 1:1000 1:4 1:4" },
    { "0030003000", "0 0:0 0:0 1:4 0:0 0:10 0:20 0:0 0:0 0:0 0:200 0:0 1:1000 0:0 0:1234 1:4 0:30 0:200 1:1000 1:4 1:4" },
    { "09000900", "1 1:1 1:2 1:4 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:7 1:7 0:0 0:0 0:0 1:5 1:6" },
    { "00090009", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:40 0:0 0:0 0:0 0:0 1:1000 0:0 0:1070 0:0 0:70 0:0 1:1000 0:0 0:0" },
    { "7a7a000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1300 0:0 0:0 0:300 1:1000 0:0 0:100" },
    { "7a00000000", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1302 1:2 0:0 0:300 1:1000 0:0 0:102" },
    { "7a7a7a000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "000000000000", "0 1:1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1101 1:1 0:0 0:100 1:1000 1:1 0:100" },
    { "007a0000", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 0:1030 0:0 0:30 0:0 1:1000 0:0 0:0" },
    { "7a0000007a", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1302 1:2 0:0 0:300 1:1000 0:0 0:102" },
    { "00000000007a", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1130 0:0 0:30 0:100 1:1000 0:0 0:100" },
    { "0000007a", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1130 0:0 0:30 0:100 1:1000 0:0 0:100" },
    { "7a7a0000000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1300 0:0 0:0 0:300 1:1000 0:0 0:100" },
    { "7a7a00007a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1100 0:0 0:0 0:100 1:1000 0:0 0:100" },
    { "0000007a00", "0 0:0 0:0 0:0 0:0 0:10 0:20 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1330 0:0 0:30 0:300 1:1000 0:0 0:100" },
    { "00007a0000", "0 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1303 1:3 0:0 0:300 1:1000 1:1 0:102" },
    { "7a00007a", "1 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1000 0:0 0:0 0:0 1:1000 0:0 0:0" },
    { "7a000000000000", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1302 1:2 0:0 0:300 1:1000 0:0 0:102" },
    { "fffe0000", "1 0:0 0:0 0:0 1:8 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:8 1:8 0:0 0:0 0:0 0:0 0:0" },
    { "fffe00000000", "0 0:0 0:0 0:0 1:8 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1108 1:8 0:0 0:100 1:1000 0:0 0:100" },
    { "feff00000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:80 0:100 0:0 0:0 1:1000 0:0 0:1180 0:0 0:80 0:100 1:1000 0:0 0:100" },
    { "7a7a1a00", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { "7a7a1a0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { "0a0d0000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { "7a7a0a0d000000", "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1300 0:0 0:0 0:300 1:1000 0:0 0:100" },
    { "4100420043000000", "1 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 1:1000 0:0 1:1003 1:3 0:0 0:0 1:1000 1:1 1:2" },
    { "41004200430000", "0 1:1 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 1:1000 0:0 0:1203 1:3 0:0 0:200 1:1000 1:1 1:2" },
    { "410042004300000000", "0 0:0 1:2 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 1:1000 0:0 0:1302 1:2 0:0 0:300 1:1000 0:0 0:102" },
};

static const ITU_BUILT Built[] =
{
    { 600, 598, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 599, 1, 0x1a, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 512, 511, 1, 0x1a, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 514, 513, 1, 0x1a, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 509, 2, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 511, 2, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 513, 2, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 511, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 510, 2, 0x00, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 1:1000 0:0 0:1100 0:0 0:0 0:100 1:1000 0:0 0:100" },
    { 600, 512, 2, 0x00, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 598, 2, 0x00, 0x00, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 512, 510, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 514, 512, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 510, 508, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 509, 2, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 600, 598, 2, 0x7a, 0x1a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 80, 1, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 81, 1, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:200 0:0 0:0 0:0 0:200 0:0 0:0 0:200 0:0 0:0 0:0" },
    { 82, 1, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 79, 1, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:200 0:0 0:0 0:0 0:300 0:0 0:0 0:300 0:0 0:0 0:100" },
    { 80, 77, 3, 0x1a, 0x7a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 82, 79, 3, 0x1a, 0x7a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 78, 74, 3, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:0 0:0 0:100 0:0 0:0 0:100 0:0 0:0 0:100" },
    { 80, 76, 3, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 82, 78, 3, 0x0a, 0x0d, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 512, 509, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
    { 514, 511, 3, 0x0d, 0x0a, "0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0 0:0" },
};

static const ITU_SWEEP Sweeps[] =
{
    { "end1a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, -1, 1, 0x1A, 0, FALSE, 0, "2-4e/2" },
    { "end1a-text", "The quick brown fox, ", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, -1, 1, 0x1A, 0, FALSE, 0, "2-4e/2" },
    { "end0a0d-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, -2, 2, 0x0A, 0x0D, FALSE, 0, "2-4e/2" },
    { "end0000-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, -2, 2, 0x00, 0x00, FALSE, 0, "2" },
    { "end0d0a-odd-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, -3, 2, 0x0D, 0x0A, FALSE, 0, "3-4f 51-201/2" },
    { "at1-0d0a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 1, 2, 0x0D, 0x0A, FALSE, 0, "4-4f" },
    { "at1-0a0d-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 1, 2, 0x0A, 0x0D, FALSE, 0, "4-4f" },
    { "at1-0d0a-text", "The quick brown fox, ", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 1, 2, 0x0D, 0x0A, FALSE, 0, "4-4f" },
    { "at2-0a0d-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 2, 2, 0x0A, 0x0D, FALSE, 0, "4 5" },
    { "at0-0000-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x00, 0x00, FALSE, 0, "2-258" },
    { "null-last-byte-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, -1, 1, 0x00, 0, FALSE, 0, "" },
    { "null-second-last-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, -2, 1, 0x00, 0, FALSE, 0, "2-200/2" },
    { "null-third-last-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, -3, 1, 0x00, 0, FALSE, 0, "3-201" },
    { "null-at1-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, 1, 1, 0x00, 0, FALSE, 0, "4-258" },
    { "null-at0-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, 0, 1, 0x00, 0, FALSE, 0, "2-258" },
    { "statistics-text", "The quick brown fox, ", 0, IS_TEXT_UNICODE_STATISTICS, 0, 1, 0x20, 0, FALSE, 0, "" },
    { "statistics-utf16", "a\0b\0c\0 \0", 8, IS_TEXT_UNICODE_STATISTICS, 0, 1, 0x61, 0, FALSE, 0, "3-258" },
    { "ascii16-utf16", "a\0b\0c\0 \0", 8, IS_TEXT_UNICODE_ASCII16, 0, 1, 0x61, 0, FALSE, 0, "2-8" },
    { "controls-utf16", "a\0b\0c\0d\0", 8, IS_TEXT_UNICODE_CONTROLS, -2, 2, 0x0D, 0x00, FALSE, 0, "2" },
    { "off600-0d0a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x0D, 0x0A, TRUE, 600, "0-1fe/2" },
    { "off600-0a0d-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x0A, 0x0D, TRUE, 600, "" },
    { "off100-0d0a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x0D, 0x0A, TRUE, 100, "0-62/2" },
    { "off40-1a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 1, 0x1A, 0, TRUE, 40, "27" },
    { "off78-1a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 1, 0x1A, 0, TRUE, 78, "4d" },
    { "off40-0a0d-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x0A, 0x0D, TRUE, 40, "1-25/2 26" },
    { "off40-0000-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x00, 0x00, TRUE, 40, "0-24/2" },
    { "off41-0d0a-z", "z", 0, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0, 2, 0x0D, 0x0A, TRUE, 41, "0-26" },
    { "off600-null-z", "z", 0, IS_TEXT_UNICODE_NULL_BYTES, 0, 1, 0x00, 0, TRUE, 600, "0-1fe" },
};

static const struct
{
    PCSTR Name;
    PCSTR Expected;
} Scans[] =
{
    { "illegal-first", "0 a0d fffe ffff" },
    { "illegal-last", "a0d d0a 1a00-1aff fffe ffff" },
    { "illegal-alone", "0 a0d d0a 1a00-1aff fffe ffff" },
    { "illegal-straddle", "a0d d0a" },
    { "controls", "9 a d 20 3000" },
    { "reverse-controls", "900 a00 d00 2000" },
    { "signatures-first", "feff fffe" },
    { "signatures-second", "" },
    { "null-alone", "0-ff00/100" },
    { "null-first", "0-100 200-ff00/100" },
    { "null-last", "100-ff00/100" },
    { "too-small-2", "1-ff" },
    { "too-small-3", "" },
    { "trailing-nul-char", "0-a00/100 a0d b00-d00/100 d0a e00-1a00/100 1a01-1b00 1c00-ff00/100 fffe ffff" },
};

static const ULONG BankHash = 0x204f4187;
static const ULONG BankHash932 = 0x3237484b;

static INT
ParseHex(_In_ PCSTR Hex, _Out_writes_bytes_(Size) BYTE *Bytes, _In_ INT Size)
{
    INT Length = 0;
    unsigned int Value;

    while (Hex[0] && Hex[1] && Length < Size && sscanf(Hex, "%2x", &Value) == 1)
    {
        Bytes[Length++] = (BYTE)Value;
        Hex += 2;
    }
    return Length;
}

static VOID
Fill(_Out_writes_bytes_(Size) BYTE *Bytes, _In_ INT Size, _In_ PCSTR Pattern, _In_ INT PatternLength)
{
    INT Index, Length = PatternLength ? PatternLength : (INT)strlen(Pattern);

    for (Index = 0; Index < Size; ++Index)
        Bytes[Index] = (BYTE)Pattern[Index % Length];
}

static INT
OutFlags(_In_reads_bytes_(Length) const BYTE *Bytes, _In_ INT Length, _In_ INT Flags)
{
    RtlIsTextUnicode(Bytes, Length, &Flags);
    return Flags;
}

static BOOLEAN
HasFlag(_In_reads_bytes_(Length) const BYTE *Bytes, _In_ INT Length, _In_ INT Flag)
{
    return (OutFlags(Bytes, Length, Flag) & Flag) != 0;
}

static VOID
Describe(_In_reads_bytes_(Length) const BYTE *Bytes, _In_ INT Length, _Out_writes_z_(Size) PSTR Line, _In_ SIZE_T Size)
{
    ULONG Index;
    INT Flags, Used;
    BOOLEAN Verdict;

    Used = _snprintf(Line, Size, "%d", RtlIsTextUnicode(Bytes, Length, NULL));
    for (Index = 0; Index < ARRAYSIZE(Inputs) && Used < (INT)Size; ++Index)
    {
        Flags = Inputs[Index];
        Verdict = RtlIsTextUnicode(Bytes, Length, &Flags);
        Used += _snprintf(Line + Used, Size - Used, " %d:%x", Verdict, Flags);
    }
    Line[Size - 1] = ANSI_NULL;
}

/* Writes the members of a set as hex values and runs "first-last/step" */
static VOID
Compress(_In_reads_(Count) const BOOLEAN *Set, _In_ ULONG Count, _Out_writes_z_(Size) PSTR Line, _In_ SIZE_T Size)
{
    static ULONG Members[0x10000];
    ULONG Total = 0, Index, Last, Step;
    SIZE_T Used = 0;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Set[Index])
            Members[Total++] = Index;
    }

    Line[0] = ANSI_NULL;
    for (Index = 0; Index < Total && Used + 32 < Size; Index = Last + 1)
    {
        Last = Index;
        if (Index + 2 < Total && Members[Index + 1] - Members[Index] == Members[Index + 2] - Members[Index + 1])
        {
            Step = Members[Index + 1] - Members[Index];
            while (Last + 1 < Total && Members[Last + 1] - Members[Last] == Step)
                ++Last;
            Used += _snprintf(Line + Used, Size - Used, Step == 1 ? "%s%lx-%lx" : "%s%lx-%lx/%lx", Used ? " " : "",
                              Members[Index], Members[Last], Step);
        }
        else
        {
            Used += _snprintf(Line + Used, Size - Used, "%s%lx", Used ? " " : "", Members[Index]);
        }
    }
    Line[Size - 1] = ANSI_NULL;
}

static VOID
CheckLine(_In_ PCSTR Name, _In_ PCSTR Actual, _In_ PCSTR Expected)
{
    ok(!strcmp(Actual, Expected), "%s: got \"%s\", expected \"%s\"\n", Name, Actual, Expected);
}

static VOID
TestCases(VOID)
{
    BYTE Bytes[640];
    CHAR Line[512], Name[64];
    ULONG Index;
    INT Length;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        memset(Bytes, 0xCC, sizeof(Bytes));
        Length = ParseHex(Cases[Index].Input, Bytes, sizeof(Bytes));
        Describe(Bytes, Length, Line, sizeof(Line));
        _snprintf(Name, sizeof(Name), "case %s", Cases[Index].Input[0] ? Cases[Index].Input : "empty");
        Name[sizeof(Name) - 1] = ANSI_NULL;
        CheckLine(Name, Line, Cases[Index].Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(Built); ++Index)
    {
        const ITU_BUILT *Test = &Built[Index];

        memset(Bytes, 'z', sizeof(Bytes));
        Bytes[Test->Offset] = Test->First;
        if (Test->Count > 1)
            Bytes[Test->Offset + 1] = Test->Second;
        if (Test->Count > 2)
            Bytes[Test->Length - 1] = 0;
        Describe(Bytes, Test->Length, Line, sizeof(Line));
        _snprintf(Name, sizeof(Name), "built %d@%d=%02x%02x/%d", Test->Length, Test->Offset, Test->First, Test->Second,
                  Test->Count);
        Name[sizeof(Name) - 1] = ANSI_NULL;
        CheckLine(Name, Line, Test->Expected);
    }
}

static VOID
TestSweeps(VOID)
{
    static BOOLEAN Set[0x10000];
    BYTE Bytes[640];
    CHAR Line[2048];
    ULONG Index;
    INT Length, Position, Offset;

    for (Index = 0; Index < ARRAYSIZE(Sweeps); ++Index)
    {
        const ITU_SWEEP *Sweep = &Sweeps[Index];

        memset(Set, 0, sizeof(Set));
        if (Sweep->ByOffset)
        {
            for (Offset = 0; Offset + Sweep->Count <= Sweep->Length; ++Offset)
            {
                Fill(Bytes, sizeof(Bytes), Sweep->Pattern, Sweep->PatternLength);
                Bytes[Offset] = Sweep->First;
                if (Sweep->Count > 1)
                    Bytes[Offset + 1] = Sweep->Second;
                Set[Offset] = HasFlag(Bytes, Sweep->Length, Sweep->Flag);
            }
        }
        else
        {
            for (Length = 2; Length <= 600; ++Length)
            {
                Position = Sweep->Offset < 0 ? Length + Sweep->Offset : Sweep->Offset;
                if (Position < 0 || Position + Sweep->Count > Length)
                    continue;
                Fill(Bytes, sizeof(Bytes), Sweep->Pattern, Sweep->PatternLength);
                Bytes[Position] = Sweep->First;
                if (Sweep->Count > 1)
                    Bytes[Position + 1] = Sweep->Second;
                Set[Length] = HasFlag(Bytes, Length, Sweep->Flag);
            }
        }
        Compress(Set, 0x10000, Line, sizeof(Line));
        CheckLine(Sweep->Name, Line, Sweep->Expected);
    }
}

static PCSTR
ExpectedScan(_In_ PCSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Scans); ++Index)
    {
        if (!strcmp(Scans[Index].Name, Name))
            return Scans[Index].Expected;
    }
    return "?";
}

static VOID
CheckScan(_In_ PCSTR Name, _In_reads_(0x10000) const BOOLEAN *Set)
{
    CHAR Line[2048];

    Compress(Set, 0x10000, Line, sizeof(Line));
    CheckLine(Name, Line, ExpectedScan(Name));
}

typedef enum _ITU_LAYOUT
{
    LayoutFirst,
    LayoutSecond,
    LayoutAlone,
    LayoutStraddle,
    LayoutTrailingNul,
    LayoutOdd
} ITU_LAYOUT;

static INT
Layout(_In_ ITU_LAYOUT Kind, _In_ ULONG Value, _Out_writes_bytes_(6) BYTE *Bytes)
{
    memset(Bytes, 'z', 6);
    switch (Kind)
    {
        case LayoutFirst:
            Bytes[0] = LOBYTE(Value);
            Bytes[1] = HIBYTE(Value);
            return 4;
        case LayoutSecond:
            Bytes[2] = LOBYTE(Value);
            Bytes[3] = HIBYTE(Value);
            return 4;
        case LayoutAlone:
            Bytes[0] = LOBYTE(Value);
            Bytes[1] = HIBYTE(Value);
            return 2;
        case LayoutStraddle:
            Bytes[1] = HIBYTE(Value);
            Bytes[2] = LOBYTE(Value);
            return 6;
        case LayoutTrailingNul:
            Bytes[2] = LOBYTE(Value);
            Bytes[3] = HIBYTE(Value);
            Bytes[4] = 0;
            Bytes[5] = 0;
            return 6;
        default:
            Bytes[0] = LOBYTE(Value);
            Bytes[1] = HIBYTE(Value);
            Bytes[2] = 0;
            return 3;
    }
}

static VOID
Scan(_In_ PCSTR Name, _In_ ITU_LAYOUT Kind, _In_ INT Flag, _In_ INT Second)
{
    static BOOLEAN Set[0x10000];
    BYTE Bytes[6];
    ULONG Value;
    INT Length;

    for (Value = 0; Value < 0x10000; ++Value)
    {
        Length = Layout(Kind, Value, Bytes);
        Set[Value] = HasFlag(Bytes, Length, Flag) || (Second && HasFlag(Bytes, Length, Second));
    }
    CheckScan(Name, Set);
}

static VOID
ScanTooSmall(_In_ PCSTR Name, _In_ ITU_LAYOUT Kind)
{
    static BOOLEAN Set[0x10000];
    BYTE Bytes[6];
    ULONG Value;
    INT Length;

    for (Value = 0; Value < 0x10000; ++Value)
    {
        Length = Layout(Kind, Value, Bytes);
        Set[Value] = OutFlags(Bytes, Length, IS_TEXT_UNICODE_REVERSE_ASCII16) == 5;
    }
    CheckScan(Name, Set);
}

static VOID
TestScans(VOID)
{
    Scan("illegal-first", LayoutFirst, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0);
    Scan("illegal-last", LayoutSecond, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0);
    Scan("illegal-alone", LayoutAlone, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0);
    Scan("illegal-straddle", LayoutStraddle, IS_TEXT_UNICODE_ILLEGAL_CHARS, 0);
    Scan("controls", LayoutFirst, IS_TEXT_UNICODE_CONTROLS, 0);
    Scan("reverse-controls", LayoutFirst, IS_TEXT_UNICODE_REVERSE_CONTROLS, 0);
    Scan("signatures-first", LayoutFirst, IS_TEXT_UNICODE_SIGNATURE, IS_TEXT_UNICODE_REVERSE_SIGNATURE);
    Scan("signatures-second", LayoutSecond, IS_TEXT_UNICODE_SIGNATURE, IS_TEXT_UNICODE_REVERSE_SIGNATURE);
    Scan("null-alone", LayoutAlone, IS_TEXT_UNICODE_NULL_BYTES, 0);
    Scan("null-first", LayoutFirst, IS_TEXT_UNICODE_NULL_BYTES, 0);
    Scan("null-last", LayoutSecond, IS_TEXT_UNICODE_NULL_BYTES, 0);
    ScanTooSmall("too-small-2", LayoutAlone);
    ScanTooSmall("too-small-3", LayoutOdd);
    Scan("trailing-nul-char", LayoutTrailingNul, IS_TEXT_UNICODE_ILLEGAL_CHARS, IS_TEXT_UNICODE_NULL_BYTES);
}

static ULONG Seed;

static ULONG
NextRandom(VOID)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) & 0x7FFF;
}

static INT
MakeBankCase(_In_ ULONG Index, _Out_writes_bytes_(Size) BYTE *Bytes, _In_ INT Size)
{
    static const WCHAR Wide[] = { 0x0410, 0x0431, 0x4E2D, 0x6587, 0x3000, 0x00E9, 0x00A0, 0x0020, 0x000D, 0x000A, 0x0009, 0x0627 };
    INT Length, Position;
    ULONG Kind = Index % 8;
    WCHAR Char;

    Length = (INT)(NextRandom() % 40) + 1;
    if (Kind == 6)
        Length = (INT)(NextRandom() % 300) + 300;
    if (Length > Size)
        Length = Size;

    for (Position = 0; Position < Length; ++Position)
    {
        switch (Kind)
        {
            case 0:
            case 6:
                Bytes[Position] = (BYTE)(NextRandom() % 12 ? 0x20 + NextRandom() % 0x5F : (NextRandom() % 2 ? '\r' : '\n'));
                break;
            case 1:
            case 3:
            case 5:
                Char = (WCHAR)(NextRandom() % 10 ? 0x20 + NextRandom() % 0x5F : Wide[7 + NextRandom() % 4]);
                if (Kind == 3)
                    Char = (WCHAR)((Char << 8) | (Char >> 8));
                if (Kind == 5 && Position == 0)
                    Char = (WCHAR)(NextRandom() % 2 ? 0xFEFF : 0xFFFE);
                Bytes[Position] = (BYTE)Char;
                if (Position + 1 < Length)
                    Bytes[++Position] = (BYTE)(Char >> 8);
                break;
            case 2:
                Char = Wide[NextRandom() % ARRAYSIZE(Wide)] + (WCHAR)(NextRandom() % 4);
                Bytes[Position] = (BYTE)Char;
                if (Position + 1 < Length)
                    Bytes[++Position] = (BYTE)(Char >> 8);
                break;
            case 4:
                Bytes[Position] = (BYTE)NextRandom();
                break;
            default:
                Bytes[Position] = (BYTE)(NextRandom() % 8 ? 0x20 + NextRandom() % 0x5F : NextRandom() % 0x20);
                break;
        }
    }
    return Length;
}

static VOID
TestBank(_In_ ULONG Expected)
{
    BYTE Bytes[640];
    CHAR Line[512];
    ULONG Index, Hash = 2166136261u;
    INT Length;
    PCSTR Next;

    Seed = 0x1234567;
    for (Index = 0; Index < 320; ++Index)
    {
        Length = MakeBankCase(Index, Bytes, sizeof(Bytes));
        Describe(Bytes, Length, Line, sizeof(Line));
        for (Next = Line; *Next; ++Next)
            Hash = (Hash ^ (BYTE)*Next) * 16777619u;
        Hash = (Hash ^ '\n') * 16777619u;
        if (winetest_debug > 1)
            trace("bank %lu len %d: %s\n", Index, Length, Line);
    }
    ok(Hash == Expected, "bank hash 0x%08lx, expected 0x%08lx\n", Hash, Expected);
}

static VOID
TestDbcs(VOID)
{
    enum
    {
        Lead = IS_TEXT_UNICODE_DBCS_LEADBYTE,
        Forward = IS_TEXT_UNICODE_STATISTICS,
        Reverse = IS_TEXT_UNICODE_REVERSE_STATISTICS
    };
    static const INT Masks[] = { Lead, Forward | Reverse, Lead | Forward, Lead | Reverse, Lead | Forward | Reverse };
    static const struct
    {
        PCSTR Input;
        INT Statistics;
        INT WithLead;
    } Tests[] =
    {
        { "41414141", 0, 0 },
        { "8140", 0, Lead },
        { "4181", 0, Lead },
        { "414181", 0, Lead },
        { "41414181", 0, Lead | Reverse },
        { "81408140", 0, Lead | Forward },
        { "82a082a2", 0, Lead | Reverse },
        { "81404140", Forward, Lead | Forward },
        { "4141414141414141414141418141", 0, Lead | Forward },
        { "41414141414141414141414141418141", 0, Lead },
        { "4141414141414141414141414141819f", 0, Lead },
        { "41414141414141414141414181418141", 0, Lead | Forward },
        { "4137413741374137413741374137413741374137413741378137", 0, Lead | Forward },
        { "41374137413741374137413741374137413741374137413741378137", 0, Lead }
    };
    BYTE Bytes[514];
    ULONG Index, Mask;
    INT Length, Flags, Expected;
    BOOLEAN Verdict;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        Length = ParseHex(Tests[Index].Input, Bytes, sizeof(Bytes));
        for (Mask = 0; Mask < ARRAYSIZE(Masks); ++Mask)
        {
            Flags = Masks[Mask];
            Expected = (Flags & Lead ? Tests[Index].WithLead : Tests[Index].Statistics) & Flags;
            Verdict = RtlIsTextUnicode(Bytes, Length, &Flags);
            ok(Flags == Expected && Verdict == (Expected == Forward),
               "CP932 %s mask %#x returned %u:%#x, expected %u:%#x\n",
               Tests[Index].Input, Masks[Mask], Verdict, Flags, Expected == Forward, Expected);
        }
    }

    memset(Bytes, 'A', sizeof(Bytes));
    Bytes[511] = 0x81;
    ok_int(OutFlags(Bytes, sizeof(Bytes), Lead), Lead);
    Bytes[511] = 'A';
    Bytes[512] = 0x81;
    ok_int(OutFlags(Bytes, sizeof(Bytes), Lead), 0);
}

static VOID
TestVerdict(_In_ BOOL IsCp932)
{
    static const BYTE Forward[] = { 0xe0, 0x62, 0x82, 0x62 };
    static const BYTE Reverse[] = { 0xff, 0xfe, 0x41, 0x41, 0x00, 0x20 };
    static const BYTE Signature[] = { 0xff, 0xfe, 0x81, 0x81, 0xff, 0xff };
    INT Flags;
    BOOLEAN Verdict;

    ok_int(RtlIsTextUnicode(Forward, sizeof(Forward), NULL), TRUE);

    Flags = IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_REVERSE_CONTROLS;
    Verdict = RtlIsTextUnicode(Reverse, sizeof(Reverse), &Flags);
    ok_int(Verdict, TRUE);
    ok_hex(Flags, IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_REVERSE_CONTROLS);

    if (IsCp932)
    {
        Flags = IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE;
        Verdict = RtlIsTextUnicode(Signature, sizeof(Signature), &Flags);
        ok_int(Verdict, TRUE);
        ok_hex(Flags, IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE);

        Flags = IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE | IS_TEXT_UNICODE_ILLEGAL_CHARS;
        Verdict = RtlIsTextUnicode(Signature, sizeof(Signature), &Flags);
        ok_int(Verdict, FALSE);
        ok_hex(Flags, IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE | IS_TEXT_UNICODE_ILLEGAL_CHARS);

        Flags = IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE | IS_TEXT_UNICODE_ODD_LENGTH;
        Verdict = RtlIsTextUnicode(Signature, sizeof(Signature) - 1, &Flags);
        ok_int(Verdict, FALSE);
        ok_hex(Flags, IS_TEXT_UNICODE_SIGNATURE | IS_TEXT_UNICODE_DBCS_LEADBYTE | IS_TEXT_UNICODE_ODD_LENGTH);
    }
}

START_TEST(RtlIsTextUnicode)
{
    BOOL IsCp932 = GetACP() == 932;

    TestCases();
    TestSweeps();
    TestScans();
    TestBank(IsCp932 ? BankHash932 : BankHash);
    if (IsCp932)
        TestDbcs();
    TestVerdict(IsCp932);
}
