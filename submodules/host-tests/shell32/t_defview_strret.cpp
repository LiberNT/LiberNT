/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The default view rejects failed STRRET conversions without inserting columns or menu entries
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

#include "dll/win32/shell32/CDefView.cpp"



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
static UINT InsertColumnCalls;
static UINT InsertMenuCalls;
static BOOL ForceStrRetFailure;

#define CHECK(e) do { \
    Checks++; \
    if (!(e)) \
    { \
        Failures++; \
        fprintf(stderr, "check failed %s:%d: %s\n", __FILE__, __LINE__, #e); \
    } \
} while (0)

extern "C" HDPA WINAPI DPA_Create(int ItemExtra)
{
    (void)ItemExtra;
    return NULL;
}

extern "C" HICON WINAPI LoadIconW(HINSTANCE Instance, LPCWSTR IconName)
{
    (void)Instance;
    (void)IconName;
    return NULL;
}

extern "C" BOOL WINAPI SetRectEmpty(RECT *Rect)
{
    Rect->left = Rect->top = Rect->right = Rect->bottom = 0;
    return TRUE;
}

extern "C" HDC WINAPI GetDC(HWND Window)
{
    (void)Window;
    return NULL;
}

extern "C" LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    (void)Window;
    (void)WParam;
    (void)LParam;
    if (Message == LVM_INSERTCOLUMNW)
    {
        InsertColumnCalls++;
        return TRUE;
    }
    if (Message == LVM_GETCOLUMNW)
        return FALSE;
    if (Message == LVM_GETHEADER)
        return (LRESULT)0x200;
    return 0;
}

extern "C" BOOL WINAPI StrRetToStrNW(LPWSTR Dest, DWORD Len, LPSTRRET Src, const ITEMIDLIST *Pidl)
{
    (void)Src;
    (void)Pidl;
    if (!Dest || !Len)
        return FALSE;
    Dest[0] = UNICODE_NULL;
    if (ForceStrRetFailure)
        return FALSE;
    wcsncpy(Dest, L"Name", Len);
    return TRUE;
}

extern "C" HMENU WINAPI CreatePopupMenu(VOID)
{
    return (HMENU)1;
}

extern "C" BOOL WINAPI InsertMenuItemW(HMENU Menu, UINT Item, BOOL ByPosition, LPCMENUITEMINFOW ItemInfo)
{
    (void)Menu;
    (void)Item;
    (void)ByPosition;
    (void)ItemInfo;
    InsertMenuCalls++;
    return TRUE;
}

extern "C" SHORT WINAPI GetKeyState(int VirtualKey)
{
    (void)VirtualKey;
    return 0;
}

extern "C" BOOL WINAPI PostMessageW(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    (void)Window;
    (void)Message;
    (void)WParam;
    (void)LParam;
    return TRUE;
}

extern "C" BOOL WINAPI TrackPopupMenu(HMENU Menu, UINT Flags, int X, int Y, int Reserved, HWND Window, CONST RECT *Rect)
{
    (void)Menu;
    (void)Flags;
    (void)X;
    (void)Y;
    (void)Reserved;
    (void)Window;
    (void)Rect;
    return FALSE;
}

extern "C" BOOL WINAPI DestroyMenu(HMENU Menu)
{
    (void)Menu;
    return TRUE;
}

class CTestShellFolder2 : public IShellFolder2
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID InterfaceId, void **Object)
    {
        if (!Object)
            return E_POINTER;
        *Object = NULL;
        if (IsEqualIID(InterfaceId, IID_IUnknown) || IsEqualIID(InterfaceId, IID_IShellFolder) || IsEqualIID(InterfaceId, IID_IShellFolder2))
        {
            *Object = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() { return 2; }
    ULONG STDMETHODCALLTYPE Release() { return 1; }
    HRESULT STDMETHODCALLTYPE ParseDisplayName(HWND, LPBC, LPOLESTR, ULONG*, PIDLIST_RELATIVE*, ULONG*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumObjects(HWND, SHCONTF, IEnumIDList**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE BindToObject(PCUIDLIST_RELATIVE, LPBC, REFIID, void**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE BindToStorage(PCUIDLIST_RELATIVE, LPBC, REFIID, void**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CompareIDs(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateViewObject(HWND, REFIID, void**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID, UINT*, void**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDisplayNameOf(PCUITEMID_CHILD, SHGDNF, STRRET*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetNameOf(HWND, PCUITEMID_CHILD, LPCOLESTR, SHGDNF, PITEMID_CHILD*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDefaultSearchGUID(GUID*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumSearches(IEnumExtraSearch**) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDefaultColumn(DWORD, ULONG*, ULONG*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDefaultColumnState(UINT, SHCOLSTATEF*) { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDetailsEx(PCUITEMID_CHILD, const SHCOLUMNID*, VARIANT*) { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE GetDetailsOf(PCUITEMID_CHILD, UINT Column, SHELLDETAILS *Details)
    {
        if (Column != 0)
            return E_FAIL;
        Details->fmt = LVCFMT_LEFT;
        Details->cxChar = 8;
        Details->str.uType = ForceStrRetFailure ? (STRRET_TYPE)99 : STRRET_CSTR;
        strcpy(Details->str.cStr, "Name");
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE MapColumnToSCID(UINT, SHCOLUMNID*) { return E_NOTIMPL; }
};

static CDefView *CreateView(CTestShellFolder2 *Folder)
{
    CComObject<CDefView> *Object = new CComObject<CDefView>;
    CDefView *View = Object;
    View->m_pSF2Parent = Folder;
    return View;
}

static void TestLoadColumn(BOOL ConversionFails)
{
    CTestShellFolder2 Folder;
    CDefView *View = CreateView(&Folder);
    HRESULT Result;

    ForceStrRetFailure = ConversionFails;
    InsertColumnCalls = 0;
    Result = View->LoadColumn(0, 0, TRUE, 100);
    if (ConversionFails)
    {
        CHECK(FAILED(Result));
        CHECK(InsertColumnCalls == 0);
    }
    else
    {
        CHECK(Result == S_OK);
        CHECK(InsertColumnCalls == 1);
    }
}

static void TestColumnMenuConversionFailure()
{
    CTestShellFolder2 Folder;
    CDefView *View = CreateView(&Folder);

    ForceStrRetFailure = TRUE;
    InsertMenuCalls = 0;
    View->DoColumnContextMenu(MAKELPARAM(10, 10));
    CHECK(InsertMenuCalls == 0);
}

int main()
{
    TestLoadColumn(TRUE);
    TestLoadColumn(FALSE);
    TestColumnMenuConversionFailure();
    fprintf(stderr, "%u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
