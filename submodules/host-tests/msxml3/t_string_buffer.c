/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Text that runs out of memory while it grows is released once and not read after that
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <hostcheck.h>

static void *Live;
static int Calls, FailedCall, Released;

/* A block that grows moves, and a released one is never given back, so that a second release is seen */
static void *
TestRealloc(void *Block, size_t Size)
{
    void *New;

    if (++Calls == FailedCall)
        return NULL;
    HOST_CHECK(Block == Live);
    New = calloc(1, Size + sizeof(size_t));
    *(size_t *)New = Size;
    if (Block)
        memcpy((size_t *)New + 1, Block, ((size_t *)Block)[-1]);
    Live = (size_t *)New + 1;
    return Live;
}

static void
TestFree(void *Block)
{
    if (!Block)
        return;
    HOST_CHECK_MSG(Block == Live, "text is released twice");
    memset(Block, 0xDD, ((size_t *)Block)[-1]);
    Live = NULL;
    Released++;
}

#define realloc TestRealloc
#define free TestFree

#define COBJMACROS
#include <stdarg.h>
#include <libxml/parser.h>
#include "windef.h"
#include "winbase.h"
#include "ole2.h"
#include "msxml6.h"
#include "msxml_private.h"
#include "string_buffer.h"

#undef realloc
#undef free

static WCHAR Result[600];

BSTR WINAPI
SysAllocStringLen(const OLECHAR *Text, UINT Length)
{
    memcpy(Result, Text, Length * sizeof(WCHAR));
    Result[Length] = 0;
    return Result;
}

static void
Begin(int Fail)
{
    Live = NULL;
    Calls = Released = 0;
    FailedCall = Fail;
}

static void
Translate(void)
{
    static const WCHAR Text[] = L"a text that is longer than the first few blocks of the buffer can hold at once";
    WCHAR *Translated;
    int Fail, Last;

    Begin(0);
    Translated = xpath_translate_function(L"A", L"at", Text);
    HOST_CHECK(Translated && !wcscmp(Translated, L"A ex hA is longer hAn he firs few blocks of he buffer cAn hold A once"));
    HOST_CHECK(Translated == Live && Released == 0);
    Last = Calls;
    HOST_CHECK(Last > 3);
    for (Fail = 1; Fail <= Last; Fail++)
    {
        Begin(Fail);
        Translated = xpath_translate_function(L"A", L"at", Text);
        HOST_CHECK_MSG(Translated == NULL, "text is returned though allocation %d failed", Fail);
        HOST_CHECK_MSG(Live == NULL && Released == (Fail > 1), "allocation %d: released %d times", Fail, Released);
    }
}

static void
Query(void)
{
    WCHAR Name[] = L"first/second/*/third";
    BSTR Text;
    HRESULT hr;
    int Fail, Last;

    Begin(0);
    hr = create_xpath_query_for_tagname(Name, &Text);
    HOST_CHECK(hr == S_OK && !wcscmp(Text, L"descendant::*[local-name()='first']/*[local-name()='second']/*/"
                                           L"*[local-name()='third']"));
    HOST_CHECK(Live == NULL && Released == 1);
    Last = Calls;
    for (Fail = 1; Fail <= Last; Fail++)
    {
        Begin(Fail);
        hr = create_xpath_query_for_tagname(Name, &Text);
        HOST_CHECK_MSG(hr == E_OUTOFMEMORY && Text == NULL, "allocation %d: %#x", Fail, (unsigned)hr);
        HOST_CHECK_MSG(Live == NULL && Released == (Fail > 1), "allocation %d: released %d times", Fail, Released);
    }
}

/* The parser and the text of an element look at what they have before they release it */
static void
Kept(void)
{
    struct node_get_text_context Context = {0};
    HRESULT hr;
    BSTR Text;

    Begin(2);
    string_buffer_init(&Context.buffer);
    string_append(&Context.buffer, L"ab  ", 4);
    string_append(&Context.buffer, L"cdef", 4);
    HOST_CHECK(Context.buffer._status == E_OUTOFMEMORY && Context.buffer.count == 4);
    HOST_CHECK_MSG(!memcmp(Context.buffer.data, L"ab  ", 8), "the text is gone while it is still in use");
    domnode_get_text_trim_trailing(&Context);
    HOST_CHECK(Context.buffer.count == 2);
    hr = string_to_bstr(&Context.buffer, &Text);
    HOST_CHECK(hr == E_OUTOFMEMORY && Text == NULL && Live == NULL && Released == 1);
}

int
main(void)
{
    Translate();
    Query();
    Kept();
    return HOST_CHECK_DONE();
}
