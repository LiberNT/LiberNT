/*
 * SetupAPI device installer
 *
 * Copyright 2000 Andreas Mohr for CodeWeavers
 *           2005-2006 Hervé Poussineau (hpoussin@reactos.org)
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
#include "../cfgmgr32/devtext.h"

#include <pseh/pseh2.h>
#include <devpkey.h>

/* Unicode constants */
static const WCHAR BackSlash[] = {'\\',0};
static const WCHAR DateFormat[]  = {'%','u','-','%','u','-','%','u',0};
static const WCHAR DotCoInstallers[]  = {'.','C','o','I','n','s','t','a','l','l','e','r','s',0};
static const WCHAR DotHW[]  = {'.','H','W',0};
static const WCHAR DotServices[]  = {'.','S','e','r','v','i','c','e','s',0};
static const WCHAR DotSoftware[]  = {'.','S','o','f','t','w','a','r','e',0};
static const WCHAR InfDirectory[] = {'i','n','f','\\',0};
static const WCHAR InstanceKeyFormat[] = {'%','0','4','l','u',0};
static const WCHAR Version[]  = {'V','e','r','s','i','o','n',0};
static const WCHAR VersionFormat[] = {'%','u','.','%','u','.','%','u','.','%','u',0};

static const WCHAR REGSTR_DRIVER_DATE[]  = {'D','r','i','v','e','r','D','a','t','e',0};
static const WCHAR REGSTR_DRIVER_DATE_DATA[]  = {'D','r','i','v','e','r','D','a','t','e','D','a','t','a',0};
static const WCHAR REGSTR_DRIVER_VERSION[]  = {'D','r','i','v','e','r','V','e','r','s','i','o','n',0};
static const WCHAR REGSTR_SECURITY[]  = {'S','e','c','u','r','i','t','y',0};
static const WCHAR REGSTR_UI_NUMBER_DESC_FORMAT[]  = {'U','I','N','u','m','b','e','r','D','e','s','c','F','o','r','m','a','t',0};

typedef DWORD
(CALLBACK* CLASS_INSTALL_PROC) (
    IN DI_FUNCTION InstallFunction,
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL);
typedef BOOL
(WINAPI* DEFAULT_CLASS_INSTALL_PROC) (
    IN HDEVINFO DeviceInfoSet,
    IN OUT PSP_DEVINFO_DATA DeviceInfoData);
typedef DWORD
(CALLBACK* COINSTALLER_PROC) (
    IN DI_FUNCTION InstallFunction,
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
    IN OUT PCOINSTALLER_CONTEXT_DATA Context);

struct CoInstallerElement
{
    LIST_ENTRY ListEntry;

    HMODULE Module;
    COINSTALLER_PROC Function;
    BOOL DoPostProcessing;
    PVOID PrivateData;
};

struct GetSectionCallbackInfo
{
    PSP_ALTPLATFORM_INFO PlatformInfo;
    BYTE ProductType;
    WORD SuiteMask;
    DWORD PrefixLength;
    WCHAR BestSection[LINE_LEN + 1];
    DWORD BestScore1, BestScore2, BestScore3, BestScore4, BestScore5, BestScore6;
};

static INIT_ONCE CurrentPlatformInitOnce = INIT_ONCE_STATIC_INIT;
static SP_ALTPLATFORM_INFO CurrentPlatform;
static BYTE CurrentProductType;
static WORD CurrentSuiteMask;

#ifdef __LIBERNT__
bool array_reserve(void **elements, size_t *capacity, size_t count, size_t size)
{
    unsigned int new_capacity, max_capacity;
    void *new_elements;

    if (count <= *capacity)
        return true;

    max_capacity = ~(size_t)0 / size;
    if (count > max_capacity)
        return false;

    new_capacity = max(4, *capacity);
    while (new_capacity < count && new_capacity <= max_capacity / 2)
        new_capacity *= 2;
    if (new_capacity < count)
        new_capacity = max_capacity;

    if (!(new_elements = realloc(*elements, new_capacity * size)))
        return false;

    *elements = new_elements;
    *capacity = new_capacity;

    return true;
}
#endif



static void SETUPDI_GuidToString(const GUID *guid, LPWSTR guidStr)
{
    static const WCHAR fmt[] = {'{','%','0','8','X','-','%','0','4','X','-',
        '%','0','4','X','-','%','0','2','X','%','0','2','X','-','%','0','2',
        'X','%','0','2','X','%','0','2','X','%','0','2','X','%','0','2','X','%',
        '0','2','X','}',0};

    sprintfW(guidStr, fmt, guid->Data1, guid->Data2, guid->Data3,
        guid->Data4[0], guid->Data4[1], guid->Data4[2], guid->Data4[3],
        guid->Data4[4], guid->Data4[5], guid->Data4[6], guid->Data4[7]);
}

DWORD
GetErrorCodeFromCrCode(const IN CONFIGRET cr)
{
  switch (cr)
  {
    case CR_ACCESS_DENIED:        return ERROR_ACCESS_DENIED;
    case CR_BUFFER_SMALL:         return ERROR_INSUFFICIENT_BUFFER;
    case CR_CALL_NOT_IMPLEMENTED: return ERROR_CALL_NOT_IMPLEMENTED;
    case CR_FAILURE:              return ERROR_GEN_FAILURE;
    case CR_INVALID_DATA:         return ERROR_INVALID_USER_BUFFER;
    case CR_INVALID_DEVICE_ID:    return ERROR_INVALID_PARAMETER;
    case CR_INVALID_MACHINENAME:  return ERROR_INVALID_COMPUTERNAME;
    case CR_INVALID_DEVNODE:      return ERROR_INVALID_PARAMETER;
    case CR_INVALID_FLAG:         return ERROR_INVALID_FLAGS;
    case CR_INVALID_POINTER:      return ERROR_INVALID_PARAMETER;
    case CR_INVALID_PROPERTY:     return ERROR_INVALID_PARAMETER;
    case CR_NO_SUCH_DEVNODE:      return ERROR_FILE_NOT_FOUND;
    case CR_NO_SUCH_REGISTRY_KEY: return ERROR_FILE_NOT_FOUND;
    case CR_NO_SUCH_VALUE:        return ERROR_FILE_NOT_FOUND;
    case CR_OUT_OF_MEMORY:        return ERROR_NOT_ENOUGH_MEMORY;
    case CR_REGISTRY_ERROR:       return ERROR_GEN_FAILURE;
    case CR_ALREADY_SUCH_DEVINST: return ERROR_DEVINST_ALREADY_EXISTS;
    case CR_SUCCESS:              return ERROR_SUCCESS;
    default:                      return ERROR_GEN_FAILURE;
  }

    /* Does not happen */
}

/* Lower scores are best ones */
static BOOL
CheckSectionValidEx(
    IN LPCWSTR SectionName,
    IN PSP_ALTPLATFORM_INFO PlatformInfo,
    IN BYTE ProductType,
    IN WORD SuiteMask,
    OUT PDWORD ScorePlatform,
    OUT PDWORD ScoreMajorVersion,
    OUT PDWORD ScoreMinorVersion,
    OUT PDWORD ScoreProductType,
    OUT PDWORD ScoreSuiteMask,
    OUT PDWORD ScoreBuildNumber)
{
    LPWSTR Section = NULL;
    //LPCWSTR pExtensionPlatform;
    LPCWSTR pExtensionArchitecture;
    LPWSTR Fields[7];
    DWORD i;
    BOOL ret = FALSE;

    //static const WCHAR ExtensionPlatformNone[]  = {'.',0};
    static const WCHAR ExtensionPlatformNT[]  = {'.','N','T',0};
    static const WCHAR ExtensionPlatformWindows[]  = {'.','W','i','n',0};

    static const WCHAR ExtensionArchitectureNone[]  = {0};
    static const WCHAR ExtensionArchitecturealpha[]  = {'a','l','p','h','a',0};
    static const WCHAR ExtensionArchitectureamd64[]  = {'A','M','D','6','4',0};
    static const WCHAR ExtensionArchitecturearm[]  = {'A','R','M',0};
    static const WCHAR ExtensionArchitecturearm64[]  = {'A','R','M','6','4',0};
    static const WCHAR ExtensionArchitectureia64[]  = {'I','A','6','4',0};
    static const WCHAR ExtensionArchitecturemips[]  = {'m','i','p','s',0};
    static const WCHAR ExtensionArchitectureppc[]  = {'p','p','c',0};
    static const WCHAR ExtensionArchitectureriscv64[]  = {'R','I','S','C','V','6','4',0};
    static const WCHAR ExtensionArchitecturex86[]  = {'x','8','6',0};

    TRACE("%s(%s %p 0x%x 0x%x)\n",
        __FUNCTION__, debugstr_w(SectionName), PlatformInfo, ProductType, SuiteMask);

    *ScorePlatform = *ScoreMajorVersion = *ScoreMinorVersion = *ScoreProductType = *ScoreSuiteMask = 0;
    *ScoreBuildNumber = OsVersionInfo.dwBuildNumber;

    Section = pSetupDuplicateString(SectionName);
    if (!Section)
    {
        TRACE("pSetupDuplicateString() failed\n");
        goto cleanup;
    }

    /* Set various extensions values */
    switch (PlatformInfo->Platform)
    {
        case VER_PLATFORM_WIN32_WINDOWS:
            //pExtensionPlatform = ExtensionPlatformWindows;
            break;
        case VER_PLATFORM_WIN32_NT:
            //pExtensionPlatform = ExtensionPlatformNT;
            break;
        default:
            ERR("Unknown platform 0x%lx\n", PlatformInfo->Platform);
            //pExtensionPlatform = ExtensionPlatformNone;
            break;
    }
    switch (PlatformInfo->ProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_ALPHA:
            pExtensionArchitecture = ExtensionArchitecturealpha;
            break;
        case PROCESSOR_ARCHITECTURE_AMD64:
            pExtensionArchitecture = ExtensionArchitectureamd64;
            break;
        case PROCESSOR_ARCHITECTURE_ARM:
            pExtensionArchitecture = ExtensionArchitecturearm;
            break;
        case PROCESSOR_ARCHITECTURE_ARM64:
            pExtensionArchitecture = ExtensionArchitecturearm64;
            break;
        case PROCESSOR_ARCHITECTURE_IA64:
            pExtensionArchitecture = ExtensionArchitectureia64;
            break;
        case PROCESSOR_ARCHITECTURE_INTEL:
            pExtensionArchitecture = ExtensionArchitecturex86;
            break;
        case PROCESSOR_ARCHITECTURE_MIPS:
            pExtensionArchitecture = ExtensionArchitecturemips;
            break;
        case PROCESSOR_ARCHITECTURE_PPC:
            pExtensionArchitecture = ExtensionArchitectureppc;
            break;
        case PROCESSOR_ARCHITECTURE_RISCV64:
            pExtensionArchitecture = ExtensionArchitectureriscv64;
            break;
        default:
            ERR("Unknown processor architecture 0x%x\n", PlatformInfo->ProcessorArchitecture);
        case PROCESSOR_ARCHITECTURE_UNKNOWN:
            pExtensionArchitecture = ExtensionArchitectureNone;
            break;
    }

    /*
     * Field[0] Platform
     * Field[1] Architecture
     * Field[2] Major version
     * Field[3] Minor version
     * Field[4] Product type
     * Field[5] Suite mask
     * Remark: these fields may be NULL if the information is not provided
     */
    Fields[0] = Section;
    if (Fields[0] == NULL)
    {
        TRACE("No extension found\n");
        *ScorePlatform = *ScoreMajorVersion = *ScoreMinorVersion = *ScoreProductType = *ScoreSuiteMask = *ScoreBuildNumber = ULONG_MAX;
        ret = TRUE;
        goto cleanup;
    }
    Fields[1] = Fields[0] + 1;
    Fields[2] = Fields[3] = Fields[4] = Fields[5] = Fields[6] = NULL;
    for (i = 2; Fields[i - 1] != NULL && i < 7; i++)
    {
        Fields[i] = wcschr(Fields[i - 1], '.');
        if (Fields[i])
        {
            Fields[i]++;
            *(Fields[i] - 1) = UNICODE_NULL;
        }
    }
    /* Take care of first 2 fields */
    if (strncmpiW(Fields[0], ExtensionPlatformWindows, strlenW(ExtensionPlatformWindows)) == 0)
    {
        if (PlatformInfo->Platform != VER_PLATFORM_WIN32_WINDOWS)
        {
            TRACE("Mismatch on platform field\n");
            goto cleanup;
        }
        Fields[1] += wcslen(ExtensionPlatformWindows) - 1;
    }
    else if (strncmpiW(Fields[0], ExtensionPlatformNT, strlenW(ExtensionPlatformNT)) == 0)
    {
        if (PlatformInfo->Platform != VER_PLATFORM_WIN32_NT)
        {
            TRACE("Mismatch on platform field\n");
            goto cleanup;
        }
        Fields[1] += wcslen(ExtensionPlatformNT) - 1;
    }
    else
    {
        /* No platform specified */
        *ScorePlatform |= 0x02;
    }
    if (strcmpiW(Fields[1], ExtensionArchitectureNone) == 0)
    {
        /* No architecture specified */
        *ScorePlatform |= 0x01;
    }
    else if (strcmpiW(Fields[1], pExtensionArchitecture) != 0)
    {
        TRACE("Mismatch on architecture field ('%s' and '%s')\n",
            debugstr_w(Fields[1]), debugstr_w(pExtensionArchitecture));
        goto cleanup;
    }

    /* Check if informations are matching */
    if (Fields[2] && *Fields[2])
    {
        DWORD MajorVersion, MinorVersion = 0;
        MajorVersion = strtoulW(Fields[2], NULL, 0);
        if ((MajorVersion == 0 || MajorVersion == ULONG_MAX) &&
            (errno == ERANGE || errno == EINVAL))
        {
            TRACE("Wrong MajorVersion ('%s')\n", debugstr_w(Fields[2]));
            goto cleanup;
        }
        if (Fields[3] && *Fields[3])
        {
            MinorVersion = strtoulW(Fields[3], NULL, 0);
            if ((MinorVersion == 0 || MinorVersion == ULONG_MAX) &&
                (errno == ERANGE || errno == EINVAL))
            {
                TRACE("Wrong MinorVersion ('%s')\n", debugstr_w(Fields[3]));
                goto cleanup;
            }
        }
        if (PlatformInfo->MajorVersion < MajorVersion ||
            (PlatformInfo->MajorVersion == MajorVersion && PlatformInfo->MinorVersion < MinorVersion))
        {
            TRACE("Mismatch on version field (%lu.%lu and %lu.%lu)\n",
                MajorVersion, MinorVersion, PlatformInfo->MajorVersion, PlatformInfo->MinorVersion);
            goto cleanup;
        }
        *ScoreMajorVersion = PlatformInfo->MajorVersion - MajorVersion;
        if (MajorVersion == PlatformInfo->MajorVersion)
            *ScoreMinorVersion = PlatformInfo->MinorVersion - MinorVersion;
        else
            *ScoreMinorVersion = ULONG_MAX - MinorVersion;
    }
    else if (Fields[3] && *Fields[3])
    {
        TRACE("Minor version found without major version\n");
        goto cleanup;
    }
    else
    {
        *ScoreMajorVersion = PlatformInfo->MajorVersion;
        *ScoreMinorVersion = PlatformInfo->MinorVersion;
    }

    if (Fields[4] && *Fields[4])
    {
        DWORD CurrentProductType;
        CurrentProductType = strtoulW(Fields[4], NULL, 0);
        if ((CurrentProductType == 0 || CurrentProductType == ULONG_MAX) &&
            (errno == ERANGE || errno == EINVAL))
        {
            TRACE("Wrong Product type ('%s')\n", debugstr_w(Fields[4]));
            goto cleanup;
        }
        if (CurrentProductType != ProductType)
        {
            TRACE("Mismatch on product type (0x%08lx and 0x%08x)\n",
                CurrentProductType, ProductType);
            goto cleanup;
        }
    }
    else
        *ScoreProductType = 1;

    if (Fields[5] && *Fields[5])
    {
        DWORD CurrentSuiteMask;
        CurrentSuiteMask = strtoulW(Fields[5], NULL, 0);
        if ((CurrentSuiteMask == 0 || CurrentSuiteMask == ULONG_MAX) &&
            (errno == ERANGE || errno == EINVAL))
        {
            TRACE("Wrong Suite mask ('%s')\n", debugstr_w(Fields[5]));
            goto cleanup;
        }
        if ((CurrentSuiteMask & ~SuiteMask) != 0)
        {
            TRACE("Mismatch on suite mask (0x%08lx and 0x%08x)\n",
                CurrentSuiteMask, SuiteMask);
            goto cleanup;
        }
        *ScoreSuiteMask = SuiteMask & ~CurrentSuiteMask;
    }
    else
        *ScoreSuiteMask = SuiteMask;

    if (Fields[6] && *Fields[6])
    {
        DWORD BuildNumber;
        LPWSTR End;

        BuildNumber = strtoulW(Fields[6], &End, 10);
        if (End == Fields[6] || *End != UNICODE_NULL || !Fields[2] || !*Fields[2])
        {
            TRACE("Wrong BuildNumber ('%s')\n", debugstr_w(Fields[6]));
            goto cleanup;
        }
        if (OsVersionInfo.dwBuildNumber < BuildNumber)
        {
            TRACE("Mismatch on build number (%lu and %lu)\n", BuildNumber, OsVersionInfo.dwBuildNumber);
            goto cleanup;
        }
        *ScoreBuildNumber = OsVersionInfo.dwBuildNumber - BuildNumber;
    }

    ret = TRUE;

cleanup:
    MyFree(Section);
    return ret;
}

static BOOL
CheckSectionValid(
    IN LPCWSTR SectionName,
    IN PSP_ALTPLATFORM_INFO PlatformInfo,
    IN BYTE ProductType,
    IN WORD SuiteMask,
    OUT PDWORD ScorePlatform,
    OUT PDWORD ScoreMajorVersion,
    OUT PDWORD ScoreMinorVersion,
    OUT PDWORD ScoreProductType,
    OUT PDWORD ScoreSuiteMask)
{
    DWORD ScoreBuildNumber;

    return CheckSectionValidEx(SectionName, PlatformInfo, ProductType, SuiteMask,
                               ScorePlatform, ScoreMajorVersion, ScoreMinorVersion,
                               ScoreProductType, ScoreSuiteMask, &ScoreBuildNumber);
}

static BOOL
GetSectionCallback(
    IN LPCWSTR SectionName,
    IN PVOID Context)
{
    struct GetSectionCallbackInfo *info = Context;
    DWORD Score1, Score2, Score3, Score4, Score5, Score6;
    BOOL ret;

    if (SectionName[info->PrefixLength] != '.')
        return TRUE;

    ret = CheckSectionValidEx(
        &SectionName[info->PrefixLength],
        info->PlatformInfo,
        info->ProductType,
        info->SuiteMask,
        &Score1, &Score2, &Score3, &Score4, &Score5, &Score6);
    if (!ret)
    {
        TRACE("Section %s not compatible\n", debugstr_w(SectionName));
        return TRUE;
    }
    if (Score1 > info->BestScore1) goto done;
    if (Score1 < info->BestScore1) goto bettersection;
    if (Score2 > info->BestScore2) goto done;
    if (Score2 < info->BestScore2) goto bettersection;
    if (Score3 > info->BestScore3) goto done;
    if (Score3 < info->BestScore3) goto bettersection;
    if (Score6 > info->BestScore6) goto done;
    if (Score6 < info->BestScore6) goto bettersection;
    if (Score4 > info->BestScore4) goto done;
    if (Score4 < info->BestScore4) goto bettersection;
    if (Score5 > info->BestScore5) goto done;
    if (Score5 < info->BestScore5) goto bettersection;
    goto done;

bettersection:
    strcpyW(info->BestSection, SectionName);
    info->BestScore1 = Score1;
    info->BestScore2 = Score2;
    info->BestScore3 = Score3;
    info->BestScore4 = Score4;
    info->BestScore5 = Score5;
    info->BestScore6 = Score6;

done:
    return TRUE;
}

static BOOL CALLBACK
InitCurrentPlatform(
    IN PINIT_ONCE InitOnce,
    IN PVOID Parameter,
    OUT PVOID *Context)
{
    SYSTEM_INFO SystemInfo;

    UNREFERENCED_PARAMETER(InitOnce);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    GetSystemInfo(&SystemInfo);
    CurrentPlatform.Platform = OsVersionInfo.dwPlatformId;
    CurrentPlatform.MajorVersion = OsVersionInfo.dwMajorVersion;
    CurrentPlatform.MinorVersion = OsVersionInfo.dwMinorVersion;
    CurrentPlatform.ProcessorArchitecture = SystemInfo.wProcessorArchitecture;
    CurrentPlatform.Reserved = 0;
    CurrentProductType = OsVersionInfo.wProductType;
    CurrentSuiteMask = OsVersionInfo.wSuiteMask;
    CurrentPlatform.cbSize = sizeof(CurrentPlatform);
    return TRUE;
}

BOOL
SETUPAPI_IsTargetOSVersionCompatible(
    IN PCWSTR TargetOSVersion)
{
    WCHAR Extension[LINE_LEN + 1];
    DWORD Score1, Score2, Score3, Score4, Score5;

    if (!InitOnceExecuteOnce(&CurrentPlatformInitOnce, InitCurrentPlatform, NULL, NULL))
        return FALSE;

    Extension[0] = '.';
    lstrcpynW(&Extension[1], TargetOSVersion, sizeof(Extension) / sizeof(Extension[0]) - 1);
    return CheckSectionValid(Extension, &CurrentPlatform, CurrentProductType, CurrentSuiteMask,
                             &Score1, &Score2, &Score3, &Score4, &Score5);
}

/***********************************************************************
 *		SetupDiGetActualSectionToInstallExW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetActualSectionToInstallExW(
    IN HINF InfHandle,
    IN PCWSTR InfSectionName,
    IN PSP_ALTPLATFORM_INFO AlternatePlatformInfo OPTIONAL,
    OUT PWSTR InfSectionWithExt OPTIONAL,
    IN DWORD InfSectionWithExtSize,
    OUT PDWORD RequiredSize OPTIONAL,
    OUT PWSTR* Extension OPTIONAL,
    IN PVOID Reserved)
{
    BOOL ret = FALSE;

    TRACE("%s(%p %s %p %p %lu %p %p %p)\n", __FUNCTION__, InfHandle, debugstr_w(InfSectionName),
        AlternatePlatformInfo, InfSectionWithExt, InfSectionWithExtSize,
        RequiredSize, Extension, Reserved);

    if (!InfHandle || InfHandle == (HINF)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (!InfSectionName)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (AlternatePlatformInfo && AlternatePlatformInfo->cbSize != sizeof(SP_ALTPLATFORM_INFO))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (Reserved != NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else
    {
        PSP_ALTPLATFORM_INFO pPlatformInfo = &CurrentPlatform;
        struct GetSectionCallbackInfo CallbackInfo;
        DWORD dwFullLength;
        BYTE ProductType;
        WORD SuiteMask;

        /* Fill platform info if needed */
        if (AlternatePlatformInfo)
        {
            pPlatformInfo = AlternatePlatformInfo;
            ProductType = 0;
            SuiteMask = 0;
        }
        else
        {
            if (!InitOnceExecuteOnce(&CurrentPlatformInitOnce, InitCurrentPlatform, NULL, NULL))
            {
                SetLastError(ERROR_GEN_FAILURE);
                goto done;
            }
            ProductType = CurrentProductType;
            SuiteMask = CurrentSuiteMask;
        }

        CallbackInfo.PlatformInfo = pPlatformInfo;
        CallbackInfo.ProductType = ProductType;
        CallbackInfo.SuiteMask = SuiteMask;
        CallbackInfo.PrefixLength = strlenW(InfSectionName);
        CallbackInfo.BestScore1 = ULONG_MAX;
        CallbackInfo.BestScore2 = ULONG_MAX;
        CallbackInfo.BestScore3 = ULONG_MAX;
        CallbackInfo.BestScore4 = ULONG_MAX;
        CallbackInfo.BestScore5 = ULONG_MAX;
        CallbackInfo.BestScore6 = ULONG_MAX;
        strcpyW(CallbackInfo.BestSection, InfSectionName);
        TRACE("EnumerateSectionsStartingWith(InfSectionName = %S)\n", InfSectionName);
        if (!EnumerateSectionsStartingWith(
            InfHandle,
            InfSectionName,
            GetSectionCallback,
            &CallbackInfo))
        {
            SetLastError(ERROR_GEN_FAILURE);
            goto done;
        }
        TRACE("CallbackInfo.BestSection = %S\n", CallbackInfo.BestSection);

        dwFullLength = lstrlenW(CallbackInfo.BestSection);
        if (RequiredSize != NULL)
            *RequiredSize = dwFullLength + 1;

        if (InfSectionWithExt)
        {
            if (InfSectionWithExtSize < dwFullLength + 1)
            {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                goto done;
            }
            strcpyW(InfSectionWithExt, CallbackInfo.BestSection);
            if (Extension)
            {
                DWORD dwLength = lstrlenW(InfSectionName);
                *Extension = (dwLength == dwFullLength) ? NULL : &InfSectionWithExt[dwLength];
            }
        }

        ret = TRUE;
    }

done:
    TRACE("Returning %d\n", ret);
    return ret;
}


BOOL
CreateDeviceInfo(
    IN struct DeviceInfoSet *list,
    IN LPCWSTR InstancePath,
    IN LPCGUID pClassGuid,
    OUT struct DeviceInfo **pDeviceInfo)
{
    DWORD size;
    CONFIGRET cr;
    struct DeviceInfo *deviceInfo;

    *pDeviceInfo = NULL;

    size = FIELD_OFFSET(struct DeviceInfo, Data) + (strlenW(InstancePath) + 1) * sizeof(WCHAR);
    deviceInfo = HeapAlloc(GetProcessHeap(), 0, size);
    if (!deviceInfo)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    ZeroMemory(deviceInfo, size);

    /* InstancePath came from the Enum or DeviceClasses registry.  Avoid the
     * redundant PlugPlay RPC validation so read-only callers, including
     * browser audio sandboxes, can enumerate device interfaces. */
    cr = CM_Locate_DevNode_ExW(&deviceInfo->dnDevInst,
                               (DEVINSTID_W)InstancePath,
                               CM_LOCATE_DEVNODE_PHANTOM |
                               CM_LOCATE_DEVNODE_NOVALIDATION,
                               list->hMachine);
    if (cr != CR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, deviceInfo);
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    deviceInfo->set = list;
    deviceInfo->InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
    strcpyW(deviceInfo->Data, InstancePath);
    _wcsupr(deviceInfo->Data);
    deviceInfo->instanceId = deviceInfo->Data;
    deviceInfo->UniqueId = strrchrW(deviceInfo->Data, '\\');
    deviceInfo->DeviceDescription = NULL;
    memcpy(&deviceInfo->ClassGuid, pClassGuid, sizeof(GUID));
    deviceInfo->CreationFlags = 0;
    InitializeListHead(&deviceInfo->DriverListHead);
    InitializeListHead(&deviceInfo->InterfaceListHead);

    *pDeviceInfo = deviceInfo;
    return TRUE;
}


static BOOL
DestroyClassInstallParams(struct ClassInstallParams* installParams)
{
    HeapFree(GetProcessHeap(), 0, installParams->PropChangeParams);
    HeapFree(GetProcessHeap(), 0, installParams->AddPropertyPageData);
    HeapFree(GetProcessHeap(), 0, installParams->DetectDeviceParams);
    HeapFree(GetProcessHeap(), 0, installParams->RemoveDeviceParams);
    return TRUE;
}

static BOOL
DestroyDeviceInfo(struct DeviceInfo *deviceInfo)
{
    PLIST_ENTRY ListEntry;
    struct DriverInfoElement *driverInfo;
    struct DeviceInterface *deviceInterface;

    while (!IsListEmpty(&deviceInfo->DriverListHead))
    {
        ListEntry = RemoveHeadList(&deviceInfo->DriverListHead);
        driverInfo = CONTAINING_RECORD(ListEntry, struct DriverInfoElement, ListEntry);
        if (!DestroyDriverInfoElement(driverInfo))
            return FALSE;
    }
    while (!IsListEmpty(&deviceInfo->InterfaceListHead))
    {
        ListEntry = RemoveHeadList(&deviceInfo->InterfaceListHead);
        deviceInterface = CONTAINING_RECORD(ListEntry, struct DeviceInterface, ListEntry);
        if (!DestroyDeviceInterface(deviceInterface))
            return FALSE;
    }
    DestroyClassInstallParams(&deviceInfo->ClassInstallParams);
    if (deviceInfo->hmodDevicePropPageProvider)
        FreeLibrary(deviceInfo->hmodDevicePropPageProvider);
    if (deviceInfo->Phantom && deviceInfo->dnDevInst)
        CM_Uninstall_DevNode_Ex(deviceInfo->dnDevInst, 0, deviceInfo->set->hMachine);
    return HeapFree(GetProcessHeap(), 0, deviceInfo);
}

static BOOL
DestroyDeviceInfoSet(struct DeviceInfoSet* list)
{
    PLIST_ENTRY ListEntry;
    struct DeviceInfo *deviceInfo;
    SP_DEVINFO_DATA DevInfoData;

    for (ListEntry = list->ListHead.Flink; ListEntry != &list->ListHead; ListEntry = ListEntry->Flink)
    {
        deviceInfo = CONTAINING_RECORD(ListEntry, struct DeviceInfo, ListEntry);
        if (!deviceInfo->InstallersCalled)
            continue;
        DevInfoData.cbSize = sizeof(SP_DEVINFO_DATA);
        DevInfoData.ClassGuid = deviceInfo->ClassGuid;
        DevInfoData.DevInst = deviceInfo->dnDevInst;
        DevInfoData.Reserved = (ULONG_PTR)deviceInfo;
        SetupDiCallClassInstaller(DIF_DESTROYPRIVATEDATA, (HDEVINFO)list, &DevInfoData);
    }

    while (!IsListEmpty(&list->ListHead))
    {
        ListEntry = RemoveHeadList(&list->ListHead);
        deviceInfo = CONTAINING_RECORD(ListEntry, struct DeviceInfo, ListEntry);
        if (!DestroyDeviceInfo(deviceInfo))
            return FALSE;
    }
    if (list->HKLM != HKEY_LOCAL_MACHINE)
        RegCloseKey(list->HKLM);
    CM_Disconnect_Machine(list->hMachine);
    DestroyClassInstallParams(&list->ClassInstallParams);
    if (list->hmodClassPropPageProvider)
        FreeLibrary(list->hmodClassPropPageProvider);
    return HeapFree(GetProcessHeap(), 0, list);
}

/***********************************************************************
 *              SetupDiBuildClassInfoList  (SETUPAPI.@)
 *
 * Returns a list of setup class GUIDs that identify the classes
 * that are installed on a local machine.
 *
 * PARAMS
 *   Flags [I] control exclusion of classes from the list.
 *   ClassGuidList [O] pointer to a GUID-typed array that receives a list of setup class GUIDs.
 *   ClassGuidListSize [I] The number of GUIDs in the array (ClassGuidList).
 *   RequiredSize [O] pointer, which receives the number of GUIDs that are returned.
 *
 * RETURNS
 *   Success: TRUE.
 *   Failure: FALSE.
 */
BOOL WINAPI SetupDiBuildClassInfoList(
        DWORD Flags,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize)
{
    TRACE("\n");
    return SetupDiBuildClassInfoListExW(Flags, ClassGuidList,
                                        ClassGuidListSize, RequiredSize,
                                        NULL, NULL);
}

/***********************************************************************
 *              SetupDiBuildClassInfoListExA  (SETUPAPI.@)
 *
 * Returns a list of setup class GUIDs that identify the classes
 * that are installed on a local or remote machine.
 *
 * PARAMS
 *   Flags [I] control exclusion of classes from the list.
 *   ClassGuidList [O] pointer to a GUID-typed array that receives a list of setup class GUIDs.
 *   ClassGuidListSize [I] The number of GUIDs in the array (ClassGuidList).
 *   RequiredSize [O] pointer, which receives the number of GUIDs that are returned.
 *   MachineName [I] name of a remote machine.
 *   Reserved [I] must be NULL.
 *
 * RETURNS
 *   Success: TRUE.
 *   Failure: FALSE.
 */
BOOL WINAPI SetupDiBuildClassInfoListExA(
        DWORD Flags,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize,
        LPCSTR MachineName,
        PVOID Reserved)
{
    LPWSTR MachineNameW = NULL;
    BOOL bResult;

    TRACE("%s(0x%lx %p %lu %p %s %p)\n", __FUNCTION__, Flags, ClassGuidList,
        ClassGuidListSize, RequiredSize, debugstr_a(MachineName), Reserved);

    if (MachineName)
    {
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
        if (MachineNameW == NULL) return FALSE;
    }

    bResult = SetupDiBuildClassInfoListExW(Flags, ClassGuidList,
                                           ClassGuidListSize, RequiredSize,
                                           MachineNameW, Reserved);

    MyFree(MachineNameW);

    return bResult;
}

/***********************************************************************
 *              SetupDiBuildClassInfoListExW  (SETUPAPI.@)
 *
 * Returns a list of setup class GUIDs that identify the classes
 * that are installed on a local or remote machine.
 *
 * PARAMS
 *   Flags [I] control exclusion of classes from the list.
 *   ClassGuidList [O] pointer to a GUID-typed array that receives a list of setup class GUIDs.
 *   ClassGuidListSize [I] The number of GUIDs in the array (ClassGuidList).
 *   RequiredSize [O] pointer, which receives the number of GUIDs that are returned.
 *   MachineName [I] name of a remote machine.
 *   Reserved [I] must be NULL.
 *
 * RETURNS
 *   Success: TRUE.
 *   Failure: FALSE.
 */
BOOL WINAPI SetupDiBuildClassInfoListExW(
        DWORD Flags,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize,
        LPCWSTR MachineName,
        PVOID Reserved)
{
    GUID CurrentClassGuid;
    HKEY hClassKey;
    DWORD dwIndex;
    DWORD dwGuidListIndex = 0;
    HMACHINE hMachine = NULL;
    CONFIGRET cr;

    TRACE("%s(0x%lx %p %lu %p %s %p)\n", __FUNCTION__, Flags, ClassGuidList,
        ClassGuidListSize, RequiredSize, debugstr_w(MachineName), Reserved);

    if (!RequiredSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    else if (!ClassGuidList && ClassGuidListSize > 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (MachineName)
    {
        cr = CM_Connect_MachineW(MachineName, &hMachine);
        if (cr != CR_SUCCESS)
        {
            SetLastError(GetErrorCodeFromCrCode(cr));
            return FALSE;
        }
    }

    for (dwIndex = 0; ; dwIndex++)
    {
        cr = CM_Enumerate_Classes_Ex(dwIndex,
                                     &CurrentClassGuid,
                                     0,
                                     hMachine);
        if (cr == CR_SUCCESS)
        {
            TRACE("Guid: %s\n", debugstr_guid(&CurrentClassGuid));
            if (CM_Open_Class_Key_ExW(&CurrentClassGuid,
                                       NULL,
                                       KEY_QUERY_VALUE,
                                       RegDisposition_OpenExisting,
                                       &hClassKey,
                                       CM_OPEN_CLASS_KEY_INSTALLER,
                                       hMachine) != CR_SUCCESS)
            {
                SetLastError(GetErrorCodeFromCrCode(cr));
                if (hMachine)
                    CM_Disconnect_Machine(hMachine);
                return FALSE;
            }

            if (!RegQueryValueExW(hClassKey,
                                  REGSTR_VAL_NOUSECLASS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  NULL))
            {
                TRACE("'NoUseClass' value found!\n");
                RegCloseKey(hClassKey);
                continue;
            }

            if ((Flags & DIBCI_NOINSTALLCLASS) &&
                (!RegQueryValueExW(hClassKey,
                                   REGSTR_VAL_NOINSTALLCLASS,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL)))
            {
                TRACE("'NoInstallClass' value found!\n");
                RegCloseKey(hClassKey);
                continue;
            }

            if ((Flags & DIBCI_NODISPLAYCLASS) &&
                (!RegQueryValueExW(hClassKey,
                                   REGSTR_VAL_NODISPLAYCLASS,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL)))
            {
                TRACE("'NoDisplayClass' value found!\n");
                RegCloseKey(hClassKey);
                continue;
            }

            RegCloseKey(hClassKey);

            if (dwGuidListIndex < ClassGuidListSize)
            {
                ClassGuidList[dwGuidListIndex] = CurrentClassGuid;
            }

            dwGuidListIndex++;
        }

        if (cr != ERROR_SUCCESS)
            break;
    }

    if (hMachine)
        CM_Disconnect_Machine(hMachine);

    if (RequiredSize != NULL)
        *RequiredSize = dwGuidListIndex;

    if (ClassGuidListSize < dwGuidListIndex)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    return TRUE;
}

/***********************************************************************
 *		SetupDiClassGuidsFromNameA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassGuidsFromNameA(
        LPCSTR ClassName,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize)
{
    return SetupDiClassGuidsFromNameExA(ClassName, ClassGuidList,
                                        ClassGuidListSize, RequiredSize,
                                        NULL, NULL);
}

/***********************************************************************
 *		SetupDiClassGuidsFromNameW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassGuidsFromNameW(
        LPCWSTR ClassName,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize)
{
    return SetupDiClassGuidsFromNameExW(ClassName, ClassGuidList,
                                        ClassGuidListSize, RequiredSize,
                                        NULL, NULL);
}

/***********************************************************************
 *		SetupDiClassGuidsFromNameExA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassGuidsFromNameExA(
        LPCSTR ClassName,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize,
        LPCSTR MachineName,
        PVOID Reserved)
{
    LPWSTR ClassNameW = NULL;
    LPWSTR MachineNameW = NULL;
    BOOL bResult;

    TRACE("%s(%s %p %lu %p %s %p)\n", __FUNCTION__, debugstr_a(ClassName), ClassGuidList,
        ClassGuidListSize, RequiredSize, debugstr_a(MachineName), Reserved);

    if (!ClassName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ClassNameW = pSetupMultiByteToUnicode(ClassName, CP_ACP);
    if (ClassNameW == NULL)
        return FALSE;

    if (MachineName)
    {
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
        if (MachineNameW == NULL)
        {
            MyFree(ClassNameW);
            return FALSE;
        }
    }

    bResult = SetupDiClassGuidsFromNameExW(ClassNameW, ClassGuidList,
                                           ClassGuidListSize, RequiredSize,
                                           MachineNameW, Reserved);

    MyFree(MachineNameW);
    MyFree(ClassNameW);

    return bResult;
}

/***********************************************************************
 *		SetupDiClassGuidsFromNameExW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassGuidsFromNameExW(
        LPCWSTR ClassName,
        LPGUID ClassGuidList,
        DWORD ClassGuidListSize,
        PDWORD RequiredSize,
        LPCWSTR MachineName,
        PVOID Reserved)
{
    WCHAR szKeyName[40];
    WCHAR szClassName[MAX_CLASS_NAME_LEN];
    HKEY hClassesKey;
    HKEY hClassKey;
    DWORD dwLength;
    DWORD dwIndex;
    LONG lError;
    DWORD dwGuidListIndex = 0;

    TRACE("%s(%s %p %lu %p %s %p)\n", __FUNCTION__, debugstr_w(ClassName), ClassGuidList,
        ClassGuidListSize, RequiredSize, debugstr_w(MachineName), Reserved);

    if (!ClassName || !RequiredSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!ClassGuidList && ClassGuidListSize > 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *RequiredSize = 0;

    hClassesKey = SetupDiOpenClassRegKeyExW(NULL,
                                            KEY_ENUMERATE_SUB_KEYS,
                                            DIOCR_INSTALLER,
                                            MachineName,
                                            Reserved);
    if (hClassesKey == INVALID_HANDLE_VALUE)
    {
        return FALSE;
    }

    for (dwIndex = 0; ; dwIndex++)
    {
        dwLength = 40;
        lError = RegEnumKeyExW(hClassesKey,
                               dwIndex,
                               szKeyName,
                               &dwLength,
                               NULL,
                               NULL,
                               NULL,
                               NULL);
        TRACE("RegEnumKeyExW() returns %d\n", lError);
        if (lError == ERROR_SUCCESS || lError == ERROR_MORE_DATA)
        {
            TRACE("Key name: %p\n", szKeyName);

            if (RegOpenKeyExW(hClassesKey,
                              szKeyName,
                              0,
                              KEY_QUERY_VALUE,
                              &hClassKey))
            {
                RegCloseKey(hClassesKey);
                return FALSE;
            }

            dwLength = MAX_CLASS_NAME_LEN * sizeof(WCHAR);
            if (!RegQueryValueExW(hClassKey,
                                  REGSTR_VAL_CLASS,
                                  NULL,
                                  NULL,
                                  (LPBYTE)szClassName,
                                  &dwLength))
            {
                TRACE("Class name: %p\n", szClassName);

                if (strcmpiW(szClassName, ClassName) == 0)
                {
                    TRACE("Found matching class name\n");

                    TRACE("Guid: %p\n", szKeyName);
                    if (dwGuidListIndex < ClassGuidListSize)
                    {
                        if (szKeyName[0] == '{' && szKeyName[37] == '}')
                        {
                            szKeyName[37] = 0;
                        }
                        TRACE("Guid: %p\n", &szKeyName[1]);

                        UuidFromStringW(&szKeyName[1],
                                        &ClassGuidList[dwGuidListIndex]);
                    }

                    dwGuidListIndex++;
                }
            }

            RegCloseKey(hClassKey);
        }

        if (lError != ERROR_SUCCESS)
            break;
    }

    RegCloseKey(hClassesKey);

    if (RequiredSize != NULL)
        *RequiredSize = dwGuidListIndex;

    if (ClassGuidListSize < dwGuidListIndex)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    return TRUE;
}

/***********************************************************************
 *              SetupDiClassNameFromGuidA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassNameFromGuidA(
        const GUID* ClassGuid,
        PSTR ClassName,
        DWORD ClassNameSize,
        PDWORD RequiredSize)
{
    return SetupDiClassNameFromGuidExA(ClassGuid, ClassName,
                                       ClassNameSize, RequiredSize,
                                       NULL, NULL);
}

/***********************************************************************
 *              SetupDiClassNameFromGuidW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassNameFromGuidW(
        const GUID* ClassGuid,
        PWSTR ClassName,
        DWORD ClassNameSize,
        PDWORD RequiredSize)
{
    return SetupDiClassNameFromGuidExW(ClassGuid, ClassName,
                                       ClassNameSize, RequiredSize,
                                       NULL, NULL);
}

/***********************************************************************
 *              SetupDiClassNameFromGuidExA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassNameFromGuidExA(
        const GUID* ClassGuid,
        PSTR ClassName,
        DWORD ClassNameSize,
        PDWORD RequiredSize,
        PCSTR MachineName,
        PVOID Reserved)
{
    WCHAR ClassNameW[MAX_CLASS_NAME_LEN];
    LPWSTR MachineNameW = NULL;
    BOOL ret;

    if (MachineName)
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
    ret = SetupDiClassNameFromGuidExW(ClassGuid, ClassNameW, MAX_CLASS_NAME_LEN,
                                      RequiredSize, MachineNameW, Reserved);
    if (ret)
    {
        int len = WideCharToMultiByte(CP_ACP, 0, ClassNameW, -1, ClassName,
                                      ClassNameSize, NULL, NULL);
        if (len == 0 || len > ClassNameSize)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            ret = FALSE;
        }
    }
    MyFree(MachineNameW);
    return ret;
}

/***********************************************************************
 *		SetupDiClassNameFromGuidExW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiClassNameFromGuidExW(
        const GUID* ClassGuid,
        PWSTR ClassName,
        DWORD ClassNameSize,
        PDWORD RequiredSize,
        PCWSTR MachineName,
        PVOID Reserved)
{
    HKEY hKey;
    DWORD dwLength;
    DWORD dwRegType;
    LONG rc;
    PWSTR Buffer;

    TRACE("%s(%s %p %lu %p %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), ClassName,
        ClassNameSize, RequiredSize, debugstr_w(MachineName), Reserved);

    /* Make sure there's a GUID */
    if (ClassGuid == NULL)
    {
        SetLastError(ERROR_INVALID_CLASS);  /* On Vista: ERROR_INVALID_USER_BUFFER */
        return FALSE;
    }

    /* Make sure there's a real buffer when there's a size */
    if ((ClassNameSize > 0) && (ClassName == NULL))
    {
        SetLastError(ERROR_INVALID_PARAMETER);  /* On Vista: ERROR_INVALID_USER_BUFFER */
        return FALSE;
    }

    /* Open the key for the GUID */
    hKey = SetupDiOpenClassRegKeyExW(ClassGuid, KEY_QUERY_VALUE, DIOCR_INSTALLER, MachineName, Reserved);

    if (hKey == INVALID_HANDLE_VALUE)
        return FALSE;

    /* Retrieve the class name data and close the key */
    rc = QueryRegistryValue(hKey, REGSTR_VAL_CLASS, (LPBYTE *) &Buffer, &dwRegType, &dwLength);
    RegCloseKey(hKey);

    /* Make sure we got the data */
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }

    /* Make sure the data is a string */
    if (dwRegType != REG_SZ)
    {
        MyFree(Buffer);
        SetLastError(ERROR_GEN_FAILURE);
        return FALSE;
    }

    /* Determine the length of the class name */
    dwLength /= sizeof(WCHAR);

    if ((dwLength == 0) || (Buffer[dwLength - 1] != UNICODE_NULL))
        /* Count the null-terminator */
        dwLength++;

    /* Inform the caller about the class name */
    if ((ClassName != NULL) && (dwLength <= ClassNameSize))
    {
        memcpy(ClassName, Buffer, (dwLength - 1) * sizeof(WCHAR));
        ClassName[dwLength - 1] = UNICODE_NULL;
    }

    /* Inform the caller about the required size */
    if (RequiredSize != NULL)
        *RequiredSize = dwLength;

    /* Clean up the buffer */
    MyFree(Buffer);

    /* Make sure the buffer was large enough */
    if ((ClassName == NULL) || (dwLength > ClassNameSize))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    return TRUE;
}

/***********************************************************************
 *		SetupDiCreateDeviceInfoList (SETUPAPI.@)
 */
HDEVINFO WINAPI
SetupDiCreateDeviceInfoList(const GUID *ClassGuid,
        HWND hwndParent)
{
    return SetupDiCreateDeviceInfoListExW(ClassGuid, hwndParent, NULL, NULL);
}

/***********************************************************************
 *		SetupDiCreateDeviceInfoListExA (SETUPAPI.@)
 */
HDEVINFO WINAPI
SetupDiCreateDeviceInfoListExA(const GUID *ClassGuid,
        HWND hwndParent,
        PCSTR MachineName,
        PVOID Reserved)
{
    LPWSTR MachineNameW = NULL;
    HDEVINFO hDevInfo;

    TRACE("%s(%s %p %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), hwndParent,
      debugstr_a(MachineName), Reserved);

    if (MachineName)
    {
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
        if (MachineNameW == NULL)
            return INVALID_HANDLE_VALUE;
    }

    hDevInfo = SetupDiCreateDeviceInfoListExW(ClassGuid, hwndParent,
                                              MachineNameW, Reserved);

    MyFree(MachineNameW);

    return hDevInfo;
}

/***********************************************************************
 *		SetupDiCreateDeviceInfoListExW (SETUPAPI.@)
 *
 * Create an empty DeviceInfoSet list.
 *
 * PARAMS
 *   ClassGuid [I] if not NULL only devices with GUID ClassGuid are associated
 *                 with this list.
 *   hwndParent [I] hwnd needed for interface related actions.
 *   MachineName [I] name of machine to create emtpy DeviceInfoSet list, if NULL
 *                   local registry will be used.
 *   Reserved [I] must be NULL
 *
 * RETURNS
 *   Success: empty list.
 *   Failure: INVALID_HANDLE_VALUE.
 */
HDEVINFO WINAPI
SetupDiCreateDeviceInfoListExW(const GUID *ClassGuid,
        HWND hwndParent,
        PCWSTR MachineName,
        PVOID Reserved)
{
    struct DeviceInfoSet *list = NULL;
    LPWSTR MachineNameData;
    DWORD size = FIELD_OFFSET(struct DeviceInfoSet, szData);
    DWORD rc;
    CONFIGRET cr;
    HDEVINFO ret = INVALID_HANDLE_VALUE;

    TRACE("%s(%s %p %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), hwndParent,
      debugstr_w(MachineName), Reserved);

    if (MachineName != NULL)
    {
        SIZE_T len = strlenW(MachineName);
        if (len >= SP_MAX_MACHINENAME_LENGTH - 4)
        {
            SetLastError(ERROR_INVALID_MACHINENAME);
            goto cleanup;
        }
        if(len > 0)
            size += (len + 3) * sizeof(WCHAR);
        else
            MachineName = NULL;
    }

    if (Reserved != NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    list = MyMalloc(size);
    if (!list)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }
    ZeroMemory(list, FIELD_OFFSET(struct DeviceInfoSet, szData));

    list->magic = SETUP_DEVICE_INFO_SET_MAGIC;
    memcpy(&list->ClassGuid,
            ClassGuid ? ClassGuid : &GUID_NULL,
            sizeof(list->ClassGuid));
    list->InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
    list->InstallParams.Flags |= DI_CLASSINSTALLPARAMS;
    list->InstallParams.hwndParent = hwndParent;
    if (MachineName)
    {
        rc = RegConnectRegistryW(MachineName, HKEY_LOCAL_MACHINE, &list->HKLM);
        if (rc != ERROR_SUCCESS)
        {
            SetLastError(ERROR_INVALID_MACHINENAME);
            goto cleanup;
        }

        MachineNameData = (LPWSTR)((ULONG_PTR)list + FIELD_OFFSET(struct DeviceInfoSet, szData));
        MachineNameData[0] = MachineNameData[1] = '\\';
        strcpyW(MachineNameData + 2, MachineName);
        list->MachineName = MachineNameData;
    }
    else
    {
        list->HKLM = HKEY_LOCAL_MACHINE;
        list->MachineName = NULL;
    }
    cr = CM_Connect_MachineW(list->MachineName, &list->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        goto cleanup;
    }
    InitializeListHead(&list->DriverListHead);
    InitializeListHead(&list->ListHead);

    return (HDEVINFO)list;

cleanup:
    if (ret == INVALID_HANDLE_VALUE)
    {
        if (list)
        {
            if (list->HKLM != NULL && list->HKLM != HKEY_LOCAL_MACHINE)
                RegCloseKey(list->HKLM);
            MyFree(list);
        }
    }
    return ret;
}

/***********************************************************************
 *              SetupDiCreateDevRegKeyA (SETUPAPI.@)
 */
HKEY WINAPI SetupDiCreateDevRegKeyA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Scope,
        DWORD HwProfile,
        DWORD KeyType,
        HINF InfHandle,
        PCSTR InfSectionName)
{
    PWSTR InfSectionNameW = NULL;
    HKEY key;

    TRACE("%s(%p %p %d %d %d %p %s)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, Scope,
            HwProfile, KeyType, InfHandle, debugstr_a(InfSectionName));

    if (InfHandle)
    {
        if (!InfSectionName)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return INVALID_HANDLE_VALUE;
        }
        else
        {
            InfSectionNameW = pSetupMultiByteToUnicode(InfSectionName, CP_ACP);
            if (InfSectionNameW == NULL) return INVALID_HANDLE_VALUE;
        }
    }
    key = SetupDiCreateDevRegKeyW(DeviceInfoSet, DeviceInfoData, Scope,
            HwProfile, KeyType, InfHandle, InfSectionNameW);
    MyFree(InfSectionNameW);
    return key;
}

/***********************************************************************
 *              SetupDiRemoveDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiRemoveDevice(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *Set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *Device;
    PLIST_ENTRY ListEntry;
    CONFIGRET cr;
    PNP_VETO_TYPE VetoType;
    WCHAR VetoName[MAX_PATH];

    if (!Set || DeviceInfoSet == INVALID_HANDLE_VALUE || Set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(*DeviceInfoData) || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Device = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (Device->set != Set || !Device->dnDevInst)
    {
        SetLastError(ERROR_NO_SUCH_DEVINST);
        return FALSE;
    }
    if (!pSetupIsUserAdmin())
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    cr = CM_Query_And_Remove_SubTree_ExW(Device->dnDevInst, &VetoType, VetoName,
                                       ARRAYSIZE(VetoName), CM_REMOVE_UI_NOT_OK, Set->hMachine);
    if (cr == CR_REMOVE_VETOED)
        Device->InstallParams.Flags |= DI_NEEDREBOOT;
    else if (cr != CR_SUCCESS && cr != CR_NO_SUCH_DEVNODE)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }
    cr = CM_Uninstall_DevNode_Ex(Device->dnDevInst, 0, Set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }
    for (ListEntry = Device->InterfaceListHead.Flink; ListEntry != &Device->InterfaceListHead; ListEntry = ListEntry->Flink)
        CONTAINING_RECORD(ListEntry, struct DeviceInterface, ListEntry)->Flags |= SPINT_REMOVED;
    Device->dnDevInst = 0;
    DeviceInfoData->DevInst = 0;
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

static HKEY
OpenHardwareProfileKey(
    IN HKEY HKLM,
    IN DWORD HwProfile,
    IN DWORD samDesired);

/***********************************************************************
 *              SetupDiCreateDevRegKeyW (SETUPAPI.@)
 */
HKEY WINAPI SetupDiCreateDevRegKeyW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Scope,
        DWORD HwProfile,
        DWORD KeyType,
        HINF InfHandle,
        PCWSTR InfSectionName)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;
    HKEY key = INVALID_HANDLE_VALUE;
    DWORD rc;
    HKEY hHWProfileKey = INVALID_HANDLE_VALUE;
    HKEY hKey = NULL;
    HKEY RootKey;

    TRACE("%s(%p %p %lu %lu %lu %p %s)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, Scope,
            HwProfile, KeyType, InfHandle, debugstr_w(InfSectionName));

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (Scope != DICS_FLAG_GLOBAL && Scope != DICS_FLAG_CONFIGSPECIFIC)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return INVALID_HANDLE_VALUE;
    }
    if (KeyType != DIREG_DEV && KeyType != DIREG_DRV)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return INVALID_HANDLE_VALUE;
    }
    if (InfHandle && !InfSectionName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (!InfHandle && InfSectionName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;

        if (Scope == DICS_FLAG_GLOBAL)
            RootKey = set->HKLM;
        else /* Scope == DICS_FLAG_CONFIGSPECIFIC */
        {
            hHWProfileKey = OpenHardwareProfileKey(set->HKLM, HwProfile, KEY_CREATE_SUB_KEY);
            if (hHWProfileKey == INVALID_HANDLE_VALUE)
                goto cleanup;
            RootKey = hHWProfileKey;
        }

        if (KeyType == DIREG_DEV)
        {
            hKey = SETUPDI_CreateDevKey(RootKey, deviceInfo, KEY_READ | KEY_WRITE);
            if (hKey == INVALID_HANDLE_VALUE)
                goto cleanup;

            if (Scope == DICS_FLAG_GLOBAL)
            {
                HKEY hTempKey = hKey;

                rc = RegCreateKeyExW(hTempKey,
                                     L"Device Parameters",
                                     0,
                                     NULL,
                                     REG_OPTION_NON_VOLATILE,
                                     KEY_READ | KEY_WRITE,
                                     NULL,
                                     &hKey,
                                     NULL);
                if (rc == ERROR_SUCCESS)
                    RegCloseKey(hTempKey);
            }
        }
        else /* KeyType == DIREG_DRV */
        {
            hKey = SETUPDI_CreateDrvKey(RootKey, deviceInfo, (UUID*)&DeviceInfoData->ClassGuid, KEY_READ | KEY_WRITE);
            if (hKey == INVALID_HANDLE_VALUE)
                goto cleanup;
        }

        /* Do installation of the specified section */
        if (InfHandle)
        {
            FIXME("Need to install section %s in file %p\n",
                debugstr_w(InfSectionName), InfHandle);
        }
        key = hKey;

cleanup:
        if (hHWProfileKey != INVALID_HANDLE_VALUE)
            RegCloseKey(hHWProfileKey);
        if (hKey != NULL && hKey != key)
            RegCloseKey(hKey);

    TRACE("Returning 0x%p\n", key);
    return key;
}

/***********************************************************************
 *              SetupDiCreateDeviceInfoA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiCreateDeviceInfoA(
        HDEVINFO DeviceInfoSet,
        PCSTR DeviceName,
        CONST GUID *ClassGuid,
        PCSTR DeviceDescription,
        HWND hwndParent,
        DWORD CreationFlags,
        PSP_DEVINFO_DATA DeviceInfoData)
{
    BOOL ret;
    LPWSTR DeviceNameW = NULL;
    LPWSTR DeviceDescriptionW = NULL;

    TRACE("\n");

    if (DeviceName)
    {
        DeviceNameW = pSetupMultiByteToUnicode(DeviceName, CP_ACP);
        if (DeviceNameW == NULL) return FALSE;
    }
    if (DeviceDescription)
    {
        DeviceDescriptionW = pSetupMultiByteToUnicode(DeviceDescription, CP_ACP);
        if (DeviceDescriptionW == NULL)
        {
            MyFree(DeviceNameW);
            return FALSE;
        }
    }

    ret = SetupDiCreateDeviceInfoW(DeviceInfoSet, DeviceNameW, ClassGuid, DeviceDescriptionW,
            hwndParent, CreationFlags, DeviceInfoData);

    MyFree(DeviceNameW);
    MyFree(DeviceDescriptionW);

    return ret;
}

/***********************************************************************
 *              SetupDiCreateDeviceInfoW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiCreateDeviceInfoW(
        HDEVINFO DeviceInfoSet,
        PCWSTR DeviceName,
        CONST GUID *ClassGuid,
        PCWSTR DeviceDescription,
        HWND hwndParent,
        DWORD CreationFlags,
        PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo = NULL;
    BOOL ret = FALSE;
    CONFIGRET cr;
    DEVINST RootDevInst;
    DEVINST DevInst;
    WCHAR GenInstanceId[MAX_DEVICE_ID_LEN];
    DWORD dwFlags;

    TRACE("%s(%p %s %s %s %p %x %p)\n", __FUNCTION__, DeviceInfoSet, debugstr_w(DeviceName),
        debugstr_guid(ClassGuid), debugstr_w(DeviceDescription),
        hwndParent, CreationFlags, DeviceInfoData);

    if (!DeviceName)
    {
        SetLastError(ERROR_INVALID_DEVINST_NAME);
        return FALSE;
    }
    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (strlenW(DeviceName) >= MAX_DEVICE_ID_LEN)
    {
        SetLastError(ERROR_INVALID_DEVINST_NAME);
        return FALSE;
    }
    if (!ClassGuid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!IsEqualGUID(&set->ClassGuid, &GUID_NULL) &&
        !IsEqualGUID(ClassGuid, &set->ClassGuid))
    {
        SetLastError(ERROR_CLASS_MISMATCH);
        return FALSE;
    }
    if (CreationFlags & ~(DICD_GENERATE_ID | DICD_INHERIT_CLASSDRVS))
    {
        TRACE("Unknown flags: 0x%08lx\n", CreationFlags & ~(DICD_GENERATE_ID | DICD_INHERIT_CLASSDRVS));
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    /* Get the root device instance */
    cr = CM_Locate_DevInst_ExW(&RootDevInst,
                               NULL,
                               CM_LOCATE_DEVINST_NORMAL,
                               set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }

    dwFlags = CM_CREATE_DEVINST_PHANTOM;
    if (CreationFlags & DICD_GENERATE_ID)
        dwFlags |= CM_CREATE_DEVINST_GENERATE_ID;

    /* Create the new device instance */
    cr = CM_Create_DevInst_ExW(&DevInst,
                               (DEVINSTID)DeviceName,
                               RootDevInst,
                               dwFlags,
                               set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    /* Grab the actual instance ID that was created */
    cr = CM_Get_Device_ID_Ex(DevInst,
                             GenInstanceId,
                             MAX_DEVICE_ID_LEN,
                             0,
                             set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    DeviceName = GenInstanceId;
    TRACE("Using generated instance ID: %s\n", debugstr_w(DeviceName));

    if (CreateDeviceInfo(set, DeviceName, ClassGuid, &deviceInfo))
    {
        deviceInfo->Phantom = TRUE;
        InsertTailList(&set->ListHead, &deviceInfo->ListEntry);

        SP_DEVINFO_DATA ClassData;

        ClassData.cbSize = sizeof(ClassData);
        ClassData.ClassGuid = *ClassGuid;
        ClassData.DevInst = deviceInfo->dnDevInst;
        ClassData.Reserved = (ULONG_PTR)deviceInfo;

        if (!IsEqualGUID(ClassGuid, &GUID_NULL))
        {
            WCHAR ClassGuidString[39];

            SETUPDI_GuidToString(ClassGuid, ClassGuidString);
            SetupDiSetDeviceRegistryPropertyW(set, &ClassData, SPDRP_CLASSGUID, (const BYTE *)ClassGuidString,
                                              sizeof(ClassGuidString));
        }

        if (DeviceDescription)
        {
            SetupDiSetDeviceRegistryPropertyW(set, &ClassData, SPDRP_DEVICEDESC, (const BYTE *)DeviceDescription,
                                              (strlenW(DeviceDescription) + 1) * sizeof(WCHAR));
        }

        if (!DeviceInfoData)
            ret = TRUE;
        else
        {
            if (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
            {
                SetLastError(ERROR_INVALID_USER_BUFFER);
                return FALSE;
            }
            else
            {
                memcpy(&DeviceInfoData->ClassGuid, ClassGuid, sizeof(GUID));
                DeviceInfoData->DevInst = deviceInfo->dnDevInst;
                DeviceInfoData->Reserved = (ULONG_PTR)deviceInfo;
                ret = TRUE;
            }
        }
    }

    if (ret == FALSE)
    {
        if (deviceInfo != NULL)
        {
            /* Remove deviceInfo from List */
            RemoveEntryList(&deviceInfo->ListEntry);

            /* Destroy deviceInfo */
            DestroyDeviceInfo(deviceInfo);
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiRegisterDeviceInfo (SETUPAPI.@)
 */
BOOL WINAPI SetupDiRegisterDeviceInfo(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Flags,
        PSP_DETSIG_CMPPROC CompareProc,
        PVOID CompareContext,
        PSP_DEVINFO_DATA DupDeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    WCHAR DevInstId[MAX_DEVICE_ID_LEN];
    DEVINST ParentDevInst;
    CONFIGRET cr;
    DWORD dwError = ERROR_SUCCESS;

    TRACE("%s(%p %p %08x %p %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, Flags,
            CompareProc, CompareContext, DupDeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Flags & ~SPRDI_FIND_DUPS)
    {
        TRACE("Unknown flags: 0x%08lx\n", Flags & ~SPRDI_FIND_DUPS);
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (Flags & SPRDI_FIND_DUPS)
    {
        FIXME("Unimplemented codepath!\n");
    }

    CM_Get_Device_ID_Ex(DeviceInfoData->DevInst,
                        DevInstId,
                        MAX_DEVICE_ID_LEN,
                        0,
                        set->hMachine);

    CM_Get_Parent_Ex(&ParentDevInst,
                     DeviceInfoData->DevInst,
                     0,
                     set->hMachine);

    cr = CM_Create_DevInst_Ex(&DeviceInfoData->DevInst,
                              DevInstId,
                              ParentDevInst,
                              CM_CREATE_DEVINST_NORMAL | CM_CREATE_DEVINST_DO_NOT_INSTALL,
                              set->hMachine);
    if (cr != CR_SUCCESS &&
        cr != CR_ALREADY_SUCH_DEVINST)
    {
        dwError = ERROR_NO_SUCH_DEVINST;
    }
    else
    {
        ((struct DeviceInfo *)DeviceInfoData->Reserved)->Phantom = FALSE;
    }

    SetLastError(dwError);

    return (dwError == ERROR_SUCCESS);
}

/***********************************************************************
 *		SetupDiEnumDeviceInfo (SETUPAPI.@)
 */
BOOL WINAPI SetupDiEnumDeviceInfo(
        HDEVINFO  devinfo,
        DWORD  index,
        PSP_DEVINFO_DATA info)
{
    BOOL ret = FALSE;

    TRACE("%s(%p %d %p)\n", __FUNCTION__, devinfo, index, info);

    if(info==NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (devinfo && devinfo != INVALID_HANDLE_VALUE)
    {
        struct DeviceInfoSet *list = (struct DeviceInfoSet *)devinfo;
        if (list->magic == SETUP_DEVICE_INFO_SET_MAGIC)
        {
            if (info->cbSize != sizeof(SP_DEVINFO_DATA))
                SetLastError(ERROR_INVALID_USER_BUFFER);
            else
            {
                PLIST_ENTRY ItemList = list->ListHead.Flink;
                while (ItemList != &list->ListHead && index-- > 0)
                    ItemList = ItemList->Flink;
                if (ItemList == &list->ListHead)
                    SetLastError(ERROR_NO_MORE_ITEMS);
                else
                {
                    struct DeviceInfo *DevInfo = CONTAINING_RECORD(ItemList, struct DeviceInfo, ListEntry);
                    memcpy(&info->ClassGuid,
                        &DevInfo->ClassGuid,
                        sizeof(GUID));
                    info->DevInst = DevInfo->dnDevInst;
                    info->Reserved = (ULONG_PTR)DevInfo;
                    ret = TRUE;
                }
            }
        }
        else
            SetLastError(ERROR_INVALID_HANDLE);
    }
    else
        SetLastError(ERROR_INVALID_HANDLE);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInstanceIdA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInstanceIdA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        PSTR DeviceInstanceId,
        DWORD DeviceInstanceIdSize,
        PDWORD RequiredSize)
{
    BOOL ret = FALSE;
    DWORD size;
    PWSTR instanceId;

    TRACE("%s(%p %p %p %d %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstanceId,
            DeviceInstanceIdSize, RequiredSize);

    if (!DeviceInstanceId && DeviceInstanceIdSize > 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ret = SetupDiGetDeviceInstanceIdW(DeviceInfoSet,
                                DeviceInfoData,
                                NULL,
                                0,
                                &size);
    if (!ret && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return FALSE;
    instanceId = MyMalloc(size * sizeof(WCHAR));
    if (instanceId)
    {
        ret = SetupDiGetDeviceInstanceIdW(DeviceInfoSet,
                                          DeviceInfoData,
                                          instanceId,
                                          size,
                                          &size);
        if (ret)
        {
            int len = WideCharToMultiByte(CP_ACP, 0, instanceId, -1,
                                          DeviceInstanceId,
                                          DeviceInstanceIdSize, NULL, NULL);

            if (!len)
                ret = FALSE;
            else
            {
                if (len > DeviceInstanceIdSize)
                {
                    SetLastError(ERROR_INSUFFICIENT_BUFFER);
                    ret = FALSE;
                }
                if (RequiredSize)
                    *RequiredSize = len;
            }
        }
        MyFree(instanceId);
    }
    else
    {
        if (RequiredSize)
            *RequiredSize = size;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        ret = FALSE;
    }
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInstanceIdW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInstanceIdW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        PWSTR DeviceInstanceId,
        DWORD DeviceInstanceIdSize,
        PDWORD RequiredSize)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *devInfo;

    TRACE("%s(%p %p %p %d %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstanceId,
            DeviceInstanceIdSize, RequiredSize);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (!devInfo->dnDevInst)
    {
        SetLastError(ERROR_NO_SUCH_DEVINST);
        return FALSE;
    }
    if (!DeviceInstanceId && DeviceInstanceIdSize > 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInstanceId && DeviceInstanceIdSize == 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    TRACE("instance ID: %s\n", debugstr_w(devInfo->instanceId));
    if (DeviceInstanceIdSize < lstrlenW(devInfo->instanceId) + 1)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        if (RequiredSize)
            *RequiredSize = lstrlenW(devInfo->instanceId) + 1;
        return FALSE;
    }
    lstrcpyW(DeviceInstanceId, devInfo->instanceId);
    if (RequiredSize)
        *RequiredSize = lstrlenW(devInfo->instanceId) + 1;
    return TRUE;
}

/***********************************************************************
 *		SetupDiGetActualSectionToInstallA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetActualSectionToInstallA(
        HINF InfHandle,
        PCSTR InfSectionName,
        PSTR InfSectionWithExt,
        DWORD InfSectionWithExtSize,
        PDWORD RequiredSize,
        PSTR *Extension)
{
    return SetupDiGetActualSectionToInstallExA(InfHandle, InfSectionName,
        NULL, InfSectionWithExt, InfSectionWithExtSize, RequiredSize,
        Extension, NULL);
}

/***********************************************************************
 *		SetupDiGetActualSectionToInstallW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetActualSectionToInstallW(
        HINF InfHandle,
        PCWSTR InfSectionName,
        PWSTR InfSectionWithExt,
        DWORD InfSectionWithExtSize,
        PDWORD RequiredSize,
        PWSTR *Extension)
{
    return SetupDiGetActualSectionToInstallExW(InfHandle, InfSectionName,
        NULL, InfSectionWithExt, InfSectionWithExtSize, RequiredSize,
        Extension, NULL);
}

/***********************************************************************
 *		SetupDiGetActualSectionToInstallExA  (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetActualSectionToInstallExA(
        IN HINF InfHandle,
        IN PCSTR InfSectionName,
        IN PSP_ALTPLATFORM_INFO AlternatePlatformInfo OPTIONAL,
        OUT PSTR InfSectionWithExt OPTIONAL,
        IN DWORD InfSectionWithExtSize,
        OUT PDWORD RequiredSize OPTIONAL,
        OUT PSTR* Extension OPTIONAL,
        IN PVOID Reserved)
{
    LPWSTR InfSectionNameW = NULL;
    LPWSTR InfSectionWithExtW = NULL;
    PWSTR ExtensionW;
    BOOL bResult = FALSE;

    TRACE("%s()\n", __FUNCTION__);

    if (InfSectionName)
    {
        InfSectionNameW = pSetupMultiByteToUnicode(InfSectionName, CP_ACP);
        if (InfSectionNameW == NULL)
            goto cleanup;
    }
    if (InfSectionWithExt)
    {
        InfSectionWithExtW = MyMalloc(InfSectionWithExtSize * sizeof(WCHAR));
        if (InfSectionWithExtW == NULL)
            goto cleanup;
    }

    bResult = SetupDiGetActualSectionToInstallExW(
        InfHandle, InfSectionNameW, AlternatePlatformInfo,
        InfSectionWithExt ? InfSectionWithExtW : NULL,
        InfSectionWithExtSize,
        RequiredSize,
        Extension ? &ExtensionW : NULL,
        Reserved);

    if (bResult && InfSectionWithExt)
    {
         bResult = WideCharToMultiByte(CP_ACP, 0, InfSectionWithExtW, -1, InfSectionWithExt,
             InfSectionWithExtSize, NULL, NULL) != 0;
    }
    if (bResult && Extension)
    {
        if (ExtensionW == NULL)
            *Extension = NULL;
         else
            *Extension = &InfSectionWithExt[ExtensionW - InfSectionWithExtW];
    }

cleanup:
    MyFree(InfSectionNameW);
    MyFree(InfSectionWithExtW);

    return bResult;
}

BOOL WINAPI
SetupDiGetActualModelsSectionW(
    IN PINFCONTEXT Context,
    IN PSP_ALTPLATFORM_INFO AlternatePlatformInfo OPTIONAL,
    OUT PWSTR InfSectionWithExt OPTIONAL,
    IN DWORD InfSectionWithExtSize,
    OUT PDWORD RequiredSize OPTIONAL,
    IN PVOID Reserved)
{
    struct GetSectionCallbackInfo CallbackInfo;
    WCHAR Candidate[LINE_LEN + 1], TargetOSVersion[LINE_LEN];
    DWORD FieldCount, Length, i;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %p %lu %p %p)\n", __FUNCTION__, Context, AlternatePlatformInfo,
        InfSectionWithExt, InfSectionWithExtSize, RequiredSize, Reserved);

    if (!Context || Reserved != NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (AlternatePlatformInfo && AlternatePlatformInfo->cbSize != sizeof(SP_ALTPLATFORM_INFO))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (!SetupGetStringFieldW(Context, 1, CallbackInfo.BestSection, LINE_LEN, NULL))
        SetLastError(ERROR_INVALID_DATA);
    else
    {
        if (AlternatePlatformInfo)
        {
            CallbackInfo.PlatformInfo = AlternatePlatformInfo;
            CallbackInfo.ProductType = 0;
            CallbackInfo.SuiteMask = 0;
        }
        else
        {
            if (!InitOnceExecuteOnce(&CurrentPlatformInitOnce, InitCurrentPlatform, NULL, NULL))
            {
                SetLastError(ERROR_GEN_FAILURE);
                goto done;
            }
            CallbackInfo.PlatformInfo = &CurrentPlatform;
            CallbackInfo.ProductType = CurrentProductType;
            CallbackInfo.SuiteMask = CurrentSuiteMask;
        }

        CallbackInfo.PrefixLength = strlenW(CallbackInfo.BestSection);
        CallbackInfo.BestScore1 = ULONG_MAX;
        CallbackInfo.BestScore2 = ULONG_MAX;
        CallbackInfo.BestScore3 = ULONG_MAX;
        CallbackInfo.BestScore4 = ULONG_MAX;
        CallbackInfo.BestScore5 = ULONG_MAX;
        CallbackInfo.BestScore6 = ULONG_MAX;

        FieldCount = SetupGetFieldCount(Context);
        for (i = 2; i <= FieldCount; i++)
        {
            if (!SetupGetStringFieldW(Context, i, TargetOSVersion, LINE_LEN, NULL) ||
                CallbackInfo.PrefixLength + 1 + strlenW(TargetOSVersion) > LINE_LEN)
            {
                continue;
            }

            memcpy(Candidate, CallbackInfo.BestSection, CallbackInfo.PrefixLength * sizeof(WCHAR));
            Candidate[CallbackInfo.PrefixLength] = '.';
            strcpyW(&Candidate[CallbackInfo.PrefixLength + 1], TargetOSVersion);
            GetSectionCallback(Candidate, &CallbackInfo);
        }

        if (CallbackInfo.BestScore1 == ULONG_MAX)
        {
            SetLastError(ERROR_INVALID_DATA);
            goto done;
        }

        Length = strlenW(CallbackInfo.BestSection) + 1;
        if (RequiredSize)
            *RequiredSize = Length;

        if (InfSectionWithExt)
        {
            if (InfSectionWithExtSize < Length)
            {
                SetLastError(ERROR_INSUFFICIENT_BUFFER);
                goto done;
            }
            strcpyW(InfSectionWithExt, CallbackInfo.BestSection);
        }

        ret = TRUE;
    }

done:
    TRACE("Returning %d\n", ret);
    return ret;
}

BOOL WINAPI
SetupDiGetActualModelsSectionA(
    IN PINFCONTEXT Context,
    IN PSP_ALTPLATFORM_INFO AlternatePlatformInfo OPTIONAL,
    OUT PSTR InfSectionWithExt OPTIONAL,
    IN DWORD InfSectionWithExtSize,
    OUT PDWORD RequiredSize OPTIONAL,
    IN PVOID Reserved)
{
    WCHAR InfSectionWithExtW[LINE_LEN + 1];
    DWORD Length;
    BOOL ret;

    TRACE("%s()\n", __FUNCTION__);

    ret = SetupDiGetActualModelsSectionW(Context, AlternatePlatformInfo, InfSectionWithExtW,
                                         ARRAY_SIZE(InfSectionWithExtW), NULL, Reserved);
    if (!ret)
        return FALSE;

    Length = WideCharToMultiByte(CP_ACP, 0, InfSectionWithExtW, -1, NULL, 0, NULL, NULL);
    if (RequiredSize)
        *RequiredSize = Length;

    if (InfSectionWithExt)
    {
        if (InfSectionWithExtSize < Length)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        WideCharToMultiByte(CP_ACP, 0, InfSectionWithExtW, -1, InfSectionWithExt, InfSectionWithExtSize, NULL, NULL);
    }

    return TRUE;
}

/***********************************************************************
 *		SetupDiGetClassDescriptionA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetClassDescriptionA(
        const GUID* ClassGuid,
        PSTR ClassDescription,
        DWORD ClassDescriptionSize,
        PDWORD RequiredSize)
{
    return SetupDiGetClassDescriptionExA(ClassGuid, ClassDescription,
                                         ClassDescriptionSize,
                                         RequiredSize, NULL, NULL);
}

/***********************************************************************
 *		SetupDiGetClassDescriptionW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetClassDescriptionW(
        const GUID* ClassGuid,
        PWSTR ClassDescription,
        DWORD ClassDescriptionSize,
        PDWORD RequiredSize)
{
    return SetupDiGetClassDescriptionExW(ClassGuid, ClassDescription,
                                         ClassDescriptionSize,
                                         RequiredSize, NULL, NULL);
}

/***********************************************************************
 *		SetupDiGetClassDescriptionExA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetClassDescriptionExA(
        const GUID* ClassGuid,
        PSTR ClassDescription,
        DWORD ClassDescriptionSize,
        PDWORD RequiredSize,
        PCSTR MachineName,
        PVOID Reserved)
{
    PWCHAR ClassDescriptionW = NULL;
    LPWSTR MachineNameW = NULL;
    BOOL ret = FALSE;

    TRACE("%s(%s %p %lu %p %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), ClassDescription,
        ClassDescriptionSize, RequiredSize, debugstr_a(MachineName), Reserved);

    if (ClassDescriptionSize > 0)
    {
        ClassDescriptionW = MyMalloc(ClassDescriptionSize * sizeof(WCHAR));
        if (!ClassDescriptionW)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }
    }

    if (MachineName)
    {
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
        if (!MachineNameW)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }
    }

    ret = SetupDiGetClassDescriptionExW(ClassGuid, ClassDescriptionW,
        ClassDescriptionSize * sizeof(WCHAR), RequiredSize, MachineNameW, Reserved);
    if (ret)
    {
        DWORD len = (DWORD)WideCharToMultiByte(CP_ACP, 0, ClassDescriptionW, -1, ClassDescription,
            ClassDescriptionSize, NULL, NULL);
        if (len == 0 || len > ClassDescriptionSize)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            ret = FALSE;
        }
    }

cleanup:
    MyFree(ClassDescriptionW);
    MyFree(MachineNameW);
    return ret;
}

/***********************************************************************
 *		SetupDiGetClassDescriptionExW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetClassDescriptionExW(
        const GUID* ClassGuid,
        PWSTR ClassDescription,
        DWORD ClassDescriptionSize,
        PDWORD RequiredSize,
        PCWSTR MachineName,
        PVOID Reserved)
{
    HKEY hKey;
    DWORD dwLength;
    DWORD dwRegType;
    LONG rc;
    PWSTR Buffer;

    TRACE("%s(%s %p %lu %p %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), ClassDescription,
        ClassDescriptionSize, RequiredSize, debugstr_w(MachineName), Reserved);

    /* Make sure there's a GUID */
    if (!ClassGuid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* Make sure there's a real buffer when there's a size */
    if (!ClassDescription && ClassDescriptionSize > 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* Open the key for the GUID */
    hKey = SetupDiOpenClassRegKeyExW(ClassGuid,
                                     KEY_QUERY_VALUE,
                                     DIOCR_INSTALLER,
                                     MachineName,
                                     Reserved);
    if (hKey == INVALID_HANDLE_VALUE)
        return FALSE;

    /* Retrieve the class description data and close the key */
    rc = QueryRegistryValue(hKey, NULL, (LPBYTE *) &Buffer, &dwRegType, &dwLength);
    RegCloseKey(hKey);

    /* Make sure we got the data */
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }

    /* Make sure the data is a string */
    if (dwRegType != REG_SZ)
    {
        MyFree(Buffer);
        SetLastError(ERROR_GEN_FAILURE);
        return FALSE;
    }

    /* Determine the length of the class description */
    dwLength /= sizeof(WCHAR);

    /* Count the null-terminator if none is present */
    if ((dwLength == 0) || (Buffer[dwLength - 1] != UNICODE_NULL))
        dwLength++;

    /* Inform the caller about the class description */
    if ((ClassDescription != NULL) && (dwLength <= ClassDescriptionSize))
    {
        memcpy(ClassDescription, Buffer, (dwLength - 1) * sizeof(WCHAR));
        ClassDescription[dwLength - 1] = UNICODE_NULL;
    }

    /* Inform the caller about the required size */
    if (RequiredSize != NULL)
        *RequiredSize = dwLength;

    /* Clean up the buffer */
    MyFree(Buffer);

    /* Make sure the buffer was large enough */
    if ((ClassDescription == NULL) || (dwLength > ClassDescriptionSize))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

/***********************************************************************
 *		SetupDiGetClassDevsA (SETUPAPI.@)
 */
HDEVINFO WINAPI SetupDiGetClassDevsA(
        CONST GUID *class,
        LPCSTR enumstr,
        HWND parent,
        DWORD flags)
{
    return SetupDiGetClassDevsExA(class, enumstr, parent,
                                  flags, NULL, NULL, NULL);
}

/***********************************************************************
 *		  SetupDiGetClassDevsExA (SETUPAPI.@)
 */
HDEVINFO WINAPI SetupDiGetClassDevsExA(
        const GUID *class,
        PCSTR enumstr,
        HWND parent,
        DWORD flags,
        HDEVINFO deviceset,
        PCSTR machine,
        PVOID reserved)
{
    HDEVINFO ret;
    LPWSTR enumstrW = NULL, machineW = NULL;

    if (enumstr)
    {
        enumstrW = pSetupMultiByteToUnicode(enumstr, CP_ACP);
        if (!enumstrW)
        {
            ret = INVALID_HANDLE_VALUE;
            goto end;
        }
    }
    if (machine)
    {
        machineW = pSetupMultiByteToUnicode(machine, CP_ACP);
        if (!machineW)
        {
            MyFree(enumstrW);
            ret = INVALID_HANDLE_VALUE;
            goto end;
        }
    }
    ret = SetupDiGetClassDevsExW(class, enumstrW, parent, flags, deviceset,
            machineW, reserved);
    MyFree(enumstrW);
    MyFree(machineW);

end:
    return ret;
}

/***********************************************************************
 *		SetupDiGetClassDevsW (SETUPAPI.@)
 */
HDEVINFO WINAPI SetupDiGetClassDevsW(
        CONST GUID *class,
        LPCWSTR enumstr,
        HWND parent,
        DWORD flags)
{
    return SetupDiGetClassDevsExW(class, enumstr, parent, flags, NULL, NULL,
            NULL);
}

/***********************************************************************
 *              SetupDiGetClassDevsExW (SETUPAPI.@)
 */
HDEVINFO WINAPI SetupDiGetClassDevsExW(
        CONST GUID *class,
        PCWSTR enumstr,
        HWND parent,
        DWORD flags,
        HDEVINFO deviceset,
        PCWSTR machine,
        PVOID reserved)
{
    HDEVINFO hDeviceInfo = INVALID_HANDLE_VALUE;
    struct DeviceInfoSet *list;
    CONST GUID *pClassGuid;
    LONG rc;
    HDEVINFO set = INVALID_HANDLE_VALUE;

    TRACE("%s(%s %s %p 0x%08x %p %s %p)\n", __FUNCTION__, debugstr_guid(class),
            debugstr_w(enumstr), parent, flags, deviceset, debugstr_w(machine),
            reserved);

    if (!(flags & DIGCF_ALLCLASSES) && !class)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

#ifdef __LIBERNT__
    if ((flags & DIGCF_DEVICEINTERFACE) && enumstr && *enumstr)
    {
        PCWSTR Separator = wcschr(enumstr, L'\\');

        if (!Separator || !wcschr(Separator + 1, L'\\'))
        {
            SetLastError(ERROR_INVALID_DATA);
            return INVALID_HANDLE_VALUE;
        }
    }
    else if (!(flags & DIGCF_DEVICEINTERFACE) && enumstr)
    {
        PCWSTR Separator = wcschr(enumstr, L'\\');

        if (!*enumstr || (Separator && (!Separator[1] || wcschr(Separator + 1, L'\\'))))
        {
            SetLastError(ERROR_INVALID_DATA);
            return INVALID_HANDLE_VALUE;
        }
    }

#endif
    if (deviceset == INVALID_HANDLE_VALUE)
        deviceset = NULL;

    /* Create the deviceset if not set */
    if (deviceset)
    {
        list = (struct DeviceInfoSet *)deviceset;
        if (list->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        {
            SetLastError(ERROR_INVALID_HANDLE);
            goto cleanup;
        }
        hDeviceInfo = deviceset;
    }
    else
    {
         hDeviceInfo = SetupDiCreateDeviceInfoListExW(
             flags & (DIGCF_DEVICEINTERFACE | DIGCF_ALLCLASSES) ? NULL : class,
             NULL, machine, NULL);
         if (hDeviceInfo == INVALID_HANDLE_VALUE)
             goto cleanup;
         list = (struct DeviceInfoSet *)hDeviceInfo;
    }

    if (flags & DIGCF_PROFILE)
        FIXME(": flag DIGCF_PROFILE ignored\n");

    if (flags & DIGCF_DEVICEINTERFACE)
    {
        if (flags & DIGCF_ALLCLASSES)
            rc = SETUP_CreateAllInterfaceLists(list, machine, enumstr, flags & DIGCF_PRESENT);
        else if (!class)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            goto cleanup;
        }
        else
            rc = SETUP_CreateInterfaceList(list, machine, class, enumstr, flags & DIGCF_PRESENT);
    }
    else
    {
        /* Determine which class(es) should be included in the deviceset */
        if (flags & DIGCF_ALLCLASSES)
        {
            /* The caller wants all classes. Check if
             * the deviceset limits us to one class */
            if (IsEqualIID(&list->ClassGuid, &GUID_NULL))
                pClassGuid = NULL;
            else
                pClassGuid = &list->ClassGuid;
        }
        else if (class)
        {
            /* The caller wants one class. Check if it matches deviceset class */
            if (IsEqualIID(&list->ClassGuid, class)
             || IsEqualIID(&list->ClassGuid, &GUID_NULL))
            {
                pClassGuid = class;
            }
            else
            {
                SetLastError(ERROR_INVALID_PARAMETER);
                goto cleanup;
            }
        }
        else if (!IsEqualIID(&list->ClassGuid, &GUID_NULL))
        {
            /* No class specified. Try to use the one of the deviceset */
            if (IsEqualIID(&list->ClassGuid, &GUID_NULL))
                pClassGuid = &list->ClassGuid;
            else
            {
                SetLastError(ERROR_INVALID_PARAMETER);
                goto cleanup;
            }
        }
        else
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            goto cleanup;
        }
        rc = SETUP_CreateDevicesList(list, machine, pClassGuid, enumstr, flags & DIGCF_PRESENT);
    }
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    set = hDeviceInfo;

cleanup:
    if (!deviceset && hDeviceInfo != INVALID_HANDLE_VALUE && hDeviceInfo != set)
    {
        DWORD dwError = GetLastError();
        SetupDiDestroyDeviceInfoList(hDeviceInfo);
        SetLastError(dwError);
    }
    return set;
}

/***********************************************************************
 *		SetupDiGetDeviceInfoListDetailA  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInfoListDetailA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_LIST_DETAIL_DATA_A DevInfoData )
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DevInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DevInfoData ||
            DevInfoData->cbSize != sizeof(SP_DEVINFO_LIST_DETAIL_DATA_A))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    memcpy(&DevInfoData->ClassGuid, &set->ClassGuid, sizeof(GUID));
    DevInfoData->RemoteMachineHandle = set->hMachine;
    if (set->MachineName)
    {
        FIXME("Stub\n");
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }
    else
        DevInfoData->RemoteMachineName[0] = 0;

    return TRUE;
}

/***********************************************************************
 *		SetupDiGetDeviceInfoListDetailW  (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInfoListDetailW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_LIST_DETAIL_DATA_W DevInfoData )
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DevInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DevInfoData ||
            DevInfoData->cbSize != sizeof(SP_DEVINFO_LIST_DETAIL_DATA_W))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    memcpy(&DevInfoData->ClassGuid, &set->ClassGuid, sizeof(GUID));
    DevInfoData->RemoteMachineHandle = set->hMachine;
    if (set->MachineName)
        strcpyW(DevInfoData->RemoteMachineName, set->MachineName + 2);
    else
        DevInfoData->RemoteMachineName[0] = 0;

    return TRUE;
}

/***********************************************************************
 *		SetupDiCreateDeviceInterfaceA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiCreateDeviceInterfaceA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        const GUID *InterfaceClassGuid,
        PCSTR ReferenceString,
        DWORD CreationFlags,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    BOOL ret;
    LPWSTR ReferenceStringW = NULL;

    TRACE("%s(%p %p %s %s %08x %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
            debugstr_guid(InterfaceClassGuid), debugstr_a(ReferenceString),
            CreationFlags, DeviceInterfaceData);

    if (ReferenceString)
    {
        ReferenceStringW = pSetupMultiByteToUnicode(ReferenceString, CP_ACP);
        if (ReferenceStringW == NULL) return FALSE;
    }

    ret = SetupDiCreateDeviceInterfaceW(DeviceInfoSet, DeviceInfoData,
            InterfaceClassGuid, ReferenceStringW, CreationFlags,
            DeviceInterfaceData);

    MyFree(ReferenceStringW);

    return ret;
}

/***********************************************************************
 *		SetupDiCreateDeviceInterfaceW (SETUPAPI.@)
 */
static LONG
SETUPDI_OpenInterfaceReferenceKey(
        struct DeviceInterface *DevItf,
        REGSAM samDesired,
        BOOL Create,
        HKEY *phRefKey,
        HKEY *phDevKey);

BOOL WINAPI SetupDiCreateDeviceInterfaceW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        const GUID *InterfaceClassGuid,
        PCWSTR ReferenceString,
        DWORD CreationFlags,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *devInfo;
    struct DeviceInterface *DevItf = NULL;
    PLIST_ENTRY Entry;
    LPWSTR Path;
    HKEY hRefKey;
    LONG rc;

    TRACE("%s(%p %p %s %s %08x %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
            debugstr_guid(InterfaceClassGuid), debugstr_w(ReferenceString),
            CreationFlags, DeviceInterfaceData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!InterfaceClassGuid)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    Path = CreateSymbolicLink((LPGUID)InterfaceClassGuid, ReferenceString, devInfo);
    if (!Path)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    for (Entry = devInfo->InterfaceListHead.Flink; Entry != &devInfo->InterfaceListHead; Entry = Entry->Flink)
    {
        struct DeviceInterface *Existing = CONTAINING_RECORD(Entry, struct DeviceInterface, ListEntry);

        if (IsEqualGUID(&Existing->InterfaceClassGuid, InterfaceClassGuid) &&
            !wcsicmp(Existing->SymbolicLink, Path))
        {
            DevItf = Existing;
            break;
        }
    }
    if (!DevItf)
    {
        if (!CreateDeviceInterface(devInfo, Path, InterfaceClassGuid, &DevItf))
        {
            HeapFree(GetProcessHeap(), 0, Path);
            return FALSE;
        }
        InsertTailList(&devInfo->InterfaceListHead, &DevItf->ListEntry);
    }
    HeapFree(GetProcessHeap(), 0, Path);

    rc = SETUPDI_OpenInterfaceReferenceKey(DevItf, KEY_ALL_ACCESS, TRUE, &hRefKey, NULL);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    RegCloseKey(hRefKey);

    if (DeviceInterfaceData)
    {
        if (DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA))
        {
            SetLastError(ERROR_INVALID_USER_BUFFER);
            return FALSE;
        }
        DeviceInterfaceData->InterfaceClassGuid = DevItf->InterfaceClassGuid;
        DeviceInterfaceData->Flags = DevItf->Flags;
        DeviceInterfaceData->Reserved = (ULONG_PTR)DevItf;
    }

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

/***********************************************************************
 *		SetupDiCreateDeviceInterfaceRegKeyA (SETUPAPI.@)
 */
HKEY WINAPI SetupDiCreateDeviceInterfaceRegKeyA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        DWORD Reserved,
        REGSAM samDesired,
        HINF InfHandle,
        PCSTR InfSectionName)
{
    HKEY key;
    PWSTR InfSectionNameW = NULL;

    TRACE("%s(%p %p %d %08x %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData, Reserved,
            samDesired, InfHandle, InfSectionName);
    if (InfHandle)
    {
        if (!InfSectionName)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return INVALID_HANDLE_VALUE;
        }
        InfSectionNameW = pSetupMultiByteToUnicode(InfSectionName, CP_ACP);
        if (!InfSectionNameW)
            return INVALID_HANDLE_VALUE;
    }
    key = SetupDiCreateDeviceInterfaceRegKeyW(DeviceInfoSet,
            DeviceInterfaceData, Reserved, samDesired, InfHandle,
            InfSectionNameW);
    MyFree(InfSectionNameW);
    return key;
}

static LONG
SETUPDI_OpenInterfaceReferenceKey(
        struct DeviceInterface *DevItf,
        REGSAM samDesired,
        BOOL Create,
        HKEY *phRefKey,
        HKEY *phDevKey)
{
    HKEY hKey, hDevKey;
    LPWSTR SymbolicLink;
    LPCWSTR ReferenceString = L"#";
    WCHAR bracedGuidString[39];
    DWORD Index;
    LONG rc;

    hKey = SetupDiOpenClassRegKeyExW(&DevItf->InterfaceClassGuid, samDesired, DIOCR_INTERFACE, NULL, NULL);
    if (hKey == INVALID_HANDLE_VALUE)
    {
        if (!Create)
            return ERROR_FILE_NOT_FOUND;
        hKey = SetupDiOpenClassRegKeyExW(NULL, samDesired, DIOCR_INTERFACE, NULL, NULL);
        if (hKey == INVALID_HANDLE_VALUE)
            return ERROR_INVALID_PARAMETER;
        SETUPDI_GuidToString(&DevItf->InterfaceClassGuid, bracedGuidString);
        rc = RegCreateKeyExW(hKey, bracedGuidString, 0, NULL, 0, samDesired, NULL, &hDevKey, NULL);
        RegCloseKey(hKey);
        if (rc != ERROR_SUCCESS)
            return ERROR_INVALID_PARAMETER;
        hKey = hDevKey;
    }

    SymbolicLink = HeapAlloc(GetProcessHeap(), 0, (wcslen(DevItf->SymbolicLink) + 1) * sizeof(WCHAR));
    if (!SymbolicLink)
    {
        RegCloseKey(hKey);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    wcscpy(SymbolicLink, DevItf->SymbolicLink);

    for (Index = 0; SymbolicLink[Index]; Index++)
    {
        if (SymbolicLink[Index] == L'}' && SymbolicLink[Index + 1] == L'\\')
        {
            ReferenceString = &DevItf->SymbolicLink[Index + 1];
            SymbolicLink[Index + 1] = UNICODE_NULL;
            break;
        }
        if (SymbolicLink[Index] == L'\\')
            SymbolicLink[Index] = L'#';
    }

    if (Create)
        rc = RegCreateKeyExW(hKey, SymbolicLink, 0, NULL, 0, samDesired | KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &hDevKey, NULL);
    else
        rc = RegOpenKeyExW(hKey, SymbolicLink, 0, samDesired | KEY_QUERY_VALUE, &hDevKey);
    HeapFree(GetProcessHeap(), 0, SymbolicLink);
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS)
        return rc;

    if (Create &&
        RegQueryValueExW(hDevKey, L"DeviceInstance", NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND)
    {
        RegSetValueExW(hDevKey, L"DeviceInstance", 0, REG_SZ, (const BYTE *)DevItf->DeviceInfo->instanceId,
                       (DWORD)(wcslen(DevItf->DeviceInfo->instanceId) + 1) * sizeof(WCHAR));
    }

    if (ReferenceString[0] == L'\\')
    {
        WCHAR *Munged = HeapAlloc(GetProcessHeap(), 0, (wcslen(ReferenceString) + 1) * sizeof(WCHAR));
        if (!Munged)
        {
            RegCloseKey(hDevKey);
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        wcscpy(Munged, ReferenceString);
        Munged[0] = L'#';
        if (Create)
            rc = RegCreateKeyExW(hDevKey, Munged, 0, NULL, 0, samDesired | KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, phRefKey, NULL);
        else
            rc = RegOpenKeyExW(hDevKey, Munged, 0, samDesired | KEY_QUERY_VALUE, phRefKey);
        HeapFree(GetProcessHeap(), 0, Munged);
    }
    else if (Create)
    {
        rc = RegCreateKeyExW(hDevKey, ReferenceString, 0, NULL, 0, samDesired | KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, phRefKey, NULL);
    }
    else
    {
        rc = RegOpenKeyExW(hDevKey, ReferenceString, 0, samDesired | KEY_QUERY_VALUE, phRefKey);
    }
    if (rc == ERROR_SUCCESS && phDevKey)
        *phDevKey = hDevKey;
    else
        RegCloseKey(hDevKey);
    if (rc != ERROR_SUCCESS)
        return rc;

    if (Create &&
        RegQueryValueExW(*phRefKey, L"SymbolicLink", NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND)
    {
        RegSetValueExW(*phRefKey, L"SymbolicLink", 0, REG_SZ, (const BYTE *)DevItf->SymbolicLink,
                       (DWORD)(wcslen(DevItf->SymbolicLink) + 1) * sizeof(WCHAR));
    }
    return ERROR_SUCCESS;
}

/***********************************************************************
 *		SetupDiCreateDeviceInterfaceRegKeyW (SETUPAPI.@)
 */
HKEY WINAPI SetupDiCreateDeviceInterfaceRegKeyW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        DWORD Reserved,
        REGSAM samDesired,
        HINF InfHandle,
        PCWSTR InfSectionName)
{
    HKEY hRefKey, hDevParamKey;
    LONG rc;
    struct DeviceInterface *DevItf;
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;

    TRACE("%s(%p %p %d %08x %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData, Reserved,
            samDesired, InfHandle, InfSectionName);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
            set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    if (!DeviceInterfaceData ||
            DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
            !DeviceInterfaceData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (InfHandle && !InfSectionName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }

    DevItf = (struct DeviceInterface *)DeviceInterfaceData->Reserved;
    rc = SETUPDI_OpenInterfaceReferenceKey(DevItf, samDesired, TRUE, &hRefKey, NULL);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return INVALID_HANDLE_VALUE;
    }

    /* Create/open "Device Parameters" subkey */
    rc = RegCreateKeyExW(hRefKey, L"Device Parameters", 0, NULL, 0, samDesired, NULL, &hDevParamKey, NULL);
    RegCloseKey(hRefKey);
    if (rc == ERROR_SUCCESS)
    {
        if (InfHandle && InfSectionName)
        {
            if (!SETUPAPI_InstallFromInfSectionWithIncludes(NULL /*FIXME */,
                                             InfHandle,
                                             InfSectionName,
                                             SPINST_INIFILES | SPINST_REGISTRY | SPINST_INI2REG |
                                                 SPINST_FILES | SPINST_BITREG | SPINST_REGSVR |
                                                 SPINST_UNREGSVR | SPINST_PROFILEITEMS | SPINST_COPYINF,
                                             hDevParamKey,
                                             NULL,
                                             0,
                                             DevItf->DeviceInfo->InstallParams.InstallMsgHandler,
                                             DevItf->DeviceInfo->InstallParams.InstallMsgHandlerContext,
                                             INVALID_HANDLE_VALUE,
                                             NULL))
            {
                RegCloseKey(hDevParamKey);
                return INVALID_HANDLE_VALUE;
            }
        }
    }

    SetLastError(rc);
    return hDevParamKey;
}

/***********************************************************************
 *		SetupDiDeleteDeviceInterfaceRegKey (SETUPAPI.@)
 */
BOOL WINAPI SetupDiDeleteDeviceInterfaceRegKey(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        DWORD Reserved)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    HKEY hRefKey;
    LONG rc;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %d)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData, Reserved);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
            set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInterfaceData ||
            DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
            !DeviceInterfaceData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    rc = SETUPDI_OpenInterfaceReferenceKey((struct DeviceInterface *)DeviceInterfaceData->Reserved,
                                           KEY_ALL_ACCESS, FALSE, &hRefKey, NULL);
    if (rc == ERROR_SUCCESS)
    {
        rc = RegDeleteKeyW(hRefKey, L"Device Parameters");
        RegCloseKey(hRefKey);
    }
    if (rc != ERROR_SUCCESS)
        SetLastError(rc);
    else
        ret = TRUE;
    return ret;
}

/***********************************************************************
 *		SetupDiEnumDeviceInterfaces (SETUPAPI.@)
 *
 * PARAMS
 *   DeviceInfoSet      [I]    Set of devices from which to enumerate
 *                             interfaces
 *   DeviceInfoData     [I]    (Optional) If specified, a specific device
 *                             instance from which to enumerate interfaces.
 *                             If it isn't specified, all interfaces for all
 *                             devices in the set are enumerated.
 *   InterfaceClassGuid [I]    The interface class to enumerate.
 *   MemberIndex        [I]    An index of the interface instance to enumerate.
 *                             A caller should start with MemberIndex set to 0,
 *                             and continue until the function fails with
 *                             ERROR_NO_MORE_ITEMS.
 *   DeviceInterfaceData [I/O] Returns an enumerated interface.  Its cbSize
 *                             member must be set to
 *                             sizeof(SP_DEVICE_INTERFACE_DATA).
 *
 * RETURNS
 *   Success: non-zero value.
 *   Failure: FALSE.  Call GetLastError() for more info.
 */
BOOL WINAPI SetupDiEnumDeviceInterfaces(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        CONST GUID * InterfaceClassGuid,
        DWORD MemberIndex,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    BOOL ret = FALSE;

    TRACE("%s(%p, %p, %s, %d, %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
     debugstr_guid(InterfaceClassGuid), MemberIndex, DeviceInterfaceData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
            set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (DeviceInfoData && (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA) ||
                !DeviceInfoData->Reserved))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!DeviceInterfaceData ||
            DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
            !InterfaceClassGuid)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInfoData)
    {
        struct DeviceInfo *devInfo =
            (struct DeviceInfo *)DeviceInfoData->Reserved;
        BOOL found = FALSE;
        PLIST_ENTRY InterfaceListEntry = devInfo->InterfaceListHead.Flink;
        while (InterfaceListEntry != &devInfo->InterfaceListHead && !found)
        {
            struct DeviceInterface *DevItf = CONTAINING_RECORD(InterfaceListEntry, struct DeviceInterface, ListEntry);
            if (!IsEqualIID(&DevItf->InterfaceClassGuid, InterfaceClassGuid))
            {
                InterfaceListEntry = InterfaceListEntry->Flink;
                continue;
            }
            if (MemberIndex-- == 0)
            {
                /* return this item */
                memcpy(&DeviceInterfaceData->InterfaceClassGuid,
                    &DevItf->InterfaceClassGuid,
                    sizeof(GUID));
                DeviceInterfaceData->Flags = DevItf->Flags;
                DeviceInterfaceData->Reserved = (ULONG_PTR)DevItf;
                found = TRUE;
                ret = TRUE;
            }
            InterfaceListEntry = InterfaceListEntry->Flink;
        }
        if (!found)
            SetLastError(ERROR_NO_MORE_ITEMS);
    }
    else
    {
        BOOL found = FALSE;
        PLIST_ENTRY ItemList = set->ListHead.Flink;
        while (ItemList != &set->ListHead && !found)
        {
            PLIST_ENTRY InterfaceListEntry;
            struct DeviceInfo *devInfo =
                CONTAINING_RECORD(ItemList, struct DeviceInfo, ListEntry);
            InterfaceListEntry = devInfo->InterfaceListHead.Flink;
            while (InterfaceListEntry != &devInfo->InterfaceListHead && !found)
            {
                struct DeviceInterface *DevItf = CONTAINING_RECORD(InterfaceListEntry, struct DeviceInterface, ListEntry);
                if (!IsEqualIID(&DevItf->InterfaceClassGuid, InterfaceClassGuid))
                {
                    InterfaceListEntry = InterfaceListEntry->Flink;
                    continue;
                }
                if (MemberIndex-- == 0)
                {
                    /* return this item */
                    memcpy(&DeviceInterfaceData->InterfaceClassGuid,
                        &DevItf->InterfaceClassGuid,
                        sizeof(GUID));
                    DeviceInterfaceData->Flags = DevItf->Flags;
                    DeviceInterfaceData->Reserved = (ULONG_PTR)DevItf;
                    found = TRUE;
                    ret = TRUE;
                }
                InterfaceListEntry = InterfaceListEntry->Flink;
            }
            ItemList = ItemList->Flink;

        }
        if (!found)
            SetLastError(ERROR_NO_MORE_ITEMS);
    }
    return ret;
}

/***********************************************************************
 *		SetupDiDestroyDeviceInfoList (SETUPAPI.@)
  *
 * Destroy a DeviceInfoList and free all used memory of the list.
 *
 * PARAMS
 *   devinfo [I] DeviceInfoList pointer to list to destroy
 *
 * RETURNS
 *   Success: non zero value.
 *   Failure: zero value.
 */
BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO devinfo)
{
    BOOL ret = FALSE;

    TRACE("%s(%p)\n", __FUNCTION__, devinfo);
    if (devinfo && devinfo != INVALID_HANDLE_VALUE)
    {
        struct DeviceInfoSet *list = (struct DeviceInfoSet *)devinfo;

        if (list->magic == SETUP_DEVICE_INFO_SET_MAGIC)
        {
            ret = DestroyDeviceInfoSet(list);
        }
    }

    if (ret == FALSE)
        SetLastError(ERROR_INVALID_HANDLE);
    else
        SetLastError(ERROR_SUCCESS);

    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInterfaceDetailA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInterfaceDetailA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        PSP_DEVICE_INTERFACE_DETAIL_DATA_A DeviceInterfaceDetailData,
        DWORD DeviceInterfaceDetailDataSize,
        PDWORD RequiredSize,
        PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W DeviceInterfaceDetailDataW = NULL;
    DWORD sizeW = 0, bytesNeeded;
    BOOL ret = FALSE;

    TRACE("%s(%p, %p, %p, %d, %p, %p)\n", __FUNCTION__, DeviceInfoSet,
     DeviceInterfaceData, DeviceInterfaceDetailData,
     DeviceInterfaceDetailDataSize, RequiredSize, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
            set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInterfaceData ||
            DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
            !DeviceInterfaceData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInterfaceDetailData && (DeviceInterfaceDetailData->cbSize != sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A)))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if((DeviceInterfaceDetailData || DeviceInterfaceDetailDataSize != 0) &&
        (DeviceInterfaceDetailDataSize < (FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath) + sizeof(CHAR))))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    if (!DeviceInterfaceDetailData && DeviceInterfaceDetailDataSize)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }


    if (DeviceInterfaceDetailData != NULL)
    {
        struct DeviceInterface *deviceInterface = (struct DeviceInterface *)DeviceInterfaceData->Reserved;
        DWORD pathLength = lstrlenW(deviceInterface->SymbolicLink) + 1;

        if (pathLength > DeviceInterfaceDetailDataSize - FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath))
            pathLength = DeviceInterfaceDetailDataSize - FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath);

        sizeW = FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + pathLength * sizeof(WCHAR);
        DeviceInterfaceDetailDataW = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)MyMalloc(sizeW);
        if (!DeviceInterfaceDetailDataW)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        DeviceInterfaceDetailDataW->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
    }
    if (!DeviceInterfaceDetailData || (DeviceInterfaceDetailData && DeviceInterfaceDetailDataW))
    {
        ret = SetupDiGetDeviceInterfaceDetailW(
            DeviceInfoSet,
            DeviceInterfaceData,
            DeviceInterfaceDetailDataW,
            sizeW,
            &sizeW,
            DeviceInfoData);
        bytesNeeded = (sizeW - FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath)) / sizeof(WCHAR)
            + FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath);
        if (RequiredSize)
            *RequiredSize = bytesNeeded;
        if (ret && DeviceInterfaceDetailData && DeviceInterfaceDetailDataSize >= bytesNeeded)
        {
            if (!WideCharToMultiByte(
                CP_ACP, 0,
                DeviceInterfaceDetailDataW->DevicePath, -1,
                DeviceInterfaceDetailData->DevicePath, DeviceInterfaceDetailDataSize - FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_A, DevicePath),
                NULL, NULL))
            {
                ret = FALSE;
            }
        }
    }
    MyFree(DeviceInterfaceDetailDataW);

    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInterfaceDetailW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInterfaceDetailW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        PSP_DEVICE_INTERFACE_DETAIL_DATA_W DeviceInterfaceDetailData,
        DWORD DeviceInterfaceDetailDataSize,
        PDWORD RequiredSize,
        PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    BOOL ret = FALSE;

    TRACE("%s(%p, %p, %p, %d, %p, %p)\n", __FUNCTION__, DeviceInfoSet,
     DeviceInterfaceData, DeviceInterfaceDetailData,
     DeviceInterfaceDetailDataSize, RequiredSize, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
            set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInterfaceData ||
            DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
            !DeviceInterfaceData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DeviceInterfaceDetailData && DeviceInterfaceDetailData->cbSize != sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!DeviceInterfaceDetailData && DeviceInterfaceDetailDataSize)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if ((DeviceInterfaceDetailData != NULL)
        && (DeviceInterfaceDetailDataSize < (FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath)) + sizeof(WCHAR)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    else
    {
        struct DeviceInterface *deviceInterface = (struct DeviceInterface *)DeviceInterfaceData->Reserved;
        LPCWSTR devName = deviceInterface->SymbolicLink;
        DWORD sizeRequired = FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) +
            (lstrlenW(devName) + 1) * sizeof(WCHAR);

        if (RequiredSize)
            *RequiredSize = sizeRequired;
        if (sizeRequired > DeviceInterfaceDetailDataSize)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
        }
        else
        {
            strcpyW(DeviceInterfaceDetailData->DevicePath, devName);
            CharLowerW(DeviceInterfaceDetailData->DevicePath);
            TRACE("DevicePath is %s\n", debugstr_w(DeviceInterfaceDetailData->DevicePath));
            ret = TRUE;
        }
        if (DeviceInfoData)
        {
            memcpy(&DeviceInfoData->ClassGuid,
                &deviceInterface->DeviceInfo->ClassGuid,
                sizeof(GUID));
            DeviceInfoData->DevInst = deviceInterface->DeviceInfo->dnDevInst;
            DeviceInfoData->Reserved = (ULONG_PTR)deviceInterface->DeviceInfo;
        }
    }
    return ret;
}

struct PropertyMapEntry
{
    DWORD   regType;
    LPCSTR  nameA;
    LPCWSTR nameW;
    DEVPROPTYPE devPropType;
};

static struct PropertyMapEntry PropertyMap[] = {
    { REG_SZ, "DeviceDesc", REGSTR_VAL_DEVDESC, DEVPROP_TYPE_STRING },
    { REG_MULTI_SZ, "HardwareId", REGSTR_VAL_HARDWAREID, DEVPROP_TYPE_STRING_LIST },
    { REG_MULTI_SZ, "CompatibleIDs", REGSTR_VAL_COMPATIBLEIDS, DEVPROP_TYPE_STRING_LIST },
    { 0, NULL, NULL }, /* SPDRP_UNUSED0 */
    { REG_SZ, "Service", REGSTR_VAL_SERVICE, DEVPROP_TYPE_STRING },
    { 0, NULL, NULL }, /* SPDRP_UNUSED1 */
    { 0, NULL, NULL }, /* SPDRP_UNUSED2 */
    { REG_SZ, "Class", REGSTR_VAL_CLASS, DEVPROP_TYPE_STRING },
    { REG_SZ, "ClassGUID", REGSTR_VAL_CLASSGUID, DEVPROP_TYPE_GUID },
    { REG_SZ, "Driver", REGSTR_VAL_DRIVER, DEVPROP_TYPE_STRING },
    { REG_DWORD, "ConfigFlags", REGSTR_VAL_CONFIGFLAGS, DEVPROP_TYPE_UINT32 },
    { REG_SZ, "Mfg", REGSTR_VAL_MFG, DEVPROP_TYPE_STRING },
    { REG_SZ, "FriendlyName", REGSTR_VAL_FRIENDLYNAME, DEVPROP_TYPE_STRING },
    { REG_SZ, "LocationInformation", REGSTR_VAL_LOCATION_INFORMATION, DEVPROP_TYPE_STRING },
    { 0, NULL, NULL, DEVPROP_TYPE_STRING }, /* SPDRP_PHYSICAL_DEVICE_OBJECT_NAME */
    { REG_DWORD, "Capabilities", REGSTR_VAL_CAPABILITIES, DEVPROP_TYPE_INT32 },
    { REG_DWORD, "UINumber", REGSTR_VAL_UI_NUMBER, DEVPROP_TYPE_INT32 },
    { REG_MULTI_SZ, "UpperFilters", REGSTR_VAL_UPPERFILTERS, DEVPROP_TYPE_STRING_LIST },
    { REG_MULTI_SZ, "LowerFilters", REGSTR_VAL_LOWERFILTERS, DEVPROP_TYPE_STRING_LIST },
    { 0, NULL, NULL }, /* SPDRP_BUSTYPEGUID */
    { 0, NULL, NULL }, /* SPDRP_LEGACYBUSTYPE */
    { 0, NULL, NULL }, /* SPDRP_BUSNUMBER */
    { 0, NULL, NULL }, /* SPDRP_ENUMERATOR_NAME */
    { REG_BINARY, "Security", REGSTR_SECURITY },
    { 0, NULL, NULL }, /* SPDRP_SECURITY_SDS */
    { 0, NULL, NULL }, /* SPDRP_DEVTYPE */
    { 0, NULL, NULL }, /* SPDRP_EXCLUSIVE */
    { 0, NULL, NULL }, /* SPDRP_CHARACTERISTICS */
    { 0, NULL, NULL }, /* SPDRP_ADDRESS */
    { REG_SZ, "UINumberDescFormat", REGSTR_UI_NUMBER_DESC_FORMAT },
    { 0, NULL, NULL }, /* SPDRP_DEVICE_POWER_DATA */
    { 0, NULL, NULL, DEVPROP_TYPE_UINT32 }, /* SPDRP_REMOVAL_POLICY */
    { 0, NULL, NULL }, /* SPDRP_REMOVAL_POLICY_HW_DEFAULT */
    { 0, NULL, NULL }, /* SPDRP_REMOVAL_POLICY_OVERRIDE */
    { 0, NULL, NULL }, /* SPDRP_INSTALL_STATE */
    { 0, NULL, NULL }, /* unused */
    { REG_SZ, "ContainerId", L"ContainerId", DEVPROP_TYPE_GUID }, /* SPDRP_BASE_CONTAINERID */
};

#ifdef __LIBERNT__
static BOOL is_valid_property_type(DEVPROPTYPE prop_type)
{
    DWORD type = prop_type & DEVPROP_MASK_TYPE;
    DWORD typemod = prop_type & DEVPROP_MASK_TYPEMOD;

    if (type > MAX_DEVPROP_TYPE)
        return FALSE;
    if (typemod > MAX_DEVPROP_TYPEMOD)
        return FALSE;

    if (typemod == DEVPROP_TYPEMOD_ARRAY &&
        (type == DEVPROP_TYPE_EMPTY || type == DEVPROP_TYPE_NULL ||
         type == DEVPROP_TYPE_STRING || type == DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING))
        return FALSE;

    if (typemod == DEVPROP_TYPEMOD_LIST &&
        !(type == DEVPROP_TYPE_STRING || type == DEVPROP_TYPE_SECURITY_DESCRIPTOR_STRING))
        return FALSE;

    return TRUE;
}

static struct DeviceInfo *get_device_info(HDEVINFO devinfo, PSP_DEVINFO_DATA data)
{
    struct DeviceInfoSet *set = devinfo;
    struct DeviceInfo *device;

    if (!set || devinfo == INVALID_HANDLE_VALUE || set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (!data || data->cbSize != sizeof(*data) || !data->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    device = (struct DeviceInfo *)data->Reserved;
    if (device->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return device;
}

static struct DeviceInterface *get_device_interface(HDEVINFO devinfo, SP_DEVICE_INTERFACE_DATA *data)
{
    struct DeviceInfoSet *set = devinfo;
    struct DeviceInterface *iface;

    if (!set || devinfo == INVALID_HANDLE_VALUE || set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    if (!data || data->cbSize != sizeof(*data) || !data->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    iface = (struct DeviceInterface *)data->Reserved;
    if (!iface->DeviceInfo || iface->DeviceInfo->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return iface;
}

/***********************************************************************
 *              SetupDiRemoveDeviceInterface (SETUPAPI.@)
 */
BOOL WINAPI SetupDiRemoveDeviceInterface(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInterface *DevItf;
    HKEY hRefKey, hDevKey;
    LONG rc;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData);

    if (!(DevItf = get_device_interface(DeviceInfoSet, DeviceInterfaceData)))
        return FALSE;

    rc = SETUPDI_OpenInterfaceReferenceKey(DevItf, KEY_ALL_ACCESS, TRUE, &hRefKey, &hDevKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    RegDeleteTreeW(hRefKey, NULL);
    rc = RegDeleteKeyW(hRefKey, L"");
    RegCloseKey(hRefKey);
    RegDeleteKeyW(hDevKey, L"");
    RegCloseKey(hDevKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }

    DevItf->Flags |= SPINT_REMOVED;
    return TRUE;
}

/***********************************************************************
 *		SetupDiDeleteDeviceInterfaceData (SETUPAPI.@)
 */
BOOL WINAPI SetupDiDeleteDeviceInterfaceData(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInterface *DevItf;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData);

    if (!(DevItf = get_device_interface(DeviceInfoSet, DeviceInterfaceData)))
        return FALSE;

    RemoveEntryList(&DevItf->ListEntry);
    return DestroyDeviceInterface(DevItf);
}

/***********************************************************************
 *		SetupDiOpenDeviceInterfaceRegKey (SETUPAPI.@)
 */
HKEY WINAPI SetupDiOpenDeviceInterfaceRegKey(HDEVINFO DeviceInfoSet, PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
                                             DWORD Reserved, REGSAM samDesired)
{
    struct DeviceInterface *DevItf;
    HKEY hRefKey, hKey;
    LONG rc;

    TRACE("%s(%p %p %lu 0x%08lx)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData, Reserved, samDesired);

    if (!(DevItf = get_device_interface(DeviceInfoSet, DeviceInterfaceData)))
        return INVALID_HANDLE_VALUE;

    rc = SETUPDI_OpenInterfaceReferenceKey(DevItf, KEY_QUERY_VALUE, FALSE, &hRefKey, NULL);
    if (rc == ERROR_SUCCESS)
    {
        rc = RegOpenKeyExW(hRefKey, L"Device Parameters", 0, samDesired, &hKey);
        RegCloseKey(hRefKey);
    }
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return INVALID_HANDLE_VALUE;
    }
    return hKey;
}

static DWORD get_device_reg_properties(HKEY base_key, DEVPROPKEY *buf, DWORD buf_len, DWORD *req_len)
{
    HKEY properties;
    DEVPROPKEY *keys;
    LSTATUS error;
    DWORD i, count = 0;

    if (req_len)
        *req_len = 0;
    if ((error = RegOpenKeyExW(base_key, L"Properties", 0, KEY_ENUMERATE_SUB_KEYS, &properties)))
        return error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : error;

    keys = HeapAlloc(GetProcessHeap(), 0, sizeof(*keys) * buf_len);
    if (!keys && buf_len)
    {
        RegCloseKey(properties);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    for (i = 0; ; i++)
    {
        WCHAR guid_string[39];
        HKEY format_key;
        GUID guid;
        DWORD len, j;

        len = ARRAY_SIZE(guid_string);
        if ((error = RegEnumKeyExW(properties, i, guid_string, &len, NULL, NULL, NULL, NULL)))
        {
            if (error == ERROR_NO_MORE_ITEMS)
                error = ERROR_SUCCESS;
            break;
        }
        if ((error = RegOpenKeyExW(properties, guid_string, 0, KEY_ENUMERATE_SUB_KEYS, &format_key)))
            break;
        guid_string[37] = UNICODE_NULL;
        if (UuidFromStringW(&guid_string[1], &guid) != RPC_S_OK)
        {
            RegCloseKey(format_key);
            continue;
        }

        for (j = 0; ; j++)
        {
            DEVPROPID pid;
            WCHAR key_name[6];

            len = 5;
            if ((error = RegEnumKeyExW(format_key, j, key_name, &len, NULL, NULL, NULL, NULL)))
            {
                if (error == ERROR_NO_MORE_ITEMS)
                    error = ERROR_SUCCESS;
                break;
            }
            swscanf(key_name, L"%04X", &pid);
            if (++count <= buf_len)
            {
                keys[count - 1].fmtid = guid;
                keys[count - 1].pid = pid;
            }
        }
        RegCloseKey(format_key);
        if (error)
            break;
    }

    RegCloseKey(properties);
    if (!error)
    {
        if (req_len)
            *req_len = count;
        if (buf_len < count)
            error = ERROR_INSUFFICIENT_BUFFER;
        else if (count)
            memcpy(buf, keys, count * sizeof(*keys));
    }
    HeapFree(GetProcessHeap(), 0, keys);
    return error;
}

static DWORD get_device_reg_property(HKEY base_key, const DEVPROPKEY *prop_key,
                                     DEVPROPTYPE *prop_type, BYTE *buf, DWORD buf_size,
                                     DWORD *req_size, DWORD flags)
{
    WCHAR prop_path[55] = L"Properties\\";
    HKEY property;
    DWORD size = 0, value_type;
    LSTATUS error;

    if (!prop_key)
        return ERROR_INVALID_DATA;
    if (!prop_type || (!buf && buf_size))
        return ERROR_INVALID_USER_BUFFER;
    if (flags)
        return ERROR_INVALID_FLAGS;

    SETUPDI_GuidToString(&prop_key->fmtid, prop_path + 11);
    swprintf(prop_path + 49, ARRAY_SIZE(prop_path) - 49, L"\\%04X", prop_key->pid);
    if (!(error = RegOpenKeyExW(base_key, prop_path, 0, KEY_QUERY_VALUE, &property)))
    {
        size = buf_size;
        if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_BusReportedDeviceDesc))
            error = LntQueryDeviceText(property, NULL, FALSE, &value_type, buf, &size);
        else
            error = RegQueryValueExW(property, NULL, NULL, &value_type, buf, &size);
        RegCloseKey(property);
    }

    switch (error)
    {
        case ERROR_SUCCESS:
        case ERROR_MORE_DATA:
            *prop_type = value_type & 0xffff;
            error = (error == ERROR_MORE_DATA || !buf) ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS;
            break;
        case ERROR_FILE_NOT_FOUND:
            *prop_type = DEVPROP_TYPE_EMPTY;
            size = 0;
            error = ERROR_NOT_FOUND;
            break;
        default:
            *prop_type = DEVPROP_TYPE_EMPTY;
            size = 0;
            break;
    }

    if (req_size)
        *req_size = size;
    return error;
}

static DWORD set_device_reg_property(HKEY base_key, const DEVPROPKEY *key, DEVPROPTYPE type,
                                     const BYTE *buf, DWORD buf_size)
{
    HKEY properties, property;
    WCHAR prop_path[44];
    LSTATUS error;

    error = RegCreateKeyExW(base_key, L"Properties", 0, NULL, 0, KEY_READ | KEY_WRITE,
                            NULL, &properties, NULL);
    if (error)
        return error;

    SETUPDI_GuidToString(&key->fmtid, prop_path);
    swprintf(&prop_path[38], ARRAY_SIZE(prop_path) - 38, L"\\%04X", key->pid);
    switch (type)
    {
        case DEVPROP_TYPE_EMPTY:
            error = RegDeleteKeyW(properties, prop_path);
            break;
        case DEVPROP_TYPE_NULL:
            if (!(error = RegOpenKeyW(properties, prop_path, &property)))
            {
                error = RegDeleteValueW(property, NULL);
                RegCloseKey(property);
            }
            break;
        default:
            if (!(error = RegCreateKeyExW(properties, prop_path, 0, NULL, 0, KEY_READ | KEY_WRITE,
                                          NULL, &property, NULL)))
            {
                error = RegSetValueExW(property, NULL, 0, 0xffff0000 | (0xffff & type), buf, buf_size);
                RegCloseKey(property);
            }
            break;
    }

    RegCloseKey(properties);
    return error == ERROR_FILE_NOT_FOUND ? ERROR_NOT_FOUND : error;
}

BOOL WINAPI SetupDiGetDeviceInterfacePropertyKeys(HDEVINFO devinfo, SP_DEVICE_INTERFACE_DATA *iface_data,
                                                   DEVPROPKEY *buf, DWORD buf_len, DWORD *req_len, DWORD flags)
{
    DEVPROPKEY default_props[] = { DEVPKEY_DeviceInterface_Enabled,
                                   DEVPKEY_DeviceInterface_ClassGuid,
                                   DEVPKEY_Device_InstanceId };
    struct DeviceInterface *iface;
    HKEY key;
    DWORD error, required = 0;

    if (!(iface = get_device_interface(devinfo, iface_data)))
        return FALSE;
    if (flags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (!buf && buf_len)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    error = SETUPDI_OpenInterfaceReferenceKey(iface, KEY_QUERY_VALUE, FALSE, &key, NULL);
    if (error != ERROR_SUCCESS)
    {
        SetLastError(error);
        return FALSE;
    }
    error = get_device_reg_properties(key, buf, buf_len, &required);
    RegCloseKey(key);
    if (!error || error == ERROR_INSUFFICIENT_BUFFER)
    {
        required += ARRAY_SIZE(default_props);
        if (required <= buf_len)
            memcpy(&buf[required - ARRAY_SIZE(default_props)], default_props, sizeof(default_props));
        else
            error = ERROR_INSUFFICIENT_BUFFER;
    }
    if (req_len)
        *req_len = required;
    SetLastError(error);
    return !error;
}

BOOL WINAPI SetupDiGetDeviceInterfacePropertyW(HDEVINFO devinfo, SP_DEVICE_INTERFACE_DATA *iface_data,
                                                const DEVPROPKEY *key, DEVPROPTYPE *type, BYTE *buf,
                                                DWORD buf_size, DWORD *req_size, DWORD flags)
{
    struct DeviceInterface *iface;
    HKEY reg_key;
    DWORD error = ERROR_SUCCESS;

    if (!(iface = get_device_interface(devinfo, iface_data)))
        return FALSE;
    if (!type || (!buf && buf_size))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!key)
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (flags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (IsEqualDevPropKey(*key, DEVPKEY_DeviceInterface_Enabled))
    {
        *type = DEVPROP_TYPE_BOOLEAN;
        if (buf_size >= sizeof(DEVPROP_BOOLEAN))
            *buf = (iface->Flags & SPINT_ACTIVE) ? DEVPROP_TRUE : DEVPROP_FALSE;
        else
            error = ERROR_INSUFFICIENT_BUFFER;
        if (req_size)
            *req_size = sizeof(DEVPROP_BOOLEAN);
    }
    else if (IsEqualDevPropKey(*key, DEVPKEY_DeviceInterface_ClassGuid))
    {
        *type = DEVPROP_TYPE_GUID;
        if (buf_size >= sizeof(iface->InterfaceClassGuid))
            memcpy(buf, &iface->InterfaceClassGuid, sizeof(iface->InterfaceClassGuid));
        else
            error = ERROR_INSUFFICIENT_BUFFER;
        if (req_size)
            *req_size = sizeof(GUID);
    }
    else if (IsEqualDevPropKey(*key, DEVPKEY_Device_InstanceId))
    {
        DWORD size = (wcslen(iface->DeviceInfo->instanceId) + 1) * sizeof(WCHAR);

        *type = DEVPROP_TYPE_STRING;
        if (buf_size >= size)
            wcscpy((WCHAR *)buf, iface->DeviceInfo->instanceId);
        else
            error = ERROR_INSUFFICIENT_BUFFER;
        if (req_size)
            *req_size = size;
    }
    else
    {
        error = SETUPDI_OpenInterfaceReferenceKey(iface, KEY_QUERY_VALUE, FALSE, &reg_key, NULL);
        if (error == ERROR_SUCCESS)
        {
            error = get_device_reg_property(reg_key, key, type, buf, buf_size, req_size, flags);
            RegCloseKey(reg_key);
        }
    }

    SetLastError(error);
    return !error;
}

BOOL WINAPI SetupDiSetDeviceInterfacePropertyW(HDEVINFO devinfo, SP_DEVICE_INTERFACE_DATA *iface_data,
                                                const DEVPROPKEY *key, DEVPROPTYPE type, const BYTE *buf,
                                                DWORD buf_size, DWORD flags)
{
    struct DeviceInterface *iface;
    HKEY reg_key;
    DWORD error;

    if (!(iface = get_device_interface(devinfo, iface_data)))
        return FALSE;
    if (buf_size && !buf)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!key || !is_valid_property_type(type) ||
        (!(buf && buf_size) && type != DEVPROP_TYPE_EMPTY && type != DEVPROP_TYPE_NULL) ||
        (buf && buf_size && (type == DEVPROP_TYPE_EMPTY || type == DEVPROP_TYPE_NULL)))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (flags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (IsEqualDevPropKey(*key, DEVPKEY_DeviceInterface_Enabled))
    {
        DEVPROP_BOOLEAN value;

        if (type != DEVPROP_TYPE_BOOLEAN || buf_size != sizeof(value) || !buf)
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        value = *(const DEVPROP_BOOLEAN *)buf;
        if (value != DEVPROP_FALSE && value != DEVPROP_TRUE)
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        error = !!(iface->Flags & SPINT_ACTIVE) == !!value ? ERROR_SUCCESS : ERROR_ACCESS_DENIED;
        SetLastError(error);
        return !error;
    }

    error = SETUPDI_OpenInterfaceReferenceKey(iface, KEY_READ | KEY_WRITE, FALSE, &reg_key, NULL);
    if (error == ERROR_SUCCESS)
    {
        error = set_device_reg_property(reg_key, key, type, buf, buf_size);
        RegCloseKey(reg_key);
    }
    SetLastError(error);
    return !error;
}

static DWORD get_device_property(struct DeviceInfo *device, HDEVINFO devinfo,
                                 PSP_DEVINFO_DATA device_data, const DEVPROPKEY *prop_key,
                                 DEVPROPTYPE *prop_type, BYTE *buf, DWORD buf_size,
                                 DWORD *req_size, DWORD flags);

BOOL WINAPI SetupDiGetDevicePropertyKeys(HDEVINFO devinfo, PSP_DEVINFO_DATA device_data,
                                         DEVPROPKEY *keys, DWORD keys_len, DWORD *required, DWORD flags)
{
    struct DeviceInfoSet *set = devinfo;
    struct DeviceInfo *device;
    DEVPROPKEY *all_keys;
    DEVPROPTYPE type;
    HKEY key;
    DWORD error, custom = 0, count = 0, size, i;

    if (flags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (!keys && keys_len)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!(device = get_device_info(devinfo, device_data)))
        return FALSE;

    key = SETUPDI_OpenDevKey(set->HKLM, device, KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE)
        return FALSE;
    error = get_device_reg_properties(key, NULL, 0, &custom);
    if (error == ERROR_INSUFFICIENT_BUFFER)
        error = ERROR_SUCCESS;
    all_keys = NULL;
    if (!error)
    {
        all_keys = HeapAlloc(GetProcessHeap(), 0, (ARRAY_SIZE(PropertyMap) + 1 + custom) * sizeof(*all_keys));
        if (!all_keys)
            error = ERROR_NOT_ENOUGH_MEMORY;
    }
    if (!error)
    {
        for (i = 0; i < ARRAY_SIZE(PropertyMap); i++)
        {
            DEVPROPKEY prop_key = DEVPKEY_Device_DeviceDesc;

            if (!PropertyMap[i].devPropType)
                continue;
            prop_key.pid = i + 2;
            size = 0;
            if (get_device_property(device, devinfo, device_data, &prop_key, &type, NULL, 0, &size, 0) ==
                ERROR_INSUFFICIENT_BUFFER)
                all_keys[count++] = prop_key;
        }
        all_keys[count++] = DEVPKEY_Device_InstanceId;
        if (custom)
        {
            error = get_device_reg_properties(key, all_keys + count, custom, &custom);
            if (!error)
            {
                DWORD builtin = count, j;

                for (i = 0; i < custom; i++)
                {
                    for (j = 0; j < builtin; j++)
                    {
                        if (IsEqualDevPropKey(all_keys[j], all_keys[builtin + i]))
                            break;
                    }
                    if (j == builtin)
                        all_keys[count++] = all_keys[builtin + i];
                }
            }
        }
    }
    RegCloseKey(key);
    if (!error)
    {
        if (required)
            *required = count;
        if (keys_len < count)
            error = ERROR_INSUFFICIENT_BUFFER;
        else
            memcpy(keys, all_keys, count * sizeof(*keys));
    }
    HeapFree(GetProcessHeap(), 0, all_keys);
    SetLastError(error);
    return !error;
}

static DWORD get_device_property(struct DeviceInfo *device, HDEVINFO devinfo,
                                 PSP_DEVINFO_DATA device_data, const DEVPROPKEY *prop_key,
                                 DEVPROPTYPE *prop_type, BYTE *buf, DWORD buf_size,
                                 DWORD *req_size, DWORD flags)
{
    struct DeviceInfoSet *set = devinfo;
    HKEY key;
    DWORD error = ERROR_SUCCESS;

    if (!prop_key)
        return ERROR_INVALID_DATA;
    if (!prop_type || (!buf && buf_size))
        return ERROR_INVALID_USER_BUFFER;
    if (flags)
        return ERROR_INVALID_FLAGS;

    if (IsEqualDevPropKey(*prop_key, DEVPKEY_NAME))
    {
        error = get_device_property(device, devinfo, device_data, &DEVPKEY_Device_FriendlyName, prop_type, buf, buf_size, req_size, flags);
        if (error == ERROR_NOT_FOUND)
            error = get_device_property(device, devinfo, device_data, &DEVPKEY_Device_DeviceDesc, prop_type, buf, buf_size, req_size, flags);
        return error;
    }
    if (IsEqualGUID(&prop_key->fmtid, &DEVPKEY_Device_DeviceDesc.fmtid) && prop_key->pid >= 2)
    {
        DWORD reg_prop = prop_key->pid - 2, size, type;

        if (reg_prop >= ARRAY_SIZE(PropertyMap) || !PropertyMap[reg_prop].devPropType)
            goto custom_property;
        type = PropertyMap[reg_prop].devPropType;
        if (type == DEVPROP_TYPE_GUID)
        {
            WCHAR guid_string[39];

            size = sizeof(GUID);
            if (!SetupDiGetDeviceRegistryPropertyW(devinfo, device_data, reg_prop, NULL,
                                                   (BYTE *)guid_string, sizeof(guid_string), NULL))
                error = GetLastError();
            else if (buf_size >= sizeof(GUID))
            {
                if (guid_string[0] == L'{' && guid_string[37] == L'}')
                {
                    guid_string[37] = UNICODE_NULL;
                    UuidFromStringW(&guid_string[1], (GUID *)buf);
                }
                else
                    error = ERROR_INVALID_DATA;
            }
            else
                error = ERROR_INSUFFICIENT_BUFFER;
        }
        else if (!SetupDiGetDeviceRegistryPropertyW(devinfo, device_data, reg_prop, NULL,
                                                    buf, buf_size, &size))
            error = GetLastError();

        if (error != ERROR_INVALID_DATA)
        {
            *prop_type = type;
            if (req_size)
                *req_size = size;
        }
        else
            error = ERROR_NOT_FOUND;
        return error;
    }
    if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_InstanceId))
    {
        DWORD size = (wcslen(device->instanceId) + 1) * sizeof(WCHAR);

        *prop_type = DEVPROP_TYPE_STRING;
        if (buf_size >= size)
            wcscpy((WCHAR *)buf, device->instanceId);
        else
            error = ERROR_INSUFFICIENT_BUFFER;
        if (req_size)
            *req_size = size;
        return error;
    }
#ifdef __LIBERNT__
    if (IsEqualGUID(&prop_key->fmtid, &DEVPKEY_Device_DriverDate.fmtid) &&
        prop_key->pid >= DEVPKEY_Device_DriverDate.pid && prop_key->pid <= DEVPKEY_Device_DriverCoInstallers.pid)
    {
        static const struct
        {
            LPCWSTR Name;
            DEVPROPTYPE Type;
        } DriverValues[] =
        {
            { REGSTR_DRIVER_DATE_DATA, DEVPROP_TYPE_FILETIME },
            { REGSTR_DRIVER_VERSION, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_DRVDESC, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_INFPATH, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_INFSECTION, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_INFSECTIONEXT, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_MATCHINGDEVID, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_PROVIDER_NAME, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_ENUMPROPPAGES_32, DEVPROP_TYPE_STRING },
            { REGSTR_VAL_COINSTALLERS_32, DEVPROP_TYPE_STRING_LIST },
        };
        DWORD Index = prop_key->pid - DEVPKEY_Device_DriverDate.pid;
        DWORD size = buf_size;

        key = SETUPDI_OpenDrvKey(set->HKLM, device, KEY_QUERY_VALUE);
        if (key == INVALID_HANDLE_VALUE)
            return ERROR_NOT_FOUND;
        error = RegQueryValueExW(key, DriverValues[Index].Name, NULL, NULL, buf, &size);
        RegCloseKey(key);
        if (error == ERROR_FILE_NOT_FOUND)
            return ERROR_NOT_FOUND;
        if (error == ERROR_MORE_DATA || (error == ERROR_SUCCESS && !buf && size))
            error = ERROR_INSUFFICIENT_BUFFER;
        if (error == ERROR_SUCCESS || error == ERROR_INSUFFICIENT_BUFFER)
        {
            *prop_type = DriverValues[Index].Type;
            if (req_size)
                *req_size = size;
        }
        return error;
    }
    if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_ContainerId))
    {
        error = get_device_property(device, devinfo, device_data, &DEVPKEY_Device_BaseContainerId,
                                    prop_type, buf, buf_size, req_size, flags);
        return error == ERROR_FILE_NOT_FOUND ? ERROR_NOT_FOUND : error;
    }
    if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_Parent) ||
        IsEqualDevPropKey(*prop_key, DEVPKEY_Device_Siblings) ||
        IsEqualDevPropKey(*prop_key, DEVPKEY_Device_Children))
    {
        WCHAR id[MAX_DEVICE_ID_LEN];
        DEVINST node = 0, parent = 0;
        DWORD size = 0, len;
        BOOL list = !IsEqualDevPropKey(*prop_key, DEVPKEY_Device_Parent);
        CONFIGRET cr;

        if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_Children))
            cr = CM_Get_Child_Ex(&node, device->dnDevInst, 0, set->hMachine);
        else
        {
            cr = CM_Get_Parent_Ex(&parent, device->dnDevInst, 0, set->hMachine);
            if (cr == CR_SUCCESS && list)
                cr = CM_Get_Child_Ex(&node, parent, 0, set->hMachine);
            else
                node = parent;
        }

        while (cr == CR_SUCCESS && node)
        {
            if (!list || node != device->dnDevInst)
            {
                if (CM_Get_Device_ID_ExW(node, id, ARRAY_SIZE(id), 0, set->hMachine) != CR_SUCCESS)
                    break;
                len = (wcslen(id) + 1) * sizeof(WCHAR);
                if (buf && size + len <= buf_size)
                    memcpy(buf + size, id, len);
                size += len;
            }
            if (!list)
                break;
            if (CM_Get_Sibling_Ex(&node, node, 0, set->hMachine) != CR_SUCCESS)
                break;
        }

        if (!size)
            return ERROR_NOT_FOUND;
        if (list)
        {
            if (buf && size + sizeof(WCHAR) <= buf_size)
                *(WCHAR *)(buf + size) = UNICODE_NULL;
            size += sizeof(WCHAR);
        }
        *prop_type = list ? DEVPROP_TYPE_STRING_LIST : DEVPROP_TYPE_STRING;
        if (req_size)
            *req_size = size;
        return size <= buf_size ? ERROR_SUCCESS : ERROR_INSUFFICIENT_BUFFER;
    }
#else
    if (IsEqualDevPropKey(*prop_key, DEVPKEY_Device_ContainerId))
        return get_device_property(device, devinfo, device_data, &DEVPKEY_Device_BaseContainerId,
                                   prop_type, buf, buf_size, req_size, flags);
#endif

custom_property:
    key = SETUPDI_OpenDevKey(set->HKLM, device, KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE)
        return GetLastError();
    error = get_device_reg_property(key, prop_key, prop_type, buf, buf_size, req_size, flags);
    RegCloseKey(key);
    return error;
}

BOOL WINAPI SetupDiGetDevicePropertyW(HDEVINFO devinfo, PSP_DEVINFO_DATA device_data,
                                      const DEVPROPKEY *prop_key, DEVPROPTYPE *prop_type,
                                      BYTE *prop_buffer, DWORD prop_buffer_size,
                                      DWORD *required_size, DWORD flags)
{
    struct DeviceInfo *device;
    DWORD error;

    if (!(device = get_device_info(devinfo, device_data)))
        return FALSE;
    error = get_device_property(device, devinfo, device_data, prop_key, prop_type,
                                prop_buffer, prop_buffer_size, required_size, flags);
    SetLastError(error);
    return !error;
}

#ifdef __LIBERNT__
static DWORD SETUPDI_GetReadOnlyRegistryPropertyError(IN DWORD Property);

#endif
BOOL WINAPI SetupDiSetDevicePropertyW(HDEVINFO devinfo, PSP_DEVINFO_DATA device_data,
                                      const DEVPROPKEY *key, DEVPROPTYPE type,
                                      const BYTE *buffer, DWORD size, DWORD flags)
{
    struct DeviceInfoSet *set = devinfo;
    struct DeviceInfo *device;
    HKEY reg_key;
    DWORD error;

    if (!(device = get_device_info(devinfo, device_data)))
        return FALSE;
    if (!key || !is_valid_property_type(type) ||
        (buffer && !size && type != DEVPROP_TYPE_EMPTY && type != DEVPROP_TYPE_NULL) ||
        (buffer && size && (type == DEVPROP_TYPE_EMPTY || type == DEVPROP_TYPE_NULL)))
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (size && !buffer)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (flags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

#ifdef __LIBERNT__
    if (IsEqualDevPropKey(*key, DEVPKEY_Device_InstanceId) ||
        IsEqualDevPropKey(*key, DEVPKEY_Device_Parent) ||
        IsEqualDevPropKey(*key, DEVPKEY_Device_Siblings) ||
        IsEqualDevPropKey(*key, DEVPKEY_Device_BusReportedDeviceDesc) ||
        IsEqualDevPropKey(*key, DEVPKEY_Device_Children) ||
        IsEqualDevPropKey(*key, DEVPKEY_Device_ContainerId))
    {
        DEVPROPTYPE CurrentType;
        DWORD CurrentSize = 0;
        BYTE *Current;
        BOOL Same = FALSE;

        if (get_device_property(device, devinfo, device_data, key, &CurrentType, NULL, 0, &CurrentSize, 0) ==
                ERROR_INSUFFICIENT_BUFFER &&
            CurrentType == type && CurrentSize == size &&
            (Current = HeapAlloc(GetProcessHeap(), 0, CurrentSize)))
        {
            if (get_device_property(device, devinfo, device_data, key, &CurrentType, Current, CurrentSize,
                                    &CurrentSize, 0) == ERROR_SUCCESS &&
                !memcmp(Current, buffer, size))
            {
                Same = TRUE;
            }
            HeapFree(GetProcessHeap(), 0, Current);
        }
        if (Same)
        {
            SetLastError(ERROR_SUCCESS);
            return TRUE;
        }
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    if (IsEqualGUID(&key->fmtid, &DEVPKEY_Device_DeviceDesc.fmtid) && key->pid >= 2 &&
        SETUPDI_GetReadOnlyRegistryPropertyError(key->pid - 2) != ERROR_SUCCESS)
    {
        SetLastError(SETUPDI_GetReadOnlyRegistryPropertyError(key->pid - 2));
        return FALSE;
    }

    if (IsEqualGUID(&key->fmtid, &DEVPKEY_Device_DeviceDesc.fmtid) && key->pid >= 2 &&
        key->pid - 2 < ARRAY_SIZE(PropertyMap) && PropertyMap[key->pid - 2].devPropType &&
        (type == DEVPROP_TYPE_EMPTY || type == DEVPROP_TYPE_NULL))
    {
        DEVPROPTYPE CurrentType;
        DWORD CurrentSize = 0;

        error = get_device_property(device, devinfo, device_data, key, &CurrentType, NULL, 0, &CurrentSize, 0);
        if (error != ERROR_SUCCESS && error != ERROR_INSUFFICIENT_BUFFER)
        {
            SetLastError(error);
            return FALSE;
        }
        if (!SetupDiSetDeviceRegistryPropertyW(devinfo, device_data, key->pid - 2, NULL, 0))
            return FALSE;
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }

    if (IsEqualGUID(&key->fmtid, &DEVPKEY_Device_DeviceDesc.fmtid) && key->pid >= 2 &&
        key->pid - 2 < ARRAY_SIZE(PropertyMap) && PropertyMap[key->pid - 2].devPropType &&
        PropertyMap[key->pid - 2].devPropType == type)
    {
        WCHAR guid_string[39];
        BOOL ret;

        if (type == DEVPROP_TYPE_GUID)
        {
            if (size != sizeof(GUID))
            {
                SetLastError(ERROR_INVALID_DATA);
                return FALSE;
            }
            pSetupStringFromGuid((LPGUID)buffer, guid_string, ARRAY_SIZE(guid_string));
            ret = SetupDiSetDeviceRegistryPropertyW(devinfo, device_data, key->pid - 2,
                                                    (const BYTE *)guid_string, sizeof(guid_string));
        }
        else
        {
            ret = SetupDiSetDeviceRegistryPropertyW(devinfo, device_data, key->pid - 2, buffer, size);
        }
        if (ret)
            SetLastError(ERROR_SUCCESS);
        return ret;
    }

#endif
    reg_key = SETUPDI_OpenDevKey(set->HKLM, device, KEY_READ | KEY_WRITE);
    if (reg_key == INVALID_HANDLE_VALUE)
        return FALSE;
    error = set_device_reg_property(reg_key, key, type, buffer, size);
    RegCloseKey(reg_key);
    SetLastError(error);
    return !error;
}
#endif

/***********************************************************************
 *		SetupDiGetDeviceRegistryPropertyA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceRegistryPropertyA(
        HDEVINFO  DeviceInfoSet,
        PSP_DEVINFO_DATA  DeviceInfoData,
        DWORD   Property,
        PDWORD  PropertyRegDataType,
        PBYTE   PropertyBuffer,
        DWORD   PropertyBufferSize,
        PDWORD  RequiredSize)
{
    BOOL ret;
    BOOL bIsStringProperty;
    DWORD RegType;
    DWORD RequiredSizeA, RequiredSizeW;
    DWORD PropertyBufferSizeW = 0;
    PBYTE PropertyBufferW = NULL;

    TRACE("%s(%p %p %d %p %p %d %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
        Property, PropertyRegDataType, PropertyBuffer, PropertyBufferSize,
        RequiredSize);

    if (PropertyBufferSize != 0)
    {
        PropertyBufferSizeW = PropertyBufferSize * 2;
        PropertyBufferW = HeapAlloc(GetProcessHeap(), 0, PropertyBufferSizeW);
        if (!PropertyBufferW)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }

    ret = SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet,
                                            DeviceInfoData,
                                            Property,
                                            &RegType,
                                            PropertyBufferW,
                                            PropertyBufferSizeW,
                                            &RequiredSizeW);

    if (ret || GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        bIsStringProperty = (RegType == REG_SZ || RegType == REG_MULTI_SZ || RegType == REG_EXPAND_SZ);

        if (bIsStringProperty)
           RequiredSizeA = RequiredSizeW / sizeof(WCHAR);
        else
            RequiredSizeA = RequiredSizeW;
        if (RequiredSize)
            *RequiredSize = RequiredSizeA;
        if (PropertyRegDataType)
            *PropertyRegDataType = RegType;
    }

    if (!ret)
    {
        HeapFree(GetProcessHeap(), 0, PropertyBufferW);
        return ret;
    }

    if (RequiredSizeA <= PropertyBufferSize)
    {
        if (bIsStringProperty && PropertyBufferSize > 0)
        {
            if (WideCharToMultiByte(CP_ACP, 0, (LPWSTR)PropertyBufferW, RequiredSizeW / sizeof(WCHAR), (LPSTR)PropertyBuffer, PropertyBufferSize, NULL, NULL) == 0)
            {
                /* Last error is already set by WideCharToMultiByte */
                ret = FALSE;
            }
        }
        else
            memcpy(PropertyBuffer, PropertyBufferW, RequiredSizeA);
    }
    else
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        ret = FALSE;
    }

    HeapFree(GetProcessHeap(), 0, PropertyBufferW);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceRegistryPropertyW (SETUPAPI.@)
 */
/* Windows keeps no class name in an instance key: it is the Class value of the class key ClassGUID names */
static HKEY SETUPDI_OpenDeviceClassKey(HKEY hRoot, HKEY hInstanceKey)
{
    WCHAR szGuid[40];
    WCHAR szPath[ARRAYSIZE(REGSTR_PATH_CLASS_NT) + 1 + ARRAYSIZE(szGuid)];
    DWORD dwSize = sizeof(szGuid);
    DWORD dwType;
    HKEY hClassKey = NULL;

    if (RegQueryValueExW(hInstanceKey, REGSTR_VAL_CLASSGUID, NULL, &dwType, (LPBYTE)szGuid, &dwSize) == ERROR_SUCCESS &&
        dwType == REG_SZ && dwSize >= 2 * sizeof(WCHAR))
    {
        szGuid[min(dwSize / sizeof(WCHAR), ARRAYSIZE(szGuid) - 1)] = UNICODE_NULL;
        snprintfW(szPath, ARRAYSIZE(szPath), L"%s\\%s", REGSTR_PATH_CLASS_NT, szGuid);
        if (RegOpenKeyExW(hRoot, szPath, 0, KEY_QUERY_VALUE, &hClassKey) != ERROR_SUCCESS)
            hClassKey = NULL;
    }
    RegCloseKey(hInstanceKey);
    return hClassKey;
}

BOOL WINAPI SetupDiGetDeviceRegistryPropertyW(
        HDEVINFO  DeviceInfoSet,
        PSP_DEVINFO_DATA  DeviceInfoData,
        DWORD   Property,
        PDWORD  PropertyRegDataType,
        PBYTE   PropertyBuffer,
        DWORD   PropertyBufferSize,
        PDWORD  RequiredSize)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *devInfo;
    CONFIGRET cr;
    LONG lError = ERROR_SUCCESS;
    DWORD size;

    TRACE("%s(%p %p %d %p %p %d %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
        Property, PropertyRegDataType, PropertyBuffer, PropertyBufferSize,
        RequiredSize);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Property >= SPDRP_MAXIMUM_PROPERTY)
    {
        SetLastError(ERROR_INVALID_REG_PROPERTY);
        return FALSE;
    }

    if (PropertyBufferSize && PropertyBuffer == NULL)
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }

    devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;

    if (Property == SPDRP_ENUMERATOR_NAME)
    {
        LPCWSTR Separator = strchrW(devInfo->instanceId, '\\');
        DWORD Length = Separator ? (DWORD)(Separator - devInfo->instanceId) : strlenW(devInfo->instanceId);

        if (!Length)
        {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        size = (Length + 1) * sizeof(WCHAR);
        if (PropertyRegDataType)
            *PropertyRegDataType = REG_SZ;
        if (RequiredSize)
            *RequiredSize = size;
        if (!PropertyBuffer || PropertyBufferSize < size)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        memcpy(PropertyBuffer, devInfo->instanceId, Length * sizeof(WCHAR));
        ((LPWSTR)PropertyBuffer)[Length] = UNICODE_NULL;
        return TRUE;
    }

    if (Property == SPDRP_UNUSED0 || Property == SPDRP_UNUSED1 || Property == SPDRP_UNUSED2)
    {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }

    if (Property < sizeof(PropertyMap) / sizeof(PropertyMap[0])
        && PropertyMap[Property].nameW)
    {
        HKEY hKey;
        size = PropertyBufferSize;
        hKey = SETUPDI_OpenDevKey(set->HKLM, devInfo, KEY_QUERY_VALUE);
        if (hKey == INVALID_HANDLE_VALUE)
            return FALSE;
        if (Property == SPDRP_CLASS)
            hKey = SETUPDI_OpenDeviceClassKey(set->HKLM, hKey);
        if (hKey != NULL)
        {
            if (Property == SPDRP_DEVICEDESC || Property == SPDRP_LOCATION_INFORMATION)
                lError = LntQueryDeviceText(hKey, PropertyMap[Property].nameW, FALSE, PropertyRegDataType, PropertyBuffer, &size);
            else
                lError = RegQueryValueExW(hKey, PropertyMap[Property].nameW, NULL, PropertyRegDataType, PropertyBuffer, &size);
            RegCloseKey(hKey);
        }
        else
        {
            size = 0;
            lError = ERROR_FILE_NOT_FOUND;
        }

        if (RequiredSize)
            *RequiredSize = size;

        switch (lError)
        {
            case ERROR_SUCCESS:
                if (PropertyBuffer == NULL && size != 0)
                    lError = ERROR_INSUFFICIENT_BUFFER;
                break;
            case ERROR_MORE_DATA:
                lError = ERROR_INSUFFICIENT_BUFFER;
                break;
            case ERROR_FILE_NOT_FOUND:
                lError = ERROR_INVALID_DATA;
                break;
            default:
                break;
        }
    }
    else
    {
        size = PropertyBufferSize;

        cr = CM_Get_DevNode_Registry_Property_ExW(devInfo->dnDevInst,
                                                  Property + (CM_DRP_DEVICEDESC - SPDRP_DEVICEDESC),
                                                  PropertyRegDataType,
                                                  PropertyBuffer,
                                                  &size,
                                                  0,
                                                  set->hMachine);
        if ((cr == CR_SUCCESS) || (cr == CR_BUFFER_SMALL))
        {
            if (RequiredSize)
                *RequiredSize = size;
        }

        if (cr != CR_SUCCESS)
        {
            switch (cr)
            {
                case CR_INVALID_DEVINST:
                    lError = ERROR_NO_SUCH_DEVINST;
                    break;

                case CR_INVALID_PROPERTY:
                    lError = ERROR_INVALID_REG_PROPERTY;
                    break;

                case CR_BUFFER_SMALL:
                    lError = ERROR_INSUFFICIENT_BUFFER;
                    break;

                default :
                    lError = ERROR_INVALID_DATA;
                    break;
            }
        }
    }

    SetLastError(lError);
    return (lError == ERROR_SUCCESS);
}

/***********************************************************************
 *		Internal for SetupDiSetDeviceRegistryPropertyA/W
 */
#ifdef __LIBERNT__
static DWORD
SETUPDI_GetReadOnlyRegistryPropertyError(
    IN DWORD Property)
{
    switch (Property)
    {
        case SPDRP_CAPABILITIES:
        case SPDRP_UI_NUMBER:
        case SPDRP_PHYSICAL_DEVICE_OBJECT_NAME:
            return ERROR_ACCESS_DENIED;

        case SPDRP_BASE_CONTAINERID:
            return ERROR_INVALID_REG_PROPERTY;

        default:
            return ERROR_SUCCESS;
    }
}

#endif
BOOL WINAPI IntSetupDiSetDeviceRegistryPropertyAW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Property,
        const BYTE *PropertyBuffer,
        DWORD PropertyBufferSize,
        BOOL isAnsi)
{
    BOOL ret = FALSE;
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;

    TRACE("%s(%p %p %d %p %d)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, Property,
        PropertyBuffer, PropertyBufferSize);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;

#ifdef __LIBERNT__
    if (SETUPDI_GetReadOnlyRegistryPropertyError(Property) != ERROR_SUCCESS || Property == SPDRP_CLASS)
    {
        SetLastError(ERROR_INVALID_REG_PROPERTY);
        return FALSE;
    }

#endif
    if (Property < sizeof(PropertyMap) / sizeof(PropertyMap[0])
        && PropertyMap[Property].nameW
        && PropertyMap[Property].nameA)
    {
        HKEY hKey;
        LONG l;
        hKey = SETUPDI_OpenDevKey(set->HKLM, deviceInfo, KEY_SET_VALUE);
        if (hKey == INVALID_HANDLE_VALUE)
            return FALSE;
        /* Write new data */
        if (!PropertyBuffer && !PropertyBufferSize)
        {
            l = RegDeleteValueW(hKey, PropertyMap[Property].nameW);
            if (l == ERROR_FILE_NOT_FOUND)
                l = ERROR_INVALID_DATA;
        }
        else if (isAnsi)
        {
            l = RegSetValueExA(
                hKey, PropertyMap[Property].nameA, 0,
                    PropertyMap[Property].regType, PropertyBuffer,
                    PropertyBufferSize);
        }
        else
        {
            l = RegSetValueExW(
                hKey, PropertyMap[Property].nameW, 0,
                    PropertyMap[Property].regType, PropertyBuffer,
                    PropertyBufferSize);
        }
        if (!l)
            ret = TRUE;
        else
            SetLastError(l);
        RegCloseKey(hKey);
    }
    else
    {
        ERR("Property 0x%lx not implemented\n", Property);
        SetLastError(ERROR_INVALID_REG_PROPERTY);
    }

    TRACE("Returning %d\n", ret);
    return ret;
}
/***********************************************************************
 *		SetupDiSetDeviceRegistryPropertyA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiSetDeviceRegistryPropertyA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Property,
        const BYTE *PropertyBuffer,
        DWORD PropertyBufferSize)
{
    return IntSetupDiSetDeviceRegistryPropertyAW(DeviceInfoSet,
                                                 DeviceInfoData,
                                                 Property,
                                                 PropertyBuffer,
                                                 PropertyBufferSize,
                                                 TRUE);
}

/***********************************************************************
 *		SetupDiSetDeviceRegistryPropertyW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiSetDeviceRegistryPropertyW(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Property,
        const BYTE *PropertyBuffer,
        DWORD PropertyBufferSize)
{
    return IntSetupDiSetDeviceRegistryPropertyAW(DeviceInfoSet,
                                                 DeviceInfoData,
                                                 Property,
                                                 PropertyBuffer,
                                                 PropertyBufferSize,
                                                 FALSE);
}

/***********************************************************************
 *		SetupDiInstallClassA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiInstallClassA(
        HWND hwndParent,
        PCSTR InfFileName,
        DWORD Flags,
        HSPFILEQ FileQueue)
{
    return SetupDiInstallClassExA(hwndParent, InfFileName, Flags, FileQueue, NULL, NULL, NULL);
}

/***********************************************************************
 *		SetupDiInstallClassExA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiInstallClassExA(
    IN HWND hwndParent OPTIONAL,
    IN PCSTR InfFileName OPTIONAL,
    IN DWORD Flags,
    IN HSPFILEQ FileQueue OPTIONAL,
    IN CONST GUID *InterfaceClassGuid OPTIONAL,
    IN PVOID Reserved1,
    IN PVOID Reserved2)
{
    PWSTR InfFileNameW = NULL;
    BOOL Result;

    if (!InfFileName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    else
    {
        InfFileNameW = pSetupMultiByteToUnicode(InfFileName, CP_ACP);
        if (InfFileNameW == NULL)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }

    Result = SetupDiInstallClassExW(hwndParent, InfFileNameW, Flags,
        FileQueue, InterfaceClassGuid, Reserved1, Reserved2);

    MyFree(InfFileNameW);

    return Result;
}

HKEY SETUP_CreateClassKey(HINF hInf)
{
    WCHAR FullBuffer[MAX_PATH];
    WCHAR Buffer[MAX_PATH];
    DWORD RequiredSize;
    HKEY hClassKey;
    DWORD Disposition;

    /* Obtain the Class GUID for this class */
    if (!SetupGetLineTextW(NULL,
                           hInf,
                           Version,
                           REGSTR_VAL_CLASSGUID,
                           Buffer,
                           sizeof(Buffer) / sizeof(WCHAR),
                           &RequiredSize))
    {
        SetLastError(ERROR_INVALID_CLASS);
        return INVALID_HANDLE_VALUE;
    }

    /* Build the corresponding registry key name */
    lstrcpyW(FullBuffer, REGSTR_PATH_CLASS_NT);
    lstrcatW(FullBuffer, BackSlash);
    lstrcatW(FullBuffer, Buffer);

    /* Obtain the Class name for this class */
    if (!SetupGetLineTextW(NULL,
                           hInf,
                           Version,
                           REGSTR_VAL_CLASS,
                           Buffer,
                           sizeof(Buffer) / sizeof(WCHAR),
                           &RequiredSize))
    {
        SetLastError(ERROR_INVALID_CLASS);
        return INVALID_HANDLE_VALUE;
    }

    /* Try to open or create the registry key */
    TRACE("Opening class key %s\n", debugstr_w(FullBuffer));
#if 0 // I keep this for reference...
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      FullBuffer,
                      0,
                      KEY_SET_VALUE,
                      &hClassKey))
    {
        /* Use RegCreateKeyExW */
    }
#endif
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                        FullBuffer,
                        0,
                        NULL,
                        REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE,
                        NULL,
                        &hClassKey,
                        &Disposition))
    {
        ERR("RegCreateKeyExW(%s) failed\n", debugstr_w(FullBuffer));
        return INVALID_HANDLE_VALUE;
    }
    if (Disposition == REG_CREATED_NEW_KEY)
        TRACE("The class key %s was successfully created\n", debugstr_w(FullBuffer));
    else
        TRACE("The class key %s was successfully opened\n", debugstr_w(FullBuffer));

    TRACE( "setting value %s to %s\n", debugstr_w(REGSTR_VAL_CLASS), debugstr_w(Buffer) );
    if (RegSetValueExW(hClassKey,
                       REGSTR_VAL_CLASS,
                       0,
                       REG_SZ,
                       (LPBYTE)Buffer,
                       RequiredSize * sizeof(WCHAR)))
    {
        RegCloseKey(hClassKey);
        RegDeleteKeyW(HKEY_LOCAL_MACHINE,
                      FullBuffer);
        return INVALID_HANDLE_VALUE;
    }

    return hClassKey;
}

/***********************************************************************
 *		SetupDiInstallClassW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiInstallClassW(
        HWND hwndParent,
        PCWSTR InfFileName,
        DWORD Flags,
        HSPFILEQ FileQueue)
{
    return SetupDiInstallClassExW(hwndParent, InfFileName, Flags, FileQueue, NULL, NULL, NULL);
}


/***********************************************************************
 *		SetupDiOpenClassRegKey  (SETUPAPI.@)
 */
HKEY WINAPI SetupDiOpenClassRegKey(
        const GUID* ClassGuid,
        REGSAM samDesired)
{
    return SetupDiOpenClassRegKeyExW(ClassGuid, samDesired,
                                     DIOCR_INSTALLER, NULL, NULL);
}


/***********************************************************************
 *		SetupDiOpenClassRegKeyExA  (SETUPAPI.@)
 */
HKEY WINAPI SetupDiOpenClassRegKeyExA(
        const GUID* ClassGuid,
        REGSAM samDesired,
        DWORD Flags,
        PCSTR MachineName,
        PVOID Reserved)
{
    PWSTR MachineNameW = NULL;
    HKEY hKey;

    TRACE("%s(%s 0x%lx 0x%lx %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), samDesired,
        Flags, debugstr_a(MachineName), Reserved);

    if (MachineName)
    {
        MachineNameW = pSetupMultiByteToUnicode(MachineName, CP_ACP);
        if (MachineNameW == NULL)
            return INVALID_HANDLE_VALUE;
    }

    hKey = SetupDiOpenClassRegKeyExW(ClassGuid, samDesired,
                                     Flags, MachineNameW, Reserved);

    MyFree(MachineNameW);

    return hKey;
}


/***********************************************************************
 *		SetupDiOpenClassRegKeyExW  (SETUPAPI.@)
 */
HKEY WINAPI SetupDiOpenClassRegKeyExW(
        const GUID* ClassGuid,
        REGSAM samDesired,
        DWORD Flags,
        PCWSTR MachineName,
        PVOID Reserved)
{
    HKEY HKLM;
    HKEY hClassesKey;
    HKEY key;
    LPCWSTR lpKeyName;
    LONG l;

    TRACE("%s(%s 0x%lx 0x%lx %s %p)\n", __FUNCTION__, debugstr_guid(ClassGuid), samDesired,
        Flags, debugstr_w(MachineName), Reserved);

    if (MachineName != NULL)
    {
        l = RegConnectRegistryW(MachineName, HKEY_LOCAL_MACHINE, &HKLM);
        if (l != ERROR_SUCCESS)
        {
            SetLastError(l);
            return INVALID_HANDLE_VALUE;
        }
    }
    else
        HKLM = HKEY_LOCAL_MACHINE;

    if (Flags == DIOCR_INSTALLER)
    {
        lpKeyName = REGSTR_PATH_CLASS_NT;
    }
    else if (Flags == DIOCR_INTERFACE)
    {
        lpKeyName = REGSTR_PATH_DEVICE_CLASSES;
    }
    else
    {
        ERR("Invalid Flags parameter!\n");
        SetLastError(ERROR_INVALID_FLAGS);
        if (MachineName != NULL) RegCloseKey(HKLM);
        return INVALID_HANDLE_VALUE;
    }

    if (!ClassGuid)
    {
        if ((l = RegOpenKeyExW(HKLM,
                               lpKeyName,
                               0,
                               samDesired,
                               &hClassesKey)))
        {
            SetLastError(ERROR_INVALID_CLASS);
            hClassesKey = INVALID_HANDLE_VALUE;
        }
        if (MachineName != NULL)
            RegCloseKey(HKLM);
        key = hClassesKey;
    }
    else
    {
        WCHAR bracedGuidString[39];

        SETUPDI_GuidToString(ClassGuid, bracedGuidString);

        if (!(l = RegOpenKeyExW(HKLM,
                                lpKeyName,
                                0,
                                samDesired,
                                &hClassesKey)))
        {
            if (MachineName != NULL)
                RegCloseKey(HKLM);

            if ((l = RegOpenKeyExW(hClassesKey,
                                   bracedGuidString,
                                   0,
                                   samDesired,
                                   &key)))
            {
                SetLastError((l == ERROR_FILE_NOT_FOUND && Flags == DIOCR_INSTALLER) ? ERROR_INVALID_CLASS : l);
                key = INVALID_HANDLE_VALUE;
            }
            RegCloseKey(hClassesKey);
        }
        else
        {
            if (MachineName != NULL) RegCloseKey(HKLM);
            SetLastError(l);
            key = INVALID_HANDLE_VALUE;
        }
    }

    return key;
}

static BOOL
AddOpenedDeviceInterface(
    struct DeviceInfoSet *list,
    PCWSTR InstancePath,
    const GUID *ClassId,
    PCWSTR SymbolicLink,
    HKEY hSymKey,
    PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInfo *deviceInfo;
    struct DeviceInterface *deviceInterface;
    PWSTR Present = SETUP_GetPresentInterfaces(ClassId);
    BOOL Linked = SETUP_IsInterfacePresent(Present, SymbolicLink);

    HeapFree(GetProcessHeap(), 0, Present);
    if (!CreateDeviceInfo(list, InstancePath, ClassId, &deviceInfo))
        return FALSE;

    deviceInterface = HeapAlloc(GetProcessHeap(), 0, sizeof(struct DeviceInterface) + (wcslen(SymbolicLink) + 1) * sizeof(WCHAR));
    if (!deviceInterface)
    {
        HeapFree(GetProcessHeap(), 0, deviceInfo);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    CopyMemory(&deviceInterface->InterfaceClassGuid, ClassId, sizeof(GUID));
    deviceInterface->DeviceInfo = deviceInfo;
    deviceInterface->Flags = Linked ? SPINT_ACTIVE : 0;
    wcscpy(deviceInterface->SymbolicLink, SymbolicLink);

    InsertTailList(&deviceInfo->InterfaceListHead, &deviceInterface->ListEntry);
    InsertTailList(&list->ListHead, &deviceInfo->ListEntry);

    if (DeviceInterfaceData)
    {
        DeviceInterfaceData->Reserved = (ULONG_PTR)deviceInterface;
        DeviceInterfaceData->Flags = deviceInterface->Flags;
        CopyMemory(&DeviceInterfaceData->InterfaceClassGuid, ClassId, sizeof(GUID));
    }
    return TRUE;
}

static BOOL
OpenDeviceInterfaceByKeyName(
    struct DeviceInfoSet *list,
    HKEY hClassKey,
    PCWSTR DevicePath,
    PCWSTR pEnd,
    const GUID *ClassId,
    PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
    BOOL *Found)
{
    WCHAR KeyName[MAX_PATH + 1], RefName[MAX_PATH + 1];
    WCHAR SymBuffer[MAX_PATH + 1], InstancePath[MAX_PATH + 1];
    SIZE_T PathLength = pEnd - DevicePath, i;
    DWORD Size;
    HKEY hDevKey, hSymKey;
    BOOL Ret = FALSE;

    *Found = FALSE;
    if (PathLength > MAX_PATH || wcslen(pEnd) > MAX_PATH)
        return FALSE;

    wcscpy(KeyName, L"##?#");
    memcpy(KeyName + 4, DevicePath + 4, (PathLength - 4) * sizeof(WCHAR));
    KeyName[PathLength] = UNICODE_NULL;
    for (i = 4; i < PathLength; i++)
    {
        if (KeyName[i] == L'\\')
            KeyName[i] = L'#';
    }
    RefName[0] = L'#';
    wcscpy(RefName + 1, *pEnd ? pEnd + 1 : L"");

    if (RegOpenKeyExW(hClassKey, KeyName, 0, KEY_READ, &hDevKey) != ERROR_SUCCESS)
        return FALSE;
    Size = sizeof(InstancePath);
    InstancePath[0] = UNICODE_NULL;
    if (RegQueryValueExW(hDevKey, L"DeviceInstance", NULL, NULL, (LPBYTE)InstancePath, &Size) == ERROR_SUCCESS &&
        RegOpenKeyExW(hDevKey, RefName, 0, KEY_READ, &hSymKey) == ERROR_SUCCESS)
    {
        Size = sizeof(SymBuffer);
        SymBuffer[0] = UNICODE_NULL;
        if (RegQueryValueExW(hSymKey, L"SymbolicLink", NULL, NULL, (LPBYTE)SymBuffer, &Size) == ERROR_SUCCESS &&
            !wcsicmp(SymBuffer, DevicePath))
        {
            *Found = TRUE;
            Ret = AddOpenedDeviceInterface(list, InstancePath, ClassId, SymBuffer, hSymKey, DeviceInterfaceData);
        }
        RegCloseKey(hSymKey);
    }
    RegCloseKey(hDevKey);
    return Ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInterfaceAlias (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInterfaceAlias(
        HDEVINFO DeviceInfoSet,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        const GUID *AliasInterfaceClassGuid,
        PSP_DEVICE_INTERFACE_DATA AliasDeviceInterfaceData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInterface *deviceInterface;
    WCHAR Alias[1024];
    ULONG Length = ARRAY_SIZE(Alias);
    CONFIGRET cr;

    TRACE("%s(%p %p %s %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInterfaceData,
          debugstr_guid(AliasInterfaceClassGuid), AliasDeviceInterfaceData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
        set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInterfaceData ||
        DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA) ||
        !DeviceInterfaceData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!AliasInterfaceClassGuid)
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    deviceInterface = (struct DeviceInterface *)DeviceInterfaceData->Reserved;
    cr = CM_Get_Device_Interface_Alias_ExW(deviceInterface->SymbolicLink,
                                           (LPGUID)AliasInterfaceClassGuid,
                                           Alias,
                                           &Length,
                                           0,
                                           set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(cr == CR_NO_SUCH_DEVICE_INTERFACE ? ERROR_NO_SUCH_DEVICE_INTERFACE : GetErrorCodeFromCrCode(cr));
        return FALSE;
    }
    if (!AliasDeviceInterfaceData || AliasDeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA))
    {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }

    return SetupDiOpenDeviceInterfaceW(DeviceInfoSet, Alias, 0, AliasDeviceInterfaceData);
}

/***********************************************************************
 *		SetupDiOpenDeviceInterfaceW (SETUPAPI.@)
 */
BOOL WINAPI SetupDiOpenDeviceInterfaceW(
        HDEVINFO DeviceInfoSet,
        PCWSTR DevicePath,
        DWORD OpenFlags,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    struct DeviceInfoSet * list;
    PCWSTR pEnd;
    DWORD dwLength, dwError, dwIndex, dwKeyName, dwSubIndex;
    CLSID ClassId;
    WCHAR Buffer[MAX_PATH + 1];
    WCHAR SymBuffer[MAX_PATH + 1];
    WCHAR InstancePath[MAX_PATH + 1];
    HKEY hKey, hDevKey, hSymKey;
    struct DeviceInfo * deviceInfo;
    struct DeviceInterface *deviceInterface;
    BOOL Ret, Found;
    PLIST_ENTRY ItemList;
    PLIST_ENTRY InterfaceListEntry;

    TRACE("%s(%p %s %08x %p)\n", __FUNCTION__,
        DeviceInfoSet, debugstr_w(DevicePath), OpenFlags, DeviceInterfaceData);


    if (DeviceInterfaceData && DeviceInterfaceData->cbSize != sizeof(SP_DEVICE_INTERFACE_DATA))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE ||
        ((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    list = (struct DeviceInfoSet * )DeviceInfoSet;

    if (!DevicePath)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    dwLength = wcslen(DevicePath);
    if (dwLength < 39)
    {
        /* path must be at least a guid length + L'\0' */
        SetLastError(ERROR_BAD_PATHNAME);
        return FALSE;
    }

    if (DevicePath[0] != L'\\' ||
        DevicePath[1] != L'\\' ||
        DevicePath[2] != L'?' ||
        DevicePath[3] != L'\\')
    {
        /* invalid formatted path */
        SetLastError(ERROR_BAD_PATHNAME);
        return FALSE;
    }

    /* check for reference strings */
    pEnd = wcschr(&DevicePath[4], L'\\');
    if (!pEnd)
    {
        /* no reference string */
        pEnd = DevicePath + dwLength;
    }

    /* copy guid */
    wcscpy(Buffer, pEnd - 37);
    Buffer[36] = L'\0';

    dwError = UuidFromStringW(Buffer, &ClassId);
    if (dwError != NOERROR)
    {
        /* invalid formatted path */
        SetLastError(ERROR_BAD_PATHNAME);
        return FALSE;
    }

    hKey = SetupDiOpenClassRegKeyExW(&ClassId, KEY_READ, DIOCR_INTERFACE, list->MachineName, NULL);

    if (hKey == INVALID_HANDLE_VALUE)
    {
        /* invalid device class */
        return FALSE;
    }

    ItemList = list->ListHead.Flink;
    while (ItemList != &list->ListHead)
    {
        deviceInfo = CONTAINING_RECORD(ItemList, struct DeviceInfo, ListEntry);
        InterfaceListEntry = deviceInfo->InterfaceListHead.Flink;
        while (InterfaceListEntry != &deviceInfo->InterfaceListHead)
        {
            deviceInterface = CONTAINING_RECORD(InterfaceListEntry, struct DeviceInterface, ListEntry);
            if (!IsEqualIID(&deviceInterface->InterfaceClassGuid, &ClassId))
            {
                InterfaceListEntry = InterfaceListEntry->Flink;
                continue;
            }

            if (!wcsicmp(deviceInterface->SymbolicLink, DevicePath))
            {
                if (DeviceInterfaceData)
                {
                    DeviceInterfaceData->Reserved = (ULONG_PTR)deviceInterface;
                    DeviceInterfaceData->Flags = deviceInterface->Flags;
                    CopyMemory(&DeviceInterfaceData->InterfaceClassGuid, &ClassId, sizeof(GUID));
                }

                RegCloseKey(hKey);
                return TRUE;
            }

            InterfaceListEntry = InterfaceListEntry->Flink;
        }
        ItemList = ItemList->Flink;
    }

    Ret = OpenDeviceInterfaceByKeyName(list, hKey, DevicePath, pEnd, &ClassId, DeviceInterfaceData, &Found);
    if (Found)
    {
        RegCloseKey(hKey);
        return Ret;
    }

    dwIndex = 0;
    do
    {
        Buffer[0] = 0;
        dwKeyName = sizeof(Buffer) / sizeof(WCHAR);
        dwError = RegEnumKeyExW(hKey, dwIndex, Buffer, &dwKeyName, NULL, NULL, NULL, NULL);

        if (dwError != ERROR_SUCCESS)
            break;

        if (RegOpenKeyExW(hKey, Buffer, 0, KEY_READ, &hDevKey) != ERROR_SUCCESS)
            break;

        dwSubIndex = 0;
        InstancePath[0] = 0;
        dwKeyName = sizeof(InstancePath);

        dwError = RegQueryValueExW(hDevKey, L"DeviceInstance", NULL, NULL, (LPBYTE)InstancePath, &dwKeyName);

        while(TRUE)
        {
            Buffer[0] = 0;
            dwKeyName = sizeof(Buffer) / sizeof(WCHAR);
            dwError = RegEnumKeyExW(hDevKey, dwSubIndex, Buffer, &dwKeyName, NULL, NULL, NULL, NULL);

            if (dwError != ERROR_SUCCESS)
                break;

            dwError = RegOpenKeyExW(hDevKey, Buffer, 0, KEY_READ, &hSymKey);
            if (dwError != ERROR_SUCCESS)
                break;

            /* query for symbolic link */
            dwKeyName = sizeof(SymBuffer);
            SymBuffer[0] = L'\0';
            dwError = RegQueryValueExW(hSymKey, L"SymbolicLink", NULL, NULL, (LPBYTE)SymBuffer, &dwKeyName);

            if (dwError != ERROR_SUCCESS)
            {
                RegCloseKey(hSymKey);
                break;
            }

            if (!wcsicmp(SymBuffer, DevicePath))
            {
                Ret = AddOpenedDeviceInterface(list, InstancePath, &ClassId, SymBuffer, hSymKey, DeviceInterfaceData);
                RegCloseKey(hSymKey);
                RegCloseKey(hDevKey);
                RegCloseKey(hKey);
                return Ret;
        }
        RegCloseKey(hSymKey);
        dwSubIndex++;
    }

    RegCloseKey(hDevKey);
    dwIndex++;
    } while(TRUE);

    RegCloseKey(hKey);
    SetLastError(ERROR_NO_SUCH_DEVICE_INTERFACE);
    return FALSE;
}

/***********************************************************************
 *		SetupDiOpenDeviceInterfaceA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiOpenDeviceInterfaceA(
        HDEVINFO DeviceInfoSet,
        PCSTR DevicePath,
        DWORD OpenFlags,
        PSP_DEVICE_INTERFACE_DATA DeviceInterfaceData)
{
    LPWSTR DevicePathW = NULL;
    BOOL bResult;

    TRACE("%s(%p %s %08lx %p)\n", __FUNCTION__, DeviceInfoSet, debugstr_a(DevicePath), OpenFlags, DeviceInterfaceData);

    DevicePathW = pSetupMultiByteToUnicode(DevicePath, CP_ACP);
    if (DevicePathW == NULL)
        return FALSE;

    bResult = SetupDiOpenDeviceInterfaceW(DeviceInfoSet,
        DevicePathW, OpenFlags, DeviceInterfaceData);

    MyFree(DevicePathW);

    return bResult;
}

/***********************************************************************
 *		SetupDiSetClassInstallParamsA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiSetClassInstallParamsA(
        HDEVINFO  DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        PSP_CLASSINSTALL_HEADER ClassInstallParams,
        DWORD ClassInstallParamsSize)
{
#ifdef __LIBERNT__
    /* The class install parameters supported by the wide entry point contain no strings. */
    return SetupDiSetClassInstallParamsW(DeviceInfoSet, DeviceInfoData, ClassInstallParams,
                                         ClassInstallParamsSize);
#else
    FIXME("%p %p %x %u\n", DeviceInfoSet, DeviceInfoData,
          ClassInstallParams->InstallFunction, ClassInstallParamsSize);
    return FALSE;
#endif
}

static BOOL WINAPI
IntSetupDiRegisterDeviceInfo(
        IN HDEVINFO DeviceInfoSet,
        IN OUT PSP_DEVINFO_DATA DeviceInfoData)
{
    return SetupDiRegisterDeviceInfo(DeviceInfoSet, DeviceInfoData, 0, NULL, NULL, NULL);
}

/***********************************************************************
 *		SetupDiCallClassInstaller (SETUPAPI.@)
 */
BOOL WINAPI SetupDiCallClassInstaller(
        DI_FUNCTION InstallFunction,
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData)
{
    BOOL ret = FALSE;

    TRACE("%s(%u %p %p)\n", __FUNCTION__, InstallFunction, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->HKLM != HKEY_LOCAL_MACHINE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        SP_DEVINSTALL_PARAMS_W InstallParams;
#define CLASS_COINSTALLER  0x1
#define DEVICE_COINSTALLER 0x2
#define CLASS_INSTALLER    0x4
        UCHAR CanHandle = 0;
        DEFAULT_CLASS_INSTALL_PROC DefaultHandler = NULL;

        switch (InstallFunction)
        {
            case DIF_ADDPROPERTYPAGE_ADVANCED:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_ADDREMOTEPROPERTYPAGE_ADVANCED:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_ALLOW_INSTALL:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_DETECT:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_DESTROYPRIVATEDATA:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_INSTALLDEVICE:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiInstallDevice;
                break;
            case DIF_INSTALLDEVICEFILES:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiInstallDriverFiles;
                break;
            case DIF_INSTALLINTERFACES:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiInstallDeviceInterfaces;
                break;
            case DIF_NEWDEVICEWIZARD_FINISHINSTALL:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_NEWDEVICEWIZARD_POSTANALYZE:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_NEWDEVICEWIZARD_PREANALYZE:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_NEWDEVICEWIZARD_PRESELECT:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_NEWDEVICEWIZARD_SELECT:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_POWERMESSAGEWAKE:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_PROPERTYCHANGE:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiChangeState;
                break;
            case DIF_REGISTER_COINSTALLERS:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiRegisterCoDeviceInstallers;
                break;
            case DIF_REGISTERDEVICE:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = IntSetupDiRegisterDeviceInfo;
                break;
            case DIF_REMOVE:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiRemoveDevice;
                break;
            case DIF_SELECTBESTCOMPATDRV:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiSelectBestCompatDrv;
                break;
            case DIF_SELECTDEVICE:
                CanHandle = CLASS_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiSelectDevice;
                break;
            case DIF_TROUBLESHOOTER:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
            case DIF_UNREMOVE:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                DefaultHandler = SetupDiUnremoveDevice;
                break;
            default:
                CanHandle = CLASS_COINSTALLER | DEVICE_COINSTALLER | CLASS_INSTALLER;
                break;
        }

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        if (!SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams))
            /* Don't process this call, as a parameter is invalid */
            CanHandle = 0;

        if (CanHandle != 0)
        {
            LIST_ENTRY ClassCoInstallersListHead;
            LIST_ENTRY DeviceCoInstallersListHead;
            HMODULE ClassInstallerLibrary = NULL;
            CLASS_INSTALL_PROC ClassInstaller = NULL;
            COINSTALLER_CONTEXT_DATA Context;
            PLIST_ENTRY ListEntry;
            HKEY hKey;
            DWORD dwRegType, dwLength;
            DWORD rc = NO_ERROR;
            LPGUID ClassGuid;

            InitializeListHead(&ClassCoInstallersListHead);
            InitializeListHead(&DeviceCoInstallersListHead);

            if (DeviceInfoData)
                ClassGuid = &DeviceInfoData->ClassGuid;
            else
                ClassGuid = &((struct DeviceInfoSet *)DeviceInfoSet)->ClassGuid;

            if ((CanHandle & DEVICE_COINSTALLER) && DeviceInfoData)
            {
                hKey = SETUPDI_OpenDrvKey(((struct DeviceInfoSet *)DeviceInfoSet)->HKLM, (struct DeviceInfo *)DeviceInfoData->Reserved, KEY_QUERY_VALUE);
                if (hKey != INVALID_HANDLE_VALUE)
                {
                    rc = RegQueryValueExW(hKey, REGSTR_VAL_COINSTALLERS_32, NULL, &dwRegType, NULL, &dwLength);
                    if (rc == ERROR_SUCCESS && dwRegType == REG_MULTI_SZ)
                    {
                        LPWSTR KeyBuffer = HeapAlloc(GetProcessHeap(), 0, dwLength);
                        if (KeyBuffer != NULL)
                        {
                            rc = RegQueryValueExW(hKey, REGSTR_VAL_COINSTALLERS_32, NULL, NULL, (LPBYTE)KeyBuffer, &dwLength);
                            if (rc == ERROR_SUCCESS)
                            {
                                LPWSTR ptr;
                                for (ptr = KeyBuffer; *ptr; ptr += strlenW(ptr) + 1)
                                {
                                    /* Add coinstaller to DeviceCoInstallersListHead list */
                                    struct CoInstallerElement *coinstaller;
                                    TRACE("Got device coinstaller '%s'\n", debugstr_w(ptr));
                                    coinstaller = HeapAlloc(GetProcessHeap(), 0, sizeof(struct CoInstallerElement));
                                    if (!coinstaller)
                                        continue;
                                    ZeroMemory(coinstaller, sizeof(struct CoInstallerElement));
                                    if (GetFunctionPointer(ptr, "CoDeviceInstall", &coinstaller->Module, (PVOID*)&coinstaller->Function) == ERROR_SUCCESS)
                                        InsertTailList(&DeviceCoInstallersListHead, &coinstaller->ListEntry);
                                    else
                                        HeapFree(GetProcessHeap(), 0, coinstaller);
                                }
                            }
                            HeapFree(GetProcessHeap(), 0, KeyBuffer);
                        }
                    }
                    RegCloseKey(hKey);
                }
            }
            if (CanHandle & CLASS_COINSTALLER)
            {
                rc = RegOpenKeyExW(
                    HKEY_LOCAL_MACHINE,
                    REGSTR_PATH_CODEVICEINSTALLERS,
                    0, /* Options */
                    KEY_QUERY_VALUE,
                    &hKey);
                if (rc == ERROR_SUCCESS)
                {
                    WCHAR szGuidString[40];
                    if (pSetupStringFromGuid(ClassGuid, szGuidString, ARRAYSIZE(szGuidString)) == ERROR_SUCCESS)
                    {
                        rc = RegQueryValueExW(hKey, szGuidString, NULL, &dwRegType, NULL, &dwLength);
                        if (rc == ERROR_SUCCESS && dwRegType == REG_MULTI_SZ)
                        {
                            LPWSTR KeyBuffer = HeapAlloc(GetProcessHeap(), 0, dwLength);
                            if (KeyBuffer != NULL)
                            {
                                rc = RegQueryValueExW(hKey, szGuidString, NULL, NULL, (LPBYTE)KeyBuffer, &dwLength);
                                if (rc == ERROR_SUCCESS)
                                {
                                    LPWSTR ptr;
                                    for (ptr = KeyBuffer; *ptr; ptr += strlenW(ptr) + 1)
                                    {
                                        /* Add coinstaller to ClassCoInstallersListHead list */
                                        struct CoInstallerElement *coinstaller;
                                        TRACE("Got class coinstaller '%s'\n", debugstr_w(ptr));
                                        coinstaller = HeapAlloc(GetProcessHeap(), 0, sizeof(struct CoInstallerElement));
                                        if (!coinstaller)
                                            continue;
                                        ZeroMemory(coinstaller, sizeof(struct CoInstallerElement));
                                        if (GetFunctionPointer(ptr, "CoDeviceInstall", &coinstaller->Module, (PVOID*)&coinstaller->Function) == ERROR_SUCCESS)
                                            InsertTailList(&ClassCoInstallersListHead, &coinstaller->ListEntry);
                                        else
                                            HeapFree(GetProcessHeap(), 0, coinstaller);
                                    }
                                }
                                HeapFree(GetProcessHeap(), 0, KeyBuffer);
                            }
                        }
                    }
                    RegCloseKey(hKey);
                }
            }
            if ((CanHandle & CLASS_INSTALLER) && !(InstallParams.FlagsEx & DI_FLAGSEX_CI_FAILED))
            {
                hKey = SetupDiOpenClassRegKey(ClassGuid, KEY_QUERY_VALUE);
                if (hKey != INVALID_HANDLE_VALUE)
                {
                    rc = RegQueryValueExW(hKey, REGSTR_VAL_INSTALLER_32, NULL, &dwRegType, NULL, &dwLength);
                    if (rc == ERROR_SUCCESS && dwRegType == REG_SZ)
                    {
                        LPWSTR KeyBuffer = HeapAlloc(GetProcessHeap(), 0, dwLength);
                        if (KeyBuffer != NULL)
                        {
                            rc = RegQueryValueExW(hKey, REGSTR_VAL_INSTALLER_32, NULL, NULL, (LPBYTE)KeyBuffer, &dwLength);
                            if (rc == ERROR_SUCCESS)
                            {
                                /* Get ClassInstaller function pointer */
                                TRACE("Got class installer '%s'\n", debugstr_w(KeyBuffer));
                                if (GetFunctionPointer(KeyBuffer, "ClassInstall", &ClassInstallerLibrary, (PVOID*)&ClassInstaller) != ERROR_SUCCESS)
                                {
                                    InstallParams.FlagsEx |= DI_FLAGSEX_CI_FAILED;
                                    SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
                                }
                            }
                            HeapFree(GetProcessHeap(), 0, KeyBuffer);
                        }
                    }
                    RegCloseKey(hKey);
                }
            }

            if (DeviceInfoData &&
                (ClassInstaller || !IsListEmpty(&ClassCoInstallersListHead) || !IsListEmpty(&DeviceCoInstallersListHead)))
            {
                ((struct DeviceInfo *)DeviceInfoData->Reserved)->InstallersCalled = TRUE;
            }

            /* Call Class co-installers */
            Context.PostProcessing = FALSE;
            rc = NO_ERROR;
            ListEntry = ClassCoInstallersListHead.Flink;
            while (rc == NO_ERROR && ListEntry != &ClassCoInstallersListHead)
            {
                struct CoInstallerElement *coinstaller;
                coinstaller = CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry);
                rc = (*coinstaller->Function)(InstallFunction, DeviceInfoSet, DeviceInfoData, &Context);
                coinstaller->PrivateData = Context.PrivateData;
                if (rc == ERROR_DI_POSTPROCESSING_REQUIRED)
                {
                    coinstaller->DoPostProcessing = TRUE;
                    rc = NO_ERROR;
                }
                ListEntry = ListEntry->Flink;
            }

            /* Call Device co-installers */
            ListEntry = DeviceCoInstallersListHead.Flink;
            while (rc == NO_ERROR && ListEntry != &DeviceCoInstallersListHead)
            {
                struct CoInstallerElement *coinstaller;
                coinstaller = CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry);
                rc = (*coinstaller->Function)(InstallFunction, DeviceInfoSet, DeviceInfoData, &Context);
                coinstaller->PrivateData = Context.PrivateData;
                if (rc == ERROR_DI_POSTPROCESSING_REQUIRED)
                {
                    coinstaller->DoPostProcessing = TRUE;
                    rc = NO_ERROR;
                }
                ListEntry = ListEntry->Flink;
            }

            /* Call Class installer */
            if (rc == NO_ERROR)
            {
                if (ClassInstaller)
                {
                    rc = (*ClassInstaller)(InstallFunction, DeviceInfoSet, DeviceInfoData);
                }
                else
                    rc = ERROR_DI_DO_DEFAULT;
            }
            if (ClassInstaller)
                FreeFunctionPointer(ClassInstallerLibrary, ClassInstaller);

            /* Call default handler */
            if (rc == ERROR_DI_DO_DEFAULT && DefaultHandler && !(InstallParams.Flags & DI_NODI_DEFAULTACTION))
            {
                if ((*DefaultHandler)(DeviceInfoSet, DeviceInfoData))
                    rc = NO_ERROR;
                else
                    rc = GetLastError();
            }

            /* Call Class co-installers that required postprocessing */
            Context.PostProcessing = TRUE;
            ListEntry = ClassCoInstallersListHead.Flink;
            while (ListEntry != &ClassCoInstallersListHead)
            {
                struct CoInstallerElement *coinstaller;
                coinstaller = CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry);
                if (coinstaller->DoPostProcessing)
                {
                    Context.InstallResult = rc;
                    Context.PrivateData = coinstaller->PrivateData;
                    rc = (*coinstaller->Function)(InstallFunction, DeviceInfoSet, DeviceInfoData, &Context);
                }
                FreeFunctionPointer(coinstaller->Module, coinstaller->Function);
                ListEntry = ListEntry->Flink;
            }

            /* Call Device co-installers that required postprocessing */
            ListEntry = DeviceCoInstallersListHead.Flink;
            while (ListEntry != &DeviceCoInstallersListHead)
            {
                struct CoInstallerElement *coinstaller;
                coinstaller = CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry);
                if (coinstaller->DoPostProcessing)
                {
                    Context.InstallResult = rc;
                    Context.PrivateData = coinstaller->PrivateData;
                    rc = (*coinstaller->Function)(InstallFunction, DeviceInfoSet, DeviceInfoData, &Context);
                }
                FreeFunctionPointer(coinstaller->Module, coinstaller->Function);
                ListEntry = ListEntry->Flink;
            }

            /* Free allocated memory */
            while (!IsListEmpty(&ClassCoInstallersListHead))
            {
                ListEntry = RemoveHeadList(&ClassCoInstallersListHead);
                HeapFree(GetProcessHeap(), 0, CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry));
            }
            while (!IsListEmpty(&DeviceCoInstallersListHead))
            {
                ListEntry = RemoveHeadList(&DeviceCoInstallersListHead);
                HeapFree(GetProcessHeap(), 0, CONTAINING_RECORD(ListEntry, struct CoInstallerElement, ListEntry));
            }

            ret = (rc == NO_ERROR);
            if (!ret)
                SetLastError(rc);
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInstallParamsA (SETUPAPI.@)
 */
BOOL WINAPI SetupDiGetDeviceInstallParamsA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        PSP_DEVINSTALL_PARAMS_A DeviceInstallParams)
{
    SP_DEVINSTALL_PARAMS_W deviceInstallParamsW;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstallParams);

    if (DeviceInstallParams == NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInstallParams->cbSize != sizeof(SP_DEVINSTALL_PARAMS_A))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        deviceInstallParamsW.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        ret = SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &deviceInstallParamsW);

        if (ret)
        {
            /* Do W->A conversion */
            memcpy(
                DeviceInstallParams,
                &deviceInstallParamsW,
                FIELD_OFFSET(SP_DEVINSTALL_PARAMS_W, DriverPath));
            DeviceInstallParams->cbSize = sizeof(SP_DEVINSTALL_PARAMS_A);
            if (WideCharToMultiByte(CP_ACP, 0, deviceInstallParamsW.DriverPath, -1,
                DeviceInstallParams->DriverPath, MAX_PATH, NULL, NULL) == 0)
            {
                DeviceInstallParams->DriverPath[0] = '\0';
                ret = FALSE;
            }
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInfoListClass  (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDeviceInfoListClass(
        IN HDEVINFO DeviceInfoSet,
        OUT LPGUID ClassGuid)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, ClassGuid);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (IsEqualIID(&list->ClassGuid, &GUID_NULL))
        SetLastError(ERROR_NO_ASSOCIATED_CLASS);
    else
    {
        *ClassGuid = list->ClassGuid;

        ret = TRUE;
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiGetDeviceInstallParamsW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetDeviceInstallParamsW(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
        OUT PSP_DEVINSTALL_PARAMS_W DeviceInstallParams)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstallParams);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (!DeviceInstallParams)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInstallParams->cbSize != sizeof(SP_DEVINSTALL_PARAMS_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        PSP_DEVINSTALL_PARAMS_W Source;

        if (DeviceInfoData)
            Source = &((struct DeviceInfo *)DeviceInfoData->Reserved)->InstallParams;
        else
            Source = &list->InstallParams;

        ret = TRUE;

        _SEH2_TRY
        {
            memcpy(DeviceInstallParams, Source, Source->cbSize);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            SetLastError(RtlNtStatusToDosError(_SEH2_GetExceptionCode()));
            ret = FALSE;
        }
        _SEH2_END;
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

#define DI_NOSYNCPROCESSING 0x00400000L

static BOOL
CheckDeviceInstallParameters(
        IN PSP_DEVINSTALL_PARAMS_W DeviceInstallParams)
{
    DWORD SupportedFlags =
        DI_NOVCP |                            /* 0x00000008 */
        DI_DIDCOMPAT |                        /* 0x00000010 */
        DI_DIDCLASS |                         /* 0x00000020 */
        DI_NEEDRESTART |                      /* 0x00000080 */
        DI_NEEDREBOOT |                       /* 0x00000100 */
        DI_RESOURCEPAGE_ADDED |               /* 0x00002000 */
        DI_PROPERTIES_CHANGE |                /* 0x00004000 */
        DI_INF_IS_SORTED |                    /* 0x00008000 */
        DI_ENUMSINGLEINF |                    /* 0x00010000 */
        DI_DONOTCALLCONFIGMG |                /* 0x00020000 */
        DI_CLASSINSTALLPARAMS |               /* 0x00100000 */
        DI_NODI_DEFAULTACTION |               /* 0x00200000 */
        DI_QUIETINSTALL |                     /* 0x00800000 */
        DI_NOFILECOPY |                       /* 0x01000000 */
        DI_DRIVERPAGE_ADDED;                  /* 0x04000000 */
    DWORD SupportedFlagsEx =
        DI_FLAGSEX_CI_FAILED |                /* 0x00000004 */
        DI_FLAGSEX_DIDINFOLIST |              /* 0x00000010 */
        DI_FLAGSEX_DIDCOMPATINFO |            /* 0x00000020 */
        DI_FLAGSEX_SETFAILEDINSTALL |
        DI_FLAGSEX_ALLOWEXCLUDEDDRVS |        /* 0x00000800 */
        DI_FLAGSEX_NO_DRVREG_MODIFY |         /* 0x00008000 */
        DI_FLAGSEX_APPENDDRIVERLIST |         /* 0x00040000 */
        DI_FLAGSEX_EXCLUDE_OLD_INET_DRIVERS | /* 0x00800000 */
        DI_FLAGSEX_INSTALLEDDRIVER;           /* 0x04000000 */
    BOOL ret = FALSE;

    /* FIXME: add support for more flags */

    /* FIXME: DI_CLASSINSTALLPARAMS flag is not correctly used.
     * It should be checked before accessing to other values
     * of the SP_DEVINSTALL_PARAMS structure */

    if (DeviceInstallParams->Flags & DI_NOSYNCPROCESSING)
        SetLastError(ERROR_INVALID_FLAGS);
    else if (DeviceInstallParams->FlagsEx & DI_FLAGSEX_ALTPLATFORM_DRVSEARCH)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if ((DeviceInstallParams->Flags & DI_NOVCP)
        && (DeviceInstallParams->FileQueue == NULL || DeviceInstallParams->FileQueue == (HSPFILEQ)INVALID_HANDLE_VALUE))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        if (DeviceInstallParams->Flags & ~SupportedFlags)
            FIXME("Flags not implemented: 0x%08lx\n", DeviceInstallParams->Flags & ~SupportedFlags);
        if (DeviceInstallParams->FlagsEx & ~SupportedFlagsEx)
            FIXME("FlagsEx not implemented: 0x%08lx\n", DeviceInstallParams->FlagsEx & ~SupportedFlagsEx);
        /* FIXME: check Reserved field */
        ret = TRUE;
    }

    return ret;
}

/***********************************************************************
 *		SetupDiSetDeviceInstallParamsW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSetDeviceInstallParamsW(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData OPTIONAL,
        IN PSP_DEVINSTALL_PARAMS_W DeviceInstallParams)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstallParams);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (!DeviceInstallParams)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInstallParams->cbSize != sizeof(SP_DEVINSTALL_PARAMS_W))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (CheckDeviceInstallParameters(DeviceInstallParams))
    {
        PSP_DEVINSTALL_PARAMS_W Destination;

        if (DeviceInfoData)
            Destination = &((struct DeviceInfo *)DeviceInfoData->Reserved)->InstallParams;
        else
            Destination = &list->InstallParams;
        memcpy(Destination, DeviceInstallParams, DeviceInstallParams->cbSize);
        ret = TRUE;
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiSetDeviceInstallParamsW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSetDeviceInstallParamsA(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        PSP_DEVINSTALL_PARAMS_A DeviceInstallParams)
{
    SP_DEVINSTALL_PARAMS_W deviceInstallParamsW;
    int len = 0;
    BOOL ret = FALSE;

    TRACE("%s(%p %p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, DeviceInstallParams);

    if (DeviceInstallParams == NULL)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInstallParams->cbSize != sizeof(SP_DEVINSTALL_PARAMS_A))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        memcpy(&deviceInstallParamsW, DeviceInstallParams, FIELD_OFFSET(SP_DEVINSTALL_PARAMS_A, DriverPath));
        deviceInstallParamsW.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        len = MultiByteToWideChar(CP_ACP, 0, DeviceInstallParams->DriverPath, -1, NULL, 0);
        if (!len)
        {
            ERR("DrivePath is NULL\n");
            ret = FALSE;
        }
        else
        {
            MultiByteToWideChar(CP_ACP, 0, DeviceInstallParams->DriverPath, -1, deviceInstallParamsW.DriverPath, len);
            ret = SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &deviceInstallParamsW);
        }
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

static HKEY
OpenHardwareProfileKey(
        IN HKEY HKLM,
        IN DWORD HwProfile,
        IN DWORD samDesired)
{
    HKEY hHWProfilesKey = NULL;
    HKEY hHWProfileKey = NULL;
    HKEY ret = INVALID_HANDLE_VALUE;
    LONG rc;

    rc = RegOpenKeyExW(HKLM,
                       REGSTR_PATH_HWPROFILES,
                       0,
                       READ_CONTROL,
                       &hHWProfilesKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    if (HwProfile == 0)
    {
        rc = RegOpenKeyExW(hHWProfilesKey,
                           REGSTR_KEY_CURRENT,
                           0,
                           KEY_CREATE_SUB_KEY,
                           &hHWProfileKey);
    }
    else
    {
        WCHAR subKey[5];
        snprintfW(subKey, 4, InstanceKeyFormat, HwProfile);
        subKey[4] = '\0';
        rc = RegOpenKeyExW(hHWProfilesKey,
                           subKey,
                           0,
                           KEY_CREATE_SUB_KEY,
                           &hHWProfileKey);
    }
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    ret = hHWProfileKey;

cleanup:
    if (hHWProfilesKey != NULL)
        RegCloseKey(hHWProfilesKey);
    if (hHWProfileKey != NULL && hHWProfileKey != ret)
        RegCloseKey(hHWProfileKey);
    return ret;
}

static BOOL
IsDeviceInfoInDeviceInfoSet(
        struct DeviceInfoSet *deviceInfoSet,
        struct DeviceInfo *deviceInfo)
{
    PLIST_ENTRY ListEntry;

    ListEntry = deviceInfoSet->ListHead.Flink;
    while (ListEntry != &deviceInfoSet->ListHead)
    {
        if (deviceInfo == CONTAINING_RECORD(ListEntry, struct DeviceInfo, ListEntry))
            return TRUE;

        ListEntry = ListEntry->Flink;
    }

    return FALSE;
}

/***********************************************************************
 *		SetupDiDeleteDeviceInfo (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiDeleteDeviceInfo(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *deviceInfoSet;
    struct DeviceInfo *deviceInfo = DeviceInfoData ? (struct DeviceInfo *)DeviceInfoData->Reserved : NULL;
    BOOL ret = FALSE;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((deviceInfoSet = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (!IsDeviceInfoInDeviceInfoSet(deviceInfoSet, deviceInfo))
        SetLastError(ERROR_INVALID_PARAMETER);
    else
    {
        RemoveEntryList(&deviceInfo->ListEntry);
        DestroyDeviceInfo(deviceInfo);
        ret = TRUE;
    }

    return ret;
}


/***********************************************************************
 *		SetupDiOpenDeviceInfoA (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiOpenDeviceInfoA(
        IN HDEVINFO DeviceInfoSet,
        IN PCSTR DeviceInstanceId,
        IN HWND hwndParent OPTIONAL,
        IN DWORD OpenFlags,
        OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL)
{
    LPWSTR DeviceInstanceIdW = NULL;
    BOOL bResult;

    TRACE("%s(%p %s %p %lx %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInstanceId, hwndParent, OpenFlags, DeviceInfoData);

    DeviceInstanceIdW = pSetupMultiByteToUnicode(DeviceInstanceId, CP_ACP);
    if (DeviceInstanceIdW == NULL)
        return FALSE;

    bResult = SetupDiOpenDeviceInfoW(DeviceInfoSet,
        DeviceInstanceIdW, hwndParent, OpenFlags, DeviceInfoData);

    MyFree(DeviceInstanceIdW);

    return bResult;
}


/***********************************************************************
 *		SetupDiOpenDeviceInfoW (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiOpenDeviceInfoW(
        IN HDEVINFO DeviceInfoSet,
        IN PCWSTR DeviceInstanceId,
        IN HWND hwndParent OPTIONAL,
        IN DWORD OpenFlags,
        OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL)
{
    struct DeviceInfoSet *list;
    HKEY hEnumKey, hKey = NULL;
    DWORD rc, dwSize;
    BOOL ret = FALSE;

    TRACE("%s(%p %s %p %lx %p)\n", __FUNCTION__,
        DeviceInfoSet, debugstr_w(DeviceInstanceId),
        hwndParent, OpenFlags, DeviceInfoData);

    if (OpenFlags & DIOD_CANCEL_REMOVE)
        FIXME("DIOD_CANCEL_REMOVE flag not implemented\n");

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (!DeviceInstanceId)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (!strchrW(DeviceInstanceId, '\\'))
        SetLastError(ERROR_INVALID_DEVINST_NAME);
    else if (OpenFlags & ~(DIOD_CANCEL_REMOVE | DIOD_INHERIT_CLASSDRVS))
    {
        TRACE("Unknown flags: 0x%08lx\n", OpenFlags & ~(DIOD_CANCEL_REMOVE | DIOD_INHERIT_CLASSDRVS));
        SetLastError(ERROR_INVALID_FLAGS);
    }
    else
    {
        struct DeviceInfo *deviceInfo = NULL;
        PLIST_ENTRY ItemList;
        GUID ClassGUID;
        WCHAR szClassGuid[MAX_GUID_STRING_LEN];
        DWORD dwPhantom;

        rc = RegOpenKeyExW(
            list->HKLM,
            REGSTR_PATH_SYSTEMENUM,
            0, /* Options */
            READ_CONTROL,
            &hEnumKey);
        if (rc != ERROR_SUCCESS)
        {
            SetLastError(rc);
            goto cleanup;
        }
        rc = RegOpenKeyExW(
            hEnumKey,
            DeviceInstanceId,
            0, /* Options */
            KEY_QUERY_VALUE,
            &hKey);
        RegCloseKey(hEnumKey);
        if (rc != ERROR_SUCCESS)
        {
            if (rc == ERROR_FILE_NOT_FOUND)
                rc = ERROR_NO_SUCH_DEVINST;
            SetLastError(rc);
            goto cleanup;
        }

        dwPhantom = 0;
        dwSize = sizeof(dwPhantom);
        if (RegQueryValueExW(hKey, L"Phantom", NULL, NULL, (LPBYTE)&dwPhantom, &dwSize) == ERROR_SUCCESS &&
            dwPhantom != 0)
        {
            SetLastError(ERROR_NO_SUCH_DEVINST);
            goto cleanup;
        }

        ClassGUID = GUID_NULL;
        dwSize = MAX_GUID_STRING_LEN * sizeof(WCHAR);

        if (RegQueryValueExW(hKey,
                             REGSTR_VAL_CLASSGUID,
                             NULL,
                             NULL,
                             (LPBYTE)szClassGuid,
                             &dwSize) == ERROR_SUCCESS)
        {
            szClassGuid[MAX_GUID_STRING_LEN - 2] = UNICODE_NULL;

            /* Convert a string to a ClassGuid */
            UuidFromStringW(&szClassGuid[1], &ClassGUID);
        }

        if (!IsEqualGUID(&list->ClassGuid, &GUID_NULL) && !IsEqualGUID(&list->ClassGuid, &ClassGUID))
        {
            SetLastError(ERROR_CLASS_MISMATCH);
            goto cleanup;
        }

        for (ItemList = list->ListHead.Flink; ItemList != &list->ListHead; ItemList = ItemList->Flink)
        {
            deviceInfo = CONTAINING_RECORD(ItemList, struct DeviceInfo, ListEntry);
            if (!strcmpiW(deviceInfo->instanceId, DeviceInstanceId))
                break;
            deviceInfo = NULL;
        }

        if (!deviceInfo)
        {
            if (!CreateDeviceInfo(list, DeviceInstanceId, &ClassGUID, &deviceInfo))
                goto cleanup;

            InsertTailList(&list->ListHead, &deviceInfo->ListEntry);
        }

        if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        {
            SetLastError(ERROR_INVALID_USER_BUFFER);
        }
        else
        {
            if (DeviceInfoData)
            {
                memcpy(&DeviceInfoData->ClassGuid, &deviceInfo->ClassGuid, sizeof(GUID));
                DeviceInfoData->DevInst = deviceInfo->dnDevInst;
                DeviceInfoData->Reserved = (ULONG_PTR)deviceInfo;
            }
            SetLastError(ERROR_SUCCESS);
            ret = TRUE;
        }
    }

cleanup:
    if (hKey != NULL)
        RegCloseKey(hKey);
    return ret;
}


/***********************************************************************
 *		SetupDiGetSelectedDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiGetSelectedDevice(
        IN HDEVINFO DeviceInfoSet,
        OUT PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (list->SelectedDevice == NULL)
        SetLastError(ERROR_NO_DEVICE_SELECTED);
    else if (!DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        memcpy(&DeviceInfoData->ClassGuid,
            &list->SelectedDevice->ClassGuid,
            sizeof(GUID));
        DeviceInfoData->DevInst = list->SelectedDevice->dnDevInst;
        DeviceInfoData->Reserved = (ULONG_PTR)list->SelectedDevice;
        ret = TRUE;
    }

    TRACE("Returning %d\n", ret);
    return ret;
}


/***********************************************************************
 *		SetupDiSetSelectedDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSetSelectedDevice(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *list;
    BOOL ret = FALSE;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if ((list = (struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (!DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else if (DeviceInfoData->Reserved == 0)
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        list->SelectedDevice = (struct DeviceInfo *)DeviceInfoData->Reserved;
        ret = TRUE;
    }

    TRACE("Returning %d\n", ret);
    return ret;
}


/* Return the current hardware profile id, or -1 if error */
static DWORD
SETUPAPI_GetCurrentHwProfile(
        IN HDEVINFO DeviceInfoSet)
{
    HKEY hKey = NULL;
    DWORD dwRegType, dwLength;
    DWORD hwProfile;
    LONG rc;
    DWORD ret = (DWORD)-1;

    rc = RegOpenKeyExW(((struct DeviceInfoSet *)DeviceInfoSet)->HKLM,
                       REGSTR_PATH_IDCONFIGDB,
                       0, /* Options */
                       KEY_QUERY_VALUE,
                       &hKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }

    dwLength = sizeof(DWORD);
    rc = RegQueryValueExW(hKey,
                          REGSTR_VAL_CURRENTCONFIG,
                          NULL,
                          &dwRegType,
                          (LPBYTE)&hwProfile, &dwLength);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    else if (dwRegType != REG_DWORD || dwLength != sizeof(DWORD))
    {
        SetLastError(ERROR_GEN_FAILURE);
        goto cleanup;
    }

    ret = hwProfile;

cleanup:
    if (hKey != NULL)
        RegCloseKey(hKey);

    return ret;
}

static BOOL
ResetDevice(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
#ifndef __WINESRC__
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    CONFIGRET cr;

    cr = CM_Enable_DevNode_Ex(deviceInfo->dnDevInst, 0, set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    return TRUE;
#else
    FIXME("Stub: ResetDevice(%p %p)\n", DeviceInfoSet, DeviceInfoData);
    return TRUE;
#endif
}

static BOOL
RestartDevice(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData,
        IN BOOL RestartStarted)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    SP_DEVINSTALL_PARAMS_W InstallParams;
    ULONG Status, Problem;
    DEVINST Parent;
    CONFIGRET cr;

    cr = CM_Get_DevNode_Status_Ex(&Status, &Problem, deviceInfo->dnDevInst, 0, set->hMachine);
    if (cr != CR_SUCCESS)
        return TRUE;

    if (Status & DN_STARTED)
    {
        if (!RestartStarted)
            return TRUE;

        cr = CM_Query_And_Remove_SubTree_ExW(deviceInfo->dnDevInst,
                                             NULL,
                                             NULL,
                                             0,
                                             CM_REMOVE_UI_NOT_OK,
                                             set->hMachine);
    }

    if (cr == CR_SUCCESS)
    {
        cr = CM_Setup_DevNode_Ex(deviceInfo->dnDevInst, CM_SETUP_DEVNODE_READY, set->hMachine);
        if (cr != CR_SUCCESS &&
            CM_Get_Parent_Ex(&Parent, deviceInfo->dnDevInst, 0, set->hMachine) == CR_SUCCESS)
        {
            cr = CM_Reenumerate_DevNode_Ex(Parent, CM_REENUMERATE_SYNCHRONOUS, set->hMachine);
        }
    }

    if (cr == CR_SUCCESS)
        return TRUE;

    InstallParams.cbSize = sizeof(InstallParams);
    if (!SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams))
        return FALSE;

    InstallParams.Flags |= DI_NEEDREBOOT;
    return SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
}

struct InstallQueueContext
{
    PVOID DefaultContext;
    BOOL Delayed;
};

static UINT CALLBACK
InstallQueueCallback(
    IN PVOID Context,
    IN UINT Notification,
    IN UINT_PTR Param1,
    IN UINT_PTR Param2)
{
    struct InstallQueueContext *Queue = Context;

    if (Notification == SPFILENOTIFY_FILEOPDELAYED)
        Queue->Delayed = TRUE;

    return SetupDefaultQueueCallbackW(Queue->DefaultContext, Notification, Param1, Param2);
}

static BOOL
HasAssociatedService(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
    WCHAR ServiceName[MAX_PATH];
    DWORD RegType, RequiredSize;

    if (SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet,
                                          DeviceInfoData,
                                          SPDRP_SERVICE,
                                          &RegType,
                                          (PBYTE)ServiceName,
                                          sizeof(ServiceName),
                                          &RequiredSize))
    {
        return RegType == REG_SZ && ServiceName[0] != UNICODE_NULL;
    }

    return GetLastError() == ERROR_INSUFFICIENT_BUFFER;
}

static BOOL
HasOtherDriver(
        IN HKEY hDriverKey,
        IN PCWSTR InfFileName,
        IN PCWSTR SectionName)
{
    WCHAR Installed[2 * MAX_PATH];
    DWORD Type, Size, Length;
    LONG rc;

    Size = MAX_PATH * sizeof(WCHAR);
    rc = RegQueryValueExW(hDriverKey, REGSTR_VAL_INFPATH, NULL, &Type, (PBYTE)Installed, &Size);
    if (rc == ERROR_FILE_NOT_FOUND)
        return FALSE;
    if (rc != ERROR_SUCCESS || Type != REG_SZ)
        return TRUE;
    Installed[Size / sizeof(WCHAR)] = UNICODE_NULL;
    if (strcmpiW(Installed, InfFileName) != 0)
        return TRUE;

    Size = MAX_PATH * sizeof(WCHAR);
    if (RegQueryValueExW(hDriverKey, REGSTR_VAL_INFSECTION, NULL, &Type, (PBYTE)Installed, &Size) != ERROR_SUCCESS ||
        Type != REG_SZ)
    {
        return TRUE;
    }
    Installed[Size / sizeof(WCHAR)] = UNICODE_NULL;

    Length = strlenW(Installed);
    Size = (MAX_PATH - 1) * sizeof(WCHAR);
    if (RegQueryValueExW(hDriverKey, REGSTR_VAL_INFSECTIONEXT, NULL, &Type, (PBYTE)&Installed[Length], &Size) == ERROR_SUCCESS &&
        Type == REG_SZ)
    {
        Installed[Length + Size / sizeof(WCHAR)] = UNICODE_NULL;
    }
    else
    {
        Installed[Length] = UNICODE_NULL;
    }

    return strcmpiW(Installed, SectionName) != 0;
}

static BOOL
StopDevice(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
#ifndef __WINESRC__
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    CONFIGRET cr;

    cr = CM_Disable_DevNode_Ex(deviceInfo->dnDevInst, 0, set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    return TRUE;
#else
    FIXME("Stub: StopDevice(%p %p)\n", DeviceInfoSet, DeviceInfoData);
    return TRUE;
#endif
}

/***********************************************************************
 *		SetupDiChangeState (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiChangeState(
        IN HDEVINFO DeviceInfoSet,
        IN OUT PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    PSP_PROPCHANGE_PARAMS PropChange;
    HKEY hRootKey = INVALID_HANDLE_VALUE, hKey = INVALID_HANDLE_VALUE;
    LPCWSTR RegistryValueName;
    DWORD dwConfigFlags, dwLength, dwRegType;
    LONG rc;
    BOOL ret = FALSE;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoData)
        PropChange = ((struct DeviceInfoSet *)DeviceInfoSet)->ClassInstallParams.PropChangeParams;
    else
        PropChange = ((struct DeviceInfo *)DeviceInfoData->Reserved)->ClassInstallParams.PropChangeParams;
    if (!PropChange)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        goto cleanup;
    }

    if (PropChange->Scope == DICS_FLAG_GLOBAL)
        RegistryValueName = REGSTR_VAL_CONFIGFLAGS;
    else
        RegistryValueName = REGSTR_VAL_CSCONFIGFLAGS;

    switch (PropChange->StateChange)
    {
        case DICS_ENABLE:
        case DICS_DISABLE:
        {
            if (PropChange->Scope == DICS_FLAG_GLOBAL)
                hRootKey = set->HKLM;
            else /* PropChange->Scope == DICS_FLAG_CONFIGSPECIFIC */
            {
                hRootKey = OpenHardwareProfileKey(set->HKLM, PropChange->HwProfile, KEY_CREATE_SUB_KEY);
                if (hRootKey == INVALID_HANDLE_VALUE)
                    goto cleanup;
            }

            /* Enable/disable device in registry */
            hKey = SETUPDI_OpenDrvKey(hRootKey, deviceInfo, KEY_QUERY_VALUE | KEY_SET_VALUE);
            if (hKey == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
                hKey = SETUPDI_CreateDevKey(hRootKey, deviceInfo, KEY_QUERY_VALUE | KEY_SET_VALUE);
            if (hKey == INVALID_HANDLE_VALUE)
                break;
            dwLength = sizeof(DWORD);
            rc = RegQueryValueExW(
                hKey,
                RegistryValueName,
                NULL,
                &dwRegType,
                (LPBYTE)&dwConfigFlags, &dwLength);
            if (rc == ERROR_FILE_NOT_FOUND)
                dwConfigFlags = 0;
            else if (rc != ERROR_SUCCESS)
            {
                SetLastError(rc);
                goto cleanup;
            }
            else if (dwRegType != REG_DWORD || dwLength != sizeof(DWORD))
            {
                SetLastError(ERROR_GEN_FAILURE);
                goto cleanup;
            }
            if (PropChange->StateChange == DICS_ENABLE)
                dwConfigFlags &= ~(PropChange->Scope == DICS_FLAG_GLOBAL ? CONFIGFLAG_DISABLED : CSCONFIGFLAG_DISABLED);
            else
                dwConfigFlags |= (PropChange->Scope == DICS_FLAG_GLOBAL ? CONFIGFLAG_DISABLED : CSCONFIGFLAG_DISABLED);
            rc = RegSetValueExW(
                hKey,
                RegistryValueName,
                0,
                REG_DWORD,
                (LPBYTE)&dwConfigFlags, sizeof(DWORD));
            if (rc != ERROR_SUCCESS)
            {
                SetLastError(rc);
                goto cleanup;
            }

            /* Enable/disable device if needed */
            if (PropChange->Scope == DICS_FLAG_GLOBAL
                || PropChange->HwProfile == 0
                || PropChange->HwProfile == SETUPAPI_GetCurrentHwProfile(DeviceInfoSet))
            {
                if (PropChange->StateChange == DICS_ENABLE)
                    ret = ResetDevice(DeviceInfoSet, DeviceInfoData);
                else
                    ret = StopDevice(DeviceInfoSet, DeviceInfoData);
            }
            else
                ret = TRUE;
            break;
        }
        case DICS_PROPCHANGE:
        {
            ret = RestartDevice(DeviceInfoSet, DeviceInfoData, TRUE);
            break;
        }
        default:
        {
            ERR("Unknown StateChange 0x%lx\n", PropChange->StateChange);
            SetLastError(ERROR_NOT_SUPPORTED);
        }
    }

cleanup:
    if (hRootKey != INVALID_HANDLE_VALUE && hRootKey != set->HKLM)
        RegCloseKey(hRootKey);

    if (hKey != INVALID_HANDLE_VALUE)
        RegCloseKey(hKey);

    TRACE("Returning %d\n", ret);
    return ret;
}

/***********************************************************************
 *		SetupDiSelectDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiSelectDevice(
        IN HDEVINFO DeviceInfoSet,
        IN OUT PSP_DEVINFO_DATA DeviceInfoData OPTIONAL)
{
    FIXME("%p %p\n", DeviceInfoSet, DeviceInfoData);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}


/***********************************************************************
 *		SetupDiRegisterCoDeviceInstallers (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiRegisterCoDeviceInstallers(
        IN HDEVINFO DeviceInfoSet,
        IN PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;
    BOOL ret = FALSE; /* Return value */

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (!DeviceInfoData)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
    {
        SP_DEVINSTALL_PARAMS_W InstallParams;
        struct DriverInfoElement *SelectedDriver;
        BOOL Result;
        DWORD DoAction;
        WCHAR SectionName[MAX_PATH];
        DWORD SectionNameLength = 0;
        HKEY hKey = INVALID_HANDLE_VALUE;
        PVOID Context = NULL;
        WCHAR SourceBuffer[MAX_PATH];

        InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
        Result = SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
        if (!Result)
            goto cleanup;

        SelectedDriver = (struct DriverInfoElement *)InstallParams.ClassInstallReserved;
        if (SelectedDriver == NULL)
        {
            SetLastError(ERROR_NO_DRIVER_SELECTED);
            goto cleanup;
        }

        /* Get .CoInstallers section name */
        Result = SetupDiGetActualSectionToInstallW(
            SelectedDriver->InfFileDetails->hInf,
            SelectedDriver->Details.SectionName,
            SectionName, MAX_PATH, &SectionNameLength, NULL);
        if (!Result || SectionNameLength > MAX_PATH - strlenW(DotCoInstallers) - 1)
            goto cleanup;
        lstrcatW(SectionName, DotCoInstallers);

        deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;

        /* Open/Create driver key information */
        hKey = SETUPDI_OpenDrvKey(set->HKLM, deviceInfo, KEY_READ | KEY_WRITE);
        if (hKey == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
            hKey = SETUPDI_CreateDrvKey(set->HKLM, deviceInfo, (UUID*)&DeviceInfoData->ClassGuid, KEY_READ | KEY_WRITE);
        if (hKey == INVALID_HANDLE_VALUE)
            goto cleanup;

        /* Install .CoInstallers section */
        DoAction = SPINST_REGISTRY;
        if (!(InstallParams.Flags & DI_NOFILECOPY))
        {
            DoAction |= SPINST_FILES;
            Context = SetupInitDefaultQueueCallback(InstallParams.hwndParent);
            if (!Context)
                goto cleanup;
        }
        Result = SETUPAPI_InstallFromInfSectionWithIncludes(InstallParams.hwndParent,
            SelectedDriver->InfFileDetails->hInf, SectionName,
            DoAction, hKey, SETUPAPI_GetInfSourceDirectory(SelectedDriver->InfFileDetails, SourceBuffer), SP_COPY_NEWER,
            SetupDefaultQueueCallbackW, Context,
            DeviceInfoSet, DeviceInfoData);
        if (!Result)
            goto cleanup;

        ret = TRUE;

cleanup:
        if (Context)
            SetupTermDefaultQueueCallback(Context);
        if (hKey != INVALID_HANDLE_VALUE)
            RegCloseKey(hKey);
    }

    TRACE("Returning %d\n", ret);
    return ret;
}

static BOOL
InfIsFromOEMLocation(
        IN PCWSTR FullName,
        OUT LPBOOL IsOEMLocation)
{
    PWCHAR last;

    last = strrchrW(FullName, '\\');
    if (!last)
    {
        /* No directory specified */
        *IsOEMLocation = FALSE;
    }
    else
    {
        LPWSTR Windir;
        UINT ret;

        Windir = MyMalloc((MAX_PATH + 1 + strlenW(InfDirectory)) * sizeof(WCHAR));
        if (!Windir)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }

        ret = GetSystemWindowsDirectoryW(Windir, MAX_PATH);
        if (ret == 0 || ret > MAX_PATH)
        {
            MyFree(Windir);
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        if (*Windir && Windir[strlenW(Windir) - 1] != '\\')
            strcatW(Windir, BackSlash);
        strcatW(Windir, InfDirectory);

        if ((SIZE_T)(last - FullName + 1) == strlenW(Windir) &&
            strncmpiW(FullName, Windir, last - FullName + 1) == 0)
        {
            /* The path is %SYSTEMROOT%\Inf */
            *IsOEMLocation = FALSE;
        }
        else
        {
            /* The file is in another place */
            *IsOEMLocation = TRUE;
        }
        MyFree(Windir);
    }
    return TRUE;
}

BOOL
SETUPAPI_PublishSelectedDriver(
    IN struct DriverInfoElement *SelectedDriver)
{
    WCHAR NewFileName[MAX_PATH];
    struct InfFileDetails *NewInfFileDetails;
    BOOL NeedtoCopyFile;

    if (!InfIsFromOEMLocation(SelectedDriver->Details.InfFileName, &NeedtoCopyFile))
        return FALSE;
    if (!NeedtoCopyFile)
        return TRUE;
    if (!SetupCopyOEMInfW(SelectedDriver->Details.InfFileName, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, NewFileName,
                          MAX_PATH, NULL, NULL) &&
        GetLastError() != ERROR_FILE_EXISTS)
    {
        return FALSE;
    }
    NewInfFileDetails = CreateInfFileDetails(NewFileName);
    if (!NewInfFileDetails)
        return FALSE;
    DereferenceInfFile(SelectedDriver->InfFileDetails);
    SelectedDriver->InfFileDetails = NewInfFileDetails;
    strcpyW(SelectedDriver->Details.InfFileName, NewFileName);
    return TRUE;
}

static BOOL
GetSoftwareValue(
    IN HINF hInf,
    IN PCWSTR Section,
    IN PCWSTR Key,
    OUT PWSTR Buffer,
    IN DWORD BufferSize)
{
    INFCONTEXT Context;
    DWORD Field, Count, Length, Used = 0;

    Buffer[0] = UNICODE_NULL;
    if (!SetupFindFirstLineW(hInf, Section, Key, &Context))
        return FALSE;

    Count = SetupGetFieldCount(&Context);
    for (Field = 1; Field <= Count; Field++)
    {
        if (Used && Used + 1 < BufferSize)
            Buffer[Used++] = L' ';
        if (!SetupGetStringFieldW(&Context, Field, &Buffer[Used], BufferSize - Used, &Length) || !Length)
            return FALSE;
        Used += Length - 1;
    }
    return TRUE;
}

/* A SoftwareBinary without a path is the file the package copied to its driver store directory (DIRID 13) */
static BOOL
ResolveSoftwareBinary(
    IN HINF hInf,
    IN OUT PWSTR Binary,
    IN DWORD Size)
{
    WCHAR Name[MAX_PATH];
    PCWSTR StoreDir;

    if (Binary[0] == L'\\' || (Binary[0] && Binary[1] == L':'))
        return TRUE;
    StoreDir = PARSER_get_driver_store_dir(hInf);
    if (StoreDir == NULL || strlenW(Binary) >= ARRAYSIZE(Name) || strlenW(StoreDir) + 1 + strlenW(Binary) >= Size)
        return FALSE;
    strcpyW(Name, Binary);
    sprintfW(Binary, L"%s\\%s", StoreDir, Name);
    return TRUE;
}

static VOID
InstallDeviceSoftware(
    IN HINF hInf,
    IN PCWSTR SectionName,
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData)
{
    static const WCHAR InstanceIdMarker[] = L"<<DeviceInstanceID>>";
    WCHAR SoftwareName[LINE_LEN], InstallSection[LINE_LEN], Binary[MAX_PATH];
    WCHAR Arguments[MAX_INF_STRING_LENGTH], Version[LINE_LEN], Installed[LINE_LEN];
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    PWSTR CommandLine, Marker, Out;
    PCWSTR In;
    INFCONTEXT Context;
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    HKEY DriverKey = INVALID_HANDLE_VALUE, SoftwareKey;
    DWORD Size, Type, Markers;
    INT SoftwareType;
    SIZE_T Length;

    if (!SetupFindFirstLineW(hInf, SectionName, L"AddSoftware", &Context))
        return;
    if (!SetupDiGetDeviceInstanceIdW(DeviceInfoSet, DeviceInfoData, InstanceId, ARRAYSIZE(InstanceId), NULL))
        return;
    DriverKey = SetupDiOpenDevRegKey(DeviceInfoSet, DeviceInfoData, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ | KEY_WRITE);

    do
    {
        if (!SetupGetStringFieldW(&Context, 1, SoftwareName, ARRAYSIZE(SoftwareName), NULL) ||
            !SetupGetStringFieldW(&Context, 3, InstallSection, ARRAYSIZE(InstallSection), NULL))
        {
            continue;
        }

        if (!GetSoftwareValue(hInf, InstallSection, L"SoftwareType", Arguments, ARRAYSIZE(Arguments)))
            continue;
        SoftwareType = strtolW(Arguments, NULL, 0);
        if (SoftwareType != 1)
        {
            WARN("AddSoftware %s: SoftwareType %d is not supported\n", debugstr_w(SoftwareName), SoftwareType);
            continue;
        }
        if (!GetSoftwareValue(hInf, InstallSection, L"SoftwareBinary", Binary, ARRAYSIZE(Binary)))
            continue;
        if (!ResolveSoftwareBinary(hInf, Binary, ARRAYSIZE(Binary)))
        {
            WARN("AddSoftware %s: %s is not in a driver store package\n", debugstr_w(SoftwareName), debugstr_w(Binary));
            continue;
        }
        GetSoftwareValue(hInf, InstallSection, L"SoftwareArguments", Arguments, ARRAYSIZE(Arguments));
        GetSoftwareValue(hInf, InstallSection, L"SoftwareVersion", Version, ARRAYSIZE(Version));

        SoftwareKey = NULL;
        if (DriverKey != INVALID_HANDLE_VALUE &&
            RegCreateKeyExW(DriverKey, L"Software", 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &SoftwareKey, NULL) == ERROR_SUCCESS)
        {
            Size = sizeof(Installed);
            if (Version[0] &&
                RegQueryValueExW(SoftwareKey, SoftwareName, NULL, &Type, (LPBYTE)Installed, &Size) == ERROR_SUCCESS &&
                Type == REG_SZ && !strcmpiW(Installed, Version))
            {
                RegCloseKey(SoftwareKey);
                continue;
            }
        }

        Markers = 0;
        for (In = Arguments; (In = strstrW(In, InstanceIdMarker)); In += ARRAYSIZE(InstanceIdMarker) - 1)
            Markers++;
        Length = strlenW(Binary) + strlenW(Arguments) + 4 +
                 Markers * strlenW(InstanceId);
        CommandLine = MyMalloc(Length * sizeof(WCHAR));
        if (CommandLine)
        {
            Out = CommandLine;
            Out += sprintfW(Out, L"\"%s\" ", Binary);
            for (In = Arguments; (Marker = strstrW(In, InstanceIdMarker)); In = Marker + ARRAYSIZE(InstanceIdMarker) - 1)
            {
                memcpy(Out, In, (Marker - In) * sizeof(WCHAR));
                Out += Marker - In;
                strcpyW(Out, InstanceId);
                Out += strlenW(InstanceId);
            }
            strcpyW(Out, In);

            ZeroMemory(&StartupInfo, sizeof(StartupInfo));
            StartupInfo.cb = sizeof(StartupInfo);
            if (CreateProcessW(Binary, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                               &StartupInfo, &ProcessInformation))
            {
                CloseHandle(ProcessInformation.hThread);
                CloseHandle(ProcessInformation.hProcess);
                if (SoftwareKey && Version[0])
                    RegSetValueExW(SoftwareKey, SoftwareName, 0, REG_SZ, (const BYTE *)Version, (strlenW(Version) + 1) * sizeof(WCHAR));
            }
            else
            {
                WARN("AddSoftware %s: CreateProcess(%s) failed %lu\n", debugstr_w(SoftwareName), debugstr_w(Binary), GetLastError());
            }
            MyFree(CommandLine);
        }
        if (SoftwareKey)
            RegCloseKey(SoftwareKey);
    } while (SetupFindNextMatchLineW(&Context, L"AddSoftware", &Context));

    if (DriverKey != INVALID_HANDLE_VALUE)
        RegCloseKey(DriverKey);
}

/* Without a prefix, the components of the base driver; with one, those of the extension it names */
static BOOL
RemoveDeviceComponents(
    IN HKEY DeviceKey,
    IN PCWSTR Prefix OPTIONAL)
{
    WCHAR Name[MAX_DEVICE_ID_LEN];
    HKEY DevicesKey;
    DWORD Index = 0, Size;
    BOOL Removed = FALSE;

    if (RegOpenKeyExW(DeviceKey, L"Devices", 0, KEY_READ | KEY_WRITE, &DevicesKey) != ERROR_SUCCESS)
        return FALSE;

    for (;;)
    {
        Size = ARRAYSIZE(Name);
        if (RegEnumKeyExW(DevicesKey, Index, Name, &Size, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;

        /* An extension package's component carries its ExtensionId and outlives the base driver */
        if ((Prefix ? strncmpiW(Name, Prefix, strlenW(Prefix)) != 0 : strchrW(Name, L'#') != NULL) ||
            RegDeleteTreeW(DevicesKey, Name) != ERROR_SUCCESS)
        {
            Index++;
            continue;
        }

        Removed = TRUE;
    }

    RegCloseKey(DevicesKey);
    return Removed;
}

static BOOL
AddDeviceComponent(
    IN HINF hInf,
    IN HKEY DevicesKey,
    IN PCWSTR Name,
    IN PCWSTR InstallSection)
{
    static const WCHAR CompatibleIds[] = L"SWC\\Generic\0";
    WCHAR Id[MAX_DEVICE_ID_LEN], Description[MAX_INF_STRING_LENGTH];
    INFCONTEXT Context;
    PWSTR HardwareIds, Out;
    DWORD Field, Count, Size;
    HKEY ComponentKey;
    LONG rc;

    if (!SetupFindFirstLineW(hInf, InstallSection, L"ComponentIDs", &Context))
    {
        WARN("AddComponent %s: [%s] has no ComponentIDs\n", debugstr_w(Name), debugstr_w(InstallSection));
        return FALSE;
    }

    Count = SetupGetFieldCount(&Context);
    HardwareIds = MyMalloc((Count * (MAX_DEVICE_ID_LEN + 4) + 1) * sizeof(WCHAR));
    if (!HardwareIds)
        return FALSE;

    Out = HardwareIds;
    for (Field = 1; Field <= Count; Field++)
    {
        if (!SetupGetStringFieldW(&Context, Field, Id, ARRAYSIZE(Id), NULL) || !Id[0])
            continue;
        Out += sprintfW(Out, L"SWC\\%s", Id) + 1;
    }
    *Out++ = UNICODE_NULL;

    if (Out == HardwareIds + 1)
    {
        MyFree(HardwareIds);
        return FALSE;
    }

    rc = RegCreateKeyExW(DevicesKey, Name, 0, NULL, 0, KEY_WRITE, NULL, &ComponentKey, NULL);
    if (rc == ERROR_SUCCESS)
    {
        rc = RegSetValueExW(ComponentKey, L"HardwareIds", 0, REG_MULTI_SZ, (const BYTE *)HardwareIds,
                            (DWORD)((Out - HardwareIds) * sizeof(WCHAR)));
        if (rc == ERROR_SUCCESS)
            rc = RegSetValueExW(ComponentKey, L"CompatibleIds", 0, REG_MULTI_SZ, (const BYTE *)CompatibleIds,
                                sizeof(CompatibleIds));
        RegDeleteValueW(ComponentKey, L"Description");
        if (rc == ERROR_SUCCESS &&
            SetupFindFirstLineW(hInf, InstallSection, L"Description", &Context) &&
            SetupGetStringFieldW(&Context, 1, Description, ARRAYSIZE(Description), &Size) &&
            Description[0])
        {
            rc = RegSetValueExW(ComponentKey, L"Description", 0, REG_SZ, (const BYTE *)Description,
                                Size * sizeof(WCHAR));
        }
        RegCloseKey(ComponentKey);
    }

    MyFree(HardwareIds);
    return rc == ERROR_SUCCESS;
}

/* Each AddComponent becomes a child software device, recorded under Devices of the parent's instance key as Windows 11 does */
static BOOL
InstallDeviceComponents(
    IN HINF hInf,
    IN PCWSTR SectionName,
    IN HKEY DeviceKey,
    IN PCWSTR Prefix OPTIONAL)
{
    WCHAR Name[MAX_DEVICE_ID_LEN], KeyName[MAX_DEVICE_ID_LEN], InstallSection[LINE_LEN];
    INFCONTEXT Context;
    HKEY DevicesKey;
    BOOL Changed;

    Changed = RemoveDeviceComponents(DeviceKey, Prefix);

    if (!SetupFindFirstLineW(hInf, SectionName, L"AddComponent", &Context))
        return Changed;

    if (RegCreateKeyExW(DeviceKey, L"Devices", 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &DevicesKey, NULL) != ERROR_SUCCESS)
        return Changed;

    do
    {
        if (!SetupGetStringFieldW(&Context, 1, Name, ARRAYSIZE(Name), NULL) ||
            !SetupGetStringFieldW(&Context, 3, InstallSection, ARRAYSIZE(InstallSection), NULL) ||
            !Name[0] || strchrW(Name, L'\\') || strchrW(Name, L'#'))
        {
            WARN("AddComponent line without a valid name and install section in [%s]\n", debugstr_w(SectionName));
            continue;
        }

        if (Prefix && strlenW(Prefix) + strlenW(Name) >= ARRAYSIZE(KeyName))
            continue;
        strcpyW(KeyName, Prefix ? Prefix : L"");
        strcatW(KeyName, Name);

        if (AddDeviceComponent(hInf, DevicesKey, KeyName, InstallSection))
            Changed = TRUE;
    } while (SetupFindNextMatchLineW(&Context, L"AddComponent", &Context));

    RegCloseKey(DevicesKey);
    return Changed;
}

/* [DeviceInstall32] AddDevice = <root instance ID>,<flags>,<section with HardwareIds>: Windows 11 creates the device when its package enters the driver store, and PnP installs it */
VOID
SETUPAPI_AddPackageRootDevices(
    IN PCWSTR InfPath)
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN], Section[LINE_LEN];
    INFCONTEXT Context, IdContext;
    PWSTR HardwareIds, Out;
    DEVINST Root, DevInst;
    DWORD Field, Count;
    CONFIGRET cr;
    HINF hInf;

    ASSERT(InfPath != NULL);

    hInf = SetupOpenInfFileW(InfPath, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        return;

    if (!SetupFindFirstLineW(hInf, L"DeviceInstall32", L"AddDevice", &Context) ||
        CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        SetupCloseInfFile(hInf);
        return;
    }

    do
    {
        /* TODO: the flags field of AddDevice */
        if (!SetupGetStringFieldW(&Context, 1, InstanceId, ARRAYSIZE(InstanceId), NULL) ||
            !SetupGetStringFieldW(&Context, 3, Section, ARRAYSIZE(Section), NULL) ||
            strncmpiW(InstanceId, L"ROOT\\", 5) != 0 ||
            !SetupFindFirstLineW(hInf, Section, L"HardwareIds", &IdContext))
        {
            WARN("AddDevice line without a root instance ID and a HardwareIds section in %s\n", debugstr_w(InfPath));
            continue;
        }

        if (CM_Locate_DevNodeW(&DevInst, InstanceId, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
            continue;

        Count = SetupGetFieldCount(&IdContext);
        HardwareIds = MyMalloc((Count * MAX_DEVICE_ID_LEN + 1) * sizeof(WCHAR));
        if (!HardwareIds)
            break;

        Out = HardwareIds;
        for (Field = 1; Field <= Count; Field++)
        {
            if (SetupGetStringFieldW(&IdContext, Field, Out, MAX_DEVICE_ID_LEN, NULL) && Out[0])
                Out += strlenW(Out) + 1;
        }
        *Out++ = UNICODE_NULL;
        ASSERT(Out <= HardwareIds + Count * MAX_DEVICE_ID_LEN + 1);

        cr = CR_INVALID_DATA;
        if (Out > HardwareIds + 1)
            cr = CM_Create_DevNodeW(&DevInst, InstanceId, Root, CM_CREATE_DEVNODE_PHANTOM);
        if (cr == CR_SUCCESS)
        {
            ASSERT(DevInst != 0);
            cr = CM_Set_DevNode_Registry_PropertyW(DevInst, CM_DRP_HARDWAREID, HardwareIds,
                                                   (ULONG)((Out - HardwareIds) * sizeof(WCHAR)), 0);
            if (cr == CR_SUCCESS)
                cr = CM_Create_DevNodeW(&DevInst, InstanceId, Root, CM_CREATE_DEVNODE_NORMAL);
            if (cr != CR_SUCCESS)
                CM_Uninstall_DevNode(DevInst, 0);
        }
        if (cr != CR_SUCCESS)
            WARN("AddDevice %s was not created: %lu\n", debugstr_w(InstanceId), cr);
        else if ((cr = CM_Reenumerate_DevNode(DevInst, CM_REENUMERATE_RETRY_INSTALLATION)) != CR_SUCCESS)
            WARN("AddDevice %s was created but not queued for installation: %lu\n", debugstr_w(InstanceId), cr);

        MyFree(HardwareIds);
    } while (SetupFindNextMatchLineW(&Context, L"AddDevice", &Context));

    SetupCloseInfFile(hInf);
}

static LPWSTR
GetDeviceIdList(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData,
    IN DWORD Property)
{
    DWORD Size = 0;
    LPWSTR List;

    if (SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet, DeviceInfoData, Property, NULL, NULL, 0, &Size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        return NULL;
    }

    List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 2 * sizeof(WCHAR));
    if (List && !SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet, DeviceInfoData, Property, NULL, (PBYTE)List, Size, NULL))
    {
        HeapFree(GetProcessHeap(), 0, List);
        List = NULL;
    }
    return List;
}

/* Windows 11 names an extension's component "{extensionid}#<name>" under Devices of the parent */
static VOID
FormatExtensionPrefix(
    IN const GUID *ExtensionId,
    OUT PWSTR Prefix)
{
    sprintfW(Prefix, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}#",
             ExtensionId->Data1, ExtensionId->Data2, ExtensionId->Data3,
             ExtensionId->Data4[0], ExtensionId->Data4[1], ExtensionId->Data4[2], ExtensionId->Data4[3],
             ExtensionId->Data4[4], ExtensionId->Data4[5], ExtensionId->Data4[6], ExtensionId->Data4[7]);
}

/* Extension INFs apply over the base driver once it is installed (Using an Extension INF File) */
static BOOL
ApplyDeviceExtension(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData,
    IN const struct DeviceExtension *Extension,
    IN DWORD DoAction,
    IN struct InstallQueueContext *QueueContext,
    IN HKEY DeviceKey,
    OUT BOOL *ComponentsChanged)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct InfFileDetails *Details;
    WCHAR SectionName[MAX_PATH], SourceBuffer[MAX_PATH], Prefix[MAX_GUID_STRING_LEN + 1];
    PWSTR pSectionName;
    DWORD SectionNameLength = 0;
    HKEY DriverKey, HardwareKey;
    BOOL Result = FALSE;

    Details = CreateInfFileDetails(Extension->InfPath);
    if (!Details)
        return FALSE;

    if (!SetupDiGetActualSectionToInstallW(Details->hInf, Extension->Section, SectionName, MAX_PATH, &SectionNameLength, NULL) ||
        SectionNameLength > MAX_PATH - (ARRAYSIZE(L".Components") - 1))
    {
        DereferenceInfFile(Details);
        return FALSE;
    }
    pSectionName = &SectionName[strlenW(SectionName)];

    DriverKey = SETUPDI_OpenDrvKey(set->HKLM, (struct DeviceInfo *)DeviceInfoData->Reserved, KEY_READ | KEY_WRITE);
    if (DriverKey != INVALID_HANDLE_VALUE)
    {
        Result = SETUPAPI_InstallFromInfSectionWithIncludes(NULL, Details->hInf, SectionName, DoAction, DriverKey,
                                                            SETUPAPI_GetInfSourceDirectory(Details, SourceBuffer),
                                                            SP_COPY_NEWER, InstallQueueCallback, QueueContext,
                                                            DeviceInfoSet, DeviceInfoData);
        RegCloseKey(DriverKey);
    }

    if (Result)
    {
        strcpyW(pSectionName, DotServices);
        if (!SetupInstallServicesFromInfSectionExW(Details->hInf, SectionName, 0, DeviceInfoSet, DeviceInfoData, NULL, NULL) &&
            GetLastError() != ERROR_SECTION_NOT_FOUND)
        {
            WARN("Extension %s: [%s] failed %lu\n", debugstr_w(Extension->InfPath), debugstr_w(SectionName), GetLastError());
        }

        strcpyW(pSectionName, DotHW);
        if ((DoAction & SPINST_REGISTRY) &&
            RegCreateKeyExW(DeviceKey, L"Device Parameters", 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE,
                            NULL, &HardwareKey, NULL) == ERROR_SUCCESS)
        {
            Result = SETUPAPI_InstallHardwareSection(Details->hInf, SectionName, HardwareKey, DeviceKey);
            RegCloseKey(HardwareKey);
        }

        strcpyW(pSectionName, L".Filters");
        SETUPAPI_InstallFilters(Details->hInf, SectionName, DeviceKey);

        strcpyW(pSectionName, L".Components");
        FormatExtensionPrefix(&Extension->ExtensionId, Prefix);
        if (InstallDeviceComponents(Details->hInf, SectionName, DeviceKey, Prefix))
            *ComponentsChanged = TRUE;
    }

    if (!Result)
        WARN("Extension %s on [%s] failed %lu\n", debugstr_w(Extension->InfPath), debugstr_w(Extension->Section), GetLastError());

    DereferenceInfFile(Details);
    return Result;
}

static VOID
InstallExtensionSoftware(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData,
    IN const struct DeviceExtension *Extension)
{
    struct InfFileDetails *Details;
    WCHAR SectionName[MAX_PATH];
    DWORD SectionNameLength = 0;

    Details = CreateInfFileDetails(Extension->InfPath);
    if (!Details)
        return;

    if (SetupDiGetActualSectionToInstallW(Details->hInf, Extension->Section, SectionName, MAX_PATH, &SectionNameLength, NULL) &&
        SectionNameLength <= MAX_PATH - (ARRAYSIZE(L".Software") - 1))
    {
        strcatW(SectionName, DotSoftware);
        InstallDeviceSoftware(Details->hInf, SectionName, DeviceInfoSet, DeviceInfoData);
    }

    DereferenceInfFile(Details);
}

static BOOL
InstallDriverClass(
    IN HWND hwndParent,
    IN struct DriverInfoElement *SelectedDriver,
    IN DWORD InstallFlags)
{
    WCHAR SectionName[MAX_PATH];

    ASSERT(SelectedDriver != NULL);
    ASSERT(SelectedDriver->InfFileDetails != NULL);

    if (!SetupDiGetActualSectionToInstallW(SelectedDriver->InfFileDetails->hInf, L"ClassInstall32", SectionName,
                                           ARRAYSIZE(SectionName), NULL, NULL) ||
        SetupGetLineCountW(SelectedDriver->InfFileDetails->hInf, SectionName) == -1)
    {
        /* TODO: name the class key of a package whose class is not installed and that has no ClassInstall32 */
        return TRUE;
    }

    /* FIXME: the class description of ClassInstall32 lands in the default value instead of an indirect ClassDesc string */
    return SetupDiInstallClassExW(hwndParent, SelectedDriver->Details.InfFileName, InstallFlags & DI_QUIETINSTALL,
                                  NULL, NULL, NULL, NULL);
}

/***********************************************************************
 *		SetupDiInstallDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiInstallDevice(
        IN HDEVINFO DeviceInfoSet,
        IN OUT PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;
    SP_DEVINSTALL_PARAMS_W InstallParams;
    struct DriverInfoElement *SelectedDriver;
    struct InfFileDetails *SourceInfFileDetails = NULL;
    SYSTEMTIME DriverDate;
    WCHAR SectionName[MAX_PATH];
    WCHAR Buffer[32];
    DWORD SectionNameLength = 0;
    BOOL Result = FALSE;
    ULONG DoAction;
    DWORD RequiredSize;
    LPWSTR pSectionName = NULL;
    WCHAR ClassName[MAX_CLASS_NAME_LEN];
    GUID ClassGuid;
    LPWSTR lpGuidString = NULL, lpFullGuidString = NULL;
    BOOL RebootRequired = FALSE;
    struct InstallQueueContext QueueContext;
    DWORD ConfigFlags, ConfigFlagsType;
    HKEY hKey = INVALID_HANDLE_VALUE;
    HKEY hHwKey = INVALID_HANDLE_VALUE;
    LARGE_INTEGER fullVersion;
    LONG rc;
    PVOID Context = NULL;
    WCHAR SourceBuffer[MAX_PATH];
    BOOL PreviouslyInstalled = FALSE;
    BOOL ComponentsChanged = FALSE;
    struct DeviceExtension *Extensions = NULL;
    DWORD ExtensionCount = 0, ExtensionIndex;
    LPWSTR HardwareIds = NULL, CompatibleIds = NULL;
    BOOL ret = FALSE; /* Return value */

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet)
        SetLastError(ERROR_INVALID_PARAMETER);
    else if (DeviceInfoSet == (HDEVINFO)INVALID_HANDLE_VALUE)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (((struct DeviceInfoSet *)DeviceInfoSet)->magic != SETUP_DEVICE_INFO_SET_MAGIC)
        SetLastError(ERROR_INVALID_HANDLE);
    else if (DeviceInfoData && DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA))
        SetLastError(ERROR_INVALID_USER_BUFFER);
    else
        Result = TRUE;

    if (!Result)
    {
        /* One parameter is bad */
        goto cleanup;
    }

    InstallParams.cbSize = sizeof(SP_DEVINSTALL_PARAMS_W);
    Result = SetupDiGetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
    if (!Result)
        goto cleanup;

    if (InstallParams.FlagsEx & DI_FLAGSEX_SETFAILEDINSTALL)
    {
        /* Set FAILEDINSTALL in ConfigFlags registry value */
        DWORD ConfigFlags, regType;
        Result = SetupDiGetDeviceRegistryPropertyW(
            DeviceInfoSet,
            DeviceInfoData,
            SPDRP_CONFIGFLAGS,
            &regType,
            (PBYTE)&ConfigFlags,
            sizeof(ConfigFlags),
            NULL);
        if (!Result || regType != REG_DWORD)
        {
            SetLastError(ERROR_GEN_FAILURE);
            goto cleanup;
        }
        ConfigFlags |= CONFIGFLAG_FAILEDINSTALL;
        ConfigFlags &= ~CONFIGFLAG_REINSTALL;
        Result = SetupDiSetDeviceRegistryPropertyW(
            DeviceInfoSet,
            DeviceInfoData,
            SPDRP_CONFIGFLAGS,
            (PBYTE)&ConfigFlags,
            sizeof(ConfigFlags));
        if (!Result)
        {
            SetLastError(ERROR_GEN_FAILURE);
            goto cleanup;
        }

        ret = TRUE;
        goto cleanup;
    }

    SelectedDriver = (struct DriverInfoElement *)InstallParams.ClassInstallReserved;
    if (SelectedDriver == NULL)
    {
        SetLastError(ERROR_NO_DRIVER_SELECTED);
        goto cleanup;
    }

    /* Publishing the INF changes InfFileDetails to the system INF directory.
     * Keep the package's original source directory alive for CopyFiles. */
    SourceInfFileDetails = SelectedDriver->InfFileDetails;
    ReferenceInfFile(SourceInfFileDetails);

    FileTimeToSystemTime(&SelectedDriver->Info.DriverDate, &DriverDate);

    Result = SetupDiGetActualSectionToInstallW(
        SelectedDriver->InfFileDetails->hInf,
        SelectedDriver->Details.SectionName,
        SectionName, MAX_PATH, &SectionNameLength, NULL);
    if (!Result || SectionNameLength > MAX_PATH - (ARRAYSIZE(L".Components") - 1))
        goto cleanup;
    pSectionName = &SectionName[strlenW(SectionName)];

    /* Get information from [Version] section */
    if (!SetupDiGetINFClassW(SelectedDriver->Details.InfFileName, &ClassGuid, ClassName, MAX_CLASS_NAME_LEN, &RequiredSize))
        goto cleanup;
    /* Format ClassGuid to a string */
    if (UuidToStringW((UUID*)&ClassGuid, &lpGuidString) != RPC_S_OK)
        goto cleanup;
    RequiredSize = lstrlenW(lpGuidString);
    lpFullGuidString = HeapAlloc(GetProcessHeap(), 0, (RequiredSize + 3) * sizeof(WCHAR));
    if (!lpFullGuidString)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    lpFullGuidString[0] = '{';
    memcpy(&lpFullGuidString[1], lpGuidString, RequiredSize * sizeof(WCHAR));
    lpFullGuidString[RequiredSize + 1] = '}';
    lpFullGuidString[RequiredSize + 2] = '\0';

    Result = SETUPAPI_PublishSelectedDriver(SelectedDriver);
    if (!Result)
        goto cleanup;

    if (!InstallDriverClass(InstallParams.hwndParent, SelectedDriver, InstallParams.Flags))
        goto cleanup;

    deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;

    /* Open/Create driver key information */
    hKey = SETUPDI_CreateDrvKey(set->HKLM, deviceInfo, (UUID*)&ClassGuid, KEY_READ | KEY_WRITE);
    if (hKey == INVALID_HANDLE_VALUE)
        goto cleanup;
    memcpy(&deviceInfo->ClassGuid, &ClassGuid, sizeof(GUID));
    memcpy(&DeviceInfoData->ClassGuid, &ClassGuid, sizeof(GUID));

    PreviouslyInstalled = HasOtherDriver(hKey, SelectedDriver->InfFileDetails->FileName, SectionName);

    /* Install main section */
    DoAction = 0;
    if (!(InstallParams.FlagsEx & DI_FLAGSEX_NO_DRVREG_MODIFY))
        DoAction |= SPINST_REGISTRY;
    if (!(InstallParams.Flags & DI_NOFILECOPY))
    {
        DoAction |= SPINST_FILES;
        Context = SetupInitDefaultQueueCallback(InstallParams.hwndParent);
        if (!Context)
            goto cleanup;
    }
    QueueContext.DefaultContext = Context;
    QueueContext.Delayed = FALSE;
    *pSectionName = '\0';
    Result = SETUPAPI_InstallFromInfSectionWithIncludes(InstallParams.hwndParent,
        SelectedDriver->InfFileDetails->hInf, SectionName,
        DoAction, hKey, SETUPAPI_GetInfSourceDirectory(SourceInfFileDetails, SourceBuffer), SP_COPY_NEWER,
        InstallQueueCallback, &QueueContext,
        DeviceInfoSet, DeviceInfoData);
    if (!Result)
        goto cleanup;
    if (QueueContext.Delayed)
    {
        RebootRequired = TRUE;
        InstallParams.Flags |= DI_NEEDREBOOT;
    }
    InstallParams.Flags |= DI_NOFILECOPY;
    SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);

    /* Write information to driver key */
    *pSectionName = UNICODE_NULL;
    memcpy(&fullVersion, &SelectedDriver->Info.DriverVersion, sizeof(LARGE_INTEGER));
    TRACE("Write information to driver key\n");
    TRACE("DriverDate      : '%u-%u-%u'\n", DriverDate.wMonth, DriverDate.wDay, DriverDate.wYear);
    TRACE("DriverDesc      : '%s'\n", debugstr_w(SelectedDriver->Info.Description));
    TRACE("DriverVersion   : '%ld.%ld.%lu.%ld'\n", fullVersion.HighPart >> 16, fullVersion.HighPart & 0xffff, fullVersion.LowPart >> 16, fullVersion.LowPart & 0xffff);
    TRACE("InfPath         : '%s'\n", debugstr_w(SelectedDriver->InfFileDetails->FileName));
    TRACE("InfSection      : '%s'\n", debugstr_w(SelectedDriver->Details.SectionName));
    TRACE("InfSectionExt   : '%s'\n", debugstr_w(&SectionName[strlenW(SelectedDriver->Details.SectionName)]));
    TRACE("MatchingDeviceId: '%s'\n", debugstr_w(SelectedDriver->MatchingId));
    TRACE("ProviderName    : '%s'\n", debugstr_w(SelectedDriver->Info.ProviderName));
    sprintfW(Buffer, DateFormat, DriverDate.wMonth, DriverDate.wDay, DriverDate.wYear);
    rc = RegSetValueExW(hKey, REGSTR_DRIVER_DATE, 0, REG_SZ, (const BYTE *)Buffer, (strlenW(Buffer) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_DRIVER_DATE_DATA, 0, REG_BINARY, (const BYTE *)&SelectedDriver->Info.DriverDate, sizeof(FILETIME));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_DRVDESC, 0, REG_SZ, (const BYTE *)SelectedDriver->Info.Description, (strlenW(SelectedDriver->Info.Description) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
    {
        sprintfW(Buffer, VersionFormat, fullVersion.HighPart >> 16, fullVersion.HighPart & 0xffff, fullVersion.LowPart >> 16, fullVersion.LowPart & 0xffff);
        rc = RegSetValueExW(hKey, REGSTR_DRIVER_VERSION, 0, REG_SZ, (const BYTE *)Buffer, (strlenW(Buffer) + 1) * sizeof(WCHAR));
    }
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_INFPATH, 0, REG_SZ, (const BYTE *)SelectedDriver->InfFileDetails->FileName, (strlenW(SelectedDriver->InfFileDetails->FileName) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_INFSECTION, 0, REG_SZ, (const BYTE *)SelectedDriver->Details.SectionName, (strlenW(SelectedDriver->Details.SectionName) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_INFSECTIONEXT, 0, REG_SZ, (const BYTE *)&SectionName[strlenW(SelectedDriver->Details.SectionName)], (strlenW(SectionName) - strlenW(SelectedDriver->Details.SectionName) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_MATCHINGDEVID, 0, REG_SZ, (const BYTE *)SelectedDriver->MatchingId, (strlenW(SelectedDriver->MatchingId) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_PROVIDER_NAME, 0, REG_SZ, (const BYTE *)SelectedDriver->Info.ProviderName, (strlenW(SelectedDriver->Info.ProviderName) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
       SetLastError(rc);
       goto cleanup;
    }
    RegCloseKey(hKey);
    hKey = INVALID_HANDLE_VALUE;

    /* FIXME: Process .LogConfigOverride section */

    /* Install .Services section */
    strcpyW(pSectionName, DotServices);
    Result = SetupInstallServicesFromInfSectionExW(
        SelectedDriver->InfFileDetails->hInf,
        SectionName,
        0,
        DeviceInfoSet,
        DeviceInfoData,
        NULL,
        NULL);
    if (!Result)
    {
        if (GetLastError() != ERROR_SECTION_NOT_FOUND)
            goto cleanup;
        SetLastError(ERROR_SUCCESS);
    }
    if (GetLastError() == ERROR_SUCCESS_REBOOT_REQUIRED)
        RebootRequired = TRUE;

    strcpyW(pSectionName, L".Wdf");
    if (!SETUPAPI_InstallWdfSection(SelectedDriver->InfFileDetails->hInf,
                                    SectionName,
                                    ((struct DeviceInfoSet *)DeviceInfoSet)->HKLM))
    {
        goto cleanup;
    }

    /* Open device registry key. DDInstall.HW AddReg commonly creates
     * nested subkeys such as "Interrupt Management\\..."; KEY_SET_VALUE
     * alone cannot do that. */
    hKey = SETUPDI_OpenDevKey(((struct DeviceInfoSet *)DeviceInfoSet)->HKLM,
                              (struct DeviceInfo *)DeviceInfoData->Reserved,
                              KEY_READ | KEY_WRITE);
    if (hKey == INVALID_HANDLE_VALUE)
        goto cleanup;

    rc = RegCreateKeyExW(hKey,
                         L"Device Parameters",
                         0,
                         NULL,
                         REG_OPTION_NON_VOLATILE,
                         KEY_READ | KEY_WRITE,
                         NULL,
                         &hHwKey,
                         NULL);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }

    /* Install .HW section */
    strcpyW(pSectionName, DotHW);
    if (!(InstallParams.FlagsEx & DI_FLAGSEX_NO_DRVREG_MODIFY))
    {
        Result = SETUPAPI_InstallHardwareSection(SelectedDriver->InfFileDetails->hInf,
                                                 SectionName,
                                                 hHwKey,
                                                 hKey);
        if (!Result)
            goto cleanup;
    }
    RegCloseKey(hHwKey);
    hHwKey = INVALID_HANDLE_VALUE;

    strcpyW(pSectionName, L".Filters");
    SETUPAPI_InstallFilters(SelectedDriver->InfFileDetails->hInf, SectionName, hKey);
    strcpyW(pSectionName, L".Components");
    ComponentsChanged = InstallDeviceComponents(SelectedDriver->InfFileDetails->hInf, SectionName, hKey, NULL);
    *pSectionName = UNICODE_NULL;

    /* Write information to enum key */
    TRACE("Write information to enum key\n");
    TRACE("Class           : '%s'\n", debugstr_w(ClassName));
    TRACE("ClassGUID       : '%s'\n", debugstr_w(lpFullGuidString));
    TRACE("DeviceDesc      : '%s'\n", debugstr_w(SelectedDriver->Info.Description));
    TRACE("Mfg             : '%s'\n", debugstr_w(SelectedDriver->Info.MfgName));
    rc = RegSetValueExW(hKey, REGSTR_VAL_CLASSGUID, 0, REG_SZ, (const BYTE *)lpFullGuidString, (strlenW(lpFullGuidString) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_DEVDESC, 0, REG_SZ, (const BYTE *)SelectedDriver->Info.Description, (strlenW(SelectedDriver->Info.Description) + 1) * sizeof(WCHAR));
    if (rc == ERROR_SUCCESS)
        rc = RegSetValueExW(hKey, REGSTR_VAL_MFG, 0, REG_SZ, (const BYTE *)SelectedDriver->Info.MfgName, (strlenW(SelectedDriver->Info.MfgName) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
       SetLastError(rc);
       goto cleanup;
    }

    /* TODO: the extensions a device had are not recorded, so the components of one that no longer applies stay */
    HardwareIds = GetDeviceIdList(DeviceInfoSet, DeviceInfoData, SPDRP_HARDWAREID);
    CompatibleIds = GetDeviceIdList(DeviceInfoSet, DeviceInfoData, SPDRP_COMPATIBLEIDS);
    if ((HardwareIds || CompatibleIds) &&
        SETUPAPI_FindDeviceExtensions(HardwareIds, CompatibleIds, &Extensions, &ExtensionCount))
    {
        for (ExtensionIndex = 0; ExtensionIndex < ExtensionCount; ExtensionIndex++)
        {
            ApplyDeviceExtension(DeviceInfoSet, DeviceInfoData, &Extensions[ExtensionIndex], DoAction, &QueueContext,
                                 hKey, &ComponentsChanged);
        }
    }
    if (QueueContext.Delayed)
    {
        RebootRequired = TRUE;
        InstallParams.Flags |= DI_NEEDREBOOT;
        SetupDiSetDeviceInstallParamsW(DeviceInfoSet, DeviceInfoData, &InstallParams);
    }

    SETUPAPI_RecordInstalledDriverPackage(SelectedDriver->InfFileDetails);

    if (SetupDiGetDeviceRegistryPropertyW(DeviceInfoSet,
                                          DeviceInfoData,
                                          SPDRP_CONFIGFLAGS,
                                          &ConfigFlagsType,
                                          (PBYTE)&ConfigFlags,
                                          sizeof(ConfigFlags),
                                          NULL) &&
        ConfigFlagsType == REG_DWORD &&
        (ConfigFlags & (CONFIGFLAG_FAILEDINSTALL | CONFIGFLAG_REINSTALL)))
    {
        ConfigFlags &= ~(CONFIGFLAG_FAILEDINSTALL | CONFIGFLAG_REINSTALL);
        if (!SetupDiSetDeviceRegistryPropertyW(DeviceInfoSet,
                                               DeviceInfoData,
                                               SPDRP_CONFIGFLAGS,
                                               (PBYTE)&ConfigFlags,
                                               sizeof(ConfigFlags)))
        {
            goto cleanup;
        }
    }

    /* Start the device only when INF processing associated a function service. */
    if (HasAssociatedService(DeviceInfoSet, DeviceInfoData) &&
        !RebootRequired &&
        !(InstallParams.Flags & (DI_NEEDRESTART | DI_NEEDREBOOT | DI_DONOTCALLCONFIGMG)))
    {
        ret = RestartDevice(DeviceInfoSet, DeviceInfoData, PreviouslyInstalled);
    }
    else
    {
        ret = TRUE;
    }

    if (ret && ComponentsChanged)
        CM_Reenumerate_DevNode_Ex(((struct DeviceInfo *)DeviceInfoData->Reserved)->dnDevInst, 0, set->hMachine);

    if (ret)
    {
        strcpyW(pSectionName, DotSoftware);
        InstallDeviceSoftware(SelectedDriver->InfFileDetails->hInf, SectionName, DeviceInfoSet, DeviceInfoData);
        for (ExtensionIndex = 0; ExtensionIndex < ExtensionCount; ExtensionIndex++)
            InstallExtensionSoftware(DeviceInfoSet, DeviceInfoData, &Extensions[ExtensionIndex]);
    }

cleanup:
    /* End of installation */
    HeapFree(GetProcessHeap(), 0, Extensions);
    HeapFree(GetProcessHeap(), 0, HardwareIds);
    HeapFree(GetProcessHeap(), 0, CompatibleIds);
    if (hHwKey != INVALID_HANDLE_VALUE)
        RegCloseKey(hHwKey);
    if (hKey != INVALID_HANDLE_VALUE)
        RegCloseKey(hKey);
    if (lpGuidString)
        RpcStringFreeW(&lpGuidString);
    HeapFree(GetProcessHeap(), 0, lpFullGuidString);
    if (Context)
        SetupTermDefaultQueueCallback(Context);
    if (SourceInfFileDetails)
        DereferenceInfFile(SourceInfFileDetails);
    TRACE("Returning %d\n", ret);
    return ret;
}

HKEY SETUPDI_CreateDevKey(HKEY RootKey, struct DeviceInfo *devInfo, REGSAM samDesired)
{
    HKEY enumKey, key = INVALID_HANDLE_VALUE;
    LONG l;

    l = RegCreateKeyExW(RootKey, REGSTR_PATH_SYSTEMENUM, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_CREATE_SUB_KEY, NULL, &enumKey, NULL);
    if (!l)
    {
        l = RegCreateKeyExW(enumKey, devInfo->instanceId, 0, NULL, REG_OPTION_NON_VOLATILE, samDesired, NULL, &key, NULL);
        RegCloseKey(enumKey);
    }
    if (l)
        SetLastError(l);
    return key;
}

HKEY SETUPDI_CreateDrvKey(HKEY RootKey, struct DeviceInfo *devInfo, UUID *ClassGuid, REGSAM samDesired)
{
    HKEY key = INVALID_HANDLE_VALUE;
    LPWSTR lpGuidString = NULL;
    LPWSTR DriverKey = NULL; /* {GUID}\Index */
    LPWSTR pDeviceInstance; /* Points into DriverKey, on the Index field */
    DWORD Index; /* Index used in the DriverKey name */
    DWORD dwSize;
    DWORD Disposition;
    DWORD rc;
    HKEY hHWProfileKey = INVALID_HANDLE_VALUE;
    HKEY hEnumKey = NULL;
    HKEY hClassKey = NULL;
    HKEY hDeviceKey = INVALID_HANDLE_VALUE;
    HKEY hKey = NULL;

    /* Open device key, to read Driver value */
    hDeviceKey = SETUPDI_OpenDevKey(RootKey, devInfo, KEY_QUERY_VALUE | KEY_SET_VALUE);
    if (hDeviceKey == INVALID_HANDLE_VALUE)
        goto cleanup;

    rc = RegOpenKeyExW(RootKey, REGSTR_PATH_CLASS_NT, 0, KEY_CREATE_SUB_KEY, &hClassKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }

    rc = RegQueryValueExW(hDeviceKey, REGSTR_VAL_DRIVER, NULL, NULL, NULL, &dwSize);
    if (rc == ERROR_SUCCESS && UuidToStringW(ClassGuid, &lpGuidString) == RPC_S_OK)
    {
        DriverKey = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, dwSize + sizeof(WCHAR));
        if (DriverKey &&
            RegQueryValueExW(hDeviceKey, REGSTR_VAL_DRIVER, NULL, NULL, (LPBYTE)DriverKey, &dwSize) == ERROR_SUCCESS &&
            (DriverKey[0] != '{' ||
             strncmpiW(&DriverKey[1], lpGuidString, strlenW(lpGuidString)) != 0 ||
             DriverKey[1 + strlenW(lpGuidString)] != '}'))
        {
            RegDeleteTreeW(hClassKey, DriverKey);
            RegDeleteValueW(hDeviceKey, REGSTR_VAL_DRIVER);
        }
        HeapFree(GetProcessHeap(), 0, DriverKey);
        DriverKey = NULL;
        RpcStringFreeW(&lpGuidString);
        lpGuidString = NULL;
    }

    rc = RegQueryValueExW(hDeviceKey, REGSTR_VAL_DRIVER, NULL, NULL, NULL, &dwSize);
    if (rc != ERROR_SUCCESS)
    {
        /* Create a new driver key */

        if (UuidToStringW(ClassGuid, &lpGuidString) != RPC_S_OK)
            goto cleanup;

        /* The driver key is in \System\CurrentControlSet\Control\Class\{GUID}\Index */
        DriverKey = HeapAlloc(GetProcessHeap(), 0, (strlenW(lpGuidString) + 7) * sizeof(WCHAR) + sizeof(UNICODE_NULL));
        if (!DriverKey)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }

        DriverKey[0] = '{';
        strcpyW(&DriverKey[1], lpGuidString);
        pDeviceInstance = &DriverKey[strlenW(DriverKey)];
        *pDeviceInstance++ = '}';
        *pDeviceInstance++ = '\\';

        /* Try all values for Index between 0 and 9999 */
        Index = 0;
        while (Index <= 9999)
        {
            sprintfW(pDeviceInstance, InstanceKeyFormat, Index);
            rc = RegCreateKeyExW(hClassKey,
                DriverKey,
                0,
                NULL,
                REG_OPTION_NON_VOLATILE,
                KEY_READ | KEY_WRITE,
                NULL,
                &hKey,
                &Disposition);
            if (rc != ERROR_SUCCESS)
            {
                SetLastError(rc);
                goto cleanup;
            }
            if (Disposition == REG_CREATED_NEW_KEY)
                break;
            RegCloseKey(hKey);
            hKey = NULL;
            Index++;
        }

        if (Index > 9999)
        {
            /* Unable to create more than 9999 devices within the same class */
            SetLastError(ERROR_GEN_FAILURE);
            goto cleanup;
        }

        /* Write the new Driver value */
        rc = RegSetValueExW(hDeviceKey, REGSTR_VAL_DRIVER, 0, REG_SZ, (const BYTE *)DriverKey, (strlenW(DriverKey) + 1) * sizeof(WCHAR));
        if (rc != ERROR_SUCCESS)
        {
            SetLastError(rc);
            goto cleanup;
        }
    }
    else
    {
        /* Open the existing driver key */

        DriverKey = HeapAlloc(GetProcessHeap(), 0, dwSize);
        if (!DriverKey)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            goto cleanup;
        }

        rc = RegQueryValueExW(hDeviceKey, REGSTR_VAL_DRIVER, NULL, NULL, (LPBYTE)DriverKey, &dwSize);
        if (rc != ERROR_SUCCESS)
        {
            SetLastError(rc);
            goto cleanup;
        }

        rc = RegCreateKeyExW(hClassKey,
            DriverKey,
            0,
            NULL,
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            NULL,
            &hKey,
            &Disposition);
        if (rc != ERROR_SUCCESS)
        {
            SetLastError(rc);
            goto cleanup;
        }
    }

    key = hKey;

cleanup:
        if (lpGuidString)
            RpcStringFreeW(&lpGuidString);
        HeapFree(GetProcessHeap(), 0, DriverKey);
        if (hHWProfileKey != INVALID_HANDLE_VALUE)
            RegCloseKey(hHWProfileKey);
        if (hEnumKey != NULL)
            RegCloseKey(hEnumKey);
        if (hClassKey != NULL)
            RegCloseKey(hClassKey);
        if (hDeviceKey != INVALID_HANDLE_VALUE)
            RegCloseKey(hDeviceKey);
        if (hKey != NULL && hKey != key)
            RegCloseKey(hKey);

    TRACE("Returning 0x%p\n", hKey);
    return hKey;
}

HKEY SETUPDI_OpenDevKey(HKEY RootKey, struct DeviceInfo *devInfo, REGSAM samDesired)
{
    HKEY enumKey, key = INVALID_HANDLE_VALUE;
    LONG l;

    l = RegOpenKeyExW(RootKey, REGSTR_PATH_SYSTEMENUM, 0, READ_CONTROL, &enumKey);
    if (!l)
    {
        l = RegOpenKeyExW(enumKey, devInfo->instanceId, 0, samDesired, &key);
        RegCloseKey(enumKey);
    }
    if (l)
        SetLastError(l);
    return key;
}

HKEY SETUPDI_OpenDrvKey(HKEY RootKey, struct DeviceInfo *devInfo, REGSAM samDesired)
{
    LPWSTR DriverKey = NULL;
    DWORD dwLength = 0;
    DWORD dwRegType;
    DWORD rc;
    HKEY hEnumKey = NULL;
    HKEY hKey = NULL;
    HKEY key = INVALID_HANDLE_VALUE;

    hKey = SETUPDI_OpenDevKey(RootKey, devInfo, KEY_QUERY_VALUE);
    if (hKey == INVALID_HANDLE_VALUE)
        goto cleanup;
    /* Read the 'Driver' key */
    rc = RegQueryValueExW(hKey, REGSTR_VAL_DRIVER, NULL, &dwRegType, NULL, &dwLength);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    else if (dwRegType != REG_SZ)
    {
        SetLastError(ERROR_GEN_FAILURE);
        goto cleanup;
    }
    DriverKey = HeapAlloc(GetProcessHeap(), 0, dwLength);
    if (!DriverKey)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        goto cleanup;
    }
    rc = RegQueryValueExW(hKey, REGSTR_VAL_DRIVER, NULL, &dwRegType, (LPBYTE)DriverKey, &dwLength);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    RegCloseKey(hKey);
    hKey = NULL;
    /* Need to open the driver key */
    rc = RegOpenKeyExW(
        RootKey,
        REGSTR_PATH_CLASS_NT,
        0, /* Options */
        READ_CONTROL,
        &hEnumKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    rc = RegOpenKeyExW(
        hEnumKey,
        DriverKey,
        0, /* Options */
        samDesired,
        &hKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        goto cleanup;
    }
    key = hKey;

cleanup:
    if (hEnumKey != NULL)
        RegCloseKey(hEnumKey);
    if (hKey != NULL && hKey != key)
        RegCloseKey(hKey);
    if (DriverKey)
        HeapFree(GetProcessHeap(), 0, DriverKey);
    return key;
}

/***********************************************************************
 *		SetupDiOpenDevRegKey (SETUPAPI.@)
 */
HKEY WINAPI SetupDiOpenDevRegKey(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Scope,
        DWORD HwProfile,
        DWORD KeyType,
        REGSAM samDesired)
{
    struct DeviceInfoSet *set = DeviceInfoSet;
    struct DeviceInfo *devInfo;
    HKEY key = INVALID_HANDLE_VALUE;
    HKEY RootKey;

    TRACE("%s(%p %p %d %d %d %x)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
          Scope, HwProfile, KeyType, samDesired);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (Scope != DICS_FLAG_GLOBAL && Scope != DICS_FLAG_CONFIGSPECIFIC)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return INVALID_HANDLE_VALUE;
    }
    if (KeyType != DIREG_DEV && KeyType != DIREG_DRV)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return INVALID_HANDLE_VALUE;
    }
    devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (devInfo->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (devInfo->Phantom)
    {
        SetLastError(ERROR_DEVINFO_NOT_REGISTERED);
        return INVALID_HANDLE_VALUE;
    }
    if (Scope != DICS_FLAG_GLOBAL)
    {
        RootKey = OpenHardwareProfileKey(set->HKLM, HwProfile, 0);
        if (RootKey == INVALID_HANDLE_VALUE)
            return INVALID_HANDLE_VALUE;
    }
    else
        RootKey = set->HKLM;
    switch (KeyType)
    {
        case DIREG_DEV:
            key = SETUPDI_OpenDevKey(RootKey, devInfo, KEY_QUERY_VALUE);
            if (key != INVALID_HANDLE_VALUE)
            {
                LONG rc;
                HKEY hTempKey = key;
                rc = RegOpenKeyExW(hTempKey,
                                   L"Device Parameters",
                                   0,
                                   samDesired,
                                   &key);
                RegCloseKey(hTempKey);
                if (rc != ERROR_SUCCESS)
                {
                    key = INVALID_HANDLE_VALUE;
                    SetLastError(rc);
                }
            }
            break;
        case DIREG_DRV:
            key = SETUPDI_OpenDrvKey(RootKey, devInfo, samDesired);
            break;
        default:
            WARN("unknown KeyType %d\n", KeyType);
    }
    if (RootKey != set->HKLM)
        RegCloseKey(RootKey);
    if (key == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND)
        SetLastError(ERROR_KEY_DOES_NOT_EXIST);
    return key;
}

static BOOL SETUPDI_DeleteDevKey(HKEY RootKey, struct DeviceInfo *devInfo)
{
    HKEY hKey;
    LONG rc;

    hKey = SETUPDI_OpenDevKey(RootKey, devInfo, KEY_READ);
    if (hKey == INVALID_HANDLE_VALUE)
        return FALSE;
    rc = RegDeleteTreeW(hKey, L"Device Parameters");
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    return TRUE;
}

static BOOL SETUPDI_DeleteDrvKey(HKEY RootKey, struct DeviceInfo *devInfo)
{
    HKEY hKey;
    LONG rc;

    hKey = SETUPDI_OpenDrvKey(RootKey, devInfo, KEY_ALL_ACCESS);
    if (hKey == INVALID_HANDLE_VALUE)
        return FALSE;
    rc = RegDeleteTreeW(hKey, NULL);
    if (rc == ERROR_SUCCESS)
        rc = RegDeleteKeyW(hKey, L"");
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS)
    {
        SetLastError(rc);
        return FALSE;
    }
    return TRUE;
}

/***********************************************************************
 *		SetupDiDeleteDevRegKey (SETUPAPI.@)
 */
BOOL WINAPI SetupDiDeleteDevRegKey(
        HDEVINFO DeviceInfoSet,
        PSP_DEVINFO_DATA DeviceInfoData,
        DWORD Scope,
        DWORD HwProfile,
        DWORD KeyType)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *devInfo;
    BOOL ret = FALSE;
    HKEY RootKey;

    TRACE("%s(%p %p %d %d %d)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData, Scope, HwProfile,
            KeyType);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Scope != DICS_FLAG_GLOBAL && Scope != DICS_FLAG_CONFIGSPECIFIC)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (KeyType != DIREG_DEV && KeyType != DIREG_DRV && KeyType != DIREG_BOTH)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    devInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (devInfo->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (devInfo->Phantom)
    {
        SetLastError(ERROR_DEVINFO_NOT_REGISTERED);
        return FALSE;
    }
    if (Scope != DICS_FLAG_GLOBAL)
    {
        RootKey = OpenHardwareProfileKey(set->HKLM, HwProfile, 0);
        if (RootKey == INVALID_HANDLE_VALUE)
            return FALSE;
    }
    else
        RootKey = set->HKLM;
    switch (KeyType)
    {
        case DIREG_DEV:
            ret = SETUPDI_DeleteDevKey(RootKey, devInfo);
            break;
        case DIREG_DRV:
            ret = SETUPDI_DeleteDrvKey(RootKey, devInfo);
            break;
        case DIREG_BOTH:
            ret = SETUPDI_DeleteDrvKey(RootKey, devInfo);
            if (ret)
                ret = SETUPDI_DeleteDevKey(RootKey, devInfo);
            break;
        default:
            WARN("unknown KeyType %d\n", KeyType);
    }
    if (RootKey != set->HKLM)
        RegCloseKey(RootKey);
    return ret;
}

/***********************************************************************
 *		SetupDiRestartDevices (SETUPAPI.@)
 */
BOOL
WINAPI
SetupDiRestartDevices(
    HDEVINFO DeviceInfoSet,
    PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;

    TRACE("%s(%p %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return RestartDevice(DeviceInfoSet, DeviceInfoData, TRUE);
}

/***********************************************************************
 *		SetupDiGetCustomDevicePropertyA (SETUPAPI.@)
 */
BOOL
WINAPI
SetupDiGetCustomDevicePropertyA(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData,
    IN PCSTR CustomPropertyName,
    IN DWORD Flags,
    OUT PDWORD PropertyRegDataType OPTIONAL,
    OUT PBYTE PropertyBuffer,
    IN DWORD PropertyBufferSize,
    OUT PDWORD RequiredSize OPTIONAL)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;
    DWORD ConfigFlags = 0, PropertySize;
    CONFIGRET cr;

    TRACE("%s(%p %p %s 0x%lx %p %p %lu %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
        CustomPropertyName, Flags, PropertyRegDataType, PropertyBuffer, PropertyBufferSize, RequiredSize);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Flags & ~DICUSTOMDEVPROP_MERGE_MULTISZ)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (deviceInfo->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Flags & DICUSTOMDEVPROP_MERGE_MULTISZ)
    {
        ConfigFlags |= CM_CUSTOMDEVPROP_MERGE_MULTISZ;
    }

    PropertySize = PropertyBufferSize;
    cr = CM_Get_DevInst_Custom_Property_ExA(deviceInfo->dnDevInst,
                                            CustomPropertyName,
                                            PropertyRegDataType,
                                            PropertyBuffer,
                                            &PropertySize,
                                            ConfigFlags,
                                            set->hMachine);
    if ((cr == CR_SUCCESS) || (cr == CR_BUFFER_SMALL))
    {
        if (RequiredSize)
            *RequiredSize = PropertySize;
    }

    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    return TRUE;
}

/***********************************************************************
 *		SetupDiGetCustomDevicePropertyW (SETUPAPI.@)
 */
BOOL
WINAPI
SetupDiGetCustomDevicePropertyW(
    IN HDEVINFO DeviceInfoSet,
    IN PSP_DEVINFO_DATA DeviceInfoData,
    IN PCWSTR CustomPropertyName,
    IN DWORD Flags,
    OUT PDWORD PropertyRegDataType OPTIONAL,
    OUT PBYTE PropertyBuffer,
    IN DWORD PropertyBufferSize,
    OUT PDWORD RequiredSize OPTIONAL)
{
    struct DeviceInfoSet *set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *deviceInfo;
    DWORD ConfigFlags = 0, PropertySize;
    CONFIGRET cr;

    TRACE("%s(%p %p %s 0x%lx %p %p %lu %p)\n", __FUNCTION__, DeviceInfoSet, DeviceInfoData,
        debugstr_w(CustomPropertyName), Flags, PropertyRegDataType, PropertyBuffer, PropertyBufferSize, RequiredSize);

    if (!DeviceInfoSet || DeviceInfoSet == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(SP_DEVINFO_DATA)
            || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Flags & ~DICUSTOMDEVPROP_MERGE_MULTISZ)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    deviceInfo = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (deviceInfo->set != set)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Flags & DICUSTOMDEVPROP_MERGE_MULTISZ)
    {
        ConfigFlags |= CM_CUSTOMDEVPROP_MERGE_MULTISZ;
    }

    PropertySize = PropertyBufferSize;
    cr = CM_Get_DevInst_Custom_Property_ExW(deviceInfo->dnDevInst,
                                            CustomPropertyName,
                                            PropertyRegDataType,
                                            PropertyBuffer,
                                            &PropertySize,
                                            ConfigFlags,
                                            set->hMachine);
    if ((cr == CR_SUCCESS) || (cr == CR_BUFFER_SMALL))
    {
        if (RequiredSize)
            *RequiredSize = PropertySize;
    }

    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }

    return TRUE;
}
