/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     SetFileInformationByHandle
 * COPYRIGHT:   Adapted from Wine dlls/kernelbase/file.c
 *              Copyright 1993 John Burton
 *              Copyright 1996, 2004 Alexandre Julliard
 *              Copyright 2008 Jeff Zaroyko
 */

#include "k32_api.h"

#include <ndk/rtlfuncs.h>
#include <ndk/iofuncs.h>

#define NDEBUG
#include <debug.h>


/***********************************************************************
 *	SetFileInformationByHandle   (kernelbase.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH SetFileInformationByHandle( HANDLE file, FILE_INFO_BY_HANDLE_CLASS class,
                                                          void *info, DWORD size )
{
    NTSTATUS status;
    IO_STATUS_BLOCK io;

    switch (class)
    {
    case FileCaseSensitiveInfo:
        status = NtSetInformationFile( file, &io, info, size, FileCaseSensitiveInformation );
        break;
    case FileAllocationInfo:
        status = NtSetInformationFile( file, &io, info, size, FileAllocationInformation );
        break;
    case FileEndOfFileInfo:
        status = NtSetInformationFile( file, &io, info, size, FileEndOfFileInformation );
        break;
    case FileBasicInfo:
        status = NtSetInformationFile( file, &io, info, size, FileBasicInformation );
        break;
    case FileDispositionInfo:
        status = NtSetInformationFile( file, &io, info, size, FileDispositionInformation );
        break;
    case FileDispositionInfoEx:
        status = NtSetInformationFile( file, &io, info, size, FileDispositionInformationEx );
        break;
    case FileIoPriorityHintInfo:
        status = NtSetInformationFile( file, &io, info, size, FileIoPriorityHintInformation );
        break;
    case FileRenameInfo:
    case FileRenameInfoEx:
        if (((FILE_RENAME_INFORMATION *)info)->RootDirectory)
        {
            SetLastError( ERROR_INVALID_PARAMETER );
            return FALSE;
        }
        if (size >= FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + sizeof(WCHAR) &&
            ((FILE_RENAME_INFORMATION *)info)->FileName[0] == L':')
        {
            status = NtSetInformationFile( file, &io, info, size,
                    class == FileRenameInfo ? FileRenameInformation : FileRenameInformationEx );
            break;
        }
        {
            FILE_RENAME_INFORMATION *rename_info;
            UNICODE_STRING nt_name;
            ULONG size;

            if ((status = RtlDosPathNameToNtPathName_U_WithStatus( ((FILE_RENAME_INFORMATION *)info)->FileName,
                                                                   &nt_name, NULL, NULL )))
                break;

            size = sizeof(*rename_info) + nt_name.Length;
            if ((rename_info = HeapAlloc( GetProcessHeap(), 0, size )))
            {
                memcpy( rename_info, info, sizeof(*rename_info) );
                memcpy( rename_info->FileName, nt_name.Buffer, nt_name.Length + sizeof(WCHAR) );
                rename_info->FileNameLength = nt_name.Length;
                status = NtSetInformationFile( file, &io, rename_info, size,
                        class == FileRenameInfo ? FileRenameInformation : FileRenameInformationEx );
                HeapFree( GetProcessHeap(), 0, rename_info );
            }
            else
                status = STATUS_NO_MEMORY;
            RtlFreeUnicodeString( &nt_name );
            break;
        }
    case FileStandardInfo:
    case FileCompressionInfo:
    case FileAttributeTagInfo:
    case FileRemoteProtocolInfo:
    case FileNameInfo:
    case FileStreamInfo:
    case FileIdBothDirectoryInfo:
    case FileIdBothDirectoryRestartInfo:
    case FileFullDirectoryInfo:
    case FileFullDirectoryRestartInfo:
    case FileStorageInfo:
    case FileAlignmentInfo:
    case FileIdInfo:
    case FileIdExtdDirectoryInfo:
    case FileIdExtdDirectoryRestartInfo:
    case FileNormalizedNameInfo:
    default:
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
#ifdef __LIBERNT__
    if (!NT_SUCCESS(status))
    {
        SetLastError( RtlNtStatusToDosError( status ));
        return FALSE;
    }
    return TRUE;
#else
    return set_ntstatus( status );
#endif
}
