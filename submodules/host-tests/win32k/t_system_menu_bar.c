/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetMenuBarInfo fails for a window whose system menu cannot be created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <win32k.h>

_Check_return_ wint_t __cdecl towupper(_In_ wint_t c);
#include "subsystems/win/win32k/user/ntuser/menu.c"
#include <hostrt.h>

#define TEST_WINDOW ((HWND)(ULONG_PTR)0x10010)

static USER_HANDLE_TABLE HandleTable;
PUSER_HANDLE_TABLE gHandleTable = &HandleTable;
static WND Window;
static THREADINFO Thread;
static PROCESSINFO Process;
static ULONG CreatedObjects;

VOID FASTCALL UserEnterExclusive(VOID) { }
VOID FASTCALL UserLeave(VOID) { }
VOID FASTCALL UserReferenceObject(PVOID Object) { }
BOOL FASTCALL UserDereferenceObject(PVOID Object) { return FALSE; }
PPROCESSINFO GetW32ProcessInfo(VOID) { return &Process; }
NTSTATUS FASTCALL IntValidateWindowStationHandle(HWINSTA WindowStation, KPROCESSOR_MODE AccessMode, ACCESS_MASK DesiredAccess,
                                                  PWINSTATION_OBJECT *Object, POBJECT_HANDLE_INFORMATION Information)
{
    static WINSTATION_OBJECT Station;

    *Object = &Station;
    return STATUS_SUCCESS;
}
BOOLEAN UserIsCsrProcess(PEPROCESS Process) { return FALSE; }
PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return &Thread; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return &Process; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd == TEST_WINDOW ? &Window : NULL; }

PVOID FASTCALL UserCreateObject(PUSER_HANDLE_TABLE Table, PDESKTOP Desktop, PTHREADINFO Thread, HANDLE *Handle,
                                HANDLE_TYPE Type, ULONG Size)
{
    HOST_CHECK(Table == &HandleTable);
    CreatedObjects++;
    return NULL;
}

int main(void)
{
    static CLS Class;
    MENUBARINFO Info = { .cbSize = sizeof(Info) };
    NTSTATUS Status = STATUS_SUCCESS;
    BOOL Ret = TRUE;

    Window.head.h = TEST_WINDOW;
    Window.head.cLockObj = 1;
    Window.pcls = &Class;
    Window.style = WS_SYSMENU;

    _SEH2_TRY
    {
        Ret = NtUserGetMenuBarInfo(TEST_WINDOW, OBJID_SYSMENU, 0, &Info);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END

    HOST_CHECK(CreatedObjects == 1);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a missing system menu was read: 0x%08x", (unsigned)Status);
    HOST_CHECK(!Ret && !Window.SystemMenu);
    return HOST_CHECK_DONE();
}
