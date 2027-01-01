/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS system libraries
 * PURPOSE:           Network configuration
 * FILE:              dll/win32/netcfgx/netinstall.c
 * PROGRAMER:         Eric Kohl
 */

/* INCLUDES *****************************************************************/

#include "precomp.h"
#include <strsafe.h>


typedef struct _COMPONENT_INFO
{
    PWSTR pszFullInfPath;
    PWSTR pszInfPath;
    PWSTR pszInfSection;
    PWSTR pszComponentId;
    PWSTR pszDescription;
    PWSTR pszClassGuid;
    PWSTR pszInstanceId;
    DWORD dwCharacteristics;
    DWORD dwDriverDate;
    DWORDLONG dwlDriverVersion;
} COMPONENT_INFO, *PCOMPONENT_INFO;


/* GLOBALS ******************************************************************/


/* FUNCTIONS ****************************************************************/

static
BOOL
InstallInfSections(
    _In_ HWND hWnd,
    _In_ HKEY hKey,
    _In_ LPCWSTR InfFile,
    _In_ LPCWSTR InfSection)
{
    WCHAR Buffer[MAX_PATH];
    WCHAR SourceRoot[MAX_PATH];
    HINF hInf = INVALID_HANDLE_VALUE;
    INFCONTEXT ServiceContext;
    PWSTR Separator;
    UINT BufferSize;
    DWORD Error;
    PVOID Context = NULL;
    BOOL ret = FALSE;

    TRACE("InstallInfSections()\n");

    if (InfSection == NULL)
        return FALSE;

    /* Get Windows directory */
    BufferSize = ARRAYSIZE(Buffer) - 5 - wcslen(InfFile);
    if (GetWindowsDirectoryW(Buffer, BufferSize) > BufferSize)
    {
        /* Function failed */
        SetLastError(ERROR_GEN_FAILURE);
        goto cleanup;
    }

    /* We have enough space to add some information in the buffer */
    if (Buffer[wcslen(Buffer) - 1] != '\\')
        wcscat(Buffer, L"\\");
    wcscat(Buffer, L"Inf\\");
    wcscat(Buffer, InfFile);

    /* Install specified section */
    hInf = SetupOpenInfFileW(Buffer, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        goto cleanup;

    if (!SetupGetInfDriverStoreLocationW(Buffer, NULL, NULL, SourceRoot, ARRAYSIZE(SourceRoot), NULL))
        SourceRoot[0] = UNICODE_NULL;
    Separator = wcsrchr(SourceRoot, L'\\');
    if (Separator)
        *Separator = UNICODE_NULL;

    Context = SetupInitDefaultQueueCallback(hWnd);
    if (Context == NULL)
        goto cleanup;

    ret = SetupInstallFromInfSectionW(
                hWnd, hInf,
                InfSection, SPINST_ALL,
                hKey, SourceRoot[0] ? SourceRoot : NULL, SP_COPY_NEWER,
                SetupDefaultQueueCallbackW, Context,
                NULL, NULL);
    if (ret == FALSE)
    {
        ERR("SetupInstallFromInfSectionW(%S) failed (Error %lx)\n", InfSection, GetLastError());
        goto cleanup;
    }

    if (FAILED(StringCchPrintfW(Buffer, ARRAYSIZE(Buffer), L"%s.Services", InfSection)))
    {
        SetLastError(ERROR_INVALID_DATA);
        ret = FALSE;
        goto cleanup;
    }
    if (!SetupFindFirstLineW(hInf, Buffer, NULL, &ServiceContext))
        goto cleanup;

    ret = SetupInstallServicesFromInfSectionW(hInf, Buffer, 0);
    if (ret == FALSE)
    {
        ERR("SetupInstallServicesFromInfSectionW(%S) failed (Error %lx)\n", Buffer, GetLastError());
        goto cleanup;
    }

cleanup:
    Error = GetLastError();
    if (Context)
        SetupTermDefaultQueueCallback(Context);

    if (hInf != INVALID_HANDLE_VALUE)
        SetupCloseInfFile(hInf);
    SetLastError(Error);

    TRACE("InstallInfSections() done %u\n", ret);

    return ret;
}


static
BOOL
CreateInstanceKey(
    _In_ PCOMPONENT_INFO pComponentInfo,
    _In_ REFGUID InstanceId,
    _Out_ PHKEY pInstanceKey,
    _Out_ PBOOL pCreated)
{
    WCHAR szKeyBuffer[128], szInstanceId[40];
    HKEY hInstanceKey = NULL;
    DWORD dwDisposition;
    DWORD rc;
    BOOL ret = FALSE;

    TRACE("CreateInstanceKey()\n");

    *pInstanceKey = NULL;

    *pCreated = FALSE;

    if (!StringFromGUID2(InstanceId, szInstanceId, ARRAYSIZE(szInstanceId)) ||
        FAILED(StringCchPrintfW(szKeyBuffer, ARRAYSIZE(szKeyBuffer),
                                L"SYSTEM\\CurrentControlSet\\Control\\Network\\%s\\%s",
                                pComponentInfo->pszClassGuid, szInstanceId)))
    {
        SetLastError(ERROR_INVALID_DATA);
        goto done;
    }

    TRACE("szKeyBuffer %S\n", szKeyBuffer);

    rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE,
                         szKeyBuffer,
                         0,
                         NULL,
                         REG_OPTION_NON_VOLATILE,
                         KEY_CREATE_SUB_KEY | KEY_SET_VALUE,
                         NULL,
                         &hInstanceKey,
                         &dwDisposition);
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegCreateKeyExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }
    *pCreated = dwDisposition == REG_CREATED_NEW_KEY;

    rc = RegSetValueExW(hInstanceKey,
                        L"Characteristics",
                        0,
                        REG_DWORD,
                        (LPBYTE)&pComponentInfo->dwCharacteristics,
                        sizeof(DWORD));
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegSetValueExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }

    rc = RegSetValueExW(hInstanceKey,
                        L"ComponentId",
                        0,
                        REG_SZ,
                        (LPBYTE)pComponentInfo->pszComponentId,
                        (wcslen(pComponentInfo->pszComponentId) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegSetValueExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }

    rc = RegSetValueExW(hInstanceKey,
                        L"Description",
                        0,
                        REG_SZ,
                        (LPBYTE)pComponentInfo->pszDescription,
                        (wcslen(pComponentInfo->pszDescription) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegSetValueExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }

    rc = RegSetValueExW(hInstanceKey,
                        L"InfPath",
                        0,
                        REG_SZ,
                        (LPBYTE)pComponentInfo->pszInfPath,
                        (wcslen(pComponentInfo->pszInfPath) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegSetValueExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }

    rc = RegSetValueExW(hInstanceKey,
                        L"InfSection",
                        0,
                        REG_SZ,
                        (LPBYTE)pComponentInfo->pszInfSection,
                        (wcslen(pComponentInfo->pszInfSection) + 1) * sizeof(WCHAR));
    if (rc != ERROR_SUCCESS)
    {
        ERR("RegSetValueExW() failed with error 0x%lx\n", rc);
        SetLastError(rc);
        goto done;
    }

    *pInstanceKey = hInstanceKey;
    ret = TRUE;

done:
    if (ret == FALSE && hInstanceKey != NULL)
        RegCloseKey(hInstanceKey);

    TRACE("CreateInstanceKey() done %u\n", ret);

    return ret;
}


static
PWSTR
DuplicateString(
    _In_ PCWSTR pszString)
{
    PWSTR pszCopy = HeapAlloc(GetProcessHeap(), 0, (wcslen(pszString) + 1) * sizeof(WCHAR));

    if (pszCopy)
        wcscpy(pszCopy, pszString);
    return pszCopy;
}

static
PWSTR
GetInfString(
    _In_ PINFCONTEXT pContext,
    _In_ DWORD dwField)
{
    DWORD dwLength;
    PWSTR pszString;

    if (!SetupGetStringFieldW(pContext, dwField, NULL, 0, &dwLength))
        return NULL;

    pszString = HeapAlloc(GetProcessHeap(), 0, dwLength * sizeof(WCHAR));
    if (pszString && !SetupGetStringFieldW(pContext, dwField, pszString, dwLength, NULL))
    {
        HeapFree(GetProcessHeap(), 0, pszString);
        pszString = NULL;
    }
    return pszString;
}

static
BOOL
GetModelsSection(
    _In_ PINFCONTEXT pMfgContext,
    _Out_writes_(cchSection) PWSTR pszSection,
    _In_ DWORD cchSection)
{
    /* Only 32-bit x86 takes models without a platform decoration */
    if (sizeof(PVOID) == sizeof(ULONG) && SetupGetFieldCount(pMfgContext) == 1)
        return SetupGetStringFieldW(pMfgContext, 1, pszSection, cchSection, NULL);

    return SetupDiGetActualModelsSectionW(pMfgContext, NULL, pszSection, cchSection, NULL, NULL);
}

static
VOID
FreeComponentInfo(
    _Inout_ PCOMPONENT_INFO pComponentInfo)
{
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszFullInfPath);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszInfPath);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszInfSection);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszComponentId);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszDescription);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszClassGuid);
    HeapFree(GetProcessHeap(), 0, pComponentInfo->pszInstanceId);
    ZeroMemory(pComponentInfo, sizeof(*pComponentInfo));
}

static
PWSTR
GetClassGuid(
    _In_ HINF hInf)
{
    WCHAR szClass[MAX_CLASS_NAME_LEN], szGuid[40];
    INFCONTEXT Context;
    DWORD dwCount;
    GUID Guid;

    if (SetupFindFirstLineW(hInf, L"Version", L"ClassGuid", &Context))
        return GetInfString(&Context, 1);

    if (!SetupFindFirstLineW(hInf, L"Version", L"Class", &Context) ||
        !SetupGetStringFieldW(&Context, 1, szClass, ARRAYSIZE(szClass), NULL) ||
        !SetupDiClassGuidsFromNameW(szClass, &Guid, 1, &dwCount) || dwCount == 0 ||
        !StringFromGUID2(&Guid, szGuid, ARRAYSIZE(szGuid)))
        return NULL;

    return DuplicateString(szGuid);
}

/* DriverVer = mm/dd/yyyy,w.x.y.z */
static
VOID
ReadDriverVersion(
    _In_ HINF hInf,
    _Inout_ PCOMPONENT_INFO pComponentInfo)
{
    WCHAR szValue[LINE_LEN];
    INFCONTEXT Context;
    DWORD dwParts[4] = { 0 };
    PWSTR pszPart;
    ULONG i;

    if (!SetupFindFirstLineW(hInf, L"Version", L"DriverVer", &Context))
        return;

    if (SetupGetStringFieldW(&Context, 1, szValue, ARRAYSIZE(szValue), NULL))
    {
        for (i = 0, pszPart = szValue; i < 3 && *pszPart; i++)
        {
            dwParts[i] = wcstoul(pszPart, &pszPart, 10);
            if (*pszPart)
                pszPart++;
        }
        pComponentInfo->dwDriverDate = (dwParts[2] & 0xffff) << 16 | (dwParts[0] & 0xff) << 8 | (dwParts[1] & 0xff);
    }

    if (SetupGetStringFieldW(&Context, 2, szValue, ARRAYSIZE(szValue), NULL))
    {
        for (i = 0, pszPart = szValue; i < 4; i++)
        {
            pComponentInfo->dwlDriverVersion = pComponentInfo->dwlDriverVersion << 16 | (wcstoul(pszPart, &pszPart, 10) & 0xffff);
            if (*pszPart)
                pszPart++;
        }
    }
}

static
BOOL
IsNewer(
    _In_ const COMPONENT_INFO *pInfo,
    _In_ const COMPONENT_INFO *pOther)
{
    if (pInfo->dwDriverDate != pOther->dwDriverDate)
        return pInfo->dwDriverDate > pOther->dwDriverDate;
    return pInfo->dwlDriverVersion > pOther->dwlDriverVersion;
}

static
BOOL
ReadComponentInfo(
    _In_ HINF hInf,
    _In_ PINFCONTEXT pDevContext,
    _Inout_ PCOMPONENT_INFO pComponentInfo)
{
    WCHAR szSection[LINE_LEN], szActualSection[LINE_LEN];
    INFCONTEXT Context;

    if (!SetupGetStringFieldW(pDevContext, 1, szSection, ARRAYSIZE(szSection), NULL) ||
        !SetupDiGetActualSectionToInstallW(hInf, szSection, szActualSection, ARRAYSIZE(szActualSection), NULL, NULL))
        return FALSE;

    pComponentInfo->pszInfSection = DuplicateString(szActualSection);
    pComponentInfo->pszDescription = GetInfString(pDevContext, 0);

    pComponentInfo->pszClassGuid = GetClassGuid(hInf);
    ReadDriverVersion(hInf, pComponentInfo);

    if (SetupFindFirstLineW(hInf, szActualSection, L"Characteristics", &Context))
        SetupGetIntField(&Context, 1, (PINT)&pComponentInfo->dwCharacteristics);

    /* Other components do not choose their instance */
    if ((pComponentInfo->dwCharacteristics & NCF_LW_FILTER) &&
        SetupFindFirstLineW(hInf, szActualSection, L"NetCfgInstanceId", &Context))
        pComponentInfo->pszInstanceId = GetInfString(&Context, 1);

    if (pComponentInfo->pszInfSection && pComponentInfo->pszDescription && pComponentInfo->pszClassGuid)
        return TRUE;

    FreeComponentInfo(pComponentInfo);
    return FALSE;
}

static
BOOL
CheckInfFile(
    _In_ PWSTR pszFullInfName,
    _In_ PCWSTR pszComponentId,
    _In_ PCOMPONENT_INFO pComponentInfo)
{
    WCHAR szModels[LINE_LEN], szId[MAX_PATH];
    INFCONTEXT MfgContext, DevContext;
    BOOL bManufacturer, bDevice, bFound = FALSE;
    HINF hInf;

    hInf = SetupOpenInfFileW(pszFullInfName, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        return FALSE;

    for (bManufacturer = SetupFindFirstLineW(hInf, L"Manufacturer", NULL, &MfgContext);
         bManufacturer && !bFound;
         bManufacturer = SetupFindNextLine(&MfgContext, &MfgContext))
    {
        if (!GetModelsSection(&MfgContext, szModels, ARRAYSIZE(szModels)))
            continue;

        TRACE("Models: %S\n", szModels);
        for (bDevice = SetupFindFirstLineW(hInf, szModels, NULL, &DevContext);
             bDevice;
             bDevice = SetupFindNextLine(&DevContext, &DevContext))
        {
            if (SetupGetStringFieldW(&DevContext, 2, szId, ARRAYSIZE(szId), NULL) &&
                _wcsicmp(szId, pszComponentId) == 0)
            {
                bFound = ReadComponentInfo(hInf, &DevContext, pComponentInfo);
                break;
            }
        }
    }

    SetupCloseInfFile(hInf);
    return bFound;
}


static
BOOL
ScanForInfFile(
    _In_ PCWSTR pszComponentId,
    _In_ PCOMPONENT_INFO pComponentInfo)
{
    WCHAR szInfPath[MAX_PATH];
    WCHAR szFullInfName[MAX_PATH];
    WCHAR szPathBuffer[MAX_PATH];
    WIN32_FIND_DATAW fdw;
    COMPONENT_INFO Candidate;
    HANDLE hFindFile = INVALID_HANDLE_VALUE;
    BOOL bFound = FALSE;

    GetWindowsDirectoryW(szInfPath, MAX_PATH);
    wcscat(szInfPath, L"\\inf");

    wcscpy(szPathBuffer, szInfPath);
    wcscat(szPathBuffer, L"\\*.inf");

    hFindFile = FindFirstFileW(szPathBuffer, &fdw);
    if (hFindFile == INVALID_HANDLE_VALUE)
        return FALSE;

    /* The newest driver version wins, and the first INF of those with the same version */
    do
    {
        TRACE("FileName: %S\n", fdw.cFileName);

        wcscpy(szFullInfName, szInfPath);
        wcscat(szFullInfName, L"\\");
        wcscat(szFullInfName, fdw.cFileName);

        TRACE("Full Inf Name: %S\n", szFullInfName);
        ZeroMemory(&Candidate, sizeof(Candidate));
        if (!CheckInfFile(szFullInfName, pszComponentId, &Candidate))
            continue;

        if (bFound && !IsNewer(&Candidate, pComponentInfo))
        {
            FreeComponentInfo(&Candidate);
            continue;
        }

        Candidate.pszFullInfPath = DuplicateString(szFullInfName);
        Candidate.pszInfPath = DuplicateString(fdw.cFileName);
        Candidate.pszComponentId = DuplicateString(pszComponentId);
        if (!Candidate.pszFullInfPath || !Candidate.pszInfPath || !Candidate.pszComponentId)
        {
            FreeComponentInfo(&Candidate);
            continue;
        }

        FreeComponentInfo(pComponentInfo);
        *pComponentInfo = Candidate;
        bFound = TRUE;
    } while (FindNextFileW(hFindFile, &fdw));

    FindClose(hFindFile);

    return bFound;
}

static
VOID
StartNetworkServices(
    _In_ PCOMPONENT_INFO pComponentInfo)
{
    WCHAR szServiceName[64];
    HINF hInf = INVALID_HANDLE_VALUE;
    INFCONTEXT Context;
    PWSTR pServiceSection = NULL;

    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;

    hManager = OpenSCManagerW(NULL,
                              NULL,
                              SC_MANAGER_ALL_ACCESS);
    if (hManager == NULL)
    {
        ERR("\n");
        goto done;
    }

    hInf = SetupOpenInfFileW(pComponentInfo->pszFullInfPath,
                             NULL,
                             INF_STYLE_WIN4,
                             NULL);
    if (hInf == INVALID_HANDLE_VALUE)
    {
        ERR("\n");
        goto done;
    }

    pServiceSection = HeapAlloc(GetProcessHeap(), 0,
                                (wcslen(pComponentInfo->pszInfSection) + wcslen(L".Services") + 1) * sizeof(WCHAR));
    if (pServiceSection == NULL)
    {
        ERR("\n");
        goto done;
    }

    wcscpy(pServiceSection, pComponentInfo->pszInfSection);
    wcscat(pServiceSection, L".Services");

    TRACE("ServiceSection: %S\n", pServiceSection);

    if (!SetupFindFirstLineW(hInf,
                             pServiceSection,
                             L"AddService",
                             &Context))
    {
        goto done;
    }

    for (;;)
    {
        hService = NULL;
        if (SetupGetStringFieldW(&Context, 1, szServiceName, ARRAYSIZE(szServiceName), NULL) && szServiceName[0])
            hService = OpenServiceW(hManager, szServiceName, SERVICE_START);
        if (hService)
        {
            if (!StartService(hService, 0, NULL) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
            {
                ERR("StartService() %S failed %lu\n", szServiceName, GetLastError());
            }

            CloseServiceHandle(hService);
        }

        if (!SetupFindNextMatchLineW(&Context, L"AddService", &Context))
            break;
    }

done:
    if (pServiceSection)
        HeapFree(GetProcessHeap(), 0, pServiceSection);

    if (hInf != INVALID_HANDLE_VALUE)
        SetupCloseInfFile(hInf);

    if (hManager != NULL)
        CloseServiceHandle(hManager);
}


static
HRESULT
HresultFromSetupError(
    _In_ DWORD dwError)
{
    static const DWORD dwSetupMask = APPLICATION_ERROR_MASK | ERROR_SEVERITY_ERROR;

    if ((dwError & dwSetupMask) == dwSetupMask)
        return MAKE_HRESULT(SEVERITY_ERROR, FACILITY_SETUPAPI, dwError & 0xffff);
    return dwError == ERROR_SUCCESS ? E_FAIL : HRESULT_FROM_WIN32(dwError);
}

static
BOOL
OpenClassKey(
    _In_ REFGUID ClassGuid,
    _Out_ PHKEY phKey)
{
    WCHAR szPath[128], szClass[40];

    return StringFromGUID2(ClassGuid, szClass, ARRAYSIZE(szClass)) &&
           SUCCEEDED(StringCchPrintfW(szPath, ARRAYSIZE(szPath),
                                      L"SYSTEM\\CurrentControlSet\\Control\\Network\\%s", szClass)) &&
           RegOpenKeyExW(HKEY_LOCAL_MACHINE, szPath, 0, KEY_ALL_ACCESS, phKey) == ERROR_SUCCESS;
}

static
VOID
DeleteInstanceKey(
    _In_ REFGUID ClassGuid,
    _In_ REFGUID InstanceId)
{
    WCHAR szInstance[40];
    HKEY hKey;

    if (!OpenClassKey(ClassGuid, &hKey))
        return;
    if (StringFromGUID2(InstanceId, szInstance, ARRAYSIZE(szInstance)))
        RegDeleteTreeW(hKey, szInstance);
    RegCloseKey(hKey);
}

HRESULT
InstallNetworkComponent(
    _In_ PCWSTR pszComponentId,
    _Out_ GUID *pClassGuid,
    _Out_ GUID *pInstanceId)
{
    COMPONENT_INFO ComponentInfo;
    HKEY hInstanceKey = NULL;
    BOOL bCreated;
    HRESULT hr;

    TRACE("InstallNetworkComponent(%S)\n", pszComponentId);

    ZeroMemory(&ComponentInfo, sizeof(COMPONENT_INFO));

    if (!ScanForInfFile(pszComponentId, &ComponentInfo))
    {
        FreeComponentInfo(&ComponentInfo);
        return SPAPI_E_NO_DRIVER_SELECTED;
    }

    TRACE("Characteristics: 0x%lx\n", ComponentInfo.dwCharacteristics);
    TRACE("Description: %S\n", ComponentInfo.pszDescription);
    TRACE("InfPath: %S\n", ComponentInfo.pszInfPath);
    TRACE("InfSection: %S\n", ComponentInfo.pszInfSection);
    TRACE("ClassGuid: %S\n", ComponentInfo.pszClassGuid);

    hr = CLSIDFromString(ComponentInfo.pszClassGuid, pClassGuid);
    if (SUCCEEDED(hr))
        hr = ComponentInfo.pszInstanceId ? CLSIDFromString(ComponentInfo.pszInstanceId, pInstanceId) :
                                           CoCreateGuid(pInstanceId);
    if (FAILED(hr))
        goto done;

    if (!CreateInstanceKey(&ComponentInfo, pInstanceId, &hInstanceKey, &bCreated))
    {
        hr = HresultFromSetupError(GetLastError());
        ERR("CreateInstanceKey() failed (Error %lx)\n", hr);
        if (bCreated)
            DeleteInstanceKey(pClassGuid, pInstanceId);
        goto done;
    }

    if (!InstallInfSections(NULL,
                            hInstanceKey,
                            ComponentInfo.pszInfPath,
                            ComponentInfo.pszInfSection))
    {
        hr = HresultFromSetupError(GetLastError());
        ERR("InstallInfSections() failed (Error %lx)\n", hr);
        if (bCreated)
            DeleteInstanceKey(pClassGuid, pInstanceId);
        goto done;
    }

    StartNetworkServices(&ComponentInfo);
    hr = S_OK;

done:
    if (hInstanceKey != NULL)
        RegCloseKey(hInstanceKey);
    FreeComponentInfo(&ComponentInfo);
    return hr;
}

HRESULT
RemoveNetworkComponent(
    _In_ REFGUID ClassGuid,
    _In_ REFGUID InstanceId)
{
    WCHAR szInstance[40], szInf[MAX_PATH], szSection[LINE_LEN], szRemove[LINE_LEN + 16];
    HKEY hClassKey, hKey = NULL;
    INFCONTEXT Context;
    DWORD dwSize;
    LSTATUS Status;
    HINF hInf;

    if (!StringFromGUID2(InstanceId, szInstance, ARRAYSIZE(szInstance)) || !OpenClassKey(ClassGuid, &hClassKey))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

    Status = RegOpenKeyExW(hClassKey, szInstance, 0, KEY_ALL_ACCESS, &hKey);
    if (Status != ERROR_SUCCESS)
        goto done;

    dwSize = sizeof(szInf);
    Status = RegGetValueW(hKey, NULL, L"InfPath", RRF_RT_REG_SZ, NULL, szInf, &dwSize);
    if (Status == ERROR_SUCCESS)
    {
        dwSize = sizeof(szSection);
        Status = RegGetValueW(hKey, NULL, L"InfSection", RRF_RT_REG_SZ, NULL, szSection, &dwSize);
    }
    if (Status == ERROR_SUCCESS)
    {
        hInf = SetupOpenInfFileW(szInf, NULL, INF_STYLE_WIN4, NULL);
        if (hInf == INVALID_HANDLE_VALUE)
        {
            Status = GetLastError();
        }
        else
        {
            if (SUCCEEDED(StringCchPrintfW(szRemove, ARRAYSIZE(szRemove), L"%s.Remove", szSection)) &&
                SetupFindFirstLineW(hInf, szRemove, NULL, &Context) &&
                !SetupInstallFromInfSectionW(NULL, hInf, szRemove, SPINST_REGISTRY, hKey, NULL, 0, NULL, NULL, NULL, NULL))
                Status = GetLastError();
            if (Status == ERROR_SUCCESS &&
                SUCCEEDED(StringCchPrintfW(szRemove, ARRAYSIZE(szRemove), L"%s.Remove.Services", szSection)) &&
                SetupFindFirstLineW(hInf, szRemove, NULL, &Context) &&
                !SetupInstallServicesFromInfSectionW(hInf, szRemove, 0))
                Status = GetLastError();
            SetupCloseInfFile(hInf);
        }
    }

    RegCloseKey(hKey);
    if (Status == ERROR_SUCCESS)
        Status = RegDeleteTreeW(hClassKey, szInstance);

done:
    RegCloseKey(hClassKey);
    return Status == ERROR_SUCCESS ? S_OK : HresultFromSetupError(Status);
}

/* EOF */
