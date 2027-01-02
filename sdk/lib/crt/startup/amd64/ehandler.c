/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Own the AMD64 fallback function table throughout DLL startup
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#define _NTSYSTEM_
#include <excpt.h>
#include <memory.h>
#include <intrin.h>
#include "../ehandler.h"
#include <pseh/pseh2.h>

#if defined(_USE_DUMMY_PSEH) || (defined(__clang__) && !defined(_USE_NATIVE_SEH))
#error CRT function-table lifetime requires real structured exception handling
#endif

#pragma pack(push, 1)
typedef struct _UNWIND_INFO
{
    BYTE VersionAndFlags;
    BYTE PrologSize;
    BYTE CountOfUnwindCodes;
    BYTE FrameRegisterAndOffset;
    ULONG AddressOfExceptionHandler;
} UNWIND_INFO;
#pragma pack(pop)

#define MAX_PDATA_ENTRIES 32
static RUNTIME_FUNCTION emu_pdata[MAX_PDATA_ENTRIES];
static UNWIND_INFO emu_xdata[MAX_PDATA_ENTRIES];
static int was_here;
static BOOLEAN table_registered;

PIMAGE_SECTION_HEADER _FindPESectionByName(const char *);
PIMAGE_SECTION_HEADER _FindPESectionExec(size_t);
PBYTE _GetPEImageBase(void);
EXCEPTION_DISPOSITION __mingw_SEH_error_handler(struct _EXCEPTION_RECORD *, void *, struct _CONTEXT *, void *);

int
__mingw_init_ehandler(void)
{
    size_t e = 0;
    PIMAGE_SECTION_HEADER pSec;
    PBYTE ImageBase;
    if (was_here) return 1;
    ImageBase = _GetPEImageBase();
    if (!ImageBase) return 0;
    if (_FindPESectionByName(".pdata") != NULL)
    {
        was_here = 1;
        return 1;
    }
    memset(emu_pdata, 0, sizeof(emu_pdata));
    memset(emu_xdata, 0, sizeof(emu_xdata));
    while (e < MAX_PDATA_ENTRIES && (pSec = _FindPESectionExec(e)) != NULL)
    {
        emu_xdata[e].VersionAndFlags = 9;
        emu_xdata[e].AddressOfExceptionHandler =
            (DWORD)((ULONG_PTR)__mingw_SEH_error_handler - (ULONG_PTR)ImageBase);
        emu_pdata[e].BeginAddress = pSec->VirtualAddress;
        emu_pdata[e].EndAddress = pSec->VirtualAddress + pSec->Misc.VirtualSize;
        emu_pdata[e].UnwindData =
            (DWORD)((ULONG_PTR)&emu_xdata[e] - (ULONG_PTR)ImageBase);
        ++e;
    }
    if (!e || (e == MAX_PDATA_ENTRIES && _FindPESectionExec(e) != NULL))
        return 0;
    if (!RtlAddFunctionTable(emu_pdata, (DWORD)e, (DWORD64)ImageBase))
        return 0;
    table_registered = TRUE;
    was_here = 1;
    return 1;
}

static void
__mingw_cleanup_ehandler(void)
{
    if (table_registered)
    {
        if (!RtlDeleteFunctionTable(emu_pdata))
            __fastfail(FAST_FAIL_FATAL_APP_EXIT);
        table_registered = FALSE;
    }
    was_here = 0;
}

WINBOOL
__mingw_dll_ehandler(__mingw_dll_startup_callback Callback,
                    HANDLE Module, DWORD Reason, LPVOID Reserved)
{
    _SEH2_VOLATILE WINBOOL Result = FALSE;
    _SEH2_TRY
    {
        if (Reason != DLL_PROCESS_ATTACH || __mingw_init_ehandler())
            Result = Callback(Module, Reason, Reserved);
    }
    _SEH2_FINALLY
    {
        if (_SEH2_AbnormalTermination() && table_registered)
            __fastfail(FAST_FAIL_FATAL_APP_EXIT);
        if ((Reason == DLL_PROCESS_ATTACH && (!Result || _SEH2_AbnormalTermination())) ||
            (Reason == DLL_PROCESS_DETACH && Reserved == NULL))
            __mingw_cleanup_ehandler();
    }
    _SEH2_END;
    return Result;
}
