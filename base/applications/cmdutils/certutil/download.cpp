/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fetch a URL for the CertUtil verbs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "certutil.h"
#include <winhttp.h>
#include <stdlib.h>

#define HTTP_STATUS_HRESULT(Status) (0x80190000 | (Status))

static BOOL ReadBody(HINTERNET Request, BYTE **Data, DWORD *Length)
{
    DWORD Capacity = 0, Used = 0, Available, Read;
    BYTE *Buffer = NULL, *Grown;

    for (;;)
    {
        if (!WinHttpQueryDataAvailable(Request, &Available))
            break;
        if (Available == 0)
        {
            *Data = Buffer;
            *Length = Used;
            return TRUE;
        }
        if (Available > MAXLONG - Used)
        {
            SetLastError(ERROR_FILE_TOO_LARGE);
            break;
        }
        if (Available > Capacity - Used)
        {
            Capacity = max(Used + Available, min(Capacity, (DWORD)MAXLONG / 2) * 2);
            Grown = (BYTE *)realloc(Buffer, Capacity);
            if (Grown == NULL)
            {
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
                break;
            }
            Buffer = Grown;
        }
        if (!WinHttpReadData(Request, Buffer + Used, Available, &Read))
            break;
        Used += Read;
    }
    free(Buffer);
    return FALSE;
}

static DWORD FetchFrom(HINTERNET Connection, LPCWSTR Object, DWORD Flags, BYTE **Data, DWORD *Length)
{
    DWORD Status = 0, Size = sizeof(Status), Error = ERROR_SUCCESS;
    HINTERNET Request;

    Request = WinHttpOpenRequest(Connection, NULL, Object, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 Flags);
    if (Request == NULL)
        return GetLastError();
    if (!WinHttpSendRequest(Request, L"Cache-Control: no-cache\r\n", (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(Request, NULL) ||
        !WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &Status, &Size, WINHTTP_NO_HEADER_INDEX) ||
        !ReadBody(Request, Data, Length))
    {
        Error = GetLastError();
    }
    else if (Status != HTTP_STATUS_OK)
    {
        Error = HTTP_STATUS_HRESULT(Status);
    }
    WinHttpCloseHandle(Request);
    return Error;
}

DWORD fetch_url(LPCWSTR Url, BYTE **Data, DWORD *Length)
{
    URL_COMPONENTS Parts = { sizeof(Parts) };
    HINTERNET Session, Connection;
    LPWSTR Host, Object;
    SIZE_T Count = wcslen(Url) + 2;
    DWORD Error;

    *Data = NULL;
    *Length = 0;
    Parts.dwHostNameLength = (DWORD)-1;
    Parts.dwUrlPathLength = (DWORD)-1;
    if (!WinHttpCrackUrl(Url, 0, 0, &Parts))
    {
        Error = GetLastError();
        return Error == ERROR_WINHTTP_UNRECOGNIZED_SCHEME || Error == ERROR_WINHTTP_INVALID_URL ? ERROR_NOT_SUPPORTED
                                                                                                : Error;
    }
    Host = (LPWSTR)malloc(2 * Count * sizeof(WCHAR));
    if (Host == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Object = Host + Count;
    StringCchCopyNW(Host, Count, Parts.lpszHostName, Parts.dwHostNameLength);
    StringCchPrintfW(Object, Count, L"%s%s", Parts.lpszUrlPath[0] == L'/' ? L"" : L"/", Parts.lpszUrlPath);
    Object[wcscspn(Object, L"#")] = UNICODE_NULL;

    Session = WinHttpOpen(L"CertUtil URL Agent", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    Connection = Session ? WinHttpConnect(Session, Host, Parts.nPort, 0) : NULL;
    if (Connection)
    {
        Error = FetchFrom(Connection, Object, Parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0, Data,
                          Length);
        WinHttpCloseHandle(Connection);
    }
    else
    {
        Error = GetLastError();
    }
    if (Session)
        WinHttpCloseHandle(Session);
    free(Host);
    return Error;
}
