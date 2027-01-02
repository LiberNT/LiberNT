/*
 * PROJECT:     LiberNT Alpha64 Direct Win16->Win64 Subsystem (wow16to64.dll)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Minimal-triad Win16 (KRNL386 / USER / GDI) thunking layer,
 *              sentinel-safe 16<->64 handle table, pre-assembled WNDPROC stub pool,
 *              WOWCallback16Ex, and 16-bit NE loader.
 */

#ifndef _WOW16TO64_H_
#define _WOW16TO64_H_

#pragma once

#include <windef.h>
#include <winbase.h>
#include <x86jit.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Win16 module IDs encoded in BOP 0x51 thunks */
#define WOW16_MOD_KERNEL  1
#define WOW16_MOD_USER    2
#define WOW16_MOD_GDI     3
#define WOW16_MOD_SHELL   4

/* Reserved guest segments for Win16 thunks and callbacks */
#define WOW16_THUNK_SEG   0xE000 /* E000:xxxx = BOP 0x51 thunks + BOP 0xFE return stub */
#define WOW16_UNSIM_OFF   0x0000 /* E000:0000 = C4 C4 FE (BOP_UNSIMULATE) */
#define WOW16_FIRST_THUNK 0x0010

/* Sentinel-safe 4-byte-aligned 16-bit handle table (idx 0..15 reserved: h16 >= 0x0040) */
#define WOW16_HANDLE_SLOTS     16384
#define WOW16_HANDLE_MIN_IDX   16    /* h16 >= 0x0040 avoids NULL/HWND_BOTTOM/COLOR_*+1 */
#define WOW16_HANDLE_MAX_IDX   16380 /* avoids 0xFFFC/0xFFFE/0xFFFF sentinels */
#define WOW16_MAX_WNDPROCS     32

typedef struct _WOW16_WNDPROC_SLOT
{
    BOOLEAN InUse;
    USHORT  Cs16;
    USHORT  Ip16;
    char    ClassName[64];
} WOW16_WNDPROC_SLOT;

typedef struct _WOW16_CONTEXT
{
    PX86JIT_ENGINE     Engine;
    HANDLE             H16To64[WOW16_HANDLE_SLOTS];
    USHORT             NextHandleIdx;
    WOW16_WNDPROC_SLOT WndProcs[WOW16_MAX_WNDPROCS];
    USHORT             NextThunkOff;
    USHORT             AppDataSeg;
    USHORT             AppStackSeg;
    ULONG64            ThunkCalls;
    ULONG64            CallbackCalls;
} WOW16_CONTEXT, *PWOW16_CONTEXT;

typedef struct _WOW16_MSG_THUNK
{
    UINT   Msg64;
    WPARAM WParam64;
    LPARAM LParam64;
    USHORT Msg16;
    USHORT WParam16;
    ULONG  LParam16;
} WOW16_MSG_THUNK, *PWOW16_MSG_THUNK;

BOOL    WINAPI Wow16Init(PX86JIT_ENGINE Engine);
VOID    WINAPI Wow16Shutdown(VOID);
VOID    WINAPI Wow16DispatchBop(PX86JIT_ENGINE Engine);
LRESULT WINAPI Wow16Callback16Ex(USHORT Cs16, USHORT Ip16, HWND hWnd64, UINT Msg, WPARAM wParam, LPARAM lParam);
BOOL    WINAPI Wow16TranslateMsg16To64(USHORT Msg16, USHORT WParam16, ULONG LParam16, PWOW16_MSG_THUNK Out);
BOOL    WINAPI Wow16TranslateMsg64To16(UINT Msg64, WPARAM WParam64, LPARAM LParam64, PWOW16_MSG_THUNK Out);
USHORT  WINAPI Wow16AllocThunk(UCHAR ModId, USHORT Ordinal, USHORT PopBytes);
BOOL    WINAPI Wow16RunGuiSelfTest(PX86JIT_ENGINE Engine, DWORD DurationMs);
BOOL    WINAPI Wow16LoadAndRunNe(PX86JIT_ENGINE Engine, LPCSTR Path);

#ifdef __cplusplus
}
#endif

#endif /* _WOW16TO64_H_ */
