/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Gives the test the standard streams of msvcr120, the runtime its stdio calls reach
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

typedef struct _MSVCR120_FILE
{
    char *_ptr;
    int _cnt;
    char *_base;
    int _flag;
    int _file;
    int _charbuf;
    int _bufsiz;
    char *_tmpfname;
} MSVCR120_FILE;

__declspec(dllimport) MSVCR120_FILE *__cdecl __iob_func(void);

void *__cdecl winetest_msvcr120_stream(unsigned Index)
{
    return __iob_func() + Index;
}

#if defined(__GNUC__) && !defined(__clang__)
#include <_mingw_mac.h>
/* wine/test.h reaches the stream function through its dllimport declaration, which GNU ld does not bind to a local definition */
void *(__cdecl *__MINGW_IMP_SYMBOL(winetest_msvcr120_stream))(unsigned) = winetest_msvcr120_stream;
#endif
