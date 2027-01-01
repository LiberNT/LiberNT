/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     format must tolerate the informational callbacks Windows fmifs sends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>

#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>
#include <conutils.h>
#include <stream_private.h>

#include "resource.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

CON_STREAM csStdIn, csStdOut, csStdErr;

extern BOOL Error;
BOOLEAN WINAPI FormatExCallback(CALLBACKCOMMAND Command, ULONG Modifier, PVOID Argument);

static int NoSupportPrints, FormatFailPrints, ProgressPrints, OutputPrints, InputReads;
static const WCHAR *InputLines[2];
static unsigned InputLineIndex;

WCHAR *fgetws(WCHAR *Buffer, int Count, FILE *Stream)
{
    const WCHAR *Line;
    size_t Length;

    (void)Stream;
    ++InputReads;
    if (InputLineIndex >= ARRAYSIZE(InputLines))
        return NULL;
    Line = InputLines[InputLineIndex];
    if (!Line)
        return NULL;
    ++InputLineIndex;
    Length = wcslen(Line);
    CHECK((size_t)Count > Length);
    wcscpy(Buffer, Line);
    return Buffer;
}

INT __cdecl ConResPrintf(PCON_STREAM Stream, UINT Message, ...)
{
    CHECK(Stream == StdOut);
    if (Message == STRING_COMPLETE)
        ++ProgressPrints;
    return 0;
}

INT __cdecl ConPrintf(PCON_STREAM Stream, PCWSTR Format, ...)
{
    CHECK(Stream == StdOut);
    (void)Format;
    ++OutputPrints;
    return 0;
}

INT ConResPuts(PCON_STREAM Stream, UINT Message)
{
    CHECK(Stream == StdOut);
    if (Message == STRING_NO_SUPPORT)
        ++NoSupportPrints;
    if (Message == STRING_FORMAT_FAIL)
        ++FormatFailPrints;
    return 0;
}

INT ConPuts(PCON_STREAM Stream, PCWSTR Text)
{
    CHECK(Stream == StdOut);
    (void)Text;
    return 0;
}

int WINAPI LoadStringW(HINSTANCE Instance, UINT Message, LPWSTR Buffer, int BufferLength)
{
    static const WCHAR YesNo[] = L"YN";
    static const WCHAR Text[] = L"message";
    const WCHAR *String = Message == STRING_YES_NO_FAQ ? YesNo : Text;

    (void)Instance;
    if (!BufferLength)
    {
        *(const WCHAR **)Buffer = String;
        return wcslen(String);
    }
    CHECK((size_t)BufferLength > wcslen(String));
    wcscpy(Buffer, String);
    return wcslen(String);
}

static void Reset(void)
{
    NoSupportPrints = FormatFailPrints = ProgressPrints = OutputPrints = InputReads = 0;
    InputLines[0] = NULL;
    InputLines[1] = NULL;
    InputLineIndex = 0;
    Error = FALSE;
}

int main(void)
{
    DWORD Percent = 37;
    BOOLEAN Success = TRUE;
    BOOLEAN Failure = FALSE;
    TEXTOUTPUT Text = { 1, (PCHAR)"message" };

    Reset();
    CHECK(FormatExCallback(DONEWITHSTRUCTURE, 0, NULL) == TRUE);
    CHECK(NoSupportPrints == 0);

    Reset();
    CHECK(FormatExCallback(STRUCTUREPROGRESS, 0, NULL) == TRUE);
    CHECK(NoSupportPrints == 0);

    Reset();
    CHECK(FormatExCallback(UNKNOWN2, 0, NULL) == FALSE);
    CHECK(NoSupportPrints == 1);

    Reset();
    CHECK(FormatExCallback(INSUFFICIENTRIGHTS, 0, NULL) == FALSE);
    CHECK(NoSupportPrints == 1);

    Reset();
    CHECK(FormatExCallback(FSNOTSUPPORTED, 0, NULL) == FALSE);
    CHECK(NoSupportPrints == 1);

    Reset();
    CHECK(FormatExCallback(CLUSTERSIZETOOSMALL, 0, NULL) == FALSE);
    CHECK(NoSupportPrints == 1);

    Reset();
    InputLines[0] = (WCHAR *)L"Y\n";
    CHECK(FormatExCallback(VOLUMEINUSE, 0, NULL) == TRUE);
    CHECK(InputReads == 1);
    InputLineIndex = 0;
    InputLines[0] = (WCHAR *)L"N\n";
    CHECK(FormatExCallback(VOLUMEINUSE, 0, NULL) == FALSE);
    CHECK(InputReads == 2);

    Reset();
    CHECK(FormatExCallback(PROGRESS, 0, &Percent) == TRUE);
    CHECK(ProgressPrints == 1);

    Reset();
    CHECK(FormatExCallback(OUTPUT, 0, &Text) == TRUE);
    CHECK(OutputPrints == 1);

    Reset();
    CHECK(FormatExCallback(DONE, 0, &Success) == TRUE);
    CHECK(Error == FALSE && FormatFailPrints == 0);
    CHECK(FormatExCallback(DONE, 0, &Failure) == TRUE);
    CHECK(Error == TRUE && FormatFailPrints == 1);

    return 0;
}
