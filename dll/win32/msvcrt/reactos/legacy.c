/*
 * PROJECT:     LiberNT C runtime
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Legacy msvcrt time, heap and debug heap entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../include/stdlib.h"
#include "../include/stdio.h"
#include "../include/errno.h"
#include "../include/time.h"
#include "../include/string.h"
#include <msvcrt.h>

unsigned int CDECL _getsystime(struct tm *tp)
{
    SYSTEMTIME st;

    if (!MSVCRT_CHECK_PMT(tp != NULL)) return 0;
    GetLocalTime(&st);
    memset(tp, 0, sizeof(*tp));
    tp->tm_sec = st.wSecond;
    tp->tm_min = st.wMinute;
    tp->tm_hour = st.wHour;
    tp->tm_mday = st.wDay;
    tp->tm_mon = st.wMonth - 1;
    tp->tm_year = st.wYear - 1900;
    tp->tm_wday = st.wDayOfWeek;
    tp->tm_yday = st.wDay - 1;
    {
        static const short days[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
        int year = st.wYear;

        tp->tm_yday += days[st.wMonth - 1];
        if (st.wMonth > 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) tp->tm_yday++;
    }
    tp->tm_isdst = -1;
    return st.wMilliseconds;
}

unsigned int CDECL _setsystime(struct tm *tp, unsigned int ms)
{
    SYSTEMTIME st;

    if (!MSVCRT_CHECK_PMT(tp != NULL)) return ERROR_INVALID_PARAMETER;
    st.wYear = (WORD)(tp->tm_year + 1900);
    st.wMonth = (WORD)(tp->tm_mon + 1);
    st.wDayOfWeek = 0;
    st.wDay = (WORD)tp->tm_mday;
    st.wHour = (WORD)tp->tm_hour;
    st.wMinute = (WORD)tp->tm_min;
    st.wSecond = (WORD)tp->tm_sec;
    st.wMilliseconds = (WORD)ms;
    if (!SetLocalTime(&st)) return GetLastError();
    return 0;
}

size_t CDECL _heapused(size_t *pUsed, size_t *pCommit)
{
    *_errno() = ENOSYS;
    return ENOSYS;
}

int CDECL _CrtCheckMemory(void)
{
    return TRUE;
}

void * CDECL _malloc_dbg(size_t size, int block_type, const char *filename, int linenumber)
{
    return malloc(size);
}

char * CDECL _tempnam_dbg(const char *dir, const char *prefix, int block_type, const char *filename, int linenumber)
{
    return _tempnam(dir, prefix);
}
