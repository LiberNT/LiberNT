/*
 * Event tracing API
 *
 * Copyright 1995 Sven Verdoolaege
 * Copyright 1998 Juergen Schmied
 * Copyright 2003 Mike Hearn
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
#include "windef.h"
#include "winbase.h"
#include "wmistr.h"
#define _WMI_SOURCE_
#include "evntrace.h"
#ifdef __REACTOS__
#include "winternl.h"
#include <ntwmi.h>
#endif

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(eventlog);

#ifndef __REACTOS__
/******************************************************************************
 *     ControlTraceA   (sechost.@)
 */
ULONG WINAPI ControlTraceA( TRACEHANDLE handle, const char *session,
                            EVENT_TRACE_PROPERTIES *properties, ULONG control )
{
    FIXME("(%s, %s, %p, %ld) stub\n", wine_dbgstr_longlong(handle), debugstr_a(session), properties, control);
    return ERROR_SUCCESS;
}

/******************************************************************************
 *     ControlTraceW   (sechost.@)
 */
ULONG WINAPI ControlTraceW( TRACEHANDLE handle, const WCHAR *session,
                            EVENT_TRACE_PROPERTIES *properties, ULONG control )
{
    FIXME("(%s, %s, %p, %ld) stub\n", wine_dbgstr_longlong(handle), debugstr_w(session), properties, control);
    return ERROR_SUCCESS;
}

#endif

/******************************************************************************
 *     EnableTraceEx2   (sechost.@)
 */
ULONG WINAPI EnableTraceEx2( TRACEHANDLE handle, const GUID *provider, ULONG control, UCHAR level,
                             ULONGLONG match_any, ULONGLONG match_all, ULONG timeout,
                             ENABLE_TRACE_PARAMETERS *params )
{
    FIXME("(%s, %s, %lu, %u, %s, %s, %lu, %p): stub\n", wine_dbgstr_longlong(handle),
          debugstr_guid(provider), control, level, wine_dbgstr_longlong(match_any),
          wine_dbgstr_longlong(match_all), timeout, params);

    return ERROR_SUCCESS;
}

#ifndef __REACTOS__
/******************************************************************************
 *     QueryAllTracesA   (sechost.@)
 */
ULONG WINAPI QueryAllTracesA( EVENT_TRACE_PROPERTIES **properties, ULONG count, ULONG *ret_count )
{
    FIXME("(%p, %ld, %p) stub\n", properties, count, ret_count);

    if (ret_count) *ret_count = 0;
    return ERROR_SUCCESS;
}

/******************************************************************************
 *     QueryAllTracesW   (sechost.@)
 */
ULONG WINAPI QueryAllTracesW( EVENT_TRACE_PROPERTIES **properties, ULONG count, ULONG *ret_count )
{
    FIXME("(%p, %ld, %p) stub\n", properties, count, ret_count);

    if (ret_count) *ret_count = 0;
    return ERROR_SUCCESS;
}

/******************************************************************************
 *     StartTraceA   (sechost.@)
 */
ULONG WINAPI StartTraceA( TRACEHANDLE *handle, const char *session, EVENT_TRACE_PROPERTIES *properties )
{
    FIXME("(%p, %s, %p) stub\n", handle, debugstr_a(session), properties);
    if (handle) *handle = 0xcafe4242;
    return ERROR_SUCCESS;
}

/******************************************************************************
 *     StartTraceW   (sechost.@)
 */
ULONG WINAPI StartTraceW( TRACEHANDLE *handle, const WCHAR *session, EVENT_TRACE_PROPERTIES *properties )
{
    FIXME("(%p, %s, %p) stub\n", handle, debugstr_w(session), properties);
    if (handle) *handle = 0xcafe4242;
    return ERROR_SUCCESS;
}

/******************************************************************************
 *     StopTraceW   (sechost.@)
 */
ULONG WINAPI StopTraceW( TRACEHANDLE handle, const WCHAR *session, EVENT_TRACE_PROPERTIES *properties )
{
    FIXME("(%s, %s, %p) stub\n", wine_dbgstr_longlong(handle), debugstr_w(session), properties);
    return ERROR_SUCCESS;
}

#endif

/******************************************************************************
 *     OpenTraceW   (sechost.@)
 */
TRACEHANDLE WINAPI OpenTraceW( EVENT_TRACE_LOGFILEW *logfile )
{
    static int once;

    if (!once++) FIXME("%p: stub\n", logfile);
    SetLastError(ERROR_ACCESS_DENIED);
    return INVALID_PROCESSTRACE_HANDLE;
}

/******************************************************************************
 *     ProcessTrace   (sechost.@)
 */
ULONG WINAPI ProcessTrace( TRACEHANDLE *handles, ULONG count, FILETIME *start_time, FILETIME *end_time )
{
    FIXME("%p %lu %p %p: stub\n", handles, count, start_time, end_time);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

/******************************************************************************
 *     CloseTrace   (sechost.@)
 */
ULONG WINAPI CloseTrace( TRACEHANDLE handle )
{
    FIXME("%s: stub\n", wine_dbgstr_longlong(handle));
    return ERROR_INVALID_HANDLE;
}

/******************************************************************************
 *     TraceSetInformation   (sechost.@)
 */
ULONG WINAPI TraceSetInformation( TRACEHANDLE handle, TRACE_INFO_CLASS class, void *info, ULONG len )
{
    FIXME("%s %d %p %ld: stub\n", wine_dbgstr_longlong(handle), class, info, len);
    return ERROR_CALL_NOT_IMPLEMENTED;
}

#ifdef __REACTOS__
/******************************************************************************
 *     EnumerateTraceGuidsEx   (sechost.@)
 */
ULONG WINAPI EnumerateTraceGuidsEx( TRACE_QUERY_INFO_CLASS class, void *in, ULONG in_size,
                                    void *out, ULONG out_size, ULONG *ret_size )
{
    ULONG flags = ETW_ENUM_GUIDS_CURRENT_PROCESS;
    ULONG size = 0;
    NTSTATUS status;

    TRACE("%d %p %lu %p %lu %p\n", class, in, in_size, out, out_size, ret_size);

    if (!ret_size) return ERROR_INVALID_PARAMETER;

    switch (class)
    {
    case TraceGuidQueryList:
        if (in || in_size) return ERROR_INVALID_PARAMETER;
        status = NtTraceControl( EtwEnumTraceGuidListCode, NULL, 0, out, out_size, &size );
        break;

    case TraceGuidQueryProcess:
        if (in || in_size) return ERROR_INVALID_PARAMETER;
        status = NtTraceControl( EtwEnumTraceGuidListCode, &flags, sizeof(flags), out, out_size, &size );
        break;

    case TraceGuidQueryInfo:
        if (!in || in_size != sizeof(GUID)) return ERROR_INVALID_PARAMETER;
        status = NtTraceControl( EtwGetTraceGuidInfoCode, in, in_size, out, out_size, &size );
        break;

    default:
        FIXME("unsupported class %d\n", class);
        return ERROR_NOT_SUPPORTED;
    }

    *ret_size = size;
    return RtlNtStatusToDosError( status );
}

static BOOL trace_session_exists( TRACEHANDLE id )
{
    struct
    {
        EVENT_TRACE_PROPERTIES properties;
        WCHAR names[2 * 1024];
    } query;

    memset( &query, 0, sizeof(query) );
    query.properties.Wnode.BufferSize = sizeof(query);
    query.properties.LoggerNameOffset = sizeof(query.properties);
    query.properties.LogFileNameOffset = sizeof(query.properties) + 1024 * sizeof(WCHAR);
    return ControlTraceW( id, NULL, &query.properties, EVENT_TRACE_CONTROL_QUERY ) == ERROR_SUCCESS;
}

static void set_return_length( ULONG *ret_len, ULONG value )
{
    if (ret_len) *ret_len = value;
}

/******************************************************************************
 *     TraceQueryInformation   (sechost.@)
 */
ULONG WINAPI TraceQueryInformation( TRACEHANDLE id, TRACE_INFO_CLASS class, void *info, ULONG len, ULONG *ret_len )
{
    TRACE("%s %d %p %lu %p\n", wine_dbgstr_longlong(id), class, info, len, ret_len);

    switch (class)
    {
    case TraceSystemTraceEnableFlagsInfo:
        set_return_length( ret_len, 8 * sizeof(ULONG) );
        if (len < 8 * sizeof(ULONG)) return ERROR_BAD_LENGTH;
        if (!id) return ERROR_WMI_INSTANCE_NOT_FOUND;
        /* TODO: the kernel logger keeps no system trace group mask */
        return ERROR_INVALID_PARAMETER;

    case TraceSampledProfileIntervalInfo:
    {
        TRACE_PROFILE_INTERVAL *interval = info;
        ULONG value = 0;

        if (id) return ERROR_INVALID_PARAMETER;
        set_return_length( ret_len, sizeof(*interval) );
        if (len != sizeof(*interval) || !interval) return ERROR_BAD_LENGTH;
        if (interval->Source < ProfileMaximum &&
            !NT_SUCCESS( NtQueryIntervalProfile( (KPROFILE_SOURCE)interval->Source, &value ) ))
            value = 0;
        interval->Interval = value;
        return ERROR_SUCCESS;
    }

    case TraceProfileSourceConfigInfo:
        if (id) return ERROR_INVALID_PARAMETER;
        set_return_length( ret_len, 0 );
        return ERROR_INSUFFICIENT_BUFFER;

    case TraceProfileSourceListInfo:
        if (id) return ERROR_INVALID_PARAMETER;
        /* TODO: the HAL's profile source interval limits are not exposed to user mode */
        return ERROR_NOT_SUPPORTED;

    case TraceVersionInfo:
        if (id) return ERROR_INVALID_PARAMETER;
        set_return_length( ret_len, sizeof(TRACE_VERSION_INFO) );
        if (len != sizeof(TRACE_VERSION_INFO) || !info) return ERROR_BAD_LENGTH;
        ((TRACE_VERSION_INFO *)info)->EtwTraceProcessingVersion = 1;
        return ERROR_SUCCESS;

    case TraceDisallowListQuery:
        if (!id)
        {
            set_return_length( ret_len, len );
            return ERROR_INVALID_PARAMETER;
        }
        if (!trace_session_exists( id )) return ERROR_WMI_INSTANCE_NOT_FOUND;
        set_return_length( ret_len, 0 );
        return ERROR_SUCCESS;

    case TracePeriodicCaptureStateInfo:
        /* TODO: the kernel logger has no periodic capture state */
        return ERROR_NOT_SUPPORTED;

    case TraceMaxPmcCounterQuery:
        if (len != sizeof(ULONG) || !info) return ERROR_INVALID_PARAMETER;
        *(ULONG *)info = 0;
        set_return_length( ret_len, sizeof(ULONG) );
        return ERROR_SUCCESS;

    case TraceStreamCount:
        if (len != sizeof(ULONG) || !info) return ERROR_INVALID_PARAMETER;
        if (!id)
        {
            set_return_length( ret_len, 0 );
            return ERROR_INVALID_PARAMETER;
        }
        if (!trace_session_exists( id )) return ERROR_INVALID_PARAMETER;
        /* FIXME: the kernel logger writes one buffer stream, not one per processor */
        *(ULONG *)info = 1;
        set_return_length( ret_len, sizeof(ULONG) );
        return ERROR_SUCCESS;

    case TracePmcCounterOwners:
        if (!id && len >= 2 * sizeof(ULONG)) set_return_length( ret_len, 0 );
        return ERROR_INVALID_PARAMETER;

    case TracePmcSessionInformation:
        if (id) return ERROR_INVALID_PARAMETER;
        set_return_length( ret_len, 0 );
        return ERROR_SUCCESS;

    default:
        return ERROR_NOT_SUPPORTED;
    }
}
#endif
