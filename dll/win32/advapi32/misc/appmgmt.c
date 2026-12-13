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
    if (pdwApps)
        *pdwApps = 0;
    if (prgManagedApps)
        *prgManagedApps = NULL;
    if (!pdwApps || !prgManagedApps)
        return ERROR_INVALID_PARAMETER;
    if (!AppMgmtServiceInstalled())
        return ERROR_SERVICE_DOES_NOT_EXIST;
    if (dwInfoLevel != MANAGED_APPS_INFOLEVEL_DEFAULT)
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

static LONG
AppMgmtQueryString(HKEY Key, PCWSTR Name, PWSTR *Value)
{
    DWORD Size = 0;
    LONG Error;

    *Value = NULL;
    Error = RegQueryValueExW(Key, Name, NULL, NULL, NULL, &Size);
    if (Error != ERROR_SUCCESS)
        return Error;
    *Value = LocalAlloc(LMEM_FIXED, (Size / sizeof(WCHAR)) * sizeof(WCHAR));
    if (*Value == NULL)
        return ERROR_OUTOFMEMORY;
    Error = RegQueryValueExW(Key, Name, NULL, NULL, (PBYTE)*Value, &Size);
    if (Error != ERROR_SUCCESS)
    {
        LocalFree(*Value);
        *Value = NULL;
    }
    return Error;
}

DWORD
WINAPI
GetLocalManagedApplications(BOOL bUserApps,
                            LPDWORD pdwApps,
                            PLOCALMANAGEDAPPLICATION *prgLocalApps)
{
    HKEY Root = HKEY_LOCAL_MACHINE, AppMgmtKey, AppKey;
    PLOCALMANAGEDAPPLICATION Apps;
    WCHAR Name[44];
    DWORD Count = 0, Index, Size;
    LONG Error;

    if (!pdwApps || !prgLocalApps)
        return ERROR_INVALID_PARAMETER;

    *pdwApps = 0;
    *prgLocalApps = NULL;

    if (bUserApps)
    {
        Error = RegOpenCurrentUser(KEY_READ, &Root);
        if (Error != ERROR_SUCCESS)
            return Error;
    }

    Error = RegOpenKeyExW(Root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Group Policy\\Appmgmt", 0, KEY_READ, &AppMgmtKey);
    if (Error != ERROR_SUCCESS)
    {
        if (bUserApps)
            RegCloseKey(Root);
        return Error;
    }

    if (RegQueryInfoKeyW(AppMgmtKey, NULL, NULL, NULL, &Count, NULL, NULL, NULL, NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
        (Apps = LocalAlloc(LPTR, Count * sizeof(*Apps))) != NULL)
    {
        for (Index = 0; Index < Count; Index++)
        {
            Error = RegEnumKeyW(AppMgmtKey, Index, Name, ARRAYSIZE(Name));
            if (Error == ERROR_SUCCESS)
                Error = RegOpenKeyExW(AppMgmtKey, Name, 0, KEY_READ, &AppKey);
            if (Error != ERROR_SUCCESS)
                break;
            Size = sizeof(Apps[Index].dwState);
            Error = RegQueryValueExW(AppKey, L"AppState", NULL, NULL, (PBYTE)&Apps[Index].dwState, &Size);
            if (Error == ERROR_SUCCESS)
                Error = AppMgmtQueryString(AppKey, L"Deployment Name", &Apps[Index].pszDeploymentName);
            if (Error == ERROR_SUCCESS)
                Error = AppMgmtQueryString(AppKey, L"GPO Name", &Apps[Index].pszPolicyName);
            if (Error == ERROR_SUCCESS)
                Error = AppMgmtQueryString(AppKey, L"Product ID", &Apps[Index].pszProductId);
            RegCloseKey(AppKey);
            if (Error != ERROR_SUCCESS)
                break;
        }

        if (Index == Count)
        {
            *prgLocalApps = Apps;
            *pdwApps = Count;
        }
        else
        {
            for (Index = 0; Index < Count; Index++)
            {
                LocalFree(Apps[Index].pszDeploymentName);
                LocalFree(Apps[Index].pszPolicyName);
                LocalFree(Apps[Index].pszProductId);
            }
            LocalFree(Apps);
        }
    }

    RegCloseKey(AppMgmtKey);
    if (bUserApps)
        RegCloseKey(Root);
    return ERROR_SUCCESS;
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
    HKEY Root, AppMgmtKey, AppKey;
    WCHAR Name[44], ProductId[40];
    DWORD Index, Size, Marker;
    ULONG Pass;

    if (DisplayName)
        *DisplayName = NULL;
    if (SupportUrl)
        *SupportUrl = NULL;
    if (!ProductCode || !DisplayName || !SupportUrl)
        return;

    for (Pass = 0; Pass < 2; Pass++)
    {
        if (Pass == 0)
        {
            if (RegOpenCurrentUser(KEY_READ, &Root) != ERROR_SUCCESS)
                return;
        }
        else
        {
            Root = HKEY_LOCAL_MACHINE;
        }

        AppMgmtKey = NULL;
        if (RegOpenKeyExW(Root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Group Policy\\Appmgmt", 0, KEY_READ, &AppMgmtKey) != ERROR_SUCCESS)
            AppMgmtKey = NULL;
        if (Pass == 0)
            RegCloseKey(Root);
        if (AppMgmtKey == NULL)
            continue;

        Size = sizeof(Marker);
        if (RegQueryValueExW(AppMgmtKey, ProductCode, NULL, NULL, (PBYTE)&Marker, &Size) == ERROR_SUCCESS)
        {
            for (Index = 0; ; Index++)
            {
                if (RegEnumKeyW(AppMgmtKey, Index, Name, ARRAYSIZE(Name)) != ERROR_SUCCESS ||
                    RegOpenKeyExW(AppMgmtKey, Name, 0, KEY_READ, &AppKey) != ERROR_SUCCESS)
                    break;
                Size = sizeof(ProductId);
                ProductId[0] = UNICODE_NULL;
                RegQueryValueExW(AppKey, L"Product ID", NULL, NULL, (PBYTE)ProductId, &Size);
                if (lstrcmpiW(ProductCode, ProductId) == 0)
                {
                    AppMgmtQueryString(AppKey, L"Deployment Name", DisplayName);
                    AppMgmtQueryString(AppKey, L"SupportUrl", SupportUrl);
                    RegCloseKey(AppKey);
                    break;
                }
                RegCloseKey(AppKey);
            }
        }
        RegCloseKey(AppMgmtKey);
        if (*DisplayName || *SupportUrl)
            return;
    }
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
