/*
 * SetupAPI driver-related functions
 *
 * Copyright 2005-2006 Herv� Poussineau (hpoussin@reactos.org)
 * Copyright 2026 Ahmed ARIF (arif.ing@outlook.com)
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

#include "setupapi_private.h"

#include <devguid.h>

/* Unicode constants */
static const WCHAR BackSlash[] = {'\\',0};
static const WCHAR ClassGUID[]  = {'C','l','a','s','s','G','U','I','D',0};
static const WCHAR DotCoInstallers[]  = {'.','C','o','I','n','s','t','a','l','l','e','r','s',0};
static const WCHAR InfDirectory[] = {'i','n','f','\\',0};
static const WCHAR Version[]  = {'V','e','r','s','i','o','n',0};

static const WCHAR INF_MANUFACTURER[]  = {'M','a','n','u','f','a','c','t','u','r','e','r',0};
static const WCHAR INF_PROVIDER[]  = {'P','r','o','v','i','d','e','r',0};
static const WCHAR INF_DRIVER_VER[]  = {'D','r','i','v','e','r','V','e','r',0};


/***********************************************************************
 *		struct InfFileDetails management
 */
VOID
ReferenceInfFile(struct InfFileDetails* infFile)
{
    InterlockedIncrement(&infFile->References);
}

VOID
DereferenceInfFile(struct InfFileDetails* infFile)
{
    if (InterlockedDecrement(&infFile->References) == 0)
    {
        SetupCloseInfFile(infFile->hInf);
        HeapFree(GetProcessHeap(), 0, infFile);
    }
}

static CRITICAL_SECTION InfCacheCs;
static CRITICAL_SECTION_DEBUG InfCacheCsDebug =
{
    0, 0, &InfCacheCs,
    { &InfCacheCsDebug.ProcessLocksList, &InfCacheCsDebug.ProcessLocksList },
    0, 0, { (DWORD_PTR)(__FILE__ ": InfCacheCs") }
};
static CRITICAL_SECTION InfCacheCs = { &InfCacheCsDebug, -1, 0, 0, 0, 0 };

#define INF_CACHE_MAX_ENTRIES 512

struct InfCacheEntry
{
    struct InfCacheEntry *Next;
    struct InfFileDetails *Details;
    FILETIME LastWriteTime;
    DWORD FileSizeLow;
    DWORD FileSizeHigh;
    WCHAR Path[ANYSIZE_ARRAY];
};

static struct InfCacheEntry *InfCacheHead;
static DWORD InfCacheCount;

static BOOL
InfCacheStampMatches(
    IN const struct InfCacheEntry *Entry,
    IN const WIN32_FILE_ATTRIBUTE_DATA *Attributes)
{
    return Entry->FileSizeLow == Attributes->nFileSizeLow &&
           Entry->FileSizeHigh == Attributes->nFileSizeHigh &&
           Entry->LastWriteTime.dwLowDateTime == Attributes->ftLastWriteTime.dwLowDateTime &&
           Entry->LastWriteTime.dwHighDateTime == Attributes->ftLastWriteTime.dwHighDateTime;
}

static struct InfFileDetails *
OpenInfFileDetails(
    IN LPCWSTR FullInfFileName,
    IN HINF Template)
{
    struct InfFileDetails *details;
    PWCHAR last;
    DWORD Needed;

    Needed = FIELD_OFFSET(struct InfFileDetails, szData)
        + strlenW(FullInfFileName) * sizeof(WCHAR) + sizeof(UNICODE_NULL);

    details = HeapAlloc(GetProcessHeap(), 0, Needed);
    if (!details)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    memset(details, 0, Needed);
    strcpyW(details->szData, FullInfFileName);
    last = strrchrW(details->szData, '\\');
    if (last)
    {
        details->DirectoryName = details->szData;
        details->FileName = last + 1;
        *last = '\0';
    }
    else
        details->FileName = details->szData;
    ReferenceInfFile(details);
    details->hInf = (Template != INVALID_HANDLE_VALUE)
        ? PARSER_clone_inf(Template)
        : SetupOpenInfFileW(FullInfFileName, NULL, INF_STYLE_WIN4, NULL);
    if (details->hInf == INVALID_HANDLE_VALUE)
    {
        DWORD lastError = GetLastError();

        HeapFree(GetProcessHeap(), 0, details);
        SetLastError(lastError);
        return NULL;
    }
    return details;
}

/*
 * SetupDiBuildDriverInfoList reparses the whole INF directory once per device,
 * which dominates device installation. Cache a private, immutable parse
 * template and clone it for each consumer: Include/Needs mutates HINF graphs.
 */
struct InfFileDetails *
CreateInfFileDetails(
    IN LPCWSTR FullInfFileName)
{
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    struct InfCacheEntry *entry;
    struct InfCacheEntry *newEntry;
    struct InfFileDetails *details;
    SIZE_T pathLength;

    if (!GetFileAttributesExW(FullInfFileName, GetFileExInfoStandard, &attributes))
        return OpenInfFileDetails(FullInfFileName, INVALID_HANDLE_VALUE);

    EnterCriticalSection(&InfCacheCs);
    for (entry = InfCacheHead; entry != NULL; entry = entry->Next)
    {
        if (strcmpiW(entry->Path, FullInfFileName) != 0)
            continue;

        if (InfCacheStampMatches(entry, &attributes))
        {
            details = entry->Details;
            ReferenceInfFile(details);
            LeaveCriticalSection(&InfCacheCs);
            {
                struct InfFileDetails *copy = OpenInfFileDetails(FullInfFileName, details->hInf);
                DWORD error = GetLastError();
                DereferenceInfFile(details);
                SetLastError(error);
                return copy;
            }
        }

        break;
    }
    LeaveCriticalSection(&InfCacheCs);

    details = OpenInfFileDetails(FullInfFileName, INVALID_HANDLE_VALUE);
    if (details == NULL)
        return NULL;

    pathLength = strlenW(FullInfFileName);
    newEntry = HeapAlloc(GetProcessHeap(),
                         0,
                         FIELD_OFFSET(struct InfCacheEntry, Path) + (pathLength + 1) * sizeof(WCHAR));
    if (newEntry == NULL)
        return details;

    /* The template is never returned to a caller or used for installation. */
    newEntry->Details = OpenInfFileDetails(FullInfFileName, details->hInf);
    if (newEntry->Details == NULL)
    {
        HeapFree(GetProcessHeap(), 0, newEntry);
        return details;
    }
    newEntry->LastWriteTime = attributes.ftLastWriteTime;
    newEntry->FileSizeLow = attributes.nFileSizeLow;
    newEntry->FileSizeHigh = attributes.nFileSizeHigh;
    strcpyW(newEntry->Path, FullInfFileName);

    EnterCriticalSection(&InfCacheCs);
    for (entry = InfCacheHead; entry != NULL; entry = entry->Next)
    {
        if (strcmpiW(entry->Path, FullInfFileName) != 0)
            continue;

        if (!InfCacheStampMatches(entry, &attributes))
        {
            struct InfFileDetails *stale = entry->Details;

            entry->Details = newEntry->Details;
            entry->LastWriteTime = attributes.ftLastWriteTime;
            entry->FileSizeLow = attributes.nFileSizeLow;
            entry->FileSizeHigh = attributes.nFileSizeHigh;
            LeaveCriticalSection(&InfCacheCs);

            DereferenceInfFile(stale);
            HeapFree(GetProcessHeap(), 0, newEntry);
            return details;
        }

        LeaveCriticalSection(&InfCacheCs);
        DereferenceInfFile(newEntry->Details);
        HeapFree(GetProcessHeap(), 0, newEntry);
        return details;
    }

    if (InfCacheCount >= INF_CACHE_MAX_ENTRIES)
    {
        LeaveCriticalSection(&InfCacheCs);
        DereferenceInfFile(newEntry->Details);
        HeapFree(GetProcessHeap(), 0, newEntry);
        return details;
    }

    newEntry->Next = InfCacheHead;
    InfCacheHead = newEntry;
    InfCacheCount++;
    LeaveCriticalSection(&InfCacheCs);

    return details;
}

BOOL
DestroyDriverInfoElement(struct DriverInfoElement* driverInfo)
{
    DereferenceInfFile(driverInfo->InfFileDetails);
    HeapFree(GetProcessHeap(), 0, driverInfo->MatchingId);
    HeapFree(GetProcessHeap(), 0, driverInfo->InfIds);
    HeapFree(GetProcessHeap(), 0, driverInfo);
    return TRUE;
}

/***********************************************************************
 *		Helper functions for SetupDiBuildDriverInfoList
 */
static BOOL
IsManufacturerCompatible(
    IN PINFCONTEXT ContextManufacturer)
{
    WCHAR TargetOSVersion[LINE_LEN];
    DWORD FieldCount, i;

    FieldCount = SetupGetFieldCount(ContextManufacturer);
    if (FieldCount < 2)
        return TRUE;

    for (i = 2; i <= FieldCount; i++)
    {
        if (SetupGetStringFieldW(ContextManufacturer, i, TargetOSVersion, LINE_LEN, NULL) &&
            SETUPAPI_IsTargetOSVersionCompatible(TargetOSVersion))
        {
            return TRUE;
        }
    }

    return FALSE;
}

static DWORD
GetInfFeatureScore(
    IN HINF hInf,
    IN PCWSTR Section)
{
    INFCONTEXT Context;
    WCHAR Text[16];
    PWSTR End;
    ULONG FeatureScore;

    /* The directive is a single hexadecimal byte, written without a 0x prefix */
    if (SetupFindFirstLineW(hInf, Section, L"FeatureScore", &Context) &&
        SetupGetStringFieldW(&Context, 1, Text, ARRAY_SIZE(Text), NULL) &&
        Text[0] != UNICODE_NULL)
    {
        FeatureScore = wcstoul(Text, &End, 16);
        if (*End == UNICODE_NULL && FeatureScore <= 0xFF)
            return FeatureScore;
    }
    return 0xFF;
}

static BOOL
AddKnownDriverToList(
    IN PLIST_ENTRY DriverListHead,
    IN DWORD DriverType, /* SPDIT_CLASSDRIVER or SPDIT_COMPATDRIVER */
    IN LPGUID ClassGuid,
    IN struct InfFileDetails *InfFileDetails,
    IN LPCWSTR InfFile,
    IN LPCWSTR SectionName,
    IN LPCWSTR DriverDescription,
    IN LPCWSTR ProviderName,
    IN LPCWSTR ManufacturerName,
    IN LPCWSTR MatchingId,
    IN FILETIME DriverDate,
    IN DWORDLONG DriverVersion,
    IN DWORD Rank,
    IN LPWSTR InfIds OPTIONAL)
{
    struct DriverInfoElement *driverInfo = NULL;
    HANDLE hFile = INVALID_HANDLE_VALUE;
    BOOL Result = FALSE;
    BOOL ret = FALSE;

    driverInfo = HeapAlloc(GetProcessHeap(), 0, sizeof(struct DriverInfoElement));
    if (!driverInfo)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    memset(driverInfo, 0, sizeof(struct DriverInfoElement));

    driverInfo->Params.cbSize = sizeof(SP_DRVINSTALL_PARAMS);
    driverInfo->Params.Reserved = (ULONG_PTR)driverInfo;

    driverInfo->Details.cbSize = sizeof(SP_DRVINFO_DETAIL_DATA_W);
    driverInfo->Details.Reserved = (ULONG_PTR)driverInfo;

    /* Copy InfFileName field */
    lstrcpynW(driverInfo->Details.InfFileName, InfFile, MAX_PATH - 1);
    driverInfo->Details.InfFileName[MAX_PATH - 1] = '\0';

    /* Fill InfDate field */
    hFile = CreateFileW(
        InfFile,
        GENERIC_READ, FILE_SHARE_READ,
        NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        goto cleanup;
    Result = GetFileTime(hFile, NULL, NULL, &driverInfo->Details.InfDate);
    if (!Result)
        goto cleanup;

    /* Fill SectionName field */
    lstrcpynW(driverInfo->Details.SectionName, SectionName, LINE_LEN);

    /* Fill DrvDescription field */
    lstrcpynW(driverInfo->Details.DrvDescription, DriverDescription, LINE_LEN);

    /* Copy MatchingId information */
    if (MatchingId)
    {
        driverInfo->MatchingId = HeapAlloc(GetProcessHeap(), 0, (strlenW(MatchingId) + 1) * sizeof(WCHAR));
        if (!driverInfo->MatchingId)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }
        RtlCopyMemory(driverInfo->MatchingId, MatchingId, (strlenW(MatchingId) + 1) * sizeof(WCHAR));
    }
    else
        driverInfo->MatchingId = NULL;

    if (DriverType == SPDIT_COMPATDRIVER)
    {
        WCHAR ActualSection[LINE_LEN];

        if (!SetupDiGetActualSectionToInstallW(InfFileDetails->hInf, SectionName, ActualSection,
                                               ARRAY_SIZE(ActualSection), NULL, NULL))
        {
            lstrcpynW(ActualSection, SectionName, ARRAY_SIZE(ActualSection));
        }
        /* TODO: the signature score, the top byte of a Windows driver rank, is not computed */
        Rank |= GetInfFeatureScore(InfFileDetails->hInf, ActualSection) << 16;
    }

    TRACE("Adding driver '%s' [%s/%s] (Rank 0x%lx)\n",
        debugstr_w(driverInfo->Details.DrvDescription), debugstr_w(InfFile),
        debugstr_w(SectionName), Rank);

    driverInfo->Params.Rank = Rank;
    memcpy(&driverInfo->DriverDate, &DriverDate, sizeof(FILETIME));
    memcpy(&driverInfo->ClassGuid, ClassGuid, sizeof(GUID));
    driverInfo->Info.DriverType = DriverType;
    driverInfo->Info.Reserved = (ULONG_PTR)driverInfo;
    lstrcpynW(driverInfo->Info.Description, driverInfo->Details.DrvDescription, LINE_LEN - 1);
    driverInfo->Info.Description[LINE_LEN - 1] = '\0';
    lstrcpynW(driverInfo->Info.MfgName, ManufacturerName, LINE_LEN - 1);
    driverInfo->Info.MfgName[LINE_LEN - 1] = '\0';
    if (ProviderName)
    {
        lstrcpynW(driverInfo->Info.ProviderName, ProviderName, LINE_LEN - 1);
        driverInfo->Info.ProviderName[LINE_LEN - 1] = '\0';
    }
    else
        driverInfo->Info.ProviderName[0] = '\0';
    driverInfo->Info.DriverDate = DriverDate;
    driverInfo->Info.DriverVersion = DriverVersion;
    driverInfo->InfIds = InfIds;
    ReferenceInfFile(InfFileDetails);
    driverInfo->InfFileDetails = InfFileDetails;

    InsertTailList(DriverListHead, &driverInfo->ListEntry);

    ret = TRUE;

cleanup:
    if (!ret)
    {
        if (driverInfo)
            HeapFree(GetProcessHeap(), 0, driverInfo->MatchingId);
        HeapFree(GetProcessHeap(), 0, driverInfo);
    }
    if (hFile != INVALID_HANDLE_VALUE)
        CloseHandle(hFile);

    return ret;
}

static BOOL
AddDriverToList(
    IN PLIST_ENTRY DriverListHead,
    IN DWORD DriverType, /* SPDIT_CLASSDRIVER or SPDIT_COMPATDRIVER */
    IN LPGUID ClassGuid,
    IN INFCONTEXT ContextDevice,
    IN struct InfFileDetails *InfFileDetails,
    IN LPCWSTR InfFile,
    IN LPCWSTR ProviderName,
    IN LPCWSTR ManufacturerName,
    IN LPCWSTR MatchingId,
    IN FILETIME DriverDate,
    IN DWORDLONG DriverVersion,
    IN DWORD Rank)
{
    LPWSTR SectionName = NULL;
    LPWSTR DriverDescription = NULL;
    LPWSTR InfIds = NULL;
    LPWSTR pId;
    DWORD FieldCount, Length, RequiredSize, i;
    BOOL Result;
    BOOL ret = FALSE;

    FieldCount = SetupGetFieldCount(&ContextDevice);
    for (i = 2, Length = 1; i <= FieldCount; i++)
    {
        if (!SetupGetStringFieldW(&ContextDevice, i, NULL, 0, &RequiredSize))
            goto cleanup;
        Length += RequiredSize;
    }
    if (FieldCount < 2)
        Length++;
    InfIds = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
    if (!InfIds)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    for (i = 2, pId = InfIds; i <= FieldCount; i++)
    {
        if (!SetupGetStringFieldW(&ContextDevice, i, pId, Length - (DWORD)(pId - InfIds), &RequiredSize))
            goto cleanup;
        pId += RequiredSize;
    }
    if (FieldCount < 2)
        *pId++ = UNICODE_NULL;
    *pId = UNICODE_NULL;
    ASSERT(pId == InfIds + Length - 1);

    /* An explicitly selected class driver uses its INF model's hardware ID. */
    if (!MatchingId && *InfIds)
        MatchingId = InfIds;

    /* Read SectionName */
    SectionName = MyMalloc(LINE_LEN);
    if (!SectionName)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    ZeroMemory(SectionName, LINE_LEN);
    Result = SetupGetStringFieldW(
        &ContextDevice,
        1,
        SectionName,
        LINE_LEN,
        NULL);
    if (!Result)
        goto cleanup;

    /* Read DriverDescription */
    DriverDescription = MyMalloc(LINE_LEN);
    if (!DriverDescription)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    ZeroMemory(DriverDescription, LINE_LEN);
    Result = SetupGetStringFieldW(
        &ContextDevice,
        0, /* Field index */
        DriverDescription, LINE_LEN,
        NULL);

    ret = AddKnownDriverToList(
        DriverListHead,
        DriverType,
        ClassGuid,
        InfFileDetails,
        InfFile,
        SectionName,
        DriverDescription,
        ProviderName,
        ManufacturerName,
        DriverType == SPDIT_CLASSDRIVER ? InfIds : MatchingId,
        DriverDate,
        DriverVersion,
        Rank,
        InfIds);
    if (ret)
        InfIds = NULL;

cleanup:
    MyFree(SectionName);
    MyFree(DriverDescription);
    HeapFree(GetProcessHeap(), 0, InfIds);

    return ret;
}

static BOOL
GetVersionInformationFromInfFile(
    IN HINF hInf,
    OUT LPGUID ClassGuid,
    OUT LPWSTR* pProviderName,
    OUT FILETIME* DriverDate,
    OUT DWORDLONG* DriverVersion)
{
    DWORD RequiredSize;
    WCHAR guidW[MAX_GUID_STRING_LEN + 1];
    LPWSTR DriverVer = NULL;
    LPWSTR ProviderName = NULL;
    LPWSTR pComma; /* Points into DriverVer */
    LPWSTR pVersion = NULL; /* Points into DriverVer */
    SYSTEMTIME SystemTime;
    BOOL Result;
    BOOL ret = FALSE; /* Final result */

    /* Get class Guid */
    if (!SetupGetLineTextW(
        NULL, /* Context */
        hInf,
        Version, ClassGUID,
        guidW, sizeof(guidW),
        NULL /* Required size */))
    {
        goto cleanup;
    }
    guidW[37] = '\0'; /* Replace the } by a NULL character */
    if (UuidFromStringW(&guidW[1], ClassGuid) != RPC_S_OK)
    {
        SetLastError(ERROR_GEN_FAILURE);
        goto cleanup;
    }

    /* Get provider name */
    Result = SetupGetLineTextW(
        NULL, /* Context */
        hInf, Version, INF_PROVIDER,
        NULL, 0,
        &RequiredSize);
    if (Result)
    {
        /* We know the needed buffer size */
        ProviderName = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
        if (!ProviderName)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }
        Result = SetupGetLineTextW(
            NULL, /* Context */
            hInf, Version, INF_PROVIDER,
            ProviderName, RequiredSize,
            &RequiredSize);
        if (!Result)
            goto cleanup;
    }
    *pProviderName = ProviderName;

    /* Read the "DriverVer" value */
    Result = SetupGetLineTextW(
        NULL, /* Context */
        hInf, Version, INF_DRIVER_VER,
        NULL, 0,
        &RequiredSize);
    if (Result)
    {
        /* We know know the needed buffer size */
        DriverVer = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
        if (!DriverVer)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }
        Result = SetupGetLineTextW(
            NULL, /* Context */
            hInf, Version, INF_DRIVER_VER,
            DriverVer, RequiredSize,
            &RequiredSize);
    }
    else
    {
        /* windows sets default date of 00/00/0000 when this directive is missing*/
        memset(DriverDate, 0, sizeof(FILETIME));
        *DriverVersion = 0;
        return TRUE;
    }

    /* Get driver date and driver version, by analyzing the "DriverVer" value */
    pComma = strchrW(DriverVer, ',');
    if (pComma != NULL)
    {
        *pComma = UNICODE_NULL;
        pVersion = pComma + 1;
    }
    /* Get driver date version. Invalid date = 00/00/00 */
    memset(DriverDate, 0, sizeof(FILETIME));
    if (strlenW(DriverVer) == 10
        && (DriverVer[2] == '-' || DriverVer[2] == '/')
        && (DriverVer[5] == '-' || DriverVer[5] == '/'))
    {
        memset(&SystemTime, 0, sizeof(SYSTEMTIME));
        DriverVer[2] = DriverVer[5] = UNICODE_NULL;
        SystemTime.wMonth = ((DriverVer[0] - '0') * 10) + DriverVer[1] - '0';
        SystemTime.wDay  = ((DriverVer[3] - '0') * 10) + DriverVer[4] - '0';
        SystemTime.wYear = ((DriverVer[6] - '0') * 1000) + ((DriverVer[7] - '0') * 100) + ((DriverVer[8] - '0') * 10) + DriverVer[9] - '0';
        SystemTimeToFileTime(&SystemTime, DriverDate);
    }
    /* Get driver version. Invalid version = 0.0.0.0 */
    *DriverVersion = 0;
    if (pVersion)
    {
        WORD Major, Minor = 0, Revision = 0, Build = 0;
        LPWSTR pMinor = NULL, pRevision = NULL, pBuild = NULL;
        LARGE_INTEGER fullVersion;

        pMinor = strchrW(pVersion, '.');
        if (pMinor)
        {
            *pMinor = 0;
            pRevision = strchrW(++pMinor, '.');
            Minor = atoiW(pMinor);
        }
        if (pRevision)
        {
            *pRevision = 0;
            pBuild = strchrW(++pRevision, '.');
            Revision = atoiW(pRevision);
        }
        if (pBuild)
        {
            *pBuild = 0;
            pBuild++;
            Build = atoiW(pBuild);
        }
        Major = atoiW(pVersion);
        fullVersion.u.HighPart = Major << 16 | Minor;
        fullVersion.u.LowPart = Revision << 16 | Build;
        memcpy(DriverVersion, &fullVersion, sizeof(LARGE_INTEGER));
    }

    ret = TRUE;

cleanup:
    if (!ret)
    {
        HeapFree(GetProcessHeap(), 0, ProviderName);
        *pProviderName = NULL;
    }
    HeapFree(GetProcessHeap(), 0, DriverVer);

    return ret;
}

static BOOL
GetHardwareAndCompatibleIDsLists(
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData,
    OUT LPWSTR *pHardwareIDs OPTIONAL,
    OUT LPDWORD pHardwareIDsRequiredSize OPTIONAL,
    OUT LPWSTR *pCompatibleIDs OPTIONAL,
    OUT LPDWORD pCompatibleIDsRequiredSize OPTIONAL)
{
    LPWSTR HardwareIDs = NULL;
    LPWSTR CompatibleIDs = NULL;
    DWORD RequiredSize;
    BOOL Result;

    /* Get hardware IDs list */
    Result = FALSE;
    RequiredSize = 512; /* Initial buffer size */
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        MyFree(HardwareIDs);
        HardwareIDs = MyMalloc(RequiredSize);
        if (!HardwareIDs)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto done;
        }
        Result = SetupDiGetDeviceRegistryPropertyW(
            DeviceInfoSet,
            DeviceInfoData,
            SPDRP_HARDWAREID,
            NULL,
            (PBYTE)HardwareIDs,
            RequiredSize,
            &RequiredSize);
    }
    if (!Result)
    {
        if (GetLastError() == ERROR_INVALID_DATA)
        {
            /* No hardware ID for this device */
            MyFree(HardwareIDs);
            HardwareIDs = NULL;
            RequiredSize = 0;
        }
        else
            goto done;
    }
    if (pHardwareIDs)
        *pHardwareIDs = HardwareIDs;
    if (pHardwareIDsRequiredSize)
        *pHardwareIDsRequiredSize = RequiredSize;

    /* Get compatible IDs list */
    Result = FALSE;
    RequiredSize = 512; /* Initial buffer size */
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        MyFree(CompatibleIDs);
        CompatibleIDs = MyMalloc(RequiredSize);
        if (!CompatibleIDs)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto done;
        }
        Result = SetupDiGetDeviceRegistryPropertyW(
            DeviceInfoSet,
            DeviceInfoData,
            SPDRP_COMPATIBLEIDS,
            NULL,
            (PBYTE)CompatibleIDs,
            RequiredSize,
            &RequiredSize);
    }
    if (!Result)
    {
        if (GetLastError() == ERROR_INVALID_DATA)
        {
            /* No compatible ID for this device */
            MyFree(CompatibleIDs);
            CompatibleIDs = NULL;
            RequiredSize = 0;
        }
        else
            goto done;
    }
    if (pCompatibleIDs)
        *pCompatibleIDs = CompatibleIDs;
    if (pCompatibleIDsRequiredSize)
        *pCompatibleIDsRequiredSize = RequiredSize;

    Result = TRUE;

done:
    if (!Result)
    {
        MyFree(HardwareIDs);
        MyFree(CompatibleIDs);
    }
    return Result;
}

static LPCWSTR
GetNativeInfArchitecture(VOID)
{
    SYSTEM_INFO SystemInfo;

    GetNativeSystemInfo(&SystemInfo);
    switch (SystemInfo.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_AMD64:
            return L"amd64";
        case PROCESSOR_ARCHITECTURE_ARM:
            return L"arm";
        case PROCESSOR_ARCHITECTURE_ARM64:
            return L"arm64";
        case PROCESSOR_ARCHITECTURE_IA64:
            return L"ia64";
        case PROCESSOR_ARCHITECTURE_INTEL:
            return L"x86";
        case PROCESSOR_ARCHITECTURE_RISCV64:
            return L"riscv64";
        default:
            return L"";
    }
}

static BOOL
IsExcludeFromSelectKey(
    IN LPCWSTR Key,
    IN LPCWSTR Architecture)
{
    static const WCHAR Base[] = L"ExcludeFromSelect";
    static const WCHAR PlatformNT[] = L".NT";

    if (strncmpiW(Key, Base, ARRAYSIZE(Base) - 1) != 0)
        return FALSE;
    Key += ARRAYSIZE(Base) - 1;
    if (!*Key)
        return TRUE;
    if (strncmpiW(Key, PlatformNT, ARRAYSIZE(PlatformNT) - 1) != 0)
        return FALSE;
    Key += ARRAYSIZE(PlatformNT) - 1;
    return !*Key || (*Architecture && strcmpiW(Key, Architecture) == 0);
}

static LPWSTR
GetExcludeFromSelectList(
    IN HINF hInf)
{
    LPCWSTR Architecture = GetNativeInfArchitecture();
    INFCONTEXT Context;
    WCHAR Key[LINE_LEN + 1];
    WCHAR Id[LINE_LEN + 1];
    LPWSTR List = NULL, Grown;
    SIZE_T Used = 0, Capacity = 0;
    DWORD FieldCount, Field;
    BOOL Result;

    for (Result = SetupFindFirstLineW(hInf, L"ControlFlags", NULL, &Context);
         Result;
         Result = SetupFindNextLine(&Context, &Context))
    {
        if (!SetupGetStringFieldW(&Context, 0, Key, ARRAYSIZE(Key), NULL) ||
            !IsExcludeFromSelectKey(Key, Architecture))
        {
            continue;
        }

        FieldCount = SetupGetFieldCount(&Context);
        for (Field = 1; Field <= FieldCount; Field++)
        {
            SIZE_T Length;

            if (!SetupGetStringFieldW(&Context, Field, Id, ARRAYSIZE(Id), NULL) || !*Id)
                continue;
            Length = strlenW(Id) + 1;
            if (Used + Length + 1 > Capacity)
            {
                Capacity = max(Capacity * 2, Used + Length + 64);
                Grown = List ? HeapReAlloc(GetProcessHeap(), 0, List, Capacity * sizeof(WCHAR))
                             : HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(WCHAR));
                if (!Grown)
                {
                    HeapFree(GetProcessHeap(), 0, List);
                    return NULL;
                }
                List = Grown;
            }
            memcpy(List + Used, Id, Length * sizeof(WCHAR));
            Used += Length;
            List[Used] = UNICODE_NULL;
        }
    }

    return List;
}

static BOOL
IsDeviceExcludedFromSelect(
    IN LPCWSTR ExcludeList,
    IN PINFCONTEXT ContextDevice)
{
    WCHAR Id[LINE_LEN + 1];
    LPCWSTR Entry;
    DWORD FieldCount, Field;

    if (!ExcludeList)
        return FALSE;
    for (Entry = ExcludeList; *Entry; Entry += strlenW(Entry) + 1)
    {
        if (strcmpW(Entry, L"*") == 0)
            return TRUE;
    }

    FieldCount = SetupGetFieldCount(ContextDevice);
    for (Field = 2; Field <= FieldCount; Field++)
    {
        if (!SetupGetStringFieldW(ContextDevice, Field, Id, ARRAYSIZE(Id), NULL))
            continue;
        for (Entry = ExcludeList; *Entry; Entry += strlenW(Entry) + 1)
        {
            if (strcmpiW(Entry, Id) == 0)
                return TRUE;
        }
    }
    return FALSE;
}

/***********************************************************************
 *		SetupDiBuildDriverInfoList (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiBuildDriverInfoList(
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN DWORD DriverType)
{
    struct DeviceInfoSet *list;
    SP_DEVINSTALL_PARAMS_W InstallParams;
    PVOID Buffer = NULL;
    struct InfFileDetails *currentInfFileDetails = NULL;
    LPWSTR ProviderName = NULL;
    LPWSTR ManufacturerName = NULL;
    WCHAR ManufacturerSection[LINE_LEN + 1];
    LPWSTR HardwareIDs = NULL;
    LPWSTR CompatibleIDs = NULL;
    LPWSTR FullInfFileName = NULL;
    LPWSTR ExcludeFromSelect = NULL;
    FILETIME DriverDate;
    DWORDLONG DriverVersion = 0;
    DWORD RequiredSize;
    BOOL ret = FALSE;

    TRACE("%p %p %ld\n", DeviceInfoSet, DeviceInfoData, DriverType);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (list->HKLM != HKEY_LOCAL_MACHINE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DriverType != SPDIT_CLASSDRIVER && DriverType != SPDIT_COMPATDRIVER)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverType == SPDIT_COMPATDRIVER && !DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        PLIST_ENTRY pDriverListHead = &list->DriverListHead;
        BOOL Result;

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        Result = SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
        if (!Result)
            goto done;

        if (DeviceInfoData)
        {
            struct DeviceInfo *devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
            if (!(devInfo->CreationFlags & DICD_INHERIT_CLASSDRVS))
                pDriverListHead = &devInfo->DriverListHead;
        }

        if (DriverType == SPDIT_COMPATDRIVER)
        {
            /* Get hardware and compatible IDs lists */
            Result = GetHardwareAndCompatibleIDsLists(
                DeviceInfoSet,
                DeviceInfoData,
                &HardwareIDs,
                NULL,
                &CompatibleIDs,
                NULL);
            if (!Result)
                goto done;
            if (!HardwareIDs && !CompatibleIDs)
            {
                SetLastError(ERROR_FILE_NOT_FOUND);
                goto done;
            }
        }

         if (InstallParams.FlagsEx & DI_FLAGSEX_INSTALLEDDRIVER)
        {
            HKEY hDriverKey;
            WCHAR InfFileName[MAX_PATH];
            WCHAR InfFileSection[MAX_PATH];
            ULONG RequiredSize;
            struct DeviceInfo *devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
            struct InfFileDetails *infFileDetails = NULL;
            FILETIME DriverDate;
            WCHAR Description[LINE_LEN], Provider[LINE_LEN], Manufacturer[LINE_LEN];
            WCHAR MatchingDeviceId[MAX_DEVICE_ID_LEN], VersionText[64];
            DWORDLONG DriverVersion = 0;
            PLIST_ENTRY PreviousTail;
            LPWSTR InstalledIds, VersionPart;
            LONG rc;
            DWORD len;

            /* Prepend inf directory name to file name */
            len = sizeof(InfFileName) / sizeof(InfFileName[0]);
            RequiredSize = GetSystemWindowsDirectoryW(InfFileName, len);
            if (RequiredSize == 0 || RequiredSize >= len)
                goto done;
            if (*InfFileName && InfFileName[strlenW(InfFileName) - 1] != '\\')
                strcatW(InfFileName, BackSlash);
            strcatW(InfFileName, InfDirectory);

            /* Read some information from registry, before creating the driver structure */
            hDriverKey = SETUPDI_OpenDrvKey(((struct DeviceInfoSet *)DeviceInfoSet)->HKLM, devInfo, KEY_QUERY_VALUE);
            if (hDriverKey == INVALID_HANDLE_VALUE)
            {
                ret = TRUE;
                goto done;
            }
            RequiredSize = (len - strlenW(InfFileName)) * sizeof(WCHAR);
            rc = RegGetValueW(
                hDriverKey,
                NULL,
                REGSTR_VAL_INFPATH,
                RRF_RT_REG_SZ,
                NULL,
                &InfFileName[strlenW(InfFileName)],
                &RequiredSize);
            if (rc != ERROR_SUCCESS)
            {
                CloseHandle(hDriverKey);
                ret = TRUE;
                goto done;
            }
            RequiredSize = sizeof(InfFileSection);
            rc = RegGetValueW(
                hDriverKey,
                NULL,
                REGSTR_VAL_INFSECTION,
                RRF_RT_REG_SZ,
                NULL,
                InfFileSection,
                &RequiredSize);
            if (rc != ERROR_SUCCESS)
            {
                SetLastError(rc);
                CloseHandle(hDriverKey);
                goto done;
            }
            TRACE("Current driver in %s/%s\n", debugstr_w(InfFileName), debugstr_w(InfFileSection));
            infFileDetails = CreateInfFileDetails(InfFileName);
            if (!infFileDetails)
            {
                CloseHandle(hDriverKey);
                goto done;
            }
            Description[0] = Provider[0] = Manufacturer[0] = MatchingDeviceId[0] = VersionText[0] = UNICODE_NULL;
            RequiredSize = sizeof(Description);
            RegGetValueW(hDriverKey, NULL, REGSTR_VAL_DRVDESC, RRF_RT_REG_SZ, NULL, Description, &RequiredSize);
            RequiredSize = sizeof(Provider);
            RegGetValueW(hDriverKey, NULL, REGSTR_VAL_PROVIDER_NAME, RRF_RT_REG_SZ, NULL, Provider, &RequiredSize);
            RequiredSize = sizeof(MatchingDeviceId);
            RegGetValueW(hDriverKey, NULL, REGSTR_VAL_MATCHINGDEVID, RRF_RT_REG_SZ, NULL, MatchingDeviceId, &RequiredSize);
            RequiredSize = sizeof(VersionText);
            RegGetValueW(hDriverKey, NULL, L"DriverVersion", RRF_RT_REG_SZ, NULL, VersionText, &RequiredSize);
            RequiredSize = sizeof(DriverDate);
            if (RegGetValueW(hDriverKey, NULL, L"DriverDateData", RRF_RT_REG_BINARY, NULL, &DriverDate, &RequiredSize) != ERROR_SUCCESS ||
                RequiredSize != sizeof(DriverDate))
            {
                DriverDate.dwLowDateTime = DriverDate.dwHighDateTime = 0;
            }
            CloseHandle(hDriverKey);

            SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet, DeviceInfoData, SPDRP_MFG, NULL,
                                              (PBYTE)Manufacturer, sizeof(Manufacturer), NULL);

            for (VersionPart = VersionText, len = 0; len < 4; len++)
            {
                DriverVersion = (DriverVersion << 16) | (strtoulW(VersionPart, &VersionPart, 10) & 0xffff);
                if (*VersionPart == L'.')
                    VersionPart++;
            }

            len = strlenW(MatchingDeviceId) + 2;
            InstalledIds = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, len * sizeof(WCHAR));
            if (!InstalledIds)
            {
                DereferenceInfFile(infFileDetails);
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                goto done;
            }
            strcpyW(InstalledIds, MatchingDeviceId);

            PreviousTail = pDriverListHead->Blink;
            ret = AddKnownDriverToList(
                pDriverListHead,
                SPDIT_COMPATDRIVER,
                &devInfo->ClassGuid,
                infFileDetails,
                InfFileName,
                InfFileSection, /* Yes, we don't care of section extension */
                Description,
                Provider,
                Manufacturer,
                MatchingDeviceId,
                DriverDate,
                DriverVersion,
                0,
                InstalledIds);
            if (!ret)
            {
                HeapFree(GetProcessHeap(), 0, InstalledIds);
                DereferenceInfFile(infFileDetails);
            }
            else if (pDriverListHead->Blink != PreviousTail)
            {
                CONTAINING_RECORD(pDriverListHead->Blink, struct DriverInfoElement, ListEntry)->Params.Flags |= DNF_INSTALLEDDRIVER;
            }
            Result = FALSE;
        }
        else if (InstallParams.Flags & DI_ENUMSINGLEINF)
        {
            /* InstallParams.DriverPath contains the name of a .inf file */
            RequiredSize = strlenW(InstallParams.DriverPath) + 2;
            Buffer = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
            if (!Buffer)
            {
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                goto done;
            }
            strcpyW(Buffer, InstallParams.DriverPath);
            ((LPWSTR)Buffer)[RequiredSize - 1] = 0;
            Result = TRUE;
        }
        else
        {
            /* Enumerate .inf files */
            Result = FALSE;
            RequiredSize = 32768; /* Initial buffer size */
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            {
                HeapFree(GetProcessHeap(), 0, Buffer);
                Buffer = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
                if (!Buffer)
                {
                    Result = FALSE;
                    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                    break;
                }
                Result = SetupGetInfFileListW(
                    *InstallParams.DriverPath ? InstallParams.DriverPath : NULL,
                    INF_STYLE_WIN4,
                    Buffer, RequiredSize,
                    &RequiredSize);
            }
            if (!Result && GetLastError() == ERROR_FILE_NOT_FOUND)
            {
                /* No .inf file in specified directory. So, we should
                 * success as we created an empty driver info list.
                 */
                ret = TRUE;
                goto done;
            }
        }
        if (Result)
        {
            LPCWSTR filename;
            LPWSTR pFullFilename;

            if (InstallParams.Flags & DI_ENUMSINGLEINF)
            {
                /* Only a filename */
                FullInfFileName = HeapAlloc(GetProcessHeap(), 0, MAX_PATH * sizeof(WCHAR));
                if (!FullInfFileName)
                    goto done;
                pFullFilename = &FullInfFileName[0];
            }
            else if (*InstallParams.DriverPath)
            {
                /* Directory name specified */
                DWORD len;
                len = GetFullPathNameW(InstallParams.DriverPath, 0, NULL, NULL);
                if (len == 0)
                    goto done;
                FullInfFileName = HeapAlloc(GetProcessHeap(), 0, (len + 1 + MAX_PATH) * sizeof(WCHAR));
                if (!FullInfFileName)
                    goto done;
                len = GetFullPathNameW(InstallParams.DriverPath, len, FullInfFileName, NULL);
                if (len == 0)
                    goto done;
                if (*FullInfFileName && FullInfFileName[strlenW(FullInfFileName) - 1] != '\\')
                    strcatW(FullInfFileName, BackSlash);
                pFullFilename = &FullInfFileName[strlenW(FullInfFileName)];
            }
            else
            {
                /* Nothing specified ; need to get the %SYSTEMROOT%\ directory */
                DWORD len;
                len = GetSystemWindowsDirectoryW(NULL, 0);
                if (len == 0)
                    goto done;
                FullInfFileName = HeapAlloc(GetProcessHeap(), 0, (len + 1 + strlenW(InfDirectory) + MAX_PATH) * sizeof(WCHAR));
                if (!FullInfFileName)
                    goto done;
                len = GetSystemWindowsDirectoryW(FullInfFileName, len);
                if (len == 0)
                    goto done;
                if (*FullInfFileName && FullInfFileName[strlenW(FullInfFileName) - 1] != '\\')
                    strcatW(FullInfFileName, BackSlash);
                strcatW(FullInfFileName, InfDirectory);
                pFullFilename = &FullInfFileName[strlenW(FullInfFileName)];
            }

            for (filename = (LPCWSTR)Buffer; *filename; filename += strlenW(filename) + 1)
            {
                INFCONTEXT ContextManufacturer, ContextDevice;
                GUID ClassGuid;

                strcpyW(pFullFilename, filename);
                TRACE("Opening file %s\n", debugstr_w(FullInfFileName));

                currentInfFileDetails = CreateInfFileDetails(FullInfFileName);
                if (!currentInfFileDetails)
                    continue;

                if (!GetVersionInformationFromInfFile(
                    currentInfFileDetails->hInf,
                    &ClassGuid,
                    &ProviderName,
                    &DriverDate,
                    &DriverVersion))
                {
                    DereferenceInfFile(currentInfFileDetails);
                    currentInfFileDetails = NULL;
                    continue;
                }

                /* An extension INF never provides a device's base driver (Using an Extension INF File) */
                if (IsEqualIID(&ClassGuid, &GUID_DEVCLASS_EXTENSION) ||
                    /* Check if the ClassGuid in this .inf file is corresponding with our needs */
                    (DriverType == SPDIT_CLASSDRIVER &&
                     !IsEqualIID(&list->ClassGuid, &GUID_NULL) && !IsEqualIID(&list->ClassGuid, &ClassGuid)))
                {
                    goto next;
                }

                ExcludeFromSelect = GetExcludeFromSelectList(currentInfFileDetails->hInf);

                /* Get the manufacturers list */
                Result = SetupFindFirstLineW(currentInfFileDetails->hInf, INF_MANUFACTURER, NULL, &ContextManufacturer);
                while (Result)
                {
                    Result = SetupGetStringFieldW(
                        &ContextManufacturer,
                        0, /* Field index */
                        NULL, 0,
                        &RequiredSize);
                    if (Result)
                    {
                        /* We got the needed size for the buffer */
                        ManufacturerName = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
                        if (!ManufacturerName)
                        {
                            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                            goto done;
                        }
                        Result = SetupGetStringFieldW(
                            &ContextManufacturer,
                            0, /* Field index */
                            ManufacturerName, RequiredSize,
                            &RequiredSize);
                    }
                    /* Get manufacturer section name */
                    Result = SetupGetStringFieldW(
                        &ContextManufacturer,
                        1, /* Field index */
                        ManufacturerSection, LINE_LEN,
                        &RequiredSize);
                    if (Result)
                        Result = IsManufacturerCompatible(&ContextManufacturer);
                    if (Result)
                    {
                        ManufacturerSection[RequiredSize] = 0; /* Final NULL char */
                        /* Add (possible) extension to manufacturer section name */
                        Result = SetupDiGetActualSectionToInstallW(
                            currentInfFileDetails->hInf, ManufacturerSection, ManufacturerSection, LINE_LEN, NULL, NULL);
                        if (Result)
                        {
                            TRACE("Enumerating devices in manufacturer %s\n", debugstr_w(ManufacturerSection));
                            Result = SetupFindFirstLineW(currentInfFileDetails->hInf, ManufacturerSection, NULL, &ContextDevice);
                        }
                    }
                    while (Result)
                    {
                        BOOL Excluded = IsDeviceExcludedFromSelect(ExcludeFromSelect, &ContextDevice);
                        PLIST_ENTRY PreviousDriver = pDriverListHead->Blink;

                        if (DriverType == SPDIT_CLASSDRIVER)
                        {
                            if ((!Excluded || (InstallParams.FlagsEx & DI_FLAGSEX_ALLOWEXCLUDEDDRVS)) &&
                                !AddDriverToList(
                                pDriverListHead,
                                DriverType,
                                &ClassGuid,
                                ContextDevice,
                                currentInfFileDetails,
                                FullInfFileName,
                                ProviderName,
                                ManufacturerName,
                                NULL,
                                DriverDate, DriverVersion,
                                0))
                            {
                                break;
                            }
                        }
                        else /* DriverType = SPDIT_COMPATDRIVER */
                        {
                            /* 1. Get all fields */
                            DWORD FieldCount = SetupGetFieldCount(&ContextDevice);
                            DWORD DriverRank;
                            DWORD BestRank = 0;
                            DWORD i;
                            LPCWSTR currentId;
                            LPCWSTR BestId = NULL;

                            for (i = 2; i <= FieldCount; i++)
                            {
                                LPWSTR DeviceId = NULL;
                                Result = FALSE;
                                RequiredSize = 128; /* Initial buffer size */
                                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                                while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
                                {
                                    HeapFree(GetProcessHeap(), 0, DeviceId);
                                    DeviceId = HeapAlloc(GetProcessHeap(), 0, RequiredSize * sizeof(WCHAR));
                                    if (!DeviceId)
                                    {
                                        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                                        goto done;
                                    }
                                    Result = SetupGetStringFieldW(
                                        &ContextDevice,
                                        i,
                                        DeviceId, RequiredSize,
                                        &RequiredSize);
                                }
                                if (!Result)
                                {
                                    HeapFree(GetProcessHeap(), 0, DeviceId);
                                    goto done;
                                }
                                if (HardwareIDs)
                                {
                                    for (DriverRank = 0, currentId = (LPCWSTR)HardwareIDs; *currentId; currentId += strlenW(currentId) + 1, DriverRank++)
                                    {
                                        if (strcmpiW(DeviceId, currentId) == 0)
                                        {
                                            DriverRank += (i == 2 ? 0 : 0x1000 + i - 3);
                                            if (!BestId || DriverRank < BestRank)
                                            {
                                                BestId = currentId;
                                                BestRank = DriverRank;
                                            }
                                            break;
                                        }
                                    }
                                }
                                if (CompatibleIDs)
                                {
                                    for (DriverRank = 0, currentId = (LPCWSTR)CompatibleIDs; *currentId; currentId += strlenW(currentId) + 1, DriverRank++)
                                    {
                                        if (strcmpiW(DeviceId, currentId) == 0)
                                        {
                                            DriverRank += (i == 2 ? 0x2000 : 0x3000 + i - 3);
                                            if (!BestId || DriverRank < BestRank)
                                            {
                                                BestId = currentId;
                                                BestRank = DriverRank;
                                            }
                                            break;
                                        }
                                    }
                                }
                                HeapFree(GetProcessHeap(), 0, DeviceId);
                            }
                            if (BestId)
                            {
                                AddDriverToList(
                                    pDriverListHead,
                                    DriverType,
                                    &ClassGuid,
                                    ContextDevice,
                                    currentInfFileDetails,
                                    FullInfFileName,
                                    ProviderName,
                                    ManufacturerName,
                                    BestId,
                                    DriverDate, DriverVersion,
                                    BestRank);
                            }
                        }
                        if (Excluded && pDriverListHead->Blink != PreviousDriver)
                            CONTAINING_RECORD(pDriverListHead->Blink, struct DriverInfoElement, ListEntry)->Params.Flags |= DNF_EXCLUDEFROMLIST;
                        Result = SetupFindNextLine(&ContextDevice, &ContextDevice);
                    }

                    HeapFree(GetProcessHeap(), 0, ManufacturerName);
                    ManufacturerName = NULL;
                    Result = SetupFindNextLine(&ContextManufacturer, &ContextManufacturer);
                }

                ret = TRUE;
next:
                HeapFree(GetProcessHeap(), 0, ProviderName);
                HeapFree(GetProcessHeap(), 0, ExcludeFromSelect);
                ProviderName = ExcludeFromSelect = NULL;

                DereferenceInfFile(currentInfFileDetails);
                currentInfFileDetails = NULL;
            }
            ret = TRUE;
        }
    }

done:
    if (ret)
    {
        if (DeviceInfoData)
        {
            InstallParams.Flags |= DI_DIDCOMPAT;
            InstallParams.FlagsEx |= DI_FLAGSEX_DIDCOMPATINFO;
        }
        else
        {
            InstallParams.Flags |= DI_DIDCLASS;
            InstallParams.FlagsEx |= DI_FLAGSEX_DIDINFOLIST;
        }
        ret = SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
    }

    HeapFree(GetProcessHeap(), 0, ProviderName);
    HeapFree(GetProcessHeap(), 0, ManufacturerName);
    MyFree(HardwareIDs);
    MyFree(CompatibleIDs);
    HeapFree(GetProcessHeap(), 0, FullInfFileName);
    HeapFree(GetProcessHeap(), 0, ExcludeFromSelect);
    if (currentInfFileDetails)
        DereferenceInfFile(currentInfFileDetails);
    HeapFree(GetProcessHeap(), 0, Buffer);

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiDestroyDriverInfoList (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiDestroyDriverInfoList(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN DWORD DriverType)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%p %p 0x%lx\n", DeviceInfoSet, DeviceInfoData, DriverType);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DriverType != SPDIT_CLASSDRIVER && DriverType != SPDIT_COMPATDRIVER)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverType == SPDIT_COMPATDRIVER && !DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        PLIST_ENTRY ListEntry;
        struct DriverInfoElement *driverInfo;
        SP_DEVINSTALL_PARAMS_W InstallParams;

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        if (!SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams))
            goto done;

        if (!DeviceInfoData)
            /* Fall back to destroying class driver list */
            DriverType = SPDIT_CLASSDRIVER;

        if (DriverType == SPDIT_CLASSDRIVER)
        {
            while (!IsListEmpty(&list->DriverListHead))
            {
                 ListEntry = RemoveHeadList(&list->DriverListHead);
                 driverInfo = CONTAINING_RECORD(ListEntry, struct DriverInfoElement, ListEntry);
                 DestroyDriverInfoElement(driverInfo);
            }
            InstallParams.ClassInstallReserved = 0;
            InstallParams.Flags &= ~(DI_DIDCLASS | DI_MULTMFGS);
            InstallParams.FlagsEx &= ~DI_FLAGSEX_DIDINFOLIST;
            ret = SetupDiSetDeviceInstallParamsW(DeviceInfoSet, NULL, &InstallParams);
        }
        else
        {
            SP_DEVINSTALL_PARAMS_W InstallParamsSet;
            struct DeviceInfo *deviceInfo;

            InstallParamsSet.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
            if (!SetupDiGetDeviceInstallParamsW(DeviceInfoSet, NULL, &InstallParamsSet))
                goto done;
            deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
            while (!IsListEmpty(&deviceInfo->DriverListHead))
            {
                 ListEntry = RemoveHeadList(&deviceInfo->DriverListHead);
                 driverInfo = CONTAINING_RECORD(ListEntry, struct DriverInfoElement, ListEntry);
                 if ((PVOID)InstallParamsSet.ClassInstallReserved == driverInfo)
                 {
                     InstallParamsSet.ClassInstallReserved = 0;
                     SetupDiSetDeviceInstallParamsW(DeviceInfoSet, NULL, &InstallParamsSet);
                 }
                 DestroyDriverInfoElement(driverInfo);
            }
            InstallParams.ClassInstallReserved = 0;
            InstallParams.Flags &= ~DI_DIDCOMPAT;
            InstallParams.FlagsEx &= ~DI_FLAGSEX_DIDCOMPATINFO;
            ret = SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
        }
    }

done:
    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiEnumDriverInfoA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiEnumDriverInfoA(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN DWORD DriverType,
    IN DWORD MemberIndex,
    OUT PSP_DRVINFO_DATA_A DriverInfoData)
{
    SP_DRVINFO_DATA_V2_W driverInfoData2W;
    BOOL ret = FALSE;

    TRACE("%p %p 0x%lx %ld %p\n", DeviceInfoSet, DeviceInfoData,
        DriverType, MemberIndex, DriverInfoData);

    if (DriverInfoData == NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_A) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_A))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        driverInfoData2W.cbSize = sizeof(SP_DRVINFO_DATA_V2_W);
        ret = SetupDiEnumDriverInfoW(DeviceInfoSet, DeviceInfoData,
            DriverType, MemberIndex, &driverInfoData2W);

        if (ret)
        {
            /* Do W->A conversion */
            DriverInfoData->DriverType = driverInfoData2W.DriverType;
            DriverInfoData->Reserved = driverInfoData2W.Reserved;
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.Description, -1,
                DriverInfoData->Description, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->Description[0] = '\0';
                ret = FALSE;
            }
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.MfgName, -1,
                DriverInfoData->MfgName, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->MfgName[0] = '\0';
                ret = FALSE;
            }
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.ProviderName, -1,
                DriverInfoData->ProviderName, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->ProviderName[0] = '\0';
                ret = FALSE;
            }
            if (DriverInfoData->cbSize == sizeof(SP_DRVINFO_DATA_V2_A))
            {
                /* Copy more fields */
                DriverInfoData->DriverDate = driverInfoData2W.DriverDate;
                DriverInfoData->DriverVersion = driverInfoData2W.DriverVersion;
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}


/***********************************************************************
 *		SetupDiEnumDriverInfoW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiEnumDriverInfoW(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN DWORD DriverType,
    IN DWORD MemberIndex,
    OUT PSP_DRVINFO_DATA_W DriverInfoData)
{
    PLIST_ENTRY ListHead;
    BOOL ret = FALSE;

    TRACE("%p %p 0x%lx %ld %p\n", DeviceInfoSet, DeviceInfoData,
        DriverType, MemberIndex, DriverInfoData);

    if (!DeviceInfoSet || !DriverInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DriverType != SPDIT_CLASSDRIVER && DriverType != SPDIT_COMPATDRIVER)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverType == SPDIT_COMPATDRIVER && !DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_W) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        struct DeviceInfo *devInfo = NULL;
        PLIST_ENTRY ItemList;
        if (DeviceInfoData)
            devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
        if (!devInfo || (devInfo->CreationFlags & DICD_INHERIT_CLASSDRVS))
        {
            ListHead = &((struct DeviceInfoSet *)DeviceInfoSet)->DriverListHead;
        }
        else
        {
            ListHead = &devInfo->DriverListHead;
        }

        ItemList = ListHead->Flink;
        while (ItemList != ListHead && MemberIndex-- > 0)
            ItemList = ItemList->Flink;
        if (ItemList == ListHead)
            SetLastError(ERROR_NO_MORE_ITEMS);
        else
        {
            struct DriverInfoElement *DrvInfo = CONTAINING_RECORD(ItemList, struct DriverInfoElement, ListEntry);

            memcpy(
                &DriverInfoData->DriverType,
                &DrvInfo->Info.DriverType,
                DriverInfoData->cbSize - FIELD_OFFSET(SP_DRVINFO_DATA_W, DriverType));
            ret = TRUE;
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetSelectedDriverA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetSelectedDriverA(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    OUT PSP_DRVINFO_DATA_A DriverInfoData)
{
    SP_DRVINFO_DATA_V2_W driverInfoData2W;
    BOOL ret = FALSE;

    if (DriverInfoData == NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_A) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_A))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        driverInfoData2W.cbSize = sizeof(SP_DRVINFO_DATA_V2_W);

        ret = SetupDiGetSelectedDriverW(DeviceInfoSet,
                                        DeviceInfoData,
                                        &driverInfoData2W);

        if (ret)
        {
            /* Do W->A conversion */
            DriverInfoData->DriverType = driverInfoData2W.DriverType;
            DriverInfoData->Reserved = driverInfoData2W.Reserved;
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.Description, -1,
                DriverInfoData->Description, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->Description[0] = '\0';
                ret = FALSE;
            }
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.MfgName, -1,
                DriverInfoData->MfgName, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->MfgName[0] = '\0';
                ret = FALSE;
            }
            if (WideCharToMultiByte(CP_ACP, 0, driverInfoData2W.ProviderName, -1,
                DriverInfoData->ProviderName, LINE_LEN, NULL, NULL) == 0)
            {
                DriverInfoData->ProviderName[0] = '\0';
                ret = FALSE;
            }
            if (DriverInfoData->cbSize == sizeof(SP_DRVINFO_DATA_V2_A))
            {
                /* Copy more fields */
                DriverInfoData->DriverDate = driverInfoData2W.DriverDate;
                DriverInfoData->DriverVersion = driverInfoData2W.DriverVersion;
            }
        }
    }

    return ret;
}

/***********************************************************************
 *		SetupDiGetSelectedDriverW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetSelectedDriverW(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    OUT PSP_DRVINFO_DATA_W DriverInfoData)
{
    BOOL ret = FALSE;

    TRACE("%p %p %p\n", DeviceInfoSet, DeviceInfoData, DriverInfoData);

    if (!DeviceInfoSet || !DriverInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_W) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        SP_DEVINSTALL_PARAMS InstallParams;

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        if (SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams))
        {
            struct DriverInfoElement *driverInfo;
            driverInfo = (struct DriverInfoElement *)InstallParams.ClassInstallReserved;
            if (driverInfo == NULL)
                SetLastError(ERROR_NO_DRIVER_SELECTED);
            else
            {
                memcpy(
                    &DriverInfoData->DriverType,
                    &driverInfo->Info.DriverType,
                    DriverInfoData->cbSize - FIELD_OFFSET(SP_DRVINFO_DATA_W, DriverType));
                ret = TRUE;
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiSetSelectedDriverA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSetSelectedDriverA(
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN OUT PSP_DRVINFO_DATA_A DriverInfoData OPTIONAL)
{
    SP_DRVINFO_DATA_V1_W DriverInfoDataW;
    PSP_DRVINFO_DATA_W pDriverInfoDataW = NULL;
    BOOL ret = FALSE;

    if (DriverInfoData != NULL)
    {
        if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_A) &&
            DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_A))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }

        DriverInfoDataW.cbSize = sizeof(SP_DRVINFO_DATA_V1_W);
        DriverInfoDataW.Reserved = DriverInfoData->Reserved;

        if (DriverInfoDataW.Reserved == 0)
        {
            DriverInfoDataW.DriverType = DriverInfoData->DriverType;

            /* convert the strings to unicode */
            if (!MultiByteToWideChar(CP_ACP,
                                     0,
                                     DriverInfoData->Description,
                                     LINE_LEN,
                                     DriverInfoDataW.Description,
                                     LINE_LEN) ||
                !MultiByteToWideChar(CP_ACP,
                                     0,
                                     DriverInfoData->ProviderName,
                                     LINE_LEN,
                                     DriverInfoDataW.ProviderName,
                                     LINE_LEN))
            {
                return FALSE;
            }
        }

        pDriverInfoDataW = (PSP_DRVINFO_DATA_W)&DriverInfoDataW;
    }

    ret = SetupDiSetSelectedDriverW(DeviceInfoSet,
                                    DeviceInfoData,
                                    pDriverInfoDataW);

    if (ret && pDriverInfoDataW != NULL)
    {
        DriverInfoData->Reserved = DriverInfoDataW.Reserved;
    }

    return ret;
}

/***********************************************************************
 *		SetupDiSetSelectedDriverW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSetSelectedDriverW(
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN OUT PSP_DRVINFO_DATA_W DriverInfoData OPTIONAL)
{
    BOOL ret = FALSE;

    TRACE("%p %p %p\n", DeviceInfoSet, DeviceInfoData, DriverInfoData);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInfoData && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_W) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        struct DriverInfoElement **pDriverInfo;
        PLIST_ENTRY ListHead, ItemList;

        if (DeviceInfoData)
        {
            pDriverInfo = (struct DriverInfoElement **)&((struct DeviceInfo *)DeviceInfoData->Reserved)->InstallParams.ClassInstallReserved;
            ListHead = &((struct DeviceInfo *)DeviceInfoData->Reserved)->DriverListHead;
        }
        else
        {
            pDriverInfo = (struct DriverInfoElement **)&((struct DeviceInfoSet *)DeviceInfoSet)->InstallParams.ClassInstallReserved;
            ListHead = &((struct DeviceInfoSet *)DeviceInfoSet)->DriverListHead;
        }

        if (!DriverInfoData)
        {
            *pDriverInfo = NULL;
            ret = TRUE;
        }
        else
        {
            /* Search selected driver in list */
            ItemList = ListHead->Flink;
            while (ItemList != ListHead)
            {
                if (DriverInfoData->Reserved != 0)
                {
                    if (DriverInfoData->Reserved == (ULONG_PTR)ItemList)
                        break;
                }
                else
                {
                    /* The caller wants to compare only DriverType, Description and ProviderName fields */
                    struct DriverInfoElement *driverInfo = CONTAINING_RECORD(ItemList, struct DriverInfoElement, ListEntry);
                    if (driverInfo->Info.DriverType == DriverInfoData->DriverType
                        && strcmpW(driverInfo->Info.Description, DriverInfoData->Description) == 0
                        && strcmpW(driverInfo->Info.ProviderName, DriverInfoData->ProviderName) == 0)
                    {
                        break;
                    }
                }
                ItemList = ItemList->Flink;
            }
            if (ItemList == ListHead)
                SetLastError(ERROR_INVALID_PARAMETER);
            else
            {
                *pDriverInfo = CONTAINING_RECORD(ItemList, struct DriverInfoElement, ListEntry);
                DriverInfoData->Reserved = (ULONG_PTR)ItemList;
                ret = TRUE;
                TRACE("Choosing driver whose rank is 0x%lx\n",
                    (*pDriverInfo)->Params.Rank);
                if (DeviceInfoData)
                    memcpy(&DeviceInfoData->ClassGuid, &(*pDriverInfo)->ClassGuid, sizeof(GUID));
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDriverInfoDetailA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDriverInfoDetailA(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN PSP_DRVINFO_DATA_A DriverInfoData,
    IN OUT PSP_DRVINFO_DETAIL_DATA_A DriverInfoDetailData OPTIONAL,
    IN DWORD DriverInfoDetailDataSize,
    OUT PDWORD RequiredSize OPTIONAL)
{
    SP_DRVINFO_DATA_V2_W DriverInfoDataW;
    struct DriverInfoElement *driverInfoElement;
    LPCWSTR Id;
    LPSTR pId;
    DWORD IdsLength = 1, sizeNeeded;

    if (DriverInfoData == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if ((DriverInfoDetailData || DriverInfoDetailDataSize) &&
        DriverInfoDetailDataSize < sizeof(SP_DRVINFO_DETAIL_DATA_A))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (DriverInfoDetailData && DriverInfoDetailData->cbSize != sizeof(SP_DRVINFO_DETAIL_DATA_A))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_A) &&
        DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_A))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    DriverInfoDataW.cbSize = sizeof(SP_DRVINFO_DATA_V2_W);
    DriverInfoDataW.DriverType = DriverInfoData->DriverType;
    DriverInfoDataW.Reserved = DriverInfoData->Reserved;
    if (!SetupDiGetDriverInfoDetailW(DeviceInfoSet, DeviceInfoData, &DriverInfoDataW, NULL, 0, NULL))
        return FALSE;

    driverInfoElement = (struct DriverInfoElement *)DriverInfoData->Reserved;
    Id = driverInfoElement->InfIds;
    if (Id)
    {
        IdsLength += WideCharToMultiByte(CP_ACP, 0, Id, -1, NULL, 0, NULL, NULL);
        for (Id += strlenW(Id) + 1; *Id; Id += strlenW(Id) + 1)
            IdsLength += WideCharToMultiByte(CP_ACP, 0, Id, -1, NULL, 0, NULL, NULL);
    }

    sizeNeeded = FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_A, HardwareID[IdsLength]);
    if (RequiredSize)
        *RequiredSize = sizeNeeded;
    if (!DriverInfoDetailData)
        return TRUE;

    DriverInfoDetailData->InfDate = driverInfoElement->Details.InfDate;
    DriverInfoDetailData->CompatIDsOffset = 0;
    DriverInfoDetailData->CompatIDsLength = 0;
    DriverInfoDetailData->Reserved = driverInfoElement->Details.Reserved;
    WideCharToMultiByte(CP_ACP, 0, driverInfoElement->Details.SectionName, -1,
                        DriverInfoDetailData->SectionName, LINE_LEN, NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, driverInfoElement->Details.InfFileName, -1,
                        DriverInfoDetailData->InfFileName, MAX_PATH, NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, driverInfoElement->Details.DrvDescription, -1,
                        DriverInfoDetailData->DrvDescription, LINE_LEN, NULL, NULL);
    DriverInfoDetailData->HardwareID[0] = '\0';

    if (DriverInfoDetailDataSize < sizeNeeded)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    pId = DriverInfoDetailData->HardwareID;
    for (Id = driverInfoElement->InfIds; Id && *Id; Id += strlenW(Id) + 1)
    {
        if (Id != driverInfoElement->InfIds && !DriverInfoDetailData->CompatIDsOffset)
            DriverInfoDetailData->CompatIDsOffset = (DWORD)(pId - DriverInfoDetailData->HardwareID);
        pId += WideCharToMultiByte(CP_ACP, 0, Id, -1, pId,
                                   IdsLength - (DWORD)(pId - DriverInfoDetailData->HardwareID), NULL, NULL);
    }
    *pId++ = '\0';
    if (DriverInfoDetailData->CompatIDsOffset)
        DriverInfoDetailData->CompatIDsLength = (DWORD)(pId - DriverInfoDetailData->HardwareID) -
                                                DriverInfoDetailData->CompatIDsOffset;
    return TRUE;
}

/***********************************************************************
 *		SetupDiGetDriverInfoDetailW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDriverInfoDetailW(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN PSP_DRVINFO_DATA_W DriverInfoData,
    IN OUT PSP_DRVINFO_DETAIL_DATA_W DriverInfoDetailData OPTIONAL,
    IN DWORD DriverInfoDetailDataSize,
    OUT PDWORD RequiredSize OPTIONAL)
{
    BOOL ret = FALSE;

    TRACE("%p %p %p %p %lu %p\n", DeviceInfoSet, DeviceInfoData,
        DriverInfoData, DriverInfoDetailData,
        DriverInfoDetailDataSize, RequiredSize);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (!DriverInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if ((DriverInfoDetailData || DriverInfoDetailDataSize) &&
             DriverInfoDetailDataSize < sizeof(SP_DRVINFO_DETAIL_DATA_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInfoDetailData && DriverInfoDetailData->cbSize != sizeof(SP_DRVINFO_DETAIL_DATA_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInfoData->Reserved == 0)
        SetLastError(ERROR_NO_DRIVER_SELECTED);
    else
    {
        struct DriverInfoElement *driverInfoElement;
        LPCWSTR Id;
        DWORD IdsLength = 1, sizeNeeded;

        driverInfoElement = (struct DriverInfoElement *)DriverInfoData->Reserved;
        Id = driverInfoElement->InfIds;
        if (Id)
        {
            /* The hardware ID comes first and is empty for a model that names only compatible IDs */
            IdsLength += strlenW(Id) + 1;
            for (Id += strlenW(Id) + 1; *Id; Id += strlenW(Id) + 1)
                IdsLength += strlenW(Id) + 1;
        }

        sizeNeeded = FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_W, HardwareID[IdsLength]);
        if (RequiredSize)
            *RequiredSize = sizeNeeded;

        if (!DriverInfoDetailData)
        {
            ret = TRUE;
        }
        else
        {
            memcpy(DriverInfoDetailData, &driverInfoElement->Details,
                   FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_W, HardwareID));
            DriverInfoDetailData->CompatIDsOffset = 0;
            DriverInfoDetailData->CompatIDsLength = 0;
            DriverInfoDetailData->HardwareID[0] = UNICODE_NULL;

            if (sizeNeeded > DriverInfoDetailDataSize)
            {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
            }
            else
            {
                if (driverInfoElement->InfIds)
                {
                    memcpy(DriverInfoDetailData->HardwareID, driverInfoElement->InfIds, IdsLength * sizeof(WCHAR));
                    Id = driverInfoElement->InfIds + strlenW(driverInfoElement->InfIds) + 1;
                    if (*Id)
                    {
                        DriverInfoDetailData->CompatIDsOffset = (DWORD)(Id - driverInfoElement->InfIds);
                        DriverInfoDetailData->CompatIDsLength = IdsLength - DriverInfoDetailData->CompatIDsOffset;
                        ASSERT(DriverInfoDetailData->CompatIDsLength > 1);
                    }
                    ASSERT(DriverInfoDetailData->HardwareID[IdsLength - 1] == UNICODE_NULL);
                }
                ret = TRUE;
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDriverInstallParamsW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDriverInstallParamsW(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN PSP_DRVINFO_DATA_W DriverInfoData,
    OUT PSP_DRVINSTALL_PARAMS DriverInstallParams)
{
    BOOL ret = FALSE;

    TRACE("%p %p %p %p\n", DeviceInfoSet, DeviceInfoData, DriverInfoData, DriverInstallParams);

    if (!DeviceInfoSet || !DriverInfoData || !DriverInstallParams)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_W) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DriverInstallParams->cbSize != sizeof(SP_DRVINSTALL_PARAMS))
       SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        SP_DEVINSTALL_PARAMS InstallParams;

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        if (SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams))
        {
            struct DriverInfoElement *driverInfo;
            driverInfo = (struct DriverInfoElement *)DriverInfoData->Reserved;
            if (driverInfo == NULL)
                driverInfo = (struct DriverInfoElement *)InstallParams.ClassInstallReserved;
            if (driverInfo == NULL)
                SetLastError(ERROR_NO_DRIVER_SELECTED);
            else
            {
                memcpy(
                    DriverInstallParams,
                    &driverInfo->Params,
                    DriverInstallParams->cbSize);
                ret = TRUE;
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiSelectBestCompatDrv (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSelectBestCompatDrv(
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL)
{
    SP_DRVINFO_DATA_W drvInfoData;
    struct DriverInfoElement *BestDriver = NULL;
    struct DriverInfoElement *Driver;
    DWORD Index, BestIndex = 0;
    BOOL ret = FALSE;

    TRACE("%p %p\n", DeviceInfoSet, DeviceInfoData);

    drvInfoData.cbSize = sizeof(SP_DRVINFO_DATA_W);
    for (Index = 0;
         SetupDiEnumDriverInfoW(DeviceInfoSet, DeviceInfoData, SPDIT_COMPATDRIVER, Index, &drvInfoData);
         Index++)
    {
        Driver = (struct DriverInfoElement *)drvInfoData.Reserved;
        if (!BestDriver ||
            Driver->Params.Rank < BestDriver->Params.Rank ||
            (Driver->Params.Rank == BestDriver->Params.Rank &&
             Driver->DriverDate.QuadPart > BestDriver->DriverDate.QuadPart))
        {
            BestDriver = Driver;
            BestIndex = Index;
        }
    }

    if (BestDriver)
    {
        ret = SetupDiEnumDriverInfoW(
            DeviceInfoSet,
            DeviceInfoData,
            SPDIT_COMPATDRIVER,
            BestIndex,
            &drvInfoData);
    }

    if (ret)
    {
        ret = SetupDiSetSelectedDriverW(
            DeviceInfoSet,
            DeviceInfoData,
            &drvInfoData);
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

struct InstallFilesContext
{
    PSP_FILE_CALLBACK_W Handler;
    PVOID Context;
    BOOL Delayed;
};

static UINT CALLBACK
InstallFilesCallback(
    IN PVOID Context,
    IN UINT Notification,
    IN UINT_PTR Param1,
    IN UINT_PTR Param2)
{
    struct InstallFilesContext *Files = Context;

    if (Notification == SPFILENOTIFY_FILEOPDELAYED)
        Files->Delayed = TRUE;

    return Files->Handler(Files->Context, Notification, Param1, Param2);
}

/***********************************************************************
 *		SetupDiInstallDriverFiles (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiInstallDriverFiles(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData)
{
    BOOL ret = FALSE;

    TRACE("%p %p\n", DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DeviceInfoData && ((struct DeviceInfo *)DeviceInfoData->Reserved)->InstallParams.ClassInstallReserved == 0)
        SetLastError(ERROR_NO_DRIVER_SELECTED);
    else if (!DeviceInfoData && ((struct DeviceInfoSet *)DeviceInfoSet)->InstallParams.ClassInstallReserved == 0)
        SetLastError(ERROR_NO_DRIVER_SELECTED);
    else
    {
        SP_DEVINSTALL_PARAMS_W InstallParams;
        struct DriverInfoElement *SelectedDriver;
        WCHAR SectionName[MAX_PATH];
        DWORD SectionNameLength = 0;
        struct InstallFilesContext Files;
        PVOID Context = NULL;
        WCHAR SourceBuffer[MAX_PATH];
        PCWSTR SourceDirectory;

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        ret = SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
        if (!ret)
            goto done;

        SelectedDriver = (struct DriverInfoElement *)InstallParams.ClassInstallReserved;
        if (!SelectedDriver)
        {
            SetLastError(ERROR_NO_DRIVER_SELECTED);
            goto done;
        }

        if (!SETUPAPI_PublishSelectedDriver(SelectedDriver))
            TRACE("%s stays unpublished (error 0x%lx)\n", debugstr_w(SelectedDriver->Details.InfFileName), GetLastError());
        SourceDirectory = SETUPAPI_GetInfSourceDirectory(SelectedDriver->InfFileDetails, SourceBuffer);

        ret = SetupDiGetActualSectionToInstallW(
            SelectedDriver->InfFileDetails->hInf,
            SelectedDriver->Details.SectionName,
            SectionName, MAX_PATH - strlenW(DotCoInstallers), &SectionNameLength, NULL);
        if (!ret)
            goto done;

        Files.Delayed = FALSE;
        if (InstallParams.InstallMsgHandler)
        {
            Files.Handler = InstallParams.InstallMsgHandler;
            Files.Context = InstallParams.InstallMsgHandlerContext;
        }
        else
        {
            Context = SetupInitDefaultQueueCallback(InstallParams.hwndParent);
            if (!Context)
                goto cleanup;
            Files.Handler = SetupDefaultQueueCallbackW;
            Files.Context = Context;
        }
        ret = SETUPAPI_InstallFromInfSectionWithIncludes(InstallParams.hwndParent,
            SelectedDriver->InfFileDetails->hInf, SectionName,
            SPINST_FILES, NULL, SourceDirectory, SP_COPY_NEWER,
            InstallFilesCallback, &Files,
            DeviceInfoSet, DeviceInfoData);
        if (!ret)
            goto done;

        /* Install files from .CoInstallers section */
        lstrcatW(SectionName, DotCoInstallers);
        ret = SETUPAPI_InstallFromInfSectionWithIncludes(InstallParams.hwndParent,
            SelectedDriver->InfFileDetails->hInf, SectionName,
            SPINST_FILES, NULL, SourceDirectory, SP_COPY_NEWER,
            InstallFilesCallback, &Files,
            DeviceInfoSet, DeviceInfoData);
        if (!ret)
            goto done;

        /* Set the DI_NOFILECOPY flag to prevent another
         * installation during SetupDiInstallDevice */
        InstallParams.Flags |= DI_NOFILECOPY;
        if (Files.Delayed)
            InstallParams.Flags |= DI_NEEDREBOOT;
        ret = SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);

cleanup:
       if (Context)
           SetupTermDefaultQueueCallback(Context);
    }

done:
    TRACE("Returning %d\n", ret);
    return ret;
}

static VOID
DriverDatabaseSetDword(
    IN HKEY Key,
    IN PCWSTR Name,
    IN DWORD Value)
{
    RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
}

static VOID
DriverDatabaseSetString(
    IN HKEY Key,
    IN PCWSTR Name,
    IN PCWSTR Value)
{
    RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
}

static VOID
DriverDatabaseSetDefaultDword(
    IN HKEY Key,
    IN PCWSTR Name,
    IN DWORD Value)
{
    if (RegQueryValueExW(Key, Name, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
        DriverDatabaseSetDword(Key, Name, Value);
}

static VOID
DriverDatabaseTouch(
    IN HKEY Database)
{
    FILETIME Now;

    GetSystemTimeAsFileTime(&Now);
    RegSetValueExW(Database, L"UpdateDate", 0, REG_BINARY, (const BYTE *)&Now, sizeof(Now));
}

static HKEY
DriverDatabaseOpen(VOID)
{
    WCHAR SystemRoot[MAX_PATH];
    SYSTEM_INFO SystemInfo;
    HKEY Database;
    UINT Length;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\DriverDatabase", 0, NULL, REG_OPTION_NON_VOLATILE,
                        KEY_ALL_ACCESS, NULL, &Database, NULL) != ERROR_SUCCESS)
    {
        return NULL;
    }

    GetNativeSystemInfo(&SystemInfo);
    DriverDatabaseSetDefaultDword(Database, L"Version", 0x0A000000);
    DriverDatabaseSetDefaultDword(Database, L"SchemaVersion", 0x10000);
    DriverDatabaseSetDefaultDword(Database, L"ConfigOptions", 0x100);
    DriverDatabaseSetDefaultDword(Database, L"Architecture", SystemInfo.wProcessorArchitecture);
    DriverDatabaseSetDefaultDword(Database, L"SetupStatus", 0);
    if (RegQueryValueExW(Database, L"SystemRoot", NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
    {
        Length = GetSystemWindowsDirectoryW(SystemRoot, ARRAY_SIZE(SystemRoot));
        if (Length && Length < ARRAY_SIZE(SystemRoot))
            DriverDatabaseSetString(Database, L"SystemRoot", SystemRoot);
    }
    return Database;
}

static VOID
DriverDatabaseUpdateOemInfMap(
    IN HKEY Database,
    IN PCWSTR PublishedName,
    IN BOOL Used)
{
    BYTE Map[512];
    DWORD Size = sizeof(Map), Type, Number = 0;
    PCWSTR Digit;
    LONG Error;

    if (_wcsnicmp(PublishedName, L"oem", 3) != 0 || !iswdigit(PublishedName[3]))
        return;
    for (Digit = PublishedName + 3; iswdigit(*Digit); Digit++)
    {
        Number = Number * 10 + (*Digit - L'0');
        if (Number >= sizeof(Map) * 8)
            return;
    }
    if (_wcsicmp(Digit, L".inf") != 0)
        return;

    Error = RegQueryValueExW(Database, L"OemInfMap", NULL, &Type, Map, &Size);
    if (Error == ERROR_MORE_DATA)
        return;
    if (Error != ERROR_SUCCESS || Type != REG_BINARY)
        Size = 0;
    if (Size <= Number / 8)
    {
        if (!Used)
            return;
        memset(Map + Size, 0, Number / 8 + 1 - Size);
        Size = Number / 8 + 1;
    }

    if (Used)
        Map[Number / 8] |= (BYTE)(0x80 >> (Number % 8));
    else
        Map[Number / 8] &= (BYTE)~(0x80 >> (Number % 8));
    RegSetValueExW(Database, L"OemInfMap", 0, REG_BINARY, Map, Size);
}

static BOOL
DriverDatabaseAddMultiSz(
    IN OUT PWSTR MultiSz,
    IN DWORD MultiSzSize,
    IN OUT PDWORD MultiSzLength,
    IN PCWSTR Name)
{
    PCWSTR Current;
    DWORD Length = lstrlenW(Name) + 1;

    for (Current = MultiSz; *Current; Current += lstrlenW(Current) + 1)
    {
        if (!strcmpiW(Current, Name))
            return FALSE;
    }

    if (*MultiSzLength + Length + 1 > MultiSzSize)
        return FALSE;

    memcpy(MultiSz + *MultiSzLength, Name, Length * sizeof(WCHAR));
    *MultiSzLength += Length;
    MultiSz[*MultiSzLength] = UNICODE_NULL;
    return TRUE;
}

static VOID
DriverDatabaseCloseKey(
    IN HKEY Parent,
    IN PCWSTR Name,
    IN HKEY Key)
{
    DWORD SubKeys, Values;

    if (RegQueryInfoKeyW(Key, NULL, NULL, NULL, &SubKeys, NULL, NULL, &Values, NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
        SubKeys == 0 && Values == 0)
    {
        RegCloseKey(Key);
        RegDeleteKeyW(Parent, Name);
        return;
    }
    RegCloseKey(Key);
}

static VOID
DriverDatabaseRecordRegistry(
    IN HINF hInf,
    IN HKEY Parent,
    IN PCWSTR Name,
    IN PCWSTR Section,
    IN HKEY PropertyRoot)
{
    INFCONTEXT Context;
    HKEY Key;

    if (!SetupFindFirstLineW(hInf, Section, NULL, &Context))
        return;
    if (RegCreateKeyExW(Parent, Name, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;

    SETUPAPI_RecordRelativeRegistry(hInf, Section, Key, PropertyRoot);
    DriverDatabaseCloseKey(Parent, Name, Key);
}

static BOOL
DriverDatabaseGetFilter(
    IN HINF hInf,
    IN PINFCONTEXT AddFilter,
    OUT PWSTR Name,
    IN DWORD NameSize,
    OUT PWSTR Level,
    IN DWORD LevelSize)
{
    WCHAR Section[LINE_LEN], Position[16];
    INFCONTEXT Context;

    if (!SetupGetStringFieldW(AddFilter, 1, Name, NameSize, NULL) || !Name[0] ||
        !SetupGetStringFieldW(AddFilter, 3, Section, ARRAY_SIZE(Section), NULL) || !Section[0])
    {
        return FALSE;
    }

    if (SetupFindFirstLineW(hInf, Section, L"FilterLevel", &Context) &&
        SetupGetStringFieldW(&Context, 1, Level, LevelSize, NULL) && Level[0])
    {
        return TRUE;
    }

    if (SetupFindFirstLineW(hInf, Section, L"FilterPosition", &Context) &&
        SetupGetStringFieldW(&Context, 1, Position, ARRAY_SIZE(Position), NULL) &&
        (!strcmpiW(Position, L"Upper") || !strcmpiW(Position, L"Lower")) &&
        LevelSize > 6)
    {
        lstrcpyW(Level, !strcmpiW(Position, L"Upper") ? L"*Upper" : L"*Lower");
        return TRUE;
    }

    return FALSE;
}

static VOID
DriverDatabaseRecordFilter(
    IN HINF hInf,
    IN HKEY Configuration,
    IN PINFCONTEXT AddFilter)
{
    WCHAR Name[LINE_LEN], Level[LINE_LEN], Path[LINE_LEN + 16];
    HKEY Key;

    if (!DriverDatabaseGetFilter(hInf, AddFilter, Name, ARRAY_SIZE(Name), Level, ARRAY_SIZE(Level)))
        return;

    swprintf(Path, ARRAY_SIZE(Path), L"Filters\\%s", Level);
    if (RegCreateKeyExW(Configuration, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, Name, 0, REG_NONE, NULL, 0);
        RegCloseKey(Key);
    }
}

static BOOL
FilterListContains(
    IN PCWSTR List,
    IN DWORD ListSize,
    IN PCWSTR Name)
{
    PCWSTR Current = List, End = List + ListSize / sizeof(WCHAR);

    while (Current < End && *Current)
    {
        if (!strcmpiW(Current, Name))
            return TRUE;
        Current += lstrlenW(Current) + 1;
    }
    return FALSE;
}

static VOID
AppendFilter(
    IN HKEY InstanceKey,
    IN PCWSTR ValueName,
    IN PCWSTR Name)
{
    WCHAR List[1024];
    DWORD Size = sizeof(List) - 2 * sizeof(WCHAR), Type, Used, Length = lstrlenW(Name) + 1;

    if (RegQueryValueExW(InstanceKey, ValueName, NULL, &Type, (LPBYTE)List, &Size) != ERROR_SUCCESS ||
        Type != REG_MULTI_SZ)
    {
        Size = 0;
    }
    Size &= ~(sizeof(WCHAR) - 1);
    List[Size / sizeof(WCHAR)] = UNICODE_NULL;
    List[Size / sizeof(WCHAR) + 1] = UNICODE_NULL;
    if (FilterListContains(List, Size, Name))
        return;

    Used = Size / sizeof(WCHAR);
    while (Used && !List[Used - 1])
        Used--;
    if (Used)
        Used++;
    if (Used + Length + 1 > ARRAY_SIZE(List))
        return;

    memcpy(List + Used, Name, Length * sizeof(WCHAR));
    List[Used + Length] = UNICODE_NULL;
    RegSetValueExW(InstanceKey, ValueName, 0, REG_MULTI_SZ, (const BYTE *)List, (Used + Length + 1) * sizeof(WCHAR));
}

VOID
SETUPAPI_InstallFilters(
    IN HINF hInf,
    IN PCWSTR FiltersSection,
    IN HKEY InstanceKey)
{
    WCHAR Name[LINE_LEN], Level[LINE_LEN], Levels[1024];
    INFCONTEXT Context;
    HKEY Parameters;
    DWORD Size, Type;
    PCWSTR ValueName;
    BOOL Found;

    for (Found = SetupFindFirstLineW(hInf, FiltersSection, L"AddFilter", &Context);
         Found;
         Found = SetupFindNextMatchLineW(&Context, L"AddFilter", &Context))
    {
        if (!DriverDatabaseGetFilter(hInf, &Context, Name, ARRAY_SIZE(Name), Level, ARRAY_SIZE(Level)))
            continue;

        ValueName = NULL;
        if (!strcmpiW(Level, L"*Upper"))
            ValueName = L"UpperFilters";
        else if (!strcmpiW(Level, L"*Lower"))
            ValueName = L"LowerFilters";
        else if (RegOpenKeyExW(InstanceKey, L"Device Parameters", 0, KEY_QUERY_VALUE, &Parameters) == ERROR_SUCCESS)
        {
            Size = sizeof(Levels) - 2 * sizeof(WCHAR);
            if (RegQueryValueExW(Parameters, L"UpperFilterLevels", NULL, &Type, (LPBYTE)Levels, &Size) == ERROR_SUCCESS &&
                Type == REG_MULTI_SZ && FilterListContains(Levels, Size, Level))
            {
                ValueName = L"UpperFilters";
            }
            Size = sizeof(Levels) - 2 * sizeof(WCHAR);
            if (!ValueName &&
                RegQueryValueExW(Parameters, L"LowerFilterLevels", NULL, &Type, (LPBYTE)Levels, &Size) == ERROR_SUCCESS &&
                Type == REG_MULTI_SZ && FilterListContains(Levels, Size, Level))
            {
                ValueName = L"LowerFilters";
            }
            RegCloseKey(Parameters);
        }

        if (ValueName)
            AppendFilter(InstanceKey, ValueName, Name);
    }
}

BOOL
SETUPAPI_InstallWdfSection(
    IN HINF hInf,
    IN PCWSTR WdfSection,
    IN HKEY MachineKey)
{
    WCHAR Service[LINE_LEN], Section[LINE_LEN], Version[LINE_LEN], Path[LINE_LEN + 64];
    INFCONTEXT Context, VersionContext;
    HKEY Wdf;
    LONG Error;
    BOOL Found;

    ASSERT(hInf != NULL && hInf != INVALID_HANDLE_VALUE);
    ASSERT(WdfSection != NULL);
    ASSERT(MachineKey != NULL);

    /* TODO: UmdfService, UmdfServiceOrder and the other UMDF directives of a Wdf section */
    for (Found = SetupFindFirstLineW(hInf, WdfSection, L"KmdfService", &Context);
         Found;
         Found = SetupFindNextMatchLineW(&Context, L"KmdfService", &Context))
    {
        if (!SetupGetStringFieldW(&Context, 1, Service, ARRAY_SIZE(Service), NULL) ||
            !SetupGetStringFieldW(&Context, 2, Section, ARRAY_SIZE(Section), NULL) ||
            !SetupFindFirstLineW(hInf, Section, L"KmdfLibraryVersion", &VersionContext) ||
            !SetupGetStringFieldW(&VersionContext, 1, Version, ARRAY_SIZE(Version), NULL))
        {
            continue;
        }
        ASSERT(Service[0] != UNICODE_NULL);

        swprintf(Path, ARRAY_SIZE(Path), REGSTR_PATH_SERVICES L"\\%s\\Parameters\\Wdf", Service);
        Error = RegCreateKeyExW(MachineKey, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &Wdf, NULL);
        if (Error == ERROR_SUCCESS)
        {
            Error = RegSetValueExW(Wdf, L"KmdfLibraryVersion", 0, REG_SZ, (const BYTE *)Version,
                                   (strlenW(Version) + 1) * sizeof(WCHAR));
            RegCloseKey(Wdf);
        }
        if (Error != ERROR_SUCCESS)
        {
            SetLastError(Error);
            return FALSE;
        }
    }
    return TRUE;
}

static VOID
DriverDatabaseRecordConfiguration(
    IN HINF hInf,
    IN HKEY Package,
    IN PCWSTR Section,
    IN const GUID *ClassGuid)
{
    WCHAR Path[LINE_LEN + 32], Service[LINE_LEN], ServiceSection[LINE_LEN], Included[1024];
    DWORD IncludedLength = 0, Field, FieldCount;
    INFCONTEXT Context;
    HKEY Configuration, Services;
    BOOL Found, Associated = FALSE;
    INT Flags;

    swprintf(Path, ARRAY_SIZE(Path), L"Configurations\\%s", Section);
    if (RegCreateKeyExW(Package, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Configuration, NULL) != ERROR_SUCCESS)
        return;

    DriverDatabaseSetDword(Configuration, L"ConfigScope", 0xF7F);
    swprintf(Path, ARRAY_SIZE(Path), L"%s.CoInstallers", Section);
    DriverDatabaseSetDword(Configuration, L"ConfigFlags",
                           (SetupFindFirstLineW(hInf, Path, NULL, &Context) ||
                            IsEqualGUID(ClassGuid, &GUID_DEVCLASS_NET) ||
                            IsEqualGUID(ClassGuid, &GUID_DEVCLASS_MEDIA) ||
                            IsEqualGUID(ClassGuid, &GUID_DEVCLASS_PORTS)) ? CONFIGFLAG_FINISH_INSTALL : 0);

    Included[0] = UNICODE_NULL;
    for (Found = SetupFindFirstLineW(hInf, Section, L"Include", &Context);
         Found;
         Found = SetupFindNextMatchLineW(&Context, L"Include", &Context))
    {
        FieldCount = SetupGetFieldCount(&Context);
        for (Field = 1; Field <= FieldCount; Field++)
        {
            if (SetupGetStringFieldW(&Context, Field, ServiceSection, ARRAY_SIZE(ServiceSection), NULL) && ServiceSection[0])
                DriverDatabaseAddMultiSz(Included, ARRAY_SIZE(Included), &IncludedLength, ServiceSection);
        }
    }
    if (IncludedLength)
        RegSetValueExW(Configuration, L"IncludedInfs", 0, REG_MULTI_SZ, (const BYTE *)Included, (IncludedLength + 1) * sizeof(WCHAR));

    if (RegCreateKeyExW(Configuration, L"Services", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Services, NULL) == ERROR_SUCCESS)
    {
        swprintf(Path, ARRAY_SIZE(Path), L"%s.Services", Section);
        for (Found = SetupFindFirstLineW(hInf, Path, L"AddService", &Context);
             Found;
             Found = SetupFindNextMatchLineW(&Context, L"AddService", &Context))
        {
            if (!SetupGetStringFieldW(&Context, 1, Service, ARRAY_SIZE(Service), NULL) || !Service[0])
                continue;

            if (!Associated && SetupGetIntField(&Context, 2, &Flags) && (Flags & SPSVCINST_ASSOCSERVICE))
            {
                DriverDatabaseSetString(Configuration, L"Service", Service);
                Associated = TRUE;
            }

            if (SetupGetStringFieldW(&Context, 3, ServiceSection, ARRAY_SIZE(ServiceSection), NULL) && ServiceSection[0])
                DriverDatabaseRecordRegistry(hInf, Services, Service, ServiceSection, NULL);
        }
        DriverDatabaseCloseKey(Configuration, L"Services", Services);
    }

    swprintf(Path, ARRAY_SIZE(Path), L"%s.Filters", Section);
    for (Found = SetupFindFirstLineW(hInf, Path, L"AddFilter", &Context);
         Found;
         Found = SetupFindNextMatchLineW(&Context, L"AddFilter", &Context))
    {
        DriverDatabaseRecordFilter(hInf, Configuration, &Context);
    }

    swprintf(Path, ARRAY_SIZE(Path), L"%s.HW", Section);
    DriverDatabaseRecordRegistry(hInf, Configuration, L"Device", Path, Configuration);
    DriverDatabaseRecordRegistry(hInf, Configuration, L"Driver", Section, NULL);

    RegCloseKey(Configuration);
}

static DWORD
DriverDatabaseGetFeatureScore(
    IN HINF hInf,
    IN PCWSTR Section)
{
    return GetInfFeatureScore(hInf, Section);
}

static VOID
DriverDatabaseRecordText(
    IN HKEY Descriptor,
    IN HKEY Strings,
    IN PCWSTR ValueName,
    IN PINFCONTEXT Context)
{
    WCHAR Raw[LINE_LEN], Token[LINE_LEN], Value[MAX_INF_STRING_LENGTH];
    DWORD Length;

    if (!SETUPAPI_GetRawStringField(Context, 0, Raw, ARRAY_SIZE(Raw)) || !Raw[0])
        return;

    Length = lstrlenW(Raw);
    if (Length > 2 && Raw[0] == L'%' && Raw[Length - 1] == L'%')
        CharLowerW(Raw);
    DriverDatabaseSetString(Descriptor, ValueName, Raw);

    if (Length > 2 && Raw[0] == L'%' && Raw[Length - 1] == L'%' &&
        SetupGetStringFieldW(Context, 0, Value, ARRAY_SIZE(Value), NULL))
    {
        memcpy(Token, Raw + 1, (Length - 2) * sizeof(WCHAR));
        Token[Length - 2] = UNICODE_NULL;
        DriverDatabaseSetString(Strings, Token, Value);
    }
}

static VOID
DriverDatabaseRecordDescriptor(
    IN HKEY Package,
    IN HKEY Strings,
    IN PCWSTR DeviceId,
    IN PCWSTR Section,
    IN PINFCONTEXT Manufacturer,
    IN PINFCONTEXT Model)
{
    WCHAR Path[MAX_DEVICE_ID_LEN + 16];
    DWORD Disposition;
    HKEY Key;

    swprintf(Path, ARRAY_SIZE(Path), L"Descriptors\\%s", DeviceId);
    if (RegCreateKeyExW(Package, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, &Disposition) != ERROR_SUCCESS)
        return;

    if (Disposition == REG_CREATED_NEW_KEY)
    {
        DriverDatabaseSetString(Key, L"Configuration", Section);
        DriverDatabaseRecordText(Key, Strings, L"Manufacturer", Manufacturer);
        DriverDatabaseRecordText(Key, Strings, L"Description", Model);
    }
    RegCloseKey(Key);
}

static VOID
DriverDatabaseRecordDeviceId(
    IN HKEY Database,
    IN PCWSTR DeviceId,
    IN PCWSTR PublishedName,
    IN BYTE Flags,
    IN BYTE FeatureScore,
    IN WORD Position)
{
    WCHAR Path[MAX_DEVICE_ID_LEN + 16];
    BYTE Data[4], Current[4];
    DWORD Size = sizeof(Current), Type;
    WORD CurrentPosition;
    HKEY Key;

    swprintf(Path, ARRAY_SIZE(Path), L"DeviceIds\\%s", DeviceId);
    if (RegCreateKeyExW(Database, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;

    Data[0] = Flags;
    Data[1] = FeatureScore;
    memcpy(Data + 2, &Position, sizeof(Position));
    if (RegQueryValueExW(Key, PublishedName, NULL, &Type, Current, &Size) == ERROR_SUCCESS &&
        Type == REG_BINARY && Size == sizeof(Current))
    {
        memcpy(&CurrentPosition, Current + 2, sizeof(CurrentPosition));
        Data[0] = Current[0] | Flags;
        Data[1] = Current[1];
        if ((Current[0] & 2) && (!(Flags & 2) || CurrentPosition < Position))
            memcpy(Data + 2, Current + 2, sizeof(CurrentPosition));
    }
    RegSetValueExW(Key, PublishedName, 0, REG_BINARY, Data, sizeof(Data));
    RegCloseKey(Key);
}

BOOL
SETUPAPI_RecordDriverDatabasePackage(
    IN PCWSTR InfFileName,
    IN PCWSTR PublishedName,
    IN PCWSTR InfName,
    IN PCWSTR OemPath OPTIONAL)
{
    WCHAR PackageId[MAX_PATH], ModelsSection[LINE_LEN], Section[LINE_LEN];
    WCHAR DeviceId[MAX_DEVICE_ID_LEN], Path[MAX_DEVICE_ID_LEN + MAX_PATH];
    WCHAR Configurations[4096];
    DWORD ConfigurationsLength = 0, Field, FieldCount, FeatureScore;
    INFCONTEXT Manufacturer, Model;
    BYTE VersionData[48];
    HKEY Database = NULL, Package = NULL, Strings = NULL, Key;
    LPWSTR Provider = NULL;
    SYSTEM_INFO SystemInfo;
    FILETIME DriverDate;
    DWORDLONG DriverVersion;
    GUID ClassGuid;
    HINF hInf;
    BOOL Found, Ret = FALSE;

    hInf = SetupOpenInfFileW(InfFileName, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        return FALSE;

    if (!SETUPAPI_GetDriverPackageId(InfFileName, InfName, PackageId, ARRAY_SIZE(PackageId)) ||
        !GetVersionInformationFromInfFile(hInf, &ClassGuid, &Provider, &DriverDate, &DriverVersion))
    {
        goto cleanup;
    }

    SETUPAPI_DeleteDriverDatabasePackage(PublishedName);

    Database = DriverDatabaseOpen();
    if (!Database)
        goto cleanup;

    swprintf(Path, ARRAY_SIZE(Path), L"DriverPackages\\%s", PackageId);
    if (RegCreateKeyExW(Database, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Package, NULL) != ERROR_SUCCESS)
    {
        Package = NULL;
        goto cleanup;
    }
    if (RegCreateKeyExW(Package, L"Strings", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Strings, NULL) != ERROR_SUCCESS)
    {
        Strings = NULL;
        goto cleanup;
    }

    GetNativeSystemInfo(&SystemInfo);
    memset(VersionData, 0, sizeof(VersionData));
    VersionData[0] = OemPath ? 0x00 : 0xFF;
    VersionData[1] = 0xFF;
    memcpy(VersionData + 2, &SystemInfo.wProcessorArchitecture, sizeof(SystemInfo.wProcessorArchitecture));
    memcpy(VersionData + 8, &ClassGuid, sizeof(ClassGuid));
    memcpy(VersionData + 24, &DriverDate, sizeof(DriverDate));
    memcpy(VersionData + 32, &DriverVersion, sizeof(DriverVersion));
    RegSetValueExW(Package, NULL, 0, REG_SZ, (const BYTE *)PublishedName, (lstrlenW(PublishedName) + 1) * sizeof(WCHAR));
    RegSetValueExW(Package, L"Version", 0, REG_BINARY, VersionData, sizeof(VersionData));
    if (Provider)
        DriverDatabaseSetString(Package, L"Provider", Provider);
    if (OemPath)
    {
        WCHAR Catalog[MAX_PATH], CatalogPath[2 * MAX_PATH];
        DWORD SignerScore = SIGNERSCORE_UNSIGNED;

        DriverDatabaseSetString(Package, L"InfName", InfName);
        DriverDatabaseSetString(Package, L"OemPath", OemPath);
        if (SETUPAPI_GetInfCatalogFile(hInf, Catalog, ARRAY_SIZE(Catalog)))
        {
            swprintf(CatalogPath, ARRAY_SIZE(CatalogPath), L"%s\\%s", OemPath, Catalog);
            SignerScore = SETUPAPI_GetCatalogSignerScore(CatalogPath);
        }
        DriverDatabaseSetDword(Package, L"SignerScore", SignerScore);
    }
    else
    {
        DriverDatabaseSetDword(Package, L"SignerScore", SIGNERSCORE_INBOX);
    }

    Configurations[0] = UNICODE_NULL;
    for (Found = SetupFindFirstLineW(hInf, INF_MANUFACTURER, NULL, &Manufacturer);
         Found && Manufacturer.CurrentInf == hInf;
         Found = SetupFindNextLine(&Manufacturer, &Manufacturer))
    {
        BOOL ModelFound;

        if (!SetupGetStringFieldW(&Manufacturer, 1, ModelsSection, ARRAY_SIZE(ModelsSection), NULL) ||
            !IsManufacturerCompatible(&Manufacturer) ||
            !SetupDiGetActualSectionToInstallW(hInf, ModelsSection, ModelsSection, ARRAY_SIZE(ModelsSection), NULL, NULL))
        {
            continue;
        }

        for (ModelFound = SetupFindFirstLineW(hInf, ModelsSection, NULL, &Model);
             ModelFound && Model.CurrentInf == hInf;
             ModelFound = SetupFindNextLine(&Model, &Model))
        {
            if (!SetupGetStringFieldW(&Model, 1, Section, ARRAY_SIZE(Section), NULL) ||
                !SetupDiGetActualSectionToInstallW(hInf, Section, Section, ARRAY_SIZE(Section), NULL, NULL))
            {
                continue;
            }

            if (DriverDatabaseAddMultiSz(Configurations, ARRAY_SIZE(Configurations), &ConfigurationsLength, Section))
                DriverDatabaseRecordConfiguration(hInf, Package, Section, &ClassGuid);

            FeatureScore = DriverDatabaseGetFeatureScore(hInf, Section);
            FieldCount = SetupGetFieldCount(&Model);
            for (Field = 2; Field <= FieldCount && Field <= 0x102; Field++)
            {
                if (!SetupGetStringFieldW(&Model, Field, DeviceId, ARRAY_SIZE(DeviceId), NULL) || !DeviceId[0])
                    continue;

                DriverDatabaseRecordDescriptor(Package, Strings, DeviceId, Section, &Manufacturer, &Model);
                DriverDatabaseRecordDeviceId(Database,
                                             DeviceId,
                                             PublishedName,
                                             Field == 2 ? 1 : 2,
                                             (BYTE)FeatureScore,
                                             (WORD)(Field == 2 ? 0 : Field - 3));
            }
        }
    }

    swprintf(Path, ARRAY_SIZE(Path), L"DriverInfFiles\\%s", PublishedName);
    if (RegCreateKeyExW(Database, Path, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        DWORD Length = lstrlenW(PackageId) + 1;

        PackageId[Length] = UNICODE_NULL;
        RegSetValueExW(Key, NULL, 0, REG_MULTI_SZ, (const BYTE *)PackageId, (Length + 1) * sizeof(WCHAR));
        RegSetValueExW(Key, L"Active", 0, REG_SZ, (const BYTE *)PackageId, Length * sizeof(WCHAR));
        if (ConfigurationsLength)
            RegSetValueExW(Key, L"Configurations", 0, REG_MULTI_SZ, (const BYTE *)Configurations, (ConfigurationsLength + 1) * sizeof(WCHAR));
        RegCloseKey(Key);
        Ret = TRUE;
    }

    if (OemPath)
        DriverDatabaseUpdateOemInfMap(Database, PublishedName, TRUE);
    DriverDatabaseTouch(Database);

cleanup:
    if (Strings)
        DriverDatabaseCloseKey(Package, L"Strings", Strings);
    if (Package)
        RegCloseKey(Package);
    if (Database)
        RegCloseKey(Database);
    HeapFree(GetProcessHeap(), 0, Provider);
    SetupCloseInfFile(hInf);
    return Ret;
}

static VOID
DriverDatabaseRemoveDeviceIds(
    IN HKEY Descriptors,
    IN HKEY DeviceIds,
    IN OUT PWSTR Path,
    IN DWORD PathLength,
    IN DWORD PathSize,
    IN PCWSTR PublishedName)
{
    WCHAR Name[MAX_DEVICE_ID_LEN];
    DWORD Index, NameLength;
    HKEY Child, Ids;

    if (PathLength && RegOpenKeyExW(DeviceIds, Path, 0, KEY_SET_VALUE, &Ids) == ERROR_SUCCESS)
    {
        RegDeleteValueW(Ids, PublishedName);
        RegCloseKey(Ids);
    }

    for (Index = 0; ; Index++)
    {
        NameLength = ARRAY_SIZE(Name);
        if (RegEnumKeyExW(Descriptors, Index, Name, &NameLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (PathLength + NameLength + 2 > PathSize)
            continue;
        if (RegOpenKeyExW(Descriptors, Name, 0, KEY_READ, &Child) != ERROR_SUCCESS)
            continue;

        if (PathLength)
        {
            Path[PathLength] = L'\\';
            memcpy(Path + PathLength + 1, Name, (NameLength + 1) * sizeof(WCHAR));
            DriverDatabaseRemoveDeviceIds(Child, DeviceIds, Path, PathLength + 1 + NameLength, PathSize, PublishedName);
        }
        else
        {
            memcpy(Path, Name, (NameLength + 1) * sizeof(WCHAR));
            DriverDatabaseRemoveDeviceIds(Child, DeviceIds, Path, NameLength, PathSize, PublishedName);
        }
        Path[PathLength] = UNICODE_NULL;
        RegCloseKey(Child);
    }
}

VOID
SETUPAPI_DeleteDriverDatabasePackage(
    IN PCWSTR PublishedName)
{
    WCHAR PackageId[MAX_PATH], Path[MAX_DEVICE_ID_LEN + MAX_PATH], IdPath[MAX_DEVICE_ID_LEN];
    DWORD Size = sizeof(PackageId) - sizeof(WCHAR), Type;
    HKEY Database, Key, Descriptors, DeviceIds;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\DriverDatabase", 0, KEY_ALL_ACCESS, &Database) != ERROR_SUCCESS)
        return;

    swprintf(Path, ARRAY_SIZE(Path), L"DriverInfFiles\\%s", PublishedName);
    if (RegOpenKeyExW(Database, Path, 0, KEY_QUERY_VALUE, &Key) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(Key, L"Active", NULL, &Type, (LPBYTE)PackageId, &Size) == ERROR_SUCCESS && Type == REG_SZ)
        {
            PackageId[Size / sizeof(WCHAR)] = UNICODE_NULL;

            swprintf(Path, ARRAY_SIZE(Path), L"DriverPackages\\%s\\Descriptors", PackageId);
            if (RegOpenKeyExW(Database, Path, 0, KEY_READ, &Descriptors) == ERROR_SUCCESS)
            {
                if (RegOpenKeyExW(Database, L"DeviceIds", 0, KEY_READ, &DeviceIds) == ERROR_SUCCESS)
                {
                    IdPath[0] = UNICODE_NULL;
                    DriverDatabaseRemoveDeviceIds(Descriptors, DeviceIds, IdPath, 0, ARRAY_SIZE(IdPath), PublishedName);
                    RegCloseKey(DeviceIds);
                }
                RegCloseKey(Descriptors);
            }

            swprintf(Path, ARRAY_SIZE(Path), L"DriverPackages\\%s", PackageId);
            RegDeleteTreeW(Database, Path);
            RegDeleteKeyW(Database, Path);
        }
        RegCloseKey(Key);

        swprintf(Path, ARRAY_SIZE(Path), L"DriverInfFiles\\%s", PublishedName);
        RegDeleteTreeW(Database, Path);
        RegDeleteKeyW(Database, Path);
        DriverDatabaseTouch(Database);
    }

    DriverDatabaseUpdateOemInfMap(Database, PublishedName, FALSE);
    RegCloseKey(Database);
}

static BOOL
IdInList(
    IN PCWSTR Id,
    IN PCWSTR List OPTIONAL)
{
    for (; List && *List; List += strlenW(List) + 1)
    {
        if (!strcmpiW(Id, List))
            return TRUE;
    }
    return FALSE;
}

static BOOL
FindExtensionModel(
    IN HINF hInf,
    IN PCWSTR HardwareIds OPTIONAL,
    IN PCWSTR CompatibleIds OPTIONAL,
    OUT PWSTR Section,
    IN DWORD SectionSize)
{
    WCHAR ModelsSection[LINE_LEN], Id[MAX_DEVICE_ID_LEN];
    INFCONTEXT ContextManufacturer, ContextDevice;
    DWORD Field, FieldCount;
    BOOL Result;

    for (Result = SetupFindFirstLineW(hInf, INF_MANUFACTURER, NULL, &ContextManufacturer);
         Result;
         Result = SetupFindNextLine(&ContextManufacturer, &ContextManufacturer))
    {
        if (!SetupGetStringFieldW(&ContextManufacturer, 1, ModelsSection, ARRAYSIZE(ModelsSection), NULL) ||
            !IsManufacturerCompatible(&ContextManufacturer) ||
            !SetupDiGetActualSectionToInstallW(hInf, ModelsSection, ModelsSection, ARRAYSIZE(ModelsSection), NULL, NULL) ||
            !SetupFindFirstLineW(hInf, ModelsSection, NULL, &ContextDevice))
        {
            continue;
        }

        do
        {
            FieldCount = SetupGetFieldCount(&ContextDevice);
            for (Field = 2; Field <= FieldCount; Field++)
            {
                if (SetupGetStringFieldW(&ContextDevice, Field, Id, ARRAYSIZE(Id), NULL) &&
                    (IdInList(Id, HardwareIds) || IdInList(Id, CompatibleIds)) &&
                    SetupGetStringFieldW(&ContextDevice, 1, Section, SectionSize, NULL))
                {
                    return TRUE;
                }
            }
        } while (SetupFindNextLine(&ContextDevice, &ContextDevice));
    }

    return FALSE;
}

static BOOL
ReadExtensionId(
    IN HINF hInf,
    OUT GUID *ExtensionId)
{
    WCHAR Text[MAX_GUID_STRING_LEN + 1];

    if (!SetupGetLineTextW(NULL, hInf, Version, L"ExtensionId", Text, ARRAYSIZE(Text), NULL) ||
        Text[0] != '{' || strlenW(Text) != MAX_GUID_STRING_LEN - 1 || Text[MAX_GUID_STRING_LEN - 2] != '}')
    {
        return FALSE;
    }

    Text[MAX_GUID_STRING_LEN - 2] = 0;
    return UuidFromStringW(&Text[1], ExtensionId) == RPC_S_OK;
}

static BOOL
NewerExtension(
    IN const struct DeviceExtension *Candidate,
    IN const struct DeviceExtension *Current)
{
    LONG Order = CompareFileTime(&Candidate->DriverDate, &Current->DriverDate);

    if (Order)
        return Order > 0;
    return Candidate->DriverVersion > Current->DriverVersion;
}

/* Among the extension INFs that match a device, the one with the newest DriverVer of each ExtensionId (Using an Extension INF File) */
BOOL
SETUPAPI_FindDeviceExtensions(
    IN PCWSTR HardwareIds OPTIONAL,
    IN PCWSTR CompatibleIds OPTIONAL,
    OUT struct DeviceExtension **Extensions,
    OUT DWORD *Count)
{
    struct DeviceExtension Candidate, *List = NULL, *Grown;
    WCHAR Path[MAX_PATH];
    LPWSTR Files = NULL, ProviderName = NULL;
    LPCWSTR File;
    GUID ClassGuid;
    DWORD Size = 32768, Used = 0, Index, PathLength;
    HINF hInf;
    BOOL Result = FALSE;

    *Extensions = NULL;
    *Count = 0;

    PathLength = GetSystemWindowsDirectoryW(Path, ARRAYSIZE(Path));
    if (!PathLength || PathLength + 1 + strlenW(InfDirectory) >= ARRAYSIZE(Path))
        return FALSE;
    if (Path[PathLength - 1] != '\\')
        strcatW(Path, BackSlash);
    strcatW(Path, InfDirectory);
    PathLength = strlenW(Path);

    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        HeapFree(GetProcessHeap(), 0, Files);
        Files = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
        if (!Files)
            return FALSE;
        Result = SetupGetInfFileListW(NULL, INF_STYLE_WIN4, Files, Size, &Size);
    }
    if (!Result)
    {
        HeapFree(GetProcessHeap(), 0, Files);
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }

    for (File = Files; *File; File += strlenW(File) + 1)
    {
        if (PathLength + strlenW(File) >= ARRAYSIZE(Path))
            continue;
        strcpyW(&Path[PathLength], File);

        hInf = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
        if (hInf == INVALID_HANDLE_VALUE)
            continue;

        ZeroMemory(&Candidate, sizeof(Candidate));
        if (GetVersionInformationFromInfFile(hInf, &ClassGuid, &ProviderName, &Candidate.DriverDate, &Candidate.DriverVersion) &&
            IsEqualIID(&ClassGuid, &GUID_DEVCLASS_EXTENSION) &&
            ReadExtensionId(hInf, &Candidate.ExtensionId) &&
            FindExtensionModel(hInf, HardwareIds, CompatibleIds, Candidate.Section, ARRAYSIZE(Candidate.Section)))
        {
            strcpyW(Candidate.InfPath, Path);

            for (Index = 0; Index < Used; Index++)
            {
                if (IsEqualGUID(&List[Index].ExtensionId, &Candidate.ExtensionId))
                    break;
            }

            if (Index < Used)
            {
                if (NewerExtension(&Candidate, &List[Index]))
                    List[Index] = Candidate;
            }
            else
            {
                Grown = List ? HeapReAlloc(GetProcessHeap(), 0, List, (Used + 1) * sizeof(*List))
                             : HeapAlloc(GetProcessHeap(), 0, sizeof(*List));
                if (Grown)
                {
                    List = Grown;
                    List[Used++] = Candidate;
                }
            }
        }

        HeapFree(GetProcessHeap(), 0, ProviderName);
        ProviderName = NULL;
        SetupCloseInfFile(hInf);
    }

    HeapFree(GetProcessHeap(), 0, Files);
    *Extensions = List;
    *Count = Used;
    return TRUE;
}

#ifdef __LIBERNT__
/***********************************************************************
 *		SetupDiGetDriverInstallParamsA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDriverInstallParamsA(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN PSP_DRVINFO_DATA_A DriverInfoData,
    OUT PSP_DRVINSTALL_PARAMS DriverInstallParams)
{
    SP_DRVINFO_DATA_V2_W DriverInfoW;

    if (!DriverInfoData)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V1_A) && DriverInfoData->cbSize != sizeof(SP_DRVINFO_DATA_V2_A))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (DriverInfoData->DriverType != SPDIT_CLASSDRIVER && DriverInfoData->DriverType != SPDIT_COMPATDRIVER)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ZeroMemory(&DriverInfoW, sizeof(DriverInfoW));
    DriverInfoW.cbSize = sizeof(DriverInfoW);
    DriverInfoW.DriverType = DriverInfoData->DriverType;
    DriverInfoW.Reserved = DriverInfoData->Reserved;
    return SetupDiGetDriverInstallParamsW(DeviceInfoSet, DeviceInfoData, (PSP_DRVINFO_DATA_W)&DriverInfoW, DriverInstallParams);
}

/***********************************************************************
 *		SetupDiCancelDriverInfoSearch (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiCancelDriverInfoSearch(
    IN HDEVINFO DeviceInfoSet)
{
    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
        ((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}
#endif
