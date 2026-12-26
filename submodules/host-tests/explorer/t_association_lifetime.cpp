/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of registry handles retained by CQueryAssociations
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

#define TRUE 1
#define FALSE 0
#define STDMETHODCALLTYPE
#define TRACE(...)
#define FIXME(...)
#define FAILED(hr) ((hr) < 0)
#define ERROR_SUCCESS 0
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
    bool HasValue;
};
typedef Key *HKEY;
static Key Root, Caller, Keys[8];
static unsigned int Opens, Frees;
static WCHAR ProgId[] = L"Test.Reader";

static LONG OpenKey(HKEY Parent, LPCWSTR Name, HKEY *Result)
{
    if (Parent != &Root && Parent != &Caller)
        abort();
    if ((Parent == &Caller) != (Name == NULL) || Opens >= sizeof(Keys) / sizeof(Keys[0]))
        abort();
    *Result = &Keys[Opens++];
    (*Result)->HasValue = Name && wcscmp(Name, L".test") == 0;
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

    HRESULT GetValue(HKEY Source, LPCWSTR, void **Data, DWORD *)
    {
        if (!Source || Source->Closes)
            abort();
        if (!Source->HasValue)
            return E_FAIL;
        *Data = ProgId;
        return S_OK;
    }

public:
    CQueryAssociations();
    ~CQueryAssociations();
    HRESULT Init(ASSOCF, LPCWSTR, HKEY, HWND);
};

#include "association_lifetime.inc"

static void CheckKeys()
{
    {
        CQueryAssociations Query;
        HOST_CHECK(Query.Init(0, L"Test.Reader", NULL, NULL) == S_OK);
        HOST_CHECK(Opens == 1 && Keys[0].Closes == 0);
        HOST_CHECK(Query.Init(0, L".test", NULL, NULL) == S_OK);
        HOST_CHECK(Keys[0].Closes == 1 && Opens == 3);
        HOST_CHECK(Keys[1].Closes == 0 && Keys[2].Closes == 0);
        HOST_CHECK(Frees == 1);
    }
    HOST_CHECK(Keys[0].Closes == 1);
    HOST_CHECK(Keys[1].Closes == 1);
    HOST_CHECK(Keys[2].Closes == 1);

    {
        CQueryAssociations Query;
        HOST_CHECK(Query.Init(0, NULL, &Caller, NULL) == S_OK);
        HOST_CHECK(Opens == 4 && Keys[3].Closes == 0);
    }
    HOST_CHECK(Keys[3].Closes == 1);
    HOST_CHECK(Caller.Closes == 0);

    {
        CQueryAssociations Query;
        HOST_CHECK(Query.Init(0, L".missing", NULL, NULL) == S_OK);
        HOST_CHECK(Opens == 5 && Keys[4].Closes == 0);
    }
    HOST_CHECK(Keys[4].Closes == 1);
    HOST_CHECK(Root.Closes == 0);
    HOST_CHECK(Frees == 1);
}
}

int main()
{
    CheckKeys();
    return HOST_CHECK_DONE();
}
