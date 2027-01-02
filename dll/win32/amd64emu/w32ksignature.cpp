/*
 * PROJECT:     LiberNT AMD64 emulation host
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Derive the argument widths of the native win32k services from their prototypes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#define CINTERFACE
#define NO_STRICT
#define __WINESRC__
#include <windef.h>
#include <winbase.h>
#include <wine/ntgdi.h>
#define class window_class
#define virtual virtual_rect
#include <wine/ntuser.h>
#undef virtual
#undef class
#include "signature.h"

extern "C"
{

NTSTATUS NTAPI NtCreateCompositionSurfaceHandle(POBJECT_ATTRIBUTES ObjectAttributes, ACCESS_MASK DesiredAccess, PHANDLE Handle);
LONG NTAPI NtDCompositionCommitChannel(UINT Identifier, UINT *CommitId, BOOLEAN *State, ULONG Flags,
                                       HANDLE Synchronization, const VOID *Commands, const UINT *Resources,
                                       UINT ResourceCount);
LONG NTAPI NtDCompositionCreateChannel(UINT *Identifier, UINT *SectionSize, PVOID *SectionBase);
LONG NTAPI NtDCompositionCreateConnection(BOOL ConnectionFlag, HANDLE EventHandle, HANDLE *Identifier);
LONG NTAPI NtDCompositionDestroyChannel(UINT Identifier);
LONG NTAPI NtDCompositionDestroyConnection(HANDLE Identifier);
LONG NTAPI NtDCompositionProcessChannelBatchBuffer(UINT Identifier, UINT ByteCount, UINT *CommandCount, BOOLEAN *State);
NTSTATUS NTAPI NtGdiDdDDIGetPresentQueueEvent(D3DKMT_HANDLE Adapter, HANDLE *Event);
NTSTATUS NTAPI NtGdiDdDDIGetProcessSchedulingPriorityClass(HANDLE Process, D3DKMT_SCHEDULINGPRIORITYCLASS *Class);
NTSTATUS NTAPI NtGdiDdDDISetProcessSchedulingPriorityClass(HANDLE Process, D3DKMT_SCHEDULINGPRIORITYCLASS Class);
PVOID NTAPI NtGdiGetEntry(INT Index, PVOID Entry);
BOOL NTAPI NtGdiPolyPatBlt(HDC Dc, DWORD Rop, const VOID *Rectangles, DWORD Count, DWORD Mode);
BOOL NTAPI NtUserCanBrokerForceForeground(DWORD ProcessId);
BOOL NTAPI NtUserCheckAccessForIntegrityLevel(DWORD SourceProcessId, DWORD TargetProcessId, PBOOL UserAllowed);
NTSTATUS NTAPI NtUserConsoleControl(ULONG Command, PVOID Information, ULONG Length);
BOOL NTAPI NtUserSetFallbackForeground(HWND Window, BOOL Set);
BOOL NTAPI NtUserSetMouseInputRateLimitingTimer(HWND Window, UINT Elapse, DWORD Flags, DWORD Reserved);

}

namespace
{

/* Services whose arguments are all pointers or handles */
#define EMU_UNTYPED(Name) constexpr EMU_UNTYPED_SERVICE Nt##Name{};
EMU_UNTYPED(CloseCompositionInputSink)
EMU_UNTYPED(CompositionInputThread)
EMU_UNTYPED(CreateCompositionInputSink)
EMU_UNTYPED(GdiGetCharSet)
EMU_UNTYPED(GdiGetDCforBitmap)
EMU_UNTYPED(GdiGetDeviceWidth)
EMU_UNTYPED(GdiGetObjectBitmapHandle)
EMU_UNTYPED(GdiInit)
EMU_UNTYPED(UserDrainThreadCoreMessagingCompletions2)
EMU_UNTYPED(UserInitialize)
#undef EMU_UNTYPED

}

/* A graphics kernel service with one argument takes a pointer to its structure, and a stub reads no argument */
#define EMU_TYPED(Name, Count) EMU_SIGNATURE<Count, decltype(&Nt##Name), false>::Get(),
#define EMU_SIGNATURE_BASE(Name, Count) EMU_TYPED(Name, Count)
#define EMU_SIGNATURE_FULL(Name, Count) EMU_TYPED(Name, Count)
#define EMU_SIGNATURE_STUB(Name, Count) 0,
#define EMU_SIGNATURE_DXG(Name, Count) EMU_SIGNATURE_DXG_##Count(Name, Count)
#define EMU_SIGNATURE_DXG_0(Name, Count) 0,
#define EMU_SIGNATURE_DXG_1(Name, Count) 0,
#define EMU_SIGNATURE_DXG_2(Name, Count) EMU_TYPED(Name, Count)
#define EMU_SIGNATURE_DXG_3(Name, Count) EMU_TYPED(Name, Count)
#define EMU_SIGNATURE_DXG_5(Name, Count) EMU_TYPED(Name, Count)
#define EMU_SIGNATURE_DXG_7(Name, Count) EMU_TYPED(Name, Count)
#define W32KSVC(Name, Count, Where, Failure, Error) EMU_SIGNATURE_##Where(Name, Count)

extern "C" const ULONG64 EmuWin32kSignatures[] =
{
#include <w32ksvc.h>
};
