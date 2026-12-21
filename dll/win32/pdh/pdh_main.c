/*
 * Performance Data Helper (pdh.dll)
 *
 * Copyright 2007 Andrey Turkin
 * Copyright 2007 Hans Leidekker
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

#include <stdarg.h>
#include <stdlib.h>
#include <math.h>

#include "windef.h"
#include "winbase.h"
#include "winternl.h"

#include "pdh.h"
#include "pdhmsg.h"
#include "winperf.h"

#include "wine/debug.h"
#include "wine/list.h"

#include "pdh_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(pdh);

static CRITICAL_SECTION pdh_handle_cs;
static CRITICAL_SECTION_DEBUG pdh_handle_cs_debug =
{
    0, 0, &pdh_handle_cs,
    { &pdh_handle_cs_debug.ProcessLocksList,
      &pdh_handle_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": pdh_handle_cs") }
};
static CRITICAL_SECTION pdh_handle_cs = { &pdh_handle_cs_debug, -1, 0, 0, 0, 0 };

static inline WCHAR *pdh_strdup_aw( const char *src )
{
    int len;
    WCHAR *dst;

    if (!src) return NULL;
    len = MultiByteToWideChar( CP_ACP, 0, src, -1, NULL, 0 );
    if ((dst = malloc( len * sizeof(WCHAR) ))) MultiByteToWideChar( CP_ACP, 0, src, -1, dst, len );
    return dst;
}

static struct counter *create_counter( void )
{
    struct counter *counter;

    if ((counter = calloc( 1, sizeof(struct counter) )))
    {
        counter->magic = PDH_MAGIC_COUNTER;
        return counter;
    }
    return NULL;
}

static void destroy_counter( struct counter *counter )
{
    /* Ensure compiler doesn't optimize out the assignment with 0. */
    SecureZeroMemory( &counter->magic, sizeof( counter->magic ) );
    PerfCloseCounter( counter );
    free( counter );
}

#define PDH_MAGIC_QUERY     0x50444830 /* 'PDH0' */

struct query
{
    DWORD       magic;      /* signature */
    DWORD_PTR   user;       /* user data */
    HANDLE      thread;     /* collect thread */
    DWORD       interval;   /* collect interval */
    HANDLE      wait;       /* wait event */
    HANDLE      stop;       /* stop event */
    struct list counters;   /* counter list */
};

static struct query *create_query( void )
{
    struct query *query;

    if ((query = calloc( 1, sizeof(struct query) )))
    {
        query->magic = PDH_MAGIC_QUERY;
        list_init( &query->counters );
        return query;
    }
    return NULL;
}

static void destroy_query( struct query *query )
{
    /* Ensure compiler doesn't optimize out the assignment with 0. */
    SecureZeroMemory( &query->magic, sizeof( query->magic ) );
    free( query );
}

BOOL is_local_machine( const WCHAR *name, DWORD len )
{
    WCHAR buf[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD buflen = ARRAY_SIZE(buf);

    if (!GetComputerNameW( buf, &buflen )) return FALSE;
    return len == buflen && !wcsnicmp( name, buf, buflen );
}

/***********************************************************************
 *              PdhAddCounterA   (PDH.@)
 */
PDH_STATUS WINAPI PdhAddCounterA( PDH_HQUERY query, LPCSTR path,
                                  DWORD_PTR userdata, PDH_HCOUNTER *counter )
{
    PDH_STATUS ret;
    WCHAR *pathW;

    TRACE("%p %s %Ix %p\n", query, debugstr_a(path), userdata, counter);

    if (!path) return PDH_INVALID_ARGUMENT;

    if (!(pathW = pdh_strdup_aw( path )))
        return PDH_MEMORY_ALLOCATION_FAILURE;

    ret = PdhAddCounterW( query, pathW, userdata, counter );

    free( pathW );
    return ret;
}

/***********************************************************************
 *              PdhAddCounterW   (PDH.@)
 */
static PDH_STATUS add_counter( struct query *query, const WCHAR *path, DWORD_PTR userdata, BOOL local,
                               PDH_HCOUNTER *hcounter )
{
    struct counter *counter;
    PDH_STATUS ret;

    if (!path || !hcounter) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!query || query->magic != PDH_MAGIC_QUERY)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    *hcounter = NULL;
    if (!(counter = create_counter()))
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_MEMORY_ALLOCATION_FAILURE;
    }
    ret = PerfOpenCounter( counter, path );
    if (ret == PDH_CSTATUS_NO_MACHINE && !local)
    {
        counter->status = ret;
        ret = ERROR_SUCCESS;
    }
    if (ret)
    {
        destroy_counter( counter );
    }
    else
    {
        counter->queryuser = query->user;
        counter->user = userdata;
        list_add_tail( &query->counters, &counter->entry );
        *hcounter = counter;
    }
    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

PDH_STATUS WINAPI PdhAddCounterW( PDH_HQUERY hquery, LPCWSTR path,
                                  DWORD_PTR userdata, PDH_HCOUNTER *hcounter )
{
    TRACE("%p %s %Ix %p\n", hquery, debugstr_w(path), userdata, hcounter);

    return add_counter( hquery, path, userdata, FALSE, hcounter );
}

/***********************************************************************
 *              PdhAddEnglishCounterA   (PDH.@)
 */
PDH_STATUS WINAPI PdhAddEnglishCounterW( PDH_HQUERY query, LPCWSTR path,
                                         DWORD_PTR userdata, PDH_HCOUNTER *counter );

PDH_STATUS WINAPI PdhAddEnglishCounterA( PDH_HQUERY query, LPCSTR path,
                                         DWORD_PTR userdata, PDH_HCOUNTER *counter )
{
    PDH_STATUS ret;
    WCHAR *pathW;

    TRACE("%p %s %Ix %p\n", query, debugstr_a(path), userdata, counter);

    if (!counter) return PDH_INVALID_ARGUMENT;
    if (!query) return PDH_INVALID_HANDLE;
    if (!path) return PDH_INVALID_ARGUMENT;
    if (!(pathW = pdh_strdup_aw( path ))) return PDH_MEMORY_ALLOCATION_FAILURE;
    ret = PdhAddEnglishCounterW( query, pathW, userdata, counter );
    free( pathW );
    return ret;
}

/***********************************************************************
 *              PdhAddEnglishCounterW   (PDH.@)
 */
PDH_STATUS WINAPI PdhAddEnglishCounterW( PDH_HQUERY query, LPCWSTR path,
                                         DWORD_PTR userdata, PDH_HCOUNTER *counter )
{
    TRACE("%p %s %Ix %p\n", query, debugstr_w(path), userdata, counter);

    if (!counter) return PDH_INVALID_ARGUMENT;
    if (!query) return PDH_INVALID_HANDLE;
    return add_counter( query, path, userdata, TRUE, counter );
}

/* caller must hold counter lock */
static PDH_STATUS calculate_raw_counter( DWORD type, const LONGLONG *timebase, const PDH_RAW_COUNTER *raw1,
                                         const PDH_RAW_COUNTER *raw2, double *result, BOOL *percent );

PDH_STATUS format_counter( struct counter *counter, DWORD format, const PDH_RAW_COUNTER *raw1,
                           const PDH_RAW_COUNTER *raw2, PDH_FMT_COUNTERVALUE *value )
{
    LONGLONG timebase = counter->base;
    PDH_STATUS ret;
    double result;
    BOOL percent;

    if (!(format & (PDH_FMT_LONG | PDH_FMT_LARGE | PDH_FMT_DOUBLE))) return PDH_INVALID_ARGUMENT;

    if ((ret = calculate_raw_counter( counter->type, &timebase, raw1, raw2, &result, &percent )))
    {
        value->largeValue = 0;
        value->CStatus = ret;
        return ret == PDH_CSTATUS_INVALID_DATA ? PDH_INVALID_DATA : ret;
    }
    if (counter->scale && !(format & PDH_FMT_NOSCALE)) result *= pow( 10, counter->scale );
    if (percent && !(counter->type & PERF_MULTI_COUNTER) && !(format & PDH_FMT_NOCAP100) && result > 100.0)
        result = 100.0;
    if (format & PDH_FMT_1000) result *= 1000.0;

    value->CStatus = PDH_CSTATUS_VALID_DATA;
    if (format & PDH_FMT_LONG) value->longValue = (LONG)result;
    else if (format & PDH_FMT_LARGE) value->largeValue = (LONGLONG)result;
    else value->doubleValue = result;
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhCalculateCounterFromRawValue   (PDH.@)
 */
PDH_STATUS WINAPI PdhCalculateCounterFromRawValue( PDH_HCOUNTER handle, DWORD format,
                                                   PPDH_RAW_COUNTER raw1, PPDH_RAW_COUNTER raw2,
                                                   PPDH_FMT_COUNTERVALUE value )
{
    PDH_STATUS ret;
    struct counter *counter = handle;

    TRACE("%p 0x%08lx %p %p %p\n", handle, format, raw1, raw2, value);

    if (!value) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    ret = raw1 ? format_counter( counter, format, raw1, raw2, value ) : PDH_INVALID_ARGUMENT;

    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

#ifdef __LIBERNT__
BOOL counter_needs_previous( DWORD type )
{
    if ((type & 0x00000C00) != PERF_TYPE_COUNTER) return FALSE;
    switch (type & 0x00070000)
    {
    case PERF_COUNTER_VALUE:
        return (type & PERF_DELTA_COUNTER) != 0;
    case PERF_COUNTER_RATE:
    case PERF_COUNTER_QUEUELEN:
    case PERF_COUNTER_PRECISION:
        return TRUE;
    case PERF_COUNTER_FRACTION:
        return (type & (PERF_DELTA_COUNTER | PERF_DELTA_BASE)) || type == PERF_AVERAGE_BULK ||
               type == PERF_AVERAGE_TIMER;
    default:
        return FALSE;
    }
}

static BOOL raw_counter_valid( const PDH_RAW_COUNTER *raw )
{
    return raw->CStatus == PDH_CSTATUS_VALID_DATA || raw->CStatus == PDH_CSTATUS_NEW_DATA;
}

static void set_statistic( DWORD format, double result, PDH_FMT_COUNTERVALUE *value )
{
    value->CStatus = PDH_CSTATUS_VALID_DATA;
    if (format & PDH_FMT_LONG) value->longValue = (LONG)result;
    else if (format & PDH_FMT_LARGE) value->largeValue = (LONGLONG)result;
    else value->doubleValue = result;
}

/***********************************************************************
 *              PdhComputeCounterStatistics   (PDH.@)
 */
PDH_STATUS WINAPI PdhComputeCounterStatistics( PDH_HCOUNTER handle, DWORD format, DWORD first, DWORD count,
                                               PPDH_RAW_COUNTER raw, PPDH_STATISTICS stats )
{
    struct counter *counter = handle;
    DWORD value_format = (format & ~(PDH_FMT_LONG | PDH_FMT_LARGE)) | PDH_FMT_DOUBLE;
    DWORD kind = format & (PDH_FMT_LONG | PDH_FMT_LARGE | PDH_FMT_DOUBLE);
    DWORD i, index, previous = 0, oldest = 0, newest = 0, values = 0;
    PDH_FMT_COUNTERVALUE value;
    double sum = 0.0, low = 0.0, high = 0.0, mean;
    BOOL two, previous_valid = FALSE, any = FALSE;

    TRACE( "%p %#lx %lu %lu %p %p\n", handle, format, first, count, raw, stats );

    if (!stats || !raw) return PDH_INVALID_ARGUMENT;
    memset( stats, 0, sizeof(*stats) );

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }
    if ((kind != PDH_FMT_LONG && kind != PDH_FMT_LARGE && kind != PDH_FMT_DOUBLE) || !count || first >= count)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_ARGUMENT;
    }
    stats->dwFormat = format;
    two = counter_needs_previous( counter->type );
    for (i = 0; i < count; i++)
    {
        BOOL valid;

        index = i < count - first ? first + i : i - (count - first);
        valid = raw_counter_valid( &raw[index] );
        if (valid)
        {
            if (!any) oldest = index;
            newest = index;
            any = TRUE;
            if ((!two || previous_valid) &&
                !format_counter( counter, value_format, &raw[index], two ? &raw[previous] : NULL, &value ))
            {
                if (!values || value.doubleValue < low) low = value.doubleValue;
                if (!values || value.doubleValue > high) high = value.doubleValue;
                sum += value.doubleValue;
                values++;
            }
        }
        previous = index;
        previous_valid = valid;
    }
    if (!values)
    {
        stats->min.CStatus = stats->max.CStatus = stats->mean.CStatus = PDH_CSTATUS_INVALID_DATA;
        LeaveCriticalSection( &pdh_handle_cs );
        return ERROR_SUCCESS;
    }
    if (two && !format_counter( counter, value_format, &raw[newest], &raw[oldest], &value ))
        mean = value.doubleValue;
    else
        mean = sum / values;
    LeaveCriticalSection( &pdh_handle_cs );

    stats->count = values;
    set_statistic( kind, low, &stats->min );
    set_statistic( kind, high, &stats->max );
    set_statistic( kind, mean, &stats->mean );
    return ERROR_SUCCESS;
}
#endif

static PDH_STATUS raw_counter_frequency( DWORD type, const LONGLONG *timebase, double *frequency )
{
    switch (type & 0x00300000)
    {
    case PERF_TIMER_100NS:
        *frequency = 10000000.0;
        return ERROR_SUCCESS;
    case PERF_TIMER_TICK:
    case PERF_OBJECT_TIMER:
        if (!timebase) return PDH_INVALID_ARGUMENT;
        if (*timebase <= 0) return PDH_CALC_NEGATIVE_TIMEBASE;
        *frequency = (double)*timebase;
        return ERROR_SUCCESS;
    default:
        return PDH_INVALID_ARGUMENT;
    }
}

static PDH_STATUS calculate_raw_counter( DWORD type, const LONGLONG *timebase, const PDH_RAW_COUNTER *raw1,
                                         const PDH_RAW_COUNTER *raw2, double *result, BOOL *percent )
{
    BOOL delta = (type & PERF_DELTA_COUNTER) != 0;
    double numerator, denominator, frequency;
    PDH_STATUS ret;

    *percent = (type & 0xF0000000) == PERF_DISPLAY_PERCENT;

    if ((type & 0x00000C00) == PERF_TYPE_NUMBER)
    {
        *result = (double)raw1->FirstValue;
        return ERROR_SUCCESS;
    }
    /* TODO: text and zero-length counter types: the status Windows returns for them */
    if ((type & 0x00000C00) != PERF_TYPE_COUNTER) return PDH_INVALID_ARGUMENT;
    if ((type & 0x00070000) == PERF_COUNTER_BASE) return PDH_NO_DATA;

    switch (type & 0x00070000)
    {
    case PERF_COUNTER_VALUE:
        if (delta && !raw2) return PDH_CSTATUS_INVALID_DATA;
        *result = (double)(delta ? raw1->FirstValue - raw2->FirstValue : raw1->FirstValue);
        return ERROR_SUCCESS;

    case PERF_COUNTER_RATE:
    case PERF_COUNTER_QUEUELEN:
    case PERF_COUNTER_PRECISION:
        if (!raw2) return PDH_CSTATUS_INVALID_DATA;
        numerator = (double)(raw1->FirstValue - raw2->FirstValue);
        denominator = (double)(raw1->SecondValue - raw2->SecondValue);
        if (numerator < 0) return PDH_CALC_NEGATIVE_VALUE;
        if (denominator < 0) return PDH_CALC_NEGATIVE_DENOMINATOR;
        if (denominator == 0)
        {
            *result = 0.0;
            return ERROR_SUCCESS;
        }
        if ((type & 0xF0000000) == PERF_DISPLAY_PER_SEC ||
            ((type & 0x00070000) == PERF_COUNTER_RATE && (type & 0xF0000000) == PERF_DISPLAY_NO_SUFFIX))
        {
            if ((ret = raw_counter_frequency( type, timebase, &frequency ))) return ret;
            *result = numerator / (denominator / frequency);
            return ERROR_SUCCESS;
        }
        *result = numerator / denominator;
        if (type & PERF_INVERSE_COUNTER)
            *result = ((type & PERF_MULTI_COUNTER) ? (double)raw1->MultiCount : 1.0) - *result;
        if (*percent) *result *= 100.0;
        if (*result < 0) *result = 0.0;
        return ERROR_SUCCESS;

    case PERF_COUNTER_FRACTION:
        if (delta || (type & PERF_DELTA_BASE) || type == PERF_AVERAGE_BULK || type == PERF_AVERAGE_TIMER)
        {
            if (!raw2) return PDH_CSTATUS_INVALID_DATA;
            numerator = (double)(raw1->FirstValue - raw2->FirstValue);
            denominator = (double)(raw1->SecondValue - raw2->SecondValue);
        }
        else
        {
            numerator = (double)raw1->FirstValue;
            denominator = (double)raw1->SecondValue;
        }
        if (denominator < 0) return PDH_CALC_NEGATIVE_DENOMINATOR;
        if (denominator == 0)
        {
            *result = 0.0;
            return ERROR_SUCCESS;
        }
        if ((type & 0xF0000000) == PERF_DISPLAY_SECONDS)
        {
            if ((ret = raw_counter_frequency( type, timebase, &frequency ))) return ret;
            numerator /= frequency;
        }
        *result = numerator / denominator;
        if (*percent) *result *= 100.0;
        return ERROR_SUCCESS;

    case PERF_COUNTER_ELAPSED:
        if ((ret = raw_counter_frequency( type, timebase, &frequency ))) return ret;
        numerator = (double)(raw1->SecondValue - raw1->FirstValue);
        if (numerator < 0) return PDH_CALC_NEGATIVE_VALUE;
        *result = numerator / frequency;
        return ERROR_SUCCESS;

    default:
        return PDH_INVALID_ARGUMENT;
    }
}

/***********************************************************************
 *              PdhFormatFromRawValue   (PDH.@)
 */
PDH_STATUS WINAPI PdhFormatFromRawValue( DWORD type, DWORD format, LONGLONG *timebase, PPDH_RAW_COUNTER raw1,
                                         PPDH_RAW_COUNTER raw2, PPDH_FMT_COUNTERVALUE value )
{
    PDH_STATUS ret;
    double result;
    BOOL percent;

    TRACE("%#lx %#lx %p %p %p %p\n", type, format, timebase, raw1, raw2, value);

    if (!raw1 || !value) return PDH_INVALID_ARGUMENT;
    if (!(format & (PDH_FMT_LONG | PDH_FMT_LARGE | PDH_FMT_DOUBLE))) return PDH_INVALID_ARGUMENT;

    if ((ret = calculate_raw_counter( type, timebase, raw1, raw2, &result, &percent )))
    {
        value->largeValue = 0;
        value->CStatus = ret;
        return ret;
    }
    if (percent && !(type & PERF_MULTI_COUNTER) && !(format & PDH_FMT_NOCAP100) && result > 100.0)
        result = 100.0;
    if (format & PDH_FMT_1000) result *= 1000.0;

    value->CStatus = PDH_CSTATUS_VALID_DATA;
    if (format & PDH_FMT_LONG) value->longValue = (LONG)result;
    else if (format & PDH_FMT_LARGE) value->largeValue = (LONGLONG)result;
    else value->doubleValue = result;
    return ERROR_SUCCESS;
}


/***********************************************************************
 *              PdhCloseQuery   (PDH.@)
 */
PDH_STATUS WINAPI PdhCloseQuery( PDH_HQUERY handle )
{
    struct query *query = handle;
    struct list *item, *next;

    TRACE("%p\n", handle);

    EnterCriticalSection( &pdh_handle_cs );
    if (!query || query->magic != PDH_MAGIC_QUERY)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    if (query->thread)
    {
        HANDLE thread = query->thread;
        SetEvent( query->stop );
        LeaveCriticalSection( &pdh_handle_cs );

        WaitForSingleObject( thread, INFINITE );

        EnterCriticalSection( &pdh_handle_cs );
        if (query->magic != PDH_MAGIC_QUERY)
        {
            LeaveCriticalSection( &pdh_handle_cs );
            return ERROR_SUCCESS;
        }
        CloseHandle( query->stop );
        CloseHandle( query->thread );
        query->thread = NULL;
    }

    LIST_FOR_EACH_SAFE( item, next, &query->counters )
    {
        struct counter *counter = LIST_ENTRY( item, struct counter, entry );

        list_remove( &counter->entry );
        destroy_counter( counter );
    }

    destroy_query( query );

    LeaveCriticalSection( &pdh_handle_cs );
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhCollectQueryData   (PDH.@)
 */
PDH_STATUS WINAPI PdhCollectQueryData( PDH_HQUERY handle )
{
    struct query *query = handle;
    PDH_STATUS ret;

    TRACE("%p\n", handle);

    EnterCriticalSection( &pdh_handle_cs );
    if (!query || query->magic != PDH_MAGIC_QUERY)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    if (list_empty( &query->counters ))
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_NO_DATA;
    }

    ret = PerfSampleCounters( &query->counters );

    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

static DWORD CALLBACK collect_query_thread( void *arg )
{
    struct query *query = arg;
    DWORD interval = query->interval;
    HANDLE stop = query->stop;

    for (;;)
    {
        if (WaitForSingleObject( stop, interval ) != WAIT_TIMEOUT) ExitThread( 0 );

        EnterCriticalSection( &pdh_handle_cs );
        if (query->magic != PDH_MAGIC_QUERY)
        {
            LeaveCriticalSection( &pdh_handle_cs );
            ExitThread( PDH_INVALID_HANDLE );
        }

        PerfSampleCounters( &query->counters );

        if (!SetEvent( query->wait ))
        {
            LeaveCriticalSection( &pdh_handle_cs );
            ExitThread( 0 );
        }
        LeaveCriticalSection( &pdh_handle_cs );
    }
}

/***********************************************************************
 *              PdhCollectQueryDataEx   (PDH.@)
 */
PDH_STATUS WINAPI PdhCollectQueryDataEx( PDH_HQUERY handle, DWORD interval, HANDLE event )
{
    PDH_STATUS ret;
    struct query *query = handle;

    TRACE("%p %ld %p\n", handle, interval, event);

    EnterCriticalSection( &pdh_handle_cs );
    if (!query || query->magic != PDH_MAGIC_QUERY)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }
    if (list_empty( &query->counters ))
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_NO_DATA;
    }
    if (query->thread)
    {
        HANDLE thread = query->thread;
        SetEvent( query->stop );
        LeaveCriticalSection( &pdh_handle_cs );

        WaitForSingleObject( thread, INFINITE );

        EnterCriticalSection( &pdh_handle_cs );
        if (query->magic != PDH_MAGIC_QUERY)
        {
            LeaveCriticalSection( &pdh_handle_cs );
            return PDH_INVALID_HANDLE;
        }
        CloseHandle( query->thread );
        query->thread = NULL;
    }
    else if (!(query->stop = CreateEventW( NULL, FALSE, FALSE, NULL )))
    {
        ret = GetLastError();
        LeaveCriticalSection( &pdh_handle_cs );
        return ret;
    }
    query->wait = event;
    query->interval = interval * 1000;
    if (!(query->thread = CreateThread( NULL, 0, collect_query_thread, query, 0, NULL )))
    {
        ret = GetLastError();
        CloseHandle( query->stop );

        LeaveCriticalSection( &pdh_handle_cs );
        return ret;
    }

    LeaveCriticalSection( &pdh_handle_cs );
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhCollectQueryDataWithTime   (PDH.@)
 */
PDH_STATUS WINAPI PdhCollectQueryDataWithTime( PDH_HQUERY handle, LONGLONG *timestamp )
{
    struct query *query = handle;
    struct counter *counter;
    struct list *item;
    PDH_STATUS ret;

    TRACE("%p %p\n", handle, timestamp);

    if (!timestamp) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!query || query->magic != PDH_MAGIC_QUERY)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }
    if (list_empty( &query->counters ))
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_NO_DATA;
    }

    ret = PerfSampleCounters( &query->counters );

    item = list_head( &query->counters );
    counter = LIST_ENTRY( item, struct counter, entry );

    *timestamp = ((LONGLONG)counter->stamp.dwHighDateTime << 32) | counter->stamp.dwLowDateTime;

    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

/***********************************************************************
 *              PdhExpandWildCardPathA   (PDH.@)
 */
#ifndef __LIBERNT__
PDH_STATUS WINAPI PdhExpandWildCardPathA( LPCSTR szDataSource, LPCSTR szWildCardPath, LPSTR mszExpandedPathList, LPDWORD pcchPathListLength, DWORD dwFlags )
{
    FIXME("%s, %s, %p, %p, 0x%lx: stub\n", debugstr_a(szDataSource), debugstr_a(szWildCardPath), mszExpandedPathList, pcchPathListLength, dwFlags);
    return PDH_NOT_IMPLEMENTED;
}
#endif

/***********************************************************************
 *              PdhExpandWildCardPathW   (PDH.@)
 */
#ifndef __LIBERNT__
PDH_STATUS WINAPI PdhExpandWildCardPathW( LPCWSTR szDataSource, LPCWSTR szWildCardPath, LPWSTR mszExpandedPathList, LPDWORD pcchPathListLength, DWORD dwFlags )
{
    FIXME("%s, %s, %p, %p, 0x%lx: stub\n", debugstr_w(szDataSource), debugstr_w(szWildCardPath), mszExpandedPathList, pcchPathListLength, dwFlags);
    return PDH_NOT_IMPLEMENTED;
}
#endif

/***********************************************************************
 *              PdhExpandCounterPathA   (PDH.@)
 */
PDH_STATUS WINAPI PdhExpandCounterPathA( LPCSTR szWildCardPath, LPSTR mszExpandedPathList, LPDWORD pcchPathListLength )
{
    FIXME("%s, %p, %p: stub\n", debugstr_a(szWildCardPath), mszExpandedPathList, pcchPathListLength);
    return PdhExpandWildCardPathA(NULL, szWildCardPath, mszExpandedPathList, pcchPathListLength, 0);
}

/***********************************************************************
 *              PdhExpandCounterPathW   (PDH.@)
 */
PDH_STATUS WINAPI PdhExpandCounterPathW( LPCWSTR szWildCardPath, LPWSTR mszExpandedPathList, LPDWORD pcchPathListLength )
{
    FIXME("%s, %p, %p: stub\n", debugstr_w(szWildCardPath), mszExpandedPathList, pcchPathListLength);
    return PdhExpandWildCardPathW(NULL, szWildCardPath, mszExpandedPathList, pcchPathListLength, 0);
}

/***********************************************************************
 *              PdhGetCounterInfoA   (PDH.@)
 */
static PDH_STATUS get_counter_info( PDH_HCOUNTER handle, BOOL text, BOOL ansi, DWORD *size, void *info )
{
    struct counter *counter = handle;
    PDH_STATUS ret;

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
        ret = PDH_INVALID_HANDLE;
    else if (!size)
        ret = PDH_INVALID_ARGUMENT;
    else
        ret = PerfGetCounterInfo( counter, text, ansi, size, info );
    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

PDH_STATUS WINAPI PdhGetCounterInfoA( PDH_HCOUNTER handle, BOOLEAN text, LPDWORD size, PPDH_COUNTER_INFO_A info )
{
    TRACE("%p %d %p %p\n", handle, text, size, info);

    return get_counter_info( handle, text, TRUE, size, info );
}

/***********************************************************************
 *              PdhGetCounterInfoW   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetCounterInfoW( PDH_HCOUNTER handle, BOOLEAN text, LPDWORD size, PPDH_COUNTER_INFO_W info )
{
    TRACE("%p %d %p %p\n", handle, text, size, info);

    return get_counter_info( handle, text, FALSE, size, info );
}

/***********************************************************************
 *              PdhGetCounterTimeBase   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetCounterTimeBase( PDH_HCOUNTER handle, LONGLONG *base )
{
    struct counter *counter = handle;

    TRACE("%p %p\n", handle, base);

    if (!base) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    *base = counter->base;

    LeaveCriticalSection( &pdh_handle_cs );
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhGetDllVersion   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetDllVersion( LPDWORD version )
{
    if (!version)
        return PDH_INVALID_ARGUMENT;

    *version = PDH_VERSION;

    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhGetFormattedCounterValue   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetFormattedCounterValue( PDH_HCOUNTER handle, DWORD format,
                                               LPDWORD type, PPDH_FMT_COUNTERVALUE value )
{
    PDH_STATUS ret;
    struct counter *counter = handle;

    TRACE("%p %lx %p %p\n", handle, format, type, value);

    if (!value) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }
    if (!(ret = PerfGetFormattedValue( counter, format, value )) && type)
        *type = counter->type;

    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

/***********************************************************************
 *              PdhGetFormattedCounterArrayW   (PDH.@)
 */
static PDH_STATUS get_value_array( PDH_HCOUNTER handle, BOOL raw, DWORD format, BOOL ansi, DWORD *size, DWORD *count,
                                   void *buffer )
{
    struct counter *counter = handle;
    PDH_STATUS ret;

    if (!size || !count || !handle) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (counter->magic != PDH_MAGIC_COUNTER)
        ret = PDH_INVALID_HANDLE;
    else
        ret = PerfGetValueArray( counter, raw, format, ansi, size, count, buffer );
    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

PDH_STATUS WINAPI PdhGetFormattedCounterArrayW( PDH_HCOUNTER handle, DWORD format,
                                                 LPDWORD bufsize, LPDWORD count,
                                                 PPDH_FMT_COUNTERVALUE_ITEM_W buffer )
{
    TRACE("%p %lx %p %p %p\n", handle, format, bufsize, count, buffer);

    return get_value_array( handle, FALSE, format, FALSE, bufsize, count, buffer );
}

/***********************************************************************
 *              PdhGetFormattedCounterArrayA   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetFormattedCounterArrayA( PDH_HCOUNTER handle, DWORD format,
                                                 LPDWORD bufsize, LPDWORD count,
                                                 PPDH_FMT_COUNTERVALUE_ITEM_A buffer )
{
    TRACE("%p %lx %p %p %p\n", handle, format, bufsize, count, buffer);

    return get_value_array( handle, FALSE, format, TRUE, bufsize, count, buffer );
}

/***********************************************************************
 *              PdhGetRawCounterValue   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetRawCounterValue( PDH_HCOUNTER handle, LPDWORD type,
                                         PPDH_RAW_COUNTER value )
{
    struct counter *counter = handle;
    PDH_STATUS ret;

    TRACE("%p %p %p\n", handle, type, value);

    if (!value) return PDH_INVALID_ARGUMENT;

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    ret = PerfGetRawValue( counter, value );

    if (type) *type = counter->type;

    LeaveCriticalSection( &pdh_handle_cs );
    return ret;
}

/***********************************************************************
 *              PdhLookupPerfIndexByNameA   (PDH.@)
 */
PDH_STATUS WINAPI PdhLookupPerfIndexByNameA( LPCSTR machine, LPCSTR name, LPDWORD index )
{
    PDH_STATUS ret;
    WCHAR *machineW = NULL;
    WCHAR *nameW;

    TRACE("%s %s %p\n", debugstr_a(machine), debugstr_a(name), index);

    if (!name) return PDH_INVALID_ARGUMENT;

    if (machine && !(machineW = pdh_strdup_aw( machine ))) return PDH_MEMORY_ALLOCATION_FAILURE;

    if (!(nameW = pdh_strdup_aw( name )))
        return PDH_MEMORY_ALLOCATION_FAILURE;

    ret = PdhLookupPerfIndexByNameW( machineW, nameW, index );

    free( nameW );
    free( machineW );
    return ret;
}

/***********************************************************************
 *              PdhLookupPerfIndexByNameW   (PDH.@)
 */
PDH_STATUS WINAPI PdhLookupPerfIndexByNameW( LPCWSTR machine, LPCWSTR name, LPDWORD index )
{
    DWORD found;

    TRACE("%s %s %p\n", debugstr_w(machine), debugstr_w(name), index);

    if (!name || !*name || !index) return PDH_INVALID_ARGUMENT;

    if (machine)
    {
        FIXME("remote machine not supported\n");
        return PDH_CSTATUS_NO_MACHINE;
    }
    if (!(found = PerfFindText( name, lstrlenW( name ), 0 ))) return PDH_STRING_NOT_FOUND;
    *index = found;
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhLookupPerfNameByIndexA   (PDH.@)
 */
PDH_STATUS WINAPI PdhLookupPerfNameByIndexA( LPCSTR machine, DWORD index, LPSTR buffer, LPDWORD size )
{
    const WCHAR *text;
    DWORD required;

    TRACE("%s %ld %p %p\n", debugstr_a(machine), index, buffer, size);

    if (!size) return PDH_INVALID_ARGUMENT;
    if (machine)
    {
        FIXME("remote machine not supported\n");
        return PDH_CSTATUS_NO_MACHINE;
    }
    if (!(text = PerfGetText( index ))) return PDH_INVALID_ARGUMENT;
    required = WideCharToMultiByte( CP_ACP, 0, text, -1, NULL, 0, NULL, NULL );
    if (!buffer || *size < required)
    {
        if (buffer && *size) buffer[0] = 0;
        *size = required;
        return PDH_MORE_DATA;
    }
    WideCharToMultiByte( CP_ACP, 0, text, -1, buffer, required, NULL, NULL );
    *size = required;
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhLookupPerfNameByIndexW   (PDH.@)
 */
PDH_STATUS WINAPI PdhLookupPerfNameByIndexW( LPCWSTR machine, DWORD index, LPWSTR buffer, LPDWORD size )
{
    const WCHAR *text;
    DWORD required;

    TRACE("%s %ld %p %p\n", debugstr_w(machine), index, buffer, size);

    if (!size) return PDH_INVALID_ARGUMENT;
    if (machine)
    {
        FIXME("remote machine not supported\n");
        return PDH_CSTATUS_NO_MACHINE;
    }
    if (!(text = PerfGetText( index ))) return PDH_INVALID_ARGUMENT;
    required = lstrlenW( text ) + 1;
    if (!buffer || *size < required)
    {
        if (buffer && *size) buffer[0] = 0;
        *size = required;
        return PDH_MORE_DATA;
    }
    memcpy( buffer, text, required * sizeof(WCHAR) );
    *size = required;
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhOpenQueryA   (PDH.@)
 */
PDH_STATUS WINAPI PdhOpenQueryA( LPCSTR source, DWORD_PTR userdata, PDH_HQUERY *query )
{
    PDH_STATUS ret;
    WCHAR *sourceW = NULL;

    TRACE("%s %Ix %p\n", debugstr_a(source), userdata, query);

    if (source && !(sourceW = pdh_strdup_aw( source ))) return PDH_MEMORY_ALLOCATION_FAILURE;

    ret = PdhOpenQueryW( sourceW, userdata, query );
    free( sourceW );

    return ret;
}

/***********************************************************************
 *              PdhOpenQueryW   (PDH.@)
 */
PDH_STATUS WINAPI PdhOpenQueryW( LPCWSTR source, DWORD_PTR userdata, PDH_HQUERY *handle )
{
    struct query *query;

    TRACE("%s %Ix %p\n", debugstr_w(source), userdata, handle);

    if (!handle) return PDH_INVALID_ARGUMENT;

    if (source)
    {
        FIXME("log file data source not supported\n");
        return PDH_INVALID_ARGUMENT;
    }
    if ((query = create_query()))
    {
        query->user = userdata;
        *handle = query;

        return ERROR_SUCCESS;
    }
    return PDH_MEMORY_ALLOCATION_FAILURE;
}

/***********************************************************************
 *              PdhRemoveCounter   (PDH.@)
 */
PDH_STATUS WINAPI PdhRemoveCounter( PDH_HCOUNTER handle )
{
    struct counter *counter = handle;

    TRACE("%p\n", handle);

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }

    list_remove( &counter->entry );
    destroy_counter( counter );

    LeaveCriticalSection( &pdh_handle_cs );
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhSetCounterScaleFactor   (PDH.@)
 */
PDH_STATUS WINAPI PdhSetCounterScaleFactor( PDH_HCOUNTER handle, LONG factor )
{
    struct counter *counter = handle;

    TRACE("%p\n", handle);

    EnterCriticalSection( &pdh_handle_cs );
    if (!counter || counter->magic != PDH_MAGIC_COUNTER)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_HANDLE;
    }
    if (factor < PDH_MIN_SCALE || factor > PDH_MAX_SCALE)
    {
        LeaveCriticalSection( &pdh_handle_cs );
        return PDH_INVALID_ARGUMENT;
    }

    counter->scale = factor;

    LeaveCriticalSection( &pdh_handle_cs );
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhValidatePathA   (PDH.@)
 */
PDH_STATUS WINAPI PdhValidatePathA( LPCSTR path )
{
    PDH_STATUS ret;
    WCHAR *pathW;

    TRACE("%s\n", debugstr_a(path));

    if (!path) return PDH_INVALID_ARGUMENT;
    if (!(pathW = pdh_strdup_aw( path ))) return PDH_MEMORY_ALLOCATION_FAILURE;

    ret = PdhValidatePathW( pathW );

    free( pathW );
    return ret;
}

/***********************************************************************
 *              PdhValidatePathW   (PDH.@)
 */
PDH_STATUS WINAPI PdhValidatePathW( LPCWSTR path )
{
    TRACE("%s\n", debugstr_w(path));

    return PerfValidatePath( path );
}

/***********************************************************************
 *              PdhVbAddCounter   (PDH.@)
 */
PDH_STATUS WINAPI PdhVbAddCounter( PDH_HQUERY query, LPCSTR path, PDH_HCOUNTER *counter )
{
    FIXME("%p, %s, %p: stub!\n", query, debugstr_a(path), counter);

    if (!path) return PDH_INVALID_ARGUMENT;

    return PDH_NOT_IMPLEMENTED;
}

/***********************************************************************
 *              PdhVbGetDoubleCounterValue   (PDH.@)
 */
double WINAPI PdhVbGetDoubleCounterValue( PDH_HCOUNTER handle, PDH_STATUS *counter_status )
{
    PDH_FMT_COUNTERVALUE value;
    PDH_STATUS status;

    TRACE( "%p %p\n", handle, counter_status );

    memset( &value, 0, sizeof(value) );
    status = PdhGetFormattedCounterValue( handle, PDH_FMT_DOUBLE, NULL, &value );

    if (counter_status) *counter_status = status;
    return value.doubleValue;
}

/***********************************************************************
 *              PdhValidatePathExA   (PDH.@)
 */
PDH_STATUS WINAPI PdhValidatePathExA( PDH_HLOG source, LPCSTR path )
{
    TRACE("%p %s\n", source, debugstr_a(path));

    if (source)
    {
        FIXME("log file data source not supported\n");
        return ERROR_SUCCESS;
    }
    return PdhValidatePathA( path );
}

/***********************************************************************
 *              PdhValidatePathExW   (PDH.@)
 */
PDH_STATUS WINAPI PdhValidatePathExW( PDH_HLOG source, LPCWSTR path )
{
    TRACE("%p %s\n", source, debugstr_w(path));

    if (source)
    {
        FIXME("log file data source not supported\n");
        return ERROR_SUCCESS;
    }
    return PdhValidatePathW( path );
}

/***********************************************************************
 *              PdhMakeCounterPathA   (PDH.@)
 */
PDH_STATUS WINAPI PdhMakeCounterPathA( PDH_COUNTER_PATH_ELEMENTS_A *e, LPSTR buffer,
                                       LPDWORD buflen, DWORD flags )
{
    PDH_STATUS ret = PDH_MEMORY_ALLOCATION_FAILURE;
    PDH_COUNTER_PATH_ELEMENTS_W eW;
    WCHAR *bufferW;
    DWORD buflenW;

    TRACE("%p %p %p 0x%08lx\n", e, buffer, buflen, flags);

    if (!e || !buflen) return PDH_INVALID_ARGUMENT;

    memset( &eW, 0, sizeof(eW) );
    if (e->szMachineName    && !(eW.szMachineName    = pdh_strdup_aw( e->szMachineName ))) goto done;
    if (e->szObjectName     && !(eW.szObjectName     = pdh_strdup_aw( e->szObjectName ))) goto done;
    if (e->szInstanceName   && !(eW.szInstanceName   = pdh_strdup_aw( e->szInstanceName ))) goto done;
    if (e->szParentInstance && !(eW.szParentInstance = pdh_strdup_aw( e->szParentInstance ))) goto done;
    if (e->szCounterName    && !(eW.szCounterName    = pdh_strdup_aw( e->szCounterName ))) goto done;
    eW.dwInstanceIndex = e->dwInstanceIndex;

    buflenW = 0;
    ret = PdhMakeCounterPathW( &eW, NULL, &buflenW, flags );
    if (ret == PDH_MORE_DATA)
    {
        if ((bufferW = malloc( buflenW * sizeof(WCHAR) )))
        {
            if (!(ret = PdhMakeCounterPathW( &eW, bufferW, &buflenW, flags )))
            {
                int len = WideCharToMultiByte(CP_ACP, 0, bufferW, -1, NULL, 0, NULL, NULL);
                if (*buflen >= len) WideCharToMultiByte(CP_ACP, 0, bufferW, -1, buffer, *buflen, NULL, NULL);
                else ret = PDH_MORE_DATA;
                *buflen = len;
            }
            free( bufferW );
        }
        else
            ret = PDH_MEMORY_ALLOCATION_FAILURE;
    }

done:
    free( eW.szMachineName );
    free( eW.szObjectName );
    free( eW.szInstanceName );
    free( eW.szParentInstance );
    free( eW.szCounterName );
    return ret;
}

#ifdef __LIBERNT__
static void split_instance( const WCHAR *text, SIZE_T len, struct parsed_counter_path *parsed )
{
    SIZE_T i, hash = len;

    parsed->parent = NULL;
    parsed->parent_len = 0;
    for (i = 0; i < len; i++)
    {
        if (text[i] == '/')
        {
            parsed->parent = text;
            parsed->parent_len = i;
            text += i + 1;
            len -= i + 1;
            break;
        }
    }
    parsed->index = 0;
    for (i = len; i > 0; i--)
    {
        if (text[i - 1] == '#')
        {
            hash = i - 1;
            break;
        }
    }
    if (hash < len && hash > 0 && hash + 1 < len)
    {
        DWORD index = 0;

        for (i = hash + 1; i < len && text[i] >= '0' && text[i] <= '9'; i++)
            index = index * 10 + (text[i] - '0');
        if (i == len)
        {
            parsed->index = index;
            len = hash;
        }
    }
    parsed->instance = len ? text : NULL;
    parsed->instance_len = len;
    if (!len)
    {
        parsed->parent = NULL;
        parsed->parent_len = 0;
        parsed->index = PERF_NO_UNIQUE_ID;
    }
}

PDH_STATUS parse_counter_path( const WCHAR *path, struct parsed_counter_path *parsed )
{
    SIZE_T len = lstrlenW( path ), last, end, start, open, depth;
    DWORD size = ARRAY_SIZE(parsed->local) - 2;

    for (last = len; last > 0 && path[last - 1] != '\\'; last--) ;
    if (!last) return PDH_INVALID_PATH;
    parsed->counter = path + last;
    parsed->counter_len = len - last;
    end = last - 1;
    parsed->instance = parsed->parent = NULL;
    parsed->instance_len = parsed->parent_len = 0;
    parsed->index = PERF_NO_UNIQUE_ID;
    if (end && path[end - 1] == ')')
    {
        depth = 0;
        for (open = end; open > 0; open--)
        {
            if (path[open - 1] == ')') depth++;
            else if (path[open - 1] == '(' && !--depth) break;
        }
        if (!open) return PDH_INVALID_PATH;
        split_instance( path + open, end - 1 - open, parsed );
        end = open - 1;
    }
    for (start = end; start > 0 && path[start - 1] != '\\'; start--) ;
    if (!start || start == end) return PDH_INVALID_PATH;
    parsed->object = path + start;
    parsed->object_len = end - start;
    if (start == 1)
    {
        parsed->local[0] = parsed->local[1] = '\\';
        if (!GetComputerNameW( parsed->local + 2, &size )) return PDH_CSTATUS_NO_MACHINE;
        parsed->machine = parsed->local;
        parsed->machine_len = lstrlenW( parsed->local );
    }
    else
    {
        if (start < 4 || path[0] != '\\' || path[1] != '\\') return PDH_INVALID_PATH;
        parsed->machine = path;
        parsed->machine_len = start - 1;
    }
    return ERROR_SUCCESS;
}

static SIZE_T string_size( const WCHAR *text, SIZE_T len, BOOL ansi )
{
    if (!text) return 0;
    return ansi ? WideCharToMultiByte( CP_ACP, 0, text, len, NULL, 0, NULL, NULL ) + 1 : (len + 1) * sizeof(WCHAR);
}

static void *put_string( BYTE **next, const WCHAR *text, SIZE_T len, BOOL ansi )
{
    void *start = *next;

    if (!text) return NULL;
    if (ansi)
    {
        int written = WideCharToMultiByte( CP_ACP, 0, text, len, (char *)*next, len * 4, NULL, NULL );
        (*next)[written] = 0;
        *next += written + 1;
    }
    else
    {
        memcpy( *next, text, len * sizeof(WCHAR) );
        ((WCHAR *)*next)[len] = 0;
        *next += (len + 1) * sizeof(WCHAR);
    }
    return start;
}

static PDH_STATUS layout_counter_path( const struct parsed_counter_path *parsed, PDH_COUNTER_PATH_ELEMENTS_W *elements,
                                       DWORD *size, BOOL ansi )
{
    SIZE_T needed = sizeof(PDH_COUNTER_PATH_ELEMENTS_W);
    BYTE *next;

    needed += string_size( parsed->machine, parsed->machine_len, ansi );
    needed = (needed + 3) & ~(SIZE_T)3;
    needed += string_size( parsed->object, parsed->object_len, ansi );
    needed += string_size( parsed->instance, parsed->instance_len, ansi );
    needed += string_size( parsed->parent, parsed->parent_len, ansi );
    needed += string_size( parsed->counter, parsed->counter_len, ansi );
    if (!elements || *size < needed)
    {
        *size = needed;
        return PDH_MORE_DATA;
    }
    next = (BYTE *)(elements + 1);
    elements->szMachineName = put_string( &next, parsed->machine, parsed->machine_len, ansi );
    next = (BYTE *)(((ULONG_PTR)next + 3) & ~(ULONG_PTR)3);
    elements->szObjectName = put_string( &next, parsed->object, parsed->object_len, ansi );
    elements->szInstanceName = put_string( &next, parsed->instance, parsed->instance_len, ansi );
    elements->szParentInstance = put_string( &next, parsed->parent, parsed->parent_len, ansi );
    elements->dwInstanceIndex = parsed->index;
    elements->szCounterName = put_string( &next, parsed->counter, parsed->counter_len, ansi );
    *size = needed;
    return ERROR_SUCCESS;
}

PDH_STATUS WINAPI PdhParseCounterPathW( LPCWSTR path, PDH_COUNTER_PATH_ELEMENTS_W *elements, LPDWORD size, DWORD flags )
{
    struct parsed_counter_path parsed;
    PDH_STATUS ret;

    TRACE( "%s %p %p %#lx\n", debugstr_w(path), elements, size, flags );

    if (!path || !*path || !size || (elements && !*size)) return PDH_INVALID_ARGUMENT;
    if ((ret = parse_counter_path( path, &parsed ))) return ret;
    return layout_counter_path( &parsed, elements, size, FALSE );
}

PDH_STATUS WINAPI PdhParseCounterPathA( LPCSTR path, PDH_COUNTER_PATH_ELEMENTS_A *elements, LPDWORD size, DWORD flags )
{
    struct parsed_counter_path parsed;
    PDH_STATUS ret;
    WCHAR *pathW;

    TRACE( "%s %p %p %#lx\n", debugstr_a(path), elements, size, flags );

    if (!path || !*path || !size || (elements && !*size)) return PDH_INVALID_ARGUMENT;
    if (!(pathW = pdh_strdup_aw( path ))) return PDH_MEMORY_ALLOCATION_FAILURE;
    if (!(ret = parse_counter_path( pathW, &parsed )))
        ret = layout_counter_path( &parsed, (PDH_COUNTER_PATH_ELEMENTS_W *)elements, size, TRUE );
    free( pathW );
    return ret;
}

static PDH_STATUS parse_instance_name( const WCHAR *text, struct parsed_counter_path *parsed )
{
    SIZE_T len;

    if (!text || !(len = lstrlenW( text ))) return PDH_INVALID_ARGUMENT;
    split_instance( text, len, parsed );
    if (!parsed->instance) return PDH_INVALID_INSTANCE;
    return ERROR_SUCCESS;
}

PDH_STATUS WINAPI PdhParseInstanceNameW( LPCWSTR text, LPWSTR instance, LPDWORD instance_len, LPWSTR parent,
                                         LPDWORD parent_len, LPDWORD index )
{
    struct parsed_counter_path parsed;
    DWORD need_instance, need_parent;
    PDH_STATUS ret;

    TRACE( "%s %p %p %p %p %p\n", debugstr_w(text), instance, instance_len, parent, parent_len, index );

    if (!instance_len || !parent_len || !index) return PDH_INVALID_ARGUMENT;
    if ((ret = parse_instance_name( text, &parsed ))) return ret;
    need_instance = parsed.instance_len + 1;
    need_parent = parsed.parent_len + 1;
    *index = parsed.index;
    if (!instance || !parent || *instance_len < need_instance || *parent_len < need_parent)
    {
        *instance_len = need_instance;
        *parent_len = need_parent;
        return PDH_MORE_DATA;
    }
    memcpy( instance, parsed.instance, parsed.instance_len * sizeof(WCHAR) );
    instance[parsed.instance_len] = 0;
    if (parsed.parent_len) memcpy( parent, parsed.parent, parsed.parent_len * sizeof(WCHAR) );
    parent[parsed.parent_len] = 0;
    *instance_len = need_instance;
    *parent_len = need_parent;
    return ERROR_SUCCESS;
}

PDH_STATUS WINAPI PdhParseInstanceNameA( LPCSTR text, LPSTR instance, LPDWORD instance_len, LPSTR parent,
                                         LPDWORD parent_len, LPDWORD index )
{
    struct parsed_counter_path parsed;
    DWORD need_instance, need_parent;
    PDH_STATUS ret;
    WCHAR *textW;

    TRACE( "%s %p %p %p %p %p\n", debugstr_a(text), instance, instance_len, parent, parent_len, index );

    if (!instance_len || !parent_len || !index || !text || !*text) return PDH_INVALID_ARGUMENT;
    if (!(textW = pdh_strdup_aw( text ))) return PDH_MEMORY_ALLOCATION_FAILURE;
    if ((ret = parse_instance_name( textW, &parsed )))
    {
        free( textW );
        return ret;
    }
    need_instance = string_size( parsed.instance, parsed.instance_len, TRUE );
    need_parent = parsed.parent ? string_size( parsed.parent, parsed.parent_len, TRUE ) : 1;
    *index = parsed.index;
    if (!instance || !parent || *instance_len < need_instance || *parent_len < need_parent)
    {
        *instance_len = need_instance;
        *parent_len = need_parent;
        free( textW );
        return PDH_MORE_DATA;
    }
    WideCharToMultiByte( CP_ACP, 0, parsed.instance, parsed.instance_len, instance, need_instance, NULL, NULL );
    instance[need_instance - 1] = 0;
    if (parsed.parent)
        WideCharToMultiByte( CP_ACP, 0, parsed.parent, parsed.parent_len, parent, need_parent, NULL, NULL );
    parent[need_parent - 1] = 0;
    *instance_len = need_instance;
    *parent_len = need_parent;
    free( textW );
    return ERROR_SUCCESS;
}

static PDH_STATUS write_stringW( const WCHAR *text, WCHAR *buffer, DWORD *size )
{
    DWORD needed = lstrlenW( text ) + 1;

    if (!buffer || *size < needed)
    {
        *size = needed;
        return PDH_MORE_DATA;
    }
    memcpy( buffer, text, needed * sizeof(WCHAR) );
    *size = needed;
    return ERROR_SUCCESS;
}

static PDH_STATUS write_stringA( const WCHAR *text, char *buffer, DWORD *size )
{
    DWORD needed = WideCharToMultiByte( CP_ACP, 0, text, -1, NULL, 0, NULL, NULL );

    if (!buffer || *size < needed)
    {
        *size = needed;
        return PDH_MORE_DATA;
    }
    WideCharToMultiByte( CP_ACP, 0, text, -1, buffer, *size, NULL, NULL );
    *size = needed;
    return ERROR_SUCCESS;
}

BOOL WINAPI PdhIsRealTimeQuery( PDH_HQUERY handle )
{
    struct query *query = handle;

    TRACE( "%p\n", handle );

    return query && query->magic == PDH_MAGIC_QUERY;
}

PDH_STATUS WINAPI PdhGetDefaultPerfObjectW( LPCWSTR source, LPCWSTR machine, LPWSTR object, LPDWORD size )
{
    TRACE( "%s %s %p %p\n", debugstr_w(source), debugstr_w(machine), object, size );

    if (!size) return PDH_INVALID_ARGUMENT;
    return write_stringW( L"Processor", object, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfObjectA( LPCSTR source, LPCSTR machine, LPSTR object, LPDWORD size )
{
    TRACE( "%s %s %p %p\n", debugstr_a(source), debugstr_a(machine), object, size );

    if (!size) return PDH_INVALID_ARGUMENT;
    return write_stringA( L"Processor", object, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfCounterW( LPCWSTR source, LPCWSTR machine, LPCWSTR object, LPWSTR counter,
                                             LPDWORD size )
{
    const WCHAR *name;
    PDH_STATUS ret;

    TRACE( "%s %s %s %p %p\n", debugstr_w(source), debugstr_w(machine), debugstr_w(object), counter, size );

    if (!object || !size) return PDH_INVALID_ARGUMENT;
    if ((ret = PerfGetDefaultCounter( object, &name ))) return ret;
    return write_stringW( name, counter, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfCounterA( LPCSTR source, LPCSTR machine, LPCSTR object, LPSTR counter,
                                             LPDWORD size )
{
    const WCHAR *name;
    PDH_STATUS ret;
    WCHAR *objectW;

    TRACE( "%s %s %s %p %p\n", debugstr_a(source), debugstr_a(machine), debugstr_a(object), counter, size );

    if (!object || !size) return PDH_INVALID_ARGUMENT;
    if (!(objectW = pdh_strdup_aw( object ))) return PDH_MEMORY_ALLOCATION_FAILURE;
    ret = PerfGetDefaultCounter( objectW, &name );
    free( objectW );
    if (ret) return ret;
    return write_stringA( name, counter, size );
}

PDH_STATUS WINAPI PdhTranslate009CounterW( LPWSTR path, LPWSTR translated, LPDWORD size )
{
    struct parsed_counter_path parsed;
    PDH_STATUS ret;

    TRACE( "%s %p %p\n", debugstr_w(path), translated, size );

    if (!path || !*path || !size) return PDH_INVALID_ARGUMENT;
    if ((ret = parse_counter_path( path, &parsed ))) return ret;
    ret = PerfValidatePath( path );
    if (ret && ret != PDH_CSTATUS_NO_INSTANCE) return ret;
    return write_stringW( path, translated, size );
}

static PDH_STATUS expand_wildcard_path( const WCHAR *source, const WCHAR *path, DWORD flags, WCHAR **result,
                                        SIZE_T *result_len )
{
    *result = NULL;
    *result_len = 0;
    if (!path) return PDH_INVALID_ARGUMENT;
    if (source && *source)
    {
        if (GetFileAttributesW( source ) == INVALID_FILE_ATTRIBUTES) return PDH_FILE_NOT_FOUND;
        FIXME( "log files are not supported: %s\n", debugstr_w(source) );
        return PDH_NOT_IMPLEMENTED;
    }
    return PerfExpandPath( path, flags, result, result_len );
}

PDH_STATUS WINAPI PdhExpandWildCardPathW( LPCWSTR source, LPCWSTR path, LPWSTR list, LPDWORD size, DWORD flags )
{
    WCHAR *expanded;
    SIZE_T length;
    PDH_STATUS ret;

    TRACE( "%s %s %p %p %#lx\n", debugstr_w(source), debugstr_w(path), list, size, flags );

    if (!size || (!list && *size)) return PDH_INVALID_ARGUMENT;
    if ((ret = expand_wildcard_path( source, path, flags, &expanded, &length ))) return ret;
    if (!length)
    {
        if (list) list[0] = 0;
        *size = 0;
        return ERROR_SUCCESS;
    }
    if (!list || *size < length)
        ret = PDH_MORE_DATA;
    else
        memcpy( list, expanded, length * sizeof(WCHAR) );
    *size = length;
    free( expanded );
    return ret;
}

PDH_STATUS WINAPI PdhExpandWildCardPathA( LPCSTR source, LPCSTR path, LPSTR list, LPDWORD size, DWORD flags )
{
    WCHAR *sourceW = NULL, *pathW = NULL, *expanded = NULL;
    SIZE_T length;
    DWORD needed;
    PDH_STATUS ret;

    TRACE( "%s %s %p %p %#lx\n", debugstr_a(source), debugstr_a(path), list, size, flags );

    if (!size || !path || (!list && *size)) return PDH_INVALID_ARGUMENT;
    if ((source && !(sourceW = pdh_strdup_aw( source ))) || !(pathW = pdh_strdup_aw( path )))
    {
        ret = PDH_MEMORY_ALLOCATION_FAILURE;
        goto done;
    }
    if ((ret = expand_wildcard_path( sourceW, pathW, flags, &expanded, &length ))) goto done;
    if (!length)
    {
        if (list) list[0] = 0;
        *size = 0;
        goto done;
    }
    needed = WideCharToMultiByte( CP_ACP, 0, expanded, length, NULL, 0, NULL, NULL );
    if (!list || *size < needed)
        ret = PDH_MORE_DATA;
    else
        WideCharToMultiByte( CP_ACP, 0, expanded, length, list, needed, NULL, NULL );
    *size = needed;
done:
    free( sourceW );
    free( pathW );
    free( expanded );
    return ret;
}

PDH_STATUS WINAPI PdhOpenQueryH( PDH_HLOG source, DWORD_PTR userdata, PDH_HQUERY *query )
{
    TRACE( "%p %Ix %p\n", source, userdata, query );

    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_ARGUMENT;
    return PdhOpenQueryW( NULL, userdata, query );
}

PDH_STATUS WINAPI PdhCloseLog( PDH_HLOG source, DWORD flags )
{
    TRACE( "%p %#lx\n", source, flags );

    return source == H_REALTIME_DATASOURCE ? ERROR_SUCCESS : PDH_INVALID_HANDLE;
}

PDH_STATUS WINAPI PdhEnumObjectsHW( PDH_HLOG source, LPCWSTR machine, PZZWSTR list, LPDWORD size, DWORD detail,
                                    BOOL refresh )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumObjectsW( NULL, machine, list, size, detail, refresh );
}

PDH_STATUS WINAPI PdhEnumObjectsHA( PDH_HLOG source, LPCSTR machine, PZZSTR list, LPDWORD size, DWORD detail,
                                    BOOL refresh )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumObjectsA( NULL, machine, list, size, detail, refresh );
}

PDH_STATUS WINAPI PdhEnumObjectItemsHW( PDH_HLOG source, LPCWSTR machine, LPCWSTR object, PZZWSTR counters,
                                        LPDWORD counters_size, PZZWSTR instances, LPDWORD instances_size,
                                        DWORD detail, DWORD flags )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumObjectItemsW( NULL, machine, object, counters, counters_size, instances, instances_size, detail,
                                flags );
}

PDH_STATUS WINAPI PdhEnumObjectItemsHA( PDH_HLOG source, LPCSTR machine, LPCSTR object, PZZSTR counters,
                                        LPDWORD counters_size, PZZSTR instances, LPDWORD instances_size,
                                        DWORD detail, DWORD flags )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumObjectItemsA( NULL, machine, object, counters, counters_size, instances, instances_size, detail,
                                flags );
}

PDH_STATUS WINAPI PdhExpandWildCardPathHW( PDH_HLOG source, LPCWSTR path, PZZWSTR list, LPDWORD size, DWORD flags )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhExpandWildCardPathW( NULL, path, list, size, flags );
}

PDH_STATUS WINAPI PdhExpandWildCardPathHA( PDH_HLOG source, LPCSTR path, PZZSTR list, LPDWORD size, DWORD flags )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhExpandWildCardPathA( NULL, path, list, size, flags );
}

PDH_STATUS WINAPI PdhEnumMachinesHW( PDH_HLOG source, PZZWSTR list, LPDWORD size )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumMachinesW( NULL, list, size );
}

PDH_STATUS WINAPI PdhEnumMachinesHA( PDH_HLOG source, PZZSTR list, LPDWORD size )
{
    if (source != H_REALTIME_DATASOURCE) return PDH_INVALID_HANDLE;
    return PdhEnumMachinesA( NULL, list, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfObjectHW( PDH_HLOG source, LPCWSTR machine, LPWSTR object, LPDWORD size )
{
    if (source != H_REALTIME_DATASOURCE && size)
    {
        if (object && *size) object[0] = 0;
        *size = 0;
        return ERROR_SUCCESS;
    }
    return PdhGetDefaultPerfObjectW( NULL, machine, object, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfObjectHA( PDH_HLOG source, LPCSTR machine, LPSTR object, LPDWORD size )
{
    if (source != H_REALTIME_DATASOURCE && size)
    {
        if (object && *size) object[0] = 0;
        *size = 0;
        return ERROR_SUCCESS;
    }
    return PdhGetDefaultPerfObjectA( NULL, machine, object, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfCounterHW( PDH_HLOG source, LPCWSTR machine, LPCWSTR object, LPWSTR counter,
                                              LPDWORD size )
{
    return PdhGetDefaultPerfCounterW( NULL, machine, object, counter, size );
}

PDH_STATUS WINAPI PdhGetDefaultPerfCounterHA( PDH_HLOG source, LPCSTR machine, LPCSTR object, LPSTR counter,
                                              LPDWORD size )
{
    return PdhGetDefaultPerfCounterA( NULL, machine, object, counter, size );
}
#endif

/***********************************************************************
 *              PdhMakeCounterPathW   (PDH.@)
 */
PDH_STATUS WINAPI PdhMakeCounterPathW( PDH_COUNTER_PATH_ELEMENTS_W *e, LPWSTR buffer,
                                       LPDWORD buflen, DWORD flags )
{
    WCHAR path[PDH_MAX_COUNTER_NAME], instance[12];
    PDH_STATUS ret = ERROR_SUCCESS;
    DWORD len;

    TRACE("%p %p %p 0x%08lx\n", e, buffer, buflen, flags);

    if (flags) FIXME("unimplemented flags 0x%08lx\n", flags);

    if (!e || !e->szCounterName || !e->szObjectName || !buflen)
        return PDH_INVALID_ARGUMENT;

    path[0] = 0;
    if (e->szMachineName)
    {
        lstrcatW(path, L"\\\\");
        lstrcatW(path, e->szMachineName);
    }
    lstrcatW(path, L"\\");
    lstrcatW(path, e->szObjectName);
    if (e->szInstanceName)
    {
        lstrcatW(path, L"(");
        if (e->szParentInstance)
        {
            lstrcatW(path, e->szParentInstance);
            lstrcatW(path, L"/");
        }
        lstrcatW(path, e->szInstanceName);
        swprintf(instance, ARRAY_SIZE(instance), L"#%u", e->dwInstanceIndex);
        lstrcatW(path, instance);
        lstrcatW(path, L")");
    }
    lstrcatW(path, L"\\");
    lstrcatW(path, e->szCounterName);

    len = lstrlenW(path) + 1;
    if (*buflen >= len) lstrcpyW(buffer, path);
    else ret = PDH_MORE_DATA;
    *buflen = len;
    return ret;
}

static DWORD multisz_wa_length( const WCHAR *source, DWORD length )
{
    if (!length) return 0;
    return WideCharToMultiByte( CP_ACP, 0, source, length, NULL, 0, NULL, NULL );
}

static PDH_STATUS enum_object_items_aw( const WCHAR *sourceW, const WCHAR *machineW, const WCHAR *objectW,
                                        char *counters, DWORD *counters_length, char *instances,
                                        DWORD *instances_length, DWORD detail, DWORD flags )
{
    WCHAR *countersW, *instancesW;
    DWORD counters_lengthW = 0, instances_lengthW = 0, counters_needed, instances_needed;
    PDH_STATUS ret;

    ret = PdhEnumObjectItemsW( sourceW, machineW, objectW, NULL, &counters_lengthW, NULL, &instances_lengthW,
                               detail, flags );
    if (ret != PDH_MORE_DATA) return ret;

    countersW = malloc( max( counters_lengthW, 1 ) * sizeof(WCHAR) );
    instancesW = malloc( max( instances_lengthW, 1 ) * sizeof(WCHAR) );
    if (!countersW || !instancesW)
    {
        free( countersW );
        free( instancesW );
        return PDH_MEMORY_ALLOCATION_FAILURE;
    }

    ret = PdhEnumObjectItemsW( sourceW, machineW, objectW, countersW, &counters_lengthW, instancesW,
                               &instances_lengthW, detail, flags );
    if (ret == ERROR_SUCCESS)
    {
        counters_needed = multisz_wa_length( countersW, counters_lengthW );
        instances_needed = multisz_wa_length( instancesW, instances_lengthW );
        if (*counters_length < counters_needed || (counters_needed && !counters) ||
            *instances_length < instances_needed || (instances_needed && !instances))
        {
            if (counters && *counters_length) counters[0] = 0;
            if (instances && *instances_length) instances[0] = 0;
            ret = PDH_MORE_DATA;
        }
        else
        {
            if (counters_needed)
                WideCharToMultiByte( CP_ACP, 0, countersW, counters_lengthW, counters, counters_needed, NULL, NULL );
            if (instances_needed)
                WideCharToMultiByte( CP_ACP, 0, instancesW, instances_lengthW, instances, instances_needed, NULL, NULL );
        }
        *counters_length = counters_needed;
        *instances_length = instances_needed;
    }
    free( countersW );
    free( instancesW );
    return ret;
}

/***********************************************************************
 *              PdhEnumObjectItemsA   (PDH.@)
 */
PDH_STATUS WINAPI PdhEnumObjectItemsA(LPCSTR szDataSource, LPCSTR szMachineName, LPCSTR szObjectName,
                                      LPSTR mszCounterList, LPDWORD pcchCounterListLength, LPSTR mszInstanceList,
                                      LPDWORD pcchInstanceListLength, DWORD dwDetailLevel, DWORD dwFlags)
{
    WCHAR *sourceW = NULL, *machineW = NULL, *objectW = NULL;
    PDH_STATUS ret;

    TRACE("%s, %s, %s, %p, %p, %p, %p, %ld, 0x%lx\n", debugstr_a(szDataSource), debugstr_a(szMachineName),
          debugstr_a(szObjectName), mszCounterList, pcchCounterListLength, mszInstanceList,
          pcchInstanceListLength, dwDetailLevel, dwFlags);

    if (!szObjectName || !pcchCounterListLength || !pcchInstanceListLength) return PDH_INVALID_ARGUMENT;
    if ((szDataSource && !(sourceW = pdh_strdup_aw( szDataSource ))) ||
        (szMachineName && !(machineW = pdh_strdup_aw( szMachineName ))) ||
        !(objectW = pdh_strdup_aw( szObjectName )))
    {
        ret = PDH_MEMORY_ALLOCATION_FAILURE;
    }
    else
    {
        ret = enum_object_items_aw( sourceW, machineW, objectW, mszCounterList, pcchCounterListLength,
                                    mszInstanceList, pcchInstanceListLength, dwDetailLevel, dwFlags );
    }
    free( sourceW );
    free( machineW );
    free( objectW );
    return ret;
}

/***********************************************************************
 *              PdhEnumObjectItemsW   (PDH.@)
 */
static BOOL is_local_machine_path( const WCHAR *machine )
{
    if (machine[0] == '\\' && machine[1] == '\\') machine += 2;
    return is_local_machine( machine, lstrlenW( machine ) );
}

PDH_STATUS WINAPI PdhEnumObjectItemsW(LPCWSTR szDataSource, LPCWSTR szMachineName, LPCWSTR szObjectName,
                                      LPWSTR mszCounterList, LPDWORD pcchCounterListLength, LPWSTR mszInstanceList,
                                      LPDWORD pcchInstanceListLength, DWORD dwDetailLevel, DWORD dwFlags)
{
    TRACE("%s, %s, %s, %p, %p, %p, %p, %ld, 0x%lx\n", debugstr_w(szDataSource), debugstr_w(szMachineName), debugstr_w(szObjectName), mszCounterList, pcchCounterListLength, mszInstanceList, pcchInstanceListLength, dwDetailLevel, dwFlags);

    if (szDataSource || !szObjectName || !*szObjectName) return PDH_INVALID_ARGUMENT;
    if (szMachineName && !is_local_machine_path( szMachineName )) return PDH_CSTATUS_NO_MACHINE;
    if (!pcchCounterListLength || !pcchInstanceListLength) return PDH_INVALID_ARGUMENT;
    return PerfListObjectItems( szObjectName, dwDetailLevel, mszCounterList, pcchCounterListLength,
                                mszInstanceList, pcchInstanceListLength );
}

/***********************************************************************
 *              PdhSetDefaultRealTimeDataSource   (PDH.@)
 */
PDH_STATUS WINAPI PdhSetDefaultRealTimeDataSource( DWORD source )
{
    FIXME("%lu\n", source);
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhGetLogFileTypeA   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetLogFileTypeA(const char *log, DWORD *type)
{
    FIXME("%s, %p: stub\n", debugstr_a(log), type);
    return PDH_NOT_IMPLEMENTED;
}

/***********************************************************************
 *              PdhGetLogFileTypeW   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetLogFileTypeW(const WCHAR *log, DWORD *type)
{
    FIXME("%s, %p: stub\n", debugstr_w(log), type);
    return PDH_NOT_IMPLEMENTED;
}

/***********************************************************************
 *              PdhBindInputDataSourceA   (PDH.@)
 */
PDH_STATUS WINAPI PdhBindInputDataSourceA(PDH_HLOG *source, const char *filenamelist)
{
    FIXME("%p %s: stub\n", source, debugstr_a(filenamelist));
    return PDH_NOT_IMPLEMENTED;
}

/***********************************************************************
 *              PdhBindInputDataSourceW   (PDH.@)
 */
PDH_STATUS WINAPI PdhBindInputDataSourceW(PDH_HLOG *source, const WCHAR *filenamelist)
{
#ifdef __LIBERNT__
    TRACE("%p %s\n", source, debugstr_w(filenamelist));

    if (!source) return PDH_INVALID_ARGUMENT;
    *source = H_REALTIME_DATASOURCE;
    if (!filenamelist || !*filenamelist) return ERROR_SUCCESS;
    if (GetFileAttributesW( filenamelist ) == INVALID_FILE_ATTRIBUTES) return PDH_FILE_NOT_FOUND;
    FIXME("log files are not supported: %s\n", debugstr_w(filenamelist));
    return PDH_NOT_IMPLEMENTED;
#else
    FIXME("%p %s: stub\n", source, debugstr_w(filenamelist));
    return PDH_NOT_IMPLEMENTED;
#endif
}

/***********************************************************************
 *              PdhConnectMachineA   (PDH.@)
 */
PDH_STATUS WINAPI PdhConnectMachineW(const WCHAR *name);

PDH_STATUS WINAPI PdhConnectMachineA(const char *name)
{
    PDH_STATUS ret;
    WCHAR *nameW;

    TRACE("%s\n", debugstr_a(name));

    if (!name) return PdhConnectMachineW( NULL );
    nameW = pdh_strdup_aw( name );
    if (!nameW) return PDH_MEMORY_ALLOCATION_FAILURE;
    ret = PdhConnectMachineW( nameW );
    free( nameW );
    return ret;
}

/***********************************************************************
 *              PdhConnectMachineW   (PDH.@)
 */
PDH_STATUS WINAPI PdhConnectMachineW(const WCHAR *name)
{
    DWORD len;

    TRACE("%s\n", debugstr_w(name));

    if (!name) return ERROR_SUCCESS;
    len = lstrlenW( name );
    if (!len) return PDH_INVALID_ARGUMENT;
    if (len > 2 && name[0] == '\\' && name[1] == '\\')
    {
        name += 2;
        len -= 2;
    }
    if (is_local_machine( name, len )) return ERROR_SUCCESS;
    return PDH_CSTATUS_NO_MACHINE;
}

static PDH_STATUS enum_machinesA(char *list, DWORD *size)
{
    const DWORD required = 2;

    if (!size) return PDH_INVALID_ARGUMENT;
    if (!list || *size < required)
    {
        if (list && *size) list[0] = 0;
        *size = required;
        return PDH_MORE_DATA;
    }
    list[0] = 0;
    list[1] = 0;
    *size = required;
    return ERROR_SUCCESS;
}

static PDH_STATUS enum_machinesW(WCHAR *list, DWORD *size)
{
    const DWORD required = 2;

    if (!size) return PDH_INVALID_ARGUMENT;
    if (!list || *size < required)
    {
        if (list && *size) list[0] = 0;
        *size = required;
        return PDH_MORE_DATA;
    }
    list[0] = 0;
    list[1] = 0;
    *size = required;
    return ERROR_SUCCESS;
}

/***********************************************************************
 *              PdhEnumMachinesA   (PDH.@)
 */
PDH_STATUS WINAPI PdhEnumMachinesA(const char *source, char *list, DWORD *size)
{
    TRACE("%s %p %p\n", debugstr_a(source), list, size);

    if (source) return PDH_INVALID_ARGUMENT;
    return enum_machinesA( list, size );
}

/***********************************************************************
 *              PdhEnumMachinesW   (PDH.@)
 */
PDH_STATUS WINAPI PdhEnumMachinesW(const WCHAR *source, WCHAR *list, DWORD *size)
{
    TRACE("%s %p %p\n", debugstr_w(source), list, size);

    if (source) return PDH_INVALID_ARGUMENT;
    return enum_machinesW( list, size );
}

/***********************************************************************
 *              PdhEnumObjectsA   (PDH.@)
 */
#ifdef __LIBERNT__
PDH_STATUS WINAPI PdhEnumObjectsW(const WCHAR *source, const WCHAR *machine, WCHAR *list,
                                  DWORD *size, DWORD detail, BOOL refresh);

PDH_STATUS WINAPI PdhEnumObjectsA(const char *source, const char *machine, char *list,
                                  DWORD *size, DWORD detail, BOOL refresh)
{
    WCHAR *sourceW = NULL, *machineW = NULL, *listW = NULL;
    DWORD sizeW = 0, needed;
    PDH_STATUS ret;

    TRACE("%s %s %p %p %lu %d\n", debugstr_a(source), debugstr_a(machine), list, size, detail, refresh);

    if (!size) return PDH_INVALID_ARGUMENT;
    if ((source && !(sourceW = pdh_strdup_aw( source ))) || (machine && !(machineW = pdh_strdup_aw( machine ))))
    {
        ret = PDH_MEMORY_ALLOCATION_FAILURE;
        goto done;
    }
    ret = PdhEnumObjectsW( sourceW, machineW, NULL, &sizeW, detail, refresh );
    if (ret != PDH_MORE_DATA) goto done;
    if (!(listW = malloc( sizeW * sizeof(WCHAR) )))
    {
        ret = PDH_MEMORY_ALLOCATION_FAILURE;
        goto done;
    }
    if ((ret = PdhEnumObjectsW( sourceW, machineW, listW, &sizeW, detail, FALSE ))) goto done;
    needed = WideCharToMultiByte( CP_ACP, 0, listW, sizeW, NULL, 0, NULL, NULL );
    if (!list || *size < needed)
        ret = PDH_MORE_DATA;
    else
        WideCharToMultiByte( CP_ACP, 0, listW, sizeW, list, needed, NULL, NULL );
    *size = needed;
done:
    free( sourceW );
    free( machineW );
    free( listW );
    return ret;
}
#else
PDH_STATUS WINAPI PdhEnumObjectsA(const char *source, const char *machine, char *list,
                                  DWORD *size, DWORD detail, BOOL refresh)
{
    FIXME("%s %s %p %p %lu %d: stub\n", debugstr_a(source),debugstr_a(machine), list, size, detail, refresh);
    return PDH_NOT_IMPLEMENTED;
}
#endif

/***********************************************************************
 *              PdhEnumObjectsW   (PDH.@)
 */
PDH_STATUS WINAPI PdhEnumObjectsW(const WCHAR *source, const WCHAR *machine, WCHAR *list,
                                  DWORD *size, DWORD detail, BOOL refresh)
{
    TRACE("%s %s %p %p %lu %d\n", debugstr_w(source), debugstr_w(machine), list, size, detail, refresh);

    if (source) return PDH_INVALID_ARGUMENT;
    if (machine && !is_local_machine_path( machine )) return PDH_CSTATUS_NO_MACHINE;
    if (!size) return PDH_INVALID_ARGUMENT;
    return PerfListObjects( detail, list, size );
}

/***********************************************************************
 *              PdhGetRawCounterArrayA   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetRawCounterArrayA(PDH_HCOUNTER counter, DWORD *size, DWORD *count, PDH_RAW_COUNTER_ITEM_A *buffer)
{
    TRACE("%p %p %p %p\n", counter, size, count, buffer);

    return get_value_array( counter, TRUE, 0, TRUE, size, count, buffer );
}

/***********************************************************************
 *              PdhGetRawCounterArrayW   (PDH.@)
 */
PDH_STATUS WINAPI PdhGetRawCounterArrayW(PDH_HCOUNTER counter, DWORD *size, DWORD *count, PDH_RAW_COUNTER_ITEM_W *buffer)
{
    TRACE("%p %p %p %p\n", counter, size, count, buffer);

    return get_value_array( counter, TRUE, 0, FALSE, size, count, buffer );
}
