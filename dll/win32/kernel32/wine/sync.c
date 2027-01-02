/*
 * Kernel synchronization objects
 *
 * Copyright 1998 Alexandre Julliard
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

#include <k32.h>
#define _WINMM_
#include <mmsystem.h>
#include <wine/asm.h>


#define PIPE_CTL_CODE(function) CTL_CODE(FILE_DEVICE_NAMED_PIPE, function, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define FSCTL_PIPE_GET_PIPE_ATTRIBUTE       PIPE_CTL_CODE(10)
#define FSCTL_PIPE_SET_PIPE_ATTRIBUTE       PIPE_CTL_CODE(11)
#define FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE PIPE_CTL_CODE(12)
#define FSCTL_PIPE_SET_CONNECTION_ATTRIBUTE PIPE_CTL_CODE(13)
#define FSCTL_PIPE_GET_HANDLE_ATTRIBUTE     PIPE_CTL_CODE(14)
#define FSCTL_PIPE_SET_HANDLE_ATTRIBUTE     PIPE_CTL_CODE(15)

#define FILE_PIPE_COMPUTER_NAME_LENGTH 15

typedef struct _FILE_PIPE_CLIENT_PROCESS_BUFFER_EX
{
    PVOID ClientSession;
    PVOID ClientProcess;
    USHORT ClientComputerNameLength;
    WCHAR ClientComputerBuffer[FILE_PIPE_COMPUTER_NAME_LENGTH + 1];
} FILE_PIPE_CLIENT_PROCESS_BUFFER_EX;

typedef enum
{
    PipeAttribute,
    PipeConnectionAttribute,
    PipeHandleAttribute
} PIPE_ATTRIBUTE_TYPE;

static inline BOOL set_ntstatus( NTSTATUS status )
{
    if (status) SetLastError( RtlNtStatusToDosError( status ));
    return !status;
}


static void get_create_object_attributes( OBJECT_ATTRIBUTES *attr, UNICODE_STRING *nameW,
                                          SECURITY_ATTRIBUTES *sa, const WCHAR *name )
{
    attr->Length                   = sizeof(*attr);
    attr->RootDirectory            = 0;
    attr->ObjectName               = NULL;
    attr->Attributes               = OBJ_OPENIF | ((sa && sa->bInheritHandle) ? OBJ_INHERIT : 0);
    attr->SecurityDescriptor       = sa ? sa->lpSecurityDescriptor : NULL;
    attr->SecurityQualityOfService = NULL;
    if (name)
    {
        RtlInitUnicodeString( nameW, name );
        attr->ObjectName = nameW;
        BaseGetNamedObjectDirectory( &attr->RootDirectory );
        BasepAdjustObjectAttributesForPrivateNamespace( attr );
    }
}

static BOOL get_open_object_attributes( OBJECT_ATTRIBUTES *attr, UNICODE_STRING *nameW,
                                        BOOL inherit, const WCHAR *name )
{
    HANDLE dir;

    if (!name)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    RtlInitUnicodeString( nameW, name );
    BaseGetNamedObjectDirectory( &dir );
    InitializeObjectAttributes( attr, nameW, inherit ? OBJ_INHERIT : 0, dir, NULL );
    BasepAdjustObjectAttributesForPrivateNamespace( attr );
    return TRUE;
}

static WCHAR *object_name_AtoW( LPCSTR name )
{
#ifdef __LIBERNT__
    return FilenameA2W( name );
#else
    WCHAR *ret;
    int len = MultiByteToWideChar( CP_ACP, 0, name, -1, NULL, 0 );

    if (!len || len > UNICODE_STRING_MAX_CHARS)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    if (!(ret = HeapAlloc( GetProcessHeap(), 0, len * sizeof(WCHAR) )))
    {
        SetLastError( ERROR_NOT_ENOUGH_MEMORY );
        return NULL;
    }
    MultiByteToWideChar( CP_ACP, 0, name, -1, ret, len );
    return ret;
#endif
}

/***********************************************************************
 *           RegisterWaitForSingleObject   (KERNEL32.@)
 */
BOOL WINAPI RegisterWaitForSingleObject( HANDLE *wait, HANDLE object, WAITORTIMERCALLBACK callback,
                                         void *context, ULONG timeout, ULONG flags )
{
    *wait = RegisterWaitForSingleObjectEx( object, callback, context, timeout, flags );
    return *wait != NULL;
}

/***********************************************************************
 *           UnregisterWait   (KERNEL32.@)
 */
BOOL WINAPI UnregisterWait( HANDLE handle )
{
    return set_ntstatus( RtlDeregisterWait( handle ));
}


/***********************************************************************
 *           OpenMutexA   (KERNEL32.@)
 */
HANDLE WINAPI DECLSPEC_HOTPATCH OpenMutexA( DWORD access, BOOL inherit, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return OpenMutexW( access, inherit, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = OpenMutexW( access, inherit, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *           InitializeCriticalSection   (KERNEL32.@)
 */
void WINAPI InitializeCriticalSection( CRITICAL_SECTION *crit )
{
    NTSTATUS status = RtlInitializeCriticalSection( (RTL_CRITICAL_SECTION *)crit );
    if (!NT_SUCCESS( status )) RtlRaiseStatus( status );
}


/*
 * Semaphores
 */


/***********************************************************************
 *           CreateSemaphoreA   (KERNEL32.@)
 */
HANDLE WINAPI DECLSPEC_HOTPATCH CreateSemaphoreA( SECURITY_ATTRIBUTES *sa, LONG initial, LONG max, LPCSTR name )
{
    return CreateSemaphoreExA( sa, initial, max, name, 0, SEMAPHORE_ALL_ACCESS );
}


/***********************************************************************
 *           CreateSemaphoreExA   (KERNEL32.@)
 */
HANDLE WINAPI DECLSPEC_HOTPATCH CreateSemaphoreExA( SECURITY_ATTRIBUTES *sa, LONG initial, LONG max,
                                                    LPCSTR name, DWORD flags, DWORD access )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateSemaphoreExW( sa, initial, max, NULL, flags, access );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = CreateSemaphoreExW( sa, initial, max, nameW, flags, access );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *           OpenSemaphoreA   (KERNEL32.@)
 */
HANDLE WINAPI DECLSPEC_HOTPATCH OpenSemaphoreA( DWORD access, BOOL inherit, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return OpenSemaphoreW( access, inherit, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = OpenSemaphoreW( access, inherit, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/*
 * Jobs
 */

/******************************************************************************
 *		CreateJobObjectW (KERNEL32.@)
 */
HANDLE WINAPI CreateJobObjectW( LPSECURITY_ATTRIBUTES sa, LPCWSTR name )
{
    HANDLE ret = 0;
    UNICODE_STRING nameW;
    OBJECT_ATTRIBUTES attr;
    NTSTATUS status;

    get_create_object_attributes( &attr, &nameW, sa, name );

    status = NtCreateJobObject( &ret, JOB_OBJECT_ALL_ACCESS, &attr );
    if (status == STATUS_OBJECT_NAME_EXISTS)
        SetLastError( ERROR_ALREADY_EXISTS );
    else
        SetLastError( RtlNtStatusToDosError(status) );
    return ret;
}

/******************************************************************************
 *		CreateJobObjectA (KERNEL32.@)
 */
HANDLE WINAPI CreateJobObjectA( LPSECURITY_ATTRIBUTES attr, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateJobObjectW( attr, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = CreateJobObjectW( attr, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}

/******************************************************************************
 *		OpenJobObjectW (KERNEL32.@)
 */
HANDLE WINAPI OpenJobObjectW( DWORD access, BOOL inherit, LPCWSTR name )
{
    HANDLE ret;
    UNICODE_STRING nameW;
    OBJECT_ATTRIBUTES attr;

    if (!get_open_object_attributes( &attr, &nameW, inherit, name )) return 0;

    if (!set_ntstatus( NtOpenJobObject( &ret, access, &attr ))) return 0;
    return ret;
}

/******************************************************************************
 *		OpenJobObjectA (KERNEL32.@)
 */
HANDLE WINAPI OpenJobObjectA( DWORD access, BOOL inherit, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return OpenJobObjectW( access, inherit, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = OpenJobObjectW( access, inherit, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}

/******************************************************************************
 *		TerminateJobObject (KERNEL32.@)
 */
BOOL WINAPI TerminateJobObject( HANDLE job, UINT exit_code )
{
    return set_ntstatus( NtTerminateJobObject( job, exit_code ));
}

/******************************************************************************
 *		QueryInformationJobObject (KERNEL32.@)
 */
BOOL WINAPI QueryInformationJobObject( HANDLE job, JOBOBJECTINFOCLASS class, LPVOID info,
                                       DWORD len, DWORD *ret_len )
{
    return set_ntstatus( NtQueryInformationJobObject( job, class, info, len, ret_len ));
}

/******************************************************************************
 *		SetInformationJobObject (KERNEL32.@)
 */
BOOL WINAPI SetInformationJobObject( HANDLE job, JOBOBJECTINFOCLASS class, LPVOID info, DWORD len )
{
    return set_ntstatus( NtSetInformationJobObject( job, class, info, len ));
}

/******************************************************************************
 *		CreateJobSet (KERNEL32.@)
 */
BOOL WINAPI CreateJobSet( ULONG count, PJOB_SET_ARRAY jobs, ULONG flags )
{
    SetLastError( ERROR_NOT_SUPPORTED );
    return FALSE;
}

/******************************************************************************
 *		IsProcessInJob (KERNEL32.@)
 */
BOOL WINAPI IsProcessInJob( HANDLE process, HANDLE job, BOOL *result )
{
    NTSTATUS status = NtIsProcessInJob( process, job );

    if (!NT_SUCCESS( status )) return set_ntstatus( status );
    *result = status == STATUS_PROCESS_IN_JOB;
    return TRUE;
}

/******************************************************************************
 *		AssignProcessToJobObject (KERNEL32.@)
 */
BOOL WINAPI AssignProcessToJobObject( HANDLE job, HANDLE process )
{
    return set_ntstatus( NtAssignProcessToJobObject( job, process ));
}


/*
 * Timers
 */


/***********************************************************************
 *           CreateWaitableTimerA    (KERNEL32.@)
 */
HANDLE WINAPI CreateWaitableTimerA( SECURITY_ATTRIBUTES *sa, BOOL manual, LPCSTR name )
{
    return CreateWaitableTimerExA( sa, name, manual ? CREATE_WAITABLE_TIMER_MANUAL_RESET : 0,
                                   TIMER_ALL_ACCESS );
}


/***********************************************************************
 *           CreateWaitableTimerExA    (KERNEL32.@)
 */
HANDLE WINAPI CreateWaitableTimerExA( SECURITY_ATTRIBUTES *sa, LPCSTR name, DWORD flags, DWORD access )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateWaitableTimerExW( sa, NULL, flags, access );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = CreateWaitableTimerExW( sa, nameW, flags, access );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *           OpenWaitableTimerA    (KERNEL32.@)
 */
HANDLE WINAPI OpenWaitableTimerA( DWORD access, BOOL inherit, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return OpenWaitableTimerW( access, inherit, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = OpenWaitableTimerW( access, inherit, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *           DeleteTimerQueue  (KERNEL32.@)
 */
BOOL WINAPI DeleteTimerQueue(HANDLE TimerQueue)
{
    return DeleteTimerQueueEx(TimerQueue, NULL);
}

/***********************************************************************
 *           CancelTimerQueueTimer    (KERNEL32.@)
 */
BOOL WINAPI CancelTimerQueueTimer(HANDLE queue, HANDLE timer)
{
    return DeleteTimerQueueTimer( queue, timer, NULL );
}

/***********************************************************************
 *           SetTimerQueueTimer    (KERNEL32.@)
 */
HANDLE WINAPI SetTimerQueueTimer( HANDLE queue, WAITORTIMERCALLBACK callback, void *context,
                                  DWORD when, DWORD period, BOOL prefer_io )
{
    HANDLE timer;

    if (!CreateTimerQueueTimer( &timer, queue, callback, context, when, period,
                                prefer_io ? WT_EXECUTEINIOTHREAD : WT_EXECUTEDEFAULT )) return NULL;
    return timer;
}


/*
 * Mappings
 */


/***********************************************************************
 *             CreateFileMappingA   (KERNEL32.@)
 */
HANDLE WINAPI CreateFileMappingA( HANDLE file, SECURITY_ATTRIBUTES *sa, DWORD protect,
                                  DWORD size_high, DWORD size_low, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateFileMappingW( file, sa, protect, size_high, size_low, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = CreateFileMappingW( file, sa, protect, size_high, size_low, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *             CreateFileMappingNumaW   (KERNEL32.@)
 */
HANDLE WINAPI CreateFileMappingNumaW( HANDLE file, SECURITY_ATTRIBUTES *sa, DWORD protect,
                                      DWORD size_high, DWORD size_low, LPCWSTR name, DWORD node )
{
    if (node != NUMA_NO_PREFERRED_NODE && !BasepIsValidNumaNode( node ))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return 0;
    }
    /* TODO: node does not steer the frame choice; any node is used */
    return CreateFileMappingW( file, sa, protect, size_high, size_low, name );
}


/***********************************************************************
 *             CreateFileMappingNumaA   (KERNEL32.@)
 */
HANDLE WINAPI CreateFileMappingNumaA( HANDLE file, SECURITY_ATTRIBUTES *sa, DWORD protect,
                                      DWORD size_high, DWORD size_low, LPCSTR name, DWORD node )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateFileMappingNumaW( file, sa, protect, size_high, size_low, NULL, node );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = CreateFileMappingNumaW( file, sa, protect, size_high, size_low, nameW, node );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *             OpenFileMappingA   (KERNEL32.@)
 */
HANDLE WINAPI OpenFileMappingA( DWORD access, BOOL inherit, LPCSTR name )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return OpenFileMappingW( access, inherit, NULL );

    if (!(nameW = object_name_AtoW( name ))) return 0;
    ret = OpenFileMappingW( access, inherit, nameW );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *             MapViewOfFileExNuma   (KERNEL32.@)
 */
LPVOID WINAPI MapViewOfFileExNuma( HANDLE handle, DWORD access, DWORD offset_high, DWORD offset_low,
                                   SIZE_T count, LPVOID addr, DWORD node )
{
    /* FIXME: Windows checks the section handle before the node */
    if (node != NUMA_NO_PREFERRED_NODE && !BasepIsValidNumaNode( node ))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return NULL;
    }
    /* TODO: node does not steer the frame choice; any node is used */
    return MapViewOfFileEx( handle, access, offset_high, offset_low, count, addr );
}


/*
 * Pipes
 */


/***********************************************************************
 *           CreateNamedPipeA   (KERNEL32.@)
 */
HANDLE WINAPI CreateNamedPipeA( LPCSTR name, DWORD dwOpenMode,
                                DWORD dwPipeMode, DWORD nMaxInstances,
                                DWORD nOutBufferSize, DWORD nInBufferSize,
                                DWORD nDefaultTimeOut, LPSECURITY_ATTRIBUTES attr )
{
    WCHAR *nameW;
    HANDLE ret;

    if (!name) return CreateNamedPipeW( NULL, dwOpenMode, dwPipeMode, nMaxInstances,
                                        nOutBufferSize, nInBufferSize, nDefaultTimeOut, attr );

    if (!(nameW = object_name_AtoW( name ))) return INVALID_HANDLE_VALUE;
    ret = CreateNamedPipeW( nameW, dwOpenMode, dwPipeMode, nMaxInstances,
                             nOutBufferSize, nInBufferSize, nDefaultTimeOut, attr );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


/***********************************************************************
 *           WaitNamedPipeA   (KERNEL32.@)
 */
BOOL WINAPI WaitNamedPipeA (LPCSTR name, DWORD nTimeOut)
{
    WCHAR *nameW;
    BOOL ret;

#ifndef __LIBERNT__
    if (!name) return WaitNamedPipeW( NULL, nTimeOut );
#endif

    if (!(nameW = object_name_AtoW( name ))) return FALSE;
    ret = WaitNamedPipeW( nameW, nTimeOut );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}


static NTSTATUS pipe_control( HANDLE pipe, ULONG code, void *in, ULONG in_size,
                              void *out, ULONG out_size, ULONG_PTR *ret_size )
{
    IO_STATUS_BLOCK iosb = { 0 };
    HANDLE event;
    NTSTATUS status;

    status = NtCreateEvent( &event, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE );
    if (!NT_SUCCESS( status )) return status;

    status = NtFsControlFile( pipe, event, NULL, NULL, &iosb, code, in, in_size, out, out_size );
    if (status == STATUS_PENDING)
    {
        status = NtWaitForSingleObject( event, FALSE, NULL );
        if (NT_SUCCESS( status )) status = iosb.Status;
    }
    NtClose( event );
    if (ret_size) *ret_size = iosb.Information;
    return status;
}

static BOOL get_pipe_id( HANDLE pipe, ULONG code, const char *name, ULONG name_size, ULONG *id )
{
    return set_ntstatus( pipe_control( pipe, code, (void *)name, name_size, id, id ? sizeof(*id) : 0, NULL ));
}

/***********************************************************************
 *           GetNamedPipeClientProcessId  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeClientProcessId( HANDLE pipe, ULONG *id )
{
    return get_pipe_id( pipe, FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE, "ClientProcessId", sizeof("ClientProcessId"), id );
}

/***********************************************************************
 *           GetNamedPipeServerProcessId  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeServerProcessId( HANDLE pipe, ULONG *id )
{
    return get_pipe_id( pipe, FSCTL_PIPE_GET_PIPE_ATTRIBUTE, "ServerProcessId", sizeof("ServerProcessId"), id );
}

/***********************************************************************
 *           GetNamedPipeClientSessionId  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeClientSessionId( HANDLE pipe, ULONG *id )
{
    return get_pipe_id( pipe, FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE, "ClientSessionId", sizeof("ClientSessionId"), id );
}

/***********************************************************************
 *           GetNamedPipeServerSessionId  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeServerSessionId( HANDLE pipe, ULONG *id )
{
    return get_pipe_id( pipe, FSCTL_PIPE_GET_PIPE_ATTRIBUTE, "ServerSessionId", sizeof("ServerSessionId"), id );
}

/***********************************************************************
 *           GetNamedPipeHandleStateA  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeHandleStateA(
    HANDLE hNamedPipe, LPDWORD lpState, LPDWORD lpCurInstances,
    LPDWORD lpMaxCollectionCount, LPDWORD lpCollectDataTimeout,
    LPSTR lpUsername, DWORD nUsernameMaxSize)
{
    WCHAR *username = NULL;
    BOOL ret;

    if (lpUsername && nUsernameMaxSize &&
        !(username = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)nUsernameMaxSize * sizeof(WCHAR))))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    ret = GetNamedPipeHandleStateW(hNamedPipe, lpState, lpCurInstances, lpMaxCollectionCount,
                                   lpCollectDataTimeout, username, nUsernameMaxSize);
    if (ret && username)
        ret = WideCharToMultiByte(CP_ACP, 0, username, -1, lpUsername, nUsernameMaxSize, NULL, NULL) != 0;

    HeapFree(GetProcessHeap(), 0, username);
    return ret;
}

/***********************************************************************
 *           CallNamedPipeA  (KERNEL32.@)
 */
BOOL WINAPI CallNamedPipeA(
    LPCSTR lpNamedPipeName, LPVOID lpInput, DWORD dwInputSize,
    LPVOID lpOutput, DWORD dwOutputSize,
    LPDWORD lpBytesRead, DWORD nTimeout)
{
    WCHAR *nameW = NULL;
    BOOL ret;

    if (lpNamedPipeName && !(nameW = object_name_AtoW( lpNamedPipeName ))) return FALSE;
    ret = CallNamedPipeW( nameW, lpInput, dwInputSize, lpOutput,
                          dwOutputSize, lpBytesRead, nTimeout );
    HeapFree( GetProcessHeap(), 0, nameW );
    return ret;
}

/***********************************************************************
 *           GetNamedPipeAttribute  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeAttribute( HANDLE pipe, PIPE_ATTRIBUTE_TYPE type, PSTR name,
                                   void *value, SIZE_T *size )
{
    static const ULONG codes[] = { FSCTL_PIPE_GET_PIPE_ATTRIBUTE, FSCTL_PIPE_GET_CONNECTION_ATTRIBUTE,
                                   FSCTL_PIPE_GET_HANDLE_ATTRIBUTE };
    ULONG_PTR ret_size;
    NTSTATUS status;

    if ((ULONG)type >= ARRAY_SIZE(codes) || !name || !size || *size > MAXULONG)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    status = pipe_control( pipe, codes[type], name, strlen( name ) + 1, value, *size, &ret_size );
    if (!NT_SUCCESS( status )) return set_ntstatus( status );
    *size = ret_size;
    return TRUE;
}

/***********************************************************************
 *           SetNamedPipeAttribute  (KERNEL32.@)
 */
BOOL WINAPI SetNamedPipeAttribute( HANDLE pipe, PIPE_ATTRIBUTE_TYPE type, PSTR name,
                                   void *value, SIZE_T size )
{
    static const ULONG codes[] = { FSCTL_PIPE_SET_PIPE_ATTRIBUTE, FSCTL_PIPE_SET_CONNECTION_ATTRIBUTE,
                                   FSCTL_PIPE_SET_HANDLE_ATTRIBUTE };
    SIZE_T name_size;
    NTSTATUS status;
    char *input;

    if ((ULONG)type >= ARRAY_SIZE(codes) || !name || (size && !value))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    name_size = strlen( name ) + 1;
    if (name_size > MAXULONG || size > MAXULONG - name_size)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    if (!(input = HeapAlloc( GetProcessHeap(), 0, name_size + size )))
    {
        SetLastError( ERROR_NOT_ENOUGH_MEMORY );
        return FALSE;
    }
    memcpy( input, name, name_size );
    if (size) memcpy( input + name_size, value, size );
    status = pipe_control( pipe, codes[type], input, name_size + size, NULL, 0, NULL );
    HeapFree( GetProcessHeap(), 0, input );
    return NT_SUCCESS( status ) || set_ntstatus( status );
}

/***********************************************************************
 *           GetNamedPipeClientComputerNameW  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeClientComputerNameW( HANDLE pipe, LPWSTR name, ULONG size )
{
    struct
    {
        ULONGLONG session;
        ULONGLONG process;
        USHORT    length;
        WCHAR     name[FILE_PIPE_COMPUTER_NAME_LENGTH + 1];
    } wide;
    FILE_PIPE_CLIENT_PROCESS_BUFFER_EX native;
    BYTE buffer[max( sizeof(wide), sizeof(native) )] = { 0 };
    const WCHAR *src;
    ULONG_PTR ret_size;
    ULONGLONG session;
    NTSTATUS status;
    ULONG len;

    status = pipe_control( pipe, FSCTL_PIPE_QUERY_CLIENT_PROCESS, NULL, 0, buffer, sizeof(buffer), &ret_size );
    if (!NT_SUCCESS( status )) return set_ntstatus( status );

    if (ret_size == sizeof(wide))
    {
        memcpy( &wide, buffer, sizeof(wide) );
        session = wide.session;
        len = wide.length;
        src = wide.name;
    }
    else if (ret_size == sizeof(native))
    {
        memcpy( &native, buffer, sizeof(native) );
        session = (ULONG_PTR)native.ClientSession;
        len = native.ClientComputerNameLength;
        src = native.ClientComputerBuffer;
    }
    else
    {
        SetLastError( ERROR_INVALID_DATA );
        return FALSE;
    }

    if (!session)
    {
        SetLastError( ERROR_PIPE_LOCAL );
        return FALSE;
    }
    len = min( len / sizeof(WCHAR), FILE_PIPE_COMPUTER_NAME_LENGTH );
    if (size < (len + 1) * sizeof(WCHAR))
    {
        SetLastError( ERROR_INSUFFICIENT_BUFFER );
        return FALSE;
    }
    memcpy( name, src, len * sizeof(WCHAR) );
    name[len] = 0;
    return TRUE;
}

/***********************************************************************
 *           GetNamedPipeClientComputerNameA  (KERNEL32.@)
 */
BOOL WINAPI GetNamedPipeClientComputerNameA( HANDLE pipe, LPSTR name, ULONG size )
{
    WCHAR nameW[FILE_PIPE_COMPUTER_NAME_LENGTH + 1];
    ULONG len;

    if (!GetNamedPipeClientComputerNameW( pipe, nameW, sizeof(nameW) )) return FALSE;

    len = WideCharToMultiByte( CP_ACP, 0, nameW, -1, NULL, 0, NULL, NULL );
    if (len > size)
    {
        SetLastError( ERROR_INSUFFICIENT_BUFFER );
        return FALSE;
    }
    return WideCharToMultiByte( CP_ACP, 0, nameW, -1, name, size, NULL, NULL ) != 0;
}

/* MMSYSTEM time functions */

#define MMSYSTIME_MININTERVAL 1
#define MMSYSTIME_MAXINTERVAL 65535

/******************************************************************************
 *		timeGetTime (KERNEL32.@)
 */
DWORD WINAPI timeGetTime(void)
{
    return GetTickCount();
}

/******************************************************************************
 *		timeGetSystemTime (KERNEL32.@)
 */
MMRESULT WINAPI timeGetSystemTime(MMTIME *time, UINT size)
{
    if (size >= sizeof(*time))
    {
        time->wType = TIME_MS;
        time->u.ms = timeGetTime();
    }
    return 0;
}
#ifdef __i386__

/***********************************************************************
 *		InterlockedCompareExchange (KERNEL32.@)
 */
/* LONG WINAPI InterlockedCompareExchange( PLONG dest, LONG xchg, LONG compare ); */
__ASM_STDCALL_FUNC(InterlockedCompareExchange, 12,
                  "movl 12(%esp),%eax\n\t"
                  "movl 8(%esp),%ecx\n\t"
                  "movl 4(%esp),%edx\n\t"
                  "lock; cmpxchgl %ecx,(%edx)\n\t"
                  "ret $12")

/***********************************************************************
 *		InterlockedExchange (KERNEL32.@)
 */
/* LONG WINAPI InterlockedExchange( PLONG dest, LONG val ); */
__ASM_STDCALL_FUNC(InterlockedExchange, 8,
                  "movl 8(%esp),%eax\n\t"
                  "movl 4(%esp),%edx\n\t"
                  "lock; xchgl %eax,(%edx)\n\t"
                  "ret $8")

/***********************************************************************
 *		InterlockedExchangeAdd (KERNEL32.@)
 */
/* LONG WINAPI InterlockedExchangeAdd( PLONG dest, LONG incr ); */
__ASM_STDCALL_FUNC(InterlockedExchangeAdd, 8,
                  "movl 8(%esp),%eax\n\t"
                  "movl 4(%esp),%edx\n\t"
                  "lock; xaddl %eax,(%edx)\n\t"
                  "ret $8")

/***********************************************************************
 *		InterlockedIncrement (KERNEL32.@)
 */
/* LONG WINAPI InterlockedIncrement( PLONG dest ); */
__ASM_STDCALL_FUNC(InterlockedIncrement, 4,
                  "movl 4(%esp),%edx\n\t"
                  "movl $1,%eax\n\t"
                  "lock; xaddl %eax,(%edx)\n\t"
                  "incl %eax\n\t"
                  "ret $4")

/***********************************************************************
 *		InterlockedDecrement (KERNEL32.@)
 */
__ASM_STDCALL_FUNC(InterlockedDecrement, 4,
                  "movl 4(%esp),%edx\n\t"
                  "movl $-1,%eax\n\t"
                  "lock; xaddl %eax,(%edx)\n\t"
                  "decl %eax\n\t"
                  "ret $4")

#endif  /* __i386__ */
