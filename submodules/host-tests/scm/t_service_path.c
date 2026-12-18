/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A driver path the boot path conversion rejects leaves the service creation routine as NULL and is released once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>

typedef unsigned DWORD;
typedef size_t SIZE_T;
typedef wchar_t WCHAR;
typedef struct
{
    unsigned Length;
    WCHAR *Buffer;
} UNICODE_STRING;

enum { NO_ERROR, ERROR_SUCCESS, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INVALID_PARAMETER = 87, SERVICE_BOOT_START };

static WCHAR Storage[128];
static int Released;

#define DPRINT(...) ((void)0)
#define ASSERT(condition) ((void)0)
#define RtlDosPathNameToNtPathName_U(dos, nt, part, base) (*(nt) = NtName, 1)
#define RtlFreeUnicodeString(name) ((void)0)
#define ScmConvertToBootPathName ConvertToBootPathName
#define HeapFree(heap, flags, block) (Released += ((block) == Storage))
#define HeapAlloc(heap, flags, size) Storage
#define wcslen TextLength
#define wcscpy TextCopy
#define wcsncpy TextCopyUpTo
#define wcscat TextAppend
#define _wcsnicmp TextCompareIgnoreCase

/* The string services of the file, on the 16-bit characters Windows has */
static SIZE_T TextLength(const WCHAR *Text)
{
    SIZE_T Length = 0;
    while (Text[Length])
        ++Length;
    return Length;
}

static void TextCopy(WCHAR *To, const WCHAR *From)
{
    while ((*To++ = *From++))
        ;
}

static void TextCopyUpTo(WCHAR *To, const WCHAR *From, SIZE_T Count)
{
    SIZE_T i;
    for (i = 0; i < Count && (To[i] = From[i]); ++i)
        ;
    for (; i < Count; ++i)
        To[i] = 0;
}

static void TextAppend(WCHAR *To, const WCHAR *From)
{
    while (*To)
        ++To;
    TextCopy(To, From);
}

static int TextCompareIgnoreCase(const WCHAR *Left, const WCHAR *Right, SIZE_T Count)
{
    for (; Count; Count--, Left++, Right++)
    {
        WCHAR a = *Left, b = *Right;
        if (a >= 'a' && a <= 'z')
            a -= 'a' - 'A';
        if (b >= 'a' && b <= 'z')
            b -= 'a' - 'A';
        if (a != b)
            return a - b;
        if (!a)
            return 0;
    }
    return 0;
}

static const UNICODE_STRING NtName = { sizeof(L"test"), L"test" };

/* Every name is refused: the caller then has to release the path it built */
static DWORD ConvertToBootPathName(const WCHAR *Name, WCHAR **Relative)
{
    (void)Name;
    *Relative = L"\\SystemRoot\\";
    return ERROR_INVALID_PARAMETER;
}

#include "scm_canon_code.h"

int main(void)
{
    DWORD dwStartType = SERVICE_BOOT_START, dwError;
    WCHAR *lpImagePath = NULL, *lpBinaryPathName = L"C:\\test";

    /* The statements RCreateServiceW runs for the image path, and its cleanup */
#include "scm_convert_code.inc"
done:
#include "scm_cleanup_code.inc"

    HOST_CHECK(dwError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(Released == 1);
    HOST_CHECK(lpImagePath == NULL);
    return HOST_CHECK_DONE();
}
