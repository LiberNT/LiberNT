/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The drop target of MNS_DRAGDROP menus: the menu item under a dragged object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the layout user32 passes is not measured; the flags, menu, item position and notified window stand in */
typedef struct _W32K_MN_DRAG_OVER_INFO
{
    DWORD Flags;
    HMENU Menu;
    UINT ItemIndex;
    HWND Notify;
} W32K_MN_DRAG_OVER_INFO, *PW32K_MN_DRAG_OVER_INFO;

/* TODO: the item highlight and the MNGOF_TOPGAP and MNGOF_BOTTOMGAP flags of a drag over a menu */
BOOL
APIENTRY
NtUserMNDragOver(
    _In_ const POINT *UserPoint,
    _Out_ PW32K_MN_DRAG_OVER_INFO UserInfo)
{
    W32K_MN_DRAG_OVER_INFO Info;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Found;
    POINT Point;
    UINT Style;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserPoint, sizeof(*UserPoint), sizeof(ULONG));
        Point = *UserPoint;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }

    RtlZeroMemory(&Info, sizeof(Info));
    W32kEnterUserExclusive();
    Found = W32kMenuDragHitTest(Point, &Info.Menu, &Info.ItemIndex, &Info.Notify, &Style);
    W32kLeaveUser();
    if (!Found || !(Style & MNS_DRAGDROP))
        return FALSE;

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG_PTR));
        *UserInfo = Info;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}

/* TODO: the item highlight a drag leaves behind; no drag state is kept, so nothing is cleared */
BOOL
APIENTRY
NtUserMNDragLeave(VOID)
{
    PAGED_CODE();
    return TRUE;
}
