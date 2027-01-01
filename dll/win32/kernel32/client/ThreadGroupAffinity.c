/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Processor group affinity of threads
 * COPYRIGHT:   Adapted from Wine dlls/kernelbase/thread.c
 *              Copyright 1996, 2002, 2019 Alexandre Julliard
 */

#include "k32_api.h"

/* Taken from Wine kernelbase/thread.c */

/***********************************************************************
 *           GetThreadGroupAffinity   (kernelbase.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH GetThreadGroupAffinity( HANDLE thread, GROUP_AFFINITY *affinity )
{
#ifdef __LIBERNT__
    NTSTATUS status;
#endif

    if (!affinity)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
#ifdef __LIBERNT__
    status = NtQueryInformationThread( thread, ThreadGroupInformation,
                                       affinity, sizeof(*affinity), NULL );
    if (!NT_SUCCESS(status))
    {
        SetLastError( RtlNtStatusToDosError( status ));
        return FALSE;
    }
    return TRUE;
#else
    return set_ntstatus( NtQueryInformationThread( thread, ThreadGroupInformation,
                                                   affinity, sizeof(*affinity), NULL ));
#endif
}


/***********************************************************************
 *           SetThreadGroupAffinity   (kernelbase.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH SetThreadGroupAffinity( HANDLE thread, const GROUP_AFFINITY *new,
                                                      GROUP_AFFINITY *old )
{
#ifdef __LIBERNT__
    NTSTATUS status;
#endif

    if (old && !GetThreadGroupAffinity( thread, old )) return FALSE;
#ifdef __LIBERNT__
    status = NtSetInformationThread( thread, ThreadGroupInformation, (void *)new, sizeof(*new) );
    if (!NT_SUCCESS(status))
    {
        SetLastError( RtlNtStatusToDosError( status ));
        return FALSE;
    }
    return TRUE;
#else
    return set_ntstatus( NtSetInformationThread( thread, ThreadGroupInformation, new, sizeof(*new) ));
#endif
}
