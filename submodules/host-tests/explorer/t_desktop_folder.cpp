/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the desktop folder's ownership of its root PIDL and cached path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <wchar.h>
#include "hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef int32_t HRESULT;
typedef wchar_t WCHAR, *LPWSTR;
typedef uint16_t *LPITEMIDLIST;
struct IShellFolder {};
struct REGFOLDERINITDATA { IShellFolder *Outer; const int *Info; };
static const int g_RegFolderInfo = 0;

#define WINAPI
#define MAX_PATH 260
#define CSIDL_DESKTOPDIRECTORY 0x0010
#define CSIDL_COMMON_DESKTOPDIRECTORY 0x0019
#define S_OK 0
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define E_FAIL ((HRESULT)0x80004005)
#define E_UNEXPECTED ((HRESULT)0x8000ffff)
#define FAILED_UNEXPECTEDLY(hr) ((hr) < 0)

enum Failure
{
    None, RootAllocation, UserFolder, SharedFolder, RegistryFolder, PathLookup, PathAllocation
};

static Failure FailAt;
static uint16_t Root;
static const WCHAR Desktop[] = L"C:\\Users\\Test\\Desktop";
static WCHAR Path[MAX_PATH];
static unsigned int RootFrees, PathFrees;
static bool WrongFree;

#define _ILCreateDesktop() (FailAt == RootAllocation ? NULL : &Root)
#define SHELL32_CoCreateInitSF(pidl, clsid, folder, ...) \
    (FailAt == (folder == CSIDL_DESKTOPDIRECTORY ? UserFolder : SharedFolder) ? E_FAIL : S_OK)
#define CRegFolder_CreateInstance(init, pidl, ...) ((void)(init), FailAt == RegistryFolder ? E_FAIL : S_OK)
#define SHGetSpecialFolderPathW(hwnd, path, ...) (FailAt != PathLookup && wcscpy(path, Desktop))

static void *SHAlloc(size_t Bytes)
{
    HOST_CHECK(Bytes == sizeof(Desktop));
    return FailAt == PathAllocation ? NULL : Path;
}

void SHFree(void *Pointer)
{
    if (Pointer)
    {
        if (Pointer != Path)
            WrongFree = true;
        ++PathFrees;
    }
}

void ILFree(LPITEMIDLIST Pidl)
{
    if (Pidl)
    {
        if (Pidl != &Root)
            WrongFree = true;
        ++RootFrees;
    }
}

struct CDesktopFolder : IShellFolder
{
    LPWSTR sPathTarget;
    LPITEMIDLIST pidlRoot;

    CDesktopFolder();
    ~CDesktopFolder();
    HRESULT WINAPI FinalConstruct();
};

#include "desktop_folder.inc"

static void CheckFolder(Failure Stage, HRESULT Expected)
{
    FailAt = Stage;
    RootFrees = PathFrees = 0;
    WrongFree = false;
    Path[0] = 0;
    {
        CDesktopFolder Folder;
        HOST_CHECK(!Folder.pidlRoot && !Folder.sPathTarget);
        HRESULT Result = Folder.FinalConstruct();
        HOST_CHECK(Result == Expected);
        HOST_CHECK(Folder.pidlRoot == (Stage == RootAllocation ? NULL : &Root));
        HOST_CHECK(Folder.sPathTarget == (Stage == None ? Path : NULL));
        if (Stage == None)
            HOST_CHECK(!wcscmp(Path, Desktop));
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
