/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check SHGetNameFromIDList when the file-system name allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int32_t HRESULT;
typedef uint32_t DWORD, SIGDN;
typedef uint16_t WCHAR, *PWSTR;
typedef const void *PCIDLIST_ABSOLUTE, *LPCITEMIDLIST;
typedef struct { DWORD uType; } STRRET;
typedef struct { unsigned int Releases; } IShellFolder;

#define WINAPI
#define MAX_PATH 260
#define S_OK ((HRESULT)0)
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define E_FAIL ((HRESULT)0x80004005)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define SIGDN_NORMALDISPLAY 0
#define SIGDN_PARENTRELATIVEPARSING 0x80018001u
#define SIGDN_DESKTOPABSOLUTEPARSING 0x80028000u
#define SIGDN_PARENTRELATIVEEDITING 0x80031001u
#define SIGDN_DESKTOPABSOLUTEEDITING 0x8004c000u
#define SIGDN_FILESYSPATH 0x80058000u
#define SIGDN_URL 0x80068000u
#define SIGDN_PARENTRELATIVEFORADDRESSBAR 0x8007c001u
#define SIGDN_PARENTRELATIVE 0x80080001u
#define STRRET_WSTR 0
#define TRACE(...)
#define FIXME(...)
#define IShellFolder_GetDisplayNameOf(...) E_NOTIMPL
#define StrRetToStrW(...) E_NOTIMPL
#define UrlCreateFromPathW(...) E_NOTIMPL
#define IShellFolder_Release(folder) (++(folder)->Releases)
#define SHBindToParent(pidl, iid, obj, child) BindParent(pidl, obj, child)

static IShellFolder Parent;
static WCHAR Buffer[MAX_PATH];
static unsigned int Allocations, Lookups, Frees;
static int FailBind, FailAlloc, Live;

static HRESULT BindParent(PCIDLIST_ABSOLUTE Pidl, void **Object, LPCITEMIDLIST *Child)
{
    if (FailBind)
        return E_FAIL;
    *Object = &Parent;
    *Child = Pidl;
    return S_OK;
}

static void *CoTaskMemAlloc(size_t Bytes)
{
    ++Allocations;
    HOST_CHECK(Bytes == sizeof(Buffer));
    HOST_CHECK(!Live);
    Live = !FailAlloc;
    return Live ? Buffer : NULL;
}

static void CoTaskMemFree(void *Pointer)
{
    if (!Pointer)
        return;
    HOST_CHECK(Live);
    HOST_CHECK(Pointer == Buffer);
    ++Frees;
    Live = 0;
}

static int SHGetPathFromIDListW(PCIDLIST_ABSOLUTE Pidl, PWSTR Name)
{
    ++Lookups;
    if (!Name)
        return 0;
    HOST_CHECK(Pidl == &Parent);
    HOST_CHECK(Name == Buffer && Live);
    Name[0] = 'X';
    Name[1] = 0;
    return 1;
}

#include "pidl_oom.inc"

static void CheckName(int BindError, int AllocError, HRESULT Expected)
{
    WCHAR Sentinel = 0;
    PWSTR Name = &Sentinel;
    HRESULT Result;

    FailBind = BindError;
    FailAlloc = AllocError;
    Parent.Releases = Allocations = Lookups = Frees = 0;
    Result = SHGetNameFromIDList(&Parent, SIGDN_FILESYSPATH, &Name);
    HOST_CHECK(Result == Expected);
    HOST_CHECK(Parent.Releases == (BindError ? 0u : 1u));
    HOST_CHECK(Allocations == (BindError ? 0u : 1u));
    HOST_CHECK(Lookups == (BindError || AllocError ? 0u : 1u));
    HOST_CHECK(Frees == 0);
    if (SUCCEEDED(Expected))
    {
        HOST_CHECK(Name == Buffer && Live);
        HOST_CHECK(Buffer[0] == 'X' && Buffer[1] == 0);
        CoTaskMemFree(Name);
        HOST_CHECK(Frees == 1);
    }
    else
    {
        HOST_CHECK(Name == NULL);
    }
    HOST_CHECK(!Live);
}

int main(void)
{
    CheckName(1, 0, E_FAIL);
    CheckName(0, 1, E_OUTOFMEMORY);
    CheckName(0, 0, S_OK);
    return HOST_CHECK_DONE();
}
