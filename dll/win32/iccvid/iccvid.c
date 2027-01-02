/*
 * Radius Cinepak Video Decoder
 *
 * Copyright 2001 Dr. Tim Ferguson (see below)
 * Portions Copyright 2003 Mike McCormack for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

/* Copyright notice from original source:
 * ------------------------------------------------------------------------
 * Radius Cinepak Video Decoder
 *
 * Dr. Tim Ferguson, 2001.
 * For more details on the algorithm:
 *         http://www.csse.monash.edu.au/~timf/videocodec.html
 *
 * This is basically a vector quantiser with adaptive vector density.  The
 * frame is segmented into 4x4 pixel blocks, and each block is coded using
 * either 1 or 4 vectors.
 *
 * There are still some issues with this code yet to be resolved.  In
 * particular with decoding in the strip boundaries.  However, I have not
 * yet found a sequence it doesn't work on.  Ill keep trying :)
 *
 * You may freely use this source code.  I only ask that you reference its
 * source in your projects documentation:
 *       Tim Ferguson: http://www.csse.monash.edu.au/~timf/
 * ------------------------------------------------------------------------ */

#include <stdarg.h>
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "commdlg.h"
#include "vfw.h"
#include "mmsystem.h"
#include "iccvid_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(iccvid);

static HINSTANCE ICCVID_hModule;

#define ICCVID_MAGIC mmioFOURCC('c', 'v', 'i', 'd')
#define compare_fourcc(fcc1, fcc2) (((fcc1)^(fcc2))&~0x20202020)
#define MAX_STRIPS 32

/* ------------------------------------------------------------------------ */
typedef struct
{
    unsigned char y0, y1, y2, y3;
    char u, v;
    unsigned char r[4], g[4], b[4];
} cvid_codebook;

typedef struct {
    cvid_codebook *v4_codebook[MAX_STRIPS];
    cvid_codebook *v1_codebook[MAX_STRIPS];
    unsigned int strip_num;
} cinepak_info;

typedef struct _ICCVID_Info
{
    DWORD         dwMagic;
    int           bits_per_pixel;
    cinepak_info *cvinfo;
} ICCVID_Info;


/* ------------------------------------------------------------------------ */
#ifdef __LIBERNT__
static SRWLOCK decode_lock = SRWLOCK_INIT;
static const unsigned char *in_buffer, *in_end;
static unsigned char uiclip[1024], *uiclp = NULL;

static inline unsigned char get_byte(void)
{
    return in_buffer < in_end ? *in_buffer++ : 0;
}

static inline void skip_byte(void)
{
    if (in_buffer < in_end) in_buffer++;
}

static inline unsigned short get_word(void)
{
    unsigned short high = get_byte();

    return high << 8 | get_byte();
}

static inline unsigned long get_long(void)
{
    unsigned long high = get_word();

    return high << 16 | get_word();
}
#else
static unsigned char *in_buffer, uiclip[1024], *uiclp = NULL;

#define get_byte() *(in_buffer++)
#define skip_byte() in_buffer++
#define get_word() ((unsigned short)(in_buffer += 2, \
    (in_buffer[-2] << 8 | in_buffer[-1])))
#define get_long() ((unsigned long)(in_buffer += 4, \
    (in_buffer[-4] << 24 | in_buffer[-3] << 16 | in_buffer[-2] << 8 | in_buffer[-1])))
#endif


/* ---------------------------------------------------------------------- */
static inline void read_codebook(cvid_codebook *c, int mode)
{
int uvr, uvg, uvb;

    if(mode)        /* black and white */
        {
        c->y0 = get_byte();
        c->y1 = get_byte();
        c->y2 = get_byte();
        c->y3 = get_byte();
        c->u = c->v = 0;

        c->r[0] = c->g[0] = c->b[0] = c->y0;
        c->r[1] = c->g[1] = c->b[1] = c->y1;
        c->r[2] = c->g[2] = c->b[2] = c->y2;
        c->r[3] = c->g[3] = c->b[3] = c->y3;
        }
    else            /* colour */
        {
        c->y0 = get_byte();  /* luma */
        c->y1 = get_byte();
        c->y2 = get_byte();
        c->y3 = get_byte();
        c->u = get_byte(); /* chroma */
        c->v = get_byte();

        uvr = c->v << 1;
        uvg = -((c->u+1) >> 1) - c->v;
        uvb = c->u << 1;

        c->r[0] = uiclp[c->y0 + uvr]; c->g[0] = uiclp[c->y0 + uvg]; c->b[0] = uiclp[c->y0 + uvb];
        c->r[1] = uiclp[c->y1 + uvr]; c->g[1] = uiclp[c->y1 + uvg]; c->b[1] = uiclp[c->y1 + uvb];
        c->r[2] = uiclp[c->y2 + uvr]; c->g[2] = uiclp[c->y2 + uvg]; c->b[2] = uiclp[c->y2 + uvb];
        c->r[3] = uiclp[c->y3 + uvr]; c->g[3] = uiclp[c->y3 + uvg]; c->b[3] = uiclp[c->y3 + uvb];
        }
}

static inline long get_addr(BOOL inverted, unsigned long x, unsigned long y,
                       int frm_stride, int bpp, unsigned int out_height)
{
    /* Returns the starting position of a line from top-down or bottom-up */
    if (inverted)
        return y * frm_stride + x * bpp;
    else
        return (out_height - 1 - y) * frm_stride + x * bpp;
}

#define MAKECOLOUR32(r,g,b) (((r) << 16) | ((g) << 8) | (b))
/*#define MAKECOLOUR24(r,g,b) (((r) << 16) | ((g) << 8) | (b))*/
#define MAKECOLOUR16(r,g,b) (((r) >> 3) << 11)| (((g) >> 2) << 5)| (((b) >> 3) << 0)
#define MAKECOLOUR15(r,g,b) (((r) >> 3) << 10)| (((g) >> 3) << 5)| (((b) >> 3) << 0)

/* ------------------------------------------------------------------------ */
static void cvid_v1_32(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb)
{
unsigned long *vptr = (unsigned long *)frm;
int row_inc;
int x, y;

    if (!inverted)
        row_inc = -stride/4;
    else
        row_inc = stride/4;

    /* fill 4x4 block of pixels with colour values from codebook */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned long *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR32(cb->r[x/2+(y/2)*2], cb->g[x/2+(y/2)*2], cb->b[x/2+(y/2)*2]);
    }
}

static inline int get_stride(int width, int depth)
{
    return ((depth * width + 31) >> 3) & ~3;
}

/* ------------------------------------------------------------------------ */
static void cvid_v4_32(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
unsigned long *vptr = (unsigned long *)frm;
int row_inc;
int x, y;
cvid_codebook * cb[] = {cb0,cb1,cb2,cb3};

    if (!inverted)
        row_inc = -stride/4;
    else
        row_inc = stride/4;

    /* fill 4x4 block of pixels with colour values from codebooks */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned long *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR32(cb[x/2+(y/2)*2]->r[x%2+(y%2)*2], cb[x/2+(y/2)*2]->g[x%2+(y%2)*2], cb[x/2+(y/2)*2]->b[x%2+(y%2)*2]);
    }
}


/* ------------------------------------------------------------------------ */
static void cvid_v1_24(unsigned char *vptr, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb)
{
int row_inc;
int x, y;

    if (!inverted)
        row_inc = -stride;
    else
        row_inc = stride;

    /* fill 4x4 block of pixels with colour values from codebook */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < limit) return;
        for (x = 0; x < 4; x++)
        {
            vptr[y*row_inc + x*3 + 0] = cb->b[x/2+(y/2)*2];
            vptr[y*row_inc + x*3 + 1] = cb->g[x/2+(y/2)*2];
            vptr[y*row_inc + x*3 + 2] = cb->r[x/2+(y/2)*2];
        }
    }
}


/* ------------------------------------------------------------------------ */
static void cvid_v4_24(unsigned char *vptr, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
int row_inc;
cvid_codebook * cb[] = {cb0,cb1,cb2,cb3};
int x, y;

    if (!inverted)
        row_inc = -stride;
    else
        row_inc = stride;

    /* fill 4x4 block of pixels with colour values from codebooks */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < limit) return;
        for (x = 0; x < 4; x++)
        {
            vptr[y*row_inc + x*3 + 0] = cb[x/2+(y/2)*2]->b[x%2+(y%2)*2];
            vptr[y*row_inc + x*3 + 1] = cb[x/2+(y/2)*2]->g[x%2+(y%2)*2];
            vptr[y*row_inc + x*3 + 2] = cb[x/2+(y/2)*2]->r[x%2+(y%2)*2];
        }
    }
}


/* ------------------------------------------------------------------------ */
static void cvid_v1_16(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb)
{
unsigned short *vptr = (unsigned short *)frm;
int row_inc;
int x, y;

    if (!inverted)
        row_inc = -stride/2;
    else
        row_inc = stride/2;

    /* fill 4x4 block of pixels with colour values from codebook */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned short *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR16(cb->r[x/2+(y/2)*2], cb->g[x/2+(y/2)*2], cb->b[x/2+(y/2)*2]);
    }
}


/* ------------------------------------------------------------------------ */
static void cvid_v4_16(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
unsigned short *vptr = (unsigned short *)frm;
int row_inc;
cvid_codebook * cb[] = {cb0,cb1,cb2,cb3};
int x, y;

    if (!inverted)
        row_inc = -stride/2;
    else
        row_inc = stride/2;

    /* fill 4x4 block of pixels with colour values from codebooks */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned short *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR16(cb[x/2+(y/2)*2]->r[x%2+(y%2)*2], cb[x/2+(y/2)*2]->g[x%2+(y%2)*2], cb[x/2+(y/2)*2]->b[x%2+(y%2)*2]);
    }
}

/* ------------------------------------------------------------------------ */
static void cvid_v1_15(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb)
{
unsigned short *vptr = (unsigned short *)frm;
int row_inc;
int x, y;

    if (!inverted)
        row_inc = -stride/2;
    else
        row_inc = stride/2;

    /* fill 4x4 block of pixels with colour values from codebook */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned short *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR15(cb->r[x/2+(y/2)*2], cb->g[x/2+(y/2)*2], cb->b[x/2+(y/2)*2]);
    }
}


/* ------------------------------------------------------------------------ */
static void cvid_v4_15(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
unsigned short *vptr = (unsigned short *)frm;
int row_inc;
cvid_codebook * cb[] = {cb0,cb1,cb2,cb3};
int x, y;

    if (!inverted)
        row_inc = -stride/2;
    else
        row_inc = stride/2;

    /* fill 4x4 block of pixels with colour values from codebooks */
    for (y = 0; y < 4; y++)
    {
        if (&vptr[y*row_inc] < (unsigned short *)limit) return;
        for (x = 0; x < 4; x++)
            vptr[y*row_inc + x] = MAKECOLOUR15(cb[x/2+(y/2)*2]->r[x%2+(y%2)*2], cb[x/2+(y/2)*2]->g[x%2+(y%2)*2], cb[x/2+(y/2)*2]->b[x%2+(y%2)*2]);
    }
}


/* ------------------------------------------------------------------------
 * Call this function once at the start of the sequence and save the
 * returned context for calls to decode_cinepak().
 */
static const RGBQUAD cvid8_palette[256] =
{
    {0x00, 0x00, 0x00}, {0x00, 0x00, 0x80}, {0x00, 0x80, 0x00}, {0x00, 0x80, 0x80},
    {0x80, 0x00, 0x00}, {0x80, 0x00, 0x80}, {0x80, 0x80, 0x00}, {0xc0, 0xc0, 0xc0},
    {0xc0, 0xdc, 0xc0}, {0xf0, 0xca, 0xa6}, {0x02, 0x02, 0x02}, {0x19, 0x19, 0x19},
    {0x19, 0x02, 0x47}, {0x47, 0x0d, 0x19}, {0x00, 0x51, 0x00}, {0x00, 0x3a, 0x2e},
    {0x00, 0x23, 0x5c}, {0x00, 0x0a, 0x8f}, {0x2e, 0x45, 0x00}, {0x2e, 0x2e, 0x2e},
    {0x2e, 0x17, 0x5c}, {0x5c, 0x3a, 0x00}, {0x5c, 0x23, 0x2e}, {0x5c, 0x0c, 0x5c},
    {0x95, 0x2c, 0x00}, {0x95, 0x15, 0x2e}, {0xdc, 0x1a, 0x00}, {0xdc, 0x03, 0x2e},
    {0x15, 0x66, 0x15}, {0x15, 0x4f, 0x43}, {0x15, 0x38, 0x71}, {0x15, 0x1e, 0xa4},
    {0x15, 0x02, 0xdb}, {0x43, 0x5a, 0x15}, {0x43, 0x43, 0x43}, {0x43, 0x2c, 0x71},
    {0x43, 0x13, 0xa4}, {0x71, 0x4f, 0x15}, {0x71, 0x38, 0x43}, {0x71, 0x21, 0x71},
    {0x71, 0x07, 0xa4}, {0xaa, 0x40, 0x15}, {0xaa, 0x29, 0x43}, {0xaa, 0x12, 0x71},
    {0xf1, 0x2f, 0x15}, {0xf1, 0x18, 0x43}, {0xf1, 0x01, 0x71}, {0x29, 0x79, 0x29},
    {0x29, 0x62, 0x57}, {0x29, 0x4b, 0x85}, {0x29, 0x32, 0xb7}, {0x29, 0x16, 0xef},
    {0x57, 0x6e, 0x29}, {0x57, 0x57, 0x57}, {0x57, 0x40, 0x85}, {0x57, 0x27, 0xb7},
    {0x57, 0x0b, 0xef}, {0x85, 0x62, 0x29}, {0x85, 0x4b, 0x57}, {0x85, 0x34, 0x85},
    {0x85, 0x1b, 0xb7}, {0xbe, 0x54, 0x29}, {0xbe, 0x3d, 0x57}, {0xbe, 0x26, 0x85},
    {0xbe, 0x0d, 0xb7}, {0x09, 0xb5, 0x03}, {0x09, 0x99, 0x3c}, {0x09, 0x82, 0x6a},
    {0x09, 0x6b, 0x98}, {0x09, 0x51, 0xca}, {0x3c, 0xa9, 0x03}, {0x3c, 0x8c, 0x3c},
    {0x3c, 0x75, 0x6a}, {0x3c, 0x5e, 0x98}, {0x3c, 0x45, 0xca}, {0x6a, 0x9d, 0x03},
    {0x6a, 0x81, 0x3c}, {0x6a, 0x6a, 0x6a}, {0x6a, 0x53, 0x98}, {0x6a, 0x39, 0xca},
    {0x98, 0x92, 0x03}, {0x98, 0x75, 0x3c}, {0x98, 0x5e, 0x6a}, {0x98, 0x47, 0x98},
    {0x98, 0x2e, 0xca}, {0xd1, 0x83, 0x03}, {0xd1, 0x67, 0x3c}, {0xd1, 0x50, 0x6a},
    {0xd1, 0x39, 0x98}, {0xd1, 0x20, 0xca}, {0x1b, 0xc7, 0x14}, {0x1b, 0xab, 0x4d},
    {0x1b, 0x94, 0x7b}, {0x1b, 0x7d, 0xa9}, {0x1b, 0x63, 0xdc}, {0x4d, 0xba, 0x14},
    {0x4d, 0x9e, 0x4d}, {0x4d, 0x87, 0x7b}, {0x4d, 0x70, 0xa9}, {0x4d, 0x57, 0xdc},
    {0x7b, 0xaf, 0x14}, {0x7b, 0x92, 0x4d}, {0x7b, 0x7b, 0x7b}, {0x7b, 0x64, 0xa9},
    {0x7b, 0x4b, 0xdc}, {0xa9, 0xa3, 0x14}, {0xa9, 0x87, 0x4d}, {0xa9, 0x70, 0x7b},
    {0xa9, 0x59, 0xa9}, {0xa9, 0x40, 0xdc}, {0xe2, 0x95, 0x14}, {0xe2, 0x79, 0x4d},
    {0xe2, 0x62, 0x7b}, {0xe2, 0x4b, 0xa9}, {0xe2, 0x31, 0xdc}, {0x2c, 0xd8, 0x25},
    {0x2c, 0xbb, 0x5e}, {0x2c, 0xa4, 0x8c}, {0x2c, 0x8d, 0xba}, {0x2c, 0x74, 0xed},
    {0x5e, 0xcb, 0x25}, {0x5e, 0xaf, 0x5e}, {0x5e, 0x98, 0x8c}, {0x5e, 0x81, 0xba},
    {0x5e, 0x67, 0xed}, {0x8c, 0xc0, 0x25}, {0x8c, 0xa3, 0x5e}, {0x8c, 0x8c, 0x8c},
    {0x8c, 0x75, 0xba}, {0x8c, 0x5c, 0xed}, {0xba, 0xb4, 0x25}, {0xba, 0x98, 0x5e},
    {0xba, 0x81, 0x8c}, {0xba, 0x6a, 0xba}, {0xba, 0x50, 0xed}, {0xf3, 0xa6, 0x25},
    {0xf3, 0x8a, 0x5e}, {0xf3, 0x73, 0x8c}, {0xf3, 0x5c, 0xba}, {0xf3, 0x42, 0xed},
    {0x04, 0xf6, 0x35}, {0x04, 0xd9, 0x6e}, {0x04, 0xc2, 0x9c}, {0x04, 0xab, 0xca},
    {0x04, 0x92, 0xfd}, {0x3c, 0xe8, 0x35}, {0x3c, 0xcb, 0x6e}, {0x3c, 0xb4, 0x9c},
    {0x3c, 0x9d, 0xca}, {0x3c, 0x84, 0xfd}, {0x6e, 0xdb, 0x35}, {0x6e, 0xbf, 0x6e},
    {0x6e, 0xa8, 0x9c}, {0x6e, 0x91, 0xca}, {0x6e, 0x78, 0xfd}, {0x9c, 0xd0, 0x35},
    {0x9c, 0xb3, 0x6e}, {0x9c, 0x9c, 0x9c}, {0x9c, 0x85, 0xca}, {0x9c, 0x6c, 0xfd},
    {0xca, 0xc4, 0x35}, {0xca, 0xa8, 0x6e}, {0xca, 0x91, 0x9c}, {0xca, 0x7a, 0xca},
    {0xca, 0x61, 0xfd}, {0x13, 0xe9, 0x7e}, {0x13, 0xd2, 0xac}, {0x13, 0xbb, 0xda},
    {0x4b, 0xf7, 0x45}, {0x4b, 0xdb, 0x7e}, {0x4b, 0xc4, 0xac}, {0x4b, 0xad, 0xda},
    {0x7e, 0xeb, 0x45}, {0x7e, 0xce, 0x7e}, {0x7e, 0xb7, 0xac}, {0x7e, 0xa0, 0xda},
    {0xac, 0xdf, 0x45}, {0xac, 0xc3, 0x7e}, {0xac, 0xac, 0xac}, {0xac, 0x95, 0xda},
    {0xda, 0xd4, 0x45}, {0xda, 0xb7, 0x7e}, {0xda, 0xa0, 0xac}, {0xda, 0x89, 0xda},
    {0x22, 0xf7, 0x8c}, {0x22, 0xe0, 0xba}, {0x22, 0xc9, 0xe8}, {0x59, 0xe9, 0x8c},
    {0x59, 0xd2, 0xba}, {0x59, 0xbb, 0xe8}, {0x8c, 0xf9, 0x53}, {0x8c, 0xdd, 0x8c},
    {0x8c, 0xc6, 0xba}, {0x8c, 0xaf, 0xe8}, {0xba, 0xee, 0x53}, {0xba, 0xd1, 0x8c},
    {0xba, 0xba, 0xba}, {0xba, 0xa3, 0xe8}, {0xe8, 0xe2, 0x53}, {0xe8, 0xc6, 0x8c},
    {0xe8, 0xaf, 0xba}, {0xe8, 0x98, 0xe8}, {0x30, 0xee, 0xc8}, {0x30, 0xd7, 0xf6},
    {0x67, 0xf7, 0x9a}, {0x67, 0xe0, 0xc8}, {0x67, 0xc9, 0xf6}, {0x9a, 0xea, 0x9a},
    {0x9a, 0xd3, 0xc8}, {0x9a, 0xbc, 0xf6}, {0xc8, 0xfb, 0x61}, {0xc8, 0xdf, 0x9a},
    {0xc8, 0xc8, 0xc8}, {0xc8, 0xb1, 0xf6}, {0xf6, 0xf0, 0x61}, {0xf6, 0xd3, 0x9a},
    {0xf6, 0xbc, 0xc8}, {0xf6, 0xa5, 0xf6}, {0x3d, 0xfb, 0xd5}, {0x74, 0xed, 0xd5},
    {0xa7, 0xf7, 0xa7}, {0xa7, 0xe0, 0xd5}, {0xd5, 0xec, 0xa7}, {0xd5, 0xd5, 0xd5},
    {0x81, 0xfa, 0xe1}, {0xb3, 0xed, 0xe1}, {0xe1, 0xf8, 0xb3}, {0xe1, 0xe1, 0xe1},
    {0xbf, 0xf9, 0xed}, {0xed, 0xed, 0xed}, {0xf8, 0xf8, 0xf8}, {0x01, 0x00, 0x00},
    {0x02, 0x00, 0x00}, {0x03, 0x00, 0x00}, {0x04, 0x00, 0x00}, {0x05, 0x00, 0x00},
    {0x06, 0x00, 0x00}, {0x07, 0x00, 0x00}, {0x08, 0x00, 0x00}, {0x09, 0x00, 0x00},
    {0x0a, 0x00, 0x00}, {0x0b, 0x00, 0x00}, {0x0c, 0x00, 0x00}, {0x0d, 0x00, 0x00},
    {0x0e, 0x00, 0x00}, {0x0f, 0x00, 0x00}, {0xf0, 0xfb, 0xff}, {0xa4, 0xa0, 0xa0},
    {0x80, 0x80, 0x80}, {0x00, 0x00, 0xff}, {0x00, 0xff, 0x00}, {0x00, 0xff, 0xff},
    {0xff, 0x00, 0x00}, {0xff, 0x00, 0xff}, {0xff, 0xff, 0x00}, {0xff, 0xff, 0xff},
};

static const short cvid8_y_thresholds[15][4] =
{
    {   6,   11,   15,   20},
    {  29,   33,   38,   42},
    {  51,   55,   59,   63},
    {  71,   75,   79,   83},
    {  91,   94,   98,  102},
    { 109,  113,  116,  120},
    { 127,  130,  134,  137},
    { 143,  147,  150,  153},
    { 159,  162,  165,  169},
    { 174,  177,  180,  183},
    { 189,  192,  194,  197},
    { 202,  205,  208,  210},
    { 215,  218,  220,  223},
    { 228,  230,  232,  235},
    { 239,  242,  244,  246},
};

static const short cvid8_u_thresholds[7][4] =
{
    {-101,  -94,  -88,  -82},
    { -71,  -65,  -59,  -54},
    { -43,  -38,  -33,  -28},
    { -18,  -14,   -9,   -5},
    {   5,    9,   14,   18},
    {  29,   34,   40,   46},
    {  59,   66,   73,   80},
};

static const short cvid8_v_thresholds[7][4] =
{
    { -80,  -73,  -66,  -59},
    { -46,  -40,  -34,  -29},
    { -18,  -14,   -9,   -5},
    {   5,    9,   14,   18},
    {  28,   33,   38,   43},
    {  54,   59,   65,   71},
    {  82,   88,   94,  101},
};

static const unsigned char cvid8_index[16][8][8] =
{
    {
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
        { 10,  10,  10,  10,  10,  10,  10,  10},
    },
    {
        { 11,  11,  11,  11,  12,  12,  12,  12},
        { 11,  11,  11,  11,  12,  12,  12,  12},
        { 11,  11,  11,  11,  12,  12,  12,  12},
        { 11,  11,  11,  11,  12,  12,  12,  12},
        { 11,  11,  11,  11,  12,  12,  12,  12},
        { 13,  13,  13,  13,  12,  12,  12,  12},
        { 13,  13,  13,  13,  13,  12,  12,  12},
        { 13,  13,  13,  13,  13,  13,  12,  12},
    },
    {
        { 14,  14,  14,  15,  16,  17,  17,  17},
        { 14,  14,  14,  15,  16,  17,  17,  17},
        { 14,  14,  14,  15,  16,  17,  17,  17},
        { 14,  14,  14,  15,  16,  17,  17,  17},
        { 18,  18,  18,  19,  20,  17,  17,  17},
        { 21,  21,  21,  22,  23,  23,  23,  17},
        { 24,  24,  24,  25,  23,  23,  23,  23},
        { 26,  26,  26,  27,  27,  27,  23,  23},
    },
    {
        { 28,  28,  28,  29,  30,  31,  32,  32},
        { 28,  28,  28,  29,  30,  31,  32,  32},
        { 28,  28,  28,  29,  30,  31,  32,  32},
        { 28,  28,  28,  29,  30,  31,  32,  32},
        { 33,  33,  33,  34,  35,  36,  32,  32},
        { 37,  37,  37,  38,  39,  40,  40,  40},
        { 41,  41,  41,  42,  43,  40,  40,  40},
        { 44,  44,  44,  45,  46,  46,  46,  40},
    },
    {
        { 47,  47,  47,  48,  49,  50,  51,  51},
        { 47,  47,  47,  48,  49,  50,  51,  51},
        { 47,  47,  47,  48,  49,  50,  51,  51},
        { 47,  47,  47,  48,  49,  50,  51,  51},
        { 52,  52,  52,  53,  54,  55,  56,  56},
        { 57,  57,  57,  58,  59,  60,  56,  56},
        { 61,  61,  61,  62,  63,  64,  64,  64},
        { 61,  61,  61,  62,  63,  64,  64,  64},
    },
    {
        { 65,  65,  66,  67,  68,  69,  69,  69},
        { 65,  65,  66,  67,  68,  69,  69,  69},
        { 65,  65,  66,  67,  68,  69,  69,  69},
        { 70,  70,  71,  72,  73,  74,  74,  74},
        { 75,  75,  76,  77,  78,  79,  79,  79},
        { 80,  80,  81,  82,  83,  84,  84,  84},
        { 85,  85,  86,  87,  88,  89,  89,  89},
        { 85,  85,  86,  87,  88,  89,  89,  89},
    },
    {
        { 90,  90,  91,  92,  93,  94,  94,  94},
        { 90,  90,  91,  92,  93,  94,  94,  94},
        { 90,  90,  91,  92,  93,  94,  94,  94},
        { 95,  95,  96,  97,  98,  99,  99,  99},
        {100, 100, 101, 102, 103, 104, 104, 104},
        {105, 105, 106, 107, 108, 109, 109, 109},
        {110, 110, 111, 112, 113, 114, 114, 114},
        {110, 110, 111, 112, 113, 114, 114, 114},
    },
    {
        {115, 115, 116, 117, 118, 119, 119, 119},
        {115, 115, 116, 117, 118, 119, 119, 119},
        {115, 115, 116, 117, 118, 119, 119, 119},
        {120, 120, 121, 122, 123, 124, 124, 124},
        {125, 125, 126, 127, 128, 129, 129, 129},
        {130, 130, 131, 132, 133, 134, 134, 134},
        {135, 135, 136, 137, 138, 139, 139, 139},
        {135, 135, 136, 137, 138, 139, 139, 139},
    },
    {
        {140, 140, 141, 142, 143, 144, 144, 144},
        {140, 140, 141, 142, 143, 144, 144, 144},
        {145, 145, 146, 147, 148, 149, 149, 149},
        {150, 150, 151, 152, 153, 154, 154, 154},
        {155, 155, 156, 157, 158, 159, 159, 159},
        {160, 160, 161, 162, 163, 164, 164, 164},
        {160, 160, 161, 162, 163, 164, 164, 164},
        {160, 160, 161, 162, 163, 164, 164, 164},
    },
    {
        {165, 165, 165, 166, 167, 167, 167, 167},
        {168, 165, 165, 166, 167, 167, 167, 167},
        {168, 168, 169, 170, 171, 171, 171, 171},
        {172, 172, 173, 174, 175, 175, 175, 175},
        {176, 176, 177, 178, 179, 179, 179, 179},
        {180, 180, 181, 182, 183, 183, 183, 183},
        {180, 180, 181, 182, 183, 183, 183, 183},
        {180, 180, 181, 182, 183, 183, 183, 183},
    },
    {
        {184, 184, 184, 185, 186, 186, 186, 186},
        {184, 184, 184, 185, 186, 186, 186, 186},
        {190, 187, 187, 188, 189, 189, 189, 189},
        {190, 190, 191, 192, 193, 193, 193, 193},
        {194, 194, 195, 196, 197, 197, 197, 197},
        {198, 198, 199, 200, 201, 201, 201, 201},
        {198, 198, 199, 200, 201, 201, 201, 201},
        {198, 198, 199, 200, 201, 201, 201, 201},
    },
    {
        {204, 202, 202, 202, 203, 203, 203, 203},
        {204, 204, 202, 202, 203, 203, 203, 203},
        {204, 204, 204, 205, 206, 206, 206, 206},
        {210, 207, 207, 208, 209, 209, 209, 209},
        {210, 210, 211, 212, 213, 213, 213, 213},
        {214, 214, 215, 216, 217, 217, 217, 217},
        {214, 214, 215, 216, 217, 217, 217, 217},
        {214, 214, 215, 216, 217, 217, 217, 217},
    },
    {
        {218, 218, 218, 218, 218, 218, 218, 218},
        {220, 218, 218, 218, 218, 218, 218, 218},
        {220, 220, 219, 219, 219, 219, 219, 219},
        {220, 220, 220, 221, 221, 221, 221, 221},
        {222, 222, 222, 223, 223, 223, 223, 223},
        {222, 222, 222, 223, 223, 223, 223, 223},
        {222, 222, 222, 223, 223, 223, 223, 223},
        {222, 222, 222, 223, 223, 223, 223, 223},
    },
    {
        {224, 224, 224, 224, 224, 224, 224, 224},
        {224, 224, 224, 224, 224, 224, 224, 224},
        {226, 224, 224, 224, 224, 224, 224, 224},
        {226, 226, 225, 225, 225, 225, 225, 225},
        {226, 226, 226, 227, 227, 227, 227, 227},
        {226, 226, 226, 227, 227, 227, 227, 227},
        {226, 226, 226, 227, 227, 227, 227, 227},
        {226, 226, 226, 227, 227, 227, 227, 227},
    },
    {
        {228, 228, 228, 228, 228, 228, 228, 228},
        {228, 228, 228, 228, 228, 228, 228, 228},
        {228, 228, 228, 228, 228, 228, 228, 228},
        {228, 228, 228, 228, 228, 228, 228, 228},
        {229, 229, 229, 229, 229, 229, 229, 229},
        {229, 229, 229, 229, 229, 229, 229, 229},
        {229, 229, 229, 229, 229, 229, 229, 229},
        {229, 229, 229, 229, 229, 229, 229, 229},
    },
    {
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
        {230, 230, 230, 230, 230, 230, 230, 230},
    },
};

static const unsigned char cvid8_group[16] = {1, 3, 0, 2, 0, 2, 1, 3, 3, 0, 2, 1, 2, 1, 3, 0};
static const unsigned char cvid8_ranks[4][3] = {{0, 3, 1}, {1, 2, 0}, {2, 0, 3}, {3, 1, 2}};

static unsigned int cvid8_quantize(int value, const short (*thresholds)[4], unsigned int count, unsigned int rank)
{
    unsigned int level = 0;

    while (level < count && value >= thresholds[level][rank])
        level++;
    return level;
}

static unsigned char cvid8_luma(const cvid_codebook *cb, unsigned int k)
{
    const unsigned char luma[4] = {cb->y0, cb->y1, cb->y2, cb->y3};

    return luma[k];
}

static unsigned char cvid8_pixel(const cvid_codebook *cb, unsigned int k, unsigned int x, unsigned int y)
{
    const unsigned char *rank = cvid8_ranks[cvid8_group[y * 4 + x]];
    unsigned int yq, uq, vq;

    yq = cvid8_quantize(cvid8_luma(cb, k), cvid8_y_thresholds, ARRAY_SIZE(cvid8_y_thresholds), rank[0]);
    uq = cvid8_quantize((signed char)cb->u, cvid8_u_thresholds, ARRAY_SIZE(cvid8_u_thresholds), rank[1]);
    vq = cvid8_quantize((signed char)cb->v, cvid8_v_thresholds, ARRAY_SIZE(cvid8_v_thresholds), rank[2]);
    return cvid8_index[yq][uq][vq];
}

static void cvid_v1_8(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb)
{
    int row_inc = inverted ? stride : -stride;
    int x, y;

    for (y = 0; y < 4; y++)
    {
        if (&frm[y*row_inc] < limit) return;
        for (x = 0; x < 4; x++)
            frm[y*row_inc + x] = cvid8_pixel(cb, x/2+(y/2)*2, x, y);
    }
}

static void cvid_v4_8(unsigned char *frm, unsigned char *limit, int stride, BOOL inverted,
    cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
    cvid_codebook *cb[] = {cb0, cb1, cb2, cb3};
    int row_inc = inverted ? stride : -stride;
    int x, y;

    for (y = 0; y < 4; y++)
    {
        if (&frm[y*row_inc] < limit) return;
        for (x = 0; x < 4; x++)
            frm[y*row_inc + x] = cvid8_pixel(cb[x/2+(y/2)*2], x%2+(y%2)*2, x, y);
    }
}

static cinepak_info *decode_cinepak_init(void)
{
    cinepak_info *cvinfo;
    int i;

    cvinfo = malloc(sizeof(cinepak_info));
    if( !cvinfo )
        return NULL;
    cvinfo->strip_num = 0;

    if(uiclp == NULL)
    {
        uiclp = uiclip+512;
        for(i = -512; i < 512; i++)
            uiclp[i] = (i < 0 ? 0 : (i > 255 ? 255 : i));
    }

    return cvinfo;
}

static void free_cvinfo( cinepak_info *cvinfo )
{
    unsigned int i;

    for( i=0; i<cvinfo->strip_num; i++ )
    {
        free(cvinfo->v4_codebook[i]);
        free(cvinfo->v1_codebook[i]);
    }
    free( cvinfo );
}

typedef void (*fn_cvid_v1)(unsigned char *frm, unsigned char *limit,
                           int stride, BOOL inverted, cvid_codebook *cb);
typedef void (*fn_cvid_v4)(unsigned char *frm, unsigned char *limit,
                           int stride, BOOL inverted,
                           cvid_codebook *cb0, cvid_codebook *cb1,
                           cvid_codebook *cb2, cvid_codebook *cb3);

#ifdef __LIBERNT__
/* A block at the right or lower edge can be larger than what is left of the picture */
static void draw_block(unsigned char *output, unsigned long x, unsigned long y, unsigned int width, unsigned int height,
                       int stride, int bpp, BOOL inverted, fn_cvid_v1 cvid_v1, fn_cvid_v4 cvid_v4,
                       cvid_codebook *cb0, cvid_codebook *cb1, cvid_codebook *cb2, cvid_codebook *cb3)
{
    BOOL whole = x + 4 <= width && y + 4 <= height;
    unsigned long temp[4 * 4], row;
    unsigned char *block = (unsigned char *)temp, *frm = block, *limit = block;

    if (x >= width || y >= height) return;
    if (whole)
    {
        frm = output + get_addr(inverted, x, y, stride, bpp, height);
        limit = output;
    }
    if (cb1)
        cvid_v4(frm, limit, whole ? stride : 16, whole ? inverted : TRUE, cb0, cb1, cb2, cb3);
    else
        cvid_v1(frm, limit, whole ? stride : 16, whole ? inverted : TRUE, cb0);
    if (whole) return;
    for (row = 0; row < 4 && y + row < height; row++)
        memcpy(output + get_addr(inverted, x, y + row, stride, bpp, height), block + row * 16, min(4, width - x) * bpp);
}
#endif

/* ------------------------------------------------------------------------
 * This function decodes a buffer containing a Cinepak encoded frame.
 *
 * context - the context created by decode_cinepak_init().
 * buf - the input buffer to be decoded
 * size - the size of the input buffer
 * output - the output frame buffer (24 or 32 bit per pixel)
 * out_width - the width of the output frame
 * out_height - the height of the output frame
 * bit_per_pixel - the number of bits per pixel allocated to the output
 *   frame (only 24 or 32 bpp are supported)
 * inverted - if true the output frame is written top-down
 */
static void decode_cinepak(cinepak_info *cvinfo, unsigned char *buf, int size,
        unsigned char *output, unsigned int out_width, unsigned int out_height,
        unsigned int frm_stride, int bit_per_pixel, BOOL inverted)
{
    cvid_codebook *v4_codebook, *v1_codebook, *codebook = NULL;
    unsigned long x, y, y_bottom, cnum, strip_id, chunk_id,
                  x0, y0, x1, y1, ci, flag, mask;
    long top_size, chunk_size;
#ifndef __LIBERNT__
    unsigned char *frm_ptr;
#endif
#ifdef __LIBERNT__
    cvid_codebook unused;
    unsigned int i, cur_strip;
#else
    unsigned int i, cur_strip, addr;
#endif
    int d0, d1, d2, d3, bpp = 3;
    fn_cvid_v1 cvid_v1 = cvid_v1_24;
    fn_cvid_v4 cvid_v4 = cvid_v4_24;
    struct frame_header
    {
      unsigned char flags;
      unsigned long length;
      unsigned short width;
      unsigned short height;
      unsigned short strips;
    } frame;

    y = 0;
    y_bottom = 0;
    in_buffer = buf;
#ifdef __LIBERNT__
    in_end = buf + size;
#endif

    frame.flags = get_byte();
    frame.length = get_byte() << 16;
    frame.length |= get_byte() << 8;
    frame.length |= get_byte();

    switch(bit_per_pixel)
        {
        case 8:
            bpp = 1;
            cvid_v1 = cvid_v1_8;
            cvid_v4 = cvid_v4_8;
            break;
        case 15:
            bpp = 2;
            cvid_v1 = cvid_v1_15;
            cvid_v4 = cvid_v4_15;
            break;
        case 16:
            bpp = 2;
            cvid_v1 = cvid_v1_16;
            cvid_v4 = cvid_v4_16;
            break;
        case 24:
            bpp = 3;
            cvid_v1 = cvid_v1_24;
            cvid_v4 = cvid_v4_24;
            break;
        case 32:
            bpp = 4;
            cvid_v1 = cvid_v1_32;
            cvid_v4 = cvid_v4_32;
            break;
        }

#ifndef __LIBERNT__
    frm_ptr = output;
#endif

    if(frame.length != size)
        {
        if(frame.length & 0x01) frame.length++; /* AVIs tend to have a size mismatch */
        if(frame.length != size)
            {
            ERR("CVID: corruption %d (QT/AVI) != %ld (CV)\n", size, frame.length);
            /* return; */
            }
        }

    frame.width = get_word();
    frame.height = get_word();
    frame.strips = get_word();

    if(frame.strips > cvinfo->strip_num)
        {
        if(frame.strips >= MAX_STRIPS)
            {
            ERR("CVID: strip overflow (more than %d)\n", MAX_STRIPS);
            return;
            }

        for(i = cvinfo->strip_num; i < frame.strips; i++)
            {
#ifdef __LIBERNT__
            if((cvinfo->v4_codebook[i] = calloc(260, sizeof(cvid_codebook))) == NULL)
#else
            if((cvinfo->v4_codebook[i] = malloc(sizeof(cvid_codebook) * 260)) == NULL)
#endif
                {
                ERR("CVID: codebook v4 alloc err\n");
                return;
                }

#ifdef __LIBERNT__
            if((cvinfo->v1_codebook[i] = calloc(260, sizeof(cvid_codebook))) == NULL)
#else
            if((cvinfo->v1_codebook[i] = malloc(sizeof(cvid_codebook) * 260)) == NULL)
#endif
                {
                ERR("CVID: codebook v1 alloc err\n");
#ifdef __LIBERNT__
                free(cvinfo->v4_codebook[i]);
#endif
                return;
                }
#ifdef __LIBERNT__
            cvinfo->strip_num = i + 1;
#endif
            }
        }
#ifndef __LIBERNT__
    cvinfo->strip_num = frame.strips;
#endif

    TRACE("CVID: %ux%u, strips %u, length %lu\n",
          frame.width, frame.height, frame.strips, frame.length);

    for(cur_strip = 0; cur_strip < frame.strips; cur_strip++)
        {
        v4_codebook = cvinfo->v4_codebook[cur_strip];
        v1_codebook = cvinfo->v1_codebook[cur_strip];

        if((cur_strip > 0) && (!(frame.flags & 0x01)))
            {
            memcpy(cvinfo->v4_codebook[cur_strip], cvinfo->v4_codebook[cur_strip-1], 260 * sizeof(cvid_codebook));
            memcpy(cvinfo->v1_codebook[cur_strip], cvinfo->v1_codebook[cur_strip-1], 260 * sizeof(cvid_codebook));
            }

        strip_id = get_word();        /* 1000 = key strip, 1100 = iter strip */
        top_size = get_word();
        y0 = get_word();        /* FIXME: most of these are ignored at the moment */
        x0 = get_word();
        y1 = get_word();
        x1 = get_word();

        y_bottom += y1;
#ifdef __LIBERNT__
        if (y_bottom > out_height) y_bottom = out_height;
#endif
        top_size -= 12;
        x = 0;
        if(x1 != out_width)
            WARN("CVID: Warning x1 (%ld) != width (%d)\n", x1, out_width);

        TRACE("   %d) %04lx %04ld <%ld,%ld> <%ld,%ld> yt %ld\n",
              cur_strip, strip_id, top_size, x0, y0, x1, y1, y_bottom);

        while(top_size > 0)
            {
            chunk_id  = get_word();
            chunk_size = get_word();

            TRACE("        %04lx %04ld\n", chunk_id, chunk_size);
#ifdef __LIBERNT__
            if (chunk_size < 4) return;
#endif
            top_size -= chunk_size;
            chunk_size -= 4;

            switch(chunk_id)
                {
                    /* -------------------- Codebook Entries -------------------- */
                case 0x2000:
                case 0x2200:
                    codebook = (chunk_id == 0x2200 ? v1_codebook : v4_codebook);
                    cnum = chunk_size/6;
#ifdef __LIBERNT__
                    for(i = 0; i < cnum; i++) read_codebook(i < 256 ? codebook+i : &unused, 0);
#else
                    for(i = 0; i < cnum; i++) read_codebook(codebook+i, 0);
#endif
                    break;

                case 0x2400:
                case 0x2600:        /* 8 bit per pixel */
                    codebook = (chunk_id == 0x2600 ? v1_codebook : v4_codebook);
                    cnum = chunk_size/4;
#ifdef __LIBERNT__
                    for(i = 0; i < cnum; i++) read_codebook(i < 256 ? codebook+i : &unused, 1);
#else
                    for(i = 0; i < cnum; i++) read_codebook(codebook+i, 1);
#endif
                    break;

                case 0x2100:
                case 0x2300:
                    codebook = (chunk_id == 0x2300 ? v1_codebook : v4_codebook);

                    ci = 0;
                    while(chunk_size > 0)
                        {
                        flag = get_long();
                        chunk_size -= 4;

                        for(i = 0; i < 32; i++)
                            {
                            if(flag & 0x80000000)
                                {
                                chunk_size -= 6;
#ifdef __LIBERNT__
                                read_codebook(ci < 256 ? codebook+ci : &unused, 0);
#else
                                read_codebook(codebook+ci, 0);
#endif
                                }

                            ci++;
                            flag <<= 1;
                            }
                        }
                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;

                case 0x2500:
                case 0x2700:        /* 8 bit per pixel */
                    codebook = (chunk_id == 0x2700 ? v1_codebook : v4_codebook);

                    ci = 0;
                    while(chunk_size > 0)
                        {
                        flag = get_long();
                        chunk_size -= 4;

                        for(i = 0; i < 32; i++)
                            {
                            if(flag & 0x80000000)
                                {
                                chunk_size -= 4;
#ifdef __LIBERNT__
                                read_codebook(ci < 256 ? codebook+ci : &unused, 1);
#else
                                read_codebook(codebook+ci, 1);
#endif
                                }

                            ci++;
                            flag <<= 1;
                            }
                        }
                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;

                    /* -------------------- Frame -------------------- */
                case 0x3000:
                    while((chunk_size > 0) && (y < y_bottom))
                        {
                        flag = get_long();
                        chunk_size -= 4;

                        for(i = 0; i < 32; i++)
                            {
                            if(y >= y_bottom) break;
                            if(flag & 0x80000000)    /* 4 bytes per block */
                                {
                                d0 = get_byte();
                                d1 = get_byte();
                                d2 = get_byte();
                                d3 = get_byte();
                                chunk_size -= 4;

#ifdef __LIBERNT__
                                draw_block(output, x, y, out_width, out_height, frm_stride, bpp, inverted, cvid_v1, cvid_v4,
                                           v4_codebook+d0, v4_codebook+d1, v4_codebook+d2, v4_codebook+d3);
#else
                                addr = get_addr(inverted, x, y, frm_stride, bpp, out_height);
                                cvid_v4(frm_ptr + addr, output, frm_stride, inverted, v4_codebook+d0, v4_codebook+d1, v4_codebook+d2, v4_codebook+d3);
#endif
                                }
                            else        /* 1 byte per block */
                                {
#ifdef __LIBERNT__
                                draw_block(output, x, y, out_width, out_height, frm_stride, bpp, inverted, cvid_v1, cvid_v4,
                                           v1_codebook + get_byte(), NULL, NULL, NULL);
#else
                                addr = get_addr(inverted, x, y, frm_stride, bpp, out_height);
                                cvid_v1(frm_ptr + addr, output, frm_stride, inverted, v1_codebook + get_byte());
#endif

                                chunk_size--;
                                }

                            x += 4;
                            if(x >= out_width)
                                {
                                x = 0;
                                y += 4;
                                }
                            flag <<= 1;
                            }
                        }
                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;

                case 0x3100:
                    while((chunk_size > 0) && (y < y_bottom))
                        {
                            /* ---- flag bits: 0 = SKIP, 10 = V1, 11 = V4 ---- */
                        flag = get_long();
                        chunk_size -= 4;
                        mask = 0x80000000;

                        while((mask) && (y < y_bottom))
                            {
                            if(flag & mask)
                                {
                                if(mask == 1)
                                    {
                                    if(chunk_size < 0) break;
                                    flag = get_long();
                                    chunk_size -= 4;
                                    mask = 0x80000000;
                                    }
                                else mask >>= 1;

                                if(flag & mask)        /* V4 */
                                    {
                                    d0 = get_byte();
                                    d1 = get_byte();
                                    d2 = get_byte();
                                    d3 = get_byte();
                                    chunk_size -= 4;

#ifdef __LIBERNT__
                                    draw_block(output, x, y, out_width, out_height, frm_stride, bpp, inverted, cvid_v1, cvid_v4,
                                               v4_codebook+d0, v4_codebook+d1, v4_codebook+d2, v4_codebook+d3);
#else
                                    addr = get_addr(inverted, x, y, frm_stride, bpp, out_height);
                                    cvid_v4(frm_ptr + addr, output, frm_stride, inverted, v4_codebook+d0, v4_codebook+d1, v4_codebook+d2, v4_codebook+d3);
#endif
                                    }
                                else        /* V1 */
                                    {
                                    chunk_size--;

#ifdef __LIBERNT__
                                    draw_block(output, x, y, out_width, out_height, frm_stride, bpp, inverted, cvid_v1, cvid_v4,
                                               v1_codebook + get_byte(), NULL, NULL, NULL);
#else
                                    addr = get_addr(inverted, x, y, frm_stride, bpp, out_height);
                                    cvid_v1(frm_ptr + addr, output, frm_stride, inverted, v1_codebook + get_byte());
#endif
                                    }
                                }        /* else SKIP */

                            mask >>= 1;
                            x += 4;
                            if(x >= out_width)
                                {
                                x = 0;
                                y += 4;
                                }
                            }
                        }

                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;

                case 0x3200:        /* each byte is a V1 codebook */
                    while((chunk_size > 0) && (y < y_bottom))
                        {
#ifdef __LIBERNT__
                        draw_block(output, x, y, out_width, out_height, frm_stride, bpp, inverted, cvid_v1, cvid_v4,
                                   v1_codebook + get_byte(), NULL, NULL, NULL);
#else
                        addr = get_addr(inverted, x, y, frm_stride, bpp, out_height);
                        cvid_v1(frm_ptr + addr, output, frm_stride, inverted, v1_codebook + get_byte());
#endif

                        chunk_size--;
                        x += 4;
                        if(x >= out_width)
                            {
                            x = 0;
                            y += 4;
                            }
                        }
                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;

                default:
                    ERR("CVID: unknown chunk_id %08lx\n", chunk_id);
                    while(chunk_size > 0) { skip_byte(); chunk_size--; }
                    break;
                }
            }
        }

    if(frame.length != size)
        {
        if(frame.length & 0x01) frame.length++; /* AVIs tend to have a size mismatch */
        if(frame.length != size)
            {
            long xlen;
            skip_byte();
            xlen = get_byte() << 16;
            xlen |= get_byte() << 8;
            xlen |= get_byte(); /* Read Len */
            WARN("CVID: END INFO chunk size %d cvid size1 %ld cvid size2 %ld\n",
                  size, frame.length, xlen);
            }
        }
}

static void ICCVID_dump_BITMAPINFO(const BITMAPINFO * bmi)
{
    TRACE(
        "planes = %d\n"
        "bpp    = %d\n"
        "height = %ld\n"
        "width  = %ld\n"
        "compr  = %s\n",
        bmi->bmiHeader.biPlanes,
        bmi->bmiHeader.biBitCount,
        bmi->bmiHeader.biHeight,
        bmi->bmiHeader.biWidth,
        debugstr_fourcc(bmi->bmiHeader.biCompression));
}

static int ICCVID_CheckMask(const RGBQUAD bmiColors[3], COLORREF redMask, COLORREF blueMask, COLORREF greenMask)
{
    COLORREF realRedMask = MAKECOLOUR32(bmiColors[0].rgbRed, bmiColors[0].rgbGreen, bmiColors[0].rgbBlue);
    COLORREF realBlueMask = MAKECOLOUR32(bmiColors[1].rgbRed, bmiColors[1].rgbGreen, bmiColors[1].rgbBlue);
    COLORREF realGreenMask = MAKECOLOUR32(bmiColors[2].rgbRed, bmiColors[2].rgbGreen, bmiColors[2].rgbBlue);

    TRACE("\nbmiColors[0] = 0x%08lx\nbmiColors[1] = 0x%08lx\nbmiColors[2] = 0x%08lx\n",
        realRedMask, realBlueMask, realGreenMask);
        
    if ((realRedMask == redMask) &&
        (realBlueMask == blueMask) &&
        (realGreenMask == greenMask))
        return TRUE;
    return FALSE;
}

static LRESULT decompress_query( ICCVID_Info *info, const ICDECOMPRESSEX *params )
{
    const BITMAPINFO *in = (BITMAPINFO *)params->lpbiSrc, *out = (BITMAPINFO *)params->lpbiDst;

    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return ICERR_BADPARAM;

    TRACE("in: ");
    ICCVID_dump_BITMAPINFO(in);
    TRACE( "in offset (%d,%d), size %dx%d\n", params->xSrc, params->ySrc, params->dxSrc, params->dySrc );

    if( in->bmiHeader.biCompression != ICCVID_MAGIC )
        return ICERR_BADFORMAT;

    if (params->xSrc || params->ySrc || params->dxSrc != in->bmiHeader.biWidth
            || params->dySrc != in->bmiHeader.biHeight)
    {
        TRACE("nontrivial source rect\n");
        return ICERR_BADPARAM;
    }

    if( out )
    {
        TRACE("out: ");
        ICCVID_dump_BITMAPINFO(out);
        TRACE( "out offset (%d,%d), size %dx%d\n", params->xDst, params->yDst, params->dxDst, params->dyDst );

        if (in->bmiHeader.biWidth != params->dxDst || in->bmiHeader.biHeight != params->dyDst)
            return ICERR_BADFORMAT;

        if (out->bmiHeader.biPlanes != 1)
            return ICERR_BADFORMAT;

        switch( out->bmiHeader.biCompression )
        {
        case BI_RGB:
            if ( out->bmiHeader.biBitCount == 8 || out->bmiHeader.biBitCount == 16
                    || out->bmiHeader.biBitCount == 24 || out->bmiHeader.biBitCount == 32 )
                return ICERR_OK;
            break;
        case BI_BITFIELDS:
            if ( out->bmiHeader.biBitCount == 16 && ICCVID_CheckMask(out->bmiColors, 0x7C00, 0x03E0, 0x001F) )
                return ICERR_OK;
            if ( out->bmiHeader.biBitCount == 16 && ICCVID_CheckMask(out->bmiColors, 0xF800, 0x07E0, 0x001F) )
                return ICERR_OK;
            break;
        }
        TRACE("unsupported output format\n");
        return ICERR_BADFORMAT;
    }

    return ICERR_OK;
}

static LRESULT ICCVID_DecompressGetFormat( ICCVID_Info *info, LPBITMAPINFO in, LPBITMAPINFO out )
{
    DWORD size;

    TRACE("ICM_DECOMPRESS_GETFORMAT %p %p %p\n", info, in, out);

    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return ICERR_BADPARAM;

    size = in->bmiHeader.biSize;
    if (in->bmiHeader.biBitCount <= 8)
        size += in->bmiHeader.biClrUsed * sizeof(RGBQUAD);

    if( out )
    {
        memset( &out->bmiHeader, 0, sizeof(out->bmiHeader) );
        out->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        out->bmiHeader.biWidth = in->bmiHeader.biWidth;
        out->bmiHeader.biHeight = in->bmiHeader.biHeight;
        out->bmiHeader.biPlanes = 1;
        out->bmiHeader.biBitCount = 24;
        out->bmiHeader.biCompression = BI_RGB;
        out->bmiHeader.biSizeImage = get_stride(in->bmiHeader.biWidth, 24) * in->bmiHeader.biHeight;
        return ICERR_OK;
    }
    return size;
}

static LRESULT ICCVID_DecompressGetPalette( ICCVID_Info *info, LPBITMAPINFO out )
{
    TRACE("ICM_DECOMPRESS_GET_PALETTE %p %p\n", info, out);

    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return ICERR_BADPARAM;
    /* TODO: a NULL output format is not handled. */
    if (!out)
        return ICERR_UNSUPPORTED;

    memcpy( out->bmiColors, cvid8_palette, sizeof(cvid8_palette) );
    out->bmiHeader.biClrUsed = ARRAY_SIZE(cvid8_palette);
    return ICERR_OK;
}

static LRESULT decompress_begin( ICCVID_Info *info, ICDECOMPRESSEX *params )
{
    const BITMAPINFO *in = (BITMAPINFO *)params->lpbiSrc, *out = (BITMAPINFO *)params->lpbiDst;

    TRACE( "info %p, in %p, out %p.\n", info, in, out );

    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return ICERR_BADPARAM;

    info->bits_per_pixel = out->bmiHeader.biBitCount;

    if (info->bits_per_pixel == 16)
    {
        if ( out->bmiHeader.biCompression == BI_BITFIELDS )
        {
            if ( ICCVID_CheckMask(out->bmiColors, 0x7C00, 0x03E0, 0x001F) )
                info->bits_per_pixel = 15;
            else if ( ICCVID_CheckMask(out->bmiColors, 0xF800, 0x07E0, 0x001F) )
                info->bits_per_pixel = 16;
            else
            {
                TRACE("unsupported output bit field(s) for 16-bit colors\n");
                return ICERR_UNSUPPORTED;
            }
        }
        else
            info->bits_per_pixel = 15;
    }

    TRACE("bit_per_pixel = %d\n", info->bits_per_pixel);

    if( info->cvinfo )
        free_cvinfo( info->cvinfo );
#ifdef __LIBERNT__
    AcquireSRWLockExclusive( &decode_lock );
#endif
    info->cvinfo = decode_cinepak_init();
#ifdef __LIBERNT__
    ReleaseSRWLockExclusive( &decode_lock );
#endif

    return ICERR_OK;
}

static LRESULT decompress( ICCVID_Info *info, ICDECOMPRESSEX *params )
{
    unsigned int stride = get_stride( params->lpbiDst->biWidth, params->lpbiDst->biBitCount );
    unsigned char *dst = params->lpDst;

    TRACE( "info %p, params %p.\n", info, params );

    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return ICERR_BADPARAM;
    if (info->cvinfo==NULL)
    {
        ERR("ICM_DECOMPRESS sent after ICM_DECOMPRESS_END\n");
        return ICERR_BADPARAM;
    }

    dst += params->yDst * stride;
    dst += params->xDst * params->lpbiDst->biBitCount / 8;

#ifdef __LIBERNT__
    if (!params->lpbiSrc->biSizeImage) return ICERR_ERROR;

    AcquireSRWLockExclusive( &decode_lock );
#endif
    decode_cinepak( info->cvinfo, params->lpSrc, params->lpbiSrc->biSizeImage, dst,
            params->dxDst, params->dyDst, stride, info->bits_per_pixel, params->lpbiDst->biHeight < 0 );
#ifdef __LIBERNT__
    ReleaseSRWLockExclusive( &decode_lock );
#endif

    return ICERR_OK;
}

static LRESULT ICCVID_Close( ICCVID_Info *info )
{
    if( (info==NULL) || (info->dwMagic!=ICCVID_MAGIC) )
        return 0;
    if( info->cvinfo )
        free_cvinfo( info->cvinfo );
    free( info );
    return 1;
}

static LRESULT ICCVID_GetInfo( ICCVID_Info *info, ICINFO *icinfo, DWORD dwSize )
{
    if (!icinfo) return sizeof(ICINFO);
    if (dwSize < sizeof(ICINFO)) return 0;

    icinfo->dwSize = sizeof(ICINFO);
    icinfo->fccType = ICTYPE_VIDEO;
    icinfo->fccHandler = info ? info->dwMagic : ICCVID_MAGIC;
    icinfo->dwFlags = VIDCF_QUALITY | VIDCF_CRUNCH | VIDCF_TEMPORAL | VIDCF_COMPRESSFRAMES | VIDCF_FASTTEMPORALC;
    icinfo->dwVersion = 0x10000;
    icinfo->dwVersionICM = ICVERSION;

    LoadStringW(ICCVID_hModule, IDS_NAME, icinfo->szName, ARRAY_SIZE(icinfo->szName));
    LoadStringW(ICCVID_hModule, IDS_DESCRIPTION, icinfo->szDescription, ARRAY_SIZE(icinfo->szDescription));
    /* msvfw32 will fill icinfo->szDriver for us */

    return sizeof(ICINFO);
}

static LRESULT ICCVID_DecompressEnd( ICCVID_Info *info )
{
    if( info->cvinfo )
    {
        free_cvinfo( info->cvinfo );
        info->cvinfo = NULL;
    }
    return ICERR_OK;
}

static void fill_decompressex_params( ICDECOMPRESSEX *params,
        BITMAPINFOHEADER *src, BITMAPINFOHEADER *dst )
{
    memset( params, 0, sizeof(*params) );
    params->lpbiSrc = src;
    params->lpbiDst = dst;
    params->dxSrc = src->biWidth;
    params->dySrc = src->biHeight;
    if (dst)
    {
        params->dxDst = dst->biWidth;
        params->dyDst = abs(dst->biHeight);
    }
}

LRESULT WINAPI ICCVID_DriverProc( DWORD_PTR dwDriverId, HDRVR hdrvr, UINT msg,
                                  LPARAM lParam1, LPARAM lParam2)
{
    ICCVID_Info *info = (ICCVID_Info *) dwDriverId;

    TRACE("%Id %p %d %Id %Id\n", dwDriverId, hdrvr, msg, lParam1, lParam2);

    switch( msg )
    {
    case DRV_LOAD:
        TRACE("Loaded\n");
        return 1;
    case DRV_ENABLE:
        return 0;
    case DRV_DISABLE:
        return 0;
    case DRV_FREE:
        return 0;

    case DRV_OPEN:
    {
        ICINFO *icinfo = (ICINFO *)lParam2;

        TRACE("Opened\n");

        if (icinfo && compare_fourcc(icinfo->fccType, ICTYPE_VIDEO)) return 0;

        info = malloc(sizeof(ICCVID_Info));
        if( info )
        {
            info->dwMagic = ICCVID_MAGIC;
            info->cvinfo = NULL;
        }
        return (LRESULT) info;
    }

    case DRV_CLOSE:
        return ICCVID_Close( info );

    case ICM_GETINFO:
        return ICCVID_GetInfo( info, (ICINFO *)lParam1, (DWORD)lParam2 );

    case ICM_DECOMPRESS_QUERY:
    {
        ICDECOMPRESSEX params;

        fill_decompressex_params( &params, (BITMAPINFOHEADER *)lParam1, (BITMAPINFOHEADER *)lParam2 );
        return decompress_query( info, &params );
    }

    case ICM_DECOMPRESSEX_QUERY:
        return decompress_query( info, (ICDECOMPRESSEX *)lParam1 );

    case ICM_DECOMPRESS_GET_FORMAT:
        return ICCVID_DecompressGetFormat( info, (LPBITMAPINFO) lParam1,
                                       (LPBITMAPINFO) lParam2 );
    case ICM_DECOMPRESS_GET_PALETTE:
        return ICCVID_DecompressGetPalette( info, (LPBITMAPINFO) lParam2 );

    case ICM_DECOMPRESS_BEGIN:
    {
        ICDECOMPRESSEX params;

        fill_decompressex_params( &params, (BITMAPINFOHEADER *)lParam1, (BITMAPINFOHEADER *)lParam2 );
        return decompress_begin( info, &params );
    }

    case ICM_DECOMPRESSEX_BEGIN:
        return decompress_begin( info, (ICDECOMPRESSEX *)lParam1 );

    case ICM_DECOMPRESS:
    {
        const ICDECOMPRESS *params = (ICDECOMPRESS *)lParam1;
        ICDECOMPRESSEX ex_params;

        fill_decompressex_params( &ex_params, params->lpbiInput, params->lpbiOutput );
        ex_params.dwFlags = params->dwFlags;
        ex_params.lpSrc = params->lpInput;
        ex_params.lpDst = params->lpOutput;
        return decompress( info, &ex_params );
    }

    case ICM_DECOMPRESSEX:
        return decompress( info, (ICDECOMPRESSEX *)lParam1 );

    case ICM_DECOMPRESS_END:
    case ICM_DECOMPRESSEX_END:
        return ICCVID_DecompressEnd( info );

    case ICM_COMPRESS_QUERY:
        FIXME("compression not implemented\n");
        return ICERR_BADFORMAT;

    case ICM_CONFIGURE:
        return ICERR_UNSUPPORTED;

    default:
        FIXME("Unknown message: %04x %Id %Id\n", msg, lParam1, lParam2);
    }
    return ICERR_UNSUPPORTED;
}

BOOL WINAPI DllMain(HINSTANCE hModule, DWORD dwReason, LPVOID lpReserved)
{
    TRACE("(%p,%ld,%p)\n", hModule, dwReason, lpReserved);

    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);
        ICCVID_hModule = hModule;
        break;
    }
    return TRUE;
}
