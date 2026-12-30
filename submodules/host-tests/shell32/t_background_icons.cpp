/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A repaint does not look up an icon that is already on its way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _PRECOMP_H__
#include <stdarg.h>
#include <string.h>
#include <wctype.h>
#define _tcslen wcslen
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#include <setjmp.h>
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define ASSERT(Condition) HOST_CHECK(Condition)
#include <hostcheck.h>
#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <atlbase.h>
#include <atlcom.h>

static HINSTANCE shell32_hInstance;
#include <shellutils.h>

#include "dll/win32/shell32/backgroundicons.cpp"

#define MAX_THREADS 32

static LPTHREAD_START_ROUTINE Procs[MAX_THREADS];
static PVOID Parameters[MAX_THREADS];
static unsigned Started, Ran;
static jmp_buf Exit;
static int Lookups;
static void (*DuringLookup)(void);
static CIconLoader *Loader;
static BOOL FullQueue;
static int Posted;

class CFolder : public IShellFolder
{
public:
    STDMETHODIMP QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP ParseDisplayName(HWND, IBindCtx *, LPOLESTR, ULONG *, PIDLIST_RELATIVE *, ULONG *) { return E_NOTIMPL; }
    STDMETHODIMP EnumObjects(HWND, SHCONTF, IEnumIDList **) { return E_NOTIMPL; }
    STDMETHODIMP BindToObject(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) { return E_NOTIMPL; }
    STDMETHODIMP BindToStorage(PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **) { return E_NOTIMPL; }
    STDMETHODIMP CompareIDs(LPARAM, PCUIDLIST_RELATIVE, PCUIDLIST_RELATIVE) { return E_NOTIMPL; }
    STDMETHODIMP CreateViewObject(HWND, REFIID, void **) { return E_NOTIMPL; }
    STDMETHODIMP GetAttributesOf(UINT, PCUITEMID_CHILD_ARRAY, SFGAOF *) { return E_NOTIMPL; }
    STDMETHODIMP GetUIObjectOf(HWND, UINT, PCUITEMID_CHILD_ARRAY, REFIID, UINT *, void **) { return E_NOTIMPL; }
    STDMETHODIMP GetDisplayNameOf(PCUITEMID_CHILD, SHGDNF, STRRET *) { return E_NOTIMPL; }
    STDMETHODIMP SetNameOf(HWND, PCUITEMID_CHILD, LPCWSTR, SHGDNF, PITEMID_CHILD *) { return E_NOTIMPL; }
};
static CFolder TestFolder;

int WINAPI SHMapPIDLToSystemImageListIndex(IShellFolder *, PCUITEMID_CHILD, int *)
{
    void (*Hook)(void) = DuringLookup;
    int Image = ++Lookups;

    DuringLookup = NULL;
    if (Hook)
        Hook();
    return Image;
}

extern "C"
{
WINBASEAPI VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI BOOL WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION, DWORD) { return TRUE; }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE Proc, LPVOID Parameter,
                                      DWORD, LPDWORD)
{
    if (Started == MAX_THREADS)
        return NULL;
    Procs[Started] = Proc;
    Parameters[Started++] = Parameter;
    return (HANDLE)1;
}
WINBASEAPI BOOL WINAPI CloseHandle(HANDLE) { return TRUE; }
WINBASEAPI BOOL WINAPI FreeLibrary(HMODULE) { return TRUE; }
WINBASEAPI DECLSPEC_NORETURN VOID WINAPI FreeLibraryAndExitThread(HMODULE, DWORD) { longjmp(Exit, 1); }
HRESULT WINAPI CoInitializeEx(LPVOID, DWORD) { return S_OK; }
void WINAPI CoUninitialize(void) { }
static INT Redraws, Changes;

WINUSERAPI LRESULT WINAPI SendMessageW(HWND List, UINT Message, WPARAM First, LPARAM Last)
{
    if (Message == LVM_REDRAWITEMS)
    {
        HOST_CHECK(First == 5 && Last == 5);
        Redraws++;
    }
    else
    {
        LVITEMW *Entry = (LVITEMW *)Last;
        HOST_CHECK(Message == LVM_SETITEMW && Entry->mask == LVIF_IMAGE);
        HOST_CHECK(Entry->iItem == 5 && Entry->iImage == 3);
        Changes++;
    }
    return TRUE;
}

WINUSERAPI BOOL WINAPI PostMessageW(HWND, UINT, WPARAM, LPARAM)
{
    if (FullQueue)
    {
        FullQueue = FALSE;
        return FALSE;
    }
    Posted++;
    return TRUE;
}
HRESULT WINAPI SHBindToObject(IShellFolder *, PCUIDLIST_RELATIVE, IBindCtx *, REFIID, void **Object)
{
    *Object = static_cast<IShellFolder *>(&TestFolder);
    return S_OK;
}
UINT WINAPI ILGetSize(PCUIDLIST_RELATIVE Item) { return Item->mkid.cb + sizeof(USHORT); }
PIDLIST_RELATIVE WINAPI ILClone(PCUIDLIST_RELATIVE Item)
{
    PIDLIST_RELATIVE Copy = (PIDLIST_RELATIVE)malloc(ILGetSize(Item));

    memcpy(Copy, Item, ILGetSize(Item));
    return Copy;
}
void WINAPI ILFree(PIDLIST_RELATIVE Item) { free(Item); }
}

struct TEST_ITEM { USHORT cb; BYTE Name; BYTE Pad; USHORT End; };
static TEST_ITEM First = { 4, 'a', 0, 0 }, Second = { 4, 'b', 0, 0 };
#define ITEM(Test) ((PCUITEMID_CHILD)&(Test))

static void RunThreads(void)
{
    static unsigned Running;

    while (Ran < Started)
    {
        Running = Ran++;
        if (!setjmp(Exit))
            Procs[Running](Parameters[Running]);
    }
}

static int Answers(int *Image)
{
    PITEMID_CHILD Item;
    LPARAM Cookie;
    int Count = 0;

    while (TakeLoadedIcon(Loader, &Item, &Cookie, Image))
    {
        Count++;
        ILFree(Item);
    }
    return Count;
}

static void Repaint(void)
{
    for (int i = 0; i < 4; i++)
        HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
}

template<class T> static auto Forget(T *Which, LPARAM Cookie, int) -> decltype(ForgetIcon(Which, Cookie))
{
    ForgetIcon(Which, Cookie);
}
template<class T> static void Forget(T *, LPARAM, long) { }

static void Change(void)
{
    Forget(Loader, 1, 0);
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
}

int main(void)
{
    static ITEMIDLIST_ABSOLUTE Root;
    int Image;

    ApplyLoadedIcon(NULL, 5, 2, 3);
    HOST_CHECK(Changes == 1 && !Redraws);
    ApplyLoadedIcon(NULL, 5, 3, 3);
    HOST_CHECK(Changes == 1 && Redraws == 1);

    Loader = CreateIconLoader(&Root, NULL, WM_USER);

    Repaint();
    RunThreads();
    HOST_CHECK_MSG(Lookups == 1, "%d lookups of one item that waited", Lookups);
    HOST_CHECK(Answers(&Image) == 1);

    Lookups = 0;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    DuringLookup = Repaint;
    RunThreads();
    HOST_CHECK_MSG(Lookups == 1, "%d lookups of one item that was being read", Lookups);
    HOST_CHECK(Answers(&Image) == 1);

    Lookups = 0;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    RunThreads();
    Repaint();
    RunThreads();
    HOST_CHECK_MSG(Lookups == 1, "%d lookups of one item whose answer waited", Lookups);
    HOST_CHECK(Answers(&Image) == 1);

    Lookups = 0;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    DuringLookup = Change;
    RunThreads();
    HOST_CHECK(Lookups == 2);
    HOST_CHECK(Answers(&Image) == 1);
    HOST_CHECK_MSG(Image == 2, "the icon of before the change was kept: %d", Image);

    Lookups = 0;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    RunThreads();
    Change();
    RunThreads();
    HOST_CHECK(Answers(&Image) == 1);
    HOST_CHECK(Image == 2);

    Lookups = 0;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    HOST_CHECK(RequestIcon(Loader, ITEM(Second), 1));
    RunThreads();
    HOST_CHECK(Lookups == 2);
    Answers(&Image);

    Posted = 0;
    FullQueue = TRUE;
    HOST_CHECK(RequestIcon(Loader, ITEM(First), 1));
    RunThreads();
    HOST_CHECK(!Posted);
    Repaint();
    RunThreads();
    HOST_CHECK_MSG(Posted == 1, "the window was told %d times about the icon it lost the message for", Posted);
    HOST_CHECK(Answers(&Image) >= 1);

    CloseIconLoader(Loader);
    return HOST_CHECK_DONE();
}
