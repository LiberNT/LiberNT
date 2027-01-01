/*
 * PROJECT:         ReactOS DiskPart
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            base/system/diskpart/format.c
 * PURPOSE:         Manages all the partitions of the OS in an interactive way.
 * PROGRAMMERS:     Lee Schroeder
 */

#include "diskpart.h"

#include <fmifs/fmifs.h>
#include <fmifs/fatdefault.h>

#define NDEBUG
#include <debug.h>

static BOOLEAN FormatSuccess;

BOOLEAN
WINAPI
FormatCallback(
    CALLBACKCOMMAND Command,
    ULONG Size,
    PVOID Argument)
{
    PDWORD      percent;

    switch (Command)
    {
        case PROGRESS:
            percent = (PDWORD)Argument;
            ConResPrintf(StdOut, IDS_FORMAT_PROGRESS, *percent);
            break;

        case DONE:
            FormatSuccess = *(PBOOLEAN)Argument;
            break;

        default:
            DPRINT1("Callback (%u %lu %p)\n", Command, Size, Argument);
            break;
    }

    return TRUE;
}


EXIT_CODE
format_main(
    _In_ INT argc,
    _In_ PWSTR *argv)
{
    PWSTR pszSuffix = NULL;
    PWSTR pszFileSystem = NULL;
    PWSTR pszLabel = NULL;
    BOOLEAN bQuickFormat = FALSE;
    ULONG ulClusterSize = 0;
//    FMIFS_MEDIA_FLAG MediaType = FMIFS_HARDDISK;
    INT i;
    BOOLEAN Success = FALSE;


    if (CurrentVolume == NULL)
    {
        ConResPuts(StdOut, IDS_SELECT_NO_VOLUME);
        return EXIT_SUCCESS;
    }

    for (i = 1; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"noerr") == 0)
        {
            /* noerr */
            DPRINT("NoErr\n", pszSuffix);
            ConPuts(StdOut, L"The NOERR option is not supported yet!\n");
#if 0
            bNoErr = TRUE;
#endif
        }
    }

    for (i = 1; i < argc; i++)
    {
        if (HasPrefix(argv[i], L"fs=", &pszSuffix))
        {
            /* fs=<fs> */
            pszFileSystem = pszSuffix;
        }
        else if (HasPrefix(argv[i], L"revision=", &pszSuffix))
        {
            /* revision=<X.XX> */
            ConPuts(StdOut, L"The REVISION option is not supported yet!\n");
        }
        else if (HasPrefix(argv[i], L"label=", &pszSuffix))
        {
            /* label=<"label"> */
            pszLabel = pszSuffix;
        }
        else if (HasPrefix(argv[i], L"unit=", &pszSuffix))
        {
            /* unit=<N> */
            ulClusterSize = wcstoul(pszSuffix, NULL, 0);
            if ((ulClusterSize == 0) && (errno == ERANGE))
            {
                ConResPuts(StdErr, IDS_ERROR_INVALID_ARGS);
                goto done;
            }
        }
        else if (_wcsicmp(argv[i], L"recommended") == 0)
        {
            /* recommended */
            ConPuts(StdOut, L"The RECOMMENDED option is not supported yet!\n");
        }
        else if (_wcsicmp(argv[i], L"quick") == 0)
        {
            /* quick */
            bQuickFormat = TRUE;
        }
        else if (_wcsicmp(argv[i], L"compress") == 0)
        {
            /* compress */
            ConPuts(StdOut, L"The COMPRESS option is not supported yet!\n");
        }
        else if (_wcsicmp(argv[i], L"override") == 0)
        {
            /* override */
            ConPuts(StdOut, L"The OVERRIDE option is not supported yet!\n");
        }
        else if (_wcsicmp(argv[i], L"duplicate") == 0)
        {
            /* duplicate */
            ConPuts(StdOut, L"The DUPLICATE option is not supported yet!\n");
        }
        else if (_wcsicmp(argv[i], L"nowait") == 0)
        {
            /* nowait */
            ConPuts(StdOut, L"The NOWAIT option is not supported yet!\n");
        }
        else if (_wcsicmp(argv[i], L"noerr") == 0)
        {
            /* noerr - Already handled above */
        }
        else
        {
            ConResPuts(StdErr, IDS_ERROR_INVALID_ARGS);
            return EXIT_SUCCESS;
        }
    }

    DPRINT("VolumeName    : %S\n", CurrentVolume->VolumeName);
    DPRINT("DeviceName    : %S\n", CurrentVolume->DeviceName);
    DPRINT("DriveLetter   : %C\n", CurrentVolume->DriveLetter);
#if 0
    switch (CurrentVolume->VolumeType)
    {
        case VOLUME_TYPE_CDROM:
            MediaType = FMIFS_REMOVABLE; // ???
            break;

        case VOLUME_TYPE_PARTITION:
            MediaType = FMIFS_HARDDISK;
            break;

        case VOLUME_TYPE_REMOVABLE:
            MediaType = FMIFS_REMOVABLE; // ???
            break;

        case VOLUME_TYPE_UNKNOWN:
        default:
            MediaType = FMIFS_REMOVABLE; // ???
            break;
    }
#endif

    DPRINT("FileSystem: %S\n", pszFileSystem);
    DPRINT("Label: %S\n", pszLabel);
    DPRINT("Quick: %d\n", bQuickFormat);
    DPRINT("ClusterSize: %lu\n", ulClusterSize);

    if (pszFileSystem == NULL)
    {
        WCHAR Device[MAX_PATH];

        StringCchCopyW(Device, ARRAYSIZE(Device), CurrentVolume->VolumeName);
        Device[wcslen(Device) - 1] = UNICODE_NULL;
        pszFileSystem = GetDefaultFatFileSystem(Device);
    }

    if (pszLabel == NULL)
        pszLabel = L"";

    FormatSuccess = FALSE;
    FormatEx(CurrentVolume->VolumeName,
             FMIFS_HARDDISK,
             pszFileSystem,
             pszLabel,
             bQuickFormat,
             ulClusterSize,
             FormatCallback);
    Success = FormatSuccess;

done:
    ConPuts(StdOut, L"\n");
    if (Success)
    {
        RefreshVolumeList();
        ConResPrintf(StdOut, IDS_FORMAT_SUCCESS);
    }
    else
        ConResPrintf(StdOut, IDS_FORMAT_FAIL);

    return EXIT_SUCCESS;
}
