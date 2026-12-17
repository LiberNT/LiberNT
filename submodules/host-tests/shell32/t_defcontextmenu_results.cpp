/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default context menu rejects a failed folder-path conversion before creating a directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <wctype.h>
#include <ctype.h>
#include <type_traits>
#include <limits.h>
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define NOMINMAX
#define _WINSOCKAPI_
#define _WINSOCK2API_

#include <specstrings.h>

#undef __null
#undef NULL
#define NULL 0LL
#ifndef __MINGW_ATTRIB_UNUSED
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#endif
#ifndef __MINGW_ATTRIB_PURE
#define __MINGW_ATTRIB_PURE
#endif

static int HostMemicmp(const void *Left, const void *Right, size_t Count)
{
    const unsigned char *LeftBytes = (const unsigned char *)Left;
    const unsigned char *RightBytes = (const unsigned char *)Right;

    while (Count--)
    {
        int Difference = tolower(*LeftBytes++) - tolower(*RightBytes++);
        if (Difference)
            return Difference;
    }
    return 0;
}

#define _memicmp HostMemicmp
#define _tcslen wcslen
#define _tcscmp wcscmp

inline int HostIntrinsic_InterlockedIncrement(long volatile *Addend)
{
    return __atomic_add_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}

inline int HostIntrinsic_InterlockedDecrement(long volatile *Addend)
{
    return __atomic_sub_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}

static int HostVscwprintf(const wchar_t *, va_list) { return -1; }
static int HostVscprintf(const char *, va_list) { return -1; }
static int HostVswprintf(wchar_t *Buffer, const wchar_t *Format, va_list Arguments)
{
    return _vsnwprintf(Buffer, 0x10000, Format, Arguments);
}

#define _vscwprintf HostVscwprintf
#define _vscprintf HostVscprintf
#define _vswprintf HostVswprintf

template<class Left, class Right>
static constexpr typename std::common_type<Left, Right>::type HostMin(Left A, Right B)
{
    return A < B ? A : B;
}

template<class Left, class Right>
static constexpr typename std::common_type<Left, Right>::type HostMax(Left A, Right B)
{
    return A > B ? A : B;
}

#define min HostMin
#define max HostMax


#define override
#include <intrin.h>
#undef _byteswap_ushort
#undef _byteswap_ulong
#undef _byteswap_uint64

#include "dll/win32/shell32/CDefaultContextMenu.cpp"


extern "C" VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" VOID WINAPI EnterCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" VOID WINAPI LeaveCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR ModuleName, HMODULE *Module)
{
    (void)Flags;
    (void)ModuleName;
    if (Module)
        *Module = (HMODULE)1;
    return TRUE;
}

extern "C" VOID WINAPI OutputDebugStringA(LPCSTR OutputString)
{
    (void)OutputString;
}

extern "C" VOID InitializeSListHead(PSLIST_HEADER ListHead)
{
    (void)ListHead;
}

extern "C" LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD AllocationType, DWORD Protect)
{
    void *Memory;

    (void)Address;
    (void)AllocationType;
    (void)Protect;
    Memory = mmap(NULL, Size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return Memory == MAP_FAILED ? NULL : Memory;
}

extern "C" BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD FreeType)
{
    (void)Address;
    (void)Size;
    (void)FreeType;
    return TRUE;
}


class CTestAtlModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};

static CTestAtlModule g_TestAtlModule;

extern "C" const GUID IID_IUnknown =
    { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };



HINSTANCE shell32_hInstance = (HINSTANCE)1;

static unsigned Checks, Failures;
static BOOL PathFromPidlResult;
static UINT UniqueNameCalls;
static UINT CreateDirectoryCalls;

#define CHECK(e) do { \
    Checks++; \
    if (!(e)) \
    { \
        Failures++; \
        fprintf(stderr, "check failed %s:%d: %s\n", __FILE__, __LINE__, #e); \
    } \
} while (0)

extern "C" BOOL WINAPI SHGetPathFromIDListW(LPCITEMIDLIST Pidl, LPWSTR Path)
{
    (void)Pidl;
    if (PathFromPidlResult)
        wcscpy(Path, L"C:\\Folder");
    return PathFromPidlResult;
}

extern "C" int WINAPI LoadStringW(HINSTANCE Instance, UINT Id, LPWSTR Buffer, int BufferMax)
{
    (void)Instance;
    (void)Id;
    if (BufferMax < 11)
        return 0;
    wcscpy(Buffer, L"New Folder");
    return 10;
}

extern "C" BOOL WINAPI PathYetAnotherMakeUniqueName(LPWSTR Buffer, LPCWSTR PathName, LPCWSTR ShortName, LPCWSTR LongName)
{
    (void)ShortName;
    UniqueNameCalls++;
    wcscpy(Buffer, PathName);
    wcscat(Buffer, L"\\");
    wcscat(Buffer, LongName);
    return TRUE;
}

extern "C" int WINAPI SHCreateDirectory(HWND Window, LPCWSTR Path)
{
    (void)Window;
    (void)Path;
    CreateDirectoryCalls++;
    return ERROR_SUCCESS;
}

extern "C" void WINAPI SHChangeNotify(LONG EventId, UINT Flags, LPCVOID Item1, LPCVOID Item2)
{
    (void)EventId;
    (void)Flags;
    (void)Item1;
    (void)Item2;
}

static CDefaultContextMenu *CreateMenuObject()
{
    CComObject<CDefaultContextMenu> *Object = new CComObject<CDefaultContextMenu>;
    static char FolderPidlStorage[4] = {};
    Object->m_pidlFolder = reinterpret_cast<PIDLIST_ABSOLUTE>(FolderPidlStorage);
    return Object;
}

static void TestCreateNewFolderPathFailure()
{
    CDefaultContextMenu *Menu = CreateMenuObject();
    CMINVOKECOMMANDINFOEX Invoke = { sizeof(Invoke) };
    HRESULT Result;

    PathFromPidlResult = FALSE;
    UniqueNameCalls = 0;
    CreateDirectoryCalls = 0;
    Result = Menu->DoCreateNewFolder(&Invoke);
    CHECK(FAILED(Result));
    CHECK(UniqueNameCalls == 0);
    CHECK(CreateDirectoryCalls == 0);
}



static void TestCreateNewFolderSuccess()
{
    CDefaultContextMenu *Menu = CreateMenuObject();
    CMINVOKECOMMANDINFOEX Invoke = { sizeof(Invoke) };
    HRESULT Result;

    PathFromPidlResult = TRUE;
    UniqueNameCalls = 0;
    CreateDirectoryCalls = 0;
    Result = Menu->DoCreateNewFolder(&Invoke);
    CHECK(Result == S_OK);
    CHECK(UniqueNameCalls == 1);
    CHECK(CreateDirectoryCalls == 1);
}

int main()
{
    TestCreateNewFolderPathFailure();
    TestCreateNewFolderSuccess();
    fprintf(stderr, "%u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
