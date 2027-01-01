/*
 * Kernelbase internal definitions
 *
 * Copyright 2019 Alexandre Julliard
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

#ifndef __WINE_KERNELBASE_H
#define __WINE_KERNELBASE_H

#include "windef.h"
#include "winbase.h"

#ifdef __LIBERNT__
#include "synchacks.h"
#endif /* __LIBERNT__ */

struct pseudo_console
{
    HANDLE signal;
    HANDLE reference;
    HANDLE process;
};

extern WCHAR *file_name_AtoW( LPCSTR name, BOOL alloc );
extern DWORD file_name_WtoA( LPCWSTR src, INT srclen, LPSTR dest, INT destlen );
extern void init_global_data(void);
extern void init_startup_info( RTL_USER_PROCESS_PARAMETERS *params );
extern void init_locale( HMODULE module );
extern void init_console(void);
extern BOOL is_console_handle( HANDLE );

extern const WCHAR windows_dir[];
extern const WCHAR system_dir[];

static const BOOL is_win64 = (sizeof(void *) > sizeof(int));
extern BOOL is_wow64;

#ifdef __LIBERNT__
BOOL WINAPI GetWindowsAccountDomainSid( PSID sid, PSID domain_sid, DWORD *size );
void WINAPI RtlMapGenericMask( ACCESS_MASK *access, const GENERIC_MAPPING *mapping );

#ifndef NT_ERROR
#define NT_ERROR(status) ((((ULONG)(status)) >> 30) == 3)
#endif

#ifndef EX_TIMER_HIGH_RESOLUTION
#define EX_TIMER_HIGH_RESOLUTION 0x4
#define EX_TIMER_NOTIFICATION (1UL << 31)
#endif

#ifndef RTL_BARRIER_FLAGS_SPIN_ONLY
#define RTL_BARRIER_FLAGS_SPIN_ONLY   0x00000001
#define RTL_BARRIER_FLAGS_BLOCK_ONLY  0x00000002
#define RTL_BARRIER_FLAGS_DELETE_SAFE 0x00010000
#endif

#ifndef FILE_PIPE_BYTE_STREAM_TYPE
#define FILE_PIPE_BYTE_STREAM_TYPE 0
#endif

typedef struct _FILE_PIPE_REMOTE_INFORMATION
{
    LARGE_INTEGER CollectDataTime;
    ULONG MaximumCollectionCount;
} FILE_PIPE_REMOTE_INFORMATION;

#ifndef HEAP_CLASS_1
#define HEAP_CLASS_1 0x00001000
#endif

NTSTATUS WINAPI BaseGetNamedObjectDirectory( HANDLE *dir );
BOOL WINAPI GetNumaHighestNodeNumber( ULONG *node );
NTSTATUS WINAPI NtAllocateUserPhysicalPages( HANDLE process, ULONG_PTR *count, ULONG_PTR *frames );
NTSTATUS WINAPI NtFreeUserPhysicalPages( HANDLE process, ULONG_PTR *count, ULONG_PTR *frames );
NTSTATUS WINAPI NtMapUserPhysicalPages( void *addr, ULONG_PTR count, ULONG_PTR *frames );
NTSTATUS WINAPI RtlRegisterCfgTargetRange( void *base, SIZE_T size );
void WINAPI RtlUnregisterCfgTargetRange( void *base );
void WINAPI BasepAdjustObjectAttributesForPrivateNamespace( OBJECT_ATTRIBUTES *attr );
NTSTATUS WINAPI NtCreateTimer2( HANDLE *handle, void *reserved, OBJECT_ATTRIBUTES *attr,
                                ULONG attributes, ACCESS_MASK access );
BOOLEAN WINAPI RtlBarrier( RTL_BARRIER *barrier, ULONG flags );
void WINAPI RtlDeleteBarrier( RTL_BARRIER *barrier );
BOOLEAN WINAPI RtlFlushSecureMemoryCache( void *addr, SIZE_T size );
NTSTATUS WINAPI RtlInitBarrier( RTL_BARRIER *barrier, LONG count, LONG spin_count );
#endif

static inline BOOL set_ntstatus( NTSTATUS status )
{
    if (status) SetLastError( RtlNtStatusToDosError( status ));
    return !status;
}

/* make the kernel32 names available */
#define HeapAlloc(heap, flags, size) RtlAllocateHeap(heap, flags, size)
#define HeapReAlloc(heap, flags, ptr, size) RtlReAllocateHeap(heap, flags, ptr, size)
#define HeapFree(heap, flags, ptr) RtlFreeHeap(heap, flags, ptr)

#endif /* __WINE_KERNELBASE_H */
