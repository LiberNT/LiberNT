/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CertUtil command line handling
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "certutil.h"
#include <wininet.h>
#include <stdlib.h>

BOOL g_ForceOverwrite = FALSE;
BOOL g_Split = FALSE;

typedef struct
{
    LPCWSTR Name;
    LPCWSTR Arguments;
    LPCWSTR Description;
    int MinArgs;
    int MaxArgs;
    BOOL (*Handler)(LPCWSTR First, LPCWSTR Second);
    LPCWSTR Details;
} CERTUTIL_VERB;

static const CERTUTIL_VERB Verbs[] =
{
    { L"asn", L"InFile", L"Parse ASN.1 file", 1, 2, asn_dump },
    { L"decodehex", L"InFile OutFile", L"Decode hexadecimal-encoded file", 2, 2, decode_hex },
    { L"decode", L"InFile OutFile", L"Decode Base64-encoded file", 2, 2, decode_file },
    { L"encode", L"InFile OutFile", L"Encode file to Base64", 2, 2, encode_file },
    { L"hashfile", L"InFile [HashAlgorithm]", L"Generate and display cryptographic hash over a file", 1, 2, hash_file },
    { L"URLCache", L"[URL | CRL | * [delete]]", L"Display or delete URL cache entries", 0, 2, url_cache,
      L"    URL -- cached URL\n"
      L"    CRL -- operate on all cached CRL URLs only\n"
      L"    * -- operate on all cached URLs\n"
      L"    delete -- delete relevant URLs from the current user's local cache\n"
      L"    Use -f to force fetching a specific URL and updating the cache.\n" },
};

typedef struct
{
    DWORD Error;
    LPCWSTR Name;
} CERTUTIL_ERROR_NAME;

static const CERTUTIL_ERROR_NAME ErrorNames[] =
{
    { ERROR_FILE_NOT_FOUND, L"ERROR_FILE_NOT_FOUND" },
    { ERROR_PATH_NOT_FOUND, L"ERROR_PATH_NOT_FOUND" },
    { ERROR_ACCESS_DENIED, L"ERROR_ACCESS_DENIED" },
    { ERROR_NOT_ENOUGH_MEMORY, L"ERROR_NOT_ENOUGH_MEMORY" },
    { ERROR_INVALID_DATA, L"ERROR_INVALID_DATA" },
    { ERROR_NOT_SUPPORTED, L"ERROR_NOT_SUPPORTED" },
    { ERROR_SHARING_VIOLATION, L"ERROR_SHARING_VIOLATION" },
    { ERROR_HANDLE_EOF, L"ERROR_HANDLE_EOF" },
    { ERROR_HANDLE_DISK_FULL, L"ERROR_HANDLE_DISK_FULL" },
    { ERROR_FILE_EXISTS, L"ERROR_FILE_EXISTS" },
    { ERROR_DISK_FULL, L"ERROR_DISK_FULL" },
    { ERROR_INVALID_NAME, L"ERROR_INVALID_NAME" },
    { ERROR_FILE_TOO_LARGE, L"ERROR_FILE_TOO_LARGE" },
};

static const CERTUTIL_ERROR_NAME WinHttpNames[] =
{
    { ERROR_INTERNET_TIMEOUT, L"ERROR_WINHTTP_TIMEOUT" },
    { ERROR_INTERNET_NAME_NOT_RESOLVED, L"ERROR_WINHTTP_NAME_NOT_RESOLVED" },
    { ERROR_INTERNET_CANNOT_CONNECT, L"ERROR_WINHTTP_CANNOT_CONNECT" },
    { ERROR_INTERNET_CONNECTION_ABORTED, L"ERROR_WINHTTP_CONNECTION_ERROR" },
    { ERROR_INTERNET_SECURITY_CHANNEL_ERROR, L"ERROR_WINHTTP_SECURE_FAILURE" },
};

static const CERTUTIL_ERROR_NAME HttpNames[] =
{
    { (DWORD)HTTP_E_STATUS_BAD_REQUEST, L" HTTP_E_STATUS_BAD_REQUEST" },
    { (DWORD)HTTP_E_STATUS_DENIED, L" HTTP_E_STATUS_DENIED" },
    { (DWORD)HTTP_E_STATUS_FORBIDDEN, L" HTTP_E_STATUS_FORBIDDEN" },
    { (DWORD)HTTP_E_STATUS_NOT_FOUND, L" HTTP_E_STATUS_NOT_FOUND" },
    { (DWORD)HTTP_E_STATUS_SERVER_ERROR, L" HTTP_E_STATUS_SERVER_ERROR" },
    { (DWORD)HTTP_E_STATUS_SERVICE_UNAVAIL, L" HTTP_E_STATUS_SERVICE_UNAVAIL" },
};

static LPCWSTR FindName(const CERTUTIL_ERROR_NAME *Names, SIZE_T Count, DWORD Error)
{
    for (SIZE_T n = 0; n < Count; ++n)
    {
        if (Names[n].Error == Error)
            return Names[n].Name;
    }
    return NULL;
}

static BOOL IsInternetError(DWORD Error)
{
    return Error > INTERNET_ERROR_BASE && Error <= INTERNET_ERROR_LAST;
}

static VOID FormatCode(DWORD Error, LPWSTR Buffer, SIZE_T Count)
{
    LPCWSTR Name;

    if (HRESULT_FACILITY(Error) == FACILITY_HTTP)
    {
        Name = FindName(HttpNames, RTL_NUMBER_OF(HttpNames), Error);
        StringCchPrintfW(Buffer, Count, L"0x%08lx (%ld%s)", Error, (LONG)Error, Name ? Name : L"");
        return;
    }
    if (IsInternetError(Error))
    {
        Name = FindName(WinHttpNames, RTL_NUMBER_OF(WinHttpNames), Error);
        StringCchPrintfW(Buffer, Count, L"0x%08lx (WinHttp: %lu%s%s)", (ULONG)HRESULT_FROM_WIN32(Error), Error,
                         Name ? L" " : L"", Name ? Name : L"");
        return;
    }
    Name = FindName(ErrorNames, RTL_NUMBER_OF(ErrorNames), Error);
    StringCchPrintfW(Buffer, Count, L"0x%08lx (WIN32: %lu%s%s)", (ULONG)HRESULT_FROM_WIN32(Error), Error,
                     Name ? L" " : L"", Name ? Name : L"");
}
VOID certutil_report_failure(LPCWSTR Verb, LPCWSTR Step, DWORD Error)
{
    WCHAR Code[96];
    LPWSTR Message = NULL;
    SIZE_T Length;

    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_ALLOCATE_BUFFER |
                   (IsInternetError(Error) ? FORMAT_MESSAGE_FROM_HMODULE : 0),
                   GetModuleHandleW(L"wininet.dll"), Error, 0, (LPWSTR)&Message, 0, NULL);
    if (Message != NULL)
    {
        Length = wcslen(Message);
        while (Length != 0 && (Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n' || Message[Length - 1] == L' '))
            Message[--Length] = UNICODE_NULL;
    }
    FormatCode(Error, Code, RTL_NUMBER_OF(Code));
    if (Step)
        ConPrintf(StdOut, L"%s returned %s %s\n", Step, Message ? Message : L"", Code);
    ConPrintf(StdOut, L"CertUtil: -%s command FAILED: %s\n", Verb, Code);
    ConPrintf(StdOut, L"CertUtil: %s\n", Message ? Message : L"");
    LocalFree(Message);
    SetLastError(Error);
}

static VOID PrintVerbList(VOID)
{
    ConPuts(StdOut, L"Verbs:\n");
    for (SIZE_T n = 0; n < RTL_NUMBER_OF(Verbs); ++n)
        ConPrintf(StdOut, L"  -%-17s-- %s\n", Verbs[n].Name, Verbs[n].Description);
    ConPuts(StdOut, L"\n");
    ConPuts(StdOut, L"CertUtil -?              -- Display a verb list (command list)\n");
}

static VOID PrintVerbUsage(const CERTUTIL_VERB *Verb)
{
    WCHAR Help[64];

    ConPuts(StdOut, L"Usage:\n");
    ConPrintf(StdOut, L"  CertUtil [Options] -%s %s\n", Verb->Name, Verb->Arguments);
    ConPrintf(StdOut, L"  %s\n", Verb->Description);
    if (Verb->Details)
        ConPuts(StdOut, Verb->Details);
    ConPuts(StdOut, L"\n");
    ConPuts(StdOut, L"Options:\n");
    ConPuts(StdOut, L"  -f                -- Force overwrite\n");
    ConPuts(StdOut, L"  -split            -- Split embedded ASN.1 elements, and save to files\n");
    ConPuts(StdOut, L"\n");
    ConPuts(StdOut, L"CertUtil -?              -- Display a verb list (command list)\n");
    StringCchPrintfW(Help, RTL_NUMBER_OF(Help), L"CertUtil -%s -?", Verb->Name);
    ConPrintf(StdOut, L"%-25s-- Display help text for the \"%s\" verb\n", Help, Verb->Name);
    ConPuts(StdOut, L"\n");
}

static const CERTUTIL_VERB *FindVerb(LPCWSTR Name)
{
    for (SIZE_T n = 0; n < RTL_NUMBER_OF(Verbs); ++n)
    {
        if (!_wcsicmp(Verbs[n].Name, Name))
            return &Verbs[n];
    }
    return NULL;
}

EXTERN_C int wmain(int argc, WCHAR *argv[])
{
    const CERTUTIL_VERB *Verb = NULL;
    LPCWSTR Args[2] = { NULL, NULL };
    int ArgCount = 0;
    BOOL Help = FALSE;
    HRESULT hr;

    ConInitStdStreams();

    for (int n = 1; n < argc; ++n)
    {
        LPCWSTR Arg = argv[n];

        if ((Arg[0] == L'-' || Arg[0] == L'/') && Arg[1] != UNICODE_NULL)
        {
            if (!_wcsicmp(Arg + 1, L"?"))
            {
                Help = TRUE;
                continue;
            }
            if (!_wcsicmp(Arg + 1, L"f"))
            {
                g_ForceOverwrite = TRUE;
                continue;
            }
            if (!_wcsicmp(Arg + 1, L"split"))
            {
                g_Split = TRUE;
                continue;
            }
            if (Verb == NULL)
            {
                Verb = FindVerb(Arg + 1);
                if (Verb == NULL)
                {
                    ConPrintf(StdOut, L"CertUtil: Unknown arg: %s\n\n\n", Arg);
                    ConPuts(StdOut, L"CertUtil -?              -- Display a verb list (command list)\n");
                    return EXIT_FAILURE;
                }
                continue;
            }
        }
        if (ArgCount < (int)RTL_NUMBER_OF(Args))
            Args[ArgCount] = Arg;
        ArgCount++;
    }

    if (Verb == NULL)
    {
        PrintVerbList();
        return EXIT_SUCCESS;
    }
    if (Help)
    {
        PrintVerbUsage(Verb);
        return EXIT_FAILURE;
    }
    if (ArgCount < Verb->MinArgs)
    {
        ConPrintf(StdOut, L"Expected at least %d args, received %d\n", Verb->MinArgs, ArgCount);
        ConPuts(StdOut, L"CertUtil: Missing argument\n\n");
        PrintVerbUsage(Verb);
        return EXIT_FAILURE;
    }
    if (ArgCount > Verb->MaxArgs)
    {
        ConPrintf(StdOut, L"Expected no more than %d args, received %d\n", Verb->MaxArgs, ArgCount);
        ConPuts(StdOut, L"CertUtil: Too many arguments\n\n");
        PrintVerbUsage(Verb);
        return EXIT_FAILURE;
    }

    if (!Verb->Handler(Args[0], Args[1]))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        return SUCCEEDED(hr) ? E_FAIL : hr;
    }

    ConPrintf(StdOut, L"CertUtil: -%s command completed successfully.\n", Verb->Name);
    return EXIT_SUCCESS;
}
