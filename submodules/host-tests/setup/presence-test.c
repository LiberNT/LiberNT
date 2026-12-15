/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise production component detection with the shipped catalog
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>

typedef int BOOL;
typedef int32_t HRESULT, LSTATUS;
typedef uint32_t DWORD;
typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef void *HINF;
typedef void *HKEY;
typedef int INFCONTEXT;
typedef unsigned char *PBYTE;

#define _In_
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define FAILED(hr) ((hr) < 0)
#define INVALID_FILE_ATTRIBUTES UINT32_MAX
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define KEY_QUERY_VALUE 1
#define KEY_WOW64_64KEY 0x100
#define KEY_WOW64_32KEY 0x200
#define REG_DWORD 4
#define REG_SZ 1
#define HKEY_LOCAL_MACHINE ((void *)1)
#define RRF_RT_REG_DWORD 0x10
#define RRF_SUBKEY_WOW6464KEY KEY_WOW64_64KEY
#define RRF_SUBKEY_WOW6432KEY KEY_WOW64_32KEY
#define SetupFindFirstLineW(inf, section, key, context) ((void)(inf), (void)(section), (void)(key), (void)(context), FALSE)
#define SetupGetStringFieldW(context, field, value, count, needed) ((void)(context), (void)(field), (void)(value), (void)(count), (void)(needed), FALSE)
#define RegGetValueW(root, path, value, flags, type, data, size) ((void)(root), (void)(path), (void)(value), (void)(flags), (void)(type), (void)(data), (void)(size), ERROR_FILE_NOT_FOUND)
#define DPRINT1(...) ((void)++Diagnostics)

static const struct
{
    PCWSTR Section, Runtime;
} Catalog[] = {
#include "presence-catalog.inc"
};
static const WCHAR Prefix[] = L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\";
static LSTATUS RegistryStatus[2];
static LSTATUS QueryStatus[2];
static DWORD RegistryValue[2], RegistrySize[2], RegistryType[2];
static unsigned Diagnostics, Queries, Failures, OpenKeys;
static PCWSTR ExpectedRuntime;
static BOOL FilePresent;

static BOOL GetInfString(HINF Inf, PCWSTR Section, PCWSTR Key, PWSTR Value, DWORD Count)
{
    PCWSTR Text = NULL;
    unsigned Index;
    (void)Inf;
    if (wcscmp(Key, L"DetectVCRuntime") == 0)
    {
        for (Index = 0; Index < ARRAYSIZE(Catalog); ++Index)
            if (wcscmp(Section, Catalog[Index].Section) == 0 && Catalog[Index].Runtime[0])
                Text = Catalog[Index].Runtime;
    }
    else if (wcscmp(Section, L"FileComponent") == 0 && wcscmp(Key, L"Detect") == 0)
        Text = L"C:\\Windows\\component.dll";
    if (!Text)
        return FALSE;
    assert(wcslen(Text) < Count);
    wcscpy(Value, Text);
    return TRUE;
}

static HRESULT StringCchPrintfW(PWSTR Text, size_t Count, PCWSTR Format, ...)
{
    PCWSTR Runtime;
    va_list Args;
    assert(wcscmp(Format, L"SOFTWARE\\Microsoft\\VisualStudio\\14.0\\VC\\Runtimes\\%s") == 0);
    va_start(Args, Format);
    Runtime = va_arg(Args, PCWSTR);
    assert(swprintf(Text, Count, L"%ls%ls", Prefix, Runtime) > 0);
    va_end(Args);
    return 0;
}

static LSTATUS RegOpenKeyExW(HKEY Root, PCWSTR Key, DWORD Options, DWORD Access, HKEY *Result)
{
    WCHAR Expected[MAX_PATH];
    unsigned View = (Access & KEY_WOW64_32KEY) != 0;
    assert(Root == HKEY_LOCAL_MACHINE && Options == 0);
    assert(Access == (KEY_QUERY_VALUE | (View ? KEY_WOW64_32KEY : KEY_WOW64_64KEY)));
    assert(swprintf(Expected, ARRAYSIZE(Expected), L"%ls%ls", Prefix, ExpectedRuntime) > 0);
    assert(wcscmp(Key, Expected) == 0);
    ++Queries;
    if (RegistryStatus[View] == ERROR_SUCCESS)
    {
        *Result = &RegistryStatus[View];
        ++OpenKeys;
    }
    return RegistryStatus[View];
}

static LSTATUS RegQueryValueExW(HKEY Key, PCWSTR Name, DWORD *Reserved,
                                DWORD *Type, PBYTE Data, DWORD *Size)
{
    unsigned View = Key == &RegistryStatus[1];
    assert(Key == &RegistryStatus[View] && OpenKeys == 1);
    assert(wcscmp(Name, L"Installed") == 0 && Reserved == NULL);
    assert(*Size == sizeof(DWORD));
    if (QueryStatus[View] != ERROR_SUCCESS)
        return QueryStatus[View];
    *(DWORD *)Data = RegistryValue[View];
    *Size = RegistrySize[View];
    *Type = RegistryType[View];
    return ERROR_SUCCESS;
}

static LSTATUS RegCloseKey(HKEY Key)
{
    assert((Key == &RegistryStatus[0] || Key == &RegistryStatus[1]) && OpenKeys == 1);
    --OpenKeys;
    return ERROR_SUCCESS;
}

static DWORD GetFileAttributesW(PCWSTR Path)
{
    assert(wcscmp(Path, L"C:\\Windows\\component.dll") == 0);
    return FilePresent ? 0 : INVALID_FILE_ATTRIBUTES;
}

#include "download-under-test.inc"

static void Reset(void)
{
    RegistryStatus[0] = RegistryStatus[1] = ERROR_FILE_NOT_FOUND;
    QueryStatus[0] = QueryStatus[1] = ERROR_SUCCESS;
    RegistryValue[0] = RegistryValue[1] = 0;
    RegistrySize[0] = RegistrySize[1] = sizeof(DWORD);
    RegistryType[0] = RegistryType[1] = REG_DWORD;
    Queries = Diagnostics = 0;
}

static void Check(BOOL Condition, const char *Message)
{
    assert(OpenKeys == 0);
    if (!Condition)
    {
        fprintf(stderr, "%s\n", Message);
        ++Failures;
    }
}

int main(void)
{
    const PCWSTR Architectures[] = {L"arm64", L"x64", L"x86"};
    unsigned Index, View;
    for (Index = 0; Index < ARRAYSIZE(Catalog); ++Index)
    {
        ExpectedRuntime = Architectures[Index];
        for (View = 0; View < 2; ++View)
        {
            Reset();
            RegistryStatus[View] = ERROR_SUCCESS;
            RegistryValue[View] = 1;
            Check(IsOobeAppPresent(NULL, Catalog[Index].Section),
                  "Installed VC runtime reported absent");
        }
        Reset();
        RegistryStatus[0] = ERROR_PATH_NOT_FOUND;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section) && !Diagnostics,
              "Missing runtime should be absent without an error");
        RegistryStatus[0] = ERROR_SUCCESS;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section),
              "Uninstalled runtime reported present");
        RegistryValue[0] = 1;
        RegistrySize[0] = 1;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section),
              "Malformed installed DWORD accepted");
        Reset();
        RegistryStatus[0] = ERROR_SUCCESS;
        RegistryValue[0] = 1;
        RegistryType[0] = REG_SZ;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section) && Diagnostics,
              "Wrong registry type should be rejected and logged");
        Reset();
        RegistryStatus[0] = ERROR_ACCESS_DENIED;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section) && Diagnostics,
              "Registry access error should be logged");
        Reset();
        RegistryStatus[0] = ERROR_SUCCESS;
        QueryStatus[0] = ERROR_FILE_NOT_FOUND;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section) && !Diagnostics,
              "Missing Installed flag should be absent without leaking a key");
        QueryStatus[0] = ERROR_ACCESS_DENIED;
        Check(!IsOobeAppPresent(NULL, Catalog[Index].Section) && Diagnostics,
              "Value query error should be logged without leaking a key");
    }
    Reset();
    FilePresent = TRUE;
    Check(IsOobeAppPresent(NULL, L"FileComponent") && !Queries, "File detection regressed");
    FilePresent = FALSE;
    Check(!IsOobeAppPresent(NULL, L"FileComponent"), "Missing file reported present");
    Check(!IsOobeAppPresent(NULL, L"UnknownComponent"), "Unconfigured component reported present");
    return Failures != 0;
}
