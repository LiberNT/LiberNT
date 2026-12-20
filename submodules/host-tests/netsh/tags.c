/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check required and repeatable tags in NetShell helper arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "../hostwdk/include/hostcheck.h"

typedef int BOOL;
typedef uint32_t DWORD;
typedef void *HANDLE;
typedef wchar_t WCHAR, *LPWSTR, *PWSTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
#define WINAPI
#define _In_
#define _Inout_
#define _Out_
#define FALSE 0
#define TRUE 1
#define UNICODE_NULL L'\0'
#define ERROR_SUCCESS 0
#define ERROR_INVALID_PARAMETER 87
#define ASSERT HOST_CHECK
#define MoveMemory memmove
#ifndef _WIN32
#define _wcsnicmp wcsncasecmp
#endif
#include "tag-types.h"

unsigned int HostChecks, HostCheckFailures;
static DWORD Diagnostic;

static void
PrintError(HANDLE Module, DWORD Error, ...)
{
    (void)Module;
    Diagnostic = Error;
}

#include "tag-parser.h"

static void
TestTags(DWORD Flags, DWORD Duplicate, DWORD Missing)
{
    WCHAR Command[] = L"show", First[] = L"name=first", Second[] = L"NAME=second";
    PWSTR Arguments[] = { Command, First, Second };
    TAG_TYPE Tags[] = { { L"mode", NS_REQ_ZERO, FALSE }, { L"name", Flags, FALSE } };
    DWORD Types[] = { UINT32_MAX, UINT32_MAX, UINT32_MAX };
    DWORD Error;

    Diagnostic = ERROR_SUCCESS;
    Error = PreprocessCommand(NULL, Arguments, 1, 3, Tags, 2, 0, 2, Types);
    HOST_CHECK_MSG(Error == Duplicate, "flags %u returned %u", Flags, Error);
    HOST_CHECK(Diagnostic == Duplicate);
    HOST_CHECK(!Tags[0].bPresent && Tags[1].bPresent);
    HOST_CHECK(!wcscmp(Command, L"show") && !wcscmp(First, L"first"));
    HOST_CHECK(Types[0] == 1 && Types[2] == UINT32_MAX);
    if (Duplicate == ERROR_SUCCESS)
    {
        HOST_CHECK(Types[1] == 1);
        HOST_CHECK(!wcscmp(Second, L"second"));
    }

    Error = PreprocessCommand(NULL, Arguments, 1, 1, Tags, 2, 0, 2, Types);
    HOST_CHECK_MSG(Error == Missing, "missing tag with flags %u returned %u", Flags, Error);
    HOST_CHECK(!Tags[0].bPresent && !Tags[1].bPresent);
}

int main(void)
{
    TestTags(NS_REQ_ZERO, ERROR_TAG_ALREADY_PRESENT, ERROR_SUCCESS);
    TestTags(NS_REQ_PRESENT, ERROR_TAG_ALREADY_PRESENT, ERROR_INVALID_SYNTAX);
    TestTags(NS_REQ_ALLOW_MULTIPLE, ERROR_SUCCESS, ERROR_SUCCESS);
    TestTags(NS_REQ_ONE_OR_MORE, ERROR_SUCCESS, ERROR_INVALID_SYNTAX);
    return HOST_CHECK_DONE();
}
