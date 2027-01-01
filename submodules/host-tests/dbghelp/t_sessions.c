/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A symbol session lasts until every SymInitialize has had its SymCleanup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wctype.h>
#include "dll/win32/dbghelp/dbghelp.c"
#include <hostcheck.h>

#define SESSION ((HANDLE)(ULONG_PTR)0x2000)
#define DEAD    ((HANDLE)(ULONG_PTR)0x3000)

static DWORD LastError;
static ULONG Refreshes;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

HANDLE WINAPI GetCurrentProcess(VOID)
{
    return (HANDLE)(LONG_PTR)-1;
}

DWORD WINAPI GetProcessId(HANDLE Process)
{
    return Process == SESSION ? 4 : 0;
}

BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64)
{
    (void)Process;
    *Wow64 = FALSE;
    return TRUE;
}

DWORD WINAPI GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Value, DWORD Length)
{
    (void)Name; (void)Value; (void)Length;
    return 0;
}

int WINAPI lstrlenW(LPCWSTR Text)
{
    return (int)wcslen(Text);
}

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    return wcscpy(Target, Source);
}

BOOL module_refresh_list(struct process *Process)
{
    Refreshes++;
    return Process->handle == SESSION;
}

BOOL module_remove(struct process *Process, struct module *Module)
{
    (void)Module;
    Process->lmodules = NULL;
    return TRUE;
}

static VOID CheckOpen(HANDLE Process, PCWSTR Path, BOOL Invade, BOOL Expected)
{
    BOOL Result;

    LastError = 0xdead;
    Result = SymInitializeW(Process, Path, Invade);
    HOST_CHECK_MSG(!Result == !Expected, "result %d", Result);
    if (!Expected)
        HOST_CHECK_MSG(LastError == ERROR_INVALID_PARAMETER, "error %#x", LastError);
}

static VOID CheckClose(HANDLE Process, BOOL Expected)
{
    BOOL Result;

    LastError = 0xdead;
    Result = SymCleanup(Process);
    HOST_CHECK_MSG(!Result == !Expected, "result %d", Result);
    if (!Expected)
        HOST_CHECK_MSG(LastError == ERROR_INVALID_HANDLE, "error %#x", LastError);
}

static VOID CheckPath(PCWSTR Expected)
{
    struct process *Process = process_find_by_handle(SESSION);

    HOST_CHECK(!Process == !Expected);
    if (Process && Expected)
        HOST_CHECK(!wcscmp(Process->search_path, Expected));
}

int main(void)
{
    CheckClose(SESSION, FALSE);

    CheckOpen(SESSION, L"C:\\one", FALSE, TRUE);
    CheckOpen(SESSION, L"C:\\two", FALSE, TRUE);
    CheckPath(L"C:\\one");
    CheckOpen(SESSION, L"C:\\three", TRUE, FALSE);
    CheckPath(L"C:\\one");
    CheckClose(SESSION, TRUE);
    CheckPath(L"C:\\one");
    CheckClose(SESSION, TRUE);
    CheckPath(NULL);
    CheckClose(SESSION, FALSE);
    HOST_CHECK_MSG(!Refreshes, "%u refreshes", Refreshes);

    CheckOpen(SESSION, L"C:\\one", TRUE, TRUE);
    CheckOpen(SESSION, L"C:\\one", TRUE, FALSE);
    CheckClose(SESSION, TRUE);
    CheckPath(NULL);

    CheckOpen(DEAD, L"C:\\one", TRUE, FALSE);
    HOST_CHECK(!process_find_by_handle(DEAD));
    CheckClose(DEAD, FALSE);
    CheckOpen(DEAD, L"C:\\one", FALSE, TRUE);
    HOST_CHECK(process_find_by_handle(DEAD) && process_find_by_handle(DEAD)->is_64bit);
    CheckClose(DEAD, TRUE);

    return HOST_CHECK_DONE();
}
