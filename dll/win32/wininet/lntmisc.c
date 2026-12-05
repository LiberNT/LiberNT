/*
 * PROJECT:     LiberNT WinINet
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Mixed-charset FTP transfers, security protocol names and debug time
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <schannel.h>

WINE_DEFAULT_DEBUG_CHANNEL(wininet);

static WCHAR *strdup_acp_to_w(const char *str)
{
    WCHAR *ret;
    int len;

    if (!str) return NULL;
    len = MultiByteToWideChar(CP_ACP, 0, str, -1, NULL, 0);
    if (!(ret = malloc(len * sizeof(WCHAR)))) return NULL;
    MultiByteToWideChar(CP_ACP, 0, str, -1, ret, len);
    return ret;
}

extern LONG WININET_SessionOpened;

BOOL WINAPI FtpGetFileEx(HINTERNET hFtpSession, LPCSTR lpszRemoteFile, LPCWSTR lpszNewFile, BOOL fFailIfExists,
                         DWORD dwFlagsAndAttributes, DWORD dwFlags, DWORD_PTR dwContext)
{
    WCHAR *remote;
    BOOL ret;

    TRACE("%p %s %s %d %#lx %#lx %Ix\n", hFtpSession, debugstr_a(lpszRemoteFile), debugstr_w(lpszNewFile),
          fFailIfExists, dwFlagsAndAttributes, dwFlags, dwContext);

    if (!hFtpSession && !ReadAcquire(&WININET_SessionOpened))
    {
        SetLastError(ERROR_INTERNET_NOT_INITIALIZED);
        return FALSE;
    }
    if (!lpszRemoteFile || !lpszNewFile)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!(remote = strdup_acp_to_w(lpszRemoteFile)))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    ret = FtpGetFileW(hFtpSession, remote, lpszNewFile, fFailIfExists, dwFlagsAndAttributes, dwFlags, dwContext);
    free(remote);
    return ret;
}

BOOL WINAPI FtpPutFileEx(HINTERNET hFtpSession, LPCWSTR lpszLocalFile, LPCSTR lpszNewRemoteFile, DWORD dwFlags,
                         DWORD_PTR dwContext)
{
    WCHAR *remote;
    BOOL ret;

    TRACE("%p %s %s %#lx %Ix\n", hFtpSession, debugstr_w(lpszLocalFile), debugstr_a(lpszNewRemoteFile), dwFlags, dwContext);

    if (!hFtpSession && !ReadAcquire(&WININET_SessionOpened))
    {
        SetLastError(ERROR_INTERNET_NOT_INITIALIZED);
        return FALSE;
    }
    if (!lpszLocalFile || !lpszNewRemoteFile)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!(remote = strdup_acp_to_w(lpszNewRemoteFile)))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    ret = FtpPutFileW(hFtpSession, lpszLocalFile, remote, dwFlags, dwContext);
    free(remote);
    return ret;
}

BOOL WINAPI InternetDebugGetLocalTime(SYSTEMTIME *pstLocalTime, DWORD *pdwReserved)
{
    TRACE("%p %p\n", pstLocalTime, pdwReserved);

    if (!pstLocalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    GetLocalTime(pstLocalTime);
    if (pdwReserved) *pdwReserved = 0;
    return TRUE;
}

static const WCHAR *security_protocol_name(DWORD protocol)
{
    switch (protocol)
    {
    case SP_PROT_SSL2_CLIENT: return L"SSL 2.0";
    case SP_PROT_SSL3_CLIENT: return L"SSL 3.0";
    case SP_PROT_PCT1_CLIENT: return L"PCT 1.0";
    case SP_PROT_TLS1_CLIENT: return L"TLS 1.0";
    case SP_PROT_TLS1_1_CLIENT: return L"TLS 1.1";
    case SP_PROT_TLS1_2_CLIENT: return L"TLS 1.2";
    case SP_PROT_TLS1_3_CLIENT: return L"TLS 1.3";
    }
    return NULL;
}

BOOL WINAPI InternetSecurityProtocolToStringW(DWORD dwProtocol, LPWSTR lpstr, LPDWORD lpdwstrLength, DWORD dwReserved)
{
    const WCHAR *name;
    DWORD len;

    TRACE("%#lx %p %p %#lx\n", dwProtocol, lpstr, lpdwstrLength, dwReserved);

    if (!lpdwstrLength || dwReserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!lpstr)
        *lpdwstrLength = 0;
    if (!(name = security_protocol_name(dwProtocol)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    len = lstrlenW(name) + 1;
    if (!lpstr || *lpdwstrLength < len)
    {
        *lpdwstrLength = len;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(lpstr, name, len * sizeof(WCHAR));
    *lpdwstrLength = len - 1;
    return TRUE;
}

BOOL WINAPI InternetSecurityProtocolToStringA(DWORD dwProtocol, LPSTR lpstr, LPDWORD lpdwstrLength, DWORD dwReserved)
{
    const WCHAR *name;
    DWORD len;

    TRACE("%#lx %p %p %#lx\n", dwProtocol, lpstr, lpdwstrLength, dwReserved);

    if (!lpdwstrLength || dwReserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!lpstr)
        *lpdwstrLength = 0;
    if (!(name = security_protocol_name(dwProtocol)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    len = WideCharToMultiByte(CP_ACP, 0, name, -1, NULL, 0, NULL, NULL);
    if (!lpstr || *lpdwstrLength < len)
    {
        *lpdwstrLength = len;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    WideCharToMultiByte(CP_ACP, 0, name, -1, lpstr, len, NULL, NULL);
    *lpdwstrLength = len - 1;
    return TRUE;
}
