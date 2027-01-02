/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for LPtoDP
 * PROGRAMMERS:     Katayama Hirofumi MZ
 */

#include "precomp.h"

#define INVALID_POINTER ((PVOID)(ULONG_PTR)0xdeadbeefdeadbeefULL)
#define NO_CHECK 0xFACECAFE
#define CALC_VALUE_1 0xBADACE01
#define CALC_VALUE_2 0xFEEDF00D
#define CALC_VALUE_3 0xDEADCAD1
#define DISPLAY_SIZE 0xDEADBEEF
#define NEGA_DISPLAY_SIZE 0xBEEFDEAD

typedef struct PRESET
{
    LONG xWnd;
    LONG yWnd;
    LONG cxWnd;
    LONG cyWnd;

    LONG xView;
    LONG yView;
    LONG cxView;
    LONG cyView;
} PRESET;

typedef struct TEST_ENTRY
{
    INT lineno;
    BOOL ret;
    DWORD error;

    BOOL bWndExt;
    INT nMapMode;

    PRESET preset;

    LONG xWndOut;
    LONG yWndOut;
    LONG cxWndOut;
    LONG cyWndOut;

    LONG xViewOut;
    LONG yViewOut;
    LONG cxViewOut;
    LONG cyViewOut;

    POINT ptSrc;
    POINT ptDest;
} TEST_ENTRY;

#define PRESET0     { 0,  0,   0,   0,   0,   0,  0,    0   }
#define PRESET1     { 0,  0,   1,   1,   0,   0,  1,    1   }
#define PRESET2     { 75, 0,   1,   1,   0,   0,  10,   10  }
#define PRESET3     { 0,  180, 1,   1,   120, 0,  1,    1   }
#define PRESET4     { 0,  0,   200, 1,   50,  0,  1,    1   }
#define PRESET5     { 0,  0,   1,   200, 0,   0,  -100, 1   }
#define PRESET6     { 50, 0,   1,   200, 10,  0,  100,  200 }

static const TEST_ENTRY s_entries[] =
{
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET0, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 100, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 100, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET2, 75, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 25, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { 220, -30 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET4, 0, 0, 1, 1, 50, 0, 1, 1, { 100, 150 }, { 150, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET5, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 100, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET6, 50, 0, 1, 1, 10, 0, 1, 1, { 100, 150 }, { 60, 150 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ANISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { NO_CHECK, NO_CHECK } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 100, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { 250, 1500 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { 220, -30 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 1, { 100, 150 }, { 51, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, -100, 1, { 100, 150 }, { -10000, 1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 100, 200, { 100, 150 }, { 5010, 150 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { NO_CHECK, NO_CHECK } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { 100, 150 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { 250, 1500 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { 220, -30 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 0, { 100, 150 }, { 51, 0 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, 0, 1, { 100, 150 }, { 0, 0 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 1, 200, { 100, 150 }, { 60, 150 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_1 , CALC_VALUE_1 } },
};
static const size_t s_entries_count = _countof(s_entries);

static const TEST_ENTRY s_shifted_entries[] =
{
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET0, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET2, 75, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET4, 0, 0, 1, 1, 50, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET5, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET6, 50, 0, 1, 1, 10, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ANISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { NO_CHECK, NO_CHECK } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, -100, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 100, 200, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { NO_CHECK, NO_CHECK } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 0, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, 0, 1, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 1, 200, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_2, CALC_VALUE_2 } },
};
static const size_t s_shifted_entries_count = _countof(s_shifted_entries);

static const TEST_ENTRY s_transformed_entries[] =
{
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET0, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET2, 75, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET4, 0, 0, 1, 1, 50, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET5, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TEXT, PRESET6, 50, 0, 1, 1, 10, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ANISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, -100, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ANISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 100, 200, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, FALSE, MM_ISOTROPIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, NO_CHECK, NO_CHECK, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET1, 0, 0, 1, 1, 0, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET2, 75, 0, 1, 1, 0, 0, 10, 10, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET3, 0, 180, 1, 1, 120, 0, 1, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET4, 0, 0, 200, 1, 50, 0, 1, 0, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET5, 0, 0, 1, 200, 0, 0, 0, 1, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_ISOTROPIC, PRESET6, 50, 0, 1, 200, 10, 0, 1, 200, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIMETRIC, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_LOENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_HIENGLISH, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },

    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET0, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET1, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET2, 75, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET3, 0, 180, NO_CHECK, NO_CHECK, 120, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET4, 0, 0, NO_CHECK, NO_CHECK, 50, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET5, 0, 0, NO_CHECK, NO_CHECK, 0, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
    { __LINE__, TRUE, 0xDEADBEEF, TRUE, MM_TWIPS, PRESET6, 50, 0, NO_CHECK, NO_CHECK, 10, 0, DISPLAY_SIZE, NEGA_DISPLAY_SIZE, { 100, 150 }, { CALC_VALUE_3, CALC_VALUE_3 } },
};
static const size_t s_transformed_entries_count = _countof(s_transformed_entries);

static void SetXForm1(XFORM *pxform)
{
    pxform->eM11 = 1;
    pxform->eM12 = 0;
    pxform->eM21 = 0;
    pxform->eM22 = 1;
    pxform->eDx = 314;
    pxform->eDy = -99;
}

static void SetXForm2(XFORM *pxform)
{
    pxform->eM11 = 2;
    pxform->eM12 = 0;
    pxform->eM21 = 0;
    pxform->eM22 = 3;
    pxform->eDx = 0;
    pxform->eDy = 0;
}

static void DoTestEntry(HDC hDC, const TEST_ENTRY *entry)
{
    POINT pt, ptWnd, ptView;
    SIZE siz, sizWnd, sizView;
    INT ret;

    SetMapMode(hDC, entry->nMapMode);

    ret = SetWindowOrgEx(hDC, entry->preset.xWnd, entry->preset.yWnd, NULL);
    ok(ret == TRUE, "Line %d: SetWindowOrgEx failed\n", entry->lineno);

    ret = SetWindowExtEx(hDC, entry->preset.cxWnd, entry->preset.cyWnd, NULL);
    ok(ret == entry->bWndExt, "Line %d: SetWindowExtEx() expected %d, was %d\n", entry->lineno, entry->bWndExt, ret);

    ret = SetViewportOrgEx(hDC, entry->preset.xView, entry->preset.yView, NULL);
    ok(ret == TRUE, "Line %d: SetViewportOrgEx failed\n", entry->lineno);

    ret = SetViewportExtEx(hDC, entry->preset.cxView, entry->preset.cyView, NULL);
    ok(ret == TRUE, "Line %d: SetViewportExtEx failed\n", entry->lineno);

    ok(GetWindowOrgEx(hDC, &pt) == TRUE, "Line %d: GetWindowOrgEx failed\n", entry->lineno);
    ptWnd = pt;
    ok(GetWindowExtEx(hDC, &siz) == TRUE, "Line %d: GetWindowExtEx failed\n", entry->lineno);
    sizWnd = siz;

    ok(pt.x == entry->xWndOut && pt.y == entry->yWndOut,
       "Line %d: Window org expected (%ld, %ld), was (%ld, %ld)\n",
        entry->lineno, entry->xWndOut, entry->yWndOut, pt.x, pt.y);

    if (entry->cxWndOut == DISPLAY_SIZE || entry->cxWndOut == NEGA_DISPLAY_SIZE)
    {
        LONG cx = GetDeviceCaps(hDC, HORZRES);
        LONG cy = GetDeviceCaps(hDC, VERTRES);
        if (entry->cxWndOut == NEGA_DISPLAY_SIZE)
            cx = -cx;
        if (entry->cyWndOut == NEGA_DISPLAY_SIZE)
            cy = -cy;
        ok(siz.cx == cx && siz.cy == cy,
           "Line %d: Window ext expected display size (%ld, %ld), was (%ld, %ld)\n",
            entry->lineno, cx, cy, siz.cx, siz.cy);
    }
    else if (entry->cxWndOut != NO_CHECK)
    {
        ok(siz.cx == entry->cxWndOut && siz.cy == entry->cyWndOut,
           "Line %d: Window ext expected (%ld, %ld), was (%ld, %ld)\n",
            entry->lineno, entry->cxWndOut, entry->cyWndOut, siz.cx, siz.cy);
    }

    ok(GetViewportOrgEx(hDC, &pt) == TRUE, "Line %d: GetViewportOrgEx failed\n", entry->lineno);
    ptView = pt;
    ok(GetViewportExtEx(hDC, &siz) == TRUE, "Line %d: GetViewportExtEx failed\n", entry->lineno);
    sizView = siz;

    ok(pt.x == entry->xViewOut && pt.y == entry->yViewOut,
       "Line %d: Viewport org expected (%ld, %ld), was (%ld, %ld)\n",
        entry->lineno, entry->xViewOut , entry->yViewOut, pt.x, pt.y);

    if (entry->cxViewOut == DISPLAY_SIZE || entry->cxViewOut == NEGA_DISPLAY_SIZE)
    {
        LONG cx = GetDeviceCaps(hDC, HORZRES);
        LONG cy = GetDeviceCaps(hDC, VERTRES);
        if (entry->cxViewOut == NEGA_DISPLAY_SIZE)
            cx = -cx;
        if (entry->cyViewOut == NEGA_DISPLAY_SIZE)
            cy = -cy;
        ok(siz.cx == cx && siz.cy == cy,
           "Line %d: Viewport ext expected display size (%ld, %ld), was (%ld, %ld)\n",
            entry->lineno, cx, cy, siz.cx, siz.cy);
    }
    else if (entry->cxViewOut != NO_CHECK)
    {
        ok(siz.cx == entry->cxViewOut && siz.cy == entry->cyViewOut,
           "Line %d: Viewport ext expected (%ld, %ld), was (%ld, %ld)\n",
            entry->lineno, entry->cxViewOut, entry->cyViewOut, siz.cx, siz.cy);
    }

    pt = entry->ptSrc;

    SetLastError(0xDEADBEEF);
    ret = LPtoDP(hDC, &pt, 1);
    ok(ret == entry->ret, "Line %d: LPtoDP() expected %d, was %d\n", entry->lineno, entry->ret, ret);

    ok(GetLastError() == entry->error, "Line %d: GetLastError() expected %ld, was %ld\n",
       entry->lineno, entry->error, GetLastError());

    if (entry->ptDest.x == CALC_VALUE_1)
    {
        LONG x = MulDiv(entry->ptSrc.x - ptWnd.x, sizView.cx, sizWnd.cx) + ptView.x;
        LONG y = MulDiv(entry->ptSrc.y - ptWnd.y, sizView.cy, sizWnd.cy) + ptView.y;
        // TODO: make more accurate
        ok(labs(pt.x - x) <= 1 && labs(pt.y - y) <= 1,
           "Line %d: Dest expected (%ld, %ld), was (%ld, %ld)\n",
           entry->lineno, x, y, pt.x, pt.y);
    }
    else if (entry->ptDest.x == CALC_VALUE_2)
    {
        XFORM xform;
        LONG x, y;
        SetXForm1(&xform);
        x = (LONG)((xform.eM11 * entry->ptSrc.x + xform.eM12 * entry->ptSrc.y) + xform.eDx);
        y = (LONG)((xform.eM21 * entry->ptSrc.x + xform.eM22 * entry->ptSrc.y) + xform.eDy);
        x = MulDiv(x - ptWnd.x, sizView.cx, sizWnd.cx) + ptView.x;
        y = MulDiv(y - ptWnd.y, sizView.cy, sizWnd.cy) + ptView.y;
        // TODO: make more accurate
        ok(labs(pt.x - x) <= 1 && labs(pt.y - y) <= 1,
           "Line %d: Dest expected (%ld, %ld), was (%ld, %ld)\n",
           entry->lineno, x, y, pt.x, pt.y);
    }
    else if (entry->ptDest.x == CALC_VALUE_3)
    {
        XFORM xform;
        LONG x, y;
        SetXForm2(&xform);
        x = (LONG)((xform.eM11 * entry->ptSrc.x + xform.eM12 * entry->ptSrc.y) + xform.eDx);
        y = (LONG)((xform.eM21 * entry->ptSrc.x + xform.eM22 * entry->ptSrc.y) + xform.eDy);
        x = MulDiv(x - ptWnd.x, sizView.cx, sizWnd.cx) + ptView.x;
        y = MulDiv(y - ptWnd.y, sizView.cy, sizWnd.cy) + ptView.y;
        // TODO: make more accurate
        ok(labs(pt.x - x) <= 2 && labs(pt.y - y) <= 2,
           "Line %d: Dest expected (%ld, %ld), was (%ld, %ld)\n",
           entry->lineno, x, y, pt.x, pt.y);
    }
    else if (entry->ptDest.x != NO_CHECK)
    {
        ok(pt.x == entry->ptDest.x && pt.y == entry->ptDest.y,
           "Line %d: Dest expected (%ld, %ld), was (%ld, %ld)\n",
           entry->lineno, entry->ptDest.x, entry->ptDest.y, pt.x, pt.y);
    }
}

static void Test_ScaledCoordinateRange(void)
{
    static const struct
    {
        int line;
        FLOAT eScale;
        LONG x, y;
        LONG xDev, yDev;
    } s_cases[] =
    {
        { __LINE__, 1.0f, 1000000000, 5, 1000000000, 5 },
        { __LINE__, 2.0f, 67108864, 5, -134217728, 10 },
        { __LINE__, 2.0f, 134217728, 5, 0, 10 },
        { __LINE__, 2.0f, -134217728, 5, 0, 10 },
        { __LINE__, 1.5f, 100000000, 5, -118435456, 8 },
        { __LINE__, 1.5f, 200000000, 5, 0, 8 },
    };
    HDC hDC = CreateCompatibleDC(NULL);
    size_t i;

    SetGraphicsMode(hDC, GM_ADVANCED);
    for (i = 0; i < _countof(s_cases); ++i)
    {
        XFORM xform = { s_cases[i].eScale, 0, 0, s_cases[i].eScale, 0, 0 };
        POINT pt = { s_cases[i].x, s_cases[i].y };

        ok_(__FILE__, s_cases[i].line)(SetWorldTransform(hDC, &xform), "SetWorldTransform failed\n");
        ok_(__FILE__, s_cases[i].line)(LPtoDP(hDC, &pt, 1), "LPtoDP failed\n");
        ok_(__FILE__, s_cases[i].line)(pt.x == s_cases[i].xDev && pt.y == s_cases[i].yDev,
                                       "got (%ld, %ld), expected (%ld, %ld)\n", pt.x, pt.y, s_cases[i].xDev, s_cases[i].yDev);
    }
    DeleteDC(hDC);
}

typedef BOOL (WINAPI *PFN_NTGDITRANSFORMPOINTS)(HDC, PPOINT, PPOINT, INT, INT);

static void Test_NtGdiTransformPoints(void)
{
    PFN_NTGDITRANSFORMPOINTS pNtGdiTransformPoints;
    HMODULE hWin32u;
    POINT In, Out;
    HDC hdc;

    hWin32u = LoadLibraryW(L"win32u.dll");
    pNtGdiTransformPoints = hWin32u ? (PFN_NTGDITRANSFORMPOINTS)GetProcAddress(hWin32u, "NtGdiTransformPoints") : NULL;
    if (pNtGdiTransformPoints == NULL)
    {
        skip("win32u!NtGdiTransformPoints is not available\n");
        return;
    }

    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    ok_int(SetMapMode(hdc, MM_ANISOTROPIC), MM_TEXT);
    ok_int(SetWindowExtEx(hdc, 1, 1, NULL), 1);
    ok_int(SetViewportExtEx(hdc, 4, 4, NULL), 1);

    In.x = 8;
    In.y = 12;
    Out.x = Out.y = -1;
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 0), 1);
    ok_long(Out.x, 2);
    ok_long(Out.y, 3);

    Out.x = Out.y = -1;
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 1), 1);
    ok_long(Out.x, 32);
    ok_long(Out.y, 48);

    Out.x = Out.y = -1;
    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 2), 1);
    ok_err(0xDEADBEEF);
    ok_long(Out.x, 512);
    ok_long(Out.y, 768);

    Out.x = Out.y = -1;
    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 3), 0);
    ok_err(0xDEADBEEF);
    ok_long(Out.x, -1);

    ok_int(SetWindowExtEx(hdc, 3, 3, NULL), 1);
    ok_int(SetViewportExtEx(hdc, 2, 2, NULL), 1);
    Out.x = Out.y = -1;
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 2), 1);
    ok_long(Out.x, 85);
    ok_long(Out.y, 128);
    Out.x = Out.y = -1;
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 1, 1), 1);
    ok_long(Out.x, 5);
    ok_long(Out.y, 8);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, 0, 0), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, &In, &Out, -1, 0), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, NULL, NULL, 2, 0), 0);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(hdc, INVALID_POINTER, INVALID_POINTER, 2, 0), 0);
    ok_err(0xDEADBEEF);

    Out.x = Out.y = -1;
    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(NULL, &In, &Out, 1, 0), 0);
    ok_err(0xDEADBEEF);
    ok_long(Out.x, -1);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints((HDC)-4, &In, &Out, 1, 0), 0);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(pNtGdiTransformPoints(NULL, &In, &Out, 0, 0), 1);
    ok_err(0xDEADBEEF);

    DeleteDC(hdc);
}

typedef BOOL (WINAPI *PFN_GETTRANSFORM)(HDC, DWORD, XFORM *);

static void Test_IsotropicSingular(void)
{
    static const POINT Src[] = { { 100, 150 }, { 300, 300 }, { 1000, 1000 }, { 0, 4000 }, { -100, -150 } };
    static const POINT ExpectNarrowX[] = { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } };
    static const POINT ExpectNarrowY[] = { { 1, 0 }, { 2, 0 }, { 5, 0 }, { 0, 0 }, { 0, 0 } };
    PFN_NTGDITRANSFORMPOINTS pNtGdiTransformPoints;
    PFN_GETTRANSFORM pGetTransform;
    POINT pt, Fix;
    XFORM xform;
    SIZE siz;
    size_t i;
    HDC hDC;

    pNtGdiTransformPoints = (PFN_NTGDITRANSFORMPOINTS)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtGdiTransformPoints");
    pGetTransform = (PFN_GETTRANSFORM)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "GetTransform");
    hDC = CreateCompatibleDC(NULL);
    ok(hDC != NULL, "hDC is NULL\n");
    if (hDC == NULL)
        return;

    SetMapMode(hDC, MM_ISOTROPIC);
    ok_int(SetWindowExtEx(hDC, 1, 200, NULL), 1);
    ok_int(SetViewportExtEx(hDC, -100, 1, NULL), 1);
    ok_int(GetViewportExtEx(hDC, &siz), 1);
    ok(siz.cx == 0 && siz.cy == 1, "narrow x: viewport ext is (%ld, %ld)\n", siz.cx, siz.cy);
    if (pGetTransform != NULL)
    {
        ok_int(pGetTransform(hDC, 0x204, &xform), 1);
        ok(xform.eM11 == 0.0f && xform.eM22 == 0.0f && xform.eDx == 0.0f && xform.eDy == 0.0f,
           "narrow x: page transform is %lx %lx %lx %lx %lx %lx\n",
           *(DWORD *)&xform.eM11, *(DWORD *)&xform.eM12, *(DWORD *)&xform.eM21, *(DWORD *)&xform.eM22,
           *(DWORD *)&xform.eDx, *(DWORD *)&xform.eDy);
    }
    for (i = 0; i < ARRAYSIZE(Src); i++)
    {
        pt = Src[i];
        ok_int(LPtoDP(hDC, &pt, 1), 1);
        ok(pt.x == ExpectNarrowX[i].x && pt.y == ExpectNarrowX[i].y, "narrow x %u: (%ld, %ld) is (%ld, %ld)\n",
           (UINT)i, Src[i].x, Src[i].y, pt.x, pt.y);
        if (pNtGdiTransformPoints != NULL)
        {
            pt = Src[i];
            ok_int(pNtGdiTransformPoints(hDC, &pt, &Fix, 1, 2), 1);
            ok(Fix.x == ExpectNarrowX[i].x * 16 && Fix.y == ExpectNarrowX[i].y * 16, "narrow x %u: fix is (%ld, %ld)\n",
               (UINT)i, Fix.x, Fix.y);
        }
    }

    ok_int(SetWindowExtEx(hDC, 200, 1, NULL), 1);
    ok_int(SetViewportExtEx(hDC, 1, 1, NULL), 1);
    ok_int(GetViewportExtEx(hDC, &siz), 1);
    ok(siz.cx == 1 && siz.cy == 0, "narrow y: viewport ext is (%ld, %ld)\n", siz.cx, siz.cy);
    if (pGetTransform != NULL)
    {
        ok_int(pGetTransform(hDC, 0x204, &xform), 1);
        ok(xform.eM11 == 0.005f && xform.eM22 == 0.0f, "narrow y: page transform is %lx %lx %lx %lx %lx %lx\n",
           *(DWORD *)&xform.eM11, *(DWORD *)&xform.eM12, *(DWORD *)&xform.eM21, *(DWORD *)&xform.eM22,
           *(DWORD *)&xform.eDx, *(DWORD *)&xform.eDy);
    }
    for (i = 0; i < ARRAYSIZE(Src); i++)
    {
        pt = Src[i];
        ok_int(LPtoDP(hDC, &pt, 1), 1);
        ok(pt.x == ExpectNarrowY[i].x && pt.y == ExpectNarrowY[i].y, "narrow y %u: (%ld, %ld) is (%ld, %ld)\n",
           (UINT)i, Src[i].x, Src[i].y, pt.x, pt.y);
        pt = Src[i];
        ok_int(DPtoLP(hDC, &pt, 1), 0);
    }

    ok_int(SetWindowExtEx(hDC, 3, 7, NULL), 1);
    ok_int(SetViewportExtEx(hDC, 10, 10, NULL), 1);
    ok_int(GetViewportExtEx(hDC, &siz), 1);
    ok(siz.cx == 4 && siz.cy == 10, "3x7: viewport ext is (%ld, %ld)\n", siz.cx, siz.cy);
    pt.x = 300;
    pt.y = 700;
    ok_int(LPtoDP(hDC, &pt, 1), 1);
    ok(pt.x == 400 && pt.y == 900, "3x7: (300, 700) is (%ld, %ld)\n", pt.x, pt.y);
    if (pGetTransform != NULL)
    {
        ok_int(pGetTransform(hDC, 0x204, &xform), 1);
        ok(*(DWORD *)&xform.eM11 == 0x3faaaaab && *(DWORD *)&xform.eM22 == 0x3fa49249,
           "3x7: page transform is %lx %lx %lx %lx %lx %lx\n",
           *(DWORD *)&xform.eM11, *(DWORD *)&xform.eM12, *(DWORD *)&xform.eM21, *(DWORD *)&xform.eM22,
           *(DWORD *)&xform.eDx, *(DWORD *)&xform.eDy);
    }

    ok_int(SetWindowExtEx(hDC, 7, 3, NULL), 1);
    ok_int(SetViewportExtEx(hDC, 10, 10, NULL), 1);
    ok_int(GetViewportExtEx(hDC, &siz), 1);
    ok(siz.cx == 10 && siz.cy == 4, "7x3: viewport ext is (%ld, %ld)\n", siz.cx, siz.cy);
    pt.x = 700;
    pt.y = 300;
    ok_int(LPtoDP(hDC, &pt, 1), 1);
    ok(pt.x == 1000 && pt.y == 400, "7x3: (700, 300) is (%ld, %ld)\n", pt.x, pt.y);
    pt.x = 1000;
    pt.y = 400;
    ok_int(DPtoLP(hDC, &pt, 1), 1);
    ok(pt.x == 700 && pt.y == 300, "7x3: back (1000, 400) is (%ld, %ld)\n", pt.x, pt.y);
    DeleteDC(hDC);
}

typedef struct ISO_STEP
{
    const char *Name;
    SIZE Ext;
    DWORD M11, M22, Dx, Dy;
    POINT Device;
    POINT Fix;
} ISO_STEP;

static const ISO_STEP s_IsoSteps[] =
{
    { "A1 wnd 1x200", { 4, 0 }, 0x40800000, 0xc0800000, 0, 0, { 400, -600 }, { 6400, -9600 } },
    { "A2 vp -100x1", { 0, 1 }, 0, 0, 0, 0, { 0, 0 }, { 0, 0 } },
    { "A3 org 7,9", { 0, 0 }, 0, 0, 0x40e00000, 0x41100000, { 7, 9 }, { 112, 144 } },
    { "B0 narrow y", { 1, 0 }, 0x3ba3d70a, 0, 0, 0, { 1, 0 }, { 8, 0 } },
    { "B1 wnd 1x200", { 0, 0 }, 0, 0, 0, 0, { 0, 0 }, { 0, 0 } },
    { "B2 org 7,9", { 0, 0 }, 0, 0, 0x40e00000, 0x41100000, { 7, 9 }, { 112, 144 } },
    { "B3 vp -100x1", { 0, 1 }, 0, 0, 0x40e00000, 0x41100000, { 7, 9 }, { 112, 144 } },
    { "B4 org 0,0", { 0, 0 }, 0, 0, 0, 0, { 0, 0 }, { 0, 0 } },
    { "C0 row 87", { 0, 1 }, 0, 0, 0, 0, { 0, 0 }, { 0, 0 } },
    { "C1 3x7", { 4, 10 }, 0x3faaaaab, 0x3fa49249, 0, 0, { 133, 193 }, { 2133, 3086 } },
    { "C2 3x-7", { 4, 10 }, 0x3faaaaab, 0xbfa49249, 0, 0, { 133, -193 }, { 2133, -3086 } },
    { "C3 7x3 -10", { 10, -4 }, 0x3fb6db6e, 0xbfaaaaab, 0, 0, { 143, -200 }, { 2286, -3200 } },
    { "C4 1000x3", { 10, 0 }, 0x3c23d70a, 0, 0, 0, { 1, 0 }, { 16, 0 } },
    { "C5 3x1000", { 0, 10 }, 0, 0, 0, 0, { 0, 0 }, { 0, 0 } },
};

static void CheckIso(HDC hDC, const char *Name)
{
    PFN_NTGDITRANSFORMPOINTS pNtGdiTransformPoints;
    PFN_GETTRANSFORM pGetTransform;
    const ISO_STEP *Step = NULL;
    ISO_STEP Fitted;
    POINT pt, Kernel, Fix;
    XFORM xform;
    SIZE siz;
    size_t i;

    for (i = 0; i < ARRAYSIZE(s_IsoSteps); i++)
    {
        if (!lstrcmpA(s_IsoSteps[i].Name, Name))
            Step = &s_IsoSteps[i];
    }
    ok(Step != NULL, "%s: no expectation\n", Name);
    if (Step == NULL)
        return;
    pNtGdiTransformPoints = (PFN_NTGDITRANSFORMPOINTS)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtGdiTransformPoints");
    pGetTransform = (PFN_GETTRANSFORM)GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "GetTransform");
    ok_int(GetViewportExtEx(hDC, &siz), 1);
    if (!lstrcmpA(Name, "A1 wnd 1x200"))
    {
        /* The extent is fitted to the height of the screen */
        FLOAT Scale;

        Fitted = *Step;
        Fitted.Ext.cy = -GetDeviceCaps(hDC, VERTRES);
        Fitted.Ext.cx = (-Fitted.Ext.cy + 100) / 200;
        Scale = (FLOAT)Fitted.Ext.cx;
        Fitted.M11 = *(DWORD *)&Scale;
        Scale = Fitted.Ext.cy / 200.0f;
        Fitted.M22 = *(DWORD *)&Scale;
        Fitted.Device.x = 100 * Fitted.Ext.cx;
        Fitted.Device.y = MulDiv(150, Fitted.Ext.cy, 200);
        Fitted.Fix.x = 16 * Fitted.Device.x;
        Fitted.Fix.y = MulDiv(16 * 150, Fitted.Ext.cy, 200);
        Step = &Fitted;
    }
    ok(siz.cx == Step->Ext.cx && siz.cy == Step->Ext.cy, "%s: ext (%ld, %ld)\n", Name, siz.cx, siz.cy);
    if (pGetTransform != NULL)
    {
        ZeroMemory(&xform, sizeof(xform));
        ok_int(pGetTransform(hDC, 0x204, &xform), 1);
        ok(*(DWORD *)&xform.eM11 == Step->M11 && *(DWORD *)&xform.eM12 == 0 && *(DWORD *)&xform.eM21 == 0 &&
           *(DWORD *)&xform.eM22 == Step->M22 && *(DWORD *)&xform.eDx == Step->Dx && *(DWORD *)&xform.eDy == Step->Dy,
           "%s: xform %lx %lx %lx %lx %lx %lx\n", Name, *(DWORD *)&xform.eM11, *(DWORD *)&xform.eM12,
           *(DWORD *)&xform.eM21, *(DWORD *)&xform.eM22, *(DWORD *)&xform.eDx, *(DWORD *)&xform.eDy);
    }
    pt.x = 100;
    pt.y = 150;
    if (pNtGdiTransformPoints != NULL)
    {
        ok_int(pNtGdiTransformPoints(hDC, &pt, &Kernel, 1, 1), 1);
        ok(Kernel.x == Step->Device.x && Kernel.y == Step->Device.y, "%s: kernel (%ld, %ld)\n", Name, Kernel.x, Kernel.y);
        ok_int(pNtGdiTransformPoints(hDC, &pt, &Fix, 1, 2), 1);
        ok(Fix.x == Step->Fix.x && Fix.y == Step->Fix.y, "%s: fix (%ld, %ld)\n", Name, Fix.x, Fix.y);
    }
    ok_int(LPtoDP(hDC, &pt, 1), 1);
    ok(pt.x == Step->Device.x && pt.y == Step->Device.y, "%s: lptodp (%ld, %ld)\n", Name, pt.x, pt.y);
}

static void Test_IsotropicSteps(void)
{
    HDC hDC;

    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_ISOTROPIC);
    SetWindowExtEx(hDC, 1, 200, NULL);
    CheckIso(hDC, "A1 wnd 1x200");
    SetViewportExtEx(hDC, -100, 1, NULL);
    CheckIso(hDC, "A2 vp -100x1");
    SetViewportOrgEx(hDC, 7, 9, NULL);
    CheckIso(hDC, "A3 org 7,9");
    DeleteDC(hDC);

    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_ISOTROPIC);
    SetWindowExtEx(hDC, 200, 1, NULL);
    SetViewportExtEx(hDC, 1, 1, NULL);
    CheckIso(hDC, "B0 narrow y");
    SetWindowExtEx(hDC, 1, 200, NULL);
    CheckIso(hDC, "B1 wnd 1x200");
    SetViewportOrgEx(hDC, 7, 9, NULL);
    CheckIso(hDC, "B2 org 7,9");
    SetViewportExtEx(hDC, -100, 1, NULL);
    CheckIso(hDC, "B3 vp -100x1");
    SetViewportOrgEx(hDC, 0, 0, NULL);
    CheckIso(hDC, "B4 org 0,0");
    DeleteDC(hDC);

    hDC = CreateCompatibleDC(NULL);
    SetMapMode(hDC, MM_ISOTROPIC);
    SetWindowExtEx(hDC, 200, 1, NULL);
    SetViewportExtEx(hDC, 1, 1, NULL);
    SetWindowExtEx(hDC, 1, 200, NULL);
    SetViewportOrgEx(hDC, 0, 0, NULL);
    SetViewportExtEx(hDC, -100, 1, NULL);
    CheckIso(hDC, "C0 row 87");
    SetWindowExtEx(hDC, 3, 7, NULL);
    SetViewportExtEx(hDC, 10, 10, NULL);
    CheckIso(hDC, "C1 3x7");
    SetWindowExtEx(hDC, 3, -7, NULL);
    SetViewportExtEx(hDC, 10, 10, NULL);
    CheckIso(hDC, "C2 3x-7");
    SetWindowExtEx(hDC, 7, 3, NULL);
    SetViewportExtEx(hDC, 10, -10, NULL);
    CheckIso(hDC, "C3 7x3 -10");
    SetWindowExtEx(hDC, 1000, 3, NULL);
    SetViewportExtEx(hDC, 10, 10, NULL);
    CheckIso(hDC, "C4 1000x3");
    SetWindowExtEx(hDC, 3, 1000, NULL);
    SetViewportExtEx(hDC, 10, 10, NULL);
    CheckIso(hDC, "C5 3x1000");
    DeleteDC(hDC);
}

START_TEST(LPtoDP)
{
    size_t i;
    POINT apt[2];
    XFORM xform;

    HDC hDC = CreateCompatibleDC(NULL);
    ok(hDC != NULL, "hDC is NULL\n");

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(NULL, NULL, 0), 1);
    ok_err(0xDEADBEEF);

    ok_int(LPtoDP(NULL, NULL, -1), 1);
    ok_err(0xDEADBEEF);

    ok_int(LPtoDP(NULL, INVALID_POINTER, -1), 1);
    ok_err(0xDEADBEEF);

    ok_int(LPtoDP(NULL, NULL, 2), 0);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(NULL, apt, 2), 0);
    ok_err(ERROR_INVALID_PARAMETER);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(NULL, apt, 0), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(NULL, apt, -2), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP((HDC)-4, apt, -2), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(hDC, NULL, 2), 1);
    ok_err(0xDEADBEEF);

    SetLastError(0xDEADBEEF);
    ok_int(LPtoDP(hDC, INVALID_POINTER, 2), 1);
    ok_err(0xDEADBEEF);

    SetGraphicsMode(hDC, GM_COMPATIBLE);
    ModifyWorldTransform(hDC, NULL, MWT_IDENTITY);

    for (i = 0; i < s_entries_count; ++i)
    {
        DoTestEntry(hDC, &s_entries[i]);
    }

    SetGraphicsMode(hDC, GM_ADVANCED);
    ModifyWorldTransform(hDC, NULL, MWT_IDENTITY);

    for (i = 0; i < s_entries_count; ++i)
    {
        DoTestEntry(hDC, &s_entries[i]);
    }

    SetXForm1(&xform);
    SetGraphicsMode(hDC, GM_ADVANCED);
    SetWorldTransform(hDC, &xform);
    for (i = 0; i < s_shifted_entries_count; ++i)
    {
        DoTestEntry(hDC, &s_shifted_entries[i]);
    }

    SetXForm2(&xform);
    SetGraphicsMode(hDC, GM_ADVANCED);
    SetWorldTransform(hDC, &xform);
    for (i = 0; i < s_transformed_entries_count; ++i)
    {
        DoTestEntry(hDC, &s_transformed_entries[i]);
    }

    DeleteDC(hDC);

    Test_ScaledCoordinateRange();
    Test_NtGdiTransformPoints();
    Test_IsotropicSingular();
    Test_IsotropicSteps();
}
