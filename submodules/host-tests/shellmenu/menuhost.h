/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compile the menu band of the shell on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <ctype.h>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wctype.h>
#include <hostcheck.h>
#include <limits.h>

#define _tcslen wcslen
#define _tcscmp wcscmp
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)

/* No menu formats a text */
static int HostCountWide(const wchar_t *, va_list) { return -1; }
static int HostCount(const char *, va_list) { return -1; }
static int HostFormatWide(wchar_t *, const wchar_t *, va_list) { return -1; }
#define _vscwprintf HostCountWide
#define _vscprintf HostCount
#define _vswprintf HostFormatWide

inline int HostIntrinsic_InterlockedIncrement(long volatile *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
inline int HostIntrinsic_InterlockedDecrement(long volatile *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }

static wchar_t *HostCopyWide(wchar_t *Target, const wchar_t *Source, size_t Count)
{
    return (wchar_t *)memcpy(Target, Source, Count * sizeof(wchar_t));
}
#define wmemcpy HostCopyWide

#define WIN32_NO_STATUS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shdeprecated.h>
#include <tchar.h>

/* A window that is asked for something exists */
#define ATLASSERT(Condition) HOST_CHECK(Condition)

/* A long of the target has 32 bits. A variant has a constructor for each of the two types */
#include <atlcore.h>
#include <atlcomcli.h>
#define long int
#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <atlstr.h>
#include "dll/win32/shell32/shellmenu/menus.h"
#include <commoncontrols.h>
#include <shlwapi_undoc.h>
#include <vssym32.h>

/* Memory of a new object holds no zeros */
static int HostObjects;
const std::nothrow_t std::nothrow = std::nothrow_t();
void *operator new(size_t Size)
{
    HostObjects++;
    return memset(malloc(Size), 0xCD, Size);
}
void *operator new(size_t Size, const std::nothrow_t &) noexcept
{
    return operator new(Size);
}
void operator delete(void *Memory) noexcept
{
    HostObjects -= Memory != NULL;
    free(Memory);
}
void operator delete(void *Memory, size_t) noexcept { operator delete(Memory); }

#ifdef HOST_MERGED_FOLDER
#include "dll/win32/shell32/shellmenu/mergedfolder.cpp"
#else
#include "dll/win32/shell32/shellmenu/menuentry.cpp"
#include "dll/win32/shell32/shellmenu/systemsource.cpp"
#include "dll/win32/shell32/shellmenu/foldersource.cpp"
#include "dll/win32/shell32/shellmenu/menulook.cpp"
#include "dll/win32/shell32/shellmenu/menupane.cpp"
#include "dll/win32/shell32/shellmenu/menuband.cpp"
#include "dll/win32/shell32/shellmenu/menuinput.cpp"
#include "dll/win32/shell32/shellmenu/menuopen.cpp"
#include "dll/win32/shell32/shellmenu/menutracker.cpp"
#endif
#undef long

class HostModule : public ATL::CAtlModule
{
public:
    HRESULT AddCommonRGSReplacements(IRegistrarBase *) override { return S_OK; }
};
static HostModule HostAtlModule;

/* Each case has a process of its own: one that dies is one failure */
static void HostRun(PCSTR Name, void (*Case)())
{
    static UINT *Shared = (UINT *)mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int Status = 0;
    pid_t Child;

    fflush(stdout);
    fflush(stderr);
    Shared[0] = Shared[1] = Shared[2] = 0;
    Child = fork();
    if (!Child)
    {
        prctl(PR_SET_DUMPABLE, 0);
        HostChecks = HostCheckFailures = 0;
        Case();
        HOST_CHECK_MSG(!HostObjects, "%d objects", HostObjects);
        Shared[0] = HostChecks;
        Shared[1] = HostCheckFailures;
        Shared[2] = 1;
        fflush(stderr);
        _exit(0);
    }
    waitpid(Child, &Status, 0);
    HostChecks += Shared[0];
    HostCheckFailures += Shared[1];
    HOST_CHECK_MSG(Shared[2] == 1, "%s ended with status %x", Name, Status);
}
#define HOST_RUN(Case) HostRun(#Case, Case)
