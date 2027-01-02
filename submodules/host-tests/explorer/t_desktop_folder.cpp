/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the desktop folder's ownership of its root PIDL and cached path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hostshell.h"
#include "dll/win32/windows.storage/folders/CDesktopFolder.cpp"

enum Failure
{
    None, RootAllocation, UserFolder, SharedFolder, RegistryFolder, PathLookup, PathAllocation
};

static Failure FailAt;
static ITEMIDLIST RootPidl;
static const WCHAR Desktop[] = L"C:\\Users\\Test\\Desktop";
static WCHAR Path[MAX_PATH];
static unsigned int RootFrees, PathFrees;
static bool WrongFree;

HRESULT SHELL32_CoCreateInitSF(LPCITEMIDLIST, const GUID *, int Folder, REFIID, LPVOID *)
{
    return FailAt == (Folder == CSIDL_DESKTOPDIRECTORY ? UserFolder : SharedFolder) ? E_FAIL : S_OK;
}

extern "C"
{
LPITEMIDLIST _ILCreateDesktop(void)
{
    return FailAt == RootAllocation ? NULL : &RootPidl;
}

HRESULT CRegFolder_CreateInstance(PREGFOLDERINITDATA, LPCITEMIDLIST, REFIID, void **)
{
    return FailAt == RegistryFolder ? E_FAIL : S_OK;
}

BOOL WINAPI SHGetSpecialFolderPathW(HWND, LPWSTR Buffer, int, BOOL)
{
    if (FailAt == PathLookup)
        return FALSE;
    lstrcpyW(Buffer, Desktop);
    return TRUE;
}

LPVOID WINAPI SHAlloc(SIZE_T Bytes)
{
    HOST_CHECK(Bytes == sizeof(Desktop));
    return FailAt == PathAllocation ? NULL : Path;
}

void WINAPI SHFree(LPVOID Pointer)
{
    if (Pointer)
    {
        if (Pointer != Path)
            WrongFree = true;
        ++PathFrees;
    }
}

void WINAPI ILFree(LPITEMIDLIST Pidl)
{
    if (Pidl)
    {
        if (Pidl != &RootPidl)
            WrongFree = true;
        ++RootFrees;
    }
}
}

static void CheckFolder(Failure Stage, HRESULT Expected)
{
    FailAt = Stage;
    RootFrees = PathFrees = 0;
    WrongFree = false;
    Path[0] = 0;
    {
        CComObjectNoLock<CDesktopFolder> Folder;
        HOST_CHECK(!Folder.pidlRoot && !Folder.sPathTarget);
        HRESULT Result = Folder.FinalConstruct();
        HOST_CHECK(Result == Expected);
        HOST_CHECK(Folder.pidlRoot == (Stage == RootAllocation ? NULL : &RootPidl));
        HOST_CHECK(Folder.sPathTarget == (Stage == None ? Path : NULL));
        if (Stage == None)
            HOST_CHECK(!lstrcmpW(Path, Desktop));
        HOST_CHECK(!RootFrees && !PathFrees);
    }
    HOST_CHECK(!WrongFree);
    HOST_CHECK_MSG(RootFrees == (Stage != RootAllocation), "stage %d, root freed %u times", Stage, RootFrees);
    HOST_CHECK_MSG(PathFrees == (Stage == None), "stage %d, path freed %u times", Stage, PathFrees);
}

int main()
{
    CheckFolder(None, S_OK);
    CheckFolder(RootAllocation, E_OUTOFMEMORY);
    CheckFolder(UserFolder, E_FAIL);
    CheckFolder(SharedFolder, E_FAIL);
    CheckFolder(RegistryFolder, E_FAIL);
    CheckFolder(PathLookup, E_UNEXPECTED);
    CheckFolder(PathAllocation, E_OUTOFMEMORY);
    return HOST_CHECK_DONE();
}
