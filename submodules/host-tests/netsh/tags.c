/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check required and repeatable tags in NetShell helper arguments
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/applications/network/netsh/netsh.c"
#include "sdk/lib/conutils/stream_private.h"
#include <hostkernel32.h>

static DWORD Diagnostic;
CON_STREAM StdStreams[3];

INT
ConResMsgPrintfExV(PCON_STREAM Stream, HINSTANCE Module, DWORD Flags, UINT Id, LANGID Language, va_list *Arguments)
{
    HOST_CHECK(Stream == StdErr && Module == g_hModule);
    Diagnostic = Id;
    return 1;
}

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

int
main(void)
{
    TestTags(NS_REQ_ZERO, ERROR_TAG_ALREADY_PRESENT, ERROR_SUCCESS);
    TestTags(NS_REQ_PRESENT, ERROR_TAG_ALREADY_PRESENT, ERROR_INVALID_SYNTAX);
    TestTags(NS_REQ_ALLOW_MULTIPLE, ERROR_SUCCESS, ERROR_SUCCESS);
    TestTags(NS_REQ_ONE_OR_MORE, ERROR_SUCCESS, ERROR_INVALID_SYNTAX);
    return HOST_CHECK_DONE();
}
