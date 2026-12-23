/*
 * PROJECT:     LiberNT printing
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     PWG 5102.4 raster profiles
 */
#pragma once
#include "pclm.h"

enum { PWG_SIMPLEX, PWG_LONG, PWG_SHORT };
enum { PWG_NORMAL, PWG_FLIPPED, PWG_ROTATED, PWG_MANUAL_TUMBLE };
enum { PWG_A4 = 1, PWG_LETTER = 2, PWG_LEGAL = 4 };

typedef struct
{
    unsigned int MediaMask, Channels, Sides, Back;
    const char *Media;
} PWG_PROFILE;

int PwgConvert(const PRINT_BUFFER *Input, PRINT_BUFFER *Output, PWG_PROFILE *Profile);
