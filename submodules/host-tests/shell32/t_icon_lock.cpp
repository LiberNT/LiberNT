/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nobody waits for the file of another one's icon
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _PRECOMP_H__
#include <stdarg.h>
#include <wctype.h>
#define _tcslen wcslen
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define ASSERT(Condition) HOST_CHECK(Condition)
#include <hostcheck.h>
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <strsafe.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlsimpcoll.h>
#include <comctl32_undoc.h>
#include <shlobj_undoc.h>
#include <shlwapi_undoc.h>
#include <undocshell.h>
#include <shellutils.h>
#include <wine/debug.h>
#include "dll/win32/shell32/wine/pidl.h"
#include "dll/win32/shell32/debughlp.h"
#include "dll/win32/shell32/wine/shell32_main.h"
#include "dll/win32/shell32/shresdef.h"

static size_t HostLength(const WCHAR *String)
{
    size_t Length = 0;

    while (String[Length])
        Length++;
    return Length;
}

static int HostCompare(const WCHAR *First, const WCHAR *Second)
{
    while (*First && *First == *Second)
        First++, Second++;
    return *First - *Second;
}

#define wcslen HostLength
#define wcscmp HostCompare
#define _wcsicmp HostCompare
#define wcscpy(Target, Source) memcpy(Target, Source, (HostLength(Source) + 1) * sizeof(WCHAR))
#define _wtoi(String) 0
#include "dll/win32/shell32/iconcache.cpp"

#define SMALL_LIST ((HIMAGELIST)1)
#define BIG_LIST ((HIMAGELIST)2)
#define JUMBO_LIST ((HIMAGELIST)3)

static LONG Locked, Reads, ReadsLocked, Icons, Images[4], Entries;
static PVOID Pointers[16];
static INT RacingIndex = -2;
static BOOL Race, Missing;

static const WCHAR Location[] = L"file:///C:/test.ico";
static DWORD Stamp;
static INT Replacements;
static BOOL Update;

extern "C"
{
BOOL WINAPI UrlIsW(LPCWSTR Url, URLIS Type) { return Type == URLIS_FILEURL && !wcscmp(Url, Location); }
BOOL WINAPI PathIsRelativeW(LPCWSTR Path) { return FALSE; }
HRESULT WINAPI PathCreateFromUrlW(LPCWSTR Url, LPWSTR Path, DWORD *Length, DWORD Flags)
{
    wcscpy(Path, L"C:\\test.ico");
    *Length = wcslen(Path);
    return S_OK;
}

BOOL WINAPI GetFileAttributesExW(LPCWSTR File, GET_FILEEX_INFO_LEVELS Level, LPVOID Data)
{
    HOST_CHECK(!Locked);
    ((WIN32_FILE_ATTRIBUTE_DATA *)Data)->ftLastWriteTime = {Stamp, 0};
    return TRUE;
}

LONG WINAPI CompareFileTime(const FILETIME *First, const FILETIME *Second)
{
    return First->dwLowDateTime - Second->dwLowDateTime;
}
}

class IconHandler : public IExtractIconW
{
public:
    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP GetIconLocation(UINT, LPWSTR, UINT, INT *, UINT *) override { return E_NOTIMPL; }
    STDMETHODIMP Extract(LPCWSTR Url, UINT Index, HICON *Large, HICON *, UINT Size) override
    {
        HOST_CHECK(!Locked && !wcscmp(Url, Location) && !Index);
        Reads++;
        if (Missing)
            return S_FALSE;

        Icons++;
        *Large = (HICON)(ULONG_PTR)LOWORD(Size);
        if (Update && LOWORD(Size) == 256)
        {
            Update = FALSE;
            Stamp++;
            RacingIndex = SIC_GetHandlerIconIndex(this, Url, Index, GIL_NOTFILENAME, 0);
        }
        return S_OK;
    }
};

extern "C"
{
WINBASEAPI VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { Locked++; }
WINBASEAPI VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { HOST_CHECK(Locked > 0); Locked--; }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
WINBASEAPI LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return calloc(1, Size); }
WINBASEAPI BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }
LPVOID WINAPI SHAlloc(SIZE_T Size) { return calloc(1, Size); }
void WINAPI SHFree(LPVOID Memory) { free(Memory); }
BOOL WINAPI PathIsNetworkPathW(LPCWSTR Path) { return Path[0] == L'\\' && Path[1] == L'\\'; }
BOOL SHELL32_UsesClassicIcons(void) { return FALSE; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...) { return 0; }
const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
WINBASEAPI int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return HostCompare(First, Second); }

WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Size, LPWSTR Buffer, LPWSTR *Part)
{
    wcscpy(Buffer, Name);
    return wcslen(Name);
}

/* The file of an icon. While it is read, another thread may want the same one */
WINUSERAPI UINT WINAPI PrivateExtractIconsW(LPCWSTR File, int Index, int Width, int Height, HICON *Icon, UINT *Id,
                                            UINT Count, UINT Flags)
{
    Reads++;
    ReadsLocked += Locked != 0;
    if (Race && !Locked)
    {
        Race = FALSE;
        RacingIndex = SIC_GetIconIndex(File, Index, 0);
    }
    if (Missing)
        return 0;
    Icons++;
    *Icon = (HICON)(ULONG_PTR)Width;
    return 1;
}

WINUSERAPI BOOL WINAPI DestroyIcon(HICON Icon) { HOST_CHECK(Icon != NULL); Icons--; return TRUE; }
WINUSERAPI HICON WINAPI CopyIcon(HICON Icon) { HOST_CHECK(Icon != NULL); Icons++; return Icon; }
WINUSERAPI HANDLE WINAPI CopyImage(HANDLE Image, UINT Type, int Width, int Height, UINT Flags) { Icons++; return (HANDLE)(ULONG_PTR)Width; }

int WINAPI ImageList_ReplaceIcon(HIMAGELIST List, int Index, HICON Icon)
{
    static const INT Sizes[] = { 0, 16, 32, 256 };

    HOST_CHECK((ULONG_PTR)Icon == (ULONG_PTR)Sizes[(ULONG_PTR)List]);
    if (Index >= 0)
    {
        HOST_CHECK(Index < Images[(ULONG_PTR)List]);
        Replacements++;
        return Index;
    }
    return Images[(ULONG_PTR)List]++;
}
BOOL WINAPI ImageList_Remove(HIMAGELIST List, int Index) { Images[(ULONG_PTR)List]--; return TRUE; }
BOOL WINAPI ImageList_GetIconSize(HIMAGELIST List, int *Width, int *Height)
{
    *Width = *Height = List == SMALL_LIST ? 16 : List == BIG_LIST ? 32 : 256;
    return TRUE;
}

PVOID WINAPI DPA_GetPtr(HDPA Array, INT_PTR Index) { return Index < Entries ? Pointers[Index] : NULL; }
INT WINAPI DPA_Search(HDPA Array, PVOID Find, INT Start, PFNDPACOMPARE Compare, LPARAM Param, UINT Options)
{
    for (INT i = 0; i < Entries; i++)
    {
        if (!Compare(Find, Pointers[i], Param))
            return i;
    }
    return (Options & DPAS_INSERTAFTER) ? Entries : -1;
}
INT WINAPI DPA_InsertPtr(HDPA Array, INT Index, PVOID Pointer)
{
    HOST_CHECK(Index == Entries && Locked);
    Pointers[Entries++] = Pointer;
    return Index;
}
PVOID WINAPI DPA_DeletePtr(HDPA Array, INT Index) { Entries--; return Pointers[Index]; }
}

static void CheckLists(LONG Count)
{
    HOST_CHECK(Images[1] == Count && Images[2] == Count && Images[3] == Count && Entries == Count);
}

int main(void)
{
    INT First, Second;

    s_IconCacheState = SicReady;
    ShellSmallIconSize = 16;
    ShellLargeIconSize = 32;
    ShellSmallIconList = SMALL_LIST;
    ShellBigIconList = BIG_LIST;
    ShellJumboIconList = JUMBO_LIST;
    Pointers[0] = NULL;

    First = SIC_GetIconIndex(L"C:\\one.exe", 0, 0);
    HOST_CHECK(First == 0 && Reads == 3);
    HOST_CHECK_MSG(!ReadsLocked, "%d of %d sizes were read while everybody waited", ReadsLocked, Reads);
    HOST_CHECK(!Icons && !Locked);
    CheckLists(1);

    /* Known icons are not read again */
    Reads = 0;
    HOST_CHECK(SIC_GetIconIndex(L"C:\\one.exe", 0, 0) == First && !Reads);

    /* Two that want the same icon at the same time get the same image */
    ReadsLocked = 0;
    Race = TRUE;
    Second = SIC_GetIconIndex(L"C:\\two.exe", 3, 0);
    HOST_CHECK_MSG(Second == 1 && (Race || RacingIndex == Second), "one got image %d, the other %d", Second, RacingIndex);
    HOST_CHECK(!ReadsLocked && !Icons && !Locked);
    CheckLists(2);
    Race = FALSE;

    /* A file without the icon fails after one read */
    Reads = 0;
    Missing = TRUE;
    HOST_CHECK(SIC_GetIconIndex(L"C:\\none.exe", 0, 0) == INVALID_INDEX);
    HOST_CHECK(Reads == 1 && !ReadsLocked && !Icons && !Locked);
    CheckLists(2);

    IconHandler Handler;
    Reads = 0;
    HOST_CHECK(SIC_GetHandlerIconIndex(&Handler, Location, 0, GIL_NOTFILENAME, 0) == INVALID_INDEX);
    HOST_CHECK(Reads == 1 && !Icons && !Locked);
    CheckLists(2);

    Missing = FALSE;
    Stamp = 1;
    Update = TRUE;
    Reads = 0;
    INT Third = SIC_GetHandlerIconIndex(&Handler, Location, 0, GIL_NOTFILENAME, 0);
    HOST_CHECK(Third == 2 && RacingIndex == Third);
    HOST_CHECK(Reads == 6 && !Replacements && !Icons && !Locked);
    CheckLists(3);
    Reads = 0;
    HOST_CHECK(SIC_GetHandlerIconIndex(&Handler, Location, 0, GIL_NOTFILENAME, 0) == Third);
    HOST_CHECK(!Reads && !Replacements);

    Stamp++;
    Reads = Replacements = 0;
    HOST_CHECK(SIC_GetHandlerIconIndex(&Handler, Location, 0, GIL_NOTFILENAME, 0) == Third);
    HOST_CHECK(Reads == 3 && Replacements == 3 && !Icons && !Locked);
    CheckLists(3);
    return HOST_CHECK_DONE();
}
