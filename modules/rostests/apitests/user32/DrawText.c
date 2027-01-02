/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1+ (https://spdx.org/licenses/LGPL-2.1+)
 * PURPOSE:     Test for DrawText
 * COPYRIGHT:   Copyright 2019-2020 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include "precomp.h"

typedef struct YY
{
    LONG top;
    LONG bottom;
} YY;

typedef struct TEST_ENTRY
{
    INT line;
    UINT uFormat;
    LPCSTR pszText;
    INT ret;
    LONG font_height;
    RECT input;
    YY output;
} TEST_ENTRY;

#define DT_1 (DT_CALCRECT | DT_SINGLELINE | DT_LEFT | DT_TOP)
#define DT_2 (DT_CALCRECT | DT_SINGLELINE | DT_LEFT | DT_VCENTER)
#define DT_3 (DT_CALCRECT | DT_LEFT | DT_TOP)
#define DT_4 (DT_CALCRECT | DT_LEFT | DT_VCENTER)
#define DT_5 (DT_CALCRECT | DT_LEFT | DT_TOP | DT_EDITCONTROL)

#define DT_6 (DT_SINGLELINE | DT_LEFT | DT_TOP)
#define DT_7 (DT_SINGLELINE | DT_LEFT | DT_VCENTER)
#define DT_8 (DT_LEFT | DT_TOP)
#define DT_9 (DT_LEFT | DT_VCENTER)
#define DT_10 (DT_LEFT | DT_TOP | DT_EDITCONTROL)

static const TEST_ENTRY s_entries[] =
{
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, -2 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, -1 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 0 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 1 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 2 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 3 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 4 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 5 }, { 0, 12 } },
    { __LINE__, DT_1, "ABCabc123g", 12, -10, { 0, 0, 0, 6 }, { 0, 12 } },

    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, -2 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, -1 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 0 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 1 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 2 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 3 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 4 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 5 }, { 0, 13 } },
    { __LINE__, DT_1, "ABCabc123g", 13, -11, { 0, 0, 0, 6 }, { 0, 13 } },

    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, -2 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, -1 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 0 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 1 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 2 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 3 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 4 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 5 }, { 0, 14 } },
    { __LINE__, DT_1, "ABCabc123g", 14, -12, { 0, 0, 0, 6 }, { 0, 14 } },

    { __LINE__, DT_2, "ABCabc123g", 5, -10, { 0, 0, 0, -2 }, { 0, 5 } },
    { __LINE__, DT_2, "ABCabc123g", 6, -10, { 0, 0, 0, -1 }, { 0, 6 } },
    { __LINE__, DT_2, "ABCabc123g", 6, -10, { 0, 0, 0, 0 }, { 0, 6 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -10, { 0, 0, 0, 1 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -10, { 0, 0, 0, 2 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -10, { 0, 0, 0, 3 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -10, { 0, 0, 0, 4 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -10, { 0, 0, 0, 5 }, { 0, 9 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -10, { 0, 0, 0, 6 }, { 0, 9 } },

    { __LINE__, DT_2, "ABCabc123g", 6, -11, { 0, 0, 0, -2 }, { 0, 6 } },
    { __LINE__, DT_2, "ABCabc123g", 6, -11, { 0, 0, 0, -1 }, { 0, 6 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -11, { 0, 0, 0, 0 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -11, { 0, 0, 0, 1 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -11, { 0, 0, 0, 2 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -11, { 0, 0, 0, 3 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -11, { 0, 0, 0, 4 }, { 0, 9 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -11, { 0, 0, 0, 5 }, { 0, 9 } },
    { __LINE__, DT_2, "ABCabc123g", 10, -11, { 0, 0, 0, 6 }, { 0, 10 } },

    { __LINE__, DT_2, "ABCabc123g", 6, -12, { 0, 0, 0, -2 }, { 0, 6 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -12, { 0, 0, 0, -1 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 7, -12, { 0, 0, 0, 0 }, { 0, 7 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -12, { 0, 0, 0, 1 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 8, -12, { 0, 0, 0, 2 }, { 0, 8 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -12, { 0, 0, 0, 3 }, { 0, 9 } },
    { __LINE__, DT_2, "ABCabc123g", 9, -12, { 0, 0, 0, 4 }, { 0, 9 } },
    { __LINE__, DT_2, "ABCabc123g", 10, -12, { 0, 0, 0, 5 }, { 0, 10 } },
    { __LINE__, DT_2, "ABCabc123g", 10, -12, { 0, 0, 0, 6 }, { 0, 10 } },

    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, -2 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, -1 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 0 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 1 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 2 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 3 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 4 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 5 }, { 0, 24 } },
    { __LINE__, DT_3, "ABCabc\n123g", 24, -10, { 0, 0, 0, 6 }, { 0, 24 } },

    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, -2 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, -1 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 0 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 1 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 2 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 3 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 4 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 5 }, { 0, 26 } },
    { __LINE__, DT_3, "ABCabc\n123g", 26, -11, { 0, 0, 0, 6 }, { 0, 26 } },

    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, -2 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, -1 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 0 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 1 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 2 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 3 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 4 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 5 }, { 0, 28 } },
    { __LINE__, DT_3, "ABCabc\n123g", 28, -12, { 0, 0, 0, 6 }, { 0, 28 } },

    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, -2 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, -1 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 0 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 1 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 2 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 3 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 4 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 5 }, { 0, 24 } },
    { __LINE__, DT_4, "ABCabc\n123g", 24, -10, { 0, 0, 0, 6 }, { 0, 24 } },

    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, -2 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, -1 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 0 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 1 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 2 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 3 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 4 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 5 }, { 0, 26 } },
    { __LINE__, DT_4, "ABCabc\n123g", 26, -11, { 0, 0, 0, 6 }, { 0, 26 } },

    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, -2 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, -1 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 0 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 1 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 2 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 3 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 4 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 5 }, { 0, 28 } },
    { __LINE__, DT_4, "ABCabc\n123g", 28, -12, { 0, 0, 0, 6 }, { 0, 28 } },

    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, -2 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, -1 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 0 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 1 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 2 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 3 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 4 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 5 }, { 0, 24 } },
    { __LINE__, DT_5, "ABCabc\n123g", 24, -10, { 0, 0, 0, 6 }, { 0, 24 } },

    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, -2 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, -1 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 0 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 1 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 2 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 3 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 4 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 5 }, { 0, 26 } },
    { __LINE__, DT_5, "ABCabc\n123g", 26, -11, { 0, 0, 0, 6 }, { 0, 26 } },

    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, -2 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, -1 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 0 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 1 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 2 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 3 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 4 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 5 }, { 0, 28 } },
    { __LINE__, DT_5, "ABCabc\n123g", 28, -12, { 0, 0, 0, 6 }, { 0, 28 } },

    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_6, "ABCabc123g", 10, -8, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_6, "ABCabc123g", 11, -9, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_6, "ABCabc123g", 12, -10, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_7, "ABCabc123g", 11, -8, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_7, "ABCabc123g", 11, -8, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_7, "ABCabc123g", 12, -8, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_7, "ABCabc123g", 12, -8, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -8, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -8, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -8, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -8, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_7, "ABCabc123g", 15, -8, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_7, "ABCabc123g", 11, -9, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_7, "ABCabc123g", 12, -9, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_7, "ABCabc123g", 12, -9, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -9, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -9, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -9, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -9, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_7, "ABCabc123g", 15, -9, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_7, "ABCabc123g", 15, -9, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_7, "ABCabc123g", 12, -10, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_7, "ABCabc123g", 12, -10, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -10, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_7, "ABCabc123g", 13, -10, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -10, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_7, "ABCabc123g", 14, -10, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_7, "ABCabc123g", 15, -10, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_7, "ABCabc123g", 15, -10, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_7, "ABCabc123g", 16, -10, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 - 1 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 0 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 1 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 2 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 3 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 4 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 5 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 6 }, { 1, 12 } },

    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 0 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 1 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 2 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 3 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 4 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 5 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 6 }, { 1, 13 } },

    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 2 }, { 1, 15 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 3 }, { 1, 15 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 4 }, { 1, 15 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 5 }, { 1, 15 } },
    { __LINE__, DT_8, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 6 }, { 1, 15 } },

    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 - 1 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 0 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 1 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 2 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 3 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 4 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 5 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 6 }, { 1, 12 } },

    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 0 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 1 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 2 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 3 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 4 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 5 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 22, -9, { 0, 1, 30, 15 + 6 }, { 1, 13 } },

    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 2 }, { 1, 15 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 3 }, { 1, 15 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 4 }, { 1, 15 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 5 }, { 1, 15 } },
    { __LINE__, DT_9, "ABCabc\n123g", 24, -10, { 0, 1, 30, 15 + 6 }, { 1, 15 } },

    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_10, "ABCabc\n123g", 10, -8, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_10, "ABCabc\n123g", 20, -8, { 0, 1, 30, 15 + 6 }, { 1, 12 } },

    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_10, "ABCabc\n123g", 11, -9, { 0, 1, 30, 15 + 6 }, { 1, 20 } },

    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 - 2 }, { 1, 12 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 - 1 }, { 1, 13 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 0 }, { 1, 14 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 1 }, { 1, 15 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 2 }, { 1, 16 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 3 }, { 1, 17 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 4 }, { 1, 18 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 5 }, { 1, 19 } },
    { __LINE__, DT_10, "ABCabc\n123g", 12, -10, { 0, 1, 30, 15 + 6 }, { 1, 20 } },
};

static void DoEntry(HDC hdc, const TEST_ENTRY *pEntry)
{
    RECT rc;
    INT ret;
    HFONT hFont;
    HGDIOBJ hFontOld;
    LONG x, y, yMin, yMax;
    LOGFONTW lf = { pEntry->font_height };
    lstrcpyW(lf.lfFaceName, L"Tahoma");

    hFont = CreateFontIndirectW(&lf);
    ok(hFont != NULL, "hFont is NULL\n");

    hFontOld = SelectObject(hdc, hFont);
    {
        rc = pEntry->input;

        if (!(pEntry->uFormat & DT_CALCRECT))
            FillRect(hdc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));

        ret = DrawTextA(hdc, pEntry->pszText, -1, &rc, pEntry->uFormat);
        ok(ret == pEntry->ret,
           "Line %d: ret %d vs %d\n", pEntry->line, ret, pEntry->ret);

        if (!(pEntry->uFormat & DT_CALCRECT))
        {
            yMin = rc.bottom;
            yMax = rc.top;
            for (y = rc.top; y < rc.bottom; ++y)
            {
                BOOL bNonWhiteFound = FALSE;
                for (x = rc.left; x < rc.right; ++x)
                {
                    if (GetPixel(hdc, x, y) != RGB(255, 255, 255))
                    {
                        bNonWhiteFound = TRUE;
                        break;
                    }
                }
                if (!bNonWhiteFound)
                {
                    if (yMin > y)
                        yMin = y;
                    if (yMax < y)
                        yMax = y;
                }
            }
            rc.top = yMin;
            rc.bottom = yMax;
        }

        ok(rc.top == pEntry->output.top,
           "Line %d: top %ld vs %ld\n", pEntry->line, rc.top, pEntry->output.top);

        ok(rc.bottom == pEntry->output.bottom,
           "Line %d: bottom %ld vs %ld\n", pEntry->line, rc.bottom, pEntry->output.bottom);
    }
    SelectObject(hdc, hFontOld);
    DeleteObject(hFont);
}

typedef struct LENGTH_ENTRY
{
    INT line;
    UINT uFormat;
    LPCWSTR pszText;
    LPCWSTR pszWidth;
    INT cLines;
    UINT cchDrawn;
} LENGTH_ENTRY;

static const LENGTH_ENTRY s_length_entries[] =
{
    { __LINE__, DT_WORDBREAK, L"aaa bbb", L"aaa b", 1, 4 },
    { __LINE__, DT_WORDBREAK, L"aaa bbb", L"aaa b", 2, 7 },
    { __LINE__, DT_WORDBREAK, L"aaa bbb ccc", L"aaa b", 2, 8 },
    { __LINE__, DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS | DT_EXTERNALLEADING | DT_BOTTOM,
      L"aaa bbb", L"aaa b", 1, 4 },
    { __LINE__, DT_WORDBREAK | DT_NOCLIP, L"aaa bbb", L"aaa b", 1, 7 },
    { __LINE__, DT_WORDBREAK | DT_CALCRECT, L"aaa bbb", L"aaa b", 1, 7 },
    { __LINE__, DT_WORDBREAK | DT_EDITCONTROL, L"aaa bbb", L"aaa b", 1, 4 },
    { __LINE__, DT_LEFT, L"aaa\nbbb\nccc", L"aaaaaa", 1, 4 },
    { __LINE__, DT_LEFT, L"aaa\nbbb\nccc", L"aaaaaa", 2, 8 },
    { __LINE__, DT_LEFT, L"aaa\nbbb\nccc", L"aaaaaa", 3, 11 },
    { __LINE__, DT_LEFT, L"aaa\r\nbbb", L"aaaaaa", 1, 5 },
    { __LINE__, DT_LEFT, L"aaa\n", L"aaaaaa", 1, 4 },
    { __LINE__, DT_LEFT | DT_CALCRECT, L"aaa\nbbb\nccc", L"aaaaaa", 1, 11 },
    { __LINE__, DT_LEFT, L"&aa\nbbb", L"aaaaaa", 1, 4 },
    { __LINE__, DT_LEFT | DT_NOPREFIX, L"&aa\nbbb", L"aaaaaa", 1, 4 },
    { __LINE__, DT_SINGLELINE, L"aaa bbb", L"aaa bbb", 1, 7 },
    { __LINE__, DT_SINGLELINE, L"&aa bbb", L"aaa bbb", 1, 7 },
    { __LINE__, DT_SINGLELINE | DT_EXPANDTABS, L"a\tb\tc", L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 1, 5 },
    { __LINE__, DT_SINGLELINE | DT_EXPANDTABS | DT_CALCRECT, L"a\tb\tc", L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 1, 5 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAAAAAAAAAA", 1, 12 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAAAAAAAAAA", 1, 12 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAAAAAA", 1, 8 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"AAA BBBBBB CC", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"AAA BBBBBB CC", L"AAA BBBBBB CC", 1, 13 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_MODIFYSTRING, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_WORD_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_WORD_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT, L"&AAAAAAAAAA", L"AAAA", 1, 5 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_CALCRECT | DT_NOPREFIX, L"&AAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_CALCRECT,
      L"C:\\abcdef\\ghij.txt", L"AAAAAAAAAAAA", 1, 12 },
    { __LINE__, DT_SINGLELINE | DT_PATH_ELLIPSIS, L"C:\\abcdef\\ghij.txt", L"AAAAAAAAAAAA", 1, 12 },
    { __LINE__, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAA", 1, 12 },
    { __LINE__, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_END_ELLIPSIS | DT_CALCRECT,
      L"C:\\abcdef\\ghij.txt", L"AAAAAAAA", 1, 8 },
    { __LINE__, DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 2, 12 },
    { __LINE__, DT_END_ELLIPSIS | DT_CALCRECT, L"AAAAAAAAAAAA", L"AAAA", 1, 12 },
    { __LINE__, DT_END_ELLIPSIS, L"AAAAAAAA\nBBBBBBBB", L"AAAA", 2, 13 },
    { __LINE__, DT_WORD_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 12 },
    { __LINE__, DT_WORDBREAK | DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS, L"AAAAAAAAAAAA", L"AAAA", 1, 4 },
    { __LINE__, DT_PATH_ELLIPSIS, L"C:\\abcdef\\ghij.txt", L"AAAAAAAAAAAA", 1, 12 },
    { __LINE__, DT_PATH_ELLIPSIS | DT_CALCRECT, L"C:\\abcdef\\ghij.txt", L"AAAAAAAAAAAA", 1, 18 },
    { __LINE__, DT_SINGLELINE | DT_PATH_ELLIPSIS | DT_CALCRECT, L"/usr/lib/x.txt", L"AAAA", 1, 14 },
    { __LINE__, DT_SINGLELINE | DT_END_ELLIPSIS | DT_EXPANDTABS,
      L"A\tBBBBBB\tCCCC", L"AAAAAAAAAAAAAAAAAAAAAAAA", 1, 13 },
    { __LINE__, DT_END_ELLIPSIS, L"AAAAAAAAAAAA\n", L"AAAAAAAAAAAAAAAAAAAAAAAA", 1, 13 },
    { __LINE__, DT_WORDBREAK, L"AAA BBB\tCCCC", L"AAAAAAAAAA", 1, 8 },
    { __LINE__, DT_WORDBREAK | DT_EDITCONTROL, L"AAA BBB\tCCCC", L"AAAAAAAAAA", 1, 8 },
    { __LINE__, DT_WORDBREAK, L"AAAAAA\tBB CC", L"AAAA", 1, 7 },
    { __LINE__, DT_LEFT, L"", L"AAAA", 1, 0 },
    { __LINE__, DT_SINGLELINE | DT_CALCRECT, L"", L"AAAA", 1, 0 },
};

static void Test_LengthDrawn(void)
{
    static const WCHAR s_szSplit[] = L"aaa bbb ccc";
    HDC hdc;
    HBITMAP hbm;
    HGDIOBJ hbmOld, hFontOld;
    TEXTMETRICW tm;
    DRAWTEXTPARAMS dtp;
    RECT rc;
    SIZE siz;
    CHAR szTextA[] = "aaa\nbbb";
    CHAR szLongA[] = "AAAAAAAAAAAA";
    CHAR szEmptyA[] = "";
    WCHAR szText[32];
    UINT i, ich;
    INT cch, ret;

    hdc = CreateCompatibleDC(NULL);
    hbm = CreateBitmap(1024, 256, 1, 1, NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    ok(hbm != NULL, "CreateBitmap failed\n");
    hbmOld = SelectObject(hdc, hbm);
    hFontOld = SelectObject(hdc, GetStockObject(SYSTEM_FIXED_FONT));
    ok(GetTextMetricsW(hdc, &tm), "GetTextMetricsW failed\n");

    /* Every entry runs with an implicit and with an explicit length */
    for (i = 0; i < 2 * _countof(s_length_entries); ++i)
    {
        const LENGTH_ENTRY *entry = &s_length_entries[i / 2];

        ok(GetTextExtentPoint32W(hdc, entry->pszWidth, lstrlenW(entry->pszWidth), &siz),
           "Line %d: GetTextExtentPoint32W failed\n", entry->line);
        SetRect(&rc, 0, 0, siz.cx, entry->cLines * tm.tmHeight - 1);
        ZeroMemory(&dtp, sizeof(dtp));
        dtp.cbSize = sizeof(dtp);
        dtp.uiLengthDrawn = 0xDEAD;
        lstrcpynW(szText, entry->pszText, _countof(szText));

        cch = (i % 2) ? lstrlenW(szText) : -1;
        ret = DrawTextExW(hdc, szText, cch, &rc, entry->uFormat, &dtp);
        ok(ret != 0, "Line %d: DrawTextExW failed\n", entry->line);
        ok(dtp.uiLengthDrawn == entry->cchDrawn, "Line %d: cch %d: expected %u, got %u\n",
           entry->line, cch, entry->cchDrawn, dtp.uiLengthDrawn);
    }

    SetRect(&rc, 0, 0, 512, tm.tmHeight - 1);
    dtp.uiLengthDrawn = 0xDEAD;
    ret = DrawTextExA(hdc, szTextA, -1, &rc, DT_LEFT, &dtp);
    ok(ret != 0, "DrawTextExA failed\n");
    ok(dtp.uiLengthDrawn == 4, "expected 4, got %u\n", dtp.uiLengthDrawn);

    SetRect(&rc, 0, 0, 4 * tm.tmAveCharWidth, tm.tmHeight - 1);
    dtp.uiLengthDrawn = 0xDEAD;
    ret = DrawTextExA(hdc, szLongA, -1, &rc, DT_SINGLELINE | DT_END_ELLIPSIS, &dtp);
    ok(ret != 0, "DrawTextExA failed\n");
    ok(dtp.uiLengthDrawn == 4, "expected 4, got %u\n", dtp.uiLengthDrawn);

    dtp.uiLengthDrawn = 0xDEAD;
    ret = DrawTextExA(hdc, szEmptyA, -1, &rc, DT_LEFT, &dtp);
    ok(ret != 0, "DrawTextExA failed\n");
    ok(dtp.uiLengthDrawn == 0, "expected 0, got %u\n", dtp.uiLengthDrawn);

    ok(GetTextExtentPoint32W(hdc, L"aaa b", 5, &siz), "GetTextExtentPoint32W failed\n");
    lstrcpynW(szText, s_szSplit, _countof(szText));
    cch = lstrlenW(szText);
    for (i = 0, ich = 0; i < 3; ++i)
    {
        SetRect(&rc, 0, 0, siz.cx, tm.tmHeight - 1);
        dtp.uiLengthDrawn = 0xDEAD;
        DrawTextExW(hdc, &szText[min(ich, (UINT)cch)], cch - min(ich, (UINT)cch), &rc, DT_WORDBREAK | DT_NOPREFIX, &dtp);
        ich += dtp.uiLengthDrawn;
    }
    ok(ich == (UINT)cch, "expected %d, got %u\n", cch, ich);

    SelectObject(hdc, hFontOld);
    SelectObject(hdc, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

START_TEST(DrawText)
{
    SIZE_T i;
    HBITMAP hbm;
    HGDIOBJ hbmOld;
    HDC hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "hdc was NULL\n");

    hbm = CreateCompatibleBitmap(hdc, 100, 100);
    hbmOld = SelectObject(hdc, hbm);

    SetTextColor(hdc, RGB(0, 0, 0));
    SetBkColor(hdc, RGB(255, 255, 255));
    SetBkMode(hdc, OPAQUE);
    for (i = 0; i < ARRAYSIZE(s_entries); ++i)
    {
        DoEntry(hdc, &s_entries[i]);
    }

    SelectObject(hdc, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdc);

    Test_LengthDrawn();
}
