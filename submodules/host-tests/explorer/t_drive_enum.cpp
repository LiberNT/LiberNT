/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The drives of This PC are listed once each, and a failed allocation leaves nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostshell.h"
#include "dll/win32/shell32/CEnumIDListBase.cpp"
/* Both files name the same debug channel */
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Channel)
#include "dll/win32/windows.storage/folders/CDrivesFolder.cpp"

static UINT FailAt, Attempts;
static LONG Blocks;

static LPITEMIDLIST NewItem(WCHAR Letter)
{
    LPITEMIDLIST Item = (LPITEMIDLIST)SHAlloc(8);

    if (Item)
    {
        ZeroMemory(Item, 8);
        Item->mkid.cb = 4;
        Item->mkid.abID[0] = (BYTE)Letter;
    }
    return Item;
}

extern "C"
{
LPVOID WINAPI SHAlloc(SIZE_T Size)
{
    if (++Attempts == FailAt)
        return NULL;
    Blocks++;
    return malloc(Size);
}

void WINAPI SHFree(LPVOID Memory)
{
    if (Memory)
        Blocks--;
    free(Memory);
}

void WINAPI ILFree(LPITEMIDLIST Item) { SHFree(Item); }
void WINAPI CoTaskMemFree(LPVOID Memory) { SHFree(Memory); }
LPITEMIDLIST _ILCreateDrive(LPCWSTR Name) { return NewItem(Name[0]); }
DWORD WINAPI GetLogicalDrives(void) { return 1 | 2 | 4 | 1 << 25; }
DWORD WINAPI SHRestricted(RESTRICTIONS Policy) { return Policy == REST_NODRIVES ? 2 : 0; }
UINT WINAPI GetDriveTypeW(LPCWSTR Name) { return Name[0] == 'C' ? DRIVE_FIXED : DRIVE_REMOVABLE; }
LONG WINAPI RegOpenKeyExW(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY) { return ERROR_FILE_NOT_FOUND; }

LONG WINAPI RegGetValueW(HKEY, LPCWSTR, LPCWSTR Name, DWORD, LPDWORD, PVOID Data, LPDWORD)
{
    HOST_CHECK(!lstrcmpW(Name, L"ThisPCPolicy"));
    lstrcpyW((LPWSTR)Data, L"Hide");
    return ERROR_SUCCESS;
}
}

struct CRegistryItems : CEnumIDListBase
{
    UINT Left;

    STDMETHODIMP Next(ULONG, LPITEMIDLIST *Item, ULONG *Fetched) override
    {
        *Item = Left ? NewItem('R') : NULL;
        Left = 0;
        *Fetched = *Item != NULL;
        return *Item ? S_OK : S_FALSE;
    }
};

static void CheckEnumeration(UINT Failure, DWORD Flags, HRESULT Expected, const char *Letters)
{
    FailAt = Failure;
    Attempts = 0;
    {
        CComObjectNoLock<CDrivesFolder> Folder;
        CComObjectNoLock<CRegistryItems> Registry;
        CComObjectNoLock<CDrivesFolderEnum> List;
        ENUMLIST *Item, *Last = NULL;

        Folder.m_bHideNonRemovableDrives = TRUE;
        Registry.Left = 1;
        HOST_CHECK(List.Initialize(NULL, Flags, &Registry, &Folder) == Expected);
        HOST_CHECK(Registry.Left == (Expected != S_OK));
        HOST_CHECK(List.mpCurrent == List.mpFirst);
        for (Item = List.mpFirst; Item && *Letters && Item->pidl->mkid.abID[0] == *Letters; Item = Item->pNext, Letters++)
            Last = Item;
        HOST_CHECK_MSG(!*Letters && !Item, "failure %u, flags %#x", Failure, Flags);
        HOST_CHECK(List.mpLast == Last);
    }
    HOST_CHECK_MSG(Blocks == 0, "failure %u: %d blocks left", Failure, Blocks);
}

int main()
{
    static const char *const Partial[] = { "", "", "A", "A" };
    UINT Failure;

    CheckEnumeration(0, 0, S_OK, "R");
    CheckEnumeration(0, SHCONTF_FOLDERS, S_OK, "AZR");
    for (Failure = 1; Failure <= 4; Failure++)
        CheckEnumeration(Failure, SHCONTF_FOLDERS, E_OUTOFMEMORY, Partial[Failure - 1]);
    CheckEnumeration(5, SHCONTF_FOLDERS, S_OK, "AZ");
    CheckEnumeration(6, SHCONTF_FOLDERS, S_OK, "AZ");
    return HOST_CHECK_DONE();
}
