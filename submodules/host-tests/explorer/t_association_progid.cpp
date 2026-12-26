/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the temporary ProgID subkey lifetime in CQueryAssociations::Init
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <wchar.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

namespace
{
typedef int32_t BOOL, LONG, HRESULT;
typedef uint32_t DWORD, ASSOCF;
typedef wchar_t WCHAR;
typedef const WCHAR *LPCWSTR;
typedef void *HWND;
const HRESULT S_OK = 0;
const HRESULT E_INVALIDARG = (HRESULT)0x80070057;
const HRESULT E_FAIL = (HRESULT)0x80004005;
const HRESULT E_OUTOFMEMORY = (HRESULT)0x8007000e;

#define TRUE 1
#define FALSE 0
#define STDMETHODCALLTYPE
#define TRACE(...)
#define FIXME(...)
#define FAILED(hr) ((hr) < 0)
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define HKEY_CLASSES_ROOT (&Root)
#define ASSOCF_INIT_BYEXENAME 0x00000002
#define ASSOCF_IS_PROTOCOL 0x00001000
#define MAX_PATH 260
#define StringCchPrintfW(...) E_INVALIDARG
#define StrChrW wcschr
#define PathFindExtensionW(path) wcsrchr(path, L'.')
#define HCR_GetUserChoiceProgIdW(...) FALSE
#define HCR_GetUrlUserChoiceProgIdW(...) FALSE
#define RegOpenKeyExW(root, name, opt, access, key) OpenKey(root, name, key)
#define HeapFree(heap, flags, ptr) Free(ptr)

struct Key
{
    unsigned int Closes;
};
typedef Key *HKEY;
static Key Root, Source, ProgIdKey, Target;
static WCHAR ProgId[] = L"Test.Reader";
static bool MissingKey;
static HRESULT ReadStatus;
static unsigned int Opens, Reads, Frees;

static LONG OpenKey(HKEY Parent, LPCWSTR Name, HKEY *Result)
{
    if (!Parent || Parent->Closes || !Name)
        abort();
    if (Parent == &Root && *Name == L'{')
        *Result = &Source;
    else if (Parent == &Source && !wcscmp(Name, L"ProgID"))
    {
        if (MissingKey)
            return ERROR_FILE_NOT_FOUND;
        *Result = &ProgIdKey;
    }
    else if (Parent == &Root && !wcscmp(Name, ProgId))
        *Result = &Target;
    else
        abort();
    ++Opens;
    return ERROR_SUCCESS;
}

static void RegCloseKey(HKEY Handle)
{
    if (Handle)
        ++Handle->Closes;
}

static void Free(void *Data)
{
    if (Data != ProgId)
        abort();
    ++Frees;
}

class CQueryAssociations
{
    HKEY hkeySource, hkeyProgID;
    BOOL bByExeName, bUserChoice;
    void CloseKeys();

    HRESULT GetValue(HKEY Handle, LPCWSTR Name, void **Data, DWORD *)
    {
        if (Handle != &ProgIdKey || Handle->Closes || Name)
            abort();
        ++Reads;
        if (FAILED(ReadStatus))
            return ReadStatus;
        *Data = ProgId;
        return S_OK;
    }

public:
    CQueryAssociations();
    HRESULT Init(ASSOCF, LPCWSTR, HKEY, HWND);
};

#include "association_progid.inc"

static void CheckProgId(bool Missing, HRESULT Status)
{
    CQueryAssociations Query;
    bool Resolved = !Missing && Status == S_OK;
    Source.Closes = ProgIdKey.Closes = Target.Closes = 0;
    Opens = Reads = Frees = 0;
    MissingKey = Missing;
    ReadStatus = Status;

    HOST_CHECK(Query.Init(0, L"{00000000-0000-0000-0000-000000000001}", NULL, NULL) == S_OK);
    HOST_CHECK(Opens == (Missing ? 1u : Resolved ? 3u : 2u));
    HOST_CHECK(Reads == (Missing ? 0u : 1u));
    HOST_CHECK_MSG(ProgIdKey.Closes == (Missing ? 0u : 1u), "missing %d, status %#x, closes %u",
                   Missing, (unsigned int)Status, ProgIdKey.Closes);
    HOST_CHECK(Source.Closes == 0);
    HOST_CHECK(Target.Closes == 0);
    HOST_CHECK(Frees == (Resolved ? 1u : 0u));

    unsigned int Closed = ProgIdKey.Closes;
    HOST_CHECK(Query.Init(0, L"", NULL, NULL) == E_INVALIDARG);
    HOST_CHECK(Source.Closes == 1);
    HOST_CHECK(Target.Closes == (Resolved ? 1u : 0u));
    HOST_CHECK(ProgIdKey.Closes == Closed);
    HOST_CHECK(Root.Closes == 0);
}
}

int main()
{
    CheckProgId(true, S_OK);
    CheckProgId(false, E_FAIL);
    CheckProgId(false, E_OUTOFMEMORY);
    CheckProgId(false, S_OK);
    return HOST_CHECK_DONE();
}
