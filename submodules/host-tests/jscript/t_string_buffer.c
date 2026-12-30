/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffer of String.replace up to and over the largest string, with memory that is only counted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define __LIBERNT__
#define BOOL int
#define TRUE 1
#define FALSE 0
#define S_OK 0
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define JSSTR_MAX_LENGTH ((1 << 28) - 1)

typedef wchar_t WCHAR;
typedef uint32_t DWORD;
typedef int32_t HRESULT;
typedef struct { unsigned length; } jsstr_t;

typedef struct {
    WCHAR *buf;
    DWORD size;
    DWORD len;
} strbuf_t;

static size_t Allocated;
static unsigned Failures;
static WCHAR *const Base = (WCHAR *)(uintptr_t)0x100000;

static void Written(const void *Target, size_t Bytes)
{
    size_t Offset = (uintptr_t)Target - (uintptr_t)Base;

    if (Offset + Bytes > Allocated)
    {
        printf("%zu bytes written at %zu of %zu\n", Bytes, Offset, Allocated);
        Failures++;
    }
}

static void *HostRealloc(void *Block, size_t Bytes)
{
    (void)Block;
    Allocated = Bytes;
    return Base;
}

static unsigned jsstr_length(jsstr_t *String) { return String->length; }
static void jsstr_flush(jsstr_t *String, WCHAR *Target) { Written(Target, String->length * sizeof(WCHAR)); }

#define realloc HostRealloc
#undef memcpy
#define memcpy(Target, Source, Bytes) ((void)(Source), Written(Target, Bytes))
#include "strbuf.h"
#undef memcpy
#undef realloc

static void Check(const char *Name, HRESULT Result, HRESULT Expected, const strbuf_t *Buffer, DWORD Length)
{
    if (Result != Expected || Buffer->len != Length)
    {
        printf("%s: result 0x%08x instead of 0x%08x, length %u instead of %u\n", Name, (unsigned)Result, (unsigned)Expected,
               Buffer->len, Length);
        Failures++;
    }
}

int main(void)
{
    strbuf_t Buffer = { NULL, 0, 0 }, Pieces = { NULL, 0, 0 };
    jsstr_t String = { JSSTR_MAX_LENGTH };
    unsigned i;

    Check("ten characters", strbuf_append(&Buffer, L"", 10), S_OK, &Buffer, 10);
    Check("the largest string", strbuf_append(&Buffer, L"", JSSTR_MAX_LENGTH - 10), S_OK, &Buffer, JSSTR_MAX_LENGTH);
    Check("nothing more", strbuf_append(&Buffer, L"", 0), S_OK, &Buffer, JSSTR_MAX_LENGTH);
    Check("one more", strbuf_append(&Buffer, L"", 1), E_OUTOFMEMORY, &Buffer, JSSTR_MAX_LENGTH);

    Check("a string", strbuf_append_jsstr(&Pieces, &String), S_OK, &Pieces, JSSTR_MAX_LENGTH);
    for (i = 0; i < 20; i++)
    {
        Check("another string", strbuf_append_jsstr(&Pieces, &String), E_OUTOFMEMORY, &Pieces, JSSTR_MAX_LENGTH);
        Check("another text", strbuf_append(&Pieces, L"", JSSTR_MAX_LENGTH), E_OUTOFMEMORY, &Pieces, JSSTR_MAX_LENGTH);
    }
    printf("%u failures\n", Failures);
    return Failures != 0;
}
