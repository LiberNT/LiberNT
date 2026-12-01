/*
 * PROJECT:     LiberNT Advanced API
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Group Policy software installation queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <advapi32.h>
#include <appmgmt.h>

static BOOL
AppMgmtServiceInstalled(void)
{
    SC_HANDLE Manager, Service;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!Manager)
        return FALSE;
    Service = OpenServiceW(Manager, L"AppMgmt", SERVICE_QUERY_STATUS);
    if (Service)
        CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    return Service != NULL;
}

DWORD
WINAPI
GetManagedApplications(GUID *pCategory,
                       DWORD dwQueryFlags,
                       DWORD dwInfoLevel,
                       LPDWORD pdwApps,
                       PMANAGEDAPPLICATION *prgManagedApps)
{
    if (!AppMgmtServiceInstalled())
        return ERROR_SERVICE_DOES_NOT_EXIST;
    if (!pdwApps || !prgManagedApps || dwInfoLevel != MANAGED_APPS_INFOLEVEL_DEFAULT)
        return ERROR_INVALID_PARAMETER;
    if (dwQueryFlags != MANAGED_APPS_USERAPPLICATIONS && dwQueryFlags != MANAGED_APPS_FROMCATEGORY)
        return ERROR_INVALID_PARAMETER;
    if (dwQueryFlags == MANAGED_APPS_FROMCATEGORY && !pCategory)
        return ERROR_INVALID_PARAMETER;

    /* TODO: enumerate the applications Group Policy software installation publishes */
    *pdwApps = 0;
    *prgManagedApps = NULL;
    return ERROR_SUCCESS;
}

DWORD
WINAPI
GetLocalManagedApplications(BOOL bUserApps,
                            LPDWORD pdwApps,
                            PLOCALMANAGEDAPPLICATION *prgLocalApps)
{
    UNREFERENCED_PARAMETER(bUserApps);

    if (!pdwApps || !prgLocalApps)
        return ERROR_INVALID_PARAMETER;

    *pdwApps = 0;
    *prgLocalApps = NULL;
    /* TODO: no store of policy-installed applications exists; Windows PE without one answers ERROR_FILE_NOT_FOUND */
    return ERROR_FILE_NOT_FOUND;
}

DWORD
WINAPI
GetManagedApplicationCategories(DWORD dwReserved,
                                APPCATEGORYINFOLIST *pAppCategory)
{
    if (dwReserved || !pAppCategory)
        return ERROR_INVALID_PARAMETER;
    if (!AppMgmtServiceInstalled())
        return ERROR_SERVICE_DOES_NOT_EXIST;

    pAppCategory->cCategory = 0;
    pAppCategory->pCategoryInfo = NULL;
    return ERROR_SUCCESS;
}

void
WINAPI
GetLocalManagedApplicationData(LPWSTR ProductCode,
                               LPWSTR *DisplayName,
                               LPWSTR *SupportUrl)
{
    UNREFERENCED_PARAMETER(ProductCode);

    if (DisplayName)
        *DisplayName = NULL;
    if (SupportUrl)
        *SupportUrl = NULL;
}

DWORD
WINAPI
InstallApplication(PINSTALLDATA pInstallInfo)
{
    if (!AppMgmtServiceInstalled())
        return ERROR_SERVICE_DOES_NOT_EXIST;
    if (!pInstallInfo)
        return ERROR_INVALID_PARAMETER;

    switch (pInstallInfo->Type)
    {
        case APPNAME:
            if (!pInstallInfo->Spec.AppName.Name)
                return ERROR_INVALID_PARAMETER;
            break;
        case FILEEXT:
            if (!pInstallInfo->Spec.FileExt)
                return ERROR_INVALID_PARAMETER;
            break;
        case PROGID:
            if (!pInstallInfo->Spec.ProgId)
                return ERROR_INVALID_PARAMETER;
            break;
        case COMCLASS:
            break;
        default:
            return ERROR_INVALID_PARAMETER;
    }

    /* TODO: install the applications Group Policy software installation deploys */
    return ERROR_FILE_NOT_FOUND;
}

DWORD
WINAPI
UninstallApplication(LPWSTR ProductCode,
                     DWORD dwStatus)
{
    UNREFERENCED_PARAMETER(dwStatus);

    if (!AppMgmtServiceInstalled())
        return ERROR_SERVICE_DOES_NOT_EXIST;
    if (!ProductCode)
        return ERROR_INVALID_PARAMETER;

    /* TODO: report uninstalls of Group Policy deployed applications */
    return ERROR_SUCCESS;
}
