/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            lib/advapi32/service/scm.c
 * PURPOSE:         Service control manager functions
 * PROGRAMMER:      Emanuele Aliberti
 *                  Eric Kohl
 *                  Pierre Schweitzer
 */

/* INCLUDES ******************************************************************/

#include <advapi32.h>
WINE_DEFAULT_DEBUG_CHANNEL(advapi);

NTSTATUS
WINAPI
SystemFunction004(
    const struct ustring *in,
    const struct ustring *key,
    struct ustring *out);

NTSTATUS
WINAPI
SystemFunction028(
    IN PVOID ContextHandle,
    OUT LPBYTE SessionKey);

/* FUNCTIONS *****************************************************************/

handle_t __RPC_USER
SVCCTL_HANDLEA_bind(SVCCTL_HANDLEA szMachineName)
{
    handle_t hBinding = NULL;
    RPC_CSTR pszStringBinding;
    RPC_STATUS status;

    TRACE("SVCCTL_HANDLEA_bind(%s)\n",
          debugstr_a(szMachineName));

    status = RpcStringBindingComposeA(NULL,
                                      (RPC_CSTR)"ncacn_np",
                                      (RPC_CSTR)szMachineName,
                                      (RPC_CSTR)"\\pipe\\ntsvcs",
                                      NULL,
                                      &pszStringBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcStringBindingCompose returned 0x%x\n", status);
        return NULL;
    }

    /* Set the binding handle that will be used to bind to the server. */
    status = RpcBindingFromStringBindingA(pszStringBinding,
                                          &hBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcBindingFromStringBinding returned 0x%x\n", status);
    }

    status = RpcStringFreeA(&pszStringBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcStringFree returned 0x%x\n", status);
    }

    return hBinding;
}


void __RPC_USER
SVCCTL_HANDLEA_unbind(SVCCTL_HANDLEA szMachineName,
                      handle_t hBinding)
{
    RPC_STATUS status;

    TRACE("SVCCTL_HANDLEA_unbind(%s %p)\n",
          debugstr_a(szMachineName), hBinding);

    status = RpcBindingFree(&hBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcBindingFree returned 0x%x\n", status);
    }
}


handle_t __RPC_USER
SVCCTL_HANDLEW_bind(SVCCTL_HANDLEW szMachineName)
{
    handle_t hBinding = NULL;
    RPC_WSTR pszStringBinding;
    RPC_STATUS status;

    TRACE("SVCCTL_HANDLEW_bind(%s)\n",
          debugstr_w(szMachineName));

    status = RpcStringBindingComposeW(NULL,
                                      L"ncacn_np",
                                      szMachineName,
                                      L"\\pipe\\ntsvcs",
                                      NULL,
                                      &pszStringBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcStringBindingCompose returned 0x%x\n", status);
        return NULL;
    }

    /* Set the binding handle that will be used to bind to the server. */
    status = RpcBindingFromStringBindingW(pszStringBinding,
                                          &hBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcBindingFromStringBinding returned 0x%x\n", status);
    }

    status = RpcStringFreeW(&pszStringBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcStringFree returned 0x%x\n", status);
    }

    return hBinding;
}


void __RPC_USER
SVCCTL_HANDLEW_unbind(SVCCTL_HANDLEW szMachineName,
                      handle_t hBinding)
{
    RPC_STATUS status;

    TRACE("SVCCTL_HANDLEW_unbind(%s %p)\n",
          debugstr_w(szMachineName), hBinding);

    status = RpcBindingFree(&hBinding);
    if (status != RPC_S_OK)
    {
        ERR("RpcBindingFree returned 0x%x\n", status);
    }
}


DWORD
ScmRpcStatusToWinError(RPC_STATUS Status)
{
    TRACE("ScmRpcStatusToWinError(%lx)\n",
          Status);

    switch (Status)
    {
        case STATUS_ACCESS_VIOLATION:
        case RPC_S_INVALID_BINDING:
        case RPC_X_SS_IN_NULL_CONTEXT:
            return ERROR_INVALID_HANDLE;

        case RPC_X_ENUM_VALUE_OUT_OF_RANGE:
        case RPC_X_BYTE_COUNT_TOO_SMALL:
            return ERROR_INVALID_PARAMETER;

        case RPC_X_NULL_REF_POINTER:
            return ERROR_INVALID_ADDRESS;

        default:
            return (DWORD)Status;
    }
}


static
DWORD
ScmEncryptPassword(
    _In_ PVOID ContextHandle,
    _In_ PCWSTR pClearTextPassword,
    _Out_ PBYTE *pEncryptedPassword,
    _Out_ PDWORD pEncryptedPasswordSize)
{
    struct ustring inData, keyData, outData;
    BYTE SessionKey[16];
    PBYTE pBuffer;
    NTSTATUS Status;

    /* Get the session key */
    Status = SystemFunction028(ContextHandle,
                               SessionKey);
    if (!NT_SUCCESS(Status))
    {
        ERR("SystemFunction028 failed (Status 0x%08lx)\n", Status);
        return RtlNtStatusToDosError(Status);
    }

    inData.Length = (wcslen(pClearTextPassword) + 1) * sizeof(WCHAR);
    inData.MaximumLength = inData.Length;
    inData.Buffer = (unsigned char *)pClearTextPassword;

    keyData.Length = sizeof(SessionKey);
    keyData.MaximumLength = keyData.Length;
    keyData.Buffer = SessionKey;

    outData.Length = 0;
    outData.MaximumLength = 0;
    outData.Buffer = NULL;

    /* Get the required buffer size */
    Status = SystemFunction004(&inData,
                               &keyData,
                               &outData);
    if (Status != STATUS_BUFFER_TOO_SMALL)
    {
        ERR("SystemFunction004 failed (Status 0x%08lx)\n", Status);
        return RtlNtStatusToDosError(Status);
    }

    /* Allocate a buffer for the encrypted password */
    pBuffer = HeapAlloc(GetProcessHeap(), 0, outData.Length);
    if (pBuffer == NULL)
        return ERROR_OUTOFMEMORY;

    outData.MaximumLength = outData.Length;
    outData.Buffer = pBuffer;

    /* Encrypt the password */
    Status = SystemFunction004(&inData,
                               &keyData,
                               &outData);
    if (!NT_SUCCESS(Status))
    {
        ERR("SystemFunction004 failed (Status 0x%08lx)\n", Status);
        HeapFree(GetProcessHeap(), 0, pBuffer);
        return RtlNtStatusToDosError(Status);
    }

    *pEncryptedPassword = outData.Buffer;
    *pEncryptedPasswordSize = outData.Length;

    return ERROR_SUCCESS;
}


/**********************************************************************
 *  ChangeServiceConfig2A
 *
 * @implemented
 */
BOOL WINAPI
ChangeServiceConfig2A(SC_HANDLE hService,
                      DWORD dwInfoLevel,
                      LPVOID lpInfo)
{
    SC_RPC_CONFIG_INFOA Info;
    DWORD dwError = 0;

    TRACE("ChangeServiceConfig2A(%p %lu %p)\n",
          hService, dwInfoLevel, lpInfo);

    if (lpInfo == NULL) return TRUE;

    /* Fill relevant field of the Info structure */
    Info.dwInfoLevel = dwInfoLevel;
    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            Info.psd = lpInfo;
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            Info.psfa = lpInfo;
            break;

        case SERVICE_CONFIG_DELAYED_AUTO_START_INFO:
            Info.psda = lpInfo;
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS_FLAG:
            Info.psfaf = lpInfo;
            break;

        case SERVICE_CONFIG_TRIGGER_INFO:
            Info.psti = lpInfo;
            break;

        default:
            WARN("Unknown info level 0x%lx\n", dwInfoLevel);
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    RpcTryExcept
    {
        dwError = RChangeServiceConfig2A((SC_RPC_HANDLE)hService,
                                         Info);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RChangeServiceConfig2A() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  ChangeServiceConfig2W
 *
 * @implemented
 */
BOOL WINAPI
ChangeServiceConfig2W(SC_HANDLE hService,
                      DWORD dwInfoLevel,
                      LPVOID lpInfo)
{
    SC_RPC_CONFIG_INFOW Info;
    DWORD dwError = 0;

    TRACE("ChangeServiceConfig2W(%p %lu %p)\n",
          hService, dwInfoLevel, lpInfo);

    if (lpInfo == NULL) return TRUE;

    /* Fill relevant field of the Info structure */
    Info.dwInfoLevel = dwInfoLevel;
    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            Info.psd = lpInfo;
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            Info.psfa = lpInfo;
            break;

        case SERVICE_CONFIG_DELAYED_AUTO_START_INFO:
            Info.psda = lpInfo;
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS_FLAG:
            Info.psfaf = lpInfo;
            break;

        case SERVICE_CONFIG_TRIGGER_INFO:
            Info.psti = lpInfo;
            break;

        default:
            WARN("Unknown info level 0x%lx\n", dwInfoLevel);
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
    }

    RpcTryExcept
    {
        dwError = RChangeServiceConfig2W((SC_RPC_HANDLE)hService,
                                         Info);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RChangeServiceConfig2W() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  ChangeServiceConfigA
 *
 * @implemented
 */
BOOL WINAPI
ChangeServiceConfigA(SC_HANDLE hService,
                     DWORD dwServiceType,
                     DWORD dwStartType,
                     DWORD dwErrorControl,
                     LPCSTR lpBinaryPathName,
                     LPCSTR lpLoadOrderGroup,
                     LPDWORD lpdwTagId,
                     LPCSTR lpDependencies,
                     LPCSTR lpServiceStartName,
                     LPCSTR lpPassword,
                     LPCSTR lpDisplayName)
{
    DWORD dwError;
    DWORD dwDependenciesLength = 0;
    SIZE_T cchLength;
    LPCSTR lpStr;
    DWORD dwPasswordSize = 0;
    LPWSTR lpPasswordW = NULL;
    LPBYTE lpEncryptedPassword = NULL;

    TRACE("ChangeServiceConfigA(%p %lu %lu %lu %s %s %p %s %s %s %s)\n",
          hService, dwServiceType, dwStartType, dwErrorControl, debugstr_a(lpBinaryPathName),
          debugstr_a(lpLoadOrderGroup), lpdwTagId, debugstr_a(lpDependencies),
          debugstr_a(lpServiceStartName), debugstr_a(lpPassword), debugstr_a(lpDisplayName));

    /* Calculate the Dependencies length*/
    if (lpDependencies != NULL)
    {
        lpStr = lpDependencies;
        while (*lpStr)
        {
            cchLength = strlen(lpStr) + 1;
            dwDependenciesLength += (DWORD)cchLength;
            lpStr = lpStr + cchLength;
        }
        dwDependenciesLength++;
    }

    if (lpPassword != NULL)
    {
        /* Convert the password to unicode */
        lpPasswordW = HeapAlloc(GetProcessHeap(),
                                HEAP_ZERO_MEMORY,
                                (strlen(lpPassword) + 1) * sizeof(WCHAR));
        if (lpPasswordW == NULL)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }

        MultiByteToWideChar(CP_ACP,
                            0,
                            lpPassword,
                            -1,
                            lpPasswordW,
                            (int)(strlen(lpPassword) + 1));

        /* Encrypt the unicode password */
        dwError = ScmEncryptPassword(hService,
                                     lpPasswordW,
                                     &lpEncryptedPassword,
                                     &dwPasswordSize);
        if (dwError != ERROR_SUCCESS)
            goto done;
    }

    RpcTryExcept
    {
        dwError = RChangeServiceConfigA((SC_RPC_HANDLE)hService,
                                        dwServiceType,
                                        dwStartType,
                                        dwErrorControl,
                                        (LPSTR)lpBinaryPathName,
                                        (LPSTR)lpLoadOrderGroup,
                                        lpdwTagId,
                                        (LPBYTE)lpDependencies,
                                        dwDependenciesLength,
                                        (LPSTR)lpServiceStartName,
                                        lpEncryptedPassword,
                                        dwPasswordSize,
                                        (LPSTR)lpDisplayName);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

done:
    if (lpPasswordW != NULL)
    {
        /* Wipe and release the password buffers */
        SecureZeroMemory(lpPasswordW, (wcslen(lpPasswordW) + 1) * sizeof(WCHAR));
        HeapFree(GetProcessHeap(), 0, lpPasswordW);

        if (lpEncryptedPassword != NULL)
        {
            SecureZeroMemory(lpEncryptedPassword, dwPasswordSize);
            HeapFree(GetProcessHeap(), 0, lpEncryptedPassword);
        }
    }

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RChangeServiceConfigA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  ChangeServiceConfigW
 *
 * @implemented
 */
BOOL WINAPI
ChangeServiceConfigW(SC_HANDLE hService,
                     DWORD dwServiceType,
                     DWORD dwStartType,
                     DWORD dwErrorControl,
                     LPCWSTR lpBinaryPathName,
                     LPCWSTR lpLoadOrderGroup,
                     LPDWORD lpdwTagId,
                     LPCWSTR lpDependencies,
                     LPCWSTR lpServiceStartName,
                     LPCWSTR lpPassword,
                     LPCWSTR lpDisplayName)
{
    DWORD dwError;
    DWORD dwDependenciesLength = 0;
    SIZE_T cchLength;
    LPCWSTR lpStr;
    DWORD dwPasswordSize = 0;
    LPBYTE lpEncryptedPassword = NULL;

    TRACE("ChangeServiceConfigW(%p %lu %lu %lu %s %s %p %s %s %s %s)\n",
          hService, dwServiceType, dwStartType, dwErrorControl, debugstr_w(lpBinaryPathName),
          debugstr_w(lpLoadOrderGroup), lpdwTagId, debugstr_w(lpDependencies),
          debugstr_w(lpServiceStartName), debugstr_w(lpPassword), debugstr_w(lpDisplayName));

    /* Calculate the Dependencies length*/
    if (lpDependencies != NULL)
    {
        lpStr = lpDependencies;
        while (*lpStr)
        {
            cchLength = wcslen(lpStr) + 1;
            dwDependenciesLength += (DWORD)cchLength;
            lpStr = lpStr + cchLength;
        }
        dwDependenciesLength++;
        dwDependenciesLength *= sizeof(WCHAR);
    }

    if (lpPassword != NULL)
    {
        dwError = ScmEncryptPassword(hService,
                                     lpPassword,
                                     &lpEncryptedPassword,
                                     &dwPasswordSize);
        if (dwError != ERROR_SUCCESS)
        {
            ERR("ScmEncryptPassword failed (Error %lu)\n", dwError);
            goto done;
        }
    }

    RpcTryExcept
    {
        dwError = RChangeServiceConfigW((SC_RPC_HANDLE)hService,
                                        dwServiceType,
                                        dwStartType,
                                        dwErrorControl,
                                        (LPWSTR)lpBinaryPathName,
                                        (LPWSTR)lpLoadOrderGroup,
                                        lpdwTagId,
                                        (LPBYTE)lpDependencies,
                                        dwDependenciesLength,
                                        (LPWSTR)lpServiceStartName,
                                        lpEncryptedPassword,
                                        dwPasswordSize,
                                        (LPWSTR)lpDisplayName);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

done:
    if (lpEncryptedPassword != NULL)
    {
        /* Wipe and release the password buffer */
        SecureZeroMemory(lpEncryptedPassword, dwPasswordSize);
        HeapFree(GetProcessHeap(), 0, lpEncryptedPassword);
    }

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RChangeServiceConfigW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  CloseServiceHandle
 *
 * @implemented
 */
BOOL WINAPI
CloseServiceHandle(SC_HANDLE hSCObject)
{
    DWORD dwError = 0;

    TRACE("CloseServiceHandle(%p)\n",
          hSCObject);

    if (!hSCObject)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = RCloseServiceHandle((LPSC_RPC_HANDLE)&hSCObject);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError)
    {
        TRACE("RCloseServiceHandle() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("CloseServiceHandle() done\n");

    return TRUE;
}


/**********************************************************************
 *  ControlService
 *
 * @implemented
 */
BOOL WINAPI
ControlService(SC_HANDLE hService,
               DWORD dwControl,
               LPSERVICE_STATUS lpServiceStatus)
{
    DWORD dwError = 0;

    TRACE("ControlService(%p %lu %p)\n",
          hService, dwControl, lpServiceStatus);

    RpcTryExcept
    {
        dwError = RControlService((SC_RPC_HANDLE)hService,
                                  dwControl,
                                  lpServiceStatus);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RControlService() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("ControlService() done\n");

    return TRUE;
}


BOOL WINAPI
ControlServiceExA(IN SC_HANDLE hService,
                  IN DWORD dwControl,
                  IN DWORD dwInfoLevel,
                  IN OUT PVOID pControlParams)
{
    PSERVICE_CONTROL_STATUS_REASON_PARAMSA Params = pControlParams;
    SERVICE_CONTROL_STATUS_REASON_IN_PARAMSA InParams;
    SERVICE_CONTROL_STATUS_REASON_OUT_PARAMS OutParams;
    SC_RPC_SERVICE_CONTROL_IN_PARAMSA ControlInParams;
    SC_RPC_SERVICE_CONTROL_OUT_PARAMSA ControlOutParams;
    DWORD dwError;

    TRACE("ControlServiceExA(%p %lu %lu %p)\n",
          hService, dwControl, dwInfoLevel, pControlParams);

    if (dwInfoLevel != SERVICE_CONTROL_STATUS_REASON_INFO)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    if (Params == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    InParams.dwReason = Params->dwReason;
    InParams.pszComment = Params->pszComment;
    OutParams.ServiceStatus = Params->ServiceStatus;
    ControlInParams.psrInParams = &InParams;
    ControlOutParams.psrOutParams = &OutParams;

    RpcTryExcept
    {
        dwError = RControlServiceExA((SC_RPC_HANDLE)hService,
                                     dwControl,
                                     dwInfoLevel,
                                     &ControlInParams,
                                     &ControlOutParams);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    Params->ServiceStatus = OutParams.ServiceStatus;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RControlServiceExA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


BOOL WINAPI
ControlServiceExW(IN SC_HANDLE hService,
                  IN DWORD dwControl,
                  IN DWORD dwInfoLevel,
                  IN OUT PVOID pControlParams)
{
    PSERVICE_CONTROL_STATUS_REASON_PARAMSW Params = pControlParams;
    SERVICE_CONTROL_STATUS_REASON_IN_PARAMSW InParams;
    SERVICE_CONTROL_STATUS_REASON_OUT_PARAMS OutParams;
    SC_RPC_SERVICE_CONTROL_IN_PARAMSW ControlInParams;
    SC_RPC_SERVICE_CONTROL_OUT_PARAMSW ControlOutParams;
    DWORD dwError;

    TRACE("ControlServiceExW(%p %lu %lu %p)\n",
          hService, dwControl, dwInfoLevel, pControlParams);

    if (dwInfoLevel != SERVICE_CONTROL_STATUS_REASON_INFO)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    if (Params == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    InParams.dwReason = Params->dwReason;
    InParams.pszComment = Params->pszComment;
    OutParams.ServiceStatus = Params->ServiceStatus;
    ControlInParams.psrInParams = &InParams;
    ControlOutParams.psrOutParams = &OutParams;

    RpcTryExcept
    {
        dwError = RControlServiceExW((SC_RPC_HANDLE)hService,
                                     dwControl,
                                     dwInfoLevel,
                                     &ControlInParams,
                                     &ControlOutParams);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    Params->ServiceStatus = OutParams.ServiceStatus;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RControlServiceExW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  CreateServiceA
 *
 * @implemented
 */
SC_HANDLE WINAPI
CreateServiceA(SC_HANDLE hSCManager,
               LPCSTR lpServiceName,
               LPCSTR lpDisplayName,
               DWORD dwDesiredAccess,
               DWORD dwServiceType,
               DWORD dwStartType,
               DWORD dwErrorControl,
               LPCSTR lpBinaryPathName,
               LPCSTR lpLoadOrderGroup,
               LPDWORD lpdwTagId,
               LPCSTR lpDependencies,
               LPCSTR lpServiceStartName,
               LPCSTR lpPassword)
{
    SC_HANDLE hService = NULL;
    DWORD dwDependenciesLength = 0;
    DWORD dwError;
    SIZE_T cchLength;
    LPCSTR lpStr;
    DWORD dwPasswordSize = 0;
    LPWSTR lpPasswordW = NULL;
    LPBYTE lpEncryptedPassword = NULL;

    TRACE("CreateServiceA(%p %s %s %lx %lu %lu %lu %s %s %p %s %s %s)\n",
          hSCManager, debugstr_a(lpServiceName), debugstr_a(lpDisplayName),
          dwDesiredAccess, dwServiceType, dwStartType, dwErrorControl,
          debugstr_a(lpBinaryPathName), debugstr_a(lpLoadOrderGroup), lpdwTagId,
          debugstr_a(lpDependencies), debugstr_a(lpServiceStartName), debugstr_a(lpPassword));

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    /* Calculate the Dependencies length */
    if (lpDependencies != NULL)
    {
        lpStr = lpDependencies;
        while (*lpStr)
        {
            cchLength = strlen(lpStr) + 1;
            dwDependenciesLength += (DWORD)cchLength;
            lpStr = lpStr + cchLength;
        }
        dwDependenciesLength++;
    }

    if (lpPassword != NULL)
    {
        /* Convert the password to unicode */
        lpPasswordW = HeapAlloc(GetProcessHeap(),
                                HEAP_ZERO_MEMORY,
                                (strlen(lpPassword) + 1) * sizeof(WCHAR));
        if (lpPasswordW == NULL)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }

        MultiByteToWideChar(CP_ACP,
                            0,
                            lpPassword,
                            -1,
                            lpPasswordW,
                            (int)(strlen(lpPassword) + 1));

        /* Encrypt the password */
        dwError = ScmEncryptPassword(hSCManager,
                                     lpPasswordW,
                                     &lpEncryptedPassword,
                                     &dwPasswordSize);
        if (dwError != ERROR_SUCCESS)
            goto done;
    }

    RpcTryExcept
    {
        dwError = RCreateServiceA((SC_RPC_HANDLE)hSCManager,
                                  (LPSTR)lpServiceName,
                                  (LPSTR)lpDisplayName,
                                  dwDesiredAccess,
                                  dwServiceType,
                                  dwStartType,
                                  dwErrorControl,
                                  (LPSTR)lpBinaryPathName,
                                  (LPSTR)lpLoadOrderGroup,
                                  lpdwTagId,
                                  (LPBYTE)lpDependencies,
                                  dwDependenciesLength,
                                  (LPSTR)lpServiceStartName,
                                  lpEncryptedPassword,
                                  dwPasswordSize,
                                  (SC_RPC_HANDLE *)&hService);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

done:
    if (lpPasswordW != NULL)
    {
        /* Wipe and release the password buffers */
        SecureZeroMemory(lpPasswordW, (wcslen(lpPasswordW) + 1) * sizeof(WCHAR));
        HeapFree(GetProcessHeap(), 0, lpPasswordW);

        if (lpEncryptedPassword != NULL)
        {
            SecureZeroMemory(lpEncryptedPassword, dwPasswordSize);
            HeapFree(GetProcessHeap(), 0, lpEncryptedPassword);
        }
    }

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RCreateServiceA() failed (Error %lu)\n", dwError);
        return NULL;
    }

    return hService;
}


/**********************************************************************
 *  CreateServiceW
 *
 * @implemented
 */
SC_HANDLE WINAPI
CreateServiceW(SC_HANDLE hSCManager,
               LPCWSTR lpServiceName,
               LPCWSTR lpDisplayName,
               DWORD dwDesiredAccess,
               DWORD dwServiceType,
               DWORD dwStartType,
               DWORD dwErrorControl,
               LPCWSTR lpBinaryPathName,
               LPCWSTR lpLoadOrderGroup,
               LPDWORD lpdwTagId,
               LPCWSTR lpDependencies,
               LPCWSTR lpServiceStartName,
               LPCWSTR lpPassword)
{
    SC_HANDLE hService = NULL;
    DWORD dwDependenciesLength = 0;
    DWORD dwError;
    SIZE_T cchLength;
    LPCWSTR lpStr;
    DWORD dwPasswordSize = 0;
    LPBYTE lpEncryptedPassword = NULL;

    TRACE("CreateServiceW(%p %s %s %lx %lu %lu %lu %s %s %p %s %s %s)\n",
          hSCManager, debugstr_w(lpServiceName), debugstr_w(lpDisplayName),
          dwDesiredAccess, dwServiceType, dwStartType, dwErrorControl,
          debugstr_w(lpBinaryPathName), debugstr_w(lpLoadOrderGroup), lpdwTagId,
          debugstr_w(lpDependencies), debugstr_w(lpServiceStartName), debugstr_w(lpPassword));

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    /* Calculate the Dependencies length */
    if (lpDependencies != NULL)
    {
        lpStr = lpDependencies;
        while (*lpStr)
        {
            cchLength = wcslen(lpStr) + 1;
            dwDependenciesLength += (DWORD)cchLength;
            lpStr = lpStr + cchLength;
        }
        dwDependenciesLength++;
        dwDependenciesLength *= sizeof(WCHAR);
    }

    if (lpPassword != NULL)
    {
        /* Encrypt the password */
        dwError = ScmEncryptPassword(hSCManager,
                                     lpPassword,
                                     &lpEncryptedPassword,
                                     &dwPasswordSize);
        if (dwError != ERROR_SUCCESS)
            goto done;
    }

    RpcTryExcept
    {
        dwError = RCreateServiceW((SC_RPC_HANDLE)hSCManager,
                                  lpServiceName,
                                  lpDisplayName,
                                  dwDesiredAccess,
                                  dwServiceType,
                                  dwStartType,
                                  dwErrorControl,
                                  lpBinaryPathName,
                                  lpLoadOrderGroup,
                                  lpdwTagId,
                                  (LPBYTE)lpDependencies,
                                  dwDependenciesLength,
                                  lpServiceStartName,
                                  lpEncryptedPassword,
                                  dwPasswordSize,
                                  (SC_RPC_HANDLE *)&hService);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

done:
    if (lpEncryptedPassword != NULL)
    {
        /* Wipe and release the password buffers */
        SecureZeroMemory(lpEncryptedPassword, dwPasswordSize);
        HeapFree(GetProcessHeap(), 0, lpEncryptedPassword);
    }

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RCreateServiceW() failed (Error %lu)\n", dwError);
        return NULL;
    }

    return hService;
}


/**********************************************************************
 *  DeleteService
 *
 * @implemented
 */
BOOL WINAPI
DeleteService(SC_HANDLE hService)
{
    DWORD dwError = 0;

    TRACE("DeleteService(%p)\n",
          hService);

    RpcTryExcept
    {
        dwError = RDeleteService((SC_RPC_HANDLE)hService);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RDeleteService() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


#define MAX_ENUM_BUFFER (256 * 1024)

static LPBYTE
ScmAllocEnumWireBuffer(LPVOID lpServices,
                       DWORD cbBufSize,
                       SIZE_T NativeSize,
                       SIZE_T WireSize,
                       LPDWORD lpWireSize)
{
    DWORD dwWireSize = 0;

    if (lpServices != NULL)
        dwWireSize = (DWORD)(((ULONGLONG)cbBufSize * WireSize) / NativeSize);

    *lpWireSize = dwWireSize;
    return HeapAlloc(GetProcessHeap(), 0, max(dwWireSize, (DWORD)WireSize));
}

static DWORD
ScmEnumNativeBytesNeeded(DWORD dwWireBytes,
                         SIZE_T NativeSize,
                         SIZE_T WireSize)
{
    return (DWORD)(((ULONGLONG)dwWireBytes * NativeSize + WireSize - 1) / WireSize);
}

static VOID
ScmExpandEnumBuffer(LPBYTE lpWire,
                    LPBYTE lpNative,
                    DWORD dwCount,
                    SIZE_T WireSize,
                    SIZE_T NativeSize,
                    SIZE_T StatusOffset,
                    SIZE_T StatusSize,
                    BOOL bUnicode)
{
    SIZE_T StringStart = (SIZE_T)dwCount * WireSize;
    SIZE_T StringEnd = StringStart;
    SIZE_T Shift = (SIZE_T)dwCount * (NativeSize - WireSize);
    SIZE_T End;
    PDWORD Offsets;
    LPBYTE Entry;
    DWORD i, j;

    for (i = 0; i < dwCount; i++)
    {
        Offsets = (PDWORD)(lpWire + i * WireSize);
        for (j = 0; j < 2; j++)
        {
            if (bUnicode)
                End = Offsets[j] + (wcslen((LPCWSTR)(lpWire + Offsets[j])) + 1) * sizeof(WCHAR);
            else
                End = Offsets[j] + strlen((LPCSTR)(lpWire + Offsets[j])) + 1;
            if (End > StringEnd)
                StringEnd = End;
        }
    }

    memcpy(lpNative + dwCount * NativeSize, lpWire + StringStart, StringEnd - StringStart);

    for (i = 0; i < dwCount; i++)
    {
        Offsets = (PDWORD)(lpWire + i * WireSize);
        Entry = lpNative + i * NativeSize;
        ((LPBYTE *)Entry)[0] = lpNative + Offsets[0] + Shift;
        ((LPBYTE *)Entry)[1] = lpNative + Offsets[1] + Shift;
        memcpy(Entry + StatusOffset, lpWire + i * WireSize + 2 * sizeof(DWORD), StatusSize);
    }
}


static BOOL
ScmEnumDependentServices(SC_HANDLE hService,
                         DWORD dwServiceState,
                         LPVOID lpServices,
                         DWORD cbBufSize,
                         LPDWORD pcbBytesNeeded,
                         LPDWORD lpServicesReturned,
                         BOOL bUnicode)
{
    const SIZE_T WireSize = sizeof(ENUM_SERVICE_STATUS_WIRE), NativeSize = sizeof(ENUM_SERVICE_STATUSW);
    DWORD dwWireSize, dwError, dwUsed, i;
    LPENUM_SERVICE_STATUS_WIRE lpWire;

    C_ASSERT(sizeof(ENUM_SERVICE_STATUSA) == sizeof(ENUM_SERVICE_STATUSW));
    C_ASSERT(sizeof(ENUM_SERVICE_STATUSW) >= sizeof(ENUM_SERVICE_STATUS_WIRE));

    dwWireSize = lpServices != NULL ? min(cbBufSize, MAX_ENUM_BUFFER) : 0;
    lpWire = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(dwWireSize, (DWORD)WireSize));
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        if (bUnicode)
            dwError = REnumDependentServicesW((SC_RPC_HANDLE)hService, dwServiceState, (LPBYTE)lpWire,
                                              dwWireSize, pcbBytesNeeded, lpServicesReturned);
        else
            dwError = REnumDependentServicesA((SC_RPC_HANDLE)hService, dwServiceState, (LPBYTE)lpWire,
                                              dwWireSize, pcbBytesNeeded, lpServicesReturned);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS && *lpServicesReturned != 0)
    {
        dwUsed = *lpServicesReturned * (DWORD)WireSize;
        for (i = 0; i < *lpServicesReturned; i++)
        {
            LPBYTE lpDisplayName = (LPBYTE)lpWire + lpWire[i].dwDisplayNameOffset;
            LPBYTE lpServiceName = (LPBYTE)lpWire + lpWire[i].dwServiceNameOffset;

            if (bUnicode)
                dwUsed += (DWORD)((wcslen((LPCWSTR)lpDisplayName) + wcslen((LPCWSTR)lpServiceName) + 2) * sizeof(WCHAR));
            else
                dwUsed += (DWORD)(strlen((LPCSTR)lpDisplayName) + strlen((LPCSTR)lpServiceName) + 2);
        }
        ASSERT(dwUsed <= dwWireSize);

        if (dwUsed + *lpServicesReturned * (NativeSize - WireSize) > cbBufSize)
        {
            /* TODO: Return the services that fit */
            *pcbBytesNeeded = dwUsed;
            *lpServicesReturned = 0;
            dwError = ERROR_MORE_DATA;
        }
        else
        {
            ScmExpandEnumBuffer((LPBYTE)lpWire, lpServices, *lpServicesReturned, WireSize, NativeSize,
                                FIELD_OFFSET(ENUM_SERVICE_STATUSW, ServiceStatus), sizeof(SERVICE_STATUS), bUnicode);
        }
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        if (dwError == ERROR_MORE_DATA)
            *pcbBytesNeeded = (DWORD)((ULONGLONG)*pcbBytesNeeded * NativeSize / WireSize);
        TRACE("Listing the dependent services failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  EnumDependentServicesA
 *
 * @implemented
 */
BOOL WINAPI
EnumDependentServicesA(SC_HANDLE hService,
                       DWORD dwServiceState,
                       LPENUM_SERVICE_STATUSA lpServices,
                       DWORD cbBufSize,
                       LPDWORD pcbBytesNeeded,
                       LPDWORD lpServicesReturned)
{
    TRACE("EnumDependentServicesA(%p %lu %p %lu %p %p)\n",
          hService, dwServiceState, lpServices, cbBufSize,
          pcbBytesNeeded, lpServicesReturned);

    return ScmEnumDependentServices(hService, dwServiceState, lpServices, cbBufSize,
                                    pcbBytesNeeded, lpServicesReturned, FALSE);
}


/**********************************************************************
 *  EnumDependentServicesW
 *
 * @implemented
 */
BOOL WINAPI
EnumDependentServicesW(SC_HANDLE hService,
                       DWORD dwServiceState,
                       LPENUM_SERVICE_STATUSW lpServices,
                       DWORD cbBufSize,
                       LPDWORD pcbBytesNeeded,
                       LPDWORD lpServicesReturned)
{
    TRACE("EnumDependentServicesW(%p %lu %p %lu %p %p)\n",
          hService, dwServiceState, lpServices, cbBufSize,
          pcbBytesNeeded, lpServicesReturned);

    return ScmEnumDependentServices(hService, dwServiceState, lpServices, cbBufSize,
                                    pcbBytesNeeded, lpServicesReturned, TRUE);
}


/**********************************************************************
 *  EnumServiceGroupW
 *
 * @implemented
 */
BOOL WINAPI
EnumServiceGroupW(SC_HANDLE hSCManager,
                  DWORD dwServiceType,
                  DWORD dwServiceState,
                  LPENUM_SERVICE_STATUSW lpServices,
                  DWORD cbBufSize,
                  LPDWORD pcbBytesNeeded,
                  LPDWORD lpServicesReturned,
                  LPDWORD lpResumeHandle,
                  LPCWSTR lpGroup)
{
    LPBYTE lpWire;
    DWORD dwWireSize;
    DWORD dwError = 0;

    TRACE("EnumServiceGroupW(%p %lu %lu %p %lu %p %p %p %s)\n",
          hSCManager, dwServiceType, dwServiceState, lpServices,
          cbBufSize, pcbBytesNeeded, lpServicesReturned,
          lpResumeHandle, debugstr_w(lpGroup));

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pcbBytesNeeded == NULL || lpServicesReturned == NULL)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    lpWire = ScmAllocEnumWireBuffer(lpServices, cbBufSize, sizeof(ENUM_SERVICE_STATUSW), sizeof(ENUM_SERVICE_STATUS_WIRE), &dwWireSize);
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        if (lpGroup == NULL)
        {
            dwError = REnumServicesStatusW((SC_RPC_HANDLE)hSCManager,
                                           dwServiceType,
                                           dwServiceState,
                                           lpWire,
                                           dwWireSize,
                                           pcbBytesNeeded,
                                           lpServicesReturned,
                                           lpResumeHandle);
        }
        else
        {
            dwError = REnumServiceGroupW((SC_RPC_HANDLE)hSCManager,
                                         dwServiceType,
                                         dwServiceState,
                                         lpWire,
                                         dwWireSize,
                                         pcbBytesNeeded,
                                         lpServicesReturned,
                                         lpResumeHandle,
                                         lpGroup);
        }
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS || dwError == ERROR_MORE_DATA)
    {
        *pcbBytesNeeded = ScmEnumNativeBytesNeeded(*pcbBytesNeeded, sizeof(ENUM_SERVICE_STATUSW), sizeof(ENUM_SERVICE_STATUS_WIRE));
        if (lpServices != NULL)
            ScmExpandEnumBuffer(lpWire, (LPBYTE)lpServices, *lpServicesReturned,
                                sizeof(ENUM_SERVICE_STATUS_WIRE), sizeof(ENUM_SERVICE_STATUSW),
                                FIELD_OFFSET(ENUM_SERVICE_STATUSW, ServiceStatus), sizeof(SERVICE_STATUS), TRUE);
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("REnumServiceGroupW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("EnumServiceGroupW() done\n");

    return TRUE;
}


/**********************************************************************
 *  EnumServicesStatusA
 *
 * @implemented
 */
BOOL WINAPI
EnumServicesStatusA(SC_HANDLE hSCManager,
                    DWORD dwServiceType,
                    DWORD dwServiceState,
                    LPENUM_SERVICE_STATUSA lpServices,
                    DWORD cbBufSize,
                    LPDWORD pcbBytesNeeded,
                    LPDWORD lpServicesReturned,
                    LPDWORD lpResumeHandle)
{
    LPBYTE lpWire;
    DWORD dwWireSize;
    DWORD dwError = 0;

    TRACE("EnumServicesStatusA(%p %lu %lu %p %lu %p %p %p)\n",
          hSCManager, dwServiceType, dwServiceState, lpServices,
          cbBufSize, pcbBytesNeeded, lpServicesReturned, lpResumeHandle);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pcbBytesNeeded == NULL || lpServicesReturned == NULL)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    lpWire = ScmAllocEnumWireBuffer(lpServices, cbBufSize, sizeof(ENUM_SERVICE_STATUSA), sizeof(ENUM_SERVICE_STATUS_WIRE), &dwWireSize);
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = REnumServicesStatusA((SC_RPC_HANDLE)hSCManager,
                                       dwServiceType,
                                       dwServiceState,
                                       lpWire,
                                       dwWireSize,
                                       pcbBytesNeeded,
                                       lpServicesReturned,
                                       lpResumeHandle);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS || dwError == ERROR_MORE_DATA)
    {
        *pcbBytesNeeded = ScmEnumNativeBytesNeeded(*pcbBytesNeeded, sizeof(ENUM_SERVICE_STATUSA), sizeof(ENUM_SERVICE_STATUS_WIRE));
        if (lpServices != NULL)
            ScmExpandEnumBuffer(lpWire, (LPBYTE)lpServices, *lpServicesReturned,
                                sizeof(ENUM_SERVICE_STATUS_WIRE), sizeof(ENUM_SERVICE_STATUSA),
                                FIELD_OFFSET(ENUM_SERVICE_STATUSA, ServiceStatus), sizeof(SERVICE_STATUS), FALSE);
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("REnumServicesStatusA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("EnumServicesStatusA() done\n");

    return TRUE;
}


/**********************************************************************
 *  EnumServicesStatusW
 *
 * @implemented
 */
BOOL WINAPI
EnumServicesStatusW(SC_HANDLE hSCManager,
                    DWORD dwServiceType,
                    DWORD dwServiceState,
                    LPENUM_SERVICE_STATUSW lpServices,
                    DWORD cbBufSize,
                    LPDWORD pcbBytesNeeded,
                    LPDWORD lpServicesReturned,
                    LPDWORD lpResumeHandle)
{
    LPBYTE lpWire;
    DWORD dwWireSize;
    DWORD dwError = 0;

    TRACE("EnumServicesStatusW(%p %lu %lu %p %lu %p %p %p)\n",
          hSCManager, dwServiceType, dwServiceState, lpServices,
          cbBufSize, pcbBytesNeeded, lpServicesReturned, lpResumeHandle);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pcbBytesNeeded == NULL || lpServicesReturned == NULL)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    lpWire = ScmAllocEnumWireBuffer(lpServices, cbBufSize, sizeof(ENUM_SERVICE_STATUSW), sizeof(ENUM_SERVICE_STATUS_WIRE), &dwWireSize);
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = REnumServicesStatusW((SC_RPC_HANDLE)hSCManager,
                                       dwServiceType,
                                       dwServiceState,
                                       lpWire,
                                       dwWireSize,
                                       pcbBytesNeeded,
                                       lpServicesReturned,
                                       lpResumeHandle);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS || dwError == ERROR_MORE_DATA)
    {
        *pcbBytesNeeded = ScmEnumNativeBytesNeeded(*pcbBytesNeeded, sizeof(ENUM_SERVICE_STATUSW), sizeof(ENUM_SERVICE_STATUS_WIRE));
        if (lpServices != NULL)
            ScmExpandEnumBuffer(lpWire, (LPBYTE)lpServices, *lpServicesReturned,
                                sizeof(ENUM_SERVICE_STATUS_WIRE), sizeof(ENUM_SERVICE_STATUSW),
                                FIELD_OFFSET(ENUM_SERVICE_STATUSW, ServiceStatus), sizeof(SERVICE_STATUS), TRUE);
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("REnumServicesStatusW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("EnumServicesStatusW() done\n");

    return TRUE;
}


/**********************************************************************
 *  EnumServicesStatusExA
 *
 * @implemented
 */
BOOL WINAPI
EnumServicesStatusExA(SC_HANDLE hSCManager,
                      SC_ENUM_TYPE InfoLevel,
                      DWORD dwServiceType,
                      DWORD dwServiceState,
                      LPBYTE lpServices,
                      DWORD cbBufSize,
                      LPDWORD pcbBytesNeeded,
                      LPDWORD lpServicesReturned,
                      LPDWORD lpResumeHandle,
                      LPCSTR pszGroupName)
{
    LPBYTE lpWire;
    DWORD dwWireSize;
    DWORD dwError = 0;

    TRACE("EnumServicesStatusExA(%p %lu %lu %p %lu %p %p %p %s)\n",
          hSCManager, dwServiceType, dwServiceState, lpServices,
          cbBufSize, pcbBytesNeeded, lpServicesReturned, lpResumeHandle,
          debugstr_a(pszGroupName));

    if (InfoLevel != SC_ENUM_PROCESS_INFO)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pcbBytesNeeded == NULL || lpServicesReturned == NULL)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    lpWire = ScmAllocEnumWireBuffer(lpServices, cbBufSize, sizeof(ENUM_SERVICE_STATUS_PROCESSA), sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE), &dwWireSize);
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = REnumServicesStatusExA((SC_RPC_HANDLE)hSCManager,
                                         InfoLevel,
                                         dwServiceType,
                                         dwServiceState,
                                         lpWire,
                                         dwWireSize,
                                         pcbBytesNeeded,
                                         lpServicesReturned,
                                         lpResumeHandle,
                                         (LPSTR)pszGroupName);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS || dwError == ERROR_MORE_DATA)
    {
        *pcbBytesNeeded = ScmEnumNativeBytesNeeded(*pcbBytesNeeded, sizeof(ENUM_SERVICE_STATUS_PROCESSA), sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE));
        if (lpServices != NULL)
            ScmExpandEnumBuffer(lpWire, (LPBYTE)lpServices, *lpServicesReturned,
                                sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE), sizeof(ENUM_SERVICE_STATUS_PROCESSA),
                                FIELD_OFFSET(ENUM_SERVICE_STATUS_PROCESSA, ServiceStatusProcess), sizeof(SERVICE_STATUS_PROCESS), FALSE);
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("REnumServicesStatusExA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("EnumServicesStatusExA() done\n");

    return TRUE;
}


/**********************************************************************
 *  EnumServicesStatusExW
 *
 * @implemented
 */
BOOL WINAPI
EnumServicesStatusExW(SC_HANDLE hSCManager,
                      SC_ENUM_TYPE InfoLevel,
                      DWORD dwServiceType,
                      DWORD dwServiceState,
                      LPBYTE lpServices,
                      DWORD cbBufSize,
                      LPDWORD pcbBytesNeeded,
                      LPDWORD lpServicesReturned,
                      LPDWORD lpResumeHandle,
                      LPCWSTR pszGroupName)
{
    LPBYTE lpWire;
    DWORD dwWireSize;
    DWORD dwError = 0;

    TRACE("EnumServicesStatusExW(%p %lu %lu %p %lu %p %p %p %s)\n",
          hSCManager, dwServiceType, dwServiceState, lpServices,
          cbBufSize, pcbBytesNeeded, lpServicesReturned, lpResumeHandle,
          debugstr_w(pszGroupName));

    if (InfoLevel != SC_ENUM_PROCESS_INFO)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pcbBytesNeeded == NULL || lpServicesReturned == NULL)
    {
        SetLastError(ERROR_INVALID_ADDRESS);
        return FALSE;
    }

    lpWire = ScmAllocEnumWireBuffer(lpServices, cbBufSize, sizeof(ENUM_SERVICE_STATUS_PROCESSW), sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE), &dwWireSize);
    if (lpWire == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = REnumServicesStatusExW((SC_RPC_HANDLE)hSCManager,
                                         InfoLevel,
                                         dwServiceType,
                                         dwServiceState,
                                         lpWire,
                                         dwWireSize,
                                         pcbBytesNeeded,
                                         lpServicesReturned,
                                         lpResumeHandle,
                                         (LPWSTR)pszGroupName);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_SUCCESS || dwError == ERROR_MORE_DATA)
    {
        *pcbBytesNeeded = ScmEnumNativeBytesNeeded(*pcbBytesNeeded, sizeof(ENUM_SERVICE_STATUS_PROCESSW), sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE));
        if (lpServices != NULL)
            ScmExpandEnumBuffer(lpWire, (LPBYTE)lpServices, *lpServicesReturned,
                                sizeof(ENUM_SERVICE_STATUS_PROCESS_WIRE), sizeof(ENUM_SERVICE_STATUS_PROCESSW),
                                FIELD_OFFSET(ENUM_SERVICE_STATUS_PROCESSW, ServiceStatusProcess), sizeof(SERVICE_STATUS_PROCESS), TRUE);
    }

    HeapFree(GetProcessHeap(), 0, lpWire);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("REnumServicesStatusExW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    TRACE("EnumServicesStatusExW() done\n");

    return TRUE;
}


/**********************************************************************
 *  I_ScSendTSMessage
 *
 * Undocumented
 *
 * @implemented
 */
DWORD
WINAPI
I_ScSendTSMessage(
    _In_ DWORD dwControl,
    _In_ DWORD dwEventType,
    _In_ DWORD dwEventSize,
    _In_reads_bytes_opt_(dwEventSize) PVOID pEventData)
{
    BYTE NoEventData = 0;
    DWORD dwError;

    TRACE("I_ScSendTSMessage(%lu %lu %lu %p)\n", dwControl, dwEventType, dwEventSize, pEventData);

    if (dwEventSize != 0 && pEventData == NULL)
        return ERROR_INVALID_PARAMETER;

    RpcTryExcept
    {
        dwError = RSendTSMessage(NULL,
                                 dwControl,
                                 dwEventType,
                                 dwEventSize,
                                 dwEventSize != 0 ? pEventData : &NoEventData);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    return dwError;
}


/**********************************************************************
 *  I_ScSendPnPMessage
 *
 * Undocumented
 *
 * @implemented
 */
BOOL
WINAPI
I_ScSendPnPMessage(
    _In_ SERVICE_STATUS_HANDLE hServiceStatus,
    _In_ DWORD dwControlCode,
    _In_ DWORD dwEventType,
    _In_opt_ PVOID pEventData)
{
    BYTE NoEventData = 0;
    DWORD dwEventSize = 0;
    DWORD dwError;

    TRACE("I_ScSendPnPMessage(%p %lu %lu %p)\n",
          hServiceStatus, dwControlCode, dwEventType, pEventData);

    if (dwControlCode == SERVICE_CONTROL_DEVICEEVENT)
    {
        if (pEventData == NULL)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        dwEventSize = ((PDEV_BROADCAST_HDR)pEventData)->dbch_size;
    }
    else if (dwControlCode == SERVICE_CONTROL_POWEREVENT)
    {
        if (pEventData != NULL && (dwEventType & 0x8000))
            dwEventSize = FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + ((PPOWERBROADCAST_SETTING)pEventData)->DataLength;
    }
    else if (dwControlCode != SERVICE_CONTROL_HARDWAREPROFILECHANGE && pEventData != NULL)
    {
        /* FIXME: Windows 11 takes six arguments and accepts only device, hardware profile and power events */
        dwEventSize = ((PDEV_BROADCAST_HDR)pEventData)->dbch_size;
    }

    RpcTryExcept
    {
        dwError = RI_ScSendPnPMessage((RPC_SERVICE_STATUS_HANDLE)(ULONG_PTR)hServiceStatus,
                                      dwControlCode,
                                      dwEventType,
                                      dwEventSize,
                                      pEventData ? pEventData : &NoEventData);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  GetServiceDisplayNameA
 *
 * @implemented
 */
BOOL WINAPI
GetServiceDisplayNameA(SC_HANDLE hSCManager,
                       LPCSTR lpServiceName,
                       LPSTR lpDisplayName,
                       LPDWORD lpcchBuffer)
{
    DWORD dwError = 0;
    LPSTR lpNameBuffer;
    CHAR szEmptyName[] = "";

    TRACE("GetServiceDisplayNameA(%p %s %p %p)\n",
          hSCManager, debugstr_a(lpServiceName), lpDisplayName, lpcchBuffer);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (!lpDisplayName || *lpcchBuffer < sizeof(CHAR))
    {
        lpNameBuffer = szEmptyName;
        *lpcchBuffer = sizeof(CHAR);
    }
    else
    {
        lpNameBuffer = lpDisplayName;
    }

    RpcTryExcept
    {
        dwError = RGetServiceDisplayNameA((SC_RPC_HANDLE)hSCManager,
                                          lpServiceName,
                                          lpNameBuffer,
                                          lpcchBuffer);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RGetServiceDisplayNameA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  GetServiceDisplayNameW
 *
 * @implemented
 */
BOOL WINAPI
GetServiceDisplayNameW(SC_HANDLE hSCManager,
                       LPCWSTR lpServiceName,
                       LPWSTR lpDisplayName,
                       LPDWORD lpcchBuffer)
{
    DWORD dwError = 0;
    LPWSTR lpNameBuffer;
    WCHAR szEmptyName[] = L"";

    TRACE("GetServiceDisplayNameW(%p %s %p %p)\n",
          hSCManager, debugstr_w(lpServiceName), lpDisplayName, lpcchBuffer);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /*
     * NOTE: A size of 1 character would be enough, but tests show that
     * Windows returns 2 characters instead, certainly due to a WCHAR/bytes
     * mismatch in their code.
     */
    if (!lpDisplayName || *lpcchBuffer < sizeof(WCHAR))
    {
        lpNameBuffer = szEmptyName;
        *lpcchBuffer = sizeof(WCHAR);
    }
    else
    {
        lpNameBuffer = lpDisplayName;
    }

    RpcTryExcept
    {
        dwError = RGetServiceDisplayNameW((SC_RPC_HANDLE)hSCManager,
                                          lpServiceName,
                                          lpNameBuffer,
                                          lpcchBuffer);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RGetServiceDisplayNameW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  GetServiceKeyNameA
 *
 * @implemented
 */
BOOL WINAPI
GetServiceKeyNameA(SC_HANDLE hSCManager,
                   LPCSTR lpDisplayName,
                   LPSTR lpServiceName,
                   LPDWORD lpcchBuffer)
{
    DWORD dwError = 0;
    LPSTR lpNameBuffer;
    CHAR szEmptyName[] = "";

    TRACE("GetServiceKeyNameA(%p %s %p %p)\n",
          hSCManager, debugstr_a(lpDisplayName), lpServiceName, lpcchBuffer);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (!lpServiceName || *lpcchBuffer < sizeof(CHAR))
    {
        lpNameBuffer = szEmptyName;
        *lpcchBuffer = sizeof(CHAR);
    }
    else
    {
        lpNameBuffer = lpServiceName;
    }

    RpcTryExcept
    {
        dwError = RGetServiceKeyNameA((SC_RPC_HANDLE)hSCManager,
                                      lpDisplayName,
                                      lpNameBuffer,
                                      lpcchBuffer);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        /* HACK: because of a problem with rpcrt4, rpcserver is hacked to return 6 for ERROR_SERVICE_DOES_NOT_EXIST */
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RGetServiceKeyNameA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  GetServiceKeyNameW
 *
 * @implemented
 */
BOOL WINAPI
GetServiceKeyNameW(SC_HANDLE hSCManager,
                   LPCWSTR lpDisplayName,
                   LPWSTR lpServiceName,
                   LPDWORD lpcchBuffer)
{
    DWORD dwError = 0;
    LPWSTR lpNameBuffer;
    WCHAR szEmptyName[] = L"";

    TRACE("GetServiceKeyNameW(%p %s %p %p)\n",
          hSCManager, debugstr_w(lpDisplayName), lpServiceName, lpcchBuffer);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /*
     * NOTE: A size of 1 character would be enough, but tests show that
     * Windows returns 2 characters instead, certainly due to a WCHAR/bytes
     * mismatch in their code.
     */
    if (!lpServiceName || *lpcchBuffer < sizeof(WCHAR))
    {
        lpNameBuffer = szEmptyName;
        *lpcchBuffer = sizeof(WCHAR);
    }
    else
    {
        lpNameBuffer = lpServiceName;
    }

    RpcTryExcept
    {
        dwError = RGetServiceKeyNameW((SC_RPC_HANDLE)hSCManager,
                                      lpDisplayName,
                                      lpNameBuffer,
                                      lpcchBuffer);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RGetServiceKeyNameW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  I_ScGetCurrentGroupStateW
 *
 * @implemented
 */
DWORD WINAPI
I_ScGetCurrentGroupStateW(SC_HANDLE hSCManager,
                          LPWSTR pszGroupName,
                          LPDWORD pdwGroupState)
{
    DWORD dwError = 0;

    TRACE("I_ScGetCurrentGroupStateW(%p %s %p)\n",
          hSCManager, debugstr_w(pszGroupName), pdwGroupState);

    RpcTryExcept
    {
        dwError = RI_ScGetCurrentGroupStateW((SC_RPC_HANDLE)hSCManager,
                                             pszGroupName,
                                             pdwGroupState);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RI_ScGetCurrentGroupStateW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
    }

    return dwError;
}


/**********************************************************************
 *  I_ScValidatePnpService
 *
 * Undocumented
 *
 * @implemented
 */
DWORD
WINAPI
I_ScValidatePnpService(
    _In_ LPCWSTR pszMachineName,
    _In_ LPCWSTR pszServiceName,
    _Out_ SERVICE_STATUS_HANDLE *phServiceStatus)
{
    SC_RPC_HANDLE hSCManager = NULL;
    RPC_SERVICE_STATUS_HANDLE hServiceStatus = 0;
    DWORD dwError = 0;

    TRACE("I_ScValidatePnpService(%S %S %p)\n",
         pszMachineName, pszServiceName, phServiceStatus);

    hSCManager = OpenSCManagerW(pszMachineName,
                                SERVICES_ACTIVE_DATABASEW,
                                SC_MANAGER_CONNECT);
    if (hSCManager == NULL)
    {
        dwError = GetLastError();
        goto done;
    }

    RpcTryExcept
    {
        dwError = RI_ScValidatePnPService(hSCManager,
                                          (LPWSTR)pszServiceName,
                                          &hServiceStatus);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept

    *phServiceStatus = (SERVICE_STATUS_HANDLE)(ULONG_PTR)hServiceStatus;

done:
    if (hSCManager != NULL)
        CloseServiceHandle(hSCManager);

    return dwError;
}


/**********************************************************************
 *  LockServiceDatabase
 *
 * @implemented
 */
SC_LOCK WINAPI
LockServiceDatabase(SC_HANDLE hSCManager)
{
    SC_LOCK hLock;
    DWORD dwError = 0;

    TRACE("LockServiceDatabase(%p)\n",
          hSCManager);

    RpcTryExcept
    {
        dwError = RLockServiceDatabase((SC_RPC_HANDLE)hSCManager,
                                       (SC_RPC_LOCK *)&hLock);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RLockServiceDatabase() failed (Error %lu)\n", dwError);
        return NULL;
    }

    TRACE("hLock = %p\n", hLock);

    return hLock;
}


static VOID
WaitForSCManager(VOID)
{
    HANDLE hEvent;

    TRACE("WaitForSCManager()\n");

    /* Try to open the existing event */
    hEvent = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\" SCM_START_EVENT);
    if (hEvent == NULL)
    {
        if (GetLastError() != ERROR_FILE_NOT_FOUND)
            return;

        /* Try to create a new event */
        hEvent = CreateEventW(NULL, TRUE, FALSE, L"Global\\" SCM_START_EVENT);
        if (hEvent == NULL)
            return;
    }

    /* Wait for 3 minutes */
    WaitForSingleObject(hEvent, 180000);
    CloseHandle(hEvent);

    TRACE("ScmWaitForSCManager() done\n");
}


/**********************************************************************
 *  OpenSCManagerA
 *
 * @implemented
 */
SC_HANDLE WINAPI
OpenSCManagerA(LPCSTR lpMachineName,
               LPCSTR lpDatabaseName,
               DWORD dwDesiredAccess)
{
    SC_HANDLE hScm = NULL;
    DWORD dwError = 0;

    TRACE("OpenSCManagerA(%s %s %lx)\n",
          debugstr_a(lpMachineName), debugstr_a(lpDatabaseName), dwDesiredAccess);

    WaitForSCManager();

    RpcTryExcept
    {
        dwError = ROpenSCManagerA((LPSTR)lpMachineName,
                                  (LPSTR)lpDatabaseName,
                                  dwDesiredAccess,
                                  (SC_RPC_HANDLE *)&hScm);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("ROpenSCManagerA() failed (Error %lu)\n", dwError);
        return NULL;
    }

    TRACE("hScm = %p\n", hScm);

    return hScm;
}


/**********************************************************************
 *  OpenSCManagerW
 *
 * @implemented
 */
SC_HANDLE WINAPI
OpenSCManagerW(LPCWSTR lpMachineName,
               LPCWSTR lpDatabaseName,
               DWORD dwDesiredAccess)
{
    SC_HANDLE hScm = NULL;
    DWORD dwError = 0;

    TRACE("OpenSCManagerW(%s %s %lx)\n",
          debugstr_w(lpMachineName), debugstr_w(lpDatabaseName), dwDesiredAccess);

    WaitForSCManager();

    RpcTryExcept
    {
        dwError = ROpenSCManagerW((LPWSTR)lpMachineName,
                                  (LPWSTR)lpDatabaseName,
                                  dwDesiredAccess,
                                  (SC_RPC_HANDLE *)&hScm);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("ROpenSCManagerW() failed (Error %lu)\n", dwError);
        return NULL;
    }

    TRACE("hScm = %p\n", hScm);

    return hScm;
}


/**********************************************************************
 *  OpenServiceA
 *
 * @implemented
 */
SC_HANDLE WINAPI
OpenServiceA(SC_HANDLE hSCManager,
             LPCSTR lpServiceName,
             DWORD dwDesiredAccess)
{
    SC_HANDLE hService = NULL;
    DWORD dwError = 0;

    TRACE("OpenServiceA(%p %s %lx)\n",
           hSCManager, debugstr_a(lpServiceName), dwDesiredAccess);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    RpcTryExcept
    {
        dwError = ROpenServiceA((SC_RPC_HANDLE)hSCManager,
                                (LPSTR)lpServiceName,
                                dwDesiredAccess,
                                (SC_RPC_HANDLE *)&hService);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("ROpenServiceA() failed (Error %lu)\n", dwError);
        return NULL;
    }

    TRACE("hService = %p\n", hService);

    return hService;
}


/**********************************************************************
 *  OpenServiceW
 *
 * @implemented
 */
SC_HANDLE WINAPI
OpenServiceW(SC_HANDLE hSCManager,
             LPCWSTR lpServiceName,
             DWORD dwDesiredAccess)
{
    SC_HANDLE hService = NULL;
    DWORD dwError = 0;

    TRACE("OpenServiceW(%p %s %lx)\n",
           hSCManager, debugstr_w(lpServiceName), dwDesiredAccess);

    if (!hSCManager)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }

    RpcTryExcept
    {
        dwError = ROpenServiceW((SC_RPC_HANDLE)hSCManager,
                                (LPWSTR)lpServiceName,
                                dwDesiredAccess,
                                (SC_RPC_HANDLE *)&hService);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    SetLastError(dwError);
    if (dwError != ERROR_SUCCESS)
    {
        TRACE("ROpenServiceW() failed (Error %lu)\n", dwError);
        return NULL;
    }

    TRACE("hService = %p\n", hService);

    return hService;
}


/* The configuration as a 64-bit SCM lays it out, with offsets in place of pointers */
typedef struct _QUERY_SERVICE_CONFIG64
{
    DWORD dwServiceType;
    DWORD dwStartType;
    DWORD dwErrorControl;
    ULONG64 lpBinaryPathName;
    ULONG64 lpLoadOrderGroup;
    DWORD dwTagId;
    ULONG64 lpDependencies;
    ULONG64 lpServiceStartName;
    ULONG64 lpDisplayName;
} QUERY_SERVICE_CONFIG64, *PQUERY_SERVICE_CONFIG64;

C_ASSERT(sizeof(QUERY_SERVICE_CONFIG64) == 64);
C_ASSERT(FIELD_OFFSET(QUERY_SERVICE_CONFIG64, lpBinaryPathName) == 16);
C_ASSERT(FIELD_OFFSET(QUERY_SERVICE_CONFIG64, lpDependencies) == 40);
C_ASSERT(sizeof(QUERY_SERVICE_CONFIGA) == sizeof(QUERY_SERVICE_CONFIGW));
C_ASSERT(FIELD_OFFSET(QUERY_SERVICE_CONFIGA, lpDependencies) == FIELD_OFFSET(QUERY_SERVICE_CONFIGW, lpDependencies));
C_ASSERT(FIELD_OFFSET(QUERY_SERVICE_CONFIGA, lpDisplayName) == FIELD_OFFSET(QUERY_SERVICE_CONFIGW, lpDisplayName));

#define SCM_CONFIG_REPLY_SIZE (8 * 1024)

/* FIXME: the other replies that carry pointers (EnumServicesStatus*, EnumDependentServices, QueryServiceLockStatus) still reach 32-bit callers in the 64-bit SCM's layout */
static
BOOL
ScmServerHasWiderPointers(VOID)
{
    BOOL Wow64 = FALSE;

    if (sizeof(PVOID) >= sizeof(ULONG64))
        return FALSE;
    return IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64;
}

static
BOOL
ScmIsNulChar(
    _In_ const BYTE *Char,
    _In_ SIZE_T CharSize)
{
    return (CharSize == sizeof(WCHAR)) ? (*(const WCHAR *)Char == 0) : (*Char == 0);
}

/* The size in bytes of the string, or string list, that a reply holds at Offset; 0 when it does not fit */
static
SIZE_T
ScmConfigStringBytes(
    _In_ const BYTE *Reply,
    _In_ DWORD ReplyLength,
    _In_ ULONG64 Offset,
    _In_ SIZE_T CharSize,
    _In_ BOOL MultiString)
{
    SIZE_T Index;

    if (Offset < sizeof(QUERY_SERVICE_CONFIG64) || Offset >= ReplyLength || (Offset % CharSize) != 0)
        return 0;
    for (Index = (SIZE_T)Offset; Index + CharSize <= ReplyLength; Index += CharSize)
    {
        if (!ScmIsNulChar(Reply + Index, CharSize))
            continue;
        if (!MultiString)
            return Index + CharSize - (SIZE_T)Offset;
        if (Index == Offset)
            return (Index + 2 * CharSize <= ReplyLength) ? 2 * CharSize : CharSize;
        if (ScmIsNulChar(Reply + Index - CharSize, CharSize))
            return Index + CharSize - (SIZE_T)Offset;
    }
    return 0;
}

static
DWORD
ScmQueryServiceConfigFromWiderServer(
    _In_ SC_HANDLE hService,
    _In_ BOOL Wide,
    _Out_writes_bytes_opt_(cbBufSize) PVOID lpServiceConfig,
    _In_ DWORD cbBufSize,
    _Out_ LPDWORD pcbBytesNeeded)
{
    LPQUERY_SERVICE_CONFIGW Config = lpServiceConfig;
    SIZE_T CharSize = Wide ? sizeof(WCHAR) : sizeof(CHAR);
    PQUERY_SERVICE_CONFIG64 Reply;
    ULONG64 Offsets[5];
    SIZE_T Bytes[5];
    PVOID *Fields[5];
    DWORD ReplyLength = 0, Needed, Error, Index;
    PBYTE Out;

    if (!pcbBytesNeeded)
        return ScmRpcStatusToWinError(RPC_X_NULL_REF_POINTER);

    Reply = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SCM_CONFIG_REPLY_SIZE);
    if (!Reply)
        return ERROR_NOT_ENOUGH_MEMORY;

    RpcTryExcept
    {
        if (Wide)
            Error = RQueryServiceConfigW((SC_RPC_HANDLE)hService, (LPBYTE)Reply, SCM_CONFIG_REPLY_SIZE, &ReplyLength);
        else
            Error = RQueryServiceConfigA((SC_RPC_HANDLE)hService, (LPBYTE)Reply, SCM_CONFIG_REPLY_SIZE, &ReplyLength);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (Error != ERROR_SUCCESS)
    {
        HeapFree(GetProcessHeap(), 0, Reply);
        return Error;
    }
    ReplyLength = min(ReplyLength, SCM_CONFIG_REPLY_SIZE);

    Offsets[0] = Reply->lpBinaryPathName;
    Offsets[1] = Reply->lpLoadOrderGroup;
    Offsets[2] = Reply->lpDependencies;
    Offsets[3] = Reply->lpServiceStartName;
    Offsets[4] = Reply->lpDisplayName;
    Needed = sizeof(QUERY_SERVICE_CONFIGW);
    for (Index = 0; Index < ARRAYSIZE(Offsets); Index++)
    {
        Bytes[Index] = Offsets[Index] ? ScmConfigStringBytes((PBYTE)Reply, ReplyLength, Offsets[Index], CharSize,
                                                             Index == 2) : 0;
        if (Offsets[Index] && !Bytes[Index])
        {
            HeapFree(GetProcessHeap(), 0, Reply);
            return ERROR_INVALID_DATA;
        }
        if (Bytes[Index])
            Needed = ALIGN_UP_BY(Needed, sizeof(PVOID)) + (DWORD)Bytes[Index];
    }

    *pcbBytesNeeded = Needed;
    if (!Config || cbBufSize < Needed)
    {
        HeapFree(GetProcessHeap(), 0, Reply);
        return ERROR_INSUFFICIENT_BUFFER;
    }

    Config->dwServiceType = Reply->dwServiceType;
    Config->dwStartType = Reply->dwStartType;
    Config->dwErrorControl = Reply->dwErrorControl;
    Config->dwTagId = Reply->dwTagId;
    Fields[0] = (PVOID *)&Config->lpBinaryPathName;
    Fields[1] = (PVOID *)&Config->lpLoadOrderGroup;
    Fields[2] = (PVOID *)&Config->lpDependencies;
    Fields[3] = (PVOID *)&Config->lpServiceStartName;
    Fields[4] = (PVOID *)&Config->lpDisplayName;
    Out = (PBYTE)(Config + 1);
    for (Index = 0; Index < ARRAYSIZE(Fields); Index++)
    {
        if (!Bytes[Index])
        {
            *Fields[Index] = NULL;
            continue;
        }
        Out = (PBYTE)Config + ALIGN_UP_BY(Out - (PBYTE)Config, sizeof(PVOID));
        RtlCopyMemory(Out, (PBYTE)Reply + Offsets[Index], Bytes[Index]);
        *Fields[Index] = Out;
        Out += Bytes[Index];
    }
    ASSERT((DWORD)(Out - (PBYTE)Config) == Needed);
    HeapFree(GetProcessHeap(), 0, Reply);
    return ERROR_SUCCESS;
}


typedef struct
{
    DWORD dwResetPeriod;
    ULONG64 lpRebootMsg;
    ULONG64 lpCommand;
    DWORD cActions;
    ULONG64 lpsaActions;
} SCM_FAILURE_ACTIONS64;

typedef struct
{
    DWORD dwDataType;
    DWORD cbData;
    ULONG64 pData;
} SCM_TRIGGER_ITEM64;

typedef struct
{
    DWORD dwTriggerType;
    DWORD dwAction;
    ULONG64 pTriggerSubtype;
    DWORD cDataItems;
    ULONG64 pDataItems;
} SCM_TRIGGER64;

typedef struct
{
    DWORD cTriggers;
    ULONG64 pTriggers;
    ULONG64 pReserved;
} SCM_TRIGGER_INFO64;

/* Out is NULL on the pass that only measures */
typedef struct
{
    const BYTE *Reply;
    DWORD ReplyLength;
    PBYTE Out;
    SIZE_T Used;
} SCM_REPLY_COPY;

static
PVOID
ScmReserve(
    _Inout_ SCM_REPLY_COPY *Copy,
    _In_ SIZE_T Bytes)
{
    SIZE_T Offset = ALIGN_UP_BY(Copy->Used, sizeof(ULONG64));

    Copy->Used = Offset + Bytes;
    return Copy->Out ? Copy->Out + Offset : NULL;
}

static
BOOL
ScmReplyHolds(
    _In_ const SCM_REPLY_COPY *Copy,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Bytes)
{
    return Offset <= Copy->ReplyLength && Bytes <= Copy->ReplyLength - Offset;
}

static
BOOL
ScmCopyBytes(
    _Inout_ SCM_REPLY_COPY *Copy,
    _In_ ULONG64 Offset,
    _In_ SIZE_T Bytes,
    _Out_ PVOID *Field)
{
    PVOID Target;

    *Field = NULL;
    if (!Offset)
        return TRUE;
    if (!ScmReplyHolds(Copy, Offset, Bytes))
        return FALSE;
    Target = ScmReserve(Copy, Bytes);
    if (Target)
        RtlCopyMemory(Target, Copy->Reply + Offset, Bytes);
    *Field = Target;
    return TRUE;
}

static
BOOL
ScmCopyString(
    _Inout_ SCM_REPLY_COPY *Copy,
    _In_ ULONG64 Offset,
    _In_ SIZE_T CharSize,
    _Out_ PVOID *Field)
{
    ULONG64 End;

    *Field = NULL;
    if (!Offset)
        return TRUE;
    for (End = Offset; ScmReplyHolds(Copy, End, CharSize); End += CharSize)
    {
        if (ScmIsNulChar(Copy->Reply + End, CharSize))
            return ScmCopyBytes(Copy, Offset, (SIZE_T)(End + CharSize - Offset), Field);
    }
    return FALSE;
}

static
BOOL
ScmCopyFailureActions(
    _Inout_ SCM_REPLY_COPY *Copy,
    _In_ SIZE_T CharSize)
{
    const SCM_FAILURE_ACTIONS64 *Source = (const SCM_FAILURE_ACTIONS64 *)Copy->Reply;
    SERVICE_FAILURE_ACTIONSW Info = { 0 };
    PVOID Field;

    if (!ScmReplyHolds(Copy, 0, sizeof(*Source)))
        return FALSE;
    ScmReserve(Copy, sizeof(Info));
    Info.dwResetPeriod = Source->dwResetPeriod;
    Info.cActions = Source->cActions;
    if (!ScmCopyString(Copy, Source->lpRebootMsg, CharSize, &Field))
        return FALSE;
    Info.lpRebootMsg = Field;
    if (!ScmCopyString(Copy, Source->lpCommand, CharSize, &Field))
        return FALSE;
    Info.lpCommand = Field;
    if (Source->cActions > Copy->ReplyLength / sizeof(SC_ACTION) ||
        !ScmCopyBytes(Copy, Source->lpsaActions, Source->cActions * sizeof(SC_ACTION), &Field))
    {
        return FALSE;
    }
    Info.lpsaActions = Field;
    if (Copy->Out)
        RtlCopyMemory(Copy->Out, &Info, sizeof(Info));
    return TRUE;
}

static
BOOL
ScmCopyTriggerInfo(
    _Inout_ SCM_REPLY_COPY *Copy)
{
    const SCM_TRIGGER_INFO64 *Source = (const SCM_TRIGGER_INFO64 *)Copy->Reply;
    const SCM_TRIGGER64 *Triggers;
    PSERVICE_TRIGGER_INFO Info;
    PSERVICE_TRIGGER OutTriggers;
    DWORD i, j;

    if (!ScmReplyHolds(Copy, 0, sizeof(*Source)) || Source->cTriggers > Copy->ReplyLength / sizeof(*Triggers))
        return FALSE;
    if (Source->cTriggers && !ScmReplyHolds(Copy, Source->pTriggers, (ULONG64)Source->cTriggers * sizeof(*Triggers)))
        return FALSE;
    Triggers = (const SCM_TRIGGER64 *)(Copy->Reply + (SIZE_T)Source->pTriggers);

    Info = ScmReserve(Copy, sizeof(*Info));
    OutTriggers = ScmReserve(Copy, Source->cTriggers * sizeof(*OutTriggers));
    if (Info)
    {
        Info->cTriggers = Source->cTriggers;
        Info->pTriggers = Source->cTriggers ? OutTriggers : NULL;
        Info->pReserved = NULL;
    }

    for (i = 0; i < Source->cTriggers; i++)
    {
        const SCM_TRIGGER_ITEM64 *Items;
        PSERVICE_TRIGGER_SPECIFIC_DATA_ITEM OutItems;
        DWORD Count = Triggers[i].cDataItems;
        PVOID Subtype, Data;

        if (Count > Copy->ReplyLength / sizeof(*Items) ||
            (Count && !ScmReplyHolds(Copy, Triggers[i].pDataItems, (ULONG64)Count * sizeof(*Items))) ||
            !ScmCopyBytes(Copy, Triggers[i].pTriggerSubtype, sizeof(GUID), &Subtype))
        {
            return FALSE;
        }
        Items = (const SCM_TRIGGER_ITEM64 *)(Copy->Reply + (SIZE_T)Triggers[i].pDataItems);
        OutItems = ScmReserve(Copy, Count * sizeof(*OutItems));
        if (OutTriggers)
        {
            OutTriggers[i].dwTriggerType = Triggers[i].dwTriggerType;
            OutTriggers[i].dwAction = Triggers[i].dwAction;
            OutTriggers[i].pTriggerSubtype = Subtype;
            OutTriggers[i].cDataItems = Count;
            OutTriggers[i].pDataItems = Count ? OutItems : NULL;
        }
        for (j = 0; j < Count; j++)
        {
            if (!ScmCopyBytes(Copy, Items[j].pData, Items[j].cbData, &Data))
                return FALSE;
            if (OutItems)
            {
                OutItems[j].dwDataType = Items[j].dwDataType;
                OutItems[j].cbData = Items[j].cbData;
                OutItems[j].pData = Data;
            }
        }
    }
    return TRUE;
}

static
DWORD
ScmQueryServiceConfig2FromWiderServer(
    _In_ SC_HANDLE hService,
    _In_ BOOL Wide,
    _In_ DWORD dwInfoLevel,
    _Out_writes_bytes_opt_(cbBufSize) LPBYTE lpBuffer,
    _In_ DWORD cbBufSize,
    _Out_ LPDWORD pcbBytesNeeded)
{
    SIZE_T CharSize = Wide ? sizeof(WCHAR) : sizeof(CHAR);
    SCM_REPLY_COPY Copy = { 0 };
    DWORD ReplyLength = 0, Error;
    SIZE_T Needed;
    PBYTE Reply;
    BOOL Valid;

    if (!pcbBytesNeeded)
        return ScmRpcStatusToWinError(RPC_X_NULL_REF_POINTER);

    Reply = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SCM_CONFIG_REPLY_SIZE);
    if (!Reply)
        return ERROR_NOT_ENOUGH_MEMORY;

    RpcTryExcept
    {
        if (Wide)
            Error = RQueryServiceConfig2W((SC_RPC_HANDLE)hService, dwInfoLevel, Reply, SCM_CONFIG_REPLY_SIZE, &ReplyLength);
        else
            Error = RQueryServiceConfig2A((SC_RPC_HANDLE)hService, dwInfoLevel, Reply, SCM_CONFIG_REPLY_SIZE, &ReplyLength);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (Error != ERROR_SUCCESS)
        goto Done;

    /* The SCM's size does not count every byte it wrote at every level, so bound by the zeroed buffer */
    Copy.Reply = Reply;
    Copy.ReplyLength = SCM_CONFIG_REPLY_SIZE;
    Valid = (dwInfoLevel == SERVICE_CONFIG_TRIGGER_INFO) ? ScmCopyTriggerInfo(&Copy)
                                                          : ScmCopyFailureActions(&Copy, CharSize);
    if (!Valid)
    {
        Error = ERROR_INVALID_DATA;
        goto Done;
    }

    Needed = Copy.Used;
    *pcbBytesNeeded = (DWORD)Needed;
    if (!lpBuffer || cbBufSize < Needed)
    {
        Error = ERROR_INSUFFICIENT_BUFFER;
        goto Done;
    }

    Copy.Out = lpBuffer;
    Copy.Used = 0;
    Valid = (dwInfoLevel == SERVICE_CONFIG_TRIGGER_INFO) ? ScmCopyTriggerInfo(&Copy)
                                                          : ScmCopyFailureActions(&Copy, CharSize);
    ASSERT(Valid);
    ASSERT(Copy.Used == Needed);

Done:
    HeapFree(GetProcessHeap(), 0, Reply);
    return Error;
}


/**********************************************************************
 *  QueryServiceConfigA
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceConfigA(SC_HANDLE hService,
                    LPQUERY_SERVICE_CONFIGA lpServiceConfig,
                    DWORD cbBufSize,
                    LPDWORD pcbBytesNeeded)
{
    QUERY_SERVICE_CONFIGA ServiceConfig;
    LPQUERY_SERVICE_CONFIGA lpConfigPtr;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceConfigA(%p %p %lu %p)\n",
           hService, lpServiceConfig, cbBufSize, pcbBytesNeeded);

    if (ScmServerHasWiderPointers())
    {
        dwError = ScmQueryServiceConfigFromWiderServer(hService, FALSE, lpServiceConfig, cbBufSize, pcbBytesNeeded);
        if (dwError != ERROR_SUCCESS)
        {
            SetLastError(dwError);
            return FALSE;
        }
        return TRUE;
    }

    if (lpServiceConfig == NULL ||
        cbBufSize < sizeof(QUERY_SERVICE_CONFIGA))
    {
        lpConfigPtr = &ServiceConfig;
        dwBufferSize = sizeof(QUERY_SERVICE_CONFIGA);
    }
    else
    {
        /* The RPC reply fills all cbBufSize bytes, but the caller's buffer only has to hold the configuration. */
        lpConfigPtr = HeapAlloc(GetProcessHeap(), 0, cbBufSize);
        if (lpConfigPtr == NULL)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        dwBufferSize = cbBufSize;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceConfigA((SC_RPC_HANDLE)hService,
                                       (LPBYTE)lpConfigPtr,
                                       dwBufferSize,
                                       pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceConfigA() failed (Error %lu)\n", dwError);
        if (lpConfigPtr != &ServiceConfig)
            HeapFree(GetProcessHeap(), 0, lpConfigPtr);
        SetLastError(dwError);
        return FALSE;
    }

    if (lpConfigPtr != &ServiceConfig)
    {
        ASSERT(*pcbBytesNeeded >= sizeof(QUERY_SERVICE_CONFIGA) && *pcbBytesNeeded <= dwBufferSize);
        RtlCopyMemory(lpServiceConfig, lpConfigPtr, min(*pcbBytesNeeded, dwBufferSize));
        HeapFree(GetProcessHeap(), 0, lpConfigPtr);
        lpConfigPtr = lpServiceConfig;
    }

    /* Adjust the pointers */
    if (lpConfigPtr->lpBinaryPathName)
        lpConfigPtr->lpBinaryPathName =
            (LPSTR)((ULONG_PTR)lpConfigPtr +
                    (ULONG_PTR)lpConfigPtr->lpBinaryPathName);

    if (lpConfigPtr->lpLoadOrderGroup)
        lpConfigPtr->lpLoadOrderGroup =
            (LPSTR)((ULONG_PTR)lpConfigPtr +
                    (ULONG_PTR)lpConfigPtr->lpLoadOrderGroup);

    if (lpConfigPtr->lpDependencies)
        lpConfigPtr->lpDependencies =
            (LPSTR)((ULONG_PTR)lpConfigPtr +
                    (ULONG_PTR)lpConfigPtr->lpDependencies);

    if (lpConfigPtr->lpServiceStartName)
        lpConfigPtr->lpServiceStartName =
            (LPSTR)((ULONG_PTR)lpConfigPtr +
                    (ULONG_PTR)lpConfigPtr->lpServiceStartName);

    if (lpConfigPtr->lpDisplayName)
        lpConfigPtr->lpDisplayName =
           (LPSTR)((ULONG_PTR)lpConfigPtr +
                   (ULONG_PTR)lpConfigPtr->lpDisplayName);

    TRACE("QueryServiceConfigA() done\n");

    return TRUE;
}


/**********************************************************************
 *  QueryServiceConfigW
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceConfigW(SC_HANDLE hService,
                    LPQUERY_SERVICE_CONFIGW lpServiceConfig,
                    DWORD cbBufSize,
                    LPDWORD pcbBytesNeeded)
{
    QUERY_SERVICE_CONFIGW ServiceConfig;
    LPQUERY_SERVICE_CONFIGW lpConfigPtr;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceConfigW(%p %p %lu %p)\n",
           hService, lpServiceConfig, cbBufSize, pcbBytesNeeded);

    if (ScmServerHasWiderPointers())
    {
        dwError = ScmQueryServiceConfigFromWiderServer(hService, TRUE, lpServiceConfig, cbBufSize, pcbBytesNeeded);
        if (dwError != ERROR_SUCCESS)
        {
            SetLastError(dwError);
            return FALSE;
        }
        return TRUE;
    }

    if (lpServiceConfig == NULL ||
        cbBufSize < sizeof(QUERY_SERVICE_CONFIGW))
    {
        lpConfigPtr = &ServiceConfig;
        dwBufferSize = sizeof(QUERY_SERVICE_CONFIGW);
    }
    else
    {
        /* The RPC reply fills all cbBufSize bytes, but the caller's buffer only has to hold the configuration. */
        lpConfigPtr = HeapAlloc(GetProcessHeap(), 0, cbBufSize);
        if (lpConfigPtr == NULL)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        dwBufferSize = cbBufSize;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceConfigW((SC_RPC_HANDLE)hService,
                                       (LPBYTE)lpConfigPtr,
                                       dwBufferSize,
                                       pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceConfigW() failed (Error %lu)\n", dwError);
        if (lpConfigPtr != &ServiceConfig)
            HeapFree(GetProcessHeap(), 0, lpConfigPtr);
        SetLastError(dwError);
        return FALSE;
    }

    if (lpConfigPtr != &ServiceConfig)
    {
        ASSERT(*pcbBytesNeeded >= sizeof(QUERY_SERVICE_CONFIGW) && *pcbBytesNeeded <= dwBufferSize);
        RtlCopyMemory(lpServiceConfig, lpConfigPtr, min(*pcbBytesNeeded, dwBufferSize));
        HeapFree(GetProcessHeap(), 0, lpConfigPtr);
        lpConfigPtr = lpServiceConfig;
    }

    /* Adjust the pointers */
    if (lpConfigPtr->lpBinaryPathName)
        lpConfigPtr->lpBinaryPathName =
            (LPWSTR)((ULONG_PTR)lpConfigPtr +
                     (ULONG_PTR)lpConfigPtr->lpBinaryPathName);

    if (lpConfigPtr->lpLoadOrderGroup)
        lpConfigPtr->lpLoadOrderGroup =
            (LPWSTR)((ULONG_PTR)lpConfigPtr +
                     (ULONG_PTR)lpConfigPtr->lpLoadOrderGroup);

    if (lpConfigPtr->lpDependencies)
        lpConfigPtr->lpDependencies =
            (LPWSTR)((ULONG_PTR)lpConfigPtr +
                     (ULONG_PTR)lpConfigPtr->lpDependencies);

    if (lpConfigPtr->lpServiceStartName)
        lpConfigPtr->lpServiceStartName =
            (LPWSTR)((ULONG_PTR)lpConfigPtr +
                     (ULONG_PTR)lpConfigPtr->lpServiceStartName);

    if (lpConfigPtr->lpDisplayName)
        lpConfigPtr->lpDisplayName =
           (LPWSTR)((ULONG_PTR)lpConfigPtr +
                    (ULONG_PTR)lpConfigPtr->lpDisplayName);

    TRACE("QueryServiceConfigW() done\n");

    return TRUE;
}


/* The SCM returns trigger information with offsets from the start of the buffer in place of pointers. */
static VOID
ScmRelocateTriggerInfo(PSERVICE_TRIGGER_INFO lpInfo)
{
    ULONG_PTR Base = (ULONG_PTR)lpInfo;
    DWORD i, j;

    if (lpInfo->pTriggers != NULL)
        lpInfo->pTriggers = (PSERVICE_TRIGGER)(Base + (ULONG_PTR)lpInfo->pTriggers);
    for (i = 0; i < lpInfo->cTriggers; i++)
    {
        PSERVICE_TRIGGER lpTrigger = &lpInfo->pTriggers[i];

        if (lpTrigger->pTriggerSubtype != NULL)
            lpTrigger->pTriggerSubtype = (GUID *)(Base + (ULONG_PTR)lpTrigger->pTriggerSubtype);
        if (lpTrigger->pDataItems != NULL)
            lpTrigger->pDataItems = (PSERVICE_TRIGGER_SPECIFIC_DATA_ITEM)(Base + (ULONG_PTR)lpTrigger->pDataItems);
        for (j = 0; j < lpTrigger->cDataItems; j++)
        {
            if (lpTrigger->pDataItems[j].pData != NULL)
                lpTrigger->pDataItems[j].pData = (PBYTE)(Base + (ULONG_PTR)lpTrigger->pDataItems[j].pData);
        }
    }
}


/**********************************************************************
 *  QueryServiceConfig2A
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceConfig2A(SC_HANDLE hService,
                     DWORD dwInfoLevel,
                     LPBYTE lpBuffer,
                     DWORD cbBufSize,
                     LPDWORD pcbBytesNeeded)
{
    SERVICE_DESCRIPTIONA ServiceDescription;
    SERVICE_FAILURE_ACTIONSA ServiceFailureActions;
    SERVICE_DELAYED_AUTO_START_INFO DelayedAutoStart;
    SERVICE_FAILURE_ACTIONS_FLAG FailureActionsFlag;
    SERVICE_TRIGGER_INFO TriggerInfo;
    LPBYTE lpTempBuffer;
    BOOL bUseTempBuffer = FALSE;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceConfig2A(%p %lu %p %lu %p)\n",
          hService, dwInfoLevel, lpBuffer, cbBufSize, pcbBytesNeeded);

    if ((dwInfoLevel == SERVICE_CONFIG_FAILURE_ACTIONS || dwInfoLevel == SERVICE_CONFIG_TRIGGER_INFO) &&
        ScmServerHasWiderPointers())
    {
        dwError = ScmQueryServiceConfig2FromWiderServer(hService, FALSE, dwInfoLevel, lpBuffer, cbBufSize,
                                                        pcbBytesNeeded);
        if (dwError != ERROR_SUCCESS)
        {
            SetLastError(dwError);
            return FALSE;
        }
        return TRUE;
    }

    lpTempBuffer = lpBuffer;
    dwBufferSize = cbBufSize;

    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_DESCRIPTIONA)))
            {
                lpTempBuffer = (LPBYTE)&ServiceDescription;
                dwBufferSize = sizeof(SERVICE_DESCRIPTIONA);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_FAILURE_ACTIONSA)))
            {
                lpTempBuffer = (LPBYTE)&ServiceFailureActions;
                dwBufferSize = sizeof(SERVICE_FAILURE_ACTIONSA);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_DELAYED_AUTO_START_INFO:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_DELAYED_AUTO_START_INFO)))
            {
                lpTempBuffer = (LPBYTE)&DelayedAutoStart;
                dwBufferSize = sizeof(SERVICE_DELAYED_AUTO_START_INFO);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS_FLAG:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_FAILURE_ACTIONS_FLAG)))
            {
                lpTempBuffer = (LPBYTE)&FailureActionsFlag;
                dwBufferSize = sizeof(SERVICE_FAILURE_ACTIONS_FLAG);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_SERVICE_SID_INFO:
            return QueryServiceConfig2W(hService, dwInfoLevel, lpBuffer, cbBufSize, pcbBytesNeeded);

        case SERVICE_CONFIG_TRIGGER_INFO:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_TRIGGER_INFO)))
            {
                lpTempBuffer = (LPBYTE)&TriggerInfo;
                dwBufferSize = sizeof(SERVICE_TRIGGER_INFO);
                bUseTempBuffer = TRUE;
            }
            break;

        default:
            WARN("Unknown info level 0x%lx\n", dwInfoLevel);
            SetLastError(ERROR_INVALID_LEVEL);
            return FALSE;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceConfig2A((SC_RPC_HANDLE)hService,
                                        dwInfoLevel,
                                        lpTempBuffer,
                                        dwBufferSize,
                                        pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceConfig2A() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    if (bUseTempBuffer != FALSE)
    {
        TRACE("RQueryServiceConfig2A() returns ERROR_INSUFFICIENT_BUFFER\n");
        *pcbBytesNeeded = dwBufferSize;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            {
                LPSERVICE_DESCRIPTIONA lpPtr = (LPSERVICE_DESCRIPTIONA)lpTempBuffer;

                if (lpPtr->lpDescription != NULL)
                    lpPtr->lpDescription =
                        (LPSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpDescription);
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            {
                LPSERVICE_FAILURE_ACTIONSA lpPtr = (LPSERVICE_FAILURE_ACTIONSA)lpTempBuffer;

                if (lpPtr->lpRebootMsg != NULL)
                    lpPtr->lpRebootMsg =
                        (LPSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpRebootMsg);

                if (lpPtr->lpCommand != NULL)
                    lpPtr->lpCommand =
                        (LPSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpCommand);

                if (lpPtr->lpsaActions != NULL)
                    lpPtr->lpsaActions =
                        (LPSC_ACTION)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpsaActions);
            }
            break;

        case SERVICE_CONFIG_TRIGGER_INFO:
            ScmRelocateTriggerInfo((PSERVICE_TRIGGER_INFO)lpTempBuffer);
            break;
    }

    TRACE("QueryServiceConfig2A() done\n");

    return TRUE;
}


/**********************************************************************
 *  QueryServiceConfig2W
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceConfig2W(SC_HANDLE hService,
                     DWORD dwInfoLevel,
                     LPBYTE lpBuffer,
                     DWORD cbBufSize,
                     LPDWORD pcbBytesNeeded)
{
    SERVICE_DESCRIPTIONW ServiceDescription;
    SERVICE_FAILURE_ACTIONSW ServiceFailureActions;
    SERVICE_DELAYED_AUTO_START_INFO DelayedAutoStart;
    SERVICE_FAILURE_ACTIONS_FLAG FailureActionsFlag;
    SERVICE_TRIGGER_INFO TriggerInfo;
    SERVICE_SID_INFO ServiceSidInfo;
    LPBYTE lpTempBuffer;
    BOOL bUseTempBuffer = FALSE;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceConfig2W(%p %lu %p %lu %p)\n",
          hService, dwInfoLevel, lpBuffer, cbBufSize, pcbBytesNeeded);

    if ((dwInfoLevel == SERVICE_CONFIG_FAILURE_ACTIONS || dwInfoLevel == SERVICE_CONFIG_TRIGGER_INFO) &&
        ScmServerHasWiderPointers())
    {
        dwError = ScmQueryServiceConfig2FromWiderServer(hService, TRUE, dwInfoLevel, lpBuffer, cbBufSize,
                                                        pcbBytesNeeded);
        if (dwError != ERROR_SUCCESS)
        {
            SetLastError(dwError);
            return FALSE;
        }
        return TRUE;
    }

    lpTempBuffer = lpBuffer;
    dwBufferSize = cbBufSize;

    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_DESCRIPTIONW)))
            {
                lpTempBuffer = (LPBYTE)&ServiceDescription;
                dwBufferSize = sizeof(SERVICE_DESCRIPTIONW);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_FAILURE_ACTIONSW)))
            {
                lpTempBuffer = (LPBYTE)&ServiceFailureActions;
                dwBufferSize = sizeof(SERVICE_FAILURE_ACTIONSW);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_DELAYED_AUTO_START_INFO:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_DELAYED_AUTO_START_INFO)))
            {
                lpTempBuffer = (LPBYTE)&DelayedAutoStart;
                dwBufferSize = sizeof(SERVICE_DELAYED_AUTO_START_INFO);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS_FLAG:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_FAILURE_ACTIONS_FLAG)))
            {
                lpTempBuffer = (LPBYTE)&FailureActionsFlag;
                dwBufferSize = sizeof(SERVICE_FAILURE_ACTIONS_FLAG);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_SERVICE_SID_INFO:
            if (lpBuffer == NULL || cbBufSize < sizeof(ServiceSidInfo))
            {
                lpTempBuffer = (LPBYTE)&ServiceSidInfo;
                dwBufferSize = sizeof(ServiceSidInfo);
                bUseTempBuffer = TRUE;
            }
            break;

        case SERVICE_CONFIG_TRIGGER_INFO:
            if ((lpBuffer == NULL) || (cbBufSize < sizeof(SERVICE_TRIGGER_INFO)))
            {
                lpTempBuffer = (LPBYTE)&TriggerInfo;
                dwBufferSize = sizeof(SERVICE_TRIGGER_INFO);
                bUseTempBuffer = TRUE;
            }
            break;

        default:
            WARN("Unknown info level 0x%lx\n", dwInfoLevel);
            SetLastError(ERROR_INVALID_LEVEL);
            return FALSE;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceConfig2W((SC_RPC_HANDLE)hService,
                                        dwInfoLevel,
                                        lpTempBuffer,
                                        dwBufferSize,
                                        pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceConfig2W() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    if (bUseTempBuffer != FALSE)
    {
        TRACE("RQueryServiceConfig2W() returns ERROR_INSUFFICIENT_BUFFER\n");
        *pcbBytesNeeded = dwBufferSize;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    switch (dwInfoLevel)
    {
        case SERVICE_CONFIG_DESCRIPTION:
            {
                LPSERVICE_DESCRIPTIONW lpPtr = (LPSERVICE_DESCRIPTIONW)lpTempBuffer;

                if (lpPtr->lpDescription != NULL)
                    lpPtr->lpDescription =
                        (LPWSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpDescription);
            }
            break;

        case SERVICE_CONFIG_FAILURE_ACTIONS:
            {
                LPSERVICE_FAILURE_ACTIONSW lpPtr = (LPSERVICE_FAILURE_ACTIONSW)lpTempBuffer;

                if (lpPtr->lpRebootMsg != NULL)
                    lpPtr->lpRebootMsg =
                        (LPWSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpRebootMsg);

                if (lpPtr->lpCommand != NULL)
                    lpPtr->lpCommand =
                        (LPWSTR)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpCommand);

                if (lpPtr->lpsaActions != NULL)
                    lpPtr->lpsaActions =
                        (LPSC_ACTION)((ULONG_PTR)lpPtr + (ULONG_PTR)lpPtr->lpsaActions);
            }
            break;

        case SERVICE_CONFIG_TRIGGER_INFO:
            ScmRelocateTriggerInfo((PSERVICE_TRIGGER_INFO)lpTempBuffer);
            break;
    }

    TRACE("QueryServiceConfig2W() done\n");

    return TRUE;
}


/**********************************************************************
 *  QueryServiceLockStatusA
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceLockStatusA(SC_HANDLE hSCManager,
                        LPQUERY_SERVICE_LOCK_STATUSA lpLockStatus,
                        DWORD cbBufSize,
                        LPDWORD pcbBytesNeeded)
{
    QUERY_SERVICE_LOCK_STATUSA LockStatus;
    LPQUERY_SERVICE_LOCK_STATUSA lpStatusPtr;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceLockStatusA(%p %p %lu %p)\n",
          hSCManager, lpLockStatus, cbBufSize, pcbBytesNeeded);

    if (lpLockStatus == NULL || cbBufSize < sizeof(QUERY_SERVICE_LOCK_STATUSA))
    {
        lpStatusPtr = &LockStatus;
        dwBufferSize = sizeof(QUERY_SERVICE_LOCK_STATUSA);
    }
    else
    {
        lpStatusPtr = lpLockStatus;
        dwBufferSize = cbBufSize;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceLockStatusA((SC_RPC_HANDLE)hSCManager,
                                           (LPBYTE)lpStatusPtr,
                                           dwBufferSize,
                                           pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceLockStatusA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    if (lpStatusPtr->lpLockOwner != NULL)
    {
        lpStatusPtr->lpLockOwner =
            (LPSTR)((ULONG_PTR)lpStatusPtr + (ULONG_PTR)lpStatusPtr->lpLockOwner);
    }

    TRACE("QueryServiceLockStatusA() done\n");

    return TRUE;
}


/**********************************************************************
 *  QueryServiceLockStatusW
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceLockStatusW(SC_HANDLE hSCManager,
                        LPQUERY_SERVICE_LOCK_STATUSW lpLockStatus,
                        DWORD cbBufSize,
                        LPDWORD pcbBytesNeeded)
{
    QUERY_SERVICE_LOCK_STATUSW LockStatus;
    LPQUERY_SERVICE_LOCK_STATUSW lpStatusPtr;
    DWORD dwBufferSize;
    DWORD dwError = 0;

    TRACE("QueryServiceLockStatusW(%p %p %lu %p)\n",
          hSCManager, lpLockStatus, cbBufSize, pcbBytesNeeded);

    if (lpLockStatus == NULL || cbBufSize < sizeof(QUERY_SERVICE_LOCK_STATUSW))
    {
        lpStatusPtr = &LockStatus;
        dwBufferSize = sizeof(QUERY_SERVICE_LOCK_STATUSW);
    }
    else
    {
        lpStatusPtr = lpLockStatus;
        dwBufferSize = cbBufSize;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceLockStatusW((SC_RPC_HANDLE)hSCManager,
                                           (LPBYTE)lpStatusPtr,
                                           dwBufferSize,
                                           pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceLockStatusW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    if (lpStatusPtr->lpLockOwner != NULL)
    {
        lpStatusPtr->lpLockOwner =
            (LPWSTR)((ULONG_PTR)lpStatusPtr + (ULONG_PTR)lpStatusPtr->lpLockOwner);
    }

    TRACE("QueryServiceLockStatusW() done\n");

    return TRUE;
}


/**********************************************************************
 *  SetServiceObjectSecurity
 *
 * @implemented
 */
BOOL WINAPI
SetServiceObjectSecurity(SC_HANDLE hService,
                         SECURITY_INFORMATION dwSecurityInformation,
                         PSECURITY_DESCRIPTOR lpSecurityDescriptor)
{
    PSECURITY_DESCRIPTOR SelfRelativeSD = NULL;
    ULONG Length;
    NTSTATUS Status;
    DWORD dwError = 0;

    TRACE("SetServiceObjectSecurity(%p %lu %p)\n",
          hService, dwSecurityInformation, lpSecurityDescriptor);

    Length = 0;
    Status = RtlMakeSelfRelativeSD(lpSecurityDescriptor,
                                   SelfRelativeSD,
                                   &Length);
    if (Status != STATUS_BUFFER_TOO_SMALL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    SelfRelativeSD = HeapAlloc(GetProcessHeap(), 0, Length);
    if (SelfRelativeSD == NULL)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    Status = RtlMakeSelfRelativeSD(lpSecurityDescriptor,
                                   SelfRelativeSD,
                                   &Length);
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, SelfRelativeSD);
        SetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = RSetServiceObjectSecurity((SC_RPC_HANDLE)hService,
                                            dwSecurityInformation,
                                            (LPBYTE)SelfRelativeSD,
                                            Length);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    HeapFree(GetProcessHeap(), 0, SelfRelativeSD);

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RServiceObjectSecurity() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  QueryServiceStatus
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceStatus(SC_HANDLE hService,
                   LPSERVICE_STATUS lpServiceStatus)
{
    DWORD dwError = 0;

    TRACE("QueryServiceStatus(%p %p)\n",
          hService, lpServiceStatus);

    if (!hService)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceStatus((SC_RPC_HANDLE)hService,
                                      lpServiceStatus);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceStatus() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  QueryServiceStatusEx
 *
 * @implemented
 */
BOOL WINAPI
QueryServiceStatusEx(SC_HANDLE hService,
                     SC_STATUS_TYPE InfoLevel,
                     LPBYTE lpBuffer,
                     DWORD cbBufSize,
                     LPDWORD pcbBytesNeeded)
{
    DWORD dwError = 0;

    TRACE("QueryServiceStatusEx(%p %lu %p %lu %p)\n",
          hService, InfoLevel, lpBuffer, cbBufSize, pcbBytesNeeded);

    if (InfoLevel != SC_STATUS_PROCESS_INFO)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    if (cbBufSize < sizeof(SERVICE_STATUS_PROCESS))
    {
        *pcbBytesNeeded = sizeof(SERVICE_STATUS_PROCESS);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    RpcTryExcept
    {
        dwError = RQueryServiceStatusEx((SC_RPC_HANDLE)hService,
                                        InfoLevel,
                                        lpBuffer,
                                        cbBufSize,
                                        pcbBytesNeeded);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RQueryServiceStatusEx() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  StartServiceA
 *
 * @implemented
 */
BOOL WINAPI
StartServiceA(SC_HANDLE hService,
              DWORD dwNumServiceArgs,
              LPCSTR *lpServiceArgVectors)
{
    DWORD dwError = 0;

    TRACE("StartServiceA(%p %lu %p)\n",
          hService, dwNumServiceArgs, lpServiceArgVectors);

    RpcTryExcept
    {
        dwError = RStartServiceA((SC_RPC_HANDLE)hService,
                                 dwNumServiceArgs,
                                 (LPSTRING_PTRSA)lpServiceArgVectors);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        if (dwError != ERROR_SERVICE_ALREADY_RUNNING)
            ERR("RStartServiceA() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  StartServiceW
 *
 * @implemented
 */
BOOL WINAPI
StartServiceW(SC_HANDLE hService,
              DWORD dwNumServiceArgs,
              LPCWSTR *lpServiceArgVectors)
{
    DWORD dwError = 0;

    TRACE("StartServiceW(%p %lu %p)\n",
          hService, dwNumServiceArgs, lpServiceArgVectors);

    RpcTryExcept
    {
        dwError = RStartServiceW((SC_RPC_HANDLE)hService,
                                 dwNumServiceArgs,
                                 (LPSTRING_PTRSW)lpServiceArgVectors);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        if (dwError != ERROR_SERVICE_ALREADY_RUNNING)
            ERR("RStartServiceW() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  UnlockServiceDatabase
 *
 * @implemented
 */
BOOL WINAPI
UnlockServiceDatabase(SC_LOCK ScLock)
{
    DWORD dwError = 0;

    TRACE("UnlockServiceDatabase(%x)\n",
          ScLock);

    RpcTryExcept
    {
        dwError = RUnlockServiceDatabase((LPSC_RPC_LOCK)&ScLock);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError == ERROR_INVALID_HANDLE)
        dwError = ERROR_INVALID_SERVICE_LOCK;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("RUnlockServiceDatabase() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}


/**********************************************************************
 *  NotifyBootConfigStatus
 *
 * @implemented
 */
BOOL WINAPI
NotifyBootConfigStatus(BOOL BootAcceptable)
{
    DWORD dwError = 0;

    TRACE("NotifyBootConfigStatus(%u)\n",
          BootAcceptable);

    RpcTryExcept
    {
        dwError = RNotifyBootConfigStatus(NULL,
                                          BootAcceptable);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    if (dwError != ERROR_SUCCESS)
    {
        TRACE("NotifyBootConfigStatus() failed (Error %lu)\n", dwError);
        SetLastError(dwError);
        return FALSE;
    }

    return TRUE;
}

DWORD
I_ScQueryServiceTagInfo(PVOID Unused,
                        TAG_INFO_LEVEL dwInfoLevel,
                        PTAG_INFO_NAME_FROM_TAG InOutParams)
{
    SC_HANDLE hScm;
    DWORD dwError = 0;
    PTAG_INFO_NAME_FROM_TAG_IN_PARAMS InParams;
    PTAG_INFO_NAME_FROM_TAG_OUT_PARAMS OutParams;
    LPWSTR lpszName;

    /* We only support one class */
    if (dwInfoLevel != TagInfoLevelNameFromTag)
    {
        return ERROR_RETRY;
    }

    /* Validate input structure */
    if (InOutParams->InParams.dwPid == 0 || InOutParams->InParams.dwTag == 0)
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* Validate output structure */
    if (InOutParams->OutParams.pszName != NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* Open service manager */
    hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (hScm == NULL)
    {
        return GetLastError();
    }

    /* Setup call parameters */
    InParams = &InOutParams->InParams;
    OutParams = NULL;

    /* Call SCM to query tag information */
    RpcTryExcept
    {
        dwError = RI_ScQueryServiceTagInfo(hScm, TagInfoLevelNameFromTag, &InParams, &OutParams);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwError = ScmRpcStatusToWinError(RpcExceptionCode());
    }
    RpcEndExcept;

    /* Quit if not a success */
    if (dwError != ERROR_SUCCESS)
    {
        goto Cleanup;
    }

    /* OutParams must be set now and we must have a name */
    if (OutParams == NULL ||
        OutParams->pszName == NULL)
    {
        dwError = ERROR_INVALID_DATA;
        goto Cleanup;
    }

    /* Copy back what SCM returned */
    lpszName = LocalAlloc(LPTR,
                          sizeof(WCHAR) * wcslen(OutParams->pszName) + sizeof(UNICODE_NULL));
    if (lpszName == NULL)
    {
        dwError = GetLastError();
        goto Cleanup;
    }

    wcscpy(lpszName, OutParams->pszName);
    InOutParams->OutParams.pszName = lpszName;
    InOutParams->OutParams.TagType = OutParams->TagType;

Cleanup:
    CloseServiceHandle(hScm);

    /* Free memory allocated by SCM */
    if (OutParams != NULL)
    {
        if (OutParams->pszName != NULL)
        {
            midl_user_free(OutParams->pszName);
        }

        midl_user_free(OutParams);
    }

    return dwError;
}

/**********************************************************************
 *  I_QueryTagInformation
 *
 * @implemented
 */
DWORD WINAPI
I_QueryTagInformation(PVOID Unused,
                      TAG_INFO_LEVEL dwInfoLevel,
                      PTAG_INFO_NAME_FROM_TAG InOutParams)
{
    /*
     * We only support one information class and it
     * needs parameters
     */
    if (dwInfoLevel != TagInfoLevelNameFromTag ||
        InOutParams == NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* Validate input structure */
    if (InOutParams->InParams.dwPid == 0 || InOutParams->InParams.dwTag == 0)
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* Validate output structure */
    if (InOutParams->OutParams.pszName != NULL)
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* Call internal function for the RPC call */
    return I_ScQueryServiceTagInfo(Unused, TagInfoLevelNameFromTag, InOutParams);
}

/* EOF */
