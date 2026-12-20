/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Setup format decisions on existing and newly created volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define VOID void
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define _wcsicmp wcscmp
#define StringCchCopyW(d, n, s) wcsncpy(d, s, n)
#define IsEqualGUID(a, b) (*(a) == *(b))
#define GetSelectedRegion(control) (&Selected)
#define GetInstallBlocker(p) 0
#define IsListEmpty(p) TRUE
#define LoadStringW(h, id, buf, count) ((void)(buf))
#define SetupMessage(...) IDOK
#define ConvertEmptyDisk(...) FALSE
#define CreateRegionPartition(...) FALSE
#define RedrawDiskList(...) ((void)0)
#define IsUnformatted(info) FALSE
#define IsUnknown(info) FALSE
#define VolumeHasDirectory(...) FALSE
#define DPRINT1(...) ((void)0)
#define IsInstallTargetPartition(setup, part) TRUE
#define MarkVolumeFormatUser(v) (PlanState.UserChosen = TRUE)

typedef int BOOLEAN;
typedef unsigned int UINT, DWORD;
typedef wchar_t WCHAR;
typedef void *HWND;
typedef const WCHAR *PCWSTR;
enum { FixedMedia, Formatted, IDOK, PARTITION_STYLE_GPT, IDS_DISK_FORMAT_WARN,
       IDS_DISK_FORMAT_NTFS, IDS_DISK_FORMAT_EXISTING };
static const int PARTITION_SYSTEM_GUID = 1, PARTITION_BASIC_DATA_GUID = 2;
typedef struct { int New, FormatState; struct { PCWSTR FileSystem; } Info; } VOLENTRY, *PVOLENTRY;
typedef struct { int DiskStyle, MediaType, BiosFound; } DISKENTRY;
typedef struct { DISKENTRY *DiskEntry; int PartitionTypeGuid, IsPartitioned; PVOLENTRY Volume; } PARTENTRY, *PPARTENTRY;
typedef struct { int bUnattend; struct { int FormatPartition; } USetupData; } SETUPDATA, *PSETUPDATA;
typedef struct { WCHAR FileSystemName[16]; int UserChosen; } VOL_CREATE_INFO, *PVOL_CREATE_INFO;

static PARTENTRY Selected;
static PPARTENTRY InstallPartition;
static VOL_CREATE_INFO PlanState;
static int Plans, Failures, FailAllocation, Checks;
static DWORD OverrideLength;

#define CHECK(expr) do { ++Checks; if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); ++Failures; } } while (0)

static PVOL_CREATE_INFO
FindVolumeFormatPlan(PVOLENTRY volume)
{
    return Plans && volume == Selected.Volume ? &PlanState : NULL;
}

static BOOLEAN
PlanVolumeFormat(PVOLENTRY volume, PCWSTR name, PCWSTR label)
{
    if (FailAllocation)
        return FALSE;
    ++Plans;
    wcscpy(PlanState.FileSystemName, name);
    return TRUE;
}

static DWORD
GetEnvironmentVariableW(PCWSTR name, WCHAR *buffer, DWORD size)
{
    if (OverrideLength >= size)
        wcscpy(buffer, L"partial");
    else if (OverrideLength)
        wcscpy(buffer, L"F2FS");
    return OverrideLength;
}

#include "install_format.h"

int
main(void)
{
    SETUPDATA setup = {0};
    DISKENTRY disk = { PARTITION_STYLE_GPT, FixedMedia, TRUE };
    VOLENTRY volume = { FALSE, Formatted, {L"NTFS"} };
    Selected = (PARTENTRY){ &disk, PARTITION_BASIC_DATA_GUID, TRUE, &volume };

    CHECK(ApplyInstallSelection(NULL, &setup));
    CHECK(InstallPartition == &Selected && !Plans);

    volume.New = TRUE;
    Plans = 0;
    FailAllocation = TRUE;
    CHECK(!ApplyInstallSelection(NULL, &setup));
    FailAllocation = FALSE;
    OverrideLength = 64;
    CHECK(ApplyInstallSelection(NULL, &setup));
#ifdef LIBERNT_DEFAULT_SYSTEM_FS
    CHECK(!wcscmp(PlanState.FileSystemName, L"F2FS"));
#else
    CHECK(!wcscmp(PlanState.FileSystemName, L"NTFS"));
#endif
    OverrideLength = 0;
    Plans = 0;
    volume.New = FALSE;
    setup.bUnattend = TRUE;
    CHECK(ApplyInstallSelection(NULL, &setup) && !Plans);
    volume.Info.FileSystem = L"FAT";
    CHECK(!ApplyInstallSelection(NULL, &setup) && !Plans);
#ifdef LIBERNT_DEFAULT_SYSTEM_FS
    volume.Info.FileSystem = L"F2FS";
    CHECK(ApplyInstallSelection(NULL, &setup) && !Plans);
#endif
    volume.Info.FileSystem = L"NTFS";
    setup.USetupData.FormatPartition = TRUE;
    CHECK(ApplyInstallSelection(NULL, &setup) && Plans == 1);
#ifdef LIBERNT_DEFAULT_SYSTEM_FS
    CHECK(!wcscmp(PlanState.FileSystemName, L"F2FS"));
#else
    CHECK(!wcscmp(PlanState.FileSystemName, L"NTFS"));
#endif
    setup.bUnattend = FALSE;
    setup.USetupData.FormatPartition = FALSE;
    PlanVolumeFormat(&volume, L"FAT", NULL);
    PlanState.UserChosen = TRUE;
    CHECK(ApplyInstallSelection(NULL, &setup));
    CHECK(!wcscmp(PlanState.FileSystemName, L"FAT"));

    Plans = 0;
    OverrideLength = 4;
    PlanSystemVolumeFormat(&volume);
#ifdef LIBERNT_DEFAULT_SYSTEM_FS
    CHECK(Plans == 1);
#else
    CHECK(Plans == 0);
#endif
    Selected.PartitionTypeGuid = PARTITION_SYSTEM_GUID;
    CHECK(IsSystemPartitionEntry(&Selected));
    DoFormatPartition(NULL, &setup);
    CHECK(!wcscmp(PlanState.FileSystemName, L"FAT32"));
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
