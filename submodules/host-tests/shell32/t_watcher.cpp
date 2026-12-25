/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A watched folder of a server is watched again after the connection was lost, and let go when it is deleted
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wctype.h>
#include <setjmp.h>
#define _tcslen wcslen
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define ASSERT(Condition) HOST_CHECK(Condition)
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#define _tcscmp wcscmp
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
#include <shellapi.h>
#include <strsafe.h>
#include <wine/debug.h>

static size_t HostLength(const WCHAR *String)
{
    size_t Length = 0;

    while (String[Length])
        Length++;
    return Length;
}

static WCHAR *HostDuplicate(const WCHAR *String)
{
    size_t Size = (HostLength(String) + 1) * sizeof(WCHAR);

    return (WCHAR *)memcpy(malloc(Size), String, Size);
}

#define wcslen HostLength
#define _wcsdup HostDuplicate
#define _process_h_
#define _INC_PROCESS
static uintptr_t _beginthreadex(void *, unsigned, unsigned(__stdcall *Start)(void *), void *Context, unsigned, unsigned *);
#include "dll/win32/shell32/shelldesktop/CDirectoryWatcher.cpp"

BOOL CDirectoryList::ContainsPath(LPCWSTR) const { return FALSE; }
BOOL CDirectoryList::AddPath(LPCWSTR) { return TRUE; }
BOOL CDirectoryList::AddPathsFromDirectory(LPCWSTR) { return TRUE; }
BOOL CDirectoryList::RenamePath(LPCWSTR, LPCWSTR) { return TRUE; }
BOOL CDirectoryList::DeletePath(LPCWSTR) { return TRUE; }

#define FOLDER L"\\\\nas\\data\\folder"

static jmp_buf Ended;
static CDirectoryWatcher *Watcher;
static LPOVERLAPPED Pending;
static LPOVERLAPPED_COMPLETION_ROUTINE Routine;
static ULONG Handles, Opens, Reads, Updates, Sleeps, Turns;
static DWORD Error, Slept, Deleted;
static BOOL Reachable, Lost, WindowGone, FailsAtOnce, Cancelled;
static VOID (*Step)(ULONG Turn);

static uintptr_t _beginthreadex(void *, unsigned, unsigned(__stdcall *)(void *), void *, unsigned, unsigned *) { return 0; }

extern "C"
{
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...) { return 0; }
WINBASEAPI int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second) { return 1; }
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Size) { Target[0] = 0; return Target; }
WINBASEAPI DWORD WINAPI GetLastError(VOID) { return Error; }
WINBASEAPI VOID WINAPI SetLastError(DWORD Code) { Error = Code; }
WINBASEAPI DWORD WINAPI QueryDosDeviceW(LPCWSTR Device, LPWSTR Target, DWORD Size) { return 0; }
BOOL WINAPI PathIsUNCW(LPCWSTR Path) { return TRUE; }
WINUSERAPI BOOL WINAPI IsWindow(HWND Window) { return !WindowGone; }
WINBASEAPI BOOL WINAPI CancelIo(HANDLE File) { Cancelled = Pending != NULL; return TRUE; }

WINBASEAPI DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Size, LPWSTR Buffer, LPWSTR *Part)
{
    memcpy(Buffer, Name, (HostLength(Name) + 1) * sizeof(WCHAR));
    return HostLength(Name);
}

BOOL WINAPI PathIsDirectoryW(LPCWSTR Path)
{
    if (Deleted)
    {
        Error = Deleted;
        return FALSE;
    }
    if (!Reachable)
        Error = Error == ERROR_FILE_NOT_FOUND ? Error : ERROR_BAD_NETPATH;
    return Reachable;
}

WINBASEAPI HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                                     DWORD Flags, HANDLE Template)
{
    HOST_CHECK(Reachable);
    Opens++;
    Handles++;
    Lost = FALSE;
    return (HANDLE)(ULONG_PTR)(100 + Opens);
}

WINBASEAPI BOOL WINAPI CloseHandle(HANDLE Handle) { HOST_CHECK(Handles > 0 && !Pending); Handles--; return TRUE; }

WINBASEAPI BOOL WINAPI ReadDirectoryChangesW(HANDLE Directory, LPVOID Buffer, DWORD Size, BOOL Tree, DWORD Filter,
                                             LPDWORD Returned, LPOVERLAPPED Overlapped, LPOVERLAPPED_COMPLETION_ROUTINE Completion)
{
    HOST_CHECK(Directory == (HANDLE)(ULONG_PTR)(100 + Opens) && !Pending);
    Reads++;
    if (Lost && FailsAtOnce)
    {
        Error = ERROR_NETNAME_DELETED;
        return FALSE;
    }
    Pending = Overlapped;
    Routine = Completion;
    return TRUE;
}

SHSTDAPI_(void) SHChangeNotify(LONG Event, UINT Flags, LPCVOID First, LPCVOID Second)
{
    HOST_CHECK((Event & SHCNE_UPDATEDIR) != 0);
    Updates++;
}

static VOID Complete(DWORD Code)
{
    LPOVERLAPPED Overlapped = Pending;

    Pending = NULL;
    Routine(Code, 0, Overlapped);
}

WINBASEAPI DWORD WINAPI SleepEx(DWORD Milliseconds, BOOL Alertable)
{
    HOST_CHECK(Alertable);
    Slept = Milliseconds;
    if (Pending && Cancelled)
    {
        Cancelled = FALSE;
        Complete(ERROR_OPERATION_ABORTED);
        return WAIT_IO_COMPLETION;
    }
    if (Pending && Lost)
    {
        if (++Turns > 50)
            longjmp(Ended, 1);
        Complete(ERROR_NETNAME_DELETED);
        return WAIT_IO_COMPLETION;
    }
    Step(Sleeps++);
    return Milliseconds == INFINITE ? WAIT_IO_COMPLETION : 0;
}
}

static VOID Quit(VOID)
{
    WindowGone = TRUE;
    if (Pending)
        Complete(ERROR_OPERATION_ABORTED);
    else if (Slept == INFINITE)
        Watcher->QuitWatching();
}

static VOID Run(VOID (*Steps)(ULONG Turn))
{
    Handles = Opens = Reads = Updates = Sleeps = Turns = 0;
    Pending = NULL;
    Error = 0;
    Reachable = TRUE;
    Lost = WindowGone = Cancelled = FALSE;
    Deleted = 0;
    Step = Steps;
    Watcher = new CDirectoryWatcher((HWND)1, FOLDER, FALSE);
    Watcher->m_hThread = (HANDLE)7;
    Handles = 1;
    if (!setjmp(Ended))
        CDirectoryWatcher::SlowThreadProc(Watcher);
    else
        Pending = NULL;
}

/* the connection is lost, the server is away for two attempts, and comes back */
static VOID Outage(ULONG Turn)
{
    if (Turn == 0)
    {
        HOST_CHECK(Opens == 1 && Reads == 1 && Updates == 0 && Slept == INFINITE);
        Lost = TRUE;
        Reachable = FALSE;
        if (FailsAtOnce)
            Complete(ERROR_NOTIFY_ENUM_DIR);
    }
    else if (Turn < 3)
    {
        HOST_CHECK_MSG(Slept >= 5000 && Slept != INFINITE, "asks again after %u ms", (unsigned)Slept);
        HOST_CHECK(Opens == 1 && Handles == 1);
        Reachable = Turn == 2;
    }
    else
    {
        HOST_CHECK_MSG(Opens == 2 && Pending && Slept == INFINITE, "%u opens", (unsigned)Opens);
        Quit();
    }
}

/* the server is there again at once, without the folder */
static VOID Removed(ULONG Turn)
{
    if (Turn == 0)
    {
        Lost = TRUE;
        Reachable = FALSE;
        Error = ERROR_FILE_NOT_FOUND;
        return;
    }
    HOST_CHECK(Slept == INFINITE && Opens == 1);
    Quit();
}

/* who looked at the folder leaves while the server is away */
static VOID Left(ULONG Turn)
{
    if (Turn == 0)
    {
        Lost = TRUE;
        Reachable = FALSE;
        return;
    }
    HOST_CHECK(Turn == 1);
    WindowGone = TRUE;
}

/* more changes than there is room for */
static VOID Overflow(ULONG Turn)
{
    if (Turn < 2)
    {
        Complete(Turn ? ERROR_NOTIFY_ENUM_DIR : ERROR_SUCCESS);
        return;
    }
    HOST_CHECK(Opens == 1 && Reads == 3 && Updates == 2);
    Quit();
}

/* the folder is deleted right after its last file, before the watch goes on. The server keeps it until every handle
 * is closed, lets nobody open it any more, and does not end a watch that starts now. */
static VOID Deleting(ULONG Turn)
{
    if (Turn == 0)
    {
        HOST_CHECK(Opens == 1 && Handles == 2);
        Deleted = ERROR_ACCESS_DENIED;
        Complete(ERROR_SUCCESS);
        return;
    }
    HOST_CHECK_MSG(Handles == 1 && !Pending, "turn %u: the watch keeps the folder", (unsigned)Turn);
    if (Turn == 1 && Handles == 1)
    {
        HOST_CHECK(Slept >= 5000 && Slept != INFINITE);
        Deleted = ERROR_FILE_NOT_FOUND;
        return;
    }
    HOST_CHECK(Slept == INFINITE && Opens == 1);
    Quit();
}

int main(void)
{
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        FailsAtOnce = i;
        Run(Outage);
        HOST_CHECK_MSG(Turns <= 1 && Updates == 1 + i, "%u turns, %u updates", (unsigned)Turns, (unsigned)Updates);
        HOST_CHECK(Opens == 2 && Handles == 0);
    }
    FailsAtOnce = FALSE;
    Run(Removed);
    HOST_CHECK_MSG(Turns <= 1 && Updates == 0 && Handles == 0, "%u turns, %u updates", (unsigned)Turns, (unsigned)Updates);
    Run(Left);
    HOST_CHECK(Turns <= 1 && Handles == 0);
    Run(Overflow);
    HOST_CHECK(Handles == 0);
    Run(Deleting);
    HOST_CHECK(Updates == 1 && Handles == 0);
    return HOST_CHECK_DONE();
}
