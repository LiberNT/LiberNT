/*
 * PROJECT:     LiberNT certutil
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     CertUtil command line handling
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include "certutil.h"
#include <stdlib.h>

BOOL g_ForceOverwrite = FALSE;

typedef struct
{
    LPCWSTR Name;
    LPCWSTR Arguments;
    LPCWSTR Description;
    int MinArgs;
    int MaxArgs;
    BOOL (*Handler)(LPCWSTR First, LPCWSTR Second);
} CERTUTIL_VERB;

static const CERTUTIL_VERB Verbs[] =
{
    { L"asn", L"InFile", L"Parse ASN.1 file", 1, 2, asn_dump },
    { L"decodehex", L"InFile OutFile", L"Decode hexadecimal-encoded file", 2, 2, decode_hex },
    { L"decode", L"InFile OutFile", L"Decode Base64-encoded file", 2, 2, decode_file },
    { L"encode", L"InFile OutFile", L"Encode file to Base64", 2, 2, encode_file },
    { L"hashfile", L"InFile [HashAlgorithm]", L"Generate and display cryptographic hash over a file", 1, 2, hash_file },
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
    { ERROR_SHARING_VIOLATION, L"ERROR_SHARING_VIOLATION" },
    { ERROR_HANDLE_EOF, L"ERROR_HANDLE_EOF" },
    { ERROR_HANDLE_DISK_FULL, L"ERROR_HANDLE_DISK_FULL" },
    { ERROR_FILE_EXISTS, L"ERROR_FILE_EXISTS" },
    { ERROR_DISK_FULL, L"ERROR_DISK_FULL" },
    { ERROR_INVALID_NAME, L"ERROR_INVALID_NAME" },
    { ERROR_FILE_TOO_LARGE, L"ERROR_FILE_TOO_LARGE" },
};

static VOID FormatWin32(DWORD Error, LPWSTR Buffer, SIZE_T Count)
{
    for (SIZE_T n = 0; n < RTL_NUMBER_OF(ErrorNames); ++n)
    {
        if (ErrorNames[n].Error == Error)
        {
            StringCchPrintfW(Buffer, Count, L"0x%08lx (WIN32: %lu %s)", (ULONG)HRESULT_FROM_WIN32(Error), Error,
                             ErrorNames[n].Name);
            return;
        }
    }
    StringCchPrintfW(Buffer, Count, L"0x%08lx (WIN32: %lu)", (ULONG)HRESULT_FROM_WIN32(Error), Error);
}

VOID certutil_report_failure(LPCWSTR Verb, LPCWSTR Step, DWORD Error)
{
    WCHAR Code[96];
    LPWSTR Message = NULL;
    SIZE_T Length;

    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_ALLOCATE_BUFFER,
                   NULL, Error, 0, (LPWSTR)&Message, 0, NULL);
    if (Message != NULL)
    {
        Length = wcslen(Message);
        while (Length != 0 && (Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n' || Message[Length - 1] == L' '))
            Message[--Length] = UNICODE_NULL;
    }
    FormatWin32(Error, Code, RTL_NUMBER_OF(Code));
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
    ConPuts(StdOut, L"\n");
    ConPuts(StdOut, L"Options:\n");
    ConPuts(StdOut, L"  -f                -- Force overwrite\n");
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
