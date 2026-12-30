/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffer of String.replace up to and over the largest string, with memory that is only counted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

static size_t Allocated;
static char *const Base = (char *)(uintptr_t)0x100000;

static void Written(const void *Target, size_t Bytes);
static void *Resize(void *Block, size_t Bytes)
{
    Allocated = Bytes;
    return Base;
}

#undef memcpy
#define realloc Resize
#define memcpy(Target, Source, Bytes) ((void)(Source), Written(Target, Bytes))
#include "dll/win32/jscript/string.c"
#undef memcpy
#undef realloc
#include <hostwine.h>

static void Written(const void *Target, size_t Bytes)
{
    size_t Offset = (const char *)Target - Base;

    HOST_CHECK_MSG(Offset + Bytes <= Allocated, "%zu bytes written at %zu of %zu", Bytes, Offset, Allocated);
}

static void Check(const char *Name, HRESULT Result, HRESULT Expected, const strbuf_t *Buffer, DWORD Length)
{
    HOST_CHECK_MSG(Result == Expected && Buffer->len == Length, "%s: result 0x%08x instead of 0x%08x, length %u instead of %u",
                   Name, (unsigned)Result, (unsigned)Expected, (unsigned)Buffer->len, (unsigned)Length);
}

int main(void)
{
    strbuf_t Buffer = { NULL, 0, 0 }, Pieces = { NULL, 0, 0 };
    jsstr_heap_t Largest = { { ((unsigned)JSSTR_MAX_LENGTH << JSSTR_LENGTH_SHIFT) | JSSTR_HEAP, 1 } };
    unsigned i;

    Check("ten characters", strbuf_append(&Buffer, L"", 10), S_OK, &Buffer, 10);
    Check("the largest string", strbuf_append(&Buffer, L"", JSSTR_MAX_LENGTH - 10), S_OK, &Buffer, JSSTR_MAX_LENGTH);
    Check("nothing more", strbuf_append(&Buffer, L"", 0), S_OK, &Buffer, JSSTR_MAX_LENGTH);
    Check("one more", strbuf_append(&Buffer, L"", 1), E_OUTOFMEMORY, &Buffer, JSSTR_MAX_LENGTH);

    Check("a string", strbuf_append_jsstr(&Pieces, &Largest.str), S_OK, &Pieces, JSSTR_MAX_LENGTH);
    for (i = 0; i < 20; i++)
    {
        Check("another string", strbuf_append_jsstr(&Pieces, &Largest.str), E_OUTOFMEMORY, &Pieces, JSSTR_MAX_LENGTH);
        Check("another text", strbuf_append(&Pieces, L"", JSSTR_MAX_LENGTH), E_OUTOFMEMORY, &Pieces, JSSTR_MAX_LENGTH);
    }
    return HOST_CHECK_DONE();
}
