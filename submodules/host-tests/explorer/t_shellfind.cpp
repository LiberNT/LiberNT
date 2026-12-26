/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the BOOL return value and menu lifetime in SHFindComputer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

namespace
{
typedef int32_t BOOL;
typedef int32_t HRESULT;
typedef const void *LPCITEMIDLIST;
const HRESULT S_OK = 0;
const HRESULT E_OUTOFMEMORY = (HRESULT)0x8007000e;
const HRESULT REGDB_E_CLASSNOTREG = (HRESULT)0x80040154;
const HRESULT E_FAIL = (HRESULT)0x80004005;

#define FALSE 0
#define EXTERN_C
#define WINAPI
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define TRACE(...)
#define ERR(...)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define SW_SHOWNORMAL 1

struct TestInvocation
{
    unsigned int cbSize;
    const char *lpParameters;
    int nShow;

    TestInvocation(unsigned int Size) : cbSize(Size), lpParameters(NULL), nShow(0)
    {
    }
};

static HRESULT Activation, Invocation;
static unsigned int Activations, Invocations, Releases;

struct IContextMenu
{
    HRESULT InvokeCommand(const TestInvocation *Info)
    {
        HOST_CHECK(Info->cbSize == sizeof(*Info));
        HOST_CHECK(Info->lpParameters != NULL);
        HOST_CHECK(Info->nShow == SW_SHOWNORMAL);
        HOST_CHECK(Releases == 0);
        ++Invocations;
        return Invocation;
    }

    void Release()
    {
        ++Releases;
    }
};

static HRESULT CreateMenu(void **Object)
{
    static IContextMenu Menu;
    ++Activations;
    *Object = SUCCEEDED(Activation) ? &Menu : NULL;
    return Activation;
}

#define CoCreateInstance(clsid, outer, context, iid, obj) CreateMenu(obj)
#define CMINVOKECOMMANDINFO TestInvocation
#include "shellfind.inc"

static void CheckFind(HRESULT CreateResult, HRESULT InvokeResult, BOOL Expected)
{
    Activation = CreateResult;
    Invocation = InvokeResult;
    Activations = Invocations = Releases = 0;
    BOOL Found = SHFindComputer(NULL, NULL);
    HOST_CHECK_MSG(Found == Expected, "activation %#x, invocation %#x, got %d, expected %d",
                   (unsigned int)CreateResult, (unsigned int)InvokeResult, Found, Expected);
    HOST_CHECK(Activations == 1);
    HOST_CHECK(Invocations == (SUCCEEDED(CreateResult) ? 1u : 0u));
    HOST_CHECK(Releases == Invocations);
}
}

int main()
{
    CheckFind(REGDB_E_CLASSNOTREG, S_OK, FALSE);
    CheckFind(E_OUTOFMEMORY, S_OK, FALSE);
    CheckFind(S_OK, E_FAIL, FALSE);
    CheckFind(S_OK, S_OK, 1);
    return HOST_CHECK_DONE();
}
