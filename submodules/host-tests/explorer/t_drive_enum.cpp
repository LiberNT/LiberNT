/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check drive enumeration and ownership when a PIDL or list allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int BOOL;
typedef int32_t HRESULT;
typedef uint32_t DWORD, UINT;
typedef wchar_t WCHAR, *LPITEMIDLIST, *PIDLIST_RELATIVE;
typedef const WCHAR *PCWSTR;
typedef void *HWND;
struct IEnumIDList {};
template<class T> using CComPtr = T *;
struct KNOWNFOLDERID {} FOLDERID_Desktop, FOLDERID_Documents, FOLDERID_Downloads,
                        FOLDERID_Music, FOLDERID_Pictures, FOLDERID_Videos;
#define WINAPI
#define TRACE(...)
#define TRUE 1
#define FALSE 0
#define S_OK 0
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define SHCONTF_FOLDERS 0x20
#define REST_NODRIVES 0x100
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

static UINT FailAt, Attempts, Appends;
static void *Allocations[4];

static void *SHAlloc(size_t Size)
{
    if (++Attempts == FailAt)
        return NULL;
    if (Attempts > _countof(Allocations))
        abort();
    Allocations[Attempts - 1] = malloc(Size);
    return Allocations[Attempts - 1];
}

static void SHFree(void *Pointer)
{
    for (void *&Block : Allocations)
    {
        if (Block == Pointer && Block)
        {
            free(Block);
            Block = NULL;
            return;
        }
    }
    abort();
}

#define ILFree SHFree

static LPITEMIDLIST _ILCreateDrive(PCWSTR Name)
{
    LPITEMIDLIST Pidl = static_cast<LPITEMIDLIST>(SHAlloc(sizeof(WCHAR)));
    if (Pidl)
        *Pidl = Name[0];
    return Pidl;
}

static DWORD GetLogicalDrives() { return 1 | 2 | 4 | (1u << 25); }
static DWORD SHRestricted(DWORD Policy) { return Policy == REST_NODRIVES ? 2 : 0; }

struct CDrivesFolder
{
    BOOL ShouldEnumDrive(PCWSTR Name) { return Name[0] != L'C'; }
    UINT GetDelegateCount() { return 0; }
    HRESULT EnumDelegates(HWND, DWORD, IEnumIDList **, UINT) { abort(); }
};

#include "enum_node.inc"

struct CEnumIDListBase
{
    ENUMLIST *mpFirst, *mpLast, *mpCurrent;
    CEnumIDListBase();
    ~CEnumIDListBase();
    BOOL AddToEnumList(LPITEMIDLIST Pidl);
    BOOL DeleteList();
};

#include "enum_list.inc"

struct CDrivesFolderEnum : CEnumIDListBase
{
    BOOL IsShownInThisPC(PCWSTR) { return FALSE; }
    void AddKnownFolder(HWND, CDrivesFolder *, const KNOWNFOLDERID &) { abort(); }
    void AppendItemsFromEnumerator(IEnumIDList *) { ++Appends; }
#include "drive_init.inc"
};

static void CheckEnumeration(UINT Failure, DWORD Flags, PCWSTR Expected)
{
    FailAt = Failure;
    Attempts = Appends = 0;
    {
        CDrivesFolder Folder;
        CDrivesFolderEnum List;
        HRESULT Result = List.Initialize(NULL, Flags, NULL, &Folder);
        HOST_CHECK(Result == (Failure ? E_OUTOFMEMORY : S_OK));
        HOST_CHECK(Attempts == (Failure ? Failure : Flags ? 4u : 0u));
        HOST_CHECK(Appends == (Failure ? 0u : 1u));
        HOST_CHECK(List.mpCurrent == List.mpFirst);
        ENUMLIST *Item = List.mpFirst, *Last = NULL;
        while (*Expected && Item && *Item->pidl == *Expected)
        {
            Last = Item;
            Item = Item->pNext;
            ++Expected;
        }
        HOST_CHECK(!*Expected && !Item);
        HOST_CHECK(List.mpLast == Last);
    }
    for (void *&Block : Allocations)
    {
        HOST_CHECK(Block == NULL);
        free(Block);
        Block = NULL;
    }
}

int main()
{
    CheckEnumeration(0, 0, L"");
    for (UINT Failure = 1; Failure <= 4; ++Failure)
    {
        CheckEnumeration(Failure, SHCONTF_FOLDERS, Failure <= 2 ? L"" : L"A");
        CheckEnumeration(0, SHCONTF_FOLDERS, L"AZ");
    }
    return HOST_CHECK_DONE();
}
