/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared helpers for the HTTP Server API tests
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#pragma once

#include <apitest.h>
#define HTTPAPI_LINKAGE
#include <http.h>

static inline void *get_httpapi(const char *name)
{
    void *proc = (void *)GetProcAddress(GetModuleHandleW(L"httpapi.dll"), name);

    ok(proc != NULL, "%s is missing\n", name);
    return proc;
}

#define ok_ret(expression, expected) \
do \
{ \
    ULONG ret_ = (expression); \
    ok(ret_ == (expected), #expression " returned %lu, expected %lu\n", ret_, (ULONG)(expected)); \
} while (0)
