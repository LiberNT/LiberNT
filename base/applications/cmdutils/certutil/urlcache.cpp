/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CertUtil -URLCache verb
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "certutil.h"
#include <wincrypt.h>
#include <wininet.h>
#include <stdlib.h>

static LPINTERNET_CACHE_ENTRY_INFOW GetCacheEntry(LPCWSTR Url)
{
    LPINTERNET_CACHE_ENTRY_INFOW Entry;
    DWORD Size = 0;

    if (GetUrlCacheEntryInfoW(Url, NULL, &Size) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Entry = (LPINTERNET_CACHE_ENTRY_INFOW)malloc(Size);
    if (Entry && !GetUrlCacheEntryInfoW(Url, Entry, &Size))
    {
        free(Entry);
        return NULL;
    }
    return Entry;
}

static VOID StoreInCache(LPCWSTR Url, const BYTE *Data, DWORD Length)
{
    WCHAR Path[MAX_PATH];
    FILETIME Zero = { 0 };

    DeleteUrlCacheEntryW(Url);
    if (!CreateUrlCacheEntryW(Url, Length, NULL, Path, 0))
        return;
    if (!write_file(Path, Data, Length, CREATE_ALWAYS) ||
        !CommitUrlCacheEntryW(Url, Path, Zero, Zero, NORMAL_CACHE_ENTRY, NULL, 0, NULL, NULL))
    {
        DeleteFileW(Path);
    }
}

static VOID PrintSize(DWORD Length, BOOL Dump, const BYTE *Data)
{
    int Digits = Length > 0xFFFFFF ? 8 : Length > 0xFFFF ? 6 : 4;
    WCHAR Line[128], Text[17];
    DWORD Offset, Index, Count;
    LPWSTR End;
    size_t Left;

    if (Data == NULL || Length == 0)
        return;
    ConPrintf(StdOut, L"  %0*x  ...\n  %0*x\n", Digits, 0, Digits, Length);
    for (Offset = 0; Dump && Offset < Length; Offset += Count)
    {
        Count = min(Length - Offset, 16);
        StringCchPrintfExW(Line, RTL_NUMBER_OF(Line), &End, &Left, 0, L"    %0*x  ", Digits, Offset);
        for (Index = 0; Index < 16; Index++)
        {
            if (Index < Count)
                StringCchPrintfExW(End, Left, &End, &Left, 0, L"%02x ", Data[Offset + Index]);
            else
                StringCchCopyExW(End, Left, L"   ", &End, &Left, 0);
            if (Index == 7)
                StringCchCopyExW(End, Left, L" ", &End, &Left, 0);
            if (Index < Count)
                Text[Index] = Data[Offset + Index] >= ' ' && Data[Offset + Index] < 0x7F ? Data[Offset + Index] : L'.';
        }
        Text[Count] = UNICODE_NULL;
        ConPrintf(StdOut, L"%s  %s\n", Line, Text);
    }
}

static BOOL GetNameFromUrl(LPCWSTR Url, LPWSTR Name, SIZE_T Count)
{
    LPCWSTR Path = wcsstr(Url, L"://"), Start, End;

    Path = Path ? wcschr(Path + 3, L'/') : NULL;
    if (Path == NULL)
        return FALSE;
    End = Path + wcscspn(Path, L"?#");
    if (*End == L'?')
        return FALSE;
    for (Start = End; Start[-1] != L'/' && Start[-1] != L'\\' && Start[-1] != L':'; Start--)
        ;
    return Start != End && SUCCEEDED(StringCchCopyNW(Name, Count, Start, End - Start));
}

static BOOL IsCrl(const INTERNET_CACHE_ENTRY_INFOW *Entry)
{
    DWORD Type = 0;

    return Entry->lpszLocalFileName && Entry->lpszLocalFileName[0] &&
           CryptQueryObject(CERT_QUERY_OBJECT_FILE, Entry->lpszLocalFileName, CERT_QUERY_CONTENT_FLAG_CRL,
                            CERT_QUERY_FORMAT_FLAG_ALL, 0, NULL, &Type, NULL, NULL, NULL, NULL);
}

static BOOL ContainsText(LPCWSTR Url, LPCWSTR Text)
{
    SIZE_T Length = wcslen(Text);

    for (; wcslen(Url) >= Length; Url++)
    {
        if (!_wcsnicmp(Url, Text, Length))
            return TRUE;
    }
    return FALSE;
}

static DWORD ListEntries(LPCWSTR Text, BOOL CrlOnly, BOOL Delete, DWORD *Count)
{
    DWORD Capacity = 4096, Size = Capacity, Error = ERROR_SUCCESS;
    LPINTERNET_CACHE_ENTRY_INFOW Entry = (LPINTERNET_CACHE_ENTRY_INFOW)malloc(Capacity), Grown;
    HANDLE Find = NULL;
    BOOL Found;

    *Count = 0;
    if (Entry == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (;;)
    {
        Size = Capacity;
        if (Find)
        {
            Found = FindNextUrlCacheEntryW(Find, Entry, &Size);
        }
        else
        {
            Find = FindFirstUrlCacheEntryW(NULL, Entry, &Size);
            Found = Find != NULL;
        }
        if (Found)
        {
            if ((Text && !ContainsText(Entry->lpszSourceUrlName, Text)) || (CrlOnly && !IsCrl(Entry)) ||
                (Delete && !DeleteUrlCacheEntryW(Entry->lpszSourceUrlName)))
            {
                continue;
            }
            ConPrintf(StdOut, L"%s\n\n", Entry->lpszSourceUrlName);
            ++*Count;
            continue;
        }
        Error = GetLastError();
        if (Error != ERROR_INSUFFICIENT_BUFFER || Size <= Capacity)
            break;
        Grown = (LPINTERNET_CACHE_ENTRY_INFOW)realloc(Entry, Size);
        if (Grown == NULL)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Entry = Grown;
        Capacity = Size;
    }
    if (Find)
        FindCloseUrlCache(Find);
    free(Entry);
    return Error == ERROR_NO_MORE_ITEMS || Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
}

static BOOL ShowUrl(LPCWSTR Url, LPCWSTR OutFile)
{
    LPINTERNET_CACHE_ENTRY_INFOW Entry;
    BYTE *Data = NULL;
    DWORD Length = 0, Count, Error;

    Error = ListEntries(Url, FALSE, FALSE, &Count);
    if (Count == 0)
        ConPuts(StdOut, L"\n\n");
    else
        ConPrintf(StdOut, L"WinHttp Cache entries: %lu\n\n", Count);
    ConPuts(StdOut, L"****  OFFLINE  ****\n");

    Entry = Error == ERROR_SUCCESS ? GetCacheEntry(Url) : NULL;
    if (Entry == NULL)
    {
        ConPuts(StdOut, L"\n\n");
    }
    else
    {
        if (Entry->dwSizeLow != 0 && !read_file(Entry->lpszLocalFileName, &Data, &Length))
            Error = GetLastError();
        PrintSize(Length, TRUE, Data);
        if (Error == ERROR_SUCCESS && OutFile && !write_file(OutFile, Data, Length, CREATE_NEW))
            Error = GetLastError();
        free(Data);
        free(Entry);
    }
    if (Error == ERROR_SUCCESS)
        return TRUE;
    certutil_report_failure(L"URLCache", NULL, Error);
    return FALSE;
}

static BOOL FetchUrl(LPCWSTR Url, LPCWSTR OutFile)
{
    WCHAR Name[MAX_PATH];
    BYTE *Data;
    DWORD Length, Error;

    ConPuts(StdOut, L"****  Online  ****\n");
    Error = fetch_url(Url, &Data, &Length);
    if (Error != ERROR_SUCCESS && Data == NULL && HRESULT_FACILITY(Error) != FACILITY_HTTP)
    {
        ConPuts(StdOut, L"\n\n");
        certutil_report_failure(L"URLCache", NULL, Error);
        return FALSE;
    }

    if (Error == ERROR_SUCCESS)
        StoreInCache(Url, Data, Length);
    if (g_Split || OutFile == NULL)
        PrintSize(Length, !g_Split, Data);
    if (OutFile == NULL && g_Split && GetNameFromUrl(Url, Name, RTL_NUMBER_OF(Name)))
        OutFile = Name;
    if (OutFile && !write_file(OutFile, Data, Length, CREATE_ALWAYS) && Error == ERROR_SUCCESS)
        Error = GetLastError();
    free(Data);
    if (Error == ERROR_SUCCESS)
        return TRUE;
    certutil_report_failure(L"URLCache", NULL, Error);
    return FALSE;
}

BOOL url_cache(LPCWSTR Url, LPCWSTR Second)
{
    BOOL Delete = Second && !_wcsicmp(Second, L"delete");
    BOOL All = Url == NULL || !wcscmp(Url, L"*"), Crl = Url && !_wcsicmp(Url, L"crl");
    DWORD Count, Error;

    if (!All && !Crl && !Delete)
        return g_ForceOverwrite ? FetchUrl(Url, Second) : ShowUrl(Url, Second);

    Error = ListEntries(All || Crl ? NULL : Url, Crl, Delete, &Count);
    if (Delete)
        ConPrintf(StdOut, L"%s Cache entries deleted: %lu\n\n", All ? L"WinINet" : L"WinHttp", Count);
    else if (Count == 0)
        ConPuts(StdOut, L"\n\n\n\n");
    else
        ConPrintf(StdOut, L"%s Cache entries: %lu\n\n", All ? L"WinINet" : L"WinHttp", Count);
    if (Error == ERROR_SUCCESS)
        return TRUE;
    certutil_report_failure(L"URLCache", NULL, Error);
    return FALSE;
}
