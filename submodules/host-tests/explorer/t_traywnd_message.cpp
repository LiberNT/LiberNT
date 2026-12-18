/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tray window reads the WM_NCCALCSIZE rectangle from lParam and reports a translated menu result through lResult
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

#include "base/shell/explorer/precomp.h"
#include "base/shell/explorer/appbar.cpp"
#include "base/shell/explorer/traywnd.cpp"

const SHELL_THEME_ENGINE *
ShellThemeEngine(VOID)
{
    return NULL;
}

#include <stdio.h>

extern "C" VOID WINAPI InitializeCriticalSection(CRITICAL_SECTION *CriticalSection)
{
    (void)CriticalSection;
}

extern "C" VOID WINAPI DeleteCriticalSection(CRITICAL_SECTION *CriticalSection)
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

extern "C" VOID WINAPI PostQuitMessage(int ExitCode)
{
    (void)ExitCode;
}

extern "C" BOOL WINAPI SetRectEmpty(RECT *Rect)
{
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = 0;
    Rect->bottom = 0;
    return TRUE;
}

extern "C" HRESULT STDAPICALLTYPE GetThemePartSize(HTHEME Theme, HDC hdc, int PartId, int StateId, RECT *Rect,
                                                   THEMESIZE ThemeSize, SIZE *Size)
{
    (void)Theme;
    (void)hdc;
    (void)PartId;
    (void)StateId;
    (void)Rect;
    (void)ThemeSize;
    Size->cx = 5;
    Size->cy = 7;
    return S_OK;
}

extern "C" const GUID IID_IUnknown =
    { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
extern "C" const GUID IID_IMenuBand =
    { 0x568804cd, 0xcbd7, 0x11d0, { 0x98, 0x16, 0x00, 0xc0, 0x4f, 0xd9, 0x19, 0x72 } };

TaskbarSettings g_TaskbarSettings;

class CTestAtlModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};

static CTestAtlModule g_TestAtlModule;

class CTestMenuBand : public IMenuBand
{
public:
    LRESULT Result = 0;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID InterfaceId, void **Object) override
    {
        if (!Object)
            return E_POINTER;
        *Object = NULL;
        if (InterfaceId == IID_IUnknown || InterfaceId == IID_IMenuBand)
        {
            *Object = this;
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE IsMenuMessage(MSG *) override { return S_FALSE; }

    HRESULT STDMETHODCALLTYPE TranslateMenuMessage(MSG *, LRESULT *ResultOut) override
    {
        *ResultOut = Result;
        return S_OK;
    }
};

static unsigned Checks, Failures;

#define CHECK(e) do { \
    Checks++; \
    if (!(e)) \
    { \
        Failures++; \
        fprintf(stderr, "check failed %s:%d: %s\n", __FILE__, __LINE__, #e); \
    } \
} while (0)

static void RunNcCalcSizeChild(BOOL UseParams)
{
    CComObject<CTrayWindow> TrayObject;
    CTrayWindow *Tray = &TrayObject;
    BOOL Handled = TRUE;

    Tray->m_Theme = (HTHEME)1;
    Tray->m_Position = ABE_BOTTOM;
    g_TaskbarSettings.bLock = FALSE;

    if (!UseParams)
    {
        RECT Rect = { 0, 0, 100, 100 };
        Tray->OnNcCalcSize(0, FALSE, (LPARAM)&Rect, Handled);
        _exit(Rect.top == 7 && Rect.bottom == 100 ? 0 : 2);
    }

    WINDOWPOS WindowPos = {};
    NCCALCSIZE_PARAMS Params = {};
    Params.lppos = &WindowPos;
    Params.rgrc[0] = { 0, 0, 100, 100 };
    Tray->OnNcCalcSize(0, TRUE, (LPARAM)&Params, Handled);
    _exit(Params.rgrc[0].top == 7 && Params.rgrc[0].bottom == 100 ? 0 : 2);
}

static void TestNcCalcSize(BOOL UseParams, const char *Name)
{
    pid_t Pid = fork();
    int Status = 0;

    if (Pid == 0)
        RunNcCalcSizeChild(UseParams);
    CHECK(waitpid(Pid, &Status, 0) == Pid);
    if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 0)
    {
        Checks++;
        Failures++;
        fprintf(stderr, "check failed: %s child status %#x\n", Name, Status);
    }
    else
    {
        Checks++;
    }
}

static void TestTranslatedResult(LRESULT Translated)
{
    CTestMenuBand Band;
    CComObject<CTrayWindow> TrayObject;
    CTrayWindow *Tray = &TrayObject;
    LRESULT Result = (LRESULT)0x5555555555555555ll;
    BOOL Handled;

    Band.Result = Translated;
    Tray->m_StartMenuBand = &Band;
    Tray->m_hWnd = (HWND)1;

    Handled = Tray->ProcessWindowMessage((HWND)1, WM_COMMAND, 1, 2, Result, 0);
    CHECK(Handled == TRUE);
    CHECK(Result == Translated);
}

int main()
{
    TestNcCalcSize(FALSE, "WM_NCCALCSIZE FALSE RECT");
    TestNcCalcSize(TRUE, "WM_NCCALCSIZE TRUE params");
    TestTranslatedResult(0);
    TestTranslatedResult(0x1234);
    TestTranslatedResult((LRESULT)0x100000000ll);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
